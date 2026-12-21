import 'dart:async';
import 'dart:convert';
import 'dart:typed_data';

import 'package:flutter/foundation.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';

/// Protocole BLE de Vulc (voir src/ble.h dans le firmware).
class VulcUuids {
  static const _base = '-6c75-4d6f-9e2a-8f3c1d2e4b70';
  static final service = Uuid.parse('5b1a0000$_base');
  static final info = Uuid.parse('5b1a0001$_base');
  static final settings = Uuid.parse('5b1a0002$_base');
  static final time = Uuid.parse('5b1a0003$_base');
  static final weather = Uuid.parse('5b1a0004$_base');
  static final photo = Uuid.parse('5b1a0009$_base');
  static final ctl = Uuid.parse('5b1a000a$_base');
}

/// Réglages du chien, tels qu'échangés en JSON sur la caractéristique SETTINGS.
class VulcSettings {
  int eyeColor; // RGB565
  int volume; // 0..100
  String lang; // FR, EN, NL, ES
  int orientation; // 0..3
  int brightness; // 20..255

  VulcSettings({
    required this.eyeColor,
    required this.volume,
    required this.lang,
    required this.orientation,
    required this.brightness,
  });

  factory VulcSettings.fromJson(Map<String, dynamic> j) => VulcSettings(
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

  VulcSettings copy() => VulcSettings.fromJson(toJson());
}

/// Informations en lecture seule (caractéristique INFO).
class VulcInfo {
  final String firmware;
  final int? battery;
  final bool charging;
  final bool usb;
  final int photos;
  final bool voice;
  final int fsTotal;   // mémoire photos, octets
  final int fsUsed;
  final int upN;       // nombre d'envois de photos traités
  final bool upOk;

  VulcInfo.fromJson(Map<String, dynamic> j)
      : firmware = (j['fw'] ?? '') as String,
        battery = j['battery'] as int?,
        charging = (j['charging'] ?? false) as bool,
        usb = (j['usb'] ?? false) as bool,
        photos = (j['photos'] ?? 0) as int,
        voice = (j['voice'] ?? false) as bool,
        fsTotal = (j['fs_total'] ?? 0) as int,
        fsUsed = (j['fs_used'] ?? 0) as int,
        upN = (j['up_n'] ?? 0) as int,
        upOk = (j['up_ok'] ?? false) as bool;
}

/// Météo envoyée au chien (caractéristique WEATHER) : le téléphone sert de
/// passerelle internet.
class VulcWeather {
  final double temp, tmin, tmax;
  final int code; // code météo WMO
  final bool isDay;
  final String city;
  // Position (pour le relais en arrière-plan) : jamais envoyée au chien.
  final double? lat, lon;

  VulcWeather({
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

/// Une photo enregistrée sur Vulc. s1.jpg à s3.jpg sont les souvenirs de la
/// chasse au trésor (#41).
class VulcPhoto {
  const VulcPhoto(this.name, this.size);
  final String name;
  final int size;

  /// 1..3 pour un souvenir, 0 pour une photo ordinaire.
  int get slot => RegExp(r'^s([1-3])\.jpg$').firstMatch(name) == null
      ? 0
      : int.parse(name.substring(1, 2));

  @override
  bool operator ==(Object other) =>
      other is VulcPhoto && other.name == name && other.size == size;
  @override
  int get hashCode => Object.hash(name, size);
}

/// Message affiché sous ses yeux toute la journée.
class DayMessage {
  const DayMessage(this.month, this.day, this.text);
  final int month, day;
  final String text;
  static const maxBytes = 20;   // limite du chien, en octets UTF-8
}

/// Une connexion à Vulc.
class VulcDevice {
  VulcDevice(this._ble, this.id, this.name);

  final FlutterReactiveBle _ble;
  final String id;
  final String name;

  StreamSubscription<ConnectionStateUpdate>? _conn;
  StreamSubscription<List<int>>? _settingsSub;
  StreamSubscription<List<int>>? _ctlSub;
  final _ctl = StreamController<Uint8List>.broadcast();
  Future<void> _ctlTail = Future.value();   // une demande CTL à la fois

  /// Trésor annoncé par le chien (numéro, voir hunt.dart).
  void Function(int id)? onTreasure;

  final connected = ValueNotifier<bool>(false);
  final settings = ValueNotifier<VulcSettings?>(null);
  final info = ValueNotifier<VulcInfo?>(null);
  int _mtu = 23;
  bool _linkUp = false;   // lien BLE établi (avant même la fin de la lecture)
  int _misses = 0;        // lectures INFO ratées d'affilée

  /// Toute opération GATT passe ici (#36). Lien coupé : refuser tout de suite,
  /// sinon flutter_reactive_ble ouvre une connexion fantôme sans limite de
  /// temps, que la tentative suivante réutilise. Et jamais d'attente infinie.
  Future<T> _op<T>(Future<T> Function() f) {
    if (!_linkUp) return Future.error(StateError('Chien déconnecté'));
    return f().timeout(const Duration(seconds: 10));
  }

  Future<void> _write(Uuid c, List<int> value) =>
      _op(() => _ble.writeCharacteristicWithResponse(_char(c), value: value));

  Future<List<int>> _read(Uuid c) => _op(() => _ble.readCharacteristic(_char(c)));

  QualifiedCharacteristic _char(Uuid c) => QualifiedCharacteristic(
      serviceId: VulcUuids.service, characteristicId: c, deviceId: id);

  /// Se connecte et lit l'état. Se termine quand la connexion est prête.
  Future<void> connect() async {
    final ready = Completer<void>();
    _conn = _ble
        .connectToDevice(id: id, connectionTimeout: const Duration(seconds: 12))
        .listen((u) async {
      switch (u.connectionState) {
        case DeviceConnectionState.connected:
          if (_linkUp) return;   // l'état peut être annoncé deux fois
          _linkUp = true;
          try {
            _mtu = await _op(() => _ble.requestMtu(deviceId: id, mtu: 247));
            await _op(() => _ble.discoverAllServices(id));
            await refreshInfo();
            await _readSettings();
            _settingsSub = _ble
                .subscribeToCharacteristic(_char(VulcUuids.settings))
                .listen(_onSettings, onError: (_) {});
            _ctlSub = _ble
                .subscribeToCharacteristic(_char(VulcUuids.ctl))
                .listen(_onCtl, onError: (_) {});
            if (!_linkUp) throw StateError('Connexion perdue');
            connected.value = true;
            if (!ready.isCompleted) ready.complete();
          } catch (e) {
            if (!ready.isCompleted) ready.completeError(e);
          }
          break;
        case DeviceConnectionState.disconnected:
          _linkUp = false;
          connected.value = false;
          if (!ready.isCompleted) {
            ready.completeError(StateError('Connexion refusée'));
          }
          break;
        default:
          break;
      }
    }, onError: (Object e) {
      _linkUp = false;
      connected.value = false;
      if (!ready.isCompleted) ready.completeError(e);
    });
    // Limite globale : l'appelant ferme alors la connexion et recommence.
    return ready.future.timeout(const Duration(seconds: 25));
  }

  Future<void> disconnect() async {
    _linkUp = false;
    connected.value = false;
    // Les deux annulations partent ensemble : si l'une reste bloquée sur un
    // lien mort, l'autre libère quand même la connexion.
    try {
      await Future.wait([
        _settingsSub?.cancel() ?? Future<void>.value(),
        _ctlSub?.cancel() ?? Future<void>.value(),
        _conn?.cancel() ?? Future<void>.value(),
      ]).timeout(const Duration(seconds: 3));
    } catch (_) {}
  }

  /// Le chien répond-il encore ? Un lien peut mourir sans que l'appli soit
  /// prévenue : après deux lectures ratées, on le déclare perdu.
  Future<void> checkAlive() async {
    if (!connected.value) return;
    try {
      await refreshInfo();
      _misses = 0;
    } catch (_) {
      if (++_misses >= 2) {
        _linkUp = false;
        connected.value = false;
      }
    }
  }

  void _onSettings(List<int> data) {
    try {
      settings.value =
          VulcSettings.fromJson(jsonDecode(utf8.decode(data)) as Map<String, dynamic>);
    } catch (_) {}
  }

  Future<void> _readSettings() async {
    _onSettings(await _read(VulcUuids.settings));
  }

  Future<void> refreshInfo() async {
    final data = await _read(VulcUuids.info);
    info.value =
        VulcInfo.fromJson(jsonDecode(utf8.decode(data)) as Map<String, dynamic>);
  }

  Future<void> writeSettings(VulcSettings s) async {
    settings.value = s;
    await _write(VulcUuids.settings, utf8.encode(jsonEncode(s.toJson())));
  }

  /// Heure locale « naïve » (comme le chien la stocke) : secondes Unix + décalage
  /// du fuseau du téléphone.
  Future<void> syncTime() async {
    final now = DateTime.now();
    final local = now.millisecondsSinceEpoch ~/ 1000 + now.timeZoneOffset.inSeconds;
    final b = ByteData(4)..setUint32(0, local, Endian.little);
    await _write(VulcUuids.time, b.buffer.asUint8List());
  }

  Future<void> sendWeather(VulcWeather w) async {
    await _write(VulcUuids.weather, utf8.encode(jsonEncode(w.toJson())));
  }

  /// Envoie une photo (JPEG 464x464) au chien, en morceaux. [progress] reçoit
  /// 0..1. Attend la confirmation du chien (INFO up_n) : true = enregistrée.
  /// [slot] 1..3 : photo souvenir, cachée jusqu'à son palier.
  Future<bool> uploadPhoto(Uint8List jpeg,
      {int slot = 0, void Function(double)? progress}) async {
    await refreshInfo();
    final before = info.value?.upN ?? 0;
    final start = ByteData(slot == 0 ? 5 : 6)
      ..setUint8(0, 1)
      ..setUint32(1, jpeg.length, Endian.little);
    if (slot != 0) start.setUint8(5, slot);
    await _write(VulcUuids.photo, start.buffer.asUint8List());
    final chunk = (_mtu - 3 - 5).clamp(20, 239);
    for (var off = 0; off < jpeg.length; off += chunk) {
      final end = (off + chunk).clamp(0, jpeg.length);
      final b = BytesBuilder(copy: false)
        ..addByte(2)
        ..add((ByteData(4)..setUint32(0, off, Endian.little)).buffer.asUint8List())
        ..add(jpeg.sublist(off, end));
      await _write(VulcUuids.photo, b.takeBytes());
      progress?.call(end / jpeg.length);
    }
    await _write(VulcUuids.photo, [3]);
    // Le chien écrit en flash puis met INFO à jour.
    for (var i = 0; i < 30; i++) {
      await Future.delayed(const Duration(milliseconds: 500));
      await refreshInfo();
      final inf = info.value;
      if (inf != null && inf.upN != before) return inf.upOk;
    }
    return false;
  }

  // --- CTL : photos, souvenirs, messages du jour, trésors (#38, #41) --------
  void _onCtl(List<int> v) {
    if (v.isEmpty) return;
    if (v[0] == 0x10 && v.length >= 2) {
      onTreasure?.call(v[1]);
      return;
    }
    if (!_ctl.isClosed) _ctl.add(Uint8List.fromList(v));
  }

  /// Envoie [cmd] et lit les réponses jusqu'à ce que [onMsg] renvoie true.
  /// Les demandes se suivent : leurs réponses ne se mélangent pas.
  Future<void> _ask(List<int> cmd, bool Function(Uint8List) onMsg,
      {Duration idle = const Duration(seconds: 8)}) {
    final run = _ctlTail.then((_) async {
      final done = Completer<void>();
      Timer? timer;
      void arm() {
        timer?.cancel();
        timer = Timer(idle, () {
          if (!done.isCompleted) done.completeError(TimeoutException('Vulc ne répond pas'));
        });
      }

      final sub = _ctl.stream.listen((m) {
        if (done.isCompleted) return;
        arm();
        try {
          if (onMsg(m)) done.complete();
        } catch (e) {
          done.completeError(e);
        }
      });
      void lost() {
        if (!connected.value && !done.isCompleted) {
          done.completeError(StateError('Vulc déconnecté'));
        }
      }

      connected.addListener(lost);
      // Une erreur peut arriver pendant l'écriture : ne pas la laisser orpheline.
      done.future.ignore();
      try {
        await _write(VulcUuids.ctl, cmd);
        if (!done.isCompleted) arm();
        await done.future;
      } finally {
        timer?.cancel();
        connected.removeListener(lost);
        await sub.cancel();
      }
    });
    _ctlTail = run.then((_) {}, onError: (_) {});
    return run;
  }

  static int _u32(Uint8List b, int at) => ByteData.sublistView(b).getUint32(at, Endian.little);

  Future<bool> _command(List<int> cmd) async {
    var ok = false;
    await _ask(cmd, (m) {
      if (m[0] != 0x84 || m.length < 3 || m[1] != cmd[0]) return false;
      ok = m[2] == 1;
      return true;
    });
    return ok;
  }

  /// Toutes les photos, souvenirs encore cachés compris.
  Future<List<VulcPhoto>> listPhotos() async {
    final out = <VulcPhoto>[];
    await _ask([0x01], (m) {
      if (m[0] != 0x81 || m.length < 7) return false;
      if (m[2] == 0) return true;
      out.add(VulcPhoto(utf8.decode(m.sublist(7)), _u32(m, 3)));
      return out.length == m[2];
    });
    return out;
  }

  /// Copie une photo du chien vers le téléphone ; null si elle n'existe plus.
  Future<Uint8List?> readPhoto(String name) async {
    Uint8List? buf;
    var got = 0, missing = false;
    await _ask([0x02, ...utf8.encode(name)], (m) {
      if (m[0] == 0x84 && m.length >= 3 && m[1] == 0x02) return missing = true;
      if (m[0] == 0x83) {
        buf = Uint8List(_u32(m, 1));
        got = 0;
      } else if (m[0] == 0x82 && buf != null) {
        final off = _u32(m, 1), data = m.sublist(5);
        if (off != got || off + data.length > buf!.length) {
          throw const FormatException('Morceau de photo manquant');
        }
        buf!.setAll(off, data);
        got += data.length;
        return got == buf!.length;
      }
      return false;
    });
    return missing ? null : buf;
  }

  Future<bool> deletePhoto(String name) => _command([0x03, ...utf8.encode(name)]);
  Future<bool> showPhoto(String name) => _command([0x04, ...utf8.encode(name)]);

  /// Souvenirs gagnés (bit 0 = le premier). Le chien l'oublie à chaque
  /// redémarrage, et n'annonce ses trésors qu'après ce message.
  Future<bool> unlock(int mask) => _command([0x05, mask]);

  Future<List<DayMessage>> dayMessages() async {
    final out = <DayMessage>[];
    await _ask([0x07], (m) {
      if (m[0] != 0x87 || m.length < 5) return false;
      if (m[2] == 0) return true;
      out.add(DayMessage(m[3], m[4], utf8.decode(m.sublist(5), allowMalformed: true)));
      return out.length == m[2];
    });
    out.sort((a, b) => (a.month * 100 + a.day).compareTo(b.month * 100 + b.day));
    return out;
  }

  /// Texte vide = effacer le message de ce jour.
  Future<bool> setDayMessage(DayMessage d) =>
      _command([0x06, d.month, d.day, ...utf8.encode(d.text)]);
}
