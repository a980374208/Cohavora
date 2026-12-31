// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.kernel.KernelV1

internal data class RoomMediaSnapshot(
    val state: RoomConnectionBannerState,
    val generation: Long,
    val previousGeneration: Long,
    val planEnabled: Boolean,
)

/**
 * Only subscription/catalog events enter the owner queue. Audio and video
 * stay on their callback thread and consume the published roster snapshot.
 * An old Java listener can still call identity-only methods; native listeners
 * always use the overload carrying the immutable participant SID.
 */
internal abstract class RoomMediaEvents(
    private val epoch: Long,
    private val peers: RoomParticipants,
    private val video: VideoRenderRouter,
    private val live: () -> Boolean,
    private val audio: RoomRemoteAudio,
    private val update: ((RoomMediaSnapshot) -> Boolean) -> Unit,
    private val readGeneration: () -> Long,
) : KernelV1.Events {
    final override fun onSubscribed(participant: String, sid: String, kind: Int, source: Int) =
        onSubscribed(participant, null, sid, kind, source)

    final override fun onSubscribed(
        participant: String, participantSid: String?, sid: String, kind: Int, source: Int,
    ) = update { snapshot ->
        val generation = readGeneration().takeIf { it > 0L } ?: snapshot.generation
        val connected = snapshot.state == RoomConnectionBannerState.Connected
        val sameAudio = kind == RoomParticipants.TRACK_KIND_AUDIO &&
            snapshot.state == RoomConnectionBannerState.Reconnecting &&
            generation > 0L && generation == snapshot.previousGeneration &&
            !participantSid.isNullOrBlank() && peers.active[participant]?.sid == participantSid
        val defer = if (participantSid != null) !connected && !sameAudio else
            snapshot.state == RoomConnectionBannerState.Reconnecting && generation > snapshot.previousGeneration
        peers.subscribe(
            participant, sid, kind, source, generation,
            defer = defer, requiresCatalog = snapshot.planEnabled, participantSid = participantSid,
        ) && connected
    }

    final override fun onUnsubscribed(participant: String, sid: String, kind: Int) =
        onUnsubscribed(participant, null, sid, kind)

    final override fun onUnsubscribed(
        participant: String, participantSid: String?, sid: String, kind: Int,
    ) = update { snapshot ->
        peers.unsubscribe(participant, sid, kind, participantSid)
        snapshot.state == RoomConnectionBannerState.Connected
    }

    final override fun onRemoteCatalogChanged(
        roomGeneration: Long, catalogRevision: Long, publications: Array<KernelV1.RemotePublication>?,
    ) = update { snapshot ->
        if (!snapshot.planEnabled || roomGeneration <= 0L || roomGeneration < snapshot.generation) return@update false
        peers.updateCatalog(
            roomGeneration, catalogRevision, publications,
            defer = snapshot.state != RoomConnectionBannerState.Connected,
        )
    }

    final override fun onVideo(participant: String, sid: String, frame: Long) =
        onVideo(participant, null, sid, frame)

    final override fun onVideo(participant: String, participantSid: String?, sid: String, frame: Long) {
        if (!live() || !peers.acceptsMedia(participant, participantSid, sid)) {
            video.discardFrame(frame)
        } else {
            video.offerFrame(epoch, participant, sid, frame)
        }
    }

    final override fun onAudio(participant: String, sid: String, pcm: ShortArray, sampleRate: Int, channels: Int) =
        onAudio(participant, null, sid, pcm, sampleRate, channels)

    final override fun onAudio(
        participant: String, participantSid: String?, sid: String, pcm: ShortArray, sampleRate: Int, channels: Int,
    ) {
        if (live()) audio.offer(peers, epoch, participant, participantSid, sid, pcm, sampleRate, channels)
    }

    final override fun onRemoteVoiceActivity(participant: String, sid: String, speaking: Boolean) =
        onRemoteVoiceActivity(participant, null, sid, speaking)

    final override fun onRemoteVoiceActivity(
        participant: String, participantSid: String?, sid: String, speaking: Boolean,
    ) {
        if (speaking && live()) peers.extendSpeaking(epoch, participant, participantSid, sid)
    }
}
