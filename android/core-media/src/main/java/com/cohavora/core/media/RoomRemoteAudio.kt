// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import kotlin.math.abs

/** Receipt published by the room owner. Signaling recovery can keep the transport alive. */
internal data class InboundRoom(val epoch: Long, val room: Long, val nativeGeneration: Long, val reconnecting: Boolean)

/**
 * WebRTC ADM owns playback. Forward JVM PCM only to active consumers. The
 * optional injected sink is serialized with its removal and queue retirement,
 * never with native lookups, recording or speech processing.
 */
internal class RoomRemoteAudio(
    private val api: KernelRoomApi,
    private val current: () -> InboundRoom?,
    private val speech: MeetingSpeechTranscriptCoordinator,
    private val recorder: LocalMeetingRecorder,
    private val enqueue: ((String, ShortArray, Int, Int) -> Unit)?,
    private val remove: (String) -> Unit,
    private val clear: () -> Unit,
) {
    private val sinkLock = Any()
    private var lastEnabled: Boolean? = null

    fun created(room: Long) {
        lastEnabled = null
        syncDemand(room)
    }

    fun syncDemand(room: Long) {
        if (room == 0L) return
        val enabled = enqueue != null || recorder.isActive() || speech.needsRemoteAudioPcm()
        if (lastEnabled != enabled && api.setRemoteAudioPcmEnabled(room, enabled) == 0) {
            lastEnabled = enabled
        }
    }

    fun removed(identity: String, sid: String) {
        speech.onRemoteAudioUnsubscribed(identity, sid)
        synchronized(sinkLock) { remove(sid) }
    }

    fun retire() {
        synchronized(sinkLock) { clear() }
    }

    private fun stillCurrent(active: InboundRoom): Boolean {
        val latest = current() ?: return false
        return active === latest || (active.reconnecting && !latest.reconnecting &&
            active.epoch == latest.epoch && active.room == latest.room &&
            active.nativeGeneration > 0L && active.nativeGeneration == latest.nativeGeneration)
    }

    fun offer(
        peers: RoomParticipants, epoch: Long, identity: String, participantSid: String?, sid: String,
        pcm: ShortArray, sampleRate: Int, channels: Int,
    ) {
        val active = current() ?: return
        val binding = peers.audioBinding(sid)
        if (active.epoch != epoch || !peers.acceptsAudio(identity, participantSid, sid, binding)) return
        if (active.reconnecting) {
            // During signaling loss the published roster may lag a restart.
            // Normal frames already passed the native subscription ticket.
            if (participantSid.isNullOrBlank() || active.nativeGeneration <= 0L) return
            val peer = peers.active[identity] ?: return
            if (peer.generation != active.nativeGeneration || peer.sid != participantSid ||
                !api.hasRemoteParticipant(active.room, identity, participantSid) ||
                api.roomSessionGeneration(active.room) != active.nativeGeneration
            ) return
        }
        if (enqueue != null) synchronized(sinkLock) {
            if (!stillCurrent(active) || !peers.acceptsAudio(identity, participantSid, sid, binding)) return
            enqueue.invoke(sid, pcm, sampleRate, channels)
        }
        if (!stillCurrent(active) || !peers.acceptsAudio(identity, participantSid, sid, binding)) return
        speech.offerRemoteAudio(identity, sid, pcm, sampleRate, channels)
        recorder.feedRemotePcm(sid, pcm, sampleRate, channels)
        if (active.reconnecting || !peers.acceptsSpeaking(epoch)) return
        val stride = maxOf(1, pcm.size / 32)
        for (index in pcm.indices step stride) {
            if (abs(pcm[index].toInt()) > 800) {
                peers.extendSpeaking(epoch, identity, participantSid, sid)
                break
            }
        }
    }
}
