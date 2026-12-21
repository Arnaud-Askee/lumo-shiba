#include "scenes.h"

#include <Arduino.h>
#include <math.h>

// Animaties van #48: bisou, dodo, café, danse, croquette, toupie, cache-cache, renard.
// Zelfde shiba-kop als "assis", hier als losse functie met schaal.
namespace scenes {
namespace {

constexpr uint16_t rgb(uint32_t c) {
  return (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

constexpr uint16_t RED   = rgb(0xD67839);
constexpr uint16_t RED_D = rgb(0xBE652B);
constexpr uint16_t EAR   = rgb(0x884510);
constexpr uint16_t CREAM = rgb(0xFFEAD2);
constexpr uint16_t DARK  = rgb(0x201C20);
constexpr uint16_t MOUTH = rgb(0x7A2A22);
constexpr uint16_t PINK  = rgb(0xF29A8E);
constexpr uint16_t WHITE = 0xFFFF;
constexpr float    TAU   = 2.0f * (float)M_PI;

float clamp01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }
// Verloop 0..1 tussen t0 en t1, zacht aan beide kanten.
float ease(float t, float t0, float t1) {
  const float u = clamp01((t - t0) / (t1 - t0));
  return u * u * (3.0f - 2.0f * u);
}

void limb(Arduino_GFX* g, float x0, float y0, float x1, float y1, float r, uint16_t c) {
  const float dx = x1 - x0, dy = y1 - y0;
  const float len = sqrtf(dx * dx + dy * dy);
  g->fillCircle((int16_t)x0, (int16_t)y0, (int16_t)r, c);
  g->fillCircle((int16_t)x1, (int16_t)y1, (int16_t)r, c);
  if (len < 1.0f) return;
  const float nx = -dy / len * r, ny = dx / len * r;
  g->fillTriangle(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, c);
  g->fillTriangle(x0 + nx, y0 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, c);
}

void curve(Arduino_GFX* g, float x0, float y0, float cx, float cy, float x1, float y1,
           float r, uint16_t c) {
  constexpr int N = 8;
  float px = x0, py = y0;
  for (int i = 1; i <= N; i++) {
    const float u = (float)i / N, v = 1.0f - u;
    const float x = v * v * x0 + 2 * v * u * cx + u * u * x1;
    const float y = v * v * y0 + 2 * v * u * cy + u * u * y1;
    limb(g, px, py, x, y, r, c);
    px = x;
    py = y;
  }
}

void heart(Arduino_GFX* g, float cx, float cy, float r, uint16_t c) {
  g->fillCircle(cx - r / 2, cy - r / 4, r / 2 + 1, c);
  g->fillCircle(cx + r / 2, cy - r / 4, r / 2 + 1, c);
  g->fillTriangle(cx - r, cy - r / 8, cx + r, cy - r / 8, cx, cy + r, c);
}

// Achtste noot; bol linksonder op (x, y).
void note(Arduino_GFX* g, float x, float y, float s, uint16_t c) {
  g->fillEllipse(x, y, 9 * s, 7 * s, c);
  g->fillRect(x + 6 * s, y - 36 * s, 4 * s, 36 * s, c);
  limb(g, x + 8 * s, y - 35 * s, x + 21 * s, y - 24 * s, 3 * s, c);
}

enum Eyes  { OPEN, HAPPY, SHUT, HALF, WIDE, SPIRAL };
enum Mouth { SMILE, AGAPE, KISS, TONGUE, FLAT };

struct Head {
  float x = 233, y = 166, s = 1;   // midden van de kop, schaal (1 = straal 88)
  Eyes  eyes  = OPEN;
  Mouth mouth = SMILE;
  float open  = 1;                 // AGAPE: hoe ver open; TONGUE: hoe ver uit
  float look  = 0, look_y = 0;     // pixels bij schaal 1
  bool  blush = false;
  float spin  = 0;                 // SPIRAL
};

void head(Arduino_GFX* g, const Head& h) {
  auto X = [&](float x) { return h.x + (x - 233) * h.s; };
  auto Y = [&](float y) { return h.y + (y - 166) * h.s; };
  auto E = [&](float x, float y, float rx, float ry, uint16_t c) {
    g->fillEllipse((int16_t)X(x), (int16_t)Y(y), (int16_t)(rx * h.s), (int16_t)(ry * h.s), c);
  };
  auto T = [&](float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
    g->fillTriangle(X(x0), Y(y0), X(x1), Y(y1), X(x2), Y(y2), c);
  };
  auto C = [&](float x0, float y0, float cx, float cy, float x1, float y1, float r, uint16_t c) {
    curve(g, X(x0), Y(y0), X(cx), Y(cy), X(x1), Y(y1), r * h.s, c);
  };
  T(150, 124, 154, 36, 220, 92, RED);
  T(316, 124, 312, 36, 246, 92, RED);
  T(164, 104, 167, 60, 199, 90, EAR);
  T(302, 104, 299, 60, 267, 90, EAR);
  E(233, 166, 88, 88, RED);
  E(197, 204, 38, 32, CREAM);
  E(269, 204, 38, 32, CREAM);
  E(233, 214, 44, 37, CREAM);
  E(200, 112, 11, 6, CREAM);
  E(266, 112, 11, 6, CREAM);
  if (h.blush) {
    E(176, 188, 15, 9, PINK);
    E(290, 188, 15, 9, PINK);
  }

  for (int s = -1; s <= 1; s += 2) {
    const float ex = 233 + s * 33.0f, ey = 154;
    switch (h.eyes) {
      case OPEN:
        E(ex + h.look, ey + h.look_y, 14, 17, DARK);
        E(ex + h.look - 5, ey + h.look_y - 7, 5, 5, WHITE);
        break;
      case HALF: {
        E(ex, ey, 14, 17, DARK);
        E(ex, ey - 11, 18, 13, RED);   // zwaar bovenlid
        C(ex - 16, ey + 1, ex, ey - 2, ex + 16, ey + 1, 2.5f, DARK);
        break;
      }
      case HAPPY: C(ex - 16, ey + 6, ex, ey - 16, ex + 16, ey + 6, 3.5f, DARK); break;
      case SHUT:  C(ex - 16, ey, ex, ey + 18, ex + 16, ey, 3.5f, DARK); break;
      case WIDE:
        E(ex, ey - 2, 25, 29, WHITE);
        E(ex + h.look, ey - 2 + h.look_y, 17, 20, DARK);
        E(ex + h.look - 6, ey - 10 + h.look_y, 6, 6, WHITE);
        break;
      case SPIRAL: {
        E(ex, ey - 2, 27, 29, WHITE);
        float px = ex, py = ey - 2;
        for (int i = 1; i <= 26; i++) {
          const float a = i * 0.55f + s * h.spin, r = i * 0.92f;
          const float x = ex + cosf(a) * r, y = ey - 2 + sinf(a) * r;
          limb(g, X(px), Y(py), X(x), Y(y), 2 * h.s, DARK);
          px = x;
          py = y;
        }
        break;
      }
    }
  }

  E(233, 190, 13, 9, DARK);
  switch (h.mouth) {
    case SMILE:
    case TONGUE:
      if (h.mouth == TONGUE) {
        const float len = 6 + 16 * h.open;
        E(233, 214 + len / 2, 11, len, rgb(0xF0787A));
        E(233, 206, 14, 6, CREAM);
      }
      C(209, 208, 221, 222, 233, 208, 3, DARK);
      C(233, 208, 245, 222, 257, 208, 3, DARK);
      break;
    case AGAPE:
      E(233, 212 + 11 * h.open, 9 + 13 * h.open, 3 + 21 * h.open, MOUTH);
      if (h.open > 0.5f) E(233, 212 + 24 * h.open, 12 * h.open, 8 * h.open, rgb(0xF0787A));
      break;
    case KISS:
      E(233, 210, 10, 7, rgb(0xD8455A));
      E(233, 219, 9, 7, rgb(0xD8455A));
      C(226, 214, 233, 216, 240, 214, 1.5f, MOUTH);
      break;
    case FLAT:
      C(215, 212, 233, 206, 251, 212, 3, DARK);
      break;
  }
}

// Lippenafdruk op het scherm: donkere plooien en lichte vlekjes erin.
void lips(Arduino_GFX* g, float cx, float cy, float s) {
  constexpr uint16_t LIP = rgb(0xD61F45), FOLD = rgb(0xA8122F);
  auto E = [&](float x, float y, float rx, float ry, uint16_t c) {
    g->fillEllipse(cx + x * s, cy + y * s, rx * s, ry * s, c);
  };
  // Bovenlip: twee bogen met een kuiltje, onderlip: een brede boog.
  E(-24, -17, 30, 17, LIP);
  E(24, -17, 30, 17, LIP);
  g->fillTriangle(cx - 78 * s, cy - 2 * s, cx - 30 * s, cy - 31 * s, cx - 20 * s, cy - 2 * s, LIP);
  g->fillTriangle(cx + 78 * s, cy - 2 * s, cx + 30 * s, cy - 31 * s, cx + 20 * s, cy - 2 * s, LIP);
  E(0, 18, 52, 22, LIP);
  g->fillTriangle(cx - 76 * s, cy + 5 * s, cx - 20 * s, cy + 5 * s, cx - 34 * s, cy + 34 * s, LIP);
  g->fillTriangle(cx + 76 * s, cy + 5 * s, cx + 20 * s, cy + 5 * s, cx + 34 * s, cy + 34 * s, LIP);
  // Een paar plooien, naar buiten waaierend, en een glans.
  for (int i = -2; i <= 2; i++) {
    const float x = i * 17.0f, h = 9.0f - fabsf((float)i) * 2.0f;
    limb(g, cx + x * s, cy - 9 * s, cx + x * 1.12f * s, cy - (9 + h) * s, 1.2f * s, FOLD);
    limb(g, cx + x * 0.9f * s, cy + 14 * s, cx + x * 1.05f * s, cy + (14 + h) * s, 1.2f * s, FOLD);
  }
  E(-26, -23, 9, 3, rgb(0xF0627C));
  E(14, 31, 12, 3, rgb(0xF0627C));
}

}  // namespace

// --- Bisou ----------------------------------------------------------------------
void drawKiss(Arduino_GFX* g, uint32_t t) {
  constexpr uint16_t BG = rgb(0xFFDCE4);
  g->fillScreen(BG);
  for (int i = 0; i < 7; i++) {   // zachte hartjes op de achtergrond
    const float a = i * TAU / 7 + 0.3f;
    heart(g, 233 + cosf(a) * 185, 225 + sinf(a) * 185, 15, rgb(0xFFC2D0));
  }
  constexpr float HIT = 1500;     // zijn neus raakt het scherm
  Head h;
  h.y     = 226;
  h.s     = 0.95f + 1.0f * ease(t, 500, HIT) - 0.85f * ease(t, HIT + 250, HIT + 900);
  h.y    += 6 * ease(t, 500, HIT);
  h.blush = t > 400;
  if (t < 600)            { h.eyes = OPEN;  h.mouth = SMILE; }
  else if (t < HIT + 350) { h.eyes = SHUT;  h.mouth = KISS; }
  else                    { h.eyes = HAPPY; h.mouth = SMILE; }
  head(g, h);
  if (t < HIT) return;
  // De afdruk blijft op het glas staan en hartjes vliegen eruit weg.
  const float e = (float)(t - HIT);
  const float pop = 1.0f + 0.25f * (1.0f - ease(e, 0, 220));
  static const uint16_t COLS[] = {rgb(0xF0436A), rgb(0xFF7F9E), rgb(0xE0244F)};
  for (int i = 0; i < 9; i++) {
    const float a = i * TAU / 9 + 0.2f, r = 60 + e * (0.075f + (i % 3) * 0.02f);
    if (r < 240) heart(g, 233 + cosf(a) * r, 250 + sinf(a) * r, 10 + (i % 3) * 4, COLS[i % 3]);
  }
  // Schuin, op zijn wang: het gezicht blijft zichtbaar.
  lips(g, 322, 318, 0.85f * pop);
}

// --- Dodo -------------------------------------------------------------------------
void drawSleep(Arduino_GFX* g, uint32_t t) {
  g->fillScreen(rgb(0x14203F));
  g->fillCircle(330, 92, 34, rgb(0xFFE9A8));   // maansikkel
  g->fillCircle(316, 82, 30, rgb(0x14203F));
  static const int16_t STARS[][2] = {{118, 96}, {82, 190}, {196, 48}, {250, 104}, {392, 178}, {150, 150}};
  for (int i = 0; i < 6; i++) {
    const bool big = ((t / 500 + i) % 3) == 0;
    g->fillCircle(STARS[i][0], STARS[i][1], big ? 4 : 2, rgb(0xFFF6D0));
  }
  g->fillEllipse(233, 392, 176, 52, rgb(0x3E5C96));   // kussen
  g->fillEllipse(233, 380, 160, 42, rgb(0x5B7DBD));

  const float down   = ease(t, 2000, 3000);
  const float breath = t > 3000 ? sinf((t - 3000) / 700.0f) * 4.0f : 0.0f;
  // Opgerold lijf achter de kop.
  g->fillEllipse(296, 326 - breath, 96, 60 + breath, RED);
  g->fillCircle(370, 306 - breath, 30, RED_D);
  g->fillCircle(370, 306 - breath, 13, CREAM);
  Head h;
  h.x = 205;
  h.y = 250 + down * 52 + breath * 0.5f;
  h.s = 0.95f;
  if (t < 500)       { h.eyes = HALF; h.mouth = FLAT; }
  else if (t < 1700) { h.eyes = SHUT; h.mouth = AGAPE; h.open = sinf((t - 500) / 1200.0f * (float)M_PI); }
  else if (t < 2300) { h.eyes = HALF; h.mouth = FLAT; }
  else               { h.eyes = SHUT; h.mouth = SMILE; }
  head(g, h);
  g->fillEllipse(150, 392, 32, 14, CREAM);   // pootjes onder de kin
  g->fillEllipse(252, 394, 32, 14, CREAM);
  // Z'jes stijgen op.
  if (t > 2800) {
    g->setTextColor(rgb(0xBFD2FF));
    for (int i = 0; i < 3; i++) {
      const int32_t tt = (int32_t)t - 2800 - i * 650;
      if (tt < 0) continue;
      const float u = (float)(tt % 1950) / 1950.0f;
      g->setTextSize(3 + (int)(u * 3));
      g->setCursor(286 + u * 50 + sinf(u * 7) * 8, 216 - u * 120);
      g->print("z");
    }
  }
}

// --- Café --------------------------------------------------------------------------
void drawCoffee(Arduino_GFX* g, uint32_t t) {
  const bool awake = t > 3700;
  g->fillScreen(awake ? rgb(0xFFC94D) : rgb(0x7FA3A8));
  if (awake) {   // stralen: klaarwakker
    for (int i = 0; i < 12; i++) {
      const float a = i * TAU / 12 + (t - 3700) / 900.0f;
      g->fillTriangle(233, 200, 233 + cosf(a) * 340, 200 + sinf(a) * 340,
                      233 + cosf(a + 0.24f) * 340, 200 + sinf(a + 0.24f) * 340, rgb(0xFFDD80));
    }
  }
  g->fillRect(0, 366, 466, 100, rgb(0x8A5A3C));   // tafel
  g->fillRect(0, 366, 466, 6, rgb(0xA8714D));

  const float up   = ease(t, 1300, 2000) - ease(t, 3000, 3500);
  const bool  sip  = t > 1900 && t < 3100;
  const float buzz = awake ? ((t / 40) % 2 ? 2.5f : -2.5f) * (1.0f - ease(t, 5200, 5900)) : 0.0f;
  g->fillEllipse(233 + buzz, 350, 82, 74, RED);
  g->fillEllipse(233 + buzz, 346, 46, 60, CREAM);
  g->fillRect(0, 372, 466, 94, rgb(0x8A5A3C));
  Head h;
  h.x = 233 + buzz;
  h.y = 200 + (t < 1300 ? fabsf(sinf(t / 420.0f)) * 14.0f : 0) - (awake ? 8 * (1 - ease(t, 3900, 4300)) : 0);
  h.eyes  = awake ? WIDE : (sip ? SHUT : HALF);
  h.mouth = awake ? SMILE : FLAT;
  head(g, h);

  // Kop koffie: van de tafel naar zijn bek en terug.
  const float cx = 233 + buzz * 0.5f, cy = 372 - up * 98;
  limb(g, cx - 96, 392 - up * 40, cx - 58, cy + 22, 15, RED);
  limb(g, cx + 104, 392 - up * 40, cx + 62, cy + 22, 15, RED);
  g->fillEllipse(cx + 58, cy + 16, 24, 21, WHITE);          // oor
  g->fillEllipse(cx + 58, cy + 16, 13, 11, awake || up < 0.3f ? rgb(0x8A5A3C) : CREAM);
  g->fillRoundRect(cx - 55, cy - 16, 110, 72, 22, WHITE);
  g->fillRect(cx - 55, cy - 16, 110, 34, WHITE);
  g->fillEllipse(cx, cy - 16, 55, 13, rgb(0xE6E0D8));
  g->fillEllipse(cx, cy - 15, 47, 9, rgb(0x5A3216));
  heart(g, cx, cy + 22, 15, RED);
  g->fillEllipse(cx - 58, cy + 22, 17, 14, CREAM);          // pootjes om de kop
  g->fillEllipse(cx + 60, cy + 22, 15, 14, CREAM);
  if (!sip) {   // damp
    for (int i = -1; i <= 1; i++) {
      float px = cx + i * 24, py = cy - 30;
      for (int k = 1; k <= 6; k++) {
        const float x = cx + i * 24 + sinf(k * 0.9f - t / 170.0f + i) * 6, y = cy - 30 - k * 8;
        limb(g, px, py, x, y, 3, rgb(0xF4EEE6));
        px = x;
        py = y;
      }
    }
  }
}

// --- Danse --------------------------------------------------------------------------
void drawDance(Arduino_GFX* g, uint32_t t) {
  constexpr float BEAT = 480.0f;
  const float b    = t / BEAT;                         // tellen
  const float sway = sinf(b * (float)M_PI);            // links-rechts per tel
  const float hop  = fabsf(sinf(b * (float)M_PI)) * 12.0f;
  const int   beat = (int)b;
  g->fillScreen(rgb(0x2A1744));
  // Spots die per tel van kleur wisselen, dansvloer met tegels.
  static const uint16_t SPOT[] = {rgb(0x6B3FA0), rgb(0xA03F7A), rgb(0x3F6BA0), rgb(0x3FA07A)};
  g->fillTriangle(90, 0, 20 + sway * 30, 370, 190 + sway * 30, 370, SPOT[beat % 4]);
  g->fillTriangle(376, 0, 276 - sway * 30, 370, 446 - sway * 30, 370, SPOT[(beat + 2) % 4]);
  for (int i = 0; i < 6; i++) {
    for (int r = 0; r < 2; r++) {
      static const uint16_t TILE[] = {rgb(0xFF6FA8), rgb(0xFFD23F), rgb(0x5BC0FF)};
      const uint16_t c = (i + r + beat) % 2 ? TILE[(i + r * 2 + beat) % 3] : rgb(0x4A2E6E);
      g->fillRect(i * 78 + 2, 366 + r * 48, 74, 44, c);
    }
  }
  g->fillEllipse(233, 408, 88, 12, rgb(0x2A1744));

  const float bx = 233 + sway * 16, by = 300 - hop;
  // Staart, voeten (om de beurt omhoog), lijf.
  g->fillCircle(bx - sway * 62, by + 14, 26, RED_D);
  g->fillCircle(bx - sway * 62, by + 14, 11, CREAM);
  const float fl = sway > 0 ? sway * 14 : 0, fr = sway < 0 ? -sway * 14 : 0;
  limb(g, bx - 24, by + 40, 205, 398 - fl, 16, RED_D);
  limb(g, bx + 24, by + 40, 261, 398 - fr, 16, RED_D);
  g->fillEllipse(203, 402 - fl, 24, 12, CREAM);
  g->fillEllipse(263, 402 - fr, 24, 12, CREAM);
  g->fillEllipse(bx, by, 56, 66, RED);
  g->fillEllipse(bx, by + 4, 35, 50, CREAM);
  // Armen zwaaien om de beurt omhoog.
  const float al = sway, ar = -sway;
  limb(g, bx - 44, by - 26, bx - 92, by - 30 - al * 52, 14, RED);
  limb(g, bx + 44, by - 26, bx + 92, by - 30 - ar * 52, 14, RED);
  g->fillCircle(bx - 96, by - 34 - al * 56, 16, CREAM);
  g->fillCircle(bx + 96, by - 34 - ar * 56, 16, CREAM);
  Head h;
  h.x     = bx + sway * 12;
  h.y     = by - 118 + hop * 0.4f;
  h.s     = 0.9f;
  h.eyes  = (beat / 4) % 2 ? OPEN : HAPPY;
  h.mouth = (beat / 4) % 2 ? AGAPE : SMILE;
  h.open  = 0.55f;
  h.blush = true;
  head(g, h);
  // Noten dwarrelen omhoog langs de kanten.
  static const uint16_t NC[] = {rgb(0xFFD23F), rgb(0xFF8FC0), rgb(0x8FE0FF), rgb(0xB8FF9A)};
  for (int i = 0; i < 6; i++) {
    const float u = fmodf(t / 2600.0f + i / 6.0f, 1.0f);
    const float x = (i % 2 ? 372 : 74) + sinf(u * 9 + i) * 16;
    note(g, x, 340 - u * 250, 0.8f + 0.3f * (i % 3) / 2, NC[i % 4]);
  }
}

// --- Croquette ------------------------------------------------------------------------
void drawKibble(Arduino_GFX* g, uint32_t t) {
  constexpr uint16_t K1 = rgb(0xA9682F), K2 = rgb(0x8C5222), K3 = rgb(0xC07E3E);
  constexpr float FILL = 1700, EAT = 2300, DONE = 5600;
  g->fillScreen(rgb(0xBFE3C8));
  g->fillRect(0, 330, 466, 136, rgb(0xE8D3AE));
  for (int16_t x = 40; x < 466; x += 80) g->fillRect(x, 330, 2, 136, rgb(0xD8C096));
  g->fillRect(0, 398, 466, 2, rgb(0xD8C096));

  const bool  eating = t > EAT && t < DONE;
  const float dip    = ease(t, EAT - 300, EAT + 150) - ease(t, DONE - 100, DONE + 350);
  const float munch  = eating ? sinf(t / 60.0f) : 0.0f;
  const float level  = ease(t, 300, FILL) - ease(t, EAT, DONE);
  const float wag    = sinf(t / 80.0f) * 16;
  g->fillCircle(330 + wag, 296, 26, RED);
  g->fillCircle(330 + wag, 296, 11, CREAM);
  g->fillEllipse(233, 318, 84, 76, RED);
  g->fillEllipse(233, 312, 48, 62, CREAM);
  g->fillEllipse(156, 388, 30, 14, CREAM);
  g->fillEllipse(310, 388, 30, 14, CREAM);

  auto bowlBack = [&]() {
    g->fillEllipse(233, 352, 98, 24, rgb(0xB23A32));
    g->fillEllipse(233, 353, 88, 19, rgb(0x7E2620));
  };
  auto pile = [&](float lv) {
    if (lv <= 0.03f) return;
    static const int8_t P[][2] = {{-66, 4}, {-44, -2}, {-22, 2}, {0, -4}, {22, 1}, {44, -3}, {66, 4},
                                  {-52, 10}, {-28, 12}, {-4, 9}, {20, 12}, {48, 10},
                                  {-34, -12}, {-12, -16}, {12, -15}, {34, -11}, {0, -25}};
    const int n = (int)(17 * lv + 0.5f);
    for (int i = 0; i < n; i++) {
      g->fillCircle(233 + P[i][0], 350 + P[i][1], 12, i % 3 == 0 ? K1 : (i % 3 == 1 ? K2 : K3));
      g->fillCircle(233 + P[i][0] - 3, 347 + P[i][1], 3, rgb(0xDDA468));
    }
  };
  Head h;
  h.y = 172 + dip * 104 + fabsf(munch) * 5;
  if (t < EAT)       { h.eyes = OPEN; h.look_y = 5; h.mouth = TONGUE; h.open = 0.6f; }
  else if (eating)   { h.eyes = HAPPY; h.mouth = AGAPE; h.open = 0.2f + 0.25f * fabsf(munch); }
  else               { h.eyes = HAPPY; h.mouth = TONGUE; h.open = 0.5f + 0.5f * sinf((t - DONE) / 130.0f); h.blush = true; }
  bowlBack();
  if (dip < 0.5f) {   // kop achter de bak, anders erin
    head(g, h);
    bowlBack();
    pile(level);
  } else {
    pile(level);
    head(g, h);
  }
  // Voorkant van de bak met een botje erop.
  for (int16_t y = 0; y < 62; y++) {
    const float edge = y < 24 ? 24.0f * sqrtf(1.0f - (float)y * y / (24.0f * 24.0f)) : 0.0f;
    const float hw   = 98 + y * 0.22f;
    // Bovenrand volgt de ellips: alleen buiten de opening tekenen.
    if (edge > 0) {
      const float in = 98.0f * edge / 24.0f;
      g->drawFastHLine(233 - hw, 352 + y, hw - in + 1, rgb(0xD84C42));
      g->drawFastHLine(233 + in, 352 + y, hw - in + 1, rgb(0xD84C42));
    } else {
      g->drawFastHLine(233 - hw, 352 + y, 2 * hw, rgb(0xD84C42));
    }
  }
  g->fillEllipse(233, 414, 112, 9, rgb(0xB23A32));
  limb(g, 211, 394, 255, 394, 5, CREAM);
  for (int s = -1; s <= 1; s += 2) {
    g->fillCircle(233 + s * 25, 388, 7, CREAM);
    g->fillCircle(233 + s * 25, 400, 7, CREAM);
  }
  // Vallende brokjes; kruimels tijdens het smikkelen.
  if (t < FILL) {
    for (int i = 0; i < 9; i++) {
      const float u = fmodf(t / 520.0f + i / 9.0f, 1.0f);
      g->fillCircle(233 + ((i * 53) % 110) - 55, -10 + u * u * 350, 12, i % 2 ? K1 : K3);
    }
  } else if (eating) {
    for (int i = 0; i < 6; i++) {
      const float u = fmodf(t / 420.0f + i / 6.0f, 1.0f);
      const float s = i % 2 ? 1 : -1;
      g->fillCircle(233 + s * (60 + u * 70), 330 - sinf(u * (float)M_PI) * 46, 4, K1);
    }
  }
}

// --- Toupie -------------------------------------------------------------------------
void drawDizzy(Arduino_GFX* g, uint32_t t) {
  const float calm = ease(t, 3200, 4600);              // komt weer bij
  const float w    = sinf(t / 260.0f) * (1 - calm);
  g->fillScreen(rgb(0x1B2340));
  Head h;
  h.x     = 233 + w * 26;
  h.y     = 262 + fabsf(w) * 8;
  h.s     = 1.35f;
  h.eyes  = t < 4000 ? SPIRAL : OPEN;
  h.spin  = t / 160.0f;
  h.mouth = t < 4000 ? AGAPE : SMILE;
  h.open  = 0.35f;
  head(g, h);
  // Sterren draaien om zijn kop; achterlangs worden ze kleiner.
  if (calm >= 1) return;
  for (int i = 0; i < 5; i++) {
    const float a = t / 380.0f + i * TAU / 5;
    const float x = h.x + cosf(a) * 165, y = 100 + sinf(a) * 34, r = (11 + sinf(a) * 5) * (1 - calm);
    for (int k = 0; k < 5; k++) {
      const float b = -(float)M_PI / 2 + k * TAU / 5;
      g->fillTriangle(x + cosf(b) * r * 1.6f, y + sinf(b) * r * 1.6f,
                      x + cosf(b + TAU / 4) * r * 0.6f, y + sinf(b + TAU / 4) * r * 0.6f,
                      x + cosf(b - TAU / 4) * r * 0.6f, y + sinf(b - TAU / 4) * r * 0.6f, rgb(0xFFD23F));
    }
  }
}

// --- Cache-cache -----------------------------------------------------------------------
void drawPeek(Arduino_GFX* g, uint32_t t, bool hidden) {
  // t = ms sinds de hand weg is (0 zolang die er ligt).
  const float open = hidden ? 0 : ease(t, 350, 650);
  g->fillScreen(open > 0.5f ? rgb(0xFFE3A8) : rgb(0x7FB4D8));
  Head h;
  h.y     = 268 - open * 4;
  h.s     = 1.15f;
  h.eyes  = open > 0.5f ? (t < 1300 ? WIDE : HAPPY) : SHUT;
  h.mouth = open > 0.5f ? AGAPE : SMILE;
  h.open  = 0.7f;
  h.blush = true;
  head(g, h);
  for (int s = -1; s <= 1; s += 2) {
    const float px = 233 + s * (42 + open * 122), py = 252 - open * 10;
    limb(g, 233 + s * (120 + open * 40), 470, px, py + 18, 30, RED);
    g->fillEllipse(px, py, 46, 42, CREAM);
    for (int k = -1; k <= 1; k++) limb(g, px + k * 15, py - 34, px + k * 14, py - 18, 2, rgb(0xDDBE98));
  }
  if (open > 0.5f) {
    g->setTextSize(5);
    g->setTextColor(rgb(0xC0392B));
    g->setCursor(233 - 7 * 15, 60);
    g->print("Coucou!");
  }
}

// --- Renard (#49) -------------------------------------------------------------------
namespace {

constexpr uint16_t FOX   = rgb(0xFFA62E);
constexpr uint16_t FOX_D = rgb(0xE58A16);
constexpr uint16_t FOX_W = rgb(0xFFF8EE);

// Zijn knuffel: lang en slap, vastgehouden in het midden (x, y). ang = hoe
// scheef hij hangt, droop = hoe ver de uiteinden doorhangen.
void plush(Arduino_GFX* g, float x, float y, float s, float ang, float droop) {
  const float ca = cosf(ang), sa = sinf(ang);
  auto P = [&](float u, float v, float& px, float& py) {   // u langs het lijf
    px = x + (u * ca - v * sa) * s;
    py = y + (u * sa + v * ca + droop * u * u / 9000.0f) * s;
  };
  auto dot = [&](float u, float v, float r, uint16_t c) {
    float px, py;
    P(u, v, px, py);
    g->fillCircle(px, py, r * s, c);
  };
  auto tri = [&](float u0, float v0, float u1, float v1, float u2, float v2, uint16_t c) {
    float a, b, d, e, f, h;
    P(u0, v0, a, b);
    P(u1, v1, d, e);
    P(u2, v2, f, h);
    g->fillTriangle(a, b, d, e, f, h, c);
  };
  // Staart met witte punt, slappe pootjes, bobbelig lijf.
  dot(138, -2, 12, FOX_W);
  dot(126, 0, 15, FOX_W);
  dot(110, 0, 16, FOX);
  dot(95, -1, 15, FOX);
  for (int i = 0; i < 2; i++) {
    const float u = i ? 66 : -52;
    dot(u, 20, 9, FOX_D);
    dot(u + 2, 31, 8, FOX_D);
    dot(u + 3, 38, 7, FOX_W);
  }
  for (int i = 0; i < 15; i++) dot(80 - i * 11, 8, 16, FOX_W);
  for (int i = 0; i < 15; i++) dot(80 - i * 11, -4, i % 4 < 2 ? 18 : 16, FOX);
  // Plooien in de stof en een rood labeltje.
  for (int i = 0; i < 3; i++) {
    const float u = i == 0 ? 62 : (i == 1 ? 34 : -50);
    float x0, y0, x1, y1;
    P(u, -17, x0, y0);
    P(u - 5, 2, x1, y1);
    limb(g, x0, y0, x1, y1, 2 * s, FOX_D);
  }
  tri(44, -14, 60, -14, 44, -2, rgb(0xC8202F));
  tri(60, -14, 60, -2, 44, -2, rgb(0xC8202F));
  // Kop: oren, witte snuit, zwarte neus, groot oog.
  tri(-78, -14, -70, -46, -94, -24, FOX);
  tri(-80, -18, -74, -38, -90, -23, FOX_W);
  tri(-104, -16, -106, -46, -120, -14, FOX);
  tri(-107, -19, -108, -38, -116, -17, FOX_W);
  dot(-98, 0, 27, FOX);
  dot(-114, 12, 17, FOX_W);
  dot(-128, 16, 12, FOX_W);
  dot(-138, 14, 7, DARK);
  dot(-106, -6, 8, FOX_W);
  dot(-107, -5, 6, DARK);
  dot(-109, -8, 2, FOX_W);
}

// Shiba van opzij, dravend. (x, y) = grond onder zijn lijf, dir 1 = naar rechts.
void trot(Arduino_GFX* g, float x, float y, float s, int dir, float phase, bool with_fox) {
  const float bob = fabsf(sinf(phase)) * 6;
  auto X = [&](float v) { return x + dir * v * s; };
  auto Y = [&](float v) { return y + (v - bob) * s; };
  auto leg = [&](float hip, float ph, uint16_t c) {
    const float sw = sinf(ph), up = cosf(ph) > 0 ? cosf(ph) * 9 : 0;
    const float fx = hip + sw * 24, fy = -9 - up;
    limb(g, X(hip), Y(-58), X(fx), y + fy * s, 12 * s, c);
    g->fillEllipse(X(fx + 4), y + fy * s, 15 * s, 9 * s, CREAM);
  };
  auto C = [&](float u, float v, float rx, float ry, uint16_t c) {
    g->fillEllipse(X(u), Y(v), rx * s, ry * s, c);
  };
  leg(-46, phase + 2.6f, RED_D);
  leg(42, phase + 5.6f, RED_D);
  // Krulstaart.
  C(-66, -122, 27, 27, RED);
  C(-62, -120, 13, 13, CREAM);
  limb(g, X(-42), Y(-82), X(38), Y(-84), 35 * s, RED);
  limb(g, X(-30), Y(-60), X(48), Y(-62), 15 * s, CREAM);
  leg(-52, phase, RED);
  leg(48, phase + 3.1f, RED);
  // Nek, borst en kop.
  limb(g, X(46), Y(-92), X(68), Y(-132), 28 * s, RED);
  C(62, -88, 20, 26, CREAM);
  const float hx = 78, hy = -152;
  g->fillTriangle(X(hx - 34), Y(hy - 18), X(hx - 26), Y(hy - 74), X(hx + 2), Y(hy - 36), RED);
  g->fillTriangle(X(hx - 25), Y(hy - 32), X(hx - 22), Y(hy - 60), X(hx - 7), Y(hy - 38), EAR);
  g->fillTriangle(X(hx + 2), Y(hy - 34), X(hx + 16), Y(hy - 70), X(hx + 28), Y(hy - 24), RED_D);
  C(hx, hy, 42, 40, RED);
  C(hx + 18, hy + 18, 26, 19, CREAM);
  if (with_fox) plush(g, X(hx + 40), Y(hy + 26), 0.62f * s, -0.35f * dir + sinf(phase) * 0.1f, 22);
  C(hx + 40, hy + 11, 24, 13, CREAM);
  C(hx + 60, hy + 4, 9, 8, DARK);
  C(hx + 16, hy - 8, 7, 9, DARK);
  C(hx + 18, hy - 11, 2.5f, 3, WHITE);
  C(hx + 14, hy - 24, 8, 4, CREAM);
}

void ball(Arduino_GFX* g, float x, float y) {
  g->fillCircle(x, y, 15, rgb(0xE5484D));
  g->fillCircle(x - 5, y - 5, 4, rgb(0xFFB3B5));
}

void sock(Arduino_GFX* g, float x, float y) {
  limb(g, x, y - 18, x, y + 6, 9, rgb(0x4C8DD6));
  limb(g, x, y + 8, x + 16, y + 12, 9, rgb(0x4C8DD6));
  g->fillRect(x - 9, y - 26, 19, 9, WHITE);
}

void smallBone(Arduino_GFX* g, float x, float y, float a) {
  const float dx = cosf(a) * 17, dy = sinf(a) * 17, nx = -sinf(a) * 6, ny = cosf(a) * 6;
  limb(g, x - dx, y - dy, x + dx, y + dy, 5, WHITE);
  for (int s = -1; s <= 1; s += 2) {
    g->fillCircle(x + s * dx + nx, y + s * dy + ny, 7, WHITE);
    g->fillCircle(x + s * dx - nx, y + s * dy - ny, 7, WHITE);
  }
}

}  // namespace

void drawFox(Arduino_GFX* g, uint32_t t) {
  constexpr float   GO = 1000, OUT = 2500, BACK = 4300, HOME = 5900;
  constexpr int16_t DOOR_L = 286, DOOR_R = 398, FLOOR = 332;
  constexpr uint16_t WALL = rgb(0xA9CBB7), TRIM = rgb(0xF6EFE2), WOOD = rgb(0xD9A66C);
  // Kamer met een open deur naar de donkere gang.
  g->fillScreen(WALL);
  g->fillRect(0, FLOOR, 466, 466 - FLOOR, WOOD);
  for (int16_t y = FLOOR + 32; y < 466; y += 34) g->fillRect(0, y, 466, 2, rgb(0xC48F55));
  g->fillRect(DOOR_L, 96, DOOR_R - DOOR_L, FLOOR - 96, rgb(0x4B3A52));
  g->fillRect(0, FLOOR - 12, DOOR_L, 12, TRIM);
  g->fillRoundRect(84, 104, 104, 82, 6, TRIM);   // schilderij met een poot
  g->fillRect(93, 113, 86, 64, rgb(0xF7C9A0));
  g->fillEllipse(136, 156, 15, 12, RED_D);
  for (int i = 0; i < 4; i++) g->fillCircle(115 + i * 14, i == 0 || i == 3 ? 140 : 131, 6, RED_D);

  // De muur rechts van de deur valt over hem heen: zo verdwijnt hij erachter.
  auto wall = [&]() {
    g->fillRect(DOOR_R, 0, 466 - DOOR_R, FLOOR, WALL);
    g->fillRect(DOOR_R, FLOOR - 12, 466 - DOOR_R, 12, TRIM);
    g->fillRect(DOOR_R, FLOOR, 466 - DOOR_R, 18, WOOD);
    g->fillRect(DOOR_R, 86, 10, FLOOR - 86, TRIM);
  };
  g->fillRect(DOOR_L - 10, 86, 10, FLOOR - 86, TRIM);
  g->fillRect(DOOR_L - 10, 86, DOOR_R - DOOR_L + 20, 10, TRIM);

  if (t >= GO && t < HOME) {
    const bool  back = t >= BACK;
    const float u = back ? 1.0f - ease(t, BACK, HOME) : ease(t, GO, OUT);   // 0 = midden, 1 = weg
    const bool  in_hall = u > 0.42f;
    if (!in_hall) wall();
    // Eerst naar de drempel, dan de gang in.
    const float y = 412 - 78 * clamp01(u / 0.42f), s = 1.05f - 0.33f * clamp01(u / 0.42f);
    if (u < 1) trot(g, 175 + u * 330, y, s, back ? -1 : 1, t / 75.0f, back);
    if (in_hall) wall();
    // Hij zoekt: speelgoed vliegt de gang uit.
    if (!back && t > OUT - 100) {
      for (int i = 0; i < 4; i++) {
        const float v = ((float)t - (OUT - 100) - i * 400) / 750.0f;
        if (v < 0 || v > 1) continue;
        const float px = 350 - v * (150 + i * 45), py = 270 + v * 130 - sinf(v * (float)M_PI) * 130;
        if (i % 3 == 0)      ball(g, px, py);
        else if (i % 3 == 1) smallBone(g, px, py, v * 9);
        else                 sock(g, px, py);
      }
    }
    return;
  }
  wall();

  // Van voren: eerst krijgt hij het idee, op het eind laat hij trots zijn renard zien.
  const bool  proud = t >= HOME;
  const float e     = proud ? (float)(t - HOME) : 0;
  const float grow  = proud ? ease(e, 0, 450) : 0;
  const float wag   = sinf(t / 75.0f) * (proud ? 20 : 9);
  const float hop   = proud ? 0 : fabsf(sinf(t / 160.0f)) * 12 * ease(t, 350, 500);
  const float s     = proud ? 0.8f + 0.55f * grow : 0.95f;
  const float cx    = proud ? 175 + 58 * grow : 175, cy = (proud ? 250 - 44 * grow : 236) - hop;
  g->fillCircle(cx + (92 + wag) * s, cy + 116 * s, 27 * s, RED);
  g->fillCircle(cx + (92 + wag) * s, cy + 116 * s, 12 * s, CREAM);
  g->fillEllipse(cx, cy + 128 * s, 78 * s, 82 * s, RED);
  g->fillEllipse(cx, cy + 126 * s, 46 * s, 66 * s, CREAM);
  g->fillEllipse(cx - 38 * s, cy + 206 * s, 30 * s, 14 * s, CREAM);
  g->fillEllipse(cx + 38 * s, cy + 206 * s, 30 * s, 14 * s, CREAM);
  Head h;
  h.x = cx;
  h.y = cy;
  h.s = s;
  if (!proud) {
    h.eyes = t < 350 ? OPEN : WIDE;
    h.look = 6 * ease(t, 550, 750);        // kijkt naar de deur
    h.mouth = t < 350 ? SMILE : AGAPE;
    h.open  = 0.4f;
    head(g, h);
    if (t > 350) {
      g->fillRoundRect(cx - 6, cy - 156, 13, 34, 6, rgb(0xC0392B));
      g->fillCircle(cx, cy - 110, 7, rgb(0xC0392B));
    }
    return;
  }
  h.eyes  = HAPPY;
  h.blush = true;
  h.x    += sinf(t / 130.0f) * 5;          // schudt ermee
  head(g, h);
  const float swing = sinf(t / 130.0f - 0.8f);
  plush(g, h.x + 8 * s, cy + 54 * s, 0.88f * s, -0.24f + swing * 0.08f, 16 + swing * 5);
  // Bovenlip en neus over de knuffel: hij zit echt in zijn bek.
  g->fillEllipse(h.x - 20 * s, cy + 32 * s, 25 * s, 16 * s, CREAM);
  g->fillEllipse(h.x + 20 * s, cy + 32 * s, 25 * s, 16 * s, CREAM);
  g->fillEllipse(h.x, cy + 23 * s, 13 * s, 9 * s, DARK);
  curve(g, h.x - 32 * s, cy + 44 * s, h.x - 16 * s, cy + 56 * s, h.x, cy + 39 * s, 3 * s, DARK);
  curve(g, h.x, cy + 39 * s, h.x + 16 * s, cy + 56 * s, h.x + 32 * s, cy + 44 * s, 3 * s, DARK);
  if (e < 500) return;
  for (int i = 0; i < 4; i++) {            // hartjes van trots
    const float u = fmodf((e - 500) / 1500.0f + i / 4.0f, 1.0f);
    if ((e - 500) / 1500.0f + i / 4.0f < 1.0f && i) continue;
    heart(g, (i % 2 ? 396 : 70) + sinf(u * 8 + i) * 10, 250 - u * 170, 13 - u * 5, rgb(0xF0436A));
  }
}

// --- Boop -----------------------------------------------------------------------------
void drawSneeze(Arduino_GFX* g, uint32_t t) {
  // Druppeltjes vanaf de neus, bovenop de ogen.
  if (t > 520) return;
  for (int i = 0; i < 12; i++) {
    const float a = (float)M_PI * (0.08f + 0.84f * i / 11.0f);
    const float r = 26 + t * (0.26f + (i % 3) * 0.06f);
    g->fillCircle(233 + cosf(a) * r, 292 + sinf(a) * r * 0.75f, 5 - (int)(t / 170), rgb(0x8FD0FF));
  }
}

}  // namespace scenes
