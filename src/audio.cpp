#include "audio.h"

#include <Arduino.h>
#include <ESP_I2S.h>
#include <Wire.h>
#include <math.h>

extern "C" {
#include "es8311.h"
}

#include "pin_config.h"
#include "scream_pcm.h"
#include "settings.h"

namespace {

constexpr uint32_t SAMPLE_RATE = 16000;

I2SClass        i2s;
TaskHandle_t    scream_task     = nullptr;
volatile bool   scream_pending  = false;
volatile bool   audio_ready     = false;
// Einde van de laatste blaf: de mics horen de speaker, dus klap- en
// spraak-detectie negeren een korte tijd daarna (echo).
volatile uint32_t scream_ended_ms = 0;
constexpr uint32_t ECHO_COOLDOWN_MS = 500;

// ES8311 handle blijft bewaard na init zodat we later (bijv. vanuit het
// volume-scherm) nog register-writes kunnen doen.
es8311_handle_t g_es_handle = nullptr;

esp_err_t es8311_codec_init_internal(uint8_t initial_volume) {
  g_es_handle = es8311_create(0, ES8311_ADDRRES_0);
  if (!g_es_handle) return ESP_FAIL;

  const es8311_clock_config_t clk = {
      .mclk_inverted      = false,
      .sclk_inverted      = false,
      .mclk_from_mclk_pin = true,
      .mclk_frequency     = SAMPLE_RATE * 256,
      .sample_frequency   = SAMPLE_RATE,
  };
  if (es8311_init(g_es_handle, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK) return ESP_FAIL;
  if (es8311_sample_frequency_config(g_es_handle, clk.mclk_frequency, clk.sample_frequency) != ESP_OK) return ESP_FAIL;
  if (es8311_voice_volume_set(g_es_handle, initial_volume, nullptr) != ESP_OK) return ESP_FAIL;

  // Dit bord heeft een aparte ES7210 ADC voor het mic-array (zie schematic);
  // de ES8311-ADC mag de gedeelde I2S-SDOUT-lijn niet overnemen. Mic-path hier
  // hard uitschakelen en SDPOUT muten zodat de ES8311 tri-state naar de
  // SDOUT-bus, wat de ES7210 de lijn laat drijven.
  auto wr8311 = [](uint8_t reg, uint8_t val) {
    Wire.beginTransmission(0x18); Wire.write(reg); Wire.write(val); Wire.endTransmission();
  };
  wr8311(0x14, 0x00);    // geen mic-pad geselecteerd (ADC input off)
  wr8311(0x0E, 0xFF);    // power down analog PGA + ADC modulator
  wr8311(0x0A, 0x4C);    // SDPOUT bit6 = 1 (mute) + 16-bit I2S behoud

  return ESP_OK;
}

// Minimale ES7210 init voor dit bord: slave-mode, 16 kHz, 16-bit, MIC1+MIC2,
// ~30 dB PGA. Gebaseerd op esp-adf `components/esp_codec_dev/device/es7210`.
// I2C-adres 0x40 (AD0/AD1 floating -> low, zie schematic U8).
esp_err_t es7210_init() {
  constexpr uint8_t ADDR = 0x40;
  auto wr = [&](uint8_t reg, uint8_t val) -> bool {
    Wire.beginTransmission(ADDR);
    Wire.write(reg);
    Wire.write(val);
    return Wire.endTransmission() == 0;
  };
  // I2C-aanwezigheids-check (reg 0x7D = chip id op de meeste revisies).
  Wire.beginTransmission(ADDR);
  if (Wire.endTransmission() != 0) {
    Serial.println("[es7210] niet gevonden op 0x40");
    return ESP_FAIL;
  }
  bool ok = true;
  // Soft reset + clocks off
  ok &= wr(0x00, 0xFF);
  ok &= wr(0x00, 0x32);
  // Clocks off mask tijdens init (MIC3/4 + bit0 uit, MIC1/2 later aan)
  ok &= wr(0x01, 0x3F);
  // Mainclk / fs / osr
  ok &= wr(0x02, 0xC1);   // mclk div + clear state
  ok &= wr(0x07, 0x20);   // OSR 32
  // Slave-mode (bit0 = 0). Bits [5:4] = 01 is nodig op dit board: met 00
  // stuurt de ES7210 maar 2 van elke 16 frames data uit (rest exact 0),
  // wat spraak onherkenbaar maakt. 0x10 = continue data (gemeten, #16).
  ok &= wr(0x08, 0x10);
  // Analog power + mic bias
  ok &= wr(0x40, 0x43);   // vdda=3.3V, VMID 5kΩ start
  ok &= wr(0x41, 0x70);   // MIC12 bias 2.87V
  ok &= wr(0x42, 0x70);   // MIC34 bias 2.87V (ongebruikt maar harmless)
  // Mic1+Mic2 kanaal: PGA aan (bit4), gain 30 dB (0x0A, per es7210_gain_value_t)
  ok &= wr(0x43, 0x1A);   // MIC1: enable PGA + 30 dB
  ok &= wr(0x44, 0x1A);   // MIC2: enable PGA + 30 dB
  ok &= wr(0x45, 0x00);   // MIC3: off
  ok &= wr(0x46, 0x00);   // MIC4: off
  // Per-kanaal power: 0x08 = aan met default bias
  ok &= wr(0x47, 0x08);
  ok &= wr(0x48, 0x08);
  ok &= wr(0x49, 0xFF);   // MIC3 power off
  ok &= wr(0x4A, 0xFF);   // MIC4 power off
  ok &= wr(0x4B, 0x00);   // MIC12 bias+ADC+PGA aan
  ok &= wr(0x4C, 0xFF);   // MIC34 off
  // SDP format: I2S, 16-bit (bits[7:5]=011, bits[1:0]=00 -> 0x60)
  ok &= wr(0x11, 0x60);
  // Clocks aan voor MIC1+2 (mask 0x0B gewist vanuit 0x3F)
  ok &= wr(0x01, 0x34);
  // Power-up volgorde
  ok &= wr(0x06, 0x00);   // exit power-down
  ok &= wr(0x40, 0x43);   // herbevestig analog
  ok &= wr(0x00, 0x71);   // reset-state release
  ok &= wr(0x00, 0x41);   // run
  if (!ok) {
    Serial.println("[es7210] I2C-write faalde ergens in de init");
    return ESP_FAIL;
  }
  Serial.println("[es7210] init OK (MIC1+MIC2, 16kHz, 16-bit, 30dB)");
  return ESP_OK;
}

// Reactiegeluid = ingebed PCM-sample (16-bit signed LE, 16kHz, stereo):
// een blaf (assets/bark.wav, Freesound #553189 door nachtmahrTV), via
// assets/bark.raw + raw_to_header.py omgezet naar src/scream_pcm.h.

// Klap-detectie op een blok stereo 16-bit samples. Gedeeld door de eigen
// mic-task (zonder spraak) en de spraakherkenning (voice.cpp), die de mics
// via Audio::readMic() leest: er mag maar een lezer op de I2S zitten.
void processMicBlock(const int16_t* buf, size_t n_samples) {
  static uint32_t last_clap_ms = 0;
  int32_t peak = 0;
  for (size_t i = 0; i < n_samples; i++) {
    int32_t v = buf[i];
    if (v < 0) v = -v;
    if (v > peak) peak = v;
  }
  audio._last_mic_peak = peak;

  // Debounce van 800 ms zodat dubbeltikken niet meervoudig triggeren.
  const uint32_t now = millis();
  if (!audio.inEchoWindow() && peak >= audio._clap_threshold && (now - last_clap_ms) > 800) {
    last_clap_ms = now;
    audio._clap_pending = true;
    Serial.printf("[mic] CLAP (peak=%ld)\n", (long)peak);
  }
}

// Mic-task zonder spraakherkenning: leest continu en detecteert claps.
// De I2S van Arduino-ESP32 werkt full-duplex -- tegelijk met de scream-task
// die samples uitstuurt kunnen we ook mic-data ontvangen.
void micTask(void* /*arg*/) {
  while (!audio_ready) { vTaskDelay(pdMS_TO_TICKS(50)); }
  Serial.println("[mic] start clap-detection task");
  constexpr size_t FRAMES = 256;    // stereo frames per read
  int16_t buf[FRAMES * 2];
  for (;;) {
    const size_t read = audio.readMic(buf, sizeof(buf));
    if (read == 0) vTaskDelay(pdMS_TO_TICKS(2));
  }
}

// Bij een mislukte init blijft de task bestaan i.p.v. zichzelf te verwijderen:
// playScream() stuurt anders een notify naar een verwijderde task (undefined
// behaviour / crash bij de eerste pickup). Hier slikken we die notifies in.
[[noreturn]] void drainNotificationsForever() {
  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    scream_pending = false;
  }
}

// --- Dansmuziekje (#48) ----------------------------------------------------------
// Eigen deuntje, live berekend: melodie + bas + een tikje op de tegenmaat.
volatile bool dance_on = false;
constexpr uint32_t STEP_MS = 240;   // achtste noot; 2 per danspas (BEAT 480 ms)
// MIDI-noten, 0 = rust. 30 achtsten = 7,2 s.
constexpr uint8_t MELODY[] = {72, 76, 79, 76, 81, 79, 76, 0,
                              74, 77, 81, 77, 83, 81, 79, 0,
                              84, 83, 81, 79, 81, 79, 76, 74,
                              72, 0, 79, 0, 84, 0};
constexpr uint8_t BASS[]   = {48, 55, 52, 55, 48, 55, 52, 55,
                              50, 57, 53, 57, 55, 59, 55, 59,
                              53, 60, 57, 60, 48, 55, 50, 55,
                              48, 55, 55, 43, 48, 0};

void playDanceBlocks() {
  constexpr size_t FRAMES = 160;    // 10 ms
  constexpr size_t STEP   = SAMPLE_RATE * STEP_MS / 1000;
  int16_t  buf[FRAMES * 2];
  float    pm = 0, pb = 0;          // fase 0..1
  uint32_t rnd = 1;
  const size_t total = sizeof(MELODY) * STEP;
  float master = 1.0f;
  for (size_t n = 0; n < total && master > 0.0f; n += FRAMES) {
    const size_t i  = n / STEP;
    const float  fm = MELODY[i] ? 440.0f * powf(2.0f, (MELODY[i] - 69) / 12.0f) / SAMPLE_RATE : 0;
    const float  fb = BASS[i] ? 440.0f * powf(2.0f, (BASS[i] - 69) / 12.0f) / SAMPLE_RATE : 0;
    for (size_t k = 0; k < FRAMES; k++) {
      const float t   = (float)((n + k) % STEP) / STEP;       // 0..1 binnen de noot
      const float att = t < 0.02f ? t / 0.02f : 1.0f;         // geen klik
      const float env = att * (1.0f - t) * (1.0f - t * 0.5f);
      pm += fm; if (pm >= 1) pm -= 1;
      pb += fb; if (pb >= 1) pb -= 1;
      const float sq  = pm < 0.25f ? 0.75f : -0.25f;          // smalle puls: vrolijk, helder
      const float tri = pb < 0.5f ? 4 * pb - 1 : 3 - 4 * pb;
      rnd = rnd * 1664525u + 1013904223u;
      const float hat = (i & 1) && t < 0.12f ? ((int32_t)rnd / 2147483648.0f) * (1 - t / 0.12f) : 0;
      if (!dance_on) master = master > 0.004f ? master - 0.004f : 0.0f;   // uitfaden
      const float v = ((fm ? sq * 0.42f : 0) * env + (fb ? tri * 0.30f : 0) * env + hat * 0.10f) * master;
      buf[2 * k] = buf[2 * k + 1] = (int16_t)(v * 26000.0f);
    }
    i2s.write((uint8_t*)buf, sizeof(buf));
  }
  memset(buf, 0, sizeof(buf));
  for (int k = 0; k < 10; k++) i2s.write((uint8_t*)buf, sizeof(buf));
  dance_on = false;
}

void screamTask(void* /*arg*/) {
  // I2S + ES8311 init binnen de task zelf op core 1 (zoals Waveshare doet).
  i2s.setPins(I2S_BCK, I2S_WS, I2S_DOUT, I2S_DIN, I2S_MCK);
  if (!i2s.begin(I2S_MODE_STD, SAMPLE_RATE,
                 I2S_DATA_BIT_WIDTH_16BIT,
                 I2S_SLOT_MODE_STEREO,
                 I2S_STD_SLOT_BOTH)) {
    Serial.println("[audio] I2S begin faalde in task");
    drainNotificationsForever();
  }
  // Ook RX-pad configureren zodat we mic-samples kunnen inlezen via readBytes.
  if (!i2s.configureRX(SAMPLE_RATE, I2S_DATA_BIT_WIDTH_16BIT,
                       I2S_SLOT_MODE_STEREO)) {
    Serial.println("[audio] I2S RX config faalde");
  }
  Wire.begin(IIC_SDA, IIC_SCL);
  if (es8311_codec_init_internal(audio.getVolume()) != ESP_OK) {
    Serial.println("[audio] ES8311 init faalde in task");
    drainNotificationsForever();
  }
  // ES7210 = aparte ADC voor het on-board mic-array (zie schematic). Faalt deze
  // init, dan werkt clap-detectie niet, maar speaker-output via ES8311 blijft
  // gewoon doordraaien; dus geen task-abort.
  if (es7210_init() != ESP_OK) {
    Serial.println("[audio] ES7210 init faalde -- mic-input blijft stil");
  }
  audio_ready = true;
  Serial.println("[audio] task ready");

  for (;;) {
    ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
    if (!audio_ready) { scream_pending = false; continue; }

    // Speel het embedded PCM-sample in een grote write. i2s.write blokkeert
    // tot de buffer klaar is, dus deze task zit vast totdat de scream voorbij
    // is. Let op: loop() draait standaard OOK op core 1; het renderen loopt
    // door omdat i2s.write() blokkeert op DMA (task slaapt), niet busy-waits.
    if (dance_on) playDanceBlocks();
    else          i2s.write((uint8_t*)scream_pcm, scream_pcm_len);

    scream_ended_ms = millis();
    scream_pending  = false;
  }
}

}  // namespace

Audio audio;

bool Audio::begin() {
  // PA_EN staat al HIGH vanaf main.cpp setup() (voor Wire.begin).
  // I2S + ES8311 init doen we binnen de scream-task op core 1 -- dat was
  // de werkende opzet uit de Waveshare-demo.
  xTaskCreatePinnedToCore(screamTask, "scream", 4096, nullptr,
                          1, &scream_task, 1);

  // De mics worden gelezen door de spraakherkenning (voice.cpp) of, als die
  // niet start, door startClapTask().
  _ready = true;
  Serial.println("[audio] scream-task gestart op core 1");
  return true;
}

void Audio::startClapTask() {
  xTaskCreatePinnedToCore(micTask, "mic", 4096, nullptr, 1, nullptr, 1);
}

bool Audio::micReady() const { return audio_ready; }

bool Audio::inEchoWindow() const {
  return scream_pending || (millis() - scream_ended_ms) < ECHO_COOLDOWN_MS;
}

namespace {
int16_t*        rec_buf = nullptr;
size_t          rec_len = 0;
volatile size_t rec_pos = 0;
volatile bool   rec_on  = false;
}

void Audio::recordRaw(int16_t* buf, size_t samples) {
  rec_buf = buf; rec_len = samples; rec_pos = 0; rec_on = true;
  while (rec_on) delay(10);
}

size_t Audio::readMic(void* out, size_t len) {
  const size_t read = i2s.readBytes((char*)out, len);
  if (rec_on) {
    const int16_t* s = (const int16_t*)out;
    for (size_t i = 0; i < read / 2 && rec_pos < rec_len; i++) rec_buf[rec_pos++] = s[i];
    if (rec_pos >= rec_len) rec_on = false;
  }
  if (read) processMicBlock((const int16_t*)out, read / sizeof(int16_t));
  return read;
}

void Audio::playDance() {
  if (!_ready || !audio_ready || scream_pending) return;
  dance_on = true;
  scream_pending = true;   // de mics horen de speaker: zolang niet luisteren
  xTaskNotifyGive(scream_task);
}

void Audio::stopDance() { dance_on = false; }

void Audio::playScream() {
  if (!_ready || scream_pending || !scream_task) return;
  scream_pending = true;
  xTaskNotifyGive(scream_task);
}

bool Audio::clapPending() { return _clap_pending; }
void Audio::consumeClap()  { _clap_pending = false; }

void Audio::setVolume(uint8_t v) {
  if (v > 100) v = 100;
  if (v == _volume) return;
  _volume = v;
  if (g_es_handle) {
    // I2C-write; Wire heeft intern een mutex, dus vanuit main core naar
    // codec is veilig ook als de scream-task op core 1 draait.
    es8311_voice_volume_set(g_es_handle, v, nullptr);
  }
  settings.setVolume(v);   // persist (debounced)
}


