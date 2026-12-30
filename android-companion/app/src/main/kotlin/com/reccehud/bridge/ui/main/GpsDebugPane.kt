package com.reccehud.bridge.ui.main

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.protocol.GnssSatBarInfo
import com.reccehud.bridge.ui.components.ActionButton
import com.reccehud.bridge.ui.components.HudCard
import com.reccehud.bridge.ui.components.StatusPill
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
import java.util.Locale
import kotlin.math.max

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun GpsDebugPane(
  state: HudBridgeUiState,
  onCycleRate: () -> Unit,
  onResetJitter: () -> Unit,
  modifier: Modifier = Modifier,
) {
  val g = state.gnssDebug
  val t = state.telemetry
  val linked = state.linkState == BleLinkState.LINKED
  var subTab by rememberSaveable { mutableIntStateOf(0) } // 0 = SATS C/N0, 1 = HDOP / JITTER

  val fixLabel = when {
    !g.ubloxOnline && g.receivedAtMs == 0L -> "WAIT G1"
    !g.ubloxOnline -> "GNSS OFF"
    g.fixType == 4 -> "3D + DR"
    g.fixType == 3 -> "3D FIX"
    g.fixType == 2 -> "2D FIX"
    else -> "NO FIX"
  }
  val fixColor = when {
    g.gpsFixOk || g.fixType >= 3 -> HudEmerald
    g.rawFixOk || g.fixType == 2 -> HudAmber
    else -> HudRose
  }
  val rateLabel = when {
    g.drag25Mode -> "25Hz DRAG"
    g.rateMode == 2 -> "18Hz LOCK"
    g.rateMode == 1 -> "10Hz LOCK"
    else -> if (g.driveMode18Hz) "AUTO 18Hz" else "AUTO 10Hz"
  }

  Column(
    modifier = modifier
      .verticalScroll(rememberScrollState()),
    verticalArrangement = Arrangement.spacedBy(10.dp),
  ) {
    HudCard("RAW GNSS STATUS & CONTROLS") {
      FlowRow(
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
      ) {
        StatusPill(text = fixLabel, accent = fixColor)
        StatusPill(text = String.format(Locale.US, "%.1f Hz", g.pvtHz), accent = HudCyan)
        StatusPill(text = rateLabel, accent = if (g.drag25Mode) HudAmber else HudPurple)
        StatusPill(text = "${g.uartBaud} bps", accent = HudMuted)
        if (g.utcValid) StatusPill(text = "UTC OK", accent = HudEmerald)
        if (g.friendsLocked) StatusPill(text = "FRIENDS LOCKED", accent = HudAmber)
      }

      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        ActionButton(
          label = "CYCLE GNSS RATE",
          container = Color(0xFF082F49),
          content = HudCyan,
          border = HudCyan,
          enabled = linked,
          modifier = Modifier.weight(1f),
          onClick = onCycleRate,
        )
        ActionButton(
          label = "RESET JITTER",
          container = Color(0xFF31102F),
          content = HudPurple,
          border = HudPurple,
          enabled = linked || state.gnssJitterPts.isNotEmpty(),
          modifier = Modifier.weight(1f),
          onClick = onResetJitter,
        )
      }
    }

    HudCard("POSITION, VELOCITY & CONSTELLATIONS") {
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        GpsCell("LATITUDE", String.format(Locale.US, "%.6f°", t.gpsLat), HudText, Modifier.weight(1f))
        GpsCell("LONGITUDE", String.format(Locale.US, "%.6f°", t.gpsLon), HudText, Modifier.weight(1f))
      }
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        GpsCell("SPEED / SACC", String.format(Locale.US, "%.1f (±%.2f)", t.speedKph, g.sAccKph), HudCyan, Modifier.weight(1f))
        GpsCell("ALT / HDG", String.format(Locale.US, "%.1fm · %.0f°", g.altM, g.headingDeg), HudText, Modifier.weight(1f))
      }
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
      ) {
        GpsCell("NED VEL (m/s)", String.format(Locale.US, "%.1f / %.1f / %.1f", g.velN, g.velE, g.velD), HudMuted, Modifier.weight(1.2f))
        GpsCell("PKTS PVT/SAT", "${g.pvtCount} / ${g.navSatCount}", HudMuted, Modifier.weight(0.9f))
      }
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
      ) {
        GpsCell("GPS", "${g.gpsUsed}/${g.gpsTrk}", HudEmerald, Modifier.weight(1f))
        GpsCell("GAL", "${g.galUsed}/${g.galTrk}", HudCyan, Modifier.weight(1f))
        GpsCell("BDS", "${g.bdsUsed}/${g.bdsTrk}", HudAmber, Modifier.weight(1f))
        GpsCell("GLO", "${g.gloUsed}/${g.gloTrk}", HudPurple, Modifier.weight(1f))
      }
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
      ) {
        GpsCell("HDOP", String.format(Locale.US, "%.2f", g.hdop), if (g.hdop <= 1.5f) HudEmerald else HudAmber, Modifier.weight(1f))
        GpsCell("PDOP", String.format(Locale.US, "%.2f", g.pdop), HudText, Modifier.weight(1f))
        GpsCell("hAcc / vAcc", String.format(Locale.US, "%.2f / %.2f m", g.hAccM, g.vAccM), HudCyan, Modifier.weight(1.3f))
        GpsCell("C/N0 · IMU", "${g.cnoMax}/${g.cnoAvg} · ${String.format(Locale.US, "%.2fg", g.imuDynG)}", HudText, Modifier.weight(1.3f))
      }
    }

    // Sub-tab switcher: SATS C/N0 | HDOP / JITTER
    Row(
      modifier = Modifier
        .fillMaxWidth()
        .clip(RoundedCornerShape(10.dp))
        .background(HudPanel)
        .padding(4.dp),
      horizontalArrangement = Arrangement.spacedBy(4.dp),
    ) {
      listOf("SATS C/N0 (${g.satsUsed}/${g.satsTracked})", "HDOP / JITTER").forEachIndexed { idx, label ->
        val selected = subTab == idx
        Surface(
          shape = RoundedCornerShape(8.dp),
          color = if (selected) Color(0xFF0E2A42) else Color.Transparent,
          border = if (selected) BorderStroke(1.dp, HudCyan) else null,
          modifier = Modifier
            .weight(1f)
            .clip(RoundedCornerShape(8.dp))
            .clickable { subTab = idx },
        ) {
          Box(
            modifier = Modifier.padding(vertical = 8.dp),
            contentAlignment = Alignment.Center,
          ) {
            Text(
              text = label,
              color = if (selected) HudCyan else HudMuted,
              fontSize = 11.5.sp,
              fontWeight = FontWeight.Bold,
              maxLines = 1,
              overflow = TextOverflow.Ellipsis,
            )
          }
        }
      }
    }

    if (subTab == 0) {
      HudCard("SATELLITE SIGNAL STRENGTH (C/N0 dBHz)") {
        if (g.bars.isEmpty()) {
          Text(
            text = if (linked) "Waiting for 2 Hz GNSS debug stream (G1)..." else "Connect to T4S3_HUD to view live satellite C/N0 bars.",
            color = HudMuted,
            fontSize = 12.sp,
          )
        } else {
          SatCnoBarChart(
            bars = g.bars,
            modifier = Modifier
              .fillMaxWidth()
              .height(170.dp),
          )
          FlowRow(
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
          ) {
            g.bars.forEach { bar ->
              val col = gnssColor(bar.gnssId)
              Surface(
                shape = RoundedCornerShape(6.dp),
                color = if (bar.used) Color(0xFF0E1B2A) else HudPanelAlt,
                border = BorderStroke(1.dp, if (bar.used) col else HudBorder),
              ) {
                Text(
                  text = "${gnssPrefix(bar.gnssId)}${bar.svId} ${bar.cno}dB ${bar.elev}°",
                  color = if (bar.used) col else HudMuted,
                  fontSize = 10.sp,
                  fontFamily = FontFamily.Monospace,
                  modifier = Modifier.padding(horizontal = 6.dp, vertical = 3.dp),
                )
              }
            }
          }
        }
      }
    } else {
      HudCard("STATIC POSITION JITTER RADAR & HDOP TREND") {
        Row(
          modifier = Modifier.fillMaxWidth(),
          horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
          GpsCell("CEP50", String.format(Locale.US, "%.2f m", g.cep50M), HudEmerald, Modifier.weight(1f))
          GpsCell("R95", String.format(Locale.US, "%.2f m", g.r95M), HudCyan, Modifier.weight(1f))
          GpsCell("SAMPLES", "${state.gnssJitterPts.size}", HudMuted, Modifier.weight(1f))
        }
        JitterRadarCanvas(
          points = state.gnssJitterPts,
          cep50M = g.cep50M,
          r95M = g.r95M,
          modifier = Modifier
            .fillMaxWidth()
            .height(210.dp),
        )
        Text(
          text = "HDOP TREND (LAST ${state.hdopHistory.size} SAMPLES)",
          color = HudMuted,
          fontSize = 10.sp,
          fontWeight = FontWeight.Bold,
        )
        HdopSparkline(
          history = state.hdopHistory,
          modifier = Modifier
            .fillMaxWidth()
            .height(78.dp),
        )
      }
    }

    Spacer(Modifier.height(6.dp))
  }
}

@Composable
private fun GpsCell(
  label: String,
  value: String,
  accent: Color,
  modifier: Modifier = Modifier,
) {
  Surface(
    shape = RoundedCornerShape(8.dp),
    color = Color(0xFF0B1019),
    border = BorderStroke(1.dp, HudBorder),
    modifier = modifier,
  ) {
    Column(modifier = Modifier.padding(horizontal = 8.dp, vertical = 6.dp)) {
      Text(
        text = label,
        color = HudMuted,
        fontSize = 9.5.sp,
        fontWeight = FontWeight.Bold,
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
      )
      Text(
        text = value,
        color = accent,
        fontSize = 12.5.sp,
        fontFamily = FontFamily.Monospace,
        fontWeight = FontWeight.Bold,
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
      )
    }
  }
}

@Composable
private fun SatCnoBarChart(
  bars: List<GnssSatBarInfo>,
  modifier: Modifier = Modifier,
) {
  Canvas(
    modifier = modifier
      .clip(RoundedCornerShape(10.dp))
      .background(HudBg)
      .padding(8.dp),
  ) {
    val w = size.width
    val h = size.height
    val maxCno = 55f
    listOf(20f, 35f, 50f).forEach { lvl ->
      val y = h - (lvl / maxCno) * h
      drawLine(
        color = if (lvl == 35f) HudEmerald.copy(alpha = 0.28f) else HudBorder,
        start = Offset(0f, y),
        end = Offset(w, y),
        strokeWidth = 1.5f,
      )
    }
    val count = bars.size.coerceAtLeast(1)
    val slot = w / count
    val barW = (slot * 0.72f).coerceAtLeast(6f)
    bars.forEachIndexed { idx, bar ->
      val x = idx * slot + (slot - barW) / 2f
      val frac = (bar.cno / maxCno).coerceIn(0.03f, 1f)
      val bh = frac * h
      val baseCol = gnssColor(bar.gnssId)
      val col = if (bar.used) baseCol else baseCol.copy(alpha = 0.35f)
      drawRoundRect(
        color = col,
        topLeft = Offset(x, h - bh),
        size = Size(barW, bh),
        cornerRadius = CornerRadius(4f, 4f),
      )
    }
  }
}

@Composable
private fun JitterRadarCanvas(
  points: List<Pair<Float, Float>>,
  cep50M: Float,
  r95M: Float,
  modifier: Modifier = Modifier,
) {
  Canvas(
    modifier = modifier
      .clip(RoundedCornerShape(10.dp))
      .background(HudBg)
      .padding(8.dp),
  ) {
    val cx = size.width / 2f
    val cy = size.height / 2f
    val radiusPx = (minOf(size.width, size.height) / 2f) * 0.9f
    var maxPt = max(2.5f, r95M * 1.35f)
    points.forEach { (e, n) ->
      val d = kotlin.math.hypot(e.toDouble(), n.toDouble()).toFloat()
      if (d > maxPt) maxPt = d * 1.15f
    }

    listOf(0.33f, 0.66f, 1.0f).forEach { frac ->
      drawCircle(
        color = HudBorder,
        radius = radiusPx * frac,
        center = Offset(cx, cy),
        style = Stroke(width = 1.5f),
      )
    }
    drawLine(HudBorder, Offset(cx - radiusPx, cy), Offset(cx + radiusPx, cy), strokeWidth = 1.5f)
    drawLine(HudBorder, Offset(cx, cy - radiusPx), Offset(cx, cy + radiusPx), strokeWidth = 1.5f)

    if (cep50M > 0f) {
      drawCircle(
        color = HudEmerald.copy(alpha = 0.55f),
        radius = (cep50M / maxPt).coerceIn(0f, 1f) * radiusPx,
        center = Offset(cx, cy),
        style = Stroke(width = 2f),
      )
    }
    if (r95M > 0f) {
      drawCircle(
        color = HudCyan.copy(alpha = 0.45f),
        radius = (r95M / maxPt).coerceIn(0f, 1f) * radiusPx,
        center = Offset(cx, cy),
        style = Stroke(width = 2f),
      )
    }

    if (points.size > 1) {
      val path = Path()
      points.forEachIndexed { idx, (e, n) ->
        val px = cx + (e / maxPt) * radiusPx
        val py = cy - (n / maxPt) * radiusPx
        if (idx == 0) path.moveTo(px, py) else path.lineTo(px, py)
        drawCircle(
          color = HudAmber.copy(alpha = 0.45f),
          radius = 3.5f,
          center = Offset(px, py),
        )
      }
      drawPath(path, color = HudAmber.copy(alpha = 0.35f), style = Stroke(width = 1.5f))
    }
    points.lastOrNull()?.let { (e, n) ->
      val px = cx + (e / maxPt) * radiusPx
      val py = cy - (n / maxPt) * radiusPx
      drawCircle(color = HudCyan, radius = 6.5f, center = Offset(px, py))
    }
  }
}

@Composable
private fun HdopSparkline(
  history: List<Float>,
  modifier: Modifier = Modifier,
) {
  Canvas(
    modifier = modifier
      .clip(RoundedCornerShape(8.dp))
      .background(HudBg)
      .padding(6.dp),
  ) {
    val maxDop = max(4.0f, (history.maxOrNull() ?: 2f) * 1.1f)
    val yGood = size.height - (1.5f / maxDop) * size.height
    drawLine(HudEmerald.copy(alpha = 0.3f), Offset(0f, yGood), Offset(size.width, yGood), strokeWidth = 1.5f)
    if (history.size < 2) return@Canvas
    val path = Path()
    history.forEachIndexed { idx, v ->
      val x = idx.toFloat() / (history.size - 1) * size.width
      val y = size.height - (v.coerceIn(0f, maxDop) / maxDop) * size.height
      if (idx == 0) path.moveTo(x, y) else path.lineTo(x, y)
    }
    drawPath(path, color = HudCyan, style = Stroke(width = 3f))
  }
}

private fun gnssColor(gnssId: Int): Color = when (gnssId) {
  0 -> HudEmerald // GPS
  2 -> HudCyan    // Galileo
  3 -> HudAmber   // BeiDou
  6 -> HudPurple  // GLONASS
  else -> HudMuted
}

private fun gnssPrefix(gnssId: Int): String = when (gnssId) {
  0 -> "G"
  1 -> "S"
  2 -> "E"
  3 -> "C"
  5 -> "Q"
  6 -> "R"
  else -> "?"
}
