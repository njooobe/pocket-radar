// The Bluetooth connection to one device: connect, pair, exchange messages,
// reconnect when the device comes back in range.
package app.pocketradar.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import kotlinx.coroutines.CompletableDeferred
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.channels.Channel
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import java.util.UUID
import java.util.concurrent.atomic.AtomicInteger

/**
 * Everything here runs on the main thread: Bluetooth callbacks are delivered
 * there (see [connectGatt]) and so are the coroutines.
 * The caller must hold BLUETOOTH_CONNECT.
 */
@SuppressLint("MissingPermission")
class RadarLink(private val context: Context, private val listener: Listener) {

    enum class State {
        Disconnected,   // not trying
        Connecting,     // looking for the device, or setting the connection up
        Pairing,        // waiting for the user to type the code
        PairingFailed,  // wrong code or cancelled: needs a manual retry
        Ready,          // messages can flow
    }

    interface Listener {
        fun onLinkState(state: State)
        fun onMessage(message: DeviceMessage)
    }

    private val handler = Handler(Looper.getMainLooper())
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val reassembler = Reassembler()
    private var outbox = Channel<ByteArray>(Channel.UNLIMITED)
    private val backlog = AtomicInteger(0)

    private var device: BluetoothDevice? = null
    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var mtu = DEFAULT_MTU
    private var writer: Job? = null
    private var pendingWrite: CompletableDeferred<Int>? = null
    private var wantConnection = false
    private var everConnected = false
    private var setupStarted = false

    var state = State.Disconnected
        private set

    /** Packets waiting to go out: a growing number means the link is slower than the data. */
    val queuedPackets: Int get() = backlog.get()

    // ------------------------------------------------------------ control ----

    fun connect(target: BluetoothDevice) {
        disconnect()
        device = target
        wantConnection = true
        everConnected = false
        context.registerReceiver(bondReceiver, IntentFilter(BluetoothDevice.ACTION_BOND_STATE_CHANGED))
        open()
    }

    fun disconnect() {
        if (device != null) runCatching { context.unregisterReceiver(bondReceiver) }
        wantConnection = false
        handler.removeCallbacksAndMessages(null)
        closeGatt()
        device = null
        setState(State.Disconnected)
    }

    fun release() {
        disconnect()
        scope.cancel()
    }

    /** Queues a message. Returns false when the link is not ready. */
    fun send(message: ByteArray): Boolean {
        if (state != State.Ready) return false
        for (packet in fragment(message, mtu - 3)) {
            backlog.incrementAndGet()
            outbox.trySend(packet)
        }
        return true
    }

    // --------------------------------------------------------- connection ----

    private fun open() {
        val target = device ?: return
        setState(if (target.bondState == BluetoothDevice.BOND_BONDING) State.Pairing else State.Connecting)
        setupStarted = false
        // The first attempt is direct, which is quick. After that the system
        // waits for the device in the background, which costs almost nothing.
        gatt = target.connectGatt(
            context, everConnected, callback, BluetoothDevice.TRANSPORT_LE, BluetoothDevice.PHY_LE_1M_MASK, handler,
        )
        if (gatt == null) retryLater()
    }

    private fun closeGatt() {
        writer?.cancel()
        writer = null
        pendingWrite?.cancel()
        pendingWrite = null
        outbox.close()
        outbox = Channel(Channel.UNLIMITED)
        backlog.set(0)
        rx = null
        mtu = DEFAULT_MTU
        reassembler.reset()
        gatt?.let {
            runCatching { it.disconnect() }
            runCatching { it.close() }
        }
        gatt = null
    }

    private fun retryLater() {
        closeGatt()
        if (!wantConnection) return
        setState(State.Connecting)
        everConnected = true  // from now on, background connection
        handler.postDelayed({ if (wantConnection && gatt == null) open() }, RETRY_DELAY_MS)
    }

    private fun setState(next: State) {
        if (state == next) return
        state = next
        listener.onLinkState(next)
    }

    /** After the connection is up and (if needed) paired: MTU, services, notifications. */
    private fun startSetup(g: BluetoothGatt) {
        if (setupStarted) return
        setupStarted = true
        setState(State.Connecting)
        if (!g.requestMtu(REQUESTED_MTU)) g.discoverServices()
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (g !== gatt) return
            if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                when (g.device.bondState) {
                    BluetoothDevice.BOND_BONDED -> startSetup(g)
                    else -> {
                        // New device: bring up the system dialog for the code on the display.
                        setState(State.Pairing)
                        if (g.device.bondState == BluetoothDevice.BOND_NONE) g.device.createBond()
                    }
                }
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                Log.i(TAG, "disconnected, status $status")
                if (state == State.PairingFailed) closeGatt() else retryLater()
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, value: Int, status: Int) {
            if (g !== gatt) return
            if (status == BluetoothGatt.GATT_SUCCESS) mtu = value
            g.discoverServices()
        }

        override fun onServicesDiscovered(g: BluetoothGatt, status: Int) {
            if (g !== gatt) return
            val service = g.getService(Proto.SERVICE)
            val tx = service?.getCharacteristic(Proto.TX)
            rx = service?.getCharacteristic(Proto.RX)
            val cccd = tx?.getDescriptor(CCCD)
            if (status != BluetoothGatt.GATT_SUCCESS || tx == null || rx == null || cccd == null) {
                Log.w(TAG, "not a Pocket Radar, or services not readable (status $status)")
                retryLater()
                return
            }
            g.setCharacteristicNotification(tx, true)
            val enable = BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE
            val started = if (Build.VERSION.SDK_INT >= 33) {
                g.writeDescriptor(cccd, enable) == BluetoothStatusCodes.SUCCESS
            } else {
                @Suppress("DEPRECATION")
                cccd.value = enable
                @Suppress("DEPRECATION")
                g.writeDescriptor(cccd)
            }
            if (!started) retryLater()
        }

        override fun onDescriptorWrite(g: BluetoothGatt, descriptor: BluetoothGattDescriptor, status: Int) {
            if (g !== gatt || descriptor.uuid != CCCD) return
            if (status != BluetoothGatt.GATT_SUCCESS) {
                retryLater()
                return
            }
            val target = rx ?: return
            writer = scope.launch { writeLoop(g, target, outbox) }
            setState(State.Ready)
        }

        override fun onCharacteristicWrite(g: BluetoothGatt, c: BluetoothGattCharacteristic, status: Int) {
            if (g === gatt) pendingWrite?.complete(status)
        }

        // Android 13 and later.
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic, value: ByteArray) {
            if (g === gatt && c.uuid == Proto.TX) received(value)
        }

        // Android 12.
        @Deprecated("Deprecated in API 33")
        override fun onCharacteristicChanged(g: BluetoothGatt, c: BluetoothGattCharacteristic) {
            @Suppress("DEPRECATION")
            val value = c.value ?: return
            if (g === gatt && c.uuid == Proto.TX && Build.VERSION.SDK_INT < 33) received(value.copyOf())
        }
    }

    private val bondReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            val changed: BluetoothDevice? = if (Build.VERSION.SDK_INT >= 33) {
                intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE, BluetoothDevice::class.java)
            } else {
                @Suppress("DEPRECATION")
                intent.getParcelableExtra(BluetoothDevice.EXTRA_DEVICE)
            }
            if (changed?.address != device?.address) return
            val now = intent.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, BluetoothDevice.BOND_NONE)
            val before = intent.getIntExtra(BluetoothDevice.EXTRA_PREVIOUS_BOND_STATE, BluetoothDevice.BOND_NONE)
            when (now) {
                BluetoothDevice.BOND_BONDING -> if (state != State.Ready) setState(State.Pairing)
                BluetoothDevice.BOND_BONDED -> gatt?.let { if (state == State.Pairing) startSetup(it) }
                BluetoothDevice.BOND_NONE -> if (before == BluetoothDevice.BOND_BONDING) {
                    // Wrong code or cancelled. Do not ask again on our own.
                    wantConnection = false
                    setState(State.PairingFailed)
                    closeGatt()
                }
            }
        }
    }

    // ----------------------------------------------------------- messages ----

    private fun received(packet: ByteArray) {
        val message = reassembler.push(packet) ?: return
        decodeDeviceMessage(message)?.let(listener::onMessage)
    }

    /** Sends the queued packets one at a time, each after the previous one was accepted. */
    private suspend fun writeLoop(g: BluetoothGatt, target: BluetoothGattCharacteristic, queue: Channel<ByteArray>) {
        for (packet in queue) {
            var attempt = 0
            while (true) {
                val done = CompletableDeferred<Int>()
                pendingWrite = done
                val started = if (Build.VERSION.SDK_INT >= 33) {
                    g.writeCharacteristic(target, packet, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE) ==
                        BluetoothStatusCodes.SUCCESS
                } else {
                    @Suppress("DEPRECATION")
                    target.value = packet
                    target.writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                    @Suppress("DEPRECATION")
                    g.writeCharacteristic(target)
                }
                val status = if (started) withTimeoutOrNull(WRITE_TIMEOUT_MS) { done.await() } else null
                if (status == BluetoothGatt.GATT_SUCCESS) break
                if (++attempt >= WRITE_ATTEMPTS) {
                    Log.w(TAG, "packet dropped after $attempt attempts (status $status)")
                    break
                }
                delay(40L * attempt)  // the stack was busy: give it a moment
            }
            backlog.decrementAndGet()
        }
    }

    private companion object {
        const val TAG = "RadarLink"
        const val DEFAULT_MTU = 23
        const val REQUESTED_MTU = 517
        const val RETRY_DELAY_MS = 1500L
        const val WRITE_TIMEOUT_MS = 3000L
        const val WRITE_ATTEMPTS = 5
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
