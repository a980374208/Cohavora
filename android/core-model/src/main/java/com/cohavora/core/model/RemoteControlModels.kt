// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class RemoteControlPhase {
    Idle,
    Requesting,
    AwaitingActivation,
    Controlling;

    val labelRef: AppStringRef
        get() = when (this) {
            Idle -> S.model_rc_idle
            Requesting -> S.model_rc_requesting
            AwaitingActivation -> S.model_rc_awaiting_activation
            Controlling -> S.model_rc_controlling
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

data class RemoteControlUiState(
    val phase: RemoteControlPhase = RemoteControlPhase.Idle,
    val peerIdentity: String = "",
    val peerDisplayName: String = "",
    val trackSid: String = "",
    val screenWidth: Int = 0,
    val screenHeight: Int = 0,
    val inputEpoch: Long = 0L,
    val inputPaused: Boolean = false,
    val statusNotice: String? = null
) {
    val isActive: Boolean
        get() = phase != RemoteControlPhase.Idle

    val canSendInput: Boolean
        get() = phase == RemoteControlPhase.Controlling && !inputPaused && inputEpoch > 0L
}
