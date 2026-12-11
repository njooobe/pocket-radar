// The SD card tab: what is on the device's card, the files going to it, the
// firmware waiting there.
package app.pocketradar.ui

import android.content.Context
import android.text.format.Formatter
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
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
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import app.pocketradar.R
import app.pocketradar.ble.CardAction
import app.pocketradar.ble.CardInfo
import app.pocketradar.ble.CardState
import app.pocketradar.ble.FileStatus
import app.pocketradar.data.CardAsset
import app.pocketradar.data.CardAssetInfo
import app.pocketradar.data.DataEntry
import app.pocketradar.data.DataList
import app.pocketradar.gateway.CardStage
import app.pocketradar.gateway.CardTransfer
import app.pocketradar.gateway.Radar
import app.pocketradar.gateway.RadarState

@Composable
internal fun CardPage(state: RadarState, card: CardInfo, files: List<CardAssetInfo>, padding: PaddingValues) {
    Page(padding) {
        item {
            CardSection(
                card, state.cardTransfer, files, state.status?.firmware,
                deviceWifi = state.status?.wifiUp == true,
                dataList = state.dataList, dataListFailed = state.dataListFailed,
            )
        }
    }
}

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
                    style = DataText.medium,
                )
                if (card.files.isEmpty()) Explain(stringResource(R.string.card_empty))
                card.files.forEach { file ->
                    Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.CenterVertically) {
                        Text(file.name, Modifier.weight(1f), style = DataText.medium)
                        Text(
                            Formatter.formatShortFileSize(context, file.size),
                            style = DataText.small,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                        IconButton(onClick = { confirmDelete = file.name }, enabled = !running) {
                            Icon(
                                painterResource(R.drawable.ic_delete), stringResource(R.string.delete),
                                tint = if (running) MaterialTheme.colorScheme.outline else MaterialTheme.colorScheme.error,
                            )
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
                        TextButton(onClick = { confirmFormat = true }, colors = destructiveColors()) {
                            Text(stringResource(R.string.card_format))
                        }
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
            destructive = true,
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
            destructive = true,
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
