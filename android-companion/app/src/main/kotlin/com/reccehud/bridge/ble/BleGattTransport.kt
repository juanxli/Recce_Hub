package com.reccehud.bridge.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.content.Context
import android.content.SharedPreferences
import android.os.Build
import android.os.Handler
import android.os.SystemClock
import androidx.core.content.edit
import com.reccehud.bridge.protocol.HudProtocol
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import java.util.UUID
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update

/**
 * GATT transport layer: connection lifecycle, MTU negotiation, serialized GATT op queue,
 * CCCD subscriptions, heartbeat watchdog, and reconnect backoff.
 */
@SuppressLint("MissingPermission")
internal class BleGattTransport(
  private val appContext: Context,
  private val btManager: BluetoothManager,
  private val prefs: SharedPreferences,
  private val mainHandler: Handler,
  private val stateFlow: MutableStateFlow<HudBridgeUiState>,
  private val addLog: (String) -> Unit,
  private val canReconnectEnv: () -> Boolean,
  private val getCachedAudioClips: () -> Int,
  private val loadLocalFileNames: () -> List<String>,
  private val isTransferActive: () -> Boolean,
  private val onStopAudioAndScan: () -> Unit,
  private val onAbortTransfer: (reason: String) -> Unit,
  private val onClearUploads: () -> Unit,
  private val onStartReconnectScan: () -> Unit,
  private val onSavedHudUnreachable: () -> Unit,
  private val onMtuNegotiated: () -> Unit,
  private val onIncomingPacket: (gatt: BluetoothGatt, uuid: UUID, bytes: ByteArray) -> Unit,
) {
  companion object {
    private const val CONNECT_TIMEOUT_MS = 12_000L
    private const val GATT_OP_TIMEOUT_MS = 3_500L
    private const val MTU_OP_TIMEOUT_MS = 2_500L
    private const val HEARTBEAT_CHECK_INTERVAL_MS = 1_000L
    internal const val HEARTBEAT_TIMEOUT_MS = 3_500L

    internal fun isHeartbeatExpired(
      lastRxElapsedMs: Long,
      nowElapsedMs: Long,
      timeoutMs: Long = HEARTBEAT_TIMEOUT_MS,
    ): Boolean = lastRxElapsedMs > 0L && (nowElapsedMs - lastRxElapsedMs) > timeoutMs

    internal fun reconnectDelayMs(attempt: Int): Long =
      minOf(5_000L, 1_500L + attempt.coerceAtLeast(0) * 1_000L)
  }

  @Volatile private var activeGatt: BluetoothGatt? = null
  @Volatile private var connectingMac: String = ""
  @Volatile private var chCue: BluetoothGattCharacteristic? = null
  @Volatile private var chTelem: BluetoothGattCharacteristic? = null
  @Volatile private var chCmd: BluetoothGattCharacteristic? = null
  @Volatile private var chDataCtrl: BluetoothGattCharacteristic? = null
  @Volatile private var chDataStream: BluetoothGattCharacteristic? = null
  @Volatile private var connectingFromSavedMac = false
  @Volatile private var cueSubscribed = false
  @Volatile private var telemSubscribed = false
  @Volatile private var dataSubscribed = false

  @Volatile private var userInitiatedDisconnect = false
  @Volatile private var autoReconnectEnabled = false
  @Volatile private var lastRxElapsedMs = 0L
  @Volatile private var reconnectAttempt = 0
  @Volatile var negotiatedMtu = 23
    private set
  @Volatile private var mtuRequestedOnce = false

  private val gattOpQueue = GattOpQueue()
  private val cccdRetriedUuids = HashSet<UUID>()

  private val opTimeoutRunnable = Runnable { onGattOpTimeout() }
  private val connectTimeoutRunnable = Runnable { onConnectTimeout() }
  private val discoverServicesRunnable = Runnable {
    if (activeGatt != null) {
      enqueueGattOp(GattOp.DiscoverServices)
    }
  }
  private val reconnectRunnable = Runnable {
    if (autoReconnectEnabled && !userInitiatedDisconnect && stateFlow.value.linkState == BleLinkState.RECONNECTING) {
      onStartReconnectScan()
    }
  }
  private val heartbeatRunnable: Runnable = object : Runnable {
    override fun run() {
      checkHeartbeat()
    }
  }

  val hasDataCtrl: Boolean
    get() = chDataCtrl != null

  val isDataServiceReady: Boolean
    get() = chDataCtrl != null && chDataStream != null && dataSubscribed

  val isAutoReconnectActive: Boolean
    get() = autoReconnectEnabled && !userInitiatedDisconnect

  fun disableAutoReconnect(userInitiated: Boolean = false) {
    if (userInitiated) {
      userInitiatedDisconnect = true
    }
    autoReconnectEnabled = false
    reconnectAttempt = 0
    mainHandler.removeCallbacks(reconnectRunnable)
  }

  fun scheduleReconnectRetry() {
    val delay = reconnectDelayMs(reconnectAttempt++)
    mainHandler.postDelayed(reconnectRunnable, delay)
  }

  fun requestMtuIfNeeded(): Boolean {
    if (negotiatedMtu < 100 && !mtuRequestedOnce &&
      Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE
    ) {
      mtuRequestedOnce = true
      enqueueGattOp(GattOp.RequestMtu)
      return true
    }
    return false
  }

  fun enqueueGattOp(op: GattOp) {
    gattOpQueue.enqueue(op)
    drainGattOps()
  }

  fun connectToAddress(address: String, displayName: String?, fromSavedMac: Boolean) {
    val adapter = btManager.adapter
    if (adapter == null || !adapter.isEnabled) {
      addLog("ERR: Bluetooth is OFF")
      return
    }
    userInitiatedDisconnect = false
    mainHandler.removeCallbacks(reconnectRunnable)
    closeGattOnly()

    val dev = try {
      adapter.getRemoteDevice(address)
    } catch (_: IllegalArgumentException) {
      addLog("ERR: Invalid BLE MAC $address")
      return
    }

    val safeName = displayName?.takeIf { it.isNotBlank() }
      ?: try { dev.name } catch (_: SecurityException) { null }
      ?: "T4S3_HUD"
    connectingFromSavedMac = fromSavedMac
    connectingMac = address
    stateFlow.update {
      it.copy(
        linkState = BleLinkState.CONNECTING,
        connectedName = safeName,
        connectedMac = address,
      )
    }
    addLog("Connecting to $safeName [$address]...")
    mainHandler.postDelayed(connectTimeoutRunnable, CONNECT_TIMEOUT_MS)

    val gatt = try {
      dev.connectGatt(appContext, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
    } catch (e: SecurityException) {
      mainHandler.removeCallbacks(connectTimeoutRunnable)
      connectingFromSavedMac = false
      connectingMac = ""
      addLog("ERR Connect: ${e.message}")
      stateFlow.update {
        it.copy(linkState = BleLinkState.DISCONNECTED, connectedName = "", connectedMac = "")
      }
      return
    }

    if (gatt == null) {
      mainHandler.removeCallbacks(connectTimeoutRunnable)
      val wasSaved = connectingFromSavedMac
      connectingFromSavedMac = false
      connectingMac = ""
      addLog("ERR: connectGatt returned null")
      if (autoReconnectEnabled && !userInitiatedDisconnect) {
        handleUnexpectedLinkLoss("connectGatt returned null")
        return
      }
      stateFlow.update {
        it.copy(linkState = BleLinkState.DISCONNECTED, connectedName = "", connectedMac = "")
      }
      if (wasSaved) {
        addLog("Saved HUD unreachable; scanning...")
        onSavedHudUnreachable()
      }
      return
    }
    activeGatt = gatt
  }

  fun disconnect() {
    userInitiatedDisconnect = true
    autoReconnectEnabled = false
    reconnectAttempt = 0
    mainHandler.removeCallbacks(reconnectRunnable)
    onStopAudioAndScan()
    onAbortTransfer("Disconnected")
    closeGattOnly()
    stateFlow.update {
      it.copy(
        linkState = BleLinkState.DISCONNECTED,
        connectedName = "",
        connectedMac = "",
        transfer = it.transfer.copy(downloading = false, dataServiceReady = false),
      )
    }
    addLog("Disconnected from HUD")
  }

  fun promoteOnLiveTelemetry(gatt: BluetoothGatt) {
    if (stateFlow.value.linkState == BleLinkState.CONNECTING) {
      telemSubscribed = true
      promoteToLinkedIfReady(gatt, "Live 0xFF12 stream active")
    }
  }

  fun closeGattOnly() {
    mainHandler.removeCallbacks(connectTimeoutRunnable)
    mainHandler.removeCallbacks(opTimeoutRunnable)
    mainHandler.removeCallbacks(heartbeatRunnable)
    mainHandler.removeCallbacks(discoverServicesRunnable)
    onClearUploads()
    connectingFromSavedMac = false
    connectingMac = ""
    cueSubscribed = false
    telemSubscribed = false
    dataSubscribed = false
    negotiatedMtu = 23
    mtuRequestedOnce = false
    lastRxElapsedMs = 0L
    cccdRetriedUuids.clear()
    gattOpQueue.clear()
    chCue = null
    chTelem = null
    chCmd = null
    chDataCtrl = null
    chDataStream = null
    val g = activeGatt
    activeGatt = null
    g?.let {
      try {
        it.disconnect()
      } catch (_: Exception) {}
      try {
        it.close()
      } catch (_: Exception) {}
    }
  }

  private fun checkHeartbeat() {
    if (stateFlow.value.linkState != BleLinkState.LINKED) return
    val nowMs = SystemClock.elapsedRealtime()
    val hbTimeoutMs = if (isTransferActive()) 12_000L else HEARTBEAT_TIMEOUT_MS
    if (isHeartbeatExpired(lastRxElapsedMs, nowMs, hbTimeoutMs)) {
      handleUnexpectedLinkLoss("Out of range (no telemetry >${hbTimeoutMs / 1000}s)")
      return
    }
    mainHandler.postDelayed(heartbeatRunnable, HEARTBEAT_CHECK_INTERVAL_MS)
  }

  private fun handleUnexpectedLinkLoss(reason: String) {
    mainHandler.removeCallbacks(reconnectRunnable)
    onStopAudioAndScan()
    onAbortTransfer("BLE link lost: $reason")
    closeGattOnly()
    addLog("DISCONNECTED: $reason")

    if (autoReconnectEnabled && !userInitiatedDisconnect && canReconnectEnv()) {
      val delay = reconnectDelayMs(reconnectAttempt++)
      stateFlow.update {
        it.copy(
          linkState = BleLinkState.RECONNECTING,
          connectedName = "",
          connectedMac = "",
          transfer = it.transfer.copy(downloading = false, dataServiceReady = false),
        )
      }
      addLog("Auto-reconnecting in ${delay}ms (attempt #$reconnectAttempt)...")
      mainHandler.postDelayed(reconnectRunnable, delay)
    } else {
      stateFlow.update {
        it.copy(
          linkState = BleLinkState.DISCONNECTED,
          connectedName = "",
          connectedMac = "",
          transfer = it.transfer.copy(downloading = false, dataServiceReady = false),
        )
      }
    }
  }

  private fun onConnectTimeout() {
    if (stateFlow.value.linkState != BleLinkState.CONNECTING) return
    val wasSaved = connectingFromSavedMac
    addLog("WARN: BLE connect timeout (12s)")
    if (autoReconnectEnabled && !userInitiatedDisconnect) {
      handleUnexpectedLinkLoss("Connect timeout")
      return
    }
    closeGattOnly()
    stateFlow.update {
      it.copy(
        linkState = BleLinkState.DISCONNECTED,
        connectedName = "",
        connectedMac = "",
      )
    }
    if (wasSaved) {
      addLog("Saved HUD unreachable; scanning...")
      onSavedHudUnreachable()
    }
  }

  private fun isCurrentGatt(gatt: BluetoothGatt): Boolean {
    val cur = activeGatt
    if (cur === gatt) return true
    if (cur == null && connectingMac.isNotEmpty() && gatt.device?.address == connectingMac) {
      activeGatt = gatt
      return true
    }
    return false
  }

  private fun onGattOpTimeout() {
    val timedOut = gattOpQueue.timeoutCurrent() ?: return
    addLog("WARN: BLE op timeout ($timedOut)")
    if (stateFlow.value.linkState == BleLinkState.LINKED && timedOut is GattOp.WriteCmd) {
      handleUnexpectedLinkLoss("GATT write timeout")
      return
    }
    if (timedOut is GattOp.WriteDataCtrl) {
      addLog("WARN: BLE data ctrl op timeout; continuing")
    }
    if (timedOut is GattOp.DiscoverServices) {
      mainHandler.post { activeGatt?.let { enqueueGattOp(GattOp.DiscoverServices) } }
    }
    drainGattOps()
  }

  private fun drainGattOps() {
    while (true) {
      val gatt = activeGatt ?: run {
        gattOpQueue.clear()
        return
      }
      val next = gattOpQueue.pollNextToStart() ?: return
      val timeoutMs = if (next is GattOp.RequestMtu) MTU_OP_TIMEOUT_MS else GATT_OP_TIMEOUT_MS
      mainHandler.postDelayed(opTimeoutRunnable, timeoutMs)

      var initiated = false
      try {
        when (next) {
          GattOp.RequestMtu -> {
            initiated = gatt.requestMtu(247)
          }
          GattOp.DiscoverServices -> {
            initiated = gatt.discoverServices()
          }
          is GattOp.EnableNotify -> {
            val ch = when (next.charUuid) {
              HudProtocol.UUID_CHAR_CUE -> chCue
              HudProtocol.UUID_CHAR_TELEM -> chTelem
              HudProtocol.UUID_CHAR_DATA_STREAM -> chDataStream
              else -> null
            }
            if (ch != null) {
              gatt.setCharacteristicNotification(ch, true)
              val cccd = ch.getDescriptor(HudProtocol.UUID_CCCD)
              if (cccd != null) {
                initiated = writeDescriptorCompat(gatt, cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
              } else if (next.charUuid != HudProtocol.UUID_CHAR_DATA_STREAM) {
                addLog("ERR: Missing CCCD on ${next.charUuid}")
              }
            }
          }
          is GattOp.WriteCmd -> {
            val ch = chCmd
            if (ch != null) {
              val payload = byteArrayOf((next.opcode and 0xFF).toByte(), (next.arg and 0xFF).toByte())
              val hasResp = (ch.properties and BluetoothGattCharacteristic.PROPERTY_WRITE) != 0
              val wType = if (hasResp) BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
              else BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
              initiated = writeCharCompat(gatt, ch, payload, wType)
              if (initiated) {
                addLog("TX 0xFF13 OP=${next.opcode} ARG=${next.arg}")
              }
            }
          }
          is GattOp.WriteDataCtrl -> {
            val ch = chDataCtrl
            if (ch != null) {
              val isAck = next.payload.isNotEmpty() && (next.payload[0].toInt() and 0xFF) == 0x04
              val hasNoResp = (ch.properties and BluetoothGattCharacteristic.PROPERTY_WRITE_NO_RESPONSE) != 0
              val hasResp = (ch.properties and BluetoothGattCharacteristic.PROPERTY_WRITE) != 0
              val wType = if (isAck && hasNoResp) {
                BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
              } else if (hasResp) {
                BluetoothGattCharacteristic.WRITE_TYPE_DEFAULT
              } else {
                BluetoothGattCharacteristic.WRITE_TYPE_NO_RESPONSE
              }
              initiated = writeCharCompat(gatt, ch, next.payload, wType)
            }
          }
        }
      } catch (e: SecurityException) {
        addLog("ERR GATT op: ${e.message}")
        initiated = false
      }

      if (initiated) {
        return
      }
      mainHandler.removeCallbacks(opTimeoutRunnable)
      gattOpQueue.failIfStillInFlight(next)
    }
  }

  @Suppress("DEPRECATION")
  private fun writeDescriptorCompat(
    gatt: BluetoothGatt,
    desc: BluetoothGattDescriptor,
    value: ByteArray,
  ): Boolean {
    return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      gatt.writeDescriptor(desc, value) == BluetoothStatusCodes.SUCCESS
    } else {
      desc.value = value
      gatt.writeDescriptor(desc)
    }
  }

  @Suppress("DEPRECATION")
  private fun writeCharCompat(
    gatt: BluetoothGatt,
    ch: BluetoothGattCharacteristic,
    value: ByteArray,
    writeType: Int,
  ): Boolean {
    return if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      gatt.writeCharacteristic(ch, value, writeType) == BluetoothStatusCodes.SUCCESS
    } else {
      ch.writeType = writeType
      ch.value = value
      gatt.writeCharacteristic(ch)
    }
  }

  private fun promoteToLinkedIfReady(gatt: BluetoothGatt, reason: String) {
    if (stateFlow.value.linkState == BleLinkState.LINKED) return
    mainHandler.removeCallbacks(connectTimeoutRunnable)
    mainHandler.removeCallbacks(reconnectRunnable)
    userInitiatedDisconnect = false
    autoReconnectEnabled = true
    reconnectAttempt = 0
    lastRxElapsedMs = SystemClock.elapsedRealtime()
    mainHandler.removeCallbacks(heartbeatRunnable)
    mainHandler.postDelayed(heartbeatRunnable, HEARTBEAT_CHECK_INTERVAL_MS)

    val dev = gatt.device
    val mac = dev.address.orEmpty()
    val nm = stateFlow.value.connectedName.ifEmpty {
      try { dev.name.orEmpty() } catch (_: SecurityException) { "" }.ifEmpty { "T4S3_HUD" }
    }
    prefs.edit {
      putString("saved_mac", mac)
      putString("saved_name", nm)
    }
    stateFlow.update {
      it.copy(
        linkState = BleLinkState.LINKED,
        savedMac = mac,
        savedName = nm,
        cachedAudioClips = getCachedAudioClips(),
        transfer = it.transfer.copy(
          dataServiceReady = (chDataCtrl != null && chDataStream != null && dataSubscribed),
          downloadedFiles = loadLocalFileNames(),
        ),
      )
    }
    addLog("LINKED · $reason")
    enqueueGattOp(GattOp.RequestMtu)
    if (!cueSubscribed && chCue != null) {
      enqueueGattOp(GattOp.EnableNotify(HudProtocol.UUID_CHAR_CUE))
    }
    if (!dataSubscribed && chDataStream != null) {
      enqueueGattOp(GattOp.EnableNotify(HudProtocol.UUID_CHAR_DATA_STREAM))
    }
    enqueueGattOp(
      GattOp.WriteCmd(
        PhoneRemoteOpcode.SET_AUDIO_OUT,
        if (stateFlow.value.phoneAudioOut) 1 else 0,
      )
    )
    enqueueGattOp(
      GattOp.WriteCmd(
        PhoneRemoteOpcode.SET_ROUTE_MODE,
        if (stateFlow.value.hfpCallRoute) 1 else 0,
      )
    )
  }

  private val gattCallback = object : BluetoothGattCallback() {
    override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
      if (!isCurrentGatt(gatt)) return
      mainHandler.removeCallbacks(connectTimeoutRunnable)
      if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
        connectingFromSavedMac = false
        connectingMac = ""
        addLog("GATT connected; discovering services...")
        // Delay 250ms before DiscoverServices so Android GATT cache & connection settle cleanly
        mainHandler.removeCallbacks(discoverServicesRunnable)
        mainHandler.postDelayed(discoverServicesRunnable, 250L)
      } else {
        val wasSaved = connectingFromSavedMac
        connectingFromSavedMac = false
        connectingMac = ""
        mainHandler.post {
          if (gatt === activeGatt) {
            if (autoReconnectEnabled && !userInitiatedDisconnect) {
              handleUnexpectedLinkLoss("GATT disconnected (status=$status)")
              return@post
            }
            addLog("GATT disconnected (status=$status)")
            onStopAudioAndScan()
            onAbortTransfer("BLE link dropped")
            closeGattOnly()
            stateFlow.update {
              it.copy(
                linkState = BleLinkState.DISCONNECTED,
                connectedName = "",
                connectedMac = "",
                transfer = it.transfer.copy(downloading = false, dataServiceReady = false),
              )
            }
            if (wasSaved) {
              addLog("Saved HUD unreachable; scanning...")
              onSavedHudUnreachable()
            }
          }
        }
      }
    }

    override fun onMtuChanged(gatt: BluetoothGatt, mtu: Int, status: Int) {
      if (!isCurrentGatt(gatt)) return
      if (status == BluetoothGatt.GATT_SUCCESS && mtu >= 23) {
        negotiatedMtu = mtu
      }
      addLog("MTU negotiated: $mtu (st=$status)")
      if (gattOpQueue.completeIfMatches { it is GattOp.RequestMtu }) {
        mainHandler.removeCallbacks(opTimeoutRunnable)
        drainGattOps()
      }
      onMtuNegotiated()
    }

    override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
      if (!isCurrentGatt(gatt)) return
      if (gattOpQueue.completeIfMatches { it is GattOp.DiscoverServices }) {
        mainHandler.removeCallbacks(opTimeoutRunnable)
        drainGattOps()
      }
      if (status != BluetoothGatt.GATT_SUCCESS) {
        addLog("ERR discoverServices status=$status")
        mainHandler.post { if (gatt === activeGatt) disconnect() }
        return
      }
      val svc = gatt.getService(HudProtocol.UUID_SERVICE)
      if (svc == null) {
        addLog("ERR: Service 0xFF10 not found on device")
        mainHandler.post { if (gatt === activeGatt) disconnect() }
        return
      }
      chCue = svc.getCharacteristic(HudProtocol.UUID_CHAR_CUE)
      chTelem = svc.getCharacteristic(HudProtocol.UUID_CHAR_TELEM)
      chCmd = svc.getCharacteristic(HudProtocol.UUID_CHAR_CMD)
      chDataCtrl = svc.getCharacteristic(HudProtocol.UUID_CHAR_DATA_CTRL)
      chDataStream = svc.getCharacteristic(HudProtocol.UUID_CHAR_DATA_STREAM)

      if (chCue == null || chTelem == null || chCmd == null) {
        addLog("ERR: Missing 0xFF11/12/13 characteristics")
        mainHandler.post { if (gatt === activeGatt) disconnect() }
        return
      }
      if (chDataCtrl == null || chDataStream == null) {
        addLog("Note: 0xFF14/0xFF15 data transfer unavailable on this firmware")
      }
      enqueueGattOp(GattOp.EnableNotify(HudProtocol.UUID_CHAR_CUE))
      enqueueGattOp(GattOp.EnableNotify(HudProtocol.UUID_CHAR_TELEM))
      if (chDataStream != null) {
        enqueueGattOp(GattOp.EnableNotify(HudProtocol.UUID_CHAR_DATA_STREAM))
      }
    }

    override fun onDescriptorWrite(
      gatt: BluetoothGatt,
      descriptor: BluetoothGattDescriptor,
      status: Int,
    ) {
      if (!isCurrentGatt(gatt)) return
      val charUuid = descriptor.characteristic?.uuid
      if (gattOpQueue.completeIfMatches { it is GattOp.EnableNotify && it.charUuid == charUuid }) {
        mainHandler.removeCallbacks(opTimeoutRunnable)
        drainGattOps()
      }
      if (status != BluetoothGatt.GATT_SUCCESS) {
        val shortUuid = charUuid?.toString()?.takeIf { it.length >= 8 }?.substring(4, 8) ?: "????"
        if (charUuid != null && cccdRetriedUuids.add(charUuid)) {
          addLog("WARN CCCD $shortUuid st=$status; retrying...")
          mainHandler.postDelayed({
            if (activeGatt === gatt) enqueueGattOp(GattOp.EnableNotify(charUuid))
          }, 250L)
          return
        }
        if (charUuid == HudProtocol.UUID_CHAR_DATA_STREAM) {
          addLog("WARN: 0xFF15 CCCD failed (st=$status); file sync disabled")
          return
        }
        addLog("ERR CCCD write $shortUuid st=$status")
        mainHandler.post { if (gatt === activeGatt) disconnect() }
        return
      }
      when (charUuid) {
        HudProtocol.UUID_CHAR_CUE -> cueSubscribed = true
        HudProtocol.UUID_CHAR_TELEM -> telemSubscribed = true
        HudProtocol.UUID_CHAR_DATA_STREAM -> {
          dataSubscribed = true
          stateFlow.update {
            it.copy(transfer = it.transfer.copy(dataServiceReady = (chDataCtrl != null)))
          }
        }
      }

      if (cueSubscribed && telemSubscribed) {
        promoteToLinkedIfReady(gatt, "Subscribed to 0xFF11 + 0xFF12")
      }
    }

    override fun onCharacteristicWrite(
      gatt: BluetoothGatt,
      characteristic: BluetoothGattCharacteristic,
      status: Int,
    ) {
      if (!isCurrentGatt(gatt)) return
      if (status != BluetoothGatt.GATT_SUCCESS) {
        addLog("WARN char write st=$status uuid=${characteristic.uuid}")
      }
      val completed = gattOpQueue.completeIfMatches { op ->
        (characteristic.uuid == HudProtocol.UUID_CHAR_CMD && op is GattOp.WriteCmd) ||
          (characteristic.uuid == HudProtocol.UUID_CHAR_DATA_CTRL && op is GattOp.WriteDataCtrl)
      }
      if (completed) {
        mainHandler.removeCallbacks(opTimeoutRunnable)
        drainGattOps()
      }
    }

    override fun onCharacteristicChanged(
      gatt: BluetoothGatt,
      characteristic: BluetoothGattCharacteristic,
      value: ByteArray,
    ) {
      if (!isCurrentGatt(gatt)) return
      lastRxElapsedMs = SystemClock.elapsedRealtime()
      onIncomingPacket(gatt, characteristic.uuid, value)
    }

    @Deprecated("Deprecated in Android 13")
    @Suppress("DEPRECATION")
    override fun onCharacteristicChanged(
      gatt: BluetoothGatt,
      characteristic: BluetoothGattCharacteristic,
    ) {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) return
      if (!isCurrentGatt(gatt)) return
      val value = characteristic.value ?: return
      lastRxElapsedMs = SystemClock.elapsedRealtime()
      onIncomingPacket(gatt, characteristic.uuid, value)
    }
  }
}
