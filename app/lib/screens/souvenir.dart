import 'dart:typed_data';

import 'package:flutter/material.dart' hide Page;

import '../hunt.dart';
import '../ui.dart';

/// « Un souvenir débloqué ! ». Renvoie true pour aller voir les photos.
class SouvenirScreen extends StatelessWidget {
  const SouvenirScreen({super.key, required this.photo, required this.slot});
  final Uint8List photo;
  final int slot;

  @override
  Widget build(BuildContext context) {
    final last = slot == kSteps.length;
    return Scaffold(
      backgroundColor: const Color(0xFF7E3220),
      body: SafeArea(
        child: Padding(
          padding: const EdgeInsets.all(20),
          child: Column(spacing: 20, children: [
            const Spacer(),
            Text(last ? 'Le dernier souvenir !' : 'Un souvenir débloqué !',
                textAlign: TextAlign.center, style: title(30, Colors.white)),
            Text(
                last
                    ? 'Tu as trouvé les ${kSteps.last} trésors.'
                    : 'Tu as trouvé ${kSteps[slot - 1]} trésors.',
                style: const TextStyle(fontSize: 16, color: kBlush)),
            Flexible(
              flex: 8,
              child: Container(
                padding: const EdgeInsets.all(12),
                decoration:
                    const BoxDecoration(color: Color(0xFF0B0706), shape: BoxShape.circle),
                child: RoundPhoto(MemoryImage(photo)),
              ),
            ),
            const Text('Tu la retrouveras dans tes photos, avec un cœur.',
                textAlign: TextAlign.center, style: TextStyle(fontSize: 16, color: kBlush)),
            const Spacer(),
            BigButton('Voir mes photos',
                primary: false, onTap: () => Navigator.of(context).pop(true)),
            TextButton(
              onPressed: () => Navigator.of(context).pop(false),
              child:
                  Text(last ? 'Fermer' : 'Continuer la chasse', style: title(16, Colors.white)),
            ),
          ]),
        ),
      ),
    );
  }
}
