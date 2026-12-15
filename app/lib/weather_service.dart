import 'dart:convert';

import 'package:geocoding/geocoding.dart';
import 'package:geolocator/geolocator.dart';
import 'package:http/http.dart' as http;

import 'lumo_device.dart';

/// Météo de la position du téléphone via Open-Meteo (gratuit, sans clé,
/// usage non commercial, CC BY 4.0). Le téléphone sert de passerelle : le
/// chien n'a plus besoin du Wi-Fi.
class WeatherService {
  /// Renvoie null si la localisation est refusée ou indisponible.
  static Future<LumoWeather?> fetch() async {
    if (!await Geolocator.isLocationServiceEnabled()) return null;
    var perm = await Geolocator.checkPermission();
    if (perm == LocationPermission.denied) {
      perm = await Geolocator.requestPermission();
    }
    if (perm == LocationPermission.denied ||
        perm == LocationPermission.deniedForever) {
      return null;
    }

    // Position approximative : suffisante pour la météo, et moins intrusive.
    Position? pos = await Geolocator.getLastKnownPosition();
    pos ??= await Geolocator.getCurrentPosition(
      locationSettings: const LocationSettings(
        accuracy: LocationAccuracy.low,
        timeLimit: Duration(seconds: 20),
      ),
    );

    final uri = Uri.https('api.open-meteo.com', '/v1/forecast', {
      'latitude': pos.latitude.toStringAsFixed(3),
      'longitude': pos.longitude.toStringAsFixed(3),
      'current': 'temperature_2m,weather_code,is_day',
      'daily': 'temperature_2m_max,temperature_2m_min',
      'timezone': 'auto',
      'forecast_days': '1',
    });
    final res = await http.get(uri).timeout(const Duration(seconds: 15));
    if (res.statusCode != 200) {
      throw Exception('Open-Meteo : HTTP ${res.statusCode}');
    }
    final j = jsonDecode(res.body) as Map<String, dynamic>;
    final cur = j['current'] as Map<String, dynamic>;
    final daily = j['daily'] as Map<String, dynamic>;

    String city = '';
    try {
      final marks = await Geocoding().placemarkFromCoordinates(pos.latitude, pos.longitude);
      if (marks.isNotEmpty) {
        city = marks.first.locality ?? marks.first.subAdministrativeArea ?? '';
      }
    } catch (_) {
      // Pas de nom de ville : le chien affiche la météo sans.
    }

    return LumoWeather(
      temp: (cur['temperature_2m'] as num).toDouble(),
      code: (cur['weather_code'] as num).toInt(),
      isDay: (cur['is_day'] as num).toInt() == 1,
      tmax: ((daily['temperature_2m_max'] as List).first as num).toDouble(),
      tmin: ((daily['temperature_2m_min'] as List).first as num).toDouble(),
      city: city,
      lat: pos.latitude,
      lon: pos.longitude,
    );
  }
}
