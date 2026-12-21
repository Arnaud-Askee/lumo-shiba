#include "photos.h"

#include <FS.h>
#include <JPEGDEC.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <vector>

namespace photos {
namespace {

struct Item { String path; uint32_t size; };
std::vector<Item>   g_all;     // alles op het filesystem
std::vector<String> g_files;   // wat zichtbaar is
uint8_t             g_unlocked = 0;
uint32_t            g_version  = 0;
Arduino_GFX*        g_target = nullptr;
JPEGDEC             g_jpeg;   // ~17 KB state: niet op de stack

int drawBlock(JPEGDRAW* d) {
  g_target->draw16bitRGBBitmap(d->x, d->y, d->pPixels, d->iWidth, d->iHeight);
  return 1;
}

bool g_mounted = false;

bool isJpeg(const String& name) {
  String n = name;
  n.toLowerCase();
  return n.endsWith(".jpg") || n.endsWith(".jpeg");
}

// 1..SURPRISES voor "/photos/s<n>.jpg", anders 0.
uint8_t surpriseSlot(const String& path) {
  for (uint8_t i = 1; i <= SURPRISES; i++) {
    if (path == String("/photos/s") + i + ".jpg") return i;
  }
  return 0;
}

bool hidden(const String& path) {
  const uint8_t s = surpriseSlot(path);
  return s && !(g_unlocked & (1 << (s - 1)));
}

void rebuild() {
  g_files.clear();
  for (const auto& it : g_all) {
    if (!hidden(it.path)) g_files.push_back(it.path);
  }
  g_version++;
}

void rescan() {
  g_all.clear();
  File dir = LittleFS.open("/photos");
  if (dir && dir.isDirectory()) {
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      if (!f.isDirectory() && isJpeg(f.name())) {
        g_all.push_back({String("/photos/") + f.name(), (uint32_t)f.size()});
      }
    }
  }
  std::sort(g_all.begin(), g_all.end(),
            [](const Item& a, const Item& b) { return a.path < b.path; });
  rebuild();
}

const Item* find(const char* name) {
  const String path = String("/photos/") + name;
  for (const auto& it : g_all) {
    if (it.path == path) return &it;
  }
  return nullptr;
}

}  // namespace

void begin() {
  // Niet formatteren als er (nog) geen filesystem is: dat duurt seconden
  // en uploadfs schrijft het toch volledig.
  if (!LittleFS.begin(false)) {
    Serial.println("[foto] geen LittleFS (pio run -t uploadfs)");
    return;
  }
  g_mounted = true;
  rescan();
  Serial.printf("[foto] %u foto's gevonden, %u verborgen\n", (unsigned)g_files.size(),
                (unsigned)(g_all.size() - g_files.size()));
}

size_t count() { return g_files.size(); }

// LittleFS loopt voor deze getallen door het hele filesystem: alleen opnieuw
// vragen als er een foto bij kwam of wegging.
static size_t   g_total = 0, g_used = 0;
static uint32_t g_space_version = UINT32_MAX;

static void refreshSpace() {
  if (g_space_version == g_version) return;
  g_total = LittleFS.totalBytes();
  g_used  = LittleFS.usedBytes();
  if (g_total) g_space_version = g_version;   // mislukt: volgende keer weer
}

size_t totalBytes() {
  if (!g_mounted) return 0;
  refreshSpace();
  return g_total;
}

size_t usedBytes() {
  if (!g_mounted) return 0;
  refreshSpace();
  size_t used = g_used;
  for (const auto& it : g_all) {
    // Per blok van 4 KB, zoals LittleFS het bewaart.
    if (hidden(it.path)) used -= std::min(used, (size_t)((it.size + 4095) & ~4095u));
  }
  return used;
}

uint32_t version() { return g_version; }

void setUnlocked(uint8_t mask) {
  if (mask == g_unlocked) return;
  g_unlocked = mask;
  rebuild();
  Serial.printf("[foto] verrassingen vrij: %u\n", mask);
}

size_t allCount() { return g_all.size(); }

bool entry(size_t i, Entry& out) {
  if (i >= g_all.size()) return false;
  strlcpy(out.name, g_all[i].path.c_str() + 8, sizeof(out.name));   // na "/photos/"
  out.size = g_all[i].size;
  return true;
}

int indexOf(const char* name) {
  const String path = String("/photos/") + name;
  for (size_t i = 0; i < g_files.size(); i++) {
    if (g_files[i] == path) return (int)i;
  }
  return -1;
}

bool remove(const char* name) {
  const Item* it = find(name);
  if (!it || !LittleFS.remove(it->path)) return false;
  Serial.printf("[foto] %s gewist\n", name);
  rescan();
  return true;
}

uint8_t* read(const char* name, size_t& len) {
  const Item* it = find(name);
  if (!it) return nullptr;
  File f = LittleFS.open(it->path, "r");
  if (!f) return nullptr;
  len = f.size();
  uint8_t* buf = len ? (uint8_t*)heap_caps_malloc(len, MALLOC_CAP_SPIRAM) : nullptr;
  if (buf && f.read(buf, len) != len) {
    heap_caps_free(buf);
    buf = nullptr;
  }
  f.close();
  return buf;
}

int add(const uint8_t* data, size_t len, uint8_t slot) {
  if (!data || len < 4 || data[0] != 0xFF || data[1] != 0xD8) {
    Serial.println("[foto] upload: geen JPEG");
    return -1;
  }
  if (!g_jpeg.openRAM(const_cast<uint8_t*>(data), (int)len, drawBlock)) {
    Serial.println("[foto] upload: JPEG onleesbaar");
    return -1;
  }
  const int w = g_jpeg.getWidth(), h = g_jpeg.getHeight();
  g_jpeg.close();
  // Zie drawJpeg(): JPEGDEC 1.8.5 houdt van veelvouden van 16.
  if (w % 16 || h % 16 || w > 466 || h > 466) {
    Serial.printf("[foto] upload: %dx%d geweigerd\n", w, h);
    return -1;
  }
  if (!g_mounted) {
    // Nog nooit een filesystem: nu formatteren (duurt een paar seconden).
    Serial.println("[foto] LittleFS formatteren...");
    if (!LittleFS.begin(true)) return -1;
    g_mounted = true;
  }
  if (slot > SURPRISES) return -1;
  if (LittleFS.usedBytes() + len + 16 * 1024 > totalBytes()) {
    Serial.println("[foto] upload: geheugen vol");
    return -1;
  }
  LittleFS.mkdir("/photos");
  // Naam: u0001.jpg, u0002.jpg ... na de hoogste bestaande.
  int next = 1;
  for (const auto& it : g_all) {
    if (it.path.startsWith("/photos/u")) next = max(next, (int)it.path.substring(9).toInt() + 1);
  }
  char path[32];
  if (slot) snprintf(path, sizeof(path), "/photos/s%u.jpg", slot);
  else      snprintf(path, sizeof(path), "/photos/u%04d.jpg", next);
  File f = LittleFS.open(path, "w");
  if (!f) return -1;
  const size_t wrote = f.write(data, len);
  f.close();
  if (wrote != len) {
    LittleFS.remove(path);
    rescan();
    Serial.println("[foto] upload: schrijven mislukt");
    return -1;
  }
  rescan();
  const int idx = slot ? 0 : indexOf(path + 8);
  Serial.printf("[foto] %s opgeslagen (%u bytes, %dx%d), %u/%u bytes gebruikt\n", path,
                (unsigned)len, w, h, (unsigned)usedBytes(), (unsigned)totalBytes());
  return idx;
}

bool draw(Arduino_GFX* gfx, size_t index) {
  if (index >= g_files.size()) return false;
  const uint32_t t0 = millis();

  File f = LittleFS.open(g_files[index], "r");
  if (!f) return false;
  const size_t size = f.size();
  // Hele JPEG in PSRAM: openRAM is eenvoudiger en sneller dan streamen.
  uint8_t* buf = (uint8_t*)heap_caps_malloc(size, MALLOC_CAP_SPIRAM);
  if (!buf) { f.close(); return false; }
  const size_t got = f.read(buf, size);
  f.close();

  bool ok = false;
  if (got == size && g_jpeg.openRAM(buf, (int)size, drawBlock)) {
    g_target = gfx;
    g_jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
    const int x = (gfx->width()  - g_jpeg.getWidth())  / 2;
    const int y = (gfx->height() - g_jpeg.getHeight()) / 2;
    ok = g_jpeg.decode(x, y, 0) == 1;
    g_jpeg.close();
  }
  heap_caps_free(buf);
  Serial.printf("[foto] %s %s in %lu ms\n", g_files[index].c_str(),
                ok ? "getoond" : "FOUT", (unsigned long)(millis() - t0));
  return ok;
}

bool drawJpeg(Arduino_GFX* gfx, const uint8_t* data, size_t len, int x, int y) {
  if (!data || !len) return false;
  // JPEGDEC leest alleen; de const-cast is veilig.
  if (!g_jpeg.openRAM(const_cast<uint8_t*>(data), (int)len, drawBlock)) return false;
  // JPEGDEC 1.8.5 schreef bij een 280x280-hoes (4:2:0) buiten zijn buffer
  // en liet de ESP crashen. 272x272 (veelvoud van 16) werkt: alleen
  // veelvouden van 16 en niet groter dan 320 accepteren.
  const int w = g_jpeg.getWidth(), h = g_jpeg.getHeight();
  if (w % 16 || h % 16 || w > 320 || h > 320) {
    Serial.printf("[foto] JPEG %dx%d geweigerd (moet veelvoud van 16 zijn)\n", w, h);
    g_jpeg.close();
    return false;
  }
  g_target = gfx;
  g_jpeg.setPixelType(RGB565_LITTLE_ENDIAN);
  const bool ok = g_jpeg.decode(x, y, 0) == 1;
  g_jpeg.close();
  return ok;
}

}  // namespace photos
