import 'dart:async';

import 'package:flutter/material.dart' hide Page;

import '../hunt.dart';
import '../link.dart';
import '../ui.dart';
import 'home.dart';
import 'hunt_tab.dart';
import 'phone.dart';
import 'photos.dart';
import 'settings.dart';
import 'souvenir.dart';

/// Les cinq onglets. Reste affiché que Vulc soit connecté ou non.
class Shell extends StatefulWidget {
  const Shell({super.key, required this.link});
  final VulcLink link;

  @override
  State<Shell> createState() => _ShellState();
}

class _ShellState extends State<Shell> {
  int _tab = 0;
  bool _celebrating = false;
  VulcLink get link => widget.link;

  static const _tabs = [
    ('Accueil', 'home'),
    ('Photos', 'photo'),
    ('Trésors', 'chest'),
    ('Réglages', 'sliders'),
    ('Téléphone', 'phone'),
  ];

  @override
  void initState() {
    super.initState();
    link.hunt.latest.addListener(_announce);
    link.hunt.addListener(_celebrate);
    link.photos.addListener(_celebrate);
    WidgetsBinding.instance.addPostFrameCallback((_) => _celebrate());
  }

  @override
  void dispose() {
    link.hunt.latest.removeListener(_announce);
    link.hunt.removeListener(_celebrate);
    link.photos.removeListener(_celebrate);
    super.dispose();
  }

  void _go(int tab) => setState(() => _tab = tab);

  void _announce() {
    final t = link.hunt.latest.value;
    if (t == null || !mounted) return;
    toast(context,
        'Nouveau trésor : ${t.label} ! ${link.hunt.count} sur ${kTreasures.length}');
  }

  /// Souvenir gagné, même pendant que l'appli était fermée : on le fête dès que
  /// sa photo est là.
  Future<void> _celebrate() async {
    final slot = link.hunt.celebrate;
    if (slot == 0 || _celebrating || !mounted) return;
    final p = link.photos.souvenir(slot);
    final bytes = p == null ? null : link.photos.bytes(p);
    if (bytes == null) return;
    _celebrating = true;
    await link.hunt.celebrated();
    if (!mounted) return;
    final goPhotos = await Navigator.of(context).push<bool>(
        MaterialPageRoute(builder: (_) => SouvenirScreen(photo: bytes, slot: slot)));
    _celebrating = false;
    if (mounted) _go(goPhotos == true ? 1 : 2);
  }

  @override
  Widget build(BuildContext context) => ListenableBuilder(
        listenable: Listenable.merge([link, link.photos, link.hunt]),
        builder: (context, _) => Scaffold(
          body: IndexedStack(index: _tab, children: [
            HomeTab(link: link, onTab: _go),
            PhotosTab(link: link),
            HuntTab(link: link),
            SettingsTab(link: link),
            PhoneTab(link: link, active: _tab == 4),
          ]),
          bottomNavigationBar: _nav(context),
        ),
      );

  Widget _nav(BuildContext context) => Material(
        color: Colors.white,
        child: SafeArea(
          top: false,
          child: SizedBox(
            height: 68,
            child: Row(children: [
              for (final (i, (label, icon)) in _tabs.indexed)
                Expanded(
                  child: Semantics(
                    selected: i == _tab,
                    button: true,
                    child: InkResponse(
                      onTap: () => _go(i),
                      child: Column(
                          mainAxisAlignment: MainAxisAlignment.center,
                          spacing: 3,
                          children: [
                            Container(
                              padding: const EdgeInsets.symmetric(horizontal: 16, vertical: 3),
                              decoration: BoxDecoration(
                                color: i == _tab ? kBlush : Colors.transparent,
                                borderRadius: BorderRadius.circular(16),
                              ),
                              child: VIcon(icon, color: i == _tab ? kBrown : kSoft),
                            ),
                            Text(label,
                                maxLines: 1,
                                textScaler: MediaQuery.textScalerOf(context)
                                    .clamp(maxScaleFactor: 1.15),
                                style: TextStyle(
                                  fontSize: 13,
                                  fontWeight: i == _tab ? FontWeight.w700 : FontWeight.w400,
                                  color: i == _tab ? kBrown : kSoft,
                                )),
                          ]),
                    ),
                  ),
                ),
            ]),
          ),
        ),
      );
}
