package com.reccehud.bridge.protocol

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.UUID

enum class StageType { RALLY, TRACK, DRAG, DASH }

enum class RunState(val label: String) {
  IDLE("IDLE"),
  COUNTDOWN("COUNTDOWN"),
  RUNNING("RUNNING"),
  FINISHED("FINISHED");

  companion object {
    fun fromCode(code: Int): RunState = entries.getOrElse(code) { IDLE }
  }
}

enum class CamProto(val label: String) {
  NONE("NONE"),
  INSTA360("INSTA360"),
  DJI_OSMO("DJI OSMO"),
  OPEN_GOPRO("GOPRO"),
  OTHER("CAM");

  companion object {
    fun fromCode(code: Int): CamProto = entries.getOrElse(code) { NONE }
  }
}

data class StageDef(
  val id: Int,
  val name: String,
  val type: StageType,
  val lengthKm: Float,
  val targetSec: Float,
)

/** Remote control opcodes written to characteristic 0xFF13 on T4S3_HUD. */
object PhoneRemoteOpcode {
  const val CYCLE_VIEW = 1
  const val START_OR_MARK = 2
  const val TOGGLE_MENU = 3
  const val CYCLE_AUDIO_MODE = 4
  const val SET_ROUTE_MODE = 5
  const val CAM_REC_TOGGLE = 6
  const val CAM_HILIGHT = 7
  const val SET_AUDIO_OUT = 8
  const val LOCK_START_FLAG = 9
  const val LOCK_FINISH_FLAG = 10
  const val CYCLE_STAGE = 11
  const val ABORT_COUNTDOWN = 12
  const val CYCLE_FREE_TYPE = 13
  const val TOGGLE_GATE_MODE = 14
  const val OPEN_TRACK_MAP = 15
  const val SELECT_DRIVER = 16
  const val TOGGLE_REVERSE = 17
  const val CYCLE_GNSS_RATE = 18
  const val RESET_GNSS_JITTER = 19
  const val SET_FRIENDS_MODE = 20
  const val SET_FRIENDS_CHASE = 21
  const val HAND_TO_FRIEND = 22
}

data class GnssSatBarInfo(
  val gnssId: Int,
  val svId: Int,
  val cno: Int,
  val elev: Int,
  val used: Boolean,
)

data class HudGnssDebug(
  val ubloxOnline: Boolean = false,
  val gpsFixOk: Boolean = false,
  val rawFixOk: Boolean = false,
  val driveMode18Hz: Boolean = false,
  val drag25Mode: Boolean = false,
  val utcValid: Boolean = false,
  val rateMode: Int = 0, // 0=AUTO, 1=10Hz, 2=18Hz
  val fixType: Int = 0,  // 0=NO, 2=2D, 3=3D, 4=DR
  val friendsLocked: Boolean = false,
  val friendsChaseLeader: Boolean = false,
  val pvtHz: Float = 0f,
  val hdop: Float = 9.99f,
  val pdop: Float = 9.99f,
  val vdop: Float = 9.99f,
  val gdop: Float = 9.99f,
  val hAccM: Float = 0f,
  val vAccM: Float = 0f,
  val sAccKph: Float = 0f,
  val altM: Float = 0f,
  val headingDeg: Float = 0f,
  val velN: Float = 0f,
  val velE: Float = 0f,
  val velD: Float = 0f,
  val pvtCount: Long = 0L,
  val navSatCount: Long = 0L,
  val satsUsed: Int = 0,
  val satsTracked: Int = 0,
  val gpsUsed: Int = 0,
  val gpsTrk: Int = 0,
  val galUsed: Int = 0,
  val galTrk: Int = 0,
  val bdsUsed: Int = 0,
  val bdsTrk: Int = 0,
  val gloUsed: Int = 0,
  val gloTrk: Int = 0,
  val cnoMax: Int = 0,
  val cnoAvg: Int = 0,
  val imuDynG: Float = 0f,
  val cep50M: Float = 0f,
  val r95M: Float = 0f,
  val uartBaud: Int = 115200,
  val bars: List<GnssSatBarInfo> = emptyList(),
  val receivedAtMs: Long = 0L,
)

data class HudTelemetry(
  val speedKph: Float = 0f,
  val rpm: Int = 0,
  val gear: Int = 0,
  val stageIdx: Int = 0,
  val activeStageType: StageType = StageType.RALLY,
  val freeGateSeparated: Boolean = true,
  val runState: RunState = RunState.IDLE,
  val gpsFixOk: Boolean = false,
  val obdOk: Boolean = false,
  val deltaSec: Float = 0f,
  val latG: Float = 0f,
  val longG: Float = 0f,
  val activeNoteIdx: Int = 0,
  val ectC: Int = 0,
  val distMeters: Float = 0f,
  val camLinked: Boolean = false,
  val camRecording: Boolean = false,
  val camProto: CamProto = CamProto.NONE,
  val seq: Int = 0,
  val gpsLat: Double = 0.0,
  val gpsLon: Double = 0.0,
  val sats: Int = 0,
  val receivedAtMs: Long = 0L,
)

data class HudCuePacket(
  val cmdType: Int,
  val cueId: Int,
  val flags: Int,
  val extra: Int,
) {
  val isUrgentPreempt: Boolean get() = (flags and 0x01) != 0
  val isHfpRoute: Boolean get() = (flags and 0x02) != 0
  val isIntoTightLink: Boolean get() = (flags and 0x04) != 0
}

data class HudFileEntry(
  val id: Int,
  val name: String,
  val sizeBytes: Int,
)

sealed class HudDataPacket {
  data class ListEntry(val entry: HudFileEntry) : HudDataPacket()
  data class ListDone(val count: Int) : HudDataPacket()
  data class DataChunk(val fileId: Int, val seq: Int, val payload: ByteArray) : HudDataPacket()
  data class DataEof(val fileId: Int, val totalBytes: Int, val crc16: Int) : HudDataPacket()
  data class DataErr(val fileId: Int, val errCode: Int) : HudDataPacket()
  data class PutResult(val ok: Boolean) : HudDataPacket()
}

object HudProtocol {
  val UUID_SERVICE: UUID = UUID.fromString("0000ff10-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_CUE: UUID = UUID.fromString("0000ff11-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_TELEM: UUID = UUID.fromString("0000ff12-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_CMD: UUID = UUID.fromString("0000ff13-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_DATA_CTRL: UUID = UUID.fromString("0000ff14-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_DATA_STREAM: UUID = UUID.fromString("0000ff15-0000-1000-8000-00805f9b34fb")
  val UUID_CCCD: UUID = UUID.fromString("00002902-0000-1000-8000-00805f9b34fb")

  val STAGES: List<StageDef> = listOf(
    StageDef(0, "FREE STAGE", StageType.RALLY, 2.000f, 60.00f),
    StageDef(1, "1/4 MILE DRAG", StageType.DRAG, 0.402336f, 11.08f),
    StageDef(2, "1/2 MILE DRAG", StageType.DRAG, 0.804672f, 17.50f),
  )

  /** Exact 1:1 order with firmware RallyCueId enum (0..68) and bundled WAV assets. */
  val CUE_NAMES: List<String> = listOf(
    "R1", "R2", "R3", "R4", "R5", "R6", "L1", "L2", "L3", "L4", "L5", "L6",
    "HP_R", "HP_L", "SQR_R", "SQR_L", "CHICANE", "FLAT", "INTO", "AND",
    "IMMEDIATE", "IMMEDIATELY", "THEN", "ONTO", "KEEP_IN", "KEEP_OUT",
    "KEEP_L", "KEEP_R", "STAY_L", "STAY_R", "TIGHTENS", "OPENS",
    "LONG", "HALF_LONG", "NARROWS", "OVER_CREST", "OVER_JUMP", "CREST",
    "JUMP", "BUMP", "DIP", "CAUTION", "DANGER", "DONT_CUT", "CUT",
    "BAD_CAMB", "GOOD_CAMB", "SLIPPERY", "WATER", "SURF_CHG",
    "D_30", "D_40", "D_50", "D_60", "D_70", "D_80", "D_90", "D_100",
    "D_120", "D_150", "D_200", "C_5", "C_4", "C_3", "C_2", "C_1",
    "GO", "FLYING_FINISH", "FINISH",
  )

  fun stageFor(index: Int): StageDef = STAGES.getOrElse(index) { STAGES.first() }

  fun stageFor(tel: HudTelemetry): StageDef {
    val base = stageFor(tel.stageIdx)
    return if (tel.stageIdx == 0) base.copy(type = tel.activeStageType) else base
  }

  private fun stageTypeFromCode(code: Int): StageType = when (code and 0x03) {
    1 -> StageType.TRACK
    2 -> StageType.DRAG
    3 -> StageType.DASH
    else -> StageType.RALLY
  }

  fun parseTelemetryPacket(bytes: ByteArray, nowMs: Long = System.currentTimeMillis()): HudTelemetry? {
    if (bytes.size < 20) return null
    if (bytes[0] != 'T'.code.toByte()) return null
    val protoVer = bytes[1]
    if (protoVer != '4'.code.toByte() && protoVer != '5'.code.toByte()) return null
    val buf = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
    val speed10 = buf.getShort(2).toInt() and 0xFFFF
    val rpm = buf.getShort(4).toInt() and 0xFFFF
    val gear = bytes[6].toInt() and 0xFF
    val stByte = bytes[7].toInt() and 0xFF
    val deltaCs = buf.getShort(8).toInt()
    val lat100 = buf.getShort(10).toInt()
    val long100 = buf.getShort(12).toInt()
    val activeNoteIdx = bytes[14].toInt() and 0xFF
    val ectC = bytes[15].toInt() // signed int8
    val distRaw = buf.getShort(16).toInt() and 0xFFFF
    val distMeters = if (protoVer == '5'.code.toByte()) distRaw.toFloat() else distRaw / 10f
    val camByte = bytes[18].toInt() and 0xFF
    val seq = bytes[19].toInt() and 0xFF

    val stIdx = stByte and 0x0F
    val baseStage = stageFor(stIdx)
    val decodedType = stageTypeFromCode(camByte ushr 5)
    val resolvedType = if (stIdx == 0) decodedType else baseStage.type
    val gpsLat = if (bytes.size >= 29) buf.getInt(20) / 1e7 else 0.0
    val gpsLon = if (bytes.size >= 29) buf.getInt(24) / 1e7 else 0.0
    val sats = if (bytes.size >= 29) (bytes[28].toInt() and 0xFF) else 0

    return HudTelemetry(
      speedKph = speed10 / 10f,
      rpm = rpm,
      gear = gear,
      stageIdx = stIdx,
      activeStageType = resolvedType,
      freeGateSeparated = (camByte and 0x80) != 0,
      runState = RunState.fromCode((stByte ushr 4) and 0x03),
      gpsFixOk = (stByte and 0x40) != 0,
      obdOk = (stByte and 0x80) != 0,
      deltaSec = deltaCs / 100f,
      latG = lat100 / 100f,
      longG = long100 / 100f,
      activeNoteIdx = activeNoteIdx,
      ectC = ectC,
      distMeters = distMeters,
      camLinked = (camByte and 0x01) != 0,
      camRecording = (camByte and 0x02) != 0,
      camProto = CamProto.fromCode((camByte ushr 2) and 0x07),
      seq = seq,
      gpsLat = gpsLat,
      gpsLon = gpsLon,
      sats = sats,
      receivedAtMs = nowMs,
    )
  }

  fun parseGnssDebugPacket(bytes: ByteArray, nowMs: Long = System.currentTimeMillis()): HudGnssDebug? {
    if (bytes.size < 58) return null
    if (bytes[0] != 'G'.code.toByte() || bytes[1] != '1'.code.toByte()) return null
    val buf = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
    val f2 = bytes[2].toInt() and 0xFF
    val f3 = bytes[3].toInt() and 0xFF
    val nBars = (bytes[57].toInt() and 0xFF).coerceAtMost((bytes.size - 58) / 4)
    val bars = ArrayList<GnssSatBarInfo>(nBars)
    for (i in 0 until nBars) {
      val o = 58 + i * 4
      val bElevUsed = bytes[o + 3].toInt() and 0xFF
      bars.add(
        GnssSatBarInfo(
          gnssId = bytes[o].toInt() and 0xFF,
          svId = bytes[o + 1].toInt() and 0xFF,
          cno = bytes[o + 2].toInt() and 0xFF,
          elev = bElevUsed and 0x7F,
          used = (bElevUsed and 0x80) != 0,
        )
      )
    }
    val baud = when (bytes[56].toInt() and 0xFF) {
      3 -> 230400
      2 -> 115200
      1 -> 38400
      else -> 9600
    }
    return HudGnssDebug(
      ubloxOnline = (f2 and 0x01) != 0,
      gpsFixOk = (f2 and 0x02) != 0,
      rawFixOk = (f2 and 0x04) != 0,
      driveMode18Hz = (f2 and 0x08) != 0,
      drag25Mode = (f2 and 0x10) != 0,
      utcValid = (f2 and 0x20) != 0,
      rateMode = (f2 ushr 6) and 0x03,
      fixType = f3 and 0x0F,
      friendsChaseLeader = (f3 and 0x40) != 0,
      friendsLocked = (f3 and 0x80) != 0,
      pvtHz = (buf.getShort(4).toInt() and 0xFFFF) / 10f,
      hdop = (buf.getShort(6).toInt() and 0xFFFF) / 100f,
      pdop = (buf.getShort(8).toInt() and 0xFFFF) / 100f,
      vdop = (buf.getShort(10).toInt() and 0xFFFF) / 100f,
      gdop = (buf.getShort(12).toInt() and 0xFFFF) / 100f,
      hAccM = (buf.getShort(14).toInt() and 0xFFFF) / 100f,
      vAccM = (buf.getShort(16).toInt() and 0xFFFF) / 100f,
      sAccKph = (buf.getShort(18).toInt() and 0xFFFF) / 100f,
      altM = buf.getShort(20).toInt() / 10f,
      headingDeg = (buf.getShort(22).toInt() and 0xFFFF) / 10f,
      velN = buf.getShort(24).toInt() / 100f,
      velE = buf.getShort(26).toInt() / 100f,
      velD = buf.getShort(28).toInt() / 100f,
      pvtCount = buf.getInt(30).toLong() and 0xFFFF_FFFFL,
      navSatCount = buf.getInt(34).toLong() and 0xFFFF_FFFFL,
      satsUsed = bytes[38].toInt() and 0xFF,
      satsTracked = bytes[39].toInt() and 0xFF,
      gpsUsed = bytes[40].toInt() and 0xFF,
      gpsTrk = bytes[41].toInt() and 0xFF,
      galUsed = bytes[42].toInt() and 0xFF,
      galTrk = bytes[43].toInt() and 0xFF,
      bdsUsed = bytes[44].toInt() and 0xFF,
      bdsTrk = bytes[45].toInt() and 0xFF,
      gloUsed = bytes[46].toInt() and 0xFF,
      gloTrk = bytes[47].toInt() and 0xFF,
      cnoMax = bytes[48].toInt() and 0xFF,
      cnoAvg = bytes[49].toInt() and 0xFF,
      imuDynG = (buf.getShort(50).toInt() and 0xFFFF) / 100f,
      cep50M = (buf.getShort(52).toInt() and 0xFFFF) / 100f,
      r95M = (buf.getShort(54).toInt() and 0xFFFF) / 100f,
      uartBaud = baud,
      bars = bars,
      receivedAtMs = nowMs,
    )
  }

  fun parseCuePacket(bytes: ByteArray): HudCuePacket? {
    if (bytes.size < 4) return null
    return HudCuePacket(
      cmdType = bytes[0].toInt() and 0xFF,
      cueId = bytes[1].toInt() and 0xFF,
      flags = bytes[2].toInt() and 0xFF,
      extra = bytes[3].toInt() and 0xFF,
    )
  }

  fun crc16CcittStep(crcInit: Int, data: ByteArray, offset: Int = 0, len: Int = data.size - offset): Int {
    var crc = crcInit and 0xFFFF
    val end = minOf(data.size, offset + len)
    for (i in offset until end) {
      crc = crc xor ((data[i].toInt() and 0xFF) shl 8)
      for (b in 0 until 8) {
        crc = if ((crc and 0x8000) != 0) ((crc shl 1) xor 0x1021) and 0xFFFF else (crc shl 1) and 0xFFFF
      }
    }
    return crc and 0xFFFF
  }

  fun parseDataStreamPacket(bytes: ByteArray): HudDataPacket? {
    if (bytes.size < 2) return null
    val op = bytes[0].toInt() and 0xFF
    return when (op) {
      0x01 -> { // LIST_ENTRY: [0x01, id, size_u32_le(4B), nameLen(1B), asciiName...]
        if (bytes.size < 7) return null
        val id = bytes[1].toInt() and 0xFF
        val size = ByteBuffer.wrap(bytes, 2, 4).order(ByteOrder.LITTLE_ENDIAN).int
        val nLen = (bytes[6].toInt() and 0xFF).coerceAtMost(bytes.size - 7)
        val name = String(bytes, 7, nLen, Charsets.US_ASCII)
        HudDataPacket.ListEntry(HudFileEntry(id = id, name = name, sizeBytes = size))
      }
      0x02 -> HudDataPacket.ListDone(count = bytes[1].toInt() and 0xFF)
      0x03 -> { // DATA_CHUNK: [0x03, fileId, seq_u16_le(2B), payload...]
        if (bytes.size < 4) return null
        val fileId = bytes[1].toInt() and 0xFF
        val seq = ByteBuffer.wrap(bytes, 2, 2).order(ByteOrder.LITTLE_ENDIAN).short.toInt() and 0xFFFF
        val payload = bytes.copyOfRange(4, bytes.size)
        HudDataPacket.DataChunk(fileId = fileId, seq = seq, payload = payload)
      }
      0x04 -> { // DATA_EOF: [0x04, fileId, total_u32_le(4B), crc16_u16_le(2B)]
        if (bytes.size < 8) return null
        val fileId = bytes[1].toInt() and 0xFF
        val buf = ByteBuffer.wrap(bytes).order(ByteOrder.LITTLE_ENDIAN)
        val total = buf.getInt(2)
        val crc16 = buf.getShort(6).toInt() and 0xFFFF
        HudDataPacket.DataEof(fileId = fileId, totalBytes = total, crc16 = crc16)
      }
      0x05 -> { // DATA_ERR: [0x05, fileId, errCode]
        if (bytes.size < 3) return null
        HudDataPacket.DataErr(fileId = bytes[1].toInt() and 0xFF, errCode = bytes[2].toInt() and 0xFF)
      }
      0x06 -> { // PUT_RESULT: [0x06, ok(1|0)]
        HudDataPacket.PutResult(ok = (bytes[1].toInt() and 0xFF) != 0)
      }
      else -> null
    }
  }

  /**
   * Locate RIFF/WAVE "data" chunk (offset, length) after validating PCM 16kHz mono 16-bit "fmt ",
   * supporting headers longer than 44 bytes and safely handling unsigned 32-bit chunk sizes.
   */
  fun findWavDataChunk(wavBytes: ByteArray): Pair<Int, Int>? {
    if (wavBytes.size < 44) return null
    if (wavBytes[0] != 'R'.code.toByte() || wavBytes[1] != 'I'.code.toByte() ||
      wavBytes[2] != 'F'.code.toByte() || wavBytes[3] != 'F'.code.toByte()
    ) return null
    if (wavBytes[8] != 'W'.code.toByte() || wavBytes[9] != 'A'.code.toByte() ||
      wavBytes[10] != 'V'.code.toByte() || wavBytes[11] != 'E'.code.toByte()
    ) return null
    val buf = ByteBuffer.wrap(wavBytes).order(ByteOrder.LITTLE_ENDIAN)
    val totalLen = wavBytes.size.toLong()
    var pos = 12L
    var validFmt = false
    var dataSpan: Pair<Int, Int>? = null
    while (pos + 8L <= totalLen) {
      val posInt = pos.toInt()
      val id = String(wavBytes, posInt, 4, Charsets.US_ASCII)
      val chunkSize = buf.getInt(posInt + 4).toLong() and 0xFFFF_FFFFL
      val dataStart = pos + 8L
      val avail = totalLen - dataStart
      if (id == "fmt ") {
        if (chunkSize < 16L || avail < 16L) return null
        val fmtOff = dataStart.toInt()
        val audioFormat = buf.getShort(fmtOff).toInt() and 0xFFFF
        val numChannels = buf.getShort(fmtOff + 2).toInt() and 0xFFFF
        val sampleRate = buf.getInt(fmtOff + 4).toLong() and 0xFFFF_FFFFL
        val bitsPerSample = buf.getShort(fmtOff + 14).toInt() and 0xFFFF
        if (audioFormat != 1 || numChannels != 1 || sampleRate != 16000L || bitsPerSample != 16) {
          return null
        }
        validFmt = true
      } else if (id == "data") {
        val clampedLen = minOf(chunkSize, avail) and 1L.inv()
        if (clampedLen < 2L) return null
        dataSpan = dataStart.toInt() to clampedLen.toInt()
        if (validFmt) return dataSpan
      }
      if (chunkSize > avail) break
      val paddedSize = chunkSize + (chunkSize and 1L)
      val nextPos = dataStart + paddedSize
      if (nextPos <= pos) return null
      pos = nextPos
    }
    return if (validFmt) dataSpan else null
  }
}
