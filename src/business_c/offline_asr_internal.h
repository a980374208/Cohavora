// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "cohavora_business_c.h"

namespace cohavora::business_c {

// Internal JNI startup barrier. The caller owns the handle until this returns.
bool WaitForOfflineAsrReady(cohavora_offline_asr* asr) noexcept;

} // namespace cohavora::business_c
