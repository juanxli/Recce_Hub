package com.reccehud.bridge.ui.track

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.reccehud.bridge.tracks.TrackDefinition
import com.reccehud.bridge.tracks.TrackRepository
import com.reccehud.bridge.ui.theme.HudAmber
import com.reccehud.bridge.ui.theme.HudBorder
import com.reccehud.bridge.ui.theme.HudCyan
import com.reccehud.bridge.ui.theme.HudEmerald
import com.reccehud.bridge.ui.theme.HudMuted
import com.reccehud.bridge.ui.theme.HudPanel
import com.reccehud.bridge.ui.theme.HudPanelAlt
import com.reccehud.bridge.ui.theme.HudRose
import com.reccehud.bridge.ui.theme.HudText
import java.util.Locale

@Composable
internal fun TrackGateEditorPanel(
  trk: TrackDefinition,
  linked: Boolean,
  reverseDir: Boolean,
  selectedGateKey: String,
  onSelectGateKey: (String) -> Unit,
  onUpdateGateHeading: (key: String, newHeading: Double) -> Unit,
  onAutoAlignGate: (key: String, shownLabel: String) -> Unit,
  onUpdateGateHalfWidth: (key: String, newHalfW: Double) -> Unit,
  onUploadStartFinishGate: () -> Unit,
  onUpdateTrackWidth: (Double) -> Unit,
  onUpdatePitWidth: (Double) -> Unit,
  onUpdatePitSpeed: (Int) -> Unit,
) {
  // Gate List & Rotation Card
  Surface(
    shape = RoundedCornerShape(12.dp),
    color = HudPanel,
    border = BorderStroke(1.dp, HudBorder),
    modifier = Modifier.fillMaxWidth(),
  ) {
    Column(
      modifier = Modifier.padding(10.dp),
      verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
      Text(
        text = if (trk.isStage) "STAGE GATES & ROTATION (TAP GATE TO ROTATE)" else "CIRCUIT GATES & ROTATION (TAP GATE TO ROTATE)",
        color = HudMuted,
        fontSize = 11.sp,
        fontWeight = FontWeight.Bold,
      )
      trk.sf?.let { g ->
        GateRow(
          label = if (trk.fin != null || trk.isStage) "START" else "S/F",
          g = g,
          accent = HudEmerald,
          selected = selectedGateKey == "SF",
          onClick = { onSelectGateKey("SF") },
        )
      }
      val secs = if (reverseDir) trk.sectors.reversed() else trk.sectors
      secs.forEachIndexed { i, g ->
        val origKey = if (reverseDir) "S${trk.sectors.size - i}" else "S${i + 1}"
        GateRow(
          label = "S${i + 1}",
          g = g,
          accent = if (i == 1) HudAmber else HudCyan,
          selected = selectedGateKey == origKey,
          onClick = { onSelectGateKey(origKey) },
        )
      }
      trk.fin?.let { g ->
        GateRow(
          label = "FIN",
          g = g,
          accent = HudRose,
          selected = selectedGateKey == "FIN",
          onClick = { onSelectGateKey("FIN") },
        )
      }
      trk.pitIn?.let { g ->
        GateRow(
          label = "PIT IN",
          g = g,
          accent = HudAmber,
          selected = selectedGateKey == "PIT_IN",
          onClick = { onSelectGateKey("PIT_IN") },
        )
      }
      trk.pitOut?.let { g ->
        GateRow(
          label = "PIT OUT",
          g = g,
          accent = HudEmerald,
          selected = selectedGateKey == "PIT_OUT",
          onClick = { onSelectGateKey("PIT_OUT") },
        )
      }
      val selGate = getGateByKey(trk, selectedGateKey)
      if (selGate != null) {
        val shownGateLbl = if (selectedGateKey == "SF" && (trk.fin != null || trk.isStage)) "START" else selectedGateKey
        Column(
          modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(8.dp))
            .background(Color(0xFF0B1019))
            .border(1.dp, HudCyan.copy(alpha = 0.45f), RoundedCornerShape(8.dp))
            .padding(horizontal = 10.dp, vertical = 8.dp),
          verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
          Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
          ) {
            Text(
              text = "ROTATE $shownGateLbl GATE",
              color = HudCyan,
              fontSize = 11.sp,
              fontWeight = FontWeight.ExtraBold,
            )
            Text(
              text = "${Math.round(TrackRepository.normalizeHeadingDeg(selGate.heading))}°",
              color = HudText,
              fontFamily = FontFamily.Monospace,
              fontSize = 12.sp,
              fontWeight = FontWeight.ExtraBold,
            )
          }
          Slider(
            value = TrackRepository.normalizeHeadingDeg(selGate.heading).toFloat().coerceIn(0f, 359f),
            onValueChange = { deg -> onUpdateGateHeading(selectedGateKey, deg.toDouble()) },
            valueRange = 0f..359f,
            colors = SliderDefaults.colors(
              thumbColor = HudCyan,
              activeTrackColor = HudCyan,
              inactiveTrackColor = HudBorder,
            ),
          )
          Row(
            modifier = Modifier
              .fillMaxWidth()
              .horizontalScroll(rememberScrollState()),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
          ) {
            listOf(-15.0 to "-15°", -5.0 to "-5°", 5.0 to "+5°", 15.0 to "+15°", 180.0 to "180°").forEach { (delta, lbl) ->
              SmallChip(
                text = lbl,
                bg = HudPanelAlt,
                fg = HudText,
                onClick = { onUpdateGateHeading(selectedGateKey, selGate.heading + delta) },
              )
            }
            SmallChip(
              text = "AUTO ALIGN",
              bg = Color(0xFF082F49),
              fg = HudCyan,
              onClick = { onAutoAlignGate(selectedGateKey, shownGateLbl) },
            )
          }
          Row(
            modifier = Modifier.fillMaxWidth().padding(top = 4.dp),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
          ) {
            Text(
              text = "GATE HALF-WIDTH",
              color = HudAmber,
              fontSize = 11.sp,
              fontWeight = FontWeight.ExtraBold,
            )
            Text(
              text = String.format(Locale.US, "%.1f m (total %.1f m)", selGate.halfWidthM, selGate.halfWidthM * 2.0),
              color = HudText,
              fontFamily = FontFamily.Monospace,
              fontSize = 11.5.sp,
              fontWeight = FontWeight.Bold,
            )
          }
          Slider(
            value = selGate.halfWidthM.toFloat().coerceIn(3f, 30f),
            onValueChange = { hw -> onUpdateGateHalfWidth(selectedGateKey, hw.toDouble()) },
            valueRange = 3f..30f,
            colors = SliderDefaults.colors(
              thumbColor = HudAmber,
              activeTrackColor = HudAmber,
              inactiveTrackColor = HudBorder,
            ),
          )
          if (selectedGateKey == "SF" || selectedGateKey == "FIN") {
            Button(
              onClick = onUploadStartFinishGate,
              enabled = linked,
              colors = ButtonDefaults.buttonColors(
                containerColor = Color(0xFF052E23),
                contentColor = HudEmerald,
                disabledContainerColor = HudPanelAlt,
                disabledContentColor = HudMuted,
              ),
              border = BorderStroke(1.dp, if (linked) HudEmerald else HudBorder),
              shape = RoundedCornerShape(8.dp),
              contentPadding = PaddingValues(horizontal = 12.dp, vertical = 6.dp),
              modifier = Modifier.fillMaxWidth().padding(top = 4.dp),
            ) {
              Text(
                text = if (trk.isStage && trk.fin != null) {
                  "⬆ UPLOAD START & FINISH TO HUD"
                } else {
                  "⬆ UPLOAD START/FINISH LINE TO HUD"
                },
                fontSize = 11.5.sp,
                fontWeight = FontWeight.ExtraBold,
              )
            }
          }
        }
      }
      if (trk.sf == null && trk.sectors.isEmpty() && trk.fin == null) {
        Text(
          text = "Tap DROP S/F (or DROP START + DROP FIN) above, then tap anywhere on the map.",
          color = HudAmber,
          fontSize = 12.sp,
        )
      }
    }
  }

  // Track Edge & Pit Lane Width Settings Card
  Surface(
    shape = RoundedCornerShape(12.dp),
    color = HudPanel,
    border = BorderStroke(1.dp, HudBorder),
    modifier = Modifier.fillMaxWidth(),
  ) {
    Column(
      modifier = Modifier.padding(10.dp),
      verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
      Text(
        text = "TRACK EDGE & PIT LANE WIDTH SETTINGS",
        color = HudMuted,
        fontSize = 11.sp,
        fontWeight = FontWeight.Bold,
      )
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
      ) {
        Text("Track Road Width", color = HudText, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
        Text(
          String.format(Locale.US, "%.1f m (wL/wR %.1fm)", trk.widthM, trk.widthM * 0.5),
          color = HudCyan,
          fontFamily = FontFamily.Monospace,
          fontSize = 12.sp,
          fontWeight = FontWeight.Bold,
        )
      }
      Slider(
        value = trk.widthM.toFloat().coerceIn(6f, 24f),
        onValueChange = { w -> onUpdateTrackWidth(w.toDouble()) },
        valueRange = 6f..24f,
        colors = SliderDefaults.colors(thumbColor = HudCyan, activeTrackColor = HudCyan, inactiveTrackColor = HudBorder),
      )
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
      ) {
        Text("Pit Lane Width", color = HudText, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
        Text(
          String.format(Locale.US, "%.1f m · %d kph", trk.pitWidthM, trk.pitSpeedKph),
          color = HudAmber,
          fontFamily = FontFamily.Monospace,
          fontSize = 12.sp,
          fontWeight = FontWeight.Bold,
        )
      }
      Slider(
        value = trk.pitWidthM.toFloat().coerceIn(3f, 24f),
        onValueChange = { pw -> onUpdatePitWidth(pw.toDouble()) },
        valueRange = 3f..24f,
        colors = SliderDefaults.colors(thumbColor = HudAmber, activeTrackColor = HudAmber, inactiveTrackColor = HudBorder),
      )
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically,
      ) {
        Text("Pit Speed:", color = HudMuted, fontSize = 11.sp, fontWeight = FontWeight.Bold)
        listOf(30, 40, 50, 60, 80).forEach { spd ->
          val selSpd = trk.pitSpeedKph == spd
          SmallChip(
            text = "$spd kph",
            bg = if (selSpd) Color(0xFF3B2604) else HudPanelAlt,
            fg = if (selSpd) HudAmber else HudText,
            onClick = { onUpdatePitSpeed(spd) },
          )
        }
      }
    }
  }
}
