package com.reccehud.bridge.ui.main

import android.app.Application
import androidx.lifecycle.AndroidViewModel
import com.reccehud.bridge.ble.HudBleClient
import com.reccehud.bridge.ble.HudBridgeUiState
import kotlinx.coroutines.flow.StateFlow

class MainScreenViewModel(application: Application) : AndroidViewModel(application) {
  val bleClient = HudBleClient(application)
  val uiState: StateFlow<HudBridgeUiState> = bleClient.state

  fun refreshStatus() = bleClient.refreshEnvironmentStatus()

  fun requiredPermissions(): Array<String> = bleClient.requiredPermissions()

  fun quickConnect() = bleClient.quickConnectHud()

  fun startScan() = bleClient.startScan(autoConnectHud = false)

  fun stopScan() = bleClient.stopScan()

  fun connectTo(mac: String, name: String) = bleClient.connectToAddress(mac, name)

  fun disconnect() = bleClient.disconnect()

  fun setShowAllBle(show: Boolean) = bleClient.setShowAllBle(show)

  fun setPhoneAudioOut(enabled: Boolean) = bleClient.setPhoneAudioOut(enabled)

  fun setHfpRoute(hfp: Boolean) = bleClient.setHfpCallRoute(hfp)

  fun testAudio() = bleClient.testLocalAudio()

  fun sendCmd(opcode: Int, arg: Int = 0) = bleClient.sendCmd(opcode, arg)

  override fun onCleared() {
    super.onCleared()
    bleClient.release()
  }
}
