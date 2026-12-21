import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

import 'package:flutter/services.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:flutter_test/flutter_test.dart';
import 'package:vulc/vulc_device.dart';

/// Faux chien : on choisit ce qui répond et ce qui reste muet (#36).
class FakeBle implements FlutterReactiveBle {
  final link = StreamController<ConnectionStateUpdate>.broadcast();
  final ctl = StreamController<List<int>>.broadcast();
  bool silent = false;           // les lectures ne répondent plus
  bool discoveryHangs = false;
  bool dropChunk = false;        // un morceau de photo se perd
  bool scanRefused = false;      // Android n'a plus de place pour une recherche
  int scans = 0;
  int writes = 0, uploads = 0, mask = -1;
  Map<String, Uint8List> photos = {};
  Map<(int, int), String> days = {};
  final commands = <List<int>>[];
  final _up = BytesBuilder();
  int _slot = 0;

  void emit(DeviceConnectionState s) =>
      link.add(ConnectionStateUpdate(deviceId: 'x', connectionState: s, failure: null));

  List<int> _u32(int v) => [v & 255, v >> 8 & 255, v >> 16 & 255, v >> 24 & 255];

  void _write(Uuid c, List<int> v) {
    writes++;
    if (c == VulcUuids.photo) {
      if (v[0] == 1) {
        _up.clear();
        _slot = v.length > 5 ? v[5] : 0;
      } else if (v[0] == 2) {
        _up.add(v.sublist(5));
      } else {
        uploads++;
        photos[_slot > 0 ? 's$_slot.jpg' : 'u000$uploads.jpg'] = _up.toBytes();
      }
    }
    if (c != VulcUuids.ctl) return;
    commands.add(v);
    final name = utf8.decode(v.sublist(1), allowMalformed: true);
    void ok(bool b) => ctl.add([0x84, v[0], b ? 1 : 0]);
    switch (v[0]) {
      case 1:
        if (photos.isEmpty) ctl.add([0x81, 0, 0, 0, 0, 0, 0]);
        for (final (i, e) in photos.entries.indexed) {
          ctl.add([0x81, i, photos.length, ..._u32(e.value.length), ...utf8.encode(e.key)]);
        }
      case 2:
        final d = photos[name];
        if (d == null) return ok(false);
        ctl.add([0x83, ..._u32(d.length), ...utf8.encode(name)]);
        for (var o = 0; o < d.length; o += 200) {
          if (dropChunk && o == 200) continue;
          ctl.add([0x82, ..._u32(o), ...d.sublist(o, (o + 200).clamp(0, d.length))]);
        }
      case 3:
        ok(photos.remove(name) != null);
      case 4:
        ok(photos.containsKey(name));
      case 5:
        mask = v[1];
        ok(true);
      case 6:
        final t = utf8.decode(v.sublist(3));
        t.isEmpty ? days.remove((v[1], v[2])) : days[(v[1], v[2])] = t;
        ok(true);
      case 7:
        if (days.isEmpty) ctl.add([0x87, 0, 0, 0, 0]);
        for (final (i, e) in days.entries.indexed) {
          ctl.add([0x87, i, days.length, e.key.$1, e.key.$2, ...utf8.encode(e.value)]);
        }
    }
  }

  @override
  dynamic noSuchMethod(Invocation i) {
    Uuid char() => ((i.namedArguments[#characteristic] ?? i.positionalArguments.first)
            as QualifiedCharacteristic)
        .characteristicId;
    switch (i.memberName) {
      case #scanForDevices:
        scans++;
        return scanRefused
            ? Stream<DiscoveredDevice>.error(Exception('128'))
            : const Stream<DiscoveredDevice>.empty();
      case #status:
        return BleStatus.ready;
      case #connectToDevice:
        return link.stream;
      case #requestMtu:
        return Future<int>.value(247);
      case #discoverAllServices:
        return discoveryHangs ? Completer<void>().future : Future<void>.value();
      case #readCharacteristic:
        return silent
            ? Completer<List<int>>().future
            : Future<List<int>>.value(utf8.encode(jsonEncode({
                'fw': 'Dec 21 2026',
                'battery': 82,
                'charging': true,
                'photos': photos.length,
                'fs_total': 6291456,
                'fs_used': 356352,
                'up_n': uploads,
                'up_ok': true,
                'voice': true,
              })));
      case #writeCharacteristicWithResponse:
        _write(char(), i.namedArguments[#value] as List<int>);
        return Future<void>.value();
      case #subscribeToCharacteristic:
        return char() == VulcUuids.ctl ? ctl.stream : const Stream<List<int>>.empty();
    }
    return super.noSuchMethod(i);
  }
}

/// Partie native : la progression de la chasse et l'état du relais.
class FakeNative {
  Set<int> found = {};
  int mask = 0, celebrate = 0;
  int showSlot = 0;     // réponse de « treasure »
  Map<String, Object?> status = {
    'enabled': true, 'calendar': true, 'notifAccess': false, 'batteryExempt': true,
    'details': false, 'version': '0.3.0', 'address': 'x', 'diag': <String, String>{},
  };

  void install() {
    TestDefaultBinaryMessengerBinding.instance.defaultBinaryMessenger
        .setMockMethodCallHandler(const MethodChannel('vulc/relay'), (c) async {
      switch (c.method) {
        case 'status':
          return status;
        case 'hunt':
          return {'found': found.toList(), 'mask': mask, 'celebrate': celebrate};
        case 'treasure':
          found.add((c.arguments as Map)['id'] as int);
          return showSlot;
        case 'celebrated':
          celebrate = 0;
        case 'resetHunt':
          found = {};
          mask = 0;
      }
      return true;
    });
  }
}
