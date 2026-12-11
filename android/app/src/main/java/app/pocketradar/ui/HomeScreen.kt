// Main screen: four tabs, each a page that scrolls. The device is the single
// source of truth: a change is sent to it, and the screen updates when the
// device answers with its new configuration.
package app.pocketradar.ui

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.Icon
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.NavigationBar
import androidx.compose.material3.NavigationBarItem
import androidx.compose.material3.NavigationBarItemDefaults
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.TopAppBar
import androidx.compose.material3.TopAppBarDefaults
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import app.pocketradar.R
import app.pocketradar.data.CardAssetInfo
import app.pocketradar.data.CardFiles
import app.pocketradar.gateway.Link
import app.pocketradar.gateway.RadarState
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

/** The tabs of the main screen, in the order of the bar at the bottom. */
enum class HomeTab(val label: Int, val icon: Int) {
    Status(R.string.tab_status, R.drawable.ic_tab_status),
    Alerts(R.string.tab_alerts, R.drawable.ic_alert_fly),
    Device(R.string.tab_device, R.drawable.ic_tab_device),
    Card(R.string.tab_card, R.drawable.ic_tab_card),
}

/** [startTab]: the tab shown first (the screens' pictures choose one). */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun HomeScreen(state: RadarState, startTab: HomeTab = HomeTab.Status) {
    val context = LocalContext.current
    // Saved, so that turning the phone stays on the same tab.
    var tab by rememberSaveable { mutableStateOf(startTab) }
    // What this build of the app can put on the card (read once, away from the main thread).
    val cardFiles by produceState(emptyList<CardAssetInfo>()) {
        value = withContext(Dispatchers.IO) { CardFiles.available(context) }
    }

    Scaffold(
        containerColor = MaterialTheme.colorScheme.background,
        topBar = {
            TopAppBar(
                title = {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        Icon(
                            painterResource(R.drawable.ic_plane), null,
                            Modifier.size(22.dp), tint = MaterialTheme.colorScheme.primary,
                        )
                        Spacer(Modifier.width(10.dp))
                        Text(stringResource(R.string.app_name))
                    }
                },
                colors = TopAppBarDefaults.topAppBarColors(containerColor = MaterialTheme.colorScheme.background),
            )
        },
        bottomBar = {
            NavigationBar(containerColor = MaterialTheme.colorScheme.surfaceContainer) {
                HomeTab.entries.forEach { item ->
                    // The alerts are amber, as on the device; the rest is green.
                    val alerts = item == HomeTab.Alerts
                    NavigationBarItem(
                        selected = tab == item,
                        onClick = { tab = item },
                        icon = { Icon(painterResource(item.icon), null) },
                        label = { Text(stringResource(item.label)) },
                        colors = NavigationBarItemDefaults.colors(
                            selectedIconColor = if (alerts) MaterialTheme.colorScheme.warning else MaterialTheme.colorScheme.primary,
                            selectedTextColor = if (alerts) MaterialTheme.colorScheme.warning else MaterialTheme.colorScheme.primary,
                            indicatorColor = if (alerts) MaterialTheme.colorScheme.warningContainer
                            else MaterialTheme.colorScheme.primaryContainer,
                            unselectedIconColor = MaterialTheme.colorScheme.onSurfaceVariant,
                            unselectedTextColor = MaterialTheme.colorScheme.onSurfaceVariant,
                        ),
                    )
                }
            }
        },
    ) { padding ->
        val config = state.config
        val connected = config != null && state.link == Link.Connected
        when (tab) {
            HomeTab.Status -> StatusPage(state, padding)
            HomeTab.Alerts -> {
                val alerts = state.routeAlerts
                if (connected && alerts != null) AlertsPage(alerts, padding) else NotYet(connected, padding)
            }
            HomeTab.Device -> if (config != null && connected) DevicePage(state, config, padding) else NotYet(false, padding)
            HomeTab.Card -> {
                val card = state.card
                if (connected && card != null) CardPage(state, card, cardFiles, padding) else NotYet(connected, padding)
            }
        }
    }
}

/** A tab whose settings are not there yet: the device is not connected, or [connected] has still to tell them. */
@Composable
private fun NotYet(connected: Boolean, padding: PaddingValues) {
    Page(padding) {
        item {
            if (connected) {
                Box(Modifier.fillMaxWidth().padding(24.dp), contentAlignment = Alignment.Center) {
                    CircularProgressIndicator(Modifier.size(28.dp), strokeWidth = 2.dp)
                }
            } else {
                Text(
                    stringResource(R.string.settings_when_connected),
                    style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant,
                    modifier = Modifier.padding(horizontal = 4.dp, vertical = 8.dp),
                )
            }
        }
    }
}
