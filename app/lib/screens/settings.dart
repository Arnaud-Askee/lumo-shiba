import 'package:flutter/material.dart' hide Page;
import 'package:flutter_colorpicker/flutter_colorpicker.dart';

import '../link.dart';
import '../ui.dart';
import '../vulc_device.dart';

const _kEyes = {
  'Ambre': Color(0xFFFFA500),     // couleur d'origine de Vulc
  'Bleu': Color(0xFF3FA7F0),
  'Vert': Color(0xFF46C46B),
  'Rose': Color(0xFFF27BA5),
  'Violet': Color(0xFFA67BF0),
  'Rouge': Color(0xFFE5483A),
};
const _kLangs = {'FR': 'Français', 'EN': 'English', 'NL': 'Nederlands', 'ES': 'Español'};

class SettingsTab extends StatelessWidget {
  const SettingsTab({super.key, required this.link});
  final VulcLink link;

  Future<void> _set(BuildContext context, VulcSettings Function(VulcSettings) f) async {
    if (!await link.updateSettings(f) && context.mounted) {
      toast(context, 'Vulc n’a pas répondu. Réessaie.');
    }
  }

  Future<void> _otherColor(BuildContext context, VulcSettings s) async {
    var picked = rgb565ToColor(s.eyeColor);
    final ok = await showDialog<bool>(
      context: context,
      builder: (c) => AlertDialog(
        backgroundColor: kIvory,
        title: Text('Couleur des yeux', style: title(20)),
        content: SingleChildScrollView(
          child: HueRingPicker(
              pickerColor: picked,
              onColorChanged: (v) => picked = v,
              enableAlpha: false,
              displayThumbColor: true),
        ),
        actions: [
          TextButton(onPressed: () => Navigator.pop(c, false), child: const Text('Annuler')),
          FilledButton(onPressed: () => Navigator.pop(c, true), child: const Text('Appliquer')),
        ],
      ),
    );
    if (ok == true && context.mounted) {
      await _set(context, (x) => x..eyeColor = colorToRgb565(picked));
    }
  }

  @override
  Widget build(BuildContext context) {
    final s = link.device?.settings.value;
    if (s == null) {
      return const Page(children: [
        H1('Réglages'),
        VCard(
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 6, children: [
            H2('Vulc dort'),
            Small('Touche son écran pour le réveiller : ses réglages apparaîtront ici.'),
          ]),
        ),
      ]);
    }
    return Page(children: [
      const H1('Réglages'),
      VCard(
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 12, children: [
          Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
            const Flexible(child: H2('Couleur des yeux')),
            _EyesPreview(rgb565ToColor(s.eyeColor)),
          ]),
          Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
            for (final e in _kEyes.entries)
              Semantics(
                label: e.key,
                button: true,
                selected: colorToRgb565(e.value) == s.eyeColor,
                child: InkWell(
                  customBorder: const CircleBorder(),
                  onTap: () => _set(context, (x) => x..eyeColor = colorToRgb565(e.value)),
                  child: Container(
                    width: 42,
                    height: 42,
                    decoration: BoxDecoration(
                      color: e.value,
                      shape: BoxShape.circle,
                      border: Border.all(
                          width: 4,
                          color: colorToRgb565(e.value) == s.eyeColor ? kInk : Colors.white),
                    ),
                  ),
                ),
              ),
          ]),
          LinkButton('Choisir une autre couleur', onTap: () => _otherColor(context, s)),
        ]),
      ),
      VCard(
        child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 4, children: [
          const H2('Son et écran'),
          _SliderRow('volume', 'Volume', s.volume.toDouble(), 0, 100,
              (v) => _set(context, (x) => x..volume = v.round())),
          _SliderRow('sun', 'Luminosité', s.brightness.toDouble(), 20, 255,
              (v) => _set(context, (x) => x..brightness = v.round())),
        ]),
      ),
      VCard(
        child: Column(crossAxisAlignment: CrossAxisAlignment.stretch, spacing: 12, children: [
          Row(mainAxisAlignment: MainAxisAlignment.spaceBetween, children: [
            const H2('Langue'),
            Container(
              height: 48,
              padding: const EdgeInsets.symmetric(horizontal: 12),
              decoration: BoxDecoration(
                  color: kIvory,
                  borderRadius: BorderRadius.circular(14),
                  border: Border.all(color: kLine)),
              child: DropdownButtonHideUnderline(
                child: DropdownButton<String>(
                  value: _kLangs.containsKey(s.lang) ? s.lang : 'FR',
                  dropdownColor: kIvory,
                  style: const TextStyle(
                      fontFamily: 'NunitoSans',
                      fontSize: 16,
                      fontWeight: FontWeight.w600,
                      color: kInk),
                  items: [
                    for (final e in _kLangs.entries)
                      DropdownMenuItem(value: e.key, child: Text(e.value)),
                  ],
                  onChanged: (v) {
                    if (v != null) _set(context, (x) => x..lang = v);
                  },
                ),
              ),
            ),
          ]),
          const H2('Sens de l’écran'),
          Row(spacing: 8, children: [
            for (var i = 0; i < 4; i++)
              Expanded(
                child: Material(
                  color: s.orientation == i ? kBrown : kIvory,
                  borderRadius: BorderRadius.circular(14),
                  clipBehavior: Clip.antiAlias,
                  child: InkWell(
                    onTap: () => _set(context, (x) => x..orientation = i),
                    child: Container(
                      height: 44,
                      alignment: Alignment.center,
                      child: Text('${i * 90}°',
                          style: TextStyle(
                              fontWeight: FontWeight.w600,
                              color: s.orientation == i ? Colors.white : kInk)),
                    ),
                  ),
                ),
              ),
          ]),
        ]),
      ),
    ]);
  }
}

class _EyesPreview extends StatelessWidget {
  const _EyesPreview(this.color);
  final Color color;
  @override
  Widget build(BuildContext context) => Container(
        padding: const EdgeInsets.symmetric(horizontal: 18, vertical: 9),
        decoration: BoxDecoration(
            color: const Color(0xFF0B0706), borderRadius: BorderRadius.circular(24)),
        child: Row(mainAxisSize: MainAxisSize.min, spacing: 8, children: [
          for (var i = 0; i < 2; i++)
            Container(
              width: 20,
              height: 28,
              decoration: BoxDecoration(
                  color: color,
                  borderRadius: const BorderRadius.all(Radius.elliptical(10, 14))),
            ),
        ]),
      );
}

/// Curseur qui n'envoie la valeur à Vulc qu'au relâchement.
class _SliderRow extends StatefulWidget {
  const _SliderRow(this.icon, this.label, this.value, this.min, this.max, this.onDone);
  final String icon, label;
  final double value, min, max;
  final ValueChanged<double> onDone;
  @override
  State<_SliderRow> createState() => _SliderRowState();
}

class _SliderRowState extends State<_SliderRow> {
  double? _drag;

  @override
  Widget build(BuildContext context) => Row(children: [
        VIcon(widget.icon),
        const SizedBox(width: 10),
        SizedBox(width: 84, child: Text(widget.label, style: const TextStyle(fontSize: 16))),
        Expanded(
          child: Slider(
            value: (_drag ?? widget.value).clamp(widget.min, widget.max),
            min: widget.min,
            max: widget.max,
            semanticFormatterCallback: (v) => '${widget.label} '
                '${((v - widget.min) / (widget.max - widget.min) * 100).round()} %',
            onChanged: (x) => setState(() => _drag = x),
            onChangeEnd: (x) {
              widget.onDone(x);
              setState(() => _drag = null);
            },
          ),
        ),
      ]);
}
