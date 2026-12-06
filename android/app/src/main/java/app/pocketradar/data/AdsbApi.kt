// Aircraft positions from the open ADS-B networks and routes from adsbdb:
// the same services the device uses by itself when it has Wi-Fi.
package app.pocketradar.data

import app.pocketradar.ble.AircraftReport
import app.pocketradar.ble.RouteInfo
import org.json.JSONObject
import java.net.HttpURLConnection
import java.net.URL
import java.util.Locale

object AdsbApi {
    private const val USER_AGENT = "pocket-radar-android/0.1"
    private const val MAX_RADIUS_NM = 250
    private const val FAILURES_BEFORE_SWITCH = 3

    // Both speak the same format. To add a provider, add a line.
    private val providers = listOf(
        "https://api.adsb.lol/v2/point/%.4f/%.4f/%d",
        "https://opendata.adsb.fi/api/v3/lat/%.4f/lon/%.4f/dist/%d",
    )
    private var provider = 0
    private var failures = 0

    private class HttpResult(val status: Int, val body: String)

    private fun get(url: String): HttpResult? = try {
        val c = URL(url).openConnection() as HttpURLConnection
        try {
            c.connectTimeout = 8000
            c.readTimeout = 10000
            c.setRequestProperty("User-Agent", USER_AGENT)
            c.setRequestProperty("Accept", "application/json")
            val status = c.responseCode
            val stream = if (status in 200..299) c.inputStream else c.errorStream
            HttpResult(status, stream?.bufferedReader()?.use { it.readText() } ?: "")
        } finally {
            c.disconnect()
        }
    } catch (e: Exception) {
        null  // no network, timeout, TLS trouble: the caller retries later
    }

    /** Aircraft around a point, or null when the answer could not be obtained. */
    @Synchronized
    fun fetchAircraft(lat: Double, lon: Double, radiusNm: Int): List<AircraftReport>? {
        val url = String.format(Locale.US, providers[provider], lat, lon, radiusNm.coerceIn(1, MAX_RADIUS_NM))
        val result = get(url)?.takeIf { it.status == 200 }?.let { runCatching { parseAircraft(it.body) }.getOrNull() }
        if (result != null) {
            failures = 0
        } else if (++failures >= FAILURES_BEFORE_SWITCH) {
            failures = 0
            provider = (provider + 1) % providers.size
        }
        return result
    }

    /**
     * Throws when the text is not a list of aircraft: an error object answered
     * with status 200 must count as a failed download, not as an empty sky
     * (the device would show nothing and the other provider would never be tried).
     */
    fun parseAircraft(json: String): List<AircraftReport> {
        val root = JSONObject(json)
        // The same two names the device accepts when it downloads by itself.
        val key = listOf("ac", "aircraft").firstOrNull { root.has(it) }
            ?: throw IllegalArgumentException("no aircraft list in the answer")
        if (root.isNull(key)) return emptyList()  // nobody around
        val list = root.getJSONArray(key)
        val out = ArrayList<AircraftReport>(list.length())
        for (i in 0 until list.length()) {
            val ac = list.optJSONObject(i) ?: continue
            if (!ac.has("lat") || !ac.has("lon")) continue
            val hexText = ac.optString("hex")
            val hex = hexText.trimStart('~').toIntOrNull(16) ?: continue
            val altitude = ac.opt("alt_baro") ?: ac.opt("alt_geom")
            val onGround = altitude == "ground"
            val track = when {
                ac.has("track") -> ac.optDouble("track")
                ac.has("true_heading") -> ac.optDouble("true_heading")
                else -> Double.NaN
            }
            val rate = if (ac.has("baro_rate")) ac.optDouble("baro_rate", 0.0) else ac.optDouble("geom_rate", 0.0)
            out.add(
                AircraftReport(
                    hex = hex and 0xFFFFFF,
                    nonIcao = hexText.startsWith("~"),
                    lat = ac.optDouble("lat"),
                    lon = ac.optDouble("lon"),
                    altFt = if (altitude is Number) Math.round(altitude.toDouble()).toInt() else 0,
                    onGround = onGround,
                    gsKt = ac.optDouble("gs", 0.0),
                    trackDeg = track.takeIf { !it.isNaN() },
                    vrateFpm = Math.round(rate).toInt(),
                    category = ac.optString("category").toIntOrNull(16) ?: 0,
                    emergency = when (ac.optString("squawk")) {
                        "7500" -> 1
                        "7600" -> 2
                        "7700" -> 3
                        else -> 0
                    },
                    ageSec = ac.optDouble("seen_pos", 0.0),
                    type = ac.optString("t"),
                    callsign = ac.optString("flight").trim(),
                    registration = ac.optString("r"),
                )
            )
        }
        return out
    }

    /**
     * Route of a flight. A callsign the service does not know is an answer too
     * (found = false); null means the question could not be asked.
     */
    fun fetchRoute(callsign: String): RouteInfo? {
        if (callsign.isEmpty() || !callsign.all { it.isLetterOrDigit() }) return RouteInfo(callsign, found = false)
        val result = get("https://api.adsbdb.com/v0/callsign/$callsign") ?: return null
        return when (result.status) {
            200 -> runCatching { parseRoute(callsign, result.body) }.getOrNull()
            404 -> RouteInfo(callsign, found = false)
            else -> null
        }
    }

    fun parseRoute(callsign: String, json: String): RouteInfo {
        val route = JSONObject(json).optJSONObject("response")?.optJSONObject("flightroute")
        val origin = route?.optJSONObject("origin")
        val destination = route?.optJSONObject("destination")
        val from = origin?.optString("iata_code").orEmpty()
        val to = destination?.optString("iata_code").orEmpty()
        if (from.isEmpty() || to.isEmpty()) return RouteInfo(callsign, found = false)
        val coordinates = listOf(
            origin?.optDouble("latitude"), origin?.optDouble("longitude"),
            destination?.optDouble("latitude"), destination?.optDouble("longitude"),
        )
        val airports = if (coordinates.all { it != null && !it.isNaN() }) {
            RouteInfo.Airports(coordinates[0]!!, coordinates[1]!!, coordinates[2]!!, coordinates[3]!!)
        } else {
            null
        }
        return RouteInfo(
            callsign = callsign,
            found = true,
            from = from,
            to = to,
            fromName = origin?.optString("municipality").orEmpty(),
            toName = destination?.optString("municipality").orEmpty(),
            airline = route?.optJSONObject("airline")?.optString("name").orEmpty(),
            airports = airports,
        )
    }
}
