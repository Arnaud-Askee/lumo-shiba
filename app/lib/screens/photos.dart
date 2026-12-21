import 'dart:typed_data';

import 'package:flutter/material.dart' hide Page;

import '../link.dart';
import '../relay.dart';
import '../ui.dart';
import '../vulc_device.dart';
import 'crop.dart';

/// Choisir une photo, la recadrer, l'envoyer. [slot] 1..3 = souvenir caché.
Future<void> addPhoto(BuildContext context, VulcLink link, {int slot = 0}) async {
  if (!link.connected) {
    toast(context, 'Réveille d’abord Vulc : il doit être connecté.');
    return;
  }
  PickedPhoto? photo;
  try {
    photo = await RelayBridge.pickPhoto();
  } catch (_) {
    if (context.mounted) toast(context, 'Cette photo ne s’ouvre pas.');
    return;
  }
  if (photo == null || !context.mounted) return;
  final jpeg = await Navigator.of(context).push<Uint8List>(
      MaterialPageRoute(builder: (_) => CropScreen(photo: photo!)));
  if (jpeg == null || !context.mounted) return;

  final progress = ValueNotifier<double>(0);
  final nav = Navigator.of(context);
  showDialog<void>(
    context: context,
    barrierDismissible: false,
    builder: (_) => PopScope(
      canPop: false,
      child: AlertDialog(
        backgroundColor: kIvory,
        content: ValueListenableBuilder(
          valueListenable: progress,
          builder: (_, v, _) => Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            spacing: 12,
            children: [
              H2(v < 1 ? 'Envoi à Vulc… ${(v * 100).round()} %' : 'Vulc la range…'),
              LinearProgressIndicator(
                  value: v < 1 ? v : null,
                  minHeight: 10,
                  borderRadius: BorderRadius.circular(5),
                  color: kBrown,
                  backgroundColor: kLine),
            ],
          ),
        ),
      ),
    ),
  );
  var ok = false;
  try {
    final dev = link.device;
    ok = dev != null &&
        await link.photos.upload(dev, jpeg, slot: slot, progress: (p) => progress.value = p);
  } catch (_) {}
  nav.pop();
  if (!context.mounted) return;
  toast(
      context,
      !ok
          ? 'L’envoi a échoué : mémoire pleine ou lien coupé. Réessaie.'
          : slot == 0
              ? 'Photo ajoutée : Vulc la montre en ce moment.'
              : 'Souvenir caché dans Vulc.');
}

ImageProvider? photoImage(VulcLink link, VulcPhoto p) {
  final b = link.photos.bytes(p);
  return b == null ? null : MemoryImage(b);
}

class PhotosTab extends StatelessWidget {
  const PhotosTab({super.key, required this.link});
  final VulcLink link;

  @override
  Widget build(BuildContext context) {
    final list = link.photos.visible(link.hunt.mask);
    final info = link.device?.info.value;
    final n = list.length;
    return Page(
      bottom: BigButton('Ajouter une photo',
          icon: 'plus', onTap: link.connected ? () => addPhoto(context, link) : null),
      children: [
        const H1('Photos'),
        VCard(
          child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 9, children: [
            Row(spacing: 12, children: [
              Expanded(child: H2(n == 0 ? 'Aucune photo' : '$n photo${n > 1 ? 's' : ''} sur Vulc')),
              if (info != null && info.fsTotal > 0)
                Small('${mega(info.fsTotal - info.fsUsed)} Mo libres sur ${mega(info.fsTotal)}'),
            ]),
            if (info != null && info.fsTotal > 0)
              LinearProgressIndicator(
                  value: info.fsUsed / info.fsTotal,
                  minHeight: 10,
                  borderRadius: BorderRadius.circular(5),
                  color: kBrown,
                  backgroundColor: kLine)
            else
              const Small('Vulc dort : tu peux regarder ses photos, pas les changer.'),
          ]),
        ),
        GridView.count(
          crossAxisCount: 3,
          mainAxisSpacing: 14,
          crossAxisSpacing: 14,
          shrinkWrap: true,
          physics: const NeverScrollableScrollPhysics(),
          padding: EdgeInsets.zero,
          children: [
            for (final (i, p) in list.indexed)
              Semantics(
                button: true,
                label: 'Ouvrir la photo ${i + 1}',
                child: InkWell(
                  customBorder: const CircleBorder(),
                  onTap: () => Navigator.of(context).push(MaterialPageRoute<void>(
                      builder: (_) => PhotoScreen(link: link, photo: p))),
                  child: RoundPhoto(photoImage(link, p), heart: p.slot != 0),
                ),
              ),
          ],
        ),
        if (n > 0)
          Small('Touche une photo pour la voir en grand ou la supprimer.'
              '${list.any((p) => p.slot != 0) ? ' Le cœur marque un souvenir gagné à la chasse au trésor.' : ''}'),
      ],
    );
  }
}

class PhotoScreen extends StatefulWidget {
  const PhotoScreen({super.key, required this.link, required this.photo});
  final VulcLink link;
  final VulcPhoto photo;
  @override
  State<PhotoScreen> createState() => _PhotoScreenState();
}

class _PhotoScreenState extends State<PhotoScreen> {
  bool _shown = false, _busy = false;
  VulcLink get link => widget.link;

  Future<void> _show() async {
    setState(() => _busy = true);
    var ok = false;
    try {
      ok = await link.device!.showPhoto(widget.photo.name);
    } catch (_) {}
    if (!mounted) return;
    setState(() {
      _busy = false;
      _shown = ok;
    });
    if (!ok) toast(context, 'Vulc n’a pas répondu. Réessaie.');
  }

  Future<void> _delete() async {
    if (!await confirm(context,
        question: 'Supprimer cette photo de Vulc ?',
        detail: 'Elle reste dans la galerie du téléphone.',
        yes: 'Supprimer',
        no: 'Garder')) {
      return;
    }
    if (!mounted) return;
    setState(() => _busy = true);
    var ok = false;
    try {
      ok = await link.photos.delete(link.device!, widget.photo);
    } catch (_) {}
    if (!mounted) return;
    if (ok) {
      Navigator.of(context).pop();
    } else {
      setState(() => _busy = false);
      toast(context, 'Vulc n’a pas répondu. Réessaie.');
    }
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
        listenable: Listenable.merge([link, link.photos]),
        builder: (context, _) {
          final list = link.photos.visible(link.hunt.mask);
          final i = list.indexOf(widget.photo);
          final souvenir = widget.photo.slot != 0;
          final act = link.connected && !_busy;
          return SubPage(
            name: souvenir ? 'Souvenir' : 'Photo',
            bottom: Column(spacing: 12, children: [
              BigButton(_shown ? 'Affichée sur Vulc' : 'Afficher sur Vulc',
                  icon: 'eye', onTap: act ? _show : null),
              // Un souvenir gagné ne se supprime pas par erreur.
              if (!souvenir)
                BigButton('Supprimer',
                    icon: 'trash', primary: false, onTap: act ? _delete : null),
            ]),
            children: [
              Container(
                padding: const EdgeInsets.all(12),
                decoration:
                    const BoxDecoration(color: Color(0xFF0B0706), shape: BoxShape.circle),
                child: RoundPhoto(photoImage(link, widget.photo)),
              ),
              Column(spacing: 2, children: [
                if (i >= 0) Text('Photo ${i + 1} sur ${list.length}', style: title(18)),
                Small(souvenir
                    ? 'Gagné à la chasse au trésor'
                    : '${(widget.photo.size / 1024).round()} Ko'),
                if (!link.connected)
                  Small(souvenir
                      ? 'Réveille Vulc pour l’afficher.'
                      : 'Réveille Vulc pour l’afficher ou la supprimer.'),
              ]),
            ],
          );
        },
      );
}
