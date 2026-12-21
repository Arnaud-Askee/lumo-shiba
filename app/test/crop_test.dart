import 'package:flutter/painting.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:vulc/screens/crop.dart';
import 'package:vulc/ui.dart';

void main() {
  test('RGB565 aller-retour', () {
    for (final c in [0xFD20, 0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000]) {
      expect(colorToRgb565(rgb565ToColor(c)), c);
    }
  });

  test('ambre des réglages = couleur d\'origine du chien', () {
    expect(colorToRgb565(const Color(0xFFFFA500)), 0xFD20);
  });

  test('recadrage : carré centré au départ', () {
    final m = CropMath(1600, 1200);
    expect((m.x, m.y, m.side), (200, 0, 1200));
  });

  test('recadrage : ne sort jamais de la photo', () {
    for (final (w, h) in [(1600, 900), (900, 1600), (500, 500), (3, 1600)]) {
      final m = CropMath(w, h);
      for (final z in [0.2, 1.0, 2.7, 9.0]) {
        for (final c in [-3.0, 0.0, 0.5, 1.0, 5.0]) {
          m
            ..zoom = z
            ..cx = c
            ..cy = 1 - c
            ..clamp();
          expect(m.zoom, inInclusiveRange(1, CropMath.maxZoom));
          expect(m.x, greaterThanOrEqualTo(0));
          expect(m.y, greaterThanOrEqualTo(0));
          expect(m.x + m.side, lessThanOrEqualTo(w));
          expect(m.y + m.side, lessThanOrEqualTo(h));
        }
      }
    }
  });
}
