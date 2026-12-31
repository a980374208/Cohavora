// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "session_telemetry.h"

namespace livekit::telemetry::detail {

template <typename Query>
void SampleProcessThreadCount(ProcessResourceSample& sample,
                              std::uint32_t& cached_count,
                              ProcessResourceSample::Clock::time_point& sampled_at,
                              Query query) {
    const auto now = sample.captured_at;
    const bool refresh = sampled_at == ProcessResourceSample::Clock::time_point{} ||
        now - sampled_at >= std::chrono::seconds(5);
    if (refresh) {
        const auto count = query();
        if (!count) {
            // An expired value cannot describe this interval. Retry next sample.
            sample.thread_count_availability = Availability::Invalid;
            sample.thread_count_reason = "process_thread_count_query_failed";
            sample.thread_count = 0;
            sample.thread_count_age_ms = -1;
            return;
        }
        cached_count = *count;
        sampled_at = now;
    }
    sample.thread_count_availability = Availability::Valid;
    sample.thread_count_reason = refresh
        ? "process_thread_count_valid" : "process_thread_count_cached";
    sample.thread_count = cached_count;
    sample.thread_count_age_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now - sampled_at).count();
}

} // namespace livekit::telemetry::detail
