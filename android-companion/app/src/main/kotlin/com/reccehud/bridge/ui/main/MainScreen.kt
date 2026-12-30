package com.reccehud.bridge.ui.main

import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.view.WindowManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.ble.ScannedHudDevice
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import com.reccehud.bridge.ui.components.AnalyzerWebViewPane
import com.reccehud.bridge.ui.components.AudioAndCameraCard
import com.reccehud.bridge.ui.components.BleEventLogCard
import com.reccehud.bridge.ui.components.BluetoothLinkCard
import com.reccehud.bridge.ui.components.HudDataDownloadCard
import com.reccehud.bridge.ui.components.HudHeaderBar
import com.reccehud.bridge.ui.components.HudSegmentedTabBar
import com.reccehud.bridge.ui.components.HudStatusBanners
import com.reccehud.bridge.ui.components.LiveTelemetryCard
import com.reccehud.bridge.ui.components.StartProceduresCard
import com.reccehud.bridge.ui.theme.HudBg
import com.reccehud.bridge.ui.theme.RECCEHUDTheme

@Composable
fun MainScreen(
  modifier: Modifier = Modifier,
  viewModel: MainScreenViewModel = viewModel(),
) {
  val state by viewModel.uiState.collectAsStateWithLifecycle()
  val view = LocalView.current
  val lifecycleOwner = LocalLifecycleOwner.current

  val permLauncher = rememberLauncherForActivityResult(
    contract = ActivityResultContracts.RequestMultiplePermissions()
  ) {
    viewModel.refreshStatus()
  }

  val btEnableLauncher = rememberLauncherForActivityResult(
    contract = ActivityResultContracts.StartActivityForResult()
  ) {
    viewModel.refreshStatus()
  }

  DisposableEffect(lifecycleOwner) {
    val observer = LifecycleEventObserver { _, event ->
      if (event == Lifecycle.Event.ON_RESUME) {
        viewModel.refreshStatus()
      }
    }
    lifecycleOwner.lifecycle.addObserver(observer)
    onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
  }

  val keepAwake = state.linkState == BleLinkState.LINKED
  DisposableEffect(keepAwake, view) {
    val window = (view.context as? Activity)?.window
    if (keepAwake) {
      window?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    } else {
      window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }
    onDispose {
      window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
    }
  }

  HudCompanionContent(
    state = state,
    modifier = modifier,
    onGrantPermissions = { permLauncher.launch(viewModel.requestablePermissions()) },
    onEnableBluetooth = {
      btEnableLauncher.launch(Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE))
    },
    onQuickConnect = { viewModel.quickConnect() },
    onScanToggle = {
      if (state.linkState == BleLinkState.SCANNING) viewModel.stopScan()
      else viewModel.startScan()
    },
    onDisconnect = { viewModel.disconnect() },
    onForgetSavedHud = { viewModel.forgetSavedHud() },
    onConnectDevice = { dev -> viewModel.connectTo(dev.address, dev.name) },
    onShowAllBleChanged = { viewModel.setShowAllBle(it) },
    onPhoneAudioOutChanged = { viewModel.setPhoneAudioOut(it) },
    onHfpRouteSelected = { viewModel.setHfpRoute(it) },
    onTestAudio = { viewModel.testAudio() },
    onSendCmd = { op, arg -> viewModel.sendCmd(op, arg) },
    onResetGnssJitter = { viewModel.resetGnssJitter() },
    onDownloadHudData = { viewModel.downloadHudData() },
    onCancelDownload = { viewModel.cancelHudDataDownload() },
    onClearDownloads = { viewModel.clearLocalDownloads() },
    getLocalFiles = { viewModel.getLocalDownloadedFiles() },
    readFileBase64 = { name -> viewModel.readDownloadedFileBase64(name) },
    readDownloadedTextFile = { name -> viewModel.readDownloadedTextFile(name) },
    onUploadDrivers = { json -> viewModel.uploadDriversToHud(json) },
    onUploadCustomTrack = { name, json -> viewModel.uploadCustomTrackToHud(name, json) },
    onUploadStartFinish = { json -> viewModel.uploadStartFinishToHud(json) },
    readDownloadedFilesJson = { viewModel.readDownloadedFilesBase64Json() },
  )
}

@Composable
internal fun HudCompanionContent(
  state: HudBridgeUiState,
  modifier: Modifier = Modifier,
  onGrantPermissions: () -> Unit = {},
  onEnableBluetooth: () -> Unit = {},
  onQuickConnect: () -> Unit = {},
  onScanToggle: () -> Unit = {},
  onDisconnect: () -> Unit = {},
  onForgetSavedHud: () -> Unit = {},
  onConnectDevice: (ScannedHudDevice) -> Unit = {},
  onShowAllBleChanged: (Boolean) -> Unit = {},
  onPhoneAudioOutChanged: (Boolean) -> Unit = {},
  onHfpRouteSelected: (Boolean) -> Unit = {},
  onTestAudio: () -> Unit = {},
  onSendCmd: (Int, Int) -> Unit = { _, _ -> },
  onResetGnssJitter: () -> Unit = {},
  onDownloadHudData: () -> Unit = {},
  onCancelDownload: () -> Unit = {},
  onClearDownloads: () -> Unit = {},
  getLocalFiles: () -> List<String> = { emptyList() },
  readFileBase64: (String) -> String? = { null },
  readDownloadedTextFile: (String) -> String? = { null },
  onUploadDrivers: (String) -> Unit = {},
  onUploadCustomTrack: (String, String) -> Unit = { _, _ -> },
  onUploadStartFinish: (String) -> Unit = {},
  readDownloadedFilesJson: () -> String = { "[]" },
) {
  val linked = state.linkState == BleLinkState.LINKED
  var activeTab by remember { mutableIntStateOf(0) } // 0 = BRIDGE, 1 = TRACKS, 2 = GPS, 3 = ANALYZER

  Column(
    modifier = modifier
      .fillMaxSize()
      .background(HudBg)
      .safeDrawingPadding()
      .padding(horizontal = 12.dp, vertical = 10.dp),
    verticalArrangement = Arrangement.spacedBy(10.dp),
  ) {
    HudHeaderBar(state = state)

    HudSegmentedTabBar(
      activeTab = activeTab,
      downloadedFilesCount = state.transfer.downloadedFiles.size,
      onSelectTab = { activeTab = it },
    )

    when (activeTab) {
      1 -> {
        TrackModePane(
          state = state,
          getLocalFiles = getLocalFiles,
          readDownloadedTextFile = readDownloadedTextFile,
          onDownloadHudData = onDownloadHudData,
          onUploadDrivers = onUploadDrivers,
          onUploadCustomTrack = onUploadCustomTrack,
          onUploadStartFinish = onUploadStartFinish,
          onSendCmd = onSendCmd,
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth(),
        )
      }
      2 -> {
        GpsDebugPane(
          state = state,
          onCycleRate = { onSendCmd(PhoneRemoteOpcode.CYCLE_GNSS_RATE, 255) },
          onResetJitter = onResetGnssJitter,
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth(),
        )
      }
      3 -> {
        AnalyzerWebViewPane(
          state = state,
          getLocalFiles = getLocalFiles,
          readFileBase64 = readFileBase64,
          onClearDownloads = onClearDownloads,
          onUploadCustomTrack = onUploadCustomTrack,
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth(),
        )
      }
      else -> {
        Column(
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
          verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
          HudStatusBanners(
            state = state,
            onGrantPermissions = onGrantPermissions,
            onEnableBluetooth = onEnableBluetooth,
          )

          BluetoothLinkCard(
            state = state,
            linked = linked,
            onQuickConnect = onQuickConnect,
            onScanToggle = onScanToggle,
            onDisconnect = onDisconnect,
            onForgetSavedHud = onForgetSavedHud,
            onConnectDevice = onConnectDevice,
            onTestAudio = onTestAudio,
            onPhoneAudioOutChanged = onPhoneAudioOutChanged,
            onShowAllBleChanged = onShowAllBleChanged,
          )

          HudDataDownloadCard(
            state = state,
            linked = linked,
            onDownloadHudData = onDownloadHudData,
            onCancelDownload = onCancelDownload,
            onOpenAnalyzerTab = { activeTab = 3 },
          )

          LiveTelemetryCard(
            state = state,
            linked = linked,
          )

          StartProceduresCard(
            state = state,
            linked = linked,
            onSendCmd = onSendCmd,
          )

          AudioAndCameraCard(
            state = state,
            linked = linked,
            onHfpRouteSelected = onHfpRouteSelected,
            onSendCmd = onSendCmd,
          )

          BleEventLogCard(logs = state.logs)
        }
      }
    }
  }
}

@Preview(showBackground = true)
@Composable
private fun HudCompanionPreview() {
  RECCEHUDTheme {
    HudCompanionContent(
      state = HudBridgeUiState(
        hasPermissions = true,
        bluetoothEnabled = true,
        cachedAudioClips = 69,
        logs = listOf("[18:45:00] Preview mode"),
      )
    )
  }
}
