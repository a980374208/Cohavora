// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/meeting_session_lifecycle.h"
#include "src/core/os_network_hint.h"

#include <cstring>

namespace {

using namespace cohavora::business_c;
namespace sess = cohavora::session;
namespace net = cohavora::network;

void ToCSnapshot(
    const sess::SessionLifecycleSnapshot& src,
    cohavora_session_lifecycle_snapshot* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->session_generation = src.session_generation;
    dst->native_room_generation = src.native_room_generation;
    dst->phase = static_cast<int32_t>(src.phase);
    dst->startup_outcome = static_cast<int32_t>(src.startup_outcome);
    dst->audio_state = static_cast<int32_t>(src.audio_state);
    dst->video_state = static_cast<int32_t>(src.video_state);
    dst->encryption_required = src.encryption_required ? 1 : 0;
    dst->room_presentable = src.room_presentable ? 1 : 0;
    dst->startup_committed = src.startup_committed ? 1 : 0;
    dst->startup_terminal = src.startup_terminal ? 1 : 0;
    dst->listen_only = src.listen_only ? 1 : 0;
    dst->reconnect_pending = src.reconnect_pending ? 1 : 0;
    dst->operational_ready = src.operational_ready ? 1 : 0;
    dst->allow_auto_resume_media_after_reconnect =
        src.allow_auto_resume_media_after_reconnect ? 1 : 0;
    dst->stale_event_count = src.stale_event_count;
}

void ToCResult(
    const sess::TransitionResult& src,
    cohavora_session_transition_result* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->accepted = src.accepted ? 1 : 0;
    dst->actions = src.actions;
    ToCSnapshot(src.snapshot, &dst->snapshot);
}

} // namespace

struct cohavora_session_lifecycle {
    sess::MeetingSessionLifecycle impl;
};

cohavora_session_lifecycle* cohavora_session_lifecycle_create(void) {
    try {
        return new cohavora_session_lifecycle();
    } catch (...) {
        return nullptr;
    }
}

void cohavora_session_lifecycle_destroy(cohavora_session_lifecycle* lifecycle) {
    delete lifecycle;
}

void cohavora_session_lifecycle_reset(cohavora_session_lifecycle* lifecycle) {
    if (!lifecycle) return;
    try {
        lifecycle->impl.Reset();
    } catch (...) {
    }
}

cohavora_business_status cohavora_session_lifecycle_snapshot_get(
    const cohavora_session_lifecycle* lifecycle,
    cohavora_session_lifecycle_snapshot* out_snapshot) {
    try {
        if (!lifecycle || !HasValidStructSize(out_snapshot)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        ToCSnapshot(lifecycle->impl.snapshot(), out_snapshot);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_begin(
    cohavora_session_lifecycle* lifecycle,
    const cohavora_session_start_config* config,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(config) || !HasValidStructSize(out_result)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (config->startup_mode < 0 || config->startup_mode > 1 ||
            config->reconnect_policy < 0 || config->reconnect_policy > 1 ||
            config->audio_requirement < 0 || config->audio_requirement > 2 ||
            config->video_requirement < 0 || config->video_requirement > 2) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        sess::SessionStartConfig cfg;
        cfg.session_generation = config->session_generation;
        cfg.startup_mode = static_cast<sess::StartupMode>(config->startup_mode);
        cfg.reconnect_policy = static_cast<sess::ReconnectMediaPolicy>(config->reconnect_policy);
        cfg.encryption_required = config->encryption_required != 0;
        cfg.audio_requirement = static_cast<sess::TrackStartupRequirement>(config->audio_requirement);
        cfg.video_requirement = static_cast<sess::TrackStartupRequirement>(config->video_requirement);
        ToCResult(lifecycle->impl.BeginSession(cfg), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_connect_failed(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnConnectFailed(session_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_room_connected(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    uint64_t native_room_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnRoomConnected(session_generation, native_room_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_batch_media_published(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnBatchMediaPublished(session_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_batch_media_failed(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnBatchMediaFailed(session_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_track_startup_result(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    int32_t track_kind,
    int32_t track_state,
    uint8_t fatal_encryption_error,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result) ||
            track_kind < 0 || track_kind > 1 ||
            track_state < 0 || track_state > 5) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        ToCResult(
            lifecycle->impl.OnTrackStartupResult(
                session_generation,
                static_cast<sess::MediaTrackKind>(track_kind),
                static_cast<sess::TrackStartupState>(track_state),
                fatal_encryption_error != 0),
            out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_reconnecting(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnReconnecting(session_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_reconnected(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    uint64_t native_room_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnReconnected(session_generation, native_room_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_cancel_or_leave(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnCancelOrLeave(session_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_on_disconnected(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.OnDisconnected(session_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_session_lifecycle_complete_teardown(
    cohavora_session_lifecycle* lifecycle,
    uint64_t session_generation,
    cohavora_session_transition_result* out_result) {
    try {
        if (!lifecycle || !HasValidStructSize(out_result)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCResult(lifecycle->impl.CompleteTeardown(session_generation), out_result);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

int32_t cohavora_network_observe_path(
    int32_t previous_presence,
    int32_t current_presence,
    uint8_t different_path) {
    const auto clamp_presence = [](int32_t v) {
        if (v < static_cast<int32_t>(net::PathPresence::Unknown) ||
            v > static_cast<int32_t>(net::PathPresence::Present)) {
            return net::PathPresence::Unknown;
        }
        return static_cast<net::PathPresence>(v);
    };
    return static_cast<int32_t>(net::ObservePath(
        clamp_presence(previous_presence),
        clamp_presence(current_presence),
        different_path != 0));
}
