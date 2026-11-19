package com.reccehud.bridge.protocol

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import java.nio.ByteBuffer
import java.nio.ByteOrder

class HudProtocolTest {

  @Test
  fun cueSoundbankManifest_matches69Clips() {
    assertEquals(69, HudProtocol.CUE_NAMES.size)
    assertEquals("R1", HudProtocol.CUE_NAMES.first())
    assertEquals("D_100", HudProtocol.CUE_NAMES[57])
    assertEquals("FINISH", HudProtocol.CUE_NAMES.last())
  }

  @Test
  fun stageTable_matchesFirmwareDefinitions() {
    assertEquals(3, HudProtocol.STAGES.size)
    assertEquals("FREE STAGE", HudProtocol.stageFor(0).name)
    assertEquals(StageType.DRAG, HudProtocol.stageFor(1).type)
    assertEquals("1/4 MILE DRAG", HudProtocol.stageFor(1).name)
    assertEquals(StageType.DRAG, HudProtocol.stageFor(2).type)
    assertEquals("1/2 MILE DRAG", HudProtocol.stageFor(2).name)
  }

  @Test
  fun parseTelemetryPacket_decodesSignedAndUnsignedFields() {
    val pkt = ByteBuffer.allocate(20).order(ByteOrder.LITTLE_ENDIAN)
    pkt.put('T'.code.toByte())
    pkt.put('4'.code.toByte())
    pkt.putShort(1245) // 124.5 km/h
    pkt.putShort(6420) // 6420 RPM
    pkt.put(3) // Gear 3
    pkt.put((0x00 or (2 shl 4) or 0x40 or 0x80).toByte()) // Free Stage (idx=0), RUNNING (2), GPS+OBD
    pkt.putShort((-142).toShort()) // -1.42s
    pkt.putShort(85) // 0.85G lat
    pkt.putShort((-45).toShort()) // -0.45G long
    pkt.put(7) // note #7
    pkt.put(92) // 92C ECT
    pkt.putShort(3120) // 312.0m
    pkt.put((0x01 or 0x02 or (1 shl 2) or (1 shl 5) or 0x80).toByte()) // cam linked+rec+Insta360, TRACK, SEP ST+FIN
    pkt.put(42)

    val tel = HudProtocol.parseTelemetryPacket(pkt.array(), nowMs = 1000L)
    assertNotNull(tel)
    tel!!
    assertEquals(124.5f, tel.speedKph, 0.01f)
    assertEquals(6420, tel.rpm)
    assertEquals(3, tel.gear)
    assertEquals(0, tel.stageIdx)
    assertEquals(StageType.TRACK, tel.activeStageType)
    assertTrue(tel.freeGateSeparated)
    assertEquals(StageType.TRACK, HudProtocol.stageFor(tel).type)
    assertEquals(RunState.RUNNING, tel.runState)
    assertTrue(tel.gpsFixOk)
    assertTrue(tel.obdOk)
    assertEquals(-1.42f, tel.deltaSec, 0.001f)
    assertEquals(0.85f, tel.latG, 0.001f)
    assertEquals(-0.45f, tel.longG, 0.001f)
    assertEquals(7, tel.activeNoteIdx)
    assertEquals(92, tel.ectC)
    assertEquals(312.0f, tel.distMeters, 0.01f)
    assertTrue(tel.camLinked)
    assertTrue(tel.camRecording)
    assertEquals(CamProto.INSTA360, tel.camProto)
    assertEquals(42, tel.seq)
  }

  @Test
  fun parseTelemetryPacket_rejectsInvalidHeaderOrShortLength() {
    assertNull(HudProtocol.parseTelemetryPacket(ByteArray(19)))
    val badHdr = ByteArray(20).apply { this[0] = 'X'.code.toByte(); this[1] = '4'.code.toByte() }
    assertNull(HudProtocol.parseTelemetryPacket(badHdr))
  }

  private fun buildTestWav(
    audioFormat: Int = 1,
    channels: Int = 1,
    sampleRate: Int = 16000,
    bitsPerSample: Int = 16,
    junkSize: Int = 4,
    dataBytes: ByteArray = ByteArray(12),
    fmtAfterData: Boolean = false,
  ): ByteArray {
    val junkPadded = junkSize + (junkSize and 1)
    val total = 12 + (if (junkSize >= 0) 8 + junkPadded else 0) + 24 + 8 + dataBytes.size
    val wav = ByteBuffer.allocate(total).order(ByteOrder.LITTLE_ENDIAN)
    wav.put("RIFF".toByteArray())
    wav.putInt(total - 8)
    wav.put("WAVE".toByteArray())
    if (junkSize >= 0) {
      wav.put("JUNK".toByteArray())
      wav.putInt(junkSize)
      wav.put(ByteArray(junkPadded))
    }
    fun putFmt() {
      wav.put("fmt ".toByteArray())
      wav.putInt(16)
      wav.putShort(audioFormat.toShort())
      wav.putShort(channels.toShort())
      wav.putInt(sampleRate)
      val byteRate = sampleRate * channels * (bitsPerSample / 8)
      wav.putInt(byteRate)
      wav.putShort((channels * (bitsPerSample / 8)).toShort())
      wav.putShort(bitsPerSample.toShort())
    }
    fun putData() {
      wav.put("data".toByteArray())
      wav.putInt(dataBytes.size)
      wav.put(dataBytes)
    }
    if (fmtAfterData) {
      putData()
      putFmt()
    } else {
      putFmt()
      putData()
    }
    return wav.array()
  }

  @Test
  fun findWavDataChunk_locatesDataOffsetPastExtraChunks() {
    val wav = buildTestWav(junkSize = 4, dataBytes = ByteArray(12))
    val span = HudProtocol.findWavDataChunk(wav)
    assertEquals(56 to 12, span)
  }

  @Test
  fun findWavDataChunk_handlesOddSizedExtraChunkAndFmtAfterData() {
    val wavOdd = buildTestWav(junkSize = 3, dataBytes = ByteArray(10))
    assertEquals(56 to 10, HudProtocol.findWavDataChunk(wavOdd))

    val wavFmtAfter = buildTestWav(junkSize = -1, dataBytes = ByteArray(12), fmtAfterData = true)
    assertEquals(20 to 12, HudProtocol.findWavDataChunk(wavFmtAfter))
  }

  @Test
  fun findWavDataChunk_rejectsInvalidFormatOrOverflowChunkSizes() {
    // Non-PCM, stereo, wrong sample rate, wrong bit depth
    assertNull(HudProtocol.findWavDataChunk(buildTestWav(audioFormat = 3)))
    assertNull(HudProtocol.findWavDataChunk(buildTestWav(channels = 2)))
    assertNull(HudProtocol.findWavDataChunk(buildTestWav(sampleRate = 44100)))
    assertNull(HudProtocol.findWavDataChunk(buildTestWav(bitsPerSample = 8)))

    // Truncated 4-byte fmt chunk
    val shortFmt = ByteBuffer.allocate(56).order(ByteOrder.LITTLE_ENDIAN).apply {
      put("RIFF".toByteArray()); putInt(48); put("WAVE".toByteArray())
      put("JUNK".toByteArray()); putInt(4); putInt(0)
      put("fmt ".toByteArray()); putInt(4); putInt(0)
      put("data".toByteArray()); putInt(12); put(ByteArray(12))
    }.array()
    assertNull(HudProtocol.findWavDataChunk(shortFmt))

    // Huge unsigned 32-bit chunk sizes must not overflow Int or loop infinitely
    for (badSize in listOf(0x7FFF_FFFF, -16)) {
      val bad = ByteBuffer.allocate(64).order(ByteOrder.LITTLE_ENDIAN).apply {
        put("RIFF".toByteArray()); putInt(56); put("WAVE".toByteArray())
        put("JUNK".toByteArray()); putInt(badSize)
      }.array()
      assertNull(HudProtocol.findWavDataChunk(bad))
    }
  }

  @Test
  fun findWavDataChunk_alignsTruncatedOddDataAndRejectsSubSampleData() {
    // 13-byte truncated data payload must clamp to 12 bytes (even 16-bit PCM frame alignment)
    val oddData = buildTestWav(junkSize = -1, dataBytes = ByteArray(13))
    assertEquals(44 to 12, HudProtocol.findWavDataChunk(oddData))

    // 1-byte data payload has 0 complete 16-bit PCM samples -> null
    val oneByteData = buildTestWav(junkSize = -1, dataBytes = ByteArray(1))
    assertNull(HudProtocol.findWavDataChunk(oneByteData))
  }
}
