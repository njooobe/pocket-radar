// The files the app carries for the device's SD card: the detailed map and the
// firmware. They are put in the app when it is built on a computer that has
// them (see app/build.gradle.kts), so that the app can put the card back as it
// was, even after a format, or update the device. Without them it offers nothing.
package app.pocketradar.data

import android.content.Context
import androidx.annotation.StringRes
import app.pocketradar.R
import java.io.DataInputStream
import java.io.IOException
import java.nio.ByteBuffer
import java.nio.ByteOrder

/**
 * [fileName] is the name both in the app and in the device's folder on the card;
 * [label] what the sentences about it call it ("the detailed map").
 */
enum class CardAsset(val fileName: String, @StringRes val label: Int) {
    /** Not inside the app: downloaded from the project's releases (see [DataList]). */
    MAP("basemap.prmap", R.string.card_asset_map),
    /** The same: the tables with which the device names an aircraft's type and its airline. */
    AIRCRAFT("aircraft.prair", R.string.card_asset_aircraft),
    /** The same: the shape of the land, which the device shades its map with. */
    RELIEF("relief.prrel", R.string.card_asset_relief),
    FIRMWARE("firmware.bin", R.string.card_asset_firmware);

    internal val path: String get() = "card/$fileName"

    companion object {
        /** The file by that name on the card, when the app has a name for it. */
        fun of(fileName: String): CardAsset? = entries.firstOrNull { it.fileName == fileName }
    }
}

/** One of the files in this build of the app; [version] only for the firmware. */
data class CardAssetInfo(val asset: CardAsset, val size: Long, val version: String?)

object CardFiles {
    /** What this build of the app carries. */
    fun available(context: Context): List<CardAssetInfo> = CardAsset.entries.mapNotNull { asset ->
        try {
            context.assets.open(asset.path).use { stream ->
                // The uncompressed size, also for a compressed asset.
                val size = stream.available().toLong()
                val version = if (asset == CardAsset.FIRMWARE) {
                    val header = ByteArray(FIRMWARE_HEADER)
                    DataInputStream(stream).readFully(header)
                    firmwareVersion(header) ?: return@mapNotNull null  // not a firmware for this device
                } else {
                    null
                }
                CardAssetInfo(asset, size, version)
            }
        } catch (_: IOException) {
            null  // not in this build
        }
    }

    /** The whole file, or null when this build does not have it. */
    fun read(context: Context, asset: CardAsset): ByteArray? =
        try {
            context.assets.open(asset.path).use { it.readBytes() }
        } catch (_: IOException) {
            null
        }

    /**
     * The version written in a firmware image for this device, read from its
     * first bytes (esp_app_desc_t, right after the image and segment headers);
     * null when they are not such an image.
     */
    fun firmwareVersion(header: ByteArray): String? {
        if (header.size < FIRMWARE_HEADER || header[0] != IMAGE_MAGIC) return null
        val words = ByteBuffer.wrap(header).order(ByteOrder.LITTLE_ENDIAN)
        if (words.getInt(DESC_OFFSET) != DESC_MAGIC) return null
        if (text(header, DESC_OFFSET + 48, 32) != PROJECT) return null
        return text(header, DESC_OFFSET + 16, 32).ifEmpty { null }
    }

    private fun text(bytes: ByteArray, from: Int, length: Int): String {
        var end = from
        while (end < from + length && bytes[end] != 0.toByte()) end++
        return String(bytes, from, end - from, Charsets.UTF_8)
    }

    private const val IMAGE_MAGIC = 0xE9.toByte()
    private const val DESC_OFFSET = 32           // 24 bytes of image header and 8 of the first segment's
    private const val DESC_MAGIC = 0xABCD5432.toInt()
    private const val PROJECT = "pocket_radar"
    private const val FIRMWARE_HEADER = DESC_OFFSET + 80  // up to the end of the project name
}
