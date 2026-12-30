package com.reccehud.bridge.ui.track

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.reccehud.bridge.tracks.TrackDefinition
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
internal fun TrackSelectorSheet(
  tracks: List<TrackDefinition>,
  selectedTrackId: String,
  seriesFilter: String,
  searchQuery: String,
  expandedGroups: Set<String>,
  onSearchQueryChange: (String) -> Unit,
  onSeriesFilterChange: (String) -> Unit,
  onToggleGroupExpanded: (String) -> Unit,
  onSelectTrack: (TrackDefinition) -> Unit,
  onCreateTrackClick: (isStage: Boolean) -> Unit,
  modifier: Modifier = Modifier,
) {
  Column(
    modifier = modifier.fillMaxWidth(),
    verticalArrangement = Arrangement.spacedBy(8.dp),
  ) {
    Row(
      modifier = Modifier.fillMaxWidth(),
      horizontalArrangement = Arrangement.spacedBy(6.dp),
      verticalAlignment = Alignment.CenterVertically,
    ) {
      OutlinedTextField(
        value = searchQuery,
        onValueChange = onSearchQueryChange,
        placeholder = { Text("Search circuit or stage...", color = HudMuted, fontSize = 13.sp) },
        singleLine = true,
        colors = OutlinedTextFieldDefaults.colors(
          focusedBorderColor = HudCyan,
          unfocusedBorderColor = HudBorder,
          focusedTextColor = HudText,
          unfocusedTextColor = HudText,
        ),
        modifier = Modifier.weight(1f),
      )
      Button(
        onClick = { onCreateTrackClick(false) },
        colors = ButtonDefaults.buttonColors(containerColor = HudEmerald, contentColor = Color(0xFF05130E)),
        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 12.dp),
        shape = RoundedCornerShape(10.dp),
      ) { Text("+ TRK", fontWeight = FontWeight.ExtraBold, fontSize = 11.5.sp) }
      Button(
        onClick = { onCreateTrackClick(true) },
        colors = ButtonDefaults.buttonColors(containerColor = HudAmber, contentColor = Color(0xFF140D02)),
        contentPadding = PaddingValues(horizontal = 10.dp, vertical = 12.dp),
        shape = RoundedCornerShape(10.dp),
      ) { Text("+ STG", fontWeight = FontWeight.ExtraBold, fontSize = 11.5.sp) }
    }

    Row(
      modifier = Modifier
        .fillMaxWidth()
        .horizontalScroll(rememberScrollState()),
      horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
      listOf("ALL", "SPAIN", "FIA", "IMSA", "WEC", "CUSTOM").forEach { cat ->
        val sel = seriesFilter == cat
        Surface(
          shape = RoundedCornerShape(999.dp),
          color = if (sel) Color(0xFF082F49) else HudPanelAlt,
          border = BorderStroke(1.dp, if (sel) HudCyan else HudBorder),
          modifier = Modifier.clickable { onSeriesFilterChange(cat) },
        ) {
          Text(
            text = cat,
            color = if (sel) HudCyan else HudMuted,
            fontSize = 11.sp,
            fontWeight = FontWeight.Bold,
            modifier = Modifier.padding(horizontal = 12.dp, vertical = 6.dp),
          )
        }
      }
    }

    val filtered = remember(tracks, seriesFilter, searchQuery) {
      val q = searchQuery.trim().lowercase(Locale.US)
      tracks.filter { t ->
        val catOk = when (seriesFilter) {
          "ALL" -> true
          "CUSTOM" -> t.isCustom || t.series.any { it.equals("CUSTOM", ignoreCase = true) }
          else -> t.series.any { it.equals(seriesFilter, ignoreCase = true) }
        }
        val qOk = q.isEmpty() ||
          t.name.lowercase(Locale.US).contains(q) ||
          t.id.lowercase(Locale.US).contains(q) ||
          t.group.lowercase(Locale.US).contains(q) ||
          t.layout.lowercase(Locale.US).contains(q)
        catOk && qOk
      }
    }

    // Group multi-layout venues into collapsible Track Group entries
    val browserRows = remember(filtered) {
      val groupCounts = HashMap<String, Int>()
      filtered.forEach { t ->
        if (t.group.isNotBlank()) {
          val k = t.group.uppercase(Locale.US)
          groupCounts[k] = (groupCounts[k] ?: 0) + 1
        }
      }
      val emittedGroups = HashSet<String>()
      val out = ArrayList<Pair<String?, List<TrackDefinition>>>()
      for (t in filtered) {
        val gk = t.group.uppercase(Locale.US)
        if (t.group.isNotBlank() && (groupCounts[gk] ?: 0) >= 2) {
          if (emittedGroups.add(gk)) {
            val members = filtered.filter { it.group.equals(t.group, ignoreCase = true) }
            out.add(t.group to members)
          }
        } else {
          out.add(null to listOf(t))
        }
      }
      out
    }

    Column(
      modifier = Modifier
        .weight(1f)
        .fillMaxWidth()
        .verticalScroll(rememberScrollState()),
      verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
      browserRows.forEach { (grpName, members) ->
        if (grpName != null) {
          val grpKey = grpName.uppercase(Locale.US)
          val hasActive = members.any { it.id == selectedTrackId }
          val isExp = expandedGroups.contains(grpKey) || searchQuery.isNotBlank() || hasActive
          val minKm = members.minOf { it.lengthKm }
          val maxKm = members.maxOf { it.lengthKm }
          Surface(
            shape = RoundedCornerShape(10.dp),
            color = if (hasActive) Color(0xFF052E23) else HudPanel,
            border = BorderStroke(1.dp, if (hasActive) HudEmerald else HudAmber.copy(alpha = 0.7f)),
            modifier = Modifier.fillMaxWidth(),
          ) {
            Column(modifier = Modifier.fillMaxWidth()) {
              Row(
                modifier = Modifier
                  .fillMaxWidth()
                  .clickable { onToggleGroupExpanded(grpKey) }
                  .padding(horizontal = 12.dp, vertical = 10.dp),
                horizontalArrangement = Arrangement.SpaceBetween,
                verticalAlignment = Alignment.CenterVertically,
              ) {
                Column(modifier = Modifier.weight(1f)) {
                  Text(
                    text = (if (isExp) "▾ " else "▸ ") + grpName,
                    color = if (hasActive) HudEmerald else HudText,
                    fontWeight = FontWeight.ExtraBold,
                    fontSize = 14.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                  )
                  val lenSpan = if (kotlin.math.abs(maxKm - minKm) >= 0.02) {
                    String.format(Locale.US, "%.2f–%.2f km", minKm, maxKm)
                  } else {
                    String.format(Locale.US, "%.2f km", maxKm)
                  }
                  Text(
                    text = "TRACK GROUP · ${members.size} layouts · $lenSpan",
                    color = HudMuted,
                    fontSize = 11.5.sp,
                  )
                }
                Spacer(Modifier.width(8.dp))
                Surface(
                  shape = RoundedCornerShape(999.dp),
                  color = Color(0xFF3B2604),
                  border = BorderStroke(1.dp, HudAmber),
                ) {
                  Text(
                    text = "${members.size} LAYOUTS",
                    color = HudAmber,
                    fontSize = 10.5.sp,
                    fontWeight = FontWeight.ExtraBold,
                    modifier = Modifier.padding(horizontal = 9.dp, vertical = 4.dp),
                  )
                }
              }
              if (isExp) {
                Column(
                  modifier = Modifier
                    .fillMaxWidth()
                    .padding(start = 10.dp, end = 10.dp, bottom = 10.dp),
                  verticalArrangement = Arrangement.spacedBy(5.dp),
                ) {
                  members.forEach { trk ->
                    val isSel = trk.id == selectedTrackId
                    Surface(
                      shape = RoundedCornerShape(8.dp),
                      color = if (isSel) Color(0xFF064E3B) else HudPanelAlt,
                      border = BorderStroke(1.dp, if (isSel) HudEmerald else HudBorder),
                      modifier = Modifier
                        .fillMaxWidth()
                        .clickable { onSelectTrack(trk) },
                    ) {
                      Row(
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
                        horizontalArrangement = Arrangement.SpaceBetween,
                        verticalAlignment = Alignment.CenterVertically,
                      ) {
                        Column(modifier = Modifier.weight(1f)) {
                          Text(
                            text = trk.layout.ifBlank { trk.name },
                            color = if (isSel) HudEmerald else HudText,
                            fontWeight = FontWeight.Bold,
                            fontSize = 13.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                          )
                          Text(
                            text = String.format(
                              Locale.US,
                              "%.3f km · %d sec%s",
                              trk.lengthKm,
                              trk.sectors.size,
                              if (trk.targetLapSec > 0.5) " · Ref ${formatLapTime(trk.targetLapSec)}" else "",
                            ),
                            color = HudMuted,
                            fontSize = 11.sp,
                          )
                        }
                        val isRev = trk.layout.contains("REV", ignoreCase = true)
                        Text(
                          text = if (isRev) "CCW" else "CW",
                          color = if (isRev) HudPurple else HudCyan,
                          fontSize = 10.5.sp,
                          fontWeight = FontWeight.ExtraBold,
                        )
                      }
                    }
                  }
                }
              }
            }
          }
        } else {
          val trk = members.first()
          val isSel = trk.id == selectedTrackId
          Surface(
            shape = RoundedCornerShape(10.dp),
            color = if (isSel) Color(0xFF052E23) else HudPanel,
            border = BorderStroke(1.dp, if (isSel) HudEmerald else HudBorder),
            modifier = Modifier
              .fillMaxWidth()
              .clickable { onSelectTrack(trk) },
          ) {
            Row(
              modifier = Modifier.padding(horizontal = 12.dp, vertical = 10.dp),
              horizontalArrangement = Arrangement.SpaceBetween,
              verticalAlignment = Alignment.CenterVertically,
            ) {
              Column(modifier = Modifier.weight(1f)) {
                Text(
                  text = trk.name,
                  color = if (isSel) HudEmerald else HudText,
                  fontWeight = FontWeight.Bold,
                  fontSize = 14.sp,
                  maxLines = 1,
                  overflow = TextOverflow.Ellipsis,
                )
                val kind = if (trk.isStage) "STAGE" else "CIRCUIT"
                val info = String.format(
                  Locale.US,
                  "%s · %.2f km · %d sec%s",
                  kind,
                  trk.lengthKm,
                  trk.sectors.size,
                  if (trk.targetLapSec > 0.5) " · Ref ${formatLapTime(trk.targetLapSec)}" else "",
                )
                Text(text = info, color = HudMuted, fontSize = 11.5.sp)
              }
              Spacer(Modifier.width(8.dp))
              Surface(
                shape = RoundedCornerShape(999.dp),
                color = HudPanelAlt,
                border = BorderStroke(
                  1.dp,
                  if (trk.isStage) HudAmber else if (trk.isCustom) HudPurple else HudCyan.copy(alpha = 0.6f),
                ),
              ) {
                Text(
                  text = trk.series.firstOrNull() ?: if (trk.isStage) "STAGE" else "TRACK",
                  color = if (trk.isStage) HudAmber else if (trk.isCustom) HudPurple else HudCyan,
                  fontSize = 10.5.sp,
                  fontWeight = FontWeight.Bold,
                  modifier = Modifier.padding(horizontal = 9.dp, vertical = 4.dp),
                )
              }
            }
          }
        }
      }
    }
  }
}
