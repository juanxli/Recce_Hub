package com.reccehud.bridge.protocol

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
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

    // Verify Free Stage code 3 decodes as StageType.DASH
    val dashBytes = pkt.array().copyOf()
    dashBytes[18] = (0x01 or (3 shl 5)).toByte()
    val dashTel = HudProtocol.parseTelemetryPacket(dashBytes, nowMs = 1500L)
    assertNotNull(dashTel)
    assertEquals(StageType.DASH, dashTel!!.activeStageType)
    assertEquals(StageType.DASH, HudProtocol.stageFor(dashTel).type)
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

    // 29-byte extended telemetry with live HUD GPS (lat/lon/sats) + PutResult packet
    val ext = ByteBuffer.allocate(29).order(ByteOrder.LITTLE_ENDIAN)
    ext.put(buildV5(500))
    ext.putInt(415700340) // 41.5700340
    ext.putInt(22612210)  // 2.2612210
    ext.put(14.toByte())
    val extTel = HudProtocol.parseTelemetryPacket(ext.array(), nowMs = 3000L)!!
    assertEquals(41.570034, extTel.gpsLat, 1e-6)
    assertEquals(2.261221, extTel.gpsLon, 1e-6)
    assertEquals(14, extTel.sats)
    val putOk = HudProtocol.parseDataStreamPacket(byteArrayOf(0x06, 0x01)) as HudDataPacket.PutResult
    assertTrue(putOk.ok)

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
  fun parseDataStreamPacket_decodesManifestChunksEofAndCrc16() {
    val nameBytes = "STAGES.CSV".toByteArray(Charsets.US_ASCII)
    val listEntryBuf = ByteBuffer.allocate(7 + nameBytes.size).order(ByteOrder.LITTLE_ENDIAN)
    listEntryBuf.put(0x01)
    listEntryBuf.put(3) // id=3
    listEntryBuf.putInt(4096)
    listEntryBuf.put(nameBytes.size.toByte())
    listEntryBuf.put(nameBytes)
    val entryPkt = HudProtocol.parseDataStreamPacket(listEntryBuf.array()) as? HudDataPacket.ListEntry
    assertNotNull(entryPkt)
    assertEquals(3, entryPkt!!.entry.id)
    assertEquals("STAGES.CSV", entryPkt.entry.name)
    assertEquals(4096, entryPkt.entry.sizeBytes)

    val donePkt = HudProtocol.parseDataStreamPacket(byteArrayOf(0x02, 5)) as? HudDataPacket.ListDone
    assertNotNull(donePkt)
    assertEquals(5, donePkt!!.count)

    val payload = "hello".toByteArray(Charsets.US_ASCII)
    val chunkBuf = ByteBuffer.allocate(4 + payload.size).order(ByteOrder.LITTLE_ENDIAN)
    chunkBuf.put(0x03)
    chunkBuf.put(3)
    chunkBuf.putShort(12)
    chunkBuf.put(payload)
    val chunkPkt = HudProtocol.parseDataStreamPacket(chunkBuf.array()) as? HudDataPacket.DataChunk
    assertNotNull(chunkPkt)
    assertEquals(3, chunkPkt!!.fileId)
    assertEquals(12, chunkPkt.seq)
    assertEquals("hello", String(chunkPkt.payload, Charsets.US_ASCII))

    val crc = HudProtocol.crc16CcittStep(0xFFFF, payload)
    val eofBuf = ByteBuffer.allocate(8).order(ByteOrder.LITTLE_ENDIAN)
    eofBuf.put(0x04)
    eofBuf.put(3)
    eofBuf.putInt(payload.size)
    eofBuf.putShort(crc.toShort())
    val eofPkt = HudProtocol.parseDataStreamPacket(eofBuf.array()) as? HudDataPacket.DataEof
    assertNotNull(eofPkt)
    assertEquals(payload.size, eofPkt!!.totalBytes)
    assertEquals(crc, eofPkt.crc16)

    val errPkt = HudProtocol.parseDataStreamPacket(byteArrayOf(0x05, 3, 2)) as? HudDataPacket.DataErr
    assertNotNull(errPkt)
    assertEquals(3, errPkt!!.fileId)
    assertEquals(2, errPkt.errCode)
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

  @Test
  fun parseGnssDebugPacket_decodesFlagsDopsAndSatBars() {
    val pkt = ByteBuffer.allocate(58 + 2 * 4).order(ByteOrder.LITTLE_ENDIAN).apply {
      put('G'.code.toByte())
      put('1'.code.toByte())
      put((0x01 or 0x02 or 0x04 or 0x08 or 0x20 or (2 shl 6)).toByte()) // ublox, gpsOk, rawOk, 18Hz, utc, rate=2
      put((3 or 0x40 or 0x80).toByte()) // 3D fix + friendsChaseLeader + friendsLocked
      putShort(180)   // pvtHz = 18.0
      putShort(85)    // hdop = 0.85
      putShort(140)   // pdop = 1.40
      putShort(110)   // vdop = 1.10
      putShort(165)   // gdop = 1.65
      putShort(75)    // hAcc = 0.75m
      putShort(125)   // vAcc = 1.25m
      putShort(42)    // sAcc = 0.42 kph
      putShort(3125)  // alt = 312.5m
      putShort(1845)  // heading = 184.5 deg
      putShort(1234)  // velN = 12.34 m/s
      putShort(-567)  // velE = -5.67 m/s
      putShort(-12)   // velD = -0.12 m/s
      putInt(4200)    // pvtCount
      putInt(900)     // navSatCount
      put(14.toByte()); put(19.toByte()) // used/trk
      put(6.toByte()); put(8.toByte())   // gps
      put(5.toByte()); put(6.toByte())   // gal
      put(2.toByte()); put(3.toByte())   // bds
      put(1.toByte()); put(2.toByte())   // glo
      put(44.toByte()); put(34.toByte()) // cno max/avg
      putShort(128)   // imuDynG = 1.28g
      putShort(48)    // cep50 = 0.48m
      putShort(112)   // r95 = 1.12m
      put(3.toByte()) // baudIdx=3 -> 230400
      put(2.toByte()) // 2 sat bars
      // Bar 0: GPS SV12 C/N0 42 elev 55 used
      put(0.toByte()); put(12.toByte()); put(42.toByte()); put((55 or 0x80).toByte())
      // Bar 1: GAL SV24 C/N0 26 elev 18 unused
      put(2.toByte()); put(24.toByte()); put(26.toByte()); put(18.toByte())
    }.array()

    val g = HudProtocol.parseGnssDebugPacket(pkt, nowMs = 999L)
    assertNotNull(g)
    g!!
    assertTrue(g.ubloxOnline && g.gpsFixOk && g.rawFixOk && g.driveMode18Hz && g.utcValid)
    assertFalse(g.drag25Mode)
    assertEquals(2, g.rateMode)
    assertEquals(3, g.fixType)
    assertTrue(g.friendsLocked)
    assertTrue(g.friendsChaseLeader)
    assertEquals(18.0f, g.pvtHz, 0.05f)
    assertEquals(0.85f, g.hdop, 0.01f)
    assertEquals(0.75f, g.hAccM, 0.01f)
    assertEquals(312.5f, g.altM, 0.1f)
    assertEquals(-5.67f, g.velE, 0.01f)
    assertEquals(230400, g.uartBaud)
    assertEquals(0.48f, g.cep50M, 0.01f)
    assertEquals(1.12f, g.r95M, 0.01f)
    assertEquals(2, g.bars.size)
    assertEquals(12, g.bars[0].svId)
    assertTrue(g.bars[0].used)
    assertFalse(g.bars[1].used)
  }
}
