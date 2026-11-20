package com.reccehud.bridge.audio

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AudioSessionStateTest {
  @Test
  fun bumpGeneration_invalidatesPriorPlaybackTokens() {
    val state = AudioSessionState()
    assertEquals(0L, state.currentGeneration())
    assertTrue(state.isCurrent(0L))

    val g1 = state.bumpGeneration()
    assertEquals(1L, g1)
    assertFalse(state.isCurrent(0L))
    assertTrue(state.isCurrent(1L))
  }

  @Test
  fun markCommunicationMode_withoutScoStillRestoresNormalMode() {
    val state = AudioSessionState()
    state.activeFocusHfp = true
    state.markCommunicationMode(scoSuccess = false, legacySco = false)

    assertTrue(state.modeSetToComm)
    assertFalse(state.scoAttached)
    assertFalse(state.legacyScoStarted)

    val actions = state.consumeTeardownActions()
    assertTrue(actions.restoreNormalMode)
    assertFalse(actions.clearModernSco)
    assertFalse(actions.stopLegacySco)
    assertNull(state.activeFocusHfp)
    assertFalse(state.modeSetToComm)

    // Subsequent consume is a no-op
    val second = state.consumeTeardownActions()
    assertFalse(second.restoreNormalMode)
    assertFalse(second.clearModernSco)
    assertFalse(second.stopLegacySco)
  }

  @Test
  fun consumeTeardownActions_tracksModernAndLegacyScoFlags() {
    val modern = AudioSessionState()
    modern.markCommunicationMode(scoSuccess = true, legacySco = false)
    val modernActions = modern.consumeTeardownActions()
    assertEquals(FocusTeardownActions(clearModernSco = true, stopLegacySco = false, restoreNormalMode = true), modernActions)

    val legacy = AudioSessionState()
    legacy.markCommunicationMode(scoSuccess = false, legacySco = true)
    val legacyActions = legacy.consumeTeardownActions()
    assertEquals(FocusTeardownActions(clearModernSco = false, stopLegacySco = true, restoreNormalMode = true), legacyActions)
  }
}
