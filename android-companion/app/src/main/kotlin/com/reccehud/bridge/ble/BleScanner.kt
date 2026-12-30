package com.reccehud.bridge.ble

import android.Manifest
import android.annotation.SuppressLint
import android.bluetooth.BluetoothManager
import android.bluetooth.BluetoothProfile
import android.bluetooth.le.BluetoothLeScanner
import android.bluetooth.le.ScanCallback
import android.bluetooth.le.ScanResult
import android.bluetooth.le.ScanSettings
import android.content.Context
import android.content.pm.PackageManager
import android.os.Build
import android.os.Handler
import android.os.ParcelUuid
import androidx.core.content.ContextCompat
import com.reccehud.bridge.protocol.HudProtocol
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update

/**
 * BLE scanner, permission/adapter checker, and quick-connect candidate resolver
 * for T4S3_HUD service 0xFF10.
 */
@SuppressLint("MissingPermission")
internal class BleScanner(
  private val appContext: Context,
  private val btManager: BluetoothManager,
  private val mainHandler: Handler,
  private val stateFlow: MutableStateFlow<HudBridgeUiState>,
  private val addLog: (String) -> Unit,
  private val onTargetFound: (address: String, name: String) -> Unit,
  private val onReconnectScanRetry: () -> Unit,
  private val isAutoReconnectActive: () -> Boolean,
) {
  companion object {
    private const val SCAN_TIMEOUT_MS = 9_500L
    private const val RECONNECT_SCAN_TIMEOUT_MS = 6_000L
  }

  internal data class ConnectCandidate(
    val address: String,
    val name: String,
    val fromSavedMac: Boolean,
    val logMessage: String? = null,
  )

  @Volatile private var scanner: BluetoothLeScanner? = null
  @Volatile private var quickConnectAfterScan = false
  @Volatile private var reconnectScanActive = false

  private val scanLock = Any()
  private val discoveredMap = LinkedHashMap<String, ScannedHudDevice>()

  private val scanTimeoutRunnable = Runnable { stopScanInternal(fromTimeout = true) }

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

  fun checkBlePermissions(): Boolean =
    requiredPermissions().all {
      ContextCompat.checkSelfPermission(appContext, it) == PackageManager.PERMISSION_GRANTED
    }

  fun isBluetoothOn(): Boolean = btManager.adapter?.isEnabled == true

  fun canAttemptConnection(): Boolean = checkBlePermissions() && isBluetoothOn()

  fun clearFlags() {
    quickConnectAfterScan = false
    reconnectScanActive = false
  }

  fun startScan(autoConnectHud: Boolean) {
    val adapter = btManager.adapter
    if (adapter == null || !adapter.isEnabled) {
      addLog("ERR: Enable Bluetooth first")
      return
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

    stateFlow.update {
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
      stateFlow.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
    }
  }

  fun startReconnectScan() {
    val adapter = btManager.adapter
    if (!checkBlePermissions() || adapter == null || !adapter.isEnabled) {
      stateFlow.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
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
      onReconnectScanRetry()
      return
    }
    val settings = ScanSettings.Builder()
      .setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY)
      .build()
    addLog("Scanning for ${stateFlow.value.savedName.ifEmpty { "T4S3_HUD" }} to reconnect...")
    try {
      s.startScan(null, settings, scanCallback)
      mainHandler.postDelayed(scanTimeoutRunnable, RECONNECT_SCAN_TIMEOUT_MS)
    } catch (e: SecurityException) {
      reconnectScanActive = false
      addLog("ERR Reconnect scan: ${e.message}")
      stateFlow.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
    }
  }

  fun stopScan() {
    quickConnectAfterScan = false
    reconnectScanActive = false
    stopScanInternal(fromTimeout = false)
  }

  fun stopScanInternal(fromTimeout: Boolean) {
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
        stateFlow.value.linkState == BleLinkState.RECONNECTING &&
        isAutoReconnectActive()
      ) {
        onReconnectScanRetry()
      }
      return
    }
    if (stateFlow.value.linkState == BleLinkState.SCANNING) {
      stateFlow.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
      if (fromTimeout) {
        addLog("Scan done (${stateFlow.value.scannedDevices.size} found)")
      }
    }
  }

  fun findQuickConnectCandidate(): ConnectCandidate? {
    val st = stateFlow.value

    // 1. Check scanned HUD cache first
    val bestScanned = st.scannedDevices.firstOrNull {
      it.hasHudService || it.name.startsWith("T4S3", ignoreCase = true)
    }
    if (bestScanned != null) {
      return ConnectCandidate(bestScanned.address, bestScanned.name, fromSavedMac = false)
    }

    // 2. Check already-connected GATT devices reported by Android stack
    val connectedGatt = try {
      btManager.getConnectedDevices(BluetoothProfile.GATT)
    } catch (_: SecurityException) {
      emptyList()
    }
    val matchedConnected = connectedGatt.firstOrNull {
      val nm = try { it.name.orEmpty() } catch (_: SecurityException) { "" }
      it.address == st.savedMac || nm.startsWith("T4S3", ignoreCase = true)
    }
    if (matchedConnected != null) {
      val nm = try { matchedConnected.name.orEmpty().ifEmpty { "T4S3_HUD" } } catch (_: SecurityException) { "T4S3_HUD" }
      return ConnectCandidate(
        address = matchedConnected.address,
        name = nm,
        fromSavedMac = false,
        logMessage = "Attaching to connected GATT HUD ${matchedConnected.address}...",
      )
    }

    // 3. Check bonded devices matching T4S3 or savedMac
    val bonded = try {
      btManager.adapter?.bondedDevices.orEmpty()
    } catch (_: SecurityException) {
      emptySet()
    }
    val matchedBonded = bonded.firstOrNull {
      val nm = try { it.name.orEmpty() } catch (_: SecurityException) { "" }
      it.address == st.savedMac || nm.startsWith("T4S3", ignoreCase = true)
    }
    if (matchedBonded != null && st.savedMac.isEmpty()) {
      val nm = try { matchedBonded.name.orEmpty().ifEmpty { "T4S3_HUD" } } catch (_: SecurityException) { "T4S3_HUD" }
      return ConnectCandidate(
        address = matchedBonded.address,
        name = nm,
        fromSavedMac = true,
        logMessage = "Connecting bonded HUD ${matchedBonded.address}...",
      )
    }

    // 4. Saved MAC fallback
    val lastMac = st.savedMac
    if (lastMac.isNotEmpty()) {
      return ConnectCandidate(
        address = lastMac,
        name = st.savedName.ifEmpty { "T4S3_HUD" },
        fromSavedMac = true,
        logMessage = "Reconnecting saved HUD $lastMac...",
      )
    }

    return null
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

      if (!stateFlow.value.showAllBle && !hasHudSvc) return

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
      stateFlow.update { it.copy(scannedDevices = sorted) }

      val savedMac = stateFlow.value.savedMac
      val matchReconnect = reconnectScanActive && (hasHudSvc || (savedMac.isNotEmpty() && mac == savedMac))
      val matchQuick = quickConnectAfterScan && hasHudSvc
      if (matchReconnect || matchQuick) {
        reconnectScanActive = false
        quickConnectAfterScan = false
        mainHandler.post { onTargetFound(mac, devName) }
      }
    }

    override fun onScanFailed(errorCode: Int) {
      val wasReconnect = reconnectScanActive
      reconnectScanActive = false
      addLog("ERR Scan failed code=$errorCode")
      if (wasReconnect && isAutoReconnectActive()) {
        onReconnectScanRetry()
      } else {
        stateFlow.update { it.copy(linkState = BleLinkState.DISCONNECTED) }
      }
    }
  }
}
