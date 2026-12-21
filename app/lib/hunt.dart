import 'dart:ui' show Color;

import 'package:flutter/foundation.dart';

import 'relay.dart';

enum Family { words, gestures, moments }

/// Un trésor de la chasse (#41). Tant qu'il n'est pas trouvé, l'appli ne montre
/// que son icône : ni [label] ni [description] ne doivent apparaître.
class Treasure {
  const Treasure(this.id, this.family, this.label, this.description, this.icon, [this.color]);
  final int id;             // numéro annoncé par le chien (Hunt.kt)
  final Family family;
  final String label, description, icon;
  final Color? color;       // couleur une fois trouvé, sinon brun

  /// Animation de Vulc montrée dans la vignette (tools/clips).
  String get clip => 'assets/clips/$id.webp';
}

/// Nombre de trésors qui débloque chaque souvenir (Hunt.STEPS côté natif).
const kSteps = [10, 20, 32];

const kFamilyIntro = {
  Family.words: 'Appelle Vulc par son nom, attends qu’il te regarde, puis dis un mot. '
      'Les icônes sont tes indices.',
  Family.gestures: 'Vulc réagit aussi à ce que tu lui fais. Pour l’un de ces gestes, '
      'il faut d’abord l’appeler.',
  Family.moments: 'Certains trésors demandent d’être là au bon moment.',
};

const kTreasures = [
  Treasure(0, Family.words, 'Vulc', 'il te regarde et t’écoute.', 'dog'),
  Treasure(5, Family.words, 'Câlin', 'une avalanche de cœurs.', 'heart'),
  Treasure(6, Family.words, 'Balade', 'il part se promener.', 'paw'),
  Treasure(1, Family.words, 'Stick', 'des os tournent autour de sa tête.', 'bone'),
  Treasure(2, Family.words, 'Photos', 'il montre tes photos.', 'photo'),
  Treasure(4, Family.words, 'Météo', 'il te dit le temps qu’il fait.', 'sun'),
  Treasure(3, Family.words, 'Heure', 'il affiche l’horloge.', 'clock'),
  Treasure(7, Family.words, 'Chouchoute', 'il pousse son cri.', 'scream'),
  Treasure(8, Family.words, 'Pipi', 'il a une grosse envie.', 'drop'),
  Treasure(9, Family.words, 'Assis', 'il s’assoit et attend sagement.', 'chair'),
  Treasure(10, Family.words, 'Fromage', 'du fromage tourne autour de sa tête.', 'cheese'),
  Treasure(11, Family.words, 'Bisou', 'il t’embrasse et laisse une trace.', 'lips'),
  Treasure(12, Family.words, 'Dodo', 'il bâille et s’endort sous la lune.', 'bed'),
  Treasure(13, Family.words, 'Café', 'une tasse, et il est bien réveillé.', 'coffee'),
  Treasure(14, Family.words, 'Danse', 'il danse sous les projecteurs.', 'music'),
  Treasure(15, Family.words, 'Croquette', 'il vide sa gamelle.', 'bowl'),
  Treasure(16, Family.words, 'Renard', 'il va chercher sa peluche préférée.', 'fox'),
  Treasure(20, Family.gestures, 'Caresse', 'continue, et ses yeux deviennent des cœurs.', 'hand'),
  Treasure(21, Family.gestures, 'Décollage', 'soulève-le, il est tout surpris.', 'lift'),
  Treasure(22, Family.gestures, 'Bravo', 'appelle-le, tape dans tes mains : il aboie.', 'clap'),
  Treasure(23, Family.gestures, 'Chatouilles', 'tapote-le trop, il se fâche.', 'tap'),
  Treasure(24, Family.gestures, 'Réveil', 'il dormait, tu l’as réveillé.', 'zzz'),
  Treasure(25, Family.gestures, 'Tête en bas', 'retourne-le, il a la nausée.', 'sick'),
  Treasure(26, Family.gestures, 'Friandise', 'touche-le quand il est assis.', 'cookie'),
  Treasure(28, Family.gestures, 'Boop', 'un doigt entre ses yeux, et il éternue.', 'boop'),
  Treasure(29, Family.gestures, 'Toupie', 'fais-le tourner, il a la tête qui tourne.', 'spin'),
  Treasure(40, Family.gestures, 'Cache-cache', 'cache-le avec ta main : coucou !', 'peek'),
  Treasure(27, Family.moments, 'Musique', 'il écoute ta musique avec toi.', 'deezer', Color(0xFFA238FF)),
  Treasure(30, Family.moments, 'Soirée', 'tu lui as parlé après 17 h.', 'moon'),
  Treasure(31, Family.moments, 'Lève-tôt', 'tu lui as parlé avant 8 h 30.', 'sunrise'),
  Treasure(32, Family.moments, '7 jours', 'vous avez joué sept jours différents.', 'calendar'),
  Treasure(33, Family.moments, 'Pluie', 'tu as demandé la météo un jour de pluie.', 'rain'),
];

/// Progression, enregistrée sur ce téléphone par la partie native.
class HuntState extends ChangeNotifier {
  Set<int> found = {};
  int mask = 0;          // souvenirs gagnés
  int celebrate = 0;     // souvenir gagné mais pas encore fêté dans l'appli
  Set<int>? _before;

  /// Dernier trésor trouvé pendant que l'appli est ouverte (pour l'annoncer).
  final latest = ValueNotifier<Treasure?>(null);

  int get count => found.length;
  int countOf(Family f) =>
      kTreasures.where((t) => t.family == f && found.contains(t.id)).length;

  Future<void> refresh() async {
    try {
      final m = Map<String, dynamic>.from(await RelayBridge.channel.invokeMethod('hunt') as Map);
      final known = kTreasures.map((t) => t.id).toSet();
      found = ((m['found'] ?? const []) as List).cast<int>().toSet().intersection(known);
      mask = (m['mask'] ?? 0) as int;
      celebrate = (m['celebrate'] ?? 0) as int;
    } catch (_) {
      return;
    }
    final fresh = _before == null ? <int>{} : found.difference(_before!);
    _before = {...found};
    if (fresh.isNotEmpty) {
      latest.value = kTreasures.firstWhere((t) => fresh.contains(t.id));
    }
    notifyListeners();
  }

  /// Renvoie le souvenir que l'appli doit montrer sur le chien (0 = aucun).
  Future<int> record(int id) async =>
      await RelayBridge.channel.invokeMethod<int>('treasure', {'id': id}) ?? 0;

  Future<void> celebrated() async {
    celebrate = 0;
    await RelayBridge.channel.invokeMethod('celebrated');
  }

  Future<void> reset() async {
    await RelayBridge.channel.invokeMethod('resetHunt');
    _before = null;
    await refresh();
  }
}
