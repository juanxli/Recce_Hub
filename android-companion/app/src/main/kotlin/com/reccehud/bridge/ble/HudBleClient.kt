package com.reccehud.bridge.ble

import android.Manifest
import android.annotation.SuppressLint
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
import android.os.SystemClock
import android.util.Base64
import androidx.core.content.ContextCompat
import androidx.core.content.edit
import com.reccehud.bridge.audio.CoDriverAudioEngine
import com.reccehud.bridge.protocol.HudDataPacket
import com.reccehud.bridge.protocol.HudFileEntry
import com.reccehud.bridge.protocol.HudGnssDebug
import com.reccehud.bridge.protocol.HudProtocol
import com.reccehud.bridge.protocol.HudTelemetry
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import java.io.ByteArrayOutputStream
import java.io.File
import java.time.LocalTime
import java.time.format.DateTimeFormatter
import java.util.Locale
import java.util.UUID
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import org.json.JSONArray
import org.json.JSONObject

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
 * Native Android BLE Central for T4S3_HUD service 0xFF10:
 *  - 0xFF11 Cue Notify, 0xFF12 Telem Notify, 0xFF13 Remote Cmd,
 *  - 0xFF14 Data Control, 0xFF15 Data Stream.
 */
@SuppressLint("MissingPermission")
class HudBleClient(context: Context) {
  companion object {
    private const val CONNECT_TIMEOUT_MS = 12_000L
    private const val GATT_OP_TIMEOUT_MS = 3_500L
    private const val MTU_OP_TIMEOUT_MS = 2_500L
    private const val SCAN_TIMEOUT_MS = 9_500L
    private const val RECONNECT_SCAN_TIMEOUT_MS = 6_000L
    private const val HEARTBEAT_CHECK_INTERVAL_MS = 1_000L
    private const val HEARTBEAT_TIMEOUT_MS = 3_500L
    private const val XFER_WATCHDOG_MS = 8_000L
    private const val DOWNLOAD_DIR = "hud_downloads"

    internal fun isHeartbeatExpired(
      lastRxElapsedMs: Long,
      nowElapsedMs: Long,
      timeoutMs: Long = HEARTBEAT_TIMEOUT_MS,
    ): Boolean = lastRxElapsedMs > 0L && (nowElapsedMs - lastRxElapsedMs) > timeoutMs

    internal fun reconnectDelayMs(attempt: Int): Long =
      minOf(5_000L, 1_500L + attempt.coerceAtLeast(0) * 1_000L)
  }

  private val appContext = context.applicationContext
  private val prefs = appContext.getSharedPreferences("recce_hud_bridge", Context.MODE_PRIVATE)
  private val btManager = appContext.getSystemService(Context.BLUETOOTH_SERVICE) as BluetoothManager
  private val mainHandler = Handler(Looper.getMainLooper())
  private val timeFmt: DateTimeFormatter = DateTimeFormatter.ofPattern("HH:mm:ss", Locale.US)

  private val downloadDir: File
    get() = File(appContext.filesDir, DOWNLOAD_DIR).apply { mkdirs() }

  private val _state = MutableStateFlow(
    HudBridgeUiState(
      savedMac = prefs.getString("saved_mac", "").orEmpty(),
      savedName = prefs.getString("saved_name", "").orEmpty(),
      phoneAudioOut = prefs.getBoolean("phone_audio_out", true),
      hfpCallRoute = prefs.getBoolean("hfp_call_route", false),
      hasPermissions = false,
      bluetoothEnabled = false,
      cachedAudioClips = 0,
      transfer = BleTransferState(downloadedFiles = loadLocalFileNames()),
    )
  )
  val state: StateFlow<HudBridgeUiState> = _state.asStateFlow()

  val audioEngine: CoDriverAudioEngine = CoDriverAudioEngine(appContext) { clipCount ->
    _state.update { it.copy(cachedAudioClips = clipCount) }
  }

  @Volatile private var scanner: BluetoothLeScanner? = null
  @Volatile private var activeGatt: BluetoothGatt? = null
  @Volatile private var connectingMac: String = ""
  @Volatile private var chCue: BluetoothGattCharacteristic? = null
  @Volatile private var chTelem: BluetoothGattCharacteristic? = null
  @Volatile private var chCmd: BluetoothGattCharacteristic? = null
  @Volatile private var chDataCtrl: BluetoothGattCharacteristic? = null
  @Volatile private var chDataStream: BluetoothGattCharacteristic? = null
  @Volatile private var quickConnectAfterScan = false
  @Volatile private var connectingFromSavedMac = false
  @Volatile private var cueSubscribed = false
  @Volatile private var telemSubscribed = false
  @Volatile private var dataSubscribed = false

  @Volatile private var userInitiatedDisconnect = false
  @Volatile private var autoReconnectEnabled = false
  @Volatile private var reconnectScanActive = false
  @Volatile private var lastRxElapsedMs = 0L
  @Volatile private var reconnectAttempt = 0

  private val scanLock = Any()
  private val discoveredMap = LinkedHashMap<String, ScannedHudDevice>()
  private val gattOpQueue = GattOpQueue()
  private val cccdRetriedUuids = HashSet<UUID>()

  // BLE file transfer state (0xFF14/0xFF15)
  private val xferLock = Any()
  private val remoteManifest = mutableListOf<HudFileEntry>()
  private var xferQueueIdx = 0
  private var xferCompletedBytesBase = 0L
  private var curFileBuf: ByteArrayOutputStream? = null
  private var curFileEntry: HudFileEntry? = null
  private var curFileExpectedSeq = 0
  private var curFileCrc = 0xFFFF
  private var curChunksSinceAck = 0
  private var curFileRetries = 0
  @Volatile private var negotiatedMtu = 23
  @Volatile private var mtuRequestedOnce = false

  // BLE file upload queue (0xFF14 PUT: strictly 1 file in flight until HUD sends 0x06 PutResult)
  private data class PendingBleUpload(
    val kind: Int,
    val fileName: String,
    val payload: ByteArray,
  )
  private val uploadQueueLock = Any()
  private val pendingUploads = ArrayDeque<PendingBleUpload>()
  @Volatile private var activeUpload: PendingBleUpload? = null
  private var uploadBatchDone = 0
  private var uploadBatchTotal = 0
  private var uploadBatchOk = 0
  private var waitingMtuForUpload = false

  private val scanTimeoutRunnable = Runnable { stopScanInternal(fromTimeout = true) }
  private val opTimeoutRunnable = Runnable { onGattOpTimeout() }
  private val connectTimeoutRunnable = Runnable { onConnectTimeout() }
  private val xferWatchdogRunnable = Runnable { onXferWatchdogTimeout() }
  private val uploadAckTimeoutRunnable = Runnable { onUploadAckTimeout() }
  private val discoverServicesRunnable = Runnable {
    if (activeGatt != null) {
      enqueueGattOp(GattOp.DiscoverServices)
    }
  }
  private val reconnectRunnable = Runnable { startReconnectScan() }
  private val heartbeatRunnable: Runnable = object : Runnable {
    override fun run() {
      checkHeartbeat()
    }
  }

  init {
    refreshEnvironmentStatus()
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

  fun requestablePermissions(): Array<String> =
    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
      requiredPermissions() + Manifest.permission.POST_NOTIFICATIONS
    } else {
      requiredPermissions()
    }

  fun canAttemptConnection(): Boolean = checkBlePermissions() && isBluetoothOn()

  fun refreshEnvironmentStatus() {
    _state.update {
      it.copy(
        hasPermissions = checkBlePermissions(),
        bluetoothEnabled = isBluetoothOn(),
        cachedAudioClips = audioEngine.cachedClipCount,
        transfer = it.transfer.copy(downloadedFiles = loadLocalFileNames()),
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
    userInitiatedDisconnect = true
    autoReconnectEnabled = false
    reconnectScanActive = false
    reconnectAttempt = 0
    mainHandler.removeCallbacks(reconnectRunnable)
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
    if (!checkBlePermissions()) {
      addLog("ERR: Grant Nearby Devices / BLE permission first")
      return
    }
    val adapter = btManager.adapter
    if (adapter == null || !adapter.isEnabled) {
      addLog("ERR: Enable Bluetooth first")
      return
    }
    if (!autoConnectHud) {
      autoReconnectEnabled = false
      reconnectScanActive = false
      reconnectAttempt = 0
      mainHandler.removeCallbacks(reconnectRunnable)
    }
    if (_state.value.linkState == BleLinkState.LINKED ||
      _state.value.linkState == BleLinkState.CONNECTING ||
      _state.value.linkState == BleLinkState.RECONNECTING
    ) {
      disconnect()
    }
    stopScanInternal(fromTimeout = false)

    synchronized(scanLock) {
      discoveredMap.clear()
    }
    quickConnectAfterScan = autoConnectHud
    reconnectScanActive = false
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
      mainHandler.postDelayed(scanTimeoutRunnable, SCAN_TIMEOUT_MS)
    } catch (e: SecurityException) {
      addLog("ERR Scan perm: ${e.message}")
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
    }
  }

  fun stopScan() {
    quickConnectAfterScan = false
    reconnectScanActive = false
    stopScanInternal(fromTimeout = false)
  }

  fun quickConnectHud() {
    refreshEnvironmentStatus()
    if (!checkBlePermissions() || !isBluetoothOn()) {
      addLog("ERR: Enable Bluetooth and BLE permissions first")
      return
    }

    // 1. Check scanned HUD cache first
    val bestScanned = _state.value.scannedDevices.firstOrNull {
      it.hasHudService || it.name.startsWith("T4S3", ignoreCase = true)
    }
    if (bestScanned != null) {
      connectToAddress(bestScanned.address, bestScanned.name, fromSavedMac = false)
      return
    }

    // 2. Check already-connected GATT devices reported by Android stack
    val connectedGatt = try {
      btManager.getConnectedDevices(BluetoothProfile.GATT)
    } catch (_: SecurityException) {
      emptyList()
    }
    val matchedConnected = connectedGatt.firstOrNull {
      val nm = try { it.name.orEmpty() } catch (_: SecurityException) { "" }
      it.address == _state.value.savedMac || nm.startsWith("T4S3", ignoreCase = true)
    }
    if (matchedConnected != null) {
      val nm = try { matchedConnected.name.orEmpty().ifEmpty { "T4S3_HUD" } } catch (_: SecurityException) { "T4S3_HUD" }
      addLog("Attaching to connected GATT HUD ${matchedConnected.address}...")
      connectToAddress(matchedConnected.address, nm, fromSavedMac = false)
      return
    }

    // 3. Check bonded devices matching T4S3 or savedMac
    val bonded = try {
      btManager.adapter?.bondedDevices.orEmpty()
    } catch (_: SecurityException) {
      emptySet()
    }
    val matchedBonded = bonded.firstOrNull {
      val nm = try { it.name.orEmpty() } catch (_: SecurityException) { "" }
      it.address == _state.value.savedMac || nm.startsWith("T4S3", ignoreCase = true)
    }
    if (matchedBonded != null && _state.value.savedMac.isEmpty()) {
      val nm = try { matchedBonded.name.orEmpty().ifEmpty { "T4S3_HUD" } } catch (_: SecurityException) { "T4S3_HUD" }
      addLog("Connecting bonded HUD ${matchedBonded.address}...")
      connectToAddress(matchedBonded.address, nm, fromSavedMac = true)
      return
    }

    // 4. Saved MAC fallback
    val lastMac = _state.value.savedMac
    if (lastMac.isNotEmpty()) {
      addLog("Reconnecting saved HUD $lastMac...")
      connectToAddress(lastMac, _state.value.savedName.ifEmpty { "T4S3_HUD" }, fromSavedMac = true)
      return
    }

    // 5. Active BLE scan
    startScan(autoConnectHud = true)
  }

  fun connectToAddress(address: String, displayName: String? = null, fromSavedMac: Boolean = false) {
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
    userInitiatedDisconnect = false
    quickConnectAfterScan = false
    reconnectScanActive = false
    mainHandler.removeCallbacks(reconnectRunnable)
    stopScanInternal(fromTimeout = false)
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
    _state.update {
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
      _state.update {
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
      _state.update {
        it.copy(linkState = BleLinkState.DISCONNECTED, connectedName = "", connectedMac = "")
      }
      if (wasSaved) {
        addLog("Saved HUD unreachable; scanning...")
        startScan(autoConnectHud = true)
      }
      return
    }
    activeGatt = gatt
  }

  fun disconnect() {
    userInitiatedDisconnect = true
    autoReconnectEnabled = false
    quickConnectAfterScan = false
    reconnectScanActive = false
    reconnectAttempt = 0
    mainHandler.removeCallbacks(reconnectRunnable)
    stopScanInternal(fromTimeout = false)
    audioEngine.stopAll()
    abortXferState("Disconnected")
    closeGattOnly()
    _state.update {
      it.copy(
        linkState = BleLinkState.DISCONNECTED,
        connectedName = "",
        connectedMac = "",
        transfer = it.transfer.copy(downloading = false, dataServiceReady = false),
      )
    }
    addLog("Disconnected from HUD")
  }

  private var jitterAnchorLat: Double = 0.0
  private var jitterAnchorLon: Double = 0.0
  private var jitterAnchorSet: Boolean = false
  private var lastJitterSampleMs: Long = 0L

  fun sendCmd(opcode: Int, arg: Int = 0) {
    if (_state.value.linkState != BleLinkState.LINKED) {
      addLog("WARN: Not linked; ignored OP=$opcode")
      return
    }
    enqueueGattOp(GattOp.WriteCmd(opcode, arg))
  }

  fun resetGnssJitter() {
    jitterAnchorSet = false
    jitterAnchorLat = 0.0
    jitterAnchorLon = 0.0
    _state.update { it.copy(gnssJitterPts = emptyList(), hdopHistory = emptyList()) }
    if (_state.value.linkState == BleLinkState.LINKED) {
      enqueueGattOp(GattOp.WriteCmd(PhoneRemoteOpcode.RESET_GNSS_JITTER, 0))
    }
  }

  fun downloadHudData() {
    if (_state.value.linkState != BleLinkState.LINKED) {
      addLog("ERR: Connect T4S3_HUD before downloading")
      return
    }
    if (chDataCtrl == null || chDataStream == null || !dataSubscribed) {
      addLog("ERR: HUD 0xFF14/0xFF15 data service not ready")
      return
    }
    if (_state.value.transfer.downloading) {
      addLog("Download already in progress")
      return
    }
    synchronized(xferLock) {
      remoteManifest.clear()
      xferQueueIdx = 0
      xferCompletedBytesBase = 0L
      curFileBuf = null
      curFileEntry = null
      curFileExpectedSeq = 0
      curFileCrc = 0xFFFF
      curChunksSinceAck = 0
      curFileRetries = 0
    }
    _state.update {
      it.copy(
        transfer = it.transfer.copy(
          downloading = true,
          statusText = "Requesting file manifest (0xFF14 LIST)...",
          currentFile = "",
          filesDone = 0,
          filesTotal = 0,
          bytesDone = 0L,
          bytesTotal = 0L,
        )
      )
    }
    armXferWatchdog()
    if (negotiatedMtu < 100 && !mtuRequestedOnce &&
      Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE
    ) {
      mtuRequestedOnce = true
      addLog("Negotiating higher MTU before BLE download...")
      enqueueGattOp(GattOp.RequestMtu)
    }
    addLog("BLE Data: requesting file manifest...")
    enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x01)))
  }

  fun cancelHudDataDownload() {
    if (!_state.value.transfer.downloading) return
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    abortXferState("Cancelled by user")
    if (chDataCtrl != null && _state.value.linkState == BleLinkState.LINKED) {
      enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x03)))
    }
    addLog("BLE Data transfer cancelled")
  }

  fun uploadJsonToHud(kind: Int, fileName: String, json: String) {
    if (_state.value.linkState != BleLinkState.LINKED) {
      addLog("WARN: Not linked; skipped BLE sync for $fileName")
      return
    }
    if (chDataCtrl == null) {
      addLog("ERR: HUD 0xFF14 data channel not ready")
      return
    }
    val payload = json.toByteArray(Charsets.UTF_8)
    if (payload.isEmpty() || payload.size > 32768) {
      addLog("ERR: Sync payload size invalid (${payload.size} B, max 32768)")
      return
    }
    val item = PendingBleUpload(kind = kind, fileName = fileName, payload = payload)
    var shouldStart = false
    var totalQueued = 0
    synchronized(uploadQueueLock) {
      // Deduplicate already-queued (not yet active) entry with same filename
      val existingIdx = pendingUploads.indexOfFirst { it.fileName.equals(fileName, ignoreCase = true) }
      if (existingIdx >= 0) {
        pendingUploads.removeAt(existingIdx)
        uploadBatchTotal = maxOf(0, uploadBatchTotal - 1)
      }
      pendingUploads.addLast(item)
      uploadBatchTotal++
      totalQueued = uploadBatchTotal
      if (activeUpload == null) {
        shouldStart = true
      }
    }
    if (shouldStart) {
      mainHandler.post { startNextQueuedUpload() }
    } else {
      addLog("BLE Sync: queued $fileName (${payload.size} B, $totalQueued in batch)")
    }
  }

  private fun startNextQueuedUpload() {
    if (_state.value.linkState != BleLinkState.LINKED || chDataCtrl == null) {
      clearUploadQueue("BLE disconnected before sync finished")
      return
    }
    val next: PendingBleUpload?
    val idxShown: Int
    val totalShown: Int
    synchronized(uploadQueueLock) {
      if (activeUpload != null) return
      val polled = pendingUploads.removeFirstOrNull()
      if (polled == null) {
        uploadBatchDone = 0
        uploadBatchTotal = 0
        uploadBatchOk = 0
        return
      }
      next = polled
      activeUpload = polled
      idxShown = uploadBatchDone + 1
      totalShown = maxOf(idxShown, uploadBatchTotal)
    }
    val item = next ?: return

    // Negotiate MTU before slicing chunks so we transmit 140B packets instead of 16B
    if (negotiatedMtu < 100 && !mtuRequestedOnce &&
      Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE
    ) {
      mtuRequestedOnce = true
      waitingMtuForUpload = true
      _state.update {
        it.copy(transfer = it.transfer.copy(statusText = "Negotiating MTU for ${item.fileName}..."))
      }
      enqueueGattOp(GattOp.RequestMtu)
      mainHandler.postDelayed({
        if (waitingMtuForUpload) {
          waitingMtuForUpload = false
          val cur = synchronized(uploadQueueLock) { activeUpload }
          if (cur != null) transmitActiveUploadPackets(cur, idxShown, totalShown)
        }
      }, 650L)
      return
    }
    transmitActiveUploadPackets(item, idxShown, totalShown)
  }

  private fun transmitActiveUploadPackets(item: PendingBleUpload, idxShown: Int, totalShown: Int) {
    val payload = item.payload
    val nameBytes = item.fileName.toByteArray(Charsets.US_ASCII)
    val nLen = minOf(31, nameBytes.size)
    val beginPkt = ByteArray(3 + nLen)
    beginPkt[0] = 0x10
    beginPkt[1] = (item.kind and 0xFF).toByte()
    beginPkt[2] = (nLen and 0xFF).toByte()
    System.arraycopy(nameBytes, 0, beginPkt, 3, nLen)

    _state.update {
      it.copy(
        transfer = it.transfer.copy(
          statusText = "Syncing $idxShown/$totalShown: ${item.fileName} (${payload.size} B)...",
        )
      )
    }
    enqueueGattOp(GattOp.WriteDataCtrl(beginPkt))

    val chunkMax = (negotiatedMtu - 6).coerceIn(16, 140)
    var off = 0
    while (off < payload.size) {
      val len = minOf(chunkMax, payload.size - off)
      val pkt = ByteArray(1 + len)
      pkt[0] = 0x11
      System.arraycopy(payload, off, pkt, 1, len)
      enqueueGattOp(GattOp.WriteDataCtrl(pkt))
      off += len
    }

    val commitPkt = byteArrayOf(
      0x12,
      (payload.size and 0xFF).toByte(),
      ((payload.size ushr 8) and 0xFF).toByte(),
    )
    enqueueGattOp(GattOp.WriteDataCtrl(commitPkt))
    // Generous ACK timeout accounting for chunk transmission + LittleFS atomic write + track rescan
    val estTxMs = ((payload.size / chunkMax) + 4) * 35L
    mainHandler.removeCallbacks(uploadAckTimeoutRunnable)
    mainHandler.postDelayed(uploadAckTimeoutRunnable, (estTxMs + 10_000L).coerceIn(12_000L, 45_000L))
    addLog("BLE Sync [$idxShown/$totalShown]: sending ${item.fileName} (${payload.size} B, MTU=$negotiatedMtu)")
  }

  private fun finishActiveUpload(ok: Boolean, reason: String = "") {
    mainHandler.removeCallbacks(uploadAckTimeoutRunnable)
    val finished: PendingBleUpload?
    val done: Int
    val total: Int
    val okCnt: Int
    val hasMore: Boolean
    synchronized(uploadQueueLock) {
      finished = activeUpload
      activeUpload = null
      waitingMtuForUpload = false
      if (finished != null) {
        uploadBatchDone++
        if (ok) uploadBatchOk++
      }
      done = uploadBatchDone
      total = maxOf(done, uploadBatchTotal)
      okCnt = uploadBatchOk
      hasMore = pendingUploads.isNotEmpty()
      if (!hasMore) {
        uploadBatchDone = 0
        uploadBatchTotal = 0
        uploadBatchOk = 0
      }
    }
    val nm = finished?.fileName ?: "payload"
    addLog(
      if (ok) "BLE Sync [$done/$total]: $nm confirmed ✓"
      else "ERR BLE Sync [$done/$total]: $nm failed${if (reason.isNotEmpty()) " ($reason)" else ""}"
    )
    if (hasMore) {
      _state.update {
        it.copy(
          transfer = it.transfer.copy(
            statusText = "Synced $done/$total ($nm ${if (ok) "✓" else "ERR"}); next..."
          )
        )
      }
      // Short settle gap so HUD finishes toast/FS housekeeping before next file
      mainHandler.postDelayed({ startNextQueuedUpload() }, 180L)
    } else {
      _state.update {
        it.copy(
          transfer = it.transfer.copy(
            statusText = if (total > 1) {
              if (okCnt == total) "HUD synced all $okCnt/$total files ✓"
              else "HUD synced $okCnt/$total files (some failed)"
            } else {
              if (ok) "HUD sync confirmed ✓" else "HUD sync failed"
            }
          )
        )
      }
    }
  }

  private fun onUploadAckTimeout() {
    if (activeUpload != null) {
      finishActiveUpload(ok = false, reason = "ACK timeout")
    }
  }

  private fun clearUploadQueue(reason: String = "") {
    mainHandler.removeCallbacks(uploadAckTimeoutRunnable)
    val hadAny: Boolean
    synchronized(uploadQueueLock) {
      hadAny = activeUpload != null || pendingUploads.isNotEmpty()
      activeUpload = null
      waitingMtuForUpload = false
      pendingUploads.clear()
      uploadBatchDone = 0
      uploadBatchTotal = 0
      uploadBatchOk = 0
    }
    if (hadAny && reason.isNotEmpty()) {
      addLog("BLE Sync cleared: $reason")
    }
  }

  fun listLocalDownloadedFiles(): List<String> {
    val names = loadLocalFileNames()
    _state.update { it.copy(transfer = it.transfer.copy(downloadedFiles = names)) }
    return names
  }

  fun clearLocalDownloads() {
    downloadDir.listFiles()?.forEach { runCatching { it.delete() } }
    _state.update {
      it.copy(
        transfer = it.transfer.copy(
          downloadedFiles = emptyList(),
          statusText = "Cleared local BLE downloads",
        )
      )
    }
  }

  fun readDownloadedFileBase64(name: String): String? {
    val cleanName = File(name).name
    val target = File(downloadDir, cleanName)
    if (!target.isFile) return null
    val bytes = runCatching { target.readBytes() }.getOrNull() ?: return null
    return Base64.encodeToString(bytes, Base64.NO_WRAP)
  }

  fun readDownloadedFilesBase64Json(): String {
    val arr = JSONArray()
    val files = downloadDir.listFiles()
      ?.filter { it.isFile && !it.name.endsWith(".tmp") }
      ?.sortedBy { it.name }
      .orEmpty()
    for (f in files) {
      val bytes = runCatching { f.readBytes() }.getOrNull() ?: continue
      val obj = JSONObject()
      obj.put("name", f.name)
      obj.put("base64", Base64.encodeToString(bytes, Base64.NO_WRAP))
      arr.put(obj)
    }
    return arr.toString()
  }

  fun release() {
    disconnect()
    audioEngine.release()
  }

  private fun loadLocalFileNames(): List<String> =
    downloadDir.listFiles()
      ?.filter { it.isFile && !it.name.endsWith(".tmp") }
      ?.map { it.name }
      ?.sorted()
      .orEmpty()

  private fun armXferWatchdog() {
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    mainHandler.postDelayed(xferWatchdogRunnable, XFER_WATCHDOG_MS)
  }

  private fun onXferWatchdogTimeout() {
    if (!_state.value.transfer.downloading) return
    addLog("ERR: BLE data transfer timed out")
    abortXferState("Timed out waiting for HUD data")
    if (chDataCtrl != null && _state.value.linkState == BleLinkState.LINKED) {
      enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x03)))
    }
  }

  private fun abortXferState(reason: String) {
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    synchronized(xferLock) {
      remoteManifest.clear()
      curFileBuf = null
      curFileEntry = null
    }
    _state.update {
      it.copy(
        transfer = it.transfer.copy(
          downloading = false,
          statusText = reason,
          currentFile = "",
          downloadedFiles = loadLocalFileNames(),
        )
      )
    }
  }

  private fun startNextRemoteFileDownload() {
    val entry: HudFileEntry?
    val totalCount: Int
    val totalBytes: Long
    synchronized(xferLock) {
      totalCount = remoteManifest.size
      totalBytes = remoteManifest.sumOf { it.sizeBytes.toLong().coerceAtLeast(0L) }
      if (xferQueueIdx >= remoteManifest.size) {
        curFileEntry = null
        curFileBuf = null
        entry = null
      } else {
        entry = remoteManifest[xferQueueIdx]
        curFileEntry = entry
        curFileBuf = ByteArrayOutputStream(entry.sizeBytes.coerceIn(256, 262144))
        curFileExpectedSeq = 0
        curFileCrc = 0xFFFF
        curChunksSinceAck = 0
      }
    }

    if (entry == null) {
      mainHandler.removeCallbacks(xferWatchdogRunnable)
      val saved = loadLocalFileNames()
      _state.update {
        it.copy(
          transfer = it.transfer.copy(
            downloading = false,
            statusText = "Downloaded $totalCount file(s) via BLE",
            currentFile = "",
            filesDone = totalCount,
            filesTotal = totalCount,
            bytesDone = totalBytes,
            bytesTotal = totalBytes,
            downloadedFiles = saved,
          )
        )
      }
      addLog("BLE Data: finished downloading $totalCount file(s)")
      return
    }

    _state.update {
      it.copy(
        transfer = it.transfer.copy(
          downloading = true,
          statusText = "Downloading ${entry.name} (${xferQueueIdx + 1}/$totalCount)...",
          currentFile = entry.name,
          filesDone = xferQueueIdx,
          filesTotal = totalCount,
          bytesDone = xferCompletedBytesBase,
          bytesTotal = totalBytes,
        )
      )
    }
    armXferWatchdog()
    // GET: [0x02, fileId, offset_u32_le = 0]
    val cmd = byteArrayOf(0x02, (entry.id and 0xFF).toByte(), 0, 0, 0, 0)
    enqueueGattOp(GattOp.WriteDataCtrl(cmd))
  }

  private fun checkHeartbeat() {
    if (_state.value.linkState != BleLinkState.LINKED) return
    val nowMs = SystemClock.elapsedRealtime()
    val hbTimeoutMs = if (_state.value.transfer.downloading || activeUpload != null) 12_000L else HEARTBEAT_TIMEOUT_MS
    if (isHeartbeatExpired(lastRxElapsedMs, nowMs, hbTimeoutMs)) {
      handleUnexpectedLinkLoss("Out of range (no telemetry >${hbTimeoutMs / 1000}s)")
      return
    }
    mainHandler.postDelayed(heartbeatRunnable, HEARTBEAT_CHECK_INTERVAL_MS)
  }

  private fun handleUnexpectedLinkLoss(reason: String) {
    mainHandler.removeCallbacks(reconnectRunnable)
    stopScanInternal(fromTimeout = false)
    audioEngine.stopAll()
    abortXferState("BLE link lost: $reason")
    closeGattOnly()
    addLog("DISCONNECTED: $reason")

    if (autoReconnectEnabled && !userInitiatedDisconnect && isBluetoothOn() && checkBlePermissions()) {
      val delay = reconnectDelayMs(reconnectAttempt++)
      _state.update {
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
      _state.update {
        it.copy(
          linkState = BleLinkState.DISCONNECTED,
          connectedName = "",
          connectedMac = "",
          transfer = it.transfer.copy(downloading = false, dataServiceReady = false),
        )
      }
    }
  }

  private fun startReconnectScan() {
    if (!autoReconnectEnabled || userInitiatedDisconnect) return
    if (_state.value.linkState != BleLinkState.RECONNECTING) return
    refreshEnvironmentStatus()
    val adapter = btManager.adapter
    if (!checkBlePermissions() || adapter == null || !adapter.isEnabled) {
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
      return
    }

    stopScanInternal(fromTimeout = false)
    synchronized(scanLock) {
      discoveredMap.clear()
    }
    quickConnectAfterScan = false
    reconnectScanActive = true
    scanner = adapter.bluetoothLeScanner
    val s = scanner ?: run {
      mainHandler.postDelayed(reconnectRunnable, reconnectDelayMs(reconnectAttempt++))
      return
    }
    val settings = ScanSettings.Builder()
      .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
      .build()
    addLog("Scanning for ${_state.value.savedName.ifEmpty { "T4S3_HUD" }} to reconnect...")
    try {
      s.startScan(null, settings, scanCallback)
      mainHandler.postDelayed(scanTimeoutRunnable, RECONNECT_SCAN_TIMEOUT_MS)
    } catch (e: SecurityException) {
      reconnectScanActive = false
      addLog("ERR Reconnect scan: ${e.message}")
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
    }
  }

  private fun stopScanInternal(fromTimeout: Boolean) {
    mainHandler.removeCallbacks(scanTimeoutRunnable)
    val wasReconnectScan = reconnectScanActive
    reconnectScanActive = false
    val s = scanner
    scanner = null
    if (s != null) {
      try {
        s.stopScan(scanCallback)
      } catch (_: Exception) {}
    }
    if (wasReconnectScan) {
      if (fromTimeout &&
        _state.value.linkState == BleLinkState.RECONNECTING &&
        autoReconnectEnabled &&
        !userInitiatedDisconnect
      ) {
        val delay = reconnectDelayMs(reconnectAttempt++)
        mainHandler.postDelayed(reconnectRunnable, delay)
      }
      return
    }
    if (_state.value.linkState == BleLinkState.SCANNING) {
      _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
      if (fromTimeout) {
        addLog("Scan done (${_state.value.scannedDevices.size} found)")
      }
    }
  }

  private fun onConnectTimeout() {
    if (_state.value.linkState != BleLinkState.CONNECTING) return
    val wasSaved = connectingFromSavedMac
    addLog("WARN: BLE connect timeout (12s)")
    if (autoReconnectEnabled && !userInitiatedDisconnect) {
      handleUnexpectedLinkLoss("Connect timeout")
      return
    }
    closeGattOnly()
    _state.update {
      it.copy(
        linkState = BleLinkState.DISCONNECTED,
        connectedName = "",
        connectedMac = "",
      )
    }
    if (wasSaved) {
      addLog("Saved HUD unreachable; scanning...")
      startScan(autoConnectHud = true)
    }
  }

  private fun closeGattOnly() {
    mainHandler.removeCallbacks(connectTimeoutRunnable)
    mainHandler.removeCallbacks(opTimeoutRunnable)
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    mainHandler.removeCallbacks(heartbeatRunnable)
    mainHandler.removeCallbacks(discoverServicesRunnable)
    clearUploadQueue()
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

  private fun isCurrentGatt(gatt: BluetoothGatt): Boolean {
    val cur = activeGatt
    if (cur === gatt) return true
    if (cur == null && connectingMac.isNotEmpty() && gatt.device?.address == connectingMac) {
      activeGatt = gatt
      return true
    }
    return false
  }

  private fun enqueueGattOp(op: GattOp) {
    gattOpQueue.enqueue(op)
    drainGattOps()
  }

  private fun onGattOpTimeout() {
    val timedOut = gattOpQueue.timeoutCurrent() ?: return
    addLog("WARN: BLE op timeout ($timedOut)")
    if (_state.value.linkState == BleLinkState.LINKED && timedOut is GattOp.WriteCmd) {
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
    if (_state.value.linkState == BleLinkState.LINKED) return
    mainHandler.removeCallbacks(connectTimeoutRunnable)
    mainHandler.removeCallbacks(reconnectRunnable)
    userInitiatedDisconnect = false
    autoReconnectEnabled = true
    reconnectScanActive = false
    reconnectAttempt = 0
    lastRxElapsedMs = SystemClock.elapsedRealtime()
    mainHandler.removeCallbacks(heartbeatRunnable)
    mainHandler.postDelayed(heartbeatRunnable, HEARTBEAT_CHECK_INTERVAL_MS)

    val dev = gatt.device
    val mac = dev.address.orEmpty()
    val nm = _state.value.connectedName.ifEmpty {
      try { dev.name.orEmpty() } catch (_: SecurityException) { "" }.ifEmpty { "T4S3_HUD" }
    }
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

      val sorted = synchronized(scanLock) {
        discoveredMap[mac] = ScannedHudDevice(
          name = devName,
          address = mac,
          rssi = result.rssi,
          hasHudService = hasHudSvc,
        )
        discoveredMap.values.sortedWith(
          compareByDescending<ScannedHudDevice> { it.hasHudService }
            .thenByDescending { it.rssi }
        )
      }
      _state.update { it.copy(scannedDevices = sorted) }

      val savedMac = _state.value.savedMac
      val matchReconnect = reconnectScanActive && (hasHudSvc || (savedMac.isNotEmpty() && mac == savedMac))
      val matchQuick = quickConnectAfterScan && hasHudSvc
      if (matchReconnect || matchQuick) {
        reconnectScanActive = false
        quickConnectAfterScan = false
        mainHandler.post { connectToAddress(mac, devName, fromSavedMac = false) }
      }
    }

    override fun onScanFailed(errorCode: Int) {
      val wasReconnect = reconnectScanActive
      reconnectScanActive = false
      addLog("ERR Scan failed code=$errorCode")
      if (wasReconnect && autoReconnectEnabled && !userInitiatedDisconnect) {
        mainHandler.postDelayed(reconnectRunnable, reconnectDelayMs(reconnectAttempt++))
      } else {
        _state.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
      }
    }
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
            audioEngine.stopAll()
            abortXferState("BLE link dropped")
            closeGattOnly()
            _state.update {
              it.copy(
                linkState = BleLinkState.DISCONNECTED,
                connectedName = "",
                connectedMac = "",
                transfer = it.transfer.copy(downloading = false, dataServiceReady = false),
              )
            }
            if (wasSaved) {
              addLog("Saved HUD unreachable; scanning...")
              startScan(autoConnectHud = true)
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
      if (waitingMtuForUpload) {
        waitingMtuForUpload = false
        val cur = synchronized(uploadQueueLock) { activeUpload }
        val idxShown = synchronized(uploadQueueLock) { uploadBatchDone + 1 }
        val totalShown = synchronized(uploadQueueLock) { maxOf(idxShown, uploadBatchTotal) }
        if (cur != null) {
          mainHandler.post { transmitActiveUploadPackets(cur, idxShown, totalShown) }
        }
      }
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
          _state.update {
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
      handleIncomingPacket(gatt, characteristic.uuid, value)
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
      handleIncomingPacket(gatt, characteristic.uuid, value)
    }
  }

  private fun handleIncomingPacket(gatt: BluetoothGatt, uuid: UUID, bytes: ByteArray) {
    lastRxElapsedMs = SystemClock.elapsedRealtime()
    when (uuid) {
      HudProtocol.UUID_CHAR_CUE -> {
        val pkt = HudProtocol.parseCuePacket(bytes) ?: return
        audioEngine.handleCuePacket(pkt) { msg -> addLog(msg) }
      }
      HudProtocol.UUID_CHAR_TELEM -> {
        if (bytes.size >= 2 && bytes[0] == 'G'.code.toByte() && bytes[1] == '1'.code.toByte()) {
          val gdbg = HudProtocol.parseGnssDebugPacket(bytes) ?: return
          _state.update { st ->
            val nextHdop = (st.hdopHistory + gdbg.hdop).takeLast(60)
            st.copy(gnssDebug = gdbg, hdopHistory = nextHdop)
          }
          return
        }
        val tel = HudProtocol.parseTelemetryPacket(bytes) ?: return
        if (_state.value.linkState == BleLinkState.CONNECTING) {
          telemSubscribed = true
          promoteToLinkedIfReady(gatt, "Live 0xFF12 stream active")
        }
        val nowMs = SystemClock.elapsedRealtime()
        var newPt: Pair<Float, Float>? = null
        var resetPts = false
        if (tel.gpsFixOk && (kotlin.math.abs(tel.gpsLat) > 0.0001 || kotlin.math.abs(tel.gpsLon) > 0.0001)) {
          if (!jitterAnchorSet) {
            jitterAnchorLat = tel.gpsLat
            jitterAnchorLon = tel.gpsLon
            jitterAnchorSet = true
            resetPts = true
          }
          val dLatM = ((tel.gpsLat - jitterAnchorLat) * 111320.0).toFloat()
          val dLonM = ((tel.gpsLon - jitterAnchorLon) * 111320.0 * kotlin.math.cos(Math.toRadians(jitterAnchorLat))).toFloat()
          if (kotlin.math.hypot(dLonM.toDouble(), dLatM.toDouble()) > 25.0) {
            jitterAnchorLat = tel.gpsLat
            jitterAnchorLon = tel.gpsLon
            resetPts = true
            newPt = 0f to 0f
          } else if (nowMs - lastJitterSampleMs >= 450L) {
            lastJitterSampleMs = nowMs
            newPt = dLonM to dLatM
          }
        }
        _state.update { st ->
          val basePts = if (resetPts) emptyList() else st.gnssJitterPts
          val nextPts = if (newPt != null) (basePts + newPt).takeLast(120) else basePts
          st.copy(
            telemetry = tel,
            cachedAudioClips = audioEngine.cachedClipCount,
            gnssJitterPts = nextPts,
          )
        }
      }
      HudProtocol.UUID_CHAR_DATA_STREAM -> {
        val pkt = HudProtocol.parseDataStreamPacket(bytes) ?: return
        handleIncomingDataPacket(pkt)
      }
    }
  }

  private fun handleIncomingDataPacket(pkt: HudDataPacket) {
    if (pkt is HudDataPacket.PutResult) {
      finishActiveUpload(ok = pkt.ok, reason = if (pkt.ok) "" else "HUD rejected payload")
      return
    }
    if (!_state.value.transfer.downloading) return
    armXferWatchdog()
    when (pkt) {
      is HudDataPacket.ListEntry -> {
        synchronized(xferLock) {
          if (remoteManifest.none { it.id == pkt.entry.id }) {
            remoteManifest.add(pkt.entry)
          }
        }
        _state.update {
          it.copy(
            transfer = it.transfer.copy(
              statusText = "Manifest: found ${pkt.entry.name} (${pkt.entry.sizeBytes} B)"
            )
          )
        }
      }
      is HudDataPacket.ListDone -> {
        val count: Int
        val totalBytes: Long
        synchronized(xferLock) {
          xferQueueIdx = 0
          xferCompletedBytesBase = 0L
          count = remoteManifest.size
          totalBytes = remoteManifest.sumOf { it.sizeBytes.toLong().coerceAtLeast(0L) }
        }
        addLog("BLE Data manifest: $count file(s), $totalBytes bytes")
        if (count == 0) {
          abortXferState("No exportable files on HUD yet")
        } else {
          mainHandler.post { startNextRemoteFileDownload() }
        }
      }
      is HudDataPacket.DataChunk -> {
        var sendAckFileId: Int? = null
        var curBytes = 0L
        synchronized(xferLock) {
          val entry = curFileEntry ?: return
          val buf = curFileBuf ?: return
          if (entry.id != pkt.fileId) return
          if (pkt.seq == curFileExpectedSeq) {
            buf.write(pkt.payload)
            curFileCrc = HudProtocol.crc16CcittStep(curFileCrc, pkt.payload)
            curFileExpectedSeq++
            curChunksSinceAck++
            if (curChunksSinceAck >= 8) {
              curChunksSinceAck = 0
              sendAckFileId = entry.id
            }
          }
          curBytes = xferCompletedBytesBase + buf.size()
        }
        sendAckFileId?.let { fid ->
          enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x04, (fid and 0xFF).toByte())))
        }
        _state.update { it.copy(transfer = it.transfer.copy(bytesDone = curBytes)) }
      }
      is HudDataPacket.DataEof -> {
        val entry: HudFileEntry
        val bytes: ByteArray
        val computedCrc: Int
        synchronized(xferLock) {
          val e = curFileEntry ?: return
          val b = curFileBuf ?: return
          if (e.id != pkt.fileId) return
          entry = e
          bytes = b.toByteArray()
          computedCrc = curFileCrc
        }
        if (bytes.size != pkt.totalBytes || computedCrc != pkt.crc16) {
          var willRetry = false
          synchronized(xferLock) {
            if (curFileRetries < 2) {
              curFileRetries++
              willRetry = true
            } else {
              curFileRetries = 0
              xferQueueIdx++
            }
          }
          addLog(
            if (willRetry) "WARN CRC/size mismatch on ${entry.name} (${bytes.size}/${pkt.totalBytes} B); retrying ($curFileRetries/2)..."
            else "ERR skipping ${entry.name} after retries (${bytes.size}/${pkt.totalBytes} B)"
          )
          mainHandler.post { startNextRemoteFileDownload() }
          return
        }
        val tmpFile = File(downloadDir, "${entry.name}.tmp")
        val finalFile = File(downloadDir, entry.name)
        try {
          tmpFile.writeBytes(bytes)
          if (finalFile.exists()) finalFile.delete()
          if (!tmpFile.renameTo(finalFile)) {
            finalFile.writeBytes(bytes)
            tmpFile.delete()
          }
        } catch (ex: Exception) {
          addLog("ERR saving ${entry.name}: ${ex.message}")
          abortXferState("Storage write error")
          return
        }
        synchronized(xferLock) {
          curFileRetries = 0
          xferCompletedBytesBase += bytes.size
          xferQueueIdx++
        }
        addLog("Saved ${entry.name} (${bytes.size} B)")
        _state.update {
          it.copy(transfer = it.transfer.copy(downloadedFiles = loadLocalFileNames()))
        }
        mainHandler.post { startNextRemoteFileDownload() }
      }
      is HudDataPacket.DataErr -> {
        val failedName = synchronized(xferLock) { curFileEntry?.name ?: "file#${pkt.fileId}" }
        var willRetry = false
        synchronized(xferLock) {
          if (pkt.errCode != 1 && curFileRetries < 2) {
            curFileRetries++
            willRetry = true
          } else {
            curFileRetries = 0
            xferQueueIdx++
          }
        }
        addLog(
          if (willRetry) "WARN HUD stream err=${pkt.errCode} on $failedName; retrying..."
          else "ERR skipping $failedName (HUD err=${pkt.errCode})"
        )
        mainHandler.post { startNextRemoteFileDownload() }
      }
    }
  }

  private fun checkBlePermissions(): Boolean =
    requiredPermissions().all {
      ContextCompat.checkSelfPermission(appContext, it) == PackageManager.PERMISSION_GRANTED
    }

  private fun isBluetoothOn(): Boolean = btManager.adapter?.isEnabled == true

  private fun addLog(line: String) {
    val stamped = "[${LocalTime.now().format(timeFmt)}] $line"
    _state.update { st ->
      val next = listOf(stamped) + st.logs.take(45)
      st.copy(logs = next)
    }
  }
}
