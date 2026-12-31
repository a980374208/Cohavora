// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/chat_attachment_core.h"
#include "src/core/inbound_text_deduplicator.h"

#include <cstring>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace {

using namespace cohavora::business_c;
namespace chat = cohavora::chat;

chat::ParticipantIdentityKey ToCppParticipantKey(
    const cohavora_participant_identity_key& in) {
    chat::ParticipantIdentityKey out;
    out.native_room_generation = in.native_room_generation;
    out.incarnation = in.incarnation;
    out.sid = SafeString(in.sid);
    out.identity = SafeString(in.identity);
    return out;
}

chat::InboundTransferKey ToCppTransferKey(const cohavora_inbound_transfer_key& in) {
    chat::InboundTransferKey out;
    out.coordinator_session = in.coordinator_session;
    out.native_room_generation = in.native_room_generation;
    out.participant_incarnation = in.participant_incarnation;
    out.encryption_revision = in.encryption_revision;
    out.wire_transfer_id = SafeString(in.wire_transfer_id);
    return out;
}

cohavora_inbound_transfer_key ToCTransferKey(const chat::InboundTransferKey& in) noexcept {
    cohavora_inbound_transfer_key out{};
    out.coordinator_session = in.coordinator_session;
    out.native_room_generation = in.native_room_generation;
    out.participant_incarnation = in.participant_incarnation;
    out.encryption_revision = in.encryption_revision;
    out.wire_transfer_id = in.wire_transfer_id.c_str();
    return out;
}

void VisitInboundStep(
    const chat::InboundStepResult& step,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    if (!visitor) return;
    cohavora_attachment_step_view view{};
    view.struct_size = sizeof(view);
    view.status = static_cast<int32_t>(step.status);
    view.failure_code = static_cast<int32_t>(step.failure_code);
    view.key = ToCTransferKey(step.key);
    view.previous_key = ToCTransferKey(step.previous_key);
    view.ui_transfer_id = step.ui_transfer_id.c_str();
    view.sender_identity = step.sender_identity.c_str();
    view.sender_name = step.sender_name.c_str();
    view.media_type = step.media_type.c_str();
    view.file_name = step.file_name.c_str();
    view.file_hash_hex = step.file_hash_hex.c_str();
    view.total_size = step.total_size;
    view.seq = step.seq;
    view.progress = step.progress;
    view.is_private = step.is_private ? 1 : 0;
    view.started_now = step.started_now ? 1 : 0;
    view.had_active_transfer = step.had_active_transfer ? 1 : 0;
    view.recipient_identity = step.recipient_identity.c_str();
    view.completed_bytes = step.completed_bytes.empty() ? nullptr : step.completed_bytes.data();
    view.completed_bytes_len = step.completed_bytes.size();
    visitor(&view, user_data);
}

void VisitOutboundCancelled(
    const chat::OutboundCancelledItem& item,
    cohavora_outbound_cancelled_visitor_fn visitor,
    void* user_data) {
    if (!visitor) return;
    cohavora_outbound_cancelled_view view{};
    view.struct_size = sizeof(view);
    view.message_id = item.message_id.c_str();
    view.transfer_id = item.transfer_id.c_str();
    view.media_type = item.media_type.c_str();
    view.total_size = item.total_size;
    visitor(&view, user_data);
}

} // namespace

struct cohavora_attachment_assembler {
    chat::InboundAttachmentAssembler impl;
};

struct cohavora_outbound_attachment_queue {
    chat::OutboundAttachmentQueue impl;
};

struct cohavora_chat_text_dedup {
    chat::InboundTextDeduplicator impl;
};

void cohavora_chat_compute_sha256(
    const uint8_t* data,
    size_t size,
    uint8_t out_digest[32]) {
    GuardVoid([&]() {
        if (!out_digest || (size > 0 && !data)) return;
        const auto digest = chat::ComputeSha256Bytes(data, size);
        std::memcpy(out_digest, digest.data(), digest.size());
    });
}

cohavora_business_status cohavora_chat_format_sha256_hex_lower(
    const uint8_t digest[32],
    char* out_buf,
    size_t out_cap) {
    try {
        if (!digest) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        chat::Sha256Digest d{};
        std::memcpy(d.data(), digest, d.size());
        const auto hex = chat::FormatSha256HexLower(d);
        return WriteStringBuffer(hex, out_buf, out_cap, nullptr);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

uint8_t cohavora_chat_parse_sha256_hex_strict(
    const char* hex,
    uint8_t out_digest[32]) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!hex || !out_digest) return 0u;
        chat::Sha256Digest d{};
        if (!chat::ParseSha256HexStrict(hex, d)) return 0u;
        std::memcpy(out_digest, d.data(), d.size());
        return 1u;
    });
}

cohavora_business_status cohavora_chat_encode_base64(
    const uint8_t* data,
    size_t size,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (size > 0 && !data) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto encoded = chat::EncodeBase64(data, size);
        return WriteStringBuffer(encoded, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_chat_decode_base64_strict(
    const char* input,
    size_t input_len,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (input_len > 0 && !input) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        std::vector<uint8_t> decoded;
        const std::string_view sv = input ? std::string_view(input, input_len) : std::string_view();
        if (!chat::DecodeBase64Strict(sv, decoded)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (out_len) *out_len = decoded.size();
        if (decoded.size() > 0 && (!out_buf || out_cap < decoded.size())) {
            return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
        }
        if (!decoded.empty()) {
            std::memcpy(out_buf, decoded.data(), decoded.size());
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_chat_parse_packet(
    const char* raw_bytes,
    size_t raw_len,
    const char* local_identity,
    cohavora_chat_parsed_packet_visitor_fn visitor,
    void* user_data) {
    try {
        if (!visitor || (raw_len > 0 && !raw_bytes)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string_view raw_sv = raw_bytes ? std::string_view(raw_bytes, raw_len) : std::string_view();
        const auto parsed = chat::ParseChatPacket(raw_sv, SafeStringView(local_identity));
        cohavora_chat_parsed_packet_view view{};
        view.struct_size = sizeof(view);
        view.kind = static_cast<int32_t>(parsed.kind);
        view.is_private = parsed.is_private ? 1 : 0;
        view.to_identity = parsed.to_identity.c_str();
        view.message_id = parsed.message_id.c_str();
        view.text = parsed.text.c_str();
        view.seq = parsed.seq;
        view.transfer_id = parsed.transfer_id.c_str();
        view.media_type = parsed.media_type.c_str();
        view.file_name = parsed.file_name.c_str();
        view.total_size = parsed.total_size;
        view.total_chunks = parsed.total_chunks;
        view.chunk_index = parsed.chunk_index;
        view.chunk_data = parsed.chunk_data.c_str();
        view.resume_version = parsed.resume_version;
        view.file_hash_hex = parsed.file_hash_hex.c_str();
        view.missing_chunks = parsed.missing_chunks.empty() ? nullptr : parsed.missing_chunks.data();
        view.missing_chunk_count = parsed.missing_chunks.size();
        visitor(&view, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_chat_build_text_json(
    const char* message_id,
    const char* text,
    int64_t seq,
    uint8_t is_private,
    const char* to_identity,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        const auto json = chat::BuildChatTextJson(
            SafeStringView(message_id), SafeStringView(text), seq,
            is_private != 0, SafeStringView(to_identity));
        return WriteStringBuffer(json, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_chat_build_recall_json(
    const char* message_id,
    uint8_t is_private,
    const char* to_identity,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        const auto json = chat::BuildChatRecallJson(
            SafeStringView(message_id), is_private != 0, SafeStringView(to_identity));
        return WriteStringBuffer(json, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_chat_build_media_unavailable_json(
    const char* transfer_id,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        const auto json = chat::BuildMediaUnavailableJson(SafeStringView(transfer_id));
        return WriteStringBuffer(json, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_chat_build_media_resume_json(
    const char* transfer_id,
    const int32_t* missing_chunks,
    size_t missing_chunk_count,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (missing_chunk_count > 0 && !missing_chunks) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::vector<int32_t> chunks;
        if (missing_chunk_count > 0) {
            chunks.assign(missing_chunks, missing_chunks + missing_chunk_count);
        }
        const auto json = chat::BuildMediaResumeJson(SafeStringView(transfer_id), chunks);
        return WriteStringBuffer(json, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_chat_build_attachment_cache_filename(
    const char* scope_id,
    const char* raw_file_name,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        const auto name = chat::BuildAttachmentCacheFileName(
            SafeStringView(scope_id), SafeStringView(raw_file_name));
        return WriteStringBuffer(name, out_buf, out_cap, out_len);
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_attachment_assembler* cohavora_attachment_assembler_create(void) {
    return GuardValue<cohavora_attachment_assembler*>(nullptr, []() {
        return new cohavora_attachment_assembler();
    });
}

void cohavora_attachment_assembler_destroy(cohavora_attachment_assembler* assembler) {
    GuardVoid([&]() {
        delete assembler;
    });
}

size_t cohavora_attachment_assembler_active_count(
    const cohavora_attachment_assembler* assembler) {
    return GuardValue<size_t>(0u, [&]() -> size_t {
        return assembler ? assembler->impl.activeCount() : 0u;
    });
}

size_t cohavora_attachment_assembler_terminal_count(
    const cohavora_attachment_assembler* assembler) {
    return GuardValue<size_t>(0u, [&]() -> size_t {
        return assembler ? assembler->impl.terminalCount() : 0u;
    });
}

void cohavora_attachment_assembler_set_defer_completion_commit(
    cohavora_attachment_assembler* assembler,
    uint8_t defer) {
    GuardVoid([&]() {
        if (assembler) assembler->impl.SetDeferCompletionCommit(defer != 0);
    });
}

cohavora_business_status cohavora_attachment_assembler_on_media_packet_raw(
    cohavora_attachment_assembler* assembler,
    uint64_t coordinator_session,
    uint64_t encryption_revision,
    const cohavora_participant_identity_key* sender,
    const char* sender_name,
    const char* local_identity,
    const char* raw_bytes,
    size_t raw_len,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!assembler || !sender || (raw_len > 0 && !raw_bytes)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string_view raw_sv = raw_bytes ? std::string_view(raw_bytes, raw_len) : std::string_view();
        const auto parsed = chat::ParseChatPacket(raw_sv, SafeStringView(local_identity));
        const auto step = assembler->impl.OnMediaPacket(
            coordinator_session,
            encryption_revision,
            ToCppParticipantKey(*sender),
            SafeStringView(sender_name),
            parsed,
            now_ms);
        VisitInboundStep(step, visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_attachment_assembler_on_media_unavailable(
    cohavora_attachment_assembler* assembler,
    uint64_t coordinator_session,
    uint64_t encryption_revision,
    const cohavora_participant_identity_key* sender,
    const char* wire_transfer_id,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!assembler || !sender || !wire_transfer_id) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto step = assembler->impl.OnMediaUnavailable(
            coordinator_session,
            encryption_revision,
            ToCppParticipantKey(*sender),
            SafeStringView(wire_transfer_id),
            now_ms);
        VisitInboundStep(step, visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_attachment_assembler_cancel_transfer(
    cohavora_attachment_assembler* assembler,
    const char* ui_transfer_id,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!assembler || !ui_transfer_id) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto step = assembler->impl.CancelTransfer(SafeStringView(ui_transfer_id), now_ms);
        VisitInboundStep(step, visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_attachment_assembler_cancel_participant_transfers(
    cohavora_attachment_assembler* assembler,
    const cohavora_participant_identity_key* sender,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!assembler || !sender) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto results = assembler->impl.CancelParticipantTransfers(
            ToCppParticipantKey(*sender), now_ms);
        for (const auto& step : results) {
            VisitInboundStep(step, visitor, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_attachment_assembler_on_encryption_changed(
    cohavora_attachment_assembler* assembler,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!assembler) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto results = assembler->impl.OnEncryptionChanged();
        for (const auto& step : results) {
            VisitInboundStep(step, visitor, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_attachment_assembler_clear_all(
    cohavora_attachment_assembler* assembler,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!assembler) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto results = assembler->impl.ClearAll();
        for (const auto& step : results) {
            VisitInboundStep(step, visitor, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_attachment_assembler_restore_participant_transfers(
    cohavora_attachment_assembler* assembler,
    const cohavora_participant_identity_key* old_sender,
    const cohavora_participant_identity_key* new_sender,
    int64_t now_ms,
    cohavora_attachment_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!assembler || !old_sender || !new_sender) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto results = assembler->impl.RestoreParticipantTransfers(
            ToCppParticipantKey(*old_sender), ToCppParticipantKey(*new_sender), now_ms);
        for (const auto& step : results) {
            VisitInboundStep(step, visitor, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_attachment_assembler_commit_completed_transfer(
    cohavora_attachment_assembler* assembler,
    const cohavora_inbound_transfer_key* key,
    int64_t now_ms) {
    GuardVoid([&]() {
        if (!assembler || !key) return;
        assembler->impl.CommitCompletedTransfer(ToCppTransferKey(*key), now_ms);
    });
}

void cohavora_attachment_assembler_reset_completion_queued(
    cohavora_attachment_assembler* assembler,
    const cohavora_inbound_transfer_key* key) {
    GuardVoid([&]() {
        if (!assembler || !key) return;
        assembler->impl.ResetCompletionQueued(ToCppTransferKey(*key));
    });
}

cohavora_business_status cohavora_attachment_assembler_tick_recovery(
    cohavora_attachment_assembler* assembler,
    int64_t now_ms,
    uint8_t force,
    const char* const* peer_identities,
    const char* const* peer_sids,
    size_t peer_count,
    const char* const* valid_sender_identities,
    size_t valid_sender_count,
    cohavora_attachment_is_active_fn is_active_fn,
    void* is_active_user_data,
    cohavora_attachment_step_visitor_fn failure_visitor,
    cohavora_attachment_resume_visitor_fn resume_visitor,
    void* visitor_user_data) {
    try {
        if (!assembler ||
            (peer_count > 0 && (!peer_identities || !peer_sids)) ||
            (valid_sender_count > 0 && !valid_sender_identities)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::map<std::string, std::string> peer_map;
        for (size_t i = 0; i < peer_count; ++i) {
            if (peer_identities[i] && peer_sids[i]) {
                peer_map[peer_identities[i]] = peer_sids[i];
            }
        }
        std::set<std::string> valid_senders;
        for (size_t i = 0; i < valid_sender_count; ++i) {
            if (valid_sender_identities[i]) {
                valid_senders.insert(valid_sender_identities[i]);
            }
        }
        std::function<bool(const chat::InboundTransferKey&, const chat::ParticipantIdentityKey&)> active_pred;
        if (is_active_fn) {
            active_pred = [is_active_fn, is_active_user_data](
                              const chat::InboundTransferKey& k,
                              const chat::ParticipantIdentityKey& s) -> bool {
                const auto ck = ToCTransferKey(k);
                cohavora_participant_identity_key cs{
                    s.native_room_generation, s.incarnation, s.sid.c_str(), s.identity.c_str()};
                return is_active_fn(&ck, &cs, is_active_user_data) != 0;
            };
        }
        const auto tick = assembler->impl.TickRecovery(
            now_ms, force != 0, peer_map, valid_senders, active_pred);
        for (const auto& fail : tick.failures) {
            VisitInboundStep(fail, failure_visitor, visitor_user_data);
        }
        if (resume_visitor) {
            for (const auto& r : tick.resume_requests) {
                cohavora_attachment_resume_view view{};
                view.struct_size = sizeof(view);
                view.key = ToCTransferKey(r.key);
                view.ui_transfer_id = r.ui_transfer_id.c_str();
                view.sender_key = {
                    r.sender_key.native_room_generation,
                    r.sender_key.incarnation,
                    r.sender_key.sid.c_str(),
                    r.sender_key.identity.c_str()};
                view.request_json = r.request_json.c_str();
                view.request_json_len = r.request_json.size();
                resume_visitor(&view, visitor_user_data);
            }
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_attachment_assembler_find_active_key_by_ui_id(
    const cohavora_attachment_assembler* assembler,
    const char* ui_id,
    uint64_t* out_coordinator_session,
    uint64_t* out_native_room_generation,
    uint64_t* out_participant_incarnation,
    uint64_t* out_encryption_revision,
    char* out_wire_transfer_id_buf,
    size_t out_wire_transfer_id_cap) {
    try {
        if (!assembler || !ui_id) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto found = assembler->impl.FindActiveKeyByUiId(SafeStringView(ui_id));
        if (!found) return COHAVORA_BIZ_STATUS_NOT_FOUND;
        if (out_coordinator_session) *out_coordinator_session = found->coordinator_session;
        if (out_native_room_generation) *out_native_room_generation = found->native_room_generation;
        if (out_participant_incarnation) *out_participant_incarnation = found->participant_incarnation;
        if (out_encryption_revision) *out_encryption_revision = found->encryption_revision;
        if (out_wire_transfer_id_buf || out_wire_transfer_id_cap > 0) {
            return WriteStringBuffer(
                found->wire_transfer_id, out_wire_transfer_id_buf, out_wire_transfer_id_cap, nullptr);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_outbound_attachment_queue* cohavora_outbound_queue_create(void) {
    return GuardValue<cohavora_outbound_attachment_queue*>(nullptr, []() {
        return new cohavora_outbound_attachment_queue();
    });
}

void cohavora_outbound_queue_destroy(cohavora_outbound_attachment_queue* queue) {
    GuardVoid([&]() {
        delete queue;
    });
}

uint8_t cohavora_outbound_queue_empty(const cohavora_outbound_attachment_queue* queue) {
    return GuardValue<uint8_t>(1u, [&]() -> uint8_t {
        return (queue && queue->impl.empty()) ? 1u : 0u;
    });
}

size_t cohavora_outbound_queue_pending_count(const cohavora_outbound_attachment_queue* queue) {
    return GuardValue<size_t>(0u, [&]() -> size_t {
        return queue ? queue->impl.pendingCount() : 0u;
    });
}

size_t cohavora_outbound_queue_cache_count(const cohavora_outbound_attachment_queue* queue) {
    return GuardValue<size_t>(0u, [&]() -> size_t {
        return queue ? queue->impl.cacheCount() : 0u;
    });
}

uint8_t cohavora_outbound_queue_has_pending_primary_commit(
    const cohavora_outbound_attachment_queue* queue,
    const char* transfer_id) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!queue || !transfer_id) return 0u;
        return queue->impl.HasPendingPrimaryCommit(SafeStringView(transfer_id)) ? 1u : 0u;
    });
}

void cohavora_outbound_queue_clear_peer_replays(
    cohavora_outbound_attachment_queue* queue,
    const char* recipient_identity) {
    GuardVoid([&]() {
        if (!queue || !recipient_identity) return;
        queue->impl.ClearPeerReplays(SafeStringView(recipient_identity));
    });
}

cohavora_business_status cohavora_outbound_queue_enqueue(
    cohavora_outbound_attachment_queue* queue,
    const char* message_id,
    const char* media_type,
    const char* file_name,
    const uint8_t* data,
    size_t size,
    int64_t seq,
    const char* recipient_identity,
    const char* const* authorized_recipients,
    size_t authorized_count,
    int64_t now_ms,
    cohavora_outbound_enqueue_visitor_fn visitor,
    void* user_data) {
    try {
        if (!queue || (size > 0 && !data) || (authorized_count > 0 && !authorized_recipients)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::set<std::string> auth_set;
        for (size_t i = 0; i < authorized_count; ++i) {
            if (authorized_recipients[i]) auth_set.insert(authorized_recipients[i]);
        }
        const auto res = queue->impl.Enqueue(
            SafeString(message_id),
            SafeString(media_type),
            SafeString(file_name),
            data,
            size,
            seq,
            SafeString(recipient_identity),
            std::move(auth_set),
            now_ms);
        if (visitor) {
            cohavora_outbound_enqueue_view view{};
            view.struct_size = sizeof(view);
            view.accepted = res.accepted ? 1 : 0;
            view.error_code = res.error_code.c_str();
            view.message_id = res.message_id.c_str();
            view.transfer_id = res.transfer_id.c_str();
            view.file_hash_hex = res.file_hash_hex.c_str();
            view.total_chunks = res.total_chunks;
            view.total_size = res.total_size;
            view.seq = res.seq;
            view.start_packet_json = res.start_packet_json.c_str();
            view.start_packet_json_len = res.start_packet_json.size();
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_outbound_queue_poll_next_packet(
    cohavora_outbound_attachment_queue* queue,
    int64_t now_ms,
    uint64_t sctp_buffered_bytes,
    const char* const* active_peers,
    size_t active_peer_count,
    cohavora_outbound_send_step_visitor_fn visitor,
    void* user_data) {
    try {
        if (!queue || (active_peer_count > 0 && !active_peers)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        std::set<std::string> peers;
        for (size_t i = 0; i < active_peer_count; ++i) {
            if (active_peers[i]) peers.insert(active_peers[i]);
        }
        const auto step = queue->impl.PollNextPacket(now_ms, sctp_buffered_bytes, peers);
        if (visitor) {
            std::vector<const char*> dest_ptrs;
            dest_ptrs.reserve(step.destinations.size());
            for (const auto& d : step.destinations) dest_ptrs.push_back(d.c_str());
            cohavora_outbound_send_step_view view{};
            view.struct_size = sizeof(view);
            view.action = static_cast<int32_t>(step.action);
            view.message_id = step.message_id.c_str();
            view.transfer_id = step.transfer_id.c_str();
            view.media_type = step.media_type.c_str();
            view.total_size = step.total_size;
            view.progress = step.progress;
            view.completed = step.completed ? 1 : 0;
            view.destinations = dest_ptrs.empty() ? nullptr : dest_ptrs.data();
            view.destination_count = dest_ptrs.size();
            view.packet_json = step.packet_json.c_str();
            view.packet_json_len = step.packet_json.size();
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_outbound_queue_mark_current_packet_sent(
    cohavora_outbound_attachment_queue* queue,
    int64_t now_ms) {
    GuardVoid([&]() {
        if (!queue) return;
        queue->impl.MarkCurrentPacketSent(now_ms);
    });
}

cohavora_business_status cohavora_outbound_queue_handle_resume_request_raw(
    cohavora_outbound_attachment_queue* queue,
    const char* sender_identity,
    const char* local_identity,
    const char* raw_bytes,
    size_t raw_len,
    int64_t now_ms,
    cohavora_outbound_resume_visitor_fn visitor,
    void* user_data) {
    try {
        if (!queue || !sender_identity || (raw_len > 0 && !raw_bytes)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string_view raw_sv = raw_bytes ? std::string_view(raw_bytes, raw_len) : std::string_view();
        const auto parsed = chat::ParseChatPacket(raw_sv, SafeStringView(local_identity));
        const auto res = queue->impl.HandleResumeRequest(
            SafeStringView(sender_identity), parsed, now_ms);
        if (visitor) {
            cohavora_outbound_resume_view view{};
            view.struct_size = sizeof(view);
            view.queued_replay = res.queued_replay ? 1 : 0;
            view.emit_unavailable = res.emit_unavailable ? 1 : 0;
            view.unavailable_packet_json = res.unavailable_packet_json.c_str();
            view.unavailable_packet_json_len = res.unavailable_packet_json.size();
            view.destination_identity = res.destination_identity.c_str();
            visitor(&view, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

static cohavora_business_status RetireOutbound(
    cohavora_outbound_attachment_queue* queue,
    const char* id,
    bool recall,
    cohavora_outbound_cancelled_visitor_fn visitor,
    void* user_data) {
    try {
        if (!queue || !id) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto item = recall ? queue->impl.RecallByTransferId(SafeStringView(id))
                                 : queue->impl.CancelById(SafeStringView(id));
        if (!item) return COHAVORA_BIZ_STATUS_NOT_FOUND;
        VisitOutboundCancelled(*item, visitor, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

cohavora_business_status cohavora_outbound_queue_cancel_by_id(
    cohavora_outbound_attachment_queue* queue,
    const char* message_or_transfer_id,
    cohavora_outbound_cancelled_visitor_fn visitor,
    void* user_data) {
    return RetireOutbound(queue, message_or_transfer_id, false, visitor, user_data);
}

cohavora_business_status cohavora_outbound_queue_recall_by_transfer_id(
    cohavora_outbound_attachment_queue* queue,
    const char* transfer_id,
    cohavora_outbound_cancelled_visitor_fn visitor,
    void* user_data) {
    return RetireOutbound(queue, transfer_id, true, visitor, user_data);
}

cohavora_business_status cohavora_outbound_queue_clear_all(
    cohavora_outbound_attachment_queue* queue,
    cohavora_outbound_cancelled_visitor_fn visitor,
    void* user_data) {
    try {
        if (!queue) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto items = queue->impl.ClearAll();
        for (const auto& item : items) {
            VisitOutboundCancelled(item, visitor, user_data);
        }
        return COHAVORA_BIZ_STATUS_OK;
    } catch (const std::bad_alloc&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (const std::invalid_argument&) {
        return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
    } catch (const std::exception&) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    } catch (...) {
        return COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
    }
}

void cohavora_outbound_queue_prune_cache(
    cohavora_outbound_attachment_queue* queue,
    int64_t now_ms) {
    GuardVoid([&]() {
        if (!queue) return;
        queue->impl.PruneCache(now_ms);
    });
}

cohavora_chat_text_dedup* cohavora_chat_text_dedup_create(void) {
    return GuardValue<cohavora_chat_text_dedup*>(nullptr, []() {
        return new cohavora_chat_text_dedup();
    });
}

void cohavora_chat_text_dedup_destroy(cohavora_chat_text_dedup* dedup) {
    GuardVoid([&]() {
        delete dedup;
    });
}

void cohavora_chat_text_dedup_clear(cohavora_chat_text_dedup* dedup) {
    GuardVoid([&]() {
        if (dedup) {
            dedup->impl.clearAndShrink();
        }
    });
}

uint8_t cohavora_chat_text_dedup_try_admit(
    cohavora_chat_text_dedup* dedup,
    uint64_t coordinator_session,
    uint64_t native_room_generation,
    uint64_t participant_incarnation,
    uint64_t encryption_revision,
    const char* room_sid,
    const char* sender_identity,
    const char* wire_msg_id,
    int64_t now_ms) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!dedup) return 0u;
        return dedup->impl.tryAdmit(
                   coordinator_session,
                   native_room_generation,
                   participant_incarnation,
                   encryption_revision,
                   SafeStringView(room_sid),
                   SafeStringView(sender_identity),
                   SafeStringView(wire_msg_id),
                   now_ms)
            ? 1u
            : 0u;
    });
}

cohavora_business_status cohavora_chat_format_remote_ui_id(
    const char* sender_identity,
    const char* wire_msg_id,
    int64_t seq,
    uint64_t local_counter,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const auto ui_id = chat::MakeRemoteChatUiId(
            SafeStringView(sender_identity),
            SafeStringView(wire_msg_id),
            seq,
            local_counter);
        return WriteStringBuffer(ui_id, out_buf, out_cap, out_len);
    });
}

uint8_t cohavora_chat_can_remote_recall(
    const char* actor_identity,
    uint8_t entry_is_mine,
    const char* entry_sender_identity) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return chat::CanRemoteRecall(
                   SafeStringView(actor_identity),
                   entry_is_mine != 0,
                   SafeStringView(entry_sender_identity))
            ? 1u
            : 0u;
    });
}
