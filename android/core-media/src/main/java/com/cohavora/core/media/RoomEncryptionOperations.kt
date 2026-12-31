// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.KernelV1
import com.cohavora.kernel.runCatchingLogged
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withTimeoutOrNull

/** Room-owner adapter for the native E2EE APIs. Only the request identity crosses threads. */
internal class RoomEncryptionOperations(
    private val api: KernelRoomApi,
    private val state: MutableStateFlow<MeetingRoomUiState>,
    private val latestSession: () -> RoomSessionKey?,
    private val room: () -> InboundRoom?,
    private val submit: (onDiscard: () -> Unit, action: () -> Unit) -> Boolean,
    private val invalidateChat: () -> Unit,
) {
    private companion object {
        const val TAG = "CohavoraE2E"
    }

    var revision = 0L
        private set

    fun reset() {
        revision = 0L
    }

    fun enable(handle: Long, key: ByteArray?): Boolean {
        if (key == null || key.isEmpty() || !api.hasE2ee() ||
            api.enableE2ee(handle, 1, key, 0, 16, true) != 0
        ) return false
        state.update { it.copy(e2eeEnabled = true, e2eeStatusLabel = "E2EE AES-GCM") }
        return true
    }

    fun isFatalError(status: Int, detail: String?): Boolean {
        if (!state.value.e2eeEnabled) return false
        if (status == KernelV1.STATUS_E2EE_UNAVAILABLE || status == KernelV1.STATUS_E2EE_FAILED) return true
        val msg = detail.orEmpty()
        return msg.contains("e2ee", ignoreCase = true) ||
            msg.contains("encrypt", ignoreCase = true) ||
            msg.contains("key", ignoreCase = true)
    }

    fun onEncryption(participant: String, localIdentity: String, status: Int) {
        if (status == 1 && localIdentity.isNotEmpty() && participant.isNotEmpty()) {
            val direction = if (participant == localIdentity) "send" else "receive"
            CohavoraLog.i(TAG, "E2EE", "media cryptor ok direction=$direction")
        }
        val label = when (status) {
            1 -> AppStrings.get(S.media_e2ee_encrypted)
            2, 3, 4, 5 -> AppStrings.get(S.media_e2ee_key_error, status)
            6 -> AppStrings.get(S.media_e2ee_key_rotated)
            else -> return
        }
        state.update { it.copy(e2eeStatusLabel = label) }
    }

    // The volatile room receipt changes before the UI reports Reconnecting.
    // A fast reconnect publishes a new instance even if both native IDs survive.
    private fun enqueue(discard: () -> Unit, action: (InboundRoom?) -> Unit) {
        val requestedRoom = room()
        val snapshot = state.value
        val key = snapshot.sessionKey
        val requestedState = snapshot.connectionState
        val accepted = submit(discard) {
            val current = state.value
            if (key == null || key !== latestSession() || key !== current.sessionKey ||
                requestedRoom !== room() || current.connectionState != requestedState
            ) {
                discard()
            } else {
                action(requestedRoom?.takeIf {
                    current.e2eeEnabled && requestedState == RoomConnectionBannerState.Connected &&
                        !it.reconnecting && it.room != 0L
                })
            }
        }
        if (!accepted) discard()
    }

    private fun stillCurrent(active: InboundRoom) =
        room() === active && state.value.sessionKey === latestSession()

    fun recover(keyBytes: ByteArray, onResult: ((Boolean) -> Unit)?) {
        val copy = keyBytes.copyOf()
        keyBytes.fill(0)
        enqueue(discard = {
            copy.fill(0)
            onResult?.invoke(false)
        }) { active ->
            val installed = try {
                install(active, copy)
            } finally {
                copy.fill(0)
            }
            onResult?.invoke(installed)
        }
    }

    private fun install(active: InboundRoom?, key: ByteArray): Boolean {
        val generation = active?.nativeGeneration ?: 0L
        if (active == null || generation <= 0L || key.isEmpty()) {
            val current = state.value
            DiagnosticEventRingBuffer.record(
                "Room", "WARN", "recoverKey rejected state=${current.connectionState} e2ee=${current.e2eeEnabled} gen=$generation"
            )
            if (current.e2eeEnabled) {
                state.update { it.copy(bannerMessage = AppStrings.get(S.media_e2ee_recover_invalid_state)) }
            }
            return false
        }
        invalidateChat()
        ++revision
        val status = runCatchingLogged(TAG, "recover_e2ee_shared_key") {
            api.recoverE2eeSharedKey(active.room, key, generation)
        }.getOrDefault(-1)
        if (!stillCurrent(active)) return false
        val ref = CohavoraLog.ref(state.value.meetingId)
        if (status == 0) {
            CohavoraLog.i(TAG, "Room", "recoverKey ok meetingRef=$ref gen=$generation")
            DiagnosticEventRingBuffer.record("Room", "INFO", "recoverKey ok gen=$generation")
            state.update {
                it.copy(
                    e2eeStatusLabel = AppStrings.get(S.media_e2ee_recover_installed_label),
                    bannerMessage = AppStrings.get(S.media_e2ee_recover_installed_banner)
                )
            }
        } else {
            CohavoraLog.warn(TAG, "Room", "recoverKey failed meetingRef=$ref status=$status")
            DiagnosticEventRingBuffer.record("Room", "WARN", "recoverKey failed status=$status gen=$generation")
            state.update {
                it.copy(
                    e2eeStatusLabel = AppStrings.get(S.media_e2ee_recover_failed_label, status),
                    bannerMessage = AppStrings.get(S.media_e2ee_recover_failed_banner, status)
                )
            }
        }
        return status == 0
    }

    @OptIn(kotlinx.coroutines.ExperimentalCoroutinesApi::class)
    suspend fun createInviteKey(): Long = withTimeoutOrNull(3_000) {
        suspendCancellableCoroutine<Long> { continuation ->
            enqueue(discard = { continuation.resume(0L) {} }) { active ->
                if (!continuation.isActive) return@enqueue
                val handle = if (active == null) 0L else KernelV1.createInviteKey(active.room, null)
                if (active != null && handle != 0L && !stillCurrent(active)) {
                    KernelV1.destroyInviteKey(handle)
                    continuation.resume(0L) {}
                    return@enqueue
                }
                continuation.resume(handle) { if (handle != 0L) KernelV1.destroyInviteKey(handle) }
            }
        }
    } ?: 0L
}
