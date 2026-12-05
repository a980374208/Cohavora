// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <map>
#include <string>

namespace cohavora::caption {

inline std::map<std::string, std::string> RoomAgentAttributes(
    const std::string& id, const std::string& speaker, const std::string& language,
    const std::string& track, bool final, bool translated,
    const std::string& source, const std::string& source_language) {
    std::map<std::string, std::string> attrs;
    if (!id.empty()) attrs["lk.segment_id"] = id;
    if (!speaker.empty()) attrs["lk.participant_identity"] = speaker;
    if (!language.empty()) attrs["lk.language"] = language;
    if (!track.empty()) attrs["lk.transcribed_track_id"] = track;
    attrs["lk.transcription_final"] = final ? "true" : "false";
    attrs["cohavora.translated"] = translated ? "true" : "false";
    if (translated && !source.empty()) attrs["cohavora.source_text"] = source;
    if (!source_language.empty()) attrs["cohavora.source_language"] = source_language;
    return attrs;
}

} // namespace cohavora::caption
