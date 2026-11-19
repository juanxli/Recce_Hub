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
import com.reccehud.bridge.protocol.HudCuePacket
import com.reccehud.bridge.protocol.HudProtocol
import java.util.Locale
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong

private data class QueuedCue(
  val cueName: String,
  val tightLink: Boolean,
  val useHfpRoute: Boolean,
  val generation: Long,
)

/**
 * Gapless 16kHz mono PCM co-driver player backed by the bundled 69-clip WAV bank
 * in assets/audio, with NAV Duck (Android Auto/Spotify ducking) and HFP Call routing.
 */
class CoDriverAudioEngine(context: Context) {
  private val appContext = context.applicationContext
  private val audioManager = appContext.getSystemService(Context.AUDIO_SERVICE) as AudioManager
  private val pcmCache = ConcurrentHashMap<String, ByteArray>()
  private val queue = LinkedBlockingQueue<QueuedCue>()
  private val generation = AtomicLong(0L)
  private val loadedClips = AtomicInteger(0)

  @Volatile private var hfpRoutePreferred: Boolean = false
  @Volatile private var ttsReady: Boolean = false
  @Volatile private var closed: Boolean = false
  private var tts: TextToSpeech? = null
  private var activeFocusRequest: AudioFocusRequest? = null
  private var activeFocusHfp: Boolean? = null

  private val workerThread = Thread({ workerLoop() }, "CoDriverAudioThread").apply {
    isDaemon = true
    priority = Thread.MAX_PRIORITY - 1
    start()
  }

  init {
    preloadWavBankAsync()
    tts = TextToSpeech(appContext) { status ->
      if (status == TextToSpeech.SUCCESS) {
        tts?.language = Locale.US
        tts?.setSpeechRate(1.18f)
        ttsReady = true
      }
    }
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
        generation.incrementAndGet()
        queue.clear()
      }
      val gen = generation.get()
      val useHfp = pkt.isHfpRoute || hfpRoutePreferred
      queue.offer(QueuedCue(name, pkt.isIntoTightLink, useHfp, gen))
      onLog("RX CUE #${pkt.cueId} ($name) flags=0x${pkt.flags.toString(16)}")
    }
  }

  fun playTestCue(onLog: (String) -> Unit) {
    val gen = generation.get()
    val useHfp = hfpRoutePreferred
    queue.offer(QueuedCue("D_100", tightLink = false, useHfpRoute = useHfp, generation = gen))
    queue.offer(QueuedCue("R3", tightLink = true, useHfpRoute = useHfp, generation = gen))
    queue.offer(QueuedCue("CAUTION", tightLink = false, useHfpRoute = useHfp, generation = gen))
    onLog("Local test: 100m Right 3 Caution (${if (useHfp) "HFP CALL" else "NAV DUCK"})")
  }

  fun stopAll() {
    generation.incrementAndGet()
    queue.clear()
    try {
      tts?.stop()
    } catch (_: Exception) {}
    abandonAudioFocus()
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
      for (name in HudProtocol.CUE_NAMES) {
        if (closed) break
        loadClipPcm(name)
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
      if (pcmCache.putIfAbsent(cueName, pcm) == null) {
        loadedClips.incrementAndGet()
      }
      pcm
    } catch (_: Exception) {
      null
    }
  }

  private fun workerLoop() {
    while (!closed) {
      try {
        val next = queue.poll(250, TimeUnit.MILLISECONDS)
        if (next == null) {
          if (queue.isEmpty()) abandonAudioFocus()
          continue
        }
        if (next.generation != generation.get()) continue
        requestFocusFor(next.useHfpRoute)
        val pcm = loadClipPcm(next.cueName)
        if (pcm != null) {
          playPcmClip(pcm, next.useHfpRoute, next.generation)
        } else {
          speakFallbackTts(next.cueName, next.useHfpRoute)
        }
        if (next.generation == generation.get() && !queue.isEmpty()) {
          val gapMs = if (next.tightLink) 18L else 80L
          Thread.sleep(gapMs)
        }
      } catch (_: InterruptedException) {
        if (closed) break
      } catch (_: Exception) {
      }
    }
    abandonAudioFocus()
  }

  private fun requestFocusFor(useHfp: Boolean) {
    if (activeFocusRequest != null && activeFocusHfp == useHfp) return
    abandonAudioFocus()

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
    activeFocusHfp = useHfp

    var scoAttached = false
    if (useHfp) {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        val sco = audioManager.availableCommunicationDevices.firstOrNull {
          it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO || it.type == AudioDeviceInfo.TYPE_BLE_HEADSET
        }
        if (sco != null) {
          audioManager.mode = AudioManager.MODE_IN_COMMUNICATION
          scoAttached = audioManager.setCommunicationDevice(sco)
        }
      }
    }
    if (!scoAttached && activeFocusHfp == true) {
      activeFocusHfp = false
    }
  }

  private fun abandonAudioFocus() {
    activeFocusRequest?.let { req ->
      try {
        audioManager.abandonAudioFocusRequest(req)
      } catch (_: Exception) {}
    }
    if (activeFocusHfp == true) {
      if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
        try {
          audioManager.clearCommunicationDevice()
        } catch (_: Exception) {}
      }
      try {
        audioManager.mode = AudioManager.MODE_NORMAL
      } catch (_: Exception) {}
    }
    activeFocusRequest = null
    activeFocusHfp = null
  }

  private fun buildAudioAttributes(useHfp: Boolean): AudioAttributes =
    AudioAttributes.Builder()
      .setUsage(
        if (useHfp) AudioAttributes.USAGE_VOICE_COMMUNICATION
        else AudioAttributes.USAGE_ASSISTANCE_NAVIGATION_GUIDANCE
      )
      .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
      .build()

  private fun playPcmClip(pcm: ByteArray, useHfp: Boolean, gen: Long) {
    if (pcm.isEmpty()) return
    val sampleRate = 16000
    val minBuf = AudioTrack.getMinBufferSize(
      sampleRate,
      AudioFormat.CHANNEL_OUT_MONO,
      AudioFormat.ENCODING_PCM_16BIT,
    ).coerceAtLeast(2048)

    val track = AudioTrack.Builder()
      .setAudioAttributes(buildAudioAttributes(useHfp))
      .setAudioFormat(
        AudioFormat.Builder()
          .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
          .setSampleRate(sampleRate)
          .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
          .build()
      )
      .setBufferSizeInBytes(minBuf)
      .setTransferMode(AudioTrack.MODE_STREAM)
      .build()

    try {
      track.play()
      var offset = 0
      val chunkBytes = 1024 // 32ms slices for fast urgent/abort preempt
      while (offset < pcm.size && !closed && generation.get() == gen) {
        val count = minOf(chunkBytes, pcm.size - offset)
        val written = track.write(pcm, offset, count, AudioTrack.WRITE_BLOCKING)
        if (written <= 0) break
        offset += written
      }
      if (generation.get() == gen) {
        // Tail padding lets final buffered samples drain cleanly before next clip
        val pad = ByteArray(1024)
        track.write(pad, 0, pad.size, AudioTrack.WRITE_BLOCKING)
      }
    } finally {
      try {
        track.pause()
        track.flush()
        track.stop()
      } catch (_: Exception) {}
      track.release()
    }
  }

  private fun speakFallbackTts(cueName: String, useHfp: Boolean) {
    if (!ttsReady) return
    val text = cueName.replace("_", " ")
    tts?.setAudioAttributes(buildAudioAttributes(useHfp))
    tts?.speak(text, TextToSpeech.QUEUE_ADD, null, cueName)
  }
}
