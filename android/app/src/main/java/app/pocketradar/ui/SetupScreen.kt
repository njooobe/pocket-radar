// First run: find the device and choose it.
package app.pocketradar.ui

import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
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
import androidx.compose.material3.Button
import androidx.compose.material3.Card
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import app.pocketradar.R
import app.pocketradar.ble.DeviceScanner
import app.pocketradar.gateway.GatewayService
import app.pocketradar.gateway.Radar

private enum class SetupStep { Intro, Scanning, BluetoothOff, Denied }

@Composable
fun SetupScreen() {
    val context = LocalContext.current
    val scanner = remember { DeviceScanner(context.applicationContext) }
    var step by remember { mutableStateOf(SetupStep.Intro) }
    val found by scanner.results.collectAsStateWithLifecycle()

    fun startScan() {
        step = if (scanner.start()) SetupStep.Scanning else SetupStep.BluetoothOff
    }

    val permissions = rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) {
        if (Permissions.hasBluetooth(context)) startScan() else step = SetupStep.Denied
    }
    DisposableEffect(Unit) { onDispose { scanner.stop() } }

    Surface(Modifier.fillMaxSize()) {
        Column(
            Modifier.safeDrawingPadding().padding(24.dp),
            verticalArrangement = Arrangement.spacedBy(16.dp),
        ) {
            Spacer(Modifier.height(24.dp))
            Icon(
                painterResource(R.drawable.ic_plane), contentDescription = null,
                tint = MaterialTheme.colorScheme.primary, modifier = Modifier.size(56.dp),
            )
            Text(stringResource(R.string.setup_title), style = MaterialTheme.typography.headlineMedium)
            Text(stringResource(R.string.setup_intro), style = MaterialTheme.typography.bodyLarge)

            when (step) {
                SetupStep.Intro -> Unit
                SetupStep.Denied -> Notice(stringResource(R.string.setup_denied))
                SetupStep.BluetoothOff -> Notice(stringResource(R.string.setup_bluetooth_off))
                SetupStep.Scanning -> {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        CircularProgressIndicator(Modifier.size(20.dp), strokeWidth = 2.dp)
                        Spacer(Modifier.width(12.dp))
                        Text(
                            stringResource(if (found.isEmpty()) R.string.setup_searching else R.string.setup_choose),
                            style = MaterialTheme.typography.bodyMedium,
                        )
                    }
                    found.forEach { device ->
                        Card(
                            Modifier.fillMaxWidth().clickable {
                                scanner.stop()
                                Radar.saveDevice(context, device.address, device.name)
                                GatewayService.start(context)
                            },
                        ) {
                            Column(Modifier.padding(16.dp)) {
                                Text(device.name, style = MaterialTheme.typography.titleMedium)
                                Text(
                                    stringResource(R.string.setup_signal, signalWord(device.rssi)),
                                    style = MaterialTheme.typography.bodySmall,
                                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                                )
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
                        if (Permissions.hasBluetooth(context)) startScan() else permissions.launch(Permissions.bluetooth)
                    },
                    modifier = Modifier.fillMaxWidth(),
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

@Composable
internal fun Notice(text: String) {
    Text(text, style = MaterialTheme.typography.bodyMedium, color = MaterialTheme.colorScheme.error)
}
