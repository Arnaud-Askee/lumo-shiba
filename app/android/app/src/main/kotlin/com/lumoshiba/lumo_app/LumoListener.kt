package com.lumoshiba.lumo_app

import android.app.Notification
import android.content.ComponentName
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.media.MediaMetadata
import android.media.session.MediaController
import android.media.session.MediaSessionManager
import android.media.session.PlaybackState
import android.net.Uri
import android.os.Handler
import android.os.Looper
import android.service.notification.NotificationListenerService
import android.service.notification.StatusBarNotification
import java.io.ByteArrayOutputStream
import java.net.HttpURLConnection
import java.net.URL
import java.util.concurrent.Executors
import java.util.zip.CRC32

/**
 * Accès aux notifications (autorisé par l'utilisateur dans les réglages
 * Android) :
 *  - mails (#23) : expéditeur et objet des notifications des applis de mail ;
 *  - musique (#28) : le morceau en cours, lu dans les sessions média
 *    (Deezer, Spotify…), avec la pochette.
 * Rien n'est lu dans la boîte mail elle-même, et rien ne quitte le téléphone
 * sauf vers le chien.
 */
class LumoListener : NotificationListenerService() {

    companion object {
        val MAIL_APPS = setOf(
            "com.google.android.gm",
            "com.microsoft.office.outlook",
            "com.samsung.android.email.provider",
            "ch.protonmail.android",
            "com.yahoo.mobile.client.android.mail",
        )
        // Multiple de 16 : le décodeur JPEG du chien plantait avec 280.
        const val ART_SIZE = 272
        const val ART_MAX_BYTES = 40 * 1024
    }

    private val main = Handler(Looper.getMainLooper())
    private val worker = Executors.newSingleThreadExecutor()
    private var msm: MediaSessionManager? = null
    private var controllers: List<MediaController> = emptyList()
    private var artKey = ""   // morceau dont la pochette est en RelayHub.art

    private val controllerCb = object : MediaController.Callback() {
        override fun onMetadataChanged(metadata: MediaMetadata?) = schedulePublish()
        override fun onPlaybackStateChanged(state: PlaybackState?) = schedulePublish()
        override fun onSessionDestroyed() = schedulePublish()
    }

    private val sessionsListener =
        MediaSessionManager.OnActiveSessionsChangedListener { list ->
            setControllers(list ?: emptyList())
        }

    override fun onListenerConnected() {
        RelayHub.listenerConnected = true
        recomputeMail()
        try {
            val m = getSystemService(MediaSessionManager::class.java)
            val comp = ComponentName(this, LumoListener::class.java)
            m.addOnActiveSessionsChangedListener(sessionsListener, comp, main)
            msm = m
            setControllers(m.getActiveSessions(comp))
        } catch (e: SecurityException) {
            RelayHub.diag["media_error"] = "sessions refusées : ${e.message}"
        }
    }

    override fun onListenerDisconnected() {
        RelayHub.listenerConnected = false
        msm?.removeOnActiveSessionsChangedListener(sessionsListener)
        controllers.forEach { it.unregisterCallback(controllerCb) }
        controllers = emptyList()
    }

    override fun onNotificationPosted(sbn: StatusBarNotification) {
        if (sbn.packageName in MAIL_APPS) recomputeMail()
    }

    override fun onNotificationRemoved(sbn: StatusBarNotification) {
        if (sbn.packageName in MAIL_APPS) recomputeMail()
    }

    // --- Mails -------------------------------------------------------------
    private fun recomputeMail() {
        val list = try {
            activeNotifications?.filter {
                it.packageName in MAIL_APPS &&
                    (it.notification.flags and Notification.FLAG_GROUP_SUMMARY) == 0
            } ?: emptyList()
        } catch (e: Exception) {
            emptyList()
        }
        val latest = list.maxByOrNull { it.postTime }
        val ex = latest?.notification?.extras
        val from = ex?.getCharSequence(Notification.EXTRA_TITLE)?.toString() ?: ""
        val subj = ex?.getCharSequence(Notification.EXTRA_TEXT)?.toString() ?: ""
        val id = if (latest == null) 0L else (latest.key.hashCode().toLong() shl 20) xor latest.postTime
        RelayHub.mail = RelayHub.Mail(list.size, from, subj, id and 0xFFFFFFFFL)
        RelayHub.diag["mail"] = "${list.size} notification(s) de mail"
        RelayHub.onMailChanged()
    }

    // --- Musique -----------------------------------------------------------
    private fun setControllers(list: List<MediaController>) {
        controllers.forEach { it.unregisterCallback(controllerCb) }
        controllers = list
        controllers.forEach { it.registerCallback(controllerCb, main) }
        schedulePublish()
    }

    private val publishRunnable = Runnable { publishMedia() }

    private fun schedulePublish() {
        main.removeCallbacks(publishRunnable)
        main.postDelayed(publishRunnable, 400)
    }

    private fun isPlaying(c: MediaController): Boolean {
        val s = c.playbackState?.state
        return s == PlaybackState.STATE_PLAYING || s == PlaybackState.STATE_BUFFERING
    }

    private fun publishMedia() {
        val c = controllers.firstOrNull { isPlaying(it) } ?: controllers.firstOrNull()
        val md = c?.metadata
        if (c == null || md == null) {
            RelayHub.media = null
            RelayHub.diag["media_app"] = "aucune session média"
            RelayHub.onMediaChanged()
            return
        }
        val title = md.getString(MediaMetadata.METADATA_KEY_TITLE)
            ?: md.getString(MediaMetadata.METADATA_KEY_DISPLAY_TITLE) ?: ""
        val artist = md.getString(MediaMetadata.METADATA_KEY_ARTIST)
            ?: md.getString(MediaMetadata.METADATA_KEY_ALBUM_ARTIST)
            ?: md.getString(MediaMetadata.METADATA_KEY_DISPLAY_SUBTITLE) ?: ""
        val album = md.getString(MediaMetadata.METADATA_KEY_ALBUM) ?: ""
        val playing = isPlaying(c)

        RelayHub.diag["media_app"] = c.packageName
        RelayHub.diag["media_title"] = title
        RelayHub.diag["media_artist"] = artist
        RelayHub.diag["media_state"] = if (playing) "lecture" else "pause"

        val key = "${c.packageName}|$title|$artist|$album"
        if (key != artKey) {
            artKey = key
            RelayHub.art = null
            RelayHub.artId = 0
            loadArt(md, key)
        }
        RelayHub.media = RelayHub.Media(playing, title, artist, RelayHub.artId)
        RelayHub.onMediaChanged()
    }

    /** Pochette : bitmap dans les métadonnées, sinon une URI à charger. */
    private fun loadArt(md: MediaMetadata, key: String) {
        val bmpKeys = listOf(
            MediaMetadata.METADATA_KEY_ALBUM_ART,
            MediaMetadata.METADATA_KEY_ART,
            MediaMetadata.METADATA_KEY_DISPLAY_ICON,
        )
        for (k in bmpKeys) {
            val b = md.getBitmap(k) ?: continue
            RelayHub.diag["art_source"] = "image ${b.width}x${b.height} (${k.substringAfterLast('.')})"
            worker.execute { finishArt(b, key) }
            return
        }
        val uriKeys = listOf(
            MediaMetadata.METADATA_KEY_ALBUM_ART_URI,
            MediaMetadata.METADATA_KEY_ART_URI,
            MediaMetadata.METADATA_KEY_DISPLAY_ICON_URI,
        )
        for (k in uriKeys) {
            val u = md.getString(k) ?: continue
            if (u.isEmpty()) continue
            RelayHub.diag["art_source"] = "lien ${Uri.parse(u).scheme} (${k.substringAfterLast('.')})"
            worker.execute {
                val b = try { loadUri(u) } catch (e: Exception) { null }
                if (b == null) RelayHub.diag["art_source"] = "lien ${Uri.parse(u).scheme} : échec du chargement"
                else finishArt(b, key)
            }
            return
        }
        RelayHub.diag["art_source"] = "aucune pochette fournie"
        RelayHub.diag["art_bytes"] = "0"
    }

    private fun loadUri(u: String): Bitmap? {
        val uri = Uri.parse(u)
        return when (uri.scheme) {
            "http", "https" -> {
                val conn = URL(u).openConnection() as HttpURLConnection
                conn.connectTimeout = 8000
                conn.readTimeout = 8000
                try { conn.inputStream.use { BitmapFactory.decodeStream(it) } }
                finally { conn.disconnect() }
            }
            else -> contentResolver.openInputStream(uri)?.use { BitmapFactory.decodeStream(it) }
        }
    }

    /** Recadre au carré, réduit à 272 px, JPEG (baseline) de moins de 40 Ko. */
    private fun finishArt(src: Bitmap, key: String) {
        val side = minOf(src.width, src.height)
        if (side <= 0) return
        val sq = Bitmap.createBitmap(src, (src.width - side) / 2, (src.height - side) / 2, side, side)
        val scaled = Bitmap.createScaledBitmap(sq, ART_SIZE, ART_SIZE, true)
        var quality = 82
        var bytes: ByteArray
        do {
            val out = ByteArrayOutputStream()
            scaled.compress(Bitmap.CompressFormat.JPEG, quality, out)
            bytes = out.toByteArray()
            quality -= 12
        } while (bytes.size > ART_MAX_BYTES && quality > 30)
        val crc = CRC32().apply { update(bytes) }.value
        val id = if (crc == 0L) 1L else crc
        main.post {
            if (key != artKey) return@post   // un autre morceau entre-temps
            RelayHub.art = bytes
            RelayHub.artId = id
            RelayHub.diag["art_bytes"] = "${bytes.size}"
            val m = RelayHub.media
            if (m != null) RelayHub.media = m.copy(artId = id)
            RelayHub.onMediaChanged()
        }
    }
}
