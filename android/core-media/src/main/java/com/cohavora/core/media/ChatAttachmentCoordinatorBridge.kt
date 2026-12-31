// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.util.Log
import com.cohavora.kernel.ChatAttachmentNative
import java.io.Closeable
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.read
import kotlin.concurrent.write

data class ParsedChatEnvelope(
    val kind: Int,
    val isPrivate: Boolean = false,
    val toIdentity: String = "",
    val messageId: String = "",
    val text: String = "",
    val seq: Long = 0L,
    val transferId: String = "",
    val mediaType: String = "",
    val fileName: String = "",
    val totalSize: Long = 0L,
    val fileHashHex: String = ""
)

data class OutboundAttachmentEnqueueOutcome(
    val accepted: Boolean,
    val errorCode: String = "",
    val transferId: String = "",
    val fileHashHex: String = "",
    val totalChunks: Int = 0,
    val startPacketJson: String = ""
)

data class OutboundAttachmentStep(
    val action: Int,
    val progress: Int = 0,
    val completed: Boolean = false,
    val totalSize: Long = 0L,
    val messageId: String = "",
    val transferId: String = "",
    val mediaType: String = "",
    val packetJson: String = "",
    val destinations: Array<String>? = null
)

data class MediaResumeHandleOutcome(
    val queuedReplay: Boolean = false,
    val emitUnavailable: Boolean = false,
    val destinationIdentity: String = "",
    val unavailableJson: String = ""
)

data class OutboundCancelledAttachment(
    val messageId: String,
    val transferId: String,
    val mediaType: String,
    val totalSize: Long
)

data class InboundAttachmentOutcome(
    val status: Int,
    val failureCode: Int = ChatAttachmentNative.FAILURE_NONE,
    val totalSize: Long = 0L,
    val seq: Long = 0L,
    val progress: Int = 0,
    val isPrivate: Boolean = false,
    val uiTransferId: String = "",
    val senderIdentity: String = "",
    val senderName: String = "",
    val mediaType: String = "",
    val fileName: String = "",
    val fileHashHex: String = "",
    val recipientIdentity: String = "",
    val completedBytes: ByteArray? = null
)

data class AttachmentRecoveryTickOutcome(
    val failedUiIds: List<String> = emptyList(),
    val failedCodes: List<Int> = emptyList(),
    val resumeTargets: List<String> = emptyList(),
    val resumeJsons: List<String> = emptyList()
)

/**
 * Pure C++ ChatAttachmentCore fail-fast JNI bridge (no JVM fallback state machine).
 */
class ChatAttachmentCoordinatorBridge : Closeable {
    private val handleLock = ReentrantReadWriteLock()
    @Volatile
    private var nativeHandle: Long = ChatAttachmentNative.nativeCreate().also { handle ->
        check(handle != 0L) { "Failed to allocate native ChatAttachmentCore coordinator" }
        Log.i("CohavoraE2E", "[Chat] attachment backend=native-cpp")
    }

    fun sha256Hex(bytes: ByteArray): String = ChatAttachmentNative.nativeSha256Hex(bytes)

    fun buildCacheFileName(scopeId: String, rawFileName: String): String =
        ChatAttachmentNative.nativeBuildAttachmentCacheFileName(scopeId, rawFileName).orEmpty()

    fun buildChatTextJson(
        messageId: String,
        text: String,
        seq: Long,
        isPrivate: Boolean = false,
        toIdentity: String = ""
    ): String = ChatAttachmentNative.nativeBuildChatTextJson(messageId, text, seq, isPrivate, toIdentity)

    fun buildChatRecallJson(
        messageId: String,
        isPrivate: Boolean = false,
        toIdentity: String = ""
    ): String = ChatAttachmentNative.nativeBuildChatRecallJson(messageId, isPrivate, toIdentity)

    fun parsePacket(rawBytes: ByteArray, localIdentity: String): ParsedChatEnvelope {
        val raw = ChatAttachmentNative.nativeParsePacket(rawBytes, localIdentity)
            ?: return ParsedChatEnvelope(kind = ChatAttachmentNative.PKT_IGNORE)
        val scalars = raw.getOrNull(0) as? LongArray
            ?: return ParsedChatEnvelope(kind = ChatAttachmentNative.PKT_IGNORE)
        val strs = raw.getOrNull(1) as? Array<*>
            ?: return ParsedChatEnvelope(kind = ChatAttachmentNative.PKT_IGNORE)
        if (scalars.size < 4 || strs.size < 7) {
            return ParsedChatEnvelope(kind = ChatAttachmentNative.PKT_IGNORE)
        }
        return ParsedChatEnvelope(
            kind = scalars[0].toInt(),
            isPrivate = scalars[1] != 0L,
            seq = scalars[2],
            totalSize = scalars[3],
            toIdentity = (strs[0] as? String).orEmpty(),
            messageId = (strs[1] as? String).orEmpty(),
            text = (strs[2] as? String).orEmpty(),
            transferId = (strs[3] as? String).orEmpty(),
            mediaType = (strs[4] as? String).orEmpty(),
            fileName = (strs[5] as? String).orEmpty(),
            fileHashHex = (strs[6] as? String).orEmpty()
        )
    }

    fun enqueueOutgoing(
        messageId: String,
        mediaType: String,
        fileName: String,
        payloadBytes: ByteArray,
        seq: Long,
        recipientIdentity: String,
        authorizedRecipients: List<String>,
        nowMs: Long
    ): OutboundAttachmentEnqueueOutcome {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read OutboundAttachmentEnqueueOutcome(accepted = false, errorCode = "closed")
            val res = ChatAttachmentNative.nativeEnqueueOutgoing(
                h, messageId, mediaType, fileName, payloadBytes, seq,
                recipientIdentity, authorizedRecipients.toTypedArray(), nowMs
            ) ?: return@read OutboundAttachmentEnqueueOutcome(accepted = false, errorCode = "native_null")
            OutboundAttachmentEnqueueOutcome(
                accepted = res.getOrNull(0) == "1",
                errorCode = res.getOrNull(1).orEmpty(),
                transferId = res.getOrNull(2).orEmpty(),
                fileHashHex = res.getOrNull(3).orEmpty(),
                totalChunks = res.getOrNull(4)?.toIntOrNull() ?: 0,
                startPacketJson = res.getOrNull(5).orEmpty()
            )
        }
    }

    fun pollNextOutbound(nowMs: Long, sctpBufferedBytes: Long, activePeers: List<String>): OutboundAttachmentStep {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read OutboundAttachmentStep(ChatAttachmentNative.OUTBOUND_IDLE)
            val raw = ChatAttachmentNative.nativePollNextOutbound(
                h, nowMs, sctpBufferedBytes, activePeers.toTypedArray()
            ) ?: return@read OutboundAttachmentStep(ChatAttachmentNative.OUTBOUND_IDLE)
            val scalars = raw.getOrNull(0) as? LongArray
                ?: return@read OutboundAttachmentStep(ChatAttachmentNative.OUTBOUND_IDLE)
            val meta = raw.getOrNull(1) as? Array<*>
            val destRaw = raw.getOrNull(2) as? Array<*>
            val dests = destRaw?.mapNotNull { it as? String }?.toTypedArray()?.takeIf { it.isNotEmpty() }
            OutboundAttachmentStep(
                action = scalars.getOrNull(0)?.toInt() ?: ChatAttachmentNative.OUTBOUND_IDLE,
                progress = scalars.getOrNull(1)?.toInt() ?: 0,
                completed = (scalars.getOrNull(2) ?: 0L) != 0L,
                totalSize = scalars.getOrNull(3) ?: 0L,
                messageId = (meta?.getOrNull(0) as? String).orEmpty(),
                transferId = (meta?.getOrNull(1) as? String).orEmpty(),
                mediaType = (meta?.getOrNull(2) as? String).orEmpty(),
                packetJson = (meta?.getOrNull(3) as? String).orEmpty(),
                destinations = dests
            )
        }
    }

    fun markCurrentPacketSent(nowMs: Long) {
        handleLock.read {
            val h = nativeHandle
            if (h != 0L) {
                ChatAttachmentNative.nativeMarkCurrentPacketSent(h, nowMs)
            }
        }
    }

    fun handleMediaResume(
        senderIdentity: String,
        rawBytes: ByteArray,
        localIdentity: String,
        nowMs: Long
    ): MediaResumeHandleOutcome {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read MediaResumeHandleOutcome()
            val res = ChatAttachmentNative.nativeHandleMediaResume(
                h, senderIdentity, rawBytes, localIdentity, nowMs
            ) ?: return@read MediaResumeHandleOutcome()
            MediaResumeHandleOutcome(
                queuedReplay = res.getOrNull(0) == "1",
                emitUnavailable = res.getOrNull(1) == "1",
                destinationIdentity = res.getOrNull(2).orEmpty(),
                unavailableJson = res.getOrNull(3).orEmpty()
            )
        }
    }

    fun cancelOutbound(id: String): OutboundCancelledAttachment? = handleLock.read {
        val h = nativeHandle
        if (h == 0L) null else ChatAttachmentNative.nativeCancelOutboundById(h, id)?.let(::decodeCancelled)
    }

    internal fun recallOutboundByTransferId(transferId: String): OutboundCancelledAttachment? = handleLock.read {
        val h = nativeHandle
        if (h == 0L || transferId.isEmpty()) null
        else ChatAttachmentNative.nativeRecallOutboundByTransferId(h, transferId)?.let(::decodeCancelled)
    }

    private fun decodeCancelled(res: Array<out String?>) = OutboundCancelledAttachment(
        messageId = res.getOrNull(0).orEmpty(),
        transferId = res.getOrNull(1).orEmpty(),
        mediaType = res.getOrNull(2).orEmpty(),
        totalSize = res.getOrNull(3)?.toLongOrNull() ?: 0L
    )

    fun onInboundPacket(
        coordinatorSession: Long,
        encryptionRevision: Long,
        senderRoomGen: Long,
        senderIncarnation: Long,
        senderSid: String,
        senderIdentity: String,
        senderName: String,
        localIdentity: String,
        rawBytes: ByteArray,
        nowMs: Long
    ): InboundAttachmentOutcome {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read InboundAttachmentOutcome(ChatAttachmentNative.INBOUND_IGNORED)
            val raw = ChatAttachmentNative.nativeOnInboundPacket(
                h, coordinatorSession, encryptionRevision, senderRoomGen,
                senderIncarnation, senderSid, senderIdentity, senderName,
                localIdentity, rawBytes, nowMs
            ) ?: return@read InboundAttachmentOutcome(ChatAttachmentNative.INBOUND_IGNORED)
            decodeInbound(raw)
        }
    }

    fun cancelInbound(uiTransferId: String, nowMs: Long): InboundAttachmentOutcome? {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read null
            val raw = ChatAttachmentNative.nativeCancelInboundTransfer(h, uiTransferId, nowMs) ?: return@read null
            decodeInbound(raw)
        }
    }

    fun cancelParticipantInbound(
        senderRoomGen: Long,
        senderIncarnation: Long,
        senderSid: String,
        senderIdentity: String,
        nowMs: Long
    ): List<String> {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read emptyList()
            ChatAttachmentNative.nativeCancelInboundParticipant(
                h, senderRoomGen, senderIncarnation, senderSid, senderIdentity, nowMs
            )?.toList().orEmpty()
        }
    }

    fun restoreParticipantInbound(
        oldRoomGen: Long,
        oldIncarnation: Long,
        oldSid: String,
        identity: String,
        newRoomGen: Long,
        newIncarnation: Long,
        newSid: String,
        nowMs: Long
    ): List<String> {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read emptyList()
            ChatAttachmentNative.nativeRestoreParticipant(
                h, oldRoomGen, oldIncarnation, oldSid, identity,
                newRoomGen, newIncarnation, newSid, nowMs
            )?.toList().orEmpty()
        }
    }

    fun resetOnLeave(): List<String> {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read emptyList()
            ChatAttachmentNative.nativeResetOnLeave(h)?.toList().orEmpty()
        }
    }

    fun onEncryptionChanged(): List<String> {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read emptyList()
            ChatAttachmentNative.nativeOnEncryptionChanged(h)?.toList().orEmpty()
        }
    }

    fun tickInboundRecovery(
        nowMs: Long,
        force: Boolean,
        activePeerSids: Map<String, String>,
        validSenderIdentities: Set<String>
    ): AttachmentRecoveryTickOutcome {
        return handleLock.read {
            val h = nativeHandle
            if (h == 0L) return@read AttachmentRecoveryTickOutcome()
            val pairs = ArrayList<String>(activePeerSids.size * 2)
            activePeerSids.forEach { (id, sid) -> pairs.add(id); pairs.add(sid) }
            val raw = ChatAttachmentNative.nativeTickInboundRecovery(
                h, nowMs, force, pairs.toTypedArray(), validSenderIdentities.toTypedArray()
            ) ?: return@read AttachmentRecoveryTickOutcome()
            AttachmentRecoveryTickOutcome(
                failedUiIds = (raw.getOrNull(0) as? Array<*>)?.mapNotNull { it as? String } ?: emptyList(),
                failedCodes = (raw.getOrNull(1) as? IntArray)?.toList() ?: emptyList(),
                resumeTargets = (raw.getOrNull(2) as? Array<*>)?.mapNotNull { it as? String } ?: emptyList(),
                resumeJsons = (raw.getOrNull(3) as? Array<*>)?.mapNotNull { it as? String } ?: emptyList()
            )
        }
    }

    override fun close() {
        handleLock.write {
            val h = nativeHandle
            nativeHandle = 0L
            if (h != 0L) {
                runCatching { ChatAttachmentNative.nativeDestroy(h) }
                    .onFailure { if (it is Error) throw it }
            }
        }
    }

    private fun decodeInbound(raw: Array<Any>): InboundAttachmentOutcome {
        val scalars = raw.getOrNull(0) as? LongArray ?: return InboundAttachmentOutcome(ChatAttachmentNative.INBOUND_IGNORED)
        val meta = raw.getOrNull(1) as? Array<*>
        val bytes = raw.getOrNull(2) as? ByteArray
        return InboundAttachmentOutcome(
            status = scalars.getOrNull(0)?.toInt() ?: ChatAttachmentNative.INBOUND_IGNORED,
            failureCode = scalars.getOrNull(1)?.toInt() ?: ChatAttachmentNative.FAILURE_NONE,
            totalSize = scalars.getOrNull(2) ?: 0L,
            seq = scalars.getOrNull(3) ?: 0L,
            progress = scalars.getOrNull(4)?.toInt() ?: 0,
            isPrivate = (scalars.getOrNull(5) ?: 0L) != 0L,
            uiTransferId = (meta?.getOrNull(0) as? String).orEmpty(),
            senderIdentity = (meta?.getOrNull(1) as? String).orEmpty(),
            senderName = (meta?.getOrNull(2) as? String).orEmpty(),
            mediaType = (meta?.getOrNull(3) as? String).orEmpty(),
            fileName = (meta?.getOrNull(4) as? String).orEmpty(),
            fileHashHex = (meta?.getOrNull(5) as? String).orEmpty(),
            recipientIdentity = (meta?.getOrNull(6) as? String).orEmpty(),
            completedBytes = bytes
        )
    }
}
