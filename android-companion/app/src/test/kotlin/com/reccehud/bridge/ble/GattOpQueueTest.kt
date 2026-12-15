package com.reccehud.bridge.ble

import com.reccehud.bridge.protocol.HudProtocol
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

class GattOpQueueTest {
  @Test
  fun pollNextToStart_serializesOneOpInFlightAtATime() {
    val q = GattOpQueue()
    val mtu = GattOp.RequestMtu
    val discover = GattOp.DiscoverServices
    val cmd = GattOp.WriteCmd(2, 0)

    q.enqueue(mtu)
    q.enqueue(discover)
    q.enqueue(cmd)

    assertSame(mtu, q.pollNextToStart())
    assertSame(mtu, q.currentInFlight())
    // Blocked while inFlight is non-null
    assertNull(q.pollNextToStart())

    assertTrue(q.completeIfMatches { it is GattOp.RequestMtu })
    assertNull(q.currentInFlight())

    assertSame(discover, q.pollNextToStart())
    assertTrue(q.completeIfMatches { it is GattOp.DiscoverServices })
    assertEquals(cmd, q.pollNextToStart())
  }

  @Test
  fun completeIfMatches_ignoresUnsolicitedMtuDuringNotifyOrWrite() {
    val q = GattOpQueue()
    val notify = GattOp.EnableNotify(HudProtocol.UUID_CHAR_CUE)
    q.enqueue(notify)
    assertSame(notify, q.pollNextToStart())

    // Simulate unsolicited onMtuChanged while EnableNotify is in flight
    assertFalse(q.completeIfMatches { it is GattOp.RequestMtu })
    assertSame(notify, q.currentInFlight())

    // Wrong characteristic UUID must also be rejected
    assertFalse(q.completeIfMatches {
      it is GattOp.EnableNotify && it.charUuid == HudProtocol.UUID_CHAR_TELEM
    })
    assertSame(notify, q.currentInFlight())

    // Exact match completes and frees queue
    assertTrue(q.completeIfMatches {
      it is GattOp.EnableNotify && it.charUuid == HudProtocol.UUID_CHAR_CUE
    })
    assertNull(q.currentInFlight())
  }

  @Test
  fun failIfStillInFlight_timeoutAndClearBehaveCleanly() {
    val q = GattOpQueue()
    val op1 = GattOp.WriteCmd(9, 0)
    val op2 = GattOp.WriteCmd(10, 0)
    q.enqueue(op1)
    q.enqueue(op2)

    assertSame(op1, q.pollNextToStart())
    // Unrelated op reference must not clear current in-flight op
    assertFalse(q.failIfStillInFlight(op2))
    assertSame(op1, q.currentInFlight())

    // Matching reference clears in-flight op
    assertTrue(q.failIfStillInFlight(op1))
    assertNull(q.currentInFlight())

    assertSame(op2, q.pollNextToStart())
    assertSame(op2, q.timeoutCurrent())
    assertNull(q.currentInFlight())

    q.enqueue(GattOp.RequestMtu)
    q.clear()
    assertNull(q.pollNextToStart())
  }

  @Test
  fun heartbeatAndReconnectDelay_behaveAsExpected() {
    assertFalse(HudBleClient.isHeartbeatExpired(lastRxElapsedMs = 0L, nowElapsedMs = 10_000L))
    assertFalse(HudBleClient.isHeartbeatExpired(lastRxElapsedMs = 5_000L, nowElapsedMs = 8_500L))
    assertTrue(HudBleClient.isHeartbeatExpired(lastRxElapsedMs = 5_000L, nowElapsedMs = 8_501L))

    assertEquals(1_500L, HudBleClient.reconnectDelayMs(0))
    assertEquals(2_500L, HudBleClient.reconnectDelayMs(1))
    assertEquals(4_500L, HudBleClient.reconnectDelayMs(3))
    assertEquals(5_000L, HudBleClient.reconnectDelayMs(4))
    assertEquals(5_000L, HudBleClient.reconnectDelayMs(20))
  }
}
