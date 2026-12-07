// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace cohavora::transcript {

inline constexpr size_t kDefaultMaxEntries = 400;
inline constexpr size_t kHardMaxEntries = 5000;
inline constexpr size_t kMaxSegmentBytes = 4096;
inline constexpr size_t kMaxIngestPayloadBytes = 65536;

struct TranscriptSegment {
    std::string segment_id;
    std::string speaker_identity;
    std::string speaker_name;
    std::string track_sid;
    std::string text;            // Canonical original utterance text (redacted)
    std::string translated_text; // Translated text when present (redacted)
    std::string source_language;
    std::string language;
    int64_t timestamp_ms = 0;    // Preserved initial timestamp
    int64_t end_time_ms = 0;     // Monotonic latest timestamp
    bool is_final = false;
    bool is_local_speaker = false;
    bool is_translated = false;
    bool is_agent_generated = false;

    bool operator==(const TranscriptSegment&) const = default;
};

struct MarkdownExportOptions {
    std::string meeting_title;
    std::string meeting_code;
    int64_t generated_at_ms = 0;
    bool is_ai_generated = false;
    std::string overview;
    std::vector<std::string> highlights;
    std::vector<std::string> decisions;
    struct ActionItem {
        std::string owner;
        std::string task;
    };
    std::vector<ActionItem> action_items;
    std::string default_participant_name = "Participant";
    std::string default_meeting_title = "Meeting";
};

using SpeakerResolver = std::function<std::string(std::string_view speaker_identity)>;

// Bounded, heap-hygienic live caption aggregator (continuous std::vector storage,
// backward dedup by (segment_id, speaker_identity), is_final protection, initial
// timestamp preservation, native translated-text normalization, and log redaction).
class LiveTranscriptAggregator {
public:
    explicit LiveTranscriptAggregator(size_t max_entries = kDefaultMaxEntries);

    bool IngestNativeSegment(std::string_view speaker_identity,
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
                             const SpeakerResolver& resolver = {});

    bool IngestRawPayload(std::string_view participant_identity,
                          std::string_view default_segment_id,
                          std::string_view raw_payload,
                          bool is_local_speaker,
                          int64_t now_ms,
                          const SpeakerResolver& resolver = {});

    void Clear();

    [[nodiscard]] size_t Count() const noexcept { return entries_.size(); }
    [[nodiscard]] size_t MaxEntries() const noexcept { return max_entries_; }
    [[nodiscard]] const std::vector<TranscriptSegment>& Entries() const noexcept { return entries_; }

    [[nodiscard]] std::string ExportMarkdown(const MarkdownExportOptions& opts) const;

private:
    bool UpsertEntry(TranscriptSegment candidate);
    std::string ResolveSpeakerName(std::string_view speaker_identity,
                                   std::string_view explicit_name,
                                   const SpeakerResolver& resolver) const;
    std::string NextAutoSegmentId(std::string_view prefix);

    size_t max_entries_ = kDefaultMaxEntries;
    std::vector<TranscriptSegment> entries_;
    uint64_t auto_seg_seq_ = 0;
};

} // namespace cohavora::transcript
