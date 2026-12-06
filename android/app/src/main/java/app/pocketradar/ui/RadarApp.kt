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

    // Opening the app with a known device starts the bridge, unless the user stopped it on
    // purpose. That choice is stored: this runs again at every rotation and theme change.
    // Without the Bluetooth permission start() only makes the screen say so.
    LaunchedEffect(state.deviceAddress) {
        if (!Radar.demo && state.deviceAddress != null && state.link == Link.Stopped && state.bridgeEnabled) {
            GatewayService.start(context)
        }
    }

    if (state.deviceAddress == null) SetupScreen() else HomeScreen(state)
}
