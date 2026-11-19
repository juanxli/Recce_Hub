package com.reccehud.bridge.ui.main

import com.reccehud.bridge.protocol.HudProtocol
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import org.junit.Assert.assertEquals
import org.junit.Test

class MainScreenViewModelTest {
  @Test
  fun remoteOpcodes_matchFirmwareProtocol() {
    assertEquals(2, PhoneRemoteOpcode.START_OR_MARK)
    assertEquals(9, PhoneRemoteOpcode.LOCK_START_FLAG)
    assertEquals(10, PhoneRemoteOpcode.LOCK_FINISH_FLAG)
    assertEquals(11, PhoneRemoteOpcode.CYCLE_STAGE)
    assertEquals(12, PhoneRemoteOpcode.ABORT_COUNTDOWN)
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
