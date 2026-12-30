package com.reccehud.bridge.ui.track

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.reccehud.bridge.tracks.DriverProfileUi
import com.reccehud.bridge.ui.theme.HudAmber
import com.reccehud.bridge.ui.theme.HudBorder
import com.reccehud.bridge.ui.theme.HudCyan
import com.reccehud.bridge.ui.theme.HudEmerald
import com.reccehud.bridge.ui.theme.HudMuted
import com.reccehud.bridge.ui.theme.HudPanel
import com.reccehud.bridge.ui.theme.HudPanelAlt
import com.reccehud.bridge.ui.theme.HudPurple
import com.reccehud.bridge.ui.theme.HudText
import java.util.Locale

@Composable
internal fun DriversStintPanel(
  linked: Boolean,
  activeDriverIdx: Int,
  drivers: List<DriverProfileUi>,
  onPushDrivers: () -> Unit,
  onPullDrivers: () -> Unit,
  onSaveDriverEdits: (name: String, tag: String, stintCount: Int) -> Unit,
  onHandToFriend: () -> Unit,
  onSelectDriver: (Int) -> Unit,
  modifier: Modifier = Modifier,
) {
  val activeDriver = drivers.getOrElse(activeDriverIdx) { drivers.first() }
  var editName by remember(activeDriverIdx, drivers) { mutableStateOf(activeDriver.name) }
  var editTag by remember(activeDriverIdx, drivers) { mutableStateOf(activeDriver.tag) }
  var editStint by remember(activeDriverIdx, drivers) { mutableIntStateOf(activeDriver.stintCount) }

  Column(
    modifier = modifier
      .fillMaxWidth()
      .verticalScroll(rememberScrollState()),
    verticalArrangement = Arrangement.spacedBy(8.dp),
  ) {
    Row(
      modifier = Modifier.fillMaxWidth(),
      horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
      Button(
        onClick = onPushDrivers,
        enabled = linked,
        colors = ButtonDefaults.buttonColors(containerColor = HudCyan, contentColor = Color(0xFF04121D)),
        shape = RoundedCornerShape(10.dp),
        modifier = Modifier.weight(1f),
      ) {
        Text("⬆ PUSH TO HUD", fontWeight = FontWeight.ExtraBold, fontSize = 12.sp)
      }
      OutlinedButton(
        onClick = onPullDrivers,
        enabled = linked,
        border = BorderStroke(1.dp, if (linked) HudEmerald else HudBorder),
        colors = ButtonDefaults.outlinedButtonColors(contentColor = HudEmerald),
        shape = RoundedCornerShape(10.dp),
        modifier = Modifier.weight(1f),
      ) {
        Text("⬇ PULL HUD", fontWeight = FontWeight.ExtraBold, fontSize = 12.sp)
      }
    }

    val rankedDrivers = drivers
      .mapIndexed { idx, d -> idx to d }
      .filter { it.second.bestLapSec > 0.1 }
      .sortedBy { it.second.bestLapSec }
    if (rankedDrivers.isNotEmpty()) {
      val p1Sec = rankedDrivers.first().second.bestLapSec
      Surface(
        shape = RoundedCornerShape(12.dp),
        color = HudPanel,
        border = BorderStroke(1.dp, HudPurple.copy(alpha = 0.7f)),
        modifier = Modifier.fillMaxWidth(),
      ) {
        Column(
          modifier = Modifier.padding(12.dp),
          verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
          Text(
            text = "TRACK DAY STANDINGS (TODAY)",
            color = HudPurple,
            fontSize = 11.5.sp,
            fontWeight = FontWeight.ExtraBold,
          )
          rankedDrivers.take(6).forEachIndexed { rankIdx, (dIdx, drv) ->
            val gapSec = drv.bestLapSec - p1Sec
            Row(
              modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(7.dp))
                .background(if (dIdx == activeDriverIdx) Color(0xFF1F1638) else Color(0xFF0B1019))
                .padding(horizontal = 8.dp, vertical = 5.dp),
              horizontalArrangement = Arrangement.SpaceBetween,
              verticalAlignment = Alignment.CenterVertically,
            ) {
              Row(
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                verticalAlignment = Alignment.CenterVertically,
              ) {
                Text(
                  text = "P${rankIdx + 1}",
                  color = if (rankIdx == 0) HudPurple else HudAmber,
                  fontWeight = FontWeight.ExtraBold,
                  fontFamily = FontFamily.Monospace,
                  fontSize = 12.sp,
                )
                Text(
                  text = "[${drv.tag}] ${drv.name}",
                  color = HudText,
                  fontWeight = FontWeight.Bold,
                  fontSize = 12.sp,
                )
              }
              Text(
                text = if (rankIdx == 0) formatLapTime(drv.bestLapSec)
                else "${formatLapTime(drv.bestLapSec)} (+${String.format(Locale.US, "%.2fs", gapSec)})",
                color = if (rankIdx == 0) HudEmerald else HudMuted,
                fontFamily = FontFamily.Monospace,
                fontWeight = FontWeight.Bold,
                fontSize = 11.5.sp,
              )
            }
          }
        }
      }
    }

    Surface(
      shape = RoundedCornerShape(12.dp),
      color = HudPanel,
      border = BorderStroke(1.dp, HudAmber.copy(alpha = 0.7f)),
      modifier = Modifier.fillMaxWidth(),
    ) {
      Column(
        modifier = Modifier.padding(12.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        Text(
          text = "EDIT ACTIVE DRIVER (SLOT D${activeDriverIdx + 1})",
          color = HudAmber,
          fontSize = 11.5.sp,
          fontWeight = FontWeight.ExtraBold,
        )
        Row(
          modifier = Modifier.fillMaxWidth(),
          horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
          OutlinedTextField(
            value = editName,
            onValueChange = { editName = it.take(15).uppercase(Locale.US) },
            label = { Text("Name", color = HudMuted, fontSize = 11.sp) },
            singleLine = true,
            colors = OutlinedTextFieldDefaults.colors(
              focusedBorderColor = HudAmber,
              unfocusedBorderColor = HudBorder,
              focusedTextColor = HudText,
              unfocusedTextColor = HudText,
            ),
            modifier = Modifier.weight(1.7f),
          )
          OutlinedTextField(
            value = editTag,
            onValueChange = { editTag = it.take(3).uppercase(Locale.US) },
            label = { Text("Tag", color = HudMuted, fontSize = 11.sp) },
            singleLine = true,
            colors = OutlinedTextFieldDefaults.colors(
              focusedBorderColor = HudAmber,
              unfocusedBorderColor = HudBorder,
              focusedTextColor = HudText,
              unfocusedTextColor = HudText,
            ),
            modifier = Modifier.weight(0.9f),
          )
        }
        Row(
          modifier = Modifier.fillMaxWidth(),
          horizontalArrangement = Arrangement.spacedBy(8.dp),
          verticalAlignment = Alignment.CenterVertically,
        ) {
          Text("STINT #", color = HudMuted, fontSize = 12.sp, fontWeight = FontWeight.Bold)
          OutlinedButton(
            onClick = { if (editStint > 1) editStint -= 1 },
            shape = RoundedCornerShape(8.dp),
            border = BorderStroke(1.dp, HudBorder),
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 4.dp),
          ) { Text("-", color = HudText, fontWeight = FontWeight.Bold) }
          Text(
            text = "$editStint",
            color = HudText,
            fontSize = 16.sp,
            fontWeight = FontWeight.ExtraBold,
          )
          OutlinedButton(
            onClick = { editStint += 1 },
            shape = RoundedCornerShape(8.dp),
            border = BorderStroke(1.dp, HudBorder),
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 4.dp),
          ) { Text("+", color = HudText, fontWeight = FontWeight.Bold) }
          Spacer(Modifier.weight(1f))
          Button(
            onClick = { onSaveDriverEdits(editName, editTag, editStint) },
            colors = ButtonDefaults.buttonColors(containerColor = HudEmerald, contentColor = Color(0xFF05130E)),
            shape = RoundedCornerShape(8.dp),
          ) {
            Text(if (linked) "SAVE & SYNC" else "SAVE", fontWeight = FontWeight.ExtraBold, fontSize = 12.sp)
          }
        }
        Button(
          onClick = onHandToFriend,
          enabled = linked,
          colors = ButtonDefaults.buttonColors(
            containerColor = Color(0xFF422006),
            contentColor = HudAmber,
            disabledContainerColor = HudPanelAlt,
            disabledContentColor = HudMuted,
          ),
          border = BorderStroke(1.dp, if (linked) HudAmber else HudBorder),
          shape = RoundedCornerShape(9.dp),
          modifier = Modifier.fillMaxWidth(),
        ) {
          Text(
            text = "HAND TO FRIEND · LOCK [${activeDriver.tag}]",
            fontWeight = FontWeight.ExtraBold,
            fontSize = 12.sp,
          )
        }
      }
    }

    drivers.forEachIndexed { idx, drv ->
      val sel = idx == activeDriverIdx
      Surface(
        shape = RoundedCornerShape(10.dp),
        color = if (sel) Color(0xFF2E1E05) else HudPanel,
        border = BorderStroke(1.dp, if (sel) HudAmber else HudBorder),
        modifier = Modifier
          .fillMaxWidth()
          .clickable { onSelectDriver(idx) },
      ) {
        Row(
          modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp),
          horizontalArrangement = Arrangement.SpaceBetween,
          verticalAlignment = Alignment.CenterVertically,
        ) {
          Row(
            horizontalArrangement = Arrangement.spacedBy(10.dp),
            verticalAlignment = Alignment.CenterVertically,
            modifier = Modifier.weight(1f),
          ) {
            Surface(
              shape = RoundedCornerShape(6.dp),
              color = if (sel) HudAmber else HudPanelAlt,
            ) {
              Text(
                text = drv.tag,
                color = if (sel) Color(0xFF140D02) else HudCyan,
                fontWeight = FontWeight.ExtraBold,
                fontSize = 12.sp,
                fontFamily = FontFamily.Monospace,
                modifier = Modifier.padding(horizontal = 8.dp, vertical = 4.dp),
              )
            }
            Column {
              Text(
                text = drv.name,
                color = HudText,
                fontWeight = FontWeight.Bold,
                fontSize = 13.5.sp,
              )
              Text(
                text = "Stint ${drv.stintCount} · ${drv.validLaps} laps",
                color = HudMuted,
                fontSize = 11.sp,
              )
            }
          }
          Text(
            text = if (drv.bestLapSec > 0.1) formatLapTime(drv.bestLapSec) else "--:--.--",
            color = if (drv.bestLapSec > 0.1) HudEmerald else HudMuted,
            fontFamily = FontFamily.Monospace,
            fontWeight = FontWeight.Bold,
            fontSize = 12.5.sp,
          )
        }
      }
    }
  }
}
