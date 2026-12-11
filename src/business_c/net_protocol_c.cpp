// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "business_c_common.h"

#include "src/core/net_protocol/openmeeting_protocol.h"
#include "src/core/net_protocol/service_endpoint_policy.h"
#include "src/core/net_protocol/user_event_stream_protocol.h"
#include "src/core/security/safe_log_redactor.h"

#include <cstring>
#include <memory>
#include <mutex>
#include <new>
#include <string>
#include <vector>

namespace {
using namespace cohavora::business_c;
using namespace cohavora::net_protocol;
} // namespace

struct cohavora_om_http_session {
    std::mutex mutex;
    OpenMeetingHttpSessionEngine engine;

    explicit cohavora_om_http_session(HttpTransportHooks hooks)
        : engine(std::move(hooks)) {}
};

struct cohavora_user_event_stream {
    std::mutex mutex;
    UserEventStreamEngine engine;

    explicit cohavora_user_event_stream(WsTransportHooks hooks)
        : engine(std::move(hooks)) {}
};

cohavora_business_status cohavora_endpoint_evaluate(
    const char* raw_url,
    uint8_t debug_http_enabled,
    int32_t* out_status,
    char* out_canonical,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const auto res = EvaluateServiceEndpoint(
            SafeStringView(raw_url), debug_http_enabled != 0);
        if (out_status) {
            *out_status = static_cast<int32_t>(res.status);
        }
        return WriteStringBuffer(res.canonical_url, out_canonical, out_cap, out_len);
    });
}

uint8_t cohavora_endpoint_is_same_origin(
    const char* base_url,
    const char* target_url) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        if (!base_url || !target_url) return 0u;
        return IsSameOrigin(SafeStringView(base_url), SafeStringView(target_url)) ? 1u : 0u;
    });
}

cohavora_business_status cohavora_endpoint_build_ws_url(
    const char* base_url,
    int64_t since_seq,
    char* out_url,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (IsNullOrEmpty(base_url)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string ws_url = BuildUserEventsWebSocketUrl(SafeStringView(base_url), since_seq);
        if (ws_url.empty()) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        return WriteStringBuffer(ws_url, out_url, out_cap, out_len);
    });
}

cohavora_business_status cohavora_redact_url(
    const char* raw_url,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        const std::string redacted = cohavora::security::RedactUrl(SafeStringView(raw_url));
        return WriteStringBuffer(redacted, out_buf, out_cap, out_len);
    });
}

cohavora_business_status cohavora_redact_log_text(
    const char* raw_text,
    size_t raw_len,
    char* out_buf,
    size_t out_cap,
    size_t* out_len) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!raw_text && raw_len > 0) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const std::string_view sv = raw_text ? std::string_view(raw_text, raw_len) : std::string_view();
        const std::string redacted = cohavora::security::RedactLogText(sv);
        return WriteStringBuffer(redacted, out_buf, out_cap, out_len);
    });
}

int32_t cohavora_account_validate_credentials(
    const char* account,
    const char* password) {
    return GuardValue<int32_t>(
        static_cast<int32_t>(CredentialValidationError::AccountLength),
        [&]() -> int32_t {
            return static_cast<int32_t>(
                ValidateAccountCredentials(SafeStringView(account), SafeStringView(password)));
        });
}

int32_t cohavora_account_validate_password_update(
    const char* current_password,
    const char* new_password,
    const char* confirm_password) {
    return GuardValue<int32_t>(
        static_cast<int32_t>(PasswordUpdateValidationError::CurrentPasswordRequired),
        [&]() -> int32_t {
            return static_cast<int32_t>(ValidatePasswordUpdate(
                SafeStringView(current_password),
                SafeStringView(new_password),
                SafeStringView(confirm_password)));
        });
}

int32_t cohavora_om_classify_error(
    int32_t failure_layer,
    int32_t client_code,
    int32_t business_code,
    const char* raw_message,
    uint8_t force_token_expired) {
    return GuardValue<int32_t>(
        static_cast<int32_t>(BusinessErrorKey::Unknown),
        [&]() -> int32_t {
            if (failure_layer < static_cast<int32_t>(HttpFailureLayer::None) ||
                failure_layer > static_cast<int32_t>(HttpFailureLayer::Parse)) {
                return static_cast<int32_t>(BusinessErrorKey::Unknown);
            }
            return static_cast<int32_t>(ClassifyOpenMeetingError(
                static_cast<HttpFailureLayer>(failure_layer),
                client_code,
                business_code,
                SafeStringView(raw_message),
                force_token_expired != 0));
        });
}

uint8_t cohavora_om_route_is_valid(const char* route_path) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        return FindHttpRouteSpec(SafeStringView(route_path)).has_value() ? 1u : 0u;
    });
}

uint8_t cohavora_om_route_requires_auth(const char* route_path) {
    return GuardValue<uint8_t>(0u, [&]() -> uint8_t {
        const auto spec = FindHttpRouteSpec(SafeStringView(route_path));
        return (spec && spec->requires_auth) ? 1u : 0u;
    });
}

cohavora_business_status cohavora_om_parse_envelope(
    int32_t http_status,
    const uint8_t* body,
    size_t body_len,
    int32_t transport_error,
    cohavora_om_envelope_fn visitor,
    void* user_data) {
    return GuardStatus([&]() -> cohavora_business_status {
        if (!visitor || (!body && body_len > 0) ||
            transport_error < static_cast<int32_t>(HttpTransportErrorKind::None) ||
            transport_error > static_cast<int32_t>(HttpTransportErrorKind::Cancelled)) {
            return COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        }
        const auto env = ParseOpenMeetingEnvelope(
            http_status, body, body_len, static_cast<HttpTransportErrorKind>(transport_error));
        cohavora_om_envelope_view view{};
        view.struct_size = sizeof(view);
        view.ok = env.ok ? 1u : 0u;
        view.failure_layer = static_cast<int32_t>(env.failure_layer);
        view.client_code = env.client_code;
        view.business_code = env.business_code;
        view.http_status = env.http_status;
        view.error_key = static_cast<int32_t>(env.error_key);
        view.credential_rejection = static_cast<int32_t>(env.credential_rejection);
        view.error_message = env.error_message.c_str();
        view.data_json = env.data_json.c_str();
        visitor(&view, user_data);
        return COHAVORA_BIZ_STATUS_OK;
    });
}

cohavora_om_http_session* cohavora_om_http_session_create(
    const cohavora_http_transport_callbacks* callbacks) {
    if (callbacks && !HasValidStructSize(callbacks)) {
        return nullptr;
    }
    try {
        HttpTransportHooks hooks;
        if (callbacks) {
            void* ud = callbacks->user_data;
            if (callbacks->send_http_post) {
                auto fn = callbacks->send_http_post;
                hooks.send_http_post = [fn, ud](const HttpDispatchRequest& req) {
                    std::vector<cohavora_http_header_pair> hdrs;
                    hdrs.reserve(req.headers.size());
                    for (const auto& h : req.headers) {
                        hdrs.push_back({h.name.c_str(), h.value.c_str()});
                    }
                    cohavora_http_dispatch_view view{};
                    view.struct_size = sizeof(view);
                    view.request_id = req.request_id;
                    view.timeout_ms = req.timeout_ms;
                    view.detached = req.detached ? 1u : 0u;
                    view.url = req.url.c_str();
                    view.route_path = req.route_path.c_str();
                    view.body_json = req.body_json.c_str();
                    view.operation_id = req.operation_id.c_str();
                    view.headers = hdrs.empty() ? nullptr : hdrs.data();
                    view.header_count = hdrs.size();
                    view.max_response_bytes = req.max_response_bytes;
                    fn(&view, ud);
                };
            }
            if (callbacks->evict_idle_connections) {
                auto fn = callbacks->evict_idle_connections;
                hooks.evict_idle_connections = [fn, ud]() { fn(ud); };
            }
            if (callbacks->schedule_timer) {
                auto fn = callbacks->schedule_timer;
                hooks.schedule_timer = [fn, ud](uint64_t tid, int32_t delay_ms) {
                    fn(tid, delay_ms, ud);
                };
            }
            if (callbacks->cancel_timer) {
                auto fn = callbacks->cancel_timer;
                hooks.cancel_timer = [fn, ud](uint64_t tid) { fn(tid, ud); };
            }
            if (callbacks->now_ms) {
                auto fn = callbacks->now_ms;
                hooks.now_ms = [fn, ud]() { return fn(ud); };
            }
            if (callbacks->on_credential_rejected) {
                auto fn = callbacks->on_credential_rejected;
                hooks.on_credential_rejected =
                    [fn, ud](uint64_t auth_rev, cohavora::auth::CredentialRejection rej) {
                        fn(auth_rev, static_cast<int32_t>(rej), ud);
                    };
            }
        }
        return new cohavora_om_http_session(std::move(hooks));
    } catch (const std::bad_alloc&) {
        return nullptr;
    } catch (const std::exception&) {
        return nullptr;
    } catch (...) {
        return nullptr;
    }
}

void cohavora_om_http_session_destroy(cohavora_om_http_session* session) {
    GuardVoid([&]() {
        delete session;
    });
}

void cohavora_om_http_session_set_debug_http(
    cohavora_om_http_session* session,
    uint8_t enabled) {
    GuardVoid([&]() {
        if (!session) return;
        std::lock_guard<std::mutex> lock(session->mutex);
        session->engine.SetDebugHttpEnabled(enabled != 0);
    });
}

int32_t cohavora_om_http_session_set_base_url(
    cohavora_om_http_session* session,
    const char* url) {
    return GuardValue<int32_t>(COHAVORA_ENDPOINT_UNCONFIGURED, [&]() -> int32_t {
        if (!session) return COHAVORA_ENDPOINT_UNCONFIGURED;
        std::lock_guard<std::mutex> lock(session->mutex);
        return static_cast<int32_t>(session->engine.SetBaseUrl(SafeStringView(url)).status);
    });
}

int32_t cohavora_om_http_session_set_registration_base_url(
    cohavora_om_http_session* session,
    const char* url) {
    return GuardValue<int32_t>(COHAVORA_ENDPOINT_UNCONFIGURED, [&]() -> int32_t {
        if (!session) return COHAVORA_ENDPOINT_UNCONFIGURED;
        std::lock_guard<std::mutex> lock(session->mutex);
        return static_cast<int32_t>(
            session->engine.SetRegistrationBaseUrl(SafeStringView(url)).status);
    });
}

void cohavora_om_http_session_set_credentials(
    cohavora_om_http_session* session,
    const char* token,
    const char* user_id) {
    GuardVoid([&]() {
        if (!session) return;
        std::lock_guard<std::mutex> lock(session->mutex);
        session->engine.SetSessionCredentials(SafeStringView(token), SafeStringView(user_id));
    });
}

uint64_t cohavora_om_http_session_begin_login(cohavora_om_http_session* session) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        if (!session) return 0u;
        std::lock_guard<std::mutex> lock(session->mutex);
        return session->engine.BeginLoginTransition();
    });
}

void cohavora_om_http_session_clear_credentials(cohavora_om_http_session* session) {
    GuardVoid([&]() {
        if (!session) return;
        std::lock_guard<std::mutex> lock(session->mutex);
        session->engine.ClearSessionCredentials();
    });
}

uint64_t cohavora_om_http_session_auth_revision(const cohavora_om_http_session* session) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        if (!session) return 0u;
        auto* mut = const_cast<cohavora_om_http_session*>(session);
        std::lock_guard<std::mutex> lock(mut->mutex);
        return mut->engine.AuthRevision();
    });
}

uint64_t cohavora_om_http_session_submit_post(
    cohavora_om_http_session* session,
    const char* route_path,
    const char* body_json,
    const cohavora_http_submit_options* options,
    cohavora_http_completion_fn on_complete,
    void* user_data) {
    return GuardValue<uint64_t>(0u, [&]() -> uint64_t {
        if (!session || !route_path) return 0u;
        if (options && !HasValidStructSize(options)) return 0u;
        HttpSubmitOptions opts;
        if (options) {
            opts.custom_base_url = SafeString(options->custom_base_url);
            opts.anonymous_session_id = SafeString(options->anonymous_session_id);
            opts.parent_operation_id = SafeString(options->parent_operation_id);
            if (options->has_creation_encryption != 0) {
                opts.creation_encryption = (options->creation_encryption != 0);
            }
            opts.detached = (options->detached != 0);
            if (options->timeout_ms > 0) {
                opts.timeout_ms = options->timeout_ms;
            }
        }
        std::lock_guard<std::mutex> lock(session->mutex);
        return session->engine.SubmitPost(
            SafeStringView(route_path),
            SafeStringView(body_json),
            opts,
            [on_complete, user_data](const HttpSessionResponse& r) {
                if (!on_complete) return;
                cohavora_http_response_view view{};
                view.struct_size = sizeof(view);
                view.ok = r.ok ? 1u : 0u;
                view.failure_layer = static_cast<int32_t>(r.failure_layer);
                view.client_code = r.client_code;
                view.business_code = r.business_code;
                view.http_status = r.http_status;
                view.error_key = static_cast<int32_t>(r.error_key);
                view.credential_rejection = static_cast<int32_t>(r.credential_rejection);
                view.error_message = r.error_message.c_str();
                view.data_json = r.data_json.c_str();
                view.operation_id = r.operation_id.c_str();
                on_complete(&view, user_data);
            });
    });
}

void cohavora_om_http_session_on_response(
    cohavora_om_http_session* session,
    uint64_t request_id,
    int32_t http_status,
    int32_t transport_error,
    uint8_t response_started,
    const uint8_t* body,
    size_t body_len) {
    GuardVoid([&]() {
        if (!session || (!body && body_len > 0)) return;
        if (transport_error < static_cast<int32_t>(HttpTransportErrorKind::None) ||
            transport_error > static_cast<int32_t>(HttpTransportErrorKind::Cancelled)) {
            return;
        }
        std::lock_guard<std::mutex> lock(session->mutex);
        session->engine.OnHttpResponse(
            request_id,
            http_status,
            static_cast<HttpTransportErrorKind>(transport_error),
            response_started != 0,
            body,
            body_len);
    });
}

void cohavora_om_http_session_on_timer_fired(
    cohavora_om_http_session* session,
    uint64_t timer_id) {
    GuardVoid([&]() {
        if (!session) return;
        std::lock_guard<std::mutex> lock(session->mutex);
        session->engine.OnTimerFired(timer_id);
    });
}

cohavora_user_event_stream* cohavora_user_event_stream_create(
    const cohavora_ws_transport_callbacks* callbacks) {
    if (callbacks && !HasValidStructSize(callbacks)) {
        return nullptr;
    }
    try {
        WsTransportHooks hooks;
        if (callbacks) {
            void* ud = callbacks->user_data;
            hooks.auto_ack_events = callbacks->auto_ack_events != 0;
            if (callbacks->ws_connect) {
                auto fn = callbacks->ws_connect;
                hooks.ws_connect = [fn, ud](const WsConnectRequest& req) {
                    cohavora_ws_connect_view view{};
                    view.struct_size = sizeof(view);
                    view.connection_id = req.connection_id;
                    view.connect_timeout_ms = req.connect_timeout_ms;
                    view.allow_insecure_ws = req.allow_insecure_ws ? 1u : 0u;
                    view.url = req.url.c_str();
                    view.token = req.token.c_str();
                    view.operation_id = req.operation_id.c_str();
                    fn(&view, ud);
                };
            }
            if (callbacks->ws_send_text) {
                auto fn = callbacks->ws_send_text;
                hooks.ws_send_text = [fn, ud](uint64_t conn_id, std::string_view text) {
                    const std::string buf(text);
                    fn(conn_id, buf.c_str(), ud);
                };
            }
            if (callbacks->ws_close) {
                auto fn = callbacks->ws_close;
                hooks.ws_close = [fn, ud](uint64_t conn_id, uint16_t code, std::string_view reason) {
                    const std::string buf(reason);
                    fn(conn_id, code, buf.c_str(), ud);
                };
            }
            if (callbacks->schedule_timer) {
                auto fn = callbacks->schedule_timer;
                hooks.schedule_timer = [fn, ud](uint64_t tid, int32_t delay_ms) {
                    fn(tid, delay_ms, ud);
                };
            }
            if (callbacks->cancel_timer) {
                auto fn = callbacks->cancel_timer;
                hooks.cancel_timer = [fn, ud](uint64_t tid) { fn(tid, ud); };
            }
            if (callbacks->now_ms) {
                auto fn = callbacks->now_ms;
                hooks.now_ms = [fn, ud]() { return fn(ud); };
            }
            if (callbacks->jitter_permille) {
                auto fn = callbacks->jitter_permille;
                hooks.jitter_permille = [fn, ud]() { return fn(ud); };
            }
            if (callbacks->on_state_changed) {
                auto fn = callbacks->on_state_changed;
                hooks.on_state_changed = [fn, ud](EventStreamState st) {
                    fn(static_cast<int32_t>(st), ud);
                };
            }
            if (callbacks->on_hello) {
                auto fn = callbacks->on_hello;
                hooks.on_hello = [fn, ud](const EventStreamHello& hello) {
                    cohavora_ws_hello_view view{};
                    view.struct_size = sizeof(view);
                    view.server_time_ms = hello.server_time_ms;
                    view.latest_seq = hello.latest_seq;
                    view.sync_reset_required = hello.sync_reset_required ? 1u : 0u;
                    view.has_active_incoming_call = hello.has_active_incoming_call ? 1u : 0u;
                    view.has_self_presence = hello.has_self_presence ? 1u : 0u;
                    view.active_incoming_call_json = hello.active_incoming_call_json.c_str();
                    view.self_presence_json = hello.self_presence_json.c_str();
                    fn(&view, ud);
                };
            }
            if (callbacks->on_event) {
                auto fn = callbacks->on_event;
                hooks.on_event = [fn, ud](const ParsedEventFrame& ev) {
                    cohavora_ws_event_view view{};
                    view.struct_size = sizeof(view);
                    view.frame_type = static_cast<int32_t>(ev.kind);
                    view.seq = ev.seq;
                    view.timestamp_ms = ev.timestamp_ms;
                    view.type_name = ev.type.c_str();
                    view.payload_json = ev.payload_json.c_str();
                    fn(&view, ud);
                };
            }
            if (callbacks->on_sync_seq_advanced) {
                auto fn = callbacks->on_sync_seq_advanced;
                hooks.on_sync_seq_advanced = [fn, ud](int64_t seq) { fn(seq, ud); };
            }
            if (callbacks->on_sync_reset_required) {
                auto fn = callbacks->on_sync_reset_required;
                hooks.on_sync_reset_required = [fn, ud]() { fn(ud); };
            }
            if (callbacks->on_session_kicked) {
                auto fn = callbacks->on_session_kicked;
                hooks.on_session_kicked = [fn, ud](std::string_view reason) {
                    const std::string buf(reason);
                    fn(buf.c_str(), ud);
                };
            }
            if (callbacks->on_session_auth_rejected) {
                auto fn = callbacks->on_session_auth_rejected;
                hooks.on_session_auth_rejected = [fn, ud](std::string_view reason) {
                    const std::string buf(reason);
                    fn(buf.c_str(), ud);
                };
            }
        }
        return new cohavora_user_event_stream(std::move(hooks));
    } catch (const std::bad_alloc&) {
        return nullptr;
    } catch (const std::exception&) {
        return nullptr;
    } catch (...) {
        return nullptr;
    }
}

void cohavora_user_event_stream_destroy(cohavora_user_event_stream* stream) {
    GuardVoid([&]() {
        delete stream;
    });
}

void cohavora_user_event_stream_set_debug_http(
    cohavora_user_event_stream* stream,
    uint8_t enabled) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.SetDebugHttpEnabled(enabled != 0);
    });
}

void cohavora_user_event_stream_set_endpoint(
    cohavora_user_event_stream* stream,
    const char* http_base_url) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.SetEndpoint(SafeStringView(http_base_url));
    });
}

void cohavora_user_event_stream_set_credentials(
    cohavora_user_event_stream* stream,
    const char* token,
    uint64_t auth_generation) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.SetCredentials(SafeStringView(token), auth_generation);
    });
}

void cohavora_user_event_stream_clear_credentials(cohavora_user_event_stream* stream) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.ClearCredentials();
    });
}

void cohavora_user_event_stream_set_initial_since_seq(
    cohavora_user_event_stream* stream,
    int64_t seq,
    uint8_t force_reset) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.SetInitialSinceSeq(seq, force_reset != 0);
    });
}

void cohavora_user_event_stream_set_manual_status(
    cohavora_user_event_stream* stream,
    int32_t manual_status) {
    GuardVoid([&]() {
        if (!stream) return;
        const auto st = manual_status == COHAVORA_MANUAL_PRESENCE_AWAY
            ? ManualPresenceStatus::Away
            : ManualPresenceStatus::Online;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.SetManualPresenceStatus(st);
    });
}

void cohavora_user_event_stream_send_presence_watch(
    cohavora_user_event_stream* stream,
    const char* const* fixed_user_ids,
    size_t fixed_count,
    const char* const* viewport_user_ids,
    size_t viewport_count) {
    GuardVoid([&]() {
        if (!stream) return;
        std::vector<std::string> fixed_vec;
        std::vector<std::string> viewport_vec;
        const std::vector<std::string>* fixed_ptr = nullptr;
        const std::vector<std::string>* viewport_ptr = nullptr;
        if (fixed_user_ids) {
            fixed_vec.reserve(fixed_count);
            for (size_t i = 0; i < fixed_count; ++i) fixed_vec.push_back(SafeString(fixed_user_ids[i]));
            fixed_ptr = &fixed_vec;
        }
        if (viewport_user_ids) {
            viewport_vec.reserve(viewport_count);
            for (size_t i = 0; i < viewport_count; ++i) {
                viewport_vec.push_back(SafeString(viewport_user_ids[i]));
            }
            viewport_ptr = &viewport_vec;
        }
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.SendPresenceWatch(fixed_ptr, viewport_ptr);
    });
}

void cohavora_user_event_stream_start(cohavora_user_event_stream* stream) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.Start();
    });
}

void cohavora_user_event_stream_stop(cohavora_user_event_stream* stream) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.Stop();
    });
}

void cohavora_user_event_stream_notify_foreground_resume(cohavora_user_event_stream* stream) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.NotifyForegroundResume();
    });
}

void cohavora_user_event_stream_ack_event_delivered(
    cohavora_user_event_stream* stream,
    int64_t seq) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.AckEventDelivered(seq);
    });
}

void cohavora_user_event_stream_on_ws_open(
    cohavora_user_event_stream* stream,
    uint64_t connection_id) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.OnWsOpen(connection_id);
    });
}

void cohavora_user_event_stream_on_ws_text(
    cohavora_user_event_stream* stream,
    uint64_t connection_id,
    const char* json_text,
    size_t json_len) {
    GuardVoid([&]() {
        if (!stream || !json_text) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.OnWsTextFrame(connection_id, std::string_view(json_text, json_len));
    });
}

void cohavora_user_event_stream_on_ws_closed(
    cohavora_user_event_stream* stream,
    uint64_t connection_id,
    uint16_t close_code,
    const char* reason) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.OnWsClosed(connection_id, close_code, SafeStringView(reason));
    });
}

void cohavora_user_event_stream_on_ws_error(
    cohavora_user_event_stream* stream,
    uint64_t connection_id,
    uint32_t http_status,
    const char* detail) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.OnWsError(connection_id, http_status, SafeStringView(detail));
    });
}

void cohavora_user_event_stream_on_timer_fired(
    cohavora_user_event_stream* stream,
    uint64_t timer_id) {
    GuardVoid([&]() {
        if (!stream) return;
        std::lock_guard<std::mutex> lock(stream->mutex);
        stream->engine.OnTimerFired(timer_id);
    });
}

int32_t cohavora_user_event_stream_state(const cohavora_user_event_stream* stream) {
    return GuardValue<int32_t>(COHAVORA_EVENT_STREAM_DISCONNECTED, [&]() -> int32_t {
        if (!stream) return COHAVORA_EVENT_STREAM_DISCONNECTED;
        auto* mut = const_cast<cohavora_user_event_stream*>(stream);
        std::lock_guard<std::mutex> lock(mut->mutex);
        return static_cast<int32_t>(mut->engine.State());
    });
}

int64_t cohavora_user_event_stream_last_seq(const cohavora_user_event_stream* stream) {
    return GuardValue<int64_t>(0, [&]() -> int64_t {
        if (!stream) return 0;
        auto* mut = const_cast<cohavora_user_event_stream*>(stream);
        std::lock_guard<std::mutex> lock(mut->mutex);
        return mut->engine.LastSeq();
    });
}
