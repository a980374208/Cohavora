// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/core/transcript/live_transcript_aggregator.h"

#include "src/core/security/safe_log_redactor.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>
#include <ctime>
#include <sstream>
#include <iomanip>

namespace cohavora::transcript {
namespace {

std::string TrimUtf8(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start])) != 0) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1])) != 0) --end;
    return std::string(s.substr(start, end - start));
}

std::string CleanAndClampText(std::string_view raw) {
    if (raw.empty()) return {};
    const std::string redacted = security::RedactLogText(raw);
    const std::string trimmed = TrimUtf8(redacted);
    return security::TruncateUtf8Bytes(trimmed, kMaxSegmentBytes);
}

std::string ReadJsonString(const nlohmann::json& obj, const char* key) {
    if (!obj.is_object() || !obj.contains(key) || !obj[key].is_string()) {
        return {};
    }
    return obj[key].get<std::string>();
}

std::string ReadFirstNonBlank(const nlohmann::json& obj,
                              std::initializer_list<const char*> keys,
                              std::string_view fallback = {}) {
    for (const char* k : keys) {
        const std::string val = TrimUtf8(ReadJsonString(obj, k));
        if (!val.empty()) {
            return val;
        }
    }
    return TrimUtf8(fallback);
}

bool ReadBoolWithFallback(const nlohmann::json& obj,
                          const char* k1,
                          const char* k2,
                          bool fallback) noexcept {
    if (obj.contains(k1) && obj[k1].is_boolean()) return obj[k1].get<bool>();
    if (k2 && obj.contains(k2) && obj[k2].is_boolean()) return obj[k2].get<bool>();
    return fallback;
}

int64_t ReadPositiveInt64(const nlohmann::json& obj, const char* key, int64_t fallback) noexcept {
    if (!obj.contains(key) || !obj[key].is_number()) return fallback;
    if (obj[key].is_number_integer()) {
        const int64_t v = obj[key].get<int64_t>();
        return v > 0 ? v : fallback;
    }
    if (obj[key].is_number_unsigned()) {
        const uint64_t v = obj[key].get<uint64_t>();
        return v > 0 && v <= static_cast<uint64_t>((std::numeric_limits<int64_t>::max)())
                   ? static_cast<int64_t>(v)
                   : fallback;
    }
    return fallback;
}

std::string FormatEpochUtc(int64_t ms, bool full_date) {
    const std::time_t secs = static_cast<std::time_t>(ms > 0 ? (ms / 1000) : 0);
    std::tm tm_val{};
#if defined(_WIN32)
    gmtime_s(&tm_val, &secs);
#else
    gmtime_r(&secs, &tm_val);
#endif
    std::ostringstream oss;
    if (full_date) {
        oss << std::setfill('0')
            << std::setw(4) << (tm_val.tm_year + 1900) << '-'
            << std::setw(2) << (tm_val.tm_mon + 1) << '-'
            << std::setw(2) << tm_val.tm_mday << ' ';
    }
    oss << std::setfill('0')
        << std::setw(2) << tm_val.tm_hour << ':'
        << std::setw(2) << tm_val.tm_min << ':'
        << std::setw(2) << tm_val.tm_sec;
    return oss.str();
}

} // namespace

LiveTranscriptAggregator::LiveTranscriptAggregator(size_t max_entries)
    : max_entries_(std::clamp<size_t>(max_entries, 1u, kHardMaxEntries)) {}

std::string LiveTranscriptAggregator::NextAutoSegmentId(std::string_view prefix) {
    const uint64_t seq = ++auto_seg_seq_;
    std::string id(prefix);
    id.append(std::to_string(seq));
    return id;
}

std::string LiveTranscriptAggregator::ResolveSpeakerName(
    std::string_view speaker_identity,
    std::string_view explicit_name,
    const SpeakerResolver& resolver) const {
    const std::string cleaned_explicit = CleanAndClampText(explicit_name);
    if (!cleaned_explicit.empty()) {
        return cleaned_explicit;
    }
    const std::string trimmed_id = TrimUtf8(speaker_identity);
    if (!trimmed_id.empty()) {
        if (resolver) {
            const std::string resolved = CleanAndClampText(resolver(trimmed_id));
            if (!resolved.empty()) {
                return resolved;
            }
        }
        const std::string redacted_id = CleanAndClampText(trimmed_id);
        if (!redacted_id.empty()) {
            return redacted_id;
        }
    }
    return "Participant";
}

bool LiveTranscriptAggregator::UpsertEntry(TranscriptSegment candidate) {
    candidate.text = CleanAndClampText(candidate.text);
    candidate.translated_text = CleanAndClampText(candidate.translated_text);
    if (candidate.text.empty() && candidate.translated_text.empty()) {
        return false;
    }
    if (candidate.text.empty()) {
        candidate.text = candidate.translated_text;
        candidate.translated_text.clear();
    }
    if (candidate.end_time_ms <= 0) {
        candidate.end_time_ms = candidate.timestamp_ms;
    }
    if (candidate.timestamp_ms <= 0) {
        candidate.timestamp_ms = candidate.end_time_ms;
    }

    size_t existing_idx = entries_.size();
    if (!candidate.segment_id.empty()) {
        for (size_t i = entries_.size(); i-- > 0;) {
            if (entries_[i].segment_id == candidate.segment_id &&
                entries_[i].speaker_identity == candidate.speaker_identity) {
                existing_idx = i;
                break;
            }
        }
    }

    if (existing_idx < entries_.size()) {
        const TranscriptSegment& prev = entries_[existing_idx];
        // Strict is_final guard: finalized segment cannot revert to interim.
        if (prev.is_final && !candidate.is_final) {
            return false;
        }
        // Preserve initial start timestamp and advance monotonic end_time_ms.
        if (prev.timestamp_ms > 0) {
            candidate.timestamp_ms = prev.timestamp_ms;
        }
        candidate.end_time_ms = (std::max)(prev.end_time_ms, candidate.end_time_ms);
        if (candidate.translated_text.empty() && !prev.translated_text.empty()) {
            candidate.translated_text = prev.translated_text;
        }
        if (candidate.source_language.empty() && !prev.source_language.empty()) {
            candidate.source_language = prev.source_language;
        }
        if (candidate.track_sid.empty() && !prev.track_sid.empty()) {
            candidate.track_sid = prev.track_sid;
        }
        candidate.is_translated = candidate.is_translated || !candidate.translated_text.empty();
        candidate.is_agent_generated = candidate.is_agent_generated || prev.is_agent_generated;
        if (prev == candidate) {
            return false;
        }
        entries_[existing_idx] = std::move(candidate);
        return true;
    }

    if (entries_.size() >= max_entries_) {
        const size_t overflow = (entries_.size() - max_entries_) + 1u;
        entries_.erase(entries_.begin(), entries_.begin() + static_cast<ptrdiff_t>(overflow));
    }
    entries_.push_back(std::move(candidate));
    return true;
}

bool LiveTranscriptAggregator::IngestNativeSegment(
    std::string_view speaker_identity,
    std::string_view segment_id,
    std::string_view text,
    std::string_view source_text,
    std::string_view source_language,
    std::string_view language,
    std::string_view track_sid,
    int64_t timestamp_ms,
    int64_t end_time_ms,
    bool is_final,
    bool is_translated,
    bool is_local_speaker,
    bool is_agent_generated,
    const SpeakerResolver& resolver) {
    TranscriptSegment seg;
    seg.speaker_identity = TrimUtf8(speaker_identity);
    seg.segment_id = TrimUtf8(segment_id);
    if (seg.segment_id.empty()) {
        seg.segment_id = NextAutoSegmentId("seg-");
    }
    seg.speaker_name = ResolveSpeakerName(seg.speaker_identity, "", resolver);
    seg.track_sid = TrimUtf8(track_sid);
    seg.source_language = TrimUtf8(source_language);
    seg.language = TrimUtf8(language);
    seg.is_final = is_final;
    seg.is_local_speaker = is_local_speaker;
    seg.is_agent_generated = is_agent_generated;
    seg.timestamp_ms = timestamp_ms;
    seg.end_time_ms = end_time_ms > 0 ? end_time_ms : timestamp_ms;

    const std::string trimmed_source = TrimUtf8(source_text);
    const std::string trimmed_text = TrimUtf8(text);
    if (is_translated) {
        seg.text = !trimmed_source.empty() ? trimmed_source : trimmed_text;
        if (!trimmed_source.empty() && trimmed_source != trimmed_text) {
            seg.translated_text = trimmed_text;
        }
        seg.is_translated = !seg.translated_text.empty() || is_translated;
    } else {
        seg.text = trimmed_text;
        if (!trimmed_source.empty() && trimmed_source != trimmed_text) {
            // Preserve non-translated sourceText only as original text if distinct
            seg.translated_text.clear();
        }
        seg.is_translated = false;
    }
    return UpsertEntry(std::move(seg));
}

bool LiveTranscriptAggregator::IngestRawPayload(
    std::string_view participant_identity,
    std::string_view default_segment_id,
    std::string_view raw_payload,
    bool is_local_speaker,
    int64_t now_ms,
    const SpeakerResolver& resolver) {
    if (raw_payload.size() > kMaxIngestPayloadBytes) {
        return false;
    }
    const std::string trimmed = TrimUtf8(raw_payload);
    if (trimmed.empty()) {
        return false;
    }

    auto ingest_single_obj = [&](const nlohmann::json& obj,
                                 std::string_view fallback_speaker_id,
                                 std::string_view fallback_speaker_name) -> bool {
        if (!obj.is_object()) return false;
        TranscriptSegment seg;
        seg.text = ReadFirstNonBlank(obj, {"text", "transcript"});
        seg.translated_text = ReadFirstNonBlank(obj, {"translatedText", "translation", "translated_text"});
        seg.speaker_identity = ReadFirstNonBlank(
            obj, {"speakerIdentity", "transcribedParticipantIdentity", "participant"}, fallback_speaker_id);
        const std::string explicit_name = ReadFirstNonBlank(
            obj, {"speakerName", "speaker"}, fallback_speaker_name);
        seg.speaker_name = ResolveSpeakerName(seg.speaker_identity, explicit_name, resolver);
        seg.segment_id = ReadFirstNonBlank(obj, {"segmentId", "id"}, default_segment_id);
        if (seg.segment_id.empty()) {
            seg.segment_id = NextAutoSegmentId("seg-");
        }
        seg.track_sid = TrimUtf8(ReadJsonString(obj, "trackSid"));
        seg.source_language = TrimUtf8(ReadJsonString(obj, "sourceLanguage"));
        seg.language = TrimUtf8(ReadJsonString(obj, "language"));
        seg.is_final = ReadBoolWithFallback(obj, "isFinal", "final", true);
        seg.is_local_speaker = ReadBoolWithFallback(obj, "isLocalSpeaker", nullptr, is_local_speaker);
        seg.is_translated = !seg.translated_text.empty() ||
                            ReadBoolWithFallback(obj, "isTranslated", nullptr, false);
        seg.is_agent_generated = ReadBoolWithFallback(obj, "isAgentGenerated", nullptr, false);
        seg.timestamp_ms = ReadPositiveInt64(obj, "timestampMs", now_ms);
        seg.end_time_ms = ReadPositiveInt64(obj, "endTimeMs", seg.timestamp_ms);
        return UpsertEntry(std::move(seg));
    };

    auto ingest_json_obj = [&](const nlohmann::json& obj) -> bool {
        if (!obj.is_object()) return false;
        if (obj.contains("segments") && obj["segments"].is_array() && !obj["segments"].empty()) {
            const std::string outer_speaker = ReadFirstNonBlank(
                obj, {"transcribedParticipantIdentity", "speakerIdentity", "participant"}, participant_identity);
            const std::string outer_name = ReadFirstNonBlank(obj, {"speakerName", "speaker"});
            bool changed = false;
            for (const auto& item : obj["segments"]) {
                if (ingest_single_obj(item, outer_speaker, outer_name)) {
                    changed = true;
                }
            }
            return changed;
        }
        return ingest_single_obj(obj, participant_identity, "");
    };

    if (trimmed.front() == '{') {
        auto parsed = nlohmann::json::parse(trimmed, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_object()) {
            return ingest_json_obj(parsed);
        }
    } else if (trimmed.front() == '[') {
        auto parsed = nlohmann::json::parse(trimmed, nullptr, false);
        if (!parsed.is_discarded() && parsed.is_array()) {
            bool changed = false;
            for (const auto& item : parsed) {
                if (ingest_json_obj(item)) {
                    changed = true;
                }
            }
            return changed;
        }
    }

    // Plain UTF-8 fallback
    TranscriptSegment seg;
    seg.segment_id = TrimUtf8(default_segment_id);
    if (seg.segment_id.empty()) {
        seg.segment_id = NextAutoSegmentId("seg-");
    }
    seg.speaker_identity = TrimUtf8(participant_identity);
    seg.speaker_name = ResolveSpeakerName(seg.speaker_identity, "", resolver);
    seg.text = trimmed;
    seg.is_final = true;
    seg.is_local_speaker = is_local_speaker;
    seg.timestamp_ms = now_ms;
    seg.end_time_ms = now_ms;
    return UpsertEntry(std::move(seg));
}

void LiveTranscriptAggregator::Clear() {
    std::vector<TranscriptSegment>{}.swap(entries_);
    auto_seg_seq_ = 0;
}

std::string LiveTranscriptAggregator::ExportMarkdown(const MarkdownExportOptions& opts) const {
    const std::string raw_title = opts.meeting_title.empty()
                                      ? opts.default_meeting_title
                                      : opts.meeting_title;
    const std::string safe_title = security::RedactLogText(raw_title);
    const std::string safe_code = opts.meeting_code.empty()
                                      ? "-"
                                      : security::RedactLogText(opts.meeting_code);

    std::ostringstream sb;
    sb << "# " << safe_title << "\n\n";
    sb << "- Meeting Code: " << safe_code << "\n";
    sb << "- Exported At (UTC): " << FormatEpochUtc(opts.generated_at_ms, true) << "\n";
    sb << "- Source: " << (opts.is_ai_generated ? "AI Generated" : "Local Transcripts") << "\n\n";

    if (!opts.overview.empty()) {
        sb << "## Overview\n" << security::RedactLogText(opts.overview) << "\n\n";
    }
    sb << "## Highlights\n";
    if (opts.highlights.empty()) {
        sb << "- (none)\n";
    } else {
        for (const auto& h : opts.highlights) {
            sb << "- " << security::RedactLogText(h) << "\n";
        }
    }
    sb << "\n";

    if (!opts.decisions.empty()) {
        sb << "## Decisions\n";
        for (const auto& d : opts.decisions) {
            sb << "- " << security::RedactLogText(d) << "\n";
        }
        sb << "\n";
    }

    sb << "## Action Items\n";
    if (opts.action_items.empty()) {
        sb << "- (none)\n";
    } else {
        for (const auto& a : opts.action_items) {
            sb << "- [" << security::RedactLogText(a.owner.empty() ? opts.default_participant_name : a.owner)
               << "] " << security::RedactLogText(a.task) << "\n";
        }
    }
    sb << "\n";

    if (!entries_.empty()) {
        sb << "## Transcript (" << entries_.size() << ")\n";
        for (const auto& e : entries_) {
            const int64_t ts = e.timestamp_ms > 0 ? e.timestamp_ms : opts.generated_at_ms;
            sb << "- [" << FormatEpochUtc(ts, false) << "] **"
               << security::RedactLogText(e.speaker_name.empty() ? opts.default_participant_name : e.speaker_name)
               << "**: " << security::RedactLogText(e.text);
            if (!e.translated_text.empty()) {
                sb << " (" << security::RedactLogText(e.translated_text) << ")";
            }
            sb << "\n";
        }
    }
    return sb.str();
}

} // namespace cohavora::transcript
