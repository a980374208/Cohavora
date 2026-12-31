// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.kernel.ChatAttachmentNative
import com.cohavora.kernel.KernelV1
import com.cohavora.kernel.runCatchingLogged
import java.io.File
import java.io.FileOutputStream
import java.util.UUID
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference

/** Schedules transport and disk work. The native coordinator owns packet and retry decisions. */
internal class MeetingAttachmentTransfers(
    private val owner: ScheduledExecutorService,
    private val operations: RoomOperationOwner,
    private val api: KernelRoomApi,
    private val connectedRoom: () -> Long,
    private val roster: () -> Array<KernelV1.RoomParticipant>,
    private val onProgress: (OutboundAttachmentStep) -> Unit,
    private val cacheRoot: () -> File?,
    private val canSend: (OutboundAttachmentStep) -> Boolean = { true },
    private val diskWriter: ((File, String, ByteArray) -> String)?,
) : AutoCloseable {
    val coordinator = ChatAttachmentCoordinatorBridge()
    private var sendTask: ScheduledFuture<*>? = null

    private val io = ThreadPoolExecutor(1, 1, 0L, TimeUnit.MILLISECONDS, LinkedBlockingQueue<Runnable>()) { r ->
        Thread(r, "cohavora-att-io").apply { isDaemon = true }
    }
    private var retainedWrites = 0
    private var retainedBytes = 0L

    // The native assembler releases its quota when it hands off the decoded
    // payload. Bound the Android disk stage separately, including its active IO.
    @Synchronized private fun reserveWrite(size: Int): Boolean {
        if (retainedWrites >= MAX_WRITES || retainedBytes + size > MAX_WRITE_BYTES) return false
        retainedWrites++
        retainedBytes += size
        return true
    }

    @Synchronized private fun releaseWrite(size: Int) {
        retainedWrites--
        retainedBytes -= size
    }

    private data class Transfer(val id: String, val inbound: Boolean)
    private inner class Write(
        val directory: String,
        var sender: RoomPeer?,
        bytes: ByteArray,
        private val commit: (Write, ByteArray) -> Unit,
    ) : Runnable {
        private val payload = AtomicReference<ByteArray?>(bytes)
        @Volatile var retired = false
            private set

        override fun run() {
            val data = payload.getAndSet(null) ?: return
            try {
                if (!retired) commit(this, data)
            } finally {
                releaseWrite(data.size)
            }
        }

        // A blocked writer must not pin every cancelled payload behind it.
        fun retire() {
            retired = true
            io.remove(this)
            payload.getAndSet(null)?.let { releaseWrite(it.size) }
        }
    }

    // Only the strand changes ownership. The IO worker can observe retirement
    // early, but cannot remove or complete a newer write for the same UI ID.
    private val pending = mutableMapOf<Transfer, Write>()
    private var sessionDirectory: String? = null
    private var serial = 0L

    fun startSending(epoch: Long) {
        if (sendTask != null) return
        // This timer already executes on the strand. A second post would allow
        // an old tick to outlive cancellation during reconnect or rekey.
        sendTask = owner.scheduleWithFixedDelay({
            if (operations.isCurrent(epoch)) {
                runCatchingLogged(TAG, "send_attachment_tick") { sendNext() }
            }
        }, 20L, 20L, TimeUnit.MILLISECONDS)
    }

    fun stopSending() {
        val old = sendTask
        sendTask = null
        old?.cancel(false)
    }

    private fun sendNext() {
        val room = connectedRoom().takeIf { it != 0L } ?: return
        val step = coordinator.pollNextOutbound(
            nowMs = System.currentTimeMillis(),
            sctpBufferedBytes = api.reliableBufferedAmount(room).takeIf { it >= 0 } ?: return,
            activePeers = roster().filter { !it.isLocal }.map { it.identity }
        )
        when (step.action) {
            ChatAttachmentNative.OUTBOUND_IDLE -> stopSending()
            ChatAttachmentNative.OUTBOUND_WAIT_BACKPRESSURE -> Unit
            ChatAttachmentNative.OUTBOUND_SEND_REPLAY,
            ChatAttachmentNative.OUTBOUND_SEND_PRIMARY -> {
                // The SDK addresses packets by identity only. A queued replay or a
                // backpressured primary must still belong to the original peer.
                if (!canSend(step)) return
                val status = api.sendPacket(
                    room, MeetingRoomEngine.WINDOWS_CHAT_TOPIC,
                    step.packetJson.toByteArray(Charsets.UTF_8), true, step.destinations
                )
                if (status != 0) return
                coordinator.markCurrentPacketSent(System.currentTimeMillis())
                if (step.action == ChatAttachmentNative.OUTBOUND_SEND_PRIMARY && step.messageId.isNotEmpty()) {
                    onProgress(step)
                }
            }
        }
    }

    fun recover(
        force: Boolean,
        nativeGeneration: Long,
        peers: Map<String, RoomPeer>,
        onFailure: (String, Int) -> Unit,
    ) {
        val room = connectedRoom().takeIf { it != 0L } ?: return
        val activeSids = HashMap<String, String>()
        val validSenders = HashSet<String>()
        for (p in roster()) {
            if (p.isLocal || p.identity.isEmpty()) continue
            val peer = peers[p.identity] ?: continue
            if (peer.generation != nativeGeneration) continue
            if (peer.sid.isNotEmpty()) activeSids[p.identity] = peer.sid
            validSenders.add(p.identity)
        }
        val tick = coordinator.tickInboundRecovery(System.currentTimeMillis(), force, activeSids, validSenders)
        tick.failedUiIds.forEachIndexed { index, uiId ->
            onFailure(uiId, tick.failedCodes.getOrElse(index) { ChatAttachmentNative.FAILURE_TIMEOUT })
        }
        for (i in tick.resumeTargets.indices) {
            val json = tick.resumeJsons.getOrNull(i) ?: continue
            runCatchingLogged(TAG, "send_att_resume") {
                api.sendPacket(
                    room, MeetingRoomEngine.WINDOWS_CHAT_TOPIC,
                    json.toByteArray(Charsets.UTF_8), true, arrayOf(tick.resumeTargets[i])
                )
            }
        }
    }

    fun sendStart(epoch: Long, json: String, recipient: String) {
        val room = connectedRoom().takeIf { it != 0L } ?: return
        runCatchingLogged(TAG, "send_chat_att_start") {
            api.sendPacket(
                room, MeetingRoomEngine.WINDOWS_CHAT_TOPIC, json.toByteArray(Charsets.UTF_8),
                true, recipient.takeIf { it.isNotEmpty() }?.let { arrayOf(it) }
            )
        }
        startSending(epoch)
    }

    fun resume(epoch: Long, room: Long, sender: String, payload: ByteArray, localIdentity: String) {
        // A verified same-generation request may arrive during signaling recovery.
        // Queue its replay now; the normal outbound timer resumes on reconnect.
        if (room == 0L || !operations.isCurrent(epoch)) return
        val result = coordinator.handleMediaResume(sender, payload, localIdentity, System.currentTimeMillis())
        if (result.emitUnavailable && result.destinationIdentity.isNotEmpty()) {
            runCatchingLogged(TAG, "send_att_unavailable") {
                api.sendPacket(
                    room, MeetingRoomEngine.WINDOWS_CHAT_TOPIC, result.unavailableJson.toByteArray(Charsets.UTF_8),
                    true, arrayOf(result.destinationIdentity)
                )
            }
        } else if (result.queuedReplay && connectedRoom() == room) startSending(epoch)
    }

    fun retireSender(old: RoomPeer, restored: RoomPeer?): List<String> {
        val now = System.currentTimeMillis()
        if (restored != null) {
            coordinator.restoreParticipantInbound(
                old.generation, old.incarnation, old.sid, old.identity,
                restored.generation, restored.incarnation, restored.sid, now
            )
            // Native assembly already finished for these writes. Move the disk
            // receipt with the same verified peer and keep its stable UI ID.
            pending.values.forEach { if (it.sender == old) it.sender = restored }
            return emptyList()
        }
        val failed = coordinator.cancelParticipantInbound(
            old.generation, old.incarnation, old.sid, old.identity, now
        ).toMutableList()
        pending.entries.removeAll { (transfer, write) ->
            if (write.sender != old) return@removeAll false
            write.retire()
            failed.add(transfer.id)
            true
        }
        return failed
    }

    fun recallInbound(uiId: String) {
        coordinator.cancelInbound(uiId, System.currentTimeMillis())
        retireWrite(uiId, inbound = true)
    }

    fun cancel(id: String): String? {
        val outbound = coordinator.cancelOutbound(id)
        if (outbound != null) {
            val messageId = outbound.messageId.ifEmpty { id }
            retireWrite(messageId, inbound = false)
            return messageId
        }
        val inbound = coordinator.cancelInbound(id, System.currentTimeMillis())
        val transferId = inbound?.uiTransferId?.ifEmpty { id } ?: id
        val retired = retireWrite(transferId, inbound = true)
        return transferId.takeIf { inbound != null || retired }
    }

    fun retireWrite(id: String, inbound: Boolean): Boolean {
        val write = pending.remove(Transfer(id, inbound)) ?: return false
        write.retire()
        return true
    }

    fun beginLeave() {
        stopSending()
        pending.values.forEach { it.retire() }
    }

    fun resetOnLeave(): Set<String> {
        beginLeave()
        val ids = retirePending(coordinator.resetOnLeave())
        clearSessionDirectory()
        return ids
    }

    fun onEncryptionChanged(): Set<String> {
        stopSending()
        return retirePending(coordinator.onEncryptionChanged())
    }

    private fun retirePending(cancelled: List<String>): Set<String> {
        val ids = cancelled.toMutableSet()
        pending.forEach { (transfer, write) ->
            write.retire()
            ids.add(transfer.id)
        }
        pending.clear()
        return ids
    }

    fun save(
        epoch: Long,
        id: String,
        inbound: Boolean,
        fileName: String,
        bytes: ByteArray,
        sender: RoomPeer? = null,
        onCommitted: (String) -> Unit,
    ) {
        val key = Transfer(id, inbound)
        retireWrite(id, inbound)
        val targetName = coordinator.buildCacheFileName(id, fileName)
        if (!operations.isCurrent(epoch) || targetName.isEmpty() || !reserveWrite(bytes.size)) {
            onCommitted("")
            return
        }
        // Keep the core-generated basename, but isolate attempts and engines.
        // Late cleanup must never unlink a retry or another room's file.
        val scope = sessionDirectory ?: UUID.randomUUID().toString().also { sessionDirectory = it }
        val write = Write("$scope/${++serial}", sender, bytes) { ticket, data ->
            if (!operations.isCurrent(epoch)) return@Write
            val path = writeOnIo(ticket.directory, targetName, data)
            if (ticket.retired || !operations.isCurrent(epoch)) {
                deleteOnIo(ticket.directory)
                return@Write
            }
            val posted = runCatchingLogged(TAG, "deliver_att_cache_write") {
                owner.execute {
                    if (ticket.retired || !operations.isCurrent(epoch) || pending[key] !== ticket) {
                        scheduleDelete(ticket.directory)
                    } else {
                        pending.remove(key)
                        onCommitted(path)
                    }
                }
            }
            if (posted.isFailure) deleteOnIo(ticket.directory)
        }
        pending[key] = write
        val submitted = runCatchingLogged(TAG, "submit_att_cache_write") {
            io.execute(write)
        }
        if (submitted.isFailure) {
            pending.remove(key)
            write.retire()
            onCommitted("")
        }
    }

    private fun writeOnIo(directory: String, targetName: String, bytes: ByteArray): String =
        runCatchingLogged(TAG, "write_att_cache_file") {
            val dir = File(cacheRoot() ?: return@runCatchingLogged "", directory)
            if (!dir.mkdirs() && !dir.isDirectory) return@runCatchingLogged ""
            val writer = diskWriter
            if (writer != null) return@runCatchingLogged writer(dir, targetName, bytes)
            val target = File(dir, targetName)
            val part = File(dir, "$targetName.part")
            try {
                FileOutputStream(part).use { fos ->
                    fos.write(bytes)
                    fos.flush()
                    runCatching { fos.fd.sync() }
                }
                if (part.renameTo(target) && target.isFile && target.length() == bytes.size.toLong()) {
                    target.absolutePath
                } else ""
            } finally {
                part.delete()
            }
        }.getOrDefault("")

    private fun deleteOnIo(directory: String) {
        runCatchingLogged(TAG, "clear_att_cache_dir") {
            val root = cacheRoot() ?: return@runCatchingLogged
            File(root, directory).deleteRecursively()
        }
    }

    private fun scheduleDelete(directory: String) {
        if (!io.isShutdown) io.execute { deleteOnIo(directory) }
    }

    private fun clearSessionDirectory() {
        val directory = sessionDirectory ?: return
        sessionDirectory = null
        scheduleDelete(directory)
    }

    override fun close() {
        beginLeave()
        pending.clear()
        clearSessionDirectory()
        // Drain the final cleanup behind any in-progress writer without waiting on the room strand.
        io.shutdown()
        coordinator.close()
    }

    private companion object {
        const val TAG = "MeetingAttachmentTransfers"
        // Shared by incoming files and outgoing local copies. Match the size
        // and count ceilings of the core's inbound stage (chat_attachment_core.h).
        const val MAX_WRITES = 64
        const val MAX_WRITE_BYTES = 64L * 1024L * 1024L
    }
}
