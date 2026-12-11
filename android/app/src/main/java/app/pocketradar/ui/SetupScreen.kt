// First run: find the device and choose it.
package app.pocketradar.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material3.Button
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.LifecycleStartEffect
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import app.pocketradar.R
import app.pocketradar.ble.DeviceScanner
import app.pocketradar.gateway.GatewayService
import app.pocketradar.gateway.Radar
import kotlinx.coroutines.delay

private enum class SetupStep {
    Intro,
    Scanning,
    Done,          // the search ended: what was found stays on the page
    BluetoothOff,
    Denied,
    Failed,        // the system refused to search
}

// A device that is switched on is found in a second or two.
private const val SCAN_MS = 30_000L

@Composable
fun SetupScreen() {
    val context = LocalContext.current
    val scanner = remember { DeviceScanner(context.applicationContext) }
    // Saved, so that turning the phone does not go back to the first page.
    var step by rememberSaveable { mutableStateOf(SetupStep.Intro) }
    val found by scanner.results.collectAsStateWithLifecycle()
    val failed by scanner.failed.collectAsStateWithLifecycle()

    val permissions = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        step = if (Permissions.hasBluetooth(context)) SetupStep.Scanning else SetupStep.Denied
    }

    // The search runs only while this page is in front: left going behind another app it
    // would use the battery for nobody. It starts again when the user comes back.
    LifecycleStartEffect(step) {
        if (step == SetupStep.Scanning) {
            when {
                !Permissions.hasBluetooth(context) -> step = SetupStep.Denied  // taken away meanwhile
                !scanner.start() -> step = SetupStep.BluetoothOff
            }
        }
        onStopOrDispose { scanner.stop() }
    }
    // And never for ever: after a while the page offers to try again instead.
    LaunchedEffect(step) {
        if (step == SetupStep.Scanning) {
            delay(SCAN_MS)
            step = SetupStep.Done
        }
    }
    LaunchedEffect(failed) {
        if (failed && step == SetupStep.Scanning) step = SetupStep.Failed
    }

    Surface(Modifier.fillMaxSize(), color = MaterialTheme.colorScheme.background) {
        Column(
            Modifier.safeDrawingPadding().padding(24.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            Spacer(Modifier.height(24.dp))
            // The app's mark on a radar's glow.
            Box(
                Modifier.size(80.dp)
                    .background(MaterialTheme.colorScheme.primary.copy(alpha = 0.12f), CircleShape)
                    .border(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.45f), CircleShape),
                contentAlignment = Alignment.Center,
            ) {
                Icon(
                    painterResource(R.drawable.ic_plane), contentDescription = null,
                    tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(40.dp),
                )
            }
            Text(stringResource(R.string.setup_title), style = MaterialTheme.typography.headlineMedium)
            Text(stringResource(R.string.setup_intro), style = MaterialTheme.typography.bodyLarge)

            when (step) {
                SetupStep.Intro -> Unit
                SetupStep.Denied -> Notice(stringResource(R.string.setup_denied), error = true)
                SetupStep.BluetoothOff -> Notice(stringResource(R.string.setup_bluetooth_off), error = true)
                SetupStep.Failed -> Notice(stringResource(R.string.setup_failed), error = true)
                SetupStep.Scanning, SetupStep.Done -> {
                    if (step == SetupStep.Scanning) {
                        Row(verticalAlignment = Alignment.CenterVertically) {
                            CircularProgressIndicator(Modifier.size(20.dp), strokeWidth = 2.dp)
                            Spacer(Modifier.width(12.dp))
                            Text(
                                stringResource(if (found.isEmpty()) R.string.setup_searching else R.string.setup_choose),
                                style = MaterialTheme.typography.bodyMedium,
                            )
                        }
                    } else if (found.isEmpty()) {
                        Notice(stringResource(R.string.setup_not_found))
                    } else {
                        Text(stringResource(R.string.setup_choose), style = MaterialTheme.typography.bodyMedium)
                    }
                    found.forEach { device ->
                        Surface(
                            onClick = {
                                scanner.stop()
                                Radar.saveDevice(context, device.address, device.name)
                                GatewayService.start(context)
                            },
                            modifier = Modifier.fillMaxWidth(),
                            shape = CardShape,
                            color = MaterialTheme.colorScheme.surfaceContainer,
                            border = BorderStroke(1.dp, MaterialTheme.colorScheme.primary.copy(alpha = 0.45f)),
                        ) {
                            Row(Modifier.padding(16.dp), verticalAlignment = Alignment.CenterVertically) {
                                StatusLight(MaterialTheme.colorScheme.primary, busy = false)
                                Spacer(Modifier.width(14.dp))
                                Column {
                                    Text(device.name, style = MaterialTheme.typography.titleMedium)
                                    Text(
                                        stringResource(R.string.setup_signal, signalWord(device.rssi)),
                                        style = MaterialTheme.typography.bodySmall,
                                        color = MaterialTheme.colorScheme.onSurfaceVariant,
                                    )
                                }
                            }
                        }
                    }
                    if (found.isEmpty()) {
                        Text(
                            stringResource(R.string.setup_hint),
                            style = MaterialTheme.typography.bodySmall,
                            color = MaterialTheme.colorScheme.onSurfaceVariant,
                        )
                    }
                }
            }

            if (step != SetupStep.Scanning) {
                Button(
                    onClick = {
                        if (Permissions.hasBluetooth(context)) step = SetupStep.Scanning
                        else permissions.launch(Permissions.bluetooth)
                    },
                    modifier = Modifier.fillMaxWidth().height(52.dp),
                    shape = MaterialTheme.shapes.medium,
                ) {
                    Text(stringResource(if (step == SetupStep.Intro) R.string.setup_search else R.string.retry))
                }
            }
            Text(
                stringResource(R.string.setup_code_note),
                style = MaterialTheme.typography.bodySmall,
                color = MaterialTheme.colorScheme.onSurfaceVariant,
            )
        }
    }
}

@Composable
private fun signalWord(rssi: Int) = stringResource(
    when {
        rssi >= -60 -> R.string.signal_strong
        rssi >= -80 -> R.string.signal_good
        else -> R.string.signal_weak
    }
)

