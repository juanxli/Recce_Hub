package com.reccehud.bridge.ui.main

import android.app.Application
import android.content.ComponentName
import android.content.Context
import android.content.Intent
import android.content.ServiceConnection
import android.os.IBinder
import androidx.core.content.ContextCompat
import androidx.lifecycle.AndroidViewModel
import androidx.lifecycle.viewModelScope
import com.reccehud.bridge.ble.HudBleClient
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.service.HudBridgeService
import kotlinx.coroutines.Job
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch

class MainScreenViewModel(application: Application) : AndroidViewModel(application) {
  private val _uiState = MutableStateFlow(HudBridgeUiState())
  val uiState: StateFlow<HudBridgeUiState> = _uiState.asStateFlow()

  private var boundService: HudBridgeService? = null
  private var stateCollectorJob: Job? = null
  private var isBound = false
  private val pendingActions = mutableListOf<(HudBleClient) -> Unit>()

  private val serviceConnection = object : ServiceConnection {
    override fun onServiceConnected(name: ComponentName?, service: IBinder?) {
      val local = service as? HudBridgeService.LocalBinder ?: return
      val svc = local.getService()
      boundService = svc
      stateCollectorJob?.cancel()
      stateCollectorJob = viewModelScope.launch {
        svc.bleClient.state.collect { _uiState.value = it }
      }
      val queued = pendingActions.toList()
      pendingActions.clear()
      queued.forEach { it(svc.bleClient) }
      svc.bleClient.refreshEnvironmentStatus()
    }

    override fun onServiceDisconnected(name: ComponentName?) {
      stateCollectorJob?.cancel()
      stateCollectorJob = null
      boundService = null
    }
  }

  init {
    val app = getApplication<Application>()
    val intent = Intent(app, HudBridgeService::class.java)
    isBound = try {
      app.bindService(intent, serviceConnection, Context.BIND_AUTO_CREATE)
    } catch (_: Exception) {
      false
    }
  }

  private inline fun withClient(crossinline block: (HudBleClient) -> Unit) {
    val svc = boundService
    if (svc != null) {
      block(svc.bleClient)
    } else {
      pendingActions += { client -> block(client) }
    }
  }

  private fun ensureForegroundIfReady(client: HudBleClient) {
    if (client.canAttemptConnection()) {
      val app = getApplication<Application>()
      val intent = Intent(app, HudBridgeService::class.java)
        .setAction(HudBridgeService.ACTION_ENSURE_FOREGROUND)
      try {
        ContextCompat.startForegroundService(app, intent)
      } catch (_: Exception) {}
    }
  }

  fun refreshStatus() = withClient { it.refreshEnvironmentStatus() }

  fun requestablePermissions(): Array<String> =
    boundService?.bleClient?.requestablePermissions() ?: HudBleClientFallbackPerms.requestable()

  fun quickConnect() = withClient {
    ensureForegroundIfReady(it)
    it.quickConnectHud()
  }

  fun startScan() = withClient { it.startScan(autoConnectHud = false) }

  fun stopScan() = withClient { it.stopScan() }

  fun connectTo(mac: String, name: String) = withClient {
    ensureForegroundIfReady(it)
    it.connectToAddress(mac, name)
  }

  fun disconnect() = withClient { it.disconnect() }

  fun forgetSavedHud() = withClient { it.forgetSavedHud() }

  fun setShowAllBle(show: Boolean) = withClient { it.setShowAllBle(show) }

  fun setPhoneAudioOut(enabled: Boolean) = withClient { it.setPhoneAudioOut(enabled) }

  fun setHfpRoute(hfp: Boolean) = withClient { it.setHfpCallRoute(hfp) }

  fun testAudio() = withClient { it.testLocalAudio() }

  fun sendCmd(opcode: Int, arg: Int = 0) = withClient { it.sendCmd(opcode, arg) }

  fun resetGnssJitter() = withClient { it.resetGnssJitter() }

  fun downloadHudData() = withClient { it.downloadHudData() }

  fun cancelHudDataDownload() = withClient { it.cancelHudDataDownload() }

  fun uploadDriversToHud(json: String) = withClient { it.uploadJsonToHud(1, "drivers.json", json) }

  fun uploadCustomTrackToHud(fileName: String, json: String) =
    withClient { it.uploadJsonToHud(2, fileName, json) }

  fun uploadStartFinishToHud(json: String) =
    withClient { it.uploadJsonToHud(3, "SF_GATE.JSN", json) }

  fun refreshLocalDownloads() = withClient { it.listLocalDownloadedFiles() }

  fun clearLocalDownloads() = withClient { it.clearLocalDownloads() }

  fun readDownloadedFilesBase64Json(): String =
    boundService?.bleClient?.readDownloadedFilesBase64Json() ?: "[]"

  fun getLocalDownloadedFiles(): List<String> =
    boundService?.bleClient?.listLocalDownloadedFiles() ?: emptyList()

  fun readDownloadedFileBase64(name: String): String? =
    boundService?.bleClient?.readDownloadedFileBase64(name)

  fun readDownloadedTextFile(name: String): String? {
    val b64 = readDownloadedFileBase64(name) ?: return null
    return try {
      String(android.util.Base64.decode(b64, android.util.Base64.DEFAULT), Charsets.UTF_8)
    } catch (_: Exception) {
      null
    }
  }

  override fun onCleared() {
    stateCollectorJob?.cancel()
    pendingActions.clear()
    if (isBound) {
      try {
        getApplication<Application>().unbindService(serviceConnection)
      } catch (_: Exception) {}
      isBound = false
    }
    boundService = null
    super.onCleared()
  }
}

private object HudBleClientFallbackPerms {
  fun requestable(): Array<String> =
    if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.TIRAMISU) {
      arrayOf(
        android.Manifest.permission.BLUETOOTH_SCAN,
        android.Manifest.permission.BLUETOOTH_CONNECT,
        android.Manifest.permission.POST_NOTIFICATIONS,
      )
    } else if (android.os.Build.VERSION.SDK_INT >= android.os.Build.VERSION_CODES.S) {
      arrayOf(
        android.Manifest.permission.BLUETOOTH_SCAN,
        android.Manifest.permission.BLUETOOTH_CONNECT,
      )
    } else {
      arrayOf(
        android.Manifest.permission.ACCESS_FINE_LOCATION,
        android.Manifest.permission.ACCESS_COARSE_LOCATION,
      )
    }
}
