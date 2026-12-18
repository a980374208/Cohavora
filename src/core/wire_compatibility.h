// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <nlohmann/json.hpp>
#include <cstdint>
#include <limits>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace cohavora::wire {

using Json = nlohmann::json;
enum class Compatibility { Supported, Unsupported };

// Reject ambiguous constraints before the DOM can silently keep the last key.
inline Json ParseEnvelope(std::string_view bytes, int max_depth = 64) {
    std::vector<std::set<std::string>> keys;
    bool valid = true;
    auto check = [&](int depth, Json::parse_event_t event, Json& value) {
        if (depth > max_depth) {
            valid = false;
            return false;
        }
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        if (event == Json::parse_event_t::key && !keys.empty() &&
            !keys.back().insert(value.get_ref<const std::string&>()).second) valid = false;
        if (event == Json::parse_event_t::object_end && !keys.empty()) keys.pop_back();
        return true;
    };
    auto doc = Json::parse(bytes, check, false);
    return valid ? std::move(doc) : Json(nullptr);
}

// D3. Keep current writers compact: v/rpcVersion denotes major, omitted minor
// means zero and omitted capability lists are empty. No extensions are required
// by the baseline. Only identified sessions and unversioned replies inherit it.
inline Compatibility Negotiate(const Json& obj, int major, const char* version = "v",
                               bool inherited = false) {
    constexpr auto reject = Compatibility::Unsupported;
    if (!obj.is_object()) return reject;
    if (!inherited && !obj.contains(version) && !obj.contains("major")) return reject;
    for (const char* key : {version, "major"}) {
        const auto it = obj.find(key);
        if (it != obj.end() && (!it->is_number_integer() || *it != major)) return reject;
    }
    if (const auto it = obj.find("minor"); it != obj.end()) {
        if (!it->is_number_integer() ||
            it->get<std::uint64_t>() > (std::numeric_limits<std::uint32_t>::max)()) return reject;
    }
    if (const auto it = obj.find("capabilities"); it != obj.end()) {
        if (!it->is_array()) return reject;
        for (const auto& name : *it) {
            if (!name.is_string() || name.get_ref<const std::string&>().empty()) return reject;
        }
    }
    // No optional extension is implemented yet. Advertising one never enables it.
    const auto required = obj.find("requiredCapabilities");
    if (required != obj.end() && (!required->is_array() || !required->empty())) return reject;
    return Compatibility::Supported;
}

} // namespace cohavora::wire
