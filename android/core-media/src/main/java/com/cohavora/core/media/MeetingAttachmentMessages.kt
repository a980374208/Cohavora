// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ChatAttachmentCacheStatus
import com.cohavora.core.model.ChatMessageKind
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.core.model.ChatTransferStatus
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.kernel.ChatAttachmentNative
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update

/** Projects native attachment outcomes and disk receipts on the room strand. */
internal class MeetingAttachmentMessages(
    private val transfers: MeetingAttachmentTransfers,
    private val state: MutableStateFlow<MeetingRoomUiState>,
    private val participants: () -> RoomParticipants,
    private val refreshPeer: (String) -> RoomPeer?,
    private val localIdentity: () -> String,
    private val localName: () -> String,
    private val resolveName: (String?, String, String) -> String,
    private val timeLabel: () -> String,
    private val nextOrder: () -> Long,
    private val append: (List<ChatMessageUi>, ChatMessageUi) -> List<ChatMessageUi>,
) {
    private val coordinator get() = transfers.coordinator
    private class Attempt(val epoch: Long, val transferId: String, val recipient: String, var peer: RoomPeer?) {
        var sent = false
    }

    // The UI message ID is not the transfer ID. Keep the exact native ID for
    // authorized recall even after the primary send has entered recovery cache.
    private val outgoing = mutableMapOf<String, Attempt>()
    private val inboundOwners = mutableMapOf<String, RoomPeer>()

    private fun displayName(identity: String): String {
        if (identity.isEmpty()) return ""
        if (identity == localIdentity()) return localName()
        val name = participants().snapshot.firstOrNull { it.identity == identity }?.name
        return resolveName(name, identity, identity)
    }

    private fun kind(mediaType: String) = if (mediaType == "image") ChatMessageKind.Image else ChatMessageKind.File
    private fun summary(mediaType: String, name: String) = AppStrings.get(
        if (mediaType == "image") S.media_chat_image_summary else S.media_chat_file_summary, name
    )

    fun send(
        epoch: Long, messageId: String, seq: Long, mediaType: String, fileName: String,
        bytes: ByteArray, recipient: String,
    ) {
        val peer = if (recipient.isNotEmpty()) refreshPeer(recipient) else null
        if (recipient.isNotEmpty() && peer?.sid.isNullOrBlank()) {
            state.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_not_connected)) }
            return
        }
        val authorized = if (recipient.isNotEmpty()) listOf(recipient) else participants().snapshot
            .filter { !it.isLocal && it.identity.isNotBlank() }.map { it.identity }
        val result = coordinator.enqueueOutgoing(
            messageId, mediaType, fileName, bytes, seq, recipient, authorized, System.currentTimeMillis()
        )
        if (!result.accepted || result.transferId.isEmpty()) {
            state.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_prepare_failed, result.errorCode)) }
            return
        }
        val attempt = Attempt(epoch, result.transferId, recipient, peer)
        outgoing[messageId] = attempt
        val item = ChatMessageUi(
            id = messageId,
            senderName = localName(),
            senderIdentity = localIdentity(),
            timeLabel = timeLabel(),
            content = summary(mediaType, fileName),
            isMine = true,
            kind = kind(mediaType),
            transferStatus = ChatTransferStatus.Sending,
            attachmentCacheStatus = ChatAttachmentCacheStatus.Pending,
            progress = 0,
            fileName = fileName,
            fileSizeBytes = bytes.size.toLong(),
            fileHashHex = result.fileHashHex,
            isPrivate = recipient.isNotEmpty(),
            attachmentSequence = seq,
            displayOrder = nextOrder(),
            recipientIdentity = recipient,
            recipientName = displayName(recipient)
        )
        state.update { it.copy(chatMessages = append(it.chatMessages, item)) }
        transfers.save(epoch, messageId, inbound = false, fileName, bytes) { path ->
            if (outgoing[messageId] !== attempt) return@save
            // The native send queue already owns the payload. A missing local
            // copy cannot turn a published attachment into a retryable send.
            updateOutgoing(messageId) { msg ->
                if (path.isBlank()) msg.copy(attachmentCacheStatus = ChatAttachmentCacheStatus.Failed)
                else msg.copy(localFilePath = path, attachmentCacheStatus = ChatAttachmentCacheStatus.Available)
            }
        }
        if (peer == null || refreshPeer(recipient) === peer) {
            transfers.sendStart(epoch, result.startPacketJson, recipient)
        } else if (attempt.peer === peer) {
            retireRecipient(messageId, attempt)
        }
    }

    fun canSend(epoch: Long, step: OutboundAttachmentStep): Boolean {
        val attempt = outgoing[step.messageId] ?: return false
        if (attempt.epoch != epoch || attempt.transferId != step.transferId) return false
        if (attempt.recipient.isEmpty()) return true
        val peer = attempt.peer ?: return false
        return step.destinations?.singleOrNull() == peer.identity && refreshPeer(peer.identity) === peer
    }

    private fun retireRecipient(id: String, attempt: Attempt) {
        attempt.peer = null
        coordinator.recallOutboundByTransferId(attempt.transferId)
        if (attempt.sent) return
        transfers.retireWrite(id, inbound = false)
        settlePending(setOf(id), ChatTransferStatus.Failed, AppStrings.get(S.media_chat_att_sender_left_or_session_changed))
    }

    fun progress(epoch: Long, step: OutboundAttachmentStep) {
        val attempt = outgoing[step.messageId] ?: return
        if (attempt.epoch != epoch || attempt.transferId != step.transferId || attempt.sent) return
        attempt.sent = step.completed
        updateOutgoing(step.messageId) { msg ->
            msg.copy(
                progress = step.progress,
                transferStatus = if (step.completed) ChatTransferStatus.Completed else ChatTransferStatus.Sending
            )
        }
    }

    private fun updateOutgoing(id: String, transform: (ChatMessageUi) -> ChatMessageUi) {
        state.update { cur ->
            cur.copy(chatMessages = cur.chatMessages.map { msg ->
                if (msg.id == id && msg.isMine &&
                    (msg.transferStatus == ChatTransferStatus.Sending || msg.transferStatus == ChatTransferStatus.Completed)
                ) transform(msg) else msg
            })
        }
    }

    fun cancel(id: String) {
        val target = transfers.cancel(id) ?: return
        outgoing.remove(target)
        settlePending(setOf(target), ChatTransferStatus.Cancelled, AppStrings.get(S.media_chat_att_cancelled))
    }

    fun recallLocal(epoch: Long, target: ChatMessageUi): Boolean {
        val attempt = outgoing[target.id] ?: return !target.isPrivate
        if (!target.isMine || attempt.epoch != epoch || attempt.recipient != target.recipientIdentity) return false
        val sendRecall = !target.isPrivate || attempt.peer?.let { refreshPeer(it.identity) === it } == true
        outgoing.remove(target.id)
        transfers.retireWrite(target.id, inbound = false)
        coordinator.recallOutboundByTransferId(attempt.transferId)
        return sendRecall
    }

    fun recallRemote(participantIdentity: String, packet: ParsedChatEnvelope): Boolean {
        val msgId = packet.messageId
        if (msgId.isEmpty() || participantIdentity.isBlank()) return false
        val seq = msgId.takeIf { it.startsWith("attachment-seq/") }
            ?.substringAfter('/')?.toLongOrNull()?.takeIf { it > 0 }
        val scopedId = if (seq == null) {
            ChatAttachmentNative.nativeFormatRemoteUiId(participantIdentity, msgId, 0L, 0L)
        } else null
        val sender = participants().active[participantIdentity]
        val recalled = state.value.chatMessages.filter { entry ->
            val matches = if (seq != null) {
                sender != null && entry.kind != ChatMessageKind.Text && entry.attachmentSequence == seq &&
                    inboundOwners[entry.id] == sender
            } else {
                entry.kind == ChatMessageKind.Text &&
                    (entry.id == msgId || (!scopedId.isNullOrEmpty() && entry.id == scopedId))
            }
            matches && entry.isPrivate == packet.isPrivate && entry.recipientIdentity == packet.toIdentity &&
                ChatAttachmentNative.nativeCanRemoteRecall(participantIdentity, entry.isMine, entry.senderIdentity)
        }
        val first = recalled.firstOrNull() ?: return false
        // The legacy wire sequence may cover retries. If distinct attachments
        // share the same sequence the packet cannot identify which one to remove.
        if (seq != null && recalled.any {
                it.kind != first.kind || it.fileName != first.fileName ||
                    it.fileSizeBytes != first.fileSizeBytes || it.fileHashHex != first.fileHashHex
            }) return false
        val ids = recalled.mapTo(hashSetOf()) { it.id }
        state.update { cur -> cur.copy(chatMessages = cur.chatMessages.filterNot { it.id in ids }) }
        if (seq != null) for (id in ids) {
            inboundOwners.remove(id)
            transfers.recallInbound(id)
        }
        return true
    }

    fun receive(epoch: Long, encryptionRevision: Long, peer: RoomPeer, payload: ByteArray) {
        val result = coordinator.onInboundPacket(
            epoch, encryptionRevision, peer.generation, peer.incarnation, peer.sid, peer.identity,
            displayName(peer.identity), localIdentity(), payload, System.currentTimeMillis()
        )
        if (result.uiTransferId.isEmpty()) return
        inboundOwners[result.uiTransferId] = peer
        when (result.status) {
            ChatAttachmentNative.INBOUND_STARTED -> projectInbound(result, ChatTransferStatus.Receiving, 0)
            ChatAttachmentNative.INBOUND_PROGRESS -> projectInbound(result, ChatTransferStatus.Receiving, result.progress)
            ChatAttachmentNative.INBOUND_FAILED -> {
                transfers.retireWrite(result.uiTransferId, inbound = true)
                projectInbound(result, ChatTransferStatus.Failed, 0, attachmentFailureMessage(result.failureCode))
            }
            ChatAttachmentNative.INBOUND_COMPLETED -> {
                val bytes = result.completedBytes
                if (bytes == null || bytes.isEmpty()) {
                    projectInbound(result, ChatTransferStatus.Failed, 0, AppStrings.get(S.media_chat_att_err_generic))
                    return
                }
                projectInbound(result, ChatTransferStatus.Receiving, 99, cache = ChatAttachmentCacheStatus.Pending)
                val id = result.uiTransferId
                transfers.save(epoch, id, inbound = true, result.fileName, bytes, sender = peer) { path ->
                    // A receipt can update only its existing row, never recreate a recalled message.
                    state.update { cur ->
                        cur.copy(chatMessages = cur.chatMessages.map { msg ->
                            when {
                                msg.isMine || msg.id != id || msg.senderIdentity != peer.identity ||
                                    msg.transferStatus != ChatTransferStatus.Receiving -> msg
                                path.isBlank() -> msg.copy(
                                    transferStatus = ChatTransferStatus.Failed, progress = 0,
                                    attachmentCacheStatus = ChatAttachmentCacheStatus.Failed,
                                    failureReason = AppStrings.get(S.media_chat_att_err_generic)
                                )
                                else -> msg.copy(
                                    transferStatus = ChatTransferStatus.Completed, progress = 100, localFilePath = path,
                                    attachmentCacheStatus = ChatAttachmentCacheStatus.Available
                                )
                            }
                        })
                    }
                }
            }
        }
    }

    private fun projectInbound(
        result: InboundAttachmentOutcome,
        status: ChatTransferStatus,
        progress: Int,
        failureReason: String = "",
        cache: ChatAttachmentCacheStatus = ChatAttachmentCacheStatus.None,
    ) {
        val id = result.uiTransferId
        val row = state.value.chatMessages.firstOrNull { it.id == id }
        if (row != null) {
            if (row.isMine || row.transferStatus != ChatTransferStatus.Receiving) return
            if (row.attachmentCacheStatus == ChatAttachmentCacheStatus.Pending &&
                status == ChatTransferStatus.Receiving
            ) return
            state.update { cur ->
                cur.copy(chatMessages = cur.chatMessages.map { msg ->
                    if (msg.id != id) msg else msg.copy(
                        transferStatus = status, progress = progress, failureReason = failureReason,
                        attachmentCacheStatus = cache,
                        fileHashHex = result.fileHashHex.ifEmpty { msg.fileHashHex }
                    )
                })
            }
            return
        }
        // A single chunk may complete without a preceding media_start. Use
        // the same sender, recipient and order projection in both paths.
        val name = result.fileName.ifBlank { "attachment.bin" }
        val recipient = result.recipientIdentity.trim()
        val item = ChatMessageUi(
            id = id,
            senderIdentity = result.senderIdentity,
            attachmentSequence = result.seq,
            senderName = result.senderName.ifBlank { result.senderIdentity.ifBlank { AppStrings.get(S.media_participant_fallback) } },
            timeLabel = timeLabel(),
            content = summary(result.mediaType, name),
            isMine = false,
            kind = kind(result.mediaType),
            transferStatus = status,
            attachmentCacheStatus = cache,
            progress = progress,
            fileName = name,
            fileSizeBytes = result.totalSize,
            fileHashHex = result.fileHashHex,
            failureReason = failureReason,
            isPrivate = result.isPrivate,
            displayOrder = nextOrder(),
            recipientIdentity = recipient,
            recipientName = displayName(recipient)
        )
        state.update { it.copy(chatMessages = append(it.chatMessages, item)) }
    }

    fun peerRetired(old: RoomPeer, restored: RoomPeer?) {
        for ((id, attempt) in outgoing) {
            if (attempt.peer !== old) continue
            if (restored == null) retireRecipient(id, attempt) else attempt.peer = restored
        }
        val entries = inboundOwners.entries.iterator()
        while (entries.hasNext()) {
            val entry = entries.next()
            if (entry.value == old) {
                if (restored == null) entries.remove() else entry.setValue(restored)
            }
        }
        val ids = transfers.retireSender(old, restored)
        if (ids.isNotEmpty()) settlePending(
            ids.toSet(), ChatTransferStatus.Failed, AppStrings.get(S.media_chat_att_sender_left_or_session_changed)
        )
    }

    fun recover(nativeGeneration: Long, force: Boolean) {
        transfers.recover(force, nativeGeneration, participants().active) { id, code ->
            transfers.retireWrite(id, inbound = true)
            settlePending(setOf(id), ChatTransferStatus.Failed, attachmentFailureMessage(code))
        }
    }

    fun resetOnLeave() {
        inboundOwners.clear()
        outgoing.clear()
        settlePending(transfers.resetOnLeave(), ChatTransferStatus.Cancelled, AppStrings.get(S.media_chat_att_left_meeting))
    }

    fun onEncryptionChanged() {
        inboundOwners.clear()
        outgoing.clear()
        settlePending(transfers.onEncryptionChanged(), ChatTransferStatus.Failed, AppStrings.get(S.media_chat_att_encryption_changed))
    }

    private fun settlePending(ids: Set<String>, status: ChatTransferStatus, reason: String) {
        if (ids.isEmpty()) return
        state.update { cur ->
            cur.copy(chatMessages = cur.chatMessages.map { msg ->
                if (msg.id !in ids) return@map msg
                val settled = if (msg.transferStatus == ChatTransferStatus.Sending ||
                    msg.transferStatus == ChatTransferStatus.Receiving
                ) {
                    msg.copy(transferStatus = status, failureReason = reason)
                } else msg
                if (settled.attachmentCacheStatus == ChatAttachmentCacheStatus.Pending) {
                    settled.copy(attachmentCacheStatus = ChatAttachmentCacheStatus.None)
                } else settled
            })
        }
    }

    private fun attachmentFailureMessage(code: Int): String = when (code) {
        ChatAttachmentNative.FAILURE_MISSING_OR_INVALID_HASH -> AppStrings.get(S.media_chat_att_err_invalid_hash)
        ChatAttachmentNative.FAILURE_HASH_MISMATCH -> AppStrings.get(S.media_chat_att_err_hash_mismatch)
        ChatAttachmentNative.FAILURE_SIZE_MISMATCH -> AppStrings.get(S.media_chat_att_err_size_mismatch)
        ChatAttachmentNative.FAILURE_UNAVAILABLE -> AppStrings.get(S.media_chat_att_err_unavailable)
        ChatAttachmentNative.FAILURE_TIMEOUT -> AppStrings.get(S.media_chat_att_err_timeout)
        ChatAttachmentNative.FAILURE_SENDER_LEFT -> AppStrings.get(S.media_chat_att_err_sender_left)
        ChatAttachmentNative.FAILURE_CANCELLED -> AppStrings.get(S.media_chat_att_cancelled)
        ChatAttachmentNative.FAILURE_ENCRYPTION_CHANGED -> AppStrings.get(S.media_chat_att_encryption_changed)
        ChatAttachmentNative.FAILURE_DECODE_ERROR -> AppStrings.get(S.media_chat_att_err_decode)
        else -> AppStrings.get(S.media_chat_att_err_generic)
    }
}
