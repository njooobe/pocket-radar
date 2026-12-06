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
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withTimeoutOrNull
import java.util.UUID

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
        KeyMissing,     // the device no longer has this phone's key: the pairing must be removed first
        Ready,          // messages can flow
    }

    interface Listener {
        fun onLinkState(state: State)
        fun onMessage(message: DeviceMessage)

        /** A device this phone is paired with connected and dropped before the link was usable. */
        fun onDroppedBeforeReady()
    }

    private val handler = Handler(Looper.getMainLooper())
    private val scope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate)
    private val reassembler = Reassembler()
    private var outbox = Channel<ByteArray>(Channel.UNLIMITED)
    private val backlog = MutableStateFlow(0)

    private var device: BluetoothDevice? = null
    private var gatt: BluetoothGatt? = null
    private var rx: BluetoothGattCharacteristic? = null
    private var mtu = DEFAULT_MTU
    private var writer: Job? = null
    private var pendingWrite: CompletableDeferred<Int>? = null
    private var wantConnection = false
    private var everConnected = false
    private var setupStarted = false
    private var linkUp = false  // connected at radio level on the current gatt

    var state = State.Disconnected
        private set

    /** Packets waiting to go out: a growing number means the link is slower than the data. */
    val queue: StateFlow<Int> = backlog

    /** The longest message that travels in a single packet. */
    val maxMessageInOnePacket: Int get() = mtu - ATT_HEADER - 1

    // ------------------------------------------------------------ control ----

    fun connect(target: BluetoothDevice) {
        disconnect()
        device = target
        wantConnection = true
        everConnected = false
        val filter = IntentFilter(BluetoothDevice.ACTION_BOND_STATE_CHANGED)
        // Before Android 16 this one is reserved to system apps.
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.BAKLAVA) filter.addAction(BluetoothDevice.ACTION_KEY_MISSING)
        // No "exported" flag on purpose: both are protected system broadcasts, and they come from
        // the Bluetooth process, which a receiver registered as not exported would not hear.
        context.registerReceiver(bondReceiver, filter)
        open()
    }

    /** Drops the connection and sets it up again from scratch. */
    fun reconnect() {
        if (wantConnection) retryLater()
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
        for (packet in fragment(message, mtu - ATT_HEADER)) {
            backlog.update { it + 1 }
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
        backlog.value = 0
        rx = null
        mtu = DEFAULT_MTU
        linkUp = false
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
        if (!g.requestMtu(REQUESTED_MTU)) discover(g)
    }

    /** A refused request gets no callback: without this the setup would wait for ever. */
    private fun discover(g: BluetoothGatt) {
        if (!g.discoverServices()) {
            Log.w(TAG, "service discovery refused")
            retryLater()
        }
    }

    private val callback = object : BluetoothGattCallback() {
        override fun onConnectionStateChange(g: BluetoothGatt, status: Int, newState: Int) {
            if (g !== gatt) return
            if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
                linkUp = true
                when (g.device.bondState) {
                    BluetoothDevice.BOND_BONDED -> startSetup(g)
                    else -> {
                        // New device: bring up the system dialog for the code on the display.
                        setState(State.Pairing)
                        if (g.device.bondState == BluetoothDevice.BOND_NONE && !g.device.createBond()) {
                            Log.w(TAG, "pairing could not be started")
                            retryLater()
                        }
                    }
                }
            } else if (newState == BluetoothProfile.STATE_DISCONNECTED) {
                Log.i(TAG, "disconnected, status $status")
                // With a paired device this is the mark of a key the device no longer has:
                // it connects, the encryption fails and one of the two hangs up. Once is
                // chance (the device restarted); the listener counts the repeats.
                // A radio link that just faded away is not that, however often it happens.
                val faded = status == HCI_CONNECTION_TIMEOUT || status == HCI_FAILED_TO_ESTABLISH
                if (linkUp && !faded && state != State.Ready && g.device.bondState == BluetoothDevice.BOND_BONDED) {
                    listener.onDroppedBeforeReady()
                }
                if (state == State.PairingFailed) closeGatt() else retryLater()
            }
        }

        override fun onMtuChanged(g: BluetoothGatt, value: Int, status: Int) {
            if (g !== gatt) return
            if (status == BluetoothGatt.GATT_SUCCESS) mtu = value
            discover(g)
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
            // A pairing may have started meanwhile (the device asked for it): until the
            // user has typed the code the device ignores us, so this is not "ready" yet.
            setState(if (g.device.bondState == BluetoothDevice.BOND_BONDING) State.Pairing else State.Ready)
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
            if (changed == null || changed.address != device?.address) return
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.BAKLAVA &&
                intent.action == BluetoothDevice.ACTION_KEY_MISSING
            ) {
                // Said outright by the system (Android 16 and later). Every new attempt would
                // fail the same way, and may put a system warning in front of the user: stop
                // here until the old pairing is removed (see BOND_NONE below) or the user retries.
                Log.w(TAG, "the device no longer has this phone's key")
                handler.removeCallbacksAndMessages(null)
                closeGatt()
                setState(State.KeyMissing)
                return
            }
            val now = intent.getIntExtra(BluetoothDevice.EXTRA_BOND_STATE, BluetoothDevice.BOND_NONE)
            val before = intent.getIntExtra(BluetoothDevice.EXTRA_PREVIOUS_BOND_STATE, BluetoothDevice.BOND_NONE)
            when (now) {
                // Also over a link that was ready: the device stops listening until the code is typed.
                BluetoothDevice.BOND_BONDING -> if (wantConnection) setState(State.Pairing)
                BluetoothDevice.BOND_BONDED -> gatt?.let {
                    if (state != State.Pairing) return
                    when {
                        writer != null -> setState(State.Ready)        // the setup was done already
                        setupStarted -> setState(State.Connecting)     // still running: it ends in Ready
                        else -> startSetup(it)
                    }
                }
                BluetoothDevice.BOND_NONE -> when (before) {
                    BluetoothDevice.BOND_BONDING -> {
                        // Wrong code or cancelled. Do not ask again on our own.
                        wantConnection = false
                        setState(State.PairingFailed)
                        closeGatt()
                    }
                    // The pairing was removed under us: by the user in the system settings, or by
                    // the system when the device answered that it no longer has our key. Nothing
                    // more will pass on this connection; a new one asks for the code again.
                    BluetoothDevice.BOND_BONDED -> if (wantConnection) retryLater()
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
        var skipping = false  // inside a message that lost a piece
        for (packet in queue) {
            val flags = packet[0].toInt()
            if (skipping && flags and Proto.FIRST == 0) {
                backlog.update { it - 1 }
                continue
            }
            val done = CompletableDeferred<Int>()
            pendingWrite = done
            // A refused call (the stack is busy) sent nothing and gets no callback: asking again is safe.
            var accepted = false
            var attempt = 0
            while (true) {
                accepted = if (Build.VERSION.SDK_INT >= 33) {
                    g.writeCharacteristic(target, packet, BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE) ==
                        BluetoothStatusCodes.SUCCESS
                } else {
                    @Suppress("DEPRECATION")
                    target.value = packet
                    target.writeType = BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
                    @Suppress("DEPRECATION")
                    g.writeCharacteristic(target)
                }
                if (accepted || ++attempt >= WRITE_ATTEMPTS) break
                delay(40L * attempt)
            }
            var sent = false
            if (accepted) {
                val status = withTimeoutOrNull(WRITE_TIMEOUT_MS) { done.await() }
                if (status == null) {
                    // Accepted and never confirmed. Sending it again could deliver it twice,
                    // and the stack takes nothing else until that confirmation anyway:
                    // this connection is finished.
                    Log.w(TAG, "write not confirmed in $WRITE_TIMEOUT_MS ms: reconnecting")
                    retryLater()  // also cancels this loop
                    return
                }
                sent = status == BluetoothGatt.GATT_SUCCESS
            }
            backlog.update { it - 1 }
            if (!sent) Log.w(TAG, "packet dropped (${if (accepted) "write failed" else "refused $attempt times"})")
            // The device cannot use a message with a hole in it: its other pieces are not worth sending.
            skipping = !sent && flags and Proto.LAST == 0
        }
    }

    private companion object {
        const val TAG = "RadarLink"
        const val DEFAULT_MTU = 23
        const val ATT_HEADER = 3  // what a write takes of the MTU besides the data
        const val REQUESTED_MTU = 517
        const val RETRY_DELAY_MS = 1500L
        // Longer than the time the radio itself waits before declaring the connection
        // lost (usually 5 s): a link that is only slow never reaches it.
        const val WRITE_TIMEOUT_MS = 8000L
        const val WRITE_ATTEMPTS = 5
        // Reasons for a disconnection, as the radio reports them.
        const val HCI_CONNECTION_TIMEOUT = 0x08
        const val HCI_FAILED_TO_ESTABLISH = 0x3E
        val CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")
    }
}
