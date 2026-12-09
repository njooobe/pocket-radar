// What the app knows about the device, shared between the background service
// (which talks to it) and the screens (which show it and ask for changes).
package app.pocketradar.gateway

import android.content.Context
import androidx.core.content.edit
import app.pocketradar.ble.CardAction
import app.pocketradar.ble.CardFile
import app.pocketradar.ble.CardInfo
import app.pocketradar.ble.CardState
import app.pocketradar.ble.ConfigWriter
import app.pocketradar.ble.DeviceConfig
import app.pocketradar.ble.DeviceStatus
import app.pocketradar.ble.FileStatus
import app.pocketradar.ble.Place
import app.pocketradar.ble.RouteAlerts
import app.pocketradar.ble.applyConfig
import app.pocketradar.ble.encodeCardAsk
import app.pocketradar.ble.encodeRouteAlertsSet
import app.pocketradar.ble.ViewRequest
import app.pocketradar.ble.CardData
import app.pocketradar.data.CardAsset
import app.pocketradar.data.DataEntry
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update

enum class Link {
    Stopped,          // the bridge is off
    BluetoothOff,
    NoPermission,     // the Bluetooth permission was not granted
    Searching,        // waiting for the device to be in range
    Resting,          // the device said it does not need the phone and switched Bluetooth off
    Pairing,          // the phone is asking for the code
    PairingFailed,
    Unrecognised,     // the device no longer knows this phone: pair again
    Connected,
}

data class RadarState(
    val deviceName: String? = null,
    val deviceAddress: String? = null,
    val link: Link = Link.Stopped,
    val status: DeviceStatus? = null,
    val config: DeviceConfig? = null,
    val view: ViewRequest? = null,
    val aircraftSent: Int? = null,       // size of the latest snapshot sent, null if none yet
    val lastSentAtMs: Long = 0,
    val internetOk: Boolean = true,      // the last download worked
    val locationNeeded: Boolean = false, // the device follows the phone but the app may not read the position
    val bridgeEnabled: Boolean = true,   // false after the user stopped the bridge: do not start it again unasked
    val card: CardInfo? = null,          // the device's SD card, as it last described it
    val cardTransfer: CardTransfer? = null, // the file going to the card, or the last one that went
    val dataList: List<DataEntry>? = null,  // the project's list of files for the card; null until it has come
    val dataListFailed: Boolean = false,    // the last try to read it found no internet
    val routeAlerts: RouteAlerts? = null,   // the device's route alerts; null until it has told them
)

/** How a file is getting to the card. */
enum class CardStage {
    /** The phone is downloading it from the project's releases; then it copies it. */
    DOWNLOADING,

    /** The phone is sending it to the card over Bluetooth. */
    COPYING,

    /** The device is downloading it by itself, over its Wi-Fi. */
    DEVICE,
}

/** A file on its way to the device's card, under the [name] it has there. */
data class CardTransfer(
    val name: String,
    val size: Long,
    val written: Long = 0,           // bytes downloaded (while DOWNLOADING), or on the card so far
    val bytesPerSec: Long = 0,       // 0 until measured
    val result: FileStatus? = null,  // how it ended; null while it goes on
    val stage: CardStage = CardStage.COPYING,
) {
    val running: Boolean get() = result == null
}

/** What the screens ask of the service about the card's files. */
internal sealed interface CardCommand {
    data class Send(val asset: CardAsset) : CardCommand
    data class Fetch(val entries: List<DataEntry>) : CardCommand
    data object CheckList : CardCommand
    data object Stop : CardCommand
}

object Radar {
    private const val PREFS = "radar"
    private const val KEY_ADDRESS = "address"
    private const val KEY_NAME = "name"
    private const val KEY_BRIDGE = "bridge"

    private val mutableState = MutableStateFlow(RadarState())
    val state: StateFlow<RadarState> = mutableState

    /** Messages for the device, consumed by the service while it is connected. */
    internal val outbox = Channel<ByteArray>(Channel.UNLIMITED)

    /** Files to send to the card, or to stop sending, consumed by the service. */
    internal val cardCommands = Channel<CardCommand>(Channel.UNLIMITED)

    internal fun update(change: (RadarState) -> RadarState) = mutableState.update(change)

    fun load(context: Context) {
        val prefs = context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
        update {
            it.copy(
                deviceAddress = prefs.getString(KEY_ADDRESS, null),
                deviceName = prefs.getString(KEY_NAME, null),
                bridgeEnabled = prefs.getBoolean(KEY_BRIDGE, true),
            )
        }
    }

    /**
     * Remembers whether the user wants the bridge running. It is stored, not
     * just kept in memory, because the screen is rebuilt on every rotation
     * and the whole app after the system reclaims it: neither may undo a "stop".
     */
    internal fun setBridgeEnabled(context: Context, enabled: Boolean) {
        if (demo) return
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit { putBoolean(KEY_BRIDGE, enabled) }
        update { it.copy(bridgeEnabled = enabled) }
    }

    fun saveDevice(context: Context, address: String, name: String?) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit {
            putString(KEY_ADDRESS, address)
            putString(KEY_NAME, name)
            putBoolean(KEY_BRIDGE, true)
        }
        update { RadarState(deviceAddress = address, deviceName = name) }
    }

    fun forgetDevice(context: Context) {
        context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).edit { clear() }
        update { RadarState() }
    }

    /** Changes settings on the device. It answers with its new configuration, which updates [state]. */
    fun configure(build: ConfigWriter.() -> Unit) {
        val writer = ConfigWriter().apply(build)
        if (writer.isEmpty()) return
        val message = writer.build()
        // Show the change at once; the device's answer then confirms or corrects it.
        update { it.copy(config = it.config?.let { current -> applyConfig(current, message, 1) }) }
        if (!demo) outbox.trySend(message)
    }

    /** Replaces the device's route alerts. It answers with what it keeps, which updates [state]. */
    fun setRouteAlerts(alerts: RouteAlerts) {
        update { it.copy(routeAlerts = alerts) }  // at once; the device's answer then confirms it
        if (!demo) outbox.trySend(encodeRouteAlertsSet(alerts))
    }

    /** Copies one of the app's files to the device's card; [RadarState.cardTransfer] follows it. */
    fun sendToCard(asset: CardAsset) {
        if (!demo) cardCommands.trySend(CardCommand.Send(asset))
    }

    /**
     * Brings to the card the files of the project's list it lacks ([entries]).
     * A device with Wi-Fi downloads them by itself, which is several times
     * faster; otherwise the phone downloads each and sends it over Bluetooth.
     */
    fun downloadToCard(entries: List<DataEntry>) {
        val first = entries.firstOrNull() ?: return
        if (demo) return
        if (state.value.status?.wifiUp == true) {
            // The device says how it goes (FileState); until its first word, this.
            update { it.copy(cardTransfer = CardTransfer(first.name, first.size, stage = CardStage.DEVICE)) }
            outbox.trySend(encodeCardAsk(CardAction.DOWNLOAD))
        } else {
            cardCommands.trySend(CardCommand.Fetch(entries))
        }
    }

    /** Reads the project's list of files again (after a try that found no internet). */
    fun checkDataList() {
        if (!demo) cardCommands.trySend(CardCommand.CheckList)
    }

    /** Stops the file going to the card; the device throws away what it had of it. */
    fun stopSendingToCard() {
        if (!demo) cardCommands.trySend(CardCommand.Stop)
    }

    /**
     * Something for the card: format, eject, mount, delete [name], install the firmware
     * waiting on it. When it is done the device describes the card again ([RadarState.card]).
     */
    fun cardAction(action: CardAction, name: String = "") {
        if (demo) return
        // How the last file ended no longer describes the card.
        update { if (it.cardTransfer?.running == false) it.copy(cardTransfer = null) else it }
        outbox.trySend(encodeCardAsk(action, name))
    }

    /** Fills the state with a made-up connected device, to look at the screens without one. */
    fun startDemo() {
        demo = true
        update {
            RadarState(
                deviceName = "Pocket Radar",
                deviceAddress = "00:00:00:00:00:00",
                link = Link.Connected,
                status = DeviceStatus(
                    protocol = 1, firmware = "0.2.0", batteryPct = 78, wifiUp = true, charging = false, mapOk = true,
                    card = true, mapOnCard = true,
                ),
                config = DeviceConfig(
                    places = listOf(Place("ROME", 41.9028, 12.4964), Place("MILAN", 45.4642, 9.19)),
                    wifiNetworks = listOf("Home"),
                    timezone = "CET-1CEST,M3.5.0,M10.5.0/3",
                ),
                view = ViewRequest(41.9028, 12.4964, 66, 8, wantTraffic = false, followPhone = false),
                routeAlerts = RouteAlerts(),
                card = CardInfo(
                    state = CardState.READY, sizeMb = 3780, freeMb = 3758, firmware = "",
                    files = listOf(
                        CardFile("basemap.prmap", 22_269_652), CardFile("aircraft.prair", 259_104),
                        CardFile("relief.prrel", 105_019_674), CardFile("log.txt", 48_213),
                    ),
                    data = listOf(
                        CardData("basemap.prmap", 2, 22_269_652, 0xf7976dcbL),
                        CardData("aircraft.prair", 1, 259_104, 0x37248719L),
                        CardData("relief.prrel", 1, 105_019_674, 0x31411b68L),
                    ),
                ),
                dataList = listOf(
                    DataEntry("basemap.prmap", 2, 22_269_652, 0xf7976dcbL, "https://example.org/basemap.prmap"),
                    DataEntry("aircraft.prair", 1, 259_104, 0x37248719L, "https://example.org/aircraft.prair"),
                    DataEntry("relief.prrel", 1, 105_019_674, 0x31411b68L, "https://example.org/relief.prrel"),
                ),
            )
        }
    }

    var demo = false
        private set
}
