import 'package:flutter/material.dart' hide Page;

import '../hunt.dart';
import '../link.dart';
import '../ui.dart';
import 'photos.dart';

class HuntTab extends StatefulWidget {
  const HuntTab({super.key, required this.link});
  final VulcLink link;
  @override
  State<HuntTab> createState() => _HuntTabState();
}

class _HuntTabState extends State<HuntTab> {
  Family _family = Family.words;
  bool _secret = false;         // un trésor pas encore trouvé a été touché
  HuntState get hunt => widget.link.hunt;

  static const _names = {
    Family.words: 'Mots',
    Family.gestures: 'Gestes',
    Family.moments: 'Moments',
  };

  String get _message =>
      _secret ? 'Pas encore trouvé. L’icône est ton indice.' : kFamilyIntro[_family]!;

  void _open(Treasure t) {
    final found = hunt.found.contains(t.id);
    setState(() => _secret = !found);
    if (found) showDialog<void>(context: context, builder: (_) => TreasureCard(t));
  }

  @override
  Widget build(BuildContext context) => Page(gap: 14, children: [
        Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, spacing: 8, children: [
          const Flexible(
              child: FittedBox(fit: BoxFit.scaleDown, child: H1('Chasse au trésor'))),
          Text('${hunt.count} / ${kTreasures.length}',
              semanticsLabel: '${hunt.count} trouvés sur ${kTreasures.length}',
              style: title(22, kBrown)),
        ]),
        Row(spacing: 8, children: [for (final f in Family.values) Expanded(child: _tab(f))]),
        ConstrainedBox(
          constraints: const BoxConstraints(minHeight: 40),
          child: Semantics(liveRegion: true, child: Small(_message)),
        ),
        GridView(
          shrinkWrap: true,
          physics: const NeverScrollableScrollPhysics(),
          padding: EdgeInsets.zero,
          gridDelegate: const SliverGridDelegateWithFixedCrossAxisCount(
              crossAxisCount: 3, mainAxisSpacing: 10, crossAxisSpacing: 10, mainAxisExtent: 82),
          children: [
            for (final t in kTreasures)
              if (t.family == _family) _tile(t),
          ],
        ),
        const H2('Souvenirs à gagner'),
        Row(crossAxisAlignment: CrossAxisAlignment.start, children: [
          for (var slot = 1; slot <= kSteps.length; slot++) Expanded(child: _souvenir(slot)),
        ]),
      ]);

  Widget _tab(Family f) {
    final on = f == _family;
    final total = kTreasures.where((t) => t.family == f).length;
    return Material(
      color: on ? kBrown : Colors.white,
      borderRadius: BorderRadius.circular(22),
      clipBehavior: Clip.antiAlias,
      child: InkWell(
        onTap: () => setState(() {
          _family = f;
          _secret = false;
        }),
        child: Container(
          height: 44,
          alignment: Alignment.center,
          padding: const EdgeInsets.symmetric(horizontal: 8),
          child: FittedBox(
            fit: BoxFit.scaleDown,
            child: Text('${_names[f]} ${hunt.countOf(f)}/$total',
                style: title(15, on ? Colors.white : kInk)),
          ),
        ),
      ),
    );
  }

  Widget _tile(Treasure t) {
    final ok = hunt.found.contains(t.id);
    return Material(
      color: ok ? Colors.white : kSand,
      borderRadius: BorderRadius.circular(20),
      clipBehavior: Clip.antiAlias,
      child: InkWell(
        onTap: () => _open(t),
        child: Padding(
          padding: const EdgeInsets.symmetric(horizontal: 4),
          child: Column(mainAxisAlignment: MainAxisAlignment.center, spacing: 2, children: [
            VIcon(t.icon, size: 32, color: ok ? t.color ?? kBrown : kSandInk),
            FittedBox(
              fit: BoxFit.scaleDown,
              child: Text(ok ? t.label : '? ? ?',
                  semanticsLabel: ok ? t.label : 'Pas encore trouvé',
                  style: title(15, ok ? kInk : kSoft)),
            ),
          ]),
        ),
      ),
    );
  }

  Widget _souvenir(int slot) {
    final won = hunt.mask & (1 << (slot - 1)) != 0;
    final photo = widget.link.photos.souvenir(slot);
    final image = photo == null ? null : photoImage(widget.link, photo);
    final left = kSteps[slot - 1] - hunt.count;
    return InkWell(
      borderRadius: BorderRadius.circular(20),
      onTap: won && photo != null
          ? () => Navigator.of(context).push(MaterialPageRoute<void>(
              builder: (_) => PhotoScreen(link: widget.link, photo: photo)))
          : null,
      child: Column(spacing: 5, children: [
        SizedBox.square(
          dimension: 76,
          child: won && image != null
              ? RoundPhoto(image)
              : CircleAvatar(
                  backgroundColor: won ? kBlush : kSand,
                  child: won
                      ? const VIcon('heart', size: 28)
                      : const VIcon('lock', size: 28, color: Color(0xFF8A7A68)),
                ),
        ),
        Text(won ? 'Gagné' : 'Encore $left trésor${left > 1 ? 's' : ''}',
            textAlign: TextAlign.center,
            style: TextStyle(
                fontSize: 13,
                fontWeight: won ? FontWeight.w600 : FontWeight.w400,
                color: won ? kInk : kSoft)),
      ]),
    );
  }
}

/// Vignette d'un trésor trouvé : Vulc le rejoue sur le téléphone (#50).
class TreasureCard extends StatelessWidget {
  const TreasureCard(this.treasure, {super.key});
  final Treasure treasure;

  @override
  Widget build(BuildContext context) => Dialog(
        backgroundColor: kIvory,
        surfaceTintColor: kIvory,
        shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(28)),
        child: SingleChildScrollView(
          padding: const EdgeInsets.fromLTRB(22, 24, 22, 18),
          child: Column(mainAxisSize: MainAxisSize.min, spacing: 12, children: [
            // Même écran rond que Vulc, avec son bord brun.
            Container(
              width: 236,
              height: 236,
              padding: const EdgeInsets.all(8),
              decoration: const BoxDecoration(color: kBrown, shape: BoxShape.circle),
              child: ClipOval(
                child: ColoredBox(
                  color: Colors.black,
                  child: Image.asset(treasure.clip,
                      fit: BoxFit.cover,
                      filterQuality: FilterQuality.medium,
                      semanticLabel: 'Vulc : ${treasure.label}'),
                ),
              ),
            ),
            H2(treasure.label),
            Text('${treasure.description[0].toUpperCase()}${treasure.description.substring(1)}',
                textAlign: TextAlign.center),
            BigButton('Fermer', primary: false, onTap: () => Navigator.pop(context)),
          ]),
        ),
      );
}
