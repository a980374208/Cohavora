// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/meeting_media_intent.h"

#include <cstring>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace cohavora::business_c;
using Controller = cohavora::media::MeetingMediaIntentController;
using Snapshot = cohavora::media::MediaIntentSnapshot;
using Transition = cohavora::media::MediaIntentTransition;
using ReconnectPolicy = cohavora::session::ReconnectMediaPolicy;
using QualityStatus = cohavora::media::ShareQualityStatus;
using PrepState = cohavora::media::PrepAttemptState;

static_assert(static_cast<int32_t>(PrepState::NotStarted) == COHAVORA_MEDIA_PREP_NOT_STARTED);
static_assert(static_cast<int32_t>(PrepState::SkippedByIntent) == COHAVORA_MEDIA_PREP_SKIPPED_BY_INTENT);
static_assert(static_cast<int32_t>(PrepState::Attempted) == COHAVORA_MEDIA_PREP_ATTEMPTED);

void FillSnapshot(const Snapshot& src, cohavora_media_intent_snapshot* dst) noexcept {
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->session_generation = src.session_generation;
    dst->reconnect_policy = static_cast<int32_t>(src.reconnect_policy);
    dst->active_interrupts = src.active_interrupts;
    dst->mic_desired = src.mic_desired ? 1 : 0;
    dst->mic_effective = src.mic_effective ? 1 : 0;
    dst->mic_suspended_by_system = src.mic_suspended_by_system ? 1 : 0;
    dst->mic_auto_resume_permitted = src.mic_auto_resume_permitted ? 1 : 0;
    dst->cam_desired = src.cam_desired ? 1 : 0;
    dst->cam_effective = src.cam_effective ? 1 : 0;
    dst->cam_suspended_by_system = src.cam_suspended_by_system ? 1 : 0;
    dst->cam_auto_resume_permitted = src.cam_auto_resume_permitted ? 1 : 0;
    dst->share_active = src.share_active ? 1 : 0;
    dst->share_user_paused = src.share_user_paused ? 1 : 0;
    dst->share_system_paused = src.share_system_paused ? 1 : 0;
    dst->share_effective_paused = src.share_effective_paused ? 1 : 0;
    dst->share_auto_resume_permitted = src.share_auto_resume_permitted ? 1 : 0;
    dst->share_quality_status = static_cast<uint8_t>(src.share_quality_status);
    dst->share_quality_revision = src.share_quality_revision;
    dst->requested_share_quality = src.requested_share_quality;
    dst->effective_share_quality = src.effective_share_quality;
    dst->stale_event_count = src.stale_event_count;
    CopyStringTruncated(dst->preferred_camera_id, sizeof(dst->preferred_camera_id), src.preferred_camera_id);
    CopyStringTruncated(dst->selected_camera_id, sizeof(dst->selected_camera_id), src.selected_camera_id);
}

void FillTransition(const Transition& src, cohavora_media_intent_transition* dst) noexcept {
    if (!dst) return;
    std::memset(dst, 0, sizeof(*dst));
    dst->struct_size = sizeof(*dst);
    dst->accepted = src.accepted ? 1 : 0;
    dst->actions = src.actions;
    FillSnapshot(src.snapshot, &dst->snapshot);
}

} // namespace

struct cohavora_media_intent {
    Controller impl;
};

cohavora_media_intent* cohavora_media_intent_create(void) {
    return GuardValue<cohavora_media_intent*>(nullptr, []() {
        return new cohavora_media_intent();
    });
}

void cohavora_media_intent_destroy(cohavora_media_intent* controller) {
    GuardVoid([&]() {
        delete controller;
    });
}

void cohavora_media_intent_reset(cohavora_media_intent* controller) {
    GuardVoid([&]() {
        if (!controller) return;
        controller->impl.Reset();
    });
}

cohavora_business_status cohavora_media_intent_snapshot_get(
    const cohavora_media_intent* controller,
    cohavora_media_intent_snapshot* out_snapshot) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || !HasValidStructSize(out_snapshot)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillSnapshot(controller->impl.snapshot(), out_snapshot);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_snapshot_get_v2(
    const cohavora_media_intent* controller,
    cohavora_media_intent_snapshot_v2* out_snapshot) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || !HasValidStructSize(out_snapshot)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto& src = controller->impl.snapshot();
        out_snapshot->struct_size = sizeof(*out_snapshot);
        out_snapshot->version = COHAVORA_MEDIA_INTENT_SNAPSHOT_VERSION_V2;
        FillSnapshot(src, &out_snapshot->base);
        out_snapshot->mic_prep_state = static_cast<uint8_t>(src.mic_prep_state);
        out_snapshot->cam_prep_state = static_cast<uint8_t>(src.cam_prep_state);
        std::memset(out_snapshot->reserved, 0, sizeof(out_snapshot->reserved));
        out_snapshot->mic_mute_revision = src.mic_mute_revision;
        out_snapshot->applied_mic_mute_revision = src.applied_mic_mute_revision;
        out_snapshot->cam_mute_revision = src.cam_mute_revision;
        out_snapshot->applied_cam_mute_revision = src.applied_cam_mute_revision;
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_mark_prep_state(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t is_video,
    int32_t state,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || is_video > 1 ||
            state < COHAVORA_MEDIA_PREP_NOT_STARTED || state > COHAVORA_MEDIA_PREP_ATTEMPTED ||
            (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto prep = static_cast<PrepState>(state);
        FillTransition(
            is_video ? controller->impl.MarkCamPrepState(session_generation, prep)
                     : controller->impl.MarkMicPrepState(session_generation, prep),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_mute_applied(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t is_video,
    uint64_t revision,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || is_video > 1 || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            is_video ? controller->impl.OnCamMuteApplied(session_generation, revision)
                     : controller->impl.OnMicMuteApplied(session_generation, revision),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_begin_session(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    int32_t reconnect_policy,
    uint8_t initial_mic_desired,
    uint8_t initial_cam_desired,
    const char* preferred_camera_id,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller ||
            reconnect_policy < COHAVORA_RECONNECT_PRESERVE_INTENT ||
            reconnect_policy > COHAVORA_RECONNECT_MUTE_ON_RECONNECT ||
            (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto tr = controller->impl.BeginSession(
            session_generation,
            static_cast<ReconnectPolicy>(reconnect_policy),
            initial_mic_desired != 0,
            initial_cam_desired != 0,
            SafeString(preferred_camera_id));
        FillTransition(tr, out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_set_user_mic_desired(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t desired,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.SetUserMicDesired(session_generation, desired != 0),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_set_user_cam_desired(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t desired,
    uint8_t has_preferred_camera_id,
    const char* preferred_camera_id,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::optional<std::string> cam_id;
        if (has_preferred_camera_id != 0) {
            cam_id = SafeString(preferred_camera_id);
        }
        FillTransition(
            controller->impl.SetUserCamDesired(session_generation, desired != 0, std::move(cam_id)),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_permission_denied(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t is_video,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnPermissionDenied(session_generation, is_video != 0),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_system_interrupt(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint32_t reasons,
    uint8_t pause_share_on_interrupt,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnSystemInterrupt(
                session_generation, reasons, pause_share_on_interrupt != 0),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_system_resume(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint32_t reasons,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnSystemResume(session_generation, reasons),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_camera_devices_changed(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    const char* const* available_camera_ids,
    size_t available_camera_count,
    const char* active_camera_id,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller ||
            (available_camera_count > 0 && !available_camera_ids) ||
            (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::vector<std::string> ids;
        ids.reserve(available_camera_count);
        for (size_t i = 0; i < available_camera_count; ++i) {
            ids.push_back(SafeString(available_camera_ids[i]));
        }
        FillTransition(
            controller->impl.OnCameraDevicesChanged(
                session_generation, ids, SafeString(active_camera_id)),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_share_started(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    int32_t initial_quality_code,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnShareStarted(session_generation, initial_quality_code),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_share_stopped(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnShareStopped(session_generation),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_set_user_share_paused(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint8_t paused,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.SetUserSharePaused(session_generation, paused != 0),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_request_share_quality(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    int32_t quality_code,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.RequestShareQuality(session_generation, quality_code),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_share_quality_result(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    uint64_t revision,
    int32_t applied_quality_code,
    int32_t quality_status,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller ||
            quality_status < COHAVORA_SHARE_QUALITY_IDLE ||
            quality_status > COHAVORA_SHARE_QUALITY_REJECTED ||
            (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnShareQualityResult(
                session_generation,
                revision,
                applied_quality_code,
                static_cast<QualityStatus>(quality_status)),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_reconnect_started(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnReconnectStarted(session_generation),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_on_reconnected(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.OnReconnected(session_generation),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_business_status cohavora_media_intent_end_session(
    cohavora_media_intent* controller,
    uint64_t session_generation,
    cohavora_media_intent_transition* out_transition) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!controller || (out_transition && !HasValidStructSize(out_transition))) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        FillTransition(
            controller->impl.EndSession(session_generation),
            out_transition);
        return COHAVORA_BIZ_STATUS_OK;
    });
}
