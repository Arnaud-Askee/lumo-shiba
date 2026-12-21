#include "voice.h"

#include <Arduino.h>
#include "lumo_sr.h"   // eigen kopie van esp32-hal-sr (taken op core 0)

#include "audio.h"
#include <esp_heap_caps.h>

namespace voice {
namespace {

// Uitspraak = Engelse spelling (MultiNet7 zet tekst om naar fonemen).
// Meerdere schrijfwijzen per commando vergroten de kans op herkenning.
const sr_cmd_t COMMANDS[] = {
  // "Vulk" met Franse u (/y/): die klinker kent het Engelse model niet, dus
  // benaderingen ervan: /ju/ (vyoolk), /u/ (voolk), /i/ (vilk), /e/ (velk).
  {(int)Command::VULK,  "vulk"},
  {(int)Command::VULK,  "volk"},
  {(int)Command::VULK,  "voolk"},
  {(int)Command::VULK,  "vyoolk"},
  {(int)Command::VULK,  "vilk"},
  {(int)Command::VULK,  "velk"},
  {(int)Command::VULK,  "vuelk"},
  {(int)Command::VULK,  "bulk"},
  {(int)Command::VULK,  "hey vulk"},
  {(int)Command::STICK, "stick"},
  {(int)Command::STICK, "the stick"},
  // Franse woorden in Engelse spelling.
  {(int)Command::PHOTOS,  "photos"},
  {(int)Command::PHOTOS,  "photo"},
  {(int)Command::PHOTOS,  "foto"},
  // "heure" = 1 foneem (ER): vangt ook andere woorden. Daarom geen nog
  // kortere varianten, wel langere zinnen.
  {(int)Command::CLOCK,   "heure"},
  {(int)Command::CLOCK,   "quelle heure"},
  {(int)Command::CLOCK,   "kel er"},
  {(int)Command::CLOCK,   "horloge"},
  {(int)Command::CLOCK,   "or lozh"},
  {(int)Command::CLOCK,   "the hour"},
  {(int)Command::WEATHER, "meteo"},       // /meteo/: "may tay oh"
  {(int)Command::WEATHER, "may tay oh"},
  {(int)Command::WEATHER, "metayo"},
  {(int)Command::WEATHER, "mateo"},
  {(int)Command::WEATHER, "may tayo"},
  {(int)Command::WEATHER, "meh teh oh"},
  {(int)Command::WEATHER, "met tay oh"},
  {(int)Command::WEATHER, "matey oh"},
  {(int)Command::WEATHER, "may day oh"},
  {(int)Command::WEATHER, "la may tay oh"},
  {(int)Command::WEATHER, "weather"},
  // Rechtstreeks in fonemen (#40): "météo" werd gehoord als mengsels van
  // MdTm b / MmTfb / Md Tdb, net naast de varianten hierboven (score ~0,06).
  // d = ey (é), m = ie, f = e, b = oo.
  {(int)Command::WEATHER, "=MdTdb"},
  {(int)Command::WEATHER, "=MdTmb"},
  {(int)Command::WEATHER, "=MdTfb"},
  {(int)Command::WEATHER, "=MmTdb"},
  {(int)Command::WEATHER, "=MmTmb"},
  {(int)Command::WEATHER, "=MfTmb"},
  {(int)Command::WEATHER, "=Ln MdTdb"},
  {(int)Command::HUG,     "calin"},       // /kalɛ̃/
  {(int)Command::HUG,     "ka lan"},
  {(int)Command::HUG,     "kah lahn"},
  {(int)Command::HUG,     "callan"},
  {(int)Command::HUG,     "collin"},
  {(int)Command::WALK,    "balade"},      // /balad/
  {(int)Command::WALK,    "ballad"},
  {(int)Command::WALK,    "ba lad"},
  {(int)Command::WALK,    "bah lahd"},
  {(int)Command::WALK,    "ballade"},
  {(int)Command::WALK,    "bal ahd"},
  {(int)Command::WALK,    "bah lad"},
  {(int)Command::WALK,    "pa lad"},
  {(int)Command::WALK,    "bal odd"},
  {(int)Command::WALK,    "ballot"},
  // Franse uitspraak: vaak met sjwa aan het eind ("balade-e") of een
  // stemloze d ("balat").
  {(int)Command::WALK,    "balada"},
  {(int)Command::WALK,    "bah lah duh"},
  {(int)Command::WALK,    "ba latte"},
  {(int)Command::WALK,    "bal laid"},
  {(int)Command::WALK,    "bellad"},
  {(int)Command::WALK,    "bal a deux"},   // voorstellen van Arnaud
  {(int)Command::WALK,    "malade"},
  {(int)Command::WALK,    "balad"},
  {(int)Command::WALK,    "promenade"},   // ook een Engels woord: goed herkend
  {(int)Command::WALK,    "walk"},
  // "chouchoute" /ʃuʃut/: Engelse spellingen van sj-oe-sj-oe-t. Zonder deze
  // varianten hoorde het model er "photos" in.
  {(int)Command::SCREAM,  "chouchoute"},
  {(int)Command::SCREAM,  "shoo shoot"},
  {(int)Command::SCREAM,  "shoe shoot"},
  {(int)Command::SCREAM,  "shoo shoe"},
  {(int)Command::SCREAM,  "shoo shoo"},
  {(int)Command::SCREAM,  "shoo chute"},
  {(int)Command::SCREAM,  "shoe shoe"},
  {(int)Command::SCREAM,  "shush oot"},
  // "pipi" /pipi/: bestaat in het Engels.
  {(int)Command::PIPI,    "pee pee"},
  {(int)Command::PIPI,    "peepee"},
  {(int)Command::PIPI,    "pipi"},
  {(int)Command::PIPI,    "pippy"},
  {(int)Command::PIPI,    "bee bee"},
  // "assis" /asi/.
  {(int)Command::SIT,     "ah see"},
  {(int)Command::SIT,     "assi"},
  {(int)Command::SIT,     "a sea"},
  {(int)Command::SIT,     "us see"},
  {(int)Command::SIT,     "ass see"},
  {(int)Command::SIT,     "ah sea"},
  // "fromage" /fromaʒ/ (#46): de Franse r valt soms weg.
  // Fonemen: b = oo, e = o, n = aa, a = ae, r = zj, q = dzj, s = sj.
  {(int)Command::CHEESE,  "fromage"},
  {(int)Command::CHEESE,  "fro marge"},
  {(int)Command::CHEESE,  "=FRbMnr"},
  {(int)Command::CHEESE,  "=FRbMar"},
  {(int)Command::CHEESE,  "=FReMnr"},
  {(int)Command::CHEESE,  "=FReMar"},
  {(int)Command::CHEESE,  "=FRcMnr"},
  {(int)Command::CHEESE,  "=FRbMnq"},
  {(int)Command::CHEESE,  "=FRbMaq"},
  {(int)Command::CHEESE,  "=FRbMas"},
  {(int)Command::CHEESE,  "=FRbMns"},
  {(int)Command::CHEESE,  "=FbMnr"},
  {(int)Command::CHEESE,  "=FWbMar"},
  // #48. "bisou" /bizu/.
  {(int)Command::KISS, "bee zoo"},
  {(int)Command::KISS, "bizou"},
  {(int)Command::KISS, "be zoo"},
  {(int)Command::KISS, "bee zu"},
  {(int)Command::KISS, "bee sue"},
  {(int)Command::KISS, "bisou"},
  // "dodo" /dodo/.
  {(int)Command::SLEEP, "doe doe"},
  {(int)Command::SLEEP, "dodo"},
  {(int)Command::SLEEP, "dough dough"},
  {(int)Command::SLEEP, "dodoe"},
  {(int)Command::SLEEP, "toe doe"},
  // "café" /kafe/. Altijd met de é erbij (d): alleen "KaF" is te kort en ving
  // ook "croquette" en losse geluiden.
  {(int)Command::COFFEE, "ka fay"},
  {(int)Command::COFFEE, "=KaFd"},
  {(int)Command::COFFEE, "=KnFd"},
  {(int)Command::COFFEE, "=KcFd"},
  {(int)Command::COFFEE, "=KaFm"},
  // "danse" /dɑ̃s/: neusklank, tussen "dance" en "donce".
  {(int)Command::DANCE, "dance"},
  {(int)Command::DANCE, "donce"},
  {(int)Command::DANCE, "dahns"},
  {(int)Command::DANCE, "dawnce"},
  {(int)Command::DANCE, "don ce"},
  // "croquette" /kʁɔkɛt/: de Franse r valt soms weg. f = e (met), b/c/e = o.
  {(int)Command::KIBBLE, "croquette"},
  {(int)Command::KIBBLE, "crow ket"},
  {(int)Command::KIBBLE, "=KRbKfT"},
  {(int)Command::KIBBLE, "=KReKfT"},
  {(int)Command::KIBBLE, "=KRcKfT"},
  {(int)Command::KIBBLE, "=KbKfT"},
  {(int)Command::KIBBLE, "=KeKfT"},
  {(int)Command::KIBBLE, "=KWbKfT"},
  {(int)Command::KIBBLE, "=KRbKaT"},
  // "renard" /ʁənaʁ/ (#49): Franse r's, vooraan ook als h/g/w gehoord. Altijd met
  // "na" erin, anders lijkt het op "heure". c = sjwa, k = er, n = aa.
  {(int)Command::FOX, "renard"},
  {(int)Command::FOX, "ruh nar"},
  {(int)Command::FOX, "the nar"},
  {(int)Command::FOX, "=RcNnR"},
  {(int)Command::FOX, "=RbNnR"},
  {(int)Command::FOX, "=RfNnR"},
  {(int)Command::FOX, "=RkNnR"},
  {(int)Command::FOX, "=WcNnR"},
  {(int)Command::FOX, "=hcNnR"},
  {(int)Command::FOX, "=GcNnR"},
  {(int)Command::FOX, "=kNnR"},
  {(int)Command::FOX, "=RcNn"},
  {(int)Command::FOX, "=GRcNnR"},
  {(int)Command::FOX, "=RcNeR"},
  {(int)Command::FOX, "=RcNaR"},
};

const char* command_name(int id) {
  static const char* const N[] = {"VULK", "STICK", "PHOTOS", "CLOCK", "WEATHER", "HUG", "WALK", "SCREAM", "PIPI", "SIT", "CHEESE",
                                  "KISS", "SLEEP", "COFFEE", "DANCE", "KIBBLE", "FOX"};
  return (id >= 0 && id < 17) ? N[id] : "?";
}

volatile int8_t g_pending = (int8_t)Command::NONE;
volatile bool   g_running = false;
volatile int    g_start_err = 0;   // laatste lumo_sr_start-fout (diagnose)

constexpr int32_t VOICE_GAIN = 4;   // +12 dB

// Diagnose-opname (serial "rec"): REC_SAMPLES mono samples (linker kanaal,
// ruw, voor de gain) in PSRAM, daarna als base64 naar serial.
constexpr size_t  REC_SAMPLES = 16000 * 3;
int16_t*          g_rec_buf   = nullptr;

volatile int16_t g_peak_l = 0, g_peak_r = 0;   // diagnose: welk kanaal hoort iets

esp_err_t fill(void* /*arg*/, void* out, size_t len, size_t* bytes_read, uint32_t /*timeout_ms*/) {
  *bytes_read = audio.readMic(out, len);
  const int16_t* s = (const int16_t*)out;
  int16_t pl = 0, pr = 0;
  for (size_t i = 0; i + 1 < *bytes_read / 2; i += 2) {
    const int16_t l = s[i] < 0 ? -s[i] : s[i];
    const int16_t r = s[i + 1] < 0 ? -s[i + 1] : s[i + 1];
    if (l > pl) pl = l;
    if (r > pr) pr = r;
  }
  if (pl > g_peak_l) g_peak_l = pl;
  if (pr > g_peak_r) g_peak_r = pr;
  // De mics staan zacht (spraak piekt rond -24 dBFS): digitale gain voor
  // MultiNet. Na readMic(), dus de klap-detectie ziet nog het ruwe signaal.
  int16_t* w = (int16_t*)out;
  for (size_t i = 0; i < *bytes_read / 2; i++) {
    int32_t v = (int32_t)w[i] * VOICE_GAIN;
    w[i] = (int16_t)(v > 32767 ? 32767 : (v < -32768 ? -32768 : v));
  }
  return ESP_OK;
}

void onEvent(void* /*arg*/, sr_event_t event, int command_id, int phrase_id) {
  switch (event) {
    case SR_EVENT_COMMAND:
      // De speaker (blaf) wordt door de mics gehoord: dan niets geloven.
      if (!audio.inEchoWindow()) {
        g_pending = (int8_t)command_id;
        // phrase_id is de interne ESP-SR-index, niet die van COMMANDS[].
        Serial.printf("[voice] commando %d (%s, phrase %d)\n", command_id,
                      command_name(command_id), phrase_id);
      }
      lumo_sr_set_mode(SR_MODE_COMMAND);   // na een detectie staat ESP-SR op OFF
      break;
    case SR_EVENT_TIMEOUT:
      lumo_sr_set_mode(SR_MODE_COMMAND);   // geen wake word: meteen weer luisteren
      break;
    default:
      break;
  }
}

void initTask(void*) {
  while (!audio.micReady()) vTaskDelay(pdMS_TO_TICKS(50));
  // Het laden vraagt duizenden kleine stukjes: ook die naar de PSRAM, anders
  // bleven er ~100 bytes intern RAM over en crashte hij soms (#47).
  heap_caps_malloc_extmem_enable(0);
  const esp_err_t err = lumo_sr_start(fill, nullptr, SR_CHANNELS_STEREO, SR_MODE_COMMAND, "MN",
                                 COMMANDS, sizeof(COMMANDS) / sizeof(COMMANDS[0]),
                                 onEvent, nullptr);
  heap_caps_malloc_extmem_enable(64);   // zoals in setup()
  if (err == ESP_OK) {
    g_running = true;
    Serial.println("[voice] luistert naar: vulk (+ stick, photos, heure, meteo, calin, balade, chouchoute, pipi, assis, fromage, bisou, dodo, cafe, danse, croquette, renard)");
  } else {
    g_start_err = (int)err;
    Serial.printf("[voice] ESP-SR start faalde (%d) -- alleen klap-detectie. "
                  "Model geflasht? pio run -t uploadmodel\n", (int)err);
    audio.startClapTask();
  }
  vTaskDelete(nullptr);
}

}  // namespace

void begin() {
  xTaskCreatePinnedToCore(initTask, "voice-init", 6144, nullptr, 1, nullptr, 1);
}

Command take() {
  const int8_t c = g_pending;
  if (c == (int8_t)Command::NONE) return Command::NONE;
  g_pending = (int8_t)Command::NONE;
  return (Command)c;
}

bool running() { return g_running; }
bool settled() { return g_running || g_start_err != 0; }

void printStatus() {
  lumo_sr_stats_t st{};
  if (g_running) lumo_sr_get_stats(&st);
  Serial.printf("[voice] %s | zinnen %lu (g2p fout %lu) | feeds %lu fetches %lu | "
                "timeouts %lu detecties %lu | in L %d R %d -> AFE uit %d | vad %lu | rb %.2f | intern %u\n",
                g_running ? "actief" : (g_start_err ? "FOUT" : "UIT"), (unsigned long)st.phrases, (unsigned long)st.g2p_failed,
                (unsigned long)st.feeds, (unsigned long)st.fetches, (unsigned long)st.timeouts,
                (unsigned long)st.detections, g_peak_l, g_peak_r, st.out_peak,
                (unsigned long)st.vad_speech, st.ringbuf_free,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
  g_peak_l = g_peak_r = 0;
  if (g_running) lumo_sr_reset_peak();
}

void record() {
  if (!g_rec_buf) g_rec_buf = (int16_t*)heap_caps_malloc(REC_SAMPLES * 2, MALLOC_CAP_SPIRAM);
  if (!g_rec_buf) return;
  Serial.println("[rec] opnemen...");
  audio.recordRaw(g_rec_buf, REC_SAMPLES);   // ruw uit de I2S, wie er ook leest
  // base64 in regels van 76 tekens.
  static const char B64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  const uint8_t* b = (const uint8_t*)g_rec_buf;
  const size_t n = REC_SAMPLES * 2;
  char line[80];
  size_t lp = 0;
  Serial.println("REC_BEGIN 16000");
  for (size_t i = 0; i < n; i += 3) {
    const uint32_t v = (b[i] << 16) | ((i + 1 < n ? b[i + 1] : 0) << 8) | (i + 2 < n ? b[i + 2] : 0);
    line[lp++] = B64[(v >> 18) & 63];
    line[lp++] = B64[(v >> 12) & 63];
    line[lp++] = i + 1 < n ? B64[(v >> 6) & 63] : '=';
    line[lp++] = i + 2 < n ? B64[v & 63] : '=';
    // 64 tekens = 48 bytes = 12 stereo frames per regel; kort pauzeren zodat
    // de USB-CDC-buffer niet overloopt (anders vallen er regels weg).
    if (lp >= 64) { line[lp] = 0; Serial.println(line); lp = 0; delay(1); }
  }
  if (lp) { line[lp] = 0; Serial.println(line); }
  Serial.println("REC_END");
}

}  // namespace voice
