// Which of the open aircraft services to ask: the same rules as the device
// (firmware/components/core/include/pr/providers.h).
//
// The services are listed in order of preference, and the one asked is always
// the first that is not resting. A service rests for as long as it asks when it
// answers 429 "too many requests" (adsb.lol gives 500 requests a day to an
// address without a key), a quarter of an hour when it does not say, never more
// than a day; and for a minute after three failures in a row. While every
// service rests, nobody is asked.
package app.pocketradar.data

class ProviderChoice(count: Int) {
    val count = count.coerceIn(1, MAX)
    private val failures = IntArray(this.count)
    private val restUntilMs = LongArray(this.count)

    /** The service to ask now, or -1 while they all rest. */
    fun pick(nowMs: Long): Int = (0 until count).firstOrNull { nowMs >= restUntilMs[it] } ?: -1

    /**
     * How the request to service [i] went. [status]: the HTTP status, 0 when the
     * service could not be reached; [understood]: a list of aircraft came back;
     * [waitSec]: how long the service asked us to stay away (0: not said).
     */
    fun report(i: Int, status: Int, understood: Boolean, waitSec: Long, nowMs: Long) {
        if (i !in 0 until count) return
        when {
            status == 200 && understood -> failures[i] = 0
            status == 429 -> {
                failures[i] = 0
                val s = (if (waitSec > 0) waitSec else REST_WHEN_NOT_SAID_SEC).coerceIn(REST_MIN_SEC, REST_MAX_SEC)
                restUntilMs[i] = nowMs + s * 1000
            }
            ++failures[i] >= FAILURES_BEFORE_REST -> {
                failures[i] = 0
                restUntilMs[i] = nowMs + REST_AFTER_FAILURES_SEC * 1000
            }
        }
    }

    /** Seconds service [i] still rests; 0 when it can be asked. */
    fun restingSec(i: Int, nowMs: Long): Long =
        if (i !in 0 until count || nowMs >= restUntilMs[i]) 0 else (restUntilMs[i] - nowMs + 999) / 1000

    companion object {
        const val MAX = 4
        const val FAILURES_BEFORE_REST = 3
        const val REST_AFTER_FAILURES_SEC = 60L
        const val REST_WHEN_NOT_SAID_SEC = 15 * 60L
        const val REST_MIN_SEC = 10L
        const val REST_MAX_SEC = 24 * 3600L
        private const val SURELY_A_DATE = 1_000_000_000L  // September 2001, in Unix seconds

        /**
         * The seconds to wait that an answer carries: "Retry-After: <seconds>", or
         * else "X-RateLimit-Reset: <seconds>". A value that can only be a date in
         * Unix time becomes the seconds from [nowUnix]. 0 when nothing usable was
         * said; an HTTP date in Retry-After is not read.
         */
        fun waitFromHeaders(retryAfter: String?, rateLimitReset: String?, nowUnix: Long): Long {
            fun seconds(text: String?): Long {
                val t = text?.trim() ?: return 0
                val digits = t.takeWhile { it.isDigit() }
                if (digits.isEmpty() || digits.length > 10) return 0
                val rest = t.substring(digits.length).trimStart()
                if (rest.isNotEmpty() && rest[0] != ',' && rest[0] != ';') return 0
                val v = digits.toLong()
                if (v > 0xFFFF_FFFFL) return 0
                if (v >= SURELY_A_DATE) return if (nowUnix >= SURELY_A_DATE && v > nowUnix) v - nowUnix else 0
                return v
            }
            return seconds(retryAfter).takeIf { it > 0 } ?: seconds(rateLimitReset)
        }
    }
}
