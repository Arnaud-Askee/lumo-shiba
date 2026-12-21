#include "scenes.h"

#include <Arduino.h>
#include <math.h>

namespace scenes {
namespace {

constexpr uint16_t rgb(uint32_t c) {
  return (uint16_t)(((c >> 8) & 0xF800) | ((c >> 5) & 0x07E0) | ((c >> 3) & 0x001F));
}

constexpr uint16_t RED   = rgb(0xD67839);   // vacht
constexpr uint16_t RED_D = rgb(0xBE652B);   // vacht, achterste ledematen
constexpr uint16_t EAR   = rgb(0x884510);
constexpr uint16_t CREAM = rgb(0xFFEAD2);
constexpr uint16_t DARK  = rgb(0x201C20);
constexpr uint16_t WHITE = 0xFFFF;

constexpr float TAU = 2.0f * (float)M_PI;

// Dikke lijn met ronde uiteinden (r = halve dikte).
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

// Kwadratische bezier als dikke lijn.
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

// Zweetdruppel: punt boven, rond onder.
void drop(Arduino_GFX* g, float x, float y) {
  constexpr uint16_t BLUE = rgb(0x3FA7F0);
  g->fillTriangle(x - 6, y, x + 6, y, x, y - 13, BLUE);
  g->fillCircle(x, y + 2, 6, BLUE);
}

}  // namespace

// --- Pipi ---------------------------------------------------------------------
void drawPipi(Arduino_GFX* g, uint32_t t) {
  // Achtergrond: tegelwand, vloer en een bezette wc-deur.
  constexpr uint16_t WALL = rgb(0xBFE0EA), JOINT = rgb(0xA6CEDB);
  g->fillRect(0, 0, 466, 364, WALL);
  for (int16_t y = 90; y < 364; y += 90) g->fillRect(0, y, 466, 3, JOINT);
  for (int16_t x = 90; x < 330; x += 90) g->fillRect(x, 0, 3, 364, JOINT);
  g->fillRect(330, 120, 110, 244, rgb(0x8A5A3C));
  g->fillRect(340, 130, 90, 234, rgb(0xA8714D));
  g->fillRoundRect(356, 164, 58, 34, 5, WHITE);
  g->setTextSize(3);
  g->setTextColor(DARK);
  g->setCursor(368, 171);
  g->print("WC");
  g->fillRoundRect(352, 250, 16, 16, 3, rgb(0xE5483A));   // rood = bezet
  g->fillRect(0, 364, 466, 102, rgb(0x7FA9B8));
  g->fillEllipse(225, 422, 86, 10, rgb(0x648C9B));

  // Knikkende knieen: ~3,3 keer per seconde, voeten trappelen om de beurt.
  const float k    = sinf((float)t / 300.0f * TAU);
  const float slow = sinf((float)t / 2000.0f * TAU);
  const int16_t look = slow > 0.25f ? 9 : (slow < -0.25f ? -9 : 0);
  const float bx = k * 3.0f, by = fabsf(k) * 3.0f;
  const float upL = k > 0 ? k * 9.0f : 0.0f, upR = k < 0 ? -k * 9.0f : 0.0f;
  auto E = [&](float x, float y, int16_t rx, int16_t ry, uint16_t c) {
    g->fillEllipse((int16_t)(x + bx), (int16_t)(y + by), rx, ry, c);
  };
  auto C = [&](float x, float y, int16_t r, uint16_t c) {
    g->fillCircle((int16_t)(x + bx), (int16_t)(y + by), r, c);
  };
  auto T = [&](float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
    g->fillTriangle(x0 + bx, y0 + by, x1 + bx, y1 + by, x2 + bx, y2 + by, c);
  };
  auto L = [&](float x0, float y0, float x1, float y1, float r, uint16_t c) {
    limb(g, x0 + bx, y0 + by, x1 + bx, y1 + by, r, c);
  };

  C(160, 312, 25, RED);   // krulstaart
  C(162, 312, 11, CREAM);
  // Benen met de knieen tegen elkaar.
  const float kx = k * 7.0f;
  L(204, 332, 216 + kx, 374, 15, RED_D);
  L(216 + kx, 374, 192, 410 - upL, 15, RED_D);
  L(246, 332, 234 + kx, 374, 15, RED);
  L(234 + kx, 374, 258, 410 - upR, 15, RED);
  E(190, 414 - upL, 23, 11, CREAM);
  E(260, 414 - upR, 23, 11, CREAM);
  // Romp en buik.
  E(225, 284, 54, 66, RED);
  E(225, 286, 34, 52, CREAM);
  // Een poot tegen de wang, de andere houdt het tegen.
  L(264, 250, 304, 282, 12, RED);
  L(304, 282, 282, 226, 12, RED);
  L(184, 250, 150, 298, 12, RED_D);
  L(150, 298, 212, 336, 12, RED_D);
  E(222, 340, 21, 17, CREAM);
  L(216, 344, 216, 353, 1, rgb(0xC3B08F));
  L(227, 344, 227, 353, 1, rgb(0xC3B08F));

  // Kop.
  T(150, 112, 156, 34, 212, 82, RED);
  T(300, 112, 294, 34, 238, 82, RED);
  T(164, 92, 167, 56, 193, 80, EAR);
  T(286, 92, 283, 56, 257, 80, EAR);
  C(225, 148, 80, RED);
  E(190, 184, 34, 28, CREAM);
  E(260, 184, 34, 28, CREAM);
  E(225, 192, 40, 33, CREAM);
  C(282, 222, 17, CREAM);
  E(172, 176, 13, 8, rgb(0xF29A8E));   // blosjes
  E(278, 176, 13, 8, rgb(0xF29A8E));
  E(196, 138, 20, 24, WHITE);
  E(254, 138, 20, 24, WHITE);
  C(196 + look, 140, 6, DARK);
  C(254 + look, 140, 6, DARK);
  L(172, 112, 206, 98, 3, DARK);       // bezorgde wenkbrauwen
  L(278, 112, 244, 98, 3, DARK);
  E(225, 168, 11, 7, DARK);
  // Op elkaar geklemde tanden.
  const int16_t ix = (int16_t)bx, iy = (int16_t)by;
  g->fillRoundRect(201 + ix, 186 + iy, 48, 20, 8, DARK);
  g->fillRect(205 + ix, 190 + iy, 40, 12, WHITE);
  for (int16_t x = 214; x <= 234; x += 10) g->fillRect(x + ix, 190 + iy, 2, 12, DARK);
  g->fillRect(205 + ix, 195 + iy, 40, 2, DARK);

  // Zweetdruppels, links en rechts om de beurt.
  for (int i = 0; i < 2; i++) {
    const float p = (float)((t + i * 600) % 1200) / 1200.0f;
    drop(g, i ? 312 + p * 26 : 138 - p * 26, 96 + p * p * 120);
  }
}

// --- Assis ----------------------------------------------------------------------
void drawSit(Arduino_GFX* g, uint32_t t, int32_t eat) {
  g->fillRect(0, 0, 466, 330, rgb(0xFFE3A8));
  g->fillRect(0, 330, 466, 136, rgb(0xC68A55));
  g->fillRect(0, 375, 466, 3, rgb(0xB0763F));
  g->fillRect(0, 423, 466, 3, rgb(0xB0763F));
  g->fillEllipse(233, 408, 168, 34, rgb(0xA33B30));   // kleedje
  g->fillEllipse(233, 404, 150, 26, rgb(0xC9564A));

  const float sit    = t < 700 ? (float)t / 700.0f : 1.0f;
  const float dy     = (1.0f - sit) * -46.0f;          // laat zich zakken
  const bool  flying = eat >= 0 && eat < TREAT_FLY_MS;
  const bool  chew   = eat >= TREAT_FLY_MS;
  const float c      = chew ? sinf((float)(eat - TREAT_FLY_MS) / 55.0f) : 0.0f;
  const bool  blink  = t % 3200 > 3060;
  const float wag    = sinf((float)t / (chew ? 70.0f : 190.0f)) * (chew ? 16.0f : 9.0f);
  const float lean   = eat < 0 ? sinf((float)t / 1100.0f) * 6.0f : 0.0f;

  auto E = [&](float x, float y, int16_t rx, int16_t ry, uint16_t col) {
    g->fillEllipse((int16_t)x, (int16_t)(y + dy), rx, ry, col);
  };
  // Staart kwispelt achter de romp.
  g->fillCircle((int16_t)(318 + wag), (int16_t)(318 + dy), 28, RED);
  g->fillCircle((int16_t)(318 + wag), (int16_t)(318 + dy), 12, CREAM);
  E(233, 330, 84, 78, RED);
  E(166, 396, 32, 15, CREAM);
  E(300, 396, 32, 15, CREAM);
  E(233, 312, 46, 64, CREAM);
  limb(g, 206, 320 + dy, 206, 392 + dy, 16, RED);
  limb(g, 260, 320 + dy, 260, 392 + dy, 16, RED);
  E(204, 402, 22, 12, CREAM);
  E(262, 402, 22, 12, CREAM);

  // Kop: kantelt rustig heen en weer, knikt mee tijdens het kauwen.
  const float hx = lean, hy = dy + (chew ? fabsf(c) * 3.0f : 0.0f);
  auto HE = [&](float x, float y, int16_t rx, int16_t ry, uint16_t col) {
    g->fillEllipse((int16_t)(x + hx), (int16_t)(y + hy), rx, ry, col);
  };
  auto HT = [&](float x0, float y0, float x1, float y1, float x2, float y2, uint16_t col) {
    g->fillTriangle(x0 + hx, y0 + hy, x1 + hx, y1 + hy, x2 + hx, y2 + hy, col);
  };
  auto HC = [&](float x0, float y0, float cx, float cy, float x1, float y1, float r) {
    curve(g, x0 + hx, y0 + hy, cx + hx, cy + hy, x1 + hx, y1 + hy, r, DARK);
  };
  HT(150, 124, 154, 36, 220, 92, RED);
  HT(316, 124, 312, 36, 246, 92, RED);
  HT(164, 104, 167, 60, 199, 90, EAR);
  HT(302, 104, 299, 60, 267, 90, EAR);
  g->fillCircle((int16_t)(233 + hx), (int16_t)(166 + hy), 88, RED);
  HE(197 - c * 5, 204, 38, 32, CREAM);
  HE(269 + c * 5, 204, 38, 32, CREAM);
  HE(233, 214, 44, 37, CREAM);
  HE(200, 112, 11, 6, CREAM);
  HE(266, 112, 11, 6, CREAM);
  if (chew || blink) {
    HC(184, 160, 200, 138, 216, 160, 3.5f);   // ^ ^
    HC(250, 160, 266, 138, 282, 160, 3.5f);
  } else {
    HE(200, 154, 14, 17, DARK);
    HE(266, 154, 14, 17, DARK);
    HE(195 + lean / 2, 147, 5, 5, WHITE);
    HE(261 + lean / 2, 147, 5, 5, WHITE);
  }
  HE(233, 190, 13, 9, DARK);
  if (eat < 0) {
    HC(209, 208, 221, 222, 233, 208, 3.0f);
    HC(233, 208, 245, 222, 257, 208, 3.0f);
  } else {
    const float p  = flying ? (float)eat / TREAT_FLY_MS : 0.0f;
    const float mh = flying ? 6.0f + p * 12.0f : 6.0f + fabsf(c) * 7.0f;
    HE(233, 219, 20, (int16_t)mh, rgb(0x7A2A22));
  }

  if (flying) {
    const float p = (float)eat / TREAT_FLY_MS;
    const int16_t x = (int16_t)(400 - p * 167);
    const int16_t y = (int16_t)(400 - p * 181 - sinf(p * (float)M_PI) * 60);
    constexpr uint16_t CHIP = rgb(0x6E3F16);
    g->fillCircle(x, y, 20, rgb(0xB5722F));
    g->fillCircle(x, y, 15, rgb(0xD2914B));
    g->fillCircle(x - 6, y - 4, 3, CHIP);
    g->fillCircle(x + 6, y - 3, 3, CHIP);
    g->fillCircle(x, y + 7, 3, CHIP);
  } else if (chew) {
    constexpr uint16_t CRUMB = rgb(0xB5722F);
    const int16_t c1 = 236 + (int16_t)(((eat - TREAT_FLY_MS) % 400) / 5);
    const int16_t c2 = 236 + (int16_t)(((eat - TREAT_FLY_MS + 200) % 400) / 5);
    g->fillCircle(196, c1, 4, CRUMB);
    g->fillCircle(270, c2, 5, CRUMB);
    g->fillCircle(246, c1, 3, CRUMB);
  }
}

// --- Ondersteboven -----------------------------------------------------------------
void drawSick(Arduino_GFX* g, uint32_t t) {
  constexpr uint16_t G = rgb(0x8FB53F), GD = rgb(0x6E9130), GL = rgb(0xD9E3A0);
  const float a = (float)t / 6000.0f * TAU;
  // De kop zwaait rond een punt onder de kin. Ellipsen zelf draaien niet mee
  // (kan GFX niet); bij 7 graden valt dat niet op.
  const float rot = sinf(a * 3.0f) * 7.0f * (float)M_PI / 180.0f;
  const float cs = cosf(rot), sn = sinf(rot);
  auto X = [&](float x, float y) { return 233.0f + (x - 233.0f) * cs - (y - 400.0f) * sn; };
  auto Y = [&](float x, float y) { return 400.0f + (x - 233.0f) * sn + (y - 400.0f) * cs; };
  auto E = [&](float x, float y, float rx, float ry, uint16_t c) {
    g->fillEllipse((int16_t)X(x, y), (int16_t)Y(x, y), (int16_t)rx, (int16_t)ry, c);
  };
  auto T = [&](float x0, float y0, float x1, float y1, float x2, float y2, uint16_t c) {
    g->fillTriangle(X(x0, y0), Y(x0, y0), X(x1, y1), Y(x1, y1), X(x2, y2), Y(x2, y2), c);
  };

  g->fillScreen(0x0000);
  T(98, 200, 112, 58, 206, 124, GD);
  T(368, 200, 354, 58, 260, 124, GD);
  T(122, 160, 128, 92, 176, 126, rgb(0x4C6620));
  T(344, 160, 338, 92, 290, 126, rgb(0x4C6620));
  g->fillCircle((int16_t)X(233, 250), (int16_t)Y(233, 250), 150, G);
  // Wangen bollen om de beurt op.
  const float puff = sinf(a * 6.0f);
  E(158 - puff * 6, 308, 60 + puff * 10, 58, GL);
  E(308 - puff * 6, 308, 60 - puff * 10, 58, GL);
  E(233, 322, 76, 62, GL);
  limb(g, X(138, 210), Y(138, 210), X(200, 186), Y(200, 186), 5, DARK);
  limb(g, X(328, 210), Y(328, 210), X(266, 186), Y(266, 186), 5, DARK);
  // Half dichte ogen waarvan de pupillen ronddraaien.
  const float px = cosf(a * 4.0f) * 12.0f, py = 246.0f + sinf(a * 4.0f) * 5.0f;
  for (int s = -1; s <= 1; s += 2) {
    const float ex = 233.0f + s * 53.0f;
    E(ex, 236, 32, 26, WHITE);
    E(ex + px, py, 9, 9, DARK);
    const int16_t lx = (int16_t)X(ex, 236), ly = (int16_t)Y(ex, 236);
    for (int16_t y = -27; y <= -2; y++) {
      const int16_t hw = (int16_t)(33.0f * sqrtf(1.0f - (float)(y * y) / (28.0f * 28.0f)));
      g->drawFastHLine(lx - hw, ly + y, 2 * hw + 1, GD);
    }
  }
  E(233, 282, 17, 11, DARK);
  // Golvende dichte mond.
  const float w = 10.0f - puff * 3.0f;
  float mx = 178, my = 340;
  for (int i = 1; i <= 16; i++) {
    const float x = 178.0f + i * 7.0f, y = 340.0f - sinf(i / 8.0f * TAU) * w;
    limb(g, X(mx, my), Y(mx, my), X(x, y), Y(x, y), 4.5f, DARK);
    mx = x;
    my = y;
  }
}

// --- Kerstboom ------------------------------------------------------------------
void drawTree(Arduino_GFX* g, int16_t cx, int16_t top, uint32_t t) {
  constexpr uint16_t GREEN = rgb(0x2E9E4F), GREEN_D = rgb(0x1F7A3A), GOLD = rgb(0xFFD23F);
  g->fillRect(cx - 7, top + 94, 14, 16, rgb(0x8A5A3C));
  // Drie lagen, van onder naar boven, elk met een donkere onderrand.
  struct Layer { int16_t y0, y1, half; };
  static const Layer L[] = {{46, 96, 48}, {28, 70, 36}, {12, 44, 24}};
  for (const auto& l : L) {
    g->fillTriangle(cx, top + l.y0, cx - l.half, top + l.y1, cx + l.half, top + l.y1, GREEN);
    g->fillRoundRect(cx - l.half + 3, top + l.y1 - 4, 2 * l.half - 6, 5, 2, GREEN_D);
  }
  // Ster met vijf punten.
  for (int i = 0; i < 5; i++) {
    const float a = -(float)M_PI / 2 + i * TAU / 5;
    g->fillTriangle(cx + cosf(a) * 12, top + 12 + sinf(a) * 12,
                    cx + cosf(a + TAU / 4) * 5, top + 12 + sinf(a + TAU / 4) * 5,
                    cx + cosf(a - TAU / 4) * 5, top + 12 + sinf(a - TAU / 4) * 5, GOLD);
  }
  g->fillCircle(cx, top + 12, 5, GOLD);
  // Lampjes: om en om fel en gedoofd.
  static const int8_t   P[][2] = {{-8, 34}, {9, 38}, {-20, 60}, {2, 57}, {21, 62},
                                  {-31, 86}, {-10, 80}, {12, 84}, {33, 87}};
  static const uint16_t ON[]   = {rgb(0xFF4D4D), rgb(0xFFD23F), rgb(0x5BC0FF), rgb(0xFF7AC6)};
  static const uint16_t OFF[]  = {rgb(0x8A2A2A), rgb(0x8A7222), rgb(0x2F6688), rgb(0x8A3F6A)};
  const uint32_t phase = t / TREE_BLINK_MS;
  for (size_t i = 0; i < sizeof(P) / sizeof(P[0]); i++) {
    const bool on = (i + phase) % 2 == 0;
    g->fillCircle(cx + P[i][0], top + P[i][1], on ? 5 : 4, (on ? ON : OFF)[i % 4]);
  }
}

}  // namespace scenes
