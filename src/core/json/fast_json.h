// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#if defined(COHAVORA_HAS_YYJSON)
#include <yyjson.h>
#endif

namespace cohavora::json {

#if defined(COHAVORA_HAS_YYJSON)

struct DocDeleter {
    void operator()(yyjson_doc* doc) const noexcept {
        if (doc) yyjson_doc_free(doc);
    }
};

struct MutDocDeleter {
    void operator()(yyjson_mut_doc* doc) const noexcept {
        if (doc) yyjson_mut_doc_free(doc);
    }
};

using DocPtr = std::unique_ptr<yyjson_doc, DocDeleter>;
using MutDocPtr = std::unique_ptr<yyjson_mut_doc, MutDocDeleter>;

inline DocPtr ParseReadOnly(std::string_view input, yyjson_read_flag flg = YYJSON_READ_NOFLAG) noexcept {
    if (input.empty()) return {};
    return DocPtr(yyjson_read(input.data(), input.size(), flg));
}

inline MutDocPtr NewMutDoc() noexcept {
    return MutDocPtr(yyjson_mut_doc_new(nullptr));
}

inline std::optional<std::string> WriteMutDoc(yyjson_mut_doc* doc, yyjson_write_flag flg = YYJSON_WRITE_NOFLAG) {
    if (!doc) return std::nullopt;
    size_t len = 0;
    char* raw = yyjson_mut_write(doc, flg, &len);
    if (!raw) return std::nullopt;
    std::string out(raw, len);
    std::free(raw);
    return out;
}

inline std::optional<std::string> WriteVal(yyjson_val* val, yyjson_write_flag flg = YYJSON_WRITE_NOFLAG) {
    if (!val) return std::nullopt;
    size_t len = 0;
    char* raw = yyjson_val_write(val, flg, &len);
    if (!raw) return std::nullopt;
    std::string out(raw, len);
    std::free(raw);
    return out;
}

inline std::optional<std::string_view> GetStringView(yyjson_val* obj, const char* key) noexcept {
    yyjson_val* v = obj ? yyjson_obj_get(obj, key) : nullptr;
    if (!v || !yyjson_is_str(v)) return std::nullopt;
    return std::string_view(yyjson_get_str(v), yyjson_get_len(v));
}

inline std::optional<double> GetNumber(yyjson_val* obj, const char* key) noexcept {
    yyjson_val* v = obj ? yyjson_obj_get(obj, key) : nullptr;
    if (!v || !yyjson_is_num(v)) return std::nullopt;
    return yyjson_get_num(v);
}

inline std::optional<int64_t> GetStrictInt(yyjson_val* obj, const char* key) noexcept {
    yyjson_val* v = obj ? yyjson_obj_get(obj, key) : nullptr;
    if (!v || !yyjson_is_int(v)) return std::nullopt;
    if (yyjson_is_uint(v)) {
        const uint64_t u = yyjson_get_uint(v);
        if (u > static_cast<uint64_t>(INT64_MAX)) return std::nullopt;
        return static_cast<int64_t>(u);
    }
    return yyjson_get_sint(v);
}

#endif

} // namespace cohavora::json
