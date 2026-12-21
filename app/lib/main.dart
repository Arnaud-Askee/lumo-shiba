import 'dart:async';
import 'dart:io';

import 'package:flutter/material.dart';
import 'package:flutter_colorpicker/flutter_colorpicker.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:shared_preferences/shared_preferences.dart';

import 'lumo_device.dart';
import 'photos_card.dart';
import 'relay.dart';
import 'weather_service.dart';

// Couleurs du coffret : tête brune sur fond ivoire.
const kBrown = Color(0xFF9C412B);
const kIvory = Color(0xFFF3EBDC);

final ble = FlutterReactiveBle();

void main() => runApp(const LumoApp());

class LumoApp extends StatelessWidget {
  const LumoApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Lumo',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(
        colorScheme: ColorScheme.fromSeed(
          seedColor: kBrown,
          primary: kBrown,
          surface: kIvory,
        ),
        scaffoldBackgroundColor: kIvory,
        useMaterial3: true,
      ),
      home: const ConnectScreen(),
    );
  }
}

// --- Couleur des yeux : le chien stocke du RGB565 ---------------------------
Color rgb565ToColor(int c) => Color.fromARGB(
      255,
      ((c >> 11) & 0x1F) * 255 ~/ 31,
      ((c >> 5) & 0x3F) * 255 ~/ 63,
      (c & 0x1F) * 255 ~/ 31,
    );

int colorToRgb565(Color c) {
  final r = (c.r * 255).round(), g = (c.g * 255).round(), b = (c.b * 255).round();
  return ((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3);
}

// --- Écran de connexion -------------------------------------------------------
class ConnectScreen extends StatefulWidget {
  const ConnectScreen({super.key});

  @override
  State<ConnectScreen> createState() => _ConnectScreenState();
}

class _ConnectScreenState extends State<ConnectScreen> with WidgetsBindingObserver {
  static const _lastKey = 'last_device';
  static const _lastNameKey = 'last_device_name';

  final _found = <String, DiscoveredDevice>{};
  StreamSubscription<DiscoveredDevice>? _scan;
  String? _lastId;
  String _lastName = 'Lumo';
  String _status = 'Recherche de Lumo…';
  bool _connecting = false;
  Timer? _retry;
  bool _allowed = false;     // autorisations Bluetooth accordées
  bool _foreground = true;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _start();
  }

  /// En arrière-plan, le relais garde le lien : l'appli ne cherche plus. Au
  /// retour, elle réessaie tout de suite (#36).
  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.paused) {
      _foreground = false;
      _scan?.cancel();
    } else if (state == AppLifecycleState.resumed && !_foreground) {
      _foreground = true;
      if (_allowed && !_connecting) {
        _rescan();
        _tryLast();
      }
    }
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _retry?.cancel();
    _scan?.cancel();
    super.dispose();
  }

  Future<bool> _permissions() async {
    if (!Platform.isAndroid) return true;
    final res = await [
      Permission.bluetoothScan,
      Permission.bluetoothConnect,
      Permission.locationWhenInUse, // Android 11 et avant ; météo
    ].request();
    return res[Permission.bluetoothScan] != PermissionStatus.permanentlyDenied &&
        res[Permission.bluetoothConnect] != PermissionStatus.permanentlyDenied;
  }

  Future<void> _start() async {
    final prefs = await SharedPreferences.getInstance();
    _lastId = prefs.getString(_lastKey);
    if (!await _permissions()) {
      setState(() => _status = 'Autorise le Bluetooth dans les réglages Android.');
      return;
    }
    _allowed = true;
    if (!mounted) return;
    _lastName = prefs.getString(_lastNameKey) ?? 'Lumo';
    _rescan();
    // Le dernier chien peut être déjà relié au relais (il ne s'annonce plus) :
    // on s'y connecte directement, sans attendre la recherche. À retenter tant
    // qu'on cherche, aussi pour un chien choisi pendant cette session.
    _tryLast();
    _retry = Timer.periodic(const Duration(seconds: 10), (_) => _tryLast());
  }

  void _tryLast() {
    final id = _lastId;
    if (mounted && _foreground && !_connecting && id != null) {
      _connectTo(id, _lastName);
    }
  }

  void _rescan() {
    _scan?.cancel();
    setState(() {
      _found.clear();
      _status = 'Recherche de Lumo…';
    });
    _scan = ble.scanForDevices(
      withServices: [LumoUuids.service],
      scanMode: ScanMode.lowLatency,
    ).listen((d) {
      if (!mounted) return;
      setState(() => _found[d.id] = d);
      // Reconnexion automatique au dernier chien utilisé.
      if (d.id == _lastId && !_connecting) _connect(d);
    }, onError: (Object e) {
      if (mounted) setState(() => _status = 'Bluetooth indisponible : $e');
    });
  }

  Future<void> _connect(DiscoveredDevice d) =>
      _connectTo(d.id, d.name.isEmpty ? 'Lumo' : d.name);

  Future<void> _connectTo(String id, String name) async {
    if (_connecting) return;
    setState(() {
      _connecting = true;
      _status = 'Connexion à $name…';
    });
    await _scan?.cancel();
    final dev = LumoDevice(ble, id, name);
    try {
      await dev.connect();
      final prefs = await SharedPreferences.getInstance();
      await prefs.setString(_lastKey, id);
      await prefs.setString(_lastNameKey, name);
      _lastId = id;
      _lastName = name;
      // Relais en arrière-plan : démarré d'office (désactivable dans l'appli).
      if (await RelayBridge.wanted()) {
        try {
          await RelayBridge.start(id);
        } catch (_) {}
      }
      if (!mounted) return;
      await Navigator.of(context).push(
        MaterialPageRoute(builder: (_) => HomeScreen(device: dev)),
      );
      await dev.disconnect();
    } catch (e) {
      await dev.disconnect();
      if (mounted) setState(() => _status = 'Échec de la connexion : $e');
    }
    if (!mounted) return;
    setState(() => _connecting = false);
    if (_foreground) _rescan();
  }

  @override
  Widget build(BuildContext context) {
    final list = _found.values.toList()..sort((a, b) => b.rssi.compareTo(a.rssi));
    return Scaffold(
      appBar: AppBar(title: const Text('Lumo'), backgroundColor: kIvory),
      // SafeArea : le bouton du bas restait sous la barre de navigation.
      body: SafeArea(
        top: false,
        child: Column(
        children: [
          Padding(
            padding: const EdgeInsets.all(24),
            child: Image.asset('assets/icon/shiba_adaptive_foreground_1024.png',
                height: 160),
          ),
          Text(_status, textAlign: TextAlign.center),
          const SizedBox(height: 8),
          if (_connecting) const CircularProgressIndicator(color: kBrown),
          Expanded(
            child: ListView(
              children: [
                for (final d in list)
                  ListTile(
                    leading: const Icon(Icons.pets, color: kBrown),
                    title: Text(d.name.isEmpty ? 'Lumo' : d.name),
                    subtitle: Text('Signal ${d.rssi} dBm'),
                    trailing: d.id == _lastId ? const Icon(Icons.star) : null,
                    onTap: () => _connect(d),
                  ),
              ],
            ),
          ),
          Padding(
            padding: const EdgeInsets.all(16),
            child: OutlinedButton.icon(
              onPressed: _connecting ? null : _rescan,
              icon: const Icon(Icons.refresh),
              label: const Text('Relancer la recherche'),
            ),
          ),
        ],
      ),
      ),
    );
  }
}

// --- Écran principal -------------------------------------------------------------
class HomeScreen extends StatefulWidget {
  const HomeScreen({super.key, required this.device});
  final LumoDevice device;

  @override
  State<HomeScreen> createState() => _HomeScreenState();
}

class _HomeScreenState extends State<HomeScreen> with WidgetsBindingObserver {
  LumoDevice get dev => widget.device;
  String _sync = '';
  Timer? _timer;

  static const _langs = {'FR': 'Français', 'EN': 'English', 'NL': 'Nederlands', 'ES': 'Español'};

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    dev.connected.addListener(_onConnection);
    // Lien perdu juste avant l'ouverture de cet écran : personne n'écoutait.
    WidgetsBinding.instance.addPostFrameCallback((_) => _onConnection());
    _syncAll();
    // Tant que l'appli est ouverte : météo toutes les 30 min, infos toutes les 10 s.
    _timer = Timer.periodic(const Duration(seconds: 10), (t) {
      if (!dev.connected.value) return;
      dev.checkAlive();
      if (t.tick % 180 == 0) _syncAll();
    });
  }

  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.resumed) dev.checkAlive();
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _timer?.cancel();
    dev.connected.removeListener(_onConnection);
    super.dispose();
  }

  void _onConnection() {
    if (dev.connected.value || !mounted) return;
    // isActive est faux dès qu'on quitte par la flèche retour : la déconnexion
    // arrive alors pendant l'animation, et un second pop() retirait aussi
    // l'écran de recherche (écran noir, #35).
    final route = ModalRoute.of(context);
    if (route == null || !route.isActive) return;
    // Fermer d'abord un dialogue ouvert par-dessus (couleur des yeux) : sinon
    // on resterait sur cet écran avec un chien parti (#36).
    Navigator.of(context)
      ..popUntil((r) => r == route)
      ..pop();
  }

  Future<void> _syncAll() async {
    setState(() => _sync = 'Synchronisation…');
    final parts = <String>[];
    try {
      await dev.syncTime();
      parts.add('heure ✓');
    } catch (e) {
      parts.add('heure ✗');
    }
    try {
      final w = await WeatherService.fetch();
      if (w == null) {
        parts.add('météo : localisation refusée');
      } else {
        await dev.sendWeather(w);
        // Position pour le relais (météo toutes les 30 min, appli fermée).
        RelayBridge.config(lat: w.lat, lon: w.lon, city: w.city).catchError((_) {});
        parts.add('météo ✓ ${w.temp.toStringAsFixed(1)} °C'
            '${w.city.isEmpty ? '' : ' à ${w.city}'}');
      }
    } catch (e) {
      parts.add('météo ✗');
    }
    if (mounted) setState(() => _sync = parts.join(' · '));
  }

  Future<void> _update(LumoSettings Function(LumoSettings) f) async {
    final cur = dev.settings.value;
    if (cur == null) return;
    try {
      await dev.writeSettings(f(cur.copy()));
    } catch (e) {
      if (mounted) {
        ScaffoldMessenger.of(context)
            .showSnackBar(SnackBar(content: Text('Envoi impossible : $e')));
      }
    }
  }

  Future<void> _pickColor(LumoSettings s) async {
    Color picked = rgb565ToColor(s.eyeColor);
    final ok = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Couleur des yeux'),
        content: SingleChildScrollView(
          child: HueRingPicker(
            pickerColor: picked,
            onColorChanged: (c) => picked = c,
            enableAlpha: false,
            displayThumbColor: true,
          ),
        ),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Annuler')),
          FilledButton(onPressed: () => Navigator.pop(ctx, true), child: const Text('Appliquer')),
        ],
      ),
    );
    if (ok == true) _update((x) => x..eyeColor = colorToRgb565(picked));
  }

  @override
  Widget build(BuildContext context) {
    return Scaffold(
      appBar: AppBar(title: Text(dev.name), backgroundColor: kIvory),
      body: ListView(
        padding: EdgeInsets.fromLTRB(16, 16, 16, 16 + MediaQuery.paddingOf(context).bottom),
        children: [
          ValueListenableBuilder<LumoInfo?>(
            valueListenable: dev.info,
            builder: (_, info, _) => Card(
              child: ListTile(
                leading: Icon(
                  info?.charging == true ? Icons.battery_charging_full : Icons.battery_full,
                  color: kBrown,
                ),
                title: Text(info?.battery == null ? 'Batterie : —' : 'Batterie : ${info!.battery} %'),
                subtitle: Text(info == null
                    ? ''
                    : '${info.photos} photos · voix ${info.voice ? 'active' : 'inactive'}'
                        '\nFirmware ${info.firmware}'),
              ),
            ),
          ),
          Card(
            child: ListTile(
              leading: const Icon(Icons.sync, color: kBrown),
              title: const Text('Heure et météo'),
              subtitle: Text(_sync),
              trailing: IconButton(icon: const Icon(Icons.refresh), onPressed: _syncAll),
            ),
          ),
          PhotosCard(device: dev),
          RelayCard(address: dev.id),
          const SizedBox(height: 8),
          ValueListenableBuilder<LumoSettings?>(
            valueListenable: dev.settings,
            builder: (_, s, _) {
              if (s == null) return const Center(child: CircularProgressIndicator());
              return Card(
                child: Padding(
                  padding: const EdgeInsets.all(12),
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Text('Réglages', style: Theme.of(context).textTheme.titleMedium),
                      ListTile(
                        contentPadding: EdgeInsets.zero,
                        title: const Text('Couleur des yeux'),
                        trailing: CircleAvatar(backgroundColor: rgb565ToColor(s.eyeColor)),
                        onTap: () => _pickColor(s),
                      ),
                      _SliderRow(
                        label: 'Volume',
                        value: s.volume.toDouble(),
                        min: 0,
                        max: 100,
                        onDone: (v) => _update((x) => x..volume = v.round()),
                      ),
                      _SliderRow(
                        label: 'Luminosité',
                        value: s.brightness.toDouble(),
                        min: 20,
                        max: 255,
                        onDone: (v) => _update((x) => x..brightness = v.round()),
                      ),
                      ListTile(
                        contentPadding: EdgeInsets.zero,
                        title: const Text('Langue'),
                        trailing: DropdownButton<String>(
                          value: _langs.containsKey(s.lang) ? s.lang : 'FR',
                          items: [
                            for (final e in _langs.entries)
                              DropdownMenuItem(value: e.key, child: Text(e.value)),
                          ],
                          onChanged: (v) {
                            if (v != null) _update((x) => x..lang = v);
                          },
                        ),
                      ),
                      const Text('Orientation de l\'écran'),
                      const SizedBox(height: 6),
                      SegmentedButton<int>(
                        segments: const [
                          ButtonSegment(value: 0, label: Text('0°')),
                          ButtonSegment(value: 1, label: Text('90°')),
                          ButtonSegment(value: 2, label: Text('180°')),
                          ButtonSegment(value: 3, label: Text('270°')),
                        ],
                        selected: {s.orientation},
                        onSelectionChanged: (v) => _update((x) => x..orientation = v.first),
                      ),
                    ],
                  ),
                ),
              );
            },
          ),
        ],
      ),
    );
  }
}

/// Curseur qui n'envoie la valeur au chien qu'au relâchement.
class _SliderRow extends StatefulWidget {
  const _SliderRow({
    required this.label,
    required this.value,
    required this.min,
    required this.max,
    required this.onDone,
  });
  final String label;
  final double value, min, max;
  final ValueChanged<double> onDone;

  @override
  State<_SliderRow> createState() => _SliderRowState();
}

class _SliderRowState extends State<_SliderRow> {
  double? _drag;

  @override
  Widget build(BuildContext context) {
    final v = (_drag ?? widget.value).clamp(widget.min, widget.max);
    return Row(
      children: [
        SizedBox(width: 90, child: Text(widget.label)),
        Expanded(
          child: Slider(
            value: v,
            min: widget.min,
            max: widget.max,
            onChanged: (x) => setState(() => _drag = x),
            onChangeEnd: (x) {
              widget.onDone(x);
              setState(() => _drag = null);
            },
          ),
        ),
        SizedBox(width: 36, child: Text(v.round().toString(), textAlign: TextAlign.end)),
      ],
    );
  }
}
