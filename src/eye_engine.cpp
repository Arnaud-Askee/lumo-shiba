#include "eye_engine.h"

#include <Arduino.h>
#include <math.h>

#include "heart_icon.h"

namespace {

inline float clampf(float v, float lo, float hi) {
  return v < lo ? lo : (v > hi ? hi : v);
}
inline float lerpf(float a, float b, float t) { return a + (b - a) * t; }
inline int16_t lerpi(int16_t a, int16_t b, float t) {
  return static_cast<int16_t>(lroundf(lerpf(a, b, t)));
}

inline float easeInOut(float t) {
  t = clampf(t, 0.0f, 1.0f);
  return t * t * (3.0f - 2.0f * t);
}

constexpr uint32_t BLINK_DURATION_MS = 220;

// Globale verticale basis-offset: ogen hoger dan schermmidden zodat ze
// op "ooghoogte" voelen. Per emotie ligt bovenop deze offset nog een kleine
// preset-afhankelijke vertical_off (bv SLEEPY zakt iets, HAPPY gaat iets omhoog).
constexpr int16_t EYE_BASE_Y_OFFSET = -30;

// --- Shiba-ogen (pupil_style) ---------------------------------------------
constexpr uint16_t PUPIL_COLOR      = 0x2901;   // zeer donker bruin
constexpr uint16_t IRIS_HIGHLIGHT   = 0xFF96;   // bleekgeel (255,240,180) voor nep-gradient
constexpr float    PUPIL_BASE_DY    = 8.0f;     // pupil in rust iets onder het midden
constexpr float    PUPIL_TRAVEL_X   = 18.0f;    // max pupil-verplaatsing binnen het oog
constexpr float    PUPIL_TRAVEL_Y   = 12.0f;
constexpr float    HIGHLIGHT_FOLLOW = 0.60f;    // glimlicht volgt pupil voor 60 %
constexpr float    EYE_LOOK_FACTOR  = 0.50f;    // heel oog beweegt nog maar 50 % mee
constexpr float    SMILE_ARC_THICKNESS = 0.45f; // dikte lach-boog t.o.v. kapstraal

}  // namespace

// Lineaire menging van twee RGB565-kleuren: t=0 -> a, t=1 -> b.
uint16_t blend565(uint16_t a, uint16_t b, float t) {
  t = clampf(t, 0.0f, 1.0f);
  const int ar = (a >> 11) & 0x1F, ag = (a >> 5) & 0x3F, ab = a & 0x1F;
  const int br = (b >> 11) & 0x1F, bg = (b >> 5) & 0x3F, bb = b & 0x1F;
  const int r = ar + (int)lroundf((br - ar) * t);
  const int g = ag + (int)lroundf((bg - ag) * t);
  const int bl = ab + (int)lroundf((bb - ab) * t);
  return (uint16_t)((r << 11) | (g << 5) | bl);
}

EyeEngine::EyeEngine(Arduino_GFX* gfx) : _gfx(gfx) {}

void EyeEngine::begin() {
  _last_tick_ms = millis();
  scheduleNextAutoBlink(_last_tick_ms);
}

void EyeEngine::snapTo(const EyeParams& p) {
  _current = p;
  _target = p;
}

void EyeEngine::setTarget(const EyeParams& t, float lerp_rate) {
  _target = t;
  _lerp_rate = clampf(lerp_rate, 0.01f, 1.0f);
}

void EyeEngine::blink() {
  _blink_active = true;
  _blink_start_ms = millis();
}

void EyeEngine::shake(int16_t amplitude_px, uint32_t duration_ms) {
  _shake_amplitude   = amplitude_px;
  _shake_start_ms    = millis();
  _shake_duration_ms = duration_ms;
}

void EyeEngine::setLookTarget(float x, float y) {
  if (x < -1.0f) x = -1.0f; if (x > 1.0f) x = 1.0f;
  if (y < -1.0f) y = -1.0f; if (y > 1.0f) y = 1.0f;
  _target.look_x = x;
  _target.look_y = y;
  // Snappy saccade: snellere lerp dan de default emotie-transities, zodat
  // de blik-verandering er scherp uitziet.
  _lerp_rate = 0.25f;
}

void EyeEngine::scheduleNextAutoBlink(uint32_t now_ms) {
  // Knipper elke 1.5-3.5 sec -- net wat vaker dan menselijk gemiddelde, zodat
  // blinks ook samenvallen met look-bewegingen op verschillende momenten.
  _next_autoblink_ms = now_ms + 1500 + (esp_random() % 2001);
}

void EyeEngine::tick(uint32_t now_ms) {
  // Signed verschil: rollover-safe, en de deadline wordt na elke blink
  // opnieuw gepland zodat hij nooit ver in het verleden ligt.
  if (_auto_blink && !_blink_active && (int32_t)(now_ms - _next_autoblink_ms) >= 0) {
    blink();
  }

  // Frame-rate onafhankelijke lerp: corrigeer stap voor verstreken tijd.
  uint32_t dt_ms = now_ms - _last_tick_ms;
  _last_tick_ms = now_ms;
  if (dt_ms == 0) dt_ms = 1;
  float alpha = _lerp_rate * (dt_ms / 16.67f);
  alpha = clampf(alpha, 0.0f, 1.0f);

  lerpCurrentToward(_target, alpha);
  _cross = lerpf(_cross, _cross_target, clampf(0.25f * (dt_ms / 16.67f), 0.0f, 1.0f));

  // Pixel-shift: heel traag (~ seconden) naar de nieuwe rustpositie glijden,
  // zodat de verschuiving tegen inbranden niet opvalt.
  const float shift_a = clampf(0.01f * (dt_ms / 16.67f), 0.0f, 1.0f);
  _base_x = lerpf(_base_x, (float)_base_target_x, shift_a);
  _base_y = lerpf(_base_y, (float)_base_target_y, shift_a);

  // Knipper-curve: 0..0.5 dichtgaan, 0.5..1 openen.
  // Bij peak komen de oogleden naar elkaar toe tot net voor het midden,
  // zodat er een smalle horizontale stripe (breedte van het oog) zichtbaar
  // blijft = typisch "oog dicht" cartoon-look.
  if (_blink_active) {
    // blink() zet _blink_start_ms met millis(), wat later kan zijn dan de
    // now_ms van deze frame: dan zou het verschil onderlopen en de blink
    // direct eindigen. Negatief verschil = blink net gestart = 0.
    const int32_t diff = (int32_t)(now_ms - _blink_start_ms);
    uint32_t elapsed = diff < 0 ? 0u : (uint32_t)diff;
    if (elapsed >= BLINK_DURATION_MS) {
      _blink_active = false;
      scheduleNextAutoBlink(now_ms);
    } else {
      float t = static_cast<float>(elapsed) / BLINK_DURATION_MS;
      float closed = (t < 0.5f) ? easeInOut(t * 2.0f) : easeInOut((1.0f - t) * 2.0f);

      // Oogleden "ontmoeten" elkaar op openness ~0.52: elk lid bedekt 48%
      // van de eye-hoogte, gap in het midden = 4% van de hoogte (~5 px op
      // een radius_y van 65). Dat is een duidelijk streepje.
      const float LINE_MEET_OPENNESS = 0.52f;

      // Clamp: nooit OPENER maken dan het target. Belangrijk voor emoties
      // waar een lid al verder dicht staat dan 0.52 (bv. SLEEPY).
      const float peak_top = _target.openness_top < LINE_MEET_OPENNESS
                             ? _target.openness_top : LINE_MEET_OPENNESS;
      const float peak_bot = _target.openness_bot < LINE_MEET_OPENNESS
                             ? _target.openness_bot : LINE_MEET_OPENNESS;

      _current.openness_top = lerpf(_target.openness_top, peak_top, closed);
      _current.openness_bot = lerpf(_target.openness_bot, peak_bot, closed);
    }
  }
}

void EyeEngine::lerpCurrentToward(const EyeParams& t, float a) {
  _current.radius_x       = lerpi(_current.radius_x,      t.radius_x,      a);
  _current.radius_y       = lerpi(_current.radius_y,      t.radius_y,      a);
  _current.eye_spacing    = lerpi(_current.eye_spacing,   t.eye_spacing,   a);
  _current.vertical_off   = lerpi(_current.vertical_off,  t.vertical_off,  a);
  _current.brow_intensity = lerpf(_current.brow_intensity, t.brow_intensity, a);
  _current.look_x         = lerpf(_current.look_x,         t.look_x,         a);
  _current.look_y         = lerpf(_current.look_y,         t.look_y,         a);

  if (!_blink_active) {
    _current.openness_top = lerpf(_current.openness_top, t.openness_top, a);
    _current.openness_bot = lerpf(_current.openness_bot, t.openness_bot, a);
  }

  _current.pupil_scale    = lerpf(_current.pupil_scale,    t.pupil_scale,    a);
  _current.smile          = lerpf(_current.smile,          t.smile,          a);

  _current.color_eye   = t.color_eye;
  _current.color_bg    = t.color_bg;
  _current.heart_shape = t.heart_shape;
  _current.pupil_style = t.pupil_style;
}

// Iris-details in shiba-stijl, getekend bovenop de iris-capsule en ONDER de
// oogleden/wenkbrauw (die drawEye() daarna tekent en dus alles netjes afdekken).
//   1. nep-gradient: 2 lichtere ellipsen, verschoven naar linksboven
//   2. pupil: donkerbruine ellips, ~58 % van het oog, iets naar onder,
//      verschuift binnen het oog met de kijkrichting (begrensd)
//   3. glimlicht: witte ellips linksboven de pupil, volgt de pupil voor 60 %
void EyeEngine::drawIrisDetails(int16_t cx, int16_t cy, const EyeParams& p) {
  const float rx = p.radius_x;
  const float ry = p.radius_y;

  // 1. Nep-gradient. offset + straal <= ~0.9 van het oog -> blijft binnen de iris.
  _gfx->fillEllipse(cx - (int16_t)lroundf(rx * 0.08f), cy - (int16_t)lroundf(ry * 0.10f),
                    (int16_t)lroundf(rx * 0.80f), (int16_t)lroundf(ry * 0.80f),
                    blend565(p.color_eye, IRIS_HIGHLIGHT, 0.18f));
  _gfx->fillEllipse(cx - (int16_t)lroundf(rx * 0.16f), cy - (int16_t)lroundf(ry * 0.20f),
                    (int16_t)lroundf(rx * 0.55f), (int16_t)lroundf(ry * 0.55f),
                    blend565(p.color_eye, IRIS_HIGHLIGHT, 0.35f));

  // 2. Pupil.
  const float prx = rx * 0.58f * p.pupil_scale;
  const float pry = ry * 0.58f * p.pupil_scale;
  if (prx < 3.0f) return;   // pupil (bijna) weg, bv. lach-ogen: ook geen glimlicht

  // Verplaatsing binnen het oog: basis +8 px naar onder, kijkrichting
  // +-18 px (x) en +-12 px (y). Elliptisch begrensd zodat de pupil-ellips
  // altijd volledig binnen de iris blijft (2 px marge).
  const float look_px = p.look_x * PUPIL_TRAVEL_X;
  const float look_py = p.look_y * PUPIL_TRAVEL_Y;
  float dx = look_px;
  float dy = PUPIL_BASE_DY + look_py;
  const float ax = rx - prx - 2.0f;
  const float ay = ry - pry - 2.0f;
  if (ax <= 0.0f || ay <= 0.0f) {
    dx = 0.0f;
    dy = 0.0f;
  } else {
    const float n = (dx * dx) / (ax * ax) + (dy * dy) / (ay * ay);
    if (n > 1.0f) {
      const float s = 1.0f / sqrtf(n);
      dx *= s;
      dy *= s;
    }
  }
  _gfx->fillEllipse(cx + (int16_t)lroundf(dx), cy + (int16_t)lroundf(dy),
                    (int16_t)lroundf(prx), (int16_t)lroundf(pry), PUPIL_COLOR);

  // 3. Glimlicht: vaste plek linksboven de (rust)pupil, beweegt voor 60 %
  // mee met de pupil-verplaatsing -> diepte-effect.
  const float hx = -prx * 0.40f + (dx)                 * HIGHLIGHT_FOLLOW;
  const float hy = PUPIL_BASE_DY - pry * 0.45f + (dy - PUPIL_BASE_DY) * HIGHLIGHT_FOLLOW;
  _gfx->fillEllipse(cx + (int16_t)lroundf(hx), cy + (int16_t)lroundf(hy),
                    (int16_t)lroundf(rx * 0.22f), (int16_t)lroundf(ry * 0.22f), 0xFFFF);
}

void EyeEngine::drawEye(int16_t cx, int16_t cy, const EyeParams& p, bool is_left) {
  // Hart-vorm via bitmap: 100x100 PNG met alpha, geimporteerd als RGB565 +
  // 1-bit alpha mask. We blitten pixel-voor-pixel en skippen transparante.
  if (p.heart_shape) {
    const int16_t x0 = cx - heart_W / 2;
    const int16_t y0 = cy - heart_H / 2;
    for (int16_t py = 0; py < heart_H; py++) {
      for (int16_t px = 0; px < heart_W; px++) {
        const int idx  = py * heart_W + px;
        const uint8_t byte = heart_mask[idx >> 3];
        const uint8_t bit  = 0x80 >> (idx & 7);
        if (byte & bit) {
          _gfx->drawPixel(x0 + px, y0 + py, heart_rgb565[idx]);
        }
      }
    }
    return;
  }

  // Capsule-vorm: rechte verticale flanken, halve-cirkel caps boven/onder.
  // Cornerradius = radius_x zorgt dat de hoeken volledige halve cirkels worden
  // en de middelste sectie strakke verticale lijnen heeft.
  const int16_t x = cx - p.radius_x;
  const int16_t y = cy - p.radius_y;
  const int16_t w = p.radius_x * 2;
  const int16_t h = p.radius_y * 2;
  int16_t r = p.radius_x;
  const int16_t r_max = (w < h ? w : h) / 2;
  if (r > r_max) r = r_max;   // clampen wanneer radius_x >= radius_y
  _gfx->fillRoundRect(x, y, w, h, r, p.color_eye);

  // Shiba-stijl: gradient + pupil + glimlicht, ONDER oogleden en wenkbrauw.
  if (p.pupil_style) {
    drawIrisDetails(cx, cy, p);
  }

  // Oogleden: zwarte rechthoeken die de ovaal van boven/onder afdekken.
  // Bounding box van de ovaal: cy-radius_y .. cy+radius_y, cx-radius_x .. cx+radius_x.
  // +2 marge horizontaal tegen ellipse-stair-stepping aan de rand.
  const int16_t eye_top    = cy - p.radius_y;
  const int16_t eye_bot    = cy + p.radius_y;
  const int16_t diameter_y = p.radius_y * 2;
  const int16_t rect_x     = cx - p.radius_x - 2;
  const int16_t rect_w     = p.radius_x * 2 + 4;

  const int16_t top_h = static_cast<int16_t>(lroundf((1.0f - p.openness_top) * diameter_y));
  if (top_h > 0) {
    _gfx->fillRect(rect_x, eye_top, rect_w, top_h, p.color_bg);
  }

  const int16_t bot_h = static_cast<int16_t>(lroundf((1.0f - p.openness_bot) * diameter_y));
  if (bot_h > 0) {
    _gfx->fillRect(rect_x, eye_bot - bot_h, rect_w, bot_h, p.color_bg);
  }

  // Lach-ogen (^ ^): onderlid als boog. Een achtergrond-ellips met dezelfde
  // vorm als de bovenste kap van de iris, naar onder verschoven, plus een
  // rechthoek eronder. Wat overblijft is een gelijkmatig dikke iris-boog.
  // smile=0 -> ellips ligt volledig onder het oog (onzichtbaar).
  if (p.smile > 0.01f) {
    const int16_t cap_r  = (p.radius_y > p.radius_x) ? p.radius_x : p.radius_y;
    const int16_t cap_cy = eye_top + cap_r;               // middelpunt bovenste kap
    const float   hidden = (float)(eye_bot + cap_r - cap_cy);  // ellips-top op oogbodem
    const float   arc    = SMILE_ARC_THICKNESS * cap_r;   // dikte van de boog
    const int16_t lid_cy = cap_cy + (int16_t)lroundf(hidden * (1.0f - p.smile) + arc * p.smile);
    _gfx->fillEllipse(cx, lid_cy, cap_r + 3, cap_r, p.color_bg);
    if (eye_bot + 2 > lid_cy) {
      _gfx->fillRect(rect_x, lid_cy, rect_w, eye_bot + 2 - lid_cy, p.color_bg);
    }
  }

  // Schuine wenkbrauw: zwarte driehoek die diagonaal over de bovenkant valt.
  // Voor links-oog: van outer (links) hoog naar inner (rechts) laag -> driehoek
  //   covert de upper-right hoek (inner boven-corner dalend).
  // Voor rechts-oog: spiegelbeeld; driehoek covert upper-left hoek.
  if (p.brow_intensity > 0.01f) {
    const int16_t top   = eye_top - 2;
    const int16_t left  = rect_x;
    const int16_t right = rect_x + rect_w;
    const int16_t reach = static_cast<int16_t>(lroundf(p.brow_intensity * p.radius_y * 1.3f));
    if (is_left) {
      _gfx->fillTriangle(left,  top,
                         right, top,
                         right, top + reach,
                         p.color_bg);
    } else {
      _gfx->fillTriangle(left,  top,
                         right, top,
                         left,  top + reach,
                         p.color_bg);
    }
  }
}

// Bounding box (inclusief) van alles wat drawEye() voor 1 oog tekent, met
// een paar pixels marge (oogleden +2, lach-ellips +3, wenkbrauw -2).
void EyeEngine::eyeBounds(int16_t cx, int16_t cy, const EyeParams& p,
                          int16_t& x0, int16_t& y0, int16_t& x1, int16_t& y1) const {
  constexpr int16_t M = 4;
  if (p.heart_shape) {
    x0 = cx - heart_W / 2 - M;  x1 = cx - heart_W / 2 + heart_W + M;
    y0 = cy - heart_H / 2 - M;  y1 = cy - heart_H / 2 + heart_H + M;
  } else {
    x0 = cx - p.radius_x - M;   x1 = cx + p.radius_x + M;
    y0 = cy - p.radius_y - M;   y1 = cy + p.radius_y + M;
  }
}

void EyeEngine::render() {
  // Shake: amplitude decayt lineair naar 0 over de duration.
  int16_t shake_dx = 0, shake_dy = 0;
  if (_shake_amplitude > 0 && _shake_duration_ms > 0) {
    const uint32_t elapsed = millis() - _shake_start_ms;
    if (elapsed < _shake_duration_ms) {
      const float remaining = 1.0f - (float)elapsed / _shake_duration_ms;
      const int16_t amp = (int16_t)(_shake_amplitude * remaining);
      if (amp > 0) {
        shake_dx = (int16_t)(esp_random() % (amp * 2 + 1)) - amp;
        shake_dy = (int16_t)(esp_random() % (amp * 2 + 1)) - amp;
      }
    } else {
      _shake_amplitude = 0;
    }
  }

  // Kijkrichting: beide ogen als geheel verschuiven in de look-richting.
  // Zonder pupillen is dit de beste manier om "kijken naar X" te tonen.
  // Met pupillen (shiba-stijl) doet de pupil het meeste werk en beweegt het
  // oog zelf nog maar voor 50 % mee. Harten (LOVE) blijven zoals vroeger.
  const float look_factor =
      (_current.pupil_style && !_current.heart_shape) ? EYE_LOOK_FACTOR : 1.0f;
  const int16_t look_dx = (int16_t)lroundf(_current.look_x * 32.0f * look_factor);
  const int16_t look_dy = (int16_t)lroundf(_current.look_y * 20.0f * look_factor);

  const int16_t base_dx = (int16_t)lroundf(_base_x);
  const int16_t base_dy = (int16_t)lroundf(_base_y);
  const int16_t cx   = _gfx->width()  / 2 + shake_dx + look_dx + base_dx;
  const int16_t cy   = _gfx->height() / 2 + EYE_BASE_Y_OFFSET
                       + _current.vertical_off + shake_dy + look_dy + base_dy;
  const int16_t half = _current.eye_spacing / 2 - (int16_t)lroundf(_cross * 8.0f);

  // Partiele clear: alleen de unie van de vorige en huidige bounding box
  // wissen; de rest van de canvas is al achtergrond. Scheelt de fillScreen
  // van 434 KB PSRAM en (via dirty()) het grootste deel van de flush.
  int16_t x0, y0, x1, y1, bx0, by0, bx1, by1;
  eyeBounds(cx - half, cy, _current, x0, y0, x1, y1);
  eyeBounds(cx + half, cy, _current, bx0, by0, bx1, by1);
  if (bx0 < x0) x0 = bx0;
  if (by0 < y0) y0 = by0;
  if (bx1 > x1) x1 = bx1;
  if (by1 > y1) y1 = by1;
  const int16_t W = _gfx->width(), H = _gfx->height();
  if (x0 < 0) x0 = 0;
  if (y0 < 0) y0 = 0;
  if (x1 > W - 1) x1 = W - 1;
  if (y1 > H - 1) y1 = H - 1;

  if (_full_clear || _current.color_bg != _prev_bg) {
    _gfx->fillScreen(_current.color_bg);
    _dirty = {0, 0, W, H, true};
    _full_clear = false;
  } else {
    const int16_t ux0 = x0 < _prev_x0 ? x0 : _prev_x0;
    const int16_t uy0 = y0 < _prev_y0 ? y0 : _prev_y0;
    const int16_t ux1 = x1 > _prev_x1 ? x1 : _prev_x1;
    const int16_t uy1 = y1 > _prev_y1 ? y1 : _prev_y1;
    _dirty = {ux0, uy0, (int16_t)(ux1 - ux0 + 1), (int16_t)(uy1 - uy0 + 1), false};
    _gfx->fillRect(_dirty.x, _dirty.y, _dirty.w, _dirty.h, _current.color_bg);
  }
  _prev_x0 = x0; _prev_y0 = y0; _prev_x1 = x1; _prev_y1 = y1;
  _prev_bg = _current.color_bg;

  EyeParams l = _current, r = _current;
  l.look_x += _cross * 1.6f;
  r.look_x -= _cross * 1.6f;
  l.look_y += _cross * 0.6f;
  r.look_y += _cross * 0.6f;
  drawEye(cx - half, cy, l, /*is_left=*/true);
  drawEye(cx + half, cy, r, /*is_left=*/false);
}
