import 'package:flutter/services.dart';
import 'package:permission_handler/permission_handler.dart';
import 'package:shared_preferences/shared_preferences.dart';

/// Photo choisie dans la galerie, à l'endroit, avant recadrage.
class PickedPhoto {
  const PickedPhoto(this.jpeg, this.width, this.height);
  final Uint8List jpeg;
  final int width, height;
}

/// Pont vers la partie native Android : le relais qui reste relié à Vulc quand
/// l'appli est fermée (RelayService.kt), les photos et la chasse au trésor.
class RelayBridge {
  static const channel = MethodChannel('vulc/relay');
  static const _enabledKey = 'relay_enabled';

  static Future<bool> wanted() async =>
      (await SharedPreferences.getInstance()).getBool(_enabledKey) ?? true;

  static Future<void> start(String address) async {
    await (await SharedPreferences.getInstance()).setBool(_enabledKey, true);
    // Android 13+ : la notification du service a besoin de cette autorisation.
    await Permission.notification.request();
    await channel.invokeMethod('start', {'address': address});
  }

  static Future<void> stop() async {
    await (await SharedPreferences.getInstance()).setBool(_enabledKey, false);
    await channel.invokeMethod('stop');
  }

  static Future<void> config(
          {bool? details, double? lat, double? lon, String? city, int? code}) =>
      channel.invokeMethod('config', {
        'details': details,
        'lat': lat,
        'lon': lon,
        'city': city,
        'code': code,
      });

  static Future<Map<String, dynamic>> status() async =>
      Map<String, dynamic>.from(await channel.invokeMethod('status') as Map);

  static Future<bool> requestCalendar() async =>
      (await channel.invokeMethod('requestCalendar')) as bool;

  static Future<void> openNotificationAccess() =>
      channel.invokeMethod('openNotificationAccess');
  static Future<void> openAppSettings() => channel.invokeMethod('openAppSettings');
  static Future<void> requestBatteryExemption() =>
      channel.invokeMethod('requestBatteryExemption');

  /// null = annulé ou photo illisible.
  static Future<PickedPhoto?> pickPhoto() async {
    final m = await channel.invokeMethod<Map>('pickPhoto');
    if (m == null) return null;
    return PickedPhoto(m['jpeg'] as Uint8List, m['width'] as int, m['height'] as int);
  }

  /// Carré de la dernière photo choisie, en JPEG prêt pour Vulc.
  static Future<Uint8List?> cropPhoto(int x, int y, int size) =>
      channel.invokeMethod<Uint8List>('cropPhoto', {'x': x, 'y': y, 'size': size});
}
