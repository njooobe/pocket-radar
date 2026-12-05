// The device keeps time with a POSIX TZ string (the kind "CET-1CEST,M3.5.0,M10.5.0/3"),
// which carries the daylight saving rules, so its clock stays right for years
// without the phone. This file builds that string from the phone's time zone.
package app.pocketradar.data

import java.time.DayOfWeek
import java.time.Instant
import java.time.ZoneId
import java.time.ZoneOffset
import java.time.format.TextStyle
import java.time.zone.ZoneOffsetTransitionRule
import java.util.Locale
import java.util.TimeZone
import kotlin.math.abs

object PosixTimeZone {
    fun of(zone: ZoneId, now: Instant = Instant.now()): String {
        val rules = zone.rules
        val transitions = rules.transitionRules
        val tz = TimeZone.getTimeZone(zone)
        if (transitions.size == 2) {
            val toDst = transitions.first { it.offsetAfter.totalSeconds > it.offsetBefore.totalSeconds }
            val toStd = transitions.first { it !== toDst }
            val start = rule(toDst)
            val end = rule(toStd)
            if (start != null && end != null) {
                return name(tz, false, "STD") + offset(toStd.offsetAfter) +
                    name(tz, true, "DST") + offset(toDst.offsetAfter).takeIf { dstIsNotOneHour(toDst) }.orEmpty() +
                    ",$start,$end"
            }
        }
        // No daylight saving (or rules POSIX cannot express): the current offset, fixed.
        val current = rules.getOffset(now)
        return name(tz, rules.isDaylightSavings(now), "UTC") + offset(current)
    }

    private fun dstIsNotOneHour(toDst: ZoneOffsetTransitionRule) =
        toDst.offsetAfter.totalSeconds - toDst.offsetBefore.totalSeconds != 3600

    /** Zone abbreviation if it is plain letters, as POSIX requires; otherwise [fallback]. */
    private fun name(tz: TimeZone, daylight: Boolean, fallback: String): String {
        val short = tz.getDisplayName(daylight, TimeZone.SHORT, Locale.US)
        return if (short.length in 3..6 && short.all { it in 'A'..'Z' || it in 'a'..'z' }) short else fallback
    }

    /** POSIX offsets count westward: UTC+1 is "-1". */
    private fun offset(o: ZoneOffset): String {
        val seconds = -o.totalSeconds
        val sign = if (seconds < 0) "-" else ""
        val hours = abs(seconds) / 3600
        val minutes = abs(seconds) % 3600 / 60
        return if (minutes == 0) "$sign$hours" else "$sign$hours:%02d".format(Locale.US, minutes)
    }

    /** "M3.5.0/2": month, week (5 = last), weekday (0 = Sunday), local time. Null if not expressible. */
    private fun rule(r: ZoneOffsetTransitionRule): String? {
        val dayOfWeek = r.dayOfWeek ?: return null
        val indicator = r.dayOfMonthIndicator
        // Java stores "last Sunday of March" as "first Sunday on or after the 25th".
        val week = when {
            indicator < 0 || indicator + 6 >= r.month.maxLength() -> 5  // reaches the end of the month: the last one
            else -> (indicator - 1) / 7 + 1                              // "on or after the 8th" -> second
        }
        // The rule's time may be in UTC or standard time; POSIX wants the wall clock before the change.
        var seconds = r.localTime.toSecondOfDay() + if (r.isMidnightEndOfDay) 86400 else 0
        seconds += when (r.timeDefinition) {
            ZoneOffsetTransitionRule.TimeDefinition.UTC -> r.offsetBefore.totalSeconds
            ZoneOffsetTransitionRule.TimeDefinition.STANDARD -> r.offsetBefore.totalSeconds - r.standardOffset.totalSeconds
            else -> 0
        }
        if (seconds < 0 || seconds > 24 * 3600) return null
        val day = if (dayOfWeek == DayOfWeek.SUNDAY) 0 else dayOfWeek.value
        val base = "M${r.month.value}.$week.$day"
        val hours = seconds / 3600
        val minutes = seconds % 3600 / 60
        return when {
            hours == 2 && minutes == 0 -> base  // the POSIX default
            minutes == 0 -> "$base/$hours"
            else -> "$base/$hours:%02d".format(Locale.US, minutes)
        }
    }

    /** Short human label for the settings screen, e.g. "Europe/Rome". */
    fun label(zone: ZoneId): String = zone.getDisplayName(TextStyle.NARROW, Locale.getDefault()).ifEmpty { zone.id }
}
