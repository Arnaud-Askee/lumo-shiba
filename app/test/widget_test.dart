import 'package:flutter_test/flutter_test.dart';
import 'package:lumo_app/main.dart';

void main() {
  test('RGB565 aller-retour', () {
    for (final c in [0xFD20, 0xF800, 0x07E0, 0x001F, 0xFFFF, 0x0000]) {
      expect(colorToRgb565(rgb565ToColor(c)), c);
    }
  });
}
