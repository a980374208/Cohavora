// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.ParticipantLocalAudioPref
import com.cohavora.kernel.GuildPolicyNative
import com.cohavora.kernel.runCatchingLogged

/** Account preferences live across room changes. Only the room owner reads or mutates them. */
internal class RoomParticipantAudio(private val api: KernelRoomApi, private val logTag: String) {
    private val preferences = LinkedHashMap<String, ParticipantLocalAudioPref>()

    fun set(identity: String, volume: Int, muted: Boolean) {
        val percent = GuildPolicyNative.clampParticipantVolumePercent(volume)
        if (percent == 100 && !muted) preferences.remove(identity)
        else preferences[identity] = ParticipantLocalAudioPref(percent, muted)
    }

    /** Removed peers need one reset even if their audio track is temporarily absent. */
    fun replace(configs: Map<String, ParticipantLocalAudioPref>): Set<String> {
        val previous = preferences.keys.toSet()
        preferences.clear()
        for ((raw, pref) in configs) {
            val identity = raw.trim()
            if (identity.isNotEmpty()) set(identity, pref.volumePercent, pref.locallyMuted)
        }
        return previous - preferences.keys
    }

    fun apply(
        room: Long, local: String, speakerMuted: Boolean, peers: Set<String>,
        target: String? = null, removed: Set<String> = emptySet(),
    ) {
        if (room == 0L) return
        val targets = if (target != null) setOf(target) else removed + preferences.keys + peers
        for (raw in targets) {
            val identity = raw.trim()
            if (identity.isEmpty() || identity == local) continue
            val pref = preferences[identity]
            val gain = GuildPolicyNative.participantVolumeToLinearGain(pref?.volumePercent ?: 100).toDouble()
            val muted = speakerMuted || pref?.locallyMuted == true
            runCatchingLogged(logTag, "set_participant_volume") {
                api.setParticipantVolume(room, identity, gain)
            }
            runCatchingLogged(logTag, "set_participant_muted") {
                api.setParticipantMuted(room, identity, muted)
            }
        }
    }
}
