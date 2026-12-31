// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ParticipantKind
import com.cohavora.core.model.ParticipantUi
import com.cohavora.kernel.KernelV1
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.TimeUnit
import kotlin.math.abs

internal data class RoomPeer(
    val identity: String,
    val generation: Long,
    val incarnation: Long,
    val sid: String,
    val continuity: Long = incarnation,
)

/** Mutable roster, publications and subscriptions belong to the room strand.
 * Media callbacks read the published instance snapshot, never a mutable roster. */
internal class RoomParticipants(
    private val resolveParticipantName: (String?, String, String) -> String,
    private val needsParticipantNameLookup: (String?, String) -> Boolean,
    private val onPeerRetired: (RoomPeer, RoomPeer?) -> Unit,
    private val onAudioSubscribed: (String, String, Int) -> Unit,
    private val onAudioRemoved: (String, String) -> Unit,
) {
    data class Projection(
        val rows: List<ParticipantUi>,
        val subscribedKeys: Set<String>,
        val sharePeerId: String?,
        val shareSid: String?,
    ) {
        val shareKey = if (sharePeerId != null && shareSid != null) "$sharePeerId:$shareSid" else null
    }

    internal class Subscription(val generation: Long, val source: Int, val identity: String)
    @Volatile private var members: Map<String, RoomPeer> = emptyMap()
    private var incarnation = 0L
    var snapshot: Array<KernelV1.RoomParticipant> = emptyArray()
        private set
    val active: Map<String, RoomPeer> get() = members
    private val resolvedFallbackNames = HashMap<String, String>()
    private val raisedHands = mutableSetOf<String>()
    val raised: Set<String> get() = raisedHands

    private val publishedRemoteTracks = LinkedHashMap<String, LinkedHashMap<String, KernelV1.RemotePublication>>()
    private val remoteVideoTracks = LinkedHashMap<String, LinkedHashMap<String, Subscription>>()
    private val remoteAudioTracks = LinkedHashMap<String, LinkedHashMap<String, Subscription>>()
    val audioPeers get() = remoteAudioTracks.keys
    private var lastCatalogGeneration = 0L
    private var lastCatalogRevision = 0L

    // A normal unsubscribe may be reversed. Only a retired peer/generation fences a SID.
    private val detached = LinkedHashMap<String, RoomPeer>()
    // A new subscription may reuse both SIDs. Callback threads keep the
    // exact projection object until delivery, even across unsubscribe/rebind.
    private val audioBindings = ConcurrentHashMap<String, Subscription>()
    private val detachedAudio = Subscription(0L, 0, "")
    private data class RetiredTrack(val identity: String, val owner: RoomPeer?)
    private val retired = ConcurrentHashMap<String, RetiredTrack>()
    private val retiredOrder = LinkedHashSet<String>()

    // A full restart can deliver the next catalog and subscriptions before
    // onReconnected provides the roster that proves participant continuity.
    private data class Catalog(
        val generation: Long, val revision: Long, val publications: Array<KernelV1.RemotePublication>?,
    )
    private data class PendingSubscription(
        val identity: String, val kind: Int, val source: Int, val generation: Long, val requiresCatalog: Boolean,
    )
    private var pendingCatalog: Catalog? = null
    private data class PendingTrack(val sid: String, val participantSid: String?)
    private val pendingSubscriptions = linkedMapOf<PendingTrack, PendingSubscription>()

    private val speaking = ConcurrentHashMap<String, Long>()
    @Volatile private var speakingEpoch: Long? = null

    fun peer(identity: String, generation: Long): RoomPeer = members[identity]
        ?: RoomPeer(identity, generation, ++incarnation, "").also {
            if (identity.isNotEmpty()) members = members + (identity to it)
        }

    fun setHand(identity: String, raised: Boolean) {
        if (raised) raisedHands.add(identity) else raisedHands.remove(identity)
    }

    fun sync(roster: Array<KernelV1.RoomParticipant>, generation: Long, onlyIfChanged: Boolean): Boolean {
        val unchanged = onlyIfChanged && snapshot.size == roster.size && roster.indices.all { index ->
            val old = snapshot[index]
            val new = roster[index]
            old.identity == new.identity && old.name == new.name && old.isLocal == new.isLocal &&
                old.kind == new.kind && old.sid == new.sid
        } && resolvedFallbackNames.all { (id, display) -> resolveParticipantName(null, id, id) == display }

        val next = HashMap<String, RoomPeer>()
        for (entry in roster) {
            if (entry.isLocal || entry.identity.isEmpty()) continue
            val old = members[entry.identity]
            next[entry.identity] = if (old != null && old.generation == generation && old.sid == entry.sid) old
                else {
                    val continuity = old?.takeIf {
                        generation > it.generation && it.sid.isNotEmpty() && it.sid == entry.sid
                    }?.continuity
                    val instance = ++incarnation
                    RoomPeer(entry.identity, generation, instance, entry.sid, continuity ?: instance)
                }
        }
        val previous = members.values.filter { next[it.identity] !== it }
        members = next
        snapshot = roster.copyOf()
        for (old in previous) {
            val replacement = next[old.identity]
            val restored = replacement?.takeIf { it.continuity == old.continuity }
            if (restored == null) {
                raisedHands.remove(old.identity)
                retirePeerTracks(old)
                synchronized(speaking) { speaking.remove(old.identity) }
            }
            onPeerRetired(old, restored)
        }
        val pending = pendingCatalog
        if (pending != null && pending.generation <= generation) pendingCatalog = null
        val catalogChanged = pending != null && pending.generation == generation &&
            updateCatalog(generation, pending.revision, pending.publications)
        val subscriptionsChanged = drainSubscriptions(generation)
        return !unchanged || previous.isNotEmpty() || catalogChanged || subscriptionsChanged
    }

    private fun retirePeerTracks(old: RoomPeer) {
        val identity = old.identity
        if (lastCatalogGeneration <= old.generation) {
            publishedRemoteTracks.remove(identity)?.keys?.forEach { retire(identity, it) }
        }
        retireMatching { peer, generation -> peer == identity && generation <= old.generation }
        retireDetached { it == old }
    }

    private fun retireDetached(restarting: Boolean = false, matches: (RoomPeer) -> Boolean) {
        detached.entries.removeAll { (sid, owner) ->
            if (!matches(owner)) return@removeAll false
            retire(owner.identity, sid, if (restarting) owner else null)
            audioBindings.remove(sid, detachedAudio)
            true
        }
    }

    private fun retire(identity: String, sid: String, owner: RoomPeer? = null) {
        retired[sid] = RetiredTrack(identity, owner)
        retiredOrder.add(sid)
        if (retiredOrder.size > HISTORY_LIMIT) {
            val oldest = retiredOrder.first()
            retiredOrder.remove(oldest)
            retired.remove(oldest)
        }
    }

    private fun isRetired(identity: String, sid: String) = retired[sid]?.identity == identity

    // null is the old Java callback contract. The SID-bearing JNI contract
    // never passes null. An empty or mismatched native SID cannot grant access.
    private fun matches(identity: String, participantSid: String?) =
        participantSid == null || (participantSid.isNotBlank() && members[identity]?.sid == participantSid)

    fun acceptsMedia(identity: String, participantSid: String?, sid: String) =
        matches(identity, participantSid) && !isRetired(identity, sid)

    fun audioBinding(sid: String) = audioBindings[sid]

    fun acceptsAudio(identity: String, participantSid: String?, sid: String, binding: Subscription? = audioBinding(sid)) =
        binding !== detachedAudio && (binding == null || binding.identity == identity) &&
            acceptsMedia(identity, participantSid, sid) && audioBinding(sid) === binding

    private fun restoreTrack(identity: String, sid: String, generation: Long, participantSid: String?): Boolean {
        if (!matches(identity, participantSid)) return false
        if (!isRetired(identity, sid)) return true
        val current = members[identity] ?: return false
        if (current.generation != generation) return false
        if (participantSid == null) {
            val origin = retired[sid]?.owner ?: return false
            if (generation <= origin.generation || current.continuity != origin.continuity) return false
        }
        retiredOrder.remove(sid)
        retired.remove(sid)
        return true
    }

    fun subscribe(
        identity: String, sid: String, kind: Int, source: Int, generation: Long,
        defer: Boolean, requiresCatalog: Boolean, participantSid: String?,
    ): Boolean {
        if (!defer && !matches(identity, participantSid)) return false
        val waitingForCatalog = requiresCatalog && isRetired(identity, sid) &&
            retired[sid]?.owner?.continuity == members[identity]?.continuity && members[identity] != null
        if (defer || waitingForCatalog) {
            pendingSubscriptions[PendingTrack(sid, participantSid)] =
                PendingSubscription(identity, kind, source, generation, requiresCatalog)
            if (pendingSubscriptions.size > HISTORY_LIMIT) pendingSubscriptions.remove(pendingSubscriptions.keys.first())
            return false
        }
        if (!restoreTrack(identity, sid, generation, participantSid)) return false
        val tracks = when (kind) {
            TRACK_KIND_VIDEO -> remoteVideoTracks
            TRACK_KIND_AUDIO -> remoteAudioTracks
            else -> return false
        }
        detached.remove(sid)
        val subscription = Subscription(generation, source, identity)
        tracks.getOrPut(identity) { linkedMapOf() }[sid] = subscription
        if (kind == TRACK_KIND_AUDIO) {
            audioBindings[sid] = subscription
            onAudioSubscribed(identity, sid, source)
        }
        return true
    }

    private fun drainSubscriptions(generation: Long): Boolean {
        if (pendingSubscriptions.isEmpty()) return false
        var changed = false
        for ((track, entry) in pendingSubscriptions.toMap()) {
            if (entry.generation > generation) continue
            pendingSubscriptions.remove(track)
            if ((entry.generation == generation || entry.generation == 0L) && subscribe(
                    entry.identity, track.sid, entry.kind, entry.source, generation, false, entry.requiresCatalog,
                    track.participantSid
                )
            ) changed = true
        }
        return changed
    }

    fun unsubscribe(identity: String, sid: String, kind: Int, participantSid: String?) {
        val pending = PendingTrack(sid, participantSid)
        pendingSubscriptions[pending]?.takeIf { it.identity == identity && it.kind == kind }?.let {
            pendingSubscriptions.remove(pending)
        }
        if (!matches(identity, participantSid)) return
        val tracks = when (kind) {
            TRACK_KIND_VIDEO -> remoteVideoTracks
            TRACK_KIND_AUDIO -> remoteAudioTracks
            else -> return
        }
        val current = tracks[identity] ?: return
        if (current.remove(sid) == null) return
        if (current.isEmpty()) tracks.remove(identity)
        members[identity]?.let { detached[sid] = it }
        if (detached.size > HISTORY_LIMIT) {
            val oldest = detached.keys.first()
            detached.remove(oldest)
            audioBindings.remove(oldest, detachedAudio)
        }
        if (kind == TRACK_KIND_AUDIO) {
            if (sid in detached) audioBindings[sid] = detachedAudio else audioBindings.remove(sid)
            onAudioRemoved(identity, sid)
        }
    }

    private fun retireMatching(restarting: Boolean = false, matches: (String, Long) -> Boolean) {
        for (tracks in listOf(remoteVideoTracks, remoteAudioTracks)) {
            tracks.entries.removeAll { (identity, sources) ->
                sources.entries.removeAll removeSource@{ (sid, source) ->
                    if (!matches(identity, source.generation)) return@removeSource false
                    retire(identity, sid, if (restarting) members[identity] else null)
                    if (tracks === remoteAudioTracks) {
                        audioBindings.remove(sid, source)
                        onAudioRemoved(identity, sid)
                    }
                    true
                }
                sources.isEmpty()
            }
        }
    }

    fun clearStaleTracks(target: Long) {
        if (target <= 0L) return
        if (lastCatalogGeneration in 1L until target) {
            for ((peer, tracks) in publishedRemoteTracks) tracks.keys.forEach { retire(peer, it, members[peer]) }
            publishedRemoteTracks.clear()
            lastCatalogGeneration = 0L
            lastCatalogRevision = 0L
        }
        retireMatching(restarting = true) { _, generation -> generation in 1L until target }
        retireDetached(restarting = true) { it.generation in 1L until target }
    }

    fun updateCatalog(
        generation: Long, revision: Long, publications: Array<KernelV1.RemotePublication>?, defer: Boolean = false,
    ): Boolean {
        if (defer) {
            val pending = pendingCatalog
            if (pending == null || generation > pending.generation ||
                (generation == pending.generation && revision > pending.revision)
            ) pendingCatalog = Catalog(generation, revision, publications?.copyOf())
            return false
        }
        if (generation < lastCatalogGeneration ||
            (generation == lastCatalogGeneration && revision <= lastCatalogRevision)
        ) return false
        // Reject a delayed full snapshot before advancing the revision or
        // removing a replacement's publications for the same identity.
        if (publications?.any {
                it.participantIdentity in members && !matches(it.participantIdentity, it.participantSid)
            } == true
        ) return false
        clearStaleTracks(generation)
        lastCatalogGeneration = generation
        lastCatalogRevision = revision
        publishedRemoteTracks.clear()
        publications?.forEach { pub ->
            if ((pub.kind == TRACK_KIND_VIDEO || pub.kind == TRACK_KIND_AUDIO) &&
                restoreTrack(pub.participantIdentity, pub.publicationSid, generation, pub.participantSid)
            ) {
                publishedRemoteTracks.getOrPut(pub.participantIdentity) { linkedMapOf() }[pub.publicationSid] = pub
            }
        }
        drainSubscriptions(generation)
        return true
    }

    fun bindSpeaking(epoch: Long?) {
        synchronized(speaking) {
            speakingEpoch = epoch
            if (epoch == null) speaking.clear()
        }
    }

    fun acceptsSpeaking(epoch: Long) = speakingEpoch == epoch
    fun hasSpeaking(epoch: Long) = acceptsSpeaking(epoch) && speaking.isNotEmpty()

    fun extendSpeaking(epoch: Long, identity: String, participantSid: String?, sid: String) {
        if (identity.isEmpty()) return
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        if ((speaking[identity] ?: 0L) < now + 250L) {
            synchronized(speaking) {
                if (speakingEpoch == epoch && acceptsAudio(identity, participantSid, sid)) speaking[identity] = now + 500L
            }
        }
    }

    fun directSpeaking(epoch: Long, identity: String, deadline: Long) {
        synchronized(speaking) {
            if (speakingEpoch == epoch) speaking[identity] = deadline
        }
    }

    fun refreshSpeaking(rows: List<ParticipantUi>, localSpeaking: Boolean): List<ParticipantUi> {
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        for ((id, expiry) in speaking) {
            if (expiry <= now) speaking.remove(id, expiry)
        }
        var updated: MutableList<ParticipantUi>? = null
        rows.forEachIndexed { index, participant ->
            val active = if (participant.isLocal) localSpeaking else (speaking[participant.identity] ?: 0L) > now
            if (active != participant.speaking) {
                val next = updated ?: rows.toMutableList().also { updated = it }
                next[index] = participant.copy(speaking = active)
            }
        }
        return updated ?: rows
    }

    fun reset() {
        bindSpeaking(null)
        members = emptyMap()
        snapshot = emptyArray()
        resolvedFallbackNames.clear()
        raisedHands.clear()
        publishedRemoteTracks.clear()
        lastCatalogGeneration = 0L
        lastCatalogRevision = 0L
        remoteVideoTracks.clear()
        remoteAudioTracks.clear()
        detached.clear()
        audioBindings.clear()
        pendingCatalog = null
        pendingSubscriptions.clear()
        retired.clear()
        retiredOrder.clear()
    }

    fun project(
        remoteMediaPlanEnabled: Boolean,
        kindOf: (KernelV1.RoomParticipant) -> ParticipantKind,
        local: (KernelV1.RoomParticipant?, ParticipantKind) -> ParticipantUi,
    ): Projection {
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        resolvedFallbackNames.clear()
        val rows = mutableListOf<ParticipantUi>()
        var sharePeer: String? = null
        var selectedShare: String? = null
        if (snapshot.isEmpty()) rows.add(local(null, ParticipantKind.Standard))
        val sorted = snapshot.sortedWith(compareByDescending<KernelV1.RoomParticipant> { it.isLocal }
            .thenBy { resolveParticipantName(it.name, it.identity, it.identity) }
            .thenBy { it.identity })
        val useCatalog = remoteMediaPlanEnabled && lastCatalogGeneration > 0L
        for (p in sorted) {
            val kind = kindOf(p)
            if (p.isLocal) {
                rows.add(local(p, kind))
                continue
            }
            val publications = publishedRemoteTracks[p.identity]?.values.orEmpty()
            val subscribed = remoteVideoTracks[p.identity]
            fun videoSid(share: Boolean): String? {
                return if (useCatalog) {
                    publications.firstOrNull {
                        it.kind == TRACK_KIND_VIDEO && it.subscriptionAllowed && !it.muted &&
                            (it.source == ScreenSharePublication.SCREEN_VIDEO) == share
                    }?.publicationSid
                } else {
                    subscribed?.entries?.firstOrNull {
                        (it.value.source == ScreenSharePublication.SCREEN_VIDEO) == share
                    }?.key
                }
            }
            val shareSid = videoSid(true)
            val cameraSid = videoSid(false)
            if (shareSid != null && sharePeer == null) {
                sharePeer = p.identity
                selectedShare = shareSid
            }
            val display = resolveParticipantName(p.name, p.identity, p.identity)
            if (needsParticipantNameLookup(p.name, p.identity)) resolvedFallbackNames[p.identity] = display
            val hasAudio = if (useCatalog && publications.any { it.kind == TRACK_KIND_AUDIO }) {
                publications.any { it.kind == TRACK_KIND_AUDIO && !it.muted }
            } else remoteAudioTracks[p.identity]?.isNotEmpty() == true
            val cameraKey = cameraSid?.let { "${p.identity}:$it" }
            val shareKey = shareSid?.let { "${p.identity}:$it" }
            rows.add(ParticipantUi(
                identity = p.identity,
                displayName = display,
                shortName = display.firstOrNull()?.uppercaseChar()?.toString() ?: "?",
                roleLabel = AppStrings.get(
                    if (shareSid != null) S.media_participant_role_sharing else S.media_participant_fallback
                ),
                department = AppStrings.get(S.media_participant_dept_remote),
                audioMuted = !hasAudio,
                videoEnabled = shareSid != null || cameraSid != null,
                speaking = (speaking[p.identity] ?: 0L) > now,
                handRaised = p.identity in raisedHands,
                accentHex = AVATAR_ACCENTS[abs(p.identity.hashCode() % AVATAR_ACCENTS.size)],
                deviceType = if (kind.isSip) "SIP" else "Cohavora",
                isLocal = false,
                videoTrackKey = shareKey ?: cameraKey ?: p.identity,
                screenShareActive = shareSid != null,
                cameraEnabled = cameraSid != null,
                cameraTrackKey = cameraKey,
                screenShareTrackKey = shareKey,
                participantKind = kind,
                isSip = kind.isSip
            ))
        }
        val subscribedKeys = buildSet {
            for ((peer, tracks) in remoteVideoTracks) for (sid in tracks.keys) add("$peer:$sid")
        }
        return Projection(rows, subscribedKeys, sharePeer, selectedShare)
    }

    companion object {
        const val TRACK_KIND_AUDIO = 1
        const val TRACK_KIND_VIDEO = 2
        private const val HISTORY_LIMIT = 4_096
        private val AVATAR_ACCENTS = longArrayOf(
            0xFF0969DA,
            0xFF7C3AED,
            0xFFD97706,
            0xFF0891B2,
            0xFFDC2626,
            0xFF0D7A67
        )
    }
}
