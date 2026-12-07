package app.pocketradar

import app.pocketradar.data.AdsbApi
import app.pocketradar.ble.CardData
import app.pocketradar.data.CardFiles
import app.pocketradar.data.DataEntry
import app.pocketradar.data.DataList
import app.pocketradar.data.PosixTimeZone
import app.pocketradar.data.ProviderChoice
import app.pocketradar.ui.parseCoordinate
import app.pocketradar.ui.placeName
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.io.File
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.time.Instant
import java.time.ZoneId

class DataTest {
    /** The same list as testDataList() in the firmware's tests, read the same way. */
    @Test
    fun dataList() {
        val text = "pocket-radar-data 1\r\n" +
            "# name format size crc32 url\n" +
            "\n" +
            "basemap.prmap 2 22269652 f7976dcb https://example.org/a/basemap.prmap\n" +
            "basemap.prmap 3 30000000 0000beef https://example.org/b/basemap.prmap and more, some day\n" +
            "aircraft.pracf 1 4000000 00c0ffee http://example.org/aircraft.pracf\r\n" +
            "bad/name 1 10 00000001 https://example.org/x\n" +
            "short.bin 1 10 1234 https://example.org/x\n" +
            "nosize.bin 1 0 00000001 https://example.org/x\n" +
            "big.bin 1 4294967296 00000001 https://example.org/x\n" +
            "ftp.bin 1 10 00000001 ftp://example.org/x\n" +
            "cut.bin 1 10 00000001\n" +
            "last.bin 7 1 ffffffff https://example.org/last"
        val list = DataList.parse(text)!!
        assertEquals(listOf("basemap.prmap", "basemap.prmap", "aircraft.pracf", "last.bin"), list.map { it.name })
        assertEquals(DataEntry("basemap.prmap", 2, 22269652, 0xf7976dcbL, "https://example.org/a/basemap.prmap"), list[0])
        assertEquals("https://example.org/b/basemap.prmap", list[1].url)  // the rest of the line is for later
        assertEquals(0xffffffffL, list[3].crc)
        assertNull(DataList.parse(""))
        assertNull(DataList.parse("<html>"))
        assertNull(DataList.parse("pocket-radar-data 2\nbasemap.prmap 2 1 00000001 https://example.org/x\n"))
        assertTrue(DataList.parse("pocket-radar-data 1\n")!!.isEmpty())
        val long = "https://example.org/" + "x".repeat(159)
        assertTrue(DataList.parse("pocket-radar-data 1\na.bin 1 1 00000001 $long\n")!!.isEmpty())

        // What the card lacks: each firmware gets the format it reads, and a file is
        // the list's by its size and, when the device knows it, by its checksum.
        fun have(format: Int, size: Long, crc: Long?) = listOf(CardData("basemap.prmap", format, size, crc))
        assertEquals(listOf(list[0]), DataList.missing(list, have(2, 0, null)))               // no file
        assertEquals(listOf(list[0]), DataList.missing(list, have(2, 21848992, 0xaa76d01eL))) // the old one
        assertTrue(DataList.missing(list, have(2, 22269652, null)).isEmpty())                 // copied with a computer
        assertTrue(DataList.missing(list, have(2, 22269652, 0xf7976dcbL)).isEmpty())
        assertEquals(listOf(list[0]), DataList.missing(list, have(2, 22269652, 0x12345678L))) // as long, another file
        assertEquals(listOf(list[1]), DataList.missing(list, have(3, 22269652, 0xf7976dcbL))) // a newer firmware
        assertTrue(DataList.missing(list, have(1, 0, null)).isEmpty())                        // a format the list lacks
        assertTrue(DataList.missing(list, emptyList()).isEmpty())                             // an older firmware
    }

    /** A file in the cache is the list's only when it is as long and has its checksum. */
    @Test
    fun dataFileChecked() {
        val file = File.createTempFile("data", ".bin")
        try {
            file.writeBytes("hello".toByteArray())
            assertTrue(DataList.isEntry(file, DataEntry("x.bin", 1, 5, 0x3610a686L, "https://example.org/x")))
            assertFalse(DataList.isEntry(file, DataEntry("x.bin", 1, 5, 0x3610a687L, "https://example.org/x")))
            assertFalse(DataList.isEntry(file, DataEntry("x.bin", 1, 6, 0x3610a686L, "https://example.org/x")))
            file.delete()
            assertFalse(DataList.isEntry(file, DataEntry("x.bin", 1, 5, 0x3610a686L, "https://example.org/x")))
        } finally {
            file.delete()
        }
    }

    /** The same cases as testProviders() in the firmware's tests. */
    @Test
    fun providerChoice() {
        val s = 1000L
        val t0 = 5000 * s
        val fi = 0
        val lol = 1

        val c = ProviderChoice(2)
        assertEquals(fi, c.pick(t0))
        c.report(fi, 0, false, 0, t0)
        c.report(fi, 503, false, 0, t0 + 8 * s)
        assertEquals(fi, c.pick(t0 + 16 * s))       // two failures are not enough
        c.report(fi, 200, true, 0, t0 + 16 * s)     // a good answer starts the count again
        c.report(fi, 0, false, 0, t0 + 24 * s)
        c.report(fi, 200, false, 0, t0 + 32 * s)    // not a list of aircraft
        c.report(fi, 404, false, 0, t0 + 40 * s)    // the third in a row: a minute of rest
        assertEquals(lol, c.pick(t0 + 40 * s))
        assertEquals(60, c.restingSec(fi, t0 + 40 * s))
        assertEquals(lol, c.pick(t0 + 99 * s))
        assertEquals(fi, c.pick(t0 + 100 * s))

        val q = ProviderChoice(2)
        q.report(fi, 429, false, 54412, t0)         // as long as it asks
        assertEquals(lol, q.pick(t0))
        assertEquals(54412, q.restingSec(fi, t0))
        assertEquals(lol, q.pick(t0 + 54411 * s))
        assertEquals(fi, q.pick(t0 + 54412 * s))
        q.report(lol, 429, false, 0, t0)
        assertEquals(15 * 60L, q.restingSec(lol, t0))
        q.report(lol, 429, false, 2, t0)
        assertEquals(10, q.restingSec(lol, t0))
        q.report(lol, 429, false, 10 * 24 * 3600L, t0)
        assertEquals(24 * 3600L, q.restingSec(lol, t0))
        assertEquals(-1, q.pick(t0 + 1000 * s))     // both resting: nobody is asked
        assertEquals(fi, q.pick(t0 + 54412 * s))
        q.report(7, 429, false, 100, t0)            // out of range: ignored
        assertEquals(0, q.restingSec(7, t0))
        assertEquals(1, ProviderChoice(0).count)
        assertEquals(ProviderChoice.MAX, ProviderChoice(9).count)

        val w = ProviderChoice.Companion
        assertEquals(120, w.waitFromHeaders("120", null, 0))
        assertEquals(54412, w.waitFromHeaders(null, "54412", 0))
        assertEquals(30, w.waitFromHeaders(" 30 ", null, 0))
        assertEquals(300, w.waitFromHeaders(null, "300, 300;w=86400", 0))
        assertEquals(300, w.waitFromHeaders("Wed, 21 Oct 2026 07:28:00 GMT", "300", 0))
        assertEquals(90, w.waitFromHeaders("90", "300", 0))
        assertEquals(600, w.waitFromHeaders(null, "1796540000", 1796539400))
        assertEquals(0, w.waitFromHeaders(null, "1796540000", 0))
        assertEquals(0, w.waitFromHeaders(null, "1796540000", 1796549999))
        assertEquals(0, w.waitFromHeaders("12abc", "x", 0))
        assertEquals(0, w.waitFromHeaders(null, "99999999999", 0))
        assertEquals(0, w.waitFromHeaders(null, null, 0))
        assertEquals(0, w.waitFromHeaders("", "", 0))
    }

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

    /** The first bytes of a firmware image: image header, segment header, esp_app_desc_t. */
    private fun firmwareHeader(version: String, project: String = "pocket_radar", magic: Int = 0xABCD5432.toInt()): ByteArray {
        val header = ByteBuffer.allocate(112).order(ByteOrder.LITTLE_ENDIAN)
        header.put(0, 0xE9.toByte())
        header.putInt(32, magic)
        version.toByteArray().copyInto(header.array(), 48)
        project.toByteArray().copyInto(header.array(), 80)
        return header.array()
    }

    @Test
    fun firmwareVersion() {
        assertEquals("0.2.1", CardFiles.firmwareVersion(firmwareHeader("0.2.1")))
        assertNull(CardFiles.firmwareVersion(firmwareHeader("0.2.1", project = "other_project")))
        assertNull(CardFiles.firmwareVersion(firmwareHeader("0.2.1", magic = 0)))
        assertNull(CardFiles.firmwareVersion(firmwareHeader("")))
        assertNull(CardFiles.firmwareVersion(firmwareHeader("0.2.1").copyOf(100)))  // too short
        assertNull(CardFiles.firmwareVersion(ByteArray(112)))
        // The image the firmware build makes, when there is one on this computer.
        val built = File("../../firmware/build/pocket_radar.bin")
        if (built.isFile) {
            val version = Regex("""set\(PROJECT_VER "([^"]+)"\)""")
                .find(File("../../firmware/CMakeLists.txt").readText())!!.groupValues[1]
            assertEquals(version, CardFiles.firmwareVersion(built.inputStream().use { it.readNBytes(112) }))
        }
    }

    @Test
    fun whatTheUserTypes() {
        assertEquals("CASA AL MARE E IN MONT", placeName("  casa al mare e in montagna "))  // 22 bytes
        assertEquals("PERCHÉ", placeName("perché "))
        assertEquals("A".repeat(21), placeName("a".repeat(21) + "à"))  // the letter would not fit whole
        assertEquals(41.9, parseCoordinate("41,9", 85.0)!!, 0.0)
        assertEquals(-12.5, parseCoordinate(" -12.5 ", 180.0)!!, 0.0)
        assertNull(parseCoordinate("91", 85.0))
        assertNull(parseCoordinate("nord", 85.0))
    }
}
