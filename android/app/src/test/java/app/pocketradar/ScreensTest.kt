package app.pocketradar

import android.content.Context
import androidx.activity.ComponentActivity
import androidx.activity.compose.setContent
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Surface
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.assertCountEquals
import androidx.compose.ui.test.assertIsEnabled
import androidx.compose.ui.test.assertIsNotEnabled
import androidx.compose.ui.test.hasSetTextAction
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.isEnabled
import androidx.compose.ui.test.isNotEnabled
import androidx.compose.ui.test.junit4.createEmptyComposeRule
import androidx.compose.ui.test.onAllNodesWithContentDescription
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.test.performTextReplacement
import androidx.compose.ui.unit.dp
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import app.pocketradar.ble.CardInfo
import app.pocketradar.ble.Place
import app.pocketradar.ble.CardState
import app.pocketradar.ble.FileStatus
import app.pocketradar.data.CardAsset
import app.pocketradar.data.CardAssetInfo
import app.pocketradar.gateway.CardStage
import app.pocketradar.gateway.CardTransfer
import app.pocketradar.gateway.Link
import app.pocketradar.gateway.Radar
import app.pocketradar.ui.AddPlaceDialog
import app.pocketradar.ui.AddWifiDialog
import app.pocketradar.ui.BatteryCard
import app.pocketradar.ui.CardSection
import app.pocketradar.ui.DisplayCard
import app.pocketradar.ui.MapCard
import app.pocketradar.ui.HomeScreen
import app.pocketradar.ui.HomeTab
import app.pocketradar.ui.PlacesCard
import app.pocketradar.ui.RadarTheme
import app.pocketradar.ui.SetupScreen
import com.github.takahirom.roborazzi.captureRoboImage
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.ParameterizedRobolectricTestRunner
import org.robolectric.RuntimeEnvironment
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/*
 * Dialogs with a text field are opened on a tablet-sized screen. On a phone-sized one
 * Robolectric never lets them settle: the platform measures a dialog at 320 dp and then
 * wider, and there the layout starts over without end. A phone does settle (on the
 * emulator, with Add place open, no frame is drawn in 5 s), so this belongs to the
 * simulation; on a tablet the platform gives dialogs a fixed width.
 */
private const val WITH_DIALOG = "w800dp-h900dp-xhdpi"

// The screens in the dark, as a phone with a dark system theme shows them.
private const val DARK = "w360dp-h780dp-night-xhdpi"
private const val TALL = "w360dp-h2000dp-xhdpi"
private const val TALL_DARK = "w360dp-h2000dp-night-xhdpi"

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

    // The activity starts after the language is chosen, so it speaks it.
    private fun show(content: @Composable () -> Unit) {
        RuntimeEnvironment.setQualifiers("+$language")
        scenario = ActivityScenario.launch(ComponentActivity::class.java).onActivity {
            it.setContent { RadarTheme { Surface(Modifier.testTag("picture")) { content() } } }
        }
    }

    // The picture is as tall as what was drawn: a whole screen, or a few cards.
    private fun draw(name: String, content: @Composable () -> Unit) {
        show(content)
        capture(name)
    }

    private fun capture(name: String) {
        val suffix = if (language == "en") "" else ".$language"
        compose.onNodeWithTag("picture").captureRoboImage("build/screens/$name$suffix.png")
    }

    @Test
    fun home() {
        Radar.startDemo()
        val state = Radar.state.value
        show { HomeScreen(state) }
        compose.onNodeWithText(text(R.string.link_connected)).assertExists()  // the Status tab comes first
        compose.onNodeWithText(text(R.string.tab_device)).performClick()
        capture("app-home")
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
    fun dimTimesAfterTheDisplayRestsAreGreyedOut() {
        Radar.startDemo()
        // The display rests after two minutes: the light can drop after 30 seconds or a minute, or never.
        // (The device switches off after half an hour, so that only one row says "never".)
        val config = Radar.state.value.config!!.copy(screenTimeoutSec = 120, dimAfterSec = 30, offAfterSec = 1800)
        show { Column(Modifier.padding(16.dp)) { DisplayCard(config) } }
        val times = ApplicationProvider.getApplicationContext<Context>().resources.getStringArray(R.array.dim_options)
        compose.onNodeWithText(times[0]).performClick()  // the row shows the time chosen; the list opens
        compose.onAllNodesWithText(times[0]).assertCountEquals(2)
        compose.onNodeWithText(times[1]).assertIsEnabled()
        compose.onNode(hasText(times[2]) and isNotEnabled()).assertExists()  // (the other one is the row of the display's rest)
        compose.onNodeWithText(times[3]).assertIsNotEnabled()
        compose.onNodeWithText(times[4]).assertIsEnabled()
    }

    /** The device set to switch itself off sooner than the display rests: the rest and the light give way. */
    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun switchingOffSoonerShortensTheOtherTimes() {
        Radar.startDemo()
        Radar.configure { screenTimeout(1200); dimAfter(300) }
        val config = Radar.state.value.config!!
        show { Column(Modifier.padding(16.dp)) { DisplayCard(config) } }
        val times = ApplicationProvider.getApplicationContext<Context>().resources.getStringArray(R.array.off_options)
        compose.onNodeWithText(times[5]).performClick()  // "never", the only row that says so: its list opens
        compose.onNodeWithText(times[1]).performClick()  // ten minutes
        val after = Radar.state.value.config!!
        assertEquals(listOf(600, 300, 120), listOf(after.offAfterSec, after.screenTimeoutSec, after.dimAfterSec))
    }

    /** Whose path the map draws: the selected aircraft's as it starts, another style when chosen. */
    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun pathsOnTheMap() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        show { Column(Modifier.padding(16.dp)) { MapCard(config, hasRelief = false) } }
        val styles = ApplicationProvider.getApplicationContext<Context>().resources.getStringArray(R.array.trails_options)
        compose.onNodeWithText(styles[0]).performClick()
        compose.onNodeWithText(styles[2]).performClick()
        assertEquals(2, Radar.state.value.config!!.trails)
    }

    /** The runways: with the lines aircraft land along as it starts, hidden when chosen so. */
    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun runwaysOnTheMap() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        draw("app-map") { Column(Modifier.padding(16.dp)) { MapCard(config, hasRelief = true) } }
        val styles = ApplicationProvider.getApplicationContext<Context>().resources.getStringArray(R.array.runways_options)
        compose.onNodeWithText(text(R.string.display_zoom)).assertExists()
        compose.onNodeWithText(styles[2]).performClick()
        compose.onNodeWithText(styles[0]).performClick()
        assertEquals(0, Radar.state.value.config!!.runways)
    }

    /** The shape of the land: shaded as it starts, there to choose only when the card has the relief. */
    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun reliefOnTheMap() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        assertEquals(1, config.relief)
        var hasRelief by mutableStateOf(false)
        show { Column(Modifier.padding(16.dp)) { MapCard(config, hasRelief) } }
        compose.onNodeWithText(text(R.string.display_relief)).assertDoesNotExist()
        hasRelief = true
        val styles = ApplicationProvider.getApplicationContext<Context>().resources.getStringArray(R.array.relief_options)
        compose.onNodeWithText(text(R.string.display_relief)).assertExists()
        compose.onNodeWithText(styles[1]).performClick()
        compose.onNodeWithText(styles[2]).performClick()
        assertEquals(2, Radar.state.value.config!!.relief)
    }

    /** The row shows the time the device has, and the display's rest can only come before it. */
    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun restTimesAfterTheDeviceSwitchesOffAreGreyedOut() {
        Radar.startDemo()
        val config = Radar.state.value.config!!.copy(offAfterSec = 600, screenTimeoutSec = 60, dimAfterSec = 30)
        show { Column(Modifier.padding(16.dp)) { DisplayCard(config) } }
        val resources = ApplicationProvider.getApplicationContext<Context>().resources
        val off = resources.getStringArray(R.array.off_options)
        val rest = resources.getStringArray(R.array.timeout_options)
        compose.onNodeWithText(off[1]).assertExists()   // ten minutes, on its row
        compose.onNodeWithText(rest[0]).performClick()  // one minute: the list of the display's rest opens
        compose.onNode(hasText(rest[2]) and isEnabled()).assertExists()      // five minutes
        compose.onNode(hasText(rest[3]) and isNotEnabled()).assertExists()   // ten: not before the device goes off
        compose.onNodeWithText(rest[4]).assertIsNotEnabled()                 // twenty
        compose.onNodeWithText(rest[5]).assertIsEnabled()                    // never
    }

    @Test
    @Config(qualifiers = "w360dp-h1600dp-xhdpi")
    fun battery() {
        Radar.startDemo()
        val config = Radar.state.value.config!!
        draw("app-battery") {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                BatteryCard(config)
            }
        }
        compose.onNodeWithText(text(R.string.saving_phone_always)).assertExists()
    }

    /** The device said it does not need the phone and switched its Bluetooth off. */
    @Test
    @Config(qualifiers = "w360dp-h540dp-xhdpi")
    fun resting() {
        Radar.startDemo()
        val state = Radar.state.value.copy(link = Link.Resting, status = null, config = null, view = null)
        draw("app-resting") { HomeScreen(state) }
        compose.onNodeWithText(text(R.string.link_resting)).assertExists()
        compose.onNodeWithText(text(R.string.connect_now)).assertExists()
        // At the end of the page, whose data these are: the map's license asks for it.
        compose.onNodeWithText(text(R.string.credits)).assertExists()
        assertTrue(text(R.string.credits).contains("© OpenStreetMap"))
    }

    /**
     * Without the map on the card, or with an older one: the section offers to
     * download it, and says which way it will come, the device's own Wi-Fi or
     * the phone and Bluetooth.
     */
    @Test
    fun cardDataToDownload() {
        Radar.startDemo()
        val card = Radar.state.value.card!!
        val list = Radar.state.value.dataList!!
        // A card with none of the list's files: the map, the names of the aircraft and the relief are all to come.
        val noMap = card.copy(
            files = card.files.filter { file -> card.data.none { it.name == file.name } },
            data = card.data.map { it.copy(size = 0, crc = null) },
        )
        val oldMap = card.copy(data = card.data.map { it.copy(crc = 0x12345678) })  // as long as the new one, by chance
        show {
            Column {
                CardSection(noMap, null, emptyList(), deviceFirmware = "0.2.0", deviceWifi = true, dataList = list)
                CardSection(oldMap, null, emptyList(), deviceFirmware = "0.2.0", deviceWifi = false, dataList = list)
            }
        }
        compose.onAllNodesWithText(text(R.string.card_data_download)).assertCountEquals(2)
        val new = text(R.string.card_data_new, text(R.string.card_asset_map), "").substringBefore("(")  // the size is the formatter's business
        compose.onAllNodesWithText(new, substring = true).assertCountEquals(2)
        // ... and the other file of the list, each on its own line, under the one button.
        val names = text(R.string.card_data_new, text(R.string.card_asset_aircraft), "").substringBefore("(")
        compose.onAllNodesWithText(names, substring = true).assertCountEquals(2)
        val relief = text(R.string.card_data_new, text(R.string.card_asset_relief), "").substringBefore("(")
        compose.onAllNodesWithText(relief, substring = true).assertCountEquals(2)
        // The time is for all of them together: 128 MB, most of it the relief.
        compose.onNodeWithText(text(R.string.card_data_by_device, plural(R.plurals.card_minutes, 9))).assertExists()
        compose.onNodeWithText(text(R.string.card_data_by_phone, plural(R.plurals.card_minutes, 43))).assertExists()
    }

    /** What the section says before the list has come, when it did not, and to a firmware that names no files. */
    @Test
    fun cardDataUnknown() {
        Radar.startDemo()
        val card = Radar.state.value.card!!
        show {
            Column {
                CardSection(card, null, emptyList(), deviceFirmware = "0.2.0")                         // still coming: nothing
                CardSection(card, null, emptyList(), deviceFirmware = "0.2.0", dataListFailed = true)  // no internet
                CardSection(card.copy(data = emptyList()), null, emptyList(), "0.2.0", dataListFailed = true)
            }
        }
        compose.onAllNodesWithText(text(R.string.card_data_unknown)).assertCountEquals(1)
        compose.onAllNodesWithText(text(R.string.card_data_retry)).assertCountEquals(1)
        compose.onNodeWithText(text(R.string.card_data_download)).assertDoesNotExist()
    }

    /**
     * The card as the device describes it: without the latest map, while the
     * map is copied over Bluetooth, and unreadable.
     */
    @Test
    @Config(qualifiers = "w360dp-h1800dp-xhdpi")
    fun card() {
        Radar.startDemo()
        val card = Radar.state.value.card!!
        val list = Radar.state.value.dataList!!
        val map = CardAsset.MAP.fileName
        // What a build of the app with a newer firmware carries.
        val files = listOf(CardAssetInfo(CardAsset.FIRMWARE, 1_509_424, "0.2.1"))
        // A card with none of the list's files: the map, the names of the aircraft and the relief are all to come.
        val noMap = card.copy(
            files = card.files.filter { file -> card.data.none { it.name == file.name } },
            data = card.data.map { it.copy(size = 0, crc = null) },
        )
        val copying = CardTransfer(map, 22_269_652, written = 10_100_000, bytesPerSec = 48_000)
        draw("app-card") {
            Column(Modifier.padding(16.dp), verticalArrangement = Arrangement.spacedBy(16.dp)) {
                CardSection(noMap, null, files, deviceFirmware = "0.2.0", dataList = list)
                CardSection(noMap, copying, files, deviceFirmware = "0.2.0", dataList = list)
                CardSection(CardInfo(CardState.UNREADABLE, 0, null, "", emptyList()), null, files, deviceFirmware = "0.2.0")
            }
        }
        compose.onNodeWithText(text(R.string.card_firmware_copy, "0.2.1")).assertExists()
        compose.onNodeWithText(text(R.string.card_data_download)).assertExists()
        compose.onNodeWithText(text(R.string.card_sending, text(R.string.card_asset_map), 45)).assertExists()
        compose.onNodeWithText(plural(R.plurals.card_minutes, 5), substring = true).assertExists()
        compose.onAllNodesWithText(text(R.string.card_format)).assertCountEquals(2)  // not while a file is coming
        compose.onNodeWithText(text(R.string.card_unreadable)).assertExists()
    }

    /**
     * A card with the latest map; then the other two ways a file comes, from the
     * internet to the phone and to the device by itself, and how each can fail.
     */
    @Test
    fun cardDownloads() {
        Radar.startDemo()
        val card = Radar.state.value.card!!
        val list = Radar.state.value.dataList!!
        val map = CardAsset.MAP.fileName
        val files = emptyList<CardAssetInfo>()
        // The card without the map: the names of the aircraft and the relief are still there, and are not offered.
        val noMap = card.copy(
            files = card.files.filter { it.name != map },
            data = card.data.map { if (it.name == map) it.copy(size = 0, crc = null) else it },
        )
        val downloading = CardTransfer(map, 22_269_652, written = 6_680_000, stage = CardStage.DOWNLOADING)
        val byDevice = CardTransfer(map, 22_269_652, written = 17_900_000, bytesPerSec = 240_000, stage = CardStage.DEVICE)
        show {
            Column {
                CardSection(card, null, files, deviceFirmware = "0.2.0", dataList = list)
                CardSection(noMap, downloading, files, deviceFirmware = "0.2.0", dataList = list)
                CardSection(noMap, byDevice, files, deviceFirmware = "0.2.0", deviceWifi = true, dataList = list)
                CardSection(noMap, downloading.copy(result = FileStatus.NO_ANSWER), files, "0.2.0", dataList = list)
                CardSection(noMap, byDevice.copy(result = FileStatus.NO_ANSWER), files, "0.2.0", deviceWifi = true, dataList = list)
            }
        }
        val all = listOf(R.string.card_asset_map, R.string.card_asset_aircraft, R.string.card_asset_relief).joinToString(", ") { text(it) }
        compose.onNodeWithText(text(R.string.card_data_current, all)).assertExists()
        val names = text(R.string.card_data_new, text(R.string.card_asset_aircraft), "").substringBefore("(")
        compose.onAllNodesWithText(names, substring = true).assertCountEquals(0)
        compose.onNodeWithText(text(R.string.card_downloading, text(R.string.card_asset_map), 29)).assertExists()
        compose.onNodeWithText(text(R.string.card_device_downloading, text(R.string.card_asset_map), 80)).assertExists()
        compose.onAllNodesWithText(text(R.string.card_stop)).assertCountEquals(1)  // the device's own cannot be stopped from here
        compose.onNodeWithText(text(R.string.card_failed_download)).assertExists()
        compose.onNodeWithText(text(R.string.card_failed_device_download)).assertExists()
        compose.onAllNodesWithText(text(R.string.card_data_download)).assertCountEquals(2)  // after a failure: to try again
    }

    /** A place gets another name from its row; where it is, and which place is chosen, stay. */
    @Test
    @Config(qualifiers = WITH_DIALOG)
    fun renamePlace() {
        Radar.startDemo()
        val before = Radar.state.value.config!!
        show { Column(Modifier.padding(16.dp)) { PlacesCard(before, locationNeeded = false) } }
        compose.onAllNodesWithContentDescription(text(R.string.rename))[1].performClick()
        compose.onNodeWithText(text(R.string.place_rename)).assertExists()
        compose.onNodeWithText(text(R.string.rename)).assertIsNotEnabled()  // still the same name
        compose.onNode(hasSetTextAction()).performTextInput("casa al mare ")  // over the old name, selected
        compose.onNodeWithText(text(R.string.rename)).performClick()
        compose.onNodeWithText(text(R.string.place_rename)).assertDoesNotExist()
        val after = Radar.state.value.config!!
        assertEquals(listOf("ROME", "CASA AL MARE"), after.places.map { it.name })
        assertEquals(before.places[1].lat, after.places[1].lat, 1e-9)
        assertEquals(before.places[1].lon, after.places[1].lon, 1e-9)
        assertEquals(before.activePlace, after.activePlace)
    }

    /** A name another place has cannot be given: the field says so, and Rename waits for another. */
    @Test
    @Config(qualifiers = WITH_DIALOG)
    fun renamePlaceLikeAnother() {
        Radar.startDemo()
        val before = Radar.state.value.config!!
        show { Column(Modifier.padding(16.dp)) { PlacesCard(before, locationNeeded = false) } }
        compose.onAllNodesWithContentDescription(text(R.string.rename))[1].performClick()
        compose.onNode(hasSetTextAction()).performTextInput("rome")
        compose.onNodeWithText(text(R.string.place_name_taken)).assertExists()
        compose.onNodeWithText(text(R.string.rename)).assertIsNotEnabled()
        compose.onNode(hasSetTextAction()).performTextReplacement("rome est")
        compose.onNodeWithText(text(R.string.place_name_taken)).assertDoesNotExist()
        compose.onNodeWithText(text(R.string.rename)).performClick()
        assertEquals(listOf("ROME", "ROME EST"), Radar.state.value.config!!.places.map { it.name })
    }

    /** A place typed by hand: Add waits for a name and coordinates that exist; the name comes in capitals. */
    @Test
    @Config(qualifiers = WITH_DIALOG)
    fun addPlace() {
        var added: Place? = null
        show { AddPlaceDialog(taken = listOf("LAVORO"), onDismiss = {}, onAdd = { added = it }) }
        val add = compose.onNodeWithText(text(R.string.add))
        val lon = compose.onNode(hasSetTextAction() and hasText(text(R.string.place_lon)))
        compose.onNode(hasSetTextAction() and hasText(text(R.string.place_name))).performTextInput("casa ")
        compose.onNode(hasSetTextAction() and hasText(text(R.string.place_lat))).performTextInput("41,9")
        add.assertIsNotEnabled()  // no longitude yet
        lon.performTextInput("190")
        add.assertIsNotEnabled()  // there is no such longitude
        lon.performTextReplacement("12.5")
        val name = compose.onNode(hasSetTextAction() and hasText(text(R.string.place_name)))
        name.performTextReplacement("lavoro")
        add.assertIsNotEnabled()  // another place has that name
        compose.onNodeWithText(text(R.string.place_name_taken)).assertExists()
        name.performTextReplacement("casa ")
        add.performClick()
        assertEquals(Place("CASA", 41.9, 12.5), added)
    }

    /** A network: Add waits for a name, and for a password of 8 characters or none. */
    @Test
    @Config(qualifiers = WITH_DIALOG)
    fun addWifi() {
        var added: Pair<String, String>? = null
        show { AddWifiDialog(onDismiss = {}, onAdd = { ssid, password -> added = ssid to password }) }
        val add = compose.onNodeWithText(text(R.string.add))
        val password = compose.onNode(hasSetTextAction() and hasText(text(R.string.wifi_password)))
        add.assertIsNotEnabled()
        compose.onNode(hasSetTextAction() and hasText(text(R.string.wifi_name))).performTextInput("Casa")
        password.performTextInput("1234567")
        add.assertIsNotEnabled()  // seven characters
        password.performTextInput("8")
        add.performClick()
        assertEquals("Casa" to "12345678", added)
    }

    @Test
    fun firstStart() {
        draw("app-first-start") { SetupScreen() }
        compose.onNodeWithText(text(R.string.setup_title)).assertExists()
    }

    /** Every tab on a screen tall enough to hold it: every card gets drawn. */
    @Test
    @Config(qualifiers = "w360dp-h4200dp-xhdpi")
    fun everyCard() {
        Radar.startDemo()
        val state = Radar.state.value
        show { HomeScreen(state) }
        compose.onNodeWithText(text(R.string.credits)).assertExists()
        compose.onNodeWithText(text(R.string.tab_alerts)).performClick()
        compose.onNodeWithText(text(R.string.route_alerts_title)).assertExists()
        compose.onNodeWithText(text(R.string.tab_device)).performClick()
        capture("app-everything")
        compose.onNodeWithText(text(R.string.saving_title)).assertExists()
        compose.onNodeWithText(text(R.string.sound_title)).assertDoesNotExist()  // the speaker is gone from the device
        compose.onNodeWithText(text(R.string.tab_card)).performClick()
        compose.onNodeWithText(text(R.string.card_eject)).assertExists()  // the card's own section (its title is the tab's)
    }

    // Each tab, and the first start, as the light and the dark theme draw them.
    private fun tab(tab: HomeTab, name: String) {
        Radar.startDemo()
        val state = Radar.state.value
        draw(name) { HomeScreen(state, tab) }
    }

    @Test fun tabStatus() = tab(HomeTab.Status, "app-tab-status")
    @Test @Config(qualifiers = DARK) fun tabStatusDark() = tab(HomeTab.Status, "app-tab-status-dark")
    @Test fun tabAlerts() = tab(HomeTab.Alerts, "app-tab-alerts")
    @Test @Config(qualifiers = DARK) fun tabAlertsDark() = tab(HomeTab.Alerts, "app-tab-alerts-dark")
    @Test @Config(qualifiers = TALL) fun tabDevice() = tab(HomeTab.Device, "app-tab-device")
    @Test @Config(qualifiers = TALL_DARK) fun tabDeviceDark() = tab(HomeTab.Device, "app-tab-device-dark")
    @Test fun tabCard() = tab(HomeTab.Card, "app-tab-card")
    @Test @Config(qualifiers = DARK) fun tabCardDark() = tab(HomeTab.Card, "app-tab-card-dark")

    @Test
    @Config(qualifiers = DARK)
    fun firstStartDark() {
        draw("app-first-start-dark") { SetupScreen() }
        compose.onNodeWithText(text(R.string.setup_title)).assertExists()
    }
}
