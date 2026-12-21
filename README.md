# Vulc

**Vulc** is a desk shiba: an expressive pair of eyes in a round AMOLED display, a voice he answers to, and an Android app. He is a personal, one-off build based on **[Lumo](https://github.com/Aymo/Lumo)** (GPL-3.0), which the rest of this page describes along with what was added.

- `src/` — firmware (ESP32-S3)
- `app/` — the Android app « Vulc »: photos, treasure hunt, settings, and the link that keeps him up to date (time, weather, calendar, mail, music) even when the app is closed

---

# Lumo

**Lightweight Universal Moji OS** — open-source firmware that turns a small ESP32-S3 AMOLED display into an expressive, emotional desk companion.

[![License: GPL v3](https://img.shields.io/badge/License-GPL_v3-blue.svg)](LICENSE)
[![Platform](https://img.shields.io/badge/platform-ESP32--S3-orange.svg)](https://www.espressif.com/en/products/socs/esp32-s3)
[![Hardware](https://img.shields.io/badge/hardware-Waveshare_AMOLED_1.75-green.svg)](https://www.waveshare.com/esp32-s3-touch-amoled-1.75.htm)

> ⚡ **[Flash it now in your browser →](https://aymo.github.io/Lumo/)**
> No installation. No toolchain. Just a USB cable and Chrome or Edge.

---

## What is Lumo?

Lumo is a configurable **expressive-eyes firmware** for round AMOLED displays on ESP32-S3 hardware. It's a tiny face engine: animated eyes that blink, look around, react to touch and motion, and express emotions through shape, color, and movement.

Use Lumo to build a desk companion, a face for your robot, an ambient mood display, an interactive art piece — whatever your maker brain comes up with.

Lumo is **GPL-3.0 licensed**. Use it, modify it, share it — just keep it open.

---

## ⚠️ Disclaimer

Lumo is an independent, community-driven open-source project written from scratch. It targets the **Waveshare ESP32-S3-Touch-AMOLED-1.75** development board — a publicly available component sold by Waveshare. Lumo is **not affiliated with, endorsed by, or derived from** any commercial desk robot product or its creators.

Any 3D-printed enclosure, character design, or accessory you use Lumo with is your own responsibility. Lumo is firmware, not a product.

---

## ✨ Features

**Expressive eyes engine**
- Seven emotions: neutral, happy, angry, surprised, sleepy, scared, love
- Smooth frame-rate-independent animations with blinking, shake, and look targets
- Natural idle behavior: random saccades, spontaneous blinks
- Shiba eye style: amber iris with soft highlights, a pupil and a glint that follow the gaze inside the eye, smiling ^ ^ eyes when happy (toggle with `pupil on` / `pupil off` on the serial console)
- Multiple eye styles (shiba, original capsule, heart) — easily extended
- Configurable screen orientation — mount Lumo in any direction

**Reactive interaction**
- Touch gestures: tap, double-tap, swipe, tap-spam detection
- Petting: keep a finger on the screen and stroke — the eyes follow your finger, Lumo gets happy, then heart-eyed
- Pickup detection via 6-axis IMU — Lumo gets startled when lifted (eyes only, no bark)
- Clap after calling his name: he barks (claps are ignored otherwise)
- Held upside down, he turns green
- Messages of the day: a short text under the eyes for a whole day, stored on the device (serial command `day 01/01 Bonne annee`); on December 24 and 25, a small Christmas tree with blinking lights; on January 1, « Bonne année ! »
- USB plug/unplug events trigger emotion changes
- Battery-aware mood — Lumo gets sleepy when low on power

**Voice commands** (on-device, offline — Espressif ESP-SR MultiNet)
- Call him **« Vulk »**: a thin ring in the eye color lights up around the screen and he stares at you; for 10 s he listens for one command:
  - **« Stick »** — three bones orbit his head for 5 s
  - **« Fromage »** — same, with three wedges of cheese
  - **« Câlin »** — an avalanche of hearts for 5 s
  - **« Balade »** (or « promenade ») — a shiba walks along a path for 8 s
  - **« Assis »** — he sits down and waits; tap the screen to give him a treat, swipe to stop
  - **« Pipi »** — he really needs to go, but the bathroom is taken
  - **« Photos »**, **« Quelle heure »** / « heure », **« Météo »** — open that screen
- Commands without « Vulk » first are ignored. The model is English: French words are listed as several English-like spellings in `src/voice.cpp` — add your own variants there
- Serial commands: `voice` (status), `phon` (phonemes per phrase), `walk`, `pipi`, `sit`, `cheese`, `rec` (3 s raw mic dump)

**Swipe carousel** — Photos | Eyes | Clock | Weather, in a loop: swipe left or right to move between them. Every screen returns to the eyes after 10 s without interaction.

**Clock** (swipe left from the eyes, or press the right-hand BOOT button)
- Large time, localized day and date, and a 60-dot seconds ring in the eye color
- Swipe right, tap or press the button to go back to the eyes

**Weather** (swipe left from the clock — comes from the phone app)
- Weather icon, current temperature and today's min / max for your phone's location
- Refreshed every 30 min; shown greyed out as "offline" when the data is more than 3 h old

**Photos** (swipe right from the eyes)
- Shows your own photos full screen; swipe up / down for the next / previous one, in a loop
- Photos are not stored in git: prepare each one with `tools/make_photo.ps1` (square crop, 466×466 JPEG into `data/photos/`), then send them with `pio run -t uploadfs`

**On-device menus** (swipe down from the top edge of the screen; swipe up to close)
- **Status** — battery percentage, voltage, charging state
- **Volume** — live preview, persisted across reboots
- **Eye color** — HSV color ring
- **Settings** — language, screen orientation, date and time

**Audio**
- Reaction sounds played through the onboard speaker
- Volume persisted across reboots
- Live clap-triggered reactions

**Power & persistence**
- Deep-sleep after idle, wake on touch
- AMOLED care: dims after 2 min without interaction, every screen falls back to the eyes after 10 s, and the eyes' resting position slowly shifts a few pixels every 3 min
- Settings stored in NVS (volume, color, language, orientation)
- RTC keeps time through power cycles

**Multilingual**
- 🇫🇷 French (default) · 🇬🇧 English · 🇳🇱 Dutch · 🇪🇸 Spanish
- Switchable from the on-device Settings menu — no reflash required
- More languages welcome via PR

---

## 🔧 Hardware

| Board | Status |
|---|---|
| [Waveshare ESP32-S3-Touch-AMOLED-1.75](https://www.waveshare.com/esp32-s3-touch-amoled-1.75.htm) | ✅ Fully supported |
| [Waveshare ESP32-S3-Touch-AMOLED-1.75C](https://www.waveshare.com/esp32-s3-touch-amoled-1.75c.htm) *(aluminum case variant)* | ✅ Fully supported |
| Other Waveshare AMOLED boards | 🛠️ Planned |

The target board features a 466×466 round AMOLED, capacitive touch, 6-axis IMU, dual microphones, speaker, RTC, and the AXP2101 power management IC. It runs an ESP32-S3 with 8 MB PSRAM and 16 MB flash — plenty of room for Lumo and your own extensions.

---

## 🚀 Flash it (for users)

The easiest way to install Lumo:

1. Open **[aymo.github.io/Lumo](https://aymo.github.io/Lumo/)** in **Chrome**, **Edge**, or **Opera** on a desktop
2. Plug your board into your computer with a USB-C data cable
3. Click **Install Lumo** → select your board's serial port → click **Install**
4. Done. Lumo starts running.

> Web Serial isn't supported in Firefox or Safari, or on mobile browsers. You need a desktop Chromium-based browser.

Prefer command-line flashing? Grab the `.bin` from [Releases](../../releases) and use `esptool.py`:

```bash
esptool.py --chip esp32s3 --port COMx write_flash 0x0 lumo-v0.1.0.bin
```

---

## 🛠️ Build it (for developers)

Lumo is built with [PlatformIO](https://platformio.org/) on the [pioarduino](https://github.com/pioarduino/platform-espressif32) fork — required for Arduino-ESP32 v3.x, which the CO5300 display driver depends on.

```bash
git clone https://github.com/Aymo/Lumo.git
cd Lumo

# Build & flash
pio run -t upload

# Once: speech model (ESP-SR, ~4 MB) into its own partition
pio run -t uploadmodel

# Optional: your photos (data/photos/) into the file system
pio run -t uploadfs

# Monitor serial output
pio device monitor --baud 115200
```

**Windows-specific notes:**
- Run PlatformIO commands from **PowerShell** (not Git Bash). The pioarduino installer refuses MSYS environments.
- The build uses `core_dir = D:/p` in `platformio.ini` to work around Windows's MAX_PATH limit. Adjust to your setup if needed.

---

## ⚙️ Configuration

Most behavior is tweakable without recompiling — through the on-device menus or by editing constants in `src/` before building.

| Setting | Where | Default |
|---|---|---|
| Eye color | Eye color menu | Orange |
| Volume | Volume menu | 85% |
| Language | Settings menu | French |
| Screen orientation | Settings menu | 90° |
| Date and time | Settings menu | RTC-backed |
| Idle-to-sleep timeout (battery) | `src/main.cpp` | 5 min |
| Dim after idle / menu back to eyes | `src/main.cpp` | 2 min / 1 min |
| Eye style (shiba / original) | Serial console: `pupil on` / `pupil off` | Shiba |
| Clap detection threshold | `src/audio.cpp` | 8000 |
| Voice command words | `src/voice.cpp` | see Voice commands |
| Listening time after « Vulk » | `src/main.cpp` | 10 s |

Adding new languages, emotions, or eye styles is straightforward — see the structure of `src/lang/`, `src/emotion.cpp`, and `src/eye_engine.cpp` respectively.

---

## 🗺️ Roadmap

**Working today**
- ✅ Eye rendering engine with 7 emotions and 2 eye styles
- ✅ Touch, tap-spam, pickup, USB events
- ✅ Clap detection via onboard mics
- ✅ Offline voice commands (« Vulk » + Stick, Câlin, Balade, Photos, Heure, Météo)
- ✅ Audio reactions through onboard speaker
- ✅ On-device menus (status, volume, eye color, settings)
- ✅ Configurable orientation, language, date and time
- ✅ Deep-sleep with touch wake
- ✅ Multilingual (FR/EN/NL/ES)
- ✅ Clock screen, petting, shiba eyes, AMOLED burn-in protection

**Planned**
- Tilt-to-look using the gyroscope
- OTA firmware updates
- Web-based configuration portal
- Support for additional Waveshare AMOLED boards
- Optional AI personality layer

---

## 🤝 Contributing

Pull requests, issues, and ideas are welcome. Some easy ways to help:

- **Add a language** — see `src/lang/` for the existing French, English, Dutch, and Spanish files
- **Add a new emotion** — see how the seven existing ones are defined in `src/emotion.cpp`
- **Add a new eye style** — see the capsule and heart implementations in `src/eye_engine.cpp`
- **Share your build** — post a photo or video in [Discussions](../../discussions)
- **File a bug** — use the [issue tracker](../../issues)

For larger changes, please open a discussion or issue first so we can talk through the approach.

---

## 📜 License

Lumo is licensed under the **GNU General Public License v3.0**. See [`LICENSE`](LICENSE) for the full text.

In short: you may use, study, modify, and distribute Lumo freely. If you distribute a modified version, your modifications must also be open-source under GPL-3.0. This keeps Lumo, and everything built on it, open for everyone.

---

## 🙏 Credits

Lumo stands on the shoulders of:

- [**Waveshare**](https://www.waveshare.com/) — for the ESP32-S3-Touch-AMOLED-1.75 hardware and reference drivers
- [**Arduino_GFX**](https://github.com/moononournation/Arduino_GFX) by moononournation — graphics library
- [**SensorLib**](https://github.com/lewisxhe/SensorLib) and [**XPowersLib**](https://github.com/lewisxhe/XPowersLib) by lewisxhe — IMU and power management
- [**Espressif**](https://www.espressif.com/) — for the ESP32-S3 chip and the IDF, and [ESP-SR](https://github.com/espressif/esp-sr) (speech recognition; `src/lumo_sr.c` is adapted from Arduino-ESP32's `esp32-hal-sr`)
- [**pioarduino**](https://github.com/pioarduino/platform-espressif32) — PlatformIO platform fork supporting Arduino-ESP32 v3.x
- [**RoboEyes**](https://github.com/FluxGarage/RoboEyes) by FluxGarage — conceptual inspiration for the emotion-driven eye system
- [**ESP Web Tools**](https://esphome.github.io/esp-web-tools/) — browser-based flashing
- The ES8311 codec driver included in `lib/es8311/` is derived from Waveshare and Espressif example code
- Weather data: [Open-Meteo.com](https://open-meteo.com/) (CC BY 4.0, free for non-commercial use)
- Location from IP: [ip-api.com](https://ip-api.com/) (free for non-commercial use)
- Bark sound: [barking-dog-2](https://freesound.org/s/553189/) by nachtmahrTV on Freesound (CC0), trimmed to 1 s in `assets/bark.wav`

Lumo was developed with assistance from [Claude Code](https://www.anthropic.com/claude-code).

---

<sub>**Lumo** — *Lightweight Universal Moji OS* · Built with care for the maker community.</sub>