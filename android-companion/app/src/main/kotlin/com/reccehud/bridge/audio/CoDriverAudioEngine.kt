package com.reccehud.bridge.audio

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFocusRequest
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioTrack
import android.os.Build
import android.speech.tts.TextToSpeech
import android.speech.tts.UtteranceProgressListener
import com.reccehud.bridge.protocol.HudCuePacket
import com.reccehud.bridge.protocol.HudProtocol
import java.util.Locale
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.CountDownLatch
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong

private data class QueuedCue(
  val cueName: String,
  val tightLink: Boolean,
  val useHfpRoute: Boolean,
  val generation: Long,
)

internal data class FocusTeardownActions(
  val clearModernSco: Boolean,
  val stopLegacySco: Boolean,
  val restoreNormalMode: Boolean,
)

/**
 * Pure JVM-testable generation and communication-mode/SCO ownership state tracker.
 */
internal class AudioSessionState {
  private val generation = AtomicLong(0L)

  var activeFocusHfp: Boolean? = null
  var modeSetToComm: Boolean = false
    private set
  var scoAttached: Boolean = false
    private set
  var legacyScoStarted: Boolean = false
    private set

  fun currentGeneration(): Long = generation.get()

  fun isCurrent(gen: Long): Boolean = generation.get() == gen

  fun bumpGeneration(): Long = generation.incrementAndGet()

  fun markCommunicationMode(scoSuccess: Boolean, legacySco: Boolean) {
    modeSetToComm = true
    scoAttached = scoSuccess
    legacyScoStarted = legacySco
  }

  fun consumeTeardownActions(): FocusTeardownActions {
    val actions = FocusTeardownActions(
      clearModernSco = scoAttached,
      stopLegacySco = legacyScoStarted,
      restoreNormalMode = modeSetToComm,
    )
    activeFocusHfp = null
    modeSetToComm = false
    scoAttached = false
    legacyScoStarted = false
    return actions
  }
}

/**
 * Serialized gapless 16kHz mono PCM co-driver player backed by the bundled 69-clip WAV bank
 * in assets/audio, with NAV Duck (Android Auto/Spotify ducking) and HFP/SCO call routing.
 */
class CoDriverAudioEngine(
  context: Context,
  private val onClipCacheProgress: ((Int) -> Unit)? = null,
) {
  companion object {
    private const val SAMPLE_RATE = 16000
    private const val BYTES_PER_MS = 32 // 16kHz * 2 bytes/sample
    private const val STOP_SENTINEL = "__STOP__"
    private const val SCO_LEAD_IN_MS = 180L
  }

  private val appContext = context.applicationContext
  private val audioManager = appContext.getSystemService(Context.AUDIO_SERVICE) as AudioManager
  private val pcmCache = ConcurrentHashMap<String, ByteArray>()
  private val queue = LinkedBlockingQueue<QueuedCue>()
  private val sessionState = AudioSessionState()
  private val stopPending = AtomicBoolean(false)
  private val loadedClips = AtomicInteger(0)
  private val ttsLatches = ConcurrentHashMap<String, CountDownLatch>()
  private val ttsUttSeq = AtomicLong(0L)

  @Volatile private var hfpRoutePreferred: Boolean = false
  @Volatile private var ttsReady: Boolean = false
  @Volatile private var closed: Boolean = false
  private var tts: TextToSpeech? = null

  // Worker-thread-only AudioFocus / AudioTrack state (never touched outside CoDriverAudioThread)
  private var activeFocusRequest: AudioFocusRequest? = null
  private var activeTrack: AudioTrack? = null
  private var activeTrackHfp: Boolean? = null

  private val workerThread = Thread({ workerLoop() }, "CoDriverAudioThread").apply {
    isDaemon = true
    priority = Thread.MAX_PRIORITY - 1
    start()
  }

  init {
    preloadWavBankAsync()
    val engine = TextToSpeech(appContext) { status ->
      if (status == TextToSpeech.SUCCESS) {
        tts?.language = Locale.US
        tts?.setSpeechRate(1.18f)
        tts?.setOnUtteranceProgressListener(object : UtteranceProgressListener() {
          override fun onStart(utteranceId: String?) {}

          override fun onDone(utteranceId: String?) {
            utteranceId?.let { ttsLatches.remove(it)?.countDown() }
          }

          @Deprecated("Deprecated in Java")
          @Suppress("DEPRECATION")
          override fun onError(utteranceId: String?) {
            utteranceId?.let { ttsLatches.remove(it)?.countDown() }
          }

          override fun onError(utteranceId: String?, errorCode: Int) {
            utteranceId?.let { ttsLatches.remove(it)?.countDown() }
          }

          override fun onStop(utteranceId: String?, interrupted: Boolean) {
            utteranceId?.let { ttsLatches.remove(it)?.countDown() }
          }
        })
        ttsReady = true
      }
    }
    tts = engine
  }

  val cachedClipCount: Int
    get() = loadedClips.get()

  fun setRouteModeHfp(enabled: Boolean) {
    hfpRoutePreferred = enabled
  }

  fun handleCuePacket(pkt: HudCuePacket, onLog: (String) -> Unit) {
    if (pkt.cmdType == 3) {
      stopAll()
      onLog("RX 0xFF11 STOP/PREEMPT")
      return
    }
    if (pkt.cmdType == 1) {
      val name = HudProtocol.CUE_NAMES.getOrNull(pkt.cueId)
      if (name == null) {
        onLog("RX 0xFF11 UNKNOWN #${pkt.cueId}")
        return
      }
      if (pkt.isUrgentPreempt) {
        sessionState.bumpGeneration()
        queue.clear()
      }
      val gen = sessionState.currentGeneration()
      val useHfp = pkt.isHfpRoute || hfpRoutePreferred
      queue.offer(QueuedCue(name, pkt.isIntoTightLink, useHfp, gen))
      onLog("RX CUE #${pkt.cueId} ($name) flags=0x${pkt.flags.toString(16)}")
    }
  }

  fun playTestCue(onLog: (String) -> Unit) {
    val gen = sessionState.currentGeneration()
    val useHfp = hfpRoutePreferred
    queue.offer(QueuedCue("D_100", tightLink = false, useHfpRoute = useHfp, generation = gen))
    queue.offer(QueuedCue("R3", tightLink = true, useHfpRoute = useHfp, generation = gen))
    queue.offer(QueuedCue("CAUTION", tightLink = false, useHfpRoute = useHfp, generation = gen))
    onLog("Local test: 100m Right 3 Caution (${if (useHfp) "HFP CALL" else "NAV DUCK"})")
  }

  fun stopAll() {
    sessionState.bumpGeneration()
    stopPending.set(true)
    queue.clear()
    try {
      tts?.stop()
    } catch (_: Exception) {}
    ttsLatches.values.forEach { it.countDown() }
    queue.offer(QueuedCue(STOP_SENTINEL, tightLink = false, useHfpRoute = false, generation = -1L))
  }

  fun release() {
    closed = true
    stopAll()
    workerThread.interrupt()
    try {
      tts?.shutdown()
    } catch (_: Exception) {}
  }

  private fun preloadWavBankAsync() {
    Thread({
      var lastReported = 0
      for (name in HudProtocol.CUE_NAMES) {
        if (closed) break
        loadClipPcm(name)
        val cur = loadedClips.get()
        if (cur - lastReported >= 8) {
          lastReported = cur
          onClipCacheProgress?.invoke(cur)
        }
      }
      val finalCount = loadedClips.get()
      if (!closed && finalCount != lastReported) {
        onClipCacheProgress?.invoke(finalCount)
      }
    }, "WavPreloadThread").apply {
      isDaemon = true
      start()
    }
  }

  private fun loadClipPcm(cueName: String): ByteArray? {
    pcmCache[cueName]?.let { return it }
    return try {
      val raw = appContext.assets.open("audio/$cueName.wav").use { it.readBytes() }
      val chunk = HudProtocol.findWavDataChunk(raw) ?: return null
      val pcm = raw.copyOfRange(chunk.first, chunk.first + chunk.second)
      val existing = pcmCache.putIfAbsent(cueName, pcm)
      if (existing == null) {
        loadedClips.incrementAndGet()
        pcm
      } else {
        existing
      }
    } catch (_: Exception) {
      null
    }
  }

  private fun workerLoop() {
    while (!closed) {
      try {
        val next = queue.poll(300, TimeUnit.MILLISECONDS)
        if (stopPending.getAndSet(false)) {
          drainAndAbandonFocus(withTailPad = false)
        }
        if (next == null) {
          if (queue.isEmpty() && (activeTrack != null || activeFocusRequest != null)) {
            drainAndAbandonFocus(withTailPad = true)
          }
          continue
        }
        if (next.cueName == STOP_SENTINEL || !sessionState.isCurrent(next.generation)) {
          continue
        }

        requestFocusFor(next.useHfpRoute)
        if (!sessionState.isCurrent(next.generation) || stopPending.get() || closed) continue

        val pcm = loadClipPcm(next.cueName)
        val completedNormally = if (pcm != null) {
          playPcmClip(pcm, next.useHfpRoute, next.generation)
        } else {
          speakFallbackTts(next.cueName, next.useHfpRoute, next.generation)
        }

        if (completedNormally && sessionState.isCurrent(next.generation) && !stopPending.get() && !queue.isEmpty()) {
          val gapMs = if (next.tightLink) 18L else 80L
          if (pcm != null) {
            writeSilentGapPcm(next.useHfpRoute, next.generation, gapMs)
          } else {
            sleepInterruptibly(gapMs, next.generation)
          }
        } else if (!completedNormally || !sessionState.isCurrent(next.generation)) {
          pauseAndFlushActiveTrack()
        }
      } catch (_: InterruptedException) {
        if (closed) break
      } catch (_: Exception) {
      }
    }
    drainAndAbandonFocus(withTailPad = false)
  }

  private fun requestFocusFor(useHfp: Boolean) {
    if (activeFocusRequest != null && sessionState.activeFocusHfp == useHfp) return
    drainAndAbandonFocus(withTailPad = true)

    val attrs = buildAudioAttributes(useHfp)
    val gain = if (useHfp) {
      AudioManager.AUDIOFOCUS_GAIN_TRANSIENT
    } else {
      AudioManager.AUDIOFOCUS_GAIN_TRANSIENT_MAY_DUCK
    }
    val req = AudioFocusRequest.Builder(gain)
      .setAudioAttributes(attrs)
      .setOnAudioFocusChangeListener { }
      .build()
    audioManager.requestAudioFocus(req)
    activeFocusRequest = req
    sessionState.activeFocusHfp = useHfp

    if (useHfp) {
      var scoAttached = false
      var legacyScoStarted = false
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        val sco = audioManager.availableCommunicationDevices.firstOrNull {
          it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO || it.type == AudioDeviceInfo.TYPE_BLE_HEADSET
        }
        if (sco != null) {
          audioManager.mode = AudioManager.MODE_IN_COMMUNICATION
          scoAttached = try {
            audioManager.setCommunicationDevice(sco)
          } catch (_: Exception) {
            false
          }
          sessionState.markCommunicationMode(scoSuccess = scoAttached, legacySco = false)
        }
      } else {
        legacyScoStarted = startLegacyScoIfAvailable()
        if (legacyScoStarted) {
          scoAttached = true
          sessionState.markCommunicationMode(scoSuccess = true, legacySco = true)
        }
      }
      if (scoAttached) {
        sleepLeadIn(SCO_LEAD_IN_MS)
      }
    }
  }

  @Suppress("DEPRECATION")
  private fun startLegacyScoIfAvailable(): Boolean {
    val hasScoOutput = try {
      audioManager.isBluetoothScoAvailableOffCall &&
        audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS).any {
          it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO
        }
    } catch (_: Exception) {
      false
    }
    if (!hasScoOutput) return false
    return try {
      audioManager.mode = AudioManager.MODE_IN_COMMUNICATION
      audioManager.startBluetoothSco()
      audioManager.isBluetoothScoOn = true
      true
    } catch (_: Exception) {
      false
    }
  }

  private fun drainAndAbandonFocus(withTailPad: Boolean) {
    if (withTailPad && !stopPending.get() && !closed) {
      activeTrack?.let { tr ->
        try {
          val tailPad = ByteArray(2048) // ~64ms drain on persistent track before teardown
          tr.write(tailPad, 0, tailPad.size, AudioTrack.WRITE_BLOCKING)
        } catch (_: Exception) {}
      }
    }
    releaseActiveTrack()
    activeFocusRequest?.let { req ->
      try {
        audioManager.abandonAudioFocusRequest(req)
      } catch (_: Exception) {}
    }
    activeFocusRequest = null

    val teardown = sessionState.consumeTeardownActions()
    if (teardown.clearModernSco && Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
      try {
        audioManager.clearCommunicationDevice()
      } catch (_: Exception) {}
    }
    if (teardown.stopLegacySco) {
      stopLegacySco()
    }
    if (teardown.restoreNormalMode) {
      try {
        audioManager.mode = AudioManager.MODE_NORMAL
      } catch (_: Exception) {}
    }
  }

  @Suppress("DEPRECATION")
  private fun stopLegacySco() {
    try {
      audioManager.isBluetoothScoOn = false
    } catch (_: Exception) {}
    try {
      audioManager.stopBluetoothSco()
    } catch (_: Exception) {}
  }

  private fun buildAudioAttributes(useHfp: Boolean): AudioAttributes =
    AudioAttributes.Builder()
      .setUsage(
        if (useHfp) AudioAttributes.USAGE_VOICE_COMMUNICATION
        else AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE
      )
      .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
      .build()

  private fun ensureTrack(useHfp: Boolean): AudioTrack {
    val existing = activeTrack
    if (existing != null && activeTrackHfp == useHfp && existing.state == AudioTrack.STATE_INITIALIZED) {
      if (existing.playState != AudioTrack.PLAYSTATE_PLAYING) {
        existing.play()
      }
      return existing
    }
    releaseActiveTrack()

    val minBuf = AudioTrack.getMinBufferSize(
      SAMPLE_RATE,
      AudioFormat.CHANNEL_OUT_MONO,
      AudioFormat.ENCODING_PCM_16BIT,
    ).coerceAtLeast(4096)

    val track = AudioTrack.Builder()
      .setAudioAttributes(buildAudioAttributes(useHfp))
      .setAudioFormat(
        AudioFormat.Builder()
          .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
          .setSampleRate(SAMPLE_RATE)
          .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
          .build()
      )
      .setBufferSizeInBytes(minBuf)
      .setTransferMode(AudioTrack.MODE_STREAM)
      .build()
    track.play()
    activeTrack = track
    activeTrackHfp = useHfp
    return track
  }

  private fun pauseAndFlushActiveTrack() {
    activeTrack?.let { tr ->
      try {
        tr.pause()
        tr.flush()
      } catch (_: Exception) {}
    }
  }

  private fun releaseActiveTrack() {
    val tr = activeTrack ?: return
    activeTrack = null
    activeTrackHfp = null
    try {
      tr.pause()
      tr.flush()
      tr.stop()
    } catch (_: Exception) {}
    try {
      tr.release()
    } catch (_: Exception) {}
  }

  private fun playPcmClip(pcm: ByteArray, useHfp: Boolean, gen: Long): Boolean {
    if (pcm.isEmpty()) return true
    val track = ensureTrack(useHfp)
    var offset = 0
    val chunkBytes = 1024 // 32ms slices for responsive urgent/abort preemption
    while (offset < pcm.size && !closed && !stopPending.get() && sessionState.isCurrent(gen)) {
      val count = minOf(chunkBytes, pcm.size - offset)
      val written = track.write(pcm, offset, count, AudioTrack.WRITE_BLOCKING)
      if (written <= 0) break
      offset += written
    }
    return offset >= pcm.size && !closed && !stopPending.get() && sessionState.isCurrent(gen)
  }

  private fun writeSilentGapPcm(useHfp: Boolean, gen: Long, gapMs: Long) {
    val byteLen = ((gapMs * BYTES_PER_MS).toInt() and 1.inv()).coerceAtLeast(0)
    if (byteLen == 0) return
    val track = ensureTrack(useHfp)
    val zero = ByteArray(minOf(byteLen, 1024))
    var remaining = byteLen
    while (remaining > 0 && !closed && !stopPending.get() && sessionState.isCurrent(gen)) {
      val n = minOf(remaining, zero.size)
      val written = track.write(zero, 0, n, AudioTrack.WRITE_BLOCKING)
      if (written <= 0) break
      remaining -= written
    }
  }

  private fun speakFallbackTts(cueName: String, useHfp: Boolean, gen: Long): Boolean {
    if (!ttsReady) return true
    val engine = tts ?: return true
    val text = cueName.replace("_", " ")
    val uttId = "hud_${ttsUttSeq.incrementAndGet()}_$cueName"
    val latch = CountDownLatch(1)
    ttsLatches[uttId] = latch
    return try {
      engine.setAudioAttributes(buildAudioAttributes(useHfp))
      val rc = engine.speak(text, TextToSpeech.QUEUE_FLUSH, null, uttId)
      if (rc != TextToSpeech.SUCCESS) return false
      val deadlineNs = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(4000L)
      while (!closed && !stopPending.get() && sessionState.isCurrent(gen)) {
        if (latch.await(50L, TimeUnit.MILLISECONDS)) {
          return true
        }
        if (System.nanoTime() >= deadlineNs) break
      }
      if (!sessionState.isCurrent(gen) || stopPending.get() || closed) {
        try { engine.stop() } catch (_: Exception) {}
        return false
      }
      true
    } finally {
      ttsLatches.remove(uttId)
    }
  }

  private fun sleepInterruptibly(totalMs: Long, gen: Long) {
    val deadlineNs = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(totalMs)
    while (!closed && !stopPending.get() && sessionState.isCurrent(gen)) {
      val remMs = TimeUnit.NANOSECONDS.toMillis(deadlineNs - System.nanoTime())
      if (remMs <= 0L) break
      Thread.sleep(minOf(remMs, 25L))
    }
  }

  private fun sleepLeadIn(totalMs: Long) {
    val deadlineNs = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(totalMs)
    while (!closed && !stopPending.get()) {
      val remMs = TimeUnit.NANOSECONDS.toMillis(deadlineNs - System.nanoTime())
      if (remMs <= 0L) break
      Thread.sleep(minOf(remMs, 30L))
    }
  }
}
