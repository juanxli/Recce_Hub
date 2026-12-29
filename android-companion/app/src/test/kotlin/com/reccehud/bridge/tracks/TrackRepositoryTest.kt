package com.reccehud.bridge.tracks

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

class TrackRepositoryTest {
  @Test
  fun parseTrackJson_readsCatalunyaGatesAndSectors() {
    val raw = """
      {
        "id": "ES_CATALUNYA",
        "name": "BARCELONA-CATALUNYA",
        "series": "SPAIN,FIA",
        "length_km": 4.657,
        "target_lap_sec": 105,
        "sf": { "lat": 41.570034, "lon": 2.261221, "heading": 212.4, "half_width_m": 16 },
        "sectors": [
          { "lat": 41.568224, "lon": 2.25404, "heading": 32.3, "half_width_m": 16, "target_sec": 34.6 },
          { "lat": 41.571724, "lon": 2.259293, "heading": 63, "half_width_m": 16, "target_sec": 35.7 }
        ]
      }
    """.trimIndent()
    val trk = TrackRepository.parseTrackJson(raw)
    assertNotNull(trk)
    assertEquals("ES_CATALUNYA", trk!!.id)
    assertEquals("BARCELONA-CATALUNYA", trk.name)
    assertEquals(listOf("SPAIN", "FIA"), trk.series)
    assertEquals(4.657, trk.lengthKm, 0.001)
    assertEquals(2, trk.sectors.size)
    assertNotNull(trk.sf)
    assertEquals(41.570034, trk.sf!!.lat, 1e-6)
    assertEquals(34.6, trk.sectors[0].targetSec, 0.01)
  }

  @Test
  fun parseTrackJson_supportsCustomOpenStageWithFinish() {
    val raw = """
      {
        "id": "CUST_TOUGE",
        "name": "MOUNTAIN TOUGE",
        "stage": true,
        "sf": { "lat": 41.10, "lon": 2.10, "heading": 90 },
        "fin": { "lat": 41.14, "lon": 2.15, "heading": 120 },
        "sectors": []
      }
    """.trimIndent()
    val trk = TrackRepository.parseTrackJson(raw)!!
    assertTrue(trk.isCustom)
    assertTrue(trk.isStage)
    assertNotNull(trk.fin)
    assertEquals(41.14, trk.fin!!.lat, 1e-6)
    val lenKm = TrackRepository.computeTrackLengthKm(trk.sf, emptyList(), trk.fin)
    assertTrue(lenKm > 5.0 && lenKm < 7.0)
    val fwJson = TrackRepository.toFirmwareCustomJson(trk)
    assertTrue(fwJson.contains("\"type\":\"stage\""))
    assertTrue(fwJson.contains("\"custom\":true"))
  }

  @Test
  fun driversJson_roundTripsCleanly() {
    val list = TrackRepository.defaultDrivers().toMutableList()
    list[1] = list[1].copy(name = "CARLOS", tag = "SAI", stintCount = 3, validLaps = 14, bestLapSec = 104.25)
    val json = TrackRepository.serializeDriversJson(1, list)
    val (activeIdx, parsed) = TrackRepository.parseDriversJson(json)
    assertEquals(1, activeIdx)
    assertEquals("CARLOS", parsed[1].name)
    assertEquals("SAI", parsed[1].tag)
    assertEquals(3, parsed[1].stintCount)
    assertEquals(14, parsed[1].validLaps)
    assertEquals(104.25, parsed[1].bestLapSec, 0.01)
  }

  @Test
  fun pathPolyline_roundTripsComputesLengthAndIncludesCompactPathInFirmwareJson() {
    val raw = """
      {
        "id": "CUST_CURVES",
        "name": "MOUNTAIN CIRCUIT",
        "custom": true,
        "sf": { "lat": 41.5000, "lon": 2.2000, "heading": 90 },
        "path": [
          [41.5000, 2.2000],
          [41.5050, 2.2040],
          [41.5080, 2.2010],
          [41.5030, 2.1960]
        ],
        "sectors": []
      }
    """.trimIndent()
    val trk = TrackRepository.parseTrackJson(raw)!!
    assertEquals(4, trk.path.size)
    val polyKm = TrackRepository.computeTrackLengthKm(trk.sf, trk.sectors, trk.fin, trk.path, trk.isStage)
    assertTrue(polyKm > 1.8 && polyKm < 3.0)
    val fullJson = trk.toMapJson(false)
    assertTrue(fullJson.contains("\"path\":[[41.500000,2.200000]"))
    val reparsed = TrackRepository.parseTrackJson(fullJson)!!
    assertEquals(4, reparsed.path.size)
    val fwJson = TrackRepository.toFirmwareCustomJson(trk)
    assertTrue(fwJson.contains("\"path\":["))
    assertTrue(fwJson.toByteArray(Charsets.UTF_8).size <= 4096)
    val fwParsed = TrackRepository.parseTrackJson(fwJson)!!
    assertEquals(4, fwParsed.path.size)
    assertEquals(41.5000, fwParsed.path.first().first, 1e-4)
    assertEquals(2.1960, fwParsed.path.last().second, 1e-4)
  }

  @Test
  fun toFirmwareCustomJson_downsamplesDensePathToFitBlePutLimit() {
    val densePath = (0 until 300).map { i ->
      val ang = (i.toDouble() / 300.0) * 2.0 * Math.PI
      Pair(41.57 + 0.008 * kotlin.math.sin(ang), 2.26 + 0.011 * kotlin.math.cos(ang))
    }
    val trk = TrackDefinition(
      id = "CUST_BIGLOOP",
      name = "BIG LOOP CIRCUIT",
      isCustom = true,
      sf = TrackGatePoint(41.57, 2.271, 0.0, 14.0),
      sectors = listOf(
        TrackGatePoint(41.578, 2.26, 270.0, 14.0),
        TrackGatePoint(41.562, 2.26, 90.0, 14.0),
      ),
      path = densePath,
    )
    val fwJson = TrackRepository.toFirmwareCustomJson(trk)
    assertTrue(fwJson.toByteArray(Charsets.UTF_8).size <= 4096)
    assertTrue(fwJson.contains("\"path\":["))
    val reparsed = TrackRepository.parseTrackJson(fwJson)!!
    assertTrue(reparsed.path.size in 2..120)
    assertEquals(densePath.first().first, reparsed.path.first().first, 1e-4)
    assertEquals(densePath.first().second, reparsed.path.first().second, 1e-4)
    assertEquals(densePath.last().first, reparsed.path.last().first, 1e-4)
    assertEquals(densePath.last().second, reparsed.path.last().second, 1e-4)
  }

  @Test
  fun downsamplePath_preservesSharpChicaneOnLongStraight() {
    val pts = ArrayList<Pair<Double, Double>>()
    // 100 pts on straight Eastward leg
    for (i in 0 until 100) pts.add(47.94000 to (0.20000 + i * 0.00010))
    // Sharp chicane deviation north by ~55m at midpoint
    val chicanePeak = 47.94050 to 0.21020
    pts.add(47.94025 to 0.21005)
    pts.add(chicanePeak)
    pts.add(47.94025 to 0.21035)
    // 100 pts on straight continuing East
    for (i in 0 until 100) pts.add(47.94000 to (0.21050 + i * 0.00010))

    val simplified = TrackRepository.downsamplePath(pts, 20)
    assertTrue(simplified.size <= 20)
    assertEquals(pts.first(), simplified.first())
    assertEquals(pts.last(), simplified.last())
    val minDistToPeakM = simplified.minOf {
      TrackRepository.haversineMeters(it.first, it.second, chicanePeak.first, chicanePeak.second)
    }
    assertTrue("Chicane apex lost (dist=$minDistToPeakM m)", minDistToPeakM < 5.0)
  }

  @Test
  fun bearingAndHeadingNormalization_computeExpectedDirections() {
    val north = TrackRepository.computeBearingDeg(41.0, 2.0, 41.01, 2.0)
    assertEquals(0.0, north, 0.5)
    val east = TrackRepository.computeBearingDeg(41.0, 2.0, 41.0, 2.01)
    assertEquals(90.0, east, 0.5)
    assertEquals(350.0, TrackRepository.normalizeHeadingDeg(-10.0), 0.001)
    assertEquals(10.0, TrackRepository.normalizeHeadingDeg(370.0), 0.001)
  }

  @Test
  fun roadEdgesAndPitLane_roundTripWithPitWidthAndGates() {
    val raw = """
      {
        "id": "ES_KOTARR",
        "name": "CIRCUITO KOTARR",
        "series": "SPAIN",
        "length_km": 1.774,
        "target_lap_sec": 68.5,
        "width_m": 10.0,
        "off_track_m": 6.5,
        "sf": { "lat": 41.791347, "lon": -3.583494, "heading": 3.8, "half_width_m": 14 },
        "path": [
          [41.79135, -3.58349, 5.5, 5.5],
          [41.79189, -3.58345, 5.0, 5.0],
          [41.79220, -3.58363, 5.0, 5.0],
          [41.79141, -3.58285, 5.0, 5.0]
        ],
        "pit_speed_kph": 60,
        "pit_width_m": 7.5,
        "pit_in": { "lat": 41.790806, "lon": -3.583742, "heading": 12.0, "half_width_m": 8 },
        "pit_out": { "lat": 41.791915, "lon": -3.583592, "heading": 4.0, "half_width_m": 8 },
        "pit_path": [[41.79037, -3.58373], [41.79081, -3.58374], [41.79192, -3.58359]]
      }
    """.trimIndent()
    val trk = TrackRepository.parseTrackJson(raw)!!
    assertEquals(10.0, trk.widthM, 0.01)
    assertEquals(4, trk.pathWidths.size)
    assertEquals(5.5, trk.pathWidths[0].first, 0.01)
    assertEquals(7.5, trk.pitWidthM, 0.01)
    assertNotNull(trk.pitIn)
    assertNotNull(trk.pitOut)
    assertEquals(3, trk.pitPath.size)

    val mapJson = trk.toMapJson(false)
    val reparsed = TrackRepository.parseTrackJson(mapJson)!!
    assertEquals(4, reparsed.pathWidths.size)
    assertEquals(7.5, reparsed.pitWidthM, 0.01)
    assertEquals(8.0, reparsed.pitIn!!.halfWidthM, 0.01)
    assertEquals(3, reparsed.pitPath.size)

    val fwJson = TrackRepository.toFirmwareCustomJson(trk)
    assertTrue(fwJson.contains("\"pit_width_m\":7.5"))
    assertTrue(fwJson.contains("\"pit_in\":"))
    assertTrue(fwJson.contains(",5.5,5.5]"))
  }

  @Test
  fun trackGroup_parsesAndPropagatesEditsAcrossReverseAndShortcutVariants() {
    val fullPath = listOf(
      41.508000 to -4.979000,
      41.509000 to -4.979000,
      41.509000 to -4.978000,
      41.508000 to -4.978000,
    )
    val full = TrackDefinition(
      id = "ES_TORD_FULL",
      name = "TORDESILLAS FULL",
      group = "KARTING TORDESILLAS",
      layout = "FULL",
      series = listOf("SPAIN"),
      widthM = 8.4,
      offTrackM = 5.7,
      sf = TrackGatePoint(41.508000, -4.979000, 0.0, 12.0),
      path = fullPath,
      pathWidths = listOf(4.6 to 3.8, 4.4 to 4.0, 4.2 to 4.2, 4.5 to 3.9),
      pitSpeedKph = 30,
      pitWidthM = 4.2,
      pitIn = TrackGatePoint(41.507800, -4.979150, 0.0, 6.0),
      pitOut = TrackGatePoint(41.508400, -4.979150, 0.0, 6.0),
      pitPath = listOf(41.507800 to -4.979150, 41.508400 to -4.979150),
      isCustom = true,
    )
    val fullRev = TrackDefinition(
      id = "ES_TORD_FULL_REV",
      name = "TORDESILLAS FULL REV",
      group = "KARTING TORDESILLAS",
      layout = "FULL REV",
      series = listOf("SPAIN"),
      widthM = 7.6,
      sf = TrackGatePoint(41.508000, -4.979000, 180.0, 12.0),
      path = fullPath.reversed(),
      pathWidths = List(4) { 3.8 to 3.8 },
    )
    val mini = TrackDefinition(
      id = "ES_TORD_MINI",
      name = "TORDESILLAS MINI",
      group = "KARTING TORDESILLAS",
      layout = "MINI",
      series = listOf("SPAIN"),
      widthM = 7.6,
      sf = TrackGatePoint(41.508000, -4.979000, 0.0, 12.0),
      path = listOf(
        41.508000 to -4.979000,
        41.509000 to -4.979000,
        41.508500 to -4.978500, // shortcut-only point (~45m from outer edge)
        41.508000 to -4.978000,
      ),
      pathWidths = List(4) { 3.8 to 3.8 },
    )

    val (updated, cnt) = TrackRepository.applyEditsToGroup(full, listOf(full, fullRev, mini))
    assertEquals(2, cnt)

    val revOut = updated.first { it.id == "ES_TORD_FULL_REV" }
    assertTrue(revOut.isCustom)
    assertEquals(180.0, revOut.sf!!.heading, 0.1)
    assertEquals(30, revOut.pitSpeedKph)
    assertEquals(4.2, revOut.pitWidthM, 0.05)
    assertEquals(41.508400, revOut.pitIn!!.lat, 1e-6)
    assertEquals(180.0, revOut.pitIn!!.heading, 0.1)
    assertEquals(41.507800, revOut.pitOut!!.lat, 1e-6)
    // Reversed layout swaps wL and wR on the S/F vertex (4.6, 3.8 -> 3.8, 4.6)
    assertEquals(3.8, revOut.pathWidths[0].first, 0.1)
    assertEquals(4.6, revOut.pathWidths[0].second, 0.1)

    val miniOut = updated.first { it.id == "ES_TORD_MINI" }
    assertTrue(miniOut.isCustom)
    assertEquals(4.6, miniOut.pathWidths[0].first, 0.1)
    assertEquals(3.8, miniOut.pathWidths[0].second, 0.1)
    // Shortcut vertex stays at its shortcut location and inherits average half-width (4.2m)
    assertEquals(41.508500, miniOut.path[2].first, 1e-5)
    assertEquals(-4.978500, miniOut.path[2].second, 1e-5)
    assertEquals(4.2, miniOut.pathWidths[2].first, 0.1)

    // Group & layout round-trip + 6-decimal firmware JSON + clean filename mapping
    val fwJson = TrackRepository.toFirmwareCustomJson(revOut)
    assertTrue(fwJson.contains("\"group\":\"KARTING TORDESILLAS\""))
    assertTrue(fwJson.contains("\"layout\":\"FULL REV\""))
    assertTrue(fwJson.contains("41.508000"))
    assertEquals("es_tord_full_rev.json", TrackRepository.firmwareFileNameFor(revOut))
  }
}
