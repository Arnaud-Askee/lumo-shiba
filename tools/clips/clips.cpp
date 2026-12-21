// Vignettes de l'appli (#50) qui n'existent pas telles quelles sur le chien :
// dessinées sur le PC avec la même tête que dans src/scenes2.cpp.
#include "../../src/scenes2.cpp"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
using namespace scenes;
static Arduino_GFX G;

static void photos_(Arduino_GFX* g, float t) {   // trois « photos » qui défilent
  const float p = t / 1500, k = floorf(p), slide = ease(p - k, 0.75f, 1.0f);
  for (int j = 0; j < 2; j++) {
    const int id = ((int)k + j) % 3;
    const int y = (int)((j - slide) * 466);
    auto R = [&](int a, int b, uint16_t c) { g->fillRect(0, y + a, 466, b - a, c); };
    auto C = [&](int x, int yy, int r, uint16_t c) { for (int d = -r; d <= r; d++) { const int w = sqrtf(r * r - d * d); if (yy + d >= 0 && yy + d < 466) g->drawFastHLine(x - w, y + yy + d, 2 * w, c); } };
    if (id == 0) {
      R(0, 300, rgb(0x9ED8F5)); R(300, 466, rgb(0x2F8FC0)); C(330, 130, 46, rgb(0xFFE07A));
      R(390, 466, rgb(0xF3DDA8)); C(150, 120, 26, WHITE); C(182, 112, 32, WHITE); C(215, 122, 24, WHITE);
    } else if (id == 1) {
      R(0, 466, rgb(0xF7C6A0)); C(233, 250, 62, rgb(0xFFF1C4)); C(90, 470, 190, rgb(0x5E8C61)); C(370, 480, 210, rgb(0x3E6B52));
    } else {
      R(0, 330, rgb(0xCFE8D5)); R(330, 466, rgb(0x7DB46C));
      for (int i = 0; i < 5; i++) { const int x = 70 + i * 82, yy = 280 + (i % 2) * 40;
        g->fillRect(x - 3, y + yy, 6, 130, rgb(0x3E7A45));
        for (int q = 0; q < 6; q++) C(x + cosf(q * TAU / 6) * 24, yy + sinf(q * TAU / 6) * 24, 16, i % 2 ? rgb(0xF0708A) : rgb(0xFFFFFF));
        C(x, yy, 14, rgb(0xFFC83D)); }
    }
  }
}
static void music_(Arduino_GFX* g, float t) {
  const float b = sinf(t / 240.0f);
  g->fillScreen(rgb(0x2B1450));
  Head h; h.y = 262 + fabsf(b) * 9; h.x = 233 + b * 10; h.s = 1.2f; h.eyes = SHUT; h.blush = true;
  head(g, h);
  curve(g, h.x - 112, h.y - 6, h.x, h.y - 232, h.x + 112, h.y - 6, 9, rgb(0xA238FF));   // casque
  for (int s = -1; s <= 1; s += 2) { g->fillEllipse(h.x + s * 112, h.y + 6, 24, 38, rgb(0xA238FF)); g->fillEllipse(h.x + s * 101, h.y + 6, 13, 31, rgb(0x5A1C96)); }
  for (int i = 0; i < 4; i++) { const float u = fmodf(t / 2400 + i / 4.0f, 1); note(g, (i % 2 ? 396 : 58) + sinf(u * 9 + i) * 12, 330 - u * 250, 0.9f, i % 2 ? rgb(0xFFD23F) : rgb(0xFF8FC0)); }
}
static void evening_(Arduino_GFX* g, float t) {
  g->fillScreen(rgb(0x1B2550)); g->fillRect(0, 370, 466, 96, rgb(0x2B3A70));
  g->fillCircle(330, 96, 42, rgb(0xFFE9A8)); g->fillCircle(312, 84, 37, rgb(0x1B2550));
  static const int P[][2] = {{120, 90}, {80, 200}, {200, 50}, {390, 200}, {150, 150}, {250, 110}, {410, 280}, {60, 300}};
  for (int i = 0; i < 8; i++) g->fillCircle(P[i][0], P[i][1], ((int)(t / 500) + i) % 3 ? 2 : 5, rgb(0xFFF6D0));
  Head h; h.y = 300; h.s = 1.05f; h.eyes = fmodf(t, 3000) > 2850 ? SHUT : OPEN; h.look = 5; h.look_y = -6 ; head(g, h);
}
static void early_(Arduino_GFX* g, float t) {
  const float u = ease(t, 0, 2600);
  g->fillScreen(rgb(0xFFD9A0)); g->fillRect(0, 0, 466, 120, rgb(0xFFC9B0));
  const float y = 330 - u * 170;
  for (int i = 0; i < 12; i++) { const float a = i * TAU / 12 + t / 2500; limb(g, 233 + cosf(a) * 112, y + sinf(a) * 112, 233 + cosf(a) * 142, y + sinf(a) * 142, 6, rgb(0xFFF0C0)); }
  g->fillCircle(233, y, 92, rgb(0xFFB02E));
  g->fillEllipse(233, 480, 330, 150, rgb(0x86B96B));
  Head h; h.y = 336; h.s = 0.95f; h.eyes = t < 900 ? HALF : HAPPY; h.mouth = t < 900 ? FLAT : (t < 1900 ? AGAPE : SMILE); h.open = 0.6f; head(g, h);
}
static void week_(Arduino_GFX* g, float t) {
  g->fillScreen(rgb(0xF6DDD0));
  Head h; h.y = 292; h.s = 1.05f; h.eyes = t > 3000 ? HAPPY : OPEN; h.look = t > 3000 ? 0 : -14 + 28 * clamp01(t / 2800); h.look_y = -6; h.blush = t > 3000; h.mouth = t > 3000 ? TONGUE : SMILE; head(g, h);
  for (int i = 0; i < 7; i++) {
    const float x = 62 + i * 57, y = 142 - sinf((i + 0.5f) / 7 * M_PI) * 56; const bool on = t > 300 + i * 390;
    g->fillRoundRect(x - 24, y - 24, 48, 50, 9, WHITE); g->fillRoundRect(x - 24, y - 24, 48, 15, 7, rgb(0x9C412B));
    if (on) { const float k = ease(t, 300 + i * 390, 520 + i * 390); g->fillEllipse(x, y + 13, 9 * k, 7 * k, RED); for (int q = 0; q < 3; q++) g->fillCircle(x - 9 + q * 9, y + (q == 1 ? -1 : 2), 4 * k, RED); }
  }
}
static void rain_(Arduino_GFX* g, float t) {
  g->fillScreen(rgb(0x7C98AE)); g->fillRect(0, 400, 466, 66, rgb(0x5E7A90));
  for (int i = 0; i < 34; i++) { const float u = fmodf(t / 700 + i * 0.377f, 1); const float x = (i * 83) % 480, y = u * 480 - 20;
    if (fabsf(x - 233) < 175 && y > 150) continue; limb(g, x, y, x - 5, y + 20, 2, rgb(0xCFE6F5)); }
  Head h; h.y = 312; h.s = 0.95f; h.eyes = fmodf(t, 2800) > 1600 ? HAPPY : OPEN; h.look_y = -4; head(g, h);
  const float sw = sinf(t / 500) * 4;
  limb(g, 345 + sw, 160, 345, 420, 5, rgb(0x5B4636));
  for (int y = -96; y <= 0; y++) { const float w = 190 * sqrtf(1 - (float)y * y / 9216); g->drawFastHLine(233 + sw - w, 196 + y, 2 * w, rgb(0xE5484D)); }
  for (int i = 0; i < 4; i++) g->fillEllipse(233 + sw - 143 + i * 95, 197, 47, 14, rgb(0x7C98AE));
}
static void wake_(Arduino_GFX* g, float t) {   // il dort, un doigt le touche, il sursaute
  if (t < 2300) { drawSleep(g, 4000 + (uint32_t)t); return; }
  g->fillScreen(rgb(0xFFE3A8));
  const float e = t - 2300, jump = e < 500 ? sinf(e / 500 * M_PI) * 46 : 0;
  Head h; h.y = 270 - jump; h.s = 1.15f; h.eyes = e < 1500 ? WIDE : HAPPY; h.mouth = e < 1500 ? AGAPE : SMILE; h.open = 0.45f; h.blush = e >= 1500; head(g, h);
  if (e < 1500) for (int s = -1; s <= 1; s++) limb(g, 233 + s * 70, 92 - jump * 0.4f - (s ? 0 : 14), 233 + s * 88, 56 - jump * 0.4f - (s ? 0 : 20), 6, rgb(0xC0392B));
}
int main(int n, char** a) {   // clips <nom> <durée ms> <fichier> : une image toutes les 80 ms
  const char* N[] = {"photos", "music", "evening", "early", "week", "rain", "wake"};
  void (*F[])(Arduino_GFX*, float) = {photos_, music_, evening_, early_, week_, rain_, wake_};
  FILE* f = fopen(a[3], "wb");
  for (int i = 0; i < 7; i++) if (!strcmp(a[1], N[i])) for (int t = 0; t < atoi(a[2]); t += 80) { F[i](&G, t); fwrite(G.b, 2, 466 * 466, f); }
  fclose(f);
}
