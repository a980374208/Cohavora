// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>

namespace livekit {

class DataTrackSchemaEncoding {
public:
    enum WellKnown {
        Protobuf,
        Flatbuffer,
        Ros1Msg,
        Ros2Msg,
        Ros2Idl,
        OmgIdl,
        JsonSchema,
        Other,
    };

    DataTrackSchemaEncoding(WellKnown well_known)
        : is_custom_(false), well_known_(well_known) {}

    static DataTrackSchemaEncoding custom(std::string identifier) {
        DataTrackSchemaEncoding encoding;
        encoding.is_custom_ = true;
        encoding.custom_ = std::move(identifier);
        return encoding;
    }

    bool isCustom() const noexcept { return is_custom_; }
    WellKnown wellKnown() const noexcept { return well_known_; }
    const std::string& customIdentifier() const noexcept { return custom_; }

    bool IsValid() const noexcept {
        return !is_custom_ || (!custom_.empty() && custom_.size() <= 25);
    }

    std::string ToWireString() const {
        if (is_custom_) {
            return "custom:" + custom_;
        }
        switch (well_known_) {
            case Protobuf: return "wk:protobuf";
            case Flatbuffer: return "wk:flatbuffer";
            case Ros1Msg: return "wk:ros1_msg";
            case Ros2Msg: return "wk:ros2_msg";
            case Ros2Idl: return "wk:ros2_idl";
            case OmgIdl: return "wk:omg_idl";
            case JsonSchema: return "wk:json_schema";
            case Other: return "wk:other";
        }
        return "wk:other";
    }

    static std::optional<DataTrackSchemaEncoding> FromWireString(const std::string& wire) {
        constexpr const char kCustomPrefix[] = "custom:";
        constexpr size_t kCustomPrefixLen = sizeof(kCustomPrefix) - 1;
        if (wire.compare(0, kCustomPrefixLen, kCustomPrefix) == 0) {
            auto decoded = custom(wire.substr(kCustomPrefixLen));
            return decoded.IsValid() ? std::optional<DataTrackSchemaEncoding>(std::move(decoded))
                                     : std::nullopt;
        }
        if (wire == "wk:protobuf") return DataTrackSchemaEncoding(Protobuf);
        if (wire == "wk:flatbuffer") return DataTrackSchemaEncoding(Flatbuffer);
        if (wire == "wk:ros1_msg") return DataTrackSchemaEncoding(Ros1Msg);
        if (wire == "wk:ros2_msg") return DataTrackSchemaEncoding(Ros2Msg);
        if (wire == "wk:ros2_idl") return DataTrackSchemaEncoding(Ros2Idl);
        if (wire == "wk:omg_idl") return DataTrackSchemaEncoding(OmgIdl);
        if (wire == "wk:json_schema") return DataTrackSchemaEncoding(JsonSchema);
        if (wire == "wk:other") return DataTrackSchemaEncoding(Other);
        return std::nullopt;
    }

private:
    DataTrackSchemaEncoding() = default;

    bool is_custom_ = false;
    WellKnown well_known_ = Other;
    std::string custom_;
};

inline bool operator==(const DataTrackSchemaEncoding& a, const DataTrackSchemaEncoding& b) {
    if (a.isCustom() || b.isCustom()) {
        return a.isCustom() && b.isCustom() && a.customIdentifier() == b.customIdentifier();
    }
    return a.wellKnown() == b.wellKnown();
}

inline bool operator!=(const DataTrackSchemaEncoding& a, const DataTrackSchemaEncoding& b) {
    return !(a == b);
}

inline bool operator<(const DataTrackSchemaEncoding& a, const DataTrackSchemaEncoding& b) {
    if (a.isCustom() != b.isCustom()) {
        return !a.isCustom() && b.isCustom();
    }
    if (a.isCustom()) {
        return a.customIdentifier() < b.customIdentifier();
    }
    return static_cast<int>(a.wellKnown()) < static_cast<int>(b.wellKnown());
}

class DataTrackFrameEncoding {
public:
    enum WellKnown {
        Ros1,
        Cdr,
        Protobuf,
        Flatbuffer,
        Cbor,
        Msgpack,
        Json,
        Other,
    };

    DataTrackFrameEncoding(WellKnown well_known)
        : is_custom_(false), well_known_(well_known) {}

    static DataTrackFrameEncoding custom(std::string identifier) {
        DataTrackFrameEncoding encoding;
        encoding.is_custom_ = true;
        encoding.custom_ = std::move(identifier);
        return encoding;
    }

    bool isCustom() const noexcept { return is_custom_; }
    WellKnown wellKnown() const noexcept { return well_known_; }
    const std::string& customIdentifier() const noexcept { return custom_; }

    bool IsValid() const noexcept {
        return !is_custom_ || (!custom_.empty() && custom_.size() <= 25);
    }

    std::string ToWireString() const {
        if (is_custom_) {
            return "custom:" + custom_;
        }
        switch (well_known_) {
            case Ros1: return "wk:ros1";
            case Cdr: return "wk:cdr";
            case Protobuf: return "wk:protobuf";
            case Flatbuffer: return "wk:flatbuffer";
            case Cbor: return "wk:cbor";
            case Msgpack: return "wk:msgpack";
            case Json: return "wk:json";
            case Other: return "wk:other";
        }
        return "wk:other";
    }

    static std::optional<DataTrackFrameEncoding> FromWireString(const std::string& wire) {
        constexpr const char kCustomPrefix[] = "custom:";
        constexpr size_t kCustomPrefixLen = sizeof(kCustomPrefix) - 1;
        if (wire.compare(0, kCustomPrefixLen, kCustomPrefix) == 0) {
            auto decoded = custom(wire.substr(kCustomPrefixLen));
            return decoded.IsValid() ? std::optional<DataTrackFrameEncoding>(std::move(decoded))
                                     : std::nullopt;
        }
        if (wire == "wk:ros1") return DataTrackFrameEncoding(Ros1);
        if (wire == "wk:cdr") return DataTrackFrameEncoding(Cdr);
        if (wire == "wk:protobuf") return DataTrackFrameEncoding(Protobuf);
        if (wire == "wk:flatbuffer") return DataTrackFrameEncoding(Flatbuffer);
        if (wire == "wk:cbor") return DataTrackFrameEncoding(Cbor);
        if (wire == "wk:msgpack") return DataTrackFrameEncoding(Msgpack);
        if (wire == "wk:json") return DataTrackFrameEncoding(Json);
        if (wire == "wk:other") return DataTrackFrameEncoding(Other);
        return std::nullopt;
    }

private:
    DataTrackFrameEncoding() = default;

    bool is_custom_ = false;
    WellKnown well_known_ = Other;
    std::string custom_;
};

inline bool operator==(const DataTrackFrameEncoding& a, const DataTrackFrameEncoding& b) {
    if (a.isCustom() || b.isCustom()) {
        return a.isCustom() && b.isCustom() && a.customIdentifier() == b.customIdentifier();
    }
    return a.wellKnown() == b.wellKnown();
}

inline bool operator!=(const DataTrackFrameEncoding& a, const DataTrackFrameEncoding& b) {
    return !(a == b);
}

inline bool operator<(const DataTrackFrameEncoding& a, const DataTrackFrameEncoding& b) {
    if (a.isCustom() != b.isCustom()) {
        return !a.isCustom() && b.isCustom();
    }
    if (a.isCustom()) {
        return a.customIdentifier() < b.customIdentifier();
    }
    return static_cast<int>(a.wellKnown()) < static_cast<int>(b.wellKnown());
}

struct DataTrackSchemaId {
    std::string name;
    DataTrackSchemaEncoding encoding = DataTrackSchemaEncoding::Other;

    bool IsValid() const noexcept {
        return !name.empty() && name.size() <= 256 && encoding.IsValid();
    }
};

inline bool operator==(const DataTrackSchemaId& a, const DataTrackSchemaId& b) {
    return a.name == b.name && a.encoding == b.encoding;
}

inline bool operator!=(const DataTrackSchemaId& a, const DataTrackSchemaId& b) {
    return !(a == b);
}

inline bool operator<(const DataTrackSchemaId& a, const DataTrackSchemaId& b) {
    return std::tie(a.name, a.encoding) < std::tie(b.name, b.encoding);
}

} // namespace livekit
