package com.reccehud.bridge

import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.Surface
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.toArgb
import com.reccehud.bridge.ui.theme.HudBg
import com.reccehud.bridge.ui.theme.RECCEHUDTheme

class MainActivity : ComponentActivity() {
  override fun onCreate(savedInstanceState: Bundle?) {
    super.onCreate(savedInstanceState)

    val darkArgb = HudBg.toArgb()
    enableEdgeToEdge(
      statusBarStyle = SystemBarStyle.dark(darkArgb),
      navigationBarStyle = SystemBarStyle.dark(darkArgb),
    )
    setContent {
      RECCEHUDTheme {
        Surface(modifier = Modifier.fillMaxSize(), color = HudBg) {
          MainNavigation()
        }
      }
    }
  }
}
