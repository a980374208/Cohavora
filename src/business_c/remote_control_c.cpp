// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/remote_control/remote_control.h"
#include "src/core/remote_control/share_annotation.h"
#include "src/core/remote_control/usb_hid_keymap.h"

#include <cstring>
#include <memory>
#include <string>

namespace {

using namespace cohavora::business_c;
namespace rc = livekit::remote_control;

bool IsValidKeyEncodingValue(int32_t value) noexcept {
    return value >= static_cast<int32_t>(rc::NativeKeyEncoding::Unavailable) &&
        value <= static_cast<int32_t>(rc::NativeKeyEncoding::UsbHid);
}

rc::Input ToCppInput(const cohavora_rc_input& in) noexcept {
    rc::Input out;
    out.kind = static_cast<rc::InputKind>(in.kind);
    out.x = in.x;
    out.y = in.y;
    out.code = in.code;
    out.down = in.down != 0;
    out.extended = in.extended != 0;
    out.keyEncoding = IsValidKeyEncodingValue(in.key_encoding)
        ? static_cast<rc::NativeKeyEncoding>(in.key_encoding)
        : rc::NativeKeyEncoding::Unavailable;
    return out;
}

void ToCInput(const rc::Input& in, cohavora_rc_input& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = sizeof(out);
    out.kind = static_cast<int32_t>(in.kind);
    out.x = in.x;
    out.y = in.y;
    out.code = in.code;
    out.down = in.down ? 1 : 0;
    out.extended = in.extended ? 1 : 0;
    out.key_encoding = static_cast<uint8_t>(in.keyEncoding);
}

bool BoundedCStrView(const char* buf, size_t max_buf, std::string& out) {
    const void* nul = std::memchr(buf, '\0', max_buf);
    if (!nul) return false;
    out.assign(buf, static_cast<const char*>(nul));
    return true;
}

bool ToCppMessage(const cohavora_rc_message& in, rc::Message& out) {
    if (in.kind < static_cast<int32_t>(rc::Kind::Request) ||
        in.kind > static_cast<int32_t>(rc::Kind::InputState)) {
        return false;
    }
    out.kind = static_cast<rc::Kind>(in.kind);
    if (!BoundedCStrView(in.request, sizeof(in.request), out.request) ||
        !BoundedCStrView(in.grant, sizeof(in.grant), out.grant) ||
        !BoundedCStrView(in.track, sizeof(in.track), out.track) ||
        !BoundedCStrView(in.share, sizeof(in.share), out.share)) {
        return false;
    }
    out.epoch = in.epoch;
    out.sequence = in.sequence;
    out.challenge = in.challenge;
    out.width = in.width;
    out.height = in.height;
    if (!IsValidKeyEncodingValue(in.negotiated_keys) ||
        !IsValidKeyEncodingValue(in.input.key_encoding)) {
        return false;
    }
    out.input = ToCppInput(in.input);
    out.inputEpoch = in.input_epoch;
    out.paused = in.paused != 0;
    out.negotiatedKeys = static_cast<rc::NativeKeyEncoding>(in.negotiated_keys);
    return true;
}

void ToCMessage(const rc::Message& in, cohavora_rc_message& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = sizeof(out);
    out.kind = static_cast<int32_t>(in.kind);
    CopyStringTruncated(out.request, sizeof(out.request), in.request);
    CopyStringTruncated(out.grant, sizeof(out.grant), in.grant);
    CopyStringTruncated(out.track, sizeof(out.track), in.track);
    CopyStringTruncated(out.share, sizeof(out.share), in.share);
    out.epoch = in.epoch;
    out.sequence = in.sequence;
    out.challenge = in.challenge;
    out.width = in.width;
    out.height = in.height;
    ToCInput(in.input, out.input);
    out.input_epoch = in.inputEpoch;
    out.paused = in.paused ? 1 : 0;
    out.negotiated_keys = static_cast<uint8_t>(in.negotiatedKeys);
}

livekit::ScreenBinding ToCppBinding(const cohavora_rc_screen_binding& in) {
    livekit::ScreenBinding out;
    out.source_id = in.source_id;
    out.physical_x = in.physical_x;
    out.physical_y = in.physical_y;
    out.physical_width = in.physical_width;
    out.physical_height = in.physical_height;
    out.source_epoch = in.source_epoch;
    std::string sid;
    if (BoundedCStrView(in.share_session_id, sizeof(in.share_session_id), sid)) {
        out.share_session_id = std::move(sid);
    }
    return out;
}

void ToCBinding(const livekit::ScreenBinding& in, cohavora_rc_screen_binding& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = sizeof(out);
    out.source_id = in.source_id;
    out.physical_x = in.physical_x;
    out.physical_y = in.physical_y;
    out.physical_width = in.physical_width;
    out.physical_height = in.physical_height;
    out.source_epoch = in.source_epoch;
    CopyStringTruncated(out.share_session_id, sizeof(out.share_session_id), in.share_session_id);
}

void ToCProjection(const rc::Projection& in, cohavora_rc_projection& out) noexcept {
    std::memset(&out, 0, sizeof(out));
    out.struct_size = sizeof(out);
    out.state = static_cast<int32_t>(in.state);
    out.reason = static_cast<int32_t>(in.reason);
    CopyStringTruncated(out.peer, sizeof(out.peer), in.peer);
    CopyStringTruncated(out.request, sizeof(out.request), in.request);
    CopyStringTruncated(out.grant, sizeof(out.grant), in.grant);
    CopyStringTruncated(out.track, sizeof(out.track), in.track);
    out.width = in.width;
    out.height = in.height;
    out.input_epoch = in.inputEpoch;
    out.input_paused = in.inputPaused ? 1 : 0;
    out.controller_paused = in.controllerPaused ? 1 : 0;
    out.hosting = in.hosting ? 1 : 0;
    out.capabilities.struct_size = sizeof(out.capabilities);
    out.capabilities.controller_status = static_cast<int32_t>(in.capabilities.controller.status);
    out.capabilities.host_status = static_cast<int32_t>(in.capabilities.host.status);
    out.capabilities.controller_keys = static_cast<int32_t>(in.capabilities.controllerKeys);
}

class CallbackInputBackend final : public rc::InputBackend {
public:
    explicit CallbackInputBackend(const cohavora_rc_runtime_callbacks& cb) : cb_(cb) {}

    bool start(const livekit::ScreenBinding& binding, std::shared_ptr<rc::Lease>) override {
        if (!cb_.input_start) return false;
        cohavora_rc_screen_binding c_binding{};
        ToCBinding(binding, c_binding);
        return cb_.input_start(&c_binding, cb_.user_data) != 0;
    }

    bool submit(const rc::Input& input, uint64_t input_epoch) override {
        if (!cb_.input_submit) return false;
        cohavora_rc_input c_input{};
        ToCInput(input, c_input);
        return cb_.input_submit(&c_input, input_epoch, cb_.user_data) != 0;
    }

    void pause(bool paused) override {
        if (cb_.input_pause) cb_.input_pause(paused ? 1 : 0, cb_.user_data);
    }

    rc::InputStatus status() override {
        rc::InputStatus st;
        if (cb_.input_status) {
            uint64_t epoch = 0;
            uint8_t paused = 1;
            cb_.input_status(&epoch, &paused, cb_.user_data);
            st.epoch = epoch;
            st.paused = paused != 0;
        }
        return st;
    }

    void stop() override {
        if (cb_.input_stop) cb_.input_stop(cb_.user_data);
    }

private:
    cohavora_rc_runtime_callbacks cb_;
};

rc::Runtime::Hooks MakeRuntimeHooks(const cohavora_rc_runtime_callbacks& cb) {
    rc::Runtime::Hooks hooks;
    hooks.send = [cb](std::string_view peer_identity, std::string_view wire) {
        if (!cb.send_wire) return false;
        std::string id(peer_identity);
        return cb.send_wire(
            id.c_str(),
            reinterpret_cast<const uint8_t*>(wire.data()),
            wire.size(),
            cb.user_data) != 0;
    };
    hooks.surface = [cb]() -> std::optional<rc::Surface> {
        if (!cb.query_surface) return std::nullopt;
        cohavora_rc_screen_binding c_binding{};
        c_binding.struct_size = sizeof(c_binding);
        char track_buf[256] = {};
        if (cb.query_surface(&c_binding, track_buf, sizeof(track_buf), cb.user_data) == 0) {
            return std::nullopt;
        }
        rc::Surface s;
        s.track = track_buf;
        s.binding = ToCppBinding(c_binding);
        return s;
    };
    hooks.newId = [cb]() {
        if (!cb.new_id) return std::string{};
        char id_buf[COHAVORA_RC_MAX_STR_BUF] = {};
        cb.new_id(id_buf, sizeof(id_buf), cb.user_data);
        return std::string(id_buf);
    };
    hooks.project = [cb](const rc::Projection& p) {
        if (!cb.on_projection) return;
        cohavora_rc_projection c_proj{};
        ToCProjection(p, c_proj);
        cb.on_projection(&c_proj, cb.user_data);
    };
    hooks.capabilities = [cb]() {
        rc::Capabilities caps;
        if (!cb.query_capabilities) return caps;
        cohavora_rc_capabilities c_caps{};
        c_caps.struct_size = sizeof(c_caps);
        cb.query_capabilities(&c_caps, cb.user_data);
        caps.controller.status = static_cast<rc::CapabilityStatus>(c_caps.controller_status);
        caps.host.status = static_cast<rc::CapabilityStatus>(c_caps.host_status);
        caps.controllerKeys = IsValidKeyEncodingValue(c_caps.controller_keys)
            ? static_cast<rc::NativeKeyEncoding>(c_caps.controller_keys)
            : rc::NativeKeyEncoding::Unavailable;
        return caps;
    };
    if (cb.input_start || cb.input_submit || cb.input_pause || cb.input_status || cb.input_stop) {
        hooks.input = std::make_shared<CallbackInputBackend>(cb);
    }
    return hooks;
}

rc::Runtime::Current MakePeerCurrent(
    const cohavora_rc_runtime_callbacks& cb,
    const rc::Peer& peer) {
    return [cb, peer]() {
        if (!cb.peer_current) return true;
        return cb.peer_current(
            peer.identity.c_str(), peer.generation, peer.incarnation, cb.user_data) != 0;
    };
}

bool IsValidShaperInput(const cohavora_rc_input& in, rc::Input& out) noexcept {
    if (in.kind < static_cast<int32_t>(rc::InputKind::Move) ||
        in.kind > static_cast<int32_t>(rc::InputKind::Key) ||
        !IsValidKeyEncodingValue(in.key_encoding)) {
        return false;
    }
    out = ToCppInput(in);
    if (out.kind == rc::InputKind::Wheel) {
        return !out.down && !out.extended && out.code != 0;
    }
    return out.valid();
}

} // namespace

struct cohavora_rc_input_shaper {
    rc::ControllerInputShaper shaper;
};

struct cohavora_rc_runtime {
    explicit cohavora_rc_runtime(const cohavora_rc_runtime_callbacks& cb)
        : callbacks(cb), runtime(MakeRuntimeHooks(cb)) {}

    cohavora_rc_runtime_callbacks callbacks;
    rc::Runtime runtime;
};

uint64_t cohavora_rc_now_ms(void) {
    return GuardValue<uint64_t>(0u, []() {
        return rc::NowMs();
    });
}

uint8_t cohavora_rc_input_valid(const cohavora_rc_input* input) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!HasValidStructSize(input)) return 0u;
        if (input->kind < static_cast<int32_t>(rc::InputKind::Move) ||
            input->kind > static_cast<int32_t>(rc::InputKind::Key) ||
            !IsValidKeyEncodingValue(input->key_encoding)) {
            return 0u;
        }
        return ToCppInput(*input).valid() ? 1u : 0u;
    });
}

uint8_t cohavora_rc_is_valid_usb_hid_usage(uint16_t hid_usage) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return rc::IsValidUsbHidUsage(hid_usage) ? 1u : 0u;
    });
}

uint16_t cohavora_rc_win_set1_to_usb_hid(uint8_t scan_code, uint8_t extended) {
    return GuardValue<uint16_t>(0u, [&]() -> uint16_t {
        return rc::WinSet1ToUsbHid(scan_code, extended != 0);
    });
}

uint8_t cohavora_rc_usb_hid_to_win_set1(
    uint16_t hid_usage,
    uint8_t* out_scan_code,
    uint8_t* out_extended) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!out_scan_code || !out_extended) {
            return 0u;
        }
        const auto mapped = rc::UsbHidToWinSet1(hid_usage);
        if (!mapped.valid()) {
            *out_scan_code = 0u;
            *out_extended = 0u;
            return 0u;
        }
        *out_scan_code = mapped.scan_code;
        *out_extended = mapped.extended ? 1u : 0u;
        return 1u;
    });
}

uint16_t cohavora_rc_linux_evdev_to_usb_hid(uint32_t evdev_code) {
    return GuardValue<uint16_t>(0u, [&]() -> uint16_t {
        return rc::LinuxEvdevToUsbHid(evdev_code);
    });
}

uint32_t cohavora_rc_usb_hid_to_linux_evdev(uint16_t hid_usage) {
    return GuardValue<uint32_t>(0u, [&]() -> uint32_t {
        return rc::UsbHidToLinuxEvdev(hid_usage);
    });
}

uint16_t cohavora_rc_macos_cgkeycode_to_usb_hid(uint16_t cg_keycode) {
    return GuardValue<uint16_t>(0u, [&]() -> uint16_t {
        return rc::MacCgKeyCodeToUsbHid(cg_keycode);
    });
}

int32_t cohavora_rc_usb_hid_to_macos_cgkeycode(uint16_t hid_usage) {
    return GuardValue<int32_t>(-1, [&]() -> int32_t {
        return rc::UsbHidToMacCgKeyCode(hid_usage);
    });
}

uint8_t cohavora_rc_accepts_grant(const cohavora_rc_message* grant) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!HasValidStructSize(grant)) return 0u;
        rc::Message m;
        if (!ToCppMessage(*grant, m)) return 0u;
        return rc::AcceptsGrant(m) ? 1u : 0u;
    });
}

uint8_t cohavora_rc_matches_granted_surface(
    const cohavora_rc_message* scope,
    const cohavora_rc_message* incoming) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!HasValidStructSize(scope) || !HasValidStructSize(incoming)) return 0u;
        rc::Message s, i;
        if (!ToCppMessage(*scope, s) || !ToCppMessage(*incoming, i)) return 0u;
        return rc::MatchesGrantedSurface(s, i) ? 1u : 0u;
    });
}

int32_t cohavora_rc_classify_input_admission(
    uint64_t expected_focus,
    uint64_t incoming_focus,
    uint64_t previous_epoch,
    uint64_t incoming_epoch) {
    return GuardValue<int32_t>(COHAVORA_RC_ADMISSION_IGNORE, [&]() -> int32_t {
        return static_cast<int32_t>(
            rc::ClassifyInputAdmission(expected_focus, incoming_focus, previous_epoch, incoming_epoch));
    });
}

int32_t cohavora_rc_classify_sequence(uint64_t previous, uint64_t incoming) {
    return GuardValue<int32_t>(COHAVORA_RC_SEQ_IGNORE, [&]() -> int32_t {
        return static_cast<int32_t>(rc::ClassifySequence(previous, incoming));
    });
}

cohavora_business_status cohavora_rc_encode_message(
    const cohavora_rc_message* message,
    uint8_t* out_buf,
    size_t out_cap,
    size_t* out_len) {
    try {
        if (!HasValidStructSize(message)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        rc::Message cpp_msg;
        if (!ToCppMessage(*message, cpp_msg)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const std::string encoded = rc::Encode(cpp_msg);
        if (out_len) *out_len = encoded.size();
        if (!out_buf || out_cap < encoded.size()) {
            return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
        }
        if (!encoded.empty()) {
            std::memcpy(out_buf, encoded.data(), encoded.size());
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

cohavora_business_status cohavora_rc_decode_message(
    const uint8_t* wire,
    size_t wire_len,
    cohavora_rc_message* out_message) {
    try {
        if (!wire || wire_len == 0 || !HasValidStructSize(out_message)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto decoded = rc::Decode(
            std::string_view(reinterpret_cast<const char*>(wire), wire_len));
        if (!decoded) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        ToCMessage(*decoded, *out_message);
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

cohavora_business_status cohavora_rc_normalize_pointer(
    double x,
    double y,
    double left,
    double top,
    double width,
    double height,
    int32_t* out_x,
    int32_t* out_y) {
    try {
        if (!out_x || !out_y) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        const auto pt = rc::NormalizePointer(x, y, left, top, width, height);
        if (!pt) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        *out_x = pt->x;
        *out_y = pt->y;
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

cohavora_business_status cohavora_rc_map_absolute(
    uint16_t x,
    uint16_t y,
    const cohavora_rc_screen_binding* binding,
    int32_t virtual_x,
    int32_t virtual_y,
    int32_t virtual_width,
    int32_t virtual_height,
    int32_t* out_x,
    int32_t* out_y) {
    try {
        if (!HasValidStructSize(binding) || !out_x || !out_y) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto pt = rc::MapAbsolute(
            x, y, ToCppBinding(*binding), virtual_x, virtual_y, virtual_width, virtual_height);
        if (!pt) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        *out_x = pt->x;
        *out_y = pt->y;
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

cohavora_rc_runtime* cohavora_rc_runtime_create(
    const cohavora_rc_runtime_callbacks* callbacks) {
    return GuardValue<cohavora_rc_runtime*>(nullptr, [&]() -> cohavora_rc_runtime* {
        if (!HasValidStructSize(callbacks)) return nullptr;
        return new cohavora_rc_runtime(*callbacks);
    });
}

void cohavora_rc_runtime_destroy(cohavora_rc_runtime* runtime) {
    GuardVoid([&]() {
        delete runtime;
    });
}

int32_t cohavora_rc_runtime_state(const cohavora_rc_runtime* runtime) {
    return GuardValue<int32_t>(COHAVORA_RC_STATE_IDLE, [&]() -> int32_t {
        if (!runtime) return COHAVORA_RC_STATE_IDLE;
        return static_cast<int32_t>(runtime->runtime.state());
    });
}

cohavora_business_status cohavora_rc_runtime_request(
    cohavora_rc_runtime* runtime,
    const cohavora_rc_peer* peer,
    const char* track,
    uint64_t now_ms) {
    try {
        if (!runtime || !peer || IsNullOrEmpty(peer->identity) || IsNullOrEmpty(track)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        rc::Peer p{SafeString(peer->identity), peer->generation, peer->incarnation};
        runtime->runtime.request(
            p, MakePeerCurrent(runtime->callbacks, p), SafeString(track), now_ms);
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

cohavora_business_status cohavora_rc_runtime_consent(
    cohavora_rc_runtime* runtime,
    const char* request_id,
    uint8_t allow,
    uint64_t now_ms) {
    try {
        if (!runtime || !request_id) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        runtime->runtime.consent(SafeStringView(request_id), allow != 0, now_ms);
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

cohavora_business_status cohavora_rc_runtime_activate(
    cohavora_rc_runtime* runtime,
    const char* grant_id,
    uint64_t now_ms) {
    try {
        if (!runtime || !grant_id) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        runtime->runtime.activate(SafeStringView(grant_id), now_ms);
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

cohavora_business_status cohavora_rc_runtime_receive(
    cohavora_rc_runtime* runtime,
    const cohavora_rc_message* message,
    const cohavora_rc_peer* peer,
    uint64_t now_ms) {
    try {
        if (!runtime || !HasValidStructSize(message) || !peer || IsNullOrEmpty(peer->identity)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        rc::Message m;
        if (!ToCppMessage(*message, m)) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        rc::Peer p{SafeString(peer->identity), peer->generation, peer->incarnation};
        runtime->runtime.receive(m, p, MakePeerCurrent(runtime->callbacks, p), now_ms);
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

cohavora_business_status cohavora_rc_runtime_input(
    cohavora_rc_runtime* runtime,
    const cohavora_rc_input* input,
    const char* grant_id,
    uint64_t now_ms,
    uint64_t input_epoch) {
    try {
        if (!runtime || !HasValidStructSize(input) || !grant_id) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        if (input->kind < static_cast<int32_t>(rc::InputKind::Move) ||
            input->kind > static_cast<int32_t>(rc::InputKind::Key)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        runtime->runtime.input(ToCppInput(*input), SafeStringView(grant_id), now_ms, input_epoch);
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

cohavora_business_status cohavora_rc_runtime_pause(
    cohavora_rc_runtime* runtime,
    uint8_t paused,
    const char* grant_id,
    uint64_t now_ms) {
    try {
        if (!runtime || !grant_id) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        runtime->runtime.pause(paused != 0, SafeStringView(grant_id), now_ms);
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

cohavora_business_status cohavora_rc_runtime_tick(
    cohavora_rc_runtime* runtime,
    uint64_t now_ms) {
    try {
        if (!runtime) return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        runtime->runtime.tick(now_ms);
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

cohavora_business_status cohavora_rc_runtime_stop(
    cohavora_rc_runtime* runtime,
    int32_t reason) {
    try {
        if (!runtime || reason < 0 || reason > static_cast<int32_t>(rc::Reason::Busy)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        runtime->runtime.stop(static_cast<rc::Reason>(reason));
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

uint8_t cohavora_annotation_valid_envelope(
    const char* sender,
    const char* owner,
    const char* track,
    uint64_t revision,
    uint8_t in_video) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!sender || !owner || !track) return 0u;
        return cohavora::annotation::validEnvelope(
            sender, owner, track, revision, in_video != 0) ? 1u : 0u;
    });
}

uint8_t cohavora_annotation_should_project(
    const char* selected_owner,
    const char* selected_track,
    const char* owner,
    const char* track,
    uint64_t previous,
    uint64_t revision,
    uint8_t in_video) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!selected_owner || !selected_track || !owner || !track) return 0u;
        return cohavora::annotation::shouldProject(
            selected_owner, selected_track, owner, track, previous, revision, in_video != 0) ? 1u : 0u;
    });
}

cohavora_rc_input_shaper* cohavora_rc_input_shaper_create(void) {
    return GuardValue<cohavora_rc_input_shaper*>(nullptr, []() -> cohavora_rc_input_shaper* {
        return new cohavora_rc_input_shaper();
    });
}

void cohavora_rc_input_shaper_destroy(cohavora_rc_input_shaper* shaper) {
    GuardVoid([&]() {
        delete shaper;
    });
}

void cohavora_rc_input_shaper_reset(cohavora_rc_input_shaper* shaper) {
    GuardVoid([&]() {
        if (shaper) shaper->shaper.reset();
    });
}

cohavora_business_status cohavora_rc_input_shaper_offer(
    cohavora_rc_input_shaper* shaper,
    const cohavora_rc_input* input,
    uint64_t now_ms,
    uint8_t soft_backpressure,
    cohavora_rc_input* out_batch,
    size_t out_cap,
    size_t* out_count) {
    try {
        if (!shaper || !HasValidStructSize(input) || !out_count || (out_cap > 0 && !out_batch)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        rc::Input cpp_input;
        if (!IsValidShaperInput(*input, cpp_input)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        rc::ControllerInputShaper trial = shaper->shaper;
        const auto batch = trial.offer(cpp_input, now_ms, soft_backpressure != 0);
        *out_count = batch.count;
        if (batch.count > 0 && (!out_batch || out_cap < batch.count)) {
            return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
        }
        shaper->shaper = trial;
        for (size_t i = 0; i < batch.count; ++i) {
            ToCInput(batch.items[i], out_batch[i]);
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

cohavora_business_status cohavora_rc_input_shaper_flush(
    cohavora_rc_input_shaper* shaper,
    uint64_t now_ms,
    uint8_t soft_backpressure,
    cohavora_rc_input* out_batch,
    size_t out_cap,
    size_t* out_count) {
    try {
        if (!shaper || !out_count || (out_cap > 0 && !out_batch)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        rc::ControllerInputShaper trial = shaper->shaper;
        const auto batch = trial.flush(now_ms, soft_backpressure != 0);
        *out_count = batch.count;
        if (batch.count > 0 && (!out_batch || out_cap < batch.count)) {
            return COHAVORA_BIZ_STATUS_BUFFER_TOO_SMALL;
        }
        shaper->shaper = trial;
        for (size_t i = 0; i < batch.count; ++i) {
            ToCInput(batch.items[i], out_batch[i]);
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
