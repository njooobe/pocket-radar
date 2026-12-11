// The Alerts tab: the route alerts, the "BZZ" the device shows when a chosen
// flight passes close by. Amber, as on the device.
package app.pocketradar.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.painterResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.unit.dp
import app.pocketradar.R
import app.pocketradar.ble.AlertIcon
import app.pocketradar.ble.Proto
import app.pocketradar.ble.RouteAlertRule
import app.pocketradar.ble.RouteAlerts
import app.pocketradar.gateway.Radar
import java.util.Locale

@Composable
internal fun AlertsPage(alerts: RouteAlerts, padding: PaddingValues) {
    Page(padding) {
        item { RouteAlertsCard(alerts) }
    }
}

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
    val amber = MaterialTheme.colorScheme.warning
    Section(R.string.route_alerts_title, R.string.route_alerts_explain, accent = amber) {
        SwitchRow(
            label = stringResource(R.string.route_alerts_on),
            checked = alerts.enabled,
            accent = amber,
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
            TextButton(
                onClick = { editing = NEW_ALERT },
                colors = ButtonDefaults.textButtonColors(contentColor = amber),
            ) { Text(stringResource(R.string.route_alerts_add)) }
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
        Box(
            Modifier.padding(end = 12.dp).size(40.dp)
                .background(MaterialTheme.colorScheme.warningContainer, MaterialTheme.shapes.medium),
            contentAlignment = Alignment.Center,
        ) {
            Icon(painterResource(rule.icon.drawable), null, Modifier.size(28.dp), tint = MaterialTheme.colorScheme.warning)
        }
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
            Icon(painterResource(R.drawable.ic_delete), stringResource(R.string.delete), tint = MaterialTheme.colorScheme.error)
        }
    }
}
