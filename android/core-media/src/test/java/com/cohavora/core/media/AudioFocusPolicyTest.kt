// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.media.AudioManager
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class AudioFocusPolicyTest {

    @Test
    fun transientAndPermanentFocusChangesEmitDeduplicatedTransitions() {
        val policy = AudioFocusPolicy()

        val duck = policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK)
        assertEquals(AudioInterruptionEvent.Ducked, duck)
        assertFalse(policy.isInterrupted)

        val transientLoss = policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)
        assertTrue(transientLoss is AudioInterruptionEvent.Interrupted && transientLoss.transient)
        assertTrue(policy.isInterrupted)

        // -4 = Android hidden/system-level AUDIOFOCUS_LOSS_TRANSIENT_EXCLUSIVE; verify idempotent deduplication without duplicate dispatch
        assertNull(policy.onAudioFocusChange(-4))

        val gained = policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_GAIN)
        assertTrue(gained is AudioInterruptionEvent.Resumed)
        assertFalse(policy.isInterrupted)
        assertNull(policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_GAIN))

        val permanentLoss = policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS)
        assertTrue(permanentLoss is AudioInterruptionEvent.Interrupted && !permanentLoss.transient)
        assertTrue(policy.isInterrupted)
        assertTrue(policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_GAIN) is AudioInterruptionEvent.Resumed)
    }

    @Test
    fun telecomModeAndAudioFocusCombineWithoutPrematureResume() {
        val policy = AudioFocusPolicy()

        val ringEv = policy.onAudioModeChanged(AudioManager.MODE_RINGTONE)
        assertTrue(ringEv is AudioInterruptionEvent.Interrupted && ringEv.transient)

        // Focus loss arrives while already interrupted by telecom mode -> deduplicated
        assertNull(policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT))
        // Call picked up -> still interrupted, no duplicate event
        assertNull(policy.onAudioModeChanged(AudioManager.MODE_IN_CALL))

        // Telecom exits first, focus still lost -> do NOT resume yet
        assertNull(policy.onAudioModeChanged(AudioManager.MODE_IN_COMMUNICATION))
        assertTrue(policy.isInterrupted)

        // Focus regained -> now emits Resumed
        val resumed = policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_GAIN)
        assertTrue(resumed is AudioInterruptionEvent.Resumed)
        assertFalse(policy.isInterrupted)
    }
}
