package com.reccehud.bridge.ui.main

import android.Manifest
import android.annotation.SuppressLint
import android.content.Context
import android.content.pm.PackageManager
import android.location.Location
import android.location.LocationListener
import android.location.LocationManager
import android.os.Bundle
import android.os.Looper
import android.webkit.JavascriptInterface
import android.webkit.WebView
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableDoubleStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.core.content.ContextCompat
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import com.reccehud.bridge.tracks.MiniJson
import com.reccehud.bridge.tracks.TrackDefinition
import com.reccehud.bridge.tracks.TrackGatePoint
import com.reccehud.bridge.tracks.TrackRepository
import com.reccehud.bridge.ui.theme.HudBorder
import com.reccehud.bridge.ui.theme.HudCyan
import com.reccehud.bridge.ui.theme.HudEmerald
import com.reccehud.bridge.ui.theme.HudMuted
import com.reccehud.bridge.ui.theme.HudPanel
import com.reccehud.bridge.ui.track.CreateTrackDialog
import com.reccehud.bridge.ui.track.DriversStintPanel
import com.reccehud.bridge.ui.track.TrackGateEditorPanel
import com.reccehud.bridge.ui.track.TrackMapHeaderCard
import com.reccehud.bridge.ui.track.TrackMapWebView
import com.reccehud.bridge.ui.track.TrackPlacementToolbar
import com.reccehud.bridge.ui.track.TrackSelectorSheet
import com.reccehud.bridge.ui.track.computeAutoGateHeading
import com.reccehud.bridge.ui.track.getGateByKey
import java.util.Locale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch

@SuppressLint("SetJavaScriptEnabled", "ClickableViewAccessibility")
@Composable
fun TrackModePane(
  state: HudBridgeUiState,
  getLocalFiles: () -> List<String>,
  readDownloadedTextFile: (String) -> String?,
  onDownloadHudData: () -> Unit,
  onUploadDrivers: (String) -> Unit,
  onUploadCustomTrack: (String, String) -> Unit,
  onUploadStartFinish: (String) -> Unit = {},
  onSendCmd: (Int, Int) -> Unit,
  modifier: Modifier = Modifier,
) {
  val context = LocalContext.current
  val linked = state.linkState == BleLinkState.LINKED
  val tel = state.telemetry
  val scope = rememberCoroutineScope()

  var tracks by remember { mutableStateOf<List<TrackDefinition>>(emptyList()) }
  var selectedTrackId by remember { mutableStateOf("ES_CATALUNYA") }
  var subTab by remember { mutableIntStateOf(0) } // 0=MAP, 1=ALL TRACKS, 2=DRIVERS
  var seriesFilter by remember { mutableStateOf("ALL") }
  var searchQuery by remember { mutableStateOf("") }
  var expandedGroups by remember { mutableStateOf<Set<String>>(emptySet()) }
  var reverseDir by remember { mutableStateOf(false) }
  var placeMode by remember { mutableStateOf("") } // "", "SF", "S1", "S2", "S3", "FIN", "PIT_IN", "PIT_OUT", "PATH", "PIT_PATH"
  var selectedGateKey by remember { mutableStateOf("SF") }
  var showEdges by remember { mutableStateOf(true) }
  var showPit by remember { mutableStateOf(true) }
  var autoSyncGroup by remember { mutableStateOf(true) }
  var strictMarginM by remember { mutableDoubleStateOf(1.5) }
  var showCreateDialog by remember { mutableStateOf(false) }
  var createStageDefault by remember { mutableStateOf(false) }
  var mapWebView by remember { mutableStateOf<WebView?>(null) }
  var mapReady by remember { mutableStateOf(false) }

  var phoneLat by remember { mutableDoubleStateOf(0.0) }
  var phoneLon by remember { mutableDoubleStateOf(0.0) }
  var mapCenterLat by remember { mutableDoubleStateOf(41.570034) }
  var mapCenterLon by remember { mutableDoubleStateOf(2.261221) }
  var statusBanner by remember { mutableStateOf("") }

  // Drivers state
  var driversState by remember { mutableStateOf(TrackRepository.loadDrivers(context)) }
  val activeDriverIdx = driversState.first
  val drivers = driversState.second
  val activeDriver = drivers.getOrElse(activeDriverIdx) { drivers.first() }

  fun flyTo(lat: Double, lon: Double, zoom: Double = 16.0) {
    if (kotlin.math.abs(lat) < 1e-5 && kotlin.math.abs(lon) < 1e-5) return
    mapCenterLat = lat
    mapCenterLon = lon
    mapWebView?.evaluateJavascript("window.TrackMapApi && window.TrackMapApi.centerOn($lat, $lon, $zoom);", null)
  }

  @SuppressLint("MissingPermission")
  fun fetchPhoneLocationAndCenter() {
    val lm = context.getSystemService(Context.LOCATION_SERVICE) as? LocationManager
    if (lm == null) {
      statusBanner = "Phone location service unavailable"
      return
    }
    val providers = lm.getProviders(true)
    var best: Location? = null
    for (p in providers) {
      val l = runCatching { lm.getLastKnownLocation(p) }.getOrNull() ?: continue
      if (best == null || l.accuracy < best.accuracy) best = l
    }
    if (best != null) {
      phoneLat = best.latitude
      phoneLon = best.longitude
      flyTo(phoneLat, phoneLon, 16.2)
      statusBanner = String.format(Locale.US, "Phone GPS: %.5f, %.5f", phoneLat, phoneLon)
    } else {
      statusBanner = "Waiting for Phone GPS fix..."
    }
    val activeProvider = when {
      lm.isProviderEnabled(LocationManager.GPS_PROVIDER) -> LocationManager.GPS_PROVIDER
      lm.isProviderEnabled(LocationManager.NETWORK_PROVIDER) -> LocationManager.NETWORK_PROVIDER
      else -> null
    }
    if (activeProvider != null) {
      runCatching {
        lm.requestLocationUpdates(
          activeProvider,
          500L,
          0f,
          object : LocationListener {
            override fun onLocationChanged(loc: Location) {
              phoneLat = loc.latitude
              phoneLon = loc.longitude
              flyTo(phoneLat, phoneLon, 16.2)
              statusBanner = String.format(Locale.US, "Phone GPS: %.5f, %.5f", phoneLat, phoneLon)
              runCatching { lm.removeUpdates(this) }
            }
            @Deprecated("Deprecated in Android 10")
            override fun onStatusChanged(provider: String?, status: Int, extras: Bundle?) {}
          },
          Looper.getMainLooper(),
        )
      }
    }
  }

  val locPermLauncher = rememberLauncherForActivityResult(
    contract = ActivityResultContracts.RequestMultiplePermissions()
  ) { grants ->
    val ok = (grants[Manifest.permission.ACCESS_FINE_LOCATION] == true) ||
      (grants[Manifest.permission.ACCESS_COARSE_LOCATION] == true)
    if (ok) {
      fetchPhoneLocationAndCenter()
    } else {
      statusBanner = "Location permission denied on phone"
    }
  }

  fun onGoToPhoneLocation() {
    val fine = ContextCompat.checkSelfPermission(context, Manifest.permission.ACCESS_FINE_LOCATION) == PackageManager.PERMISSION_GRANTED
    val coarse = ContextCompat.checkSelfPermission(context, Manifest.permission.ACCESS_COARSE_LOCATION) == PackageManager.PERMISSION_GRANTED
    if (fine || coarse) {
      fetchPhoneLocationAndCenter()
    } else {
      locPermLauncher.launch(arrayOf(Manifest.permission.ACCESS_FINE_LOCATION, Manifest.permission.ACCESS_COARSE_LOCATION))
    }
  }

  fun onGoToHudLocation() {
    val hasHud = kotlin.math.abs(tel.gpsLat) > 1e-5 || kotlin.math.abs(tel.gpsLon) > 1e-5
    if (hasHud) {
      flyTo(tel.gpsLat, tel.gpsLon, 16.2)
      statusBanner = String.format(Locale.US, "HUD GPS (%d SV): %.5f, %.5f", tel.sats, tel.gpsLat, tel.gpsLon)
    } else {
      statusBanner = if (!linked) {
        "Connect HUD via BLE to read HUD GPS"
      } else {
        "HUD GPS: waiting for 3D fix (${tel.sats} SV)"
      }
    }
  }

  LaunchedEffect(state.transfer.downloadedFiles) {
    val files = getLocalFiles()
    val customRaw = files
      .filter {
        val up = it.uppercase(Locale.US)
        (up.startsWith("CUST") || up.startsWith("STAGE")) && up.endsWith(".JSN")
      }
      .mapNotNull { readDownloadedTextFile(it) }
    val loaded = TrackRepository.loadAllTracks(context, customRaw)
    tracks = loaded
    if (loaded.none { it.id == selectedTrackId } && loaded.isNotEmpty()) {
      selectedTrackId = loaded.first().id
    }
    val drvTxt = files.firstOrNull { it.equals("DRIVERS.JSN", ignoreCase = true) || it.equals("drivers.json", ignoreCase = true) }
      ?.let { readDownloadedTextFile(it) }
    if (!drvTxt.isNullOrBlank()) {
      driversState = TrackRepository.loadDrivers(context, drvTxt)
      statusBanner = "Drivers synced from HUD ✓"
    }
  }

  val selectedTrack = remember(tracks, selectedTrackId) {
    tracks.firstOrNull { it.id == selectedTrackId } ?: tracks.firstOrNull()
  }

  fun ensureEditableCustomTrack(cur: TrackDefinition): TrackDefinition {
    if (cur.isCustom) return cur
    if (cur.group.isNotBlank()) {
      return cur.copy(
        series = (cur.series + "CUSTOM").distinct(),
        isCustom = true,
      )
    }
    return cur.copy(
      id = "CUST_${cur.id}".take(18),
      name = "${cur.name} EDIT".take(22),
      series = (cur.series + "CUSTOM").distinct(),
      isCustom = true,
    )
  }

  fun commitTrackEdit(original: TrackDefinition, updatedRaw: TrackDefinition) {
    val km = TrackRepository.computeTrackLengthKm(
      updatedRaw.sf,
      updatedRaw.sectors,
      updatedRaw.fin,
      updatedRaw.path,
      updatedRaw.isStage,
    )
    val finalTrk = if (km > 0.0) updatedRaw.copy(lengthKm = km) else updatedRaw
    val next = if (autoSyncGroup && finalTrk.group.isNotBlank()) {
      val (propagated, _) = TrackRepository.applyEditsToGroup(finalTrk, tracks)
      propagated
    } else if (original.isCustom || tracks.any { it.id == finalTrk.id }) {
      tracks.map { if (it.id == finalTrk.id) finalTrk else it }
    } else {
      listOf(finalTrk) + tracks
    }
    tracks = next
    selectedTrackId = finalTrk.id
    if (finalTrk.isCustom) {
      TrackRepository.saveCustomTracks(context, next)
    }
  }

  fun updateGateHeading(trk: TrackDefinition, key: String, newHeading: Double) {
    val editable = ensureEditableCustomTrack(trk)
    val norm = TrackRepository.normalizeHeadingDeg(newHeading)
    val updated = when (key) {
      "SF" -> editable.sf?.let { editable.copy(sf = it.copy(heading = norm)) } ?: editable
      "FIN" -> editable.fin?.let { editable.copy(fin = it.copy(heading = norm)) } ?: editable
      "PIT_IN" -> editable.pitIn?.let { editable.copy(pitIn = it.copy(heading = norm)) } ?: editable
      "PIT_OUT" -> editable.pitOut?.let { editable.copy(pitOut = it.copy(heading = norm)) } ?: editable
      "S1" -> {
        val s = editable.sectors.toMutableList()
        if (s.isNotEmpty()) s[0] = s[0].copy(heading = norm)
        editable.copy(sectors = s)
      }
      "S2" -> {
        val s = editable.sectors.toMutableList()
        if (s.size > 1) s[1] = s[1].copy(heading = norm)
        editable.copy(sectors = s)
      }
      "S3" -> {
        val s = editable.sectors.toMutableList()
        if (s.size > 2) s[2] = s[2].copy(heading = norm)
        editable.copy(sectors = s)
      }
      else -> editable
    }
    commitTrackEdit(trk, updated)
  }

  fun updateGateHalfWidth(trk: TrackDefinition, key: String, newHalfW: Double) {
    val editable = ensureEditableCustomTrack(trk)
    val hw = Math.round(newHalfW.coerceIn(3.0, 30.0) * 2.0) / 2.0
    val updated = when (key) {
      "SF" -> editable.sf?.let { editable.copy(sf = it.copy(halfWidthM = hw)) } ?: editable
      "FIN" -> editable.fin?.let { editable.copy(fin = it.copy(halfWidthM = hw)) } ?: editable
      "PIT_IN" -> editable.pitIn?.let { editable.copy(pitIn = it.copy(halfWidthM = hw)) } ?: editable
      "PIT_OUT" -> editable.pitOut?.let { editable.copy(pitOut = it.copy(halfWidthM = hw)) } ?: editable
      "S1" -> {
        val s = editable.sectors.toMutableList()
        if (s.isNotEmpty()) s[0] = s[0].copy(halfWidthM = hw)
        editable.copy(sectors = s)
      }
      "S2" -> {
        val s = editable.sectors.toMutableList()
        if (s.size > 1) s[1] = s[1].copy(halfWidthM = hw)
        editable.copy(sectors = s)
      }
      "S3" -> {
        val s = editable.sectors.toMutableList()
        if (s.size > 2) s[2] = s[2].copy(halfWidthM = hw)
        editable.copy(sectors = s)
      }
      else -> editable
    }
    commitTrackEdit(trk, updated)
  }

  fun updateTrackAndPitSettings(
    trk: TrackDefinition,
    newWidthM: Double = trk.widthM,
    newPitWidthM: Double = trk.pitWidthM,
    newPitSpeedKph: Int = trk.pitSpeedKph,
  ) {
    val editable = ensureEditableCustomTrack(trk)
    val wClamped = Math.round(newWidthM.coerceIn(6.0, 24.0) * 2.0) / 2.0
    val pwClamped = Math.round(newPitWidthM.coerceIn(3.0, 24.0) * 2.0) / 2.0
    val halfW = Math.round((wClamped * 0.5) * 10.0) / 10.0
    val nextWidths = if (kotlin.math.abs(wClamped - trk.widthM) > 0.05 && editable.path.isNotEmpty()) {
      List(editable.path.size) { halfW to halfW }
    } else {
      editable.pathWidths
    }
    commitTrackEdit(
      trk,
      editable.copy(
        widthM = wClamped,
        offTrackM = Math.round((halfW + 1.5) * 10.0) / 10.0,
        pathWidths = nextWidths,
        pitWidthM = pwClamped,
        pitSpeedKph = newPitSpeedKph.coerceIn(20, 120),
      ),
    )
  }

  fun uploadStartFinishGateToHud(trk: TrackDefinition) {
    val sf = trk.sf
    if (sf == null) {
      statusBanner = "Tap DROP S/F and tap the map first to place Start/Finish"
      return
    }
    if (!linked) {
      statusBanner = "Connect HUD via BLE to upload Start/Finish gate"
      return
    }
    val fin = trk.fin
    val sep = (fin != null && trk.isStage)
    val hdg = TrackRepository.normalizeHeadingDeg(if (reverseDir) sf.heading + 180.0 else sf.heading)
    val hw = sf.halfWidthM.coerceIn(4.0, 30.0)
    val json = buildString {
      append(
        String.format(
          Locale.US,
          """{"lat":%.7f,"lon":%.7f,"hdg":%.1f,"hw":%.1f,"sep":%s""",
          sf.lat,
          sf.lon,
          hdg,
          hw,
          if (sep) "true" else "false",
        )
      )
      if (sep && fin != null) {
        append(String.format(Locale.US, ""","finLat":%.7f,"finLon":%.7f""", fin.lat, fin.lon))
      }
      append("}")
    }
    onUploadStartFinish(json)
    statusBanner = if (sep) {
      "Uploaded START + FINISH gates to HUD ✓"
    } else {
      String.format(Locale.US, "Uploaded S/F gate (%.0f°, %.0fm) to HUD ✓", hdg, hw * 2.0)
    }
  }

  val mapBridge = remember(selectedTrackId, tracks) {
    object {
      @JavascriptInterface
      fun onMapPointPicked(mode: String, lat: Double, lon: Double) {
        scope.launch(Dispatchers.Main) {
          val cur = tracks.firstOrNull { it.id == selectedTrackId } ?: return@launch
          val editable = ensureEditableCustomTrack(cur)
          if (mode == "PATH") {
            val nextPath = editable.path + (lat to lon)
            val hw = (editable.widthM * 0.5).coerceIn(2.0, 20.0)
            val nextWidths = if (editable.pathWidths.size == editable.path.size) {
              editable.pathWidths + (hw to hw)
            } else {
              emptyList()
            }
            val updated = editable.copy(path = nextPath, pathWidths = nextWidths)
            commitTrackEdit(cur, updated)
            val lenKm = TrackRepository.computeTrackLengthKm(
              updated.sf, updated.sectors, updated.fin, updated.path, updated.isStage,
            )
            statusBanner = String.format(
              Locale.US,
              "Shape point #%d · %.2f km (tap map to continue)",
              nextPath.size,
              lenKm,
            )
            return@launch
          }
          if (mode == "PIT_PATH") {
            val nextPit = editable.pitPath + (lat to lon)
            val updated = editable.copy(pitPath = nextPit)
            commitTrackEdit(cur, updated)
            statusBanner = "Pit point #${nextPit.size} (tap map to continue)"
            return@launch
          }

          val prevGate = getGateByKey(editable, mode)
          val prevHeading = prevGate?.heading ?: 0.0
          val defaultHw = if (mode == "PIT_IN" || mode == "PIT_OUT") 10.0 else 16.0
          val prevHw = prevGate?.halfWidthM ?: defaultHw
          val newGate = TrackGatePoint(lat = lat, lon = lon, heading = prevHeading, halfWidthM = prevHw)
          val updated = when (mode) {
            "SF" -> editable.copy(sf = newGate)
            "FIN" -> editable.copy(fin = newGate, isStage = true)
            "PIT_IN" -> editable.copy(pitIn = newGate)
            "PIT_OUT" -> editable.copy(pitOut = newGate)
            "S1" -> {
              val s = editable.sectors.toMutableList()
              if (s.isEmpty()) s.add(newGate) else s[0] = newGate.copy(targetSec = s[0].targetSec)
              editable.copy(sectors = s)
            }
            "S2" -> {
              val s = editable.sectors.toMutableList()
              val ref = editable.sf ?: newGate
              while (s.size < 2) s.add(ref)
              s[1] = newGate.copy(targetSec = s[1].targetSec)
              editable.copy(sectors = s)
            }
            "S3" -> {
              val s = editable.sectors.toMutableList()
              val ref = editable.sf ?: newGate
              while (s.size < 3) s.add(ref)
              s[2] = newGate.copy(targetSec = s[2].targetSec)
              editable.copy(sectors = s)
            }
            else -> editable
          }
          commitTrackEdit(cur, updated)
          selectedGateKey = mode
          statusBanner = "Placed $mode at ${String.format(Locale.US, "%.5f, %.5f", lat, lon)}"
          placeMode = ""
        }
      }

      @JavascriptInterface
      fun onMapCenterChanged(lat: Double, lon: Double) {
        mapCenterLat = lat
        mapCenterLon = lon
      }
    }
  }

  LaunchedEffect(mapReady, selectedTrack, reverseDir) {
    val wv = mapWebView ?: return@LaunchedEffect
    val trk = selectedTrack ?: return@LaunchedEffect
    if (mapReady) {
      val jsArg = MiniJson.quote(trk.toMapJson(reverseDir))
      wv.evaluateJavascript("window.TrackMapApi && window.TrackMapApi.setTrack($jsArg);", null)
    }
  }

  LaunchedEffect(mapReady, selectedGateKey) {
    val wv = mapWebView ?: return@LaunchedEffect
    if (mapReady) {
      val gArg = MiniJson.quote(selectedGateKey)
      wv.evaluateJavascript("window.TrackMapApi && window.TrackMapApi.setSelectedGate($gArg);", null)
    }
  }

  LaunchedEffect(mapReady, placeMode) {
    val wv = mapWebView ?: return@LaunchedEffect
    if (mapReady) {
      val mArg = MiniJson.quote(placeMode)
      wv.evaluateJavascript("window.TrackMapApi && window.TrackMapApi.setPlaceMode($mArg);", null)
    }
  }

  LaunchedEffect(mapReady, phoneLat, phoneLon, tel.gpsLat, tel.gpsLon, tel.sats) {
    val wv = mapWebView ?: return@LaunchedEffect
    if (mapReady) {
      wv.evaluateJavascript(
        "window.TrackMapApi && window.TrackMapApi.setLocations($phoneLat, $phoneLon, ${tel.gpsLat}, ${tel.gpsLon}, ${tel.sats});",
        null,
      )
    }
  }

  LaunchedEffect(mapReady, showEdges, showPit, strictMarginM) {
    val wv = mapWebView ?: return@LaunchedEffect
    if (mapReady) {
      wv.evaluateJavascript(
        "window.TrackMapApi && window.TrackMapApi.setViewOptions($showEdges, $showPit, $strictMarginM);",
        null,
      )
    }
  }

  DisposableEffect(Unit) {
    onDispose {
      mapWebView?.destroy()
      mapWebView = null
    }
  }

  Column(
    modifier = modifier.fillMaxSize(),
    verticalArrangement = Arrangement.spacedBy(8.dp),
  ) {
    // Sub-tabs: MAP | TRACKS (N) | DRIVERS
    Row(
      modifier = Modifier
        .fillMaxWidth()
        .clip(RoundedCornerShape(10.dp))
        .background(HudPanel)
        .border(1.dp, HudBorder, RoundedCornerShape(10.dp))
        .padding(4.dp),
      horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
      val subTabs = listOf(
        "MAP" to (subTab == 0),
        "TRACKS (${tracks.size})" to (subTab == 1),
        "DRIVERS" to (subTab == 2),
      )
      subTabs.forEachIndexed { idx, (lbl, sel) ->
        Surface(
          shape = RoundedCornerShape(8.dp),
          color = if (sel) Color(0xFF052E23) else Color.Transparent,
          border = if (sel) BorderStroke(1.dp, HudEmerald) else null,
          modifier = Modifier
            .weight(1f)
            .clickable { subTab = idx },
        ) {
          Box(
            contentAlignment = Alignment.Center,
            modifier = Modifier.padding(vertical = 7.dp),
          ) {
            Text(
              text = lbl,
              color = if (sel) HudEmerald else HudMuted,
              fontWeight = FontWeight.Bold,
              fontSize = 11.5.sp,
              maxLines = 1,
            )
          }
        }
      }
    }

    if (statusBanner.isNotEmpty()) {
      Text(
        text = statusBanner,
        color = HudCyan,
        fontSize = 11.sp,
        fontWeight = FontWeight.SemiBold,
        maxLines = 1,
        overflow = TextOverflow.Ellipsis,
        modifier = Modifier.padding(horizontal = 4.dp),
      )
    }

    when (subTab) {
      0 -> {
        Column(
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
          verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
          TrackMapHeaderCard(
            tracks = tracks,
            selectedTrack = selectedTrack,
            selectedTrackId = selectedTrackId,
            activeDriver = activeDriver,
            telemetry = tel,
            reverseDir = reverseDir,
            autoSyncGroup = autoSyncGroup,
            showEdges = showEdges,
            showPit = showPit,
            strictMarginM = strictMarginM,
            onToggleReverse = {
              reverseDir = !reverseDir
              if (linked) onSendCmd(PhoneRemoteOpcode.TOGGLE_REVERSE, 0)
            },
            onSelectLayout = { layId ->
              selectedTrackId = layId
              placeMode = ""
            },
            onToggleAutoSyncGroup = { count, grp ->
              autoSyncGroup = !autoSyncGroup
              statusBanner = if (autoSyncGroup) {
                "Edits auto-apply to all $count layouts of $grp"
              } else {
                "Editing single layout only"
              }
            },
            onApplyEditsToGroup = {
              val cur = selectedTrack ?: return@TrackMapHeaderCard
              val curGrp = cur.group
              val editable = ensureEditableCustomTrack(cur)
              val (propagated, cnt) = TrackRepository.applyEditsToGroup(editable, tracks)
              tracks = propagated
              TrackRepository.saveCustomTracks(context, propagated)
              statusBanner = "Propagated edits to $cnt sibling layout(s) in $curGrp ✓"
            },
            onSyncGroupToHud = {
              val cur = selectedTrack ?: return@TrackMapHeaderCard
              val curGrp = cur.group
              val editable = ensureEditableCustomTrack(cur)
              val (propagated, _) = TrackRepository.applyEditsToGroup(editable, tracks)
              tracks = propagated
              TrackRepository.saveCustomTracks(context, propagated)
              val grpTracks = propagated.filter { it.group.equals(curGrp, ignoreCase = true) }
              if (linked) {
                grpTracks.forEach { t ->
                  onUploadCustomTrack(
                    TrackRepository.firmwareFileNameFor(t),
                    TrackRepository.toFirmwareCustomJson(t),
                  )
                }
                statusBanner = "Pushing all ${grpTracks.size} layouts of $curGrp to HUD..."
              } else {
                statusBanner = "Saved all ${grpTracks.size} layouts locally; connect HUD to sync"
              }
            },
            onOpenDriversTab = { subTab = 2 },
            onGoToPhoneLocation = { onGoToPhoneLocation() },
            onGoToHudLocation = { onGoToHudLocation() },
            onOpenAllTracksTab = { subTab = 1 },
            onToggleEdges = { showEdges = !showEdges },
            onTogglePit = { showPit = !showPit },
            onCycleStrictMargin = {
              strictMarginM = when {
                strictMarginM < 0.5 -> 1.5
                strictMarginM < 2.5 -> 3.5
                else -> 0.0
              }
            },
          )

          TrackMapWebView(
            mapBridge = mapBridge,
            selectedTrack = selectedTrack,
            selectedGateKey = selectedGateKey,
            reverseDir = reverseDir,
            showEdges = showEdges,
            showPit = showPit,
            strictMarginM = strictMarginM,
            onWebViewCreated = { mapWebView = it },
            onMapReady = { mapReady = true },
          )

          TrackPlacementToolbar(
            selectedTrack = selectedTrack,
            linked = linked,
            placeMode = placeMode,
            onCreateTrackClick = { isStage ->
              createStageDefault = isStage
              showCreateDialog = true
            },
            onToggleGatePlaceMode = { mode ->
              selectedGateKey = mode
              placeMode = if (placeMode == mode) "" else mode
            },
            onTogglePathMode = { placeMode = if (placeMode == "PATH") "" else "PATH" },
            onTogglePitPathMode = { placeMode = if (placeMode == "PIT_PATH") "" else "PIT_PATH" },
            onUndoShapePoint = {
              val cur = selectedTrack ?: return@TrackPlacementToolbar
              val editable = ensureEditableCustomTrack(cur)
              val nextW = if (editable.pathWidths.size == editable.path.size) editable.pathWidths.dropLast(1) else editable.pathWidths
              val updated = editable.copy(path = editable.path.dropLast(1), pathWidths = nextW)
              commitTrackEdit(cur, updated)
              statusBanner = "Removed shape point (${updated.path.size} left)"
            },
            onClearShape = {
              val cur = selectedTrack ?: return@TrackPlacementToolbar
              val editable = ensureEditableCustomTrack(cur)
              val updated = editable.copy(path = emptyList(), pathWidths = emptyList())
              commitTrackEdit(cur, updated)
              statusBanner = "Cleared custom shape polyline"
            },
            onUndoPitPoint = {
              val cur = selectedTrack ?: return@TrackPlacementToolbar
              val editable = ensureEditableCustomTrack(cur)
              val updated = editable.copy(pitPath = editable.pitPath.dropLast(1))
              commitTrackEdit(cur, updated)
              statusBanner = "Removed pit point (${updated.pitPath.size} left)"
            },
            onClearPit = {
              val cur = selectedTrack ?: return@TrackPlacementToolbar
              val editable = ensureEditableCustomTrack(cur)
              val updated = editable.copy(pitPath = emptyList(), pitIn = null, pitOut = null)
              commitTrackEdit(cur, updated)
              statusBanner = "Cleared pit lane & gates"
            },
            onUploadStartFinishClick = {
              val trk = selectedTrack
              if (trk != null) {
                uploadStartFinishGateToHud(trk)
              } else {
                statusBanner = "Select or create a track and drop S/F first"
              }
            },
            onSyncCustomTrackClick = {
              val trk = selectedTrack ?: return@TrackPlacementToolbar
              onUploadCustomTrack(
                TrackRepository.firmwareFileNameFor(trk),
                TrackRepository.toFirmwareCustomJson(trk),
              )
              statusBanner = if (linked) "Pushed ${trk.name} to HUD" else "Saved locally; connect HUD to sync"
            },
            onDeleteCustomTrackClick = {
              val cur = selectedTrack ?: return@TrackPlacementToolbar
              val rem = tracks.filter { it.id != cur.id }
              tracks = rem
              TrackRepository.saveCustomTracks(context, rem)
              selectedTrackId = rem.firstOrNull()?.id ?: ""
              placeMode = ""
              statusBanner = "Deleted custom track"
            },
            onOpenHudMapClick = { onSendCmd(PhoneRemoteOpcode.OPEN_TRACK_MAP, 0) },
          )

          val trk = selectedTrack
          if (trk != null) {
            TrackGateEditorPanel(
              trk = trk,
              linked = linked,
              reverseDir = reverseDir,
              selectedGateKey = selectedGateKey,
              onSelectGateKey = { selectedGateKey = it },
              onUpdateGateHeading = { key, deg -> updateGateHeading(trk, key, deg) },
              onAutoAlignGate = { key, shownLbl ->
                val autoDeg = computeAutoGateHeading(trk, key)
                updateGateHeading(trk, key, autoDeg)
                statusBanner = "Auto-aligned $shownLbl to ${Math.round(autoDeg)}°"
              },
              onUpdateGateHalfWidth = { key, hw -> updateGateHalfWidth(trk, key, hw) },
              onUploadStartFinishGate = { uploadStartFinishGateToHud(trk) },
              onUpdateTrackWidth = { w -> updateTrackAndPitSettings(trk, newWidthM = w) },
              onUpdatePitWidth = { pw -> updateTrackAndPitSettings(trk, newPitWidthM = pw) },
              onUpdatePitSpeed = { spd -> updateTrackAndPitSettings(trk, newPitSpeedKph = spd) },
            )
          }
        }
      }

      1 -> {
        TrackSelectorSheet(
          tracks = tracks,
          selectedTrackId = selectedTrackId,
          seriesFilter = seriesFilter,
          searchQuery = searchQuery,
          expandedGroups = expandedGroups,
          onSearchQueryChange = { searchQuery = it },
          onSeriesFilterChange = { seriesFilter = it },
          onToggleGroupExpanded = { grpKey ->
            expandedGroups = if (expandedGroups.contains(grpKey)) {
              expandedGroups - grpKey
            } else {
              expandedGroups + grpKey
            }
          },
          onSelectTrack = { trk ->
            selectedTrackId = trk.id
            placeMode = ""
            subTab = 0
          },
          onCreateTrackClick = { isStage ->
            createStageDefault = isStage
            showCreateDialog = true
          },
          modifier = Modifier.weight(1f),
        )
      }

      else -> {
        DriversStintPanel(
          linked = linked,
          activeDriverIdx = activeDriverIdx,
          drivers = drivers,
          onPushDrivers = {
            onUploadDrivers(TrackRepository.serializeDriversJson(activeDriverIdx, drivers))
            if (linked) onSendCmd(PhoneRemoteOpcode.SELECT_DRIVER, activeDriverIdx)
            statusBanner = if (linked) "Syncing drivers -> T4S3_HUD..." else "Connect HUD to push drivers"
          },
          onPullDrivers = {
            onDownloadHudData()
            statusBanner = "Pulling DRIVERS.JSN from HUD via BLE..."
          },
          onSaveDriverEdits = { editName, editTag, editStint ->
            val updatedList = drivers.mapIndexed { idx, d ->
              if (idx == activeDriverIdx) {
                d.copy(
                  name = editName.ifBlank { "DRIVER ${idx + 1}" },
                  tag = editTag.ifBlank { "D0${idx + 1}" },
                  stintCount = editStint.coerceAtLeast(1),
                )
              } else {
                d
              }
            }
            driversState = activeDriverIdx to updatedList
            TrackRepository.saveDrivers(context, activeDriverIdx, updatedList)
            if (linked) {
              onUploadDrivers(TrackRepository.serializeDriversJson(activeDriverIdx, updatedList))
              statusBanner = "Saved & synced drivers to HUD"
            } else {
              statusBanner = "Drivers saved locally (connect HUD to sync)"
            }
          },
          onHandToFriend = {
            onUploadDrivers(TrackRepository.serializeDriversJson(activeDriverIdx, drivers))
            onSendCmd(PhoneRemoteOpcode.HAND_TO_FRIEND, activeDriverIdx)
            statusBanner = "Handed HUD to ${activeDriver.name} (Friends Mode LOCKED)"
          },
          onSelectDriver = { idx ->
            val drv = drivers[idx]
            driversState = idx to drivers
            TrackRepository.saveDrivers(context, idx, drivers)
            if (linked) {
              onSendCmd(PhoneRemoteOpcode.SELECT_DRIVER, idx)
              statusBanner = "Selected ${drv.name} on HUD"
            }
          },
          modifier = Modifier.weight(1f),
        )
      }
    }
  }

  if (showCreateDialog) {
    CreateTrackDialog(
      createStageDefault = createStageDefault,
      onDismiss = { showCreateDialog = false },
      onConfirm = { newName, isOpenStage ->
        val clean = newName.trim().ifEmpty {
          if (isOpenStage) "STAGE ${tracks.count { it.isCustom } + 1}"
          else "TRACK ${tracks.count { it.isCustom } + 1}"
        }
        val seedLat = when {
          kotlin.math.abs(phoneLat) > 1e-5 -> phoneLat
          kotlin.math.abs(tel.gpsLat) > 1e-5 -> tel.gpsLat
          kotlin.math.abs(mapCenterLat) > 1e-5 -> mapCenterLat
          selectedTrack?.sf != null -> selectedTrack.sf.lat
          else -> 41.570034
        }
        val seedLon = when {
          kotlin.math.abs(phoneLon) > 1e-5 -> phoneLon
          kotlin.math.abs(tel.gpsLon) > 1e-5 -> tel.gpsLon
          kotlin.math.abs(mapCenterLon) > 1e-5 -> mapCenterLon
          selectedTrack?.sf != null -> selectedTrack.sf.lon
          else -> 2.261221
        }
        val idPrefix = if (isOpenStage) "CUST_STG_" else "CUST_TRK_"
        val created = TrackDefinition(
          id = "$idPrefix${System.currentTimeMillis() % 100000}",
          name = clean,
          series = listOf("CUSTOM"),
          lengthKm = if (isOpenStage) 4.0 else 2.5,
          targetLapSec = 0.0,
          sf = TrackGatePoint(seedLat, seedLon, 0.0, 16.0),
          fin = if (isOpenStage) TrackGatePoint(seedLat + 0.0025, seedLon + 0.0025, 45.0, 16.0) else null,
          sectors = emptyList(),
          isCustom = true,
          isStage = isOpenStage,
        )
        val next = listOf(created) + tracks
        tracks = next
        TrackRepository.saveCustomTracks(context, next)
        selectedTrackId = created.id
        placeMode = "SF"
        subTab = 0
        showCreateDialog = false
        flyTo(seedLat, seedLon, 16.0)
        statusBanner = "Tap map to place ${if (isOpenStage) "START" else "S/F"}"
      },
    )
  }
}
