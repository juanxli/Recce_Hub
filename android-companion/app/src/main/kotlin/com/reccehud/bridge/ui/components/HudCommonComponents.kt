package com.reccehud.bridge.ui.components

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.ui.theme.HudAmber
import com.reccehud.bridge.ui.theme.HudBg
import com.reccehud.bridge.ui.theme.HudBorder
import com.reccehud.bridge.ui.theme.HudCyan
import com.reccehud.bridge.ui.theme.HudEmerald
import com.reccehud.bridge.ui.theme.HudMuted
import com.reccehud.bridge.ui.theme.HudPanel
import com.reccehud.bridge.ui.theme.HudPanelAlt
import com.reccehud.bridge.ui.theme.HudText

@Composable
internal fun HudHeaderBar(state: HudBridgeUiState) {
  Row(
    modifier = Modifier
      .fillMaxWidth()
      .padding(bottom = 2.dp),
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
        BleLinkState.RECONNECTING -> "RECONNECTING..."
        BleLinkState.SCANNING -> "SCANNING BLE..."
        BleLinkState.DISCONNECTED -> "DISCONNECTED"
      },
      accent = when (state.linkState) {
        BleLinkState.LINKED -> HudEmerald
        BleLinkState.CONNECTING, BleLinkState.RECONNECTING, BleLinkState.SCANNING -> HudAmber
        BleLinkState.DISCONNECTED -> HudMuted
      },
    )
  }
}

@Composable
internal fun HudSegmentedTabBar(
  activeTab: Int,
  downloadedFilesCount: Int,
  onSelectTab: (Int) -> Unit,
) {
  Row(
    modifier = Modifier
      .fillMaxWidth()
      .clip(RoundedCornerShape(10.dp))
      .background(HudPanel)
      .border(1.dp, HudBorder, RoundedCornerShape(10.dp))
      .padding(4.dp),
    horizontalArrangement = Arrangement.spacedBy(4.dp),
  ) {
    val tabs = listOf(
      Triple("BRIDGE", activeTab == 0, 0.9f),
      Triple("TRACKS", activeTab == 1, 0.9f),
      Triple("GPS", activeTab == 2, 0.72f),
      Triple("DATA ($downloadedFilesCount)", activeTab == 3, 1.08f),
    )
    tabs.forEachIndexed { idx, (label, selected, w) ->
      Surface(
        shape = RoundedCornerShape(8.dp),
        color = if (selected) Color(0xFF0B2942) else Color.Transparent,
        border = if (selected) BorderStroke(1.dp, HudCyan) else null,
        modifier = Modifier
          .weight(w)
          .clickable { onSelectTab(idx) },
      ) {
        Box(
          contentAlignment = Alignment.Center,
          modifier = Modifier.padding(vertical = 8.dp, horizontal = 4.dp),
        ) {
          Text(
            text = label,
            color = if (selected) HudCyan else HudMuted,
            fontWeight = FontWeight.Bold,
            fontSize = 11.sp,
            letterSpacing = 0.4.sp,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
          )
        }
      }
    }
  }
}

@Composable
internal fun HudStatusBanners(
  state: HudBridgeUiState,
  onGrantPermissions: () -> Unit,
  onEnableBluetooth: () -> Unit,
) {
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

  // Reconnecting Range-Loss Banner
  if (state.linkState == BleLinkState.RECONNECTING) {
    Surface(
      shape = RoundedCornerShape(12.dp),
      color = Color(0xFF271B05),
      border = BorderStroke(1.dp, HudAmber),
      modifier = Modifier.fillMaxWidth(),
    ) {
      Text(
        text = "Connection lost (out of range). Auto-reconnecting to ${state.savedName.ifEmpty { "T4S3_HUD" }}...",
        color = Color(0xFFFDE68A),
        fontSize = 13.sp,
        fontWeight = FontWeight.SemiBold,
        modifier = Modifier.padding(12.dp),
      )
    }
  }
}

@Composable
internal fun HudCard(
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
internal fun MetricBox(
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
internal fun StatusPill(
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
internal fun ActionButton(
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
