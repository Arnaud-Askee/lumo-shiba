import 'package:flutter/material.dart' hide Page;

import '../hunt.dart';
import '../link.dart';
import '../ui.dart';
import 'photos.dart';

class HomeTab extends StatelessWidget {
  const HomeTab({super.key, required this.link, required this.onTab});
  final VulcLink link;
  final ValueChanged<int> onTab;

  @override
  Widget build(BuildContext context) {
    final on = link.connected;
    final s = link.device?.settings.value;
    return Page(children: [
      Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
        const H1('Vulc'),
        _Chip(on),
      ]),
      Center(
        child: DogFace(
          size: 260,
          asleep: !on,
          eye: s == null ? const Color(0xFFF5A21B) : rgb565ToColor(s.eyeColor),
        ),
      ),
      if (on) ..._awake(context) else ..._asleep(),
    ]);
  }

  List<Widget> _awake(BuildContext context) {
    final info = link.device!.info.value;
    final n = link.photos.visible(link.hunt.mask).length;
    return [
      Row(spacing: 10, children: [
        _Stat('battery', info?.battery == null ? '—' : '${info!.battery} %',
            info?.charging == true ? 'En charge' : 'Batterie'),
        _Stat('sun', link.temp == null ? '—' : '${link.temp!.round()} °C',
            link.city.isEmpty ? 'Météo' : link.city),
        _Stat('photo', '$n', n < 2 ? 'photo' : 'photos', onTap: () => onTab(1)),
      ]),
      VCard(
        onTap: () => onTab(2),
        child: Row(spacing: 14, children: [
          const VIcon('chest', size: 32),
          Expanded(
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 2, children: [
              const H2('Chasse au trésor'),
              Small(switch (link.hunt.count) {
                0 => '${kTreasures.length} trésors à trouver',
                1 => '1 trésor trouvé sur ${kTreasures.length}',
                final c => '$c trésors trouvés sur ${kTreasures.length}',
              }),
            ]),
          ),
          const VIcon('go', color: kInk),
        ]),
      ),
      BigButton('Ajouter une photo', icon: 'plus', onTap: () => addPhoto(context, link)),
    ];
  }

  List<Widget> _asleep() => [
        VCard(
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 6, children: [
            H2(link.problem ?? 'Vulc dort, ou il est trop loin'),
            Small(link.problem != null
                ? link.problemHint
                : 'Touche son écran pour le réveiller. L’appli se reconnecte toute seule '
                    'dès qu’il ouvre les yeux.'),
          ]),
        ),
        if (link.lastSeen != null)
          VCard(
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 6, children: [
              const H2('Dernières nouvelles'),
              Small('Vu ${ago(link.lastSeen!)}'
                  '${link.lastBattery == null ? '' : ', batterie à ${link.lastBattery} %'}. '
                  'Ses photos restent visibles dans l’onglet Photos.'),
            ]),
          ),
        BigButton(link.connecting ? 'Je le cherche…' : 'Chercher maintenant',
            primary: false, onTap: link.connecting ? null : link.searchNow),
      ];
}

class _Chip extends StatelessWidget {
  const _Chip(this.on);
  final bool on;
  @override
  Widget build(BuildContext context) => Container(
        padding: const EdgeInsets.symmetric(horizontal: 13, vertical: 7),
        decoration:
            BoxDecoration(color: Colors.white, borderRadius: BorderRadius.circular(16)),
        child: Row(mainAxisSize: MainAxisSize.min, spacing: 7, children: [
          CircleAvatar(
              radius: 4.5,
              backgroundColor: on ? const Color(0xFF2E8B50) : const Color(0xFFA89386)),
          Text(on ? 'Connecté' : 'Pas connecté',
              style: TextStyle(
                  fontSize: 14, fontWeight: FontWeight.w600, color: on ? kGreen : kSoft)),
        ]),
      );
}

class _Stat extends StatelessWidget {
  const _Stat(this.icon, this.value, this.label, {this.onTap});
  final String icon, value, label;
  final VoidCallback? onTap;
  @override
  Widget build(BuildContext context) => Expanded(
        child: VCard(
          onTap: onTap,
          padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 12),
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 2, children: [
            VIcon(icon, size: 22),
            FittedBox(child: Text(value, maxLines: 1, style: title(20))),
            Text(label,
                maxLines: 1,
                overflow: TextOverflow.ellipsis,
                style: const TextStyle(fontSize: 13, color: kSoft)),
          ]),
        ),
      );
}
