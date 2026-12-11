// The Device tab: where the device looks, the networks it joins, what its map
// and display show, and how it spares the battery.
package app.pocketradar.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringArrayResource
import androidx.compose.ui.res.stringResource
import app.pocketradar.R
import app.pocketradar.ble.DeviceConfig
import app.pocketradar.ble.Place
import app.pocketradar.ble.Proto
import app.pocketradar.data.CardAsset
import app.pocketradar.gateway.GatewayService
import app.pocketradar.gateway.Radar
import app.pocketradar.gateway.RadarState
import java.util.Locale

@Composable
internal fun DevicePage(state: RadarState, config: DeviceConfig, padding: PaddingValues) {
    // The card has the relief when the device, asked about its files, says one of that name is there.
    val hasRelief = state.card?.data?.any { it.name == CardAsset.RELIEF.fileName && it.size > 0 } == true
    Page(padding) {
        item { PlacesCard(config, state.locationNeeded) }
        item { WifiCard(config, state.status?.wifiUp == true) }
        item { MapCard(config, hasRelief) }
        item { DisplayCard(config) }
        item { BatteryCard(config) }
    }
}

// ----------------------------------------------------------------- places ----

@Composable
internal fun PlacesCard(config: DeviceConfig, locationNeeded: Boolean) {
    val context = LocalContext.current
    var adding by rememberSaveable { mutableStateOf(false) }
    var renaming by rememberSaveable { mutableIntStateOf(-1) }  // the place whose name is being changed
    val locationPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        if (Permissions.hasLocation(context)) GatewayService.start(context)  // lets the bridge read the position
    }
    val following = config.activePlace == Proto.FOLLOW_PHONE

    Section(R.string.places_title, R.string.places_explain) {
        config.places.forEachIndexed { index, place ->
            ChoiceRow(
                selected = !following && config.activePlace == index,
                title = place.name,
                subtitle = String.format(Locale.US, "%.3f, %.3f", place.lat, place.lon),
                subtitleIsData = true,
                onSelect = { Radar.configure { activePlace(index) } },
                onRename = { renaming = index },
                onDelete = if (config.places.size > 1) {
                    {
                        val remaining = config.places.filterIndexed { i, _ -> i != index }
                        val active = when {
                            following -> Proto.FOLLOW_PHONE
                            config.activePlace > index -> config.activePlace - 1
                            config.activePlace == index -> 0
                            else -> config.activePlace
                        }
                        Radar.configure { places(remaining, active) }
                    }
                } else null,
            )
        }
        ChoiceRow(
            selected = following,
            title = stringResource(R.string.places_follow),
            subtitle = stringResource(R.string.places_follow_explain),
            onSelect = {
                Radar.configure { activePlace(Proto.FOLLOW_PHONE) }
                if (!Permissions.hasLocation(context)) locationPermission.launch(Permissions.location)
            },
        )
        if (following && locationNeeded) {
            Notice(stringResource(R.string.places_location_needed))
            FilledTonalButton(onClick = { locationPermission.launch(Permissions.location) }) {
                Text(stringResource(R.string.permission_grant))
            }
        }
        if (config.places.size < Proto.MAX_PLACES) {
            TextButton(onClick = { adding = true }) { Text(stringResource(R.string.places_add)) }
        }
    }

    if (adding) {
        AddPlaceDialog(
            taken = config.places.map { it.name },
            onDismiss = { adding = false },
            onAdd = { place: Place ->
                adding = false
                Radar.configure { places(config.places + place, config.places.size) }
            },
        )
    }
    config.places.getOrNull(renaming)?.let { place ->
        RenamePlaceDialog(
            current = place.name,
            taken = config.places.filterIndexed { i, _ -> i != renaming }.map { it.name },
            onDismiss = { renaming = -1 },
            onRename = { name ->
                val renamed = config.places.mapIndexed { i, p -> if (i == renaming) p.copy(name = name) else p }
                renaming = -1
                Radar.configure { places(renamed, config.activePlace) }
            },
        )
    }
}

// ------------------------------------------------------------------ wi-fi ----

@Composable
private fun WifiCard(config: DeviceConfig, wifiUp: Boolean) {
    var adding by rememberSaveable { mutableStateOf(false) }
    Section(R.string.wifi_title, R.string.wifi_explain) {
        if (config.wifiNetworks.isEmpty()) {
            Text(
                stringResource(R.string.wifi_none),
                style = MaterialTheme.typography.bodyMedium,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        config.wifiNetworks.forEach { ssid ->
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                Text(ssid, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
                IconButton(onClick = { Radar.configure { wifiRemove(ssid) } }) {
                    Icon(
                        painterResource(R.drawable.ic_delete), stringResource(R.string.delete),
                        tint = MaterialTheme.colorScheme.error,
                    )
                }
            }
        }
        if (config.wifiNetworks.isNotEmpty()) {
            Text(
                stringResource(if (wifiUp) R.string.wifi_up else R.string.wifi_down),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        if (config.wifiNetworks.size < Proto.MAX_WIFI) {
            TextButton(onClick = { adding = true }) { Text(stringResource(R.string.wifi_add)) }
        }
    }
    if (adding) {
        AddWifiDialog(
            onDismiss = { adding = false },
            onAdd = { ssid, password ->
                adding = false
                Radar.configure { wifiAdd(ssid, password) }
            },
        )
    }
}

// ---------------------------------------------------------------- display ----

// As the device's own menu offers them, and in the order of R.array.dim_options, timeout_options and off_options.
private val dimSeconds = listOf(30, 60, 120, 300, 0)
private val timeoutSeconds = listOf(60, 120, 300, 600, 1200, 0)
private val offSeconds = listOf(300, 600, 900, 1200, 1800, 0)

// One thing after another, or there is no point in the earlier: the light is lowered, then the
// display rests, then the device switches itself off. The later one is as chosen; the earlier
// ones can be set only to the times that come first. The device holds to the same rule.

/** The times of [steps] that come before [limitSec] (0: nothing to come before), as indices; "never" always does. */
private fun choicesBefore(steps: List<Int>, limitSec: Int): List<Int> =
    steps.indices.filter { steps[it] == 0 || limitSec == 0 || steps[it] < limitSec }

/** [sec] if it comes before [limitSec], else the longest of [steps] that does, or never. */
private fun timeBefore(steps: List<Int>, limitSec: Int, sec: Int): Int =
    if (sec == 0 || limitSec == 0 || sec < limitSec) sec else steps.filter { it in 1 until limitSec }.maxOrNull() ?: 0

/** What the lowered light must come before: the display's rest, or without one the switching off. */
internal fun dimLimit(timeoutSec: Int, offSec: Int): Int = if (timeoutSec != 0) timeoutSec else offSec

internal fun dimChoices(limitSec: Int): List<Int> = choicesBefore(dimSeconds, limitSec)
internal fun dimBefore(limitSec: Int, dimSec: Int): Int = timeBefore(dimSeconds, limitSec, dimSec)
internal fun sleepChoices(offSec: Int): List<Int> = choicesBefore(timeoutSeconds, offSec)
internal fun sleepBefore(offSec: Int, timeoutSec: Int): Int = timeBefore(timeoutSeconds, offSec, timeoutSec)

@Composable
internal fun DisplayCard(config: DeviceConfig) {
    Section(R.string.display_title, null) {
        SliderRow(
            label = stringResource(R.string.display_brightness),
            value = config.brightness,
            range = 5..100,
            valueText = { "$it%" },
            onChange = { Radar.configure { brightness(it) } },
        )
        // Every time is listed; the ones that would not come before what follows are greyed out.
        val dims = dimChoices(dimLimit(config.screenTimeoutSec, config.offAfterSec))
        MenuRow(
            label = stringResource(R.string.display_dim),
            options = stringArrayResource(R.array.dim_options).toList(),
            selected = dimSeconds.indexOf(config.dimAfterSec).coerceAtLeast(0),
            onSelect = { Radar.configure { dimAfter(dimSeconds[it]) } },
            enabled = { it in dims },
        )
        val sleeps = sleepChoices(config.offAfterSec)
        MenuRow(
            label = stringResource(R.string.display_timeout),
            options = stringArrayResource(R.array.timeout_options).toList(),
            selected = timeoutSeconds.indexOf(config.screenTimeoutSec).coerceAtLeast(0),
            onSelect = {
                // The light gives way at once, as it will on the device.
                val timeout = timeoutSeconds[it]
                val dim = dimBefore(dimLimit(timeout, config.offAfterSec), config.dimAfterSec)
                Radar.configure {
                    screenTimeout(timeout)
                    if (dim != config.dimAfterSec) dimAfter(dim)
                }
            },
            enabled = { it in sleeps },
        )
        MenuRow(
            label = stringResource(R.string.display_off),
            options = stringArrayResource(R.array.off_options).toList(),
            // A time that is not in the list (set from the console) shows as the first, as in the rows above.
            selected = offSeconds.indexOf(config.offAfterSec).coerceAtLeast(0),
            onSelect = {
                // ... and so do the display's rest and the light.
                val off = offSeconds[it]
                val timeout = sleepBefore(off, config.screenTimeoutSec)
                val dim = dimBefore(dimLimit(timeout, off), config.dimAfterSec)
                Radar.configure {
                    offAfter(off)
                    if (timeout != config.screenTimeoutSec) screenTimeout(timeout)
                    if (dim != config.dimAfterSec) dimAfter(dim)
                }
            },
        )
        MenuRow(
            label = stringResource(R.string.display_units),
            options = stringArrayResource(R.array.units_options).toList(),
            selected = config.units,
            onSelect = { Radar.configure { units(it) } },
        )
        MenuRow(
            label = stringResource(R.string.display_language),
            options = stringArrayResource(R.array.language_options).toList(),
            selected = config.language,
            onSelect = { Radar.configure { language(it) } },
        )
        SliderRow(
            label = stringResource(R.string.display_refresh),
            value = config.refreshSec,
            range = 3..30,
            valueText = { pluralStringResource(R.plurals.display_refresh_value, it, it) },
            onChange = { Radar.configure { refresh(it) } },
        )
    }
}

// -------------------------------------------------------------------- map ----

/**
 * What the device's map shows: on the device, the menu's "Map" row, with the map itself in sight.
 * The shape of the land is there to choose only when the card has the relief ([hasRelief]), as on the device.
 */
@Composable
internal fun MapCard(config: DeviceConfig, hasRelief: Boolean) {
    Section(R.string.map_title, null) {
        MenuRow(
            label = stringResource(R.string.display_zoom),
            options = stringArrayResource(R.array.zoom_options).toList(),
            selected = config.zoom,
            onSelect = { Radar.configure { zoom(it) } },
        )
        MenuRow(
            label = stringResource(R.string.display_filter),
            options = stringArrayResource(R.array.filter_options).toList(),
            selected = config.filter,
            onSelect = { Radar.configure { filter(it) } },
        )
        // Where an aircraft has been and where it is going: the selected one's always, the others' as chosen here.
        MenuRow(
            label = stringResource(R.string.display_trails),
            options = stringArrayResource(R.array.trails_options).toList(),
            selected = config.trails,
            onSelect = { Radar.configure { trails(it) } },
        )
        MenuRow(
            label = stringResource(R.string.display_runways),
            options = stringArrayResource(R.array.runways_options).toList(),
            // A value this app does not know shows as the device takes it: the last.
            selected = config.runways.takeIf { it in 0..2 } ?: 2,
            onSelect = { Radar.configure { runways(it) } },
        )
        if (hasRelief) {
            MenuRow(
                label = stringResource(R.string.display_relief),
                options = stringArrayResource(R.array.relief_options).toList(),
                // A value this app does not know shows as the device takes it: shaded.
                selected = config.relief.takeIf { it in 0..2 } ?: 1,
                onSelect = { Radar.configure { relief(it) } },
            )
        }
    }
}

// ---------------------------------------------------------------- battery ----

@Composable
internal fun BatteryCard(config: DeviceConfig) {
    Section(R.string.saving_title, R.string.saving_explain) {
        SwitchRow(
            label = stringResource(R.string.saving_phone_always),
            checked = config.phoneAlways,
            onChange = { Radar.configure { phoneAlways(it) } },
        )
    }
}
