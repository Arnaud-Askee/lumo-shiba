#pragma once

#include <stddef.h>
#include <stdint.h>

// Audio-subsysteem voor Lumo: ES8311 codec + I2S driver.
// Reactiegeluid (blaf) = ingebed PCM-sample in flash (src/scream_pcm.h, 16 kHz,
// 16-bit stereo), gegenereerd uit assets/ via raw_to_header.py. Geen SD nodig.

class Audio {
 public:
  // Init I2S + ES8311 + speaker amp. Aanroepen NA Wire.begin().
  bool begin();

  // Plant een "gilletje" in de audio-task. Non-blocking: de render-loop
  // blijft gewoon draaien terwijl het geluidje wordt afgespeeld.
  void playScream();

  // Dansmuziekje (#48), ~7 s, op de maat van scenes::drawDance().
  void playDance();
  void stopDance();   // niets als er geen muziek speelt

  bool ready() const { return _ready; }

  // Volumebesturing: 0..100 (ES8311 DAC volume). Live verstelbaar.
  void    setVolume(uint8_t v);
  uint8_t getVolume() const { return _volume; }

  // Klap-detectie via de I2S mics. Event wordt geset door een achtergrond-
  // task die continu de audio-input samplet. Net als IMU: peek + consume.
  bool clapPending();
  void consumeClap();

  // Mic-toegang (stereo 16-bit, 16 kHz). Er mag maar een lezer zijn: de
  // spraakherkenning (voice.cpp) of de klap-task (startClapTask()).
  // readMic() blokkeert tot er data is en doet ook de klap-detectie.
  bool   micReady() const;        // I2S + codecs geinit
  size_t readMic(void* out, size_t len);
  void   startClapTask();         // fallback als er geen spraak draait
  // true tijdens een blaf en kort daarna: de mics horen dan de speaker.
  bool   inEchoWindow() const;
  // Diagnose: neemt `samples` ruwe int16 (stereo interleaved) op uit readMic().
  void   recordRaw(int16_t* buf, size_t samples);

  // Laatste piek-amplitude die de mic-task zag (voor tuning van de drempel).
  int32_t lastMicPeak() const { return _last_mic_peak; }

  // Pas de detectie-drempel aan tijdens runtime (0..32767). Default 8000.
  void setClapThreshold(int32_t t) { _clap_threshold = t; }

  // Velden voor de mic-task; moeten public omdat de task in anonymous
  // namespace zit in audio.cpp en geen friend-access kan krijgen.
  volatile bool    _clap_pending    = false;
  volatile int32_t _last_mic_peak   = 0;
  int32_t          _clap_threshold  = 8000;

 private:
  bool    _ready  = false;
  uint8_t _volume = 85;    // defaultvolume bij boot
};

extern Audio audio;
