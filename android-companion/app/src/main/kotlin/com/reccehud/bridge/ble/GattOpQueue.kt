package com.reccehud.bridge.ble

import java.util.ArrayDeque
import java.util.UUID

internal sealed class GattOp {
  data object RequestMtu : GattOp()
  data object DiscoverServices : GattOp()
  data class EnableNotify(val charUuid: UUID) : GattOp()
  data class WriteCmd(val opcode: Int, val arg: Int) : GattOp()
  data class WriteDataCtrl(val payload: ByteArray) : GattOp()
}

/**
 * Thread-safe GATT operation serializer that matches incoming Android callbacks against
 * the active in-flight op (preventing unsolicited onMtuChanged on Android 14+ from advancing
 * unrelated ops) while allowing Binder IPC to execute outside the lock.
 */
internal class GattOpQueue {
  private val lock = Any()
  private val queue = ArrayDeque<GattOp>()
  private var inFlight: GattOp? = null

  fun enqueue(op: GattOp) {
    synchronized(lock) {
      queue.addLast(op)
    }
  }

  fun pollNextToStart(): GattOp? = synchronized(lock) {
    if (inFlight != null) return@synchronized null
    val next = queue.pollFirst() ?: return@synchronized null
    inFlight = next
    next
  }

  fun completeIfMatches(predicate: (GattOp) -> Boolean): Boolean = synchronized(lock) {
    val cur = inFlight ?: return@synchronized false
    if (!predicate(cur)) return@synchronized false
    inFlight = null
    true
  }

  fun failIfStillInFlight(op: GattOp): Boolean = synchronized(lock) {
    if (inFlight !== op) return@synchronized false
    inFlight = null
    true
  }

  fun timeoutCurrent(): GattOp? = synchronized(lock) {
    val prev = inFlight
    inFlight = null
    prev
  }

  fun currentInFlight(): GattOp? = synchronized(lock) { inFlight }

  fun clear() {
    synchronized(lock) {
      queue.clear()
      inFlight = null
    }
  }
}
