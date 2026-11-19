package com.reccehud.bridge.ui.main

import androidx.activity.ComponentActivity
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithText
import com.reccehud.bridge.ble.HudBridgeUiState
import com.reccehud.bridge.ui.theme.RECCEHUDTheme
import org.junit.Before
import org.junit.Rule
import org.junit.Test

class MainScreenTest {
  @get:Rule val composeTestRule = createAndroidComposeRule<ComponentActivity>()

  @Before
  fun setup() {
    composeTestRule.setContent {
      RECCEHUDTheme {
        HudCompanionContent(
          state = HudBridgeUiState(hasPermissions = true, bluetoothEnabled = true, cachedAudioClips = 69)
        )
      }
    }
  }

  @Test
  fun headerAndFlagButtons_render() {
    composeTestRule.onNodeWithText("RECCE HUD · BRIDGE").assertExists()
    composeTestRule.onNodeWithText("⚑ SET / CLR START FLAG").assertExists()
    composeTestRule.onNodeWithText("🏁 SET / CLR FINISH").assertExists()
  }
}
