package com.reccehud.bridge.ui.theme

import android.app.Activity
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalView
import androidx.core.view.WindowCompat

val HudBg = Color(0xFF070A0F)
val HudPanel = Color(0xFF101622)
val HudPanelAlt = Color(0xFF172031)
val HudBorder = Color(0xFF28354D)
val HudText = Color(0xFFF1F5F9)
val HudMuted = Color(0xFF94A3B8)
val HudCyan = Color(0xFF22D3EE)
val HudEmerald = Color(0xFF34D399)
val HudAmber = Color(0xFFFBBF24)
val HudRose = Color(0xFFFB7185)
val HudPurple = Color(0xFFC084FC)

private val MotorsportDarkScheme = darkColorScheme(
  primary = HudPurple,
  onPrimary = Color(0xFF090D16),
  primaryContainer = Color(0xFF2A1842),
  onPrimaryContainer = Color(0xFFE9D5FF),
  secondary = HudCyan,
  onSecondary = HudBg,
  tertiary = HudEmerald,
  background = HudBg,
  onBackground = HudText,
  surface = HudPanel,
  onSurface = HudText,
  surfaceVariant = HudPanelAlt,
  onSurfaceVariant = HudMuted,
  outline = HudBorder,
  error = HudRose,
)

@Composable
fun RECCEHUDTheme(
  content: @Composable () -> Unit,
) {
  val view = LocalView.current
  if (!view.isInEditMode) {
    SideEffect {
      val window = (view.context as? Activity)?.window
      if (window != null) {
        WindowCompat.getInsetsController(window, view).apply {
          isAppearanceLightStatusBars = false
          isAppearanceLightNavigationBars = false
        }
      }
    }
  }

  MaterialTheme(
    colorScheme = MotorsportDarkScheme,
    typography = Typography,
    content = content,
  )
}
