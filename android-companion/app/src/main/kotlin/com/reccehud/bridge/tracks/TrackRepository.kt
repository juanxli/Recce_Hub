package com.reccehud.bridge.tracks

import android.content.Context
import java.io.File
import java.util.Locale

data class TrackGatePoint(
  val lat: Double,
  val lon: Double,
  val heading: Double = 0.0,
  val halfWidthM: Double = 16.0,
  val targetSec: Double = 0.0,
)

data class TrackDefinition(
  val id: String,
  val name: String,
  val group: String = "",
  val layout: String = "",
  val series: List<String> = emptyList(),
  val lengthKm: Double = 0.0,
  val targetLapSec: Double = 0.0,
  val sf: TrackGatePoint? = null,
  val fin: TrackGatePoint? = null,
  val sectors: List<TrackGatePoint> = emptyList(),
  val path: List<Pair<Double, Double>> = emptyList(),
  val isCustom: Boolean = false,
  val isStage: Boolean = false,
  val widthM: Double = 12.0,
  val offTrackM: Double = 8.0,
  val pathWidths: List<Pair<Double, Double>> = emptyList(),
  val pitSpeedKph: Int = 60,
  val pitWidthM: Double = 8.0,
  val pitIn: TrackGatePoint? = null,
  val pitOut: TrackGatePoint? = null,
  val pitPath: List<Pair<Double, Double>> = emptyList(),
) {
  fun toMapJson(reverse: Boolean = false): String = buildString {
    append('{')
    append("\"id\":").append(MiniJson.quote(id))
    append(",\"name\":").append(MiniJson.quote(name))
    if (group.isNotBlank()) append(",\"group\":").append(MiniJson.quote(group))
    if (layout.isNotBlank()) append(",\"layout\":").append(MiniJson.quote(layout))
    append(",\"reverse\":").append(reverse)
    append(",\"type\":").append(MiniJson.quote(if (isStage) "stage" else "track"))
    append(",\"custom\":").append(isCustom)
    append(",\"length_km\":").append(formatNum(lengthKm))
    append(",\"target_lap_sec\":").append(formatNum(targetLapSec))
    append(",\"width_m\":").append(String.format(Locale.US, "%.1f", widthM))
    append(",\"off_track_m\":").append(String.format(Locale.US, "%.1f", offTrackM))
    if (sf != null) append(",\"sf\":").append(gateToJson(sf))
    if (fin != null) append(",\"fin\":").append(gateToJson(fin))
    append(",\"sectors\":[")
    sectors.forEachIndexed { idx, g ->
      if (idx > 0) append(',')
      append(gateToJson(g))
    }
    append(']')
    if (path.isNotEmpty()) {
      val hasW = pathWidths.size == path.size
      append(",\"path\":[")
      path.forEachIndexed { idx, (lat, lon) ->
        if (idx > 0) append(',')
        append('[').append(String.format(Locale.US, "%.6f", lat))
        append(',').append(String.format(Locale.US, "%.6f", lon))
        if (hasW) {
          append(',').append(String.format(Locale.US, "%.1f", pathWidths[idx].first))
          append(',').append(String.format(Locale.US, "%.1f", pathWidths[idx].second))
        }
        append(']')
      }
      append(']')
    }
    if (pitPath.isNotEmpty() || pitIn != null || pitOut != null) {
      append(",\"pit_speed_kph\":").append(pitSpeedKph)
      append(",\"pit_width_m\":").append(String.format(Locale.US, "%.1f", pitWidthM))
      if (pitIn != null) append(",\"pit_in\":").append(gateToJson(pitIn))
      if (pitOut != null) append(",\"pit_out\":").append(gateToJson(pitOut))
      if (pitPath.isNotEmpty()) {
        append(",\"pit_path\":[")
        pitPath.forEachIndexed { idx, (lat, lon) ->
          if (idx > 0) append(',')
          append('[').append(String.format(Locale.US, "%.6f", lat))
          append(',').append(String.format(Locale.US, "%.6f", lon)).append(']')
        }
        append(']')
      }
    }
    append('}')
  }

  private fun gateToJson(g: TrackGatePoint): String = buildString {
    append("{\"lat\":").append(String.format(Locale.US, "%.6f", g.lat))
    append(",\"lon\":").append(String.format(Locale.US, "%.6f", g.lon))
    append(",\"heading\":").append(formatNum(g.heading))
    append(",\"half_width_m\":").append(formatNum(g.halfWidthM))
    append(",\"target_sec\":").append(formatNum(g.targetSec))
    append('}')
  }

  private fun formatNum(v: Double): String = String.format(Locale.US, "%.3f", v)
}

data class DriverProfileUi(
  val index: Int,
  val name: String,
  val tag: String,
  val stintCount: Int = 1,
  val validLaps: Int = 0,
  val bestLapSec: Double = 0.0,
)

/**
 * Self-contained pure-Kotlin JSON parser & string escaper so TrackRepository works
 * identically both on Android runtime and in local JVM unit tests without org.json mocks.
 */
internal object MiniJson {
  fun quote(s: String): String = buildString(s.length + 4) {
    append('"')
    for (ch in s) {
      when (ch) {
        '\\' -> append("\\\\")
        '"' -> append("\\\"")
        '\n' -> append("\\n")
        '\r' -> append("\\r")
        '\t' -> append("\\t")
        else -> if (ch.code < 0x20) append(String.format(Locale.US, "\\u%04x", ch.code)) else append(ch)
      }
    }
    append('"')
  }

  fun parse(text: String): Any? {
    val p = Parser(text)
    val v = p.readValue()
    p.skipWs()
    return v
  }

  private class Parser(private val s: String) {
    var i = 0

    fun skipWs() {
      while (i < s.length && s[i].isWhitespace()) i++
    }

    fun readValue(): Any? {
      skipWs()
      if (i >= s.length) return null
      return when (s[i]) {
        '{' -> readObject()
        '[' -> readArray()
        '"' -> readString()
        't', 'f' -> readBool()
        'n' -> {
          if (s.startsWith("null", i)) { i += 4; null } else throw IllegalArgumentException("Bad literal at $i")
        }
        '-', in '0'..'9' -> readNumber()
        else -> throw IllegalArgumentException("Unexpected '${s[i]}' at $i")
      }
    }

    private fun readObject(): Map<String, Any?> {
      val map = LinkedHashMap<String, Any?>()
      i++ // '{'
      skipWs()
      if (i < s.length && s[i] == '}') { i++; return map }
      while (i < s.length) {
        skipWs()
        val key = readString()
        skipWs()
        if (i >= s.length || s[i] != ':') throw IllegalArgumentException("Expected ':' at $i")
        i++
        map[key] = readValue()
        skipWs()
        if (i < s.length && s[i] == ',') { i++; continue }
        if (i < s.length && s[i] == '}') { i++; break }
        throw IllegalArgumentException("Expected ',' or '}' at $i")
      }
      return map
    }

    private fun readArray(): List<Any?> {
      val list = ArrayList<Any?>()
      i++ // '['
      skipWs()
      if (i < s.length && s[i] == ']') { i++; return list }
      while (i < s.length) {
        list.add(readValue())
        skipWs()
        if (i < s.length && s[i] == ',') { i++; continue }
        if (i < s.length && s[i] == ']') { i++; break }
        throw IllegalArgumentException("Expected ',' or ']' at $i")
      }
      return list
    }

  private fun readString(): String {
      i++ // '"'
      val sb = StringBuilder()
      while (i < s.length) {
        val c = s[i++]
        when (c) {
          '"' -> return sb.toString()
          '\\' -> {
            if (i >= s.length) break
            when (val esc = s[i++]) {
              '"', '\\', '/' -> sb.append(esc)
              'b' -> sb.append('\b')
              'f' -> sb.append('\u000C')
              'n' -> sb.append('\n')
              'r' -> sb.append('\r')
              't' -> sb.append('\t')
              'u' -> {
                if (i + 4 <= s.length) {
                  sb.append(s.substring(i, i + 4).toInt(16).toChar())
                  i += 4
                }
              }
              else -> sb.append(esc)
            }
          }
          else -> sb.append(c)
        }
      }
      return sb.toString()
    }

    private fun readBool(): Boolean {
      return if (s.startsWith("true", i)) {
        i += 4; true
      } else if (s.startsWith("false", i)) {
        i += 5; false
      } else {
        throw IllegalArgumentException("Bad bool at $i")
      }
    }

    private fun readNumber(): Number {
      val start = i
      while (i < s.length && (s[i] in '0'..'9' || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) {
        i++
      }
      val raw = s.substring(start, i)
      return raw.toDouble()
    }
  }
}

object TrackRepository {
  private const val CUSTOM_TRACKS_FILE = "custom_tracks.json"
  private const val DRIVERS_FILE = "drivers_local.json"

  private fun Map<*, *>.str(vararg keys: String): String? {
    for (k in keys) {
      val v = this[k]
      if (v is String) return v
    }
    return null
  }

  private fun Map<*, *>.dbl(vararg keys: String, default: Double = 0.0): Double {
    for (k in keys) {
      val v = this[k]
      if (v is Number) return v.toDouble()
    }
    return default
  }

  private fun Map<*, *>.bool(vararg keys: String, default: Boolean = false): Boolean {
    for (k in keys) {
      val v = this[k]
      if (v is Boolean) return v
    }
    return default
  }

  private fun parseGate(raw: Any?): TrackGatePoint? {
    val obj = raw as? Map<*, *> ?: return null
    var lat = obj.dbl("lat", default = Double.NaN)
    var lon = obj.dbl("lon", default = Double.NaN)
    var halfW = obj.dbl("half_width_m", default = Double.NaN)
    if (lat.isNaN() || lon.isNaN()) {
      val lat1 = obj.dbl("lat1", default = Double.NaN)
      val lon1 = obj.dbl("lon1", default = Double.NaN)
      val lat2 = obj.dbl("lat2", default = Double.NaN)
      val lon2 = obj.dbl("lon2", default = Double.NaN)
      if (!lat1.isNaN() && !lon1.isNaN() && !lat2.isNaN() && !lon2.isNaN()) {
        lat = (lat1 + lat2) * 0.5
        lon = (lon1 + lon2) * 0.5
        if (halfW.isNaN()) {
          halfW = (haversineMeters(lat1, lon1, lat2, lon2) * 0.5).coerceIn(4.0, 40.0)
        }
      }
    }
    if (lat.isNaN() || lon.isNaN() || (lat == 0.0 && lon == 0.0)) return null
    return TrackGatePoint(
      lat = lat,
      lon = lon,
      heading = obj.dbl("heading", default = 0.0),
      halfWidthM = if (halfW.isNaN()) 16.0 else halfW,
      targetSec = obj.dbl("target_sec", default = 0.0),
    )
  }

  private fun parseTrackMap(obj: Map<*, *>, forceCustom: Boolean = false): TrackDefinition? {
    val id = obj.str("id").orEmpty().trim()
    val name = obj.str("name").orEmpty().ifEmpty { id }.trim()
    val group = obj.str("group").orEmpty().trim()
    val layout = obj.str("layout").orEmpty().trim()
    if (id.isEmpty() && name.isEmpty()) return null

    val seriesList = when (val rawSeries = obj["series"]) {
      is List<*> -> rawSeries.mapNotNull { (it as? String)?.trim()?.takeIf { s -> s.isNotEmpty() } }
      is String -> rawSeries.split(",").map { it.trim() }.filter { it.isNotEmpty() }
      else -> emptyList()
    }
    val widthM = obj.dbl("width_m", default = 12.0).coerceIn(4.0, 40.0)
    val offTrackM = obj.dbl("off_track_m", default = widthM * 0.5 + 1.5).coerceIn(3.0, 45.0)
    val defHalfW = (widthM * 0.5).coerceIn(2.0, 20.0)
    val sectors = (obj["sectors"] as? List<*>)?.mapNotNull { parseGate(it) } ?: emptyList()
    val sf = parseGate(obj["sf"])
    val fin = parseGate(obj["fin"])
    val (pathPts, pathWidths) = parsePathWithWidths(obj["path"], defHalfW)
    val pitIn = parseGate(obj["pit_in"])
    val pitOut = parseGate(obj["pit_out"])
    val pitPath = parsePathList(obj["pit_path"])
    val pitSpeedKph = obj.dbl("pit_speed_kph", default = 60.0).toInt().coerceIn(20, 120)
    val pitWidthM = obj.dbl("pit_width_m", default = 8.0).coerceIn(3.0, 24.0)
    val isCustom = forceCustom ||
      obj.bool("custom", "isCustom") ||
      seriesList.any { it.equals("CUSTOM", ignoreCase = true) } ||
      id.startsWith("CUST")
    val isStage = obj.bool("stage", "isStage") || fin != null || (obj.str("type") == "stage")

    return TrackDefinition(
      id = id.ifEmpty { name.uppercase(Locale.US).replace(Regex("[^A-Z0-9]+"), "_").take(18) },
      name = name.ifEmpty { id },
      group = group,
      layout = layout,
      series = if (isCustom && seriesList.none { it.equals("CUSTOM", ignoreCase = true) }) {
        listOf("CUSTOM") + seriesList
      } else {
        seriesList
      },
      lengthKm = obj.dbl("length_km", default = 0.0),
      targetLapSec = obj.dbl("target_lap_sec", default = 0.0),
      sf = sf,
      fin = fin,
      sectors = sectors,
      path = pathPts,
      isCustom = isCustom,
      isStage = isStage,
      widthM = widthM,
      offTrackM = offTrackM,
      pathWidths = pathWidths,
      pitSpeedKph = pitSpeedKph,
      pitWidthM = pitWidthM,
      pitIn = pitIn,
      pitOut = pitOut,
      pitPath = pitPath,
    )
  }

  private fun parsePathWithWidths(
    raw: Any?,
    defHalfW: Double,
  ): Pair<List<Pair<Double, Double>>, List<Pair<Double, Double>>> {
    val arr = raw as? List<*> ?: return emptyList<Pair<Double, Double>>() to emptyList()
    val pts = ArrayList<Pair<Double, Double>>(arr.size)
    val widths = ArrayList<Pair<Double, Double>>(arr.size)
    var anyWidths = false
    for (item in arr) {
      when (item) {
        is List<*> -> {
          if (item.size >= 2) {
            val lat = (item[0] as? Number)?.toDouble() ?: Double.NaN
            val lon = (item[1] as? Number)?.toDouble() ?: Double.NaN
            if (!lat.isNaN() && !lon.isNaN() && (lat != 0.0 || lon != 0.0)) {
              pts.add(lat to lon)
              val wl = (item.getOrNull(2) as? Number)?.toDouble()
              val wr = (item.getOrNull(3) as? Number)?.toDouble()
              if (wl != null && wr != null) anyWidths = true
              widths.add(((wl ?: defHalfW).coerceIn(1.5, 25.0)) to ((wr ?: defHalfW).coerceIn(1.5, 25.0)))
            }
          }
        }
        is Map<*, *> -> {
          val lat = item.dbl("lat", default = Double.NaN)
          val lon = item.dbl("lon", default = Double.NaN)
          if (!lat.isNaN() && !lon.isNaN() && (lat != 0.0 || lon != 0.0)) {
            pts.add(lat to lon)
            widths.add(defHalfW to defHalfW)
          }
        }
      }
    }
    return pts to (if (anyWidths) widths else emptyList())
  }

  private fun parsePathList(raw: Any?): List<Pair<Double, Double>> {
    val arr = raw as? List<*> ?: return emptyList()
    val out = ArrayList<Pair<Double, Double>>(arr.size)
    for (item in arr) {
      when (item) {
        is List<*> -> {
          if (item.size >= 2) {
            val lat = (item[0] as? Number)?.toDouble() ?: Double.NaN
            val lon = (item[1] as? Number)?.toDouble() ?: Double.NaN
            if (!lat.isNaN() && !lon.isNaN() && (lat != 0.0 || lon != 0.0)) {
              out.add(lat to lon)
            }
          }
        }
        is Map<*, *> -> {
          val lat = item.dbl("lat", default = Double.NaN)
          val lon = item.dbl("lon", default = Double.NaN)
          if (!lat.isNaN() && !lon.isNaN() && (lat != 0.0 || lon != 0.0)) {
            out.add(lat to lon)
          }
        }
      }
    }
    return out
  }

  fun parseTrackJson(json: String, isCustom: Boolean = false): TrackDefinition? = try {
    val obj = MiniJson.parse(json) as? Map<*, *> ?: return null
    parseTrackMap(obj, forceCustom = isCustom)
  } catch (_: Exception) {
    null
  }

  fun parseTracksIndexJson(json: String): List<TrackDefinition> = try {
    val arr = MiniJson.parse(json) as? List<*> ?: return emptyList()
    arr.mapNotNull { item -> (item as? Map<*, *>)?.let { parseTrackMap(it) } }
  } catch (_: Exception) {
    emptyList()
  }

  fun loadAllTracks(context: Context, downloadedCustomJsons: List<String> = emptyList()): List<TrackDefinition> {
    val byId = LinkedHashMap<String, TrackDefinition>()
    val bundledJson = try {
      context.assets.open("tracks/tracks_index.json").bufferedReader().use { it.readText() }
    } catch (_: Exception) {
      "[]"
    }
    parseTracksIndexJson(bundledJson).forEach { byId[it.id] = it }

    val customFile = File(context.filesDir, CUSTOM_TRACKS_FILE)
    if (customFile.exists()) {
      try {
        parseTracksIndexJson(customFile.readText()).forEach {
          byId[it.id] = it.copy(isCustom = true)
        }
      } catch (_: Exception) {}
    }

    downloadedCustomJsons.forEach { raw ->
      parseTrackJson(raw, isCustom = true)?.let { trk ->
        byId[trk.id] = trk.copy(isCustom = true)
      }
    }

    return byId.values.toList()
  }

  fun saveCustomTracks(context: Context, customTracks: List<TrackDefinition>) {
    val body = buildString {
      append('[')
      var first = true
      customTracks.filter { it.isCustom }.forEach { trk ->
        if (!first) append(',')
        first = false
        val base = trk.toMapJson(false)
        append(base.dropLast(1))
        append(",\"series\":").append(MiniJson.quote(trk.series.joinToString(",")))
        append(",\"custom\":true,\"stage\":").append(trk.isStage).append('}')
      }
      append(']')
    }
    try {
      File(context.filesDir, CUSTOM_TRACKS_FILE).writeText(body)
    } catch (_: Exception) {}
  }

  fun defaultDrivers(): List<DriverProfileUi> = (0 until 16).map { i ->
    DriverProfileUi(
      index = i,
      name = "DRIVER ${i + 1}",
      tag = if (i < 9) "D0${i + 1}" else "D${i + 1}",
      stintCount = 1,
      validLaps = 0,
      bestLapSec = 0.0,
    )
  }

  fun parseDriversJson(json: String): Pair<Int, List<DriverProfileUi>> {
    val defaults = defaultDrivers().toMutableList()
    var active = 0
    try {
      val parsed = MiniJson.parse(json)
      val arr: List<*>? = when (parsed) {
        is List<*> -> parsed
        is Map<*, *> -> {
          active = parsed.dbl("activeDriverIdx", "active_driver", "active", default = 0.0).toInt().coerceIn(0, 15)
          (parsed["drivers"] ?: parsed["profiles"]) as? List<*>
        }
        else -> null
      }
      if (arr != null) {
        val count = minOf(16, arr.size)
        for (i in 0 until count) {
          val o = arr[i] as? Map<*, *> ?: continue
          defaults[i] = DriverProfileUi(
            index = i,
            name = o.str("name").orEmpty().ifBlank { defaults[i].name }.take(15),
            tag = o.str("tag").orEmpty().ifBlank { defaults[i].tag }.uppercase(Locale.US).take(3),
            stintCount = o.dbl("stintCount", "stint", default = 1.0).toInt().coerceAtLeast(1),
            validLaps = o.dbl("validLaps", "valid_laps", "laps", default = 0.0).toInt().coerceAtLeast(0),
            bestLapSec = o.dbl("bestLapSec", "best_lap", "best_lap_sec", default = 0.0).coerceAtLeast(0.0),
          )
        }
      }
    } catch (_: Exception) {}
    return active to defaults
  }

  fun serializeDriversJson(activeIdx: Int, drivers: List<DriverProfileUi>): String = buildString {
    append("{\n  \"activeDriverIdx\": ").append(activeIdx.coerceIn(0, 15)).append(",\n  \"drivers\": [\n")
    drivers.take(16).forEachIndexed { idx, d ->
      if (idx > 0) append(",\n")
      append("    {\"name\":").append(MiniJson.quote(d.name.take(15)))
      append(",\"tag\":").append(MiniJson.quote(d.tag.uppercase(Locale.US).take(3)))
      append(",\"stintCount\":").append(d.stintCount.coerceAtLeast(1))
      append(",\"validLaps\":").append(d.validLaps.coerceAtLeast(0))
      append(",\"bestLapSec\":").append(String.format(Locale.US, "%.2f", d.bestLapSec.coerceAtLeast(0.0)))
      append('}')
    }
    append("\n  ]\n}")
  }

  fun loadDrivers(context: Context, downloadedDriversJson: String? = null): Pair<Int, List<DriverProfileUi>> {
    if (!downloadedDriversJson.isNullOrBlank()) {
      val parsed = parseDriversJson(downloadedDriversJson)
      saveDrivers(context, parsed.first, parsed.second)
      return parsed
    }
    val f = File(context.filesDir, DRIVERS_FILE)
    if (f.exists()) {
      try {
        return parseDriversJson(f.readText())
      } catch (_: Exception) {}
    }
    return 0 to defaultDrivers()
  }

  fun saveDrivers(context: Context, activeIdx: Int, drivers: List<DriverProfileUi>) {
    try {
      File(context.filesDir, DRIVERS_FILE).writeText(serializeDriversJson(activeIdx, drivers))
    } catch (_: Exception) {}
  }

  fun haversineMeters(lat1: Double, lon1: Double, lat2: Double, lon2: Double): Double {
    val r = 6371000.0
    val dLat = Math.toRadians(lat2 - lat1)
    val dLon = Math.toRadians(lon2 - lon1)
    val a = kotlin.math.sin(dLat / 2) * kotlin.math.sin(dLat / 2) +
      kotlin.math.cos(Math.toRadians(lat1)) * kotlin.math.cos(Math.toRadians(lat2)) *
      kotlin.math.sin(dLon / 2) * kotlin.math.sin(dLon / 2)
    return 2.0 * r * kotlin.math.atan2(kotlin.math.sqrt(a), kotlin.math.sqrt((1.0 - a).coerceAtLeast(0.0)))
  }

  fun normalizeHeadingDeg(deg: Double): Double {
    val m = deg % 360.0
    return if (m < 0.0) m + 360.0 else m
  }

  fun computeBearingDeg(lat1: Double, lon1: Double, lat2: Double, lon2: Double): Double {
    val phi1 = Math.toRadians(lat1)
    val phi2 = Math.toRadians(lat2)
    val dLon = Math.toRadians(lon2 - lon1)
    val y = kotlin.math.sin(dLon) * kotlin.math.cos(phi2)
    val x = kotlin.math.cos(phi1) * kotlin.math.sin(phi2) -
      kotlin.math.sin(phi1) * kotlin.math.cos(phi2) * kotlin.math.cos(dLon)
    return normalizeHeadingDeg(Math.toDegrees(kotlin.math.atan2(y, x)))
  }

  fun computeTrackLengthKm(
    sf: TrackGatePoint?,
    sectors: List<TrackGatePoint>,
    fin: TrackGatePoint?,
    path: List<Pair<Double, Double>> = emptyList(),
    isStage: Boolean = false,
  ): Double {
    if (path.size >= 2) {
      var sumM = 0.0
      for (i in 0 until path.size - 1) {
        sumM += haversineMeters(path[i].first, path[i].second, path[i + 1].first, path[i + 1].second)
      }
      if (!isStage && fin == null && path.size >= 3) {
        sumM += haversineMeters(path.last().first, path.last().second, path.first().first, path.first().second)
      }
      return (sumM / 1000.0).coerceAtLeast(0.05)
    }
    val pts = ArrayList<TrackGatePoint>()
    if (sf != null) pts.add(sf)
    pts.addAll(sectors)
    if (fin != null) pts.add(fin)
    else if (sf != null && sectors.isNotEmpty()) pts.add(sf)
    if (pts.size < 2) return 0.0
    var sumM = 0.0
    for (i in 0 until pts.size - 1) {
      sumM += haversineMeters(pts[i].lat, pts[i].lon, pts[i + 1].lat, pts[i + 1].lon)
    }
    return (sumM / 1000.0).coerceAtLeast(0.05)
  }

  private fun rdpPerpDistMeters(
    p: Pair<Double, Double>,
    a: Pair<Double, Double>,
    b: Pair<Double, Double>,
    cosLat: Double,
  ): Double {
    val ax = (a.second - p.second) * 111320.0 * cosLat
    val ay = (a.first - p.first) * 111320.0
    val bx = (b.second - p.second) * 111320.0 * cosLat
    val by = (b.first - p.first) * 111320.0
    val dx = bx - ax
    val dy = by - ay
    val len2 = dx * dx + dy * dy
    if (len2 < 1e-6) return kotlin.math.hypot(ax, ay)
    val t = (-(ax * dx + ay * dy) / len2).coerceIn(0.0, 1.0)
    return kotlin.math.hypot(ax + t * dx, ay + t * dy)
  }

  private fun rdpSimplifyMeters(path: List<Pair<Double, Double>>, epsMeters: Double): List<Pair<Double, Double>> {
    val n = path.size
    if (n <= 2) return path
    var avgLat = 0.0
    for (p in path) avgLat += p.first
    val cosLat = kotlin.math.cos(Math.toRadians(avgLat / n)).coerceAtLeast(0.05)
    val keep = BooleanArray(n)
    keep[0] = true
    keep[n - 1] = true
    val stack = ArrayDeque<Pair<Int, Int>>()
    stack.addLast(0 to (n - 1))
    while (stack.isNotEmpty()) {
      val (s, e) = stack.removeLast()
      if (e <= s + 1) continue
      var maxD = -1.0
      var maxI = s
      val pa = path[s]
      val pb = path[e]
      for (i in (s + 1) until e) {
        val d = rdpPerpDistMeters(path[i], pa, pb, cosLat)
        if (d > maxD) {
          maxD = d
          maxI = i
        }
      }
      if (maxD > epsMeters) {
        keep[maxI] = true
        stack.addLast(s to maxI)
        stack.addLast(maxI to e)
      }
    }
    val out = ArrayList<Pair<Double, Double>>(n)
    for (i in 0 until n) if (keep[i]) out.add(path[i])
    return out
  }

  fun downsamplePath(path: List<Pair<Double, Double>>, maxPoints: Int): List<Pair<Double, Double>> {
    if (maxPoints <= 0) return emptyList()
    if (path.size <= maxPoints) return path
    if (maxPoints == 1) return listOf(path.first())
    if (maxPoints == 2) return listOf(path.first(), path.last())
    // Curvature-adaptive RDP in local meters: keeps tight hairpins/chicanes sharp while thinning straights.
    var lo = 0.5
    var hi = 250.0
    var best = rdpSimplifyMeters(path, lo)
    if (best.size <= maxPoints) return best
    while (rdpSimplifyMeters(path, hi).size > maxPoints && hi < 5000.0) hi *= 2.0
    best = rdpSimplifyMeters(path, hi)
    for (iter in 0 until 18) {
      val mid = 0.5 * (lo + hi)
      val cand = rdpSimplifyMeters(path, mid)
      if (cand.size <= maxPoints) {
        best = cand
        hi = mid
      } else {
        lo = mid
      }
    }
    if (best.size <= maxPoints) return best
    return List(maxPoints) { i ->
      val idx = ((i.toLong() * (best.size - 1)) / (maxPoints - 1)).toInt()
      best[idx]
    }
  }

  private fun toFirmwareJsonWithPath(track: TrackDefinition, pts: List<Pair<Double, Double>>): String {
    val hasRich = track.pathWidths.size == track.path.size && track.pathWidths.isNotEmpty()
    val base = track.copy(path = emptyList(), pathWidths = emptyList()).toMapJson(false)
    if (pts.size < 2 || !base.endsWith('}')) return base
    return buildString(base.length + pts.size * 28) {
      append(base, 0, base.length - 1)
      append(",\"path\":[")
      pts.forEachIndexed { idx, (lat, lon) ->
        if (idx > 0) append(',')
        append('[').append(String.format(Locale.US, "%.6f", lat))
        append(',').append(String.format(Locale.US, "%.6f", lon))
        if (hasRich) {
          var bestW = track.pathWidths.first()
          var bestD = Double.MAX_VALUE
          for (j in track.path.indices) {
            val dLat = track.path[j].first - lat
            val dLon = track.path[j].second - lon
            val d2 = dLat * dLat + dLon * dLon
            if (d2 < bestD) {
              bestD = d2
              bestW = track.pathWidths[j]
            }
          }
          append(',').append(String.format(Locale.US, "%.1f", bestW.first))
          append(',').append(String.format(Locale.US, "%.1f", bestW.second))
        }
        append(']')
      }
      append("]}")
    }
  }

  // Firmware BLE 0xFF14 PUT buffer supports up to 32 KB (use 3950 B compact mode when plain 2D path)
  fun toFirmwareCustomJson(track: TrackDefinition): String {
    val hasRich = track.pathWidths.isNotEmpty() || track.pitPath.isNotEmpty() || track.pitIn != null || track.pitOut != null
    val budgetBytes = if (hasRich) 24000 else 3950
    val caps = if (hasRich) intArrayOf(300, 220, 160, 120, 96, 64, 32, 0) else intArrayOf(120, 96, 72, 48, 32, 16, 0)
    if (track.path.size < 2) return track.copy(path = emptyList(), pathWidths = emptyList()).toMapJson(false)
    for (cap in caps) {
      val pts = downsamplePath(track.path, cap)
      val json = toFirmwareJsonWithPath(track, pts)
      if (json.toByteArray(Charsets.UTF_8).size <= budgetBytes) {
        return json
      }
    }
    return track.copy(path = emptyList(), pathWidths = emptyList()).toMapJson(false)
  }

  fun firmwareFileNameFor(track: TrackDefinition): String {
    // Keep filename slug <= 18 chars so every variant has a unique path on both older (20-char cap)
    // and newer (28-char cap) HUD firmware, while newer firmware also deduplicates by track id.
    val slug = track.id.lowercase(Locale.US)
      .replace(Regex("[^a-z0-9_-]"), "_")
      .take(18)
      .ifEmpty { "custom_track" }
    return "$slug.json"
  }

  private data class PolySnap(
    val distM: Double,
    val lat: Double,
    val lon: Double,
    val wL: Double,
    val wR: Double,
  )

  private fun signedAreaM2(pts: List<Pair<Double, Double>>): Double {
    if (pts.size < 3) return 0.0
    val refLat = pts[0].first
    val refLon = pts[0].second
    val cosL = kotlin.math.cos(Math.toRadians(refLat)).coerceAtLeast(0.1)
    var area = 0.0
    for (i in pts.indices) {
      val a = pts[i]
      val b = pts[(i + 1) % pts.size]
      val ax = (a.second - refLon) * 111320.0 * cosL
      val ay = (a.first - refLat) * 110540.0
      val bx = (b.second - refLon) * 111320.0 * cosL
      val by = (b.first - refLat) * 110540.0
      area += ax * by - bx * ay
    }
    return area * 0.5
  }

  private fun angleDiffDeg(a: Double, b: Double): Double {
    var d = ((a - b) % 360.0 + 540.0) % 360.0 - 180.0
    if (d < 0.0) d = -d
    return d
  }

  private fun snapToPoly(
    lat: Double,
    lon: Double,
    pts: List<Pair<Double, Double>>,
    widths: List<Pair<Double, Double>>,
    defHalfW: Double,
    closed: Boolean,
  ): PolySnap {
    if (pts.size < 2) return PolySnap(1e9, lat, lon, defHalfW, defHalfW)
    val cosL = kotlin.math.cos(Math.toRadians(lat)).coerceAtLeast(0.1)
    val segCnt = if (closed) pts.size else pts.size - 1
    val hasW = widths.size == pts.size
    var best = PolySnap(1e9, lat, lon, defHalfW, defHalfW)
    for (i in 0 until segCnt) {
      val j = (i + 1) % pts.size
      val ax = (pts[i].second - lon) * 111320.0 * cosL
      val ay = (pts[i].first - lat) * 110540.0
      val bx = (pts[j].second - lon) * 111320.0 * cosL
      val by = (pts[j].first - lat) * 110540.0
      val dx = bx - ax
      val dy = by - ay
      val l2 = dx * dx + dy * dy
      val t = if (l2 < 1e-4) 0.0 else (-(ax * dx + ay * dy) / l2).coerceIn(0.0, 1.0)
      val px = ax + t * dx
      val py = ay + t * dy
      val d = kotlin.math.hypot(px, py)
      if (d < best.distM) {
        val wlA = if (hasW) widths[i].first else defHalfW
        val wrA = if (hasW) widths[i].second else defHalfW
        val wlB = if (hasW) widths[j].first else defHalfW
        val wrB = if (hasW) widths[j].second else defHalfW
        best = PolySnap(
          distM = d,
          lat = pts[i].first + t * (pts[j].first - pts[i].first),
          lon = pts[i].second + t * (pts[j].second - pts[i].second),
          wL = wlA * (1.0 - t) + wlB * t,
          wR = wrA * (1.0 - t) + wrB * t,
        )
      }
    }
    return best
  }

  private fun round1(v: Double): Double = Math.round(v * 10.0) / 10.0
  private fun round6(v: Double): Double = Math.round(v * 1_000_000.0) / 1_000_000.0

  /**
   * Propagates road-edge widths, centerline shifts, S/F gate, and pit lane edits from one layout
   * to every sibling layout sharing the same Track Group (auto-mirroring reverse variants and
   * swapping left/right widths).
   */
  fun applyEditsToGroup(
    editedSource: TrackDefinition,
    allTracks: List<TrackDefinition>,
  ): Pair<List<TrackDefinition>, Int> {
    val baseReplaced = if (allTracks.any { it.id == editedSource.id }) {
      allTracks.map { if (it.id == editedSource.id) editedSource else it }
    } else {
      listOf(editedSource) + allTracks
    }
    val grp = editedSource.group.trim()
    if (grp.isEmpty()) return baseReplaced to 0

    val srcArea = signedAreaM2(editedSource.path)
    val srcLenKm = computeTrackLengthKm(
      editedSource.sf, editedSource.sectors, editedSource.fin, editedSource.path, editedSource.isStage,
    )
    val srcHasW = editedSource.pathWidths.size == editedSource.path.size && editedSource.pathWidths.isNotEmpty()
    val srcAvgW = if (srcHasW) {
      editedSource.pathWidths.sumOf { it.first + it.second } / editedSource.pathWidths.size
    } else {
      editedSource.widthM
    }
    val srcHalfW = round1((srcAvgW * 0.5).coerceIn(2.0, 20.0))
    var updatedCount = 0

    val outList = baseReplaced.map { sib ->
      if (sib.id == editedSource.id || !sib.group.equals(grp, ignoreCase = true)) {
        return@map sib
      }
      val sibArea = signedAreaM2(sib.path)
      val sfCollocated = editedSource.sf != null && sib.sf != null &&
        haversineMeters(editedSource.sf.lat, editedSource.sf.lon, sib.sf.lat, sib.sf.lon) < 35.0
      val sfHeadingRev = sfCollocated && angleDiffDeg(editedSource.sf!!.heading, sib.sf!!.heading) > 90.0
      val areaRev = kotlin.math.abs(srcArea) > 100.0 && kotlin.math.abs(sibArea) > 100.0 && (srcArea * sibArea) < 0.0
      val isRev = sfHeadingRev || areaRev

      var nextPath = sib.path
      var nextWidths = sib.pathWidths
      if (editedSource.path.size >= 3 && sib.path.size >= 3) {
        val sibLenKm = computeTrackLengthKm(sib.sf, sib.sectors, sib.fin, sib.path, sib.isStage)
        var nearCount = 0
        for (p in sib.path) {
          val sn = snapToPoly(p.first, p.second, editedSource.path, editedSource.pathWidths, srcHalfW, !editedSource.isStage)
          if (sn.distM <= 6.0) nearCount++
        }
        val sharedFrac = nearCount.toDouble() / sib.path.size.toDouble()
        val isExactTwin = kotlin.math.abs(srcLenKm - sibLenKm) <= maxOf(0.03, srcLenKm * 0.025) && sharedFrac >= 0.94

        if (isExactTwin && isRev) {
          val revPts = editedSource.path.reversed().map { round6(it.first) to round6(it.second) }
          val revW = if (srcHasW) {
            editedSource.pathWidths.reversed().map { round1(it.second) to round1(it.first) }
          } else {
            List(revPts.size) { srcHalfW to srcHalfW }
          }
          val sfRef = sib.sf
          if (sfRef != null && revPts.isNotEmpty()) {
            var bestI = 0
            var bestD = Double.MAX_VALUE
            revPts.forEachIndexed { idx, p ->
              val d = haversineMeters(p.first, p.second, sfRef.lat, sfRef.lon)
              if (d < bestD) { bestD = d; bestI = idx }
            }
            nextPath = revPts.drop(bestI) + revPts.take(bestI)
            nextWidths = revW.drop(bestI) + revW.take(bestI)
          } else {
            nextPath = revPts
            nextWidths = revW
          }
        } else {
          val newPts = ArrayList<Pair<Double, Double>>(sib.path.size)
          val newW = ArrayList<Pair<Double, Double>>(sib.path.size)
          for (p in sib.path) {
            val sn = snapToPoly(p.first, p.second, editedSource.path, editedSource.pathWidths, srcHalfW, !editedSource.isStage)
            if (sn.distM <= 6.0) {
              newPts.add(round6(sn.lat) to round6(sn.lon))
              val wl = round1(if (isRev) sn.wR else sn.wL)
              val wr = round1(if (isRev) sn.wL else sn.wR)
              newW.add(wl to wr)
            } else {
              newPts.add(round6(p.first) to round6(p.second))
              newW.add(srcHalfW to srcHalfW)
            }
          }
          nextPath = newPts
          nextWidths = newW
        }
      } else if (sib.path.isNotEmpty()) {
        nextWidths = List(sib.path.size) { srcHalfW to srcHalfW }
      }

      val nextSf = if (sfCollocated && editedSource.sf != null && sib.sf != null) {
        sib.sf.copy(
          lat = round6(editedSource.sf.lat),
          lon = round6(editedSource.sf.lon),
          heading = normalizeHeadingDeg(editedSource.sf.heading + if (isRev) 180.0 else 0.0),
          halfWidthM = editedSource.sf.halfWidthM,
        )
      } else {
        sib.sf
      }

      val hasPit = editedSource.pitPath.size >= 2 || editedSource.pitIn != null || editedSource.pitOut != null
      val flipGate: (TrackGatePoint?) -> TrackGatePoint? = { g ->
        g?.copy(
          lat = round6(g.lat),
          lon = round6(g.lon),
          heading = normalizeHeadingDeg(g.heading + 180.0),
        )
      }
      val nextPitPath = if (hasPit) {
        (if (isRev) editedSource.pitPath.reversed() else editedSource.pitPath).map { round6(it.first) to round6(it.second) }
      } else {
        sib.pitPath
      }
      val nextPitIn = if (hasPit) (if (isRev) flipGate(editedSource.pitOut) else editedSource.pitIn) else sib.pitIn
      val nextPitOut = if (hasPit) (if (isRev) flipGate(editedSource.pitIn) else editedSource.pitOut) else sib.pitOut

      val nextKm = computeTrackLengthKm(nextSf, sib.sectors, sib.fin, nextPath, sib.isStage)
      updatedCount++
      sib.copy(
        sf = nextSf,
        path = nextPath,
        pathWidths = nextWidths,
        lengthKm = if (nextKm > 0.0) nextKm else sib.lengthKm,
        widthM = round1(srcAvgW.coerceIn(4.0, 40.0)),
        offTrackM = round1((srcHalfW + 1.5).coerceIn(3.0, 45.0)),
        pitSpeedKph = if (hasPit) editedSource.pitSpeedKph else sib.pitSpeedKph,
        pitWidthM = if (hasPit) editedSource.pitWidthM else sib.pitWidthM,
        pitIn = nextPitIn,
        pitOut = nextPitOut,
        pitPath = nextPitPath,
        series = (sib.series + "CUSTOM").distinct(),
        isCustom = true,
      )
    }

    return outList to updatedCount
  }
}
