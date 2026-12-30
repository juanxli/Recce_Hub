package com.reccehud.bridge.ble

import android.bluetooth.BluetoothGatt
import android.content.Context
import android.os.Handler
import android.os.SystemClock
import android.util.Base64
import com.reccehud.bridge.audio.CoDriverAudioEngine
import com.reccehud.bridge.protocol.HudDataPacket
import com.reccehud.bridge.protocol.HudFileEntry
import com.reccehud.bridge.protocol.HudProtocol
import com.reccehud.bridge.protocol.PhoneRemoteOpcode
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.UUID
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import org.json.JSONArray
import org.json.JSONObject

/**
 * Telemetry/cue frame decoder, GNSS jitter tracker, and 0xFF14/0xFF15 BLE file
 * download/upload state machine (with ACK handling, CRC-16 verification, and local cache).
 */
internal class BleTelemetrySync(
  private val appContext: Context,
  private val mainHandler: Handler,
  private val stateFlow: MutableStateFlow<HudBridgeUiState>,
  private val audioEngine: CoDriverAudioEngine,
  private val addLog: (String) -> Unit,
  private val enqueueGattOp: (GattOp) -> Unit,
  private val getNegotiatedMtu: () -> Int,
  private val requestMtuIfNeeded: () -> Boolean,
  private val isDataServiceReady: () -> Boolean,
  private val hasDataCtrl: () -> Boolean,
  private val onLiveTelemWhileConnecting: (BluetoothGatt) -> Unit,
) {
  companion object {
    private const val XFER_WATCHDOG_MS = 8_000L
    private const val DOWNLOAD_DIR = "hud_downloads"
  }

  private data class PendingBleUpload(
    val kind: Int,
    val fileName: String,
    val payload: ByteArray,
  )

  private val downloadDir: File
    get() = File(appContext.filesDir, DOWNLOAD_DIR).apply { mkdirs() }

  // GNSS jitter anchor state
  private var jitterAnchorLat: Double = 0.0
  private var jitterAnchorLon: Double = 0.0
  private var jitterAnchorSet: Boolean = false
  private var lastJitterSampleMs: Long = 0L

  // BLE file download state (0xFF14/0xFF15)
  private val xferLock = Any()
  private val remoteManifest = mutableListOf<HudFileEntry>()
  private var xferQueueIdx = 0
  private var xferCompletedBytesBase = 0L
  private var curFileBuf: ByteArrayOutputStream? = null
  private var curFileEntry: HudFileEntry? = null
  private var curFileExpectedSeq = 0
  private var curFileCrc = 0xFFFF
  private var curChunksSinceAck = 0
  private var curFileRetries = 0

  // BLE file upload queue (0xFF14 PUT: strictly 1 file in flight until HUD sends 0x06 PutResult)
  private val uploadQueueLock = Any()
  private val pendingUploads = ArrayDeque<PendingBleUpload>()
  @Volatile private var activeUpload: PendingBleUpload? = null
  private var uploadBatchDone = 0
  private var uploadBatchTotal = 0
  private var uploadBatchOk = 0
  private var waitingMtuForUpload = false

  private val xferWatchdogRunnable = Runnable { onXferWatchdogTimeout() }
  private val uploadAckTimeoutRunnable = Runnable { onUploadAckTimeout() }

  fun isTransferActive(): Boolean = stateFlow.value.transfer.downloading || activeUpload != null

  fun loadLocalFileNames(): List<String> =
    downloadDir.listFiles()
      ?.filter { it.isFile && !it.name.endsWith(".tmp") }
      ?.map { it.name }
      ?.sorted()
      .orEmpty()

  fun listLocalDownloadedFiles(): List<String> {
    val names = loadLocalFileNames()
    stateFlow.update { it.copy(transfer = it.transfer.copy(downloadedFiles = names)) }
    return names
  }

  fun clearLocalDownloads() {
    downloadDir.listFiles()?.forEach { runCatching { it.delete() } }
    stateFlow.update {
      it.copy(
        transfer = it.transfer.copy(
          downloadedFiles = emptyList(),
          statusText = "Cleared local BLE downloads",
        )
      )
    }
  }

  fun readDownloadedFileBase64(name: String): String? {
    val cleanName = File(name).name
    val target = File(downloadDir, cleanName)
    if (!target.isFile) return null
    val bytes = runCatching { target.readBytes() }.getOrNull() ?: return null
    return Base64.encodeToString(bytes, Base64.NO_WRAP)
  }

  fun readDownloadedFilesBase64Json(): String {
    val arr = JSONArray()
    val files = downloadDir.listFiles()
      ?.filter { it.isFile && !it.name.endsWith(".tmp") }
      ?.sortedBy { it.name }
      .orEmpty()
    for (f in files) {
      val bytes = runCatching { f.readBytes() }.getOrNull() ?: continue
      val obj = JSONObject()
      obj.put("name", f.name)
      obj.put("base64", Base64.encodeToString(bytes, Base64.NO_WRAP))
      arr.put(obj)
    }
    return arr.toString()
  }

  fun resetGnssJitter() {
    jitterAnchorSet = false
    jitterAnchorLat = 0.0
    jitterAnchorLon = 0.0
    stateFlow.update { it.copy(gnssJitterPts = emptyList(), hdopHistory = emptyList()) }
    if (stateFlow.value.linkState == BleLinkState.LINKED) {
      enqueueGattOp(GattOp.WriteCmd(PhoneRemoteOpcode.RESET_GNSS_JITTER, 0))
    }
  }

  fun downloadHudData() {
    if (stateFlow.value.linkState != BleLinkState.LINKED) {
      addLog("ERR: Connect T4S3_HUD before downloading")
      return
    }
    if (!isDataServiceReady()) {
      addLog("ERR: HUD 0xFF14/0xFF15 data service not ready")
      return
    }
    if (stateFlow.value.transfer.downloading) {
      addLog("Download already in progress")
      return
    }
    synchronized(xferLock) {
      remoteManifest.clear()
      xferQueueIdx = 0
      xferCompletedBytesBase = 0L
      curFileBuf = null
      curFileEntry = null
      curFileExpectedSeq = 0
      curFileCrc = 0xFFFF
      curChunksSinceAck = 0
      curFileRetries = 0
    }
    stateFlow.update {
      it.copy(
        transfer = it.transfer.copy(
          downloading = true,
          statusText = "Requesting file manifest (0xFF14 LIST)...",
          currentFile = "",
          filesDone = 0,
          filesTotal = 0,
          bytesDone = 0L,
          bytesTotal = 0L,
        )
      )
    }
    armXferWatchdog()
    if (requestMtuIfNeeded()) {
      addLog("Negotiating higher MTU before BLE download...")
    }
    addLog("BLE Data: requesting file manifest...")
    enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x01)))
  }

  fun cancelHudDataDownload() {
    if (!stateFlow.value.transfer.downloading) return
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    abortXferState("Cancelled by user")
    if (hasDataCtrl() && stateFlow.value.linkState == BleLinkState.LINKED) {
      enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x03)))
    }
    addLog("BLE Data transfer cancelled")
  }

  fun uploadJsonToHud(kind: Int, fileName: String, json: String) {
    if (stateFlow.value.linkState != BleLinkState.LINKED) {
      addLog("WARN: Not linked; skipped BLE sync for $fileName")
      return
    }
    if (!hasDataCtrl()) {
      addLog("ERR: HUD 0xFF14 data channel not ready")
      return
    }
    val payload = json.toByteArray(Charsets.UTF_8)
    if (payload.isEmpty() || payload.size > 32768) {
      addLog("ERR: Sync payload size invalid (${payload.size} B, max 32768)")
      return
    }
    val item = PendingBleUpload(kind = kind, fileName = fileName, payload = payload)
    var shouldStart = false
    var totalQueued = 0
    synchronized(uploadQueueLock) {
      // Deduplicate already-queued (not yet active) entry with same filename
      val existingIdx = pendingUploads.indexOfFirst { it.fileName.equals(fileName, ignoreCase = true) }
      if (existingIdx >= 0) {
        pendingUploads.removeAt(existingIdx)
        uploadBatchTotal = maxOf(0, uploadBatchTotal - 1)
      }
      pendingUploads.addLast(item)
      uploadBatchTotal++
      totalQueued = uploadBatchTotal
      if (activeUpload == null) {
        shouldStart = true
      }
    }
    if (shouldStart) {
      mainHandler.post { startNextQueuedUpload() }
    } else {
      addLog("BLE Sync: queued $fileName (${payload.size} B, $totalQueued in batch)")
    }
  }

  fun onMtuNegotiated() {
    if (waitingMtuForUpload) {
      waitingMtuForUpload = false
      val cur = synchronized(uploadQueueLock) { activeUpload }
      val idxShown = synchronized(uploadQueueLock) { uploadBatchDone + 1 }
      val totalShown = synchronized(uploadQueueLock) { maxOf(idxShown, uploadBatchTotal) }
      if (cur != null) {
        mainHandler.post { transmitActiveUploadPackets(cur, idxShown, totalShown) }
      }
    }
  }

  fun abortXferState(reason: String) {
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    synchronized(xferLock) {
      remoteManifest.clear()
      curFileBuf = null
      curFileEntry = null
    }
    stateFlow.update {
      it.copy(
        transfer = it.transfer.copy(
          downloading = false,
          statusText = reason,
          currentFile = "",
          downloadedFiles = loadLocalFileNames(),
        )
      )
    }
  }

  fun clearUploadQueue(reason: String = "") {
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    mainHandler.removeCallbacks(uploadAckTimeoutRunnable)
    val hadAny: Boolean
    synchronized(uploadQueueLock) {
      hadAny = activeUpload != null || pendingUploads.isNotEmpty()
      activeUpload = null
      waitingMtuForUpload = false
      pendingUploads.clear()
      uploadBatchDone = 0
      uploadBatchTotal = 0
      uploadBatchOk = 0
    }
    if (hadAny && reason.isNotEmpty()) {
      addLog("BLE Sync cleared: $reason")
    }
  }

  fun handleIncomingPacket(gatt: BluetoothGatt, uuid: UUID, bytes: ByteArray) {
    when (uuid) {
      HudProtocol.UUID_CHAR_CUE -> {
        val pkt = HudProtocol.parseCuePacket(bytes) ?: return
        audioEngine.handleCuePacket(pkt) { msg -> addLog(msg) }
      }
      HudProtocol.UUID_CHAR_TELEM -> {
        if (bytes.size >= 2 && bytes[0] == 'G'.code.toByte() && bytes[1] == '1'.code.toByte()) {
          val gdbg = HudProtocol.parseGnssDebugPacket(bytes) ?: return
          stateFlow.update { st ->
            val nextHdop = (st.hdopHistory + gdbg.hdop).takeLast(60)
            st.copy(gnssDebug = gdbg, hdopHistory = nextHdop)
          }
          return
        }
        val tel = HudProtocol.parseTelemetryPacket(bytes) ?: return
        if (stateFlow.value.linkState == BleLinkState.CONNECTING) {
          onLiveTelemWhileConnecting(gatt)
        }
        val nowMs = SystemClock.elapsedRealtime()
        var newPt: Pair<Float, Float>? = null
        var resetPts = false
        if (tel.gpsFixOk && (kotlin.math.abs(tel.gpsLat) > 0.0001 || kotlin.math.abs(tel.gpsLon) > 0.0001)) {
          if (!jitterAnchorSet) {
            jitterAnchorLat = tel.gpsLat
            jitterAnchorLon = tel.gpsLon
            jitterAnchorSet = true
            resetPts = true
          }
          val dLatM = ((tel.gpsLat - jitterAnchorLat) * 111320.0).toFloat()
          val dLonM = ((tel.gpsLon - jitterAnchorLon) * 111320.0 * kotlin.math.cos(Math.toRadians(jitterAnchorLat))).toFloat()
          if (kotlin.math.hypot(dLonM.toDouble(), dLatM.toDouble()) > 25.0) {
            jitterAnchorLat = tel.gpsLat
            jitterAnchorLon = tel.gpsLon
            resetPts = true
            newPt = 0f to 0f
          } else if (nowMs - lastJitterSampleMs >= 450L) {
            lastJitterSampleMs = nowMs
            newPt = dLonM to dLatM
          }
        }
        stateFlow.update { st ->
          val basePts = if (resetPts) emptyList() else st.gnssJitterPts
          val nextPts = if (newPt != null) (basePts + newPt).takeLast(120) else basePts
          st.copy(
            telemetry = tel,
            cachedAudioClips = audioEngine.cachedClipCount,
            gnssJitterPts = nextPts,
          )
        }
      }
      HudProtocol.UUID_CHAR_DATA_STREAM -> {
        val pkt = HudProtocol.parseDataStreamPacket(bytes) ?: return
        handleIncomingDataPacket(pkt)
      }
    }
  }

  private fun startNextQueuedUpload() {
    if (stateFlow.value.linkState != BleLinkState.LINKED || !hasDataCtrl()) {
      clearUploadQueue("BLE disconnected before sync finished")
      return
    }
    val next: PendingBleUpload?
    val idxShown: Int
    val totalShown: Int
    synchronized(uploadQueueLock) {
      if (activeUpload != null) return
      val polled = pendingUploads.removeFirstOrNull()
      if (polled == null) {
        uploadBatchDone = 0
        uploadBatchTotal = 0
        uploadBatchOk = 0
        return
      }
      next = polled
      activeUpload = polled
      idxShown = uploadBatchDone + 1
      totalShown = maxOf(idxShown, uploadBatchTotal)
    }
    val item = next ?: return

    // Negotiate MTU before slicing chunks so we transmit 140B packets instead of 16B
    if (requestMtuIfNeeded()) {
      waitingMtuForUpload = true
      stateFlow.update {
        it.copy(transfer = it.transfer.copy(statusText = "Negotiating MTU for ${item.fileName}..."))
      }
      mainHandler.postDelayed({
        if (waitingMtuForUpload) {
          waitingMtuForUpload = false
          val cur = synchronized(uploadQueueLock) { activeUpload }
          if (cur != null) transmitActiveUploadPackets(cur, idxShown, totalShown)
        }
      }, 650L)
      return
    }
    transmitActiveUploadPackets(item, idxShown, totalShown)
  }

  private fun transmitActiveUploadPackets(item: PendingBleUpload, idxShown: Int, totalShown: Int) {
    val payload = item.payload
    val nameBytes = item.fileName.toByteArray(Charsets.US_ASCII)
    val nLen = minOf(31, nameBytes.size)
    val beginPkt = ByteArray(3 + nLen)
    beginPkt[0] = 0x10
    beginPkt[1] = (item.kind and 0xFF).toByte()
    beginPkt[2] = (nLen and 0xFF).toByte()
    System.arraycopy(nameBytes, 0, beginPkt, 3, nLen)

    stateFlow.update {
      it.copy(
        transfer = it.transfer.copy(
          statusText = "Syncing $idxShown/$totalShown: ${item.fileName} (${payload.size} B)...",
        )
      )
    }
    enqueueGattOp(GattOp.WriteDataCtrl(beginPkt))

    val mtu = getNegotiatedMtu()
    val chunkMax = (mtu - 6).coerceIn(16, 140)
    var off = 0
    while (off < payload.size) {
      val len = minOf(chunkMax, payload.size - off)
      val pkt = ByteArray(1 + len)
      pkt[0] = 0x11
      System.arraycopy(payload, off, pkt, 1, len)
      enqueueGattOp(GattOp.WriteDataCtrl(pkt))
      off += len
    }

    val commitPkt = byteArrayOf(
      0x12,
      (payload.size and 0xFF).toByte(),
      ((payload.size ushr 8) and 0xFF).toByte(),
    )
    enqueueGattOp(GattOp.WriteDataCtrl(commitPkt))
    // Generous ACK timeout accounting for chunk transmission + LittleFS atomic write + track rescan
    val estTxMs = ((payload.size / chunkMax) + 4) * 35L
    mainHandler.removeCallbacks(uploadAckTimeoutRunnable)
    mainHandler.postDelayed(uploadAckTimeoutRunnable, (estTxMs + 10_000L).coerceIn(12_000L, 45_000L))
    addLog("BLE Sync [$idxShown/$totalShown]: sending ${item.fileName} (${payload.size} B, MTU=$mtu)")
  }

  private fun finishActiveUpload(ok: Boolean, reason: String = "") {
    mainHandler.removeCallbacks(uploadAckTimeoutRunnable)
    val finished: PendingBleUpload?
    val done: Int
    val total: Int
    val okCnt: Int
    val hasMore: Boolean
    synchronized(uploadQueueLock) {
      finished = activeUpload
      activeUpload = null
      waitingMtuForUpload = false
      if (finished != null) {
        uploadBatchDone++
        if (ok) uploadBatchOk++
      }
      done = uploadBatchDone
      total = maxOf(done, uploadBatchTotal)
      okCnt = uploadBatchOk
      hasMore = pendingUploads.isNotEmpty()
      if (!hasMore) {
        uploadBatchDone = 0
        uploadBatchTotal = 0
        uploadBatchOk = 0
      }
    }
    val nm = finished?.fileName ?: "payload"
    addLog(
      if (ok) "BLE Sync [$done/$total]: $nm confirmed ✓"
      else "ERR BLE Sync [$done/$total]: $nm failed${if (reason.isNotEmpty()) " ($reason)" else ""}"
    )
    if (hasMore) {
      stateFlow.update {
        it.copy(
          transfer = it.transfer.copy(
            statusText = "Synced $done/$total ($nm ${if (ok) "✓" else "ERR"}); next..."
          )
        )
      }
      // Short settle gap so HUD finishes toast/FS housekeeping before next file
      mainHandler.postDelayed({ startNextQueuedUpload() }, 180L)
    } else {
      stateFlow.update {
        it.copy(
          transfer = it.transfer.copy(
            statusText = if (total > 1) {
              if (okCnt == total) "HUD synced all $okCnt/$total files ✓"
              else "HUD synced $okCnt/$total files (some failed)"
            } else {
              if (ok) "HUD sync confirmed ✓" else "HUD sync failed"
            }
          )
        )
      }
    }
  }

  private fun onUploadAckTimeout() {
    if (activeUpload != null) {
      finishActiveUpload(ok = false, reason = "ACK timeout")
    }
  }

  private fun armXferWatchdog() {
    mainHandler.removeCallbacks(xferWatchdogRunnable)
    mainHandler.postDelayed(xferWatchdogRunnable, XFER_WATCHDOG_MS)
  }

  private fun onXferWatchdogTimeout() {
    if (!stateFlow.value.transfer.downloading) return
    addLog("ERR: BLE data transfer timed out")
    abortXferState("Timed out waiting for HUD data")
    if (hasDataCtrl() && stateFlow.value.linkState == BleLinkState.LINKED) {
      enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x03)))
    }
  }

  private fun startNextRemoteFileDownload() {
    val entry: HudFileEntry?
    val totalCount: Int
    val totalBytes: Long
    synchronized(xferLock) {
      totalCount = remoteManifest.size
      totalBytes = remoteManifest.sumOf { it.sizeBytes.toLong().coerceAtLeast(0L) }
      if (xferQueueIdx >= remoteManifest.size) {
        curFileEntry = null
        curFileBuf = null
        entry = null
      } else {
        entry = remoteManifest[xferQueueIdx]
        curFileEntry = entry
        curFileBuf = ByteArrayOutputStream(entry.sizeBytes.coerceIn(256, 262144))
        curFileExpectedSeq = 0
        curFileCrc = 0xFFFF
        curChunksSinceAck = 0
      }
    }

    if (entry == null) {
      mainHandler.removeCallbacks(xferWatchdogRunnable)
      val saved = loadLocalFileNames()
      stateFlow.update {
        it.copy(
          transfer = it.transfer.copy(
            downloading = false,
            statusText = "Downloaded $totalCount file(s) via BLE",
            currentFile = "",
            filesDone = totalCount,
            filesTotal = totalCount,
            bytesDone = totalBytes,
            bytesTotal = totalBytes,
            downloadedFiles = saved,
          )
        )
      }
      addLog("BLE Data: finished downloading $totalCount file(s)")
      return
    }

    stateFlow.update {
      it.copy(
        transfer = it.transfer.copy(
          downloading = true,
          statusText = "Downloading ${entry.name} (${xferQueueIdx + 1}/$totalCount)...",
          currentFile = entry.name,
          filesDone = xferQueueIdx,
          filesTotal = totalCount,
          bytesDone = xferCompletedBytesBase,
          bytesTotal = totalBytes,
        )
      )
    }
    armXferWatchdog()
    // GET: [0x02, fileId, offset_u32_le = 0]
    val cmd = byteArrayOf(0x02, (entry.id and 0xFF).toByte(), 0, 0, 0, 0)
    enqueueGattOp(GattOp.WriteDataCtrl(cmd))
  }

  private fun handleIncomingDataPacket(pkt: HudDataPacket) {
    if (pkt is HudDataPacket.PutResult) {
      finishActiveUpload(ok = pkt.ok, reason = if (pkt.ok) "" else "HUD rejected payload")
      return
    }
    if (!stateFlow.value.transfer.downloading) return
    armXferWatchdog()
    when (pkt) {
      is HudDataPacket.ListEntry -> {
        synchronized(xferLock) {
          if (remoteManifest.none { it.id == pkt.entry.id }) {
            remoteManifest.add(pkt.entry)
          }
        }
        stateFlow.update {
          it.copy(
            transfer = it.transfer.copy(
              statusText = "Manifest: found ${pkt.entry.name} (${pkt.entry.sizeBytes} B)"
            )
          )
        }
      }
      is HudDataPacket.ListDone -> {
        val count: Int
        val totalBytes: Long
        synchronized(xferLock) {
          xferQueueIdx = 0
          xferCompletedBytesBase = 0L
          count = remoteManifest.size
          totalBytes = remoteManifest.sumOf { it.sizeBytes.toLong().coerceAtLeast(0L) }
        }
        addLog("BLE Data manifest: $count file(s), $totalBytes bytes")
        if (count == 0) {
          abortXferState("No exportable files on HUD yet")
        } else {
          mainHandler.post { startNextRemoteFileDownload() }
        }
      }
      is HudDataPacket.DataChunk -> {
        var sendAckFileId: Int? = null
        var curBytes = 0L
        synchronized(xferLock) {
          val entry = curFileEntry ?: return
          val buf = curFileBuf ?: return
          if (entry.id != pkt.fileId) return
          if (pkt.seq == curFileExpectedSeq) {
            buf.write(pkt.payload)
            curFileCrc = HudProtocol.crc16CcittStep(curFileCrc, pkt.payload)
            curFileExpectedSeq++
            curChunksSinceAck++
            if (curChunksSinceAck >= 8) {
              curChunksSinceAck = 0
              sendAckFileId = entry.id
            }
          }
          curBytes = xferCompletedBytesBase + buf.size()
        }
        sendAckFileId?.let { fid ->
          enqueueGattOp(GattOp.WriteDataCtrl(byteArrayOf(0x04, (fid and 0xFF).toByte())))
        }
        stateFlow.update { it.copy(transfer = it.transfer.copy(bytesDone = curBytes)) }
      }
      is HudDataPacket.DataEof -> {
        val entry: HudFileEntry
        val bytes: ByteArray
        val computedCrc: Int
        synchronized(xferLock) {
          val e = curFileEntry ?: return
          val b = curFileBuf ?: return
          if (e.id != pkt.fileId) return
          entry = e
          bytes = b.toByteArray()
          computedCrc = curFileCrc
        }
        if (bytes.size != pkt.totalBytes || computedCrc != pkt.crc16) {
          var willRetry = false
          synchronized(xferLock) {
            if (curFileRetries < 2) {
              curFileRetries++
              willRetry = true
            } else {
              curFileRetries = 0
              xferQueueIdx++
            }
          }
          addLog(
            if (willRetry) "WARN CRC/size mismatch on ${entry.name} (${bytes.size}/${pkt.totalBytes} B); retrying ($curFileRetries/2)..."
            else "ERR skipping ${entry.name} after retries (${bytes.size}/${pkt.totalBytes} B)"
          )
          mainHandler.post { startNextRemoteFileDownload() }
          return
        }
        val tmpFile = File(downloadDir, "${entry.name}.tmp")
        val finalFile = File(downloadDir, entry.name)
        try {
          tmpFile.writeBytes(bytes)
          if (finalFile.exists()) finalFile.delete()
          if (!tmpFile.renameTo(finalFile)) {
            finalFile.writeBytes(bytes)
            tmpFile.delete()
          }
        } catch (ex: Exception) {
          addLog("ERR saving ${entry.name}: ${ex.message}")
          abortXferState("Storage write error")
          return
        }
        synchronized(xferLock) {
          curFileRetries = 0
          xferCompletedBytesBase += bytes.size
          xferQueueIdx++
        }
        addLog("Saved ${entry.name} (${bytes.size} B)")
        stateFlow.update {
          it.copy(transfer = it.transfer.copy(downloadedFiles = loadLocalFileNames()))
        }
        mainHandler.post { startNextRemoteFileDownload() }
      }
      is HudDataPacket.DataErr -> {
        val failedName = synchronized(xferLock) { curFileEntry?.name ?: "file#${pkt.fileId}" }
        var willRetry = false
        synchronized(xferLock) {
          if (pkt.errCode != 1 && curFileRetries < 2) {
            curFileRetries++
            willRetry = true
          } else {
            curFileRetries = 0
            xferQueueIdx++
          }
        }
        addLog(
          if (willRetry) "WARN HUD stream err=${pkt.errCode} on $failedName; retrying..."
          else "ERR skipping $failedName (HUD err=${pkt.errCode})"
        )
        mainHandler.post { startNextRemoteFileDownload() }
      }
    }
  }
}
