package com.reccehud.bridge.ui.main

import com.reccehud.bridge.protocol.HudProtocol
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import org.junit.Assert.assertEquals
import org.junit.Test

class MainScreenViewModelTest {
  @Test
  fun remoteOpcodes_matchFirmwareProtocol() {
    assertEquals(1, PhoneRemoteOpcode.CYCLE_VIEW)
    assertEquals(2, PhoneRemoteOpcode.START_OR_MARK)
    assertEquals(3, PhoneRemoteOpcode.TOGGLE_MENU)
    assertEquals(4, PhoneRemoteOpcode.CYCLE_AUDIO_MODE)
    assertEquals(5, PhoneRemoteOpcode.SET_ROUTE_MODE)
    assertEquals(6, PhoneRemoteOpcode.CAM_REC_TOGGLE)
    assertEquals(7, PhoneRemoteOpcode.CAM_HILIGHT)
    assertEquals(8, PhoneRemoteOpcode.SET_AUDIO_OUT)
    assertEquals(9, PhoneRemoteOpcode.LOCK_START_FLAG)
    assertEquals(10, PhoneRemoteOpcode.LOCK_FINISH_FLAG)
    assertEquals(11, PhoneRemoteOpcode.CYCLE_STAGE)
    assertEquals(12, PhoneRemoteOpcode.ABORT_COUNTDOWN)
    assertEquals(13, PhoneRemoteOpcode.CYCLE_FREE_TYPE)
    assertEquals(14, PhoneRemoteOpcode.TOGGLE_GATE_MODE)
    assertEquals(15, PhoneRemoteOpcode.OPEN_TRACK_MAP)
    assertEquals(16, PhoneRemoteOpcode.SELECT_DRIVER)
    assertEquals(17, PhoneRemoteOpcode.TOGGLE_REVERSE)
  }

  @Test
  fun cuePacket_parsesFlagsCleanly() {
    val pkt = HudProtocol.parseCuePacket(byteArrayOf(1, 57, 0x05, 0))!!
    assertEquals(1, pkt.cmdType)
    assertEquals(57, pkt.cueId)
    assertEquals(true, pkt.isUrgentPreempt)
    assertEquals(false, pkt.isHfpRoute)
    assertEquals(true, pkt.isIntoTightLink)
  }
}
