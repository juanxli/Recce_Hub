package com.reccehud.bridge.protocol

import java.nio.ByteBuffer
import java.nio.ByteOrder
import java.util.UUID

enum class StageType { RALLY, TRACK, DRAG }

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
}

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

object HudProtocol {
  val UUID_SERVICE: UUID = UUID.fromString("0000ff10-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_CUE: UUID = UUID.fromString("0000ff11-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_TELEM: UUID = UUID.fromString("0000ff12-0000-1000-8000-00805f9b34fb")
  val UUID_CHAR_CMD: UUID = UUID.fromString("0000ff13-0000-1000-8000-00805f9b34fb")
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
