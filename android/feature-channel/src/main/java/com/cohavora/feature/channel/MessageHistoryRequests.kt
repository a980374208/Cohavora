// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

import com.cohavora.core.model.ChannelMessageUi
import com.cohavora.core.model.DmMessageUi
import com.cohavora.core.model.DmThreadUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.kernel.GuildPolicyNative
import java.util.concurrent.ConcurrentHashMap
import org.json.JSONArray
import org.json.JSONObject

/** Session-scoped request identity and metadata. Only the shared core orders the rows. */
internal class MessageHistoryRequests {
    private val active = ConcurrentHashMap<String, Request>()

    inner class Request(val key: String, val guildId: String) {
        val changed = ConcurrentHashMap.newKeySet<String>()

        fun isCurrent() = active[key] === this

        fun <T> project(current: List<T>, page: List<T>, hasMore: Boolean): List<T>? {
            if (!isCurrent()) return null
            val request = JSONObject()
                .put("current", metadata(current))
                .put("page", metadata(page))
                .put("changed", JSONArray(changed.toList()))
                .put("hasMore", hasMore)
            val result = GuildPolicyNative.planMessageHistoryJson(request.toString())
            if (result.isEmpty()) return null
            val indices = JSONArray(result)
            val rows = current + page
            return List(indices.length()) { rows[indices.getInt(it)] }
        }
    }

    suspend fun fetch(key: String, guildId: String = "", block: suspend (Request) -> Unit) {
        val request = Request(key, guildId)
        active[key] = request
        try {
            block(request)
        } finally {
            active.remove(key, request)
        }
    }

    fun changed(key: String, id: String) {
        active[key]?.changed?.add(id)
    }

    fun retire(key: String) { active.remove(key) }

    fun retainThreads(ids: Set<String>) {
        active.forEach { (key, request) -> if (key !in ids) active.remove(key, request) }
    }

    fun retireGuild(guildId: String) {
        active.forEach { (key, request) ->
            if (request.guildId == guildId) active.remove(key, request)
        }
    }

    fun retainChannels(directory: Map<String, Set<String>>) {
        active.forEach { (key, request) ->
            if (directory[request.guildId]?.contains(key) != true) active.remove(key, request)
        }
    }

    fun clear() = active.clear()

    private fun metadata(rows: List<*>): JSONArray {
        val result = JSONArray()
        fun add(id: String, seq: Long, deleted: Boolean) {
            result.put(JSONObject().put("id", id).put("seq", seq).put("deleted", deleted))
        }
        for (row in rows) {
            when (row) {
                is ChannelMessageUi -> add(row.messageId, row.seq, row.deleted)
                is DmMessageUi -> add(row.messageId, row.seq, false)
                else -> error("Unsupported message projection")
            }
        }
        return result
    }
}

/** Changes received while a directory request is waiting for either response. */
internal class MessageDirectoryChanges {
    val guilds = ConcurrentHashMap.newKeySet<String>()
    val threads = ConcurrentHashMap.newKeySet<String>()
    private val follows = ConcurrentHashMap<Pair<String, String>, Boolean>()
    private val mutes = ConcurrentHashMap<Pair<String, String>, Long>()
    private class Activity(val seq: Long, val preview: String, val atMs: Long)
    private val activity = ConcurrentHashMap<Pair<String, String>, Activity>()
    private val incoming = ConcurrentHashMap<Pair<String, String>, MutableSet<Long>>()
    private val threadReads = ConcurrentHashMap<String, Long>()

    fun threadRead(id: String, seq: Long) {
        if (seq > 0) threadReads.merge(id, seq, ::maxOf)
    }

    fun followed(guildId: String, channelId: String, value: Boolean) {
        follows[guildId to channelId] = value
    }

    fun muted(guildId: String, channelId: String, until: Long) {
        mutes[guildId to channelId] = until
    }

    fun message(msg: ChannelMessageUi, background: Boolean) {
        val key = msg.guildId to msg.channelId
        val preview = if (msg.deleted) "" else msg.directoryPreview()
        val update = Activity(msg.seq, preview, msg.createdAtMs)
        activity.merge(key, update) { old, new -> if (old.seq > new.seq) old else new }
        if (background && !msg.deleted && msg.seq > 0) {
            incoming.getOrPut(key) { ConcurrentHashMap.newKeySet() }.add(msg.seq)
        }
    }

    private val readThrough = ConcurrentHashMap<Pair<String, String>, Long>()
    fun read(guildId: String, channelId: String, seq: Long) {
        readThrough.merge(guildId to channelId, seq, ::maxOf)
    }

    private class ChannelEdit(val row: GuildChannelUi?)
    private val channels = ConcurrentHashMap<String, MutableMap<String, ChannelEdit>>()

    fun channel(guildId: String, channelId: String, row: GuildChannelUi? = null) {
        channels.getOrPut(guildId) { ConcurrentHashMap() }[channelId] = ChannelEdit(row)
    }

    fun mergeGuilds(page: List<GuildSnapshotUi>, current: List<GuildSnapshotUi>): List<GuildSnapshotUi> {
        val personal = readThrough.keys + follows.keys + mutes.keys + activity.keys
        if (guilds.isEmpty() && channels.isEmpty() && personal.isEmpty()) return page
        val local = current.associateBy { it.guildId }
        val pageById = page.associateBy { it.guildId }
        val merged = LinkedHashMap(pageById)
        for (id in guilds) {
            val live = local[id]
            if (live == null) merged.remove(id) else merged[id] = live
        }
        for ((id, changes) in channels) {
            val guild = merged[id] ?: continue
            val rows = guild.channels.associateByTo(LinkedHashMap()) { it.channelId }
            val currentRows = local[id]?.channels.orEmpty().associateBy { it.channelId }
            for ((key, edit) in changes) {
                val row = edit.row
                if (row == null) {
                    rows.remove(key)
                    continue
                }
                // A structure broadcast carries no per-viewer state. It can arrive
                // before the first directory for a guild has ever been installed.
                val base = rows[key]
                val live = currentRows[key]
                val viewer = base ?: live
                rows[key] = if (viewer == null) row else row.withPriorActivity(viewer).copy(
                    unreadCount = viewer.unreadCount,
                    lastReadSeq = viewer.lastReadSeq,
                    muteUntilMs = viewer.muteUntilMs,
                    followed = viewer.followed,
                    collapsed = viewer.collapsed,
                )
            }
            val ordered = rows.values.sortedBy { it.position }
            merged[id] = guild.copy(channels = ordered, unreadCount = ordered.sumOf { it.unreadCount })
        }
        for ((id, keys) in personal.groupBy { it.first }) {
            val guild = merged[id] ?: continue
            val original = pageById[id]?.channels.orEmpty().associateBy { it.channelId }
            val changed = keys.mapTo(HashSet()) { it.second }
            val rows = guild.channels.map { row ->
                if (row.channelId !in changed) return@map row
                val key = id to row.channelId
                val event = activity[key]
                val latest = if (event == null || event.seq < row.lastMsgSeq) row else row.copy(
                    lastMsgSeq = event.seq,
                    lastMsgAtMs = maxOf(row.lastMsgAtMs, event.atMs),
                    lastMsgPreview = event.preview,
                )
                val read = readThrough[key]
                val seq = maxOf(row.lastReadSeq, read ?: 0L)
                val base = original[row.channelId]
                val covered = base?.lastMsgSeq ?: row.lastMsgSeq
                val newUnread = incoming[key]?.count { it > covered && it > seq } ?: 0
                val previous = if (read != null && seq >= covered) 0 else base?.unreadCount ?: row.unreadCount
                latest.copy(
                    lastReadSeq = seq,
                    muteUntilMs = mutes[key] ?: row.muteUntilMs,
                    followed = follows[key] ?: row.followed,
                    unreadCount = previous + newUnread,
                )
            }
            merged[id] = guild.copy(channels = rows, unreadCount = rows.sumOf { it.unreadCount })
        }
        return merged.values.toList()
    }

    fun mergeThreads(page: List<DmThreadUi>, current: List<DmThreadUi>): List<DmThreadUi> {
        val merged = page.associateByTo(LinkedHashMap()) { it.threadId }
        for (live in current) {
            if (live.threadId !in threads) continue
            val base = merged[live.threadId]
            if (base == null || base.lastSeq <= live.lastSeq) {
                merged[live.threadId] = live
            }
        }
        return merged.values.map { row ->
            val id = row.threadId
            val read = maxOf(row.lastReadSeq, threadReads[id] ?: 0L)
            if (read <= 0L) row else row.copy(
                lastReadSeq = read,
                unreadCount = if (read >= row.lastSeq) 0 else row.unreadCount,
            )
        }.sortedByDescending { it.lastMsgAtMs }
    }
}

internal fun ChannelMessageUi.directoryPreview(): String = "${displaySender}: ${content}".take(80)

internal fun GuildChannelUi.withPriorActivity(previous: GuildChannelUi): GuildChannelUi =
    if (previous.lastMsgSeq <= lastMsgSeq) this else copy(
        lastMsgSeq = previous.lastMsgSeq,
        lastMsgAtMs = previous.lastMsgAtMs,
        lastMsgPreview = previous.lastMsgPreview,
    )
