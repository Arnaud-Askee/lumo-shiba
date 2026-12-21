package fr.vulc.app

import android.content.Context
import android.content.SharedPreferences
import java.text.Normalizer
import java.util.Calendar
import java.util.concurrent.ConcurrentHashMap

/**
 * Etat partagé entre le service de relais (BLE vers le chien), l'écouteur de
 * notifications (mails, musique) et l'écran Flutter. Tout est en mémoire ; les
 * préférences ne gardent que la configuration (adresse du chien, position).
 */
object RelayHub {
    const val PREFS = "vulc_relay"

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

    // --- Chasse au trésor (#41) ---------------------------------------------
    // La progression vit ici, sur le téléphone : l'appli et le relais (appli
    // fermée) enregistrent au même endroit. Le chien ne retient rien.

    /** Prévient l'écran Flutter qu'il y a du nouveau. */
    @Volatile var onHunt: (() -> Unit)? = null

    fun huntState(ctx: Context): Hunt.State {
        val p = prefs(ctx)
        return Hunt.State(
            (p.getStringSet("hunt_found", null) ?: emptySet()).mapNotNull { it.toIntOrNull() }.toSet(),
            (p.getStringSet("hunt_days", null) ?: emptySet()).toSet(),
        )
    }

    /**
     * Note un trésor annoncé par le chien. Renvoie le souvenir (1..3) que
     * l'appelant doit montrer sur le chien, ou 0 (rien, ou le relais s'en charge).
     */
    @Synchronized
    fun record(ctx: Context, id: Int): Int {
        val p = prefs(ctx)
        val before = huntState(ctx)
        val c = Calendar.getInstance()
        val day = String.format(java.util.Locale.US, "%04d-%02d-%02d",
            c.get(Calendar.YEAR), c.get(Calendar.MONTH) + 1, c.get(Calendar.DAY_OF_MONTH))
        val after = Hunt.record(before, id,
            c.get(Calendar.HOUR_OF_DAY) * 60 + c.get(Calendar.MINUTE), day,
            p.getInt("weather_code", -1))
        if (after == before) return 0
        val gained = after.mask and before.mask.inv()
        val slot = if (gained == 0) 0 else 32 - Integer.numberOfLeadingZeros(gained)
        val e = p.edit()
            .putStringSet("hunt_found", after.found.map { it.toString() }.toSet())
            .putStringSet("hunt_days", after.days)
        if (slot != 0) e.putInt("hunt_celebrate", slot)
        e.commit()
        onHunt?.invoke()
        if (slot == 0) return 0
        val s = service
        if (s != null && s.ready) {
            s.post { it.showSouvenir(slot) }
            return 0
        }
        return slot
    }

    @Synchronized
    fun resetHunt(ctx: Context) {
        prefs(ctx).edit().remove("hunt_found").remove("hunt_days").remove("hunt_celebrate").commit()
        service?.post { it.sendMask() }
        onHunt?.invoke()
    }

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
