package com.reccehud.bridge.ui.theme

import android.app.Activity
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.SideEffect
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalView
import androidx.core.view.WindowCompat
import com.reccehud.bridge.generated.RecceSpec

val HudBg = Color(RecceSpec.Palette.COMPANION_BG)
val HudPanel = Color(RecceSpec.Palette.COMPANION_PANEL)
val HudPanelAlt = Color(RecceSpec.Palette.COMPANION_PANEL_ALT)
val HudBorder = Color(RecceSpec.Palette.COMPANION_BORDER)
val HudText = Color(RecceSpec.Palette.COMPANION_TEXT)
val HudMuted = Color(RecceSpec.Palette.COMPANION_MUTED)
val HudCyan = Color(RecceSpec.Palette.COMPANION_CYAN)
val HudEmerald = Color(RecceSpec.Palette.COMPANION_EMERALD)
val HudAmber = Color(RecceSpec.Palette.COMPANION_AMBER)
val HudRose = Color(RecceSpec.Palette.COMPANION_ROSE)
val HudPurple = Color(RecceSpec.Palette.COMPANION_PURPLE)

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
