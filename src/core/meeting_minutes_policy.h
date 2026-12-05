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
            HasCue(folded, {"决定", "确认", "达成一致", "同意", "结论", "定下来",
                            "decided", "agreed", "confirmed", "conclusion"}) &&
            decisions.insert(key).second) {
            result.decisions.push_back(i);
        }
        if (result.tasks.size() < max_tasks &&
            HasCue(folded, {"负责", "跟进", "待办", "需要", "下周", "明天", "安排",
                            "完成", "提交", "修复", "排查", "评审", "对齐", "整理",
                            "todo", "action", "follow up", "will "}) &&
            actions.insert(folded).second) {
            result.tasks.push_back(i);
        }
    }
    return result;
}

} // namespace cohavora::minutes
