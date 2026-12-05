// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "../data_track.h"
#include "livekit_models.pb.h"

#include <algorithm>
#include <array>

namespace livekit::data_track {

// Indices are the protocol's well_known enum numbers. SDK enum values are independent.
inline constexpr std::array schema_encodings{
    DataTrackSchemaEncoding::Other, DataTrackSchemaEncoding::Protobuf, DataTrackSchemaEncoding::Flatbuffer,
    DataTrackSchemaEncoding::Ros1Msg, DataTrackSchemaEncoding::Ros2Msg, DataTrackSchemaEncoding::Ros2Idl,
    DataTrackSchemaEncoding::OmgIdl, DataTrackSchemaEncoding::JsonSchema};
inline constexpr std::array frame_encodings{
    DataTrackFrameEncoding::Other, DataTrackFrameEncoding::Ros1, DataTrackFrameEncoding::Cdr,
    DataTrackFrameEncoding::Protobuf, DataTrackFrameEncoding::Flatbuffer, DataTrackFrameEncoding::Cbor,
    DataTrackFrameEncoding::Msgpack, DataTrackFrameEncoding::Json};

template<class Encoding, class Wire, class Table>
void WriteEncoding(const Encoding& encoding, Wire& wire, const Table& table) {
    if (encoding.isCustom()) {
        wire.set_custom(encoding.customIdentifier());
    } else {
        const auto it = std::find(table.begin(), table.end(), encoding.wellKnown());
        wire.set_well_known(static_cast<decltype(wire.well_known())>(it == table.end() ? 0 : it - table.begin()));
    }
}

template<class Encoding, class Wire, class Table>
std::optional<Encoding> ReadEncoding(const Wire& wire, const Table& table) {
    if (wire.has_custom()) {
        auto encoding = Encoding::custom(wire.custom());
        if (encoding.IsValid()) return encoding;
    } else if (wire.has_well_known()) {
        const auto index = static_cast<size_t>(wire.well_known());
        return Encoding(index < table.size() ? table[index] : Encoding::Other);
    }
    return std::nullopt;
}

inline void WriteSchema(const DataTrackSchemaId& id, proto::DataTrackSchemaId& wire) {
    wire.set_name(id.name);
    WriteEncoding(id.encoding, *wire.mutable_encoding(), schema_encodings);
}

template<class Wire>
void WriteMetadata(const std::optional<DataTrackSchemaId>& schema,
                   const std::optional<DataTrackFrameEncoding>& frame, Wire& wire) {
    if (schema) WriteSchema(*schema, *wire.mutable_schema());
    if (frame) WriteEncoding(*frame, *wire.mutable_frame_encoding(), frame_encodings);
}

inline void ReadMetadata(const proto::DataTrackInfo& wire, DataTrackInfo& info) {
    if (wire.has_schema()) {
        if (auto encoding = ReadEncoding<DataTrackSchemaEncoding>(wire.schema().encoding(), schema_encodings)) {
            DataTrackSchemaId id{wire.schema().name(), *encoding};
            if (id.IsValid()) info.schema = std::move(id);
        }
    }
    if (wire.has_frame_encoding()) {
        info.frame_encoding = ReadEncoding<DataTrackFrameEncoding>(wire.frame_encoding(), frame_encodings);
    }
}

} // namespace livekit::data_track
