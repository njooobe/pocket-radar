package app.pocketradar.ui

import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.platform.LocalContext
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import app.pocketradar.gateway.GatewayService
import app.pocketradar.gateway.Link
import app.pocketradar.gateway.Radar

@Composable
fun RadarApp() {
    val context = LocalContext.current
    val state by Radar.state.collectAsStateWithLifecycle()

    // Opening the app with a known device starts the bridge, unless the user stopped it on purpose.
    LaunchedEffect(state.deviceAddress) {
        if (!Radar.demo && state.deviceAddress != null && state.link == Link.Stopped && Permissions.hasBluetooth(context)) {
            GatewayService.start(context)
        }
    }

    if (state.deviceAddress == null) SetupScreen() else HomeScreen(state)
}
