package com.reccehud.bridge.ui.main

import android.app.Activity
import android.bluetooth.BluetoothAdapter
import android.content.Intent
import android.view.WindowManager
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.tooling.preview.Preview
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import androidx.lifecycle.compose.collectAsStateWithLifecycle
import androidx.lifecycle.viewmodel.compose.viewModel
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.ble.ScannedHudDevice
import com.reccehud.bridge.protocol.HudProtocol
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import com.reccehud.bridge.protocol.RunState
import com.reccehud.bridge.protocol.StageType
import com.reccehud.bridge.ui.theme.HudAmber
import com.reccehud.bridge.ui.theme.HudBg
import com.reccehud.bridge.ui.theme.HudBorder
import com.reccehud.bridge.ui.theme.HudCyan
import com.reccehud.bridge.ui.theme.HudEmerald
import com.reccehud.bridge.ui.theme.HudMuted
import com.reccehud.bridge.ui.theme.HudPanel
import com.reccehud.bridge.ui.theme.HudPanelAlt
import com.reccehud.bridge.ui.theme.HudPurple
import com.reccehud.bridge.ui.theme.HudRose
import com.reccehud.bridge.ui.theme.HudText
import com.reccehud.bridge.ui.theme.RECCEHUDTheme
import java.util.Locale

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
  )
}

@OptIn(ExperimentalLayoutApi::class)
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
) {
  val linked = state.linkState == BleLinkState.LINKED
  val tel = state.telemetry
  val stage = HudProtocol.stageFor(tel)
  val unifiedSf = if (tel.stageIdx == 0) !tel.freeGateSeparated else stage.type == StageType.TRACK

  Column(
    modifier = modifier
      .fillMaxSize()
      .background(HudBg)
      .safeDrawingPadding()
      .verticalScroll(rememberScrollState())
      .padding(horizontal = 12.dp, vertical = 10.dp),
    verticalArrangement = Arrangement.spacedBy(10.dp),
  ) {
    // Header
    Row(
      modifier = Modifier
        .fillMaxWidth()
        .padding(bottom = 4.dp),
      horizontalArrangement = Arrangement.SpaceBetween,
      verticalAlignment = Alignment.CenterVertically,
    ) {
      Column(modifier = Modifier.weight(1f)) {
        Text(
          text = "RECCE HUD · BRIDGE",
          color = HudText,
          fontWeight = FontWeight.ExtraBold,
          fontSize = 18.sp,
          letterSpacing = 0.8.sp,
        )
        Text(
          text = "Native BLE 0xFF10 · 69 WAV Offline",
          color = HudMuted,
          fontSize = 12.sp,
        )
      }
      StatusPill(
        text = when (state.linkState) {
          BleLinkState.LINKED -> "LINKED · ${state.connectedName.ifEmpty { "T4S3_HUD" }}"
          BleLinkState.CONNECTING -> "CONNECTING..."
          BleLinkState.SCANNING -> "SCANNING BLE..."
          BleLinkState.DISCONNECTED -> "DISCONNECTED"
        },
        accent = when (state.linkState) {
          BleLinkState.LINKED -> HudEmerald
          BleLinkState.CONNECTING, BleLinkState.SCANNING -> HudAmber
          BleLinkState.DISCONNECTED -> HudMuted
        },
      )
    }

    // Permission / Bluetooth Warning Banner
    if (!state.hasPermissions || !state.bluetoothEnabled) {
      Surface(
        shape = RoundedCornerShape(12.dp),
        color = Color(0xFF271B05),
        border = BorderStroke(1.dp, HudAmber),
        modifier = Modifier.fillMaxWidth(),
      ) {
        Row(
          modifier = Modifier.padding(12.dp),
          horizontalArrangement = Arrangement.spacedBy(10.dp),
          verticalAlignment = Alignment.CenterVertically,
        ) {
          Text(
            text = if (!state.hasPermissions) {
              "Grant Nearby Devices / BLE permission to discover & link T4S3_HUD."
            } else {
              "Bluetooth is turned off. Enable Bluetooth to connect to T4S3_HUD."
            },
            color = Color(0xFFFDE68A),
            fontSize = 13.sp,
            modifier = Modifier.weight(1f),
          )
          Button(
            onClick = if (!state.hasPermissions) onGrantPermissions else onEnableBluetooth,
            colors = ButtonDefaults.buttonColors(containerColor = HudAmber, contentColor = HudBg),
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 8.dp),
          ) {
            Text(
              text = if (!state.hasPermissions) "GRANT" else "ENABLE BT",
              fontWeight = FontWeight.Bold,
              fontSize = 12.sp,
            )
          }
        }
      }
    }

    // 1. Bluetooth Link & Offline Soundbank
    HudCard(title = "1. BLUETOOTH LINK (0xFF10) & CO-DRIVER BANK") {
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        when (state.linkState) {
          BleLinkState.CONNECTING -> {
            ActionButton(
              label = "CANCEL CONNECT",
              container = Color(0xFF3F0D1C),
              content = HudRose,
              border = HudRose,
              modifier = Modifier.weight(1.3f),
              onClick = onDisconnect,
            )
          }
          BleLinkState.LINKED -> {
            ActionButton(
              label = "DISCONNECT",
              container = Color(0xFF3F0D1C),
              content = HudRose,
              border = HudRose,
              modifier = Modifier.weight(1.1f),
              onClick = onDisconnect,
            )
          }
          BleLinkState.DISCONNECTED, BleLinkState.SCANNING -> {
            ActionButton(
              label = "CONNECT T4S3_HUD",
              container = HudPurple,
              content = Color(0xFF090D16),
              enabled = state.hasPermissions && state.bluetoothEnabled,
              modifier = Modifier.weight(1.3f),
              onClick = onQuickConnect,
            )
          }
        }
        ActionButton(
          label = if (state.linkState == BleLinkState.SCANNING) "STOP SCAN" else "SCAN BLE",
          container = HudPanelAlt,
          content = HudCyan,
          border = HudCyan,
          enabled = state.hasPermissions && state.bluetoothEnabled && !linked && state.linkState != BleLinkState.CONNECTING,
          modifier = Modifier.weight(0.9f),
          onClick = onScanToggle,
        )
      }

      if (!linked && state.savedMac.isNotEmpty()) {
        Row(
          modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .background(Color(0xFF0B1019))
            .border(1.dp, HudBorder, RoundedCornerShape(8.dp))
            .padding(horizontal = 10.dp, vertical = 6.dp),
          horizontalArrangement = Arrangement.SpaceBetween,
          verticalAlignment = Alignment.CenterVertically,
        ) {
          Text(
            text = "SAVED: ${state.savedName.ifEmpty { "T4S3_HUD" }} (${state.savedMac})",
            color = HudMuted,
            fontSize = 11.5.sp,
            fontFamily = FontFamily.Monospace,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f),
          )
          Button(
            onClick = onForgetSavedHud,
            colors = ButtonDefaults.buttonColors(containerColor = Color(0xFF3F0D1C), contentColor = HudRose),
            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 4.dp),
            modifier = Modifier.height(30.dp),
          ) {
            Text(text = "FORGET", fontSize = 11.sp, fontWeight = FontWeight.Bold)
          }
        }
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalAlignment = Alignment.CenterVertically,
      ) {
        ActionButton(
          label = "TEST VOICE CUE",
          container = Color(0xFF083344),
          content = HudCyan,
          border = HudCyan,
          modifier = Modifier.weight(1f),
          onClick = onTestAudio,
        )
        StatusPill(
          text = if (state.cachedAudioClips >= 69) "WAV: 69/69 READY" else "WAV: ${state.cachedAudioClips}/69",
          accent = if (state.cachedAudioClips >= 69) HudEmerald else HudAmber,
        )
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
      ) {
        Text("Route HUD Co-Pilot audio to Phone", color = HudText, fontSize = 13.sp)
        Switch(
          checked = state.phoneAudioOut,
          onCheckedChange = onPhoneAudioOutChanged,
          colors = SwitchDefaults.colors(checkedThumbColor = HudText, checkedTrackColor = HudPurple),
        )
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
      ) {
        Text("Show all nearby BLE devices", color = HudMuted, fontSize = 13.sp)
        Switch(
          checked = state.showAllBle,
          onCheckedChange = onShowAllBleChanged,
          colors = SwitchDefaults.colors(checkedThumbColor = HudText, checkedTrackColor = HudCyan),
        )
      }

      if (!linked && state.scannedDevices.isNotEmpty()) {
        Column(verticalArrangement = Arrangement.spacedBy(6.dp)) {
          Text(
            text = "DISCOVERED DEVICES (TAP TO PAIR / LINK)",
            color = HudMuted,
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
          )
          state.scannedDevices.forEach { dev ->
            val borderCol = if (dev.hasHudService) HudPurple else HudBorder
            Row(
              modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(10.dp))
                .background(Color(0xFF0B1019))
                .border(1.dp, borderCol, RoundedCornerShape(10.dp))
                .clickable { onConnectDevice(dev) }
                .padding(horizontal = 12.dp, vertical = 10.dp),
              horizontalArrangement = Arrangement.SpaceBetween,
              verticalAlignment = Alignment.CenterVertically,
            ) {
              Column(modifier = Modifier.weight(1f)) {
                Text(
                  text = dev.name,
                  color = if (dev.hasHudService) HudPurple else HudText,
                  fontWeight = FontWeight.Bold,
                  fontSize = 14.sp,
                  maxLines = 1,
                  overflow = TextOverflow.Ellipsis,
                )
                Text(
                  text = "${dev.address}${if (dev.hasHudService) " · 0xFF10 HUD" else ""}",
                  color = HudMuted,
                  fontSize = 11.sp,
                  fontFamily = FontFamily.Monospace,
                )
              }
              StatusPill(text = "${dev.rssi} dBm", accent = if (dev.rssi >= -65) HudEmerald else HudAmber)
            }
          }
        }
      }
    }

    // 2. Live 10Hz Telemetry
    HudCard(title = "2. LIVE 10HZ TELEMETRY (0xFF12)") {
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
      ) {
        Text(
          text = if (tel.stageIdx == 0) {
            "FREE STAGE · ${if (tel.freeGateSeparated) "SEP ST+FIN" else "S/F LOOP"}"
          } else {
            stage.name
          },
          color = HudText,
          fontWeight = FontWeight.ExtraBold,
          fontSize = 15.sp,
          modifier = Modifier.weight(1f),
          maxLines = 1,
          overflow = TextOverflow.Ellipsis,
        )
        StatusPill(
          text = "${stage.type.name} · ${String.format(Locale.US, "%.0fm", tel.distMeters)}",
          accent = when (stage.type) {
            StageType.TRACK -> HudRose
            StageType.DRAG -> HudAmber
            StageType.RALLY -> HudEmerald
          },
        )
      }

      val purpleThresh = when (stage.type) {
        StageType.TRACK -> 1.0f
        StageType.DRAG -> 0.2f
        StageType.RALLY -> 5.0f
      }
      val deltaCol = when {
        tel.deltaSec <= -purpleThresh -> HudPurple
        tel.deltaSec <= 0f -> HudEmerald
        else -> HudRose
      }
      val deltaStr = String.format(Locale.US, "%s%.2fs", if (tel.deltaSec > 0.005f) "+" else "", tel.deltaSec)

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        MetricBox(
          label = "SPEED",
          value = if (linked) String.format(Locale.US, "%.0f", tel.speedKph) else "--",
          unit = "KM/H",
          accent = HudText,
          modifier = Modifier.weight(1f),
        )
        MetricBox(
          label = "RPM · GEAR",
          value = if (linked) "${if (tel.gear == 0) "N" else "G${tel.gear}"}" else "N",
          unit = if (linked) "${tel.rpm}" else "--",
          accent = HudCyan,
          modifier = Modifier.weight(1f),
        )
        MetricBox(
          label = "DELTA",
          value = if (linked) deltaStr else "0.00s",
          unit = "NOTE #${tel.activeNoteIdx}",
          accent = deltaCol,
          modifier = Modifier.weight(1f),
        )
      }

      FlowRow(
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
      ) {
        StatusPill(
          text = "STATE: ${if (linked) tel.runState.label else "--"}",
          accent = if (tel.runState == RunState.RUNNING) HudEmerald else HudCyan,
        )
        StatusPill(
          text = "GPS: ${if (tel.gpsFixOk) "3D LOCK" else "WAIT"}",
          accent = if (tel.gpsFixOk) HudEmerald else HudAmber,
        )
        StatusPill(
          text = "OBD: ${if (tel.obdOk) "LINKED" else "OFF"}",
          accent = if (tel.obdOk) HudEmerald else HudMuted,
        )
        StatusPill(
          text = "CAM: ${if (tel.camRecording) "● REC" else if (tel.camLinked) tel.camProto.label else "OFF"}",
          accent = if (tel.camRecording) HudRose else if (tel.camLinked) HudCyan else HudMuted,
        )
        StatusPill(
          text = "ECT: ${tel.ectC}°C",
          accent = if (tel.ectC >= 105) HudRose else HudMuted,
        )
        StatusPill(
          text = String.format(Locale.US, "G: %.2f / %.2f", tel.latG, tel.longG),
          accent = HudMuted,
        )
      }
    }

    // 3. Start Procedures & Separated GPS Start / Finish Flags
    HudCard(title = "3. START PROCEDURES & START / FINISH FLAGS (0xFF13)") {
      val startLabel = when {
        tel.runState == RunState.COUNTDOWN -> "▶ LAUNCH NOW"
        stage.type == StageType.TRACK -> "▶ F1 5 LIGHTS START"
        stage.type == StageType.DRAG -> "▶ STAGE DRAG TREE"
        else -> "▶ WRC 5s START"
      }
      val startBtnColor = if (stage.type == StageType.TRACK && tel.runState != RunState.COUNTDOWN) {
        Color(0xFF450A19)
      } else {
        Color(0xFF052E23)
      }
      val startTxtColor = if (stage.type == StageType.TRACK && tel.runState != RunState.COUNTDOWN) {
        HudRose
      } else {
        HudEmerald
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        ActionButton(
          label = startLabel,
          container = startBtnColor,
          content = startTxtColor,
          border = startTxtColor,
          enabled = linked,
          modifier = Modifier.weight(1.25f),
          onClick = { onSendCmd(PhoneRemoteOpcode.START_OR_MARK, 0) },
        )
        ActionButton(
          label = if (tel.runState == RunState.RUNNING) "■ STOP RUN" else "■ ABORT",
          container = Color(0xFF3F0D1C),
          content = HudRose,
          border = HudRose,
          enabled = linked,
          modifier = Modifier.weight(0.75f),
          onClick = { onSendCmd(PhoneRemoteOpcode.ABORT_COUNTDOWN, 0) },
        )
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        ActionButton(
          label = if (unifiedSf) "⚑ SET / CLR S/F GATE" else "⚑ SET / CLR START FLAG",
          container = Color(0xFF3B2604),
          content = HudAmber,
          border = HudAmber,
          enabled = linked,
          modifier = Modifier.weight(1f),
          onClick = { onSendCmd(PhoneRemoteOpcode.LOCK_START_FLAG, 0) },
        )
        ActionButton(
          label = "🏁 SET / CLR FINISH",
          container = Color(0xFF083344),
          content = HudCyan,
          border = HudCyan,
          enabled = linked && !unifiedSf,
          modifier = Modifier.weight(1f),
          onClick = { onSendCmd(PhoneRemoteOpcode.LOCK_FINISH_FLAG, 0) },
        )
      }

      if (tel.stageIdx == 0) {
        Row(
          modifier = Modifier.fillMaxWidth(),
          horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
          ActionButton(
            label = "FREE: ${stage.type.name}",
            container = Color(0xFF082F49),
            content = HudCyan,
            border = HudCyan,
            enabled = linked,
            modifier = Modifier.weight(1f),
            onClick = { onSendCmd(PhoneRemoteOpcode.CYCLE_FREE_TYPE, 0) },
          )
          ActionButton(
            label = if (tel.freeGateSeparated) "GATES: SEP ST+FIN" else "GATES: S/F LOOP",
            container = Color(0xFF2E1E05),
            content = HudAmber,
            border = HudAmber,
            enabled = linked,
            modifier = Modifier.weight(1f),
            onClick = { onSendCmd(PhoneRemoteOpcode.TOGGLE_GATE_MODE, 0) },
          )
        }
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        ActionButton(
          label = "NEXT STAGE",
          container = HudPanelAlt,
          content = HudText,
          enabled = linked,
          modifier = Modifier.weight(1f),
          onClick = { onSendCmd(PhoneRemoteOpcode.CYCLE_STAGE, 0) },
        )
        ActionButton(
          label = "CYCLE VIEW",
          container = HudPanelAlt,
          content = HudText,
          enabled = linked,
          modifier = Modifier.weight(1f),
          onClick = { onSendCmd(PhoneRemoteOpcode.CYCLE_VIEW, 0) },
        )
        ActionButton(
          label = "MENU / EXIT",
          container = HudPanelAlt,
          content = HudText,
          enabled = linked,
          modifier = Modifier.weight(1f),
          onClick = { onSendCmd(PhoneRemoteOpcode.TOGGLE_MENU, 0) },
        )
      }
    }

    // 4. Car Audio Routing & Action Camera Control
    HudCard(title = "4. AUDIO ROUTING & ACTION CAMERA CONTROL") {
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        val navSel = !state.hfpCallRoute
        ActionButton(
          label = if (navSel) "● ROUTE: NAV DUCK" else "ROUTE: NAV DUCK",
          container = if (navSel) Color(0xFF052E23) else HudPanelAlt,
          content = if (navSel) HudEmerald else HudMuted,
          border = if (navSel) HudEmerald else HudBorder,
          modifier = Modifier.weight(1f),
          onClick = { onHfpRouteSelected(false) },
        )
        val hfpSel = state.hfpCallRoute
        ActionButton(
          label = if (hfpSel) "● ROUTE: HFP CALL" else "ROUTE: HFP CALL",
          container = if (hfpSel) Color(0xFF2A1842) else HudPanelAlt,
          content = if (hfpSel) HudPurple else HudMuted,
          border = if (hfpSel) HudPurple else HudBorder,
          modifier = Modifier.weight(1f),
          onClick = { onHfpRouteSelected(true) },
        )
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        ActionButton(
          label = if (tel.camRecording) "■ STOP CAM REC" else "● CAM REC TOGGLE",
          container = if (tel.camRecording) Color(0xFF450A19) else Color(0xFF3B2604),
          content = if (tel.camRecording) HudRose else HudAmber,
          border = if (tel.camRecording) HudRose else HudAmber,
          enabled = linked,
          modifier = Modifier.weight(1f),
          onClick = { onSendCmd(PhoneRemoteOpcode.CAM_REC_TOGGLE, 0) },
        )
        ActionButton(
          label = "★ CAM HILIGHT",
          container = Color(0xFF083344),
          content = HudCyan,
          border = HudCyan,
          enabled = linked,
          modifier = Modifier.weight(0.9f),
          onClick = { onSendCmd(PhoneRemoteOpcode.CAM_HILIGHT, 0) },
        )
        ActionButton(
          label = "HUD AUDIO",
          container = HudPanelAlt,
          content = HudText,
          enabled = linked,
          modifier = Modifier.weight(0.75f),
          onClick = { onSendCmd(PhoneRemoteOpcode.CYCLE_AUDIO_MODE, 0) },
        )
      }
    }

    // 5. Co-Driver Cue & BLE Event Log
    HudCard(title = "5. CO-DRIVER CUE & BLE LOG (0xFF11)") {
      Box(
        modifier = Modifier
          .fillMaxWidth()
          .heightIn(min = 96.dp)
          .clip(RoundedCornerShape(8.dp))
          .background(Color(0xFF05080D))
          .border(1.dp, HudBorder, RoundedCornerShape(8.dp))
          .padding(10.dp),
      ) {
        Text(
          text = if (state.logs.isEmpty()) "No BLE events yet." else state.logs.take(16).joinToString("\n"),
          color = Color(0xFFA7F3D0),
          fontFamily = FontFamily.Monospace,
          fontSize = 11.5.sp,
          lineHeight = 16.sp,
        )
      }
    }
  }
}

@Composable
private fun HudCard(
  title: String,
  content: @Composable ColumnScope.() -> Unit,
) {
  Surface(
    shape = RoundedCornerShape(12.dp),
    color = HudPanel,
    border = BorderStroke(1.dp, HudBorder),
    modifier = Modifier.fillMaxWidth(),
  ) {
    Column(
      modifier = Modifier.padding(12.dp),
      verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
      Text(
        text = title,
        color = HudMuted,
        fontSize = 11.5.sp,
        fontWeight = FontWeight.Bold,
        letterSpacing = 0.8.sp,
      )
      content()
    }
  }
}

@Composable
private fun MetricBox(
  label: String,
  value: String,
  unit: String,
  accent: Color,
  modifier: Modifier = Modifier,
) {
  Surface(
    shape = RoundedCornerShape(10.dp),
    color = Color(0xFF0B1019),
    border = BorderStroke(1.dp, HudBorder),
    modifier = modifier,
  ) {
    Column(modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp)) {
      Text(text = label, color = HudMuted, fontSize = 10.5.sp, fontWeight = FontWeight.Bold)
      Text(
        text = value,
        color = accent,
        fontSize = 24.sp,
        fontWeight = FontWeight.ExtraBold,
        maxLines = 1,
      )
      Text(text = unit, color = HudMuted, fontSize = 11.sp, maxLines = 1)
    }
  }
}

@Composable
private fun StatusPill(
  text: String,
  accent: Color,
) {
  Surface(
    shape = RoundedCornerShape(999.dp),
    color = HudPanelAlt,
    border = BorderStroke(1.dp, accent.copy(alpha = 0.7f)),
  ) {
    Text(
      text = text,
      color = accent,
      fontSize = 11.sp,
      fontWeight = FontWeight.Bold,
      maxLines = 1,
      overflow = TextOverflow.Ellipsis,
      modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
    )
  }
}

@Composable
private fun ActionButton(
  label: String,
  container: Color,
  content: Color,
  modifier: Modifier = Modifier,
  border: Color = HudBorder,
  enabled: Boolean = true,
  onClick: () -> Unit,
) {
  OutlinedButton(
    onClick = onClick,
    enabled = enabled,
    shape = RoundedCornerShape(10.dp),
    border = BorderStroke(1.dp, if (enabled) border else HudBorder.copy(alpha = 0.45f)),
    colors = ButtonDefaults.outlinedButtonColors(
      containerColor = container,
      contentColor = content,
      disabledContainerColor = container.copy(alpha = 0.35f),
      disabledContentColor = content.copy(alpha = 0.4f),
    ),
    contentPadding = PaddingValues(horizontal = 10.dp, vertical = 10.dp),
    modifier = modifier.heightIn(min = 50.dp),
  ) {
    Text(
      text = label,
      fontWeight = FontWeight.Bold,
      fontSize = 12.5.sp,
      maxLines = 1,
      overflow = TextOverflow.Ellipsis,
    )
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
