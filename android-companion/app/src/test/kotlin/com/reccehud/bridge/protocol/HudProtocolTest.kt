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
  fun parseTelemetryPacket_decodesV5IntegerMetersAndHighRange() {
    fun buildV5(distMetersU16: Int): ByteArray {
      val pkt = ByteBuffer.allocate(20).order(ByteOrder.LITTLE_ENDIAN)
      pkt.put('T'.code.toByte())
      pkt.put('5'.code.toByte())
      pkt.putShort(1864) // 186.4 km/h
      pkt.putShort(7100) // 7100 RPM
      pkt.put(5) // Gear 5
      pkt.put((0x02 or (2 shl 4) or 0x40).toByte()) // 1/2 Mile Drag (idx=2), RUNNING (2), GPS
      pkt.putShort(35) // +0.35s
      pkt.putShort((-110).toShort()) // -1.10G lat
      pkt.putShort(62) // +0.62G long
      pkt.put(12) // note #12
      pkt.put((-5).toByte()) // -5C signed ECT
      pkt.putShort(distMetersU16.toShort()) // uint16 integer meters (0..65535)
      pkt.put((0x01 or (2 shl 2)).toByte()) // cam linked + DJI Osmo, unified S/F
      pkt.put(99)
      return pkt.array()
    }

    val mid = HudProtocol.parseTelemetryPacket(buildV5(12450), nowMs = 2000L)
    assertNotNull(mid)
    mid!!
    assertEquals(186.4f, mid.speedKph, 0.01f)
    assertEquals(7100, mid.rpm)
    assertEquals(5, mid.gear)
    assertEquals(2, mid.stageIdx)
    assertEquals(StageType.DRAG, mid.activeStageType)
    assertEquals(RunState.RUNNING, mid.runState)
    assertEquals(0.35f, mid.deltaSec, 0.001f)
    assertEquals(-1.10f, mid.latG, 0.001f)
    assertEquals(0.62f, mid.longG, 0.001f)
    assertEquals(-5, mid.ectC)
    assertEquals(12450.0f, mid.distMeters, 0.01f)
    assertEquals(CamProto.DJI_OSMO, mid.camProto)
    assertEquals(99, mid.seq)

    // Unsigned 16-bit max boundary (65,535 m -> signed Short -1 must decode as +65535.0f)
    val maxDist = HudProtocol.parseTelemetryPacket(buildV5(65535), nowMs = 2100L)
    assertNotNull(maxDist)
    assertEquals(65535.0f, maxDist!!.distMeters, 0.01f)

    // Zero boundary
    val zeroDist = HudProtocol.parseTelemetryPacket(buildV5(0), nowMs = 2200L)
    assertNotNull(zeroDist)
    assertEquals(0.0f, zeroDist!!.distMeters, 0.01f)
  }

  @Test
  fun parseTelemetryPacket_rejectsInvalidHeaderOrShortLength() {
    assertNull(HudProtocol.parseTelemetryPacket(ByteArray(19)))
    val badHdr = ByteArray(20).apply { this[0] = 'X'.code.toByte(); this[1] = '4'.code.toByte() }
    assertNull(HudProtocol.parseTelemetryPacket(badHdr))
    val badHdrV5 = ByteArray(20).apply { this[0] = 'X'.code.toByte(); this[1] = '5'.code.toByte() }
    assertNull(HudProtocol.parseTelemetryPacket(badHdrV5))
    val badVerLow = ByteArray(20).apply { this[0] = 'T'.code.toByte(); this[1] = '3'.code.toByte() }
    assertNull(HudProtocol.parseTelemetryPacket(badVerLow))
    val badVerHigh = ByteArray(20).apply { this[0] = 'T'.code.toByte(); this[1] = '6'.code.toByte() }
    assertNull(HudProtocol.parseTelemetryPacket(badVerHigh))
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
