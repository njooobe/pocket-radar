// Finds Pocket Radar devices nearby (they advertise the service UUID).
package app.pocketradar.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothManager
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanFilter
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.os.ParcelUuid
import android.util.Log
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow

/** The caller must hold BLUETOOTH_SCAN and BLUETOOTH_CONNECT. */
@SuppressLint("MissingPermission")
class DeviceScanner(context: Context) {
    data class Found(val address: String, val name: String, val rssi: Int)

    private val adapter = context.getSystemService(BluetoothManager::class.java)?.adapter
    private val found = MutableStateFlow<List<Found>>(emptyList())
    private val failure = MutableStateFlow(false)
    private var running = false

    val results: StateFlow<List<Found>> = found

    /** The system refused the scan (for example too many were started in a short time). */
    val failed: StateFlow<Boolean> = failure

    private val callback = object : ScanCallback() {
        override fun onScanResult(callbackType: Int, result: ScanResult) {
            val device: BluetoothDevice = result.device
            val name = result.scanRecord?.deviceName ?: device.name ?: "Pocket Radar"
            val entry = Found(device.address, name, result.rssi)
            found.value = (found.value.filter { it.address != entry.address } + entry).sortedByDescending { it.rssi }
        }

        override fun onScanFailed(errorCode: Int) {
            Log.w("DeviceScanner", "scan refused, error $errorCode")
            running = false
            failure.value = true
        }
    }

    /** Starts a new search, forgetting the previous results. False when Bluetooth is off or unavailable. */
    fun start(): Boolean {
        // Never trust `running`: a scan dies silently when Bluetooth is switched off.
        stop()
        val scanner = adapter?.takeIf { it.isEnabled }?.bluetoothLeScanner ?: return false
        found.value = emptyList()
        failure.value = false
        val filter = ScanFilter.Builder().setServiceUuid(ParcelUuid(Proto.SERVICE)).build()
        val settings = ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build()
        // Throws if Bluetooth went off in between.
        running = runCatching { scanner.startScan(listOf(filter), settings, callback) }.isSuccess
        return running
    }

    /** Stops searching; the results stay. */
    fun stop() {
        if (!running) return
        running = false
        runCatching { adapter?.bluetoothLeScanner?.stopScan(callback) }
    }
}
