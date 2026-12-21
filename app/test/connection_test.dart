import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:shared_preferences/shared_preferences.dart';
import 'package:vulc/link.dart';
import 'package:vulc/photo_store.dart';
import 'package:vulc/screens/hunt_tab.dart';
import 'package:vulc/screens/shell.dart';
import 'package:vulc/ui.dart';
import 'package:vulc/vulc_device.dart';

import 'fakes.dart';

void main() {
  late FakeBle ble;
  late FakeNative native;
  late Directory tmp;

  setUp(() {
    TestWidgetsFlutterBinding.ensureInitialized();
    // Relais arrêté : sinon il demanderait une vraie autorisation Android.
    SharedPreferences.setMockInitialValues({'relay_enabled': false});
    ble = FakeBle();
    native = FakeNative()..install();
    tmp = Directory.systemTemp.createTempSync('vulc');
  });
  tearDown(() => tmp.deleteSync(recursive: true));

  Uint8List bytes(int n, int seed) =>
      Uint8List.fromList([for (var i = 0; i < n; i++) (i * 7 + seed) & 255]);

  Future<VulcDevice> connected() async {
    final dev = VulcDevice(ble, 'x', 'Vulc');
    final f = dev.connect();
    ble.emit(DeviceConnectionState.connected);
    await f;
    return dev;
  }

  VulcLink newLink() =>
      VulcLink(ble, photos: PhotoStore(dir: tmp), fetchWeather: () async => null);

  group('connexion', () {
    testWidgets('découverte muette : connect() échoue au lieu de bloquer', (t) async {
      ble.discoveryHangs = true;
      Object? error;
      VulcDevice(ble, 'x', 'Vulc').connect().catchError((Object e) {
        error = e;
      });
      ble.emit(DeviceConnectionState.connected);
      await t.pump();
      await t.pump(const Duration(seconds: 30));
      expect(error, isNotNull);
    });

    test('chien parti : écriture refusée sans toucher au Bluetooth', () async {
      final dev = await connected();
      ble.emit(DeviceConnectionState.disconnected);
      await Future<void>.delayed(Duration.zero);
      await expectLater(dev.syncTime(), throwsStateError);
      expect(ble.writes, 0);
    });

    test('coupure pendant une demande : erreur, pas d\'attente sans fin', () async {
      final dev = await connected();
      ble.photos = {'01.jpg': bytes(900, 1)};
      ble.dropChunk = false;
      final f = dev.readPhoto('absente.jpg');
      expect(await f, isNull);
      final hang = dev.listPhotos();
      ble.emit(DeviceConnectionState.disconnected);
      await expectLater(hang, throwsA(anything));
    });

    testWidgets('lien mort sans annonce : Vulc est déclaré endormi', (t) async {
      final link = newLink();
      late VulcDevice dev;
      await t.runAsync(() async {
        dev = await connected();
        await link.attach(dev);
      });
      expect(link.connected, isTrue);
      ble.silent = true;
      for (var i = 0; i < 2; i++) {
        dev.checkAlive();
        await t.pump(const Duration(seconds: 11));
      }
      await t.pump(const Duration(seconds: 4));   // délai limite de disconnect()
      expect(link.connected, isFalse);
    });
  });

  testWidgets('recherche refusée par Android : expliquée, puis retentée', (t) async {
    ble.scanRefused = true;
    final link = newLink();
    await link.start();
    await t.pump();
    expect(link.problem, contains('ne laisse pas chercher'));
    final n = ble.scans;
    await t.pump(const Duration(seconds: 11));
    expect(ble.scans, greaterThan(n));
    link.dispose();
  });

  group('photos', () {
    test('copie identique, puis gardée sur le téléphone', () async {
      ble.photos = {'01.jpg': bytes(1234, 1), 's1.jpg': bytes(400, 2)};
      final dev = await connected();
      final store = PhotoStore(dir: tmp);
      await store.sync(dev);
      expect(store.bytes(store.all.first), ble.photos['01.jpg']);
      expect(store.visible(0).map((p) => p.name), ['01.jpg'], reason: 'souvenir encore caché');
      expect(store.visible(1).length, 2);

      final again = PhotoStore(dir: tmp);
      await again.restore();
      expect(again.bytes(again.all.first), ble.photos['01.jpg']);
      ble.commands.clear();
      await again.sync(dev);
      expect(ble.commands.where((c) => c[0] == 2), isEmpty, reason: 'rien à recopier');
    });

    test('morceau perdu : la photo n\'est pas gardée abîmée', () async {
      ble
        ..photos = {'01.jpg': bytes(900, 1)}
        ..dropChunk = true;
      final dev = await connected();
      await expectLater(dev.readPhoto('01.jpg'), throwsFormatException);
      ble.dropChunk = false;
      expect(await dev.readPhoto('01.jpg'), ble.photos['01.jpg']);
    });

    test('envoi d\'une photo et d\'un souvenir, puis suppression', () async {
      final dev = await connected();
      final store = PhotoStore(dir: tmp);
      await store.sync(dev);
      expect(await store.upload(dev, bytes(700, 3)), isTrue);
      expect(await store.upload(dev, bytes(500, 4), slot: 2), isTrue);
      expect(store.souvenir(2), isNotNull);
      expect(store.bytes(store.souvenir(2)!), bytes(500, 4));
      final p = store.visible(0).single;
      expect(store.bytes(p), bytes(700, 3));
      expect(await store.delete(dev, p), isTrue);
      expect(store.visible(0), isEmpty);
      expect(ble.photos.keys, ['s2.jpg']);
    });
  });

  test('messages du jour, avec accents', () async {
    final dev = await connected();
    expect(await dev.dayMessages(), isEmpty);
    await dev.setDayMessage(const DayMessage(12, 25, 'Joyeux Noël'));
    await dev.setDayMessage(const DayMessage(3, 2, 'Bonne fête'));
    expect((await dev.dayMessages()).map((d) => d.text), ['Bonne fête', 'Joyeux Noël']);
    await dev.setDayMessage(const DayMessage(3, 2, ''));
    expect((await dev.dayMessages()).length, 1);
  });

  group('chasse au trésor', () {
    test('à la connexion, le chien reçoit les souvenirs gagnés', () async {
      native
        ..found = {0, 1, 2, 3, 4, 5, 6}
        ..mask = 1;
      final link = newLink();
      await link.hunt.refresh();
      await link.attach(await connected());
      expect(ble.mask, 1);
      expect(link.hunt.count, 7);
    });

    testWidgets('mot reconnu : l\'icône se révèle, les autres restent secrètes', (t) async {
      t.view.physicalSize = const Size(1080, 2640);
      t.view.devicePixelRatio = 2.75;
      addTearDown(t.view.reset);
      final link = newLink();
      await t.runAsync(() async {
        await link.hunt.refresh();
        await link.attach(await connected());
      });
      await t.pumpWidget(MaterialApp(theme: vulcTheme(), home: Shell(link: link)));
      await t.tap(find.text('Trésors'));
      await t.pump();
      expect(find.text('? ? ?'), findsNWidgets(17));
      for (final secret in ['Câlin', 'Fromage', 'Stick', 'Pipi']) {
        expect(find.textContaining(secret), findsNothing);
      }
      await t.runAsync(() async {
        ble.ctl.add([0x10, 5]);
        await Future<void>.delayed(const Duration(milliseconds: 50));
      });
      await t.pump();
      await t.pump(const Duration(seconds: 1));
      expect(find.text('Câlin'), findsOneWidget);
      expect(find.text('? ? ?'), findsNWidgets(16));
      expect(find.textContaining('Nouveau trésor : Câlin'), findsOneWidget);
      await t.tap(find.text('? ? ?').first);
      await t.pump();
      expect(find.textContaining('Pas encore trouvé'), findsOneWidget);
      expect(find.byType(TreasureCard), findsNothing);
      await t.tap(find.text('Câlin'));
      await t.pump();
      await t.pump(const Duration(seconds: 1));
      expect(find.byType(TreasureCard), findsOneWidget);
      expect(find.text('Une avalanche de cœurs.'), findsOneWidget);
      await t.tap(find.text('Fermer'));
      await t.pump();
      await t.pump(const Duration(seconds: 1));
      expect(find.byType(TreasureCard), findsNothing);
      await t.pumpWidget(const SizedBox());
    });
  });
}
