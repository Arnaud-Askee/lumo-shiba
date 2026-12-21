package fr.vulc.app

/**
 * Règles de la chasse au trésor (#41), sans dépendance Android pour pouvoir
 * les tester. Le chien annonce des numéros (voir Treasure dans src/main.cpp) :
 * 0..16 = mots, 20..26, 28, 29 et 40 = gestes, 27 = musique. Les « moments » (30..33) sont déduits ici.
 */
object Hunt {
    const val WORD_WEATHER = 4
    const val LAST_WORD = 16
    const val MUSIC = 27        // la pochette est apparue sur Vulc (elle n'a rien fait : pas un jour joué)
    const val PEEK = 40         // cache-cache
    const val EVENING = 30      // parlé après 17 h
    const val EARLY = 31        // parlé avant 8 h 30
    const val SEVEN_DAYS = 32   // sept jours différents, pas forcément de suite
    const val RAIN = 33         // la météo demandée un jour de pluie

    val IDS: Set<Int> = ((0..LAST_WORD) + (20..29) + (EVENING..RAIN) + PEEK).toSet()

    /** Nombre de trésors qui débloque chaque photo souvenir. */
    val STEPS = intArrayOf(10, 20, 32)

    data class State(val found: Set<Int> = emptySet(), val days: Set<String> = emptySet()) {
        /** Bit 0 = premier souvenir. */
        val mask: Int
            get() = STEPS.foldIndexed(0) { i, m, need -> if (found.size >= need) m or (1 shl i) else m }
    }

    fun isRain(code: Int) = code in 51..67 || code in 80..82 || code in 95..99

    /** [minutes] depuis minuit, [day] = date « 2026-12-21 », [weather] = code WMO ou -1. */
    fun record(s: State, id: Int, minutes: Int, day: String, weather: Int): State {
        if (id !in IDS || id in EVENING..RAIN) return s
        val found = s.found.toMutableSet()
        found += id
        if (id <= LAST_WORD) {
            if (minutes >= 17 * 60) found += EVENING
            if (minutes < 8 * 60 + 30) found += EARLY
            if (id == WORD_WEATHER && isRain(weather)) found += RAIN
        }
        // Inutile de garder plus de dates qu'il n'en faut.
        val days = if (id != MUSIC && s.days.size < 7) s.days + day else s.days
        if (days.size >= 7) found += SEVEN_DAYS
        return State(found, days)
    }
}
