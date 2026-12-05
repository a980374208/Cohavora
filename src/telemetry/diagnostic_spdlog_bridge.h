// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "diagnostic_pipeline.h"

#include <memory>

namespace livekit::diagnostic {

bool InstallSafeSpdlogAdapter(
    const std::shared_ptr<DiagnosticPipeline>& pipeline) noexcept;

} // namespace livekit::diagnostic
