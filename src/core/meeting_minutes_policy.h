// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <algorithm>
#include <cstddef>
#include <initializer_list>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cohavora::minutes {

struct Line {
    std::string speaker;
    std::string text;
    bool final_caption;
    bool is_caption;
};

struct Selection {
    std::vector<std::size_t> highlights;
    std::vector<std::size_t> decisions;
    std::vector<std::size_t> tasks;
};

inline std::string AsciiLower(std::string text) {
    for (char &ch : text) {
        if (ch >= 'A' && ch <= 'Z') ch += 'a' - 'A';
    }
    return text;
}

inline bool HasCue(std::string_view text, std::initializer_list<std::string_view> cues) {
    return std::any_of(cues.begin(), cues.end(), [text](auto cue) { return text.find(cue) != text.npos; });
}

inline Selection Extract(const std::vector<Line>& lines, std::size_t max_highlights = 10,
                         std::size_t max_tasks = 10) {
    Selection result;
    std::set<std::pair<std::string, std::string>> points;
    std::set<std::pair<std::string, std::string>> decisions;
    std::set<std::string> actions;
    const bool have_final = std::any_of(lines.begin(), lines.end(), [](const Line& line) {
        return line.is_caption && line.final_caption && !line.text.empty();
    });
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const auto& line = lines[i];
        if (line.text.empty() || (have_final && line.is_caption && !line.final_caption)) continue;
        const auto folded = AsciiLower(line.text);
        auto key = std::make_pair(line.speaker, folded);
        if (result.highlights.size() < max_highlights && points.insert(key).second) {
            result.highlights.push_back(i);
        }
        if (result.decisions.size() < 8 &&
            HasCue(folded, {
                // English decision cues
                "decided", "agreed", "confirmed", "conclusion",
                // Chinese UTF-8 decision cues: decide, confirm, reach consensus, agree, conclusion, finalize
                "\xE5\x86\xB3\xE5\xAE\x9A", "\xE7\xA1\xAE\xE8\xAE\xA4",
                "\xE8\xBE\xBE\xE6\x88\x90\xE4\xB8\x80\xE8\x87\xB4", "\xE5\x90\x8C\xE6\x84\x8F",
                "\xE7\xBB\x93\xE8\xAE\xBA", "\xE5\xAE\x9A\xE4\xB8\x8B\xE6\x9D\xA5"
            }) &&
            decisions.insert(key).second) {
            result.decisions.push_back(i);
        }
        if (result.tasks.size() < max_tasks &&
            HasCue(folded, {
                // English task cues
                "todo", "action", "follow up", "will ",
                // Chinese UTF-8 task cues: responsible, follow up, todo, need, next week, tomorrow, arrange, complete, submit, fix, investigate, review, align, organize
                "\xE8\xB4\x9F\xE8\xB4\xA3", "\xE8\xB7\x9F\xE8\xBF\x9B",
                "\xE5\xBE\x85\xE5\x8A\x9E", "\xE9\x9C\x80\xE8\xA6\x81",
                "\xE4\xB8\x8B\xE5\x91\xA8", "\xE6\x98\x8E\xE5\xA4\xA9",
                "\xE5\xAE\x89\xE6\x8E\x92", "\xE5\xAE\x8C\xE6\x88\x90",
                "\xE6\x8F\x90\xE4\xBA\xA4", "\xE4\xBF\xAE\xE5\xA4\x8D",
                "\xE6\x8E\x92\xE6\x9F\xA5", "\xE8\xAF\x84\xE5\xAE\xA1",
                "\xE5\xAF\xB9\xE9\xBD\x90", "\xE6\x95\xB4\xE7\x90\x86"
            }) &&
            actions.insert(folded).second) {
            result.tasks.push_back(i);
        }
    }
    return result;
}

} // namespace cohavora::minutes
