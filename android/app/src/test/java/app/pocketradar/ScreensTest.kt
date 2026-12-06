package app.pocketradar

import androidx.activity.ComponentActivity
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Surface
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.assertCountEquals
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.unit.dp
import app.pocketradar.ble.CardInfo
import app.pocketradar.ble.CardState
import app.pocketradar.data.CardAsset
import app.pocketradar.data.CardAssetInfo
import app.pocketradar.gateway.CardTransfer
import app.pocketradar.gateway.Link
import app.pocketradar.gateway.Radar
import app.pocketradar.ui.BatteryCard
import app.pocketradar.ui.CardSection
import app.pocketradar.ui.DisplayCard
import app.pocketradar.ui.HomeScreen
import app.pocketradar.ui.RadarTheme
import app.pocketradar.ui.SetupScreen
import app.pocketradar.ui.SoundCard
import com.github.takahirom.roborazzi.captureRoboImage
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Draws the screens on the PC, without a phone: a screen that cannot be drawn
 * fails here, and the pictures (app/build/screens) are the ones the project
 * page shows. The device is the made-up one of the demo mode.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w360dp-h780dp-xhdpi")
class ScreensTest {
    @get:Rule
    val compose = createAndroidComposeRule<ComponentActivity>()

    // The picture is as tall as what was drawn: a whole screen, or a few cards.
    private fun draw(name: String, content: @Composable () -> Unit) {
        compose.setContent { RadarTheme { Surface(Modifier.testTag("picture")) { content() } } }
        compose.onNodeWithTag("picture").captureRoboImage("build/screens/$name.png")
    }

    @Test
    fun home() {
        Radar.startDemo()
        val state = Radar.state.value
        draw("app-casa") { HomeScreen(state) }
        compose.onNodeWithText("ROMA").assertExists()
    }

    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun settings() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        draw("app-schermo") {
            Column(Modifier.padding(16.dp)) { DisplayCard(config) }
        }
        compose.onNodeWithText("Luminosità").assertExists()
    }

    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun soundAndBattery() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        draw("app-suono") {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                SoundCard(config)
                BatteryCard(config)
            }
        }
        compose.onNodeWithText("Bluetooth sempre acceso").assertExists()
    }

    /** The device said it does not need the phone and switched its Bluetooth off. */
    @Test
    @Config(qualifiers = "w360dp-h460dp-xhdpi")
    fun resting() {
        Radar.startDemo()
        val state = Radar.state.value.copy(link = Link.Resting, status = null, config = null, view = null)
        draw("app-riposo") { HomeScreen(state) }
        compose.onNodeWithText("Il dispositivo fa da solo").assertExists()
        compose.onNodeWithText("Collega adesso").assertExists()
    }

    /** The card as the device describes it: ready, while the map is copied, and unreadable. */
    @Test
    @Config(qualifiers = "it-w360dp-h1600dp-xhdpi")  // sizes written the Italian way, as on the phone
    fun card() {
        Radar.startDemo()
        val card = Radar.state.value.card!!
        // What a build of the app with the map and a newer firmware carries.
        val files = listOf(
            CardAssetInfo(CardAsset.MAP, 21_659_900, null),
            CardAssetInfo(CardAsset.FIRMWARE, 1_509_424, "0.2.1"),
        )
        val copying = CardTransfer(CardAsset.MAP, 21_659_900, written = 9_830_400, bytesPerSec = 48_000)
        draw("app-scheda") {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                CardSection(card, null, files, deviceFirmware = "0.2.0")
                CardSection(card.copy(files = card.files.drop(1)), copying, files, deviceFirmware = "0.2.0")
                CardSection(CardInfo(CardState.UNREADABLE, 0, null, "", emptyList()), null, files, deviceFirmware = "0.2.0")
            }
        }
        compose.onNodeWithText("La mappa dettagliata è sulla scheda.").assertExists()
        compose.onNodeWithText("Copia il firmware 0.2.1").assertExists()
        compose.onNodeWithText("Copio la mappa dettagliata: 45%").assertExists()
        compose.onNodeWithText("ancora 5 minuti circa", substring = true).assertExists()
        compose.onAllNodesWithText("Formatta").assertCountEquals(2)  // not while a file is coming
        compose.onNodeWithText("va formattata", substring = true).assertExists()
    }

    @Test
    fun firstStart() {
        draw("app-primo-avvio") { SetupScreen() }
    }

    /** The whole list on a screen tall enough to hold it: every card gets drawn. */
    @Test
    @Config(qualifiers = "w360dp-h4200dp-xhdpi")
    fun everyCard() {
        Radar.startDemo()
        val state = Radar.state.value
        draw("app-tutto") { HomeScreen(state) }
        compose.onNodeWithText("Suono").assertExists()
        compose.onNodeWithText("Batteria").assertExists()
    }
}
