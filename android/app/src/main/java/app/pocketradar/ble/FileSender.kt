// Sends a file to the device's SD card: the phone's side of FileBegin,
// FileData and FileState (protocol/ble-protocol.md, "File per la scheda").
//
// Only the bookkeeping: the caller sends the messages this class gives and
// passes on every FileState the device sends. The device writes what follows
// on from the last byte it has, and tells where to go back to when a piece went
// missing; it never takes more than `written + window`, so neither does this.
package app.pocketradar.ble

import java.util.zip.CRC32

class FileSender(val name: String, private val bytes: ByteArray) {
    val size: Long = bytes.size.toLong()
    val crc: Long = CRC32().apply { update(bytes) }.value

    enum class Phase { ANNOUNCED, SENDING, FINISHED }

    var phase = Phase.ANNOUNCED
        private set
    /** How it ended, once [phase] is FINISHED. */
    var result: FileStatus? = null
        private set
    /** Bytes the device has written to the card. */
    var written = 0L
        private set
    private var sent = 0L
    private var window = 0L

    /** Announces the file; again after a pause, to go on from where it got. */
    fun begin(): ByteArray {
        if (phase != Phase.FINISHED) phase = Phase.ANNOUNCED
        return encodeFileBegin(name, size, crc)
    }

    enum class Reaction {
        /** About another file, or this one is over already. */
        NOT_MINE,
        NOTED,
        /** The device lost track of the file (it restarted): send [begin] again. */
        ANNOUNCE_AGAIN,
    }

    /** What the device said. */
    fun onState(s: FileState): Reaction {
        if (phase == Phase.FINISHED) return Reaction.NOT_MINE
        if (s.status == FileStatus.UNKNOWN) return Reaction.ANNOUNCE_AGAIN
        if (s.name != name || s.size != size) return Reaction.NOT_MINE
        written = s.written
        window = s.window
        when (s.status) {
            FileStatus.RECEIVING -> if (phase == Phase.ANNOUNCED) {
                phase = Phase.SENDING
                sent = s.next
            }
            FileStatus.RESEND -> {
                phase = Phase.SENDING
                sent = s.next
            }
            else -> {
                phase = Phase.FINISHED
                result = s.status
                if (s.status == FileStatus.DONE) written = size
            }
        }
        return Reaction.NOTED
    }

    /** The next FileData with at most [maxData] bytes, or null while the device has no room for more. */
    fun nextPiece(maxData: Int): ByteArray? {
        if (phase != Phase.SENDING) return null
        val limit = minOf(size, written + window)
        if (sent >= limit) return null
        val n = minOf(maxData.toLong(), limit - sent).toInt()
        val piece = encodeFileData(sent, bytes, sent.toInt(), n)
        sent += n
        return piece
    }

    /** Everything has been sent: only the device's answer is missing. */
    val allSent: Boolean get() = phase == Phase.SENDING && sent >= size
}
