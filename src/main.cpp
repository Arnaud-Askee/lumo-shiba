// Lumo - hoofdloop met emotie + menu-UI.
// Mode-switching:
//   - Swipe omlaag vanaf de bovenrand in EYES -> MENU (4 knoppen) (#5)
//   - Swipe links in EYES of BOOT-knop (GPIO0) -> CLOCK (#6)
//   - Elk module valt na 10 s zonder interactie terug naar EYES (home)
//   - Carrousel (in een lus): PHOTO | EYES | CLOCK | WEATHER | AGENDA | PHOTO ...
//     (#21, #23)
//     Swipe links
//     = module rechts ervan, swipe rechts = module links ervan (#19).
//     In PHOTO: swipe omhoog/omlaag = volgende/vorige foto (in een lus).
//   - Tap op knop in MENU -> BATTERY / VOLUME / COLOR / SETTINGS
//   - Tap of swipe rechts in sub-scherm -> terug naar MENU
//   - Swipe omhoog of rechts in MENU -> terug naar EYES

#include <Arduino.h>
#include <Preferences.h>
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <string.h>

#include <esp_sleep.h>
#include <sys/time.h>
#include <time.h>

#include "audio.h"
#include "clock_rtc.h"
#include "days.h"
#include "scenes.h"
#include "emotion.h"
#include "eye_engine.h"
#include "i18n.h"
#include "imu.h"
#include "weather.h"
#include "pin_config.h"
#include "photos.h"
#include "power.h"
#include "settings.h"
#include "touch.h"
#include "voice.h"
#include "lumo_sr.h"
#include "ble.h"
#include "phone.h"
#include <ArduinoJson.h>

// Display-rotatie leeft in settings.orientation() (NVS-persistent, default 1)
// en wordt via applyOrientation() op zowel canvas als touch toegepast.
static constexpr uint32_t SCARED_DURATION_MS       = 3500;
static constexpr uint32_t HAPPY_DURATION_MS     = 2500;
static constexpr uint32_t SURPRISED_DURATION_MS = 2000;
static constexpr uint32_t ANGRY_DURATION_MS     = 3000;
static constexpr uint32_t LOVE_DURATION_MS      = 2000;

static constexpr uint8_t  BATTERY_LOW_PERCENT   = 20;

// QSPI-klok van het CO5300-scherm (bibliotheek-default: 40 MHz). Zie #18.
#ifndef DISPLAY_QSPI_HZ
#define DISPLAY_QSPI_HZ 80000000
#endif

// Deep-sleep: na N seconden zonder interactie en zonder USB-voeding valt
// Lumo in diepe slaap. Wakker worden via TP_INT (touch).
static constexpr uint32_t SLEEP_TIMEOUT_MS      = 5 * 60 * 1000;   // 5 min
static uint32_t g_last_interaction_ms = 0;

// Tap-spam detectie: 4 interacties binnen 1.5 sec = boos.
static constexpr uint8_t  TAP_SPAM_THRESHOLD    = 4;
static constexpr uint32_t TAP_SPAM_WINDOW_MS    = 1500;

// Menu openen: swipe omlaag die begint binnen deze afstand van de bovenrand (#5).
static constexpr int16_t  MENU_SWIPE_TOP_PX     = 110;

// Aaien (#7): vinger > PET_HOLD_MS op het scherm = aaien; de ogen volgen de
// vinger. Afgelegde weg tijdens het aaien bepaalt de emotie.
static constexpr uint32_t PET_HOLD_MS           = 350;
static constexpr float    PET_HAPPY_PX          = 250.0f;
static constexpr float    PET_LOVE_PX           = 1200.0f;
static constexpr uint32_t PET_EMOTION_MS        = 2500;   // na loslaten nog zo lang
static constexpr float    PET_LOOK_RANGE        = 0.7f;

// Rechterknop = BOOT (GPIO0, strapping pin: alleen als input met pull-up) (#6).
static constexpr uint8_t  BOOT_BUTTON_PIN       = 0;
static constexpr uint32_t BUTTON_DEBOUNCE_MS    = 30;

// AMOLED-bescherming (#14).
static constexpr uint8_t  BRIGHTNESS_DIM        = 40;
static constexpr uint32_t DIM_AFTER_MS          = 2 * 60 * 1000;   // dimmen na 2 min idle
static constexpr uint32_t MODULE_IDLE_RETURN_MS = 10 * 1000;       // elk module -> ogen na 10 s
static constexpr uint32_t PIXEL_SHIFT_EVERY_MS  = 3 * 60 * 1000;   // rustpositie verschuiven
static constexpr int16_t  PIXEL_SHIFT_MAX_PX    = 6;

static Arduino_DataBus* bus = new Arduino_ESP32QSPI(
    LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);

static Arduino_CO5300* panel = new Arduino_CO5300(
    bus, LCD_RESET, 0, LCD_WIDTH, LCD_HEIGHT, 6, 0, 0, 0);

static Arduino_Canvas* gfx = new Arduino_Canvas(LCD_WIDTH, LCD_HEIGHT, panel);

static EyeEngine         eyes(gfx);
static EmotionController emotions(eyes);
static Imu               imu;

// --- App mode -------------------------------------------------------------

enum class AppMode : uint8_t {
  EYES,
  MENU,
  BATTERY,
  VOLUME,
  COLOR,
  SETTINGS,
  TIME,
  LANGUAGE,
  ORIENTATION,
  CLOCK,        // grote klok + datum + seconde-ring (#6)
  PHOTO,        // foto's uit LittleFS, verticaal swipen (#19)
  WEATHER,      // weer van de telefoon (#21)
  WALK,         // spraak "balade": shiba wandelt over een pad (#26)
  AGENDA,       // afspraken + mails van de telefoon (#23)
  MEDIA,        // muziek op de telefoon: hoes, titel, artiest (#28)
  SCREAM,       // spraak "chouchoute": shiba-kop zoals de emoji 😱 (#29)
  PIPI,         // spraak "pipi": shiba houdt het op voor de wc (#42)
  SCENE,        // scenes van #48, welke staat in g_scene
  SIT,          // spraak "assis": zit en wacht op snoepjes (#43)
  SICK,         // ondersteboven gehouden: misselijke kop (#41)
};

static AppMode g_mode = AppMode::EYES;
static uint32_t g_look_up_until_ms = 0;  // nieuwe mail: naar boven kijken tot dan (#23)
static bool modeIsCarousel();

// --- Menu layout ----------------------------------------------------------

enum class Icon : uint8_t {
  BATTERY, VOLUME, COLOR, TIME, SETTINGS, LANGUAGE, ORIENTATION
};

struct MenuButton {
  int16_t  cx, cy;         // centrum van de hele knop (icon + label)
  int16_t  w,  h;          // hitbox voor tap-detectie
  uint16_t accent_color;   // kleur van het icoon
  Icon     icon;
  i18n::T  label_key;      // vertaling-key voor het label
  AppMode  target;
};

// 4 knoppen in de hoeken van het ronde scherm.
// Inscribed circle heeft radius 233; corner-knoppen op radius ~160 van midden
// liggen comfortabel binnen de zichtbare ronde area.
static const MenuButton MENU_BUTTONS[4] = {
  { 120, 130, 130, 110, 0x07E0, Icon::BATTERY,  i18n::T::MENU_BATTERY,  AppMode::BATTERY  },
  { 346, 130, 130, 110, 0x07FF, Icon::VOLUME,   i18n::T::MENU_VOLUME,   AppMode::VOLUME   },
  { 120, 330, 130, 110, 0xFD20, Icon::COLOR,    i18n::T::MENU_COLOR,    AppMode::COLOR    },
  { 346, 330, 130, 110, 0xC618, Icon::SETTINGS, i18n::T::MENU_SETTINGS, AppMode::SETTINGS },
};

// Instellingen-submenu: 2 tegels boven, 1 onder in het midden.
static const MenuButton SETTINGS_BUTTONS[3] = {
  { 120, 130, 130, 110, 0xFFE0, Icon::TIME,        i18n::T::MENU_TIME,        AppMode::TIME        },
  { 346, 130, 130, 110, 0x07FF, Icon::LANGUAGE,    i18n::T::MENU_LANGUAGE,    AppMode::LANGUAGE    },
  { 233, 345, 150, 110, 0xFD20, Icon::ORIENTATION, i18n::T::MENU_ORIENTATION, AppMode::ORIENTATION },
};

static bool pointInButton(const TouchPoint& p, const MenuButton& b) {
  if (!p.valid) return false;
  const int16_t hx = b.w / 2;
  const int16_t hy = b.h / 2;
  return p.x >= b.cx - hx && p.x <= b.cx + hx &&
         p.y >= b.cy - hy && p.y <= b.cy + hy;
}

// --- Emotion timeouts -----------------------------------------------------

// Start + duur i.p.v. een absolute deadline: `now - start >= duur` blijft
// correct wanneer millis() na ~49,7 dagen overloopt.
static uint32_t g_emotion_start_ms    = 0;
static uint32_t g_emotion_duration_ms = 0;

// Aaien (#7): actief zolang de vinger lang genoeg ligt. g_suppress_touch_event
// slikt het swipe-event dat het loslaten na een aai-emotie kan opleveren.
static bool g_petting              = false;

static bool g_suppress_touch_event = false;

// Forward declaration (definitie staat verderop in het bestand).
static void drawCenteredText(const char* text, int16_t cy, uint8_t text_size, uint16_t color);

static void triggerEmotion(Emotion e, uint32_t duration_ms, float rate) {
  emotions.setEmotion(e, rate);
  g_emotion_start_ms    = millis();
  g_emotion_duration_ms = duration_ms;
  g_last_interaction_ms = millis();   // elke emotie-trigger telt als activiteit
}

static void noteInteraction() { g_last_interaction_ms = millis(); }

// Klok-scherm openen (valt zoals elk module na MODULE_IDLE_RETURN_MS
// zonder interactie terug naar het gezicht).
static void openClock() {
  g_mode = AppMode::CLOCK;
}

// Index van de getoonde foto in het PHOTO-scherm (#19).
static size_t g_photo_index = 0;

// Schatten (#41). Wat de telefoon als gevonden kan noteren. 0..10 = de spraakcommando's
// (voice::Command); de momenten van de dag leidt de telefoon zelf af.
enum Treasure : uint8_t {
  T_CARESS = 20, T_PICKUP, T_CLAP, T_TICKLE, T_WAKE, T_UPSIDE, T_TREAT, T_MUSIC, T_BOOP, T_SPIN,
  T_PEEK = 40,   // 30..33 zijn de momenten
};
static void treasure(uint8_t id);

// Foto-uploads via de app: teller en resultaat van de laatste (in INFO).
static uint32_t g_photo_up_n  = 0;
static bool     g_photo_up_ok = false;

// Laatst gelezen AXP2101-status. Wordt elke 1.5 s ververst door
// tickPowerEvents(); loop() en het batterij-scherm lezen deze cache i.p.v.
// per frame 4 I2C-transacties te doen op de met touch/IMU gedeelde bus.
static PowerStatus g_power{};

// Scherm uit via de linkerknop (#22). Aan met nog een klik of "Vulk".
static bool    g_screen_off = false;
static uint8_t g_applied_brightness = 0;   // 0 = opnieuw toepassen

static void goToDeepSleep() {
  Serial.println("[sleep] naar diepe slaap; wake op touch (GPIO11)");

  // Korte "Zzz" feedback.
  gfx->fillScreen(0x0000);
  drawCenteredText(i18n::t(i18n::T::SLEEP_ZZZ), LCD_HEIGHT / 2, 6, 0x4208);
  gfx->flush();
  delay(1200);

  // Scherm en speaker-amp uit.
  panel->displayOff();
  digitalWrite(PA_EN, LOW);

  // Flush eventuele nog-te-persisten settings naar NVS voor we slapen.
  settings.tick(0xFFFFFFFF);   // forceer direct schrijven

  // Wake op TP_INT (active-low bij aanraking).
  esp_sleep_enable_ext0_wakeup((gpio_num_t)TP_INT, 0);
  esp_deep_sleep_start();
  // komt hier nooit terug -- wake = reboot via setup()
}

// --- Render helpers -------------------------------------------------------

static void drawCenteredText(const char* text, int16_t cy, uint8_t text_size,
                             uint16_t color) {
  // Arduino_GFX default font: 6x8 px per char at size 1.
  const int16_t char_w = 6 * text_size;
  const int16_t char_h = 8 * text_size;
  const int16_t text_w = (int16_t)strlen(text) * char_w;
  gfx->setTextSize(text_size);
  gfx->setTextColor(color);
  gfx->setCursor(LCD_WIDTH / 2 - text_w / 2, cy - char_h / 2);
  gfx->print(text);
}

// Kleur op basis van niveau: rood <20%, geel <50%, groen anders.
static uint16_t batteryColor(uint8_t percent) {
  if (percent < 20) return 0xF800;
  if (percent < 50) return 0xFFE0;
  return 0x07E0;
}

// Menu-icoon: gevuld naar de echte lading (#37); leeg zolang die onbekend is.
static void drawBatteryIcon(int16_t cx, int16_t cy) {
  const int16_t bw = 56, bh = 28;
  // Omtrek (witte rand)
  gfx->drawRoundRect(cx - bw / 2, cy - bh / 2, bw, bh, 4, 0xFFFF);
  gfx->drawRoundRect(cx - bw / 2 + 1, cy - bh / 2 + 1, bw - 2, bh - 2, 3, 0xFFFF);
  // Pluscap rechts
  gfx->fillRect(cx + bw / 2, cy - 6, 4, 12, 0xFFFF);
  if (!g_power.valid) return;
  const int16_t inner_w = bw - 8;
  const int16_t pct     = g_power.percent > 100 ? 100 : g_power.percent;
  int16_t fill_w = inner_w * pct / 100;
  if (fill_w < 3) fill_w = 3;   // bijna leeg: een rood streepje blijft zichtbaar
  gfx->fillRect(cx - bw / 2 + 4, cy - bh / 2 + 4, fill_w, bh - 8,
                batteryColor(g_power.percent));
}

static void drawVolumeIcon(int16_t cx, int16_t cy, uint16_t color) {
  // Modern speaker met afgeronde body + schone trapezium-cone
  // Body (kleiner rechterblokje achter de cone)
  gfx->fillRoundRect(cx - 22, cy - 5, 8, 10, 2, color);
  // Cone als trapezium, linker-smaller, rechts breder
  gfx->fillTriangle(cx - 14, cy - 5, cx + 3, cy - 15, cx + 3, cy + 15, color);
  gfx->fillTriangle(cx - 14, cy - 5, cx - 14, cy + 5, cx + 3, cy + 15, color);

  // Drie geluidsgolf-chevrons met oplopende grootte (modern "volume"-look).
  gfx->fillTriangle(cx + 7,  cy - 5,  cx + 10, cy, cx + 7,  cy + 5,  color);
  gfx->fillTriangle(cx + 13, cy - 9,  cx + 17, cy, cx + 13, cy + 9,  color);
  gfx->fillTriangle(cx + 19, cy - 13, cx + 24, cy, cx + 19, cy + 13, color);
}

static void drawColorIcon(int16_t cx, int16_t cy, uint16_t /*unused*/) {
  // Drie overlappende cirkels in R, G, B -- klassiek RGB-wiel.
  const int16_t r = 14;
  gfx->fillCircle(cx,      cy - 8, r, 0xF800); // R boven
  gfx->fillCircle(cx - 12, cy + 6, r, 0x07E0); // G linksonder
  gfx->fillCircle(cx + 12, cy + 6, r, 0x001F); // B rechtsonder
}

static void drawClockIcon(int16_t cx, int16_t cy, uint16_t color) {
  const int16_t r = 22;
  gfx->drawCircle(cx, cy, r,     color);
  gfx->drawCircle(cx, cy, r - 1, color);
  // Klokuurpunten (12 / 3 / 6 / 9)
  gfx->fillRect(cx - 1, cy - r + 1,  2, 4, color);
  gfx->fillRect(cx - 1, cy + r - 5,  2, 4, color);
  gfx->fillRect(cx - r + 1, cy - 1,  4, 2, color);
  gfx->fillRect(cx + r - 5, cy - 1,  4, 2, color);
  // Wijzers (ca 10:10)
  gfx->drawLine(cx, cy, cx - 9, cy - 6, color);  // min
  gfx->drawLine(cx, cy, cx, cy - 10, color);     // uur
}

static void drawSettingsIcon(int16_t cx, int16_t cy, uint16_t color) {
  // Tandwiel-achtig: body-cirkel met 8 bolletjes als tanden, gat in het midden.
  constexpr float R_tooth = 22.0f;
  for (int i = 0; i < 8; i++) {
    const float angle = i * (PI / 4.0f);
    const int16_t tx = cx + (int16_t)lroundf(cosf(angle) * R_tooth);
    const int16_t ty = cy + (int16_t)lroundf(sinf(angle) * R_tooth);
    gfx->fillCircle(tx, ty, 4, color);
  }
  gfx->fillCircle(cx, cy, 16, color);
  gfx->fillCircle(cx, cy,  6, 0x0000);
}

static void drawLanguageIcon(int16_t cx, int16_t cy, uint16_t color) {
  // Globe: dubbele cirkel + meridiaan/equator + twee breedtegraden.
  const int16_t r = 22;
  gfx->drawCircle(cx, cy, r,     color);
  gfx->drawCircle(cx, cy, r - 1, color);
  gfx->drawLine(cx, cy - r, cx, cy + r, color);
  gfx->drawLine(cx - r, cy, cx + r, cy, color);
  gfx->drawLine(cx - r + 5, cy - 10, cx + r - 5, cy - 10, color);
  gfx->drawLine(cx - r + 5, cy + 10, cx + r - 5, cy + 10, color);
}

static void drawOrientationIcon(int16_t cx, int16_t cy, uint16_t color) {
  // Stilistisch "scherm" (staand rechthoekje met puntje bovenaan) + een
  // gebogen pijlspoor eromheen dat rotatie suggereert.
  gfx->drawRoundRect(cx - 13, cy - 18, 26, 36, 4, color);
  gfx->drawRoundRect(cx - 12, cy - 17, 24, 34, 3, color);
  gfx->fillCircle(cx, cy - 12, 2, color);

  // Kwart-arc rechtsonder (= rotatie-indicator) als rij kleine puntjes.
  for (int deg = -20; deg <= 80; deg += 10) {
    const float a = deg * PI / 180.0f;
    const int16_t x = cx + (int16_t)lroundf(cosf(a) * 26.0f);
    const int16_t y = cy + (int16_t)lroundf(sinf(a) * 26.0f);
    gfx->fillCircle(x, y, 2, color);
  }
  // Pijlpunt aan het einde van de arc (onder-rechts).
  gfx->fillTriangle(cx + 5, cy + 26, cx + 12, cy + 21, cx + 12, cy + 30, color);
}

static void drawIcon(Icon icon, int16_t cx, int16_t cy, uint16_t color) {
  switch (icon) {
    case Icon::BATTERY:     drawBatteryIcon(cx, cy);            break;
    case Icon::VOLUME:      drawVolumeIcon(cx, cy, color);      break;
    case Icon::COLOR:       drawColorIcon(cx, cy, color);       break;
    case Icon::TIME:        drawClockIcon(cx, cy, color);       break;
    case Icon::SETTINGS:    drawSettingsIcon(cx, cy, color);    break;
    case Icon::LANGUAGE:    drawLanguageIcon(cx, cy, color);    break;
    case Icon::ORIENTATION: drawOrientationIcon(cx, cy, color); break;
  }
}

static void drawButtonLabel(const char* text, int16_t cx, int16_t cy) {
  const int16_t char_w = 12;   // size 2
  const int16_t text_w = (int16_t)strlen(text) * char_w;
  gfx->setTextSize(2);
  gfx->setTextColor(0xFFFF);
  gfx->setCursor(cx - text_w / 2, cy);
  gfx->print(text);
}

static void renderMenu() {
  gfx->fillScreen(0x0000);

  // Iedere hoek-knop: icoon bovenin, label eronder.
  for (const auto& b : MENU_BUTTONS) {
    const int16_t icon_cy  = b.cy - 18;
    const int16_t label_cy = b.cy + 28;
    drawIcon(b.icon, b.cx, icon_cy, b.accent_color);
    drawButtonLabel(i18n::t(b.label_key), b.cx, label_cy);
  }

  // Duidelijke terug-hint in het midden-onder.
  gfx->setTextSize(2);
  gfx->setTextColor(0x8410);   // gedempt grijs
  const char* hint = i18n::t(i18n::T::HINT_SWIPE_BACK);
  const int16_t hw = (int16_t)strlen(hint) * 12;
  gfx->setCursor(LCD_WIDTH / 2 - hw / 2, 222);
  gfx->print(hint);
}

static void renderSettings() {
  gfx->fillScreen(0x0000);
  for (const auto& b : SETTINGS_BUTTONS) {
    const int16_t icon_cy  = b.cy - 18;
    const int16_t label_cy = b.cy + 28;
    drawIcon(b.icon, b.cx, icon_cy, b.accent_color);
    drawButtonLabel(i18n::t(b.label_key), b.cx, label_cy);
  }

  // Titel + terug-hint in de vrije band tussen de twee rijen tegels.
  drawCenteredText(i18n::t(i18n::T::TITLE_SETTINGS), 212, 3, 0xFFFF);
  drawCenteredText(i18n::t(i18n::T::HINT_SWIPE_BACK), 254, 2, 0x8410);
}

// --- Language picker -----------------------------------------------------

// Verticale lijst van tegels, één per geregistreerde taal. Iedere tegel toont
// de menselijke naam van de taal (i18n::name). De actieve taal krijgt een
// lichtere achtergrond + accent-rand. Tap selecteert + persisten.
static constexpr int16_t LANG_TILE_W        = 280;
static constexpr int16_t LANG_TILE_H        = 56;   // 4 talen passen binnen de cirkel
static constexpr int16_t LANG_TILE_CX       = LCD_WIDTH / 2;
static constexpr int16_t LANG_TILE_CY_TOP   = 130;
static constexpr int16_t LANG_TILE_CY_STEP  = 75;

static void renderLanguageScreen() {
  gfx->fillScreen(0x0000);
  drawCenteredText(i18n::t(i18n::T::TITLE_LANGUAGE), 60, 3, 0xFFFF);

  const uint8_t cur_idx = static_cast<uint8_t>(i18n::current());

  for (uint8_t i = 0; i < i18n::LANG_COUNT; i++) {
    const int16_t cy = LANG_TILE_CY_TOP + i * LANG_TILE_CY_STEP;
    const bool    active = (cur_idx == i);

    const uint16_t bg     = active ? 0x2104 : 0x0000;   // donker blauwgrijs
    const uint16_t fg     = active ? 0x07FF : 0xFFFF;   // cyan voor actief
    const uint16_t border = active ? 0x07FF : 0x4208;

    const int16_t x = LANG_TILE_CX - LANG_TILE_W / 2;
    const int16_t y = cy            - LANG_TILE_H / 2;

    gfx->fillRoundRect(x, y, LANG_TILE_W, LANG_TILE_H, 10, bg);
    gfx->drawRoundRect(x, y, LANG_TILE_W, LANG_TILE_H, 10, border);
    drawCenteredText(i18n::name(static_cast<i18n::Lang>(i)), cy, 3, fg);
  }

  drawCenteredText(i18n::t(i18n::T::HINT_SWIPE_BACK), 425, 2, 0x8410);
}

static bool handleLanguageTap(const TouchPoint& p) {
  if (!p.valid) return false;
  for (uint8_t i = 0; i < i18n::LANG_COUNT; i++) {
    const int16_t cy = LANG_TILE_CY_TOP + i * LANG_TILE_CY_STEP;
    const int16_t x0 = LANG_TILE_CX - LANG_TILE_W / 2;
    const int16_t y0 = cy            - LANG_TILE_H / 2;
    if (p.x >= x0 && p.x <= x0 + LANG_TILE_W &&
        p.y >= y0 && p.y <= y0 + LANG_TILE_H) {
      i18n::setLanguage(static_cast<i18n::Lang>(i));
      settings.setLanguage(i);
      Serial.printf("[lang] -> %s\n", i18n::code(static_cast<i18n::Lang>(i)));
      return true;
    }
  }
  return false;
}

// --- Orientation picker --------------------------------------------------

// Past een rotatie (0..3) toe op zowel de canvas als de touch-mapping.
// Touch-coords volgen de canvas zodat hitboxen ook na rotatie kloppen.
static void applyOrientation(uint8_t rot) {
  rot &= 0x03;
  gfx->setRotation(rot);
  touch.setRotation(rot);
}

// 4 tegels in een 2x2 grid, labels 0 / 90 / 180 / 270.
// Actieve rotatie = gemarkeerd met accent-rand en cyan tekst.
static constexpr int16_t ROT_TILE_W  = 140;
static constexpr int16_t ROT_TILE_H  = 100;
static constexpr int16_t ROT_COL_L   = 153;
static constexpr int16_t ROT_COL_R   = 313;
static constexpr int16_t ROT_ROW_T   = 190;
static constexpr int16_t ROT_ROW_B   = 320;

static const char* const ROT_LABELS[4] = { "0", "90", "180", "270" };

static void rotTileCenter(uint8_t rot, int16_t& cx, int16_t& cy) {
  cx = (rot == 0 || rot == 2) ? ROT_COL_L : ROT_COL_R;
  cy = (rot == 0 || rot == 1) ? ROT_ROW_T : ROT_ROW_B;
}

static void renderOrientationScreen() {
  gfx->fillScreen(0x0000);
  drawCenteredText(i18n::t(i18n::T::TITLE_ORIENTATION), 60, 3, 0xFFFF);

  const uint8_t cur = settings.orientation() & 0x03;

  for (uint8_t r = 0; r < 4; r++) {
    int16_t cx, cy;
    rotTileCenter(r, cx, cy);
    const bool active = (r == cur);

    const uint16_t bg     = active ? 0x2104 : 0x0000;
    const uint16_t fg     = active ? 0x07FF : 0xFFFF;
    const uint16_t border = active ? 0x07FF : 0x4208;

    const int16_t x = cx - ROT_TILE_W / 2;
    const int16_t y = cy - ROT_TILE_H / 2;
    gfx->fillRoundRect(x, y, ROT_TILE_W, ROT_TILE_H, 10, bg);
    gfx->drawRoundRect(x, y, ROT_TILE_W, ROT_TILE_H, 10, border);
    drawCenteredText(ROT_LABELS[r], cy, 5, fg);
  }

  drawCenteredText(i18n::t(i18n::T::HINT_SWIPE_BACK), 425, 2, 0x8410);
}

static bool handleOrientationTap(const TouchPoint& p) {
  if (!p.valid) return false;
  for (uint8_t r = 0; r < 4; r++) {
    int16_t cx, cy;
    rotTileCenter(r, cx, cy);
    const int16_t x0 = cx - ROT_TILE_W / 2;
    const int16_t y0 = cy - ROT_TILE_H / 2;
    if (p.x >= x0 && p.x <= x0 + ROT_TILE_W &&
        p.y >= y0 && p.y <= y0 + ROT_TILE_H) {
      settings.setOrientation(r);
      applyOrientation(r);
      Serial.printf("[orientation] -> %u\n", r);
      return true;
    }
  }
  return false;
}

// --- Battery screen -------------------------------------------------------

static void renderBattery() {
  gfx->fillScreen(0x0000);

  const PowerStatus& s = g_power;

  drawCenteredText(i18n::t(i18n::T::TITLE_BATTERY), 75, 3, 0xFFFF);

  // Grote batterij-icoon + vulling.
  const int16_t bw = 220, bh = 110;
  const int16_t bx = LCD_WIDTH / 2 - bw / 2;
  const int16_t by = 150;
  gfx->drawRoundRect(bx, by, bw, bh, 10, 0xFFFF);
  gfx->drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 9, 0xFFFF);
  gfx->fillRect(bx + bw, by + bh / 2 - 14, 8, 28, 0xFFFF);

  if (s.valid) {
    const uint16_t fill_color = batteryColor(s.percent);
    const int16_t inner_w = bw - 16;
    const int16_t fill_w  = (int16_t)((uint32_t)inner_w * s.percent / 100);
    if (fill_w > 0) {
      gfx->fillRoundRect(bx + 8, by + 8, fill_w, bh - 16, 6, fill_color);
    }

    // Percentage in het midden van de batterij
    char buf[8];
    snprintf(buf, sizeof(buf), "%u%%", s.percent);
    drawCenteredText(buf, by + bh / 2, 4, 0xFFFF);

    // Voltage en charging status onderin
    char line[48];
    if (s.is_charging) {
      snprintf(line, sizeof(line), "%.2fV (%s)",
               s.voltage_mv / 1000.0f, i18n::t(i18n::T::STATUS_CHARGING));
    } else if (s.vbus_present) {
      snprintf(line, sizeof(line), "%.2fV (%s)",
               s.voltage_mv / 1000.0f, i18n::t(i18n::T::STATUS_USB));
    } else {
      snprintf(line, sizeof(line), "%.2fV", s.voltage_mv / 1000.0f);
    }
    drawCenteredText(line, 300, 2, 0xC618);
  } else {
    drawCenteredText(i18n::t(i18n::T::STATUS_NO_DATA), by + bh / 2, 3, 0xF800);
  }

  drawCenteredText(i18n::t(i18n::T::HINT_SWIPE_BACK), 370, 2, 0x8410);
}

// --- Volume screen --------------------------------------------------------

static constexpr int16_t VOL_BAR_X = 45;
static constexpr int16_t VOL_BAR_Y = 260;
static constexpr int16_t VOL_BAR_W = LCD_WIDTH - 2 * VOL_BAR_X;
static constexpr int16_t VOL_BAR_H = 32;
static constexpr int16_t VOL_KNOB_R = 22;

static void renderVolumeScreen() {
  gfx->fillScreen(0x0000);

  drawCenteredText(i18n::t(i18n::T::TITLE_VOLUME), 55, 3, 0xFFFF);

  const uint8_t v = audio.getVolume();

  // Grote percentage-tekst in het midden.
  char buf[8];
  snprintf(buf, sizeof(buf), "%u%%", v);
  drawCenteredText(buf, 160, 6, 0xFFE0);

  // Slider achtergrond (donker grijs, afgerond).
  gfx->fillRoundRect(VOL_BAR_X, VOL_BAR_Y, VOL_BAR_W, VOL_BAR_H, 12, 0x2104);

  // Gevulde deel (fel groen).
  const int16_t fill_w = (int16_t)((int32_t)VOL_BAR_W * v / 100);
  if (fill_w > VOL_BAR_H) {
    gfx->fillRoundRect(VOL_BAR_X, VOL_BAR_Y, fill_w, VOL_BAR_H, 12, 0x07E0);
  } else if (fill_w > 0) {
    gfx->fillRect(VOL_BAR_X, VOL_BAR_Y, fill_w, VOL_BAR_H, 0x07E0);
  }

  // Knop: witte cirkel op de huidige positie.
  const int16_t knob_x = VOL_BAR_X + fill_w;
  const int16_t knob_y = VOL_BAR_Y + VOL_BAR_H / 2;
  gfx->fillCircle(knob_x, knob_y, VOL_KNOB_R, 0xFFFF);
  gfx->drawCircle(knob_x, knob_y, VOL_KNOB_R, 0x4208);

  drawCenteredText(i18n::t(i18n::T::HINT_SWIPE_BACK), 410, 2, 0x8410);
}

static bool onVolumeBar(int16_t y) {
  return y >= VOL_BAR_Y - 40 && y <= VOL_BAR_Y + VOL_BAR_H + 40;
}

// Volume bij het neerzetten van de vinger: een swipe omhoog die op de slider
// begint sluit het scherm en zet dit terug (#37).
static uint8_t g_volume_at_down = 0;

// Live drag op de slider: zolang de vinger binnen een genereuze horizontale
// band rond de slider zit (en daar ook begon), updaten we het volume.
static bool handleVolumeDrag() {
  static uint32_t seen_down_ms = 0;
  if (!touch.isTouched()) return false;
  if (touch.touchDownMs() != seen_down_ms) {
    seen_down_ms     = touch.touchDownMs();
    g_volume_at_down = audio.getVolume();
  }
  if (!onVolumeBar(touch.downY()) || !onVolumeBar(touch.touchY())) return false;

  int16_t tx = touch.touchX();
  if (tx < VOL_BAR_X)              tx = VOL_BAR_X;
  if (tx > VOL_BAR_X + VOL_BAR_W)  tx = VOL_BAR_X + VOL_BAR_W;

  const uint8_t v = (uint8_t)(((int32_t)(tx - VOL_BAR_X) * 100) / VOL_BAR_W);
  audio.setVolume(v);
  return true;
}

// --- Color picker ---------------------------------------------------------

// HSV->RGB565 (v1 vast op s=1, v=1 - volle verzadigde hues).
static uint16_t hsvToRgb565(float h) {
  while (h < 0)   h += 360;
  while (h >= 360) h -= 360;
  const float c  = 1.0f;
  const float x  = 1.0f - fabsf(fmodf(h / 60.0f, 2.0f) - 1.0f);
  float rf = 0, gf = 0, bf = 0;
  if      (h <  60) { rf = c; gf = x; }
  else if (h < 120) { rf = x; gf = c; }
  else if (h < 180) {         gf = c; bf = x; }
  else if (h < 240) {         gf = x; bf = c; }
  else if (h < 300) { rf = x;         bf = c; }
  else              { rf = c;         bf = x; }
  const uint8_t r5 = (uint8_t)(rf * 31);
  const uint8_t g6 = (uint8_t)(gf * 63);
  const uint8_t b5 = (uint8_t)(bf * 31);
  return (uint16_t)(r5 << 11) | (uint16_t)(g6 << 5) | b5;
}

// Hue-wheel afmetingen.
static constexpr int16_t COLOR_CX      = LCD_WIDTH  / 2;
static constexpr int16_t COLOR_CY      = LCD_HEIGHT / 2;
static constexpr int16_t RING_R_INNER  = 150;
static constexpr int16_t RING_R_OUTER  = 210;
static constexpr int16_t CENTER_R      = 130;   // centrale preview-cirkel
static constexpr int     RING_SEGMENTS = 72;    // 5 graden per wedge

static void renderColorPicker() {
  gfx->fillScreen(0x0000);

  // Hue-ring: 72 wedges van 5 graden. Rood (hue=0) op 12 uur, klok mee.
  for (int i = 0; i < RING_SEGMENTS; i++) {
    const float hue = (float)i * 360.0f / RING_SEGMENTS;
    const float a0  = (hue - 90.0f) * DEG_TO_RAD;
    const float a1  = (hue + (360.0f / RING_SEGMENTS) - 90.0f) * DEG_TO_RAD;

    const int16_t x0o = COLOR_CX + (int16_t)(RING_R_OUTER * cosf(a0));
    const int16_t y0o = COLOR_CY + (int16_t)(RING_R_OUTER * sinf(a0));
    const int16_t x1o = COLOR_CX + (int16_t)(RING_R_OUTER * cosf(a1));
    const int16_t y1o = COLOR_CY + (int16_t)(RING_R_OUTER * sinf(a1));
    const int16_t x0i = COLOR_CX + (int16_t)(RING_R_INNER * cosf(a0));
    const int16_t y0i = COLOR_CY + (int16_t)(RING_R_INNER * sinf(a0));
    const int16_t x1i = COLOR_CX + (int16_t)(RING_R_INNER * cosf(a1));
    const int16_t y1i = COLOR_CY + (int16_t)(RING_R_INNER * sinf(a1));

    const uint16_t col = hsvToRgb565(hue);
    gfx->fillTriangle(x0o, y0o, x1o, y1o, x0i, y0i, col);
    gfx->fillTriangle(x1o, y1o, x1i, y1i, x0i, y0i, col);
  }

  // Preview-cirkel in het midden = huidige gekozen kleur.
  gfx->fillCircle(COLOR_CX, COLOR_CY, CENTER_R, getGlobalEyeColor());

  // Subtiele hint boven en onder de ring.
  drawCenteredText(i18n::t(i18n::T::HINT_DRAG_RING),        30, 2, 0xC618);
  drawCenteredText(i18n::t(i18n::T::HINT_TAP_CENTER_BACK), 440, 2, 0x8410);
}

static bool onColorRing(int16_t x, int16_t y) {
  const int32_t dx = x - COLOR_CX;
  const int32_t dy = y - COLOR_CY;
  const int32_t r2 = dx * dx + dy * dy;
  return r2 >= (int32_t)RING_R_INNER * RING_R_INNER - 800 &&    // niet te dicht bij midden
         r2 <= (int32_t)RING_R_OUTER * RING_R_OUTER + 2000;     // niet voorbij ring
}

// Live drag: zolang de vinger op de ring ligt (en daar ook begon), update
// kleur per frame. True als er daadwerkelijk op de ring werd gedragd.
static bool handleColorDrag() {
  if (!touch.isTouched()) return false;
  if (!onColorRing(touch.downX(), touch.downY()) ||
      !onColorRing(touch.touchX(), touch.touchY())) return false;
  const int16_t dx = touch.touchX() - COLOR_CX;
  const int16_t dy = touch.touchY() - COLOR_CY;

  float angle = atan2f((float)dy, (float)dx);            // -PI..PI (0 = 3 uur)
  float hue_rad = angle + HALF_PI;                       // 0 op 12 uur
  if (hue_rad < 0)          hue_rad += TWO_PI;
  if (hue_rad >= TWO_PI)    hue_rad -= TWO_PI;
  const float hue = hue_rad * 180.0f / PI;
  const uint16_t c = hsvToRgb565(hue);
  setGlobalEyeColor(c);
  settings.setEyeColor(c);   // persist (debounced)
  emotions.refresh(1.0f);
  return true;
}

// --- Input routing --------------------------------------------------------

// Houdt bij hoeveel opeenvolgende taps we in het korte venster hebben gezien.
// Retourneert true als we over de drempel zijn (dan wordt Lumo boos).
static bool registerTapAndCheckSpam(uint8_t tap_weight) {
  static uint32_t last_tap_ms = 0;
  static uint8_t  streak      = 0;
  const uint32_t now = millis();
  if (now - last_tap_ms < TAP_SPAM_WINDOW_MS) {
    streak += tap_weight;
  } else {
    streak = tap_weight;
  }
  last_tap_ms = now;
  if (streak >= TAP_SPAM_THRESHOLD) {
    streak = 0;   // reset zodat opnieuw pesten opnieuw moet escaleren
    return true;
  }
  return false;
}

static uint32_t g_sneeze_ms = 0;   // boop (#48): moment van loslaten, 0 = geen
static bool inBoopZone(int16_t x, int16_t y);
static void startSneeze(uint32_t now);
static void cancelBoop();

static void handleEyesInput(TouchEvent te) {
  // Tijdens ANGRY mokt Lumo en negeert hij alle touch/swipe input.
  // IMU pickup wordt apart afgehandeld (buiten deze functie) en blijft werken.
  if (emotions.current() == Emotion::ANGRY) return;

  // Menu: swipe omlaag die vanaf de bovenrand begint (#5). Een swipe omlaag
  // midden op het scherm doet niets (bv. per ongeluk tijdens aaien).
  if (te == TouchEvent::SWIPE_DOWN && touch.swipeStartY() < MENU_SWIPE_TOP_PX) {
    g_mode = AppMode::MENU;
    return;
  }
  // Carrousel PHOTO | EYES | CLOCK (#6, #19): de klok ligt rechts van het
  // gezicht (swipe links), de foto's links ervan (swipe rechts).
  if (te == TouchEvent::SWIPE_LEFT) {
    openClock();
    return;
  }
  if (te == TouchEvent::SWIPE_RIGHT) {
    g_mode = AppMode::PHOTO;
    return;
  }

  // SINGLE telt als 1 tap, DOUBLE als 2 (het waren immers twee fysieke tikken).
  if (te == TouchEvent::SINGLE_TAP || te == TouchEvent::DOUBLE_TAP) {
    const uint8_t weight = (te == TouchEvent::DOUBLE_TAP) ? 2 : 1;
    if (registerTapAndCheckSpam(weight)) {
      Serial.println(">>> ANGRY (te veel tikken)");
      treasure(T_TICKLE);
      cancelBoop();
      triggerEmotion(Emotion::ANGRY, ANGRY_DURATION_MS, 1.0f);
      eyes.shake(4, 2500);   // subtiele tril van irritatie
      audio.playScream();    // geïrriteerde blaf
      return;
    }
  }

  // Tussen de ogen getikt (#48): boop, geen gewone tik.
  if (te == TouchEvent::SINGLE_TAP || te == TouchEvent::DOUBLE_TAP) {
    const TouchPoint p = touch.lastTapPoint();
    if (g_sneeze_ms) return;
    if (inBoopZone(p.x, p.y)) { startSneeze(millis()); return; }
  }

  if (te == TouchEvent::SINGLE_TAP) {
    Serial.println(">>> HAPPY (tap)");
    triggerEmotion(Emotion::HAPPY, HAPPY_DURATION_MS, 0.12f);
  } else if (te == TouchEvent::DOUBLE_TAP) {
    Serial.println(">>> SURPRISED (double tap)");
    triggerEmotion(Emotion::SURPRISED, SURPRISED_DURATION_MS, 1.0f);
  }
}

static void handleMenuInput(TouchEvent te) {
  // Menu sluiten: swipe omhoog, de tegenhanger van het openen (#5, #37).
  if (te == TouchEvent::SWIPE_UP) {
    g_mode = AppMode::EYES;
    return;
  }
  if (te == TouchEvent::SINGLE_TAP) {
    const TouchPoint p = touch.lastTapPoint();
    Serial.printf("[menu] tap x=%d y=%d\n", p.x, p.y);
    for (const auto& b : MENU_BUTTONS) {
      if (pointInButton(p, b)) {
        g_mode = b.target;
        Serial.printf("[menu] -> %s\n", i18n::t(b.label_key));
        return;
      }
    }
  }
}

static void handleSettingsMenuInput(TouchEvent te) {
  if (te == TouchEvent::SWIPE_UP) {
    g_mode = AppMode::MENU;
    return;
  }
  if (te == TouchEvent::SINGLE_TAP) {
    const TouchPoint p = touch.lastTapPoint();
    for (const auto& b : SETTINGS_BUTTONS) {
      if (pointInButton(p, b)) {
        g_mode = b.target;
        Serial.printf("[settings] -> %s\n", i18n::t(b.label_key));
        return;
      }
    }
  }
}

// --- Time setter screen ---------------------------------------------------

enum TimeField : uint8_t {
  FIELD_HOUR = 0,
  FIELD_MINUTE,
  FIELD_DAY,
  FIELD_MONTH,
  FIELD_YEAR,
  FIELD_COUNT
};

static const i18n::T TIME_FIELD_KEYS[FIELD_COUNT] = {
  i18n::T::TIME_HOUR,
  i18n::T::TIME_MINUTE,
  i18n::T::TIME_DAY,
  i18n::T::TIME_MONTH,
  i18n::T::TIME_YEAR,
};

static uint8_t g_edit_field = FIELD_HOUR;

static int daysInMonth(int year, int month_1_based) {
  static const int d[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  if (month_1_based < 1 || month_1_based > 12) return 31;
  if (month_1_based == 2) {
    const bool leap = ((year % 4 == 0) && (year % 100 != 0)) || (year % 400 == 0);
    return leap ? 29 : 28;
  }
  return d[month_1_based - 1];
}

static void bumpCurrentField(int delta) {
  time_t now = time(nullptr);
  struct tm tm_v; localtime_r(&now, &tm_v);

  switch (g_edit_field) {
    case FIELD_HOUR:
      tm_v.tm_hour = (tm_v.tm_hour + delta + 24) % 24;
      break;
    case FIELD_MINUTE:
      tm_v.tm_min  = (tm_v.tm_min  + delta + 60) % 60;
      break;
    case FIELD_DAY: {
      const int max_d = daysInMonth(tm_v.tm_year + 1900, tm_v.tm_mon + 1);
      tm_v.tm_mday = ((tm_v.tm_mday - 1 + delta + max_d) % max_d) + 1;
      break;
    }
    case FIELD_MONTH: {
      tm_v.tm_mon = (tm_v.tm_mon + delta + 12) % 12;
      const int max_d = daysInMonth(tm_v.tm_year + 1900, tm_v.tm_mon + 1);
      if (tm_v.tm_mday > max_d) tm_v.tm_mday = max_d;
      break;
    }
    case FIELD_YEAR: {
      int year = tm_v.tm_year + 1900 + delta;
      if (year < 2020) year = 2020;
      if (year > 2099) year = 2099;
      tm_v.tm_year = year - 1900;
      const int max_d = daysInMonth(year, tm_v.tm_mon + 1);
      if (tm_v.tm_mday > max_d) tm_v.tm_mday = max_d;
      break;
    }
    default: break;
  }
  tm_v.tm_sec = 0;
  time_t new_t = mktime(&tm_v);
  struct timeval tv = {new_t, 0};
  settimeofday(&tv, nullptr);
}

struct Rect { int16_t x, y, w, h; };
static constexpr Rect FIELD_LEFT_ARROW  = { 70,  170, 60, 60 };
static constexpr Rect FIELD_RIGHT_ARROW = { 336, 170, 60, 60 };
static constexpr Rect MINUS_BUTTON      = { 70,  320, 90, 90 };
static constexpr Rect PLUS_BUTTON       = { 306, 320, 90, 90 };

static bool pointInRect(const TouchPoint& p, const Rect& r) {
  return p.valid && p.x >= r.x && p.x <= r.x + r.w &&
                    p.y >= r.y && p.y <= r.y + r.h;
}

static void drawArrowTriangle(int16_t cx, int16_t cy, bool left, uint16_t color) {
  const int16_t s = 20;
  if (left) {
    gfx->fillTriangle(cx + s, cy - s, cx + s, cy + s, cx - s, cy, color);
  } else {
    gfx->fillTriangle(cx - s, cy - s, cx - s, cy + s, cx + s, cy, color);
  }
}

static void renderTimeScreen() {
  gfx->fillScreen(0x0000);

  time_t now = time(nullptr);
  struct tm tm_v; localtime_r(&now, &tm_v);

  drawCenteredText(i18n::t(i18n::T::TITLE_TIME), 50, 3, 0xFFFF);

  char line[32];
  snprintf(line, sizeof(line), "%02d:%02d  %02d-%02d-%04d",
           tm_v.tm_hour, tm_v.tm_min,
           tm_v.tm_mday, tm_v.tm_mon + 1, tm_v.tm_year + 1900);
  drawCenteredText(line, 110, 2, 0xC618);

  drawArrowTriangle(100, 200, true,  0xFFFF);
  drawArrowTriangle(366, 200, false, 0xFFFF);
  drawCenteredText(i18n::t(TIME_FIELD_KEYS[g_edit_field]), 200, 3, 0x07FF);

  char val[8];
  int value = 0;
  int width = 2;
  switch (g_edit_field) {
    case FIELD_HOUR:   value = tm_v.tm_hour;        break;
    case FIELD_MINUTE: value = tm_v.tm_min;         break;
    case FIELD_DAY:    value = tm_v.tm_mday;        break;
    case FIELD_MONTH:  value = tm_v.tm_mon + 1;     break;
    case FIELD_YEAR:   value = tm_v.tm_year + 1900; width = 4; break;
    default: break;
  }
  snprintf(val, sizeof(val), "%0*d", width, value);
  drawCenteredText(val, 265, 6, 0xFFFF);

  // Minus-knop (grijs)
  gfx->fillCircle(MINUS_BUTTON.x + MINUS_BUTTON.w/2,
                  MINUS_BUTTON.y + MINUS_BUTTON.h/2, 40, 0x7BEF);
  gfx->fillRect(MINUS_BUTTON.x + 20, MINUS_BUTTON.y + 40,
                MINUS_BUTTON.w - 40, 10, 0xFFFF);

  // Plus-knop (groen)
  gfx->fillCircle(PLUS_BUTTON.x + PLUS_BUTTON.w/2,
                  PLUS_BUTTON.y + PLUS_BUTTON.h/2, 40, 0x07E0);
  gfx->fillRect(PLUS_BUTTON.x + 20, PLUS_BUTTON.y + 40,
                PLUS_BUTTON.w - 40, 10, 0xFFFF);
  gfx->fillRect(PLUS_BUTTON.x + 40, PLUS_BUTTON.y + 20,
                10, PLUS_BUTTON.h - 40, 0xFFFF);

  drawCenteredText(i18n::t(i18n::T::HINT_SWIPE_SAVE), 435, 2, 0x8410);
}

static bool handleTimeTap(const TouchPoint& p) {
  if (!p.valid) return false;
  if (pointInRect(p, FIELD_LEFT_ARROW)) {
    g_edit_field = (uint8_t)((g_edit_field + FIELD_COUNT - 1) % FIELD_COUNT);
    return true;
  }
  if (pointInRect(p, FIELD_RIGHT_ARROW)) {
    g_edit_field = (uint8_t)((g_edit_field + 1) % FIELD_COUNT);
    return true;
  }
  // Direct naar de RTC schrijven: het scherm kan ook via een tap, pickup,
  // clap of USB-event verlaten worden, niet alleen via swipe. Zonder deze
  // write ging de ingestelde tijd dan bij de volgende reboot/wake verloren.
  if (pointInRect(p, MINUS_BUTTON)) {
    bumpCurrentField(-1);
    clock_rtc.saveSystemTimeToRtc();
    return true;
  }
  if (pointInRect(p, PLUS_BUTTON)) {
    bumpCurrentField(+1);
    clock_rtc.saveSystemTimeToRtc();
    return true;
  }
  return false;
}

// --- Input routing --------------------------------------------------------

static void handleSubscreenInput(TouchEvent te) {
  // Swipe omhoog gaat altijd een niveau terug (#37). TIME + LANGUAGE zitten onder
  // SETTINGS; andere subschermen hangen direct onder het hoofdmenu.
  // Bij TIME schrijven we de nieuwe tijd ook nog naar de RTC.
  if (te == TouchEvent::SWIPE_UP) {
    // Draaien aan de kleurenring is geen "terug".
    if (g_mode == AppMode::COLOR &&
        onColorRing(touch.swipeStartX(), touch.swipeStartY())) return;
    if (g_mode == AppMode::VOLUME && onVolumeBar(touch.swipeStartY())) {
      audio.setVolume(g_volume_at_down);
    }
    if (g_mode == AppMode::TIME && clock_rtc.trusted()) clock_rtc.saveSystemTimeToRtc();
    const bool under_settings = (g_mode == AppMode::TIME ||
                                 g_mode == AppMode::LANGUAGE ||
                                 g_mode == AppMode::ORIENTATION);
    g_mode = under_settings ? AppMode::SETTINGS : AppMode::MENU;
    return;
  }

  if (te == TouchEvent::SINGLE_TAP) {
    if (g_mode == AppMode::VOLUME) {
      // In VOLUME: tap = volume direct op aangetikte positie zetten; geen
      // terug-gaan want dat conflicteert met de slider-tap.
      const TouchPoint p = touch.lastTapPoint();
      if (p.valid && p.y >= VOL_BAR_Y - 40 && p.y <= VOL_BAR_Y + VOL_BAR_H + 40) {
        int16_t x = p.x;
        if (x < VOL_BAR_X)              x = VOL_BAR_X;
        if (x > VOL_BAR_X + VOL_BAR_W)  x = VOL_BAR_X + VOL_BAR_W;
        audio.setVolume((uint8_t)(((int32_t)(x - VOL_BAR_X) * 100) / VOL_BAR_W));
        return;
      }
      // tap ergens anders -> terug
      g_mode = AppMode::MENU;
      return;
    }
    if (g_mode == AppMode::COLOR) {
      // In COLOR: tap in het midden = terug; tap op de ring wordt al via
      // drag-poll afgehandeld, dus alleen reageren op midden-tap.
      const TouchPoint p = touch.lastTapPoint();
      const int16_t dx = p.x - COLOR_CX;
      const int16_t dy = p.y - COLOR_CY;
      if ((int32_t)dx * dx + (int32_t)dy * dy <= (int32_t)CENTER_R * CENTER_R) {
        g_mode = AppMode::MENU;
      }
      return;
    }
    if (g_mode == AppMode::TIME) {
      // Alleen terug naar Instellingen als we NIET op een tijd-setter knop klikten.
      if (!handleTimeTap(touch.lastTapPoint())) {
        g_mode = AppMode::SETTINGS;
      }
      return;
    }
    if (g_mode == AppMode::LANGUAGE) {
      // Tap op een taal-tegel = selectie + persist. Tap buiten een tegel
      // gaat een niveau omhoog naar het instellingen-menu.
      if (!handleLanguageTap(touch.lastTapPoint())) {
        g_mode = AppMode::SETTINGS;
      }
      return;
    }
    if (g_mode == AppMode::ORIENTATION) {
      // Tap op een rotatie-tegel = selectie + directe toepassing op canvas
      // en touch-mapping; volgende frame rendert al geroteerd. Tap buiten
      // gaat omhoog.
      if (!handleOrientationTap(touch.lastTapPoint())) {
        g_mode = AppMode::SETTINGS;
      }
      return;
    }
    g_mode = AppMode::MENU;
  }
}

// --- Setup / loop ---------------------------------------------------------

// --- Bluetooth: Android-app (#10) ---------------------------------------------
// INFO en SETTINGS worden als JSON aangeboden; wijzigingen van de app worden
// hier in loop() toegepast (I2C/scherm/NVS niet vanuit de BLE-task).
static String settingsJson() {
  JsonDocument d;
  d["eye_color"]   = settings.eyeColor();
  d["volume"]      = settings.volume();
  d["lang"]        = i18n::code(static_cast<i18n::Lang>(settings.language()));
  d["orientation"] = settings.orientation();
  d["brightness"]  = settings.brightness();
  String out;
  serializeJson(d, out);
  return out;
}

static String infoJson();

// --- Schatten en fotobeheer via CTL (#38, #41) -------------------------------

// De hond onthoudt niets: een schat gaat meteen naar de telefoon, of vervalt na
// een minuut (net wakker geworden, de telefoon verbindt nog).
static constexpr uint32_t TREASURE_KEEP_MS = 60000;
static struct { uint8_t id; uint32_t ms; } g_treasure_q[8];
static uint8_t g_treasure_n = 0;

static void treasure(uint8_t id) {
  for (uint8_t i = 0; i < g_treasure_n; i++) {
    if (g_treasure_q[i].id == id) return;
  }
  if (g_treasure_n < 8) g_treasure_q[g_treasure_n++] = {id, (uint32_t)millis()};
}

static void sendTreasures() {
  while (g_treasure_n) {
    const uint8_t msg[2] = {0x10, g_treasure_q[0].id};
    if (millis() - g_treasure_q[0].ms < TREASURE_KEEP_MS) {
      if (!ble::ctlReady() || !ble::sendCtl(msg, 2)) return;
      Serial.printf("[schat] %u -> telefoon\n", msg[1]);
    }
    g_treasure_n--;
    memmove(&g_treasure_q[0], &g_treasure_q[1], g_treasure_n * sizeof(g_treasure_q[0]));
  }
}

static uint8_t* g_tx_photo = nullptr;   // foto die naar de app gaat (PSRAM)
static size_t   g_tx_len = 0, g_tx_off = 0;

static void sendWait(const uint8_t* d, size_t n) {
  for (int i = 0; i < 50 && ble::connected() && !ble::sendCtl(d, n); i++) delay(4);
}

static void put32(uint8_t* p, uint32_t v) {
  for (int i = 0; i < 4; i++) p[i] = (uint8_t)(v >> (8 * i));
}

static void handleCtl(const uint8_t* msg, size_t len) {
  char name[ble::CTL_MAX + 1] = {};
  memcpy(name, msg + 1, len - 1);
  uint8_t out[64];
  bool ok = false;
  switch (msg[0]) {
    case 0x01: {
      const size_t n = photos::allCount();
      photos::Entry e;
      if (n == 0) {
        const uint8_t none[7] = {0x81};
        sendWait(none, sizeof(none));
      }
      for (size_t i = 0; i < n && photos::entry(i, e); i++) {
        out[0] = 0x81;
        out[1] = (uint8_t)i;
        out[2] = (uint8_t)n;
        put32(out + 3, e.size);
        const size_t l = strlen(e.name);
        memcpy(out + 7, e.name, l);
        sendWait(out, 7 + l);
      }
      return;
    }
    case 0x02: {
      if (g_tx_photo) heap_caps_free(g_tx_photo);
      g_tx_photo = photos::read(name, g_tx_len);
      g_tx_off   = 0;
      if (g_tx_photo) {
        out[0] = 0x83;
        put32(out + 1, g_tx_len);
        const size_t l = strnlen(name, 40);
        memcpy(out + 5, name, l);
        sendWait(out, 5 + l);
        return;
      }
      break;
    }
    case 0x03:
      ok = photos::remove(name);
      if (g_photo_index >= photos::count()) g_photo_index = 0;
      ble::publishInfo(infoJson());
      break;
    case 0x04: {
      const int idx = photos::indexOf(name);
      ok = idx >= 0;
      if (ok && !g_screen_off) {
        g_photo_index = (size_t)idx;
        g_mode        = AppMode::PHOTO;
        noteInteraction();
      }
      break;
    }
    case 0x05:
      if (len >= 2) {
        photos::setUnlocked(msg[1]);
        if (g_photo_index >= photos::count()) g_photo_index = 0;
        ok = true;
      }
      break;
    case 0x06:
      ok = len >= 3 && days::set(msg[1], msg[2], name + 2);
      break;
    case 0x07: {
      uint8_t n = 0, mo, d;
      const char* text;
      while (days::get(n, mo, d, text)) n++;
      if (n == 0) {
        const uint8_t none[5] = {0x87};
        sendWait(none, sizeof(none));
      }
      for (uint8_t i = 0; i < n && days::get(i, mo, d, text); i++) {
        const uint8_t head[5] = {0x87, i, n, mo, d};
        memcpy(out, head, 5);
        const size_t l = strlen(text);
        memcpy(out + 5, text, l);
        sendWait(out, 5 + l);
      }
      return;
    }
  }
  const uint8_t res[3] = {0x84, msg[0], ok};
  sendWait(res, 3);
}

static void tickCtl() {
  uint8_t msg[ble::CTL_MAX];
  size_t  len;
  // Eerst de lopende foto afmaken: een tweede aanvraag wacht in de rij.
  if (!g_tx_photo && ble::takeCtl(msg, len)) handleCtl(msg, len);
  sendTreasures();
  static uint32_t tx_ms = 0;
  if (!g_tx_photo) {
    if (millis() - tx_ms > 2000) ble::fastLink(false);   // er kan nog een foto volgen
    return;
  }
  tx_ms = millis();
  ble::fastLink(true);
  uint8_t buf[256];
  const size_t room = min(ble::ctlPayload(), sizeof(buf)) - 5;
  for (int i = 0; i < 6 && g_tx_off < g_tx_len; i++) {
    const size_t n = min(room, g_tx_len - g_tx_off);
    buf[0] = 0x82;
    put32(buf + 1, g_tx_off);
    memcpy(buf + 5, g_tx_photo + g_tx_off, n);
    if (!ble::sendCtl(buf, n + 5)) break;   // vol: volgende frame verder
    g_tx_off += n;
  }
  if (g_tx_off >= g_tx_len || !ble::connected()) {
    heap_caps_free(g_tx_photo);
    g_tx_photo = nullptr;
  }
}

static String infoJson() {
  JsonDocument d;
  d["fw"] = __DATE__ " " __TIME__;
  if (g_power.valid) {
    d["battery"]  = g_power.percent;
    d["charging"] = g_power.is_charging;
    d["usb"]      = g_power.vbus_present;
  }
  d["photos"]   = photos::count();
  d["fs_total"] = photos::totalBytes();
  d["fs_used"]  = photos::usedBytes();
  d["up_n"]     = g_photo_up_n;
  d["up_ok"]    = g_photo_up_ok;
  d["voice"]  = voice::running();
  String out;
  serializeJson(d, out);
  return out;
}

static void applySettingsJson(const String& json) {
  JsonDocument d;
  if (deserializeJson(d, json)) {
    Serial.println("[ble] SETTINGS: ongeldige JSON");
    return;
  }
  if (d["eye_color"].is<int>()) {
    const uint16_t c = (uint16_t)d["eye_color"].as<int>();
    setGlobalEyeColor(c);
    settings.setEyeColor(c);
    emotions.refresh(1.0f);
  }
  if (d["volume"].is<int>()) {
    audio.setVolume((uint8_t)constrain(d["volume"].as<int>(), 0, 100));
  }
  if (d["lang"].is<const char*>()) {
    const char* code = d["lang"];
    for (uint8_t i = 0; i < i18n::LANG_COUNT; i++) {
      if (strcmp(code, i18n::code(static_cast<i18n::Lang>(i))) == 0) {
        i18n::setLanguage(static_cast<i18n::Lang>(i));
        settings.setLanguage(i);
      }
    }
  }
  if (d["orientation"].is<int>()) {
    const uint8_t r = (uint8_t)(d["orientation"].as<int>() & 0x03);
    if (r != settings.orientation()) {
      settings.setOrientation(r);
      applyOrientation(r);
      eyes.invalidate();
    }
  }
  if (d["brightness"].is<int>()) {
    settings.setBrightness((uint8_t)constrain(d["brightness"].as<int>(), 20, 255));
  }
  noteInteraction();
  Serial.println("[ble] instellingen van de app toegepast");
}

// Laatst gepubliceerde SETTINGS. Bewust geen functie-lokale static: de
// thread-safe init daarvan (__cxa_guard_acquire) gaf hier een abort().
static String g_ble_last_settings;

static void tickBle(uint32_t now) {
  {
    static uint32_t last_adv = 0;
    if (now - last_adv > 5000) {
      last_adv = now;
      ble::keepAdvertising();
    }
    // Noodgeval: na 20 s hoe dan ook zichtbaar, ook zonder spraak.
#ifdef LUMO_NO_VOICE
    ble::allowAdvertising();
#else
    // Zolang ESP-SR laadt is er bijna geen intern RAM: lezen uit flash mislukt
    // dan en de foutmelding zelf liet hem crashen (#47). Er is toch nog niemand
    // verbonden.
    if (!voice::settled() && now < 20000) return;
    ble::allowAdvertising();
#endif
  }

  tickCtl();

  String json;
  if (ble::takeSettings(json)) applySettingsJson(json);

  if (ble::takeWeather(json)) {
    JsonDocument d;
    if (!deserializeJson(d, json) && d["temp"].is<float>()) {
      weather::Weather w{};
      w.valid  = true;
      w.temp   = d["temp"];
      w.tmin   = d["tmin"] | w.temp;
      w.tmax   = d["tmax"] | w.temp;
      w.code   = d["code"] | 0;
      w.is_day = d["is_day"] | true;
      weather::set(w, d["city"] | "");
    }
  }

  // Telefoon als relais (#23, #28).
  if (ble::takeAgenda(json)) phone::applyAgenda(json);
  if (ble::takeNotif(json)) {
    bool new_mail = false;
    phone::applyNotif(json, new_mail);
    if (new_mail && g_mode == AppMode::EYES &&
        emotions.current() == Emotion::NEUTRAL && !g_petting) {
      // Nieuwe mail: even naar boven kijken.
      eyes.setLookTarget(0.0f, -0.9f);
      eyes.blink();
      g_look_up_until_ms = now + 2500;
    }
  }
  if (ble::takeMedia(json)) {
    bool started = false;
    phone::applyMedia(json, started);
    if (started && modeIsCarousel()) {
      g_mode = AppMode::MEDIA;
      noteInteraction();   // muziek = leven: scherm weer helder, niet slapen
    }
  }
  {
    const uint8_t* art;
    size_t   art_len;
    uint32_t art_id;
    if (ble::takeArt(art, art_len, art_id)) phone::setArt(art, art_len, art_id);
  }

  // Nieuwe foto van de app: opslaan en meteen laten zien.
  {
    const uint8_t* ph;
    size_t  ph_len;
    uint8_t slot;
    if (ble::takePhoto(ph, ph_len, slot)) {
      const int idx = photos::add(ph, ph_len, slot);
      ble::photoDone();
      g_photo_up_ok = idx >= 0;
      g_photo_up_n++;
      if (idx >= 0 && !slot && !g_screen_off) {   // een verrassing niet tonen
        g_photo_index = (size_t)idx;
        g_mode        = AppMode::PHOTO;
        noteInteraction();
      }
      ble::publishInfo(infoJson());
    }
  }

  uint32_t t;
  if (ble::takeTime(t) && t > 1600000000UL) {
    struct timeval tv = {(time_t)t, 0};
    settimeofday(&tv, nullptr);
    clock_rtc.saveSystemTimeToRtc();
    Serial.println("[ble] tijd gezet door de app");
  }

  // Elke 500 ms: SETTINGS bijwerken (notify bij wijziging, ook via de
  // menu's op het scherm) en INFO verversen.
  static uint32_t last_ms = 0;
  if (now - last_ms < 500) return;
  last_ms = now;
  const String js = settingsJson();
  if (js != g_ble_last_settings) {
    g_ble_last_settings = js;
    ble::publishSettings(js);
  }
  ble::publishInfo(infoJson());
}

// Diagnose interne RAM tijdens het opstarten (serieel: "mem").
static uint32_t g_mem_boot = 0, g_mem_pre_ble = 0, g_mem_post_ble = 0;

// Waarom is hij herstart? Blijft opvraagbaar met "mem".
static const char* resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON:   return "stroom aan";
    case ESP_RST_SW:        return "software";
    case ESP_RST_PANIC:     return "CRASH";
    case ESP_RST_INT_WDT:
    case ESP_RST_TASK_WDT:
    case ESP_RST_WDT:       return "WAAKHOND";
    case ESP_RST_DEEPSLEEP: return "diepe slaap";
    case ESP_RST_BROWNOUT:  return "SPANNINGSDIP";
    case ESP_RST_USB:       return "usb";
    default:                return "anders";
  }
}

static void printMem() {
  Serial.printf("[boot] oorzaak: %s (%d), draait %lu s\n", resetReason(), (int)esp_reset_reason(), millis() / 1000UL);
  Serial.printf("[mem] intern: boot %lu, voor BLE %lu, na BLE %lu, minimum %u, nu %u (grootste blok %u) | psram vrij %u\n",
                (unsigned long)g_mem_boot, (unsigned long)g_mem_pre_ble,
                (unsigned long)g_mem_post_ble,
                (unsigned)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
}

// Wi-Fi is weg (#39): een eerder opgeslagen netwerk + wachtwoord wissen, ook
// de kopie die de Wi-Fi-driver zelf bewaarde.
static void forgetWifi() {
  for (const char* ns : {"wifi", "nvs.net80211"}) {
    Preferences p;
    if (!p.begin(ns, true)) continue;   // bestaat niet
    p.end();
    if (p.begin(ns, false)) {
      p.clear();
      p.end();
    }
  }
}

void setup() {
  Serial.begin(115200);
  g_mem_boot = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  delay(200);
  Serial.println("Vulc boot");
  // Het slot van de console nu aanmaken: later, met een vol geheugen, zou een
  // foutmelding van ESP-IDF anders in abort() eindigen (#47).
  printf("\n");
  fflush(stdout);
  // Interne RAM is krap met ESP-SR + BLE: gewone malloc() vanaf 64
  // bytes naar de PSRAM (8 MB). Drivers die interne/DMA-RAM nodig hebben
  // vragen die expliciet aan met heap_caps_malloc() en blijven intern.
  heap_caps_malloc_extmem_enable(64);

  // Waveshare's demo doet PA_EN HIGH als allereerste, ver voor Wire.begin.
  // We repliceren dat hier exact voor de audio-hardware-test.
  pinMode(PA_EN, OUTPUT);
  digitalWrite(PA_EN, HIGH);

  Wire.begin(IIC_SDA, IIC_SCL);

  // Settings eerst inladen zodat volume/kleur/taal meteen correct zijn.
  settings.begin();
  setGlobalEyeColor(settings.eyeColor());
  setPupilStyle(settings.pupilStyle());   // voor de eerste presetFor()
  i18n::begin(static_cast<i18n::Lang>(settings.language()));

  if (!gfx->begin(DISPLAY_QSPI_HZ)) {
    Serial.println("canvas init faalde (PSRAM?)");
    while (true) { delay(1000); }
  }
  gfx->setRotation(settings.orientation());
  panel->setBrightness(settings.brightness());

  pinMode(BOOT_BUTTON_PIN, INPUT_PULLUP);   // rechterknop -> klok (#6)

  eyes.begin();
  eyes.snapTo(presetFor(Emotion::NEUTRAL));
  emotions.setEmotion(Emotion::NEUTRAL, 0.12f);

  if (!imu.begin())        Serial.println("doorgaan zonder IMU");
  if (!touch.begin())      Serial.println("doorgaan zonder touch");
  else                     touch.setRotation(settings.orientation());
  if (!audio.begin())      Serial.println("doorgaan zonder audio");
  audio.setVolume(settings.volume());   // pas opgeslagen volume toe
  if (!power_mgr.begin())  Serial.println("doorgaan zonder power-info");
  if (!clock_rtc.begin())  Serial.println("doorgaan zonder RTC");
  days::begin();
  photos::begin();
  forgetWifi();
  g_mem_pre_ble = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  ble::begin();            // Android-app (#10); 
  g_mem_post_ble = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  // Spraak pas NA BLE starten: ESP-SR pakt bij het starten intern RAM. Liep
  // dat gelijk op met de BLE-init (na een diepe slaap gaat het opstarten
  // sneller), dan bleef er ~5 KB over en adverteerde de chien niet meer.
#ifdef LUMO_NO_VOICE
  audio.startClapTask();
#else
  voice::begin();          // spraak (#16); start zelf zodra de codecs klaar zijn
#endif

  // Als er na RTC-init nog geen plausibele tijd is, zet een werkbare default.
  {
    time_t t_now = time(nullptr);
    struct tm tm_v; localtime_r(&t_now, &tm_v);
    if (tm_v.tm_year + 1900 < 2020) {
      struct tm init_tm = {};
      init_tm.tm_year = 2026 - 1900;
      init_tm.tm_mon  = 3;        // april (0-based)
      init_tm.tm_mday = 22;
      init_tm.tm_hour = 12;
      time_t t = mktime(&init_tm);
      struct timeval tv = {t, 0};
      settimeofday(&tv, nullptr);
    }
  }

  // Als we uit deep sleep komen (wake op touch), toon kort SURPRISED -- alsof
  // Lumo wakker schrikt van de aanraking.
  if (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_EXT0) {
    Serial.println("[sleep] wake op touch -> SURPRISED");
    treasure(T_WAKE);
    triggerEmotion(Emotion::SURPRISED, SURPRISED_DURATION_MS, 1.0f);
  }

  g_last_interaction_ms = millis();
  Serial.println("klaar");
}

// Houd bij of de batterij laag is, zodat return-to-idle SLEEPY kiest i.p.v.
// NEUTRAL. Wordt door tickPowerEvents bijgehouden.
static bool g_battery_low = false;

// Thermische bescherming: de AXP2101 (lader) zit vlak bij de accu. Een
// defecte SD-kaart liet de print ooit oververhitten tot het PLA smolt.
//   > 60 C: niet meer laden en de helderheid beperken
//   < 50 C: weer normaal
//   > 75 C: diepe slaap (alleen nog wakker via aanraken)
static bool g_thermal_hot = false;
static void goToDeepSleep();

static void tickThermal(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 5000) return;
  last = now;
  const float t = power_mgr.temperature();
  if (isnan(t)) return;
  if (t > 75.0f) {
    Serial.printf("[temp] %.1f C: TE HEET -> slaap\n", t);
    power_mgr.setCharging(false);
    goToDeepSleep();
  }
  if (!g_thermal_hot && t > 60.0f) {
    g_thermal_hot = true;
    power_mgr.setCharging(false);
    Serial.printf("[temp] %.1f C: warm -> laden uit, scherm gedimd\n", t);
  } else if (g_thermal_hot && t < 50.0f) {
    g_thermal_hot = false;
    power_mgr.setCharging(true);
    Serial.printf("[temp] %.1f C: weer normaal\n", t);
  }
}

// Power-events: USB unplug -> SCARED, USB plug -> LOVE (hartjes), en
// permanent SLEEPY zolang de accu onder BATTERY_LOW_PERCENT zit.
static void tickPowerEvents(uint32_t now) {
  static uint32_t last_poll_ms     = 0;
  static bool     initialized      = false;
  static bool     was_vbus_present = true;

  if (initialized && now - last_poll_ms < 1500) return;   // 1.5s interval
  last_poll_ms = now;

  const PowerStatus s = power_mgr.read();
  g_power = s;
  if (!s.valid) return;

  if (!initialized) {
    was_vbus_present = s.vbus_present;
    initialized = true;
    g_battery_low = (!s.is_charging && s.percent <= BATTERY_LOW_PERCENT);
    return;
  }

  // USB losgekoppeld -> boos (rode gefronste ogen + subtiele tril).
  if (was_vbus_present && !s.vbus_present) {
    Serial.println(">>> ANGRY (USB losgekoppeld)");
    g_mode = AppMode::EYES;
    triggerEmotion(Emotion::ANGRY, ANGRY_DURATION_MS, 1.0f);
    eyes.shake(4, 2500);
  }
  // USB aangesloten -> hart-ogen kort.
  if (!was_vbus_present && s.vbus_present) {
    Serial.println(">>> LOVE (USB aangesloten)");
    g_mode = AppMode::EYES;
    triggerEmotion(Emotion::LOVE, LOVE_DURATION_MS, 0.5f);
  }
  was_vbus_present = s.vbus_present;

  // Batterij-laag: wordt een "sticky" flag die de idle-staat naar SLEEPY trekt.
  const bool now_low = (!s.is_charging && s.percent <= BATTERY_LOW_PERCENT);
  if (now_low != g_battery_low) {
    Serial.printf("[power] battery_low %d -> %d (%u%%)\n",
                  g_battery_low, now_low, s.percent);
    g_battery_low = now_low;
  }
}

static uint32_t g_stare_until_ms  = 0;   // "Vulk": strak aankijken tot dan (#16)
static uint32_t g_listen_until_ms = 0;   // "Vulk": luistert naar een commando tot dan (#24)

// Idle-animatie: soms kijken de ogen random naar links/rechts/boven/onder
// zolang we in EYES-mode zijn en de emotie NEUTRAL is. Geeft leven aan de
// idle-staat, zoals bij een mens.
static void tickIdleLook(uint32_t now) {
  if (g_mode != AppMode::EYES) return;
  if (g_petting) return;   // tijdens aaien volgen de ogen de vinger (#7)
  if (emotions.current() != Emotion::NEUTRAL) return;
  if (g_stare_until_ms) {   // "Vulk": strak aankijken, daarna weer normaal
    if ((int32_t)(now - g_stare_until_ms) < 0) return;
    g_stare_until_ms = 0;
    eyes.setAutoBlink(true);
  }
  // Zolang hij luistert blijft hij je aankijken (geen idle-blikken).
  if (g_listen_until_ms && (int32_t)(now - g_listen_until_ms) < 0) return;
  if (g_look_up_until_ms) {   // nieuwe mail: blijft even naar boven kijken
    if ((int32_t)(now - g_look_up_until_ms) < 0) return;
    g_look_up_until_ms = 0;
    eyes.setLookTarget(0.0f, 0.0f);
  }
  // Muziek op de telefoon (#28): op de maat heen en weer kijken.
  if (phone::media().playing) {
    static uint32_t last_beat = 0;
    static bool     left      = false;
    if (now - last_beat >= 500) {
      last_beat = now;
      left = !left;
      eyes.setLookTarget(left ? -0.35f : 0.35f, 0.1f);
    }
    return;
  }

  static uint32_t last_look_change_ms = 0;
  static uint32_t look_interval_ms    = 0;
  if (now - last_look_change_ms < look_interval_ms) return;

  // ~40% kans: keer terug naar midden. Anders: random punt.
  const uint32_t roll = esp_random() % 100;
  if (roll < 40) {
    eyes.setLookTarget(0.0f, 0.0f);
  } else {
    // look_x in [-0.7, 0.7], look_y in [-0.3, 0.3] (horizontaal meer dan verticaal).
    const float lx = ((float)((int)(esp_random() % 1401) - 700)) / 1000.0f;
    const float ly = ((float)((int)(esp_random() %  601) - 300)) / 1000.0f;
    eyes.setLookTarget(lx, ly);
  }
  // Mensen knipperen vaak tijdens een saccade -- 60% kans dat look-change
  // samengaat met een blink, zodat beweging en knipperen door elkaar lopen.
  if ((esp_random() % 100) < 60) {
    eyes.blink();
  }
  // Volgend moment: 1.5 - 5 sec.
  last_look_change_ms = now;
  look_interval_ms    = 1500 + (esp_random() % 3501);
}

// --- Klok-scherm (#6) -------------------------------------------------------

// Cijfers worden zelf getekend als afgeronde "pil"-segmenten (7-segment met
// kleine tussenruimtes): strak en rond, in de stijl van de capsule-ogen. Het
// standaard 5x7-font opgeschaald naar 72x96 px zag er erg blokkerig uit.
static constexpr int16_t CLOCK_RING_R    = 216;   // straal van de seconde-ring
static constexpr int16_t CLOCK_TIME_CY   = 200;   // verticaal midden van de cijfers
static constexpr int16_t CLOCK_DATE_CY   = 312;
static constexpr int16_t CLOCK_DIGIT_W   = 62;
static constexpr int16_t CLOCK_DIGIT_H   = 118;
static constexpr int16_t CLOCK_STROKE    = 11;    // dikte van een segment
static constexpr int16_t CLOCK_SEG_GAP   = 3;     // ruimte tussen segmenten
static constexpr int16_t CLOCK_PAIR_GAP  = 14;    // ruimte tussen twee cijfers
static constexpr int16_t CLOCK_COLON_W   = 34;    // breedte van de ":"-zone

static void drawPill(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t c) {
  gfx->fillRoundRect(x, y, w, h, (w < h ? w : h) / 2, c);
}

// 7-segment cijfer met afgeronde segmenten. Bits: a=0 (boven), b=1 (rechtsboven),
// c=2 (rechtsonder), d=3 (onder), e=4 (linksonder), f=5 (linksboven), g=6 (midden).
static void drawSegDigit(int16_t x, int16_t y, uint8_t digit, uint16_t col) {
  static const uint8_t SEGMENTS[10] = {
    0x3F, 0x06, 0x5B, 0x4F, 0x66, 0x6D, 0x7D, 0x07, 0x7F, 0x6F,
  };
  constexpr int16_t W = CLOCK_DIGIT_W, H = CLOCK_DIGIT_H;
  constexpr int16_t T = CLOCK_STROKE,  G = CLOCK_SEG_GAP;
  constexpr int16_t hx = T + G;                  // horizontale segmenten tussen de verticale
  constexpr int16_t hw = W - 2 * (T + G);
  constexpr int16_t vh = H / 2 - G / 2 - G;      // lengte van een verticaal segment
  const uint8_t m = SEGMENTS[digit % 10];

  if (m & 0x01) drawPill(x + hx,    y,                    hw, T,  col);   // a
  if (m & 0x02) drawPill(x + W - T, y + G,                T,  vh, col);   // b
  if (m & 0x04) drawPill(x + W - T, y + H / 2 + G / 2 + 1, T, vh, col);   // c
  if (m & 0x08) drawPill(x + hx,    y + H - T,            hw, T,  col);   // d
  if (m & 0x10) drawPill(x,         y + H / 2 + G / 2 + 1, T, vh, col);   // e
  if (m & 0x20) drawPill(x,         y + G,                T,  vh, col);   // f
  if (m & 0x40) drawPill(x + hx,    y + H / 2 - T / 2,    hw, T,  col);   // g
}

static void renderClock() {
  gfx->fillScreen(0x0000);

  time_t t_now = time(nullptr);
  struct tm tm_v;
  localtime_r(&t_now, &tm_v);
  const uint16_t accent = getGlobalEyeColor();
  const uint16_t dim    = blend565(accent, 0x0000, 0.80f);   // gedimde oogkleur

  // Seconde-ring: fijne stippen; verstreken seconden in de oogkleur, de rest
  // als gedimde oogkleur. Elke 5 s een iets grotere stip, de huidige seconde
  // het grootst.
  for (int i = 0; i < 60; i++) {
    const float   a = (i * 6 - 90) * DEG_TO_RAD;   // 0 s bovenaan, met de klok mee
    const int16_t x = LCD_WIDTH  / 2 + (int16_t)lroundf(cosf(a) * CLOCK_RING_R);
    const int16_t y = LCD_HEIGHT / 2 + (int16_t)lroundf(sinf(a) * CLOCK_RING_R);
    int16_t r = (i % 5 == 0) ? 3 : 2;
    if (i == tm_v.tm_sec) r = 5;
    gfx->fillCircle(x, y, r, i <= tm_v.tm_sec ? accent : dim);
  }

  // HH:MM met pil-cijfers, symmetrisch rond het midden.
  const int16_t total_w = 4 * CLOCK_DIGIT_W + 2 * CLOCK_PAIR_GAP + CLOCK_COLON_W;
  const int16_t x0      = LCD_WIDTH / 2 - total_w / 2;
  const int16_t y0      = CLOCK_TIME_CY - CLOCK_DIGIT_H / 2;
  const int16_t x_min   = x0 + 2 * CLOCK_DIGIT_W + CLOCK_PAIR_GAP + CLOCK_COLON_W;
  drawSegDigit(x0,                                  y0, tm_v.tm_hour / 10, 0xFFFF);
  drawSegDigit(x0 + CLOCK_DIGIT_W + CLOCK_PAIR_GAP, y0, tm_v.tm_hour % 10, 0xFFFF);
  drawSegDigit(x_min,                               y0, tm_v.tm_min  / 10, 0xFFFF);
  drawSegDigit(x_min + CLOCK_DIGIT_W + CLOCK_PAIR_GAP, y0, tm_v.tm_min % 10, 0xFFFF);

  // Dubbele punt in de oogkleur, "ademt" mee met de seconden.
  const uint16_t colon = (tm_v.tm_sec % 2 == 0) ? accent : dim;
  gfx->fillCircle(LCD_WIDTH / 2, y0 + CLOCK_DIGIT_H * 30 / 100, 6, colon);
  gfx->fillCircle(LCD_WIDTH / 2, y0 + CLOCK_DIGIT_H * 70 / 100, 6, colon);

  // Datum in de gekozen taal, bv. "mardi 15 decembre": klein en rustig grijs.
  const i18n::T day_key   = static_cast<i18n::T>(static_cast<uint16_t>(i18n::T::DAY_SUN)   + tm_v.tm_wday);
  const i18n::T month_key = static_cast<i18n::T>(static_cast<uint16_t>(i18n::T::MONTH_JAN) + tm_v.tm_mon);
  char date[48];
  snprintf(date, sizeof(date), "%s %d %s",
           i18n::t(day_key), tm_v.tm_mday, i18n::t(month_key));
  drawCenteredText(date, CLOCK_DATE_CY, 2, 0x9CD3);
}

static void handleClockInput(TouchEvent te) {
  // Carrousel: rechts van de klok ligt het weer (#21).
  if (te == TouchEvent::SWIPE_LEFT) {
    g_mode = AppMode::WEATHER;
    return;
  }
  // Terug naar de ogen: swipe naar rechts (tegenhanger van openen) of een tik.
  if (te == TouchEvent::SWIPE_RIGHT || te == TouchEvent::SINGLE_TAP ||
      te == TouchEvent::DOUBLE_TAP) {
    g_mode = AppMode::EYES;
  }
}

// Foto's (#19): omhoog = volgende, omlaag = vorige, in een lus.
// Carrousel: swipe rechts = weer (lus), swipe links = gezicht.
static void handlePhotoInput(TouchEvent te) {
  const size_t n = photos::count();
  switch (te) {
    case TouchEvent::SWIPE_UP:
      if (n) g_photo_index = (g_photo_index + 1) % n;
      break;
    case TouchEvent::SWIPE_DOWN:
      if (n) g_photo_index = (g_photo_index + n - 1) % n;
      break;
    case TouchEvent::SWIPE_RIGHT:
      g_mode = AppMode::AGENDA;
      break;
    case TouchEvent::SWIPE_LEFT:
      g_mode = AppMode::EYES;
      break;
    default:
      break;
  }
}

// --- Weer (#21) ---------------------------------------------------------------
// Carrousel: swipe rechts = klok, swipe links = agenda.
static void handleWeatherInput(TouchEvent te) {
  if (te == TouchEvent::SWIPE_RIGHT)     openClock();
  else if (te == TouchEvent::SWIPE_LEFT) g_mode = AppMode::AGENDA;
}

// Agenda (#23): swipe rechts = weer, swipe links = foto's (lus).
static void handleAgendaInput(TouchEvent te) {
  if (te == TouchEvent::SWIPE_RIGHT)     g_mode = AppMode::WEATHER;
  else if (te == TouchEvent::SWIPE_LEFT) g_mode = AppMode::PHOTO;
}

// Muziek (#28): elke tik of swipe -> terug naar de ogen. Bij het volgende
// nummer komt de hoes vanzelf terug.
static void handleMediaInput(TouchEvent te) {
  if (te != TouchEvent::NONE) g_mode = AppMode::EYES;
}

static constexpr uint16_t WX_SUN   = 0xFE60;
static constexpr uint16_t WX_MOON  = 0xEF7B;
static constexpr uint16_t WX_CLOUD = 0xC618;
static constexpr uint16_t WX_DARK  = 0x7BEF;
static constexpr uint16_t WX_RAIN  = 0x3D7F;
static constexpr uint16_t WX_BOLT  = 0xFFE0;

static void drawCloud(int16_t cx, int16_t cy, int16_t s, uint16_t c) {
  gfx->fillCircle(cx - s * 45 / 100, cy + s * 10 / 100, s * 35 / 100, c);
  gfx->fillCircle(cx + s *  5 / 100, cy - s * 15 / 100, s * 50 / 100, c);
  gfx->fillCircle(cx + s * 50 / 100, cy + s * 10 / 100, s * 35 / 100, c);
  gfx->fillRoundRect(cx - s * 80 / 100, cy + s * 5 / 100, s * 165 / 100,
                     s * 40 / 100, s * 20 / 100, c);
}

static void drawSun(int16_t cx, int16_t cy, int16_t r, uint16_t c) {
  gfx->fillCircle(cx, cy, r, c);
  for (int i = 0; i < 8; i++) {
    const float a = i * (float)M_PI / 4.0f;
    gfx->fillCircle(cx + (int16_t)lroundf(cosf(a) * (r + 14)),
                    cy + (int16_t)lroundf(sinf(a) * (r + 14)), 4, c);
  }
}

static void drawMoon(int16_t cx, int16_t cy, int16_t r) {
  gfx->fillCircle(cx, cy, r, WX_MOON);
  gfx->fillCircle(cx + r / 2, cy - r / 3, r, 0x0000);   // sikkel
}

// WMO-weercode -> icoon (https://open-meteo.com/en/docs, "WMO Weather interpretation codes").
static void drawWeatherIcon(int16_t code, bool is_day, int16_t cx, int16_t cy) {
  const bool rain  = (code >= 51 && code <= 67) || (code >= 80 && code <= 82);
  const bool snow  = (code >= 71 && code <= 77) || code == 85 || code == 86;
  const bool storm = code >= 95;
  if (code == 0) {
    if (is_day) drawSun(cx, cy, 30, WX_SUN); else drawMoon(cx, cy, 34);
  } else if (code == 1 || code == 2) {
    if (is_day) drawSun(cx + 22, cy - 18, 22, WX_SUN); else drawMoon(cx + 22, cy - 18, 24);
    drawCloud(cx - 8, cy + 14, 56, WX_CLOUD);
  } else if (code == 45 || code == 48) {
    for (int i = 0; i < 3; i++) {
      drawPill(cx - 50 + (i % 2) * 14, cy - 26 + i * 22, 86, 10, WX_CLOUD);
    }
  } else if (rain || snow || storm) {
    drawCloud(cx, cy - 12, 60, storm ? WX_DARK : WX_CLOUD);
    for (int i = -1; i <= 1; i++) {
      const int16_t x = cx + i * 24;
      if (snow) {
        gfx->fillCircle(x, cy + 34, 5, 0xFFFF);
        gfx->fillCircle(x - 10, cy + 50, 4, 0xFFFF);
      } else if (rain) {
        gfx->fillTriangle(x, cy + 24, x - 6, cy + 40, x + 6, cy + 40, WX_RAIN);
        gfx->fillCircle(x, cy + 41, 6, WX_RAIN);
      }
    }
    if (storm) {
      gfx->fillTriangle(cx + 4, cy + 14, cx - 16, cy + 46, cx + 2, cy + 42, WX_BOLT);
      gfx->fillTriangle(cx + 2, cy + 38, cx - 4, cy + 70, cx + 16, cy + 36, WX_BOLT);
    }
  } else {   // 3 = bewolkt, en onbekende codes
    drawCloud(cx, cy, 64, WX_CLOUD);
  }
}

// Temperatuur in graden: tekst + een kleine ring als graden-teken.
static void drawDegreeText(int16_t cx, int16_t cy, int16_t value, uint8_t size,
                           uint16_t color) {
  char buf[8];
  snprintf(buf, sizeof(buf), "%d", value);
  const int16_t text_w = (int16_t)strlen(buf) * 6 * size;
  const int16_t ring_r = size + 1;
  const int16_t total  = text_w + size * 2 + ring_r * 2;
  const int16_t x0     = cx - total / 2;
  gfx->setTextSize(size);
  gfx->setTextColor(color);
  gfx->setCursor(x0, cy - 4 * size);
  gfx->print(buf);
  const int16_t rx = x0 + text_w + size + ring_r, ry = cy - 4 * size + ring_r;
  gfx->drawCircle(rx, ry, ring_r, color);
  gfx->drawCircle(rx, ry, ring_r - 1, color);
}

static void renderWeather() {
  gfx->fillScreen(0x0000);
  const weather::Weather& w = weather::get();
  if (!w.valid) {
    drawCloud(LCD_WIDTH / 2, 160, 64, WX_DARK);
    drawCenteredText(i18n::t(i18n::T::WEATHER_NONE), 270, 3, 0xFFFF);
    drawCenteredText(i18n::t(i18n::T::WEATHER_HINT), 315, 2, 0x8410);
    return;
  }
  const bool stale = time(nullptr) - w.updated > 3 * 3600;
  const uint16_t main_col = stale ? 0x8410 : 0xFFFF;

  drawWeatherIcon(w.code, w.is_day, LCD_WIDTH / 2, 125);

  // Grote temperatuur in dezelfde pil-cijfers als de klok.
  const int16_t t   = (int16_t)lroundf(w.temp);
  const int16_t mag = t < 0 ? -t : t;
  const uint8_t nd  = mag >= 10 ? 2 : 1;
  const int16_t minus_w = t < 0 ? 40 + CLOCK_PAIR_GAP : 0;
  const int16_t ring_r  = 12;
  const int16_t total_w = minus_w + nd * CLOCK_DIGIT_W + (nd - 1) * CLOCK_PAIR_GAP + 10 + 2 * ring_r;
  int16_t x = LCD_WIDTH / 2 - total_w / 2;
  const int16_t y0 = 200;
  if (t < 0) {
    drawPill(x, y0 + CLOCK_DIGIT_H / 2 - CLOCK_STROKE / 2, 40, CLOCK_STROKE, main_col);
    x += minus_w;
  }
  if (nd == 2) {
    drawSegDigit(x, y0, (uint8_t)((mag / 10) % 10), main_col);
    x += CLOCK_DIGIT_W + CLOCK_PAIR_GAP;
  }
  drawSegDigit(x, y0, (uint8_t)(mag % 10), main_col);
  x += CLOCK_DIGIT_W + 10;
  for (int16_t r = ring_r; r > ring_r - 5; r--) {
    gfx->drawCircle(x + ring_r, y0 + ring_r, r, getGlobalEyeColor());
  }

  // Min / max van vandaag: blauw driehoekje omlaag, rood omhoog.
  const int16_t my = 362;
  gfx->fillTriangle(140, my - 8, 156, my - 8, 148, my + 6, 0x3D7F);
  drawDegreeText(196, my, (int16_t)lroundf(w.tmin), 3, 0xFFFF);
  gfx->fillTriangle(262, my + 6, 278, my + 6, 270, my - 8, 0xF9A6);
  drawDegreeText(318, my, (int16_t)lroundf(w.tmax), 3, 0xFFFF);

  // Plaats (of "offline" als de data oud zijn).
  char line[28];
  if (stale) strlcpy(line, i18n::t(i18n::T::WEATHER_STALE), sizeof(line));
  else       strlcpy(line, w.city, sizeof(line));
  drawCenteredText(line, 408, 2, 0x9CD3);
}

// --- Telefoon: agenda (#23) en muziek (#28) ------------------------------------

// Tekst gecentreerd, ingekort tot hij binnen de ronde rand past op hoogte cy.
static void drawCenteredFit(const char* text, int16_t cy, uint8_t size, uint16_t color) {
  const int32_t R  = LCD_WIDTH / 2;
  const int32_t dy = cy - LCD_HEIGHT / 2;
  const int32_t half = (int32_t)sqrtf((float)(R * R - dy * dy)) - 16;
  int32_t max_chars = (2 * half) / (6 * size);
  if (max_chars < 3) max_chars = 3;
  char buf[64];
  strlcpy(buf, text, sizeof(buf));
  if ((int32_t)strlen(buf) > max_chars && max_chars < (int32_t)sizeof(buf)) {
    buf[max_chars - 2] = '.';
    buf[max_chars - 1] = '.';
    buf[max_chars]     = 0;
  }
  drawCenteredText(buf, cy, size, color);
}

// Envelopje + aantal mails, gecentreerd op cy.
static void drawMailBadge(int16_t cy, uint16_t unread, const char* from) {
  char line[48];
  if (from && from[0]) snprintf(line, sizeof(line), "%u - %s", (unsigned)unread, from);
  else                 snprintf(line, sizeof(line), "%u", (unsigned)unread);
  // Breedte inkorten zoals drawCenteredFit, maar met ruimte voor het icoon.
  const int16_t env_w = 30, env_h = 20, gap = 10;
  const int32_t R = LCD_WIDTH / 2, dy = cy - LCD_HEIGHT / 2;
  const int32_t room = 2 * ((int32_t)sqrtf((float)(R * R - dy * dy)) - 16) - env_w - gap;
  int32_t max_chars = room / 12;
  if (max_chars < 3) max_chars = 3;
  if ((int32_t)strlen(line) > max_chars && max_chars < (int32_t)sizeof(line)) {
    line[max_chars - 2] = '.';
    line[max_chars - 1] = '.';
    line[max_chars]     = 0;
  }
  const int16_t text_w = (int16_t)strlen(line) * 12;
  const int16_t x0 = LCD_WIDTH / 2 - (env_w + gap + text_w) / 2;
  const uint16_t col = getGlobalEyeColor();
  gfx->drawRect(x0, cy - env_h / 2, env_w, env_h, col);
  gfx->drawRect(x0 + 1, cy - env_h / 2 + 1, env_w - 2, env_h - 2, col);
  gfx->drawLine(x0, cy - env_h / 2, x0 + env_w / 2, cy + 2, col);
  gfx->drawLine(x0 + env_w - 1, cy - env_h / 2, x0 + env_w / 2, cy + 2, col);
  gfx->setTextSize(2);
  gfx->setTextColor(0xFFFF);
  gfx->setCursor(x0 + env_w + gap, cy - 8);
  gfx->print(line);
}

// "14:30", "Demain 14:30", "lun 16 14:30" of "Journee".
static void agendaWhen(const phone::Event& ev, time_t now, char* out, size_t cap) {
  struct tm s, n;
  localtime_r(&ev.start, &s);
  localtime_r(&now, &n);
  // Dagverschil op basis van kalenderdagen (tijd is lokaal en naief).
  const long day_s = (long)(ev.start / 86400), day_n = (long)(now / 86400);
  const long diff  = day_s - day_n;
  char hm[8];
  snprintf(hm, sizeof(hm), "%02d:%02d", s.tm_hour, s.tm_min);
  const char* time_part = ev.all_day ? i18n::t(i18n::T::AGENDA_ALL_DAY) : hm;
  if (diff <= 0) {
    // Vandaag (of al bezig sinds een eerdere dag).
    strlcpy(out, ev.all_day ? i18n::t(i18n::T::AGENDA_TODAY) : hm, cap);
  } else if (diff == 1) {
    snprintf(out, cap, "%s %s", i18n::t(i18n::T::AGENDA_TOMORROW),
             ev.all_day ? "" : hm);
  } else {
    char day[4];
    strlcpy(day, i18n::t(static_cast<i18n::T>(static_cast<uint16_t>(i18n::T::DAY_SUN) + s.tm_wday)),
            sizeof(day));
    snprintf(out, cap, "%s %d %s", day, s.tm_mday, ev.all_day ? "" : time_part);
  }
}

static void renderAgenda() {
  gfx->fillScreen(0x0000);
  const phone::Agenda& a = phone::agenda();
  const phone::Mail&   m = phone::mail();
  drawCenteredText(i18n::t(i18n::T::AGENDA_TITLE), 66, 3, getGlobalEyeColor());

  if (!a.valid) {
    drawCenteredText(i18n::t(i18n::T::AGENDA_NO_DATA), 220, 3, 0xFFFF);
    drawCenteredText(i18n::t(i18n::T::PHONE_HINT), 265, 2, 0x8410);
    return;
  }
  const time_t now = time(nullptr);
  uint8_t shown = 0;
  for (uint8_t i = 0; i < a.count && shown < 3; i++) {
    const phone::Event& ev = a.ev[i];
    if (ev.end && ev.end <= now) continue;   // al voorbij
    const int16_t y = 134 + shown * 86;
    char when[32];
    agendaWhen(ev, now, when, sizeof(when));
    const bool soon = !ev.all_day && ev.start > now && ev.start - now <= 15 * 60;
    drawCenteredFit(when, y, 2, soon ? getGlobalEyeColor() : 0x9CD3);
    drawCenteredFit(ev.title, y + 32, 3, 0xFFFF);
    shown++;
  }
  if (shown == 0) drawCenteredText(i18n::t(i18n::T::AGENDA_NONE), 230, 3, 0x9CD3);
  if (m.valid && m.unread > 0) drawMailBadge(406, m.unread, m.from);
}

// Muziek (#28): hoes 272x272 bovenaan (veelvoud van 16, zie photos::drawJpeg),
// titel en artiest eronder.
static constexpr int16_t ART_SIZE = 272;
static constexpr int16_t ART_Y    = 50;

static void renderMedia() {
  gfx->fillScreen(0x0000);
  const phone::Media& md = phone::media();
  static bool told = false;   // schat: hij luistert mee
  if (md.playing && !told) treasure(T_MUSIC);
  told = md.playing;
  const int16_t ax = (LCD_WIDTH - ART_SIZE) / 2;
  bool drawn = false;
  if (phone::hasArt()) {
    drawn = photos::drawJpeg(gfx, phone::artData(), phone::artLen(), ax, ART_Y);
  }
  if (!drawn) {
    // Geen hoes: muzieknoot in de themakleur.
    const uint16_t c = getGlobalEyeColor();
    gfx->drawRoundRect(ax, ART_Y, ART_SIZE, ART_SIZE, 24, 0x4208);
    const int16_t cx = LCD_WIDTH / 2, cy = ART_Y + ART_SIZE / 2;
    gfx->fillCircle(cx - 40, cy + 50, 26, c);
    gfx->fillCircle(cx + 50, cy + 30, 26, c);
    gfx->fillRect(cx - 20, cy - 70, 10, 120, c);
    gfx->fillRect(cx + 70, cy - 90, 10, 120, c);
    gfx->fillRect(cx - 20, cy - 90, 100, 18, c);
  }
  if (!md.playing) {
    // Pauze: twee balkjes over de hoes.
    const int16_t cx = LCD_WIDTH / 2, cy = ART_Y + ART_SIZE / 2;
    gfx->fillRoundRect(cx - 38, cy - 40, 26, 80, 6, 0xFFFF);
    gfx->fillRoundRect(cx + 12, cy - 40, 26, 80, 6, 0xFFFF);
  }
  drawCenteredFit(md.title, 362, 3, 0xFFFF);
  drawCenteredFit(md.artist, 402, 2, 0x9CD3);
}

// Herinnering 5 min voor een afspraak (#23): verrast kijken + blaf, en de
// agenda tonen. Een keer per afspraak (start + titel als sleutel).
static constexpr uint32_t REMIND_BEFORE_S = 5 * 60;
static uint32_t g_reminded_key = 0;

static uint32_t eventKey(const phone::Event& ev) {
  uint32_t h = 2166136261u ^ (uint32_t)ev.start;
  for (const char* p = ev.title; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  return h;
}

static bool modeIsCarousel() {
  return g_mode == AppMode::EYES || g_mode == AppMode::CLOCK ||
         g_mode == AppMode::PHOTO || g_mode == AppMode::WEATHER ||
         g_mode == AppMode::AGENDA || g_mode == AppMode::MEDIA;
}

static void tickAgendaReminder(uint32_t now_ms) {
  static uint32_t last = 0;
  if (now_ms - last < 1000) return;
  last = now_ms;
  const phone::Agenda& a = phone::agenda();
  if (!a.valid) return;
  const time_t now = time(nullptr);
  for (uint8_t i = 0; i < a.count; i++) {
    const phone::Event& ev = a.ev[i];
    if (ev.all_day || ev.start <= now || ev.start - now > (time_t)REMIND_BEFORE_S) continue;
    const uint32_t key = eventKey(ev);
    if (key == g_reminded_key) return;
    g_reminded_key = key;
    Serial.println(">>> agenda: herinnering");
    if (!modeIsCarousel()) return;   // niet midden in een instelling storen
    g_mode = AppMode::AGENDA;
    audio.playScream();              // korte blaf
    noteInteraction();
    return;
  }
}

// Een foto tekenen; zonder foto's een korte uitleg.
static void renderPhoto() {
  gfx->fillScreen(0x0000);
  if (photos::count() == 0 || !photos::draw(gfx, g_photo_index)) {
    drawCenteredText(i18n::t(i18n::T::PHOTO_NONE), LCD_HEIGHT / 2, 3, 0x9CD3);
  }
}

// Rechterknop (BOOT, GPIO0, actief laag): wisselt tussen klok en ogen (#6).
static void tickBootButton(uint32_t now) {
  static bool     stable_high = true;    // HIGH = losgelaten (pull-up)
  static bool     last_raw    = true;
  static uint32_t changed_ms  = 0;

  const bool raw = digitalRead(BOOT_BUTTON_PIN) == HIGH;
  if (raw != last_raw) {
    last_raw   = raw;
    changed_ms = now;
  }
  if (raw != stable_high && now - changed_ms >= BUTTON_DEBOUNCE_MS) {
    stable_high = raw;
    if (!stable_high) {   // net ingedrukt
      noteInteraction();
      if (g_mode == AppMode::CLOCK) g_mode = AppMode::EYES;
      else                          openClock();
      Serial.printf("[knop] -> %s\n", g_mode == AppMode::CLOCK ? "CLOCK" : "EYES");
    }
  }
}

// --- Aaien (#7) --------------------------------------------------------------
// Vinger > PET_HOLD_MS op het scherm in EYES = aaien:
//   - de ogen (pupillen) volgen de vinger;
//   - afgelegde weg >= PET_HAPPY_PX -> HAPPY, >= PET_LOVE_PX -> LOVE;
//   - de emotie blijft zolang er geaaid wordt (+ PET_EMOTION_MS na loslaten);
//   - bij loslaten kijkt Lumo weer recht vooruit.
// Alleen de weg NA de hold-tijd telt, zodat een trage swipe (bv. omlaag vanaf
// de bovenrand voor het menu) niet als aai-emotie eindigt.
// --- Spraak (#16) --------------------------------------------------------------
// "Vulk" (zijn naam): de schermrand licht op en hij kijkt je VULK_STARE_MS strak aan
// (midden, niet knipperen) en luistert dan VOICE_LISTEN_MS naar een ander
// commando (#24): "Stick", "Photos", "Heure", "Meteo". Zonder "Vulk" niets.
// "Stick": 3 botten draaien STICK_ANIM_MS rond zijn kop, de ogen volgen er een.
static constexpr uint32_t STICK_ANIM_MS   = 5000;
static constexpr uint32_t VULK_STARE_MS   = 3000;
static constexpr uint32_t VOICE_LISTEN_MS = 10000;   // na "Vulk" (#24)
static constexpr uint32_t HUG_ANIM_MS     = 5000;    // "calin": hartjesregen (#25)
static constexpr uint32_t WALK_ANIM_MS    = 8000;    // "balade" (#26)
static constexpr float    BONE_ORBIT_R    = 178.0f;   // straal van de baan
static constexpr float    BONE_ORBIT_REV_MS = 2600.0f; // een rondje
static constexpr uint16_t BONE_COLOR      = 0xF79A;   // roomwit

static uint32_t g_stick_start_ms = 0;
static bool     g_stick_active   = false;
static bool     g_stick_cheese   = false;   // "fromage" (#46): kaas i.p.v. botten
static uint32_t g_hug_start_ms   = 0;
static bool     g_hug_active     = false;
static uint32_t g_walk_start_ms  = 0;
static uint32_t g_scream_start_ms = 0;
static constexpr uint32_t SCREAM_ANIM_MS = 4000;   // "chouchoute" (#29)

static constexpr uint32_t PIPI_ANIM_MS = 6000;     // "pipi" (#42)
static constexpr uint32_t SIT_ANIM_MS  = 10000;    // "assis" (#43): na het laatste snoepje
static constexpr uint8_t  TREAT_QUEUE  = 5;        // snoepjes die nog mogen klaarliggen
static constexpr uint32_t SICK_MAX_MS  = 9000;     // blijft hij omgekeerd: terug naar de ogen
static uint32_t g_pipi_start_ms  = 0;
static uint32_t g_sit_start_ms   = 0;
static uint32_t g_sit_until_ms   = 0;
static uint32_t g_treat_start_ms = 0;

static void startOrbit(uint32_t now, bool cheese) {
  g_mode           = AppMode::EYES;
  g_stick_start_ms = now;
  g_stick_active   = true;
  g_stick_cheese   = cheese;
  triggerEmotion(Emotion::HAPPY, STICK_ANIM_MS, 0.2f);
}

// --- Scenes van #48 -------------------------------------------------------------
enum class Scene : uint8_t { KISS, SLEEP, COFFEE, DANCE, KIBBLE, DIZZY, PEEK, FOX, COUNT };
static constexpr uint32_t SCENE_MS[] = {4500, 7000, 6000, 7200, 7400, 4800, 2800, 9000};
static Scene    g_scene          = Scene::KISS;
static uint32_t g_scene_start_ms = 0;
static bool     g_peek_hidden    = false;   // hand ligt nog op het scherm
static bool     g_nap            = false;   // "dodo": aanraken maakt hem ook wakker

static void startScene(Scene s) {
  Serial.printf(">>> scene %d\n", (int)s);
  g_scene          = s;
  g_scene_start_ms = millis();
  g_mode           = AppMode::SCENE;
  if (s == Scene::DANCE) audio.playDance();
  g_peek_hidden    = false;
}

static void drawScene(uint32_t t) {
  switch (g_scene) {
    case Scene::KISS:   scenes::drawKiss(gfx, t);   break;
    case Scene::SLEEP:  scenes::drawSleep(gfx, t);  break;
    case Scene::COFFEE: scenes::drawCoffee(gfx, t); break;
    case Scene::DANCE:  scenes::drawDance(gfx, t);  break;
    case Scene::KIBBLE: scenes::drawKibble(gfx, t); break;
    case Scene::DIZZY:  scenes::drawDizzy(gfx, t);  break;
    case Scene::PEEK:   scenes::drawPeek(gfx, t, g_peek_hidden); break;
    case Scene::FOX:    scenes::drawFox(gfx, t);    break;
    default: break;
  }
}

static void screenOff();

static bool renderScene() {
  const uint32_t t = g_peek_hidden ? 0 : millis() - g_scene_start_ms;
  if (t < SCENE_MS[(int)g_scene]) {
    drawScene(t);
    return true;
  }
  g_mode = AppMode::EYES;
  switch (g_scene) {
    case Scene::SLEEP:
      screenOff();
      g_nap = true;
      break;
    case Scene::KISS:   triggerEmotion(Emotion::LOVE, 1800, 0.3f);      break;
    case Scene::COFFEE: triggerEmotion(Emotion::SURPRISED, 2000, 0.5f); break;
    default:            triggerEmotion(Emotion::HAPPY, 1500, 0.3f);     break;
  }
  return false;
}

// Tik tijdens een scene = stoppen; uit "dodo" schrikt hij wakker.
static void handleSceneInput() {
  if (g_scene == Scene::PEEK) return;   // resten van de hand
  g_mode = AppMode::EYES;
  if (g_scene == Scene::SLEEP) triggerEmotion(Emotion::SURPRISED, SURPRISED_DURATION_MS, 1.0f);
}

// Cache-cache: hand op het scherm, en weer weg.
static void tickPeek(uint32_t now) {
  static uint32_t since = 0;
  if (g_mode == AppMode::SCENE && g_scene == Scene::PEEK && g_peek_hidden) {
    noteInteraction();
    if (touch.covered()) return;
    g_peek_hidden    = false;
    g_scene_start_ms = now;
    treasure(T_PEEK);
    return;
  }
  if (!touch.covered()) { since = 0; return; }
  if (!since) since = now;
  if (now - since < 400 || g_mode != AppMode::EYES) return;
  startScene(Scene::PEEK);
  g_peek_hidden = true;
}

// Boop: vinger tussen de ogen. Scheel kijken, en bij loslaten niezen.
static constexpr uint32_t SNEEZE_AFTER_MS = 450;
static bool     g_boop_hold  = false;
static bool     g_sneezed    = false;

static bool inBoopZone(int16_t x, int16_t y) {
  return abs(x - LCD_WIDTH / 2) < 55 && y > 140 && y < 310;
}

static void cancelBoop() {
  g_boop_hold = false;
  g_sneeze_ms = 0;
  eyes.setCross(0.0f);
}

static void startSneeze(uint32_t now) {
  g_boop_hold = false;
  g_sneeze_ms = now ? now : 1;
  g_sneezed   = false;
  eyes.setCross(1.0f);
  eyes.setLookTarget(0.0f, 0.4f);
  Serial.println(">>> BOOP");
  treasure(T_BOOP);
  noteInteraction();
}

// true = deze aanraking is van de boop, niet van het aaien.
static bool tickBoop(uint32_t now) {
  if (g_mode != AppMode::EYES || emotions.current() == Emotion::ANGRY) {
    if (g_boop_hold || g_sneeze_ms) cancelBoop();
    return false;
  }
  if (g_sneeze_ms) {
    const int32_t t = (int32_t)(now - g_sneeze_ms);
    if (!g_sneezed && t >= (int32_t)SNEEZE_AFTER_MS) {
      g_sneezed = true;
      eyes.setCross(0.0f);
      eyes.setLookTarget(0.0f, 0.0f);
      triggerEmotion(Emotion::HAPPY, 900, 0.6f);   // ogen dichtgeknepen
      eyes.shake(18, 500);
    }
    if (t >= (int32_t)SNEEZE_AFTER_MS + 700) g_sneeze_ms = 0;
    return true;
  }
  if (!touch.isTouched()) {
    if (g_boop_hold) { startSneeze(now); return true; }
    return false;
  }
  if (g_petting || !inBoopZone(touch.downX(), touch.downY())) return false;
  const int dx = touch.touchX() - touch.downX(), dy = touch.touchY() - touch.downY();
  if (dx * dx + dy * dy > 26 * 26) {   // hij beweegt: dan is het aaien
    if (g_boop_hold) cancelBoop();
    return false;
  }
  if (!g_boop_hold && now - touch.touchDownMs() >= 80) {
    g_boop_hold = true;
    eyes.setCross(1.0f);
    eyes.setLookTarget(0.0f, 0.4f);
  }
  return g_boop_hold;
}

static bool     g_treat_active   = false;
static uint8_t  g_treats_waiting = 0;
static uint32_t g_sick_start_ms  = 0;

static void startPipi(uint32_t now) {
  g_mode          = AppMode::PIPI;
  g_pipi_start_ms = now;
}

static void startSit(uint32_t now) {
  g_mode           = AppMode::SIT;
  g_sit_start_ms   = now;
  g_sit_until_ms   = now + SIT_ANIM_MS;
  g_treat_active   = false;
  g_treats_waiting = 0;
}

static void giveTreat(uint32_t now) {
  if (!g_treat_active) {
    g_treat_active   = true;
    g_treat_start_ms = now;
  } else if (g_treats_waiting < TREAT_QUEUE) {
    g_treats_waiting++;
  }
  Serial.printf(">>> snoepje (%u wachten)\n", g_treats_waiting);
  treasure(T_TREAT);
}

// Tikken = snoepje; vegen = stoppen (een tik mag hem hier niet wegsturen).
static void handleSitInput(TouchEvent te) {
  const uint32_t now = millis();
  if (te == TouchEvent::SINGLE_TAP) {
    giveTreat(now);
  } else if (te == TouchEvent::DOUBLE_TAP) {
    giveTreat(now);
    giveTreat(now);
  } else {
    g_mode = AppMode::EYES;
  }
}

static bool renderSit(uint32_t now) {
  if (g_treat_active && (int32_t)(now - g_treat_start_ms) >= scenes::TREAT_MS) {
    g_treat_active = false;
    g_sit_until_ms = now + SIT_ANIM_MS;
    if (g_treats_waiting) {
      g_treats_waiting--;
      g_treat_active   = true;
      g_treat_start_ms = now;
    }
  }
  if (!g_treat_active && (int32_t)(now - g_sit_until_ms) >= 0) return false;
  // `now` kan net voor de start liggen (zelfde frame): niet laten onderlopen.
  const int32_t t   = (int32_t)(now - g_sit_start_ms);
  const int32_t eat = (int32_t)(now - g_treat_start_ms);
  scenes::drawSit(gfx, t < 0 ? 0 : t, g_treat_active ? (eat < 0 ? 0 : eat) : -1);
  return true;
}

// Ondersteboven (#41). Rechtop meet de versnellingsmeter +Y = omhoog bij
// schermrotatie 1 (gemeten in de behuizing). Andere rotaties draaien mee;
// het teken bij een kwartslag is niet op het toestel gecontroleerd.
static float uprightness() {
  const MotionSample& s = imu.lastSample();
  switch ((settings.orientation() + 3) & 3) {
    case 0:  return s.ay;
    case 1:  return s.ax;
    case 2:  return -s.ay;
    default: return -s.ax;
  }
}

static bool g_upside_down = false;

static void tickUpsideDown(uint32_t now) {
  constexpr uint32_t HOLD_MS = 700;   // even volhouden, anders telt elke zwaai
  static uint32_t since = 0;
  static bool     timing = false;
  const float up = uprightness();
  const bool  want = g_upside_down ? up < -0.3f : up < -0.65f;   // hysterese
  if (want == g_upside_down) { timing = false; return; }
  if (!timing) { timing = true; since = now; return; }
  if (now - since < HOLD_MS) return;
  timing        = false;
  g_upside_down = want;
  if (want) {
    Serial.println(">>> ONDERSTEBOVEN (misselijk)");
    treasure(T_UPSIDE);
    noteInteraction();
    g_mode          = AppMode::SICK;
    g_sick_start_ms = now;
  }
}

// Bericht van de dag onder de ogen (#41): de hele dag, alleen als de klok klopt.
static constexpr const char* DAY_TREE = "*sapin";   // tekent een boompje i.p.v. tekst
static String g_day_msg;
static bool   g_day_love = false;    // "aime" in de tekst: roze met een hartje

static void tickDayMessage(uint32_t now) {
  static uint32_t last = 0;
  static bool     first = true;
  if (!first && now - last < 1000) return;
  first = false;
  last  = now;
  const char* text = nullptr;
  bool love = false;
  if (clock_rtc.trusted()) {
    const time_t t = time(nullptr);
    struct tm tm_v;
    localtime_r(&t, &tm_v);
    text = days::textFor(tm_v.tm_mon + 1, tm_v.tm_mday);
    // Kerst (#44): boompje op 24 en 25 december, tenzij er een eigen bericht is.
    if (!text && tm_v.tm_mon == 11 && (tm_v.tm_mday == 24 || tm_v.tm_mday == 25)) text = DAY_TREE;
    if (!text && tm_v.tm_mon == 0 && tm_v.tm_mday == 1) text = "Bonne année !";
    love = text && strstr(text, "aime");
  }
  if (!text) text = "";
  // Tegen inbranden: elke minuut een paar pixels verder (zie dayMessageRect).
  static uint32_t minute = 0;
  const bool moved = text[0] && now / 60000 != minute;
  minute = now / 60000;
  if (g_day_msg != text) {
    g_day_msg  = text;
    g_day_love = love;
    Serial.printf("[dag] bericht: \"%s\"\n", text);
    eyes.invalidate();
  } else if (moved) {
    eyes.invalidate();
  }
}

static void drawHeart(int16_t cx, int16_t cy, int16_t r, uint16_t col);
static constexpr int16_t DAY_TREE_Y = 316;

// UTF-8 -> CP437 van het ingebouwde lettertype, voor de Franse accenten.
static String fontText(const String& s) {
  static const struct { const char* utf; char cp; } MAP[] = {
      {"é", '\x82'}, {"è", '\x8A'}, {"ê", '\x88'}, {"ë", '\x89'}, {"à", '\x85'},
      {"â", '\x83'}, {"ç", '\x87'}, {"î", '\x8C'}, {"ï", '\x8B'}, {"ô", '\x93'},
      {"ù", '\x97'}, {"û", '\x96'}, {"ü", '\x81'}, {"É", '\x90'}, {"À", 'A'},
      {"’", '\''},
  };
  String out = s;
  for (const auto& m : MAP) out.replace(m.utf, String(m.cp));
  return out;
}

static void drawDayMessage(uint32_t now) {
  static const int8_t SHIFT[] = {0, 3, 6, 3, 0, -3, -6, -3};
  const int16_t dx = SHIFT[(now / 60000) % 8], dy = SHIFT[(now / 60000 + 2) % 8] / 2;
  if (g_day_msg == DAY_TREE) {
    scenes::drawTree(gfx, LCD_WIDTH / 2 + dx, DAY_TREE_Y + dy, now);
    return;
  }
  const uint16_t col = g_day_love ? 0xFBD3 : 0xFE8F;
  const String  s = fontText(g_day_msg);
  const int16_t w = (int16_t)s.length() * 18 - 3;   // tekstgrootte 3
  gfx->setTextSize(3);
  gfx->setTextColor(col);
  gfx->setCursor(LCD_WIDTH / 2 - w / 2 + dx, 345 + dy);
  gfx->print(s);
  if (g_day_love) drawHeart(LCD_WIDTH / 2 + dx, 398 + dy, 15, col);
}


static void screenOff() {
  if (g_screen_off) return;
  Serial.println(">>> scherm uit (PWR)");
  g_screen_off      = true;
  g_mode            = AppMode::EYES;
  g_listen_until_ms = 0;
  panel->setBrightness(0);
  panel->displayOff();
}

static void screenOn() {
  if (!g_screen_off) return;
  treasure(T_WAKE);   // ook wakker via de linkerknop of "Vulk", niet alleen uit de diepe slaap
  Serial.println(">>> scherm aan");
  g_screen_off = false;
  g_nap        = false;
  panel->displayOn();
  g_applied_brightness = 0;   // tickScreenSaver zet de helderheid opnieuw
  eyes.invalidate();
  noteInteraction();
}

// Linkerknop (#22): kort = scherm uit/aan, lang (1,5 s) = herstarten.
static void tickPowerKey(uint32_t now) {
  static uint32_t last = 0;
  if (now - last < 100) return;
  last = now;
  const PowerKey k = power_mgr.takeKey();
  if (k == PowerKey::SHORT) {
    if (g_screen_off) screenOn();
    else              screenOff();
  } else if (k == PowerKey::LONG) {
    Serial.println(">>> herstarten (PWR lang)");
    if (g_screen_off) panel->displayOn();
    gfx->fillScreen(0x0000);
    drawCenteredText("...", LCD_HEIGHT / 2, 6, getGlobalEyeColor());
    gfx->flush();
    settings.tick(0xFFFFFFFF);   // instellingen eerst wegschrijven
    delay(300);
    ESP.restart();
  }
}

static int8_t g_say = -1;   // serial "say N": alsof het woord herkend is

static void tickVoice() {
  const uint32_t now = millis();
  if (g_listen_until_ms && (int32_t)(now - g_listen_until_ms) >= 0) {
    g_listen_until_ms = 0;
    Serial.println("[voice] luisteren voorbij");
  }
  voice::Command c = voice::take();
  const bool faked = g_say >= 0;   // serial "say": telt niet als schat
  if (faked) {
    c     = (voice::Command)g_say;
    g_say = -1;
    if (c != voice::Command::VULK) g_listen_until_ms = now + 1000;
  }
  if (c == voice::Command::NONE) return;

  if (c == voice::Command::VULK) {
    screenOn();   // scherm uit (#22): "Vulk" maakt hem weer wakker
    // Zijn naam: blaf, strak aankijken, en VOICE_LISTEN_MS luisteren (#24).
    Serial.println(">>> VULK (naam) -- luistert");
    if (!faked) treasure((uint8_t)c);
    noteInteraction();
    g_mode = AppMode::EYES;
    triggerEmotion(Emotion::NEUTRAL, VULK_STARE_MS, 1.0f);
    eyes.setLookTarget(0.0f, 0.0f);
    eyes.setAutoBlink(false);
    g_stare_until_ms  = now + VULK_STARE_MS;
    g_listen_until_ms = now + VOICE_LISTEN_MS;
    audio.consumeClap();   // een klap van ervoor telt niet (#41)
    // Geen blaf: de rand van het scherm licht op zolang hij luistert.
    return;
  }

  // Andere commando's alleen na "Vulk".
  if (!g_listen_until_ms) {
    Serial.printf("[voice] commando %d genegeerd (eerst \"Vulk\")\n", (int)c);
    return;
  }
  g_listen_until_ms = 0;   // een commando per "Vulk"
  if (!faked) treasure((uint8_t)c);
  g_stare_until_ms  = 0;
  eyes.setAutoBlink(true);
  noteInteraction();
  switch (c) {
    case voice::Command::STICK:
      Serial.println(">>> STICK (botten)");
      startOrbit(now, false);
      break;
    case voice::Command::PHOTOS:
      Serial.println(">>> PHOTOS");
      g_mode = AppMode::PHOTO;
      break;
    case voice::Command::CLOCK:
      Serial.println(">>> HEURE");
      openClock();
      break;
    case voice::Command::WEATHER:
      Serial.println(">>> METEO");
      g_mode = AppMode::WEATHER;
      break;
    case voice::Command::HUG:
      Serial.println(">>> CALIN (hartjes)");
      g_mode = AppMode::EYES;
      g_hug_start_ms = now;
      g_hug_active   = true;
      triggerEmotion(Emotion::LOVE, HUG_ANIM_MS, 0.3f);
      break;
    case voice::Command::WALK:
      Serial.println(">>> BALADE (wandeling)");
      g_mode = AppMode::WALK;
      g_walk_start_ms = now;
      break;
    case voice::Command::SCREAM:
      Serial.println(">>> CHOUCHOUTE (schreeuw)");
      g_mode = AppMode::SCREAM;
      g_scream_start_ms = now;
      break;
    case voice::Command::PIPI:
      Serial.println(">>> PIPI");
      startPipi(now);
      break;
    case voice::Command::SIT:
      Serial.println(">>> ASSIS");
      startSit(now);
      break;
    case voice::Command::CHEESE:
      Serial.println(">>> FROMAGE (kaas)");
      startOrbit(now, true);
      break;
    case voice::Command::KISS:   startScene(Scene::KISS);   break;
    case voice::Command::SLEEP:  startScene(Scene::SLEEP);  break;
    case voice::Command::COFFEE: startScene(Scene::COFFEE); break;
    case voice::Command::DANCE:  startScene(Scene::DANCE);  break;
    case voice::Command::KIBBLE: startScene(Scene::KIBBLE); break;
    case voice::Command::FOX:    startScene(Scene::FOX);    break;
    default:
      break;
  }
}

// Een bot: staafje met twee dubbele knobbels aan de uiteinden.
static void drawBone(float cx, float cy, float angle, uint16_t col) {
  const float L = 30.0f, T = 6.0f, K = 9.0f;   // halve lengte, halve dikte, knobbel
  const float dx = cosf(angle), dy = sinf(angle);   // as van het bot
  const float nx = -dy, ny = dx;                    // loodrecht erop
  const float ax = cx - dx * L, ay = cy - dy * L;
  const float bx = cx + dx * L, by = cy + dy * L;
  gfx->fillTriangle((int16_t)(ax + nx * T), (int16_t)(ay + ny * T),
                    (int16_t)(bx + nx * T), (int16_t)(by + ny * T),
                    (int16_t)(bx - nx * T), (int16_t)(by - ny * T), col);
  gfx->fillTriangle((int16_t)(ax + nx * T), (int16_t)(ay + ny * T),
                    (int16_t)(bx - nx * T), (int16_t)(by - ny * T),
                    (int16_t)(ax - nx * T), (int16_t)(ay - ny * T), col);
  for (int s = -1; s <= 1; s += 2) {
    gfx->fillCircle((int16_t)(ax + nx * K * 0.7f * s - dx * 3), (int16_t)(ay + ny * K * 0.7f * s - dy * 3), (int16_t)K, col);
    gfx->fillCircle((int16_t)(bx + nx * K * 0.7f * s + dx * 3), (int16_t)(by + ny * K * 0.7f * s + dy * 3), (int16_t)K, col);
  }
}

// Een punt gatenkaas: lichte bovenkant, voorkant met gaten.
static void drawCheese(float cx, float cy, float angle) {
  constexpr uint16_t TOP = 0xFF2E, FRONT = 0xFE25, HOLE = 0xDCC1;
  const float c = cosf(angle), s = sinf(angle);
  const auto X = [&](float x, float y) { return (int16_t)(cx + x * c - y * s); };
  const auto Y = [&](float x, float y) { return (int16_t)(cy + x * s + y * c); };
  const auto tri = [&](float x0, float y0, float x1, float y1, float x2, float y2, uint16_t col) {
    gfx->fillTriangle(X(x0, y0), Y(x0, y0), X(x1, y1), Y(x1, y1), X(x2, y2), Y(x2, y2), col);
  };
  tri(-40, -4, 24, -30, 38, -4, TOP);
  tri(-40, -4, 38, -4, 38, 24, FRONT);
  tri(-40, -4, 38, 24, -40, 24, FRONT);
  static const int8_t HOLES[][3] = {{-22, 10, 6}, {4, 4, 5}, {22, 13, 7}, {-2, 18, 4}, {16, -15, 4}};
  for (const auto& h : HOLES) gfx->fillCircle(X(h[0], h[1]), Y(h[0], h[1]), h[2], HOLE);
}

// Tekent de botten (of de kaas) bovenop de ogen; geeft false als de animatie voorbij is.
static bool drawStickAnimation() {
  const uint32_t t = millis() - g_stick_start_ms;
  if (t >= STICK_ANIM_MS) return false;
  const float cx = LCD_WIDTH / 2.0f;
  const float cy = LCD_HEIGHT / 2.0f - 30.0f;   // rond de kop (ogen staan hoger)
  const float base = (float)t / BONE_ORBIT_REV_MS * 2.0f * (float)M_PI;
  for (int i = 0; i < 3; i++) {
    const float a = base + i * 2.0f * (float)M_PI / 3.0f;
    const float x = cx + cosf(a) * BONE_ORBIT_R, y = cy + sinf(a) * BONE_ORBIT_R;
    if (g_stick_cheese) drawCheese(x, y, a * 2.0f);
    else                drawBone(x, y, a * 2.0f, BONE_COLOR);   // draait ook om zichzelf
    if (i == 0) eyes.setLookTarget(cosf(a) * 0.8f, sinf(a) * 0.8f);   // volgt bot 1
  }
  return true;
}

// --- "Calin" (#25): een lawine van hartjes die over het scherm valt ---------
static void drawHeart(int16_t cx, int16_t cy, int16_t r, uint16_t col) {
  // Twee cirkels + een driehoek met de punt naar beneden.
  gfx->fillCircle(cx - r / 2, cy - r / 4, r / 2 + 1, col);
  gfx->fillCircle(cx + r / 2, cy - r / 4, r / 2 + 1, col);
  gfx->fillTriangle(cx - r, cy - r / 8, cx + r, cy - r / 8, cx, cy + r, col);
}

// Tekent de hartjes bovenop de ogen; geeft false als de animatie voorbij is.
static bool drawHugAnimation() {
  const uint32_t t = millis() - g_hug_start_ms;
  if (t >= HUG_ANIM_MS) return false;
  constexpr int N = 36;
  static const uint16_t COLS[] = {0xF8B2, 0xF80A, 0xFB56, 0xE8E4, 0xFDB8};
  for (int i = 0; i < N; i++) {
    // Deterministische "random" per hartje: x, grootte, snelheid, start.
    const uint32_t h = (uint32_t)i * 2654435761u;
    const int16_t  x     = 20 + (int16_t)(h % 426);
    const int16_t  r     = 10 + (int16_t)((h >> 9) % 14);
    const float    speed = 0.14f + (float)((h >> 15) % 100) / 500.0f;   // px/ms
    const int32_t  delay = (int32_t)((h >> 20) % 2600);                // gespreid starten
    const int32_t  tt    = (int32_t)t - delay;
    if (tt < 0) continue;
    // Valt van boven naar onder en begint daarna opnieuw boven (lawine).
    const float y = fmodf(tt * speed, (float)(LCD_HEIGHT + 2 * r + 40)) - r - 20;
    const int16_t sway = (int16_t)(sinf((float)tt / 260.0f + i) * 10.0f);
    drawHeart(x + sway, (int16_t)y, r, COLS[i % 5]);
  }
  return true;
}

// --- "Balade" (#26): een shiba wandelt over een pad (zijaanzicht) -------------
static constexpr uint16_t WALK_SKY_TOP   = 0x5D7F;   // lichtblauw
static constexpr uint16_t WALK_SKY_LOW   = 0xAEDF;
static constexpr uint16_t WALK_HILL      = 0x4D6A;   // groen, ver weg
static constexpr uint16_t WALK_GRASS     = 0x3D07;
static constexpr uint16_t WALK_PATH      = 0xD5D1;   // zandpad
static constexpr uint16_t WALK_STONE     = 0xA48C;
static constexpr uint16_t SHIBA_RED      = 0xD3C7;   // rood-oranje vacht
static constexpr uint16_t SHIBA_CREAM    = 0xFF5A;   // crème (urajiro)
static constexpr uint16_t SHIBA_DARK     = 0x2104;

static void drawShiba(int16_t cx, int16_t cy, float phase) {
  const int16_t bob = (int16_t)(fabsf(sinf(phase)) * 3.0f);
  const int16_t by  = cy - bob;   // romp-midden
  // Poten: voor- en achterpaar zwaaien in tegenfase. Achterste poten eerst
  // (donkerder) zodat ze achter de romp lijken te staan.
  const float sw = sinf(phase) * 12.0f;
  struct Leg { int16_t x; float s; uint16_t c; };
  const Leg legs[] = {
    {(int16_t)(cx - 36), -sw, 0xA2C5}, {(int16_t)(cx + 30),  sw, 0xA2C5},   // ver
    {(int16_t)(cx - 30),  sw, SHIBA_RED}, {(int16_t)(cx + 36), -sw, SHIBA_RED}, // dichtbij
  };
  for (const auto& l : legs) {
    const int16_t fx = l.x + (int16_t)l.s;
    gfx->fillTriangle(l.x - 7, by + 8, l.x + 7, by + 8, fx + 6, by + 46, l.c);
    gfx->fillTriangle(l.x - 7, by + 8, fx - 6, by + 46, fx + 6, by + 46, l.c);
    gfx->fillRoundRect(fx - 7, by + 42, 14, 8, 4, SHIBA_CREAM);   // witte sokjes
  }
  // Krulstaart op de rug (ring met crème binnenkant).
  gfx->fillCircle(cx - 48, by - 26, 16, SHIBA_RED);
  gfx->fillCircle(cx - 46, by - 26, 7, SHIBA_CREAM);
  // Romp + crème buik.
  gfx->fillEllipse(cx, by, 58, 28, SHIBA_RED);
  gfx->fillEllipse(cx + 4, by + 14, 44, 12, SHIBA_CREAM);
  // Nek + kop.
  const int16_t hx = cx + 58, hy = by - 34 - bob;
  gfx->fillEllipse(cx + 42, by - 14, 22, 24, SHIBA_RED);
  // Oren (rechtop, driehoekig) met donkere binnenkant.
  gfx->fillTriangle(hx - 22, hy - 12, hx - 6, hy - 18, hx - 18, hy - 44, SHIBA_RED);
  gfx->fillTriangle(hx - 1, hy - 18, hx + 15, hy - 12, hx + 2, hy - 44, SHIBA_RED);
  gfx->fillTriangle(hx - 17, hy - 16, hx - 9, hy - 19, hx - 16, hy - 35, 0x8A22);
  gfx->fillCircle(hx, hy, 27, SHIBA_RED);
  // Snuit (crème) + wangen, neus, oog, glimlach.
  gfx->fillEllipse(hx + 22, hy + 9, 20, 13, SHIBA_CREAM);
  gfx->fillEllipse(hx + 4, hy + 14, 16, 10, SHIBA_CREAM);
  gfx->fillCircle(hx + 41, hy + 4, 5, SHIBA_DARK);       // neus
  gfx->fillCircle(hx + 8, hy - 6, 4, SHIBA_DARK);        // oog
  gfx->fillCircle(hx + 9, hy - 7, 1, 0xFFFF);            // glinstering
  gfx->drawLine(hx + 30, hy + 15, hx + 36, hy + 12, SHIBA_DARK);   // mondje
}

// Volledig scherm: lucht, heuvels (parallax), gras, pad met steentjes en de
// wandelende shiba in het midden. Geeft false als de wandeling voorbij is.
static bool renderWalk(uint32_t now) {
  // Gestart in dezelfde loop-iteratie (na het lezen van `now`): dan is
  // now < start. Signed verschil, anders loopt het onder en stopt het meteen.
  const int32_t dt = (int32_t)(now - g_walk_start_ms);
  const uint32_t t = dt < 0 ? 0 : (uint32_t)dt;
  if (t >= WALK_ANIM_MS) return false;
  const float ft = (float)t;
  // Lucht in banden (verloop).
  for (int b = 0; b < 8; b++) {
    const uint16_t c = (b < 4) ? WALK_SKY_TOP : WALK_SKY_LOW;
    gfx->fillRect(0, b * 35, LCD_WIDTH, 35, c);
  }
  gfx->fillCircle(330, 80, 28, 0xFF2A);   // zon
  // Heuvels: schuiven langzaam (ver weg).
  const int16_t hill_off = (int16_t)fmodf(ft * 0.02f, 300.0f);
  for (int i = -1; i < 4; i++) {
    gfx->fillCircle((int16_t)(i * 300 - hill_off + 120), 300, 120, WALK_HILL);
    gfx->fillCircle((int16_t)(i * 300 - hill_off + 270), 310, 90, 0x5DAC);
  }
  // Gras + pad.
  gfx->fillRect(0, 280, LCD_WIDTH, LCD_HEIGHT - 280, WALK_GRASS);
  gfx->fillRect(0, 318, LCD_WIDTH, 70, WALK_PATH);
  // Steentjes en graspollen schuiven mee met de loopsnelheid.
  const float speed = 0.09f;   // px/ms
  const int16_t off = (int16_t)fmodf(ft * speed, 120.0f);
  for (int i = -1; i < 6; i++) {
    const int16_t x = (int16_t)(i * 120 - off);
    gfx->fillEllipse(x + 30, 340, 7, 3, WALK_STONE);
    gfx->fillEllipse(x + 85, 368, 5, 2, WALK_STONE);
    gfx->fillTriangle(x + 60, 312, x + 64, 296, x + 68, 312, 0x2C85);   // graspol
    gfx->fillTriangle(x + 10, 410, x + 14, 392, x + 18, 410, 0x2C85);
  }
  // Shiba: de pootcyclus loopt synchroon met de grond (~0.6 s per pas).
  drawShiba(LCD_WIDTH / 2 - 20, 312, ft / 95.0f);
  return true;
}

// --- "Chouchoute" (#29): shiba-kop zoals de emoji 😱 ------------------------
// Vooraanzicht: rood-oranje kop met crème wangen (urajiro), de bovenkant
// trekt blauw weg zoals bij de emoji, wijd opengesperde ogen met kleine
// pupillen, lange open mond en de pootjes tegen de wangen. Hij trilt.
static uint16_t lerp565(uint16_t a, uint16_t b, float t) {
  const int ar = a >> 11, ag = (a >> 5) & 63, ab = a & 31;
  const int br = b >> 11, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) |
                    (int)(ab + (bb - ab) * t));
}

static bool renderScream(uint32_t now) {
  const int32_t dt = (int32_t)(now - g_scream_start_ms);
  const uint32_t t = dt < 0 ? 0 : (uint32_t)dt;
  if (t >= SCREAM_ANIM_MS) return false;
  const float ft = (float)t;
  // Inzoomen in de eerste 300 ms, daarna trillen.
  const float grow = ft < 300.0f ? 0.6f + 0.4f * ft / 300.0f : 1.0f;
  const int16_t jx = ft > 300.0f ? (int16_t)((esp_random() % 7) - 3) : 0;
  const int16_t jy = ft > 300.0f ? (int16_t)((esp_random() % 5) - 2) : 0;
  const int16_t cx = LCD_WIDTH / 2 + jx, cy = 250 + jy;
  const int16_t R = (int16_t)(140 * grow);
  auto S = [grow](int v) { return (int16_t)(v * grow); };

  gfx->fillScreen(0x0000);
  // Blauw trekt in 800 ms van boven naar beneden over de kop (tot ~45%).
  const float blue = ft < 800.0f ? ft / 800.0f : 1.0f;
  const uint16_t PALE_BLUE = 0x6D9F, FUR = SHIBA_RED;

  // Oren: driehoeken met donkere binnenkant (krijgen het blauw mee).
  const uint16_t ear = lerp565(FUR, PALE_BLUE, blue);
  gfx->fillTriangle(cx - S(130), cy - S(40), cx - S(40), cy - S(120), cx - S(120), cy - S(185), ear);
  gfx->fillTriangle(cx + S(130), cy - S(40), cx + S(40), cy - S(120), cx + S(120), cy - S(185), ear);
  gfx->fillTriangle(cx - S(112), cy - S(70), cx - S(62), cy - S(115), cx - S(110), cy - S(160), 0x8A22);
  gfx->fillTriangle(cx + S(112), cy - S(70), cx + S(62), cy - S(115), cx + S(110), cy - S(160), 0x8A22);

  // Kop: per rij tekenen zodat de bovenkant blauw verloopt.
  const int16_t blue_rows = (int16_t)(R * 0.9f * blue);
  for (int16_t y = -R; y <= R; y++) {
    const int16_t hw = (int16_t)sqrtf((float)(R * R - y * y));
    const int16_t from_top = y + R;
    uint16_t c = FUR;
    if (from_top < blue_rows) c = lerp565(PALE_BLUE, FUR, (float)from_top / (float)(blue_rows + 1));
    gfx->drawFastHLine(cx - hw, cy + y, 2 * hw + 1, c);
  }
  // Crème wangen en snuit (urajiro) + de crème stipjes boven de ogen.
  gfx->fillEllipse(cx - S(62), cy + S(62), S(62), S(52), SHIBA_CREAM);
  gfx->fillEllipse(cx + S(62), cy + S(62), S(62), S(52), SHIBA_CREAM);
  gfx->fillEllipse(cx, cy + S(80), S(70), S(58), SHIBA_CREAM);
  gfx->fillEllipse(cx - S(52), cy - S(70), S(14), S(8), SHIBA_CREAM);
  gfx->fillEllipse(cx + S(52), cy - S(70), S(14), S(8), SHIBA_CREAM);

  // Ogen: groot en wit, piepkleine pupillen die wat trillen.
  const int16_t ey = cy - S(22);
  for (int s = -1; s <= 1; s += 2) {
    const int16_t ex = cx + s * S(50);
    gfx->fillEllipse(ex, ey, S(30), S(38), 0xFFFF);
    gfx->drawEllipse(ex, ey, S(30), S(38), SHIBA_DARK);
    gfx->fillCircle(ex + (int16_t)((esp_random() % 3) - 1), ey + (int16_t)((esp_random() % 3) - 1),
                    S(6), SHIBA_DARK);
  }
  // Neus en lange open mond (donker, met roze tong onderin).
  gfx->fillEllipse(cx, cy + S(32), S(16), S(10), SHIBA_DARK);
  const int16_t mouth_h = (int16_t)(S(44) * (ft < 400.0f ? ft / 400.0f : 1.0f)) + 2;
  gfx->fillEllipse(cx, cy + S(96), S(22), mouth_h, SHIBA_DARK);
  gfx->fillEllipse(cx, cy + S(96) + mouth_h / 2, S(14), mouth_h / 3 + 1, 0xC2B0);

  // Pootjes tegen de wangen (crème, met teenlijntjes), armpjes van onderen.
  for (int s = -1; s <= 1; s += 2) {
    const int16_t px = cx + s * S(118), py = cy + S(64);
    gfx->fillTriangle(px - S(26), LCD_HEIGHT, px + S(26), LCD_HEIGHT, px, py, FUR);
    gfx->fillEllipse(px, py, S(30), S(40), SHIBA_CREAM);
    for (int k = -1; k <= 1; k++) {
      gfx->drawLine(px + k * S(10), py - S(36), px + k * S(10), py - S(20), 0xC5F1);
    }
  }
  return true;
}

static void tickPetting(uint32_t now) {
  static float   path_px        = 0.0f;
  static int16_t last_x         = 0;
  static int16_t last_y         = 0;
  static bool    emotion_by_pet = false;

  const bool touched = touch.isTouched();
  const bool allowed = (g_mode == AppMode::EYES);

  if (!touched || !allowed) {
    if (g_petting) {
      eyes.setLookTarget(0.0f, 0.0f);
      // Swipe/tap van dit loslaten hoort bij het aaien, niet bij navigatie.
      if (!touched && emotion_by_pet) g_suppress_touch_event = true;
      Serial.printf("[pet] einde (%.0f px)\n", path_px);
    }
    g_petting      = false;
    emotion_by_pet = false;
    path_px        = 0.0f;
    return;
  }

  const int16_t x = touch.touchX();
  const int16_t y = touch.touchY();

  if (!g_petting) {
    // touchDownMs() wordt in touch.tick(now) met dezelfde `now` gezet: geen onderloop.
    if (now - touch.touchDownMs() < PET_HOLD_MS) return;
    if (emotions.current() == Emotion::ANGRY) return;   // mokken: niet aaibaar
    g_petting = true;
    last_x    = x;
    last_y    = y;
    Serial.println("[pet] start");
  }

  const float dx = (float)(x - last_x);
  const float dy = (float)(y - last_y);
  path_px += sqrtf(dx * dx + dy * dy);
  last_x = x;
  last_y = y;

  // Ogen volgen de vinger: schermpositie -> kijkrichting in [-0.7, 0.7].
  float lx = (float)(x - LCD_WIDTH  / 2) / (LCD_WIDTH  / 2);
  float ly = (float)(y - LCD_HEIGHT / 2) / (LCD_HEIGHT / 2);
  lx = constrain(lx, -1.0f, 1.0f) * PET_LOOK_RANGE;
  ly = constrain(ly, -1.0f, 1.0f) * PET_LOOK_RANGE;
  eyes.setLookTarget(lx, ly);

  const Emotion cur = emotions.current();
  if (path_px >= PET_LOVE_PX) {
    if (cur != Emotion::LOVE) {
      Serial.println(">>> LOVE (aaien)");
      treasure(T_CARESS);
      triggerEmotion(Emotion::LOVE, PET_EMOTION_MS, 0.3f);
      emotion_by_pet = true;
    }
  } else if (path_px >= PET_HAPPY_PX) {
    if (cur != Emotion::HAPPY && cur != Emotion::LOVE) {
      Serial.println(">>> HAPPY (aaien)");
      triggerEmotion(Emotion::HAPPY, PET_EMOTION_MS, 0.12f);
      emotion_by_pet = true;
    }
  }
  // Emotie levend houden zolang er geaaid wordt.
  if (emotion_by_pet) {
    g_emotion_start_ms    = millis();
    g_emotion_duration_ms = PET_EMOTION_MS;
  }
}

// --- AMOLED-bescherming (#14) ----------------------------------------------
//   - dimmen na DIM_AFTER_MS zonder interactie, terug bij de eerste interactie
//     (touch, knop, pickup, clap, USB-event: alles wat noteInteraction() of
//     triggerEmotion() aanroept);
//   - elk module (klok, foto's, menu's) valt na MODULE_IDLE_RETURN_MS zonder
//     interactie terug naar de ogen (home); statische schermen branden ook
//     het snelst in;
//   - elke PIXEL_SHIFT_EVERY_MS verschuift de rustpositie van de ogen een paar
//     pixels (traag glijdend, zie EyeEngine::setBaseOffset).
static void tickScreenSaver(uint32_t now) {
  const uint32_t idle = millis() - g_last_interaction_ms;   // verse millis(): geen onderloop

  // Helderheid = instelling (app, #10), of gedimd na DIM_AFTER_MS.
  static bool    dimmed  = false;
  const bool want_dim = idle >= DIM_AFTER_MS;
  if (want_dim != dimmed) {
    dimmed = want_dim;
    Serial.printf("[scherm] %s\n", dimmed ? "gedimd" : "normaal");
  }
  uint8_t b = settings.brightness();
  if (g_thermal_hot && b > 80) b = 80;   // warm: minder stroom voor het scherm
  const uint8_t target = dimmed ? (b < BRIGHTNESS_DIM ? b : BRIGHTNESS_DIM) : b;
  if (target != g_applied_brightness) {
    g_applied_brightness = target;
    panel->setBrightness(target);
  }

  // Uitzondering: de muziek-hoes zolang er muziek speelt (#28).
  const bool music_on = g_mode == AppMode::MEDIA && phone::media().playing;
  if (g_mode != AppMode::EYES && !music_on && idle >= MODULE_IDLE_RETURN_MS) {
    Serial.println("[scherm] module idle -> ogen");
    g_mode = AppMode::EYES;   // tijd staat al in de RTC (handleTimeTap)
  }

  static uint32_t last_shift_ms = 0;
  if (now - last_shift_ms >= PIXEL_SHIFT_EVERY_MS) {
    last_shift_ms = now;
    const int16_t span = PIXEL_SHIFT_MAX_PX * 2 + 1;
    eyes.setBaseOffset((int16_t)(esp_random() % span) - PIXEL_SHIFT_MAX_PX,
                       (int16_t)(esp_random() % span) - PIXEL_SHIFT_MAX_PX);
  }
}

// Serial "film ms" (#50): stuurt het scherm op halve grootte mee, om de
// voorbeelden voor de app op te nemen. Per beeld: "\nFILM", tijd (4 bytes),
// lengte (4 bytes), dan RLE: aantal (1 byte) + kleur (2 bytes).
static uint32_t g_film_start_ms = 0, g_film_until_ms = 0;

static void tickFilm(uint32_t now) {
  static uint32_t last = 0;
  static uint8_t* buf  = nullptr;
  if (!g_film_until_ms || now - last < 80) return;
  last = now;
  if ((int32_t)(now - g_film_until_ms) >= 0) {
    g_film_until_ms = 0;
    Serial.print("\nFILMEND\n");
    heap_caps_free(buf);
    buf = nullptr;
    return;
  }
  constexpr int HALF = LCD_WIDTH / 2;
  if (!buf) buf = (uint8_t*)heap_caps_malloc(HALF * HALF * 3, MALLOC_CAP_SPIRAM);
  if (!buf) return;
  const uint16_t* fb = gfx->getFramebuffer();
  uint32_t n = 0;
  uint16_t run_c = 0;
  uint8_t  run_n = 0;
  auto put = [&]() {
    if (!run_n) return;
    buf[n++] = run_n;
    buf[n++] = run_c & 0xFF;
    buf[n++] = run_c >> 8;
  };
  for (int y = 0; y < HALF; y++) {
    for (int x = 0; x < HALF; x++) {
      const uint16_t c = fb[(y * 2) * LCD_WIDTH + x * 2];
      if (run_n && c == run_c && run_n < 255) { run_n++; continue; }
      put();
      run_c = c;
      run_n = 1;
    }
  }
  put();
  const uint32_t head[2] = {now - g_film_start_ms, n};
  Serial.print("\nFILM");
  Serial.write((const uint8_t*)head, 8);
  for (uint32_t i = 0; i < n;) i += Serial.write(buf + i, min((uint32_t)4096, n - i));
}

// Seriële console (115200 baud), regel per commando:
//   pupil on   -> shiba-ogen (iris-gradient + pupil + glimlicht)
//   pupil off  -> originele Lumo-capsules
// Wordt bewaard in NVS. Later ook instelbaar via de Android-app (#10).
static void tickSerialCommands() {
  static char    line[48];
  static uint8_t len = 0;
  while (Serial.available() > 0) {
    const char c = (char)Serial.read();
    if (c == '\r') continue;
    if (c != '\n') {
      if (len < sizeof(line) - 1) line[len++] = c;
      continue;
    }
    line[len] = '\0';
    len = 0;
    if (strcmp(line, "pupil on") == 0 || strcmp(line, "pupil off") == 0) {
      const bool on = (strcmp(line, "pupil on") == 0);
      setPupilStyle(on);
      settings.setPupilStyle(on);
      emotions.refresh(0.2f);
      Serial.printf("[pupil] shiba-ogen %s\n", on ? "aan" : "uit");
    } else if (strcmp(line, "voice") == 0) {
      voice::printStatus();
    } else if (strcmp(line, "rec") == 0) {
      voice::record();
    } else if (strcmp(line, "temp") == 0) {
      power_mgr.printDiag();
    } else if (strcmp(line, "mem") == 0) {
      printMem();
    } else if (strncmp(line, "thr ", 4) == 0) {
      const float thr = atof(line + 4);
      Serial.printf("[voice] drempel %.3f -> %d\n", thr, lumo_sr_set_threshold(thr));
    } else if (strcmp(line, "phon") == 0) {
      Serial.print(lumo_sr_debug_text());
    } else if (strcmp(line, "ble") == 0) {
      ble::printDiag();
    } else if (strcmp(line, "sleep") == 0) {
      goToDeepSleep();       // test: wakker worden via aanraken
    } else if (strcmp(line, "scream") == 0) {
      // Diagnose: chouchoute-animatie zonder spraak (#29).
      g_mode = AppMode::SCREAM;
      g_scream_start_ms = millis();
      noteInteraction();
    } else if (strcmp(line, "walk") == 0) {
      // Diagnose: balade-animatie zonder spraak (#26).
      g_mode = AppMode::WALK;
      g_walk_start_ms = millis();
      noteInteraction();
    } else if (strcmp(line, "pipi") == 0) {
      startPipi(millis());
      noteInteraction();
    } else if (strcmp(line, "sit") == 0) {
      startSit(millis());
      noteInteraction();
    } else if (strcmp(line, "cheese") == 0) {
      startOrbit(millis(), true);
      noteInteraction();
    } else if (strncmp(line, "scene ", 6) == 0) {
      const int s = atoi(line + 6);
      if (s >= 0 && s < (int)Scene::COUNT) startScene((Scene)s);
      noteInteraction();
    } else if (strncmp(line, "say ", 4) == 0) {
      g_say = (int8_t)atoi(line + 4);
    } else if (strncmp(line, "emo ", 4) == 0) {
      g_mode = AppMode::EYES;
      triggerEmotion((Emotion)constrain(atoi(line + 4), 0, 6), 3000, 0.3f);
    } else if (strncmp(line, "film ", 5) == 0) {
      g_film_start_ms = millis();
      g_film_until_ms = g_film_start_ms + constrain(atoi(line + 5), 100, 20000);
    } else if (strcmp(line, "boop") == 0) {
      g_mode = AppMode::EYES;
      startSneeze(millis());
    } else if (strncmp(line, "shot ", 5) == 0) {
      // Diagnose: "shot scene ms" tekent een frame en stuurt de framebuffer (ruw).
      unsigned s = 0, t = 0;
      if (sscanf(line + 5, "%u %u", &s, &t) == 2 && s < (unsigned)Scene::COUNT) {
        const Scene keep = g_scene;
        g_scene = (Scene)s;
        drawScene(t);
        g_scene = keep;
        eyes.invalidate();
        Serial.print("\nSHOT\n");
        const uint8_t* fb = (const uint8_t*)gfx->getFramebuffer();
        for (size_t i = 0; i < LCD_WIDTH * LCD_HEIGHT * 2;) {
          i += Serial.write(fb + i, min((size_t)4096, (size_t)(LCD_WIDTH * LCD_HEIGHT * 2 - i)));
        }
      }
    } else if (strcmp(line, "treat") == 0) {
      if (g_mode == AppMode::SIT) giveTreat(millis());
    } else if (strcmp(line, "sick") == 0) {
      g_mode = AppMode::SICK;
      g_sick_start_ms = millis();
      noteInteraction();
    } else if (strcmp(line, "imu") == 0) {
      const MotionSample& s = imu.lastSample();
      Serial.printf("[imu] %.2f %.2f %.2f | rechtop %.2f | omgekeerd %d | draai %.0f\n",
                    s.ax, s.ay, s.az, uprightness(), g_upside_down, imu.spinDegrees());
    } else if (strcmp(line, "day") == 0) {
      days::print();
      const time_t t = time(nullptr);
      struct tm tm_v;
      localtime_r(&t, &tm_v);
      Serial.printf("[dag] nu %02d/%02d/%04d %02d:%02d, klok %s\n", tm_v.tm_mday, tm_v.tm_mon + 1,
                    tm_v.tm_year + 1900, tm_v.tm_hour, tm_v.tm_min,
                    clock_rtc.trusted() ? "betrouwbaar" : "ONBEKEND");
    } else if (strncmp(line, "day ", 4) == 0) {
      // "day 25/12 Joyeux Noel"; zonder tekst = wissen.
      unsigned d = 0, mo = 0;
      int used = 0;
      const int n = sscanf(line + 4, "%u/%u %n", &d, &mo, &used);
      const bool ok = n == 2 && days::set(mo, d, used ? line + 4 + used : "");
      Serial.println(ok ? "[dag] opgeslagen" : "[dag] ongeldig");
    } else if (strncmp(line, "i2c ", 4) == 0) {
      // Diagnose: "i2c w AA RR VV" / "i2c r AA RR" (hex).
      char op = 0;
      unsigned a = 0, r = 0, v = 0;
      const int n = sscanf(line + 4, "%c %x %x %x", &op, &a, &r, &v);
      if (op == 'w' && n == 4) {
        Wire.beginTransmission((uint8_t)a); Wire.write((uint8_t)r); Wire.write((uint8_t)v);
        Serial.printf("[i2c] w %02X %02X %02X -> %d\n", a, r, v, Wire.endTransmission());
      } else if (op == 'r' && n >= 3) {
        Wire.beginTransmission((uint8_t)a); Wire.write((uint8_t)r); Wire.endTransmission(false);
        Wire.requestFrom((uint8_t)a, (uint8_t)1);
        Serial.printf("[i2c] r %02X %02X = %02X\n", a, r, Wire.available() ? Wire.read() : 0xEE);
      }
    } else if (line[0] != '\0') {
      Serial.println("[cmd] onbekend; gebruik: pupil on|off, voice, phon, rec, walk, pipi, sit, treat, sick, imu, day, i2c r|w, ble, mem, temp, sleep");
    }
  }
}

// Partiele flush (#18): stuur alleen rechthoek (x,y,w,h) in canvas-coords
// naar het paneel. De framebuffer staat in paneel-orientatie (rotatie 0), dus
// de hoeken worden eerst omgerekend zoals Arduino_Canvas::writePixelPreclipped
// dat doet. CO5300 wil een even kolom/rij-start en even breedte/hoogte.
static void flushRect(int16_t x, int16_t y, int16_t w, int16_t h) {
  uint16_t* fb = gfx->getFramebuffer();
  if (!fb || w <= 0 || h <= 0) return;
  const int16_t mx = LCD_WIDTH - 1, my = LCD_HEIGHT - 1;
  const int16_t xa = x, ya = y, xb = x + w - 1, yb = y + h - 1;
  int16_t c0, r0, c1, r1;   // kolommen/rijen in de framebuffer
  switch (gfx->getRotation()) {
    case 1:  c0 = my - yb; c1 = my - ya; r0 = xa;      r1 = xb;      break;
    case 2:  c0 = mx - xb; c1 = mx - xa; r0 = my - yb; r1 = my - ya; break;
    case 3:  c0 = ya;      c1 = yb;      r0 = mx - xb; r1 = mx - xa; break;
    default: c0 = xa;      c1 = xb;      r0 = ya;      r1 = yb;      break;
  }
  c0 &= ~1; r0 &= ~1;                  // start even
  c1 |= 1;  r1 |= 1;                   // eind oneven -> even breedte/hoogte
  if (c1 > LCD_WIDTH - 1)  c1 = LCD_WIDTH - 1;
  if (r1 > LCD_HEIGHT - 1) r1 = LCD_HEIGHT - 1;
  const uint16_t fw = c1 - c0 + 1, fh = r1 - r0 + 1;

  panel->startWrite();
  panel->writeAddrWindow(c0, r0, fw, fh);
  if (fw == LCD_WIDTH) {
    panel->writePixels(fb + (int32_t)r0 * LCD_WIDTH, (uint32_t)fw * fh);
  } else {
    for (int16_t r = r0; r <= r1; r++) {
      panel->writePixels(fb + (int32_t)r * LCD_WIDTH + c0, fw);
    }
  }
  panel->endWrite();
}

// Render-meting (alleen EYES): gemiddelde en max van render() en flush()
// in µs, elke 5 s naar serial. Doel uit de spec: render() < 15 ms.
static void noteRenderTiming(uint32_t render_us, uint32_t flush_us, uint32_t now) {
  static uint32_t sum_r = 0, sum_f = 0, max_r = 0, max_f = 0, frames = 0;
  static uint32_t last_log_ms = 0;
  sum_r += render_us; sum_f += flush_us; frames++;
  if (render_us > max_r) max_r = render_us;
  if (flush_us  > max_f) max_f = flush_us;
  if (now - last_log_ms >= 5000) {
    if (frames > 0) {
      Serial.printf("[perf] pupil=%d render gem %lu us max %lu us | flush gem %lu us max %lu us | %lu frames\n",
                    getPupilStyle(),
                    (unsigned long)(sum_r / frames), (unsigned long)max_r,
                    (unsigned long)(sum_f / frames), (unsigned long)max_f,
                    (unsigned long)frames);
    }
    sum_r = sum_f = max_r = max_f = frames = 0;
    last_log_ms = now;
  }
}

// Vingerafdruk (FNV-1a) van alle state die een menu-scherm visueel bepaalt.
// Verandert de key, dan tekent loop() het scherm opnieuw; anders blijft het
// laatste frame gewoon op het AMOLED staan. Nieuwe state die een scherm
// toont? Voeg hem hier toe, anders ververst het scherm niet.
static uint32_t menuScreenKey() {
  uint32_t h = 2166136261u;
  auto mix = [&h](uint32_t v) {
    for (int i = 0; i < 4; i++) {
      h ^= (v >> (i * 8)) & 0xFF;
      h *= 16777619u;
    }
  };
  mix(static_cast<uint32_t>(g_mode));
  mix(static_cast<uint32_t>(i18n::current()));
  mix(settings.orientation());

  switch (g_mode) {
    case AppMode::MENU:
      // Batterij-icoon volgt de lading (#37).
      mix(g_power.valid);
      mix(g_power.percent);
      break;
    case AppMode::BATTERY:
      // Spanning wordt met 2 decimalen getoond -> 10 mV resolutie volstaat.
      mix(g_power.valid);
      mix(g_power.percent);
      mix(g_power.voltage_mv / 10);
      mix(g_power.is_charging);
      mix(g_power.vbus_present);
      break;
    case AppMode::VOLUME:
      mix(audio.getVolume());
      break;
    case AppMode::COLOR:
      mix(getGlobalEyeColor());
      break;
    case AppMode::TIME: {
      // Scherm toont hh:mm + datum -> per minuut verversen is genoeg.
      mix(g_edit_field);
      mix(static_cast<uint32_t>(time(nullptr) / 60));
      break;
    }
    case AppMode::CLOCK:
      // Seconde-ring -> elke seconde verversen; accentkleur = oogkleur.
      mix(static_cast<uint32_t>(time(nullptr)));
      mix(getGlobalEyeColor());
      break;
    case AppMode::PHOTO:
      mix(static_cast<uint32_t>(g_photo_index));
      mix(photos::version());
      break;
    case AppMode::AGENDA:
      // Nieuwe gegevens; per minuut voor "bijna" en voorbije afspraken.
      mix(phone::version());
      mix(static_cast<uint32_t>(time(nullptr) / 60));
      mix(getGlobalEyeColor());
      break;
    case AppMode::MEDIA:
      mix(phone::version());
      mix(getGlobalEyeColor());
      break;
    case AppMode::WEATHER:
      // Nieuwe data van de telefoon; per minuut voor "offline".
      mix(weather::version());
      mix(static_cast<uint32_t>(time(nullptr) / 60));
      mix(getGlobalEyeColor());
      break;
    default:
      break;   // MENU / SETTINGS / LANGUAGE / ORIENTATION: taal + rotatie volstaan
  }
  return h;
}

void loop() {
  const uint32_t now = millis();

  imu.tick(now);
  touch.tick(now);
  tickPowerEvents(now);
  tickThermal(now);
  tickPowerKey(now);
  tickIdleLook(now);
  settings.tick(now);
  tickSerialCommands();
  tickBootButton(now);
  tickDayMessage(now);

  // Interactie-activiteit detecteren voor het deep-sleep timeout.
  if (imu.peekEvent() != MotionEvent::NONE || touch.peekEvent() != TouchEvent::NONE ||
      touch.isTouched()) {
    noteInteraction();
  }

  // Deep sleep als er geen USB is en Lumo lang genoeg idle is -- in elke mode,
  // anders bleef een open menu de accu leegtrekken. Instellingen worden in
  // goToDeepSleep() geflusht en de tijd staat al in de RTC (zie handleTimeTap).
  const bool on_battery = g_power.valid && !g_power.vbus_present && !g_power.is_charging;
  // LET OP: verse millis() i.p.v. `now`. noteInteraction()/triggerEmotion()
  // zetten g_last_interaction_ms met millis() NA het begin van deze frame;
  // `now - last` zou dan onderlopen (~4 miljard ms) en Lumo direct laten slapen.
  // Op een dag met een bericht (#41) blijft hij wakker, tot de accu op 20 % is.
  const bool stay_awake = g_day_msg.length() && g_power.percent > 20;
  if (on_battery && !stay_awake && millis() - g_last_interaction_ms > SLEEP_TIMEOUT_MS) {
    goToDeepSleep();
  }

  // Scherm uit (#22): niets tekenen, aanraken/oppakken/klappen negeren. Alleen
  // de stem ("Vulk") en de PWR-knop maken hem wakker; BLE blijft bijwerken.
  if (g_screen_off) {
    imu.consumeEvent();
    touch.consumeEvent();
    if (audio.clapPending()) audio.consumeClap();
    if (g_nap && touch.isTouched()) {   // uit "dodo" ook met een aai wakker
      screenOn();
      g_suppress_touch_event = true;
      triggerEmotion(Emotion::SURPRISED, SURPRISED_DURATION_MS, 1.0f);
      return;
    }
    tickVoice();
    tickBle(now);
    const uint32_t frame_ms = millis() - now;
    if (frame_ms < 20) delay(20 - frame_ms);
    return;
  }

  tickUpsideDown(now);
  // Misselijk (#41): het schudden hoort erbij, niet ook nog schrikken.
  if (g_mode == AppMode::SICK) imu.consumeEvent();

  // IMU pickup werkt in elk scherm: een schrikmoment overschrijft alles.
  if (imu.peekEvent() == MotionEvent::PICKED_UP) {
    imu.consumeEvent();
    Serial.println(">>> SCARED (pickup)");
    treasure(T_PICKUP);
    g_mode = AppMode::EYES;
    triggerEmotion(Emotion::SCARED, SCARED_DURATION_MS, 1.0f);
    eyes.shake(14, 1200);
    // Geen blaf meer bij schudden: alleen de ogen (blaf blijft voor boosheid).
  }

  if (imu.peekEvent() == MotionEvent::SPUN) {
    imu.consumeEvent();
    Serial.println(">>> TOUPIE (duizelig)");
    treasure(T_SPIN);
    noteInteraction();
    startScene(Scene::DIZZY);
  }

  if (g_mode != AppMode::SCENE || g_scene != Scene::DANCE) audio.stopDance();
  tickPeek(now);
  tickVoice();
  tickBle(now);
  tickAgendaReminder(now);

  // Klappen telt alleen terwijl hij luistert, na "Vulk" (#41): dan blaft hij.
  if (audio.clapPending()) {
    audio.consumeClap();
    if (g_listen_until_ms) {
      Serial.println(">>> BLAF (klap na Vulk)");
      treasure(T_CLAP);
      g_listen_until_ms = 0;
      g_stare_until_ms  = 0;
      eyes.setAutoBlink(true);
      g_mode = AppMode::EYES;
      triggerEmotion(Emotion::HAPPY, SURPRISED_DURATION_MS, 0.3f);
      audio.playScream();   // de blaf
    }
  }

  // Aaien (#7) voor de event-routering: bij loslaten na een aai-emotie
  // wordt het eventuele swipe-event hieronder ingeslikt.
  if (!tickBoop(now)) tickPetting(now);

  // Touch events routeren op basis van huidige mode.
  const TouchEvent te = touch.peekEvent();
  if (te != TouchEvent::NONE) {
    touch.consumeEvent();
    if (g_suppress_touch_event) {
      Serial.println("[pet] swipe na aaien genegeerd");
    } else {
      switch (g_mode) {
        case AppMode::EYES:     handleEyesInput(te);         break;
        case AppMode::MENU:     handleMenuInput(te);         break;
        case AppMode::SETTINGS: handleSettingsMenuInput(te); break;
        case AppMode::CLOCK:    handleClockInput(te);        break;
        case AppMode::PHOTO:    handlePhotoInput(te);        break;
        case AppMode::WEATHER:  handleWeatherInput(te);      break;
        case AppMode::AGENDA:   handleAgendaInput(te);       break;
        case AppMode::MEDIA:    handleMediaInput(te);        break;
        case AppMode::WALK:     g_mode = AppMode::EYES;      break;   // tik = stoppen
        case AppMode::SCREAM:   g_mode = AppMode::EYES;      break;
        case AppMode::PIPI:     g_mode = AppMode::EYES;      break;
        case AppMode::SCENE:    handleSceneInput();          break;
        case AppMode::SICK:     g_mode = AppMode::EYES;      break;
        case AppMode::SIT:      handleSitInput(te);          break;
        default:                handleSubscreenInput(te);    break;
      }
    }
  }
  g_suppress_touch_event = false;   // geldt alleen voor de loslaat-frame

  tickScreenSaver(now);

  // Live drag in COLOR-mode: hue updaten terwijl vinger over de ring sleept.
  if (g_mode == AppMode::COLOR) {
    handleColorDrag();
  }
  // Live drag in VOLUME-mode: volume updaten tijdens slepen op de slider.
  if (g_mode == AppMode::VOLUME) {
    handleVolumeDrag();
  }

  // Terug naar idle na emotie-duration. Kies SLEEPY als accu leeg, anders
  // NEUTRAL. SLEEPY zelf triggeren we niet opnieuw want dat is al de idle.
  if (g_mode == AppMode::EYES &&
      emotions.current() != Emotion::NEUTRAL &&
      emotions.current() != Emotion::SLEEPY &&
      // Verse millis(): triggerEmotion() kan deze frame al na `now` hebben
      // gezet, dan zou `now - start` onderlopen en de emotie direct stoppen.
      millis() - g_emotion_start_ms >= g_emotion_duration_ms) {
    emotions.setEmotion(g_battery_low ? Emotion::SLEEPY : Emotion::NEUTRAL, 0.06f);
  }
  // Accu hersteld / opgeladen: wakker worden uit SLEEPY.
  if (g_mode == AppMode::EYES &&
      emotions.current() == Emotion::SLEEPY && !g_battery_low) {
    emotions.setEmotion(Emotion::NEUTRAL, 0.06f);
  }
  // Accu leeg terwijl we NEUTRAL zijn: val direct in slaap.
  if (g_mode == AppMode::EYES &&
      emotions.current() == Emotion::NEUTRAL && g_battery_low) {
    emotions.setEmotion(Emotion::SLEEPY, 0.06f);
  }

  // Render op basis van mode. De ogen animeren continu; menu-schermen zijn
  // statisch en worden alleen opnieuw getekend + geflusht (~434 KB over QSPI)
  // als hun inhoud verandert -- zie menuScreenKey().
  static uint32_t s_last_menu_key = 0;
  static bool     s_menu_drawn    = false;
  if (g_mode == AppMode::SCREAM) {
    if (renderScream(now)) {
      gfx->flush();
    } else {
      g_mode = AppMode::EYES;   // terug naar de ogen, nog even geschrokken
      triggerEmotion(Emotion::SCARED, SCARED_DURATION_MS, 1.0f);
    }
    s_menu_drawn    = true;
    s_last_menu_key = 0;
  } else if (g_mode == AppMode::WALK) {
    // Animatie over het hele scherm: elke frame tekenen + volledig flushen.
    if (renderWalk(now)) {
      gfx->flush();
    } else {
      g_mode = AppMode::EYES;   // wandeling voorbij: terug naar de ogen
    }
    s_menu_drawn    = true;     // canvas bevat de scene: ogen straks volledig wissen
    s_last_menu_key = 0;
  } else if (g_mode == AppMode::SCENE) {
    if (renderScene()) gfx->flush();
    s_menu_drawn    = true;
    s_last_menu_key = 0;
  } else if (g_mode == AppMode::PIPI || g_mode == AppMode::SIT || g_mode == AppMode::SICK) {
    bool busy;
    if (g_mode == AppMode::SIT) {
      busy = renderSit(now);
    } else {
      const bool    pipi = g_mode == AppMode::PIPI;
      const int32_t dt   = (int32_t)(now - (pipi ? g_pipi_start_ms : g_sick_start_ms));
      const uint32_t t   = dt < 0 ? 0 : (uint32_t)dt;
      busy = pipi ? t < PIPI_ANIM_MS
                  : t < SICK_MAX_MS && (g_upside_down || t < 2500);   // even natrillen
      if (busy && pipi) scenes::drawPipi(gfx, t);
      if (busy && !pipi) scenes::drawSick(gfx, t);
    }
    if (busy) gfx->flush();
    else      g_mode = AppMode::EYES;
    s_menu_drawn    = true;
    s_last_menu_key = 0;
  } else if (g_mode == AppMode::EYES) {
    eyes.tick(now);
    // Na een menu staat er nog andere inhoud op de canvas: volledig wissen.
    // De botten (#16) vallen buiten de bounding box van de ogen: tijdens de
    // animatie en de frame erna dus ook volledig wissen + flushen.
    static bool s_overlay_prev = false;
    // Botten / hartjes / luister-ring vallen buiten de ogen: volledig wissen.
    const bool overlay = g_stick_active || g_hug_active || g_listen_until_ms || g_sneeze_ms;
    if (s_menu_drawn || overlay || s_overlay_prev) eyes.invalidate();
    s_overlay_prev = overlay;
    const uint32_t t0 = micros();
    eyes.render();
    if (g_day_msg.length()) drawDayMessage(now);
    if (g_stick_active && !drawStickAnimation()) {
      g_stick_active = false;
      eyes.setLookTarget(0.0f, 0.0f);
    }
    if (g_hug_active && !drawHugAnimation()) g_hug_active = false;
    if (g_sneeze_ms && g_sneezed) scenes::drawSneeze(gfx, millis() - g_sneeze_ms - SNEEZE_AFTER_MS);
    if (g_listen_until_ms) {
      // Luistert na "Vulk" (#24): dunne ring langs de rand in de themakleur.
      gfx->fillArc(LCD_WIDTH / 2, LCD_HEIGHT / 2, LCD_WIDTH / 2 - 2,
                   LCD_WIDTH / 2 - 9, 0, 360, getGlobalEyeColor());
    }
    const uint32_t t1 = micros();
    const auto& d = eyes.dirty();
    if (d.full) gfx->flush();
    else        flushRect(d.x, d.y, d.w, d.h);
    // De lampjes van het boompje (#44) vallen buiten de ogen: apart flushen,
    // alleen als ze wisselen.
    static uint32_t s_tree_phase = 0;
    if (g_day_msg == DAY_TREE && now / scenes::TREE_BLINK_MS != s_tree_phase) {
      s_tree_phase = now / scenes::TREE_BLINK_MS;
      if (!d.full) {
        flushRect(LCD_WIDTH / 2 - scenes::TREE_W / 2 - 6, DAY_TREE_Y - 3,
                  scenes::TREE_W + 12, scenes::TREE_H + 6);
      }
    }
    noteRenderTiming(t1 - t0, micros() - t1, now);
    s_menu_drawn = false;   // bij terugkeer naar een menu altijd hertekenen
  } else {
    const uint32_t key = menuScreenKey();
    if (!s_menu_drawn || key != s_last_menu_key) {
      switch (g_mode) {
        case AppMode::MENU:        renderMenu();              break;
        case AppMode::BATTERY:     renderBattery();           break;
        case AppMode::VOLUME:      renderVolumeScreen();      break;
        case AppMode::COLOR:       renderColorPicker();       break;
        case AppMode::SETTINGS:    renderSettings();          break;
        case AppMode::TIME:        renderTimeScreen();        break;
        case AppMode::LANGUAGE:    renderLanguageScreen();    break;
        case AppMode::ORIENTATION: renderOrientationScreen(); break;
        case AppMode::CLOCK:       renderClock();             break;
        case AppMode::PHOTO:       renderPhoto();             break;
        case AppMode::WEATHER:     renderWeather();           break;
        case AppMode::AGENDA:      renderAgenda();            break;
        case AppMode::MEDIA:       renderMedia();             break;
        case AppMode::EYES:
        case AppMode::WALK:
        case AppMode::SCREAM:
        case AppMode::PIPI:
        case AppMode::SCENE:
        case AppMode::SIT:
        case AppMode::SICK:        break;   // hierboven afgehandeld
      }
      gfx->flush();
      s_last_menu_key = key;
      s_menu_drawn    = true;
    }
  }

  tickFilm(millis());

  // Frame-cap op ~50 fps: wacht alleen het restant van 20 ms sinds het begin
  // van deze frame. (Vroeger werd vanaf het einde van de vorige frame gemeten,
  // dus dt ~ 0 en kwam er elke frame 20 ms bovenop -- #18.)
  const uint32_t frame_ms = millis() - now;
  if (frame_ms < 20) { delay(20 - frame_ms); }
}
