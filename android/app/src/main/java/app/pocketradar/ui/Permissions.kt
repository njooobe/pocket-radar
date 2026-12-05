package app.pocketradar.ui

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import androidx.core.content.ContextCompat

object Permissions {
    /** Needed to find and talk to the device. Notifications keep the bridge visible while it runs. */
    val bluetooth: Array<String> = buildList {
        add(Manifest.permission.BLUETOOTH_SCAN)
        add(Manifest.permission.BLUETOOTH_CONNECT)
        if (Build.VERSION.SDK_INT >= 33) add(Manifest.permission.POST_NOTIFICATIONS)
    }.toTypedArray()

    /** Only for "follow the phone" and "use my position". */
    val location = arrayOf(Manifest.permission.ACCESS_COARSE_LOCATION, Manifest.permission.ACCESS_FINE_LOCATION)

    fun has(context: Context, name: String) =
        ContextCompat.checkSelfPermission(context, name) == PackageManager.PERMISSION_GRANTED

    fun hasBluetooth(context: Context) =
        has(context, Manifest.permission.BLUETOOTH_SCAN) && has(context, Manifest.permission.BLUETOOTH_CONNECT)

    fun hasLocation(context: Context) = has(context, Manifest.permission.ACCESS_COARSE_LOCATION)
}
