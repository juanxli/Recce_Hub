package com.reccehud.bridge.ble

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothAdapter
import android.bluetooth.BluetoothDevice
import android.bluetooth.BluetoothGatt
import android.bluetooth.BluetoothGattCallback
import android.bluetooth.BluetoothGattCharacteristic
import android.bluetooth.BluetoothGattDescriptor
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.BluetoothStatusCodes
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.ParcelUuid
import androidx.core.content.ContextCompat
import androidx.core.content.edit
import com.reccehud.bridge.audio.CoDriverAudioEngine
import com.reccehud.bridge.protocol.HudProtocol
import com.reccehud.bridge.protocol.HudTelemetry
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import java.text.SimpleDateFormat
import java.util.ArrayDeque
import java.util.Date
import java.util.Locale
import java.util.UUID
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

enum class BleLinkState {
  DISCONNECTED,
  SCANNING,
  CONNECTING,
  LINKED,
}

data class ScannedHudDevice(
  val name: String,
  val address: String,
  val rssi: Int,
  val hasHudService: Boolean,
)

data class HudBridgeUiState(
  val linkState: BleLinkState = BleLinkState.DISCONNECTED,
  val connectedName: String = "",
  val connectedMac: String = "",
  val savedMac: String = "",
  val savedName: String = "",
  val hasPermissions: Boolean = false,
  val bluetoothEnabled: Boolean = false,
  val showAllBle: Boolean = false,
  val phoneAudioOut: Boolean = true,
  val hfpCallRoute: Boolean = false,
  val cachedAudioClips: Int = 0,
  val scannedDevices: List<ScannedHudDevice> = emptyList(),
  val telemetry: HudTelemetry = HudTelemetry(),
  val logs: List<String> = emptyList(),
)

private sealed class GattOp {
  data object RequestMtu : GattOp()
  data object DiscoverServices : GattOp()
  data class EnableNotify(val charUuid: UUID) : GattOp()
  data class WriteCmd(val opcode: Int, val arg: Int) : GattOp()
}

/**
 * Native Android BLE Central for T4S3_HUD service 0xFF10 (0xFF11 Cue Notify, 0xFF12 Telem Notify, 0xFF13 Remote Cmd).
 */
@SuppressLint("MissingPermission")
class HudBleClient(context: Context) {
  private val appContext = context.applicationContext
  private val prefs = appContext.getSharedPreferences("recce_hud_bridge", Context.MODE_PRIVATE)
  private val btManager = appContext.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager
  private val mainHandler = Handler(Looper.getMainLooper())
  private val timeFmt = SimpleDateFormat("HH:mm:ss", Locale.US)

  val audioEngine = CoDriverAudioEngine(appContext)

  private val _state = MutableStateFlow(
    HudBridgeUiState(
      savedMac = prefs.getString("saved_mac", "").orEmpty(),
      savedName = prefs.getString("saved_name", "").orEmpty(),
      phoneAudioOut = prefs.getBoolean("phone_audio_out", true),
      hfpCallRoute = prefs.getBoolean("hfp_call_route", false),
      hasPermissions = checkBlePermissions(),
      bluetoothEnabled = isBluetoothOn(),
      cachedAudioClips = audioEngine.cachedClipCount,
    )
  )
  val state: StateFlow<HudBridgeUiState> = _state.asStateFlow()

  private var scanner: BluetoothLeScanner? = null
  private var activeGatt: BluetoothGatt? = null
  private var chCue: BluetoothGattCharacteristic? = null
  private var chTelem: BluetoothGattCharacteristic? = null
  private var chCmd: BluetoothGattCharacteristic? = null

  private val discoveredMap = LinkedHashMap<String, ScannedHudDevice>()
  private val opLock = Any()
  private val opQueue = ArrayDeque<GattOp>()
  private var opInFlight: GattOp? = null
  private var quickConnectAfterScan = false

  private val scanTimeoutRunnable = Runnable { stopScanInternal(fromTimeout = true) }
  private val opTimeoutRunnable = Runnable { onGattOpTimeout() }

  init {
    audioEngine.setRouteModeHfp(_state.value.hfpCallRoute)
    addLog("BLE Bridge Ready (0xFF10 native Android)")
  }

  fun requiredPermissions(): Array<String> =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      arrayOf(
        Manifest.permission.BLUETOOTH_SCAN,
        Manifest.permission.BLUETOOTH_CONNECT,
      )
    } else {
      arrayOf(
        Manifest.permission.ACCESS_FINE_LOCATION,
        Manifest.permission.ACCESS_COARSE_LOCATION,
      )
    }

  fun refreshEnvironmentStatus() {
    _state.update {
      it.copy(
        hasPermissions = checkBlePermissions(),
        bluetoothEnabled = isBluetoothOn(),
        cachedAudioClips = audioEngine.cachedClipCount,
      )
    }
  }

  fun setShowAllBle(showAll: Boolean) {
    _state.update { it.copy(showAllBle = showAll) }
    if (_state.value.linkState == BleLinkState.SCANNING) {
      stopScan()
      startScan(autoConnectHud = false)
    }
  }

  fun setPhoneAudioOut(enabled: Boolean) {
    prefs.edit { putBoolean("phone_audio_out", enabled) }
    _state.update { it.copy(phoneAudioOut = enabled) }
    if (_state.value.linkState == BleLinkState.LINKED) {
      sendCmd(PhoneRemoteOpcode.SET_AUDIO_OUT, if (enabled) 1 else 0)
    }
  }

  fun setHfpCallRoute(enabled: Boolean) {
    prefs.edit { putBoolean("hfp_call_route", enabled) }
    audioEngine.setRouteModeHfp(enabled)
    _state.update { it.copy(hfpCallRoute = enabled) }
    if (_state.value.linkState == BleLinkState.LINKED) {
      sendCmd(PhoneRemoteOpcode.SET_ROUTE_MODE, if (enabled) 1 else 0)
    }
  }

  fun testLocalAudio() {
    audioEngine.playTestCue { addLog(it) }
    _state.update { it.copy(cachedAudioClips = audioEngine.cachedClipCount) }
  }

  fun startScan(autoConnectHud: Boolean = false) {
    refreshEnvironmentStatus()
    if (!checkBlePermissions()) {
      addLog("ERR: Grant Nearby Devices / BLE permission first")
      return
    }
    val adapter = btManager.adapter
    if (adapter == null || !adapter.isEnabled) {
      addLog("ERR: Enable Bluetooth first")
      return
    }
    if (_state.value.linkState == BleLinkState.LINKED || _state.value.linkState == BleLinkState.CONNECTING) {
      disconnect()
    }
    stopScanInternal(fromTimeout = false)

    discoveredMap.clear()
    quickConnectAfterScan = autoConnectHud
    scanner = adapter.bluetoothLeScanner
    val s = scanner ?: run {
      addLog("ERR: BLE Scanner unavailable")
      return
    }
    val settings = ScanSettings.Builder()
      .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
      .build()

    _state.update {
      it.copy(
        linkState = BleLinkState.SCANNING,
        scannedDevices = emptyList(),
      )
    }
    addLog(if (autoConnectHud) "Scanning for T4S3_HUD (0xFF10)..." else "Scanning nearby BLE devices...")
    try {
      s.startScan(null, settings, scanCallback)
      mainHandler.postDelayed(scanTimeoutRunnable, 9500L)
    } catch (e: SecurityException) {
      addLog("ERR Scan perm: ${e.message}")
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
    }
  }

  fun stopScan() {
    quickConnectAfterScan = false
    stopScanInternal(fromTimeout = false)
  }

  fun quickConnectHud() {
    val bestScanned = _state.value.scannedDevices.firstOrNull {
      it.hasHudService || it.name.startsWith("T4S3", ignoreCase = true)
    }
    if (bestScanned != null) {
      connectToAddress(bestScanned.address, bestScanned.name)
      return
    }
    val lastMac = _state.value.savedMac
    if (lastMac.isNotEmpty() && isBluetoothOn() && checkBlePermissions()) {
      addLog("Reconnecting saved HUD $lastMac...")
      connectToAddress(lastMac, _state.value.savedName.ifEmpty { "T4S3_HUD" })
      return
    }
    startScan(autoConnectHud = true)
  }

  fun connectToAddress(address: String, displayName: String? = null) {
    refreshEnvironmentStatus()
    if (!checkBlePermissions()) {
      addLog("ERR: Grant BLE permissions first")
      return
    }
    val adapter = btManager.adapter
    if (adapter == null || !adapter.isEnabled) {
      addLog("ERR: Bluetooth is OFF")
      return
    }
    quickConnectAfterScan = false
    stopScanInternal(fromTimeout = false)
    closeGattOnly()

    val dev = try {
      adapter.getRemoteDevice(address)
    } catch (_: IllegalArgumentException) {
      addLog("ERR: Invalid BLE MAC $address")
      return
    }

    val safeName = displayName?.takeIf { it.isNotBlank() } ?: dev.name ?: "T4S3_HUD"
    _state.update {
      it.copy(
        linkState = BleLinkState.CONNECTING,
        connectedName = safeName,
        connectedMac = address,
      )
    }
    addLog("Connecting to $safeName [$address]...")
    try {
      activeGatt = dev.connectGatt(appContext, false, gattCallback, BluetoothDevice.TRANSPORT_LE)
    } catch (e: SecurityException) {
      addLog("ERR Connect: ${e.message}")
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
    }
  }

  fun disconnect() {
    quickConnectAfterScan = false
    stopScanInternal(fromTimeout = false)
    audioEngine.stopAll()
    closeGattOnly()
    _state.update {
      it.copy(
        linkState = BleLinkState.DISCONNECTED,
        connectedName = "",
        connectedMac = "",
      )
    }
    addLog("Disconnected from HUD")
  }

  fun sendCmd(opcode: Int, arg: Int = 0) {
    if (_state.value.linkState != BleLinkState.LINKED) {
      addLog("WARN: Not linked; ignored OP=$opcode")
      return
    }
    enqueueGattOp(GattOp.WriteCmd(opcode, arg))
  }

  fun release() {
    disconnect()
    audioEngine.release()
  }

  private fun stopScanInternal(fromTimeout: Boolean) {
    mainHandler.removeCallbacks(scanTimeoutRunnable)
    try {
      scanner?.stopScan(scanCallback)
    } catch (_: Exception) {}
    scanner = null
    if (_state.value.linkState == BleLinkState.SCANNING) {
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
      if (fromTimeout) {
        addLog("Scan done (${_state.value.scannedDevices.size} found)")
      }
    }
  }

  private fun closeGattOnly() {
    mainHandler.removeCallbacks(opTimeoutRunnable)
    synchronized(opLock) {
      opQueue.clear()
      opInFlight = null
    }
    chCue = null
    chTelem = null
    chCmd = null
    activeGatt?.let { g ->
      try {
        g.disconnect()
      } catch (_: Exception) {}
      try {
        g.close()
      } catch (_: Exception) {}
    }
    activeGatt = null
  }

  private fun enqueueGattOp(op: GattOp) {
    synchronized(opLock) {
      opQueue.addLast(op)
      if (opInFlight == null) {
        drainNextOpLocked()
      }
    }
  }

  private fun completeCurrentOp(expectedOk: Boolean = true) {
    mainHandler.removeCallbacks(opTimeoutRunnable)
    synchronized(opLock) {
      opInFlight = null
      if (expectedOk) {
        drainNextOpLocked()
      } else {
        opQueue.clear()
      }
    }
  }

  private fun onGattOpTimeout() {
    val timedOut = synchronized(opLock) {
      val prev = opInFlight
      opInFlight = null
      prev
    }
    if (timedOut != null) {
      addLog("WARN: BLE op timeout ($timedOut)")
      synchronized(opLock) { drainNextOpLocked() }
    }
  }

  private fun drainNextOpLocked() {
    val gatt = activeGatt ?: run {
      opQueue.clear()
      opInFlight = null
      return
    }
    val next = opQueue.pollFirst() ?: return
    opInFlight = next
    mainHandler.postDelayed(opTimeoutRunnable, 3500L)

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
          val ch = if (next.charUuid == HudProtocol.UUID_CHAR_CUE) chCue else chTelem
          if (ch != null) {
            gatt.setCharacteristicNotification(ch, true)
            val cccd = ch.getDescriptor(HudProtocol.UUID_CCCD)
            if (cccd != null) {
              initiated = writeDescriptorCompat(gatt, cccd, BluetoothGattDescriptor.ENABLE_NOTIFICATION_VALUE)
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
      }
    } catch (e: SecurityException) {
      addLog("ERR GATT op: ${e.message}")
      initiated = false
    }

    if (!initiated) {
      mainHandler.removeCallbacks(opTimeoutRunnable)
      opInFlight = null
      drainNextOpLocked()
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

  private val scanCallback = object : ScanCallback() {
    override fun onScanResult(callbackType: Int, result: ScanResult) {
      val dev = result.device ?: return
      val mac = dev.address ?: return
      val rec = result.scanRecord
      val devName = rec?.deviceName?.takeIf { it.isNotBlank() }
        ?: try { dev.name } catch (_: SecurityException) { null }
        ?: "BLE ${mac.takeLast(5)}"
      val svcUuids = rec?.serviceUuids.orEmpty()
      val hasHudSvc = svcUuids.contains(ParcelUuid(HudProtocol.UUID_SERVICE)) ||
        devName.startsWith("T4S3", ignoreCase = true)

      if (!_state.value.showAllBle && !hasHudSvc) return

      discoveredMap[mac] = ScannedHudDevice(
        name = devName,
        address = mac,
        rssi = result.rssi,
        hasHudService = hasHudSvc,
      )
      val sorted = discoveredMap.values.sortedWith(
        compareByDescending<ScannedHudDevice> { it.hasHudService }
          .thenByDescending { it.rssi }
      )
      _state.update { it.copy(scannedDevices = sorted) }

      if (quickConnectAfterScan && hasHudSvc) {
        quickConnectAfterScan = false
        mainHandler.post { connectToAddress(mac, devName) }
      }
    }

    override fun onScanFailed(errorCode: Int) {
      addLog("ERR Scan failed code=$errorCode")
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
    }
  }

  private val gattCallback = object : BluetoothGattCallback() {
    override fun onConnectionStateChange(gatt: BluetoothGatt, status: Int, newState: Int) {
      if (gatt != activeGatt) return
      if (newState == BluetoothProfile.STATE_CONNECTED && status == BluetoothGatt.GATT_SUCCESS) {
        addLog("GATT connected; negotiating MTU & services...")
        enqueueGattOp(GattOp.RequestMtu)
        enqueueGattOp(GattOp.DiscoverServices)
      } else {
        addLog("GATT disconnected (status=$status)")
        audioEngine.stopAll()
        mainHandler.post {
          closeGattOnly()
          _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
        }
      }
    }

    override fun onMtuChanged(gatt: BluetoothGatt, mtu: Int, status: Int) {
      if (gatt != activeGatt) return
      addLog("MTU negotiated: $mtu (st=$status)")
      completeCurrentOp()
    }

    override fun onServicesDiscovered(gatt: BluetoothGatt, status: Int) {
      if (gatt != activeGatt) return
      completeCurrentOp()
      if (status != BluetoothGatt.GATT_SUCCESS) {
        addLog("ERR discoverServices status=$status")
        disconnect()
        return
      }
      val svc = gatt.getService(HudProtocol.UUID_SERVICE)
      if (svc == null) {
        addLog("ERR: Service 0xFF10 not found on device")
        disconnect()
        return
      }
      chCue = svc.getCharacteristic(HudProtocol.UUID_CHAR_CUE)
      chTelem = svc.getCharacteristic(HudProtocol.UUID_CHAR_TELEM)
      chCmd = svc.getCharacteristic(HudProtocol.UUID_CHAR_CMD)
      if (chCue == null || chTelem == null || chCmd == null) {
        addLog("ERR: Missing 0xFF11/12/13 characteristics")
        disconnect()
        return
      }
      enqueueGattOp(GattOp.EnableNotify(HudProtocol.UUID_CHAR_CUE))
      enqueueGattOp(GattOp.EnableNotify(HudProtocol.UUID_CHAR_TELEM))
    }

    override fun onDescriptorWrite(
      gatt: BluetoothGatt,
      descriptor: BluetoothGattDescriptor,
      status: Int,
    ) {
      if (gatt != activeGatt) return
      val charUuid = descriptor.characteristic?.uuid
      completeCurrentOp()
      if (status != BluetoothGatt.GATT_SUCCESS) {
        val shortUuid = charUuid?.toString()?.takeIf { it.length >= 8 }?.substring(4, 8) ?: "????"
        addLog("ERR CCCD write $shortUuid st=$status")
        return
      }
      if (charUuid == HudProtocol.UUID_CHAR_TELEM) {
        val dev = gatt.device
        val mac = dev.address.orEmpty()
        val nm = _state.value.connectedName.ifEmpty { "T4S3_HUD" }
        prefs.edit {
          putString("saved_mac", mac)
          putString("saved_name", nm)
        }
        _state.update {
          it.copy(
            linkState = BleLinkState.LINKED,
            savedMac = mac,
            savedName = nm,
            cachedAudioClips = audioEngine.cachedClipCount,
          )
        }
        addLog("LINKED · Subscribed to 0xFF11 + 0xFF12")
        enqueueGattOp(
          GattOp.WriteCmd(
            PhoneRemoteOpcode.SET_AUDIO_OUT,
            if (_state.value.phoneAudioOut) 1 else 0,
          )
        )
        enqueueGattOp(
          GattOp.WriteCmd(
            PhoneRemoteOpcode.SET_ROUTE_MODE,
            if (_state.value.hfpCallRoute) 1 else 0,
          )
        )
      }
    }

    override fun onCharacteristicWrite(
      gatt: BluetoothGatt,
      characteristic: BluetoothGattCharacteristic,
      status: Int,
    ) {
      if (gatt != activeGatt) return
      completeCurrentOp()
    }

    override fun onCharacteristicChanged(
      gatt: BluetoothGatt,
      characteristic: BluetoothGattCharacteristic,
      value: ByteArray,
    ) {
      if (gatt != activeGatt) return
      handleIncomingPacket(characteristic.uuid, value)
    }

    @Deprecated("Deprecated in Android 13")
    @Suppress("DEPRECATION")
    override fun onCharacteristicChanged(
      gatt: BluetoothGatt,
      characteristic: BluetoothGattCharacteristic,
    ) {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) return
      if (gatt != activeGatt) return
      val value = characteristic.value ?: return
      handleIncomingPacket(characteristic.uuid, value)
    }
  }

  private fun handleIncomingPacket(uuid: UUID, bytes: ByteArray) {
    when (uuid) {
      HudProtocol.UUID_CHAR_CUE -> {
        val pkt = HudProtocol.parseCuePacket(bytes) ?: return
        audioEngine.handleCuePacket(pkt) { msg -> addLog(msg) }
      }
      HudProtocol.UUID_CHAR_TELEM -> {
        val tel = HudProtocol.parseTelemetryPacket(bytes) ?: return
        _state.update { it.copy(telemetry = tel, cachedAudioClips = audioEngine.cachedClipCount) }
      }
    }
  }

  private fun checkBlePermissions(): Boolean =
    requiredPermissions().all {
      ContextCompat.checkSelfPermission(appContext, it) == PackageManager.PERMISSION_GRANTED
    }

  private fun isBluetoothOn(): Boolean = btManager.adapter?.isEnabled == true

  private fun addLog(line: String) {
    val stamped = "[${timeFmt.format(Date())}] $line"
    _state.update { st ->
      val next = listOf(stamped) + st.logs.take(45)
      st.copy(logs = next)
    }
  }
}
