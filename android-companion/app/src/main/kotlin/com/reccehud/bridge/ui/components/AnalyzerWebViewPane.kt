package com.reccehud.bridge.ui.components

import android.annotation.SuppressLint
import android.os.Handler
import android.os.Looper
import android.view.ViewGroup
import android.webkit.JavascriptInterface
import android.webkit.WebChromeClient
import android.webkit.WebView
import android.webkit.WebViewClient
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.unit.dp
import androidx.compose.ui.viewinterop.AndroidView
import com.reccehud.bridge.ble.BleLinkState
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.ui.theme.HudBorder
import com.reccehud.bridge.ui.theme.HudCyan
import com.reccehud.bridge.ui.theme.HudEmerald
import com.reccehud.bridge.ui.theme.HudMuted
import com.reccehud.bridge.ui.theme.HudRose

@SuppressLint("SetJavaScriptEnabled")
@Composable
internal fun AnalyzerWebViewPane(
  state: HudBridgeUiState,
  getLocalFiles: () -> List<String>,
  readFileBase64: (String) -> String?,
  onClearDownloads: () -> Unit,
  onUploadCustomTrack: (String, String) -> Unit,
  modifier: Modifier = Modifier,
) {
  var webViewRef by remember { mutableStateOf<WebView?>(null) }
  var webReady by remember { mutableStateOf(false) }
  val isLinkedState = rememberUpdatedState(state.linkState == BleLinkState.LINKED)
  val uploadTrackCb = rememberUpdatedState(onUploadCustomTrack)

  val jsBridge = remember(getLocalFiles, readFileBase64) {
    val mainHandler = Handler(Looper.getMainLooper())
    object {
      @JavascriptInterface
      fun getFileCount(): Int = getLocalFiles().size

      @JavascriptInterface
      fun getFileName(index: Int): String = getLocalFiles().getOrNull(index).orEmpty()

      @JavascriptInterface
      fun getFileBase64(index: Int): String {
        val name = getLocalFiles().getOrNull(index) ?: return ""
        return readFileBase64(name).orEmpty()
      }

      @JavascriptInterface
      fun isBleConnected(): Boolean = isLinkedState.value

      @JavascriptInterface
      fun uploadTrackToHud(fileName: String, json: String): Boolean {
        if (!isLinkedState.value) return false
        val safeName = fileName.trim().ifEmpty { "custom_track.json" }.take(31)
        val payloadBytes = json.toByteArray(Charsets.UTF_8)
        if (payloadBytes.isEmpty() || payloadBytes.size > 32768) return false
        mainHandler.post { uploadTrackCb.value(safeName, json) }
        return true
      }
    }
  }

  fun pushFilesToWebView(wv: WebView?) {
    val target = wv ?: return
    target.evaluateJavascript(
      "window.RecceHudApp && (window.RecceHudApp.ingestFromAndroidBridge ? window.RecceHudApp.ingestFromAndroidBridge() : null);",
      null,
    )
  }

  LaunchedEffect(webReady, state.transfer.downloadedFiles) {
    if (webReady && state.transfer.downloadedFiles.isNotEmpty()) {
      pushFilesToWebView(webViewRef)
    }
  }

  DisposableEffect(Unit) {
    onDispose {
      webViewRef?.destroy()
      webViewRef = null
    }
  }

  Column(
    modifier = modifier,
    verticalArrangement = Arrangement.spacedBy(8.dp),
  ) {
    Row(
      modifier = Modifier.fillMaxWidth(),
      horizontalArrangement = Arrangement.spacedBy(8.dp),
      verticalAlignment = Alignment.CenterVertically,
    ) {
      ActionButton(
        label = "↻ RELOAD DATA",
        container = Color(0xFF082F49),
        content = HudCyan,
        border = HudCyan,
        modifier = Modifier.weight(1f),
        onClick = { pushFilesToWebView(webViewRef) },
      )
      ActionButton(
        label = "CLEAR",
        container = Color(0xFF3F0D1C),
        content = HudRose,
        border = HudRose,
        modifier = Modifier.weight(0.6f),
        onClick = {
          onClearDownloads()
          webViewRef?.evaluateJavascript("window.RecceHudApp && window.RecceHudApp.clearAll();", null)
        },
      )
      StatusPill(
        text = "${state.transfer.downloadedFiles.size} FILES",
        accent = if (state.transfer.downloadedFiles.isNotEmpty()) HudEmerald else HudMuted,
      )
    }

    Box(
      modifier = Modifier
        .weight(1f)
        .fillMaxWidth()
        .clip(RoundedCornerShape(10.dp))
        .border(1.dp, HudBorder, RoundedCornerShape(10.dp)),
    ) {
      AndroidView(
        factory = { ctx ->
          WebView(ctx).apply {
            layoutParams = ViewGroup.LayoutParams(
              ViewGroup.LayoutParams.MATCH_PARENT,
              ViewGroup.LayoutParams.MATCH_PARENT,
            )
            setBackgroundColor(0xFF0A0D14.toInt())
            settings.javaScriptEnabled = true
            settings.domStorageEnabled = true
            settings.allowFileAccess = true
            @Suppress("DEPRECATION")
            settings.allowFileAccessFromFileURLs = false
            addJavascriptInterface(jsBridge, "AndroidHudFiles")
            webChromeClient = WebChromeClient()
            webViewClient = object : WebViewClient() {
              override fun onPageFinished(view: WebView?, url: String?) {
                webReady = true
                pushFilesToWebView(view)
              }
            }
            loadUrl("file:///android_asset/analyzer/usb_data_parser.html")
            webViewRef = this
          }
        },
        modifier = Modifier.fillMaxSize(),
      )
    }
  }
}
