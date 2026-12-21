import 'package:flutter/material.dart';
import 'package:flutter/services.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:shared_preferences/shared_preferences.dart';

import 'link.dart';
import 'screens/shell.dart';
import 'screens/welcome.dart';
import 'ui.dart';

const kWelcomedKey = 'welcomed';

Future<void> main() async {
  WidgetsFlutterBinding.ensureInitialized();
  await SystemChrome.setPreferredOrientations([DeviceOrientation.portraitUp]);
  final link = VulcLink(FlutterReactiveBle());
  await link.restore();
  final welcomed = (await SharedPreferences.getInstance()).getBool(kWelcomedKey) ?? false;
  runApp(VulcApp(link: link, welcomed: welcomed));
}

class VulcApp extends StatefulWidget {
  const VulcApp({super.key, required this.link, required this.welcomed});
  final VulcLink link;
  final bool welcomed;

  @override
  State<VulcApp> createState() => _VulcAppState();
}

class _VulcAppState extends State<VulcApp> {
  late bool _welcomed = widget.welcomed;

  @override
  void initState() {
    super.initState();
    // À la première ouverture, c'est l'écran de bienvenue qui demande.
    if (_welcomed) widget.link.start();
  }

  Future<void> _done() async {
    await (await SharedPreferences.getInstance()).setBool(kWelcomedKey, true);
    widget.link.start();
    if (mounted) setState(() => _welcomed = true);
  }

  @override
  Widget build(BuildContext context) => MaterialApp(
        title: 'Vulc',
        debugShowCheckedModeBanner: false,
        theme: vulcTheme(),
        home: _welcomed
            ? Shell(link: widget.link)
            : WelcomeScreen(link: widget.link, onDone: _done),
      );
}
