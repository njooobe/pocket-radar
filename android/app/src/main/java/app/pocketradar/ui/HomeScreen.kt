// Main screen: the state of the device and everything that can be configured.
// The device is the single source of truth: a change is sent to it, and the
// screen updates when the device answers with its new configuration.
package app.pocketradar.ui

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import android.provider.Settings
import android.text.format.Formatter
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.ElevatedCard
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.RadioButton
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Slider
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.TopAppBar
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringArrayResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.unit.dp
import app.pocketradar.R
import app.pocketradar.ble.AlertIcon
import app.pocketradar.ble.CardAction
import app.pocketradar.ble.CardInfo
import app.pocketradar.ble.CardState
import app.pocketradar.ble.DeviceConfig
import app.pocketradar.ble.FileStatus
import app.pocketradar.ble.Place
import app.pocketradar.ble.Proto
import app.pocketradar.ble.RouteAlertRule
import app.pocketradar.ble.RouteAlerts
import app.pocketradar.data.CardAsset
import app.pocketradar.data.CardAssetInfo
import app.pocketradar.data.CardFiles
import app.pocketradar.data.DataList
import app.pocketradar.data.DataEntry
import app.pocketradar.gateway.CardStage
import app.pocketradar.gateway.CardTransfer
import app.pocketradar.gateway.GatewayService
import app.pocketradar.gateway.Link
import app.pocketradar.gateway.Radar
import app.pocketradar.gateway.RadarState
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext
import java.util.Locale
import kotlin.math.roundToInt

@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun HomeScreen(state: RadarState) {
    val context = LocalContext.current
    // "Saveable" here and for the other dialogs: turning the phone must not close them.
    var confirmForget by rememberSaveable { mutableStateOf(false) }
    // What this build of the app can put on the card (read once, away from the main thread).
    val cardFiles by produceState(emptyList<CardAssetInfo>()) {
        value = withContext(Dispatchers.IO) { CardFiles.available(context) }
    }
    val bridgePermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        GatewayService.start(context)  // still refused: this only makes the card say what is missing
    }

    Scaffold(topBar = { TopAppBar(title = { Text(stringResource(R.string.app_name)) }) }) { padding ->
        LazyColumn(
            contentPadding = PaddingValues(
                start = 16.dp, end = 16.dp, top = padding.calculateTopPadding() + 8.dp,
                bottom = padding.calculateBottomPadding() + 24.dp,
            ),
            verticalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            item { StatusCard(state) }
            val config = state.config
            if (config != null && state.link == Link.Connected) {
                item { PlacesCard(config, state.locationNeeded) }
                item { WifiCard(config, state.status?.wifiUp == true) }
                // The card has the relief when the device, asked about its files, says one of that name is there.
                val hasRelief = state.card?.data?.any { it.name == CardAsset.RELIEF.fileName && it.size > 0 } == true
                item { MapCard(config, hasRelief) }
                item { DisplayCard(config) }
                item { SoundCard(config) }
                state.routeAlerts?.let { alerts -> item { RouteAlertsCard(alerts) } }
                item { BatteryCard(config) }
                state.card?.let { card ->
                    item {
                        CardSection(
                            card, state.cardTransfer, cardFiles, state.status?.firmware,
                            deviceWifi = state.status?.wifiUp == true,
                            dataList = state.dataList, dataListFailed = state.dataListFailed,
                        )
                    }
                }
            } else {
                item {
                    Text(
                        stringResource(R.string.settings_when_connected),
                        style = MaterialTheme.typography.bodyMedium,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                        modifier = Modifier.padding(horizontal = 4.dp),
                    )
                }
            }
            item {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    if (state.link == Link.Stopped) {
                        OutlinedButton(onClick = {
                            // The permission can be gone: revoked in the settings, or taken back
                            // by the system after months without opening the app.
                            if (Permissions.hasBluetooth(context)) GatewayService.start(context)
                            else bridgePermission.launch(Permissions.bluetooth)
                        }) {
                            Text(stringResource(R.string.bridge_start))
                        }
                    } else {
                        OutlinedButton(onClick = { GatewayService.stop(context) }) {
                            Text(stringResource(R.string.bridge_stop))
                        }
                    }
                    TextButton(onClick = { confirmForget = true }) { Text(stringResource(R.string.forget_device)) }
                }
            }
            // Whose data the device and this app show: their licenses ask that it be said.
            item { Explain(stringResource(R.string.credits)) }
        }
    }

    if (confirmForget) {
        AlertDialog(
            onDismissRequest = { confirmForget = false },
            title = { Text(stringResource(R.string.forget_device)) },
            text = { Text(stringResource(R.string.forget_explain)) },
            confirmButton = {
                TextButton(onClick = {
                    confirmForget = false
                    GatewayService.stop(context)
                    removeBond(context, state.deviceAddress)
                    Radar.forgetDevice(context)
                }) { Text(stringResource(R.string.forget_confirm)) }
            },
            dismissButton = { TextButton(onClick = { confirmForget = false }) { Text(stringResource(R.string.cancel)) } },
        )
    }
}

/**
 * Removes the system pairing, so that the next connection asks for the code again.
 * False when the system would not do it: the user then has to, in the Bluetooth settings.
 */
@SuppressLint("MissingPermission")  // checked first thing
internal fun removeBond(context: Context, address: String?): Boolean {
    if (address == null || !Permissions.hasBluetooth(context)) return false
    return runCatching {
        val device = context.getSystemService(BluetoothManager::class.java).adapter.getRemoteDevice(address)
        if (device.bondState == BluetoothDevice.BOND_NONE) return true  // nothing to remove
        // Not in the public API, and a phone may refuse the call: hence the answer is checked.
        device.javaClass.getMethod("removeBond").invoke(device) == true
    }.getOrDefault(false)
}

private fun openBluetoothSettings(context: Context) {
    runCatching { context.startActivity(Intent(Settings.ACTION_BLUETOOTH_SETTINGS)) }
}

// ----------------------------------------------------------------- status ----

@Composable
private fun StatusCard(state: RadarState) {
    val context = LocalContext.current
    val enableBluetooth = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) {}
    val permissions = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        if (Permissions.hasBluetooth(context)) GatewayService.reconnect(context)
    }
    var unpairByHand by rememberSaveable { mutableStateOf(false) }
    val (label, busy) = when (state.link) {
        Link.Connected -> R.string.link_connected to false
        Link.Searching -> R.string.link_searching to true
        Link.Resting -> R.string.link_resting to false
        Link.Pairing -> R.string.link_pairing to true
        Link.PairingFailed -> R.string.link_pairing_failed to false
        Link.Unrecognised -> R.string.link_unrecognised to false
        Link.BluetoothOff -> R.string.link_bluetooth_off to false
        Link.NoPermission -> R.string.link_no_permission to false
        Link.Stopped -> R.string.link_stopped to false
    }
    ElevatedCard(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Row(verticalAlignment = Alignment.CenterVertically) {
                if (busy) {
                    CircularProgressIndicator(Modifier.size(18.dp), strokeWidth = 2.dp)
                } else {
                    val dot = if (state.link == Link.Connected) Color(0xFF3DBE7B) else MaterialTheme.colorScheme.outline
                    Surface(Modifier.size(12.dp), shape = CircleShape, color = dot) {}
                }
                Spacer(Modifier.width(12.dp))
                Column {
                    Text(stringResource(label), style = MaterialTheme.typography.titleMedium)
                    Text(
                        state.deviceName ?: stringResource(R.string.app_name),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                }
            }

            val status = state.status
            if (state.link == Link.Connected && status != null) {
                val battery = status.batteryPct?.let { stringResource(R.string.status_battery, it) }
                    ?: stringResource(R.string.status_battery_unknown)
                Text(
                    stringResource(R.string.status_line, battery, status.firmware),
                    style = MaterialTheme.typography.bodyMedium,
                )
                val view = state.view
                val source = when {
                    view == null -> null
                    view.refreshSec == 0 -> stringResource(R.string.source_screen_off)
                    !view.wantTraffic -> stringResource(R.string.source_wifi)
                    state.aircraftSent != null -> stringResource(R.string.source_phone_count, state.aircraftSent)
                    else -> stringResource(R.string.source_phone)
                }
                if (source != null) Text(source, style = MaterialTheme.typography.bodyMedium)
                if (view?.wantTraffic == true && !state.internetOk) Notice(stringResource(R.string.warn_no_internet))
                if (!status.mapOk) Notice(stringResource(R.string.warn_no_map))
                if (status.card) {
                    Text(
                        stringResource(if (status.mapOnCard) R.string.card_map_detailed else R.string.card_no_map),
                        style = MaterialTheme.typography.bodyMedium,
                    )
                }
                if (status.updateWaiting) Notice(stringResource(R.string.update_waiting))
            }

            when (state.link) {
                Link.Pairing -> Text(stringResource(R.string.pairing_explain), style = MaterialTheme.typography.bodyMedium)
                Link.PairingFailed -> {
                    Text(stringResource(R.string.pairing_failed_explain), style = MaterialTheme.typography.bodyMedium)
                    FilledTonalButton(onClick = { GatewayService.reconnect(context) }) {
                        Text(stringResource(R.string.retry))
                    }
                }
                Link.Unrecognised -> {
                    Text(stringResource(R.string.unrecognised_explain), style = MaterialTheme.typography.bodyMedium)
                    FilledTonalButton(onClick = {
                        if (removeBond(context, state.deviceAddress)) GatewayService.reconnect(context)
                        else unpairByHand = true
                    }) { Text(stringResource(R.string.pair_again)) }
                }
                Link.BluetoothOff -> FilledTonalButton(onClick = {
                    enableBluetooth.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
                }) { Text(stringResource(R.string.bluetooth_enable)) }
                Link.NoPermission -> FilledTonalButton(onClick = { permissions.launch(Permissions.bluetooth) }) {
                    Text(stringResource(R.string.permission_grant))
                }
                Link.Searching, Link.Resting -> {
                    Text(
                        stringResource(
                            if (state.link == Link.Resting) R.string.resting_explain else R.string.searching_explain,
                        ),
                        style = MaterialTheme.typography.bodySmall,
                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                    )
                    FilledTonalButton(onClick = { GatewayService.connectNow(context) }) {
                        Text(stringResource(R.string.connect_now))
                    }
                }
                else -> Unit
            }
        }
    }

    if (unpairByHand) {
        // The phone did not let the app delete the old pairing. Once the user has removed it
        // in the settings the bridge notices by itself and asks for the new code.
        AlertDialog(
            onDismissRequest = { unpairByHand = false },
            title = { Text(stringResource(R.string.unpair_title)) },
            text = {
                Text(stringResource(R.string.unpair_explain, state.deviceName ?: stringResource(R.string.app_name)))
            },
            confirmButton = {
                TextButton(onClick = {
                    unpairByHand = false
                    openBluetoothSettings(context)
                }) { Text(stringResource(R.string.unpair_open_settings)) }
            },
            dismissButton = { TextButton(onClick = { unpairByHand = false }) { Text(stringResource(R.string.cancel)) } },
        )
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
                    Icon(painterResource(R.drawable.ic_delete), stringResource(R.string.delete))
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

// ------------------------------------------------------------------ sound ----

@Composable
internal fun SoundCard(config: DeviceConfig) {
    Section(R.string.sound_title, R.string.sound_explain) {
        SliderRow(
            label = stringResource(R.string.sound_volume),
            value = config.volume,
            range = 0..100,
            valueText = { if (it == 0) stringResource(R.string.sound_muted) else "$it%" },
            onChange = { Radar.configure { volume(it) } },
        )
        SwitchRow(
            label = stringResource(R.string.sound_overhead),
            checked = config.alertOverhead,
            onChange = { Radar.configure { alerts(it, config.alertEmergency) } },
        )
        SwitchRow(
            label = stringResource(R.string.sound_emergency),
            checked = config.alertEmergency,
            onChange = { Radar.configure { alerts(config.alertOverhead, it) } },
        )
    }
}

// ----------------------------------------------------------- route alerts ----

/** The picture of an alert, drawn as the device draws it. */
internal val AlertIcon.drawable: Int
    get() = when (this) {
        AlertIcon.FLY -> R.drawable.ic_alert_fly
        AlertIcon.PLANE -> R.drawable.ic_alert_plane
        AlertIcon.HEART -> R.drawable.ic_alert_heart
        AlertIcon.STAR -> R.drawable.ic_alert_star
        AlertIcon.HOUSE -> R.drawable.ic_alert_house
        AlertIcon.SUITCASE -> R.drawable.ic_alert_suitcase
    }

private const val NOT_EDITING = -2
private const val NEW_ALERT = -1

@Composable
internal fun RouteAlertsCard(alerts: RouteAlerts) {
    var editing by rememberSaveable { mutableIntStateOf(NOT_EDITING) }  // the alert being changed, or a new one
    Section(R.string.route_alerts_title, R.string.route_alerts_explain) {
        SwitchRow(
            label = stringResource(R.string.route_alerts_on),
            checked = alerts.enabled,
            onChange = { Radar.setRouteAlerts(alerts.copy(enabled = it)) },
        )
        alerts.rules.forEachIndexed { index, rule ->
            RouteAlertRow(
                rule,
                onChange = { editing = index },
                onDelete = { Radar.setRouteAlerts(alerts.copy(rules = alerts.rules.filterIndexed { i, _ -> i != index })) },
            )
        }
        if (alerts.rules.size < Proto.MAX_ROUTE_ALERTS) {
            TextButton(onClick = { editing = NEW_ALERT }) { Text(stringResource(R.string.route_alerts_add)) }
        }
    }

    if (editing != NOT_EDITING) {
        val index = editing
        RouteAlertDialog(
            current = alerts.rules.getOrNull(index),
            onDismiss = { editing = NOT_EDITING },
            onSave = { rule ->
                editing = NOT_EDITING
                val rules = if (index in alerts.rules.indices) alerts.rules.mapIndexed { i, r -> if (i == index) rule else r }
                else alerts.rules + rule
                Radar.setRouteAlerts(alerts.copy(rules = rules.take(Proto.MAX_ROUTE_ALERTS)))
            },
        )
    }
}

@Composable
private fun RouteAlertRow(rule: RouteAlertRule, onChange: () -> Unit, onDelete: () -> Unit) {
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Icon(painterResource(rule.icon.drawable), null, Modifier.padding(end = 12.dp).size(32.dp))
        Column(Modifier.weight(1f).padding(vertical = 6.dp)) {
            Text(rule.label.uppercase(Locale.ROOT), style = MaterialTheme.typography.bodyLarge)
            Text(
                if (rule.isRoute) stringResource(R.string.route_alert_route_explain, rule.from, rule.to)
                else stringResource(R.string.route_alert_city_explain, rule.from),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
        IconButton(onClick = onChange) {
            Icon(painterResource(R.drawable.ic_edit), stringResource(R.string.route_alert_change))
        }
        IconButton(onClick = onDelete) {
            Icon(painterResource(R.drawable.ic_delete), stringResource(R.string.delete))
        }
    }
}

// ------------------------------------------------------------------- card ----

/**
 * The device's SD card: what is on it, and what the app can put there.
 * [files] are those this build of the app carries; [deviceFirmware] is the
 * version the device runs, so as not to offer the one it has already.
 * [dataList] is the project's list of the files that are not in the app (the
 * detailed map), null until it has come; [dataListFailed] when it did not.
 */
@Composable
internal fun CardSection(
    card: CardInfo,
    transfer: CardTransfer?,
    files: List<CardAssetInfo>,
    deviceFirmware: String?,
    deviceWifi: Boolean = false,
    dataList: List<DataEntry>? = null,
    dataListFailed: Boolean = false,
) {
    val context = LocalContext.current
    var confirmFormat by rememberSaveable { mutableStateOf(false) }
    var confirmInstall by rememberSaveable { mutableStateOf(false) }
    var confirmDelete by rememberSaveable { mutableStateOf<String?>(null) }
    val running = transfer?.running == true
    Section(R.string.card_title, null) {
        when (card.state) {
            CardState.NONE -> {
                // The slot has no switch that would tell the device a card went in.
                Explain(stringResource(R.string.card_none))
                FilledTonalButton(onClick = { Radar.cardAction(CardAction.MOUNT) }) { Text(stringResource(R.string.card_mount)) }
            }
            CardState.UNREADABLE -> {
                Explain(stringResource(R.string.card_unreadable))
                FilledTonalButton(onClick = { confirmFormat = true }) { Text(stringResource(R.string.card_format)) }
            }
            CardState.EJECTED -> {
                Explain(stringResource(R.string.card_ejected))
                FilledTonalButton(onClick = { Radar.cardAction(CardAction.MOUNT) }) { Text(stringResource(R.string.card_mount)) }
            }
            CardState.READY -> {
                Text(
                    card.freeMb?.let { free -> stringResource(R.string.card_space, megabytes(context, card.sizeMb), megabytes(context, free)) }
                        ?: megabytes(context, card.sizeMb),
                    style = MaterialTheme.typography.bodyLarge,
                )
                if (card.files.isEmpty()) Explain(stringResource(R.string.card_empty))
                card.files.forEach { file ->
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Text(file.name, Modifier.weight(1f), style = MaterialTheme.typography.bodyMedium)
                        Text(
                            Formatter.formatShortFileSize(context, file.size),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                        IconButton(onClick = { confirmDelete = file.name }, enabled = !running) {
                            Icon(painterResource(R.drawable.ic_delete), stringResource(R.string.delete))
                        }
                    }
                }
                if (transfer != null) TransferRow(transfer)
                if (!running) {
                    // The files the firmware takes from the project's releases (an older firmware names none).
                    if (card.data.isNotEmpty()) DataFiles(card, dataList, dataListFailed, deviceWifi)
                    if (card.firmware.isNotEmpty()) {
                        Text(stringResource(R.string.card_firmware_ready, card.firmware), style = MaterialTheme.typography.bodyMedium)
                        FilledTonalButton(onClick = { confirmInstall = true }) { Text(stringResource(R.string.card_install)) }
                    } else {
                        files.firstOrNull { it.asset == CardAsset.FIRMWARE && it.version != deviceFirmware }?.let { firmware ->
                            OutlinedButton(onClick = { Radar.sendToCard(CardAsset.FIRMWARE) }) {
                                Text(stringResource(R.string.card_firmware_copy, firmware.version.orEmpty()))
                            }
                        }
                    }
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        TextButton(onClick = { Radar.cardAction(CardAction.EJECT) }) { Text(stringResource(R.string.card_eject)) }
                        TextButton(onClick = { confirmFormat = true }) { Text(stringResource(R.string.card_format)) }
                    }
                }
            }
        }
    }

    if (confirmFormat) {
        Confirm(
            title = stringResource(R.string.card_format_title),
            text = stringResource(R.string.card_format_explain),
            action = stringResource(R.string.card_format),
            onDismiss = { confirmFormat = false },
            onConfirm = { Radar.cardAction(CardAction.FORMAT) },
        )
    }
    if (confirmInstall) {
        Confirm(
            title = stringResource(R.string.card_install_title, card.firmware),
            text = stringResource(R.string.card_install_explain),
            action = stringResource(R.string.card_install),
            onDismiss = { confirmInstall = false },
            onConfirm = { Radar.cardAction(CardAction.INSTALL) },
        )
    }
    confirmDelete?.let { name ->
        Confirm(
            title = stringResource(R.string.card_delete_title, name),
            text = when (name) {
                CardAsset.MAP.fileName -> stringResource(R.string.card_delete_map)
                CardAsset.AIRCRAFT.fileName -> stringResource(R.string.card_delete_aircraft)
                CardAsset.RELIEF.fileName -> stringResource(R.string.card_delete_relief)
                else -> null
            },
            action = stringResource(R.string.delete),
            onDismiss = { confirmDelete = null },
            onConfirm = { Radar.cardAction(CardAction.DELETE, name) },
        )
    }
}

/** What the sentences call a file of the card: "the detailed map", or its name when the app has no better one. */
@Composable
private fun fileLabel(name: String): String = CardAsset.of(name)?.let { stringResource(it.label) } ?: name

/** "about 2 minutes" for [bytes] at [bytesPerSec], never less than one. */
@Composable
private fun minutesFor(bytes: Long, bytesPerSec: Long): String {
    val minutes = maxOf(1, ((bytes / bytesPerSec + 59) / 60).toInt())
    return pluralStringResource(R.plurals.card_minutes, minutes, minutes)
}

// What the two ways of bringing a file make in a second, as measured with the
// detailed map: the device's Wi-Fi from the project's releases, and Bluetooth
// from the phone. For the estimate before starting; once going, the real speed is used.
private const val DEVICE_WIFI_BYTES_PER_SEC = 240_000L
private const val BLUETOOTH_BYTES_PER_SEC = 50_000L

/**
 * The files that are not inside the app: which of them the card lacks,
 * according to the project's list, and the button that brings them.
 */
@Composable
private fun DataFiles(card: CardInfo, list: List<DataEntry>?, listFailed: Boolean, deviceWifi: Boolean) {
    val context = LocalContext.current
    val missing = list?.let { DataList.missing(it, card.data) }
    when {
        missing == null -> if (listFailed) {
            Explain(stringResource(R.string.card_data_unknown))
            TextButton(onClick = { Radar.checkDataList() }) { Text(stringResource(R.string.card_data_retry)) }
        }
        missing.isEmpty() -> {
            // Only what the list knows of and the card has: a file the list does not name is not "up to date".
            val current = card.data.filter { have -> have.size > 0 && list.any { it.name == have.name && it.format == have.format } }
            if (current.isNotEmpty()) {
                val names = current.map { fileLabel(it.name) }.joinToString(", ")
                Explain(stringResource(R.string.card_data_current, names))
            }
        }
        else -> {
            missing.forEach { entry ->
                val size = Formatter.formatShortFileSize(context, entry.size)
                Text(stringResource(R.string.card_data_new, fileLabel(entry.name), size), style = MaterialTheme.typography.bodyLarge)
            }
            FilledTonalButton(onClick = { Radar.downloadToCard(missing) }) { Text(stringResource(R.string.card_data_download)) }
            val bytes = missing.sumOf { it.size }
            Explain(
                if (deviceWifi) stringResource(R.string.card_data_by_device, minutesFor(bytes, DEVICE_WIFI_BYTES_PER_SEC))
                else stringResource(R.string.card_data_by_phone, minutesFor(bytes, BLUETOOTH_BYTES_PER_SEC)),
            )
        }
    }
}

/** The file going to the card, or how the last one ended. */
@Composable
private fun TransferRow(transfer: CardTransfer) {
    val context = LocalContext.current
    val what = fileLabel(transfer.name)
    if (transfer.running) {
        val percent = (transfer.written * 100 / transfer.size.coerceAtLeast(1)).toInt()
        val line = when (transfer.stage) {
            CardStage.DOWNLOADING -> R.string.card_downloading
            CardStage.COPYING -> R.string.card_sending
            CardStage.DEVICE -> R.string.card_device_downloading
        }
        Text(stringResource(line, what, percent), style = MaterialTheme.typography.bodyLarge)
        LinearProgressIndicator(progress = { percent / 100f }, modifier = Modifier.fillMaxWidth())
        val written = Formatter.formatShortFileSize(context, transfer.written)
        val size = Formatter.formatShortFileSize(context, transfer.size)
        Explain(
            if (transfer.bytesPerSec > 0) {
                val minutes = maxOf(1, (((transfer.size - transfer.written) / transfer.bytesPerSec + 59) / 60).toInt())
                val left = pluralStringResource(R.plurals.card_minutes, minutes, minutes)
                stringResource(R.string.card_sending_left, written, size, left)
            } else {
                stringResource(R.string.card_sending_start, written, size)
            },
        )
        // A file the device downloads by itself has no way to be stopped from here.
        if (transfer.stage != CardStage.DEVICE) {
            OutlinedButton(onClick = { Radar.stopSendingToCard() }) { Text(stringResource(R.string.card_stop)) }
        }
    } else {
        Explain(
            when (transfer.result) {
                FileStatus.DONE -> stringResource(R.string.card_done, what)
                FileStatus.NO_ANSWER -> stringResource(
                    if (transfer.stage == CardStage.DEVICE) R.string.card_failed_device_download else R.string.card_failed_download,
                )
                FileStatus.BAD_CHECKSUM -> stringResource(R.string.card_failed_checksum)
                FileStatus.NO_CARD -> stringResource(R.string.card_failed_no_card)
                FileStatus.CARD_FULL -> stringResource(R.string.card_failed_full)
                FileStatus.BUSY -> stringResource(R.string.card_failed_busy)
                FileStatus.CANCELLED -> stringResource(R.string.card_cancelled)
                else -> stringResource(R.string.card_failed_write)  // a write error, or a name the device refused
            },
        )
    }
}

/** A size the device gives in MiB, written the way the phone writes sizes. */
private fun megabytes(context: Context, mb: Long): String = Formatter.formatShortFileSize(context, mb * 1024 * 1024)

@Composable
private fun Explain(text: String) {
    Text(text, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
}

@Composable
private fun Confirm(title: String, text: String?, action: String, onDismiss: () -> Unit, onConfirm: () -> Unit) {
    AlertDialog(
        onDismissRequest = onDismiss,
        title = { Text(title) },
        text = text?.let { { Text(it) } },
        confirmButton = {
            TextButton(onClick = {
                onDismiss()
                onConfirm()
            }) { Text(action) }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

// ---------------------------------------------------------- building blocks ----

@Composable
private fun SwitchRow(label: String, checked: Boolean, onChange: (Boolean) -> Unit) {
    Row(
        Modifier.fillMaxWidth().toggleable(value = checked, role = Role.Switch, onValueChange = onChange),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Text(label, Modifier.weight(1f).padding(vertical = 10.dp), style = MaterialTheme.typography.bodyLarge)
        Switch(checked = checked, onCheckedChange = null)
    }
}

@Composable
private fun Section(title: Int, explain: Int?, content: @Composable () -> Unit) {
    ElevatedCard(Modifier.fillMaxWidth()) {
        Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(stringResource(title), style = MaterialTheme.typography.titleMedium)
            if (explain != null) {
                Text(
                    stringResource(explain),
                    style = MaterialTheme.typography.bodySmall,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
            content()
        }
    }
}

@Composable
private fun ChoiceRow(
    selected: Boolean,
    title: String,
    subtitle: String,
    onSelect: () -> Unit,
    onRename: (() -> Unit)? = null,
    onDelete: (() -> Unit)? = null,
) {
    Row(
        Modifier.fillMaxWidth().selectable(selected = selected, role = Role.RadioButton, onClick = onSelect),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        RadioButton(selected = selected, onClick = null, modifier = Modifier.padding(end = 12.dp))
        Column(Modifier.weight(1f).padding(vertical = 6.dp)) {
            Text(title, style = MaterialTheme.typography.bodyLarge)
            Text(subtitle, style = MaterialTheme.typography.bodySmall, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        if (onRename != null) {
            IconButton(onClick = onRename) {
                Icon(painterResource(R.drawable.ic_edit), stringResource(R.string.rename))
            }
        }
        if (onDelete != null) {
            IconButton(onClick = onDelete) {
                Icon(painterResource(R.drawable.ic_delete), stringResource(R.string.delete))
            }
        }
    }
}

/** A slider that shows the value while dragging and sends it once, on release. */
@Composable
private fun SliderRow(label: String, value: Int, range: IntRange, valueText: @Composable (Int) -> String, onChange: (Int) -> Unit) {
    var dragging by remember { mutableStateOf(false) }
    var local by remember { mutableFloatStateOf(value.toFloat()) }
    val shown = if (dragging) local.roundToInt() else value
    Column {
        Row(Modifier.fillMaxWidth()) {
            Text(label, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
            Text(valueText(shown), style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.onSurfaceVariant)
        }
        Slider(
            value = shown.toFloat(),
            onValueChange = {
                dragging = true
                local = it
            },
            onValueChangeFinished = {
                dragging = false
                if (local.roundToInt() != value) onChange(local.roundToInt())
            },
            valueRange = range.first.toFloat()..range.last.toFloat(),
        )
    }
}

@Composable
private fun MenuRow(
    label: String,
    options: List<String>,
    selected: Int,
    onSelect: (Int) -> Unit,
    enabled: (Int) -> Boolean = { true },  // an option that cannot be chosen now is shown greyed out
) {
    var open by remember { mutableStateOf(false) }
    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
        Text(label, Modifier.weight(1f), style = MaterialTheme.typography.bodyLarge)
        Box {
            TextButton(onClick = { open = true }) { Text(options.getOrElse(selected) { options.first() }) }
            DropdownMenu(expanded = open, onDismissRequest = { open = false }) {
                options.forEachIndexed { index, text ->
                    DropdownMenuItem(
                        text = { Text(text) },
                        enabled = enabled(index),
                        onClick = {
                            open = false
                            if (index != selected) onSelect(index)
                        },
                    )
                }
            }
        }
    }
}
