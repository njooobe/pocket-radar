package app.pocketradar

import android.content.pm.ApplicationInfo
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import app.pocketradar.gateway.Radar
import app.pocketradar.ui.RadarApp
import app.pocketradar.ui.RadarTheme

class MainActivity : ComponentActivity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        enableEdgeToEdge()
        val debuggable = applicationInfo.flags and ApplicationInfo.FLAG_DEBUGGABLE != 0
        when {
            // Development builds only:  adb shell am start -n app.pocketradar/.MainActivity --ez demo true
            debuggable && intent.getBooleanExtra("demo", false) -> Radar.startDemo()
            Radar.state.value.deviceAddress == null -> Radar.load(this)
        }
        setContent { RadarTheme { RadarApp() } }
    }
}
