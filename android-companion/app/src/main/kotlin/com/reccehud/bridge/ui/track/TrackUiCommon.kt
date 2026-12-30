package com.reccehud.bridge.ui.track

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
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
import com.reccehud.bridge.tracks.TrackGatePoint
import com.reccehud.bridge.tracks.TrackRepository
import com.reccehud.bridge.ui.theme.HudCyan
import com.reccehud.bridge.ui.theme.HudText
import java.util.Locale

@Composable
internal fun SmallChip(text: String, bg: Color, fg: Color, onClick: () -> Unit) {
  Surface(
    shape = RoundedCornerShape(8.dp),
    color = bg,
    border = BorderStroke(1.dp, fg.copy(alpha = 0.75f)),
    modifier = Modifier.clickable { onClick() },
  ) {
    Text(
      text = text,
      color = fg,
      fontSize = 11.sp,
      fontWeight = FontWeight.ExtraBold,
      maxLines = 1,
      modifier = Modifier.padding(horizontal = 10.dp, vertical = 7.dp),
    )
  }
}

@Composable
internal fun GateRow(
  label: String,
  g: TrackGatePoint,
  accent: Color,
  selected: Boolean = false,
  onClick: () -> Unit = {},
) {
  Row(
    modifier = Modifier
      .fillMaxWidth()
      .clip(RoundedCornerShape(8.dp))
      .background(if (selected) Color(0xFF0E1B2E) else Color(0xFF0B1019))
      .border(
        width = if (selected) 1.5.dp else 1.dp,
        color = if (selected) HudCyan else Color.Transparent,
        shape = RoundedCornerShape(8.dp),
      )
      .clickable { onClick() }
      .padding(horizontal = 10.dp, vertical = 7.dp),
    horizontalArrangement = Arrangement.SpaceBetween,
    verticalAlignment = Alignment.CenterVertically,
  ) {
    Row(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalAlignment = Alignment.CenterVertically) {
      Text(text = label, color = accent, fontWeight = FontWeight.ExtraBold, fontSize = 12.sp)
      Text(
        text = String.format(Locale.US, "%.5f, %.5f (%.0f°)", g.lat, g.lon, g.heading),
        color = HudText,
        fontFamily = FontFamily.Monospace,
        fontSize = 11.sp,
      )
    }
    if (g.targetSec > 0.1) {
      Text(
        text = String.format(Locale.US, "%.1fs", g.targetSec),
        color = accent,
        fontFamily = FontFamily.Monospace,
        fontWeight = FontWeight.Bold,
        fontSize = 11.5.sp,
      )
    }
  }
}

internal fun formatLapTime(sec: Double): String {
  if (sec <= 0.0) return "--:--.--"
  val totalMs = Math.round(sec * 100.0)
  val mins = totalMs / 6000
  val rem = (totalMs % 6000) / 100.0
  return if (mins > 0) {
    String.format(Locale.US, "%d:%05.2f", mins, rem)
  } else {
    String.format(Locale.US, "%.2fs", rem)
  }
}

internal fun getGateByKey(trk: TrackDefinition, key: String): TrackGatePoint? = when (key) {
  "SF" -> trk.sf
  "S1" -> trk.sectors.getOrNull(0)
  "S2" -> trk.sectors.getOrNull(1)
  "S3" -> trk.sectors.getOrNull(2)
  "FIN" -> trk.fin
  "PIT_IN" -> trk.pitIn
  "PIT_OUT" -> trk.pitOut
  else -> null
}

internal fun computeAutoGateHeading(trk: TrackDefinition, key: String): Double {
  val gate = getGateByKey(trk, key) ?: return 0.0
  val isPitGate = (key == "PIT_IN" || key == "PIT_OUT")
  val poly = if (isPitGate && trk.pitPath.size >= 2) trk.pitPath else trk.path
  if (poly.size >= 2) {
    var bestIdx = 0
    var bestDist = Double.MAX_VALUE
    poly.forEachIndexed { idx, (lat, lon) ->
      val d = TrackRepository.haversineMeters(gate.lat, gate.lon, lat, lon)
      if (d < bestDist) {
        bestDist = d
        bestIdx = idx
      }
    }
    val isLoop = !isPitGate && !trk.isStage && trk.fin == null && poly.size >= 3
    val p1: Pair<Double, Double>
    val p2: Pair<Double, Double>
    if (bestIdx < poly.lastIndex) {
      p1 = poly[bestIdx]
      p2 = poly[bestIdx + 1]
    } else if (isLoop) {
      p1 = poly[bestIdx]
      p2 = poly[0]
    } else {
      p1 = poly[bestIdx - 1]
      p2 = poly[bestIdx]
    }
    return TrackRepository.computeBearingDeg(p1.first, p1.second, p2.first, p2.second)
  }
  val ordered = buildList {
    trk.sf?.let { add("SF" to it) }
    trk.sectors.forEachIndexed { i, s -> add("S${i + 1}" to s) }
    trk.fin?.let { add("FIN" to it) }
  }
  val pos = ordered.indexOfFirst { it.first == key }
  if (pos >= 0 && ordered.size >= 2) {
    val from: TrackGatePoint
    val to: TrackGatePoint
    if (pos < ordered.lastIndex) {
      from = ordered[pos].second
      to = ordered[pos + 1].second
    } else {
      from = ordered[pos - 1].second
      to = ordered[pos].second
    }
    return TrackRepository.computeBearingDeg(from.lat, from.lon, to.lat, to.lon)
  }
  return gate.heading
}
