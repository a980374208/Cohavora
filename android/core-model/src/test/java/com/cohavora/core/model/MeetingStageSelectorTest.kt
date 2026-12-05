// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class MeetingStageSelectorTest {

    private fun participant(
        id: String,
        name: String,
        isLocal: Boolean = false,
        videoEnabled: Boolean = true,
        screenShareActive: Boolean = false
    ) = ParticipantUi(
        identity = id,
        displayName = name,
        shortName = name.first().toString(),
        roleLabel = if (isLocal) "我" else "参会者",
        department = "研发",
        audioMuted = false,
        videoEnabled = videoEnabled,
        speaking = false,
        handRaised = false,
        accentHex = 0xFF0969DA,
        deviceType = "Android",
        isLocal = isLocal,
        screenShareActive = screenShareActive
    )

    @Test
    fun doubleTapPipSwapsLocalAndRemoteAndIgnoresPrimaryDoubleTap() {
        val local = participant("local", "林晨 (我)", isLocal = true)
        val remoteA = participant("r-a", "周明", videoEnabled = true)
        val remoteB = participant("r-b", "苏瑶", videoEnabled = false)
        val participants = listOf(local, remoteA, remoteB)

        val initial = MeetingStageSelector.resolveStage(participants, pinnedId = null, previousPrimaryId = null)
        assertEquals("r-a", initial.primary?.identity)
        assertEquals("local", initial.pip?.identity)

        // Double-tap the current primary view itself: no switch
        val tapPrimary = MeetingStageSelector.onTileDoubleTap(
            tapped = remoteA,
            layoutMode = MeetingLayoutMode.ImmersivePip,
            participants = participants,
            currentPinnedId = null,
            currentPreviousPrimaryId = null
        )
        assertNull(tapPrimary.switchedToName)
        assertNull(tapPrimary.nextPinnedId)

        // Double-tap the PiP window: switch Lin Chen to primary view, moving Zhou Ming into PiP
        val tapPip = MeetingStageSelector.onTileDoubleTap(
            tapped = local,
            layoutMode = MeetingLayoutMode.ImmersivePip,
            participants = participants,
            currentPinnedId = null,
            currentPreviousPrimaryId = null
        )
        assertEquals(MeetingLayoutMode.ImmersivePip, tapPip.nextLayoutMode)
        assertEquals("local", tapPip.nextPinnedId)
        assertEquals("r-a", tapPip.nextPreviousPrimaryId)
        assertEquals("林晨 (我)", tapPip.switchedToName)

        val afterSwap = MeetingStageSelector.resolveStage(
            participants = participants,
            pinnedId = tapPip.nextPinnedId,
            previousPrimaryId = tapPip.nextPreviousPrimaryId
        )
        assertEquals("local", afterSwap.primary?.identity)
        assertEquals("r-a", afterSwap.pip?.identity)

        // Double-tap the PiP window (Zhou Ming) again: switch Zhou Ming back to primary view
        val swapBack = MeetingStageSelector.onTileDoubleTap(
            tapped = remoteA,
            layoutMode = MeetingLayoutMode.ImmersivePip,
            participants = participants,
            currentPinnedId = tapPip.nextPinnedId,
            currentPreviousPrimaryId = tapPip.nextPreviousPrimaryId
        )
        assertEquals("r-a", swapBack.nextPinnedId)
        assertEquals("local", swapBack.nextPreviousPrimaryId)
        assertEquals("周明", swapBack.switchedToName)
    }

    @Test
    fun doubleTapInSpeakerFocusAndGrid2x2TransitionsCorrectly() {
        val local = participant("local", "林晨 (我)", isLocal = true)
        val remoteA = participant("r-a", "周明")
        val remoteB = participant("r-b", "苏瑶")
        val three = listOf(local, remoteA, remoteB)

        // Double-tap thumbnail r-b in SpeakerFocus: switch it to primary view
        val focusTap = MeetingStageSelector.onTileDoubleTap(
            tapped = remoteB,
            layoutMode = MeetingLayoutMode.SpeakerFocus,
            participants = three,
            currentPinnedId = null,
            currentPreviousPrimaryId = null
        )
        assertEquals(MeetingLayoutMode.SpeakerFocus, focusTap.nextLayoutMode)
        assertEquals("r-b", focusTap.nextPinnedId)
        assertEquals("r-a", focusTap.nextPreviousPrimaryId)
        assertEquals("苏瑶", focusTap.switchedToName)

        // Double-tap current primary view r-b in SpeakerFocus: no switch
        val focusPrimaryTap = MeetingStageSelector.onTileDoubleTap(
            tapped = remoteB,
            layoutMode = MeetingLayoutMode.SpeakerFocus,
            participants = three,
            currentPinnedId = focusTap.nextPinnedId,
            currentPreviousPrimaryId = focusTap.nextPreviousPrimaryId
        )
        assertNull(focusPrimaryTap.switchedToName)

        // Double-tap any tile in Grid2x2 (3 participants): switch to SpeakerFocus and set as primary view
        val grid3Tap = MeetingStageSelector.onTileDoubleTap(
            tapped = local,
            layoutMode = MeetingLayoutMode.Grid2x2,
            participants = three,
            currentPinnedId = null,
            currentPreviousPrimaryId = null
        )
        assertEquals(MeetingLayoutMode.SpeakerFocus, grid3Tap.nextLayoutMode)
        assertEquals("local", grid3Tap.nextPinnedId)
        assertEquals("林晨 (我)", grid3Tap.switchedToName)

        // Double-tap tile in Grid2x2 (2 participants): switch to ImmersivePip and set as primary view
        val two = listOf(local, remoteA)
        val grid2Tap = MeetingStageSelector.onTileDoubleTap(
            tapped = local,
            layoutMode = MeetingLayoutMode.Grid2x2,
            participants = two,
            currentPinnedId = null,
            currentPreviousPrimaryId = null
        )
        assertEquals(MeetingLayoutMode.ImmersivePip, grid2Tap.nextLayoutMode)
        assertEquals("local", grid2Tap.nextPinnedId)
        assertEquals("r-a", grid2Tap.nextPreviousPrimaryId)
    }

    @Test
    fun fallsBackWhenPinnedParticipantLeavesAndNoopsForSingleParticipant() {
        val local = participant("local", "林晨 (我)", isLocal = true)
        val remoteA = participant("r-a", "周明")

        // Automatically falls back to default primary view when pinnedId has left the meeting
        val fallbackStage = MeetingStageSelector.resolveStage(
            participants = listOf(local, remoteA),
            pinnedId = "left-user",
            previousPrimaryId = "left-prev"
        )
        assertEquals("r-a", fallbackStage.primary?.identity)
        assertEquals("local", fallbackStage.pip?.identity)

        // Double-tap causes no change when only 1 participant is present
        val singleTap = MeetingStageSelector.onTileDoubleTap(
            tapped = local,
            layoutMode = MeetingLayoutMode.ImmersivePip,
            participants = listOf(local),
            currentPinnedId = null,
            currentPreviousPrimaryId = null
        )
        assertNull(singleTap.switchedToName)
        assertEquals(MeetingLayoutMode.ImmersivePip, singleTap.nextLayoutMode)
    }

    @Test
    fun resolveShareOverlaySpeakerPrioritizesSharerCameraThenStickyActiveSpeaker() {
        val local = participant("local", "林晨 (我)", isLocal = true, videoEnabled = true)
        val sharerWithCam = ParticipantUi(
            identity = "sharer",
            displayName = "周明",
            shortName = "周",
            roleLabel = "正在共享",
            department = "内核组",
            audioMuted = false,
            videoEnabled = true,
            speaking = false,
            handRaised = false,
            accentHex = 0xFF0969DA,
            deviceType = "Windows",
            isLocal = false,
            videoTrackKey = "sharer:screen",
            screenShareActive = true,
            cameraEnabled = true,
            cameraTrackKey = "sharer:cam",
            screenShareTrackKey = "sharer:screen"
        )
        val sharerNoCam = sharerWithCam.copy(cameraEnabled = false, cameraTrackKey = null)
        val speakerB = participant("r-b", "苏瑶", videoEnabled = true).copy(speaking = true)
        val listenerC = participant("r-c", "陈浩", videoEnabled = true).copy(speaking = false)

        // 1. Display the sharer first when the sharer's camera is on
        assertEquals(
            "sharer",
            MeetingStageSelector.resolveShareOverlaySpeaker(listOf(local, sharerWithCam, speakerB), stickySpeakerId = "r-b")?.identity
        )

        // 2. When the sharer's camera is off, prioritize debounced stickySpeaker / active speaker
        assertEquals(
            "r-c",
            MeetingStageSelector.resolveShareOverlaySpeaker(listOf(local, sharerNoCam, listenerC, speakerB), stickySpeakerId = "r-c")?.identity
        )
        assertEquals(
            "r-b",
            MeetingStageSelector.resolveShareOverlaySpeaker(listOf(local, sharerNoCam, listenerC, speakerB), stickySpeakerId = null)?.identity
        )

        // 3. When nobody is speaking and the sharer's camera is off, fall back to the sharer (avatar)
        assertEquals(
            "sharer",
            MeetingStageSelector.resolveShareOverlaySpeaker(listOf(local, sharerNoCam, listenerC), stickySpeakerId = null)?.identity
        )
    }

    @Test
    fun nextLayoutModeCyclesAllThreeModesAndSharePagerPageCountRespectsLayout() {
        assertEquals(MeetingLayoutMode.SpeakerFocus, MeetingStageSelector.nextLayoutMode(MeetingLayoutMode.ImmersivePip))
        assertEquals(MeetingLayoutMode.Grid2x2, MeetingStageSelector.nextLayoutMode(MeetingLayoutMode.SpeakerFocus))
        assertEquals(MeetingLayoutMode.ImmersivePip, MeetingStageSelector.nextLayoutMode(MeetingLayoutMode.Grid2x2))

        assertEquals(1, MeetingStageSelector.resolveSharePagerPageCount(false, MeetingLayoutMode.Grid2x2, 3))
        assertEquals(4, MeetingStageSelector.resolveSharePagerPageCount(true, MeetingLayoutMode.Grid2x2, 3))
        assertEquals(2, MeetingStageSelector.resolveSharePagerPageCount(true, MeetingLayoutMode.Grid2x2, 0))
        assertEquals(2, MeetingStageSelector.resolveSharePagerPageCount(true, MeetingLayoutMode.SpeakerFocus, 3))
        assertEquals(2, MeetingStageSelector.resolveSharePagerPageCount(true, MeetingLayoutMode.ImmersivePip, 3))
    }
}
