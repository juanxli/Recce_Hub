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
import android.view.MotionEvent
import android.view.ViewGroup
import android.webkit.JavascriptInterface
import android.webkit.WebChromeClient
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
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
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import com.reccehud.bridge.tracks.DriverProfileUi
import com.reccehud.bridge.tracks.MiniJson
import com.reccehud.bridge.tracks.TrackDefinition
import com.reccehud.bridge.tracks.TrackGatePoint
import com.reccehud.bridge.tracks.TrackRepository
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
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import java.util.Locale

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

  var editName by remember(activeDriverIdx, drivers) { mutableStateOf(activeDriver.name) }
  var editTag by remember(activeDriverIdx, drivers) { mutableStateOf(activeDriver.tag) }
  var editStint by remember(activeDriverIdx, drivers) { mutableIntStateOf(activeDriver.stintCount) }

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
    // Preserve exact id/name/group/layout for grouped circuits so edits override cleanly without duplicating variants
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

  fun getGateByKey(trk: TrackDefinition, key: String): TrackGatePoint? = when (key) {
    "SF" -> trk.sf
    "S1" -> trk.sectors.getOrNull(0)
    "S2" -> trk.sectors.getOrNull(1)
    "S3" -> trk.sectors.getOrNull(2)
    "FIN" -> trk.fin
    "PIT_IN" -> trk.pitIn
    "PIT_OUT" -> trk.pitOut
    else -> null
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

  fun computeAutoGateHeading(trk: TrackDefinition, key: String): Double {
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
      // ----------------------------------------------------------------------
      // 0: FAST SMOOTH MAP + CUSTOM TRACK/STAGE DROPPER + GO TO LOCATION
      // ----------------------------------------------------------------------
      0 -> {
        Column(
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
          verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
          // Track Header + Location Jump Buttons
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
                  modifier = Modifier.clickable {
                    reverseDir = !reverseDir
                    if (linked) onSendCmd(PhoneRemoteOpcode.TOGGLE_REVERSE, 0)
                  },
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
                      onClick = {
                        selectedTrackId = lay.id
                        placeMode = ""
                      },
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
                    onClick = {
                      autoSyncGroup = !autoSyncGroup
                      statusBanner = if (autoSyncGroup) {
                        "Edits auto-apply to all ${siblingLayouts.size} layouts of $curGrp"
                      } else {
                        "Editing single layout only"
                      }
                    },
                  )
                  SmallChip(
                    text = "APPLY TO ALL (${siblingLayouts.size})",
                    bg = Color(0xFF3B2604),
                    fg = HudAmber,
                    onClick = {
                      val cur = selectedTrack ?: return@SmallChip
                      val editable = ensureEditableCustomTrack(cur)
                      val (propagated, cnt) = TrackRepository.applyEditsToGroup(editable, tracks)
                      tracks = propagated
                      TrackRepository.saveCustomTracks(context, propagated)
                      statusBanner = "Propagated edits to $cnt sibling layout(s) in $curGrp ✓"
                    },
                  )
                  SmallChip(
                    text = "⬆ SYNC GROUP (${siblingLayouts.size})",
                    bg = Color(0xFF082F49),
                    fg = HudCyan,
                    onClick = {
                      val cur = selectedTrack ?: return@SmallChip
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
                  onClick = { subTab = 2 },
                )
                SmallChip(
                  text = "📍 PHONE",
                  bg = Color(0xFF0B2545),
                  fg = Color(0xFF60A5FA),
                  onClick = { onGoToPhoneLocation() },
                )
                SmallChip(
                  text = if (tel.gpsFixOk || kotlin.math.abs(tel.gpsLat) > 1e-5) {
                    "📡 HUD (${tel.sats})"
                  } else {
                    "📡 HUD"
                  },
                  bg = Color(0xFF292004),
                  fg = Color(0xFFFACC15),
                  onClick = { onGoToHudLocation() },
                )
                SmallChip(
                  text = "ALL TRACKS",
                  bg = Color(0xFF082F49),
                  fg = HudCyan,
                  onClick = { subTab = 1 },
                )
                SmallChip(
                  text = if (showEdges) "✓ EDGES" else "EDGES OFF",
                  bg = if (showEdges) Color(0xFF1E293B) else HudPanelAlt,
                  fg = if (showEdges) HudText else HudMuted,
                  onClick = { showEdges = !showEdges },
                )
                SmallChip(
                  text = if (showPit) "✓ PIT VIEW" else "PIT OFF",
                  bg = if (showPit) Color(0xFF3B2604) else HudPanelAlt,
                  fg = if (showPit) HudAmber else HudMuted,
                  onClick = { showPit = !showPit },
                )
                SmallChip(
                  text = String.format(Locale.US, "LIM +%.1fm", strictMarginM),
                  bg = Color(0xFF2E1018),
                  fg = HudRose,
                  onClick = {
                    strictMarginM = when {
                      strictMarginM < 0.5 -> 1.5
                      strictMarginM < 2.5 -> 3.5
                      else -> 0.0
                    }
                  },
                )
              }
            }
          }

          // Interactive Map (requestDisallowInterceptTouchEvent stops Compose scroll stealing pan!)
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
                      mapReady = true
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
                  mapWebView = this
                }
              },
              modifier = Modifier.fillMaxSize(),
            )
          }

          // Drop Custom Track/Stage & Gate Placement Controls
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
              onClick = {
                createStageDefault = false
                showCreateDialog = true
              },
            )
            SmallChip(
              text = "+ STAGE",
              bg = Color(0xFF3B2604),
              fg = HudAmber,
              onClick = {
                createStageDefault = true
                showCreateDialog = true
              },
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
                onClick = {
                  selectedGateKey = mode
                  placeMode = if (isPick) "" else mode
                },
              )
            }
            val isPathPick = placeMode == "PATH"
            SmallChip(
              text = if (isPathPick) "✓ DONE SHAPE" else "✎ DRAW SHAPE",
              bg = if (isPathPick) Color(0xFF082F49) else HudPanelAlt,
              fg = if (isPathPick) HudCyan else HudText,
              onClick = { placeMode = if (isPathPick) "" else "PATH" },
            )
            val isPitPick = placeMode == "PIT_PATH"
            SmallChip(
              text = if (isPitPick) "✓ DONE PIT" else "✎ DRAW PIT",
              bg = if (isPitPick) Color(0xFF3B2604) else HudPanelAlt,
              fg = if (isPitPick) HudAmber else HudText,
              onClick = { placeMode = if (isPitPick) "" else "PIT_PATH" },
            )
            val curShapeTrk = selectedTrack
            if (curShapeTrk != null && curShapeTrk.path.isNotEmpty()) {
              SmallChip(
                text = "UNDO PT",
                bg = HudPanelAlt,
                fg = HudAmber,
                onClick = {
                  val editable = ensureEditableCustomTrack(curShapeTrk)
                  val nextW = if (editable.pathWidths.size == editable.path.size) editable.pathWidths.dropLast(1) else editable.pathWidths
                  val updated = editable.copy(path = editable.path.dropLast(1), pathWidths = nextW)
                  commitTrackEdit(curShapeTrk, updated)
                  statusBanner = "Removed shape point (${updated.path.size} left)"
                },
              )
              SmallChip(
                text = "CLR SHAPE",
                bg = HudPanelAlt,
                fg = HudRose,
                onClick = {
                  val editable = ensureEditableCustomTrack(curShapeTrk)
                  val updated = editable.copy(path = emptyList(), pathWidths = emptyList())
                  commitTrackEdit(curShapeTrk, updated)
                  statusBanner = "Cleared custom shape polyline"
                },
              )
            }
            if (curShapeTrk != null && curShapeTrk.pitPath.isNotEmpty()) {
              SmallChip(
                text = "UNDO PIT",
                bg = HudPanelAlt,
                fg = HudAmber,
                onClick = {
                  val editable = ensureEditableCustomTrack(curShapeTrk)
                  val updated = editable.copy(pitPath = editable.pitPath.dropLast(1))
                  commitTrackEdit(curShapeTrk, updated)
                  statusBanner = "Removed pit point (${updated.pitPath.size} left)"
                },
              )
              SmallChip(
                text = "CLR PIT",
                bg = HudPanelAlt,
                fg = HudRose,
                onClick = {
                  val editable = ensureEditableCustomTrack(curShapeTrk)
                  val updated = editable.copy(pitPath = emptyList(), pitIn = null, pitOut = null)
                  commitTrackEdit(curShapeTrk, updated)
                  statusBanner = "Cleared pit lane & gates"
                },
              )
            }
            SmallChip(
              text = "⬆ UPLOAD S/F",
              bg = if (linked) Color(0xFF052E23) else HudPanelAlt,
              fg = if (linked) HudEmerald else HudMuted,
              onClick = {
                val trk = selectedTrack
                if (trk != null) {
                  uploadStartFinishGateToHud(trk)
                } else {
                  statusBanner = "Select or create a track and drop S/F first"
                }
              },
            )
            if (selectedTrack?.isCustom == true) {
              SmallChip(
                text = "⬆ SYNC HUD",
                bg = Color(0xFF082F49),
                fg = HudCyan,
                onClick = {
                  val trk = selectedTrack
                  onUploadCustomTrack(
                    TrackRepository.firmwareFileNameFor(trk),
                    TrackRepository.toFirmwareCustomJson(trk),
                  )
                  statusBanner = if (linked) "Pushed ${trk.name} to HUD" else "Saved locally; connect HUD to sync"
                },
              )
              SmallChip(
                text = "DELETE",
                bg = Color(0xFF3F0D1C),
                fg = HudRose,
                onClick = {
                  val rem = tracks.filter { it.id != selectedTrack.id }
                  tracks = rem
                  TrackRepository.saveCustomTracks(context, rem)
                  selectedTrackId = rem.firstOrNull()?.id ?: ""
                  placeMode = ""
                  statusBanner = "Deleted custom track"
                },
              )
            } else if (linked) {
              SmallChip(
                text = "OPEN HUD MAP",
                bg = Color(0xFF052E23),
                fg = HudEmerald,
                onClick = { onSendCmd(PhoneRemoteOpcode.OPEN_TRACK_MAP, 0) },
              )
            }
          }

          // Gate List Card
          val trk = selectedTrack
          if (trk != null) {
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
                    onClick = { selectedGateKey = "SF" },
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
                    onClick = { selectedGateKey = origKey },
                  )
                }
                trk.fin?.let { g ->
                  GateRow(
                    label = "FIN",
                    g = g,
                    accent = HudRose,
                    selected = selectedGateKey == "FIN",
                    onClick = { selectedGateKey = "FIN" },
                  )
                }
                trk.pitIn?.let { g ->
                  GateRow(
                    label = "PIT IN",
                    g = g,
                    accent = HudAmber,
                    selected = selectedGateKey == "PIT_IN",
                    onClick = { selectedGateKey = "PIT_IN" },
                  )
                }
                trk.pitOut?.let { g ->
                  GateRow(
                    label = "PIT OUT",
                    g = g,
                    accent = HudEmerald,
                    selected = selectedGateKey == "PIT_OUT",
                    onClick = { selectedGateKey = "PIT_OUT" },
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
                      onValueChange = { deg -> updateGateHeading(trk, selectedGateKey, deg.toDouble()) },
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
                          onClick = { updateGateHeading(trk, selectedGateKey, selGate.heading + delta) },
                        )
                      }
                      SmallChip(
                        text = "AUTO ALIGN",
                        bg = Color(0xFF082F49),
                        fg = HudCyan,
                        onClick = {
                          val autoDeg = computeAutoGateHeading(trk, selectedGateKey)
                          updateGateHeading(trk, selectedGateKey, autoDeg)
                          statusBanner = "Auto-aligned $shownGateLbl to ${Math.round(autoDeg)}°"
                        },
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
                      onValueChange = { hw -> updateGateHalfWidth(trk, selectedGateKey, hw.toDouble()) },
                      valueRange = 3f..30f,
                      colors = SliderDefaults.colors(
                        thumbColor = HudAmber,
                        activeTrackColor = HudAmber,
                        inactiveTrackColor = HudBorder,
                      ),
                    )
                    if (selectedGateKey == "SF" || selectedGateKey == "FIN") {
                      Button(
                        onClick = { uploadStartFinishGateToHud(trk) },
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
                  onValueChange = { w -> updateTrackAndPitSettings(trk, newWidthM = w.toDouble()) },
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
                  onValueChange = { pw -> updateTrackAndPitSettings(trk, newPitWidthM = pw.toDouble()) },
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
                      onClick = { updateTrackAndPitSettings(trk, newPitSpeedKph = spd) },
                    )
                  }
                }
              }
            }
          }
        }
      }

      // ----------------------------------------------------------------------
      // 1: ALL TRACKS & STAGES -> TAPPING OPENS MAP SUB-TAB
      // ----------------------------------------------------------------------
      1 -> {
        Column(
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth(),
          verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
          Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalAlignment = Alignment.CenterVertically,
          ) {
            OutlinedTextField(
              value = searchQuery,
              onValueChange = { searchQuery = it },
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
              onClick = {
                createStageDefault = false
                showCreateDialog = true
              },
              colors = ButtonDefaults.buttonColors(containerColor = HudEmerald, contentColor = Color(0xFF05130E)),
              contentPadding = PaddingValues(horizontal = 10.dp, vertical = 12.dp),
              shape = RoundedCornerShape(10.dp),
            ) { Text("+ TRK", fontWeight = FontWeight.ExtraBold, fontSize = 11.5.sp) }
            Button(
              onClick = {
                createStageDefault = true
                showCreateDialog = true
              },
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
                modifier = Modifier.clickable { seriesFilter = cat },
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
                        .clickable {
                          expandedGroups = if (expandedGroups.contains(grpKey)) {
                            expandedGroups - grpKey
                          } else {
                            expandedGroups + grpKey
                          }
                        }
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
                              .clickable {
                                selectedTrackId = trk.id
                                placeMode = ""
                                subTab = 0
                              },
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
                    .clickable {
                      selectedTrackId = trk.id
                      placeMode = ""
                      subTab = 0
                    },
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

      // ----------------------------------------------------------------------
      // 2: SYNCHRONIZED DRIVER & STINT CUSTOMIZATION
      // ----------------------------------------------------------------------
      else -> {
        Column(
          modifier = Modifier
            .weight(1f)
            .fillMaxWidth()
            .verticalScroll(rememberScrollState()),
          verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
          Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
          ) {
            Button(
              onClick = {
                onUploadDrivers(TrackRepository.serializeDriversJson(activeDriverIdx, drivers))
                if (linked) onSendCmd(PhoneRemoteOpcode.SELECT_DRIVER, activeDriverIdx)
                statusBanner = if (linked) "Syncing drivers -> T4S3_HUD..." else "Connect HUD to push drivers"
              },
              enabled = linked,
              colors = ButtonDefaults.buttonColors(containerColor = HudCyan, contentColor = Color(0xFF04121D)),
              shape = RoundedCornerShape(10.dp),
              modifier = Modifier.weight(1f),
            ) {
              Text("⬆ PUSH TO HUD", fontWeight = FontWeight.ExtraBold, fontSize = 12.sp)
            }
            OutlinedButton(
              onClick = {
                onDownloadHudData()
                statusBanner = "Pulling DRIVERS.JSN from HUD via BLE..."
              },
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
                  onClick = {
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
                  colors = ButtonDefaults.buttonColors(containerColor = HudEmerald, contentColor = Color(0xFF05130E)),
                  shape = RoundedCornerShape(8.dp),
                ) {
                  Text(if (linked) "SAVE & SYNC" else "SAVE", fontWeight = FontWeight.ExtraBold, fontSize = 12.sp)
                }
              }
              Button(
                onClick = {
                  onUploadDrivers(TrackRepository.serializeDriversJson(activeDriverIdx, drivers))
                  onSendCmd(PhoneRemoteOpcode.HAND_TO_FRIEND, activeDriverIdx)
                  statusBanner = "Handed HUD to ${activeDriver.name} (Friends Mode LOCKED)"
                },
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
                .clickable {
                  driversState = idx to drivers
                  TrackRepository.saveDrivers(context, idx, drivers)
                  if (linked) {
                    onSendCmd(PhoneRemoteOpcode.SELECT_DRIVER, idx)
                    statusBanner = "Selected ${drv.name} on HUD"
                  }
                },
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
    }
  }

  if (showCreateDialog) {
    var newName by remember { mutableStateOf("") }
    var isOpenStage by remember(createStageDefault) { mutableStateOf(createStageDefault) }
    AlertDialog(
      onDismissRequest = { showCreateDialog = false },
      containerColor = HudPanel,
      title = {
        Text(
          text = if (isOpenStage) "New Custom Stage (Start + Finish)" else "New Custom Circuit Track (S/F)",
          color = HudText,
          fontWeight = FontWeight.Bold,
          fontSize = 16.sp,
        )
      },
      text = {
        Column(verticalArrangement = Arrangement.spacedBy(10.dp)) {
          OutlinedTextField(
            value = newName,
            onValueChange = { newName = it.take(20).uppercase(Locale.US) },
            placeholder = { Text(if (isOpenStage) "E.G. COLLSEROLA STAGE" else "E.G. KARTING CLUB", color = HudMuted) },
            singleLine = true,
            colors = OutlinedTextFieldDefaults.colors(
              focusedBorderColor = HudEmerald,
              unfocusedBorderColor = HudBorder,
              focusedTextColor = HudText,
              unfocusedTextColor = HudText,
            ),
          )
          Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically,
          ) {
            Text(
              text = if (isOpenStage) "Point-to-Point Stage (Start + Finish)" else "Closed Track (S/F Loop)",
              color = HudText,
              fontSize = 12.5.sp,
            )
            Switch(
              checked = isOpenStage,
              onCheckedChange = { isOpenStage = it },
              colors = SwitchDefaults.colors(checkedThumbColor = HudText, checkedTrackColor = HudAmber),
            )
          }
        }
      },
      confirmButton = {
        Button(
          onClick = {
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
          colors = ButtonDefaults.buttonColors(containerColor = HudEmerald, contentColor = Color(0xFF05130E)),
        ) { Text("CREATE & DROP", fontWeight = FontWeight.Bold) }
      },
      dismissButton = {
        TextButton(onClick = { showCreateDialog = false }) {
          Text("CANCEL", color = HudMuted)
        }
      },
    )
  }
}

@Composable
private fun SmallChip(text: String, bg: Color, fg: Color, onClick: () -> Unit) {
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
private fun GateRow(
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

private fun formatLapTime(sec: Double): String {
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
