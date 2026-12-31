// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.kernel.runCatchingLogged

/** Synchronous adapter. The room owner supplies the current state and handle on each send. */
internal fun KernelRoomApi.sendSipDtmfOnOwner(
    state: MeetingRoomUiState,
    room: Long,
    code: Int,
    digit: String,
    destinations: List<String>,
    onResult: ((Boolean, String?) -> Unit)?,
    logTag: String,
) {
    if (room == 0L || !state.operationalReady ||
        state.connectionState != RoomConnectionBannerState.Connected
    ) {
        onResult?.invoke(false, AppStrings.get(S.media_dtmf_not_ready))
        return
    }
    if (state.e2eeEnabled) {
        onResult?.invoke(false, AppStrings.get(S.media_dtmf_e2ee_unsupported))
        return
    }
    val targets = destinations.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
    if (targets.isEmpty()) {
        onResult?.invoke(false, AppStrings.get(com.cohavora.core.model.S.model_dtmf_target_required))
        return
    }
    val status = runCatchingLogged(logTag, "publish_dtmf") {
        publishDtmf(room, code, digit, targets.toTypedArray())
    }.getOrDefault(-1)
    when (status) {
        0 -> onResult?.invoke(true, null)
        13 -> onResult?.invoke(false, AppStrings.get(S.media_dtmf_e2ee_unsupported))
        else -> onResult?.invoke(false, AppStrings.get(S.media_dtmf_send_failed, status))
    }
}
