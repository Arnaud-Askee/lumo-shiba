import 'dart:io';

import 'package:flutter_test/flutter_test.dart';
import 'package:vulc/hunt.dart';

void main() {
  test('chaque trésor a sa vignette', () {
    for (final t in kTreasures) {
      expect(File(t.clip).existsSync(), isTrue, reason: '${t.label} (${t.clip})');
    }
    expect(Directory('assets/clips').listSync().length, kTreasures.length);
    expect(kSteps.last, lessThanOrEqualTo(kTreasures.length));
  });
}
