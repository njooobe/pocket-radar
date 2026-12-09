// Bluetooth LE protocol between the phone and the device.
// The specification is protocol/ble-protocol.md; the firmware side is
// firmware/components/core/src/protocol.cpp. ProtocolTest checks this file
// against protocol/test-vectors.json, which the firmware code generates.
package app.pocketradar.ble

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.UUID
import kotlin.math.cos
import kotlin.math.roundToInt
import kotlin.math.roundToLong

object Proto {
    const val VERSION = 1
    val SERVICE: UUID = UUID.fromString("7a1e0001-5c1d-4e8a-9b6f-2d3c4b5a6978")
    val RX: UUID = UUID.fromString("7a1e0002-5c1d-4e8a-9b6f-2d3c4b5a6978")
    val TX: UUID = UUID.fromString("7a1e0003-5c1d-4e8a-9b6f-2d3c4b5a6978")

    // phone -> device
    const val HELLO = 0x01
    const val TRAFFIC = 0x02
    const val ROUTE = 0x03
    const val CONFIG_SET = 0x04
    const val CONFIG_GET = 0x05
    const val LOCATION = 0x06
    const val FILE_BEGIN = 0x07
    const val FILE_DATA = 0x08
    const val CARD_ASK = 0x09
    const val ROUTE_ALERTS_SET = 0x0A

    // device -> phone
    const val STATUS = 0x81
    const val VIEW = 0x82
    const val ROUTE_REQ = 0x83
    const val CONFIG = 0x84
    const val FILE_STATE = 0x85
    const val CARD_INFO = 0x86
    const val ROUTE_ALERTS = 0x87

    const val FIRST = 0x01
    const val LAST = 0x02
    const val MAX_MESSAGE = 8192
    const val AIRCRAFT_RECORD = 44
    const val AIRCRAFT_PER_MESSAGE = 100
    const val MAX_AIRCRAFT = 800  // what the device's table holds (pr::Traffic::kMax)

    const val MAX_PLACES = 6
    const val PLACE_NAME_BYTES = 22  // as long as a name on the device's map (pr::Place::kNameMax)
    const val MAX_WIFI = 5
    const val FOLLOW_PHONE = 255

    const val FILE_NAME_FIELD = 16
    const val FILE_DATA_HEADER = 5
    const val CARD_DATA = FILE_NAME_FIELD + 2 + 4 + 4 + 1  // one of the files the firmware downloads, in CardInfo

    const val MAX_ROUTE_ALERTS = 4
    const val ALERT_LABEL_CHARS = 8
    const val ALERT_LABEL_BYTES = 16
    const val ROUTE_RULE = 1 + 4 + 4 + 1 + ALERT_LABEL_BYTES  // one rule, in RouteAlerts and RouteAlertsSet
}

/** Settings tags, shared with the device's own storage format. */
object Tlv {
    const val BRIGHTNESS = 1
    const val SCREEN_TIMEOUT = 2
    const val REFRESH = 3
    const val UNITS = 4
    const val FILTER = 5
    const val ZOOM = 6
    const val ACTIVE_PLACE = 7
    const val PLACES_CLEAR = 8
    const val PLACE = 9
    const val TIMEZONE = 10
    const val VOLUME = 11
    const val ALERTS = 12
    const val PHONE_LINK = 13
    const val DIM_AFTER = 14
    const val LANGUAGE = 15
    const val WIFI_CLEAR = 16
    const val WIFI_ADD = 17
    const val WIFI_SSID = 18
    const val WIFI_REMOVE = 19
    const val OFF_AFTER = 20
    const val TRAILS = 21
    const val RUNWAYS = 22
    const val RELIEF = 23
}

data class Place(val name: String, val lat: Double, val lon: Double)

data class DeviceStatus(
    val protocol: Int,
    val firmware: String,
    val batteryPct: Int?,
    val wifiUp: Boolean,
    val charging: Boolean,
    val mapOk: Boolean,
    val card: Boolean = false,
    val mapOnCard: Boolean = false,
    val updateWaiting: Boolean = false,
    val speaker: Boolean = false,
    /** The device is about to switch Bluetooth off: it does not need the phone. */
    val resting: Boolean = false,
)

/** What the device needs right now. */
data class ViewRequest(
    val lat: Double,
    val lon: Double,
    val radiusNm: Int,
    val refreshSec: Int,
    val wantTraffic: Boolean,
    val followPhone: Boolean,
)

/** The closest of the map's widths: 0 is 600 km across, this is 5 km. */
const val ZOOM_MAX = 7

data class DeviceConfig(
    val brightness: Int = 70,
    val screenTimeoutSec: Int = 0,
    val refreshSec: Int = 8,
    val volume: Int = 60,
    val alertOverhead: Boolean = true,
    val alertEmergency: Boolean = true,
    val phoneAlways: Boolean = true,
    val dimAfterSec: Int = 30,
    val offAfterSec: Int = 0,
    val trails: Int = 0,  // whose path the map draws: 0 the selected aircraft's, 1 a tail for all, 2 radar style
    val runways: Int = 2,  // the runways on the map: 0 none, 1 drawn, 2 with the dotted lines aircraft land along
    val relief: Int = 1,  // the shape of the land, when the card has the relief: 0 not drawn, 1 shaded, 2 the high ground lighter too
    val language: Int = 0,
    val units: Int = 0,
    val filter: Int = 0,
    val zoom: Int = 2,
    val activePlace: Int = 0,
    val timezone: String = "",
    val places: List<Place> = emptyList(),
    val wifiNetworks: List<String> = emptyList(),
)

data class RouteInfo(
    val callsign: String,
    val found: Boolean,
    val from: String = "",
    val to: String = "",
    val fromName: String = "",
    val toName: String = "",
    val airline: String = "",
    /** Where the two airports are: lets the device discard a route the aircraft cannot be flying. */
    val airports: Airports? = null,
) {
    data class Airports(val fromLat: Double, val fromLon: Double, val toLat: Double, val toLon: Double)
}

data class AircraftReport(
    val hex: Int,
    val nonIcao: Boolean = false,
    val lat: Double,
    val lon: Double,
    val altFt: Int = 0,
    val onGround: Boolean = false,
    val gsKt: Double = 0.0,
    val trackDeg: Double? = null,
    val vrateFpm: Int = 0,
    val category: Int = 0,
    val emergency: Int = 0,  // from the transponder code: 1 = 7500, 2 = 7600, 3 = 7700
    val ageSec: Double = 0.0,
    val type: String = "",
    val callsign: String = "",
    val registration: String = "",
)

/** What the phone can ask about the SD card (CardAsk). */
enum class CardAction(val code: Int) {
    INFO(0), CANCEL(1), DELETE(2), FORMAT(3), EJECT(4), MOUNT(5), INSTALL(6),

    /** The device downloads by itself, over its Wi-Fi, what the project's list of files has new. */
    DOWNLOAD(7),
}

/** How a file sent to the card is doing (FileState). */
enum class FileStatus(val code: Int) {
    RECEIVING(0), RESEND(1), DONE(2), BAD_CHECKSUM(3), NO_CARD(4), CARD_FULL(5), WRITE_ERROR(6), BAD_NAME(7),
    CANCELLED(8), BUSY(9), UNKNOWN(10),

    /** A file the device downloads by itself: the list, or the file, did not come. */
    NO_ANSWER(11);

    /** The transfer is over, for good or not. */
    val final: Boolean get() = this != RECEIVING && this != RESEND

    companion object {
        fun of(code: Int): FileStatus = entries.firstOrNull { it.code == code } ?: UNKNOWN
    }
}

data class FileState(
    val name: String,
    val size: Long,
    /** The next byte the device expects. */
    val next: Long,
    /** Bytes already on the card. */
    val written: Long,
    /** How far beyond [written] the phone may send. 0: the device is downloading the file by itself. */
    val window: Long,
    val status: FileStatus,
) {
    /** The device's own download, over its Wi-Fi: nothing for the phone to send. */
    val byDevice: Boolean get() = window == 0L
}

enum class CardState(val code: Int) {
    NONE(0), UNREADABLE(1), READY(2), EJECTED(3);

    companion object {
        fun of(code: Int): CardState = entries.firstOrNull { it.code == code } ?: NONE
    }
}

data class CardFile(val name: String, val size: Long)

/**
 * One of the files the device's firmware takes from the project's list, and the
 * one its card has: [size] 0 when there is none, [crc] null when the device does
 * not know it (the file came by another way).
 */
data class CardData(val name: String, val format: Int, val size: Long, val crc: Long?)

data class CardInfo(
    val state: CardState,
    val sizeMb: Long,
    /** Null when the device does not know. */
    val freeMb: Long?,
    /** Version of the firmware waiting on the card, "" when there is none. */
    val firmware: String,
    val files: List<CardFile>,
    /** The files the firmware downloads; empty from a firmware that does not say. */
    val data: List<CardData> = emptyList(),
)

/** The pictures the device can show with a route alert, in the protocol's order. */
enum class AlertIcon(val code: Int) {
    FLY(0), PLANE(1), HEART(2), STAR(3), HOUSE(4), SUITCASE(5);

    companion object {
        fun of(code: Int): AlertIcon = entries.firstOrNull { it.code == code } ?: FLY
    }
}

/**
 * A route alert: aircraft in flight from or to [from] (a city: [to] empty), or
 * from [from] to [to] (a route). Codes are IATA's; [label] is what the device
 * shows, in capitals.
 */
data class RouteAlertRule(
    val from: String,
    val to: String = "",
    val icon: AlertIcon = AlertIcon.FLY,
    val label: String,
) {
    val isRoute: Boolean get() = to.isNotEmpty()
}

data class RouteAlerts(
    val enabled: Boolean = true,
    val rules: List<RouteAlertRule> = listOf(DEFAULT_ROUTE_ALERT),
)

/** The one the device has until told otherwise: any flight from or to Catania. */
val DEFAULT_ROUTE_ALERT = RouteAlertRule(from = "CTA", icon = AlertIcon.FLY, label = "BZZ")

/** An airport's IATA code: three letters or digits. */
fun iataCode(text: String): Boolean = text.length == 3 && text.all { it in 'A'..'Z' || it in 'a'..'z' || it in '0'..'9' }

/** A character the device's font draws (it shows lowercase as capitals). */
fun alertLabelChar(c: Char): Boolean =
    c in ' '..'~' || c == '\u00B0' || c == '\u00A9' || (c in '\u00C0'..'\u00FE' && c != '\u00D7' && c != '\u00F7')

/** A label the device can show: 1 to 8 characters it can draw, not only spaces. */
fun alertLabel(text: String): Boolean =
    text.length in 1..Proto.ALERT_LABEL_CHARS && text.all(::alertLabelChar) && text.isNotBlank()

sealed interface DeviceMessage {
    data class Status(val status: DeviceStatus) : DeviceMessage
    data class View(val view: ViewRequest) : DeviceMessage
    data class RouteRequest(val callsign: String) : DeviceMessage
    data class Config(val config: DeviceConfig) : DeviceMessage
    data class File(val state: FileState) : DeviceMessage
    data class Card(val info: CardInfo) : DeviceMessage
    data class Alerts(val alerts: RouteAlerts) : DeviceMessage
}

// ---------------------------------------------------------------- helpers ----

private fun buffer(size: Int): ByteBuffer = ByteBuffer.allocate(size).order(ByteOrder.LITTLE_ENDIAN)

private fun e5(degrees: Double): Int = (degrees * 1e5).roundToLong().toInt()

/** Fixed-size text field: UTF-8, cut without splitting a character, zero padded. */
/** [text] in UTF-8, cut to at most [size] bytes without cutting a letter in half. */
internal fun utf8Prefix(text: String, size: Int): ByteArray = textField(text, size).takeWhile { it != 0.toByte() }.toByteArray()

internal fun textField(text: String, size: Int): ByteArray {
    val out = ByteArray(size)
    var used = 0
    var i = 0
    while (i < text.length) {
        val codePoint = text.codePointAt(i)
        val bytes = String(Character.toChars(codePoint)).toByteArray(Charsets.UTF_8)
        if (used + bytes.size > size) break
        bytes.copyInto(out, used)
        used += bytes.size
        i += Character.charCount(codePoint)
    }
    return out
}

private fun readText(data: ByteArray, offset: Int, size: Int): String {
    var end = offset
    while (end < offset + size && data[end] != 0.toByte()) end++
    return String(data, offset, end - offset, Charsets.UTF_8)
}

// --------------------------------------------------------------- packets ----

/** Splits a message into packets of at most [maxPacket] bytes (ATT MTU - 3). */
fun fragment(message: ByteArray, maxPacket: Int): List<ByteArray> {
    val chunk = maxOf(maxPacket, 2) - 1
    val packets = ArrayList<ByteArray>()
    var pos = 0
    do {
        val n = minOf(chunk, message.size - pos)
        var flags = 0
        if (pos == 0) flags = flags or Proto.FIRST
        if (pos + n >= message.size) flags = flags or Proto.LAST
        val packet = ByteArray(n + 1)
        packet[0] = flags.toByte()
        message.copyInto(packet, 1, pos, pos + n)
        packets.add(packet)
        pos += n
    } while (pos < message.size)
    return packets
}

/** Rebuilds messages from packets. A "first" packet always restarts the message. */
class Reassembler {
    private var parts = java.io.ByteArrayOutputStream()
    private var active = false

    fun reset() {
        parts.reset()
        active = false
    }

    /** Returns the complete message when [packet] was its last piece. */
    fun push(packet: ByteArray): ByteArray? {
        if (packet.isEmpty()) return null
        val flags = packet[0].toInt()
        if (flags and Proto.FIRST != 0) {
            parts.reset()
            active = true
        }
        if (!active) return null
        if (parts.size() + packet.size - 1 > Proto.MAX_MESSAGE) {
            reset()
            return null
        }
        parts.write(packet, 1, packet.size - 1)
        if (flags and Proto.LAST == 0) return null
        active = false
        return parts.toByteArray().takeIf { it.isNotEmpty() }
    }
}

// ------------------------------------------------------ phone -> device ----

fun encodeHello(unixTime: Long, tzOffsetMin: Int): ByteArray =
    buffer(8).put(Proto.HELLO.toByte()).put(Proto.VERSION.toByte()).putInt(unixTime.toInt())
        .putShort(tzOffsetMin.toShort()).array()

fun encodeLocation(lat: Double, lon: Double): ByteArray =
    buffer(9).put(Proto.LOCATION.toByte()).putInt(e5(lat)).putInt(e5(lon)).array()

fun encodeConfigGet(): ByteArray = byteArrayOf(Proto.CONFIG_GET.toByte())

/** A file for the SD card: what the device can call it, see the protocol (1-16 plain characters). */
fun plainFileName(name: String): Boolean =
    name.length in 1..Proto.FILE_NAME_FIELD && name[0] != '.' &&
        name.all { it in 'a'..'z' || it in 'A'..'Z' || it in '0'..'9' || it == '.' || it == '-' || it == '_' }

/** [crc] of the whole file, as java.util.zip.CRC32 computes it. */
fun encodeFileBegin(name: String, size: Long, crc: Long): ByteArray =
    buffer(1 + Proto.FILE_NAME_FIELD + 8).put(Proto.FILE_BEGIN.toByte()).put(textField(name, Proto.FILE_NAME_FIELD))
        .putInt(size.toInt()).putInt(crc.toInt()).array()

/** [length] bytes of the file from [offset], taken from [data] at [from]. */
fun encodeFileData(offset: Long, data: ByteArray, from: Int, length: Int): ByteArray =
    buffer(Proto.FILE_DATA_HEADER + length).put(Proto.FILE_DATA.toByte()).putInt(offset.toInt())
        .put(data, from, length).array()

fun encodeCardAsk(action: CardAction, name: String = ""): ByteArray =
    buffer(2 + Proto.FILE_NAME_FIELD).put(Proto.CARD_ASK.toByte()).put(action.code.toByte())
        .put(textField(name, Proto.FILE_NAME_FIELD)).array()

fun encodeRouteAlertsSet(a: RouteAlerts): ByteArray {
    val rules = a.rules.take(Proto.MAX_ROUTE_ALERTS)
    val b = buffer(3 + rules.size * Proto.ROUTE_RULE).put(Proto.ROUTE_ALERTS_SET.toByte())
        .put((if (a.enabled) 1 else 0).toByte()).put(rules.size.toByte())
    for (r in rules) {
        b.put((if (r.isRoute) 1 else 0).toByte()).put(textField(r.from.uppercase(), 4))
            .put(textField(if (r.isRoute) r.to.uppercase() else "", 4)).put(r.icon.code.toByte())
            .put(textField(r.label, Proto.ALERT_LABEL_BYTES))
    }
    return b.array()
}

fun encodeRoute(r: RouteInfo): ByteArray {
    val airports = r.airports.takeIf { r.found }
    val flags = (if (r.found) 1 else 0) or (if (airports != null) 2 else 0)
    return buffer(82).put(Proto.ROUTE.toByte()).put(flags.toByte())
        .put(textField(r.callsign, 8)).put(textField(r.from, 4)).put(textField(r.to, 4))
        .put(textField(r.fromName, 16)).put(textField(r.toName, 16)).put(textField(r.airline, 16))
        .putInt(e5(airports?.fromLat ?: 0.0)).putInt(e5(airports?.fromLon ?: 0.0))
        .putInt(e5(airports?.toLat ?: 0.0)).putInt(e5(airports?.toLon ?: 0.0))
        .array()
}

fun encodeAircraft(a: AircraftReport): ByteArray {
    var field = a.hex and 0xFFFFFF
    if (a.nonIcao) field = field or (1 shl 24)
    if (a.trackDeg != null) field = field or (1 shl 30)
    if (a.onGround) field = field or (1 shl 31)
    val track = ((a.trackDeg ?: 0.0) % 360.0 + 360.0) % 360.0
    return buffer(Proto.AIRCRAFT_RECORD)
        .putInt(field)
        .putInt(e5(a.lat))
        .putInt(e5(a.lon))
        .putShort((a.altFt / 25.0).roundToInt().coerceIn(-32768, 32767).toShort())
        .putShort((a.gsKt * 10).roundToInt().coerceIn(0, 65535).toShort())
        .putShort((track * 100).roundToInt().coerceIn(0, 35999).toShort())
        .putShort(a.vrateFpm.coerceIn(-32768, 32767).toShort())
        .put(a.category.toByte())
        .put((a.ageSec * 10).roundToInt().coerceIn(0, 255).toByte())
        .put(textField(a.type, 4))
        .put(textField(a.callsign, 8))
        .put(textField(a.registration, 9))
        .put(a.emergency.toByte())
        .array()
}

/**
 * The [max] aircraft closest to a point, nearest first. A download for the
 * widest view over busy airspace has more than the device can hold: what is
 * dropped must be the far edge of the picture, not whatever came last.
 */
fun nearestAircraft(
    aircraft: List<AircraftReport>, lat: Double, lon: Double, max: Int = Proto.MAX_AIRCRAFT,
): List<AircraftReport> {
    if (aircraft.size <= max) return aircraft
    // Flat-map distance: only the order matters, and only within a few hundred kilometres.
    val shrink = cos(Math.toRadians(lat.coerceIn(-85.0, 85.0)))
    fun squared(a: AircraftReport): Double {
        var dLon = (a.lon - lon) % 360.0
        if (dLon > 180.0) dLon -= 360.0 else if (dLon < -180.0) dLon += 360.0
        val x = dLon * shrink
        val y = a.lat - lat
        return x * x + y * y
    }
    return aircraft.sortedBy(::squared).take(max)
}

/** One snapshot of the sky as a list of Traffic messages. See [nearestAircraft] for the choice when there are too many. */
fun encodeTraffic(aircraft: List<AircraftReport>): List<ByteArray> {
    val list = aircraft.take(Proto.MAX_AIRCRAFT)
    if (list.isEmpty()) {
        return listOf(byteArrayOf(Proto.TRAFFIC.toByte(), (Proto.FIRST or Proto.LAST).toByte(), 0))
    }
    return list.chunked(Proto.AIRCRAFT_PER_MESSAGE).mapIndexed { index, chunk ->
        var flags = 0
        if (index == 0) flags = flags or Proto.FIRST
        if ((index + 1) * Proto.AIRCRAFT_PER_MESSAGE >= list.size) flags = flags or Proto.LAST
        val out = buffer(3 + chunk.size * Proto.AIRCRAFT_RECORD)
        out.put(Proto.TRAFFIC.toByte()).put(flags.toByte()).put(chunk.size.toByte())
        chunk.forEach { out.put(encodeAircraft(it)) }
        out.array()
    }
}

/** Builds a ConfigSet message. Only what is added gets changed on the device. */
class ConfigWriter {
    private val body = java.io.ByteArrayOutputStream()

    private fun tlv(tag: Int, value: ByteArray = ByteArray(0)) = apply {
        require(value.size <= 255) { "setting too long" }
        body.write(tag)
        body.write(value.size)
        body.write(value)
    }

    fun brightness(percent: Int) = tlv(Tlv.BRIGHTNESS, byteArrayOf(percent.coerceIn(5, 100).toByte()))
    fun screenTimeout(seconds: Int) =
        tlv(Tlv.SCREEN_TIMEOUT, buffer(2).putShort(seconds.coerceIn(0, 65535).toShort()).array())
    fun refresh(seconds: Int) = tlv(Tlv.REFRESH, byteArrayOf(seconds.coerceIn(3, 60).toByte()))
    fun volume(percent: Int) = tlv(Tlv.VOLUME, byteArrayOf(percent.coerceIn(0, 100).toByte()))
    fun alerts(overhead: Boolean, emergency: Boolean) =
        tlv(Tlv.ALERTS, byteArrayOf(((if (overhead) 1 else 0) or (if (emergency) 2 else 0)).toByte()))
    fun phoneAlways(always: Boolean) = tlv(Tlv.PHONE_LINK, byteArrayOf(if (always) 1 else 0))
    fun dimAfter(seconds: Int) =
        tlv(Tlv.DIM_AFTER, buffer(2).putShort(seconds.coerceIn(0, 65535).toShort()).array())
    fun trails(style: Int) = tlv(Tlv.TRAILS, byteArrayOf(style.toByte()))
    fun runways(style: Int) = tlv(Tlv.RUNWAYS, byteArrayOf(style.toByte()))
    fun relief(style: Int) = tlv(Tlv.RELIEF, byteArrayOf(style.toByte()))
    fun offAfter(seconds: Int) =
        tlv(Tlv.OFF_AFTER, buffer(2).putShort(seconds.coerceIn(0, 65535).toShort()).array())
    fun language(value: Int) = tlv(Tlv.LANGUAGE, byteArrayOf(value.toByte()))
    fun units(value: Int) = tlv(Tlv.UNITS, byteArrayOf(value.toByte()))
    fun filter(value: Int) = tlv(Tlv.FILTER, byteArrayOf(value.toByte()))
    fun zoom(value: Int) = tlv(Tlv.ZOOM, byteArrayOf(value.toByte()))
    fun activePlace(index: Int) = tlv(Tlv.ACTIVE_PLACE, byteArrayOf(index.toByte()))
    fun timezone(posix: String) = tlv(Tlv.TIMEZONE, posix.toByteArray(Charsets.US_ASCII).take(39).toByteArray())

    /** Replaces the whole list of places and selects [active]. */
    fun places(places: List<Place>, active: Int) = apply {
        tlv(Tlv.PLACES_CLEAR)
        places.take(Proto.MAX_PLACES).forEach { p ->
            val name = utf8Prefix(p.name, Proto.PLACE_NAME_BYTES)
            tlv(Tlv.PLACE, buffer(8 + name.size).putInt(e5(p.lat)).putInt(e5(p.lon)).put(name).array())
        }
        activePlace(active)
    }

    fun wifiAdd(ssid: String, password: String) = apply {
        val s = ssid.toByteArray(Charsets.UTF_8)
        val p = password.toByteArray(Charsets.UTF_8)
        require(s.size in 1..32 && p.size <= 64) { "network name or password too long" }
        tlv(Tlv.WIFI_ADD, byteArrayOf(s.size.toByte()) + s + p)
    }

    fun wifiRemove(ssid: String) = tlv(Tlv.WIFI_REMOVE, ssid.toByteArray(Charsets.UTF_8))

    fun isEmpty() = body.size() == 0
    fun build(): ByteArray = byteArrayOf(Proto.CONFIG_SET.toByte()) + body.toByteArray()
}

// ------------------------------------------------------ device -> phone ----

fun decodeConfig(data: ByteArray, start: Int = 0): DeviceConfig = applyConfig(DeviceConfig(), data, start)

/**
 * Applies settings in TLV form to [base], the way the device does. Used to read
 * the device's configuration and to show a change at once, before the device
 * confirms it.
 */
fun applyConfig(base: DeviceConfig, data: ByteArray, start: Int = 0): DeviceConfig {
    var config = base
    val places = ArrayList(base.places)
    val wifi = ArrayList(base.wifiNetworks)
    var i = start
    while (i + 2 <= data.size) {
        val tag = data[i].toInt() and 0xFF
        val len = data[i + 1].toInt() and 0xFF
        val at = i + 2
        if (at + len > data.size) break
        val b = ByteBuffer.wrap(data, at, len).order(ByteOrder.LITTLE_ENDIAN)
        when (tag) {
            Tlv.BRIGHTNESS -> if (len >= 1) config = config.copy(brightness = (b.get().toInt() and 0xFF).coerceIn(5, 100))
            Tlv.SCREEN_TIMEOUT -> if (len >= 2) config = config.copy(screenTimeoutSec = b.short.toInt() and 0xFFFF)
            Tlv.REFRESH -> if (len >= 1) config = config.copy(refreshSec = (b.get().toInt() and 0xFF).coerceIn(3, 60))
            Tlv.VOLUME -> if (len >= 1) config = config.copy(volume = (b.get().toInt() and 0xFF).coerceIn(0, 100))
            Tlv.ALERTS -> if (len >= 1) {
                val bits = b.get().toInt()
                config = config.copy(alertOverhead = bits and 1 != 0, alertEmergency = bits and 2 != 0)
            }
            Tlv.PHONE_LINK -> if (len >= 1) config = config.copy(phoneAlways = b.get().toInt() != 0)
            Tlv.DIM_AFTER -> if (len >= 2) config = config.copy(dimAfterSec = b.short.toInt() and 0xFFFF)
            Tlv.OFF_AFTER -> if (len >= 2) config = config.copy(offAfterSec = b.short.toInt() and 0xFFFF)
            Tlv.TRAILS -> if (len >= 1) config = config.copy(trails = b.get().toInt() and 0xFF)
            Tlv.RUNWAYS -> if (len >= 1) config = config.copy(runways = b.get().toInt() and 0xFF)
            Tlv.RELIEF -> if (len >= 1) config = config.copy(relief = b.get().toInt() and 0xFF)
            Tlv.LANGUAGE -> if (len >= 1) config = config.copy(language = b.get().toInt() and 0xFF)
            Tlv.UNITS -> if (len >= 1) config = config.copy(units = b.get().toInt() and 0xFF)
            Tlv.FILTER -> if (len >= 1) config = config.copy(filter = b.get().toInt() and 0xFF)
            Tlv.ZOOM -> if (len >= 1) config = config.copy(zoom = (b.get().toInt() and 0xFF).coerceIn(0, ZOOM_MAX))
            Tlv.ACTIVE_PLACE -> if (len >= 1) config = config.copy(activePlace = b.get().toInt() and 0xFF)
            Tlv.TIMEZONE -> config = config.copy(timezone = String(data, at, len, Charsets.US_ASCII))
            Tlv.PLACES_CLEAR -> places.clear()
            Tlv.PLACE -> if (len >= 9 && places.size < Proto.MAX_PLACES) {
                val lat = b.int / 1e5
                val lon = b.int / 1e5
                places.add(Place(String(data, at + 8, len - 8, Charsets.UTF_8), lat, lon))
            }
            Tlv.WIFI_SSID -> wifi.add(String(data, at, len, Charsets.UTF_8))
            Tlv.WIFI_CLEAR -> wifi.clear()
            Tlv.WIFI_ADD -> if (len >= 2) {
                val ssidLen = data[at].toInt() and 0xFF
                if (ssidLen in 1..minOf(32, len - 1)) {
                    val ssid = String(data, at + 1, ssidLen, Charsets.UTF_8)
                    if (ssid !in wifi && wifi.size < Proto.MAX_WIFI) wifi.add(ssid)
                }
            }
            Tlv.WIFI_REMOVE -> wifi.remove(String(data, at, len, Charsets.UTF_8))
        }
        i = at + len
    }
    return config.copy(places = places, wifiNetworks = wifi)
}

/** Returns null for message types this version does not know. */
fun decodeDeviceMessage(msg: ByteArray): DeviceMessage? {
    if (msg.isEmpty()) return null
    val b = ByteBuffer.wrap(msg).order(ByteOrder.LITTLE_ENDIAN)
    return when (b.get().toInt() and 0xFF) {
        Proto.STATUS -> if (msg.size < 7) null else {
            val battery = msg[5].toInt() and 0xFF
            val flags = msg[6].toInt()
            DeviceMessage.Status(
                DeviceStatus(
                    protocol = msg[1].toInt() and 0xFF,
                    firmware = "${msg[2].toInt() and 0xFF}.${msg[3].toInt() and 0xFF}.${msg[4].toInt() and 0xFF}",
                    batteryPct = battery.takeIf { it <= 100 },
                    wifiUp = flags and 1 != 0,
                    charging = flags and 2 != 0,
                    mapOk = flags and 4 != 0,
                    card = flags and 8 != 0,
                    mapOnCard = flags and 16 != 0,
                    updateWaiting = flags and 32 != 0,
                    speaker = flags and 64 != 0,
                    resting = flags and 128 != 0,
                )
            )
        }
        Proto.VIEW -> if (msg.size < 13) null else {
            val lat = b.int / 1e5
            val lon = b.int / 1e5
            val radius = b.short.toInt() and 0xFFFF
            val refresh = b.get().toInt() and 0xFF
            val flags = b.get().toInt()
            DeviceMessage.View(ViewRequest(lat, lon, radius, refresh, flags and 1 != 0, flags and 2 != 0))
        }
        Proto.ROUTE_REQ -> if (msg.size < 9) null else DeviceMessage.RouteRequest(readText(msg, 1, 8))
        Proto.CONFIG -> DeviceMessage.Config(decodeConfig(msg, 1))
        Proto.FILE_STATE -> if (msg.size < 34) null else {
            fun u32(at: Int) = b.getInt(at).toLong() and 0xFFFF_FFFFL
            DeviceMessage.File(
                FileState(
                    name = readText(msg, 1, Proto.FILE_NAME_FIELD),
                    size = u32(17), next = u32(21), written = u32(25), window = u32(29),
                    status = FileStatus.of(msg[33].toInt() and 0xFF),
                )
            )
        }
        Proto.CARD_INFO -> if (msg.size < 27) null else {
            fun u32(at: Int) = b.getInt(at).toLong() and 0xFFFF_FFFFL
            val fit = (msg.size - 27) / (Proto.FILE_NAME_FIELD + 4)  // a shorter message lists fewer files
            val count = minOf(msg[26].toInt() and 0xFF, fit)
            val files = (0 until count).map {
                val at = 27 + it * (Proto.FILE_NAME_FIELD + 4)
                CardFile(readText(msg, at, Proto.FILE_NAME_FIELD), u32(at + Proto.FILE_NAME_FIELD))
            }
            // After the files the message announced (an older firmware: nothing).
            val dataAt = 27 + (msg[26].toInt() and 0xFF) * (Proto.FILE_NAME_FIELD + 4)
            val data = if (msg.size <= dataAt) emptyList() else {
                val dataCount = minOf(msg[dataAt].toInt() and 0xFF, (msg.size - dataAt - 1) / Proto.CARD_DATA)
                (0 until dataCount).map {
                    val at = dataAt + 1 + it * Proto.CARD_DATA
                    val known = msg[at + Proto.FILE_NAME_FIELD + 10].toInt() and 1 != 0
                    CardData(
                        name = readText(msg, at, Proto.FILE_NAME_FIELD),
                        format = b.getShort(at + Proto.FILE_NAME_FIELD).toInt() and 0xFFFF,
                        size = u32(at + Proto.FILE_NAME_FIELD + 2),
                        crc = u32(at + Proto.FILE_NAME_FIELD + 6).takeIf { known },
                    )
                }
            }
            DeviceMessage.Card(
                CardInfo(
                    state = CardState.of(msg[1].toInt() and 0xFF),
                    sizeMb = u32(2),
                    freeMb = u32(6).takeIf { it != 0xFFFF_FFFFL },
                    firmware = readText(msg, 10, Proto.FILE_NAME_FIELD),
                    files = files,
                    data = data,
                )
            )
        }
        Proto.ROUTE_ALERTS -> if (msg.size < 3) null else {
            val count = minOf(msg[2].toInt() and 0xFF, (msg.size - 3) / Proto.ROUTE_RULE, Proto.MAX_ROUTE_ALERTS)
            val rules = (0 until count).mapNotNull {
                val at = 3 + it * Proto.ROUTE_RULE
                val route = msg[at].toInt() == 1
                val from = readText(msg, at + 1, 3)
                val to = if (route) readText(msg, at + 5, 3) else ""
                RouteAlertRule(
                    from = from,
                    to = to,
                    icon = AlertIcon.of(msg[at + 9].toInt() and 0xFF),
                    label = readText(msg, at + 10, Proto.ALERT_LABEL_BYTES),
                ).takeIf { iataCode(from) && (!route || iataCode(to)) }
            }
            DeviceMessage.Alerts(RouteAlerts(enabled = msg[1].toInt() and 1 != 0, rules = rules))
        }
        else -> null
    }
}
