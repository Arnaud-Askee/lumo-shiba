#include "photos.h"

#include <FS.h>
#include <JPEGDEC.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>

#include <algorithm>
#include <vector>

namespace photos {
namespace {

std::vector<String> g_files;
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

}  // namespace

void begin() {
  g_files.clear();
  // Niet formatteren als er (nog) geen filesystem is: dat duurt seconden
  // en uploadfs schrijft het toch volledig.
  if (!LittleFS.begin(false)) {
    Serial.println("[foto] geen LittleFS (pio run -t uploadfs)");
    return;
  }
  g_mounted = true;
  File dir = LittleFS.open("/photos");
  if (dir && dir.isDirectory()) {
    for (File f = dir.openNextFile(); f; f = dir.openNextFile()) {
      if (!f.isDirectory() && isJpeg(f.name())) {
        g_files.push_back(String("/photos/") + f.name());
      }
    }
  }
  std::sort(g_files.begin(), g_files.end());
  Serial.printf("[foto] %u foto's gevonden\n", (unsigned)g_files.size());
}

size_t count() { return g_files.size(); }

size_t totalBytes() { return g_mounted ? LittleFS.totalBytes() : 0; }
size_t usedBytes() { return g_mounted ? LittleFS.usedBytes() : 0; }

int add(const uint8_t* data, size_t len) {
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
  if (usedBytes() + len + 16 * 1024 > totalBytes()) {
    Serial.println("[foto] upload: geheugen vol");
    return -1;
  }
  LittleFS.mkdir("/photos");
  // Naam: u0001.jpg, u0002.jpg ... na de hoogste bestaande.
  int next = 1;
  for (const String& f : g_files) {
    if (f.startsWith("/photos/u")) next = max(next, (int)f.substring(9).toInt() + 1);
  }
  char path[32];
  snprintf(path, sizeof(path), "/photos/u%04d.jpg", next);
  File f = LittleFS.open(path, "w");
  if (!f) return -1;
  const size_t wrote = f.write(data, len);
  f.close();
  if (wrote != len) {
    LittleFS.remove(path);
    Serial.println("[foto] upload: schrijven mislukt");
    return -1;
  }
  g_files.push_back(path);
  std::sort(g_files.begin(), g_files.end());
  const int idx = (int)(std::find(g_files.begin(), g_files.end(), String(path)) - g_files.begin());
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
