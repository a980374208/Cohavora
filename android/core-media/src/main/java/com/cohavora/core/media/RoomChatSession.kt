// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ChatMessageKind
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.kernel.ChatAttachmentNative
import com.cohavora.kernel.runCatchingLogged
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import org.json.JSONObject

/** Owns message order and the native dedup handle on the room strand. */
internal class RoomChatSession(
    private val api: KernelRoomApi,
    private val state: MutableStateFlow<MeetingRoomUiState>,
    private val latestSession: () -> RoomSessionKey?,
    private val post: (() -> Unit) -> Unit,
    private val room: () -> Room,
    private val participants: () -> RoomParticipants,
    private val refreshPeer: (String) -> RoomPeer?,
    private val localName: () -> String,
    private val resolveName: (String?, String, String) -> String,
    private val transfers: MeetingAttachmentTransfers,
    private val messagesChanged: () -> Unit,
    private val publicSent: (String, String) -> Unit,
) {
    private companion object {
        const val TAG = "CohavoraE2E"
    }

    class Room(
        val epoch: Long,
        val handle: Long,
        val nativeGeneration: Long,
        val sid: String,
        val identity: String,
        val encryptionRevision: Long,
    )

    private var msgSeq = 0L
    private var lastChatSeq = 0L
    private var displayOrder = 0L
    private var remoteChatCounter = 0L
    private var textDedupHandle = ChatAttachmentNative.nativeTextDedupCreate()
    private val attachmentCoordinator get() = transfers.coordinator
    val attachments = MeetingAttachmentMessages(
        transfers = transfers,
        state = state,
        participants = participants,
        refreshPeer = refreshPeer,
        localIdentity = { room().identity },
        localName = localName,
        resolveName = resolveName,
        timeLabel = ::formatTimeNow,
        nextOrder = ::nextOrder,
        append = ::appendSortedChatMessages,
    )

    // A replacement join updates latestSession before the owner drains the
    // old queue. A message belongs to the meeting visible at submission.
    fun enqueue(key: RoomSessionKey? = state.value.sessionKey, command: RoomChatSession.() -> Unit) {
        if (key == null) return
        post {
            val current = state.value
            if (key === latestSession() && key === current.sessionKey && current.hasActiveMeeting) command()
        }
    }

    private fun canPublish(active: Room, snapshot: MeetingRoomUiState) =
        active.handle != 0L && snapshot.connectionState == RoomConnectionBannerState.Connected &&
            snapshot.sessionKey != null && snapshot.sessionKey === latestSession()

    private fun nextOrder() = ++displayOrder

    private fun nextSequence(): Long {
        lastChatSeq = maxOf(lastChatSeq + 1L, System.currentTimeMillis() * 1000L)
        return lastChatSeq
    }

    fun onEncryptionChanged() {
        attachments.onEncryptionChanged()
        clearDedup()
    }

    fun resetOnLeave() {
        attachments.resetOnLeave()
        // Keep the local ID counter monotonic even across same-millisecond joins.
        lastChatSeq = 0L
        displayOrder = 0L
        remoteChatCounter = 0L
        clearDedup()
    }

    private fun clearDedup() {
        if (textDedupHandle != 0L) ChatAttachmentNative.nativeTextDedupClear(textDedupHandle)
    }

    fun close() {
        val handle = textDedupHandle
        textDedupHandle = 0L
        if (handle != 0L) ChatAttachmentNative.nativeTextDedupDestroy(handle)
    }

    fun sendText(rawText: String, recipientIdentity: String = ""): Boolean {
        val text = rawText.trim()
        if (text.isEmpty()) return false
        val st = state.value
        if (st.sessionKey == null || st.sessionKey !== latestSession()) return false
        val active = room()
        val cleanRecipient = recipientIdentity.trim().takeUnless { it == active.identity }.orEmpty()
        val isPrivate = cleanRecipient.isNotEmpty()
        val recipientName = if (isPrivate) {
            val rawName = participants().snapshot.firstOrNull { it.identity == cleanRecipient }?.name
            resolveName(rawName, cleanRecipient, cleanRecipient)
        } else {
            ""
        }
        val msgId = "android-${System.currentTimeMillis()}-${++msgSeq}"
        val seq = nextSequence()
        val outgoing = ChatMessageUi(
            id = msgId,
            senderName = localName(),
            timeLabel = formatTimeNow(),
            content = text,
            isMine = true,
            isPrivate = isPrivate,
            senderIdentity = active.identity,
            displayOrder = nextOrder(),
            recipientIdentity = cleanRecipient,
            recipientName = recipientName
        )
        state.update { it.copy(chatMessages = appendSortedChatMessages(it.chatMessages, outgoing)) }
        messagesChanged()

        if (canPublish(active, st)) {
            val payload = attachmentCoordinator.buildChatTextJson(
                messageId = msgId,
                text = text,
                seq = seq,
                isPrivate = isPrivate,
                toIdentity = cleanRecipient
            ).toByteArray(Charsets.UTF_8)
            val dests = if (isPrivate) arrayOf(cleanRecipient) else null
            val status = runCatchingLogged(TAG, "send_chat_packet") {
                api.sendPacket(active.handle, MeetingRoomEngine.WINDOWS_CHAT_TOPIC, payload, true, dests)
            }.getOrDefault(-1)
            if (status != 0) {
                state.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_send_failed, status)) }
            } else if (!isPrivate) {
                publicSent(msgId, text)
            }
            return status == 0
        }
        return false
    }

    fun sendAttachment(
        mediaType: String,
        fileName: String,
        payloadBytes: ByteArray,
        recipientIdentity: String = ""
    ) {
        val st = state.value
        val normType = if (mediaType == "image") "image" else "file"
        val cleanName = fileName.trim().ifBlank { if (normType == "image") "image.png" else "attachment.bin" }
        if (!st.hasActiveMeeting) {
            state.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_not_in_room)) }
            return
        }
        if (!st.chatAttachmentsSupported) {
            state.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_unsupported)) }
            return
        }
        if (payloadBytes.isEmpty() || payloadBytes.size > ChatAttachmentNative.MAX_FILE_BYTES) {
            state.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_size_limit)) }
            return
        }

        val active = room()
        if (!canPublish(active, st)) {
            state.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_not_connected)) }
            return
        }

        val msgId = "android-att-${System.currentTimeMillis()}-${++msgSeq}"
        val seq = nextSequence()
        attachments.send(active.epoch, msgId, seq, normType, cleanName, payloadBytes, recipientIdentity.trim())
    }

    fun cancelAttachment(messageOrTransferId: String) {
        val id = messageOrTransferId.trim()
        if (id.isEmpty()) return
        attachments.cancel(id)
    }

    fun recall(messageId: String) {
        val id = messageId.trim()
        if (id.isEmpty()) return
        val st = state.value
        val target = st.chatMessages.firstOrNull { it.id == id && it.isMine } ?: return
        val active = room()
        val sendRecall = target.kind == ChatMessageKind.Text || attachments.recallLocal(active.epoch, target)
        state.update { current ->
            current.copy(chatMessages = current.chatMessages.filterNot { it.id == id })
        }
        messagesChanged()

        if (sendRecall && canPublish(active, st)) {
            val wireMessageId = if (target.kind != ChatMessageKind.Text && target.attachmentSequence > 0L) {
                "attachment-seq/${target.attachmentSequence}"
            } else {
                target.id
            }
            val isPriv = target.isPrivate && target.recipientIdentity.isNotBlank()
            val toId = if (isPriv) target.recipientIdentity else ""
            val payload = attachmentCoordinator.buildChatRecallJson(wireMessageId, isPriv, toId)
                .toByteArray(Charsets.UTF_8)
            val dests = if (isPriv) arrayOf(toId) else null
            runCatchingLogged(TAG, "send_chat_recall") {
                api.sendPacket(active.handle, MeetingRoomEngine.WINDOWS_CHAT_TOPIC, payload, true, dests)
            }
        }
    }

    fun receivePacket(participantIdentity: String, peer: RoomPeer?, payload: ByteArray) {
        if (state.value.sessionKey !== latestSession()) return
        val active = room()
        if (participantIdentity == active.identity && active.identity.isNotEmpty()) return
        val parsed = attachmentCoordinator.parsePacket(payload, active.identity)
        when (parsed.kind) {
            ChatAttachmentNative.PKT_PLAIN_TEXT -> {
                receiveText(participantIdentity, parsed.text)
            }
            ChatAttachmentNative.PKT_CHAT_TEXT -> {
                if (parsed.isPrivate &&
                    parsed.toIdentity.isNotBlank() &&
                    active.identity.isNotBlank() &&
                    parsed.toIdentity != active.identity
                ) {
                    return
                }
                receiveText(
                    participantIdentity = participantIdentity,
                    rawContent = parsed.text,
                    messageIdOverride = parsed.messageId.ifEmpty { null },
                    extractJson = false,
                    wireSeq = parsed.seq,
                    isPrivate = parsed.isPrivate,
                    recipientIdentity = parsed.toIdentity
                )
            }
            ChatAttachmentNative.PKT_CHAT_RECALL -> {
                if (parsed.messageId.startsWith("attachment-seq/") && peer == null && refreshPeer(participantIdentity) == null) return
                if (attachments.recallRemote(participantIdentity, parsed)) {
                    messagesChanged()
                }
            }
            ChatAttachmentNative.PKT_MEDIA_RESUME -> {
                if (peer == null && refreshPeer(participantIdentity) == null) return
                transfers.resume(active.epoch, active.handle, participantIdentity, payload, active.identity)
            }
            ChatAttachmentNative.PKT_MEDIA_START,
            ChatAttachmentNative.PKT_MEDIA_CHUNK,
            ChatAttachmentNative.PKT_MEDIA_UNAVAILABLE -> {
                if (participantIdentity.isBlank()) return
                val sender = peer ?: refreshPeer(participantIdentity) ?: return
                attachments.receive(active.epoch, active.encryptionRevision, sender, payload)
            }
            else -> Unit
        }
    }

    fun receiveText(
        participantIdentity: String,
        rawContent: String,
        messageIdOverride: String? = null,
        extractJson: Boolean = true,
        wireSeq: Long = 0L,
        isPrivate: Boolean = false,
        recipientIdentity: String = ""
    ) {
        if (state.value.sessionKey !== latestSession()) return
        val active = room()
        if (participantIdentity == active.identity && active.identity.isNotEmpty()) return
        val content = if (extractJson) {
            runCatchingLogged(TAG, "parse_incoming_chat") {
                val trimmed = rawContent.trim()
                if (trimmed.startsWith("{")) {
                    val json = JSONObject(trimmed)
                    json.optString("message").ifBlank { json.optString("text", rawContent) }
                } else {
                    rawContent
                }
            }.getOrDefault(rawContent).trim()
        } else {
            rawContent.trim()
        }
        if (content.isEmpty()) return

        val peerInfo = participantIdentity.takeIf { it.isNotEmpty() }?.let { participants().peer(it, active.nativeGeneration) }
        val wireId = messageIdOverride.orEmpty()
        if (wireId.isNotEmpty() && textDedupHandle != 0L) {
            val admitted = ChatAttachmentNative.nativeTextDedupTryAdmit(
                textDedupHandle,
                active.epoch,
                peerInfo?.generation ?: active.nativeGeneration,
                peerInfo?.incarnation ?: 0L,
                active.encryptionRevision,
                active.sid,
                participantIdentity,
                wireId,
                System.nanoTime() / 1_000_000L
            )
            if (!admitted) {
                return
            }
        }

        val localCounter = ++remoteChatCounter
        val uiId = ChatAttachmentNative.nativeFormatRemoteUiId(
            participantIdentity,
            wireId,
            wireSeq,
            localCounter
        ).takeIf { !it.isNullOrBlank() }
            ?: if (wireId.isNotEmpty()) {
                "remote:${participantIdentity.length}:$participantIdentity:$wireId"
            } else {
                "recv:$wireSeq:$localCounter"
            }

        val rawName = participants().snapshot
            .firstOrNull { it.identity == participantIdentity }
            ?.name
        val senderName = resolveName(rawName, participantIdentity, participantIdentity)

        val cleanRecip = recipientIdentity.trim()
        val recipName = when {
            cleanRecip.isEmpty() -> ""
            cleanRecip == active.identity -> localName()
            else -> {
                val rawRecipName = participants().snapshot.firstOrNull { it.identity == cleanRecip }?.name
                resolveName(rawRecipName, cleanRecip, cleanRecip)
            }
        }
        val item = ChatMessageUi(
            id = uiId,
            senderIdentity = participantIdentity,
            senderName = senderName,
            timeLabel = formatTimeNow(),
            content = content,
            isMine = false,
            isPrivate = isPrivate,
            displayOrder = nextOrder(),
            recipientIdentity = cleanRecip,
            recipientName = recipName
        )
        state.update { it.copy(chatMessages = appendSortedChatMessages(it.chatMessages, item)) }
        messagesChanged()
    }

    private fun formatTimeNow(): String =
        SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())
}

internal fun appendSortedChatMessages(
    existing: List<ChatMessageUi>,
    item: ChatMessageUi
): List<ChatMessageUi> {
    val appended = existing + item
    return if (existing.isEmpty() || item.displayOrder >= existing.last().displayOrder) {
        appended
    } else {
        appended.sortedBy { it.displayOrder }
    }
}
