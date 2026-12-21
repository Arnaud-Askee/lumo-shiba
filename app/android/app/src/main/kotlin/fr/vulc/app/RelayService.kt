package fr.vulc.app

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.app.Service
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.ContentUris
import android.content.Context
import android.content.Intent
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.database.ContentObserver
import android.os.Build
import android.os.Handler
import android.os.HandlerThread
import android.os.IBinder
import android.provider.CalendarContract
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import org.json.JSONArray
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.TimeZone
import java.util.UUID
import java.util.concurrent.Executors

/**
 * Relais en arrière-plan (#23, #28) : garde une connexion BLE vers le chien
 * et lui envoie l'heure, la météo, l'agenda, les mails et la musique, même
 * quand l'appli est fermée. Service de premier plan (notification « Vulc »).
 *
 * Android partage le lien BLE entre ce service et l'écran Flutter : les deux
 * peuvent être connectés au chien en même temps.
 */
@SuppressLint("MissingPermission")
class RelayService : Service() {

    companion object {
        private fun uuid(n: Int) =
            UUID.fromString(String.format("5b1a%04x-6c75-4d6f-9e2a-8f3c1d2e4b70", n))
        val SERVICE: UUID = uuid(0)
        val TIME: UUID = uuid(3)
        val WEATHER: UUID = uuid(4)
        val AGENDA: UUID = uuid(5)
        val NOTIF: UUID = uuid(6)
        val MEDIA: UUID = uuid(7)
        val ART: UUID = uuid(8)
        val CTL: UUID = uuid(10)

        private const val CHANNEL = "relay"
        private const val NOTIF_ID = 1
        private const val MAX_EVENTS = 5
        private const val WEATHER_EVERY_MS = 30 * 60 * 1000L
        private const val AGENDA_EVERY_MS = 10 * 60 * 1000L

        fun start(ctx: Context) {
            ContextCompat.startForegroundService(ctx, Intent(ctx, RelayService::class.java))
        }

        fun stop(ctx: Context) {
            ctx.stopService(Intent(ctx, RelayService::class.java))
        }
    }

    private lateinit var thread: HandlerThread
    private lateinit var h: Handler
    private val net = Executors.newSingleThreadExecutor()

    private var gatt: BluetoothGatt? = null
    @Volatile var ready = false
        private set
    private var mtu = 23
    private var busy = false
    private var failures = 0
    private var fast = false   // priorité de connexion haute (pochette)

    private data class Op(val tag: String, val uuid: UUID, val data: ByteArray)
    private val queue = ArrayDeque<Op>()
    private val lastSent = HashMap<String, String>()
    private var sentArtId = 0L
    private var lastWeatherMs = 0L

    /** Exécute f sur le fil du relais (toutes les opérations BLE y passent). */
    fun post(f: (RelayService) -> Unit) { h.post { f(this) } }

    // --- Cycle de vie --------------------------------------------------------
    override fun onBind(intent: Intent?): IBinder? = null

    override fun onCreate() {
        super.onCreate()
        thread = HandlerThread("vulc-relay").also { it.start() }
        h = Handler(thread.looper)
        createChannel()
        ServiceCompat.startForeground(
            this, NOTIF_ID, buildNotification("Recherche de Vulc…"),
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q)
                ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE else 0,
        )
        RelayHub.service = this
        onCalendarGranted()
        h.post { connect() }
        h.postDelayed(periodic, AGENDA_EVERY_MS)
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int = START_STICKY

    override fun onDestroy() {
        if (RelayHub.service === this) RelayHub.service = null
        RelayHub.diag["ble"] = "relais arrêté"
        if (observing) contentResolver.unregisterContentObserver(calendarObserver)
        h.removeCallbacksAndMessages(null)
        h.post {
            gatt?.disconnect()
            gatt?.close()
            gatt = null
            thread.quitSafely()
        }
        net.shutdown()
        super.onDestroy()
    }

    private val periodic = object : Runnable {
        override fun run() {
            if (ready) {
                sendAgenda(false)
                if (System.currentTimeMillis() - lastWeatherMs > WEATHER_EVERY_MS) {
                    sendTime()
                    fetchWeather()
                }
            }
            h.postDelayed(this, AGENDA_EVERY_MS)
        }
    }

    private val calendarObserver = object : ContentObserver(null) {
        override fun onChange(selfChange: Boolean) {
            // Plusieurs changements d'affilée pendant une synchro : on attend.
            h.removeCallbacks(agendaRefresh)
            h.postDelayed(agendaRefresh, 5000)
        }
    }
    private val agendaRefresh = Runnable { if (ready) sendAgenda(false) }

    private var observing = false

    /** Surveille l'agenda dès que l'accès est accordé (aussi après coup). */
    fun onCalendarGranted() {
        if (observing || !hasCalendar()) return
        contentResolver.registerContentObserver(
            CalendarContract.Instances.CONTENT_URI, true, calendarObserver)
        observing = true
        h.post { if (ready) sendAgenda(true) }
    }

    /** Nouveau chien choisi : repartir de zéro. */
    fun reconnect() {
        h.removeCallbacks(setupTimeout)
        ready = false
        busy = false
        queue.clear()
        gatt?.disconnect()
        gatt?.close()
        gatt = null
        connect()
    }

    // --- Notification de premier plan ---------------------------------------
    private fun createChannel() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.O) return
        val ch = NotificationChannel(CHANNEL, "Lien avec Vulc", NotificationManager.IMPORTANCE_LOW)
        ch.description = "Heure, météo, agenda, mails et musique pour Vulc"
        getSystemService(NotificationManager::class.java).createNotificationChannel(ch)
    }

    private fun buildNotification(text: String): Notification {
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java),
            PendingIntent.FLAG_IMMUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(android.R.drawable.stat_sys_data_bluetooth)
            .setContentTitle("Vulc")
            .setContentText(text)
            .setOngoing(true)
            .setContentIntent(open)
            .setPriority(NotificationCompat.PRIORITY_LOW)
            .build()
    }

    private fun status(text: String) {
        RelayHub.diag["ble"] = text
        getSystemService(NotificationManager::class.java).notify(NOTIF_ID, buildNotification(text))
    }

    // --- Connexion BLE -----------------------------------------------------
    /** Connecté mais services jamais reçus (#36) : repartir de zéro. */
    private val setupTimeout = Runnable { if (!ready) reconnect() }

    private fun connect() {
        val addr = RelayHub.prefs(this).getString("address", null)
        if (addr == null) { status("Aucun chien choisi"); return }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
            checkSelfPermission(Manifest.permission.BLUETOOTH_CONNECT) != PackageManager.PERMISSION_GRANTED) {
            status("Autorisation Bluetooth manquante"); return
        }
        val adapter = getSystemService(BluetoothManager::class.java)?.adapter
        if (adapter == null || !adapter.isEnabled) {
            status("Bluetooth désactivé")
            h.postDelayed({ connect() }, 30_000)
            return
        }
        gatt?.close()
        val dev: BluetoothDevice = adapter.getRemoteDevice(addr)
        // autoConnect : Android se reconnecte dès que le chien est à portée.
        gatt = dev.connectGatt(this, true, callback, BluetoothDevice.TRANSPORT_LE)
        status("Recherche de Vulc…")
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, st: Int, newState: Int) {
            h.post {
                if (newState == BluetoothProfile.STATE_CONNECTED) {
                    status("Connexion…")
                    h.removeCallbacks(setupTimeout)
                    h.postDelayed(setupTimeout, 30_000)
                    if (!g.requestMtu(247)) g.discoverServices()
                } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                    h.removeCallbacks(setupTimeout)
                    ready = false
                    busy = false
                    queue.clear()
                    g.close()
                    if (gatt === g) gatt = null
                    status("Vulc dort ou il est trop loin")
                    h.postDelayed({ if (gatt == null) connect() }, 3000)
                }
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, m: Int, st: Int) {
            h.post {
                mtu = if (st == BluetoothGatt.GATT_SUCCESS) m else 23
                g.discoverServices()
            }
        }

        override fun onServicesDiscovered(g: BluetoothGatt, st: Int) {
            h.post {
                if (g.getService(SERVICE) == null) {
                    status("Ce n'est pas Vulc")
                    g.disconnect()
                    return@post
                }
                h.removeCallbacks(setupTimeout)
                ready = true
                lastSent.clear()
                sentArtId = 0
                status("Relié à Vulc")
                // Écoute les trésors (#41). Le chien envoie sans vérifier
                // l'abonnement : l'appli peut donc couper le sien sans nous
                // rendre sourds.
                g.getService(SERVICE)?.getCharacteristic(CTL)
                    ?.let { g.setCharacteristicNotification(it, true) }
                pushAll()
            }
        }

        override fun onCharacteristicChanged(
            g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray,
        ) = onCtl(c.uuid, value)

        @Deprecated("Deprecated in Java")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            // À partir d'Android 13, seule la version ci-dessus est appelée.
            @Suppress("DEPRECATION")
            if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) onCtl(c.uuid, c.value ?: return)
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, st: Int) {
            h.post {
                h.removeCallbacks(watchdog)
                busy = false
                pump()
            }
        }
    }

    // --- File d'écriture (Android : une opération GATT à la fois) ----------
    private val watchdog = Runnable { busy = false; pump() }

    private fun pump() {
        if (busy || !ready) return
        val g = gatt ?: return
        val op = queue.removeFirstOrNull()
        if (op == null) {
            if (fast) {
                fast = false
                g.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_BALANCED)
            }
            return
        }
        val ch = g.getService(SERVICE)?.getCharacteristic(op.uuid)
        if (ch == null) { pump(); return }   // ancien firmware : ignorer
        val ok = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            g.writeCharacteristic(ch, op.data, BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT) ==
                BluetoothStatusCodes.SUCCESS
        } else {
            @Suppress("DEPRECATION")
            run {
                ch.writeType = BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
                ch.value = op.data
                g.writeCharacteristic(ch)
            }
        }
        if (!ok) {
            // Pile occupée (p. ex. l'écran Flutter écrit aussi) : réessayer.
            if (++failures < 40) queue.addFirst(op)
            h.postDelayed({ pump() }, 50)
            return
        }
        failures = 0
        busy = true
        h.postDelayed(watchdog, 5000)
    }

    private fun sendJson(tag: String, uuid: UUID, json: String, force: Boolean) {
        if (!force && lastSent[tag] == json) return
        lastSent[tag] = json
        queue.removeAll { it.tag == tag }
        queue.addLast(Op(tag, uuid, json.toByteArray(Charsets.UTF_8)))
        pump()
    }

    private fun pushAll() {
        sendMask()   // d'abord : le chien attend ce message pour annoncer ses trésors
        sendTime()
        val cached = RelayHub.prefs(this).getString("weather_json", null)
        if (cached != null) sendJson("weather", WEATHER, cached, true)
        fetchWeather()
        sendAgenda(true)
        sendMail(true)
        sendMedia(true)
    }

    // --- Chasse au trésor (#41) -----------------------------------------------
    private fun onCtl(uuid: UUID, v: ByteArray) {
        if (uuid != CTL || v.size < 2 || v[0].toInt() != 0x10) return
        val id = v[1].toInt() and 0xFF
        h.post { RelayHub.record(this, id) }
    }

    /** Dit au chien quelles photos souvenirs sont gagnées. */
    fun sendMask() {
        if (!ready) return
        val m = RelayHub.huntState(this).mask
        queue.removeAll { it.tag == "mask" }
        queue.addLast(Op("mask", CTL, byteArrayOf(5, m.toByte())))
        pump()
    }

    /** Souvenir gagné : le chien le montre, une fois son animation finie. */
    fun showSouvenir(slot: Int) {
        sendMask()
        h.postDelayed({
            if (ready) {
                queue.addLast(Op("show", CTL, byteArrayOf(4) + "s$slot.jpg".toByteArray()))
                pump()
            }
        }, 7000)
    }

    // --- Heure ---------------------------------------------------------------
    private fun sendTime() {
        val now = System.currentTimeMillis()
        val local = (now + TimeZone.getDefault().getOffset(now)) / 1000
        val b = byteArrayOf(
            (local and 0xFF).toByte(), ((local shr 8) and 0xFF).toByte(),
            ((local shr 16) and 0xFF).toByte(), ((local shr 24) and 0xFF).toByte())
        queue.removeAll { it.tag == "time" }
        queue.addLast(Op("time", TIME, b))
        pump()
    }

    // --- Météo (Open-Meteo, position enregistrée par l'appli) --------------
    private fun fetchWeather() {
        val p = RelayHub.prefs(this)
        if (!p.contains("lat")) return
        val lat = p.getFloat("lat", 0f)
        val lon = p.getFloat("lon", 0f)
        val city = p.getString("city", "") ?: ""
        net.execute {
            try {
                val url = URL(String.format(java.util.Locale.US,
                    "https://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f" +
                        "&current=temperature_2m,weather_code,is_day" +
                        "&daily=temperature_2m_max,temperature_2m_min&timezone=auto&forecast_days=1",
                    lat, lon))
                val conn = url.openConnection() as HttpURLConnection
                conn.connectTimeout = 15000
                conn.readTimeout = 15000
                val body = try { conn.inputStream.bufferedReader().readText() } finally { conn.disconnect() }
                val j = JSONObject(body)
                val cur = j.getJSONObject("current")
                val daily = j.getJSONObject("daily")
                val w = JSONObject()
                    .put("temp", cur.getDouble("temperature_2m"))
                    .put("tmin", daily.getJSONArray("temperature_2m_min").getDouble(0))
                    .put("tmax", daily.getJSONArray("temperature_2m_max").getDouble(0))
                    .put("code", cur.getInt("weather_code"))
                    .put("is_day", cur.getInt("is_day") == 1)
                    .put("city", RelayHub.ascii(city, 39))
                    .toString()
                p.edit().putString("weather_json", w)
                    .putInt("weather_code", cur.getInt("weather_code")).apply()
                h.post {
                    lastWeatherMs = System.currentTimeMillis()
                    RelayHub.diag["weather"] = "météo à jour"
                    if (ready) sendJson("weather", WEATHER, w, false)
                }
            } catch (e: Exception) {
                RelayHub.diag["weather"] = "météo : ${e.javaClass.simpleName}"
            }
        }
    }

    // --- Agenda (agendas synchronisés sur le téléphone) --------------------
    private fun hasCalendar() =
        checkSelfPermission(Manifest.permission.READ_CALENDAR) == PackageManager.PERMISSION_GRANTED

    private fun details() = RelayHub.prefs(this).getBoolean("details", true)

    fun sendAgenda(force: Boolean) {
        if (!hasCalendar()) { RelayHub.diag["agenda"] = "accès à l'agenda refusé"; return }
        val now = System.currentTimeMillis()
        val tz = TimeZone.getDefault()
        val builder = CalendarContract.Instances.CONTENT_URI.buildUpon()
        ContentUris.appendId(builder, now - 24 * 3600_000L)
        ContentUris.appendId(builder, now + 7 * 24 * 3600_000L)
        val proj = arrayOf(
            CalendarContract.Instances.BEGIN,
            CalendarContract.Instances.END,
            CalendarContract.Instances.ALL_DAY,
            CalendarContract.Instances.TITLE,
            CalendarContract.Instances.SELF_ATTENDEE_STATUS,
        )
        val events = JSONArray()
        try {
            contentResolver.query(
                builder.build(), proj,
                "${CalendarContract.Instances.VISIBLE} = 1", null,
                "${CalendarContract.Instances.BEGIN} ASC",
            )?.use { c ->
                while (c.moveToNext() && events.length() < MAX_EVENTS) {
                    val begin = c.getLong(0)
                    val end = c.getLong(1)
                    val allDay = c.getInt(2) == 1
                    val declined = c.getInt(4) == CalendarContract.Attendees.ATTENDEE_STATUS_DECLINED
                    if (declined) continue
                    // Journée entière : dates en UTC (minuit) = date locale telle quelle.
                    val s = if (allDay) begin / 1000 else (begin + tz.getOffset(begin)) / 1000
                    val e = if (allDay) end / 1000 else (end + tz.getOffset(end)) / 1000
                    val nowLocal = (now + tz.getOffset(now)) / 1000
                    if (e <= nowLocal) continue
                    val title = if (details()) RelayHub.ascii(c.getString(3), 36) else "Rendez-vous"
                    events.put(JSONObject()
                        .put("s", s).put("e", e).put("a", if (allDay) 1 else 0)
                        .put("t", title.ifEmpty { "(sans titre)" }))
                }
            }
        } catch (e: Exception) {
            RelayHub.diag["agenda"] = "agenda : ${e.javaClass.simpleName}"
            return
        }
        var json = JSONObject().put("ev", events).toString()
        // Le chien accepte 512 octets : retirer des rendez-vous si besoin.
        while (json.length > 500 && events.length() > 1) {
            events.remove(events.length() - 1)
            json = JSONObject().put("ev", events).toString()
        }
        RelayHub.diag["agenda"] = "${events.length()} rendez-vous à venir"
        sendJson("agenda", AGENDA, json, force)
    }

    // --- Mails -------------------------------------------------------------
    fun sendMail(force: Boolean) {
        val m = RelayHub.mail ?: return
        val d = details()
        val json = JSONObject()
            .put("n", m.unread)
            .put("from", if (d) RelayHub.ascii(m.from, 30) else "")
            .put("subj", if (d) RelayHub.ascii(m.subject, 46) else "")
            .put("id", m.id)
            .toString()
        sendJson("notif", NOTIF, json, force)
    }

    // --- Musique -------------------------------------------------------------
    fun sendMedia(force: Boolean) {
        val m = RelayHub.media
        val json = if (m == null) {
            JSONObject().put("playing", false).put("title", "").put("artist", "").put("art", 0)
        } else {
            JSONObject()
                .put("playing", m.playing)
                .put("title", RelayHub.ascii(m.title, 46))
                .put("artist", RelayHub.ascii(m.artist, 46))
                .put("art", m.artId)
        }.toString()
        sendJson("media", MEDIA, json, force)
        val art = RelayHub.art
        val id = RelayHub.artId
        if (art != null && id != 0L && m != null && m.artId == id && id != sentArtId) sendArt(id, art)
    }

    /** Pochette en morceaux : début, données (avec position), fin. */
    private fun sendArt(id: Long, jpeg: ByteArray) {
        sentArtId = id
        queue.removeAll { it.tag == "art" }
        fun u32(v: Long) = byteArrayOf(
            (v and 0xFF).toByte(), ((v shr 8) and 0xFF).toByte(),
            ((v shr 16) and 0xFF).toByte(), ((v shr 24) and 0xFF).toByte())
        queue.addLast(Op("art", ART, byteArrayOf(1) + u32(id) + u32(jpeg.size.toLong())))
        val chunk = (mtu - 3 - 5).coerceIn(15, 240)
        var off = 0
        while (off < jpeg.size) {
            val n = minOf(chunk, jpeg.size - off)
            queue.addLast(Op("art", ART, byteArrayOf(2) + u32(off.toLong()) + jpeg.copyOfRange(off, off + n)))
            off += n
        }
        queue.addLast(Op("art", ART, byteArrayOf(3) + u32(id)))
        if (!fast) {
            fast = gatt?.requestConnectionPriority(BluetoothGatt.CONNECTION_PRIORITY_HIGH) == true
        }
        RelayHub.diag["art_sent"] = "pochette envoyée (${jpeg.size} o, ${(jpeg.size + chunk - 1) / chunk} paquets)"
        pump()
    }
}
