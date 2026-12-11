// The Status tab: how the link with the device is, at a glance, and what can be
// done about it; at the end, whose data the device shows.
package app.pocketradar.ui

import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.content.Context
import android.content.Intent
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import app.pocketradar.R
import app.pocketradar.gateway.GatewayService
import app.pocketradar.gateway.Link
import app.pocketradar.gateway.Radar
import app.pocketradar.gateway.RadarState

@Composable
internal fun StatusPage(state: RadarState, padding: PaddingValues) {
    val context = LocalContext.current
    // "Saveable" here and for the other dialogs: turning the phone must not close them.
    var confirmForget by rememberSaveable { mutableStateOf(false) }
    val bridgePermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        GatewayService.start(context)  // still refused: this only makes the card say what is missing
    }

    Page(padding) {
        item { StatusCard(state) }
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
                TextButton(onClick = { confirmForget = true }, colors = destructiveColors()) {
                    Text(stringResource(R.string.forget_device))
                }
            }
        }
        // Whose data the device and this app show: their licenses ask that it be said.
        item {
            Text(
                stringResource(R.string.credits),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
                modifier = Modifier.padding(horizontal = 4.dp, vertical = 8.dp),
            )
        }
    }

    if (confirmForget) {
        Confirm(
            title = stringResource(R.string.forget_device),
            text = stringResource(R.string.forget_explain),
            action = stringResource(R.string.forget_confirm),
            onDismiss = { confirmForget = false },
            destructive = true,
        ) {
            GatewayService.stop(context)
            removeBond(context, state.deviceAddress)
            Radar.forgetDevice(context)
        }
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

/** The colour of the link: green connected, amber while it waits, red when something is wrong, grey stopped. */
@Composable
private fun linkColor(link: Link): Color = when (link) {
    Link.Connected -> MaterialTheme.colorScheme.primary
    Link.Searching, Link.Resting, Link.Pairing -> MaterialTheme.colorScheme.warning
    Link.PairingFailed, Link.Unrecognised, Link.BluetoothOff, Link.NoPermission -> MaterialTheme.colorScheme.error
    Link.Stopped -> MaterialTheme.colorScheme.outline
}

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
    val color = linkColor(state.link)
    RadarCard(accent = color) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            StatusLight(color, busy)
            Spacer(Modifier.width(14.dp))
            Column {
                Text(stringResource(label), style = MaterialTheme.typography.headlineSmall, color = color)
                Text(
                    state.deviceName ?: stringResource(R.string.app_name),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                )
            }
        }

        val status = state.status
        if (state.link == Link.Connected && status != null) {
            HorizontalDivider(Modifier.padding(vertical = 4.dp), color = MaterialTheme.colorScheme.outlineVariant)
            val battery = status.batteryPct?.let { stringResource(R.string.status_battery, it) }
                ?: stringResource(R.string.status_battery_unknown)
            Text(stringResource(R.string.status_line, battery, status.firmware), style = DataText.medium)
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
