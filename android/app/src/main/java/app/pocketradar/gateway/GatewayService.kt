// The bridge: keeps the Bluetooth link to the device alive and feeds it what
// it asks for (aircraft, routes, the phone's position, the time zone).
// Runs as a foreground service so that it keeps working with the screen off.
package app.pocketradar.gateway

import android.Manifest
import android.annotation.SuppressLint
import android.app.Notification
import android.app.NotificationChannel
import android.app.NotificationManager
import android.app.PendingIntent
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothManager
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.content.pm.ServiceInfo
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.IBinder
import android.os.PowerManager
import android.os.SystemClock
import android.util.Log
import androidx.core.app.NotificationCompat
import androidx.core.app.ServiceCompat
import androidx.core.content.ContextCompat
import androidx.lifecycle.LifecycleService
import androidx.lifecycle.lifecycleScope
import app.pocketradar.MainActivity
import app.pocketradar.R
import app.pocketradar.ble.CardAction
import app.pocketradar.ble.CardInfo
import app.pocketradar.ble.CardState
import app.pocketradar.ble.ConfigWriter
import app.pocketradar.ble.DeviceMessage
import app.pocketradar.ble.FileSender
import app.pocketradar.ble.FileState
import app.pocketradar.ble.FileStatus
import app.pocketradar.ble.Proto
import app.pocketradar.ble.RadarLink
import app.pocketradar.ble.RouteInfo
import app.pocketradar.ble.ViewRequest
import app.pocketradar.ble.encodeCardAsk
import app.pocketradar.ble.encodeHello
import app.pocketradar.ble.encodeLocation
import app.pocketradar.ble.encodeRoute
import app.pocketradar.ble.encodeTraffic
import app.pocketradar.ble.nearestAircraft
import app.pocketradar.data.AdsbApi
import app.pocketradar.data.CardAsset
import app.pocketradar.data.CardFiles
import app.pocketradar.data.DataEntry
import app.pocketradar.data.DataList
import app.pocketradar.data.PosixTimeZone
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.isActive
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import java.io.File
import java.time.ZoneId
import java.util.TimeZone

class GatewayService : LifecycleService(), RadarLink.Listener {

    private lateinit var link: RadarLink
    private var helloJob: Job? = null
    private var trafficJob: Job? = null
    private var greeted = false            // the device answered Hello on this connection
    private var deviceResting = false      // its last word was "I do not need the phone": it left on purpose
    private var timezoneSent = false
    private var silentConnections = 0      // connections that ended without the device ever answering
    private var previousState = RadarLink.State.Disconnected
    private var view: ViewRequest? = null
    /** What to download right now; null while the device needs nothing from the phone. */
    private val trafficRequest = MutableStateFlow<ViewRequest?>(null)
    private var lastRoundAt = 0L  // when the latest download of the aircraft started (elapsed realtime)
    private var wakeLock: PowerManager.WakeLock? = null
    private var stopping = false           // being destroyed: the notification must not come back
    private var locationActive = false
    private var lastSentLocation: Location? = null
    // The file going to the card (see the "card files" section).
    private var sender: FileSender? = null
    private var fetchJob: Job? = null                 // a file of the project's list being downloaded, to be sent
    private val fetchQueue = ArrayDeque<DataEntry>()  // the ones to bring after it
    private var listJob: Job? = null
    private var listReadAtMs = 0L
    private var deviceRateFromMs = 0L                 // for the speed of a file the device downloads by itself
    private var deviceRateFromBytes = 0L
    private var fileWatch: Job? = null
    private var lastFileNewsMs = 0L      // when the device last said something about the file
    private var rateFromMs = 0L          // the speed is measured from here...
    private var rateFromBytes = 0L       // ...and this many bytes on the card
    private var lastProgressShownMs = 0L
    private var cardWakeLock: PowerManager.WakeLock? = null

    override fun onBind(intent: Intent): IBinder? {
        super.onBind(intent)
        return null
    }

    override fun onCreate() {
        super.onCreate()
        // Recreated by the system in a new process (the old one was killed): the
        // screens, which normally read the saved device, have not run.
        if (Radar.state.value.deviceAddress == null) Radar.load(this)
        link = RadarLink(this, this)
        wakeLock = getSystemService(PowerManager::class.java)
            ?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "pocketradar:traffic")
            ?.apply { setReferenceCounted(false) }
        cardWakeLock = getSystemService(PowerManager::class.java)
            ?.newWakeLock(PowerManager.PARTIAL_WAKE_LOCK, "pocketradar:card")
            ?.apply { setReferenceCounted(false) }
        getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel(CHANNEL, getString(R.string.notification_channel), NotificationManager.IMPORTANCE_LOW)
        )
        registerReceiver(bluetoothReceiver, IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED))
        lifecycleScope.launch {
            for (message in Radar.outbox) {
                if (!link.send(message)) Log.i(TAG, "setting dropped: the device is not connected")
            }
        }
        lifecycleScope.launch {
            for (command in Radar.cardCommands) {
                when (command) {
                    is CardCommand.Send -> startFile(command.asset)
                    is CardCommand.Fetch -> startFetch(command.entries)
                    CardCommand.CheckList -> readDataList(force = true)
                    CardCommand.Stop -> stopFile()
                }
            }
        }
        // The pieces of a file go out a few at a time, as the link takes them, so
        // that aircraft and settings never wait behind a whole window of them.
        lifecycleScope.launch { link.queue.collect { if (it <= FILE_QUEUE_LOW) pumpFile() } }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        super.onStartCommand(intent, flags, startId)
        if (intent?.action == ACTION_STOP) {
            Radar.setBridgeEnabled(this, false)  // "Stop" on the notification: stays stopped
            stopSelf()
            return START_NOT_STICKY
        }
        goForeground()
        if (intent?.action == ACTION_REPAIR) silentConnections = 0
        // "Now": the user is looking at the app. While the link only waits in the
        // background, start over with a direct attempt, which finds a device that is
        // calling within a second or two (the background wait can take a minute).
        val now = intent?.action == ACTION_NOW && link.state == RadarLink.State.Connecting
        if (link.state == RadarLink.State.Disconnected || link.state == RadarLink.State.PairingFailed ||
            intent?.action == ACTION_REPAIR || now
        ) {
            connect()
        }
        updateLocationUpdates()
        return START_STICKY
    }

    override fun onDestroy() {
        stopping = true
        unregisterReceiver(bluetoothReceiver)
        stopLocationUpdates()
        link.release()  // reports "disconnected", which must not write the notification again
        releaseWakeLock()
        cardWakeLock?.let { if (it.isHeld) it.release() }
        ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
        getSystemService(NotificationManager::class.java).cancel(NOTIFICATION_ID)
        Radar.update {
            it.copy(
                link = Link.Stopped, status = null, config = null, view = null, aircraftSent = null, card = null,
                cardTransfer = null, routeAlerts = null,
            )
        }
        super.onDestroy()
    }

    // ------------------------------------------------------------- link ----

    @SuppressLint("MissingPermission")
    private fun connect() {
        val address = Radar.state.value.deviceAddress
        val adapter = getSystemService(BluetoothManager::class.java)?.adapter
        when {
            address == null -> stopSelf()
            !hasPermission(Manifest.permission.BLUETOOTH_CONNECT) -> showIdle(Link.NoPermission)
            adapter == null || !adapter.isEnabled -> showIdle(Link.BluetoothOff)
            else -> link.connect(adapter.getRemoteDevice(address))
        }
    }

    /** A reason for not being connected that does not come from the link itself. */
    private fun showIdle(reason: Link) {
        Radar.update { it.copy(link = reason) }
        refreshNotification()
    }

    private val bluetoothReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            when (intent.getIntExtra(BluetoothAdapter.EXTRA_STATE, BluetoothAdapter.ERROR)) {
                BluetoothAdapter.STATE_ON -> connect()
                BluetoothAdapter.STATE_OFF -> {
                    // The reason first: disconnect() publishes the state and keeps it.
                    Radar.update { it.copy(link = Link.BluetoothOff) }
                    link.disconnect()
                    refreshNotification()  // disconnect() is silent when nothing was connected
                }
            }
        }
    }

    override fun onLinkState(state: RadarLink.State) {
        helloJob?.cancel()
        trafficJob?.cancel()
        if (state == RadarLink.State.Ready) {
            greeted = false
            timezoneSent = false
            helloJob = lifecycleScope.launch { helloLoop() }
            // A new View (another place, another zoom, display off, Wi-Fi back) cancels the
            // download in progress: its answer would be for something the device no longer shows.
            trafficJob = lifecycleScope.launch {
                trafficRequest.collectLatest { wanted -> if (wanted != null) trafficLoop(wanted) }
            }
        } else {
            if (previousState == RadarLink.State.Ready && !greeted) {
                // Dropped before ever answering. If it keeps happening, the device has
                // forgotten this phone (it was reset) while the phone still has the old key.
                silentConnections++
            }
            greeted = false
            view = null
            // A file the device was downloading by itself goes on without us: at the
            // next connection its card says how it went.
            Radar.update { if (it.cardTransfer?.stage == CardStage.DEVICE) it.copy(cardTransfer = null) else it }
            updateTrafficRequest()
            stopLocationUpdates()
        }
        previousState = state
        publishLink()
    }

    override fun onDroppedBeforeReady() {
        silentConnections++
        publishLink()
    }

    /** Works out what the screens and the notification should say, and says it. */
    private fun publishLink() {
        val state = link.state
        val unrecognised = silentConnections >= SILENT_CONNECTIONS_BEFORE_REPAIR
        val shown = when (state) {
            RadarLink.State.Ready -> when {
                greeted -> Link.Connected
                unrecognised -> Link.Unrecognised  // connected at last, but still not answering
                else -> Link.Searching
            }
            RadarLink.State.Pairing -> Link.Pairing
            RadarLink.State.PairingFailed -> Link.PairingFailed
            RadarLink.State.KeyMissing -> Link.Unrecognised  // the system said so outright
            RadarLink.State.Connecting -> when {
                unrecognised -> Link.Unrecognised
                deviceResting -> Link.Resting
                else -> Link.Searching
            }
            RadarLink.State.Disconnected -> Radar.state.value.link.takeIf {
                it == Link.BluetoothOff || it == Link.NoPermission
            } ?: if (deviceResting) Link.Resting else Link.Searching
        }
        Radar.update {
            if (state == RadarLink.State.Ready) it.copy(link = shown)
            else it.copy(
                link = shown, status = null, config = null, view = null, aircraftSent = null, card = null,
                routeAlerts = null,
            )
        }
        refreshNotification()
    }

    private suspend fun helloLoop() {
        // Right after the connection the link may not be encrypted yet and the
        // device ignores what it receives: repeat until it answers.
        var unanswered = 0
        while (!greeted) {
            if (unanswered >= HELLOS_BEFORE_RECONNECT) {
                // Connected, set up, and still nothing: the device does not accept this
                // phone and the system left the connection open anyway. Start over;
                // onLinkState counts it, and after a few the screen offers to pair again.
                Log.w(TAG, "no answer to $unanswered greetings: reconnecting")
                link.reconnect()
                return
            }
            val offsetMin = TimeZone.getDefault().getOffset(System.currentTimeMillis()) / 60000
            link.send(encodeHello(System.currentTimeMillis() / 1000, offsetMin))
            unanswered++
            delay(HELLO_PERIOD_MS)
        }
    }

    override fun onMessage(message: DeviceMessage) {
        when (message) {
            is DeviceMessage.Status -> {
                val firstAnswer = !greeted
                greeted = true
                silentConnections = 0
                deviceResting = message.status.resting
                Radar.update { it.copy(status = message.status, link = Link.Connected) }
                updateTrafficRequest()
                refreshNotification()
                if (firstAnswer) {
                    // Once per connection: what is on the card, and the file that was on
                    // its way when the link dropped, which goes on from where the device got.
                    link.send(encodeCardAsk(CardAction.INFO))
                    announceFile()
                }
            }
            is DeviceMessage.Config -> {
                Radar.update { it.copy(config = message.config) }
                // Keep the device clock in the phone's time zone, daylight saving rules included.
                val wanted = PosixTimeZone.of(ZoneId.systemDefault())
                if (!timezoneSent && message.config.timezone != wanted) {
                    timezoneSent = true
                    link.send(ConfigWriter().timezone(wanted).build())
                }
            }
            is DeviceMessage.View -> {
                view = message.view
                Radar.update { it.copy(view = message.view) }
                updateTrafficRequest()
                updateLocationUpdates()
            }
            is DeviceMessage.RouteRequest -> lifecycleScope.launch {
                val route = withContext(Dispatchers.IO) { AdsbApi.fetchRoute(message.callsign) }
                // No answer from the service counts as "unknown": the device stops waiting.
                link.send(encodeRoute(route ?: RouteInfo(message.callsign, found = false)))
            }
            is DeviceMessage.File -> onFileState(message.state)
            is DeviceMessage.Card -> {
                Radar.update { it.copy(card = message.info) }
                if (message.info.state == CardState.READY && message.info.data.isNotEmpty()) readDataList(force = false)
            }
            is DeviceMessage.Alerts -> Radar.update { it.copy(routeAlerts = message.alerts) }
        }
    }

    private fun updateTrafficRequest() {
        trafficRequest.value = view?.takeIf { greeted && it.wantTraffic && it.refreshSec > 0 }
    }

    /** Downloads the aircraft for one view and sends them, round after round, until cancelled. */
    private suspend fun trafficLoop(wanted: ViewRequest) {
        try {
            // Slower than any setting allows: the device sleeps and only its route alerts
            // look. Its pace holds even when the view changes (the phone moves).
            if (wanted.refreshSec > SLOWEST_SETTING_SEC && lastRoundAt != 0L) {
                delay(lastRoundAt + wanted.refreshSec * 1000L - SystemClock.elapsedRealtime())
            }
            while (true) {
                // A foreground service does not keep the processor awake: with the phone in a
                // pocket this loop would stop and the device would be left with old aircraft.
                // Held only while there is something to download, and renewed at every round
                // so that it runs out by itself should the loop ever hang.
                wakeLock?.acquire(WAKE_LOCK_MS)
                val started = SystemClock.elapsedRealtime()
                lastRoundAt = started
                val aircraft = withContext(Dispatchers.IO) {
                    AdsbApi.fetchAircraft(wanted.lat, wanted.lon, wanted.radiusNm)
                }
                // The answer belongs to the view it was asked for: if the device has moved on
                // meanwhile it must not be sent. The cancellation is normally on its way; this
                // waits for it, or goes round again should the device return to this very view
                // before the change was noticed (in which case nothing would restart the loop).
                if (trafficRequest.value != wanted) {
                    trafficRequest.first { it == wanted }
                    continue
                }
                if (aircraft == null) {
                    Radar.update { it.copy(internetOk = false) }
                } else if (link.queue.value < MAX_BACKLOG_PACKETS) {  // else the link is behind: skip this one
                    val nearest = nearestAircraft(aircraft, wanted.lat, wanted.lon)
                    encodeTraffic(nearest).forEach { link.send(it) }
                    Radar.update {
                        it.copy(aircraftSent = nearest.size, lastSentAtMs = System.currentTimeMillis(), internetOk = true)
                    }
                }
                val period = wanted.refreshSec * 1000L
                delay((period - (SystemClock.elapsedRealtime() - started)).coerceIn(1000, period))
            }
        } finally {
            releaseWakeLock()
        }
    }

    private fun releaseWakeLock() {
        wakeLock?.let { if (it.isHeld) it.release() }
    }

    // ------------------------------------------------------- card files ----
    // The rules are in protocol/ble-protocol.md, "Files for the card"; FileSender
    // keeps the accounts. A file survives a dropped link: on the next connection
    // it is announced again and goes on from where the device got.

    private suspend fun startFile(asset: CardAsset) {
        if (sender != null || fetchJob?.isActive == true) return  // one at a time: the screen offers no second meanwhile
        val bytes = withContext(Dispatchers.IO) { CardFiles.read(this@GatewayService, asset) }
        if (bytes == null) {
            Log.w(TAG, "${asset.fileName} is not in this build of the app")
            return
        }
        sendBytes(asset.fileName, bytes)
    }

    private suspend fun sendBytes(name: String, bytes: ByteArray) {
        val file = withContext(Dispatchers.Default) { FileSender(name, bytes) }  // the checksum takes a moment
        sender = file
        Radar.update { it.copy(cardTransfer = CardTransfer(name, file.size)) }
        announceFile()
        fileWatch = lifecycleScope.launch { watchFile(file) }
    }

    // The files that are not inside the app (the detailed map): the project's list
    // says which there are, and the phone brings them when the device has no Wi-Fi
    // of its own to do it with. See protocol/ble-protocol.md, "Files the device downloads".

    /** Reads the project's list; without [force], only if the one in hand is not fresh. */
    private fun readDataList(force: Boolean) {
        if (listJob?.isActive == true) return
        val fresh = Radar.state.value.dataList != null && SystemClock.elapsedRealtime() - listReadAtMs < LIST_FRESH_MS
        if (fresh && !force) return
        listJob = lifecycleScope.launch {
            val list = withContext(Dispatchers.IO) { DataList.fetch() }
            if (list != null) listReadAtMs = SystemClock.elapsedRealtime()
            // A list that did not come leaves the one before: what it said still holds.
            Radar.update { it.copy(dataList = list ?: it.dataList, dataListFailed = list == null) }
        }
    }

    private fun startFetch(entries: List<DataEntry>) {
        if (sender != null || fetchJob?.isActive == true) return
        fetchQueue.clear()
        fetchQueue.addAll(entries)
        fetchNext()
    }

    /** Downloads the next file waiting, into the app's cache, then sends it to the card. */
    private fun fetchNext() {
        val entry = fetchQueue.removeFirstOrNull() ?: return
        Radar.update { it.copy(cardTransfer = CardTransfer(entry.name, entry.size, stage = CardStage.DOWNLOADING)) }
        refreshNotification()
        fetchJob = lifecycleScope.launch {
            val target = File(cacheDir, entry.name)
            var shownMs = 0L
            val whole = withContext(Dispatchers.IO) {
                DataList.download(entry, target) { done ->
                    val now = SystemClock.elapsedRealtime()
                    if (now - shownMs >= PROGRESS_SHOWN_MS) {
                        shownMs = now
                        cardWakeLock?.acquire(CARD_WAKE_LOCK_MS)  // a screen in a pocket must not stop it halfway
                        Radar.update { state ->
                            val transfer = state.cardTransfer?.takeIf { it.stage == CardStage.DOWNLOADING && it.running }
                            if (transfer == null) state else state.copy(cardTransfer = transfer.copy(written = done))
                        }
                    }
                    isActive  // stopped from the screen: no more of it
                }
            }
            val bytes = if (whole) withContext(Dispatchers.IO) { runCatching { target.readBytes() }.getOrNull() } else null
            if (bytes == null) {
                fetchQueue.clear()
                cardWakeLock?.let { if (it.isHeld) it.release() }
                Log.i(TAG, "${entry.name}: the download did not complete")
                Radar.update { it.copy(cardTransfer = it.cardTransfer?.copy(result = FileStatus.NO_ANSWER)) }
                refreshNotification()
                return@launch
            }
            sendBytes(entry.name, bytes)
        }
    }

    /** A file the device downloads by itself (asked from here, or from its own menu): how far it is. */
    private fun onDeviceDownload(state: FileState) {
        val now = SystemClock.elapsedRealtime()
        Radar.update {
            val current = it.cardTransfer
            // A file of the phone's own on its way is not this one.
            if (current != null && current.running && current.stage != CardStage.DEVICE) return@update it
            val asked = current != null && current.running
            when {
                // No file: there was nothing to download, or it could not even start.
                state.name.isEmpty() -> when {
                    !asked -> it
                    state.status == FileStatus.DONE -> it.copy(cardTransfer = null)
                    else -> it.copy(cardTransfer = current?.copy(result = state.status))
                }
                state.status.final -> it.copy(
                    cardTransfer = CardTransfer(state.name, state.size, state.written, result = state.status, stage = CardStage.DEVICE),
                )
                else -> {
                    val same = current?.name == state.name && asked && state.written >= deviceRateFromBytes && deviceRateFromMs != 0L
                    if (!same) {
                        deviceRateFromMs = now
                        deviceRateFromBytes = state.written
                    }
                    val elapsed = now - deviceRateFromMs
                    val rate = if (same && elapsed >= RATE_AFTER_MS) (state.written - deviceRateFromBytes) * 1000 / elapsed
                    else current?.bytesPerSec?.takeIf { same } ?: 0
                    it.copy(cardTransfer = CardTransfer(state.name, state.size, state.written, rate, stage = CardStage.DEVICE))
                }
            }
        }
        if (state.status.final) deviceRateFromMs = 0
        refreshNotification()
    }

    /** Announces the file going to the card, if there is one: the device answers with where it is. */
    private fun announceFile() {
        val file = sender ?: return
        val now = SystemClock.elapsedRealtime()
        lastFileNewsMs = now
        rateFromMs = now
        rateFromBytes = file.written
        cardWakeLock?.acquire(CARD_WAKE_LOCK_MS)
        if (greeted) link.send(file.begin())
    }

    private fun onFileState(state: FileState) {
        if (state.byDevice) {
            onDeviceDownload(state)
            return
        }
        val file = sender ?: return
        when (file.onState(state)) {
            FileSender.Reaction.NOT_MINE -> return
            FileSender.Reaction.ANNOUNCE_AGAIN -> {
                announceFile()
                return
            }
            FileSender.Reaction.NOTED -> Unit
        }
        val now = SystemClock.elapsedRealtime()
        lastFileNewsMs = now
        // A screen in a pocket must not stop it halfway; renewed as long as the file moves.
        cardWakeLock?.acquire(CARD_WAKE_LOCK_MS)
        if (file.phase == FileSender.Phase.FINISHED) {
            endFile(file.result ?: FileStatus.UNKNOWN)
            return
        }
        val elapsed = now - rateFromMs
        Radar.update {
            val transfer = it.cardTransfer ?: return@update it
            val rate = if (elapsed >= RATE_AFTER_MS) (file.written - rateFromBytes) * 1000 / elapsed else transfer.bytesPerSec
            it.copy(cardTransfer = transfer.copy(written = file.written, bytesPerSec = rate))
        }
        if (now - lastProgressShownMs >= PROGRESS_EVERY_MS) {
            lastProgressShownMs = now
            refreshNotification()
        }
        pumpFile()
    }

    /** Hands the link as many pieces as it should hold, and the device has room for. */
    private fun pumpFile() {
        val file = sender ?: return
        if (!greeted) return
        val maxData = link.maxMessageInOnePacket - Proto.FILE_DATA_HEADER
        while (link.queue.value < FILE_QUEUE_HIGH) {
            val piece = file.nextPiece(maxData) ?: return
            link.send(piece)
        }
    }

    /** No news for a while (an answer lost with a dropped piece): asking again costs nothing. */
    private suspend fun watchFile(file: FileSender) {
        while (sender === file) {
            delay(1000)
            if (sender === file && greeted && SystemClock.elapsedRealtime() - lastFileNewsMs > FILE_STALL_MS) {
                Log.i(TAG, "no news of ${file.name} from the device: announcing it again")
                announceFile()
            }
        }
    }

    private fun stopFile() {
        if (fetchJob?.isActive == true) {  // still coming from the internet: nothing has reached the device
            fetchJob?.cancel()
            fetchQueue.clear()
            cardWakeLock?.let { if (it.isHeld) it.release() }
            Radar.update { it.copy(cardTransfer = it.cardTransfer?.copy(result = FileStatus.CANCELLED)) }
            refreshNotification()
            return
        }
        if (sender == null) return
        // Not connected: the device throws the half file away when another one comes, or at its next start.
        link.send(encodeCardAsk(CardAction.CANCEL))
        endFile(FileStatus.CANCELLED)
    }

    private fun endFile(result: FileStatus) {
        val file = sender ?: return
        sender = null
        fileWatch?.cancel()
        fileWatch = null
        cardWakeLock?.let { if (it.isHeld) it.release() }
        Log.i(TAG, "${file.name}: $result")
        Radar.update { it.copy(cardTransfer = it.cardTransfer?.copy(written = file.written, result = result)) }
        refreshNotification()
        // A file downloaded for the card has done its job; the next one waiting, if any, follows it.
        if (result == FileStatus.DONE) {
            File(cacheDir, file.name).delete()
            fetchNext()
        } else {
            fetchQueue.clear()
        }
    }

    // --------------------------------------------------------- location ----

    private val locationListener = LocationListener { location -> sendLocation(location) }

    private fun sendLocation(location: Location) {
        val last = lastSentLocation
        if (last != null && last.distanceTo(location) < MIN_MOVE_METERS) return
        if (link.send(encodeLocation(location.latitude, location.longitude))) lastSentLocation = location
    }

    @SuppressLint("MissingPermission")
    private fun updateLocationUpdates() {
        val wanted = view?.followPhone == true
        val allowed = hasPermission(Manifest.permission.ACCESS_COARSE_LOCATION)
        Radar.update { it.copy(locationNeeded = wanted && !allowed) }
        if (!wanted || !allowed) {
            stopLocationUpdates()
            return
        }
        if (locationActive) return
        val manager = getSystemService(LocationManager::class.java) ?: return
        val provider = listOf(LocationManager.FUSED_PROVIDER, LocationManager.NETWORK_PROVIDER, LocationManager.GPS_PROVIDER)
            .firstOrNull { runCatching { manager.isProviderEnabled(it) }.getOrDefault(false) } ?: return
        lastSentLocation = null
        runCatching {
            manager.getLastKnownLocation(provider)?.let(::sendLocation)
            manager.requestLocationUpdates(provider, LOCATION_PERIOD_MS, MIN_MOVE_METERS, locationListener, mainLooper)
            locationActive = true
            goForeground()  // now also a location service
        }.onFailure { Log.w(TAG, "position not available", it) }
    }

    private fun stopLocationUpdates() {
        if (!locationActive) return
        getSystemService(LocationManager::class.java)?.removeUpdates(locationListener)
        locationActive = false
    }

    // ----------------------------------------------------- notification ----

    private fun hasPermission(name: String) =
        ContextCompat.checkSelfPermission(this, name) == PackageManager.PERMISSION_GRANTED

    private fun goForeground() {
        var types = ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE
        if (locationActive) types = types or ServiceInfo.FOREGROUND_SERVICE_TYPE_LOCATION
        runCatching { ServiceCompat.startForeground(this, NOTIFICATION_ID, buildNotification(), types) }
            .onFailure {
                // Not allowed right now (e.g. the app is in the background): keep the plain type.
                Log.w(TAG, "foreground start refused", it)
                runCatching {
                    ServiceCompat.startForeground(
                        this, NOTIFICATION_ID, buildNotification(), ServiceInfo.FOREGROUND_SERVICE_TYPE_CONNECTED_DEVICE,
                    )
                }
            }
    }

    private fun refreshNotification() {
        if (stopping) return
        getSystemService(NotificationManager::class.java).notify(NOTIFICATION_ID, buildNotification())
    }

    private fun buildNotification(): Notification {
        // While the link is down the file waits, and the notification says why.
        val transfer = Radar.state.value.cardTransfer?.takeIf { it.running && Radar.state.value.link == Link.Connected }
        val text = when (Radar.state.value.link) {
            Link.Connected -> R.string.notification_connected
            Link.Pairing -> R.string.notification_pairing
            Link.Resting -> R.string.notification_resting
            Link.BluetoothOff -> R.string.notification_bluetooth_off
            Link.PairingFailed -> R.string.link_pairing_failed
            Link.Unrecognised -> R.string.link_unrecognised
            Link.NoPermission -> R.string.link_no_permission
            else -> R.string.notification_searching
        }
        val open = PendingIntent.getActivity(
            this, 0, Intent(this, MainActivity::class.java), PendingIntent.FLAG_IMMUTABLE,
        )
        val stop = PendingIntent.getService(
            this, 1, Intent(this, GatewayService::class.java).setAction(ACTION_STOP), PendingIntent.FLAG_IMMUTABLE,
        )
        val builder = NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_plane)
            .setContentTitle(getString(R.string.app_name))
            .setContentText(getString(text))
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .addAction(0, getString(R.string.notification_stop), stop)
        if (transfer != null) {
            val percent = (transfer.written * 100 / transfer.size.coerceAtLeast(1)).toInt()
            val what = CardAsset.of(transfer.name)?.let { getString(it.label) } ?: transfer.name
            val line = when (transfer.stage) {
                CardStage.DOWNLOADING -> R.string.card_downloading
                CardStage.COPYING -> R.string.notification_card
                CardStage.DEVICE -> R.string.card_device_downloading
            }
            builder.setContentText(getString(line, what, percent))
                .setProgress(100, percent, false)
        }
        return builder.build()
    }

    companion object {
        private const val TAG = "Gateway"
        private const val CHANNEL = "bridge"
        private const val NOTIFICATION_ID = 1
        private const val ACTION_STOP = "app.pocketradar.STOP"
        private const val ACTION_REPAIR = "app.pocketradar.REPAIR"
        private const val ACTION_NOW = "app.pocketradar.NOW"
        private const val HELLO_PERIOD_MS = 2000L
        private const val HELLOS_BEFORE_RECONNECT = 5
        // Longer than one round at its slowest: a download that times out plus the longest pause.
        private const val WAKE_LOCK_MS = 2 * 60 * 1000L
        private const val SLOWEST_SETTING_SEC = 60  // the device's refresh setting goes up to this
        private const val SILENT_CONNECTIONS_BEFORE_REPAIR = 3
        private const val MAX_BACKLOG_PACKETS = 200
        private const val LOCATION_PERIOD_MS = 15000L
        private const val MIN_MOVE_METERS = 150f
        // A file's pieces waiting in the link: topped up to HIGH when down to LOW.
        private const val FILE_QUEUE_HIGH = 16
        private const val FILE_QUEUE_LOW = 8
        // The device answers every 16 KB: this much silence means something was lost.
        private const val FILE_STALL_MS = 5000L
        private const val RATE_AFTER_MS = 2000L
        private const val PROGRESS_EVERY_MS = 1000L
        private const val PROGRESS_SHOWN_MS = 250L          // a download from the internet: how often the screen hears of it
        private const val LIST_FRESH_MS = 10 * 60 * 1000L   // the project's list of files is not read again sooner
        // Renewed at every answer from the device: lapses by itself if the file stops moving.
        private const val CARD_WAKE_LOCK_MS = 60 * 1000L

        /**
         * Starts the bridge; false when it could not. Without the Bluetooth permission
         * nothing is started: the system refuses a "connected device" foreground service,
         * and then kills the app for having promised one. The screen asks for the
         * permission instead (Link.NoPermission).
         */
        fun start(context: Context): Boolean = launch(context, null)

        /** Connect again after the pairing was removed or failed. */
        fun reconnect(context: Context): Boolean = launch(context, ACTION_REPAIR)

        /** One quick, direct attempt instead of the patient wait in the background. */
        fun connectNow(context: Context): Boolean = launch(context, ACTION_NOW)

        private fun launch(context: Context, action: String?): Boolean {
            val allowed = ContextCompat.checkSelfPermission(context, Manifest.permission.BLUETOOTH_CONNECT) ==
                PackageManager.PERMISSION_GRANTED
            if (!allowed) {
                Radar.update { it.copy(link = Link.NoPermission) }
                return false
            }
            Radar.setBridgeEnabled(context, true)
            context.startForegroundService(Intent(context, GatewayService::class.java).setAction(action))
            return true
        }

        /** Stops the bridge until the user starts it again. */
        fun stop(context: Context) {
            Radar.setBridgeEnabled(context, false)
            context.stopService(Intent(context, GatewayService::class.java))
            // When it was not running (no permission) there is no onDestroy to say "stopped".
            Radar.update { if (it.link == Link.NoPermission) it.copy(link = Link.Stopped) else it }
        }
    }
}
