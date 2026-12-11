plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.compose)
}

android {
    namespace = "app.pocketradar"
    compileSdk = 36

    defaultConfig {
        applicationId = "app.pocketradar"
        minSdk = 31
        targetSdk = 36
        versionCode = 4
        versionName = "0.4.0"
    }

    buildTypes {
        release {
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(getDefaultProguardFile("proguard-android-optimize.txt"))
            // Signed with the debug key until a release key exists: installable, not publishable.
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }

    buildFeatures {
        compose = true
    }

    testOptions {
        unitTests.isReturnDefaultValues = true
        // For ScreensTest, which draws the screens on the PC and saves them in build/screens.
        unitTests.isIncludeAndroidResources = true
        unitTests.all { it.systemProperty("roborazzi.test.record", "true") }
    }
}

// The firmware travels inside the app when it has been built on this computer
// (idf.py build): the app can then put it on the device's card. Without it the app
// is the same, and simply does not offer to. The detailed map does not: it is
// downloaded from the project's releases when it is needed (data/files.txt).
abstract class CardFiles : DefaultTask() {
    @get:InputFiles
    @get:PathSensitive(PathSensitivity.NONE)
    abstract val firmware: ConfigurableFileCollection

    @get:OutputDirectory
    abstract val outputDir: DirectoryProperty

    @TaskAction
    fun copy() {
        val folder = outputDir.get().asFile.resolve("card")  // CardAsset.path
        folder.deleteRecursively()
        folder.mkdirs()
        firmware.files.firstOrNull { it.isFile }?.copyTo(folder.resolve("firmware.bin"))
    }
}

val cardFiles = tasks.register<CardFiles>("cardFiles") {
    firmware.from(rootProject.file("../firmware/build/pocket_radar.bin"))
}

androidComponents {
    onVariants { variant ->
        variant.sources.assets?.addGeneratedSourceDirectory(cardFiles, CardFiles::outputDir)
    }
}

dependencies {
    implementation(libs.androidx.core.ktx)
    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.lifecycle.runtime.compose)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.androidx.lifecycle.service)
    implementation(libs.kotlinx.coroutines.android)
    implementation(platform(libs.androidx.compose.bom))
    implementation(libs.androidx.compose.ui)
    implementation(libs.androidx.compose.ui.tooling.preview)
    implementation(libs.androidx.compose.material3)
    debugImplementation(libs.androidx.compose.ui.tooling)

    testImplementation(libs.junit)
    testImplementation(libs.json)  // the real org.json: the Android stub returns nothing in unit tests
    testImplementation(libs.robolectric)
    testImplementation(libs.roborazzi)
    testImplementation(libs.roborazzi.compose)
    testImplementation(libs.androidx.compose.ui.test.junit4)
    debugImplementation(libs.androidx.compose.ui.test.manifest)  // the empty activity the screens are drawn in
}
