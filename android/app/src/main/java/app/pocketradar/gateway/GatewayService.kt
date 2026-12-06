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
import app.pocketradar.ble.ConfigWriter
import app.pocketradar.ble.DeviceMessage
import app.pocketradar.ble.RadarLink
import app.pocketradar.ble.RouteInfo
import app.pocketradar.ble.ViewRequest
import app.pocketradar.ble.encodeHello
import app.pocketradar.ble.encodeLocation
import app.pocketradar.ble.encodeRoute
import app.pocketradar.ble.encodeTraffic
import app.pocketradar.ble.nearestAircraft
import app.pocketradar.data.AdsbApi
import app.pocketradar.data.PosixTimeZone
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.collectLatest
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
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
    private var wakeLock: PowerManager.WakeLock? = null
    private var stopping = false           // being destroyed: the notification must not come back
    private var locationActive = false
    private var lastSentLocation: Location? = null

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
        getSystemService(NotificationManager::class.java).createNotificationChannel(
            NotificationChannel(CHANNEL, getString(R.string.notification_channel), NotificationManager.IMPORTANCE_LOW)
        )
        registerReceiver(bluetoothReceiver, IntentFilter(BluetoothAdapter.ACTION_STATE_CHANGED))
        lifecycleScope.launch {
            for (message in Radar.outbox) {
                if (!link.send(message)) Log.i(TAG, "setting dropped: the device is not connected")
            }
        }
    }

    override fun onStartCommand(intent: Intent?, flags: Int, startId: Int): Int {
        super.onStartCommand(intent, flags, startId)
        if (intent?.action == ACTION_STOP) {
            Radar.setBridgeEnabled(this, false)  // "Ferma" on the notification: stays stopped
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
        ServiceCompat.stopForeground(this, ServiceCompat.STOP_FOREGROUND_REMOVE)
        getSystemService(NotificationManager::class.java).cancel(NOTIFICATION_ID)
        Radar.update { it.copy(link = Link.Stopped, status = null, config = null, view = null, aircraftSent = null) }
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
            else it.copy(link = shown, status = null, config = null, view = null, aircraftSent = null)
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
                greeted = true
                silentConnections = 0
                deviceResting = message.status.resting
                Radar.update { it.copy(status = message.status, link = Link.Connected) }
                updateTrafficRequest()
                refreshNotification()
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
        }
    }

    private fun updateTrafficRequest() {
        trafficRequest.value = view?.takeIf { greeted && it.wantTraffic && it.refreshSec > 0 }
    }

    /** Downloads the aircraft for one view and sends them, round after round, until cancelled. */
    private suspend fun trafficLoop(wanted: ViewRequest) {
        try {
            while (true) {
                // A foreground service does not keep the processor awake: with the phone in a
                // pocket this loop would stop and the device would be left with old aircraft.
                // Held only while there is something to download, and renewed at every round
                // so that it runs out by itself should the loop ever hang.
                wakeLock?.acquire(WAKE_LOCK_MS)
                val started = SystemClock.elapsedRealtime()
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
                } else if (link.queuedPackets < MAX_BACKLOG_PACKETS) {  // else the link is behind: skip this one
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
        return NotificationCompat.Builder(this, CHANNEL)
            .setSmallIcon(R.drawable.ic_plane)
            .setContentTitle(getString(R.string.app_name))
            .setContentText(getString(text))
            .setContentIntent(open)
            .setOngoing(true)
            .setOnlyAlertOnce(true)
            .addAction(0, getString(R.string.notification_stop), stop)
            .build()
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
        private const val SILENT_CONNECTIONS_BEFORE_REPAIR = 3
        private const val MAX_BACKLOG_PACKETS = 200
        private const val LOCATION_PERIOD_MS = 15000L
        private const val MIN_MOVE_METERS = 150f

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
