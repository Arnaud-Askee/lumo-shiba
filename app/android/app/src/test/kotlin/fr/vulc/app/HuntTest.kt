package fr.vulc.app

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class HuntTest {
    private fun State(vararg ids: Int) = Hunt.State(ids.toSet())
    private fun rec(s: Hunt.State, id: Int, min: Int = 12 * 60, day: String = "2026-12-21", w: Int = 0) =
        Hunt.record(s, id, min, day, w)

    @Test fun trenteDeuxTresors() = assertEquals(32, Hunt.IDS.size)

    @Test fun motSimple() = assertEquals(setOf(5), rec(Hunt.State(), 5).found)

    @Test fun inconnuIgnore() {
        assertEquals(Hunt.State(), rec(Hunt.State(), 17))
        assertEquals(Hunt.State(), rec(Hunt.State(), Hunt.RAIN))
    }

    @Test fun heures() {
        assertTrue(Hunt.EARLY in rec(Hunt.State(), 0, 8 * 60 + 29).found)
        assertFalse(Hunt.EARLY in rec(Hunt.State(), 0, 8 * 60 + 30).found)
        assertFalse(Hunt.EVENING in rec(Hunt.State(), 0, 16 * 60 + 59).found)
        assertTrue(Hunt.EVENING in rec(Hunt.State(), 0, 17 * 60).found)
        assertFalse("un geste n'est pas parler", Hunt.EVENING in rec(Hunt.State(), 20, 18 * 60).found)
    }

    @Test fun pluie() {
        assertTrue(Hunt.RAIN in rec(Hunt.State(), 4, w = 61).found)
        assertFalse(Hunt.RAIN in rec(Hunt.State(), 4, w = 3).found)
        assertFalse(Hunt.RAIN in rec(Hunt.State(), 4, w = -1).found)
        assertFalse(Hunt.RAIN in rec(Hunt.State(), 3, w = 61).found)
    }

    @Test fun septJoursNonConsecutifs() {
        var s = Hunt.State()
        for (d in 1..6) repeat(3) { s = rec(s, 0, day = "2027-01-${d * 3}") }
        assertFalse(Hunt.SEVEN_DAYS in s.found)
        s = rec(s, 0, day = "2027-02-20")
        assertTrue(Hunt.SEVEN_DAYS in s.found)
    }

    @Test fun musiqueNeComptePasUnJour() {
        val s = rec(Hunt.State(), Hunt.MUSIC, 18 * 60)
        assertEquals(setOf(Hunt.MUSIC), s.found)
        assertTrue(s.days.isEmpty())
    }

    @Test fun cacheCacheEstUnGeste() = assertEquals(setOf(Hunt.PEEK), rec(Hunt.State(), Hunt.PEEK).found)

    @Test fun paliers() {
        assertEquals(0, Hunt.State(Hunt.IDS.take(9).toSet()).mask)
        assertEquals(1, Hunt.State(Hunt.IDS.take(10).toSet()).mask)
        assertEquals(3, Hunt.State(Hunt.IDS.take(29).toSet()).mask)
        assertEquals(7, Hunt.State(Hunt.IDS.take(30).toSet()).mask)
        assertEquals(7, Hunt.State(Hunt.IDS).mask)
    }
}
