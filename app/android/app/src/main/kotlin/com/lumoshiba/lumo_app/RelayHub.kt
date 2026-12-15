package com.lumoshiba.lumo_app

import android.content.Context
import android.content.SharedPreferences
import java.text.Normalizer
import java.util.concurrent.ConcurrentHashMap

/**
 * Etat partagé entre le service de relais (BLE vers le chien), l'écouteur de
 * notifications (mails, musique) et l'écran Flutter. Tout est en mémoire ; les
 * préférences ne gardent que la configuration (adresse du chien, position).
 */
object RelayHub {
    const val PREFS = "lumo_relay"

    fun prefs(ctx: Context): SharedPreferences =
        ctx.getSharedPreferences(PREFS, Context.MODE_PRIVATE)

    /** Service en cours (null s'il est arrêté). */
    @Volatile var service: RelayService? = null

    // --- Mails (écouteur de notifications) ---------------------------------
    data class Mail(val unread: Int, val from: String, val subject: String, val id: Long)
    @Volatile var mail: Mail? = null

    // --- Musique -----------------------------------------------------------
    data class Media(
        val playing: Boolean,
        val title: String,
        val artist: String,
        val artId: Long,          // 0 = pas de pochette
    )
    @Volatile var media: Media? = null
    @Volatile var art: ByteArray? = null      // JPEG 272x272
    @Volatile var artId: Long = 0

    @Volatile var listenerConnected = false

    /** Infos de diagnostic affichées dans l'appli (aucune n'est envoyée ailleurs). */
    val diag = ConcurrentHashMap<String, String>()

    fun onMailChanged() { service?.post { it.sendMail(false) } }
    fun onMediaChanged() { service?.post { it.sendMedia(false) } }

    /**
     * Le chien n'affiche que de l'ASCII : accents retirés, emojis supprimés,
     * longueur limitée.
     */
    fun ascii(s: String?, max: Int): String {
        if (s.isNullOrEmpty()) return ""
        var t = s.replace('’', '\'').replace('‘', '\'')
            .replace('“', '"').replace('”', '"')
            .replace("œ", "oe").replace("Œ", "OE")
            .replace("æ", "ae").replace("Æ", "AE").replace("ß", "ss")
            .replace('–', '-').replace('—', '-').replace("…", "...")
            .replace(' ', ' ')
        t = Normalizer.normalize(t, Normalizer.Form.NFD).replace(Regex("\\p{M}+"), "")
        val sb = StringBuilder()
        for (c in t) sb.append(if (c.code in 32..126) c else ' ')
        t = sb.toString().replace(Regex("\\s+"), " ").trim()
        return if (t.length > max) t.substring(0, max).trimEnd() else t
    }
}
