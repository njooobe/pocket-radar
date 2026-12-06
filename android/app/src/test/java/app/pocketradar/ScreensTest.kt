package app.pocketradar

import android.content.Context
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Surface
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.assertCountEquals
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.unit.dp
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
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
import org.junit.After
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.ParameterizedRobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Draws the screens on the PC, without a phone, once for each language of the
 * app: a screen that cannot be drawn fails here, and the pictures
 * (app/build/screens) are the ones the project page shows: app-NAME.png in
 * English, app-NAME.it.png in Italian. The device is the made-up one of the
 * demo mode. The texts looked for are read from the resources, so each run
 * checks its own language.
 */
@RunWith(ParameterizedRobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w360dp-h780dp-xhdpi")
class ScreensTest(private val language: String) {
    companion object {
        @JvmStatic
        @ParameterizedRobolectricTestRunner.Parameters(name = "{0}")
        fun languages(): List<Array<Any>> = listOf(arrayOf("en"), arrayOf("it"))
    }

    @get:Rule
    val compose = createEmptyComposeRule()

    private var scenario: ActivityScenario<ComponentActivity>? = null

    @After
    fun close() {
        scenario?.close()
    }

    private fun text(id: Int, vararg args: Any): String =
        ApplicationProvider.getApplicationContext<Context>().getString(id, *args)

    private fun plural(id: Int, n: Int): String =
        ApplicationProvider.getApplicationContext<Context>().resources.getQuantityString(id, n, n)

    // The picture is as tall as what was drawn: a whole screen, or a few cards.
    // The activity starts after the language is chosen, so it speaks it.
    private fun draw(name: String, content: @Composable () -> Unit) {
        RuntimeEnvironment.setQualifiers("+$language")
        scenario = ActivityScenario.launch(ComponentActivity::class.java).onActivity {
            it.setContent { RadarTheme { Surface(Modifier.testTag("picture")) { content() } } }
        }
        val suffix = if (language == "en") "" else ".$language"
        compose.onNodeWithTag("picture").captureRoboImage("build/screens/$name$suffix.png")
    }

    @Test
    fun home() {
        Radar.startDemo()
        val state = Radar.state.value
        draw("app-home") { HomeScreen(state) }
        compose.onNodeWithText("ROME").assertExists()
        compose.onNodeWithText(text(R.string.places_title)).assertExists()
    }

    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun settings() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        draw("app-display") {
            Column(Modifier.padding(16.dp)) { DisplayCard(config) }
        }
        compose.onNodeWithText(text(R.string.display_brightness)).assertExists()
        compose.onNodeWithText(text(R.string.display_language)).assertExists()
    }

    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun soundAndBattery() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        draw("app-sound") {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                SoundCard(config)
                BatteryCard(config)
            }
        }
        compose.onNodeWithText(text(R.string.saving_phone_always)).assertExists()
    }

    /** The device said it does not need the phone and switched its Bluetooth off. */
    @Test
    @Config(qualifiers = "w360dp-h460dp-xhdpi")
    fun resting() {
        Radar.startDemo()
        val state = Radar.state.value.copy(link = Link.Resting, status = null, config = null, view = null)
        draw("app-resting") { HomeScreen(state) }
        compose.onNodeWithText(text(R.string.link_resting)).assertExists()
        compose.onNodeWithText(text(R.string.connect_now)).assertExists()
    }

    /** The card as the device describes it: ready, while the map is copied, and unreadable. */
    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun card() {
        Radar.startDemo()
        val card = Radar.state.value.card!!
        // What a build of the app with the map and a newer firmware carries.
        val files = listOf(
            CardAssetInfo(CardAsset.MAP, 21_659_900, null),
            CardAssetInfo(CardAsset.FIRMWARE, 1_509_424, "0.2.1"),
        )
        val copying = CardTransfer(CardAsset.MAP, 21_659_900, written = 9_830_400, bytesPerSec = 48_000)
        draw("app-card") {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                CardSection(card, null, files, deviceFirmware = "0.2.0")
                CardSection(card.copy(files = card.files.drop(1)), copying, files, deviceFirmware = "0.2.0")
                CardSection(CardInfo(CardState.UNREADABLE, 0, null, "", emptyList()), null, files, deviceFirmware = "0.2.0")
            }
        }
        compose.onNodeWithText(text(R.string.card_map_present)).assertExists()
        compose.onNodeWithText(text(R.string.card_firmware_copy, "0.2.1")).assertExists()
        compose.onNodeWithText(text(R.string.card_sending, text(R.string.card_asset_map), 45)).assertExists()
        compose.onNodeWithText(plural(R.plurals.card_minutes, 5), substring = true).assertExists()
        compose.onAllNodesWithText(text(R.string.card_format)).assertCountEquals(2)  // not while a file is coming
        compose.onNodeWithText(text(R.string.card_unreadable)).assertExists()
    }

    @Test
    fun firstStart() {
        draw("app-first-start") { SetupScreen() }
        compose.onNodeWithText(text(R.string.setup_title)).assertExists()
    }

    /** The whole list on a screen tall enough to hold it: every card gets drawn. */
    @Test
    @Config(qualifiers = "w360dp-h4200dp-xhdpi")
    fun everyCard() {
        Radar.startDemo()
        val state = Radar.state.value
        draw("app-everything") { HomeScreen(state) }
        compose.onNodeWithText(text(R.string.sound_title)).assertExists()
        compose.onNodeWithText(text(R.string.saving_title)).assertExists()
    }
}
