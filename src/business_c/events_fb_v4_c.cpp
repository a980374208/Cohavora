// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "cohavora_business_c.h"
#include "business_c_common.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "fbs/cohavora_events_v4_generated.h"

using namespace cohavora::fb::v4;

extern "C" {

cohavora_business_status cohavora_business_pack_composite_event_fb_v4(
    uint64_t room_generation,
    uint64_t sequence,
    int64_t timestamp_ms,
    const char* room_sid,
    const cohavora_fb_participant_input_v4* participants,
    size_t participant_count,
    const cohavora_fb_subtitle_input_v4* subtitles,
    size_t subtitle_count,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (!out_len) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if ((participant_count > 0 && !participants) ||
            (subtitle_count > 0 && !subtitles)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }

        flatbuffers::FlatBufferBuilder fbb(1024);

        const auto sid_off = fbb.CreateString(room_sid ? room_sid : "");

        std::vector<flatbuffers::Offset<ParticipantEntryV4>> p_offs;
        p_offs.reserve(participant_count);
        for (size_t i = 0; i < participant_count; ++i) {
            const auto& p = participants[i];
            if (p.struct_size != sizeof(cohavora_fb_participant_input_v4)) {
                return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
            }
            const auto id_off = fbb.CreateString(p.identity ? p.identity : "");
            const auto name_off = fbb.CreateString(p.name ? p.name : "");
            const auto psid_off = fbb.CreateString(p.sid ? p.sid : "");
            p_offs.push_back(CreateParticipantEntryV4(
                fbb,
                id_off,
                name_off,
                psid_off,
                p.role,
                p.speaking != 0,
                p.audio_muted != 0,
                p.video_muted != 0,
                p.audio_level_q15));
        }
        const auto p_vec = fbb.CreateVector(p_offs);

        std::vector<flatbuffers::Offset<SubtitleCueV4>> s_offs;
        s_offs.reserve(subtitle_count);
        for (size_t i = 0; i < subtitle_count; ++i) {
            const auto& s = subtitles[i];
            if (s.struct_size != sizeof(cohavora_fb_subtitle_input_v4)) {
                return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
            }
            const auto spk_off = fbb.CreateString(s.speaker_identity ? s.speaker_identity : "");
            const auto seg_off = fbb.CreateString(s.segment_id ? s.segment_id : "");
            const auto txt_off = fbb.CreateString(s.text ? s.text : "");
            const auto lang_off = fbb.CreateString(s.language ? s.language : "");
            s_offs.push_back(CreateSubtitleCueV4(
                fbb,
                spk_off,
                seg_off,
                txt_off,
                lang_off,
                s.timestamp_ms,
                s.is_final != 0));
        }
        const auto s_vec = fbb.CreateVector(s_offs);

        const auto root = CreateRoomCompositeEventV4(
            fbb,
            4u,
            room_generation,
            sequence,
            timestamp_ms,
            sid_off,
            p_vec,
            s_vec,
            0);
        FinishRoomCompositeEventV4Buffer(fbb, root);

        const size_t required = static_cast<size_t>(fbb.GetSize());
        *out_len = required;
        if (!out_buf || out_cap < required) {
            return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
        }
        std::memcpy(out_buf, fbb.GetBufferPointer(), required);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_business_verify_composite_event_fb_v4(
    const uint8_t* fb_bytes,
    size_t fb_len,
    cohavora_fb_composite_summary_v4* out_summary) {
    try {
        if (!fb_bytes || fb_len < 16u || !out_summary ||
            out_summary->struct_size != sizeof(cohavora_fb_composite_summary_v4)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        flatbuffers::Verifier verifier(fb_bytes, fb_len);
        if (!VerifyRoomCompositeEventV4Buffer(verifier)) {
            return COHAVORA_BIZ_STATUS_VERIFY_FAILED;
        }
        const RoomCompositeEventV4* ev = GetRoomCompositeEventV4(fb_bytes);
        if (!ev) {
            return COHAVORA_BIZ_STATUS_VERIFY_FAILED;
        }
        out_summary->schema_version = ev->schema_version();
        out_summary->room_generation = ev->room_generation();
        out_summary->sequence = ev->sequence();
        out_summary->timestamp_ms = ev->timestamp_ms();
        out_summary->participant_count = ev->participants() ? ev->participants()->size() : 0u;
        out_summary->subtitle_count = ev->subtitles() ? ev->subtitles()->size() : 0u;
        out_summary->stroke_count = ev->strokes() ? ev->strokes()->size() : 0u;
        return COHAVORA_BIZ_STATUS_OK;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

} // extern "C"
