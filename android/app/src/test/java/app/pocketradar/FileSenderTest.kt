package app.pocketradar

import app.pocketradar.ble.FileSender
import app.pocketradar.ble.FileState
import app.pocketradar.ble.FileStatus
import app.pocketradar.ble.Proto
import app.pocketradar.ble.encodeFileBegin
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.zip.CRC32

class FileSenderTest {
    private val file = ByteArray(2000) { (it * 7 + 3).toByte() }

    private fun state(status: FileStatus, next: Long = 0, written: Long = 0, window: Long = 1000, name: String = "map.prmap") =
        FileState(name, file.size.toLong(), next, written, window, status)

    /** Offset and length of the FileData messages the sender gives until it stops. */
    private fun drain(sender: FileSender, maxData: Int = 238): List<Pair<Long, Int>> {
        val pieces = ArrayList<Pair<Long, Int>>()
        while (true) {
            val msg = sender.nextPiece(maxData) ?: break
            assertEquals(Proto.FILE_DATA, msg[0].toInt())
            val offset = ByteBuffer.wrap(msg, 1, 4).order(ByteOrder.LITTLE_ENDIAN).int.toLong()
            val length = msg.size - Proto.FILE_DATA_HEADER
            for (i in 0 until length) assertEquals(file[offset.toInt() + i], msg[Proto.FILE_DATA_HEADER + i])
            pieces.add(offset to length)
        }
        return pieces
    }

    @Test
    fun sendsWithinTheWindowAndGoesBackWhenTold() {
        val sender = FileSender("map.prmap", file)
        assertEquals(CRC32().apply { update(file) }.value, sender.crc)
        assertArrayEquals(encodeFileBegin("map.prmap", 2000, sender.crc), sender.begin())
        assertNull(sender.nextPiece(238))  // nothing before the device is ready

        assertEquals(FileSender.Reaction.NOTED, sender.onState(state(FileStatus.RECEIVING)))
        // As far as the window allows: 1000 bytes, in pieces of 238 at most.
        assertEquals(listOf(0L to 238, 238L to 238, 476L to 238, 714L to 238, 952L to 48), drain(sender))
        // 500 bytes are on the card: room for 500 more.
        sender.onState(state(FileStatus.RECEIVING, next = 1000, written = 500))
        assertEquals(listOf(1000L to 238, 1238L to 238, 1476L to 24), drain(sender))
        assertEquals(500, sender.written)
        // A piece went missing: back to 1238.
        sender.onState(state(FileStatus.RESEND, next = 1238, written = 500))
        assertEquals(1238L, drain(sender).first().first)
        // The device restarted and lost track: the file is announced again, and goes on from where the device says.
        assertEquals(FileSender.Reaction.ANNOUNCE_AGAIN, sender.onState(state(FileStatus.UNKNOWN, name = "")))
        sender.begin()
        assertNull(sender.nextPiece(238))
        sender.onState(state(FileStatus.RECEIVING, next = 1500, written = 1500))
        assertEquals(listOf(1500L to 238, 1738L to 238, 1976L to 24), drain(sender))
        assertTrue(sender.allSent)

        assertEquals(FileSender.Reaction.NOT_MINE, sender.onState(state(FileStatus.DONE, name = "other.bin")))
        assertEquals(FileSender.Reaction.NOTED, sender.onState(state(FileStatus.DONE, next = 2000, written = 2000)))
        assertEquals(FileSender.Phase.FINISHED, sender.phase)
        assertEquals(FileStatus.DONE, sender.result)
        assertEquals(2000, sender.written)
        assertEquals(FileSender.Reaction.NOT_MINE, sender.onState(state(FileStatus.RECEIVING)))
    }

    @Test
    fun aRefusalEndsTheTransfer() {
        val sender = FileSender("map.prmap", file)
        sender.begin()
        sender.onState(state(FileStatus.CARD_FULL))
        assertEquals(FileSender.Phase.FINISHED, sender.phase)
        assertEquals(FileStatus.CARD_FULL, sender.result)
        assertTrue(FileStatus.CARD_FULL.final && !FileStatus.RESEND.final)
        assertNull(sender.nextPiece(238))
    }
}
