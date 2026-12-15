import 'dart:async';
import 'dart:convert';

import 'package:flutter/foundation.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';

/// Protocole BLE de Lumo (voir src/ble.h dans le firmware).
class LumoUuids {
  static const _base = '-6c75-4d6f-9e2a-8f3c1d2e4b70';
  static final service = Uuid.parse('5b1a0000$_base');
  static final info = Uuid.parse('5b1a0001$_base');
  static final settings = Uuid.parse('5b1a0002$_base');
  static final time = Uuid.parse('5b1a0003$_base');
  static final weather = Uuid.parse('5b1a0004$_base');
}

/// Réglages du chien, tels qu'échangés en JSON sur la caractéristique SETTINGS.
class LumoSettings {
  int eyeColor; // RGB565
  int volume; // 0..100
  String lang; // FR, EN, NL, ES
  int orientation; // 0..3
  int brightness; // 20..255

  LumoSettings({
    required this.eyeColor,
    required this.volume,
    required this.lang,
    required this.orientation,
    required this.brightness,
  });

  factory LumoSettings.fromJson(Map<String, dynamic> j) => LumoSettings(
        eyeColor: (j['eye_color'] ?? 0xFD20) as int,
        volume: (j['volume'] ?? 85) as int,
        lang: (j['lang'] ?? 'FR') as String,
        orientation: (j['orientation'] ?? 1) as int,
        brightness: (j['brightness'] ?? 180) as int,
      );

  Map<String, dynamic> toJson() => {
        'eye_color': eyeColor,
        'volume': volume,
        'lang': lang,
        'orientation': orientation,
        'brightness': brightness,
      };

  LumoSettings copy() => LumoSettings.fromJson(toJson());
}

/// Informations en lecture seule (caractéristique INFO).
class LumoInfo {
  final String firmware;
  final int? battery;
  final bool charging;
  final bool usb;
  final int photos;
  final bool voice;

  LumoInfo.fromJson(Map<String, dynamic> j)
      : firmware = (j['fw'] ?? '') as String,
        battery = j['battery'] as int?,
        charging = (j['charging'] ?? false) as bool,
        usb = (j['usb'] ?? false) as bool,
        photos = (j['photos'] ?? 0) as int,
        voice = (j['voice'] ?? false) as bool;
}

/// Météo envoyée au chien (caractéristique WEATHER) : le téléphone sert de
/// passerelle internet.
class LumoWeather {
  final double temp, tmin, tmax;
  final int code; // code météo WMO
  final bool isDay;
  final String city;
  // Position (pour le relais en arrière-plan) : jamais envoyée au chien.
  final double? lat, lon;

  LumoWeather({
    required this.temp,
    required this.tmin,
    required this.tmax,
    required this.code,
    required this.isDay,
    required this.city,
    this.lat,
    this.lon,
  });

  Map<String, dynamic> toJson() => {
        'temp': temp,
        'tmin': tmin,
        'tmax': tmax,
        'code': code,
        'is_day': isDay,
        // Le chien garde 39 caractères au plus.
        'city': city.length > 39 ? city.substring(0, 39) : city,
      };
}

/// Une connexion à un chien Lumo.
class LumoDevice {
  LumoDevice(this._ble, this.id, this.name);

  final FlutterReactiveBle _ble;
  final String id;
  final String name;

  StreamSubscription<ConnectionStateUpdate>? _conn;
  StreamSubscription<List<int>>? _settingsSub;

  final connected = ValueNotifier<bool>(false);
  final settings = ValueNotifier<LumoSettings?>(null);
  final info = ValueNotifier<LumoInfo?>(null);

  QualifiedCharacteristic _char(Uuid c) => QualifiedCharacteristic(
      serviceId: LumoUuids.service, characteristicId: c, deviceId: id);

  /// Se connecte et lit l'état. Se termine quand la connexion est prête.
  Future<void> connect() async {
    final ready = Completer<void>();
    _conn = _ble
        .connectToDevice(id: id, connectionTimeout: const Duration(seconds: 12))
        .listen((u) async {
      switch (u.connectionState) {
        case DeviceConnectionState.connected:
          try {
            await _ble.requestMtu(deviceId: id, mtu: 247);
            await _ble.discoverAllServices(id);
            await refreshInfo();
            await _readSettings();
            _settingsSub = _ble
                .subscribeToCharacteristic(_char(LumoUuids.settings))
                .listen(_onSettings, onError: (_) {});
            connected.value = true;
            if (!ready.isCompleted) ready.complete();
          } catch (e) {
            if (!ready.isCompleted) ready.completeError(e);
          }
          break;
        case DeviceConnectionState.disconnected:
          connected.value = false;
          if (!ready.isCompleted) {
            ready.completeError(StateError('Connexion refusée'));
          }
          break;
        default:
          break;
      }
    }, onError: (Object e) {
      connected.value = false;
      if (!ready.isCompleted) ready.completeError(e);
    });
    return ready.future;
  }

  Future<void> disconnect() async {
    await _settingsSub?.cancel();
    await _conn?.cancel();
    connected.value = false;
  }

  void _onSettings(List<int> data) {
    try {
      settings.value =
          LumoSettings.fromJson(jsonDecode(utf8.decode(data)) as Map<String, dynamic>);
    } catch (_) {}
  }

  Future<void> _readSettings() async {
    _onSettings(await _ble.readCharacteristic(_char(LumoUuids.settings)));
  }

  Future<void> refreshInfo() async {
    final data = await _ble.readCharacteristic(_char(LumoUuids.info));
    info.value =
        LumoInfo.fromJson(jsonDecode(utf8.decode(data)) as Map<String, dynamic>);
  }

  Future<void> writeSettings(LumoSettings s) async {
    settings.value = s;
    await _ble.writeCharacteristicWithResponse(_char(LumoUuids.settings),
        value: utf8.encode(jsonEncode(s.toJson())));
  }

  /// Heure locale « naïve » (comme le chien la stocke) : secondes Unix + décalage
  /// du fuseau du téléphone.
  Future<void> syncTime() async {
    final now = DateTime.now();
    final local = now.millisecondsSinceEpoch ~/ 1000 + now.timeZoneOffset.inSeconds;
    final b = ByteData(4)..setUint32(0, local, Endian.little);
    await _ble.writeCharacteristicWithResponse(_char(LumoUuids.time),
        value: b.buffer.asUint8List());
  }

  Future<void> sendWeather(LumoWeather w) async {
    await _ble.writeCharacteristicWithResponse(_char(LumoUuids.weather),
        value: utf8.encode(jsonEncode(w.toJson())));
  }
}
