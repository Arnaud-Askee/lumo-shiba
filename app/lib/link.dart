import 'dart:async';
import 'dart:io';

import 'package:flutter/widgets.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:shared_preferences/shared_preferences.dart';

import 'hunt.dart';
import 'photo_store.dart';
import 'relay.dart';
import 'vulc_device.dart';
import 'weather_service.dart';

/// Le lien avec Vulc : recherche, connexion, reconnexion toute seule, et tout
/// ce que l'appli sait de lui. Les écrans l'écoutent et restent utilisables
/// quand il dort.
class VulcLink extends ChangeNotifier with WidgetsBindingObserver {
  VulcLink(this._ble, {PhotoStore? photos, this.fetchWeather = WeatherService.fetch})
      : photos = photos ?? PhotoStore();

  final FlutterReactiveBle _ble;
  final Future<VulcWeather?> Function() fetchWeather;
  final PhotoStore photos;
  final hunt = HuntState();

  static const _idKey = 'last_device', _nameKey = 'last_device_name';
  static const _seenKey = 'last_seen', _batteryKey = 'last_battery';
  static const _tempKey = 'last_temp', _cityKey = 'last_city';

  VulcDevice? _dev;
  VulcDevice? get device => _dev;          // null = pas connecté
  bool get connected => _dev != null;
  bool connecting = false;
  bool btAllowed = true;
  String? problem;                         // Bluetooth éteint, refusé…
  String problemHint = '';                 // ce qu'on peut y faire
  bool _scanFailed = false;

  DateTime? lastSeen;
  int? lastBattery;
  double? temp;
  String city = '';
  DateTime? lastSync;                      // heure et météo envoyées
  bool weatherDenied = false;

  StreamSubscription<DiscoveredDevice>? _scan;
  Timer? _retry, _alive;
  String? _lastId;
  String _lastName = 'Vulc';
  bool _started = false, _foreground = true, _disposed = false;

  void _notify() {
    if (!_disposed) notifyListeners();
  }

  /// Ce que l'appli savait la dernière fois. À appeler avant le premier écran.
  Future<void> restore() async {
    final p = await SharedPreferences.getInstance();
    _lastId = p.getString(_idKey);
    _lastName = p.getString(_nameKey) ?? 'Vulc';
    final seen = p.getInt(_seenKey);
    lastSeen = seen == null ? null : DateTime.fromMillisecondsSinceEpoch(seen);
    lastBattery = p.getInt(_batteryKey);
    temp = p.getDouble(_tempKey);
    city = p.getString(_cityKey) ?? '';
    RelayBridge.channel.setMethodCallHandler((c) async {
      if (c.method == 'huntChanged') await hunt.refresh();
    });
    await photos.restore();
    await hunt.refresh();
  }

  /// Demande les autorisations puis cherche Vulc, et recommence tant qu'il faut.
  Future<void> start() async {
    if (_started) return;
    _started = true;
    WidgetsBinding.instance.addObserver(this);
    if (Platform.isAndroid) {
      final res = await [
        Permission.bluetoothScan,
        Permission.bluetoothConnect,
        Permission.locationWhenInUse,   // Android 11 et avant ; météo
      ].request();
      btAllowed = res[Permission.bluetoothScan]!.isGranted &&
          res[Permission.bluetoothConnect]!.isGranted;
      if (!btAllowed) {
        problem = 'L’appli n’a pas le droit d’utiliser le Bluetooth.';
        problemHint = 'Autorise « Appareils à proximité » dans les infos de l’appli.';
        _started = false;               // nouvel essai possible
        WidgetsBinding.instance.removeObserver(this);
        _notify();
        return;
      }
    }
    if (_disposed) return;
    problem = null;
    _rescan();
    // Vulc peut être déjà relié au relais (il ne s'annonce alors plus) : on s'y
    // connecte directement, sans attendre la recherche.
    _tryLast();
    _retry = Timer.periodic(const Duration(seconds: 10), (_) {
      // Recherche refusée par Android : recommencer jusqu'à ce qu'elle passe.
      if (_scanFailed && _foreground && !connecting && !connected) _rescan();
      _tryLast();
    });
    _alive = Timer.periodic(const Duration(seconds: 10), (t) {
      if (!connected) return;
      _dev!.checkAlive();
      if (t.tick % 180 == 0) syncAll();
    });
  }

  /// En arrière-plan, le relais garde le lien : l'appli ne cherche plus. Au
  /// retour, elle réessaie tout de suite (#36).
  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.paused) {
      _foreground = false;
      _scan?.cancel();
    } else if (state == AppLifecycleState.resumed) {
      hunt.refresh();                   // trésors notés par le relais entre-temps
      if (connected) {
        _dev!.checkAlive();
      } else if (!_foreground) {
        searchNow();
      }
      _foreground = true;
    }
  }

  void searchNow() {
    if (!_started) {
      start();
      return;
    }
    if (connected || connecting) return;
    _foreground = true;
    _rescan();
    _tryLast();
  }

  void _tryLast() {
    final id = _lastId;
    if (_foreground && !connecting && !connected && id != null) _connectTo(id, _lastName);
  }

  void _rescan() {
    _scan?.cancel();
    _scanFailed = false;
    _scan = _ble.scanForDevices(
      withServices: [VulcUuids.service],
      scanMode: ScanMode.lowLatency,
    ).listen((d) {
      problem = null;
      if (!connecting && !connected) _connectTo(d.id, d.name.isEmpty ? 'Vulc' : d.name);
    }, onError: (Object _) {
      _scanFailed = true;
      if (_ble.status == BleStatus.poweredOff) {
        problem = 'Le Bluetooth du téléphone est éteint.';
        problemHint = 'Allume-le, puis reviens ici.';
      } else {
        // Android limite le nombre de recherches ; une autre appli (montre,
        // capteur…) peut toutes les prendre.
        problem = 'Android ne laisse pas chercher Vulc.';
        problemHint = 'Une autre appli occupe sans doute le Bluetooth, par exemple celle '
            'd’une montre. Ferme-la, ou éteins puis rallume le Bluetooth.';
      }
      _notify();
    });
  }

  Future<void> _connectTo(String id, String name) async {
    if (connecting || connected) return;
    connecting = true;
    _notify();
    await _scan?.cancel();
    final dev = VulcDevice(_ble, id, name);
    dev.onTreasure = _onTreasure;
    try {
      await dev.connect();
    } catch (_) {
      await dev.disconnect();
      connecting = false;
      _notify();
      if (_foreground && !_disposed) _rescan();
      return;
    }
    connecting = false;
    if (_disposed) {
      await dev.disconnect();
      return;
    }
    await attach(dev);
  }

  /// Prend en main un chien déjà connecté.
  @visibleForTesting
  Future<void> attach(VulcDevice dev) async {
    _dev = dev;
    problem = null;
    dev.onTreasure = _onTreasure;
    dev.connected.addListener(_onConnection);
    dev.info.addListener(_onInfo);
    dev.settings.addListener(_notify);
    _onInfo();
    // Lien perdu juste avant d'écouter.
    _onConnection();
    if (_dev != dev) return;
    final p = await SharedPreferences.getInstance();
    await p.setString(_idKey, dev.id);
    await p.setString(_nameKey, dev.name);
    _lastId = dev.id;
    _lastName = dev.name;
    // D'abord les souvenirs gagnés : le chien attend ce message pour annoncer
    // ses trésors.
    try {
      await dev.unlock(hunt.mask);
    } catch (_) {}
    if (await RelayBridge.wanted()) {
      try {
        await RelayBridge.start(dev.id);
      } catch (_) {}
    }
    await syncAll();
    if (_dev == dev) await photos.sync(dev);
  }

  void _onInfo() {
    final i = _dev?.info.value;
    if (i != null) {
      lastSeen = DateTime.now();
      if (i.battery != null) lastBattery = i.battery;
      SharedPreferences.getInstance().then((p) {
        p.setInt(_seenKey, lastSeen!.millisecondsSinceEpoch);
        if (lastBattery != null) p.setInt(_batteryKey, lastBattery!);
      });
    }
    _notify();
  }

  void _onConnection() {
    final dev = _dev;
    if (dev == null || dev.connected.value) return;
    _dev = null;
    dev.connected.removeListener(_onConnection);
    dev.info.removeListener(_onInfo);
    dev.settings.removeListener(_notify);
    dev.disconnect();
    _notify();
    if (_foreground && !_disposed && _started) _rescan();
  }

  Future<void> _onTreasure(int id) async {
    final slot = await hunt.record(id).catchError((Object _) => 0);
    await hunt.refresh();
    if (slot == 0) return;
    // Pas de relais : c'est l'appli qui débloque et montre le souvenir, une
    // fois l'animation du chien finie.
    final dev = _dev;
    if (dev == null) return;
    try {
      await dev.unlock(hunt.mask);
      await Future<void>.delayed(const Duration(seconds: 7));
      await dev.showPhoto('s$slot.jpg');
    } catch (_) {}
  }

  Future<void> resetHunt() async {
    await hunt.reset();
    try {
      await _dev?.unlock(hunt.mask);
    } catch (_) {}
  }

  Future<void> syncAll() async {
    final dev = _dev;
    if (dev == null) return;
    try {
      await dev.syncTime();
      lastSync = DateTime.now();
    } catch (_) {}
    try {
      final w = await fetchWeather();
      weatherDenied = w == null;
      if (w != null) {
        await dev.sendWeather(w);
        temp = w.temp;
        city = w.city;
        final p = await SharedPreferences.getInstance();
        await p.setDouble(_tempKey, w.temp);
        await p.setString(_cityKey, w.city);
        // Position pour le relais (météo toutes les 30 min, appli fermée).
        await RelayBridge.config(lat: w.lat, lon: w.lon, city: w.city, code: w.code);
      }
    } catch (_) {}
    _notify();
  }

  Future<bool> updateSettings(VulcSettings Function(VulcSettings) f) async {
    final cur = _dev?.settings.value;
    if (cur == null) return false;
    try {
      await _dev!.writeSettings(f(cur.copy()));
      return true;
    } catch (_) {
      return false;
    }
  }

  @override
  void dispose() {
    _disposed = true;
    WidgetsBinding.instance.removeObserver(this);
    _retry?.cancel();
    _alive?.cancel();
    _scan?.cancel();
    _dev?.disconnect();
    super.dispose();
  }
}
