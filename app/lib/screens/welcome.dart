import 'package:flutter/material.dart' hide Page;

import '../link.dart';
import '../relay.dart';
import '../ui.dart';
import 'phone.dart';

/// Première ouverture : trouver Vulc, puis les autorisations une par une.
class WelcomeScreen extends StatefulWidget {
  const WelcomeScreen({super.key, required this.link, required this.onDone});
  final VulcLink link;
  final VoidCallback onDone;
  @override
  State<WelcomeScreen> createState() => _WelcomeScreenState();
}

class _WelcomeScreenState extends State<WelcomeScreen>
    with WidgetsBindingObserver, RelayStatus<WelcomeScreen> {
  VulcLink get link => widget.link;
  bool _searching = false;
  final _skipped = <int>{};

  static const _steps = [
    ('Trouver Vulc', 'Allume-le et garde-le près du téléphone.', 'Chercher Vulc'),
    ('Agenda', 'Pour te rappeler tes rendez-vous.', 'Autoriser l’agenda'),
    ('Mails et musique', 'Pour afficher les nouveaux mails et la pochette du morceau.',
        'Ouvrir l’accès aux notifications'),
    ('Toujours actif', 'Pour qu’Android ne coupe pas le lien.', 'Garder le lien actif'),
  ];

  bool _done(int i) => switch (i) {
        0 => link.connected,
        1 => ok('calendar'),
        2 => ok('notifAccess'),
        _ => ok('batteryExempt'),
      };

  Future<void> _act(int i) async {
    switch (i) {
      case 0:
        setState(() => _searching = true);
        link.searchNow();
      case 1:
        await RelayBridge.requestCalendar();
      case 2:
        await RelayBridge.openNotificationAccess();
      case 3:
        await RelayBridge.requestBatteryExemption();
    }
    await reload();
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
        listenable: link,
        builder: (context, _) {
          final now = [
            for (var i = 0; i < _steps.length; i++)
              if (!_done(i) && !_skipped.contains(i)) i
          ].firstOrNull;
          final wait = now == 0 && _searching && link.btAllowed && link.problem == null;
          return Scaffold(
            body: Page(
              inShell: false,
              bottom: Column(spacing: 4, children: [
                BigButton(
                  now == null ? 'C’est parti !' : wait ? 'Je le cherche…' : _steps[now].$3,
                  onTap: now == null
                      ? widget.onDone
                      : wait
                          ? null
                          : () => _act(now),
                ),
                if (now != null)
                  TextButton(
                    onPressed: () => setState(() => _skipped.add(now)),
                    child: Text('Plus tard', style: title(16, kBrown)),
                  ),
              ]),
              children: [
                Center(child: DogFace(size: 200, asleep: !link.connected)),
                Column(spacing: 6, children: [
                  H1(link.connected ? 'Vulc est là !' : 'Bonjour !'),
                  Small(
                      link.problem != null
                          ? '${link.problem} ${link.problemHint}'
                          : (!link.connected
                              ? 'Je suis l’appli de Vulc. Commençons par le trouver.'
                              : now == null
                                  ? 'Tout est prêt.'
                                  : 'Encore quelques autorisations et il sera à jour tout seul.'),
                      align: TextAlign.center),
                ]),
                VCard(
                  child: Column(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    spacing: 16,
                    children: [
                      for (var i = 0; i < _steps.length; i++) _step(i, i == now),
                    ],
                  ),
                ),
              ],
            ),
          );
        },
      );

  Widget _step(int i, bool now) {
    final done = _done(i);
    return Row(crossAxisAlignment: CrossAxisAlignment.start, spacing: 14, children: [
      CircleAvatar(
        radius: 16,
        backgroundColor: done
            ? kGreen
            : now
                ? kBrown
                : kLine,
        child: done ? const VIcon('ok', size: 20, color: Colors.white) : null,
      ),
      Expanded(
        child: Padding(
          padding: const EdgeInsets.only(top: 4),
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 2, children: [
            H2(_steps[i].$1),
            Small(i == 0 && done ? 'C’est fait, il est connecté.' : _steps[i].$2),
            if (i == 2 && now) ...[
              const SizedBox(height: 4),
              const Small(kRestrictedHint),
              const LinkButton('Ouvrir les infos de l’appli', onTap: RelayBridge.openAppSettings),
            ],
          ]),
        ),
      ),
    ]);
  }
}
