package com.reccehud.bridge.ble

import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.content.Context
import android.os.Handler
import android.os.Looper
import androidx.core.content.edit
import com.reccehud.bridge.audio.CoDriverAudioEngine
import com.reccehud.bridge.protocol.HudGnssDebug
import com.reccehud.bridge.protocol.HudTelemetry
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import java.time.LocalTime
import java.time.format.DateTimeFormatter
import java.util.Locale
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

enum class BleLinkState {
  DISCONNECTED,
  SCANNING,
  CONNECTING,
  LINKED,
  RECONNECTING,
}

data class ScannedHudDevice(
  val name: String,
  val address: String,
  val rssi: Int,
  val hasHudService: Boolean,
)

data class BleTransferState(
  val downloading: Boolean = false,
  val statusText: String = "",
  val currentFile: String = "",
  val filesDone: Int = 0,
  val filesTotal: Int = 0,
  val bytesDone: Long = 0L,
  val bytesTotal: Long = 0L,
  val downloadedFiles: List<String> = emptyList(),
  val dataServiceReady: Boolean = false,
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
  val gnssDebug: HudGnssDebug = HudGnssDebug(),
  val gnssJitterPts: List<Pair<Float, Float>> = emptyList(),
  val hdopHistory: List<Float> = emptyList(),
  val transfer: BleTransferState = BleTransferState(),
  val logs: List<String> = emptyList(),
)

/**
 * Native Android BLE Central facade for T4S3_HUD service 0xFF10:
 *  - 0xFF11 Cue Notify, 0xFF12 Telem Notify, 0xFF13 Remote Cmd,
 *  - 0xFF14 Data Control, 0xFF15 Data Stream.
 *
 * Coordinates [BleScanner], [BleGattTransport], and [BleTelemetrySync].
 */
@SuppressLint("MissingPermission")
class HudBleClient(context: Context) {
  companion object {
    internal fun isHeartbeatExpired(
      lastRxElapsedMs: Long,
      nowElapsedMs: Long,
      timeoutMs: Long = BleGattTransport.HEARTBEAT_TIMEOUT_MS,
    ): Boolean = BleGattTransport.isHeartbeatExpired(lastRxElapsedMs, nowElapsedMs, timeoutMs)

    internal fun reconnectDelayMs(attempt: Int): Long = BleGattTransport.reconnectDelayMs(attempt)
  }

  private val appContext = context.applicationContext
  private val prefs = appContext.getSharedPreferences("recce_hud_bridge", Context.MODE_PRIVATE)
  private val btManager = appContext.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager
  private val mainHandler = Handler(Looper.getMainLooper())
  private val timeFmt: DateTimeFormatter = DateTimeFormatter.ofPattern("HH:mm:ss", Locale.US)

  private val _state = MutableStateFlow(
    HudBridgeUiState(
      savedMac = prefs.getString("saved_mac", "").orEmpty(),
      savedName = prefs.getString("saved_name", "").orEmpty(),
      phoneAudioOut = prefs.getBoolean("phone_audio_out", true),
      hfpCallRoute = prefs.getBoolean("hfp_call_route", false),
      hasPermissions = false,
      bluetoothEnabled = false,
      cachedAudioClips = 0,
    )
  )
  val state: StateFlow<HudBridgeUiState> = _state.asStateFlow()

  val audioEngine: CoDriverAudioEngine = CoDriverAudioEngine(appContext) { clipCount ->
    _state.update { it.copy(cachedAudioClips = clipCount) }
  }

  private val bleScanner: BleScanner
  private val telemetrySync: BleTelemetrySync
  private val gattTransport: BleGattTransport

  init {
    bleScanner = BleScanner(
      appContext = appContext,
      btManager = btManager,
      mainHandler = mainHandler,
      stateFlow = _state,
      addLog = ::addLog,
      onTargetFound = { mac, name -> connectToAddress(mac, name, fromSavedMac = false) },
      onReconnectScanRetry = { gattTransport.scheduleReconnectRetry() },
      isAutoReconnectActive = { gattTransport.isAutoReconnectActive },
    )

    telemetrySync = BleTelemetrySync(
      appContext = appContext,
      mainHandler = mainHandler,
      stateFlow = _state,
      audioEngine = audioEngine,
      addLog = ::addLog,
      enqueueGattOp = { op -> gattTransport.enqueueGattOp(op) },
      getNegotiatedMtu = { gattTransport.negotiatedMtu },
      requestMtuIfNeeded = { gattTransport.requestMtuIfNeeded() },
      isDataServiceReady = { gattTransport.isDataServiceReady },
      hasDataCtrl = { gattTransport.hasDataCtrl },
      onLiveTelemWhileConnecting = { gatt -> gattTransport.promoteOnLiveTelemetry(gatt) },
    )

    gattTransport = BleGattTransport(
      appContext = appContext,
      btManager = btManager,
      prefs = prefs,
      mainHandler = mainHandler,
      stateFlow = _state,
      addLog = ::addLog,
      canReconnectEnv = { bleScanner.canAttemptConnection() },
      getCachedAudioClips = { audioEngine.cachedClipCount },
      loadLocalFileNames = { telemetrySync.loadLocalFileNames() },
      isTransferActive = { telemetrySync.isTransferActive() },
      onStopAudioAndScan = {
        bleScanner.clearFlags()
        bleScanner.stopScanInternal(fromTimeout = false)
        audioEngine.stopAll()
      },
      onAbortTransfer = { reason -> telemetrySync.abortXferState(reason) },
      onClearUploads = { telemetrySync.clearUploadQueue() },
      onStartReconnectScan = {
        refreshEnvironmentStatus()
        bleScanner.startReconnectScan()
      },
      onSavedHudUnreachable = { startScan(autoConnectHud = true) },
      onMtuNegotiated = { telemetrySync.onMtuNegotiated() },
      onIncomingPacket = { gatt, uuid, bytes -> telemetrySync.handleIncomingPacket(gatt, uuid, bytes) },
    )

    refreshEnvironmentStatus()
    audioEngine.setRouteModeHfp(_state.value.hfpCallRoute)
    addLog("BLE Bridge Ready (0xFF10 native Android)")
  }

  fun requiredPermissions(): Array<String> = bleScanner.requiredPermissions()

  fun requestablePermissions(): Array<String> = bleScanner.requestablePermissions()

  fun canAttemptConnection(): Boolean = bleScanner.canAttemptConnection()

  fun refreshEnvironmentStatus() {
    _state.update {
      it.copy(
        hasPermissions = bleScanner.checkBlePermissions(),
        bluetoothEnabled = bleScanner.isBluetoothOn(),
        cachedAudioClips = audioEngine.cachedClipCount,
        transfer = it.transfer.copy(downloadedFiles = telemetrySync.loadLocalFileNames()),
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

  fun forgetSavedHud() {
    gattTransport.disableAutoReconnect(userInitiated = true)
    bleScanner.clearFlags()
    prefs.edit {
      remove("saved_mac")
      remove("saved_name")
    }
    _state.update { it.copy(savedMac = "", savedName = "") }
    addLog("Forgot saved HUD")
  }

  fun testLocalAudio() {
    audioEngine.playTestCue { addLog(it) }
    _state.update { it.copy(cachedAudioClips = audioEngine.cachedClipCount) }
  }

  fun startScan(autoConnectHud: Boolean = false) {
    refreshEnvironmentStatus()
    if (!bleScanner.checkBlePermissions()) {
      addLog("ERR: Grant Nearby Devices / BLE permission first")
      return
    }
    if (!bleScanner.isBluetoothOn()) {
      addLog("ERR: Enable Bluetooth first")
      return
    }
    if (!autoConnectHud) {
      gattTransport.disableAutoReconnect(userInitiated = false)
      bleScanner.clearFlags()
    }
    if (_state.value.linkState == BleLinkState.LINKED ||
      _state.value.linkState == BleLinkState.CONNECTING ||
      _state.value.linkState == BleLinkState.RECONNECTING
    ) {
      disconnect()
    }
    bleScanner.startScan(autoConnectHud)
  }

  fun stopScan() {
    bleScanner.stopScan()
  }

  fun quickConnectHud() {
    refreshEnvironmentStatus()
    if (!bleScanner.canAttemptConnection()) {
      addLog("ERR: Enable Bluetooth and BLE permissions first")
      return
    }
    val candidate = bleScanner.findQuickConnectCandidate()
    if (candidate != null) {
      candidate.logMessage?.let { addLog(it) }
      connectToAddress(candidate.address, candidate.name, fromSavedMac = candidate.fromSavedMac)
      return
    }
    startScan(autoConnectHud = true)
  }

  fun connectToAddress(address: String, displayName: String? = null, fromSavedMac: Boolean = false) {
    refreshEnvironmentStatus()
    if (!bleScanner.checkBlePermissions()) {
      addLog("ERR: Grant BLE permissions first")
      return
    }
    bleScanner.clearFlags()
    bleScanner.stopScanInternal(fromTimeout = false)
    gattTransport.connectToAddress(address, displayName, fromSavedMac)
  }

  fun disconnect() {
    gattTransport.disconnect()
  }

  fun sendCmd(opcode: Int, arg: Int = 0) {
    if (_state.value.linkState != BleLinkState.LINKED) {
      addLog("WARN: Not linked; ignored OP=$opcode")
      return
    }
    gattTransport.enqueueGattOp(GattOp.WriteCmd(opcode, arg))
  }

  fun resetGnssJitter() {
    telemetrySync.resetGnssJitter()
  }

  fun downloadHudData() {
    telemetrySync.downloadHudData()
  }

  fun cancelHudDataDownload() {
    telemetrySync.cancelHudDataDownload()
  }

  fun uploadJsonToHud(kind: Int, fileName: String, json: String) {
    telemetrySync.uploadJsonToHud(kind, fileName, json)
  }

  fun listLocalDownloadedFiles(): List<String> = telemetrySync.listLocalDownloadedFiles()

  fun clearLocalDownloads() {
    telemetrySync.clearLocalDownloads()
  }

  fun readDownloadedFileBase64(name: String): String? = telemetrySync.readDownloadedFileBase64(name)

  fun readDownloadedFilesBase64Json(): String = telemetrySync.readDownloadedFilesBase64Json()

  fun release() {
    disconnect()
    audioEngine.release()
  }

  private fun addLog(line: String) {
    val stamped = "[${LocalTime.now().format(timeFmt)}] $line"
    _state.update { st ->
      val next = listOf(stamped) + st.logs.take(45)
      st.copy(logs = next)
    }
  }
}
