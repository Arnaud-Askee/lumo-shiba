#pragma once

#include <Arduino_GFX_Library.h>
#include <stdint.h>

// Classic orange RGB565 (255, 165, 0).
static constexpr uint16_t LUMO_ORANGE = 0xFD20;

// Lineaire menging van twee RGB565-kleuren: t=0 -> a, t=1 -> b.
uint16_t blend565(uint16_t a, uint16_t b, float t);

// Parameters die het uiterlijk van de (ovale, pupil-loze) ogen beschrijven.
// De EyeEngine lerpt tussen current en target, zodat overgangen vloeiend zijn.
struct EyeParams {
  // Ovaalvorm (pixels): horizontale en verticale straal.
  // Voor een "0"-vorm: radius_y > radius_x.
  int16_t  radius_x      = 45;
  int16_t  radius_y      = 65;

  // Afstand tussen de twee oogcentra (pixels).
  int16_t  eye_spacing   = 170;

  // Verticale positie-offset t.o.v. schermmidden (negatief = omhoog).
  int16_t  vertical_off  = 0;

  // Openheid van de ogen: 0.0 = lid volledig dicht, 1.0 = volledig open.
  // Expressies komen vooral van hier + uit de ovaal-verhouding.
  float    openness_top  = 1.0f;
  float    openness_bot  = 1.0f;

  // Schuine wenkbrauw over de bovenkant van het oog. 0 = geen brow,
  // 1 = diep-schuine brow (outer hoog, inner laag -> wijzend naar de neus).
  float    brow_intensity = 0.0f;

  // Kijkrichting (-1..+1). Zonder pupillen schuiven we het oog zelf in die
  // richting om "kijken naar links/rechts/boven/onder" te simuleren.
  float    look_x        = 0.0f;
  float    look_y        = 0.0f;

  // Vervang ovaal door hart-vorm (bv. bij LOVE-emotie bij USB-plug).
  bool     heart_shape   = false;

  // Shiba-stijl: iris met nep-gradient, pupil en glimlicht die binnen het oog
  // de kijkrichting volgen. false = originele Lumo-capsules (exact als vroeger).
  bool     pupil_style   = false;

  // Pupilgrootte t.o.v. de basis (58 % van het oog). Wordt gelerpt, zodat
  // de pupil vloeiend groeit/krimpt bij emotiewissels (HAPPY 1.10, SCARED 0.75).
  float    pupil_scale   = 1.0f;

  // "Lach-ogen" (^ ^): 0 = geen, 1 = onderlid als boog die het oog van onder
  // afdekt tot er alleen een iris-boog over is. Gelerpt -> vloeiende overgang.
  float    smile         = 0.0f;

  // Kleuren (RGB565).
  uint16_t color_eye     = LUMO_ORANGE;
  uint16_t color_bg      = 0x0000;
};

class EyeEngine {
 public:
  EyeEngine(Arduino_GFX* gfx);

  void begin();

  // Zet nieuwe doelparameters. EyeEngine interpoleert er vloeiend naartoe.
  void setTarget(const EyeParams& target, float lerp_rate = 0.15f);

  // Direct naar een toestand springen zonder animatie (bijv. bij boot).
  void snapTo(const EyeParams& p);

  // Trigger een knipper-animatie (~140ms dicht-open).
  void blink();

  // Auto-blink aan/uit. Aan = willekeurig knipperen elke 3-6 sec.
  void setAutoBlink(bool enabled) { _auto_blink = enabled; }

  // Korte trilanimatie: random x/y offset op de oogcentra.
  // amplitude_px: maximale verschuiving per frame
  // duration_ms: totale duur; amplitude neemt lineair af naar 0.
  void shake(int16_t amplitude_px, uint32_t duration_ms);

  // Update alleen de kijkrichting van het doel; wordt via de lerp
  // vloeiend naar dit punt bewogen.
  void setLookTarget(float x, float y);

  // Scheel kijken (#48): 0 = normaal, 1 = beide pupillen naar de neus.
  void setCross(float v) { _cross_target = v; }

  // Pixel-shift tegen AMOLED-inbranden (#14): verschuif de rustpositie van
  // beide ogen een paar pixels. Glijdt traag naar het nieuwe doel.
  void setBaseOffset(int16_t dx, int16_t dy) { _base_target_x = dx; _base_target_y = dy; }

  // Update animatie-state (doet geen render).
  void tick(uint32_t now_ms);

  // Teken huidige state naar de gfx (typisch een Canvas die daarna geflusht wordt).
  void render();

  // Partiele flush (#18): render() wist en tekent alleen de bounding box van
  // de ogen (unie van vorige en huidige frame). dirty() geeft die rechthoek
  // in canvas-coords; full=true betekent dat het hele scherm gewist is.
  struct DirtyRect { int16_t x, y, w, h; bool full; };
  const DirtyRect& dirty() const { return _dirty; }
  // Forceer bij de volgende render() een volledige clear (bv. na een menu
  // of rotatie: de rest van de canvas bevat dan nog andere inhoud).
  void invalidate() { _full_clear = true; }

  const EyeParams& current() const { return _current; }
  const EyeParams& target()  const { return _target;  }

 private:
  Arduino_GFX* _gfx;

  EyeParams _current;
  EyeParams _target;
  float     _lerp_rate = 0.15f;
  float     _cross = 0.0f, _cross_target = 0.0f;

  bool      _blink_active     = false;
  uint32_t  _blink_start_ms   = 0;
  bool      _auto_blink       = true;
  uint32_t  _next_autoblink_ms = 0;

  uint32_t  _last_tick_ms = 0;

  // Pixel-shift (AMOLED): huidige en doel-offset van de rustpositie.
  float     _base_x = 0.0f, _base_y = 0.0f;
  int16_t   _base_target_x = 0, _base_target_y = 0;

  // Shake state
  int16_t   _shake_amplitude   = 0;
  uint32_t  _shake_start_ms    = 0;
  uint32_t  _shake_duration_ms = 0;

  // Partiele flush: bounding box van de vorige frame.
  bool      _full_clear = true;
  int16_t   _prev_x0 = 0, _prev_y0 = 0, _prev_x1 = 0, _prev_y1 = 0;
  uint16_t  _prev_bg = 0;
  DirtyRect _dirty{0, 0, 0, 0, true};

  void eyeBounds(int16_t cx, int16_t cy, const EyeParams& p,
                 int16_t& x0, int16_t& y0, int16_t& x1, int16_t& y1) const;
  void lerpCurrentToward(const EyeParams& t, float alpha);
  void scheduleNextAutoBlink(uint32_t now_ms);
  void drawEye(int16_t cx, int16_t cy, const EyeParams& p, bool is_left);
  void drawIrisDetails(int16_t cx, int16_t cy, const EyeParams& p);
};
