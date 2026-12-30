package com.reccehud.bridge.ui.track

import android.annotation.SuppressLint
import android.view.MotionEvent
import android.view.ViewGroup
import android.webkit.WebChromeClient
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import com.reccehud.bridge.protocol.HudTelemetry
import com.reccehud.bridge.tracks.DriverProfileUi
import com.reccehud.bridge.tracks.MiniJson
import com.reccehud.bridge.tracks.TrackDefinition
import com.reccehud.bridge.ui.theme.HudAmber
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

@Composable
internal fun TrackMapHeaderCard(
  tracks: List<TrackDefinition>,
  selectedTrack: TrackDefinition?,
  selectedTrackId: String,
  activeDriver: DriverProfileUi,
  telemetry: HudTelemetry,
  reverseDir: Boolean,
  autoSyncGroup: Boolean,
  showEdges: Boolean,
  showPit: Boolean,
  strictMarginM: Double,
  onToggleReverse: () -> Unit,
  onSelectLayout: (String) -> Unit,
  onToggleAutoSyncGroup: (siblingCount: Int, groupName: String) -> Unit,
  onApplyEditsToGroup: () -> Unit,
  onSyncGroupToHud: () -> Unit,
  onOpenDriversTab: () -> Unit,
  onGoToPhoneLocation: () -> Unit,
  onGoToHudLocation: () -> Unit,
  onOpenAllTracksTab: () -> Unit,
  onToggleEdges: () -> Unit,
  onTogglePit: () -> Unit,
  onCycleStrictMargin: () -> Unit,
) {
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
      Row(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.SpaceBetween,
        verticalAlignment = Alignment.CenterVertically,
      ) {
        Column(modifier = Modifier.weight(1f)) {
          val kindTag = if (selectedTrack?.isStage == true) "STAGE" else "TRACK"
          Text(
            text = selectedTrack?.name ?: "NO TRACK SELECTED",
            color = HudText,
            fontWeight = FontWeight.ExtraBold,
            fontSize = 15.sp,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
          )
          val meta = buildString {
            val trk = selectedTrack
            if (trk != null) {
              append("$kindTag · ${String.format(Locale.US, "%.2f km", trk.lengthKm)}")
              if (trk.targetLapSec > 0.5) append(" · ${formatLapTime(trk.targetLapSec)}")
              append(" · ${trk.sectors.size} SEC")
            }
          }
          Text(
            text = meta,
            color = HudMuted,
            fontSize = 11.sp,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
          )
        }
        Spacer(Modifier.width(6.dp))
        Surface(
          shape = RoundedCornerShape(8.dp),
          color = if (reverseDir) Color(0xFF2A1842) else Color(0xFF052E23),
          border = BorderStroke(1.dp, if (reverseDir) HudPurple else HudEmerald),
          modifier = Modifier.clickable { onToggleReverse() },
        ) {
          Text(
            text = if (reverseDir) "REV 180°" else "FWD",
            color = if (reverseDir) HudPurple else HudEmerald,
            fontWeight = FontWeight.ExtraBold,
            fontSize = 11.sp,
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp),
          )
        }
      }

      // Quick Layout Switcher when selected track belongs to a multi-layout Track Group
      val curGrp = selectedTrack?.group.orEmpty()
      val siblingLayouts = remember(tracks, curGrp) {
        if (curGrp.isBlank()) emptyList()
        else tracks.filter { it.group.equals(curGrp, ignoreCase = true) }
      }
      if (siblingLayouts.size >= 2) {
        Row(
          modifier = Modifier
            .fillMaxWidth()
            .horizontalScroll(rememberScrollState()),
          horizontalArrangement = Arrangement.spacedBy(6.dp),
          verticalAlignment = Alignment.CenterVertically,
        ) {
          Text(
            text = "${curGrp}:",
            color = HudAmber,
            fontSize = 10.5.sp,
            fontWeight = FontWeight.ExtraBold,
          )
          siblingLayouts.forEach { lay ->
            val actLay = lay.id == selectedTrackId
            SmallChip(
              text = lay.layout.ifBlank { lay.name },
              bg = if (actLay) Color(0xFF052E23) else HudPanelAlt,
              fg = if (actLay) HudEmerald else HudText,
              onClick = { onSelectLayout(lay.id) },
            )
          }
        }
        Row(
          modifier = Modifier
            .fillMaxWidth()
            .horizontalScroll(rememberScrollState()),
          horizontalArrangement = Arrangement.spacedBy(6.dp),
          verticalAlignment = Alignment.CenterVertically,
        ) {
          SmallChip(
            text = if (autoSyncGroup) "⚡ GROUP SYNC: ON" else "GROUP SYNC: OFF",
            bg = if (autoSyncGroup) Color(0xFF052E23) else HudPanelAlt,
            fg = if (autoSyncGroup) HudEmerald else HudMuted,
            onClick = { onToggleAutoSyncGroup(siblingLayouts.size, curGrp) },
          )
          SmallChip(
            text = "APPLY TO ALL (${siblingLayouts.size})",
            bg = Color(0xFF3B2604),
            fg = HudAmber,
            onClick = onApplyEditsToGroup,
          )
          SmallChip(
            text = "⬆ SYNC GROUP (${siblingLayouts.size})",
            bg = Color(0xFF082F49),
            fg = HudCyan,
            onClick = onSyncGroupToHud,
          )
        }
      }

      // Quick row: Driver pill + Go to Phone + Go to HUD + Change Track
      Row(
        modifier = Modifier
          .fillMaxWidth()
          .horizontalScroll(rememberScrollState()),
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalAlignment = Alignment.CenterVertically,
      ) {
        SmallChip(
          text = "DRV ${activeDriver.tag} S${activeDriver.stintCount}",
          bg = Color(0xFF2E1E05),
          fg = HudAmber,
          onClick = onOpenDriversTab,
        )
        SmallChip(
          text = "📍 PHONE",
          bg = Color(0xFF0B2545),
          fg = Color(0xFF60A5FA),
          onClick = onGoToPhoneLocation,
        )
        SmallChip(
          text = if (telemetry.gpsFixOk || kotlin.math.abs(telemetry.gpsLat) > 1e-5) {
            "📡 HUD (${telemetry.sats})"
          } else {
            "📡 HUD"
          },
          bg = Color(0xFF292004),
          fg = Color(0xFFFACC15),
          onClick = onGoToHudLocation,
        )
        SmallChip(
          text = "ALL TRACKS",
          bg = Color(0xFF082F49),
          fg = HudCyan,
          onClick = onOpenAllTracksTab,
        )
        SmallChip(
          text = if (showEdges) "✓ EDGES" else "EDGES OFF",
          bg = if (showEdges) Color(0xFF1E293B) else HudPanelAlt,
          fg = if (showEdges) HudText else HudMuted,
          onClick = onToggleEdges,
        )
        SmallChip(
          text = if (showPit) "✓ PIT VIEW" else "PIT OFF",
          bg = if (showPit) Color(0xFF3B2604) else HudPanelAlt,
          fg = if (showPit) HudAmber else HudMuted,
          onClick = onTogglePit,
        )
        SmallChip(
          text = String.format(Locale.US, "LIM +%.1fm", strictMarginM),
          bg = Color(0xFF2E1018),
          fg = HudRose,
          onClick = onCycleStrictMargin,
        )
      }
    }
  }
}

@SuppressLint("SetJavaScriptEnabled", "ClickableViewAccessibility")
@Composable
internal fun TrackMapWebView(
  mapBridge: Any,
  selectedTrack: TrackDefinition?,
  selectedGateKey: String,
  reverseDir: Boolean,
  showEdges: Boolean,
  showPit: Boolean,
  strictMarginM: Double,
  onWebViewCreated: (WebView) -> Unit,
  onMapReady: () -> Unit,
) {
  Box(
    modifier = Modifier
      .fillMaxWidth()
      .height(360.dp)
      .clip(RoundedCornerShape(12.dp))
      .border(1.dp, HudBorder, RoundedCornerShape(12.dp)),
  ) {
    AndroidView(
      factory = { ctx ->
        WebView(ctx).apply {
          layoutParams = ViewGroup.LayoutParams(
            ViewGroup.LayoutParams.MATCH_PARENT,
            ViewGroup.LayoutParams.MATCH_PARENT,
          )
          setBackgroundColor(0xFF070A10.toInt())
          settings.javaScriptEnabled = true
          settings.domStorageEnabled = true
          settings.allowFileAccess = true
          setOnTouchListener { v, ev ->
            if (ev.actionMasked == MotionEvent.ACTION_DOWN ||
              ev.actionMasked == MotionEvent.ACTION_MOVE
            ) {
              v.parent?.requestDisallowInterceptTouchEvent(true)
            }
            false
          }
          addJavascriptInterface(mapBridge, "AndroidTrackMap")
          webChromeClient = WebChromeClient()
          webViewClient = object : WebViewClient() {
            override fun onPageFinished(view: WebView?, url: String?) {
              onMapReady()
              val gArg = MiniJson.quote(selectedGateKey)
              view?.evaluateJavascript(
                "window.TrackMapApi && window.TrackMapApi.setSelectedGate($gArg);window.TrackMapApi && window.TrackMapApi.setViewOptions($showEdges,$showPit,$strictMarginM);",
                null,
              )
              selectedTrack?.let { trk ->
                val jsArg = MiniJson.quote(trk.toMapJson(reverseDir))
                view?.evaluateJavascript(
                  "window.TrackMapApi && window.TrackMapApi.setTrack($jsArg);",
                  null,
                )
              }
            }
          }
          loadUrl("file:///android_asset/tracks/track_map.html")
          onWebViewCreated(this)
        }
      },
      modifier = Modifier.fillMaxSize(),
    )
  }
}

@Composable
internal fun TrackPlacementToolbar(
  selectedTrack: TrackDefinition?,
  linked: Boolean,
  placeMode: String,
  onCreateTrackClick: (isStage: Boolean) -> Unit,
  onToggleGatePlaceMode: (mode: String) -> Unit,
  onTogglePathMode: () -> Unit,
  onTogglePitPathMode: () -> Unit,
  onUndoShapePoint: () -> Unit,
  onClearShape: () -> Unit,
  onUndoPitPoint: () -> Unit,
  onClearPit: () -> Unit,
  onUploadStartFinishClick: () -> Unit,
  onSyncCustomTrackClick: () -> Unit,
  onDeleteCustomTrackClick: () -> Unit,
  onOpenHudMapClick: () -> Unit,
) {
  Row(
    modifier = Modifier
      .fillMaxWidth()
      .horizontalScroll(rememberScrollState()),
    horizontalArrangement = Arrangement.spacedBy(6.dp),
  ) {
    SmallChip(
      text = "+ TRACK",
      bg = Color(0xFF052E23),
      fg = HudEmerald,
      onClick = { onCreateTrackClick(false) },
    )
    SmallChip(
      text = "+ STAGE",
      bg = Color(0xFF3B2604),
      fg = HudAmber,
      onClick = { onCreateTrackClick(true) },
    )
    listOf(
      "SF" to (if (selectedTrack?.isStage == true) "DROP START" else "DROP S/F"),
      "S1" to "DROP S1",
      "S2" to "DROP S2",
      "S3" to "DROP S3",
      "FIN" to "DROP FIN",
      "PIT_IN" to "DROP PIT IN",
      "PIT_OUT" to "DROP PIT OUT",
    ).forEach { (mode, lbl) ->
      val isPick = placeMode == mode
      SmallChip(
        text = lbl,
        bg = if (isPick) Color(0xFF3B2604) else HudPanelAlt,
        fg = if (isPick) HudAmber else HudText,
        onClick = { onToggleGatePlaceMode(mode) },
      )
    }
    val isPathPick = placeMode == "PATH"
    SmallChip(
      text = if (isPathPick) "✓ DONE SHAPE" else "✎ DRAW SHAPE",
      bg = if (isPathPick) Color(0xFF082F49) else HudPanelAlt,
      fg = if (isPathPick) HudCyan else HudText,
      onClick = onTogglePathMode,
    )
    val isPitPick = placeMode == "PIT_PATH"
    SmallChip(
      text = if (isPitPick) "✓ DONE PIT" else "✎ DRAW PIT",
      bg = if (isPitPick) Color(0xFF3B2604) else HudPanelAlt,
      fg = if (isPitPick) HudAmber else HudText,
      onClick = onTogglePitPathMode,
    )
    if (selectedTrack != null && selectedTrack.path.isNotEmpty()) {
      SmallChip(
        text = "UNDO PT",
        bg = HudPanelAlt,
        fg = HudAmber,
        onClick = onUndoShapePoint,
      )
      SmallChip(
        text = "CLR SHAPE",
        bg = HudPanelAlt,
        fg = HudRose,
        onClick = onClearShape,
      )
    }
    if (selectedTrack != null && selectedTrack.pitPath.isNotEmpty()) {
      SmallChip(
        text = "UNDO PIT",
        bg = HudPanelAlt,
        fg = HudAmber,
        onClick = onUndoPitPoint,
      )
      SmallChip(
        text = "CLR PIT",
        bg = HudPanelAlt,
        fg = HudRose,
        onClick = onClearPit,
      )
    }
    SmallChip(
      text = "⬆ UPLOAD S/F",
      bg = if (linked) Color(0xFF052E23) else HudPanelAlt,
      fg = if (linked) HudEmerald else HudMuted,
      onClick = onUploadStartFinishClick,
    )
    if (selectedTrack?.isCustom == true) {
      SmallChip(
        text = "⬆ SYNC HUD",
        bg = Color(0xFF082F49),
        fg = HudCyan,
        onClick = onSyncCustomTrackClick,
      )
      SmallChip(
        text = "DELETE",
        bg = Color(0xFF3F0D1C),
        fg = HudRose,
        onClick = onDeleteCustomTrackClick,
      )
    } else if (linked) {
      SmallChip(
        text = "OPEN HUD MAP",
        bg = Color(0xFF052E23),
        fg = HudEmerald,
        onClick = onOpenHudMapClick,
      )
    }
  }
}
