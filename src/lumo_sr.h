/* Lumo: copy of esp32-hal-sr.h with lumo_sr_* names (see lumo_sr.c). */
/*
 * SPDX-FileCopyrightText: 2015-2022 Espressif Systems (Shanghai) CO LTD
 *
 * SPDX-License-Identifier: Unlicense OR CC0-1.0
 */

#pragma once
#include "sdkconfig.h"
#if (CONFIG_IDF_TARGET_ESP32S3 || CONFIG_IDF_TARGET_ESP32P4) && (CONFIG_MODEL_IN_FLASH || CONFIG_MODEL_IN_SDCARD)

#include "driver/i2s_types.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SR_CMD_STR_LEN_MAX 256

typedef struct sr_cmd_t {
  int command_id;
  char str[SR_CMD_STR_LEN_MAX];
} sr_cmd_t;

typedef enum {
  SR_EVENT_WAKEWORD,          //WakeWord Detected
  SR_EVENT_WAKEWORD_CHANNEL,  //WakeWord Channel Verified
  SR_EVENT_COMMAND,           //Command Detected
  SR_EVENT_TIMEOUT,           //Command Timeout
  SR_EVENT_MAX
} sr_event_t;

typedef enum {
  SR_MODE_OFF,       //Detection Off
  SR_MODE_WAKEWORD,  //WakeWord Detection
  SR_MODE_COMMAND,   //Command Detection
  SR_MODE_MAX
} sr_mode_t;

typedef enum {
  SR_CHANNELS_MONO,
  SR_CHANNELS_STEREO,
  SR_CHANNELS_TRIPLE,
  SR_CHANNELS_QUAD,
  SR_CHANNELS_MAX
} sr_channels_t;

typedef void (*sr_event_cb)(void *arg, sr_event_t event, int command_id, int phrase_id);
typedef esp_err_t (*sr_fill_cb)(void *arg, void *out, size_t len, size_t *bytes_read, uint32_t timeout_ms);

esp_err_t lumo_sr_start(
  sr_fill_cb fill_cb, void *fill_cb_arg, sr_channels_t rx_chan, sr_mode_t mode, const char *input_format, const sr_cmd_t *sr_commands, size_t cmd_number,
  sr_event_cb cb, void *cb_arg
);
esp_err_t lumo_sr_stop(void);
esp_err_t lumo_sr_pause(void);
esp_err_t lumo_sr_resume(void);
esp_err_t lumo_sr_set_mode(sr_mode_t mode);

// Lumo: diagnose-tellers.
typedef struct {
  uint32_t feeds;          // audioblokken naar de AFE
  uint32_t fetches;        // blokken uit de AFE naar MultiNet
  uint32_t timeouts;       // MultiNet-vensters zonder commando
  uint32_t detections;     // herkende commando's
  uint32_t phrases;        // geladen zinnen
  uint32_t g2p_failed;     // zinnen zonder fonemen (niet geladen)
  float    last_volume_db; // volume van het laatste blok (dB)
  int16_t  out_peak;       // max |sample| van de AFE-uitvoer (wat MultiNet hoort)
  uint32_t vad_speech;     // blokken die de VAD als spraak ziet
  float    ringbuf_free;   // AFE-ringbuffer (> 0.5 = druk)
} lumo_sr_stats_t;
void lumo_sr_get_stats(lumo_sr_stats_t *out);
void lumo_sr_reset_peak(void);
// Detectiedrempel van MultiNet (0.0..0.9999). Lager = gevoeliger, ook voor
// verkeerde woorden. Geeft het resultaat van set_det_threshold terug.
int lumo_sr_set_threshold(float thr);
// Diagnose: per zin de fonemen van g2p + eventuele fouten van commands_update.
const char *lumo_sr_debug_text(void);

// static const sr_cmd_t sr_commands[] = {
//     {0, "Turn On the Light"},
//     {0, "Switch On the Light"},
//     {1, "Switch Off the Light"},
//     {1, "Turn Off the Light"},
//     {2, "Turn Red"},
//     {3, "Turn Green"},
//     {4, "Turn Blue"},
//     {5, "Customize Color"},
//     {6, "Sing a song"},
//     {7, "Play Music"},
//     {8, "Next Song"},
//     {9, "Pause Playing"},
// };

#ifdef __cplusplus
}
#endif

#endif  // CONFIG_IDF_TARGET_ESP32S3
