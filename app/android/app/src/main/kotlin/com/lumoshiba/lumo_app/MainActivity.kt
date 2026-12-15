package com.lumoshiba.lumo_app

import android.Manifest
import android.annotation.SuppressLint
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.net.Uri
import android.os.PowerManager
import android.provider.Settings
import androidx.core.app.NotificationManagerCompat
import io.flutter.embedding.android.FlutterActivity
import io.flutter.embedding.engine.FlutterEngine
import io.flutter.plugin.common.MethodChannel

/**
 * Pont entre l'écran Flutter et le relais natif (canal "lumo/relay").
 */
class MainActivity : FlutterActivity() {
    private var calendarResult: MethodChannel.Result? = null

    override fun configureFlutterEngine(flutterEngine: FlutterEngine) {
        super.configureFlutterEngine(flutterEngine)
        MethodChannel(flutterEngine.dartExecutor.binaryMessenger, "lumo/relay")
            .setMethodCallHandler { call, result ->
                val p = RelayHub.prefs(this)
                when (call.method) {
                    "start" -> {
                        val addr = call.argument<String>("address")
                        val changed = addr != null && addr != p.getString("address", null)
                        val e = p.edit().putBoolean("enabled", true)
                        if (addr != null) e.putString("address", addr)
                        e.apply()
                        val svc = RelayHub.service
                        if (svc != null && changed) svc.post { it.reconnect() }
                        else RelayService.start(this)
                        result.success(true)
                    }
                    "stop" -> {
                        p.edit().putBoolean("enabled", false).apply()
                        RelayService.stop(this)
                        result.success(true)
                    }
                    "config" -> {
                        val e = p.edit()
                        call.argument<Boolean>("details")?.let { e.putBoolean("details", it) }
                        call.argument<Double>("lat")?.let { e.putFloat("lat", it.toFloat()) }
                        call.argument<Double>("lon")?.let { e.putFloat("lon", it.toFloat()) }
                        call.argument<String>("city")?.let { e.putString("city", it) }
                        e.apply()
                        // Détails changés : renvoyer agenda et mails.
                        RelayHub.service?.post { it.sendAgenda(true); it.sendMail(true) }
                        result.success(true)
                    }
                    "status" -> result.success(status())
                    "requestCalendar" -> {
                        if (hasCalendar()) {
                            result.success(true)
                        } else {
                            calendarResult = result
                            requestPermissions(arrayOf(Manifest.permission.READ_CALENDAR), 42)
                        }
                    }
                    "openNotificationAccess" -> {
                        startActivity(Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS))
                        result.success(true)
                    }
                    "openAppSettings" -> {
                        startActivity(Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                            Uri.parse("package:$packageName")))
                        result.success(true)
                    }
                    "requestBatteryExemption" -> {
                        requestBatteryExemption()
                        result.success(true)
                    }
                    else -> result.notImplemented()
                }
            }
    }

    private fun hasCalendar() =
        checkSelfPermission(Manifest.permission.READ_CALENDAR) == PackageManager.PERMISSION_GRANTED

    private fun status(): Map<String, Any?> {
        val p = RelayHub.prefs(this)
        val pm = getSystemService(PowerManager::class.java)
        return mapOf(
            "enabled" to p.getBoolean("enabled", false),
            "running" to (RelayHub.service != null),
            "address" to p.getString("address", null),
            "details" to p.getBoolean("details", true),
            "calendar" to hasCalendar(),
            "notifAccess" to NotificationManagerCompat.getEnabledListenerPackages(this)
                .contains(packageName),
            "listener" to RelayHub.listenerConnected,
            "batteryExempt" to pm.isIgnoringBatteryOptimizations(packageName),
            "diag" to HashMap(RelayHub.diag),
        )
    }

    @SuppressLint("BatteryLife")
    private fun requestBatteryExemption() {
        startActivity(Intent(Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
            Uri.parse("package:$packageName")))
    }

    override fun onRequestPermissionsResult(
        requestCode: Int, permissions: Array<out String>, grantResults: IntArray,
    ) {
        super.onRequestPermissionsResult(requestCode, permissions, grantResults)
        if (requestCode == 42) {
            val ok = hasCalendar()
            calendarResult?.success(ok)
            calendarResult = null
            // Le service surveille l'agenda dès qu'il en a le droit.
            if (ok) RelayHub.service?.post { it.onCalendarGranted() }
        }
    }
}

/** Relance le relais après un redémarrage du téléphone. */
class BootReceiver : BroadcastReceiver() {
    override fun onReceive(ctx: Context, intent: Intent) {
        if (intent.action != Intent.ACTION_BOOT_COMPLETED) return
        val p = RelayHub.prefs(ctx)
        if (p.getBoolean("enabled", false) && p.getString("address", null) != null) {
            RelayService.start(ctx)
        }
    }
}
