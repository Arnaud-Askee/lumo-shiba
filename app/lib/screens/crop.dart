import 'dart:math';

import 'package:flutter/material.dart' hide Page;

import '../relay.dart';
import '../ui.dart';

/// Calcul du cadrage, séparé de l'écran pour être testé.
class CropMath {
  CropMath(this.width, this.height);
  final int width, height;
  static const maxZoom = 4.0;
  double zoom = 1;
  double cx = 0.5, cy = 0.5;      // centre du cercle dans la photo, 0..1

  int get side => max(1, (min(width, height) / zoom).floor());
  int get x => (cx * width - side / 2).round().clamp(0, width - side);
  int get y => (cy * height - side / 2).round().clamp(0, height - side);

  /// Le cercle ne sort jamais de la photo.
  void clamp() {
    zoom = zoom.clamp(1.0, maxZoom);
    final s = min(width, height) / zoom;
    final mx = s / 2 / width, my = s / 2 / height;
    cx = mx >= 0.5 ? 0.5 : cx.clamp(mx, 1 - mx);
    cy = my >= 0.5 ? 0.5 : cy.clamp(my, 1 - my);
  }

  /// Pixels d'écran par pixel de photo, pour un cercle de [diameter].
  double scale(double diameter) => diameter * zoom / min(width, height);
}

/// Recadrage : on déplace et on zoome la photo sous un cercle fixe, qui montre
/// ce que Vulc affichera.
class CropScreen extends StatefulWidget {
  const CropScreen({super.key, required this.photo});
  final PickedPhoto photo;
  @override
  State<CropScreen> createState() => _CropScreenState();
}

class _CropScreenState extends State<CropScreen> {
  late final _m = CropMath(widget.photo.width, widget.photo.height);
  late final _image = MemoryImage(widget.photo.jpeg);
  double _zoomStart = 1;
  bool _busy = false;

  Future<void> _send() async {
    setState(() => _busy = true);
    try {
      final jpeg = await RelayBridge.cropPhoto(_m.x, _m.y, _m.side);
      if (!mounted) return;
      if (jpeg != null) {
        Navigator.of(context).pop(jpeg);
        return;
      }
    } catch (_) {}
    if (!mounted) return;
    setState(() => _busy = false);
    toast(context, 'Cette photo ne peut pas être recadrée.');
  }

  // Pas de liste qui défile ici : elle volerait le glissement vertical.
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
          title: Text('Recadrer', style: title(22)),
        ),
        body: SafeArea(
          child: Padding(
            padding: const EdgeInsets.fromLTRB(20, 8, 20, 16),
            child: Column(crossAxisAlignment: CrossAxisAlignment.start, spacing: 12, children: [
              Expanded(child: LayoutBuilder(builder: _view)),
              Row(spacing: 8, children: [
                const Text('Zoom', style: TextStyle(fontSize: 16, fontWeight: FontWeight.w600)),
                Expanded(
                  child: Slider(
                    value: _m.zoom,
                    min: 1,
                    max: CropMath.maxZoom,
                    onChanged: (v) => setState(() {
                      _m.zoom = v;
                      _m.clamp();
                    }),
                  ),
                ),
              ]),
              const Small(
                  'Déplace la photo avec un doigt. Vulc montrera ce qui est dans le cercle.'),
              BigButton('Envoyer à Vulc', onTap: _busy ? null : _send),
            ]),
          ),
        ),
      );

  Widget _view(BuildContext context, BoxConstraints box) {
    final w = box.maxWidth, h = box.maxHeight;
    final d = max(80.0, min(w, h) - 30);
    final k = _m.scale(d);
    return GestureDetector(
      onScaleStart: (_) => _zoomStart = _m.zoom,
      onScaleUpdate: (g) => setState(() {
        _m.zoom = _zoomStart * g.scale;
        _m.clamp();
        final k = _m.scale(d);
        _m.cx -= g.focalPointDelta.dx / (k * _m.width);
        _m.cy -= g.focalPointDelta.dy / (k * _m.height);
        _m.clamp();
      }),
      child: ClipRRect(
        borderRadius: BorderRadius.circular(24),
        child: Stack(clipBehavior: Clip.hardEdge, children: [
          const Positioned.fill(child: ColoredBox(color: Color(0xFF0B0706))),
          Positioned(
            left: w / 2 - _m.cx * _m.width * k,
            top: h / 2 - _m.cy * _m.height * k,
            width: _m.width * k,
            height: _m.height * k,
            child: Image(image: _image, fit: BoxFit.fill, gaplessPlayback: true),
          ),
          Positioned.fill(child: CustomPaint(painter: _Mask(d))),
        ]),
      ),
    );
  }
}

class _Mask extends CustomPainter {
  const _Mask(this.diameter);
  final double diameter;

  @override
  void paint(Canvas canvas, Size size) {
    final circle = Rect.fromCircle(center: size.center(Offset.zero), radius: diameter / 2);
    canvas.drawPath(
        Path()
          ..fillType = PathFillType.evenOdd
          ..addRect(Offset.zero & size)
          ..addOval(circle),
        Paint()..color = const Color(0x99140A06));
    canvas.drawOval(
        circle.deflate(1.5),
        Paint()
          ..style = PaintingStyle.stroke
          ..strokeWidth = 3
          ..color = Colors.white);
  }

  @override
  bool shouldRepaint(_Mask old) => old.diameter != diameter;
}
