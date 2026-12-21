import 'dart:async';

import 'package:flutter/material.dart' hide Page;

import '../link.dart';
import '../relay.dart';
import '../ui.dart';
import 'prepare.dart';

/// État du relais natif, relu tant que l'écran est visible.
mixin RelayStatus<T extends StatefulWidget> on State<T>, WidgetsBindingObserver {
  Map<String, dynamic>? status;
  Timer? _poll;

  bool get polling => true;
  bool ok(String k) => status?[k] == true;
  String diag(String k) => ((status?['diag'] as Map?)?[k] ?? '—').toString();

  @override
  void initState() {
    super.initState();
    WidgetsBinding.instance.addObserver(this);
    reload();
    _poll = Timer.periodic(const Duration(seconds: 3), (_) {
      if (polling) reload();
    });
  }

  @override
  void dispose() {
    WidgetsBinding.instance.removeObserver(this);
    _poll?.cancel();
    super.dispose();
  }

  // Retour depuis les réglages Android : relire les autorisations.
  @override
  void didChangeAppLifecycleState(AppLifecycleState state) {
    if (state == AppLifecycleState.resumed) reload();
  }

  Future<void> reload() async {
    try {
      final s = await RelayBridge.status();
      if (mounted) setState(() => status = s);
    } catch (_) {}
  }
}

/// Android bloque parfois cet accès pour une appli installée à la main.
const kRestrictedHint = 'Si Android refuse (« paramètre restreint ») : ouvre les infos de '
    'l’appli, menu ⋮ en haut à droite, « Autoriser les paramètres restreints », puis réessaie.';

class PhoneTab extends StatefulWidget {
  const PhoneTab({super.key, required this.link, required this.active});
  final VulcLink link;
  final bool active;
  @override
  State<PhoneTab> createState() => _PhoneTabState();
}

class _PhoneTabState extends State<PhoneTab> with WidgetsBindingObserver, RelayStatus<PhoneTab> {
  VulcLink get link => widget.link;

  @override
  bool get polling => widget.active;

  @override
  void didUpdateWidget(PhoneTab old) {
    super.didUpdateWidget(old);
    if (widget.active && !old.active) reload();
  }

  Future<void> _relay(bool on) async {
    if (!on) {
      await RelayBridge.stop();
    } else {
      final id = link.device?.id ?? status?['address'] as String?;
      if (id == null) {
        toast(context, 'Réveille d’abord Vulc : il doit se connecter une première fois.');
        return;
      }
      await RelayBridge.start(id);
    }
    await reload();
  }

  @override
  Widget build(BuildContext context) => Page(children: [
        const H1('Téléphone'),
        VCard(
          child: _Switch(
              'Rester relié à Vulc',
              'Heure, météo, agenda, mails et musique, même quand l’appli est fermée',
              ok('enabled'),
              _relay),
        ),
        VCard(
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 12, children: [
            const H2('Ce que Vulc reçoit'),
            _Perm(
                'sun',
                'Heure et météo',
                link.weatherDenied
                    ? 'Position refusée : pas de météo'
                    : link.lastSync == null
                        ? 'Dès qu’il se réveille'
                        : 'À jour ${ago(link.lastSync!)}',
                !link.weatherDenied,
                RelayBridge.openAppSettings),
            _Perm('calendar', 'Agenda', 'Tes prochains rendez-vous', ok('calendar'), () async {
              await RelayBridge.requestCalendar();
              await reload();
            }),
            _Perm('mail', 'Mails et musique', 'Accès aux notifications', ok('notifAccess'),
                RelayBridge.openNotificationAccess),
            if (status != null && !ok('notifAccess')) ...[
              const Small(kRestrictedHint),
              const LinkButton('Ouvrir les infos de l’appli', onTap: RelayBridge.openAppSettings),
            ],
            _Perm('battery', 'Toujours actif', 'Android ne coupe pas le lien', ok('batteryExempt'),
                RelayBridge.requestBatteryExemption),
          ]),
        ),
        VCard(
          child: _Switch('Montrer les détails',
              'Titres des rendez-vous, expéditeur et objet des mails', ok('details'), (v) async {
            await RelayBridge.config(details: v);
            await reload();
          }),
        ),
        VCard(
          onTap: () => Navigator.of(context).push(
              MaterialPageRoute<void>(builder: (_) => DiagnosticScreen(link: link))),
          child: Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
            Flexible(child: Text('Diagnostic et versions', style: title(16, kBrown))),
            const VIcon('go'),
          ]),
        ),
      ]);
}

class _Switch extends StatelessWidget {
  const _Switch(this.label, this.detail, this.value, this.onChanged);
  final String label, detail;
  final bool value;
  final ValueChanged<bool> onChanged;
  @override
  Widget build(BuildContext context) => MergeSemantics(
        child: Row(spacing: 14, children: [
          Expanded(
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 2, children: [
              H2(label),
              Small(detail),
            ]),
          ),
          Switch(
            value: value,
            onChanged: onChanged,
            activeTrackColor: kBrown,
            inactiveTrackColor: const Color(0xFF8F7B70),
            thumbColor: const WidgetStatePropertyAll(Colors.white),
            trackOutlineColor: const WidgetStatePropertyAll(Colors.transparent),
          ),
        ]),
      );
}

class _Perm extends StatelessWidget {
  const _Perm(this.icon, this.label, this.detail, this.ok, this.onFix);
  final String icon, label, detail;
  final bool ok;
  final VoidCallback onFix;
  @override
  Widget build(BuildContext context) => ConstrainedBox(
        constraints: const BoxConstraints(minHeight: 48),
        child: Row(spacing: 12, children: [
          VIcon(icon),
          Expanded(
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, children: [
              Text(label, style: const TextStyle(fontSize: 16, fontWeight: FontWeight.w600)),
              Small(detail),
            ]),
          ),
          if (ok)
            Semantics(label: 'Autorisé', child: const VIcon('ok', color: kGreen))
          else
            FilledButton(
              style: FilledButton.styleFrom(
                  minimumSize: const Size(0, 44),
                  padding: const EdgeInsets.symmetric(horizontal: 16),
                  textStyle: title(15)),
              onPressed: onFix,
              child: const Text('Autoriser'),
            ),
        ]),
      );
}

class DiagnosticScreen extends StatefulWidget {
  const DiagnosticScreen({super.key, required this.link});
  final VulcLink link;
  @override
  State<DiagnosticScreen> createState() => _DiagnosticScreenState();
}

class _DiagnosticScreenState extends State<DiagnosticScreen>
    with WidgetsBindingObserver, RelayStatus<DiagnosticScreen> {
  Widget _row(String k, String v) => Row(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          SizedBox(width: 120, child: Small(k)),
          Expanded(child: Text(v, style: const TextStyle(fontSize: 14, height: 1.4))),
        ],
      );

  @override
  Widget build(BuildContext context) {
    final info = widget.link.device?.info.value;
    return SubPage(name: 'Diagnostic et versions', children: [
      VCard(
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 6, children: [
          const H2('Versions'),
          // Appui long : écran caché de préparation des surprises (#41).
          GestureDetector(
            behavior: HitTestBehavior.opaque,
            onLongPress: () => Navigator.of(context).push(
                MaterialPageRoute<void>(builder: (_) => PrepareScreen(link: widget.link))),
            child: Padding(
              padding: const EdgeInsets.symmetric(vertical: 8),
              child: _row('Appli', '${status?['version'] ?? '—'}'),
            ),
          ),
          _row('Vulc', info?.firmware ?? 'pas connecté'),
          if (info != null) _row('Écoute', info.voice ? 'active' : 'inactive'),
        ]),
      ),
      VCard(
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 6, children: [
          const H2('Lien avec Vulc'),
          _row('État', diag('ble')),
          _row('Agenda', diag('agenda')),
          _row('Mails', diag('mail')),
          _row('Météo', diag('weather')),
          _row('Appli musique', diag('media_app')),
          _row('Morceau',
              '${diag('media_title')}, ${diag('media_artist')} (${diag('media_state')})'),
          _row('Pochette', diag('art_source')),
          _row('Envoi', diag('art_sent')),
          if (diag('media_error') != '—') _row('Erreur', diag('media_error')),
        ]),
      ),
    ]);
  }
}
