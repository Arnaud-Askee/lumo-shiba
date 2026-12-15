
import 'package:flutter/material.dart';
import 'package:flutter/services.dart';

import 'lumo_device.dart';

/// Photos du chien : nombre, mémoire libre / totale, et ajout d'une photo
/// depuis la galerie du téléphone (recadrée en carré au centre).
class PhotosCard extends StatefulWidget {
  const PhotosCard({super.key, required this.device});
  final LumoDevice device;

  @override
  State<PhotosCard> createState() => _PhotosCardState();
}

class _PhotosCardState extends State<PhotosCard> {
  static const _ch = MethodChannel('lumo/relay');
  double? _progress;   // null = pas d'envoi en cours

  static String _mb(int bytes) =>
      '${(bytes / (1024 * 1024)).toStringAsFixed(1).replaceAll('.', ',')} Mo';

  Future<void> _add() async {
    final messenger = ScaffoldMessenger.of(context);
    final jpeg = await _ch.invokeMethod<Uint8List>('pickPhoto');
    if (jpeg == null) return;
    setState(() => _progress = 0);
    bool ok = false;
    try {
      ok = await widget.device.uploadPhoto(jpeg,
          progress: (p) => mounted ? setState(() => _progress = p) : null);
    } catch (_) {}
    if (!mounted) return;
    setState(() => _progress = null);
    messenger.showSnackBar(SnackBar(
        content: Text(ok
            ? 'Photo ajoutée : elle s\'affiche sur le chien'
            : 'Échec de l\'envoi (mémoire pleine ou connexion perdue)')));
  }

  @override
  Widget build(BuildContext context) {
    return ValueListenableBuilder<LumoInfo?>(
      valueListenable: widget.device.info,
      builder: (_, info, _) {
        final total = info?.fsTotal ?? 0;
        final used = info?.fsUsed ?? 0;
        final free = (total - used).clamp(0, total);
        return Card(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(16, 12, 16, 12),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Row(children: [
                  const Icon(Icons.photo_library_outlined),
                  const SizedBox(width: 12),
                  Text('Photos : ${info?.photos ?? '—'}',
                      style: Theme.of(context).textTheme.titleMedium),
                ]),
                const SizedBox(height: 10),
                if (total > 0) ...[
                  LinearProgressIndicator(value: used / total, minHeight: 6),
                  const SizedBox(height: 6),
                  Text('${_mb(free)} libres sur ${_mb(total)}'),
                ] else
                  const Text('Mémoire : —'),
                const SizedBox(height: 10),
                if (_progress != null) ...[
                  LinearProgressIndicator(value: _progress),
                  const SizedBox(height: 4),
                  Text('Envoi… ${((_progress ?? 0) * 100).round()} %'),
                ] else
                  FilledButton.icon(
                    onPressed: info == null ? null : _add,
                    icon: const Icon(Icons.add_photo_alternate_outlined),
                    label: const Text('Ajouter une photo'),
                  ),
              ],
            ),
          ),
        );
      },
    );
  }
}
