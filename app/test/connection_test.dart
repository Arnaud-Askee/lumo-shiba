import 'dart:async';
import 'dart:convert';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:lumo_app/lumo_device.dart';
import 'package:lumo_app/main.dart';
import 'package:shared_preferences/shared_preferences.dart';

/// Faux Bluetooth : on choisit ce qui répond et ce qui reste muet (#36).
class FakeBle implements FlutterReactiveBle {
  final link = StreamController<ConnectionStateUpdate>.broadcast();
  bool silent = false;        // les lectures ne répondent plus
  bool discoveryHangs = false;
  int writes = 0;

  void emit(DeviceConnectionState s) =>
      link.add(ConnectionStateUpdate(deviceId: 'x', connectionState: s, failure: null));

  @override
  dynamic noSuchMethod(Invocation i) {
    switch (i.memberName) {
      case #connectToDevice:
        return link.stream;
      case #requestMtu:
        return Future<int>.value(247);
      case #discoverAllServices:
        return discoveryHangs ? Completer<void>().future : Future<void>.value();
      case #readCharacteristic:
        return silent
            ? Completer<List<int>>().future
            : Future<List<int>>.value(utf8.encode(jsonEncode({'photos': 5})));
      case #writeCharacteristicWithResponse:
        writes++;
        return Future<void>.value();
      case #subscribeToCharacteristic:
        return const Stream<List<int>>.empty();
    }
    return super.noSuchMethod(i);
  }
}

void main() {
  setUp(() {
    SharedPreferences.setMockInitialValues({});
    TestWidgetsFlutterBinding.ensureInitialized();
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .setMockMethodCallHandler(const MethodChannel('lumo/relay'),
            (c) async => c.method == 'status' ? <String, dynamic>{} : true);
  });

  Future<LumoDevice> connected(WidgetTester t, FakeBle ble) async {
    final dev = LumoDevice(ble, 'x', 'Chien');
    final f = dev.connect();
    ble.emit(DeviceConnectionState.connected);
    await t.pump();
    await f;
    expect(dev.connected.value, isTrue);
    return dev;
  }

  Future<void> openHome(WidgetTester t, LumoDevice dev) async {
    await t.pumpWidget(MaterialApp(
      home: Builder(
        builder: (c) => TextButton(
          onPressed: () => Navigator.of(c)
              .push(MaterialPageRoute<void>(builder: (_) => HomeScreen(device: dev))),
          child: const Text('RECHERCHE'),
        ),
      ),
    ));
    await t.tap(find.text('RECHERCHE'));
    await t.pump();
    await t.pump(const Duration(seconds: 1));
  }

  Future<void> settle(WidgetTester t) async {
    for (var i = 0; i < 5; i++) {
      await t.pump(const Duration(milliseconds: 300));
    }
  }

  void expectSearchScreen() {
    expect(find.byType(HomeScreen), findsNothing);
    expect(find.text('RECHERCHE'), findsOneWidget);
  }

  testWidgets('découverte muette : connect() échoue au lieu de bloquer', (t) async {
    final ble = FakeBle()..discoveryHangs = true;
    Object? error;
    LumoDevice(ble, 'x', 'Chien').connect().catchError((Object e) { error = e; });
    ble.emit(DeviceConnectionState.connected);
    await t.pump();
    await t.pump(const Duration(seconds: 30));
    expect(error, isNotNull);
  });

  testWidgets('chien parti : écriture refusée sans toucher au Bluetooth', (t) async {
    final ble = FakeBle();
    final dev = await connected(t, ble);
    ble.emit(DeviceConnectionState.disconnected);
    await t.pump();
    await expectLater(dev.syncTime(), throwsStateError);
    expect(ble.writes, 0);
  });

  testWidgets('lien mort sans annonce : retour à la recherche', (t) async {
    final ble = FakeBle();
    final dev = await connected(t, ble);
    await openHome(t, dev);
    expect(find.byType(HomeScreen), findsOneWidget);
    ble.silent = true;
    for (var i = 0; i < 40; i++) {
      await t.pump(const Duration(seconds: 1));
    }
    await settle(t);
    expectSearchScreen();
  });

  testWidgets('coupure pendant un dialogue : les deux se ferment', (t) async {
    final ble = FakeBle();
    final dev = await connected(t, ble);
    await openHome(t, dev);
    showDialog<void>(
        context: t.element(find.byType(HomeScreen)),
        builder: (_) => const AlertDialog(title: Text('DIALOGUE')));
    await settle(t);
    expect(find.text('DIALOGUE'), findsOneWidget);
    ble.emit(DeviceConnectionState.disconnected);
    await settle(t);
    expect(find.text('DIALOGUE'), findsNothing);
    expectSearchScreen();
  });

  testWidgets('coupure juste avant l\'ouverture de l\'écran', (t) async {
    final ble = FakeBle();
    final dev = await connected(t, ble);
    ble.emit(DeviceConnectionState.disconnected);
    await t.pump();
    await openHome(t, dev);
    await settle(t);
    expectSearchScreen();
  });

  testWidgets('flèche retour puis déconnexion : un seul écran fermé (#35)', (t) async {
    final ble = FakeBle();
    final dev = await connected(t, ble);
    await openHome(t, dev);
    Navigator.of(t.element(find.byType(HomeScreen))).pop();
    dev.disconnect();
    await settle(t);
    await t.pump(const Duration(seconds: 4));   // délai limite de disconnect()
    expectSearchScreen();
  });
}
