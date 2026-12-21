import 'dart:convert';
import 'dart:io';

import 'package:flutter/foundation.dart';
import 'package:path_provider/path_provider.dart';
import 'package:shared_preferences/shared_preferences.dart';

import 'vulc_device.dart';

/// Liste des photos de Vulc et leur copie sur le téléphone : elles restent
/// visibles quand il dort, et ne sont lues sur le chien qu'une seule fois.
class PhotoStore extends ChangeNotifier {
  PhotoStore({Directory? dir}) : _dir = dir;

  static const _key = 'photo_list';
  Directory? _dir;
  List<VulcPhoto> all = [];        // souvenirs cachés compris
  final _bytes = <VulcPhoto, Uint8List>{};
  bool _loading = false, _again = false;

  /// Ce que l'onglet Photos peut montrer.
  List<VulcPhoto> visible(int mask) =>
      [for (final p in all) if (p.slot == 0 || mask & (1 << (p.slot - 1)) != 0) p];

  VulcPhoto? souvenir(int slot) => all.where((p) => p.slot == slot).firstOrNull;
  Uint8List? bytes(VulcPhoto p) => _bytes[p];

  Future<File> _file(VulcPhoto p) async {
    _dir ??= Directory('${(await getApplicationSupportDirectory()).path}/photos');
    await _dir!.create(recursive: true);
    return File('${_dir!.path}/${p.size}_${p.name}');
  }

  /// Au démarrage : ce qu'on savait la dernière fois.
  Future<void> restore() async {
    try {
      final raw = (await SharedPreferences.getInstance()).getString(_key);
      if (raw == null) return;
      all = [for (final e in jsonDecode(raw) as List) VulcPhoto(e[0] as String, e[1] as int)];
      for (final p in all) {
        final f = await _file(p);
        if (await f.exists()) _bytes[p] = await f.readAsBytes();
      }
      notifyListeners();
    } catch (_) {}
  }

  Future<void> _save() async => (await SharedPreferences.getInstance())
      .setString(_key, jsonEncode([for (final p in all) [p.name, p.size]]));

  /// Relit la liste sur le chien, puis copie les photos manquantes.
  Future<void> sync(VulcDevice dev) async {
    if (_loading) {
      _again = true;
      return;
    }
    _loading = true;
    try {
      do {
        _again = false;
        final list = await dev.listPhotos();
        for (final p in all.where((p) => !list.contains(p)).toList()) {
          await _forget(p);
        }
        all = list;
        await _save();
        notifyListeners();
        for (final p in list) {
          if (_again) break;
          if (_bytes[p] != null) continue;
          final data = await dev.readPhoto(p.name);
          if (data != null) await _keep(p, data);
        }
      } while (_again);
    } catch (_) {
      // Lien perdu : la suite viendra à la prochaine connexion.
    } finally {
      _loading = false;
    }
  }

  Future<void> _keep(VulcPhoto p, Uint8List data) async {
    _bytes[p] = data;
    try {
      await (await _file(p)).writeAsBytes(data);
    } catch (_) {}
    notifyListeners();
  }

  Future<void> _forget(VulcPhoto p) async {
    _bytes.remove(p);
    try {
      await (await _file(p)).delete();
    } catch (_) {}
  }

  /// Envoie une photo ; garde la copie sans devoir la relire sur le chien.
  Future<bool> upload(VulcDevice dev, Uint8List jpeg,
      {int slot = 0, void Function(double)? progress}) async {
    final before = all.toSet();
    if (!await dev.uploadPhoto(jpeg, slot: slot, progress: progress)) return false;
    try {
      final list = await dev.listPhotos();
      final added = slot != 0
          ? list.where((p) => p.slot == slot)
          : list.where((p) => !before.contains(p) && p.slot == 0 && p.size == jpeg.length);
      all = list;
      await _save();
      if (added.length == 1) await _keep(added.first, jpeg);
      notifyListeners();
    } catch (_) {}
    return true;
  }

  Future<bool> delete(VulcDevice dev, VulcPhoto p) async {
    if (!await dev.deletePhoto(p.name)) return false;
    await _forget(p);
    all = [for (final x in all) if (x != p) x];
    await _save();
    notifyListeners();
    return true;
  }
}
