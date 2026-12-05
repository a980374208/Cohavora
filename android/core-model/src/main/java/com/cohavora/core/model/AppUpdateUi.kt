// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class AppUpdateStage {
    Idle, Checking, UpToDate, Available, Downloading, Ready, Verifying, InstallerOpened, Failed
}

data class AppUpdateUi(
    val stage: AppUpdateStage = AppUpdateStage.Idle,
    val version: String? = null,
    val notes: String = "",
    val forceUpdate: Boolean = false,
    val message: String? = null,
    val progress: Int? = null,
)
