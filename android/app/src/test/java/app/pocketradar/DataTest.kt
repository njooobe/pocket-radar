package app.pocketradar

import app.pocketradar.data.AdsbApi
import app.pocketradar.data.PosixTimeZone
import app.pocketradar.ui.parseCoordinate
import app.pocketradar.ui.placeName
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.time.Instant
import java.time.ZoneId

class DataTest {
    private val winter = Instant.parse("2026-01-15T12:00:00Z")

    @Test
    fun timeZonesBecomePosixStrings() {
        assertEquals("CET-1CEST,M3.5.0,M10.5.0/3", PosixTimeZone.of(ZoneId.of("Europe/Rome"), winter))
        assertEquals("GMT0BST,M3.5.0/1,M10.5.0", PosixTimeZone.of(ZoneId.of("Europe/London"), winter))
        assertEquals("EST5EDT,M3.2.0,M11.1.0", PosixTimeZone.of(ZoneId.of("America/New_York"), winter))
        assertEquals("JST-9", PosixTimeZone.of(ZoneId.of("Asia/Tokyo"), winter))
        assertEquals("IST-5:30", PosixTimeZone.of(ZoneId.of("Asia/Kolkata"), winter))
        assertEquals("AEST-10AEDT,M10.1.0,M4.1.0/3", PosixTimeZone.of(ZoneId.of("Australia/Sydney"), winter))
        assertEquals("UTC0", PosixTimeZone.of(ZoneId.of("UTC"), winter))
    }

    @Test
    fun realAnswerFromTheServiceIsUnderstood() {
        val json = File("../../tools/sim/samples/rome.json").readText()
        val aircraft = AdsbApi.parseAircraft(json)
        assertEquals(21, aircraft.size)
        assertTrue(aircraft.all { it.lat in 35.0..48.0 && it.lon in 5.0..20.0 })
        assertTrue(aircraft.any { it.callsign.isNotEmpty() && it.trackDeg != null && it.altFt > 0 })
        assertTrue(aircraft.none { it.callsign.endsWith(" ") })
    }

    @Test
    fun emptyAndOddAnswers() {
        assertTrue(AdsbApi.parseAircraft("""{"ac":null}""").isEmpty())
        assertTrue(AdsbApi.parseAircraft("""{"ac":[]}""").isEmpty())
        // The other name some services use for the list, as the firmware accepts it.
        assertEquals(1, AdsbApi.parseAircraft("""{"aircraft":[{"hex":"4ca123","lat":41.0,"lon":12.0}]}""").size)
        assertTrue(AdsbApi.parseAircraft("""{"aircraft":null}""").isEmpty())
        // No position: skipped. "ground" altitude: on the ground. "~" prefix: not an ICAO address.
        val list = AdsbApi.parseAircraft(
            """{"ac":[{"hex":"abc123"},{"hex":"~1a2b3c","lat":1.5,"lon":2.5,"alt_baro":"ground","true_heading":90}]}"""
        )
        val a = list.single()
        assertTrue(a.onGround && a.nonIcao)
        assertEquals(0x1a2b3c, a.hex)
        assertEquals(90.0, a.trackDeg!!, 0.0)
    }

    @Test
    fun anAnswerWithoutAListIsAFailureNotAnEmptySky() {
        // Status 200 with an error inside: sending "no aircraft" to the device would be a lie.
        for (answer in listOf("""{"error":"rate limited"}""", """{}""", """{"ac":"soon"}""", """{"msg":"No error","total":3}""")) {
            assertTrue(answer, runCatching { AdsbApi.parseAircraft(answer) }.isFailure)
        }
    }

    @Test
    fun routes() {
        val known = AdsbApi.parseRoute(
            "ITY064",
            """{"response":{"flightroute":{"callsign":"ITY064","airline":{"name":"ITA Airways"},
               "origin":{"iata_code":"FCO","municipality":"Rome"},
               "destination":{"iata_code":"CDG","municipality":"Paris"}}}}""",
        )
        assertTrue(known.found)
        assertNull(known.airports)  // this answer has no coordinates
        assertEquals("FCO", known.from)
        assertEquals("Paris", known.toName)
        assertEquals("ITA Airways", known.airline)
        assertFalse(AdsbApi.parseRoute("XXX1", """{"response":"unknown callsign"}""").found)
        val withAirports = AdsbApi.parseRoute(
            "RYR2NN",
            """{"response":{"flightroute":{"callsign":"RYR2NN",
               "origin":{"iata_code":"DUB","municipality":"Dublin","latitude":53.4213,"longitude":-6.27007},
               "destination":{"iata_code":"KIR","municipality":"Killarney","latitude":52.1809,"longitude":-9.52378}}}}""",
        )
        assertEquals(53.4213, withAirports.airports!!.fromLat, 1e-9)
        assertEquals(-9.52378, withAirports.airports!!.toLon, 1e-9)
    }

    @Test
    fun whatTheUserTypes() {
        assertEquals("CASA AL MARE", placeName("  casa al mare e monti "))
        assertEquals(41.9, parseCoordinate("41,9", 85.0)!!, 0.0)
        assertEquals(-12.5, parseCoordinate(" -12.5 ", 180.0)!!, 0.0)
        assertNull(parseCoordinate("91", 85.0))
        assertNull(parseCoordinate("nord", 85.0))
    }
}
