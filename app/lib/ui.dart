import 'package:flutter/material.dart';
import 'package:flutter_svg/flutter_svg.dart';

import 'icons.dart';

// Couleurs du coffret : tête brune sur fond ivoire.
const kBrown = Color(0xFF9C412B);
const kIvory = Color(0xFFF3EBDC);
const kInk = Color(0xFF2E1610);
const kSoft = Color(0xFF6B4A3F);
const kLine = Color(0xFFE2D3BC);
const kBlush = Color(0xFFF6DDD0);
const kGreen = Color(0xFF24603A);
const kSand = Color(0xFFE9DEC9);      // trésor ou souvenir pas encore trouvé
const kSandInk = Color(0xFFA89A86);

ThemeData vulcTheme() {
  final base = ThemeData(
    useMaterial3: true,
    fontFamily: 'NunitoSans',
    // Material espace les lettres pour Roboto ; Nunito Sans n'en a pas besoin.
    textTheme: const TextTheme(
      bodyLarge: TextStyle(letterSpacing: 0),
      bodyMedium: TextStyle(letterSpacing: 0),
      labelLarge: TextStyle(letterSpacing: 0),
    ),
    colorScheme: ColorScheme.fromSeed(seedColor: kBrown, primary: kBrown, surface: kIvory)
        .copyWith(onSurface: kInk),
    scaffoldBackgroundColor: kIvory,
  );
  return base.copyWith(
    sliderTheme: const SliderThemeData(
      activeTrackColor: kBrown,
      inactiveTrackColor: kLine,
      thumbColor: kBrown,
      trackHeight: 6,
    ),
    snackBarTheme: const SnackBarThemeData(
      behavior: SnackBarBehavior.floating,
      backgroundColor: kInk,
      contentTextStyle: TextStyle(fontFamily: 'NunitoSans', fontSize: 15, color: Colors.white),
    ),
  );
}

TextStyle title(double size, [Color color = kInk]) => TextStyle(
    fontFamily: 'Fredoka', fontWeight: FontWeight.w600, fontSize: size, height: 1.2, letterSpacing: 0, color: color);

String _hex(Color c) =>
    '#${(c.toARGB32() & 0xFFFFFF).toRadixString(16).padLeft(6, '0')}';

class VIcon extends StatelessWidget {
  const VIcon(this.name, {super.key, this.size = 24, this.color = kBrown, this.fill});
  final String name;
  final double size;
  final Color color;
  final Color? fill;

  @override
  Widget build(BuildContext context) => SvgPicture.string(
        '<svg viewBox="0 0 24 24" fill="${fill == null ? 'none' : _hex(fill!)}" '
        'stroke="${_hex(color)}" stroke-width="2" stroke-linecap="round" '
        'stroke-linejoin="round">${kIconPaths[name]!.replaceAll('COLOR', _hex(color))}</svg>',
        width: size,
        height: size,
      );
}

/// La tête de Vulc, avec la couleur d'yeux choisie ; yeux fermés s'il dort.
class DogFace extends StatelessWidget {
  const DogFace(
      {super.key, required this.size, this.eye = const Color(0xFFF5A21B), this.asleep = false});
  final double size;
  final Color eye;
  final bool asleep;

  @override
  Widget build(BuildContext context) {
    final eyes = StringBuffer();
    for (final x in const [92, 148]) {
      eyes.write(asleep
          ? '<path d="M${x - 17} 128q17 14 34 0" fill="none" stroke="#8A7A70" stroke-width="7" stroke-linecap="round"/>'
          : '<ellipse cx="$x" cy="122" rx="19" ry="27" fill="${_hex(eye)}"/>'
              '<ellipse cx="${x + 1}" cy="124" rx="9" ry="14" fill="#1A0D08"/>'
              '<circle cx="${x - 6}" cy="111" r="5" fill="#FFFFFF"/>');
    }
    return Semantics(
      label: asleep ? 'Vulc endormi' : 'Vulc',
      image: true,
      child: SvgPicture.string(
        '<svg viewBox="0 0 240 240">'
        '<path d="M34 104L42 14q2-8 9-3l56 42zM206 104l-8-90q-2-8-9-3l-56 42z" fill="#9C412B"/>'
        '<path d="M50 78l5-44 32 25zM190 78l-5-44-32 25z" fill="#E9B79A"/>'
        '<circle cx="120" cy="130" r="102" fill="#9C412B"/>'
        '<path d="M24 164a102 102 0 0 0 192 0q-26 30-96 30t-96-30z" fill="#E9B79A"/>'
        '<circle cx="120" cy="126" r="80" fill="#0B0706"/>'
        '<circle cx="120" cy="126" r="80" fill="none" stroke="#5E2417" stroke-width="4"/>'
        '$eyes</svg>',
        width: size,
        height: size,
      ),
    );
  }
}

class VCard extends StatelessWidget {
  const VCard({super.key, required this.child, this.onTap, this.padding});
  final Widget child;
  final VoidCallback? onTap;
  final EdgeInsets? padding;

  @override
  Widget build(BuildContext context) => Material(
        color: Colors.white,
        borderRadius: BorderRadius.circular(22),
        clipBehavior: Clip.antiAlias,
        child: InkWell(
          onTap: onTap,
          child: Padding(
            padding: padding ?? const EdgeInsets.symmetric(horizontal: 18, vertical: 16),
            child: child,
          ),
        ),
      );
}

class H1 extends StatelessWidget {
  const H1(this.text, {super.key});
  final String text;
  @override
  Widget build(BuildContext context) =>
      Semantics(header: true, child: Text(text, style: title(30)));
}

class H2 extends StatelessWidget {
  const H2(this.text, {super.key});
  final String text;
  @override
  Widget build(BuildContext context) => Text(text, style: title(17));
}

class Small extends StatelessWidget {
  const Small(this.text, {super.key, this.color = kSoft, this.align});
  final String text;
  final Color color;
  final TextAlign? align;
  @override
  Widget build(BuildContext context) =>
      Text(text, textAlign: align, style: TextStyle(fontSize: 14, height: 1.4, color: color));
}

/// Gros bouton arrondi : plein (action principale) ou blanc.
class BigButton extends StatelessWidget {
  const BigButton(this.label, {super.key, required this.onTap, this.icon, this.primary = true});
  final String label;
  final String? icon;
  final bool primary;
  final VoidCallback? onTap;

  @override
  Widget build(BuildContext context) {
    final fg = primary ? Colors.white : kBrown;
    return FilledButton(
      onPressed: onTap,
      style: FilledButton.styleFrom(
        backgroundColor: primary ? kBrown : Colors.white,
        foregroundColor: fg,
        disabledBackgroundColor: kSand,
        disabledForegroundColor: kSoft,
        minimumSize: const Size.fromHeight(52),
        textStyle: title(16),
        shape: const StadiumBorder(),
      ),
      child: Row(mainAxisSize: MainAxisSize.min, children: [
        if (icon != null) ...[
          VIcon(icon!, color: onTap == null ? kSoft : fg),
          const SizedBox(width: 8),
        ],
        Flexible(child: Text(label, textAlign: TextAlign.center)),
      ]),
    );
  }
}

/// Lien discret dans une carte.
class LinkButton extends StatelessWidget {
  const LinkButton(this.label, {super.key, required this.onTap});
  final String label;
  final VoidCallback? onTap;
  @override
  Widget build(BuildContext context) => TextButton(
        onPressed: onTap,
        style: TextButton.styleFrom(padding: EdgeInsets.zero, minimumSize: const Size(0, 44)),
        child: Text(label,
            style: const TextStyle(
                fontFamily: 'NunitoSans', fontSize: 15, fontWeight: FontWeight.w700)),
      );
}

/// Colonne qui défile, avec les marges communes à tous les écrans.
class Page extends StatelessWidget {
  const Page({super.key, required this.children, this.gap = 16, this.bottom, this.inShell = true});
  final List<Widget> children;
  final double gap;
  final Widget? bottom;       // bouton fixe en bas
  final bool inShell;         // la barre d'onglets protège déjà le bas

  @override
  Widget build(BuildContext context) => SafeArea(
        bottom: !inShell,
        child: Column(children: [
          Expanded(
            child: ListView.separated(
              padding: const EdgeInsets.all(20),
              itemCount: children.length,
              separatorBuilder: (_, _) => SizedBox(height: gap),
              itemBuilder: (_, i) => children[i],
            ),
          ),
          if (bottom != null)
            Padding(padding: const EdgeInsets.fromLTRB(20, 4, 20, 16), child: bottom),
        ]),
      );
}

/// Écran ouvert par-dessus les onglets, avec une flèche retour.
class SubPage extends StatelessWidget {
  const SubPage({super.key, required this.name, required this.children, this.bottom});
  final String name;
  final List<Widget> children;
  final Widget? bottom;

  @override
  Widget build(BuildContext context) => Scaffold(
        appBar: AppBar(
          backgroundColor: kIvory,
          surfaceTintColor: kIvory,
          titleSpacing: 0,
          leading: IconButton(
            tooltip: 'Retour',
            onPressed: () => Navigator.of(context).maybePop(),
            icon: const VIcon('back', color: kInk),
          ),
          title: Text(name, style: title(22)),
        ),
        body: Page(inShell: false, bottom: bottom, children: children),
      );
}

/// Photo ronde, comme sur l'écran de Vulc.
class RoundPhoto extends StatelessWidget {
  const RoundPhoto(this.image, {super.key, this.heart = false});
  final ImageProvider? image;     // null = copie en cours
  final bool heart;

  @override
  Widget build(BuildContext context) => AspectRatio(
        aspectRatio: 1,
        child: Stack(fit: StackFit.expand, children: [
          ClipOval(
            child: image == null
                ? const ColoredBox(
                    color: kSand,
                    child: Center(child: VIcon('photo', size: 28, color: kSandInk)),
                  )
                : Image(image: image!, fit: BoxFit.cover, gaplessPlayback: true),
          ),
          if (heart)
            const Align(
              alignment: Alignment.bottomRight,
              child: CircleAvatar(
                radius: 16,
                backgroundColor: kBrown,
                child: VIcon('heart', size: 18, color: Colors.white, fill: Colors.white),
              ),
            ),
        ]),
      );
}

/// Question de confirmation, en bas de l'écran.
Future<bool> confirm(BuildContext context,
        {required String question,
        required String detail,
        required String yes,
        required String no}) async =>
    await showModalBottomSheet<bool>(
      context: context,
      backgroundColor: kIvory,
      isScrollControlled: true,
      builder: (c) => SafeArea(
        child: Padding(
          padding: const EdgeInsets.fromLTRB(20, 26, 20, 20),
          child: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.stretch,
            spacing: 12,
            children: [
              H2(question),
              Small(detail),
              BigButton(yes, onTap: () => Navigator.pop(c, true)),
              BigButton(no, primary: false, onTap: () => Navigator.pop(c, false)),
            ],
          ),
        ),
      ),
    ) ??
    false;

void toast(BuildContext context, String text) => ScaffoldMessenger.of(context)
  ..hideCurrentSnackBar()
  ..showSnackBar(SnackBar(content: Text(text)));

String mega(int bytes) {
  final s = (bytes / (1024 * 1024)).toStringAsFixed(1).replaceAll('.', ',');
  return s.endsWith(',0') ? s.substring(0, s.length - 2) : s;
}

String ago(DateTime t) {
  final d = DateTime.now().difference(t);
  if (d.inMinutes < 1) return 'à l’instant';
  if (d.inMinutes < 60) return 'il y a ${d.inMinutes} min';
  if (d.inHours < 24) return 'il y a ${d.inHours} h';
  return d.inDays == 1 ? 'hier' : 'il y a ${d.inDays} jours';
}

// --- Couleur des yeux : Vulc stocke du RGB565 --------------------------------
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
