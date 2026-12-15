import 'dart:async';

import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:shared_preferences/shared_preferences.dart';

/// Pont vers le relais natif Android (RelayService.kt) : il garde le chien à
/// jour en arrière-plan (heure, météo, agenda, mails, musique).
class RelayBridge {
  static const _ch = MethodChannel('lumo/relay');
  static const _enabledKey = 'relay_enabled';

  static Future<bool> wanted() async =>
      (await SharedPreferences.getInstance()).getBool(_enabledKey) ?? true;

  static Future<void> start(String address) async {
    await (await SharedPreferences.getInstance()).setBool(_enabledKey, true);
    // Android 13+ : la notification du service a besoin de cette autorisation.
    await Permission.notification.request();
    await _ch.invokeMethod('start', {'address': address});
  }

  static Future<void> stop() async {
    await (await SharedPreferences.getInstance()).setBool(_enabledKey, false);
    await _ch.invokeMethod('stop');
  }

  static Future<void> config({bool? details, double? lat, double? lon, String? city}) =>
      _ch.invokeMethod('config', {
        'details': details,
        'lat': lat,
        'lon': lon,
        'city': city,
      });

  static Future<Map<String, dynamic>> status() async =>
      Map<String, dynamic>.from(await _ch.invokeMethod('status') as Map);

  static Future<bool> requestCalendar() async =>
      (await _ch.invokeMethod('requestCalendar')) as bool;

  static Future<void> openNotificationAccess() => _ch.invokeMethod('openNotificationAccess');
  static Future<void> openAppSettings() => _ch.invokeMethod('openAppSettings');
  static Future<void> requestBatteryExemption() => _ch.invokeMethod('requestBatteryExemption');
}

/// Carte « Relais du téléphone » : activation, autorisations, diagnostic.
class RelayCard extends StatefulWidget {
  const RelayCard({super.key, required this.address});
  final String address;

  @override
  State<RelayCard> createState() => _RelayCardState();
}

class _RelayCardState extends State<RelayCard> with WidgetsBindingObserver {
  Map<String, dynamic>? _st;
  Timer? _timer;

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    _refresh();
    _timer = Timer.periodic(const Duration(seconds: 3), (_) => _refresh());
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _timer?.cancel();
    super.dispose();
  }

  // Retour depuis les réglages Android : rafraîchir les autorisations.
  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.resumed) _refresh();
  }

  Future<void> _refresh() async {
    try {
      final s = await RelayBridge.status();
      if (mounted) setState(() => _st = s);
    } catch (_) {}
  }

  Widget _permRow(String label, bool ok, String hint, VoidCallback onFix) => ListTile(
        contentPadding: EdgeInsets.zero,
        dense: true,
        leading: Icon(ok ? Icons.check_circle : Icons.error_outline,
            color: ok ? Colors.green : Colors.orange),
        title: Text(label),
        subtitle: ok ? null : Text(hint),
        trailing: ok ? null : TextButton(onPressed: onFix, child: const Text('Autoriser')),
      );

  @override
  Widget build(BuildContext context) {
    final s = _st;
    if (s == null) return const SizedBox.shrink();
    final diag = Map<String, dynamic>.from((s['diag'] ?? {}) as Map);
    String d(String k) => (diag[k] ?? '—').toString();
    final enabled = s['enabled'] == true;

    return Card(
      child: Padding(
        padding: const EdgeInsets.all(12),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Text('Relais du téléphone', style: Theme.of(context).textTheme.titleMedium),
            SwitchListTile(
              contentPadding: EdgeInsets.zero,
              title: const Text('Garder Lumo à jour en arrière-plan'),
              subtitle: Text(enabled ? d('ble') : 'Heure, météo, agenda, mails, musique'),
              value: enabled,
              onChanged: (v) async {
                if (v) {
                  await RelayBridge.start(widget.address);
                } else {
                  await RelayBridge.stop();
                }
                _refresh();
              },
            ),
            _permRow('Agenda', s['calendar'] == true, 'Lire les agendas du téléphone', () async {
              await RelayBridge.requestCalendar();
              _refresh();
            }),
            _permRow(
              'Mails et musique',
              s['notifAccess'] == true,
              'Accès aux notifications. Si Android le bloque (« paramètre restreint ») : '
                  'Infos de l\'appli → ⋮ → Autoriser les paramètres restreints, puis réessayer.',
              () async {
                await RelayBridge.openNotificationAccess();
              },
            ),
            if (s['notifAccess'] != true)
              Align(
                alignment: Alignment.centerRight,
                child: TextButton(
                  onPressed: RelayBridge.openAppSettings,
                  child: const Text('Infos de l\'appli'),
                ),
              ),
            _permRow('Pas de mise en veille', s['batteryExempt'] == true,
                'Évite qu\'Android coupe le relais', () async {
              await RelayBridge.requestBatteryExemption();
            }),
            SwitchListTile(
              contentPadding: EdgeInsets.zero,
              title: const Text('Afficher les détails sur le chien'),
              subtitle: const Text('Titres des rendez-vous, expéditeur et objet des mails'),
              value: s['details'] == true,
              onChanged: (v) async {
                await RelayBridge.config(details: v);
                _refresh();
              },
            ),
            ExpansionTile(
              tilePadding: EdgeInsets.zero,
              title: const Text('Diagnostic'),
              children: [
                _diag('Agenda', d('agenda')),
                _diag('Mails', d('mail')),
                _diag('Météo', d('weather')),
                _diag('Appli musique', d('media_app')),
                _diag('Morceau', '${d('media_title')} — ${d('media_artist')} (${d('media_state')})'),
                _diag('Pochette', d('art_source')),
                _diag('Taille pochette', '${d('art_bytes')} octets'),
                _diag('Envoi', d('art_sent')),
                if (diag['media_error'] != null) _diag('Erreur', d('media_error')),
              ],
            ),
          ],
        ),
      ),
    );
  }

  Widget _diag(String k, String v) => Padding(
        padding: const EdgeInsets.symmetric(vertical: 2),
        child: Row(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            SizedBox(width: 120, child: Text(k, style: const TextStyle(color: Colors.black54))),
            Expanded(child: Text(v)),
          ],
        ),
      );
}
