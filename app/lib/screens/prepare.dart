import 'dart:convert';

import 'package:flutter/material.dart' hide Page;

import '../hunt.dart';
import '../link.dart';
import '../ui.dart';
import '../vulc_device.dart';
import 'photos.dart';

const _kMonths = [
  'janvier', 'février', 'mars', 'avril', 'mai', 'juin', 'juillet', 'août',
  'septembre', 'octobre', 'novembre', 'décembre',
];
const _kMaxDays = 6;     // limite du chien

/// Écran caché : photos souvenirs, messages du jour, remise à zéro.
class PrepareScreen extends StatefulWidget {
  const PrepareScreen({super.key, required this.link});
  final VulcLink link;
  @override
  State<PrepareScreen> createState() => _PrepareScreenState();
}

class _PrepareScreenState extends State<PrepareScreen> {
  List<DayMessage>? _days;
  VulcDevice? _loadedFrom;
  VulcLink get link => widget.link;

  @override
  void initState() {
    super.initState();
    link.addListener(_loadDays);
    _loadDays();
  }

  @override
  void dispose() {
    link.removeListener(_loadDays);
    super.dispose();
  }

  Future<void> _loadDays({bool force = false}) async {
    final dev = link.device;
    if (dev == null || (!force && dev == _loadedFrom)) return;
    _loadedFrom = dev;
    try {
      final d = await dev.dayMessages();
      if (mounted) setState(() => _days = d);
    } catch (_) {
      _loadedFrom = null;
    }
  }

  Future<void> _edit(DayMessage? old) async {
    final res =
        await showDialog<DayMessage>(context: context, builder: (_) => _DayDialog(old: old));
    if (res == null || !mounted) return;
    var ok = false;
    try {
      final dev = link.device!;
      // Nouvelle date : d'abord enregistrer, puis effacer l'ancienne.
      ok = await dev.setDayMessage(res);
      if (ok && old != null && (old.month != res.month || old.day != res.day)) {
        ok = await dev.setDayMessage(DayMessage(old.month, old.day, ''));
      }
    } catch (_) {}
    if (!ok && mounted) toast(context, 'Pas enregistré. Vulc garde $_kMaxDays messages au plus.');
    await _loadDays(force: true);
  }

  Future<void> _reset() async {
    if (!await confirm(context,
        question: 'Remettre la chasse à zéro ?',
        detail: 'Tous les trésors trouvés avec ce téléphone sont oubliés. '
            'Les photos souvenirs restent dans Vulc, de nouveau cachées.',
        yes: 'Remettre à zéro',
        no: 'Annuler')) {
      return;
    }
    await link.resetHunt();
    if (mounted) toast(context, 'La chasse repart de zéro.');
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
        listenable: Listenable.merge([link, link.photos, link.hunt]),
        builder: (context, _) => SubPage(
          name: 'Préparer les surprises',
          bottom: BigButton('Remettre ma chasse à zéro', primary: false, onTap: _reset),
          children: [
            const Small('Écran caché. Ces photos restent invisibles sur Vulc et dans l’onglet '
                'Photos jusqu’à leur palier.'),
            if (!link.connected)
              const VCard(child: H2('Réveille Vulc pour changer les surprises.')),
            for (var slot = 1; slot <= kSteps.length; slot++) _slot(slot),
            VCard(
              child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 4, children: [
                const H2('Messages du jour'),
                const Small('Affichés sous ses yeux toute la journée. Le sapin de Noël et '
                    '« Bonne année ! » sont déjà prévus.'),
                for (final d in _days ?? const <DayMessage>[])
                  Row(spacing: 10, children: [
                    SizedBox(width: 84, child: Small('${d.day} ${_kMonths[d.month - 1]}')),
                    Expanded(
                        child: Text(d.text,
                            style: const TextStyle(fontSize: 16, fontWeight: FontWeight.w600))),
                    LinkButton('Changer', onTap: link.connected ? () => _edit(d) : null),
                  ]),
                LinkButton('Ajouter un message',
                    onTap: link.connected && _days != null && _days!.length < _kMaxDays
                        ? () => _edit(null)
                        : null),
              ]),
            ),
          ],
        ),
      );

  Widget _slot(int slot) {
    final p = link.photos.souvenir(slot);
    return VCard(
      child: Row(spacing: 14, children: [
        SizedBox.square(
          dimension: 62,
          child: p != null
              ? RoundPhoto(photoImage(link, p))
              : Container(
                  decoration: BoxDecoration(
                      shape: BoxShape.circle, border: Border.all(color: kBrown, width: 2)),
                  child: const Center(child: VIcon('plus')),
                ),
        ),
        Expanded(
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 2, children: [
            H2('${kSteps[slot - 1]} trésors'),
            Small(p != null
                ? '${(p.size / 1024).round()} Ko, prête'
                : slot == kSteps.length
                    ? 'La dernière : un mot de ta part ?'
                    : 'Pas encore choisie'),
          ]),
        ),
        LinkButton(p == null ? 'Choisir' : 'Changer',
            onTap: link.connected ? () => addPhoto(context, link, slot: slot) : null),
      ]),
    );
  }
}

class _DayDialog extends StatefulWidget {
  const _DayDialog({this.old});
  final DayMessage? old;
  @override
  State<_DayDialog> createState() => _DayDialogState();
}

class _DayDialogState extends State<_DayDialog> {
  late final _text = TextEditingController(text: widget.old?.text ?? '');
  late int _month = widget.old?.month ?? 1, _day = widget.old?.day ?? 1;

  static const _lengths = [31, 29, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31];

  @override
  void dispose() {
    _text.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    // Apostrophe simple : elle prend un octet au lieu de trois.
    final text = _text.text.trim().replaceAll('’', '\'');
    final tooLong = utf8.encode(text).length > DayMessage.maxBytes;
    return AlertDialog(
      backgroundColor: kIvory,
      title: Text('Message du jour', style: title(20)),
      content: SingleChildScrollView(
        child: Column(mainAxisSize: MainAxisSize.min, spacing: 12, children: [
          Row(spacing: 12, children: [
            DropdownButton<int>(
              value: _day,
              items: [
                for (var i = 1; i <= _lengths[_month - 1]; i++)
                  DropdownMenuItem(value: i, child: Text('$i')),
              ],
              onChanged: (v) => setState(() => _day = v!),
            ),
            DropdownButton<int>(
              value: _month,
              items: [
                for (var i = 1; i <= 12; i++)
                  DropdownMenuItem(value: i, child: Text(_kMonths[i - 1])),
              ],
              onChanged: (v) => setState(() {
                _month = v!;
                if (_day > _lengths[_month - 1]) _day = _lengths[_month - 1];
              }),
            ),
          ]),
          TextField(
            controller: _text,
            autofocus: widget.old == null,
            onChanged: (_) => setState(() {}),
            decoration: InputDecoration(
              labelText: 'Texte',
              helperText: 'Un cœur s’ajoute s’il contient « aime »',
              errorText: tooLong ? 'Trop long pour son écran' : null,
            ),
          ),
        ]),
      ),
      actions: [
        if (widget.old != null)
          TextButton(
              onPressed: () =>
                  Navigator.pop(context, DayMessage(widget.old!.month, widget.old!.day, '')),
              child: const Text('Effacer')),
        TextButton(onPressed: () => Navigator.pop(context), child: const Text('Annuler')),
        FilledButton(
            onPressed: text.isEmpty || tooLong
                ? null
                : () => Navigator.pop(context, DayMessage(_month, _day, text)),
            child: const Text('Enregistrer')),
      ],
    );
  }
}
