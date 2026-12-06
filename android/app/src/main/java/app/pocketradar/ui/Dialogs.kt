package app.pocketradar.ui

import android.annotation.SuppressLint
import android.content.Context
import android.location.Geocoder
import android.location.LocationManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.FilledTonalButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.TextRange
import androidx.compose.ui.text.input.KeyboardCapitalization
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.TextFieldValue
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.unit.dp
import androidx.compose.ui.window.DialogProperties
import app.pocketradar.R
import app.pocketradar.ble.Place
import app.pocketradar.ble.Proto
import app.pocketradar.ble.utf8Prefix
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import java.util.Locale
import kotlin.coroutines.resume

/** The name as the device keeps it: capitals, at most [Proto.PLACE_NAME_BYTES] bytes. */
internal fun placeName(text: String): String =
    String(utf8Prefix(text.trim().uppercase(Locale.ROOT), Proto.PLACE_NAME_BYTES), Charsets.UTF_8).trimEnd()

/*
 * Dialogs with a text field take their width from Compose, not from the platform. The
 * platform measures a dialog at 320 dp first and, when it does not fit, again wider; a
 * text field (280 dp at least, plus the dialog's margins) measured at two widths in every
 * pass starts the layout over without end. The margins are about the platform's.
 */
private val fieldDialog = DialogProperties(usePlatformDefaultWidth = false)
private val fieldDialogMargins = Modifier.padding(horizontal = 16.dp)

/** A place's name, typed in capitals as the display shows it. */
@Composable
private fun PlaceNameField(value: TextFieldValue, onValueChange: (TextFieldValue) -> Unit, modifier: Modifier = Modifier) {
    OutlinedTextField(
        value = value,
        onValueChange = { onValueChange(it.copy(text = it.text.take(40))) },
        label = { Text(stringResource(R.string.place_name)) },
        supportingText = { Text(stringResource(R.string.place_name_hint)) },
        singleLine = true,
        keyboardOptions = KeyboardOptions(capitalization = KeyboardCapitalization.Characters),
        modifier = modifier.fillMaxWidth(),
    )
}

internal fun parseCoordinate(text: String, limit: Double): Double? =
    text.trim().replace(',', '.').toDoubleOrNull()?.takeIf { it in -limit..limit }

@Composable
fun AddPlaceDialog(onDismiss: () -> Unit, onAdd: (Place) -> Unit) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    // What was typed survives turning the phone. `busy` does not: the search it stands for is cancelled.
    var name by rememberSaveable(stateSaver = TextFieldValue.Saver) { mutableStateOf(TextFieldValue()) }
    var lat by rememberSaveable { mutableStateOf("") }
    var lon by rememberSaveable { mutableStateOf("") }
    var message by rememberSaveable { mutableStateOf<String?>(null) }
    var busy by remember { mutableStateOf(false) }
    val notFound = stringResource(R.string.place_not_found)
    val noPosition = stringResource(R.string.place_no_position)
    val here = stringResource(R.string.place_here)

    fun useMyPosition() = scope.launch {
        busy = true
        val position = currentPosition(context)
        busy = false
        if (position == null) {
            message = noPosition
        } else {
            lat = String.format(Locale.US, "%.4f", position.first)
            lon = String.format(Locale.US, "%.4f", position.second)
            if (name.text.isBlank()) name = TextFieldValue(here, TextRange(here.length))
            message = null
        }
    }

    val locationPermission = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        if (Permissions.hasLocation(context)) useMyPosition() else message = noPosition
    }
    val latValue = parseCoordinate(lat, 85.0)
    val lonValue = parseCoordinate(lon, 180.0)

    AlertDialog(
        onDismissRequest = onDismiss,
        modifier = fieldDialogMargins,
        properties = fieldDialog,
        title = { Text(stringResource(R.string.places_add)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                PlaceNameField(name, { name = it })
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    FilledTonalButton(
                        enabled = !busy && name.text.isNotBlank(),
                        onClick = {
                            scope.launch {
                                busy = true
                                val found = findCity(context, name.text)
                                busy = false
                                if (found == null) {
                                    message = notFound
                                } else {
                                    lat = String.format(Locale.US, "%.4f", found.first)
                                    lon = String.format(Locale.US, "%.4f", found.second)
                                    message = null
                                }
                            }
                        },
                    ) { Text(stringResource(R.string.place_search)) }
                    FilledTonalButton(
                        enabled = !busy,
                        onClick = {
                            if (Permissions.hasLocation(context)) useMyPosition()
                            else locationPermission.launch(Permissions.location)
                        },
                    ) { Text(stringResource(R.string.place_use_mine)) }
                }
                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedTextField(
                        value = lat,
                        onValueChange = { lat = it },
                        label = { Text(stringResource(R.string.place_lat)) },
                        isError = lat.isNotEmpty() && latValue == null,
                        singleLine = true,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Text),
                        modifier = Modifier.weight(1f),
                    )
                    OutlinedTextField(
                        value = lon,
                        onValueChange = { lon = it },
                        label = { Text(stringResource(R.string.place_lon)) },
                        isError = lon.isNotEmpty() && lonValue == null,
                        singleLine = true,
                        keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Text),
                        modifier = Modifier.weight(1f),
                    )
                }
                message?.let { Text(it, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodySmall) }
            }
        },
        confirmButton = {
            TextButton(
                enabled = placeName(name.text).isNotEmpty() && latValue != null && lonValue != null,
                onClick = { onAdd(Place(placeName(name.text), latValue!!, lonValue!!)) },
            ) { Text(stringResource(R.string.add)) }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

/** Another name for a saved place, which stays where it is. */
@Composable
fun RenamePlaceDialog(current: String, onDismiss: () -> Unit, onRename: (String) -> Unit) {
    // The old name starts selected, so what is typed replaces it.
    var name by rememberSaveable(stateSaver = TextFieldValue.Saver) {
        mutableStateOf(TextFieldValue(current, TextRange(0, current.length)))
    }
    val focus = remember { FocusRequester() }
    val result = placeName(name.text)

    AlertDialog(
        onDismissRequest = onDismiss,
        modifier = fieldDialogMargins,
        properties = fieldDialog,
        title = { Text(stringResource(R.string.place_rename)) },
        text = {
            PlaceNameField(name, { name = it }, Modifier.focusRequester(focus))
            LaunchedEffect(Unit) { focus.requestFocus() }  // here, once the field is in the dialog
        },
        confirmButton = {
            TextButton(enabled = result.isNotEmpty() && result != current, onClick = { onRename(result) }) {
                Text(stringResource(R.string.rename))
            }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

@Composable
fun AddWifiDialog(onDismiss: () -> Unit, onAdd: (ssid: String, password: String) -> Unit) {
    var ssid by rememberSaveable { mutableStateOf("") }
    var password by rememberSaveable { mutableStateOf("") }
    var show by rememberSaveable { mutableStateOf(false) }
    val ssidOk = ssid.toByteArray().size in 1..32
    val passwordOk = password.isEmpty() || password.toByteArray().size in 8..64

    AlertDialog(
        onDismissRequest = onDismiss,
        modifier = fieldDialogMargins,
        properties = fieldDialog,
        title = { Text(stringResource(R.string.wifi_add)) },
        text = {
            Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                OutlinedTextField(
                    value = ssid,
                    onValueChange = { ssid = it },
                    label = { Text(stringResource(R.string.wifi_name)) },
                    supportingText = { Text(stringResource(R.string.wifi_name_hint)) },
                    singleLine = true,
                    modifier = Modifier.fillMaxWidth(),
                )
                OutlinedTextField(
                    value = password,
                    onValueChange = { password = it },
                    label = { Text(stringResource(R.string.wifi_password)) },
                    isError = !passwordOk,
                    singleLine = true,
                    visualTransformation = if (show) VisualTransformation.None else PasswordVisualTransformation(),
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password),
                    trailingIcon = {
                        TextButton(onClick = { show = !show }) {
                            Text(stringResource(if (show) R.string.hide else R.string.show))
                        }
                    },
                    modifier = Modifier.fillMaxWidth(),
                )
            }
        },
        confirmButton = {
            TextButton(enabled = ssidOk && passwordOk, onClick = { onAdd(ssid, password) }) {
                Text(stringResource(R.string.add))
            }
        },
        dismissButton = { TextButton(onClick = onDismiss) { Text(stringResource(R.string.cancel)) } },
    )
}

/** Looks a city up with the phone's own geocoder. Null when unknown or offline. */
private suspend fun findCity(context: Context, name: String): Pair<Double, Double>? = withContext(Dispatchers.IO) {
    if (!Geocoder.isPresent()) return@withContext null
    runCatching {
        @Suppress("DEPRECATION")  // the listener variant needs Android 13; this one works everywhere
        Geocoder(context).getFromLocationName(name, 1)?.firstOrNull()?.let { it.latitude to it.longitude }
    }.getOrNull()
}

@SuppressLint("MissingPermission")  // checked by the caller
private suspend fun currentPosition(context: Context): Pair<Double, Double>? {
    val manager = context.getSystemService(LocationManager::class.java) ?: return null
    val provider = listOf(LocationManager.FUSED_PROVIDER, LocationManager.NETWORK_PROVIDER, LocationManager.GPS_PROVIDER)
        .firstOrNull { runCatching { manager.isProviderEnabled(it) }.getOrDefault(false) } ?: return null
    return suspendCancellableCoroutine { continuation ->
        runCatching {
            manager.getCurrentLocation(provider, null, context.mainExecutor) { location ->
                if (continuation.isActive) continuation.resume(location?.let { it.latitude to it.longitude })
            }
        }.onFailure { if (continuation.isActive) continuation.resume(null) }
    }
}
