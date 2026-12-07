package app.pocketradar.data

import app.pocketradar.ble.CardData
import app.pocketradar.ble.plainFileName
import java.io.File
import java.io.IOException
import java.io.InputStream
import java.net.HttpURLConnection
import java.net.URL
import java.util.zip.CRC32

/**
 * One file of the project's list: the name it has on the device's card, the
 * version of its format, its size, its CRC-32 and where it is.
 */
data class DataEntry(val name: String, val format: Int, val size: Long, val crc: Long, val url: String)

/**
 * The list of the files the device keeps on its SD card. They are not inside
 * the app: they are attached to the project's releases, and this list says
 * which there are. Its format is described in the firmware
 * (firmware/components/core/include/pr/data_list.h), which reads the same one.
 */
object DataList {
    const val URL = "https://raw.githubusercontent.com/njooobe/pocket-radar/main/data/files.txt"
    private const val TITLE = "pocket-radar-data"
    private const val VERSION = "1"
    private const val MAX_BYTES = 4096
    private const val MAX_URL = 159
    private val blank = Regex("[ \t]+")

    /** The files of a list; lines that are not as they should be are left out. Null when [text] is not a list. */
    fun parse(text: String): List<DataEntry>? {
        val lines = text.split('\n').map { it.trimEnd('\r', ' ', '\t') }
        val first = lines.first().trim().split(blank)
        if (first.size < 2 || first[0] != TITLE || first[1] != VERSION) return null
        return lines.drop(1).mapNotNull { line ->
            if (line.isEmpty() || line.startsWith("#")) return@mapNotNull null
            val w = line.trim().split(blank)  // what follows the address is for a later version
            if (w.size < 5 || !plainFileName(w[0])) return@mapNotNull null
            val format = w[1].toIntOrNull()?.takeIf { it in 0..0xFFFF } ?: return@mapNotNull null
            val size = w[2].toLongOrNull()?.takeIf { it in 1..0xFFFF_FFFFL } ?: return@mapNotNull null
            val crc = w[3].takeIf { it.length == 8 }?.toLongOrNull(16) ?: return@mapNotNull null
            val url = w[4].takeIf { it.length <= MAX_URL && (it.startsWith("https://") || it.startsWith("http://")) }
                ?: return@mapNotNull null
            DataEntry(w[0], format, size, crc, url)
        }
    }

    /**
     * The files of [list] the card lacks, given what the device says of the
     * ones it downloads ([card], from CardInfo): for each, the entry in the
     * format its firmware reads, unless the card has that very file. A file is
     * the list's when it is as long and, if the device knows its checksum, has
     * the same one.
     */
    fun missing(list: List<DataEntry>, card: List<CardData>): List<DataEntry> = card.mapNotNull { have ->
        val entry = list.lastOrNull { it.name == have.name && it.format == have.format } ?: return@mapNotNull null
        val current = have.size == entry.size && (have.crc == null || have.crc == entry.crc)
        entry.takeIf { !current }
    }

    /** The list as the project publishes it now; null when it did not come. */
    fun fetch(): List<DataEntry>? = try {
        val c = open(URL)
        try {
            if (c.responseCode != 200) null
            else c.inputStream.use { stream -> parse(String(firstBytes(stream, MAX_BYTES), Charsets.UTF_8)) }
        } finally {
            c.disconnect()
        }
    } catch (_: IOException) {
        null
    }

    /**
     * Downloads [entry] into [target]; [progress] hears how many bytes are
     * there, and returns false to stop. True when the file is whole and is the
     * one of the list. A [target] that is already that file is kept as it is.
     */
    fun download(entry: DataEntry, target: File, progress: (Long) -> Boolean): Boolean {
        if (isEntry(target, entry)) return true
        return try {
            val c = open(entry.url)
            try {
                if (c.responseCode != 200) return false
                val crc = CRC32()
                var done = 0L
                c.inputStream.use { stream ->
                    target.outputStream().use { out ->
                        val buffer = ByteArray(64 * 1024)
                        while (true) {
                            val n = stream.read(buffer)
                            if (n < 0) break
                            done += n
                            if (done > entry.size) return false  // not the file of the list
                            crc.update(buffer, 0, n)
                            out.write(buffer, 0, n)
                            if (!progress(done)) return false
                        }
                    }
                }
                done == entry.size && crc.value == entry.crc
            } finally {
                c.disconnect()
            }
        } catch (_: IOException) {
            false
        }.also { whole -> if (!whole) target.delete() }
    }

    /** Whether [file] is the file [entry] describes. */
    fun isEntry(file: File, entry: DataEntry): Boolean {
        if (!file.isFile || file.length() != entry.size) return false
        val crc = CRC32()
        return try {
            file.inputStream().use { stream ->
                val buffer = ByteArray(64 * 1024)
                while (true) {
                    val n = stream.read(buffer)
                    if (n < 0) break
                    crc.update(buffer, 0, n)
                }
            }
            crc.value == entry.crc
        } catch (_: IOException) {
            false
        }
    }

    /** At most [max] bytes of [stream]: the list is a few lines, whatever else answers at its address. */
    private fun firstBytes(stream: InputStream, max: Int): ByteArray {
        val buffer = ByteArray(max)
        var have = 0
        while (have < max) {
            val n = stream.read(buffer, have, max - have)
            if (n < 0) break
            have += n
        }
        return buffer.copyOf(have)
    }

    private fun open(url: String): HttpURLConnection = (URL(url).openConnection() as HttpURLConnection).apply {
        connectTimeout = 8000
        readTimeout = 15000
        setRequestProperty("User-Agent", "pocket-radar-android/0.2")
    }
}
