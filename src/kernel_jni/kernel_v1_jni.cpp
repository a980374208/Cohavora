// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"
#include "kernel_c/invite_key_room.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <locale>
#include <mutex>
#include <optional>
#include <sstream>
#include <vector>

using namespace cohavora::jni;

namespace {
constexpr uint32_t kMaxInFlightDataTrackFrames = 64u;

template <typename T> T *pointer(jlong handle) { return reinterpret_cast<T *>(handle); }
ScopedRoomAccess room(jlong handle) noexcept {
    return AcquireLiveRoom(handle);
}
ScopedRuntimeAccess runtime(jlong handle) noexcept {
    return AcquireLiveRuntime(handle);
}
jbyteArray bytes(JNIEnv *env, const void *data, size_t length) {
    if (!env || length > INT32_MAX || (length && !data))
        return nullptr;
    auto result = env->NewByteArray(static_cast<jsize>(length));
    if (!result || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    if (length) {
        env->SetByteArrayRegion(result, 0, static_cast<jsize>(length), static_cast<const jbyte *>(data));
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(result);
            return nullptr;
        }
    }
    return result;
}
jlongArray longs(JNIEnv *env, std::initializer_list<jlong> values) {
    if (!env)
        return nullptr;
    auto result = env->NewLongArray(static_cast<jsize>(values.size()));
    if (!result || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    if (values.size()) {
        env->SetLongArrayRegion(result, 0, static_cast<jsize>(values.size()), values.begin());
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(result);
            return nullptr;
        }
    }
    return result;
}
void AppendJsonEscaped(std::ostringstream &os, const char *raw) {
    os << '"';
    if (raw) {
        for (const unsigned char *p = reinterpret_cast<const unsigned char *>(raw); *p; ++p) {
            const unsigned char ch = *p;
            switch (ch) {
            case '"': os << "\\\""; break;
            case '\\': os << "\\\\"; break;
            case '\b': os << "\\b"; break;
            case '\f': os << "\\f"; break;
            case '\n': os << "\\n"; break;
            case '\r': os << "\\r"; break;
            case '\t': os << "\\t"; break;
            default:
                if (ch < 0x20) {
                    os << "\\u00" << std::hex << std::setw(2) << std::setfill('0') << int(ch) << std::dec;
                } else {
                    os << static_cast<char>(ch);
                }
                break;
            }
        }
    }
    os << '"';
}
void SecureZeroBytes(void *ptr, size_t len) noexcept {
    volatile unsigned char *p = static_cast<volatile unsigned char *>(ptr);
    while (len--) {
        *p++ = 0;
    }
}

class SensitiveKeyInput {
  public:
    SensitiveKeyInput(JNIEnv *env, jbyteArray array) {
        if (array && env) {
            const jsize len = env->GetArrayLength(array);
            if (env->ExceptionCheck() || len < 0) {
                ClearPendingJavaException(env);
                ok_ = false;
                return;
            }
            if (len > 0) {
                buffer_.resize(static_cast<size_t>(len));
                env->GetByteArrayRegion(array, 0, len, reinterpret_cast<jbyte *>(buffer_.data()));
                if (env->ExceptionCheck()) {
                    ClearPendingJavaException(env);
                    SecureZeroBytes(buffer_.data(), buffer_.size());
                    buffer_.clear();
                    ok_ = false;
                    return;
                }
            }
        }
    }
    ~SensitiveKeyInput() {
        if (!buffer_.empty()) {
            SecureZeroBytes(buffer_.data(), buffer_.size());
            buffer_.clear();
        }
    }
    bool ok() const { return ok_; }
    const uint8_t *raw() const { return buffer_.empty() ? nullptr : buffer_.data(); }
    size_t size() const { return buffer_.size(); }

  private:
    std::vector<uint8_t> buffer_;
    bool ok_ = true;
};

using JniInviteKey = livekit::RoomInviteKey;

std::optional<livekit::InviteKeyConfirmation::Message> ReadInviteMessage(JNIEnv* env, jbyteArray input) {
    livekit::InviteKeyConfirmation::Message message{};
    if (!input || env->GetArrayLength(input) != message.size()) return std::nullopt;
    env->GetByteArrayRegion(input, 0, message.size(), reinterpret_cast<jbyte*>(message.data()));
    return env->ExceptionCheck() ? std::nullopt : std::optional{message};
}

std::string InviteBinding(JNIEnv* env, jobjectArray fields) {
    if (!fields || env->GetArrayLength(fields) != 5) return {};
    std::array<std::string, 5> strings;
    std::array<std::string_view, 5> views;
    for (jsize i = 0; i < 5; ++i) {
        auto value = static_cast<jstring>(env->GetObjectArrayElement(fields, i));
        strings[i] = JStringToUtf8(env, value);
        if (value) env->DeleteLocalRef(value);
        if (strings[i].empty() || env->ExceptionCheck()) return {};
        views[i] = strings[i];
    }
    return livekit::InviteKeyConfirmation::Binding(views);
}

class Input {
  public:
    Input(JNIEnv *env, jbyteArray array) : env_(env), array_(array) {
        if (array && env) {
            size = env->GetArrayLength(array);
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                size = 0;
                ok_ = false;
                return;
            }
            data = env->GetByteArrayElements(array, nullptr);
            if (env->ExceptionCheck() || (size > 0 && !data)) {
                ClearPendingJavaException(env);
                if (data) {
                    env->ReleaseByteArrayElements(array, data, JNI_ABORT);
                    data = nullptr;
                }
                size = 0;
                ok_ = false;
            }
        }
    }
    ~Input() {
        if (data && env_ && array_)
            env_->ReleaseByteArrayElements(array_, data, JNI_ABORT);
    }
    bool ok() const { return ok_; }
    const uint8_t *raw() const { return reinterpret_cast<const uint8_t *>(data); }
    const char *chars() const { return reinterpret_cast<const char *>(data); }
    jsize size = 0;
    jbyte *data = nullptr;

  private:
    JNIEnv *env_;
    jbyteArray array_;
    bool ok_ = true;
};

template <class F>
bool invoke(void *ctx, jmethodID EventMethodCache::*member, F call) {
    auto *wrapper = static_cast<JniRoomWrapper *>(ctx);
    jobject listener = wrapper ? wrapper->events : nullptr;
    jmethodID method = (wrapper && wrapper->event_methods.populated)
        ? (wrapper->event_methods.*member)
        : nullptr;
    ScopedJniEnv attached;
    JNIEnv *env = attached.get();
    if (!env || !listener || !method || env->PushLocalFrame(20) != JNI_OK) {
        ClearPendingJavaException(env);
        return false;
    }
    call(env, listener, method);
    bool success = !env->ExceptionCheck();
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
    return success;
}
#define STR "Ljava/lang/String;"
template <class F>
void invokeRemoteTrack(void *ctx, jmethodID EventMethodCache::*member,
                       const char *identity, const char *participant_sid, const char *track_sid, F call) {
    invoke(ctx, member, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, identity);
        if (!participant || e->ExceptionCheck()) return;
        auto instance = SafeNewStringUtf(e, participant_sid ? participant_sid : "");
        if (!instance || e->ExceptionCheck()) return;
        auto track = SafeNewStringUtf(e, track_sid);
        if (!track || e->ExceptionCheck()) return;
        call(e, listener, m, participant, instance, track);
    });
}
void subscribed(const char *who, const char *peer_sid, const char *sid, int32_t kind, int32_t source, void *ctx) {
    invokeRemoteTrack(ctx, &EventMethodCache::on_subscribed, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            e->CallVoidMethod(listener, m, participant, instance, track, kind, source);
        });
}
void unsubscribed(const char *who, const char *peer_sid, const char *sid, int32_t kind, void *ctx) {
    invokeRemoteTrack(ctx, &EventMethodCache::on_unsubscribed, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            e->CallVoidMethod(listener, m, participant, instance, track, kind);
        });
}
void video(const char *who, const char *peer_sid, const char *sid, cohavora_video_frame *frame, void *ctx) {
    bool delivered = false;
    invokeRemoteTrack(ctx, &EventMethodCache::on_video, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            delivered = true;
            e->CallVoidMethod(listener, m, participant, instance, track, reinterpret_cast<jlong>(frame));
        });
    if (!delivered)
        cohavora_video_frame_release(frame);
}
void audio(const char *who, const char *peer_sid, const char *sid, const cohavora_audio_frame_view *f, void *ctx) {
    if (!f || !f->samples || f->num_channels < 1 ||
        f->samples_per_channel > size_t(INT32_MAX / f->num_channels))
        return;
    invokeRemoteTrack(ctx, &EventMethodCache::on_audio, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            auto size = static_cast<jsize>(f->samples_per_channel * f->num_channels);
            auto pcm = e->NewShortArray(size);
            if (!pcm || e->ExceptionCheck()) return;
            e->SetShortArrayRegion(pcm, 0, size, f->samples);
            if (e->ExceptionCheck()) return;
            e->CallVoidMethod(listener, m, participant, instance, track, pcm, f->sample_rate, f->num_channels);
        });
}
void voiceActivity(const char *who, const char *peer_sid, const char *sid, uint8_t speaking, void *ctx) {
    invokeRemoteTrack(ctx, &EventMethodCache::on_remote_voice_activity, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            e->CallVoidMethod(listener, m, participant, instance, track,
                              static_cast<jboolean>(speaking != 0 ? JNI_TRUE : JNI_FALSE));
        });
}
void packet(uint32_t origin, const char *who, size_t who_len, const char *peer_sid, size_t peer_sid_len,
            const char *topic, size_t topic_len, const uint8_t *data, size_t len, void *ctx) {
    invoke(ctx, &EventMethodCache::on_packet, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, std::string_view(who ? who : "", who ? who_len : 0));
        if (!participant || e->ExceptionCheck()) return;
        auto instance = SafeNewStringUtf(e, std::string_view(peer_sid ? peer_sid : "", peer_sid ? peer_sid_len : 0));
        if (!instance || e->ExceptionCheck()) return;
        auto channel = SafeNewStringUtf(e, std::string_view(topic ? topic : "", topic ? topic_len : 0));
        if (!channel || e->ExceptionCheck()) return;
        auto payload = bytes(e, data, len);
        if ((len && data && !payload) || e->ExceptionCheck()) return;
        e->CallVoidMethod(listener, m, static_cast<jint>(origin), participant, instance, channel, payload);
    });
}
void textStream(const char *who, const char *peer_sid, const char *topic, const char *id,
                const char *data, size_t len, void *ctx) {
    invoke(ctx, &EventMethodCache::on_text, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who ? who : "");
        if (!participant || e->ExceptionCheck()) return;
        auto instance = SafeNewStringUtf(e, peer_sid ? peer_sid : "");
        if (!instance || e->ExceptionCheck()) return;
        auto channel = SafeNewStringUtf(e, topic);
        if (!channel || e->ExceptionCheck()) return;
        auto streamId = SafeNewStringUtf(e, id);
        if (!streamId || e->ExceptionCheck()) return;
        auto payload = bytes(e, data, len);
        if ((len && data && !payload) || e->ExceptionCheck()) return;
        e->CallVoidMethod(listener, m, participant, instance, channel, streamId, payload);
    });
}
void transcription(const char *speaker, const char *speaker_sid, const char *id, const char *text,
                   const char *source, const char *language, int64_t timestamp, uint8_t final,
                   uint8_t translated, void *ctx) {
    invoke(ctx, &EventMethodCache::on_transcription, [&](JNIEnv *e, jobject listener, jmethodID m) {
        const auto who = SafeNewStringUtf(e, speaker ? speaker : "");
        if (!who || e->ExceptionCheck()) return;
        const auto instance = SafeNewStringUtf(e, speaker_sid ? speaker_sid : "");
        if (!instance || e->ExceptionCheck()) return;
        const auto segment = SafeNewStringUtf(e, id);
        const auto body = SafeNewStringUtf(e, text);
        const auto original = SafeNewStringUtf(e, source);
        const auto lang = SafeNewStringUtf(e, language);
        if ((id && !segment) || (text && !body) ||
            (source && !original) || (language && !lang) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, who, instance, segment, body, original, lang,
            static_cast<jlong>(timestamp), static_cast<jboolean>(final), static_cast<jboolean>(translated));
    });
}
void sipDtmf(const char *who, uint32_t code, const char *digit, void *ctx) {
    invoke(ctx, &EventMethodCache::on_sip_dtmf, [&](JNIEnv *e, jobject listener, jmethodID m) {
        const auto participant = SafeNewStringUtf(e, who);
        const auto d = SafeNewStringUtf(e, digit);
        if ((who && !participant) || (digit && !d) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, static_cast<jint>(code), d);
    });
}
void dataTrack(const char *who, const char *peer_sid, const char *sid, const char *name,
               uint8_t encrypted, void *ctx) {
    invokeRemoteTrack(ctx, &EventMethodCache::on_data_track, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            auto track_name = SafeNewStringUtf(e, name ? name : "");
            if (!track_name || e->ExceptionCheck()) return;
            e->CallVoidMethod(listener, m, participant, instance, track, track_name,
                              static_cast<jboolean>(encrypted != 0 ? JNI_TRUE : JNI_FALSE));
        });
}
void removed(const char *who, const char *peer_sid, const char *sid, void *ctx) {
    invokeRemoteTrack(ctx, &EventMethodCache::on_data_track_removed, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            e->CallVoidMethod(listener, m, participant, instance, track);
        });
}
void remoteDataTrackFrame(const char *who, const char *peer_sid, const char *sid, uint64_t subscription_id,
                          const uint8_t *data, size_t len,
                          uint8_t has_timestamp, uint64_t user_timestamp, void *ctx) {
    auto *owner = static_cast<JniRoomWrapper *>(ctx);
    if (!owner || owner->magic.load(std::memory_order_acquire) != kJniMagicRoom)
        return;
    const uint32_t active = owner->data_track_in_flight_frames.fetch_add(1u, std::memory_order_acq_rel) + 1u;
    if (active > kMaxInFlightDataTrackFrames) {
        owner->data_track_in_flight_frames.fetch_sub(1u, std::memory_order_acq_rel);
        owner->data_track_dropped_frames.fetch_add(1u, std::memory_order_relaxed);
        return;
    }
    struct InFlightGuard {
        std::atomic<uint32_t> *counter;
        ~InFlightGuard() { counter->fetch_sub(1u, std::memory_order_acq_rel); }
    } guard{&owner->data_track_in_flight_frames};
    invokeRemoteTrack(ctx, &EventMethodCache::on_data_track_frame, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            auto payload = bytes(e, data, len);
            if (!payload || e->ExceptionCheck()) return;
            e->CallVoidMethod(listener, m, participant, instance, track, static_cast<jlong>(subscription_id),
                              payload, static_cast<jboolean>(has_timestamp ? JNI_TRUE : JNI_FALSE),
                              static_cast<jlong>(user_timestamp));
        });
}
void remoteDataTrackClosed(const char *who, const char *peer_sid, const char *sid, uint64_t subscription_id,
                           cohavora_status status, const char *detail, void *ctx) {
    invokeRemoteTrack(ctx, &EventMethodCache::on_data_track_closed, who, peer_sid, sid,
        [&](JNIEnv *e, jobject listener, jmethodID m, jstring participant, jstring instance, jstring track) {
            auto msg = SafeNewStringUtf(e, detail);
            if ((detail && !msg) || e->ExceptionCheck()) return;
            e->CallVoidMethod(listener, m, participant, instance, track, static_cast<jlong>(subscription_id),
                              static_cast<jint>(status), msg);
        });
}
void encryption(const char *who, const char *sid, int32_t state, void *ctx) {
    invoke(ctx, &EventMethodCache::on_encryption, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        if ((who && !participant) || (sid && !track) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, track, state);
    });
}
cohavora_status rpc(const cohavora_rpc_invocation *request, cohavora_rpc_handler_result_v2 *result, void *ctx) {
    cohavora_status status = COHAVORA_STATUS_RPC_ERROR;
    bool ok = invoke(
        ctx, &EventMethodCache::on_rpc,
        [&](JNIEnv *e, jobject listener, jmethodID m) {
            auto reqId = SafeNewStringUtf(e, request->request_id);
            auto caller = SafeNewStringUtf(e, request->caller_identity);
            auto method = SafeNewStringUtf(e, request->method);
            auto reqPayload = bytes(e, request->payload, request->payload_len);
            if ((request->request_id && !reqId) ||
                (request->caller_identity && !caller) ||
                (request->method && !method) ||
                (request->payload_len && request->payload && !reqPayload) ||
                e->ExceptionCheck())
                return;
            auto reply = e->CallObjectMethod(listener, m, reqId, caller, method, reqPayload,
                                             static_cast<jlong>(request->response_timeout_ms));
            if (e->ExceptionCheck() || !reply)
                return;
            auto cls = e->GetObjectClass(reply);
            auto code = (cls && !e->ExceptionCheck()) ? e->GetFieldID(cls, "errorCode", "I") : nullptr;
            if (!code || e->ExceptionCheck())
                return;
            result->rpc_error_code = e->GetIntField(reply, code);
            if (e->ExceptionCheck())
                return;
            if (result->rpc_error_code != 0) {
                auto field = e->GetFieldID(cls, "errorMessage", STR);
                if (!field || e->ExceptionCheck())
                    return;
                auto message = static_cast<jstring>(e->GetObjectField(reply, field));
                if (e->ExceptionCheck())
                    return;
                auto detail = JStringToUtf8(e, message);
                if (result->out_error_cap) {
                    const auto n = (std::min)(detail.size(), result->out_error_cap - 1);
                    std::memcpy(result->out_error_buf, detail.data(), n);
                    result->out_error_buf[n] = 0;
                }
                auto errDataField = e->GetFieldID(cls, "errorData", "[B");
                if (!errDataField || e->ExceptionCheck())
                    return;
                auto errDataArr = static_cast<jbyteArray>(e->GetObjectField(reply, errDataField));
                if (e->ExceptionCheck())
                    return;
                if (errDataArr && result->out_error_data_buf && result->out_error_data_cap > 0) {
                    const jsize errDataLen = e->GetArrayLength(errDataArr);
                    if (e->ExceptionCheck() || errDataLen < 0)
                        return;
                    const size_t n = (std::min)(static_cast<size_t>(errDataLen), result->out_error_data_cap);
                    if (n > 0) {
                        e->GetByteArrayRegion(errDataArr, 0, static_cast<jsize>(n),
                                              reinterpret_cast<jbyte *>(result->out_error_data_buf));
                        if (e->ExceptionCheck())
                            return;
                    }
                    result->out_error_data_len = n;
                }
                return;
            }
            auto field = e->GetFieldID(cls, "payload", "[B");
            if (!field || e->ExceptionCheck())
                return;
            auto response = static_cast<jbyteArray>(e->GetObjectField(reply, field));
            if (e->ExceptionCheck())
                return;
            if (!response) {
                status = COHAVORA_STATUS_OK;
                return;
            }
            auto len = e->GetArrayLength(response);
            if (e->ExceptionCheck() || static_cast<size_t>(len) > result->out_payload_cap)
                return;
            e->GetByteArrayRegion(response, 0, len, reinterpret_cast<jbyte *>(result->out_payload_buf));
            if (e->ExceptionCheck())
                return;
            result->out_payload_len = len;
            status = COHAVORA_STATUS_OK;
        });
    return ok ? status : COHAVORA_STATUS_RPC_ERROR;
}
void complete(void *context, cohavora_status status, int error, const char *sid,
              cohavora_local_data_track *track, const char *data, size_t length, const char *detail) {
    auto *ctx = static_cast<CompletionContext *>(context);
    ScopedJniEnv attached;
    auto e = attached.get();
    bool delivered = false;
    if (e && e->PushLocalFrame(8) == JNI_OK) {
        auto name = SafeNewStringUtf(e, sid);
        auto message = SafeNewStringUtf(e, detail);
        auto payload = bytes(e, data, length);
        if ((!sid || name) && (!detail || message) && (!length || !data || payload) &&
            !e->ExceptionCheck()) {
            delivered = true;
            e->CallVoidMethod(ctx->callback_ref, ctx->on_complete, static_cast<jint>(status), error, name,
                              reinterpret_cast<jlong>(track), payload, message);
        }
        ClearPendingJavaException(e);
        e->PopLocalFrame(nullptr);
    }
    if (!delivered && track)
        cohavora_data_track_destroy(track);
    ReleaseRoomCompletion(ctx, e);
}
void published(cohavora_status s, const char *sid, const char *detail, void *ctx) {
    complete(ctx, s, 0, sid, nullptr, nullptr, 0, detail);
}
void unpublished(cohavora_status s, const char *detail, void *ctx) {
    complete(ctx, s, 0, nullptr, nullptr, nullptr, 0, detail);
}
void trackPublished(cohavora_status s, cohavora_local_data_track *track, const char *detail, void *ctx) {
    complete(ctx, s, 0, nullptr, track, nullptr, 0, detail);
}
void remoteTrackSubscribed(cohavora_status s, cohavora_remote_data_track_stream *stream,
                               const char *detail, void *context) {
    auto *ctx = static_cast<CompletionContext *>(context);
    ScopedJniEnv attached;
    auto e = attached.get();
    bool delivered = false;
    if (e && e->PushLocalFrame(8) == JNI_OK) {
        auto message = SafeNewStringUtf(e, detail);
        if ((!detail || message) && !e->ExceptionCheck()) {
            delivered = true;
            e->CallVoidMethod(ctx->callback_ref, ctx->on_complete, static_cast<jint>(s), 0, nullptr,
                              reinterpret_cast<jlong>(stream), nullptr, message);
        }
        ClearPendingJavaException(e);
        e->PopLocalFrame(nullptr);
    }
    if (!delivered && stream)
        cohavora_remote_data_track_destroy(stream);
    ReleaseRoomCompletion(ctx, e);
}
void rpcDoneV2(cohavora_status s, int32_t err, const char *data, size_t len, const char *detail,
               const char *err_data, size_t err_data_len, void *context) {
    auto *ctx = static_cast<CompletionContext *>(context);
    ScopedJniEnv attached;
    auto e = attached.get();
    if (e && e->PushLocalFrame(8) == JNI_OK) {
        auto message = SafeNewStringUtf(e, detail);
        auto payload = bytes(e, data, len);
        auto errorData = bytes(e, err_data, err_data_len);
        if ((!detail || message) && (!len || !data || payload) &&
            (!err_data_len || !err_data || errorData) && !e->ExceptionCheck()) {
            e->CallVoidMethod(ctx->callback_ref, ctx->on_complete, static_cast<jint>(s), err,
                              payload, errorData, message);
        }
        ClearPendingJavaException(e);
        e->PopLocalFrame(nullptr);
    }
    ReleaseRoomCompletion(ctx, e);
}
void connectComplete(cohavora_status status, const char *safe_detail, void *user_data) {
    auto *ctx = static_cast<CompletionContext *>(user_data);
    if (!ctx) return;
    ScopedJniEnv attached;
    JNIEnv *e = attached.get();
    if (e && ctx->callback_ref && ctx->on_complete && e->PushLocalFrame(8) == JNI_OK) {
        jstring detail = SafeNewStringUtf(e, safe_detail);
        if ((!safe_detail || detail) && !e->ExceptionCheck()) {
            e->CallVoidMethod(ctx->callback_ref, ctx->on_complete, static_cast<jint>(status), detail);
        }
        ClearPendingJavaException(e);
        e->PopLocalFrame(nullptr);
    }
    ReleaseRoomCompletion(ctx, e);
}
struct RemoteMediaJniCache {
    std::mutex mu;
    bool ready = false;
    jclass remote_pub_cls = nullptr;
    jmethodID remote_pub_ctor = nullptr;
    jclass planned_track_cls = nullptr;
    jmethodID planned_track_ctor = nullptr;
    jclass plan_result_cls = nullptr;
    jmethodID plan_result_ctor = nullptr;
};

RemoteMediaJniCache g_remote_media_cache;

bool ensureRemoteMediaJniCache(JNIEnv *e) {
    if (!e) return false;
    std::lock_guard<std::mutex> lock(g_remote_media_cache.mu);
    if (g_remote_media_cache.ready) return true;
    if (e->PushLocalFrame(16) != JNI_OK) {
        ClearPendingJavaException(e);
        return false;
    }
    auto resolveClass = [&](const char *name, jclass &out_global, const char *sig, jmethodID &out_ctor) -> bool {
        jclass local = !e->ExceptionCheck() ? e->FindClass(name) : nullptr;
        jmethodID ctor = (local && !e->ExceptionCheck()) ? e->GetMethodID(local, "<init>", sig) : nullptr;
        jclass global = (local && ctor && !e->ExceptionCheck())
            ? static_cast<jclass>(e->NewGlobalRef(local))
            : nullptr;
        if (local) e->DeleteLocalRef(local);
        if (!global || !ctor || e->ExceptionCheck()) {
            if (global) e->DeleteGlobalRef(global);
            ClearPendingJavaException(e);
            return false;
        }
        out_global = global;
        out_ctor = ctor;
        return true;
    };
    jclass pub_cls = nullptr;
    jmethodID pub_ctor = nullptr;
    jclass track_cls = nullptr;
    jmethodID track_ctor = nullptr;
    jclass res_cls = nullptr;
    jmethodID res_ctor = nullptr;
    bool ok = resolveClass("com/cohavora/kernel/KernelV1$RemotePublication", pub_cls,
                           "(" STR STR STR STR "IIZZZII)V", pub_ctor) &&
              resolveClass("com/cohavora/kernel/KernelV1$PlannedVideoTrack", track_cls,
                           "(" STR STR "IIIIIII)V", track_ctor) &&
              resolveClass("com/cohavora/kernel/KernelV1$RemoteMediaPlanResult", res_cls,
                           "(JJJJIIIZZZI[Lcom/cohavora/kernel/KernelV1$PlannedVideoTrack;I)V", res_ctor);
    e->PopLocalFrame(nullptr);
    if (!ok) {
        if (pub_cls) e->DeleteGlobalRef(pub_cls);
        if (track_cls) e->DeleteGlobalRef(track_cls);
        if (res_cls) e->DeleteGlobalRef(res_cls);
        return false;
    }
    g_remote_media_cache.remote_pub_cls = pub_cls;
    g_remote_media_cache.remote_pub_ctor = pub_ctor;
    g_remote_media_cache.planned_track_cls = track_cls;
    g_remote_media_cache.planned_track_ctor = track_ctor;
    g_remote_media_cache.plan_result_cls = res_cls;
    g_remote_media_cache.plan_result_ctor = res_ctor;
    g_remote_media_cache.ready = true;
    return true;
}

void remoteCatalogChanged(
    uint64_t room_gen,
    uint64_t catalog_rev,
    const cohavora_remote_publication_view_v2 *pubs,
    size_t count,
    void *ctx) {
    auto *wrapper = static_cast<JniRoomWrapper *>(ctx);
    auto *listener = wrapper ? wrapper->events : nullptr;
    const jmethodID m = (wrapper && wrapper->event_methods.populated)
        ? wrapper->event_methods.on_remote_catalog_changed
        : nullptr;
    ScopedJniEnv attached;
    JNIEnv *e = attached.get();
    if (!e || !listener || !m || count > static_cast<size_t>(INT32_MAX)) return;
    jclass pub_cls = nullptr;
    jmethodID ctor = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_remote_media_cache.mu);
        if (!g_remote_media_cache.ready) return;
        pub_cls = g_remote_media_cache.remote_pub_cls;
        ctor = g_remote_media_cache.remote_pub_ctor;
    }
    if (e->PushLocalFrame(32) != JNI_OK) {
        ClearPendingJavaException(e);
        return;
    }
    if (pub_cls && ctor && !e->ExceptionCheck()) {
        auto arr = e->NewObjectArray(static_cast<jsize>(count), pub_cls, nullptr);
        if (arr && !e->ExceptionCheck()) {
            bool ok = true;
            for (size_t i = 0; i < count; ++i) {
                const auto &p = pubs[i].common;
                jstring instance = SafeNewStringUtf(e, pubs[i].participant_sid);
                jstring pid = SafeNewStringUtf(e, p.participant_identity);
                jstring pname = SafeNewStringUtf(e, p.participant_name);
                jstring psid = SafeNewStringUtf(e, p.publication_sid);
                jobject item = (pid && instance && pname && psid && !e->ExceptionCheck())
                    ? e->NewObject(
                          pub_cls,
                          ctor,
                          pid,
                          instance,
                          pname,
                          psid,
                          static_cast<jint>(p.kind),
                          static_cast<jint>(p.source),
                          static_cast<jboolean>(p.muted ? JNI_TRUE : JNI_FALSE),
                          static_cast<jboolean>(p.subscription_allowed ? JNI_TRUE : JNI_FALSE),
                          static_cast<jboolean>(p.media_available ? JNI_TRUE : JNI_FALSE),
                          static_cast<jint>(p.source_width),
                          static_cast<jint>(p.source_height))
                    : nullptr;
                if (item && !e->ExceptionCheck()) {
                    e->SetObjectArrayElement(arr, static_cast<jsize>(i), item);
                } else {
                    ok = false;
                }
                if (item) e->DeleteLocalRef(item);
                if (psid) e->DeleteLocalRef(psid);
                if (instance) e->DeleteLocalRef(instance);
                if (pname) e->DeleteLocalRef(pname);
                if (pid) e->DeleteLocalRef(pid);
                if (!ok || e->ExceptionCheck()) {
                    ok = false;
                    break;
                }
            }
            if (ok && !e->ExceptionCheck()) {
                e->CallVoidMethod(listener, m, static_cast<jlong>(room_gen), static_cast<jlong>(catalog_rev), arr);
            }
        }
    }
    ClearPendingJavaException(e);
    e->PopLocalFrame(nullptr);
}
void remoteMediaPlanApplied(const cohavora_remote_media_plan_result *res, void *ctx) {
    auto *wrapper = static_cast<JniRoomWrapper *>(ctx);
    auto *listener = wrapper ? wrapper->events : nullptr;
    const jmethodID m = (wrapper && wrapper->event_methods.populated)
        ? wrapper->event_methods.on_remote_media_plan_applied
        : nullptr;
    ScopedJniEnv attached;
    JNIEnv *e = attached.get();
    if (!e || !listener || !m || !res || res->selected_video_count > static_cast<size_t>(INT32_MAX)) return;
    jclass track_cls = nullptr;
    jmethodID track_ctor = nullptr;
    jclass res_cls = nullptr;
    jmethodID res_ctor = nullptr;
    {
        std::lock_guard<std::mutex> lock(g_remote_media_cache.mu);
        if (!g_remote_media_cache.ready) return;
        track_cls = g_remote_media_cache.planned_track_cls;
        track_ctor = g_remote_media_cache.planned_track_ctor;
        res_cls = g_remote_media_cache.plan_result_cls;
        res_ctor = g_remote_media_cache.plan_result_ctor;
    }
    if (e->PushLocalFrame(32) != JNI_OK) {
        ClearPendingJavaException(e);
        return;
    }
    if (track_cls && track_ctor && res_cls && res_ctor && !e->ExceptionCheck()) {
        auto arr = e->NewObjectArray(static_cast<jsize>(res->selected_video_count), track_cls, nullptr);
        if (arr && !e->ExceptionCheck()) {
            bool ok = true;
            for (size_t i = 0; i < res->selected_video_count; ++i) {
                const auto &t = res->selected_video[i];
                jstring pid = SafeNewStringUtf(e, t.participant_identity);
                jstring psid = SafeNewStringUtf(e, t.publication_sid);
                jobject item = (pid && psid && !e->ExceptionCheck())
                    ? e->NewObject(
                          track_cls,
                          track_ctor,
                          pid,
                          psid,
                          static_cast<jint>(t.source),
                          static_cast<jint>(t.role),
                          static_cast<jint>(t.width),
                          static_cast<jint>(t.height),
                          static_cast<jint>(t.quality),
                          static_cast<jint>(t.max_fps),
                          static_cast<jint>(t.priority))
                    : nullptr;
                if (item && !e->ExceptionCheck()) {
                    e->SetObjectArrayElement(arr, static_cast<jsize>(i), item);
                } else {
                    ok = false;
                }
                if (item) e->DeleteLocalRef(item);
                if (psid) e->DeleteLocalRef(psid);
                if (pid) e->DeleteLocalRef(pid);
                if (!ok || e->ExceptionCheck()) {
                    ok = false;
                    break;
                }
            }
            if (ok && !e->ExceptionCheck()) {
                jobject result_obj = e->NewObject(
                    res_cls,
                    res_ctor,
                    static_cast<jlong>(res->native_room_generation),
                    static_cast<jlong>(res->catalog_revision),
                    static_cast<jlong>(res->policy_revision),
                    static_cast<jlong>(res->view_revision),
                    static_cast<jint>(res->page),
                    static_cast<jint>(res->page_count),
                    static_cast<jint>(res->effective_mode),
                    static_cast<jboolean>(res->accepted ? JNI_TRUE : JNI_FALSE),
                    static_cast<jboolean>(res->pending_reconnect ? JNI_TRUE : JNI_FALSE),
                    static_cast<jboolean>(res->pending_send ? JNI_TRUE : JNI_FALSE),
                    static_cast<jint>(res->rejection_reason),
                    arr,
                    static_cast<jint>(res->selected_audio_count));
                if (result_obj && !e->ExceptionCheck()) {
                    e->CallVoidMethod(listener, m, result_obj);
                }
                if (result_obj) e->DeleteLocalRef(result_obj);
            }
        }
    }
    ClearPendingJavaException(e);
    e->PopLocalFrame(nullptr);
}

template <class F>
jint asyncWithRoom(JNIEnv *e, const ScopedRoomAccess &room_access, jobject callback, F submit) {
    auto *owner = room_access.get();
    auto *r = room_access.raw_room();
    if (!owner || !r || !callback)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto cls = e->GetObjectClass(callback);
    auto method = (cls && !e->ExceptionCheck()) ? e->GetMethodID(cls, "onResult", "(II" STR "J[B" STR ")V") : nullptr;
    if (cls)
        e->DeleteLocalRef(cls);
    if (!method || e->ExceptionCheck()) {
        ClearPendingJavaException(e);
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    auto ref = e->NewGlobalRef(callback);
    if (!ref || e->ExceptionCheck()) {
        ClearPendingJavaException(e);
        return COHAVORA_STATUS_INTERNAL_ERROR;
    }
    auto *ctx = new CompletionContext{owner, ref, method};
    {
        std::lock_guard lock(owner->completions_mutex);
        owner->pending_completions.push_back(ctx);
    }
    auto status = submit(r, ctx);
    if (status != COHAVORA_STATUS_OK)
        ReleaseRoomCompletion(ctx, e);
    return status;
}

template <class F> jint async(JNIEnv *e, jlong handle, jobject callback, F submit) {
    auto room_access = AcquireLiveRoom(handle);
    return asyncWithRoom(e, room_access, callback, std::move(submit));
}

bool ReadPipelineLatencyV2Json(cohavora_room *r, std::string &out_json) {
    char stack_buf[32768]{};
    size_t required = 0;
    cohavora_status st = cohavora_room_get_pipeline_latency_snapshot_v2(
        r, stack_buf, sizeof(stack_buf), &required);
    if (st == COHAVORA_STATUS_OK) {
        out_json.assign(stack_buf);
        return true;
    }
    if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && required > 1 && required <= 512u * 1024u) {
        std::string buf(required, '\0');
        size_t actual_required = 0;
        if (cohavora_room_get_pipeline_latency_snapshot_v2(
                r, buf.data(), buf.size(), &actual_required) == COHAVORA_STATUS_OK) {
            buf.resize(std::strlen(buf.c_str()));
            out_json = std::move(buf);
            return true;
        }
    }
    return false;
}
} // namespace

#define ENTRY(type, name) extern "C" JNIEXPORT type JNICALL Java_com_cohavora_kernel_KernelV1_##name

ENTRY(jintArray, extractMeetingMinutes)(JNIEnv *env, jclass, jobjectArray speakers,
                                      jobjectArray texts, jintArray kinds) {
    return JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        if (!env || !speakers || !texts || !kinds) return nullptr;
        const auto size = env->GetArrayLength(texts);
        const auto speaker_len = env->GetArrayLength(speakers);
        const auto kinds_len = env->GetArrayLength(kinds);
        if (env->ExceptionCheck() || size < 0 || size > 256 || speaker_len != size || kinds_len != size) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        std::vector<jint> flags(size);
        if (size) env->GetIntArrayRegion(kinds, 0, size, flags.data());
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        struct OwnedLine {
            std::string speaker;
            std::string text;
            uint8_t final_caption = 0;
            uint8_t is_caption = 0;
        };
        std::vector<OwnedLine> owned_lines;
        owned_lines.reserve(size);
        for (jsize i = 0; i < size; ++i) {
            auto speaker = static_cast<jstring>(env->GetObjectArrayElement(speakers, i));
            auto text = !env->ExceptionCheck() ? static_cast<jstring>(env->GetObjectArrayElement(texts, i)) : nullptr;
            if (!speaker || !text || env->ExceptionCheck()) {
                if (speaker) env->DeleteLocalRef(speaker);
                if (text) env->DeleteLocalRef(text);
                ClearPendingJavaException(env);
                return nullptr;
            }
            owned_lines.push_back({
                JStringToUtf8(env, speaker),
                JStringToUtf8(env, text),
                static_cast<uint8_t>(flags[i] == 2 ? 1 : 0),
                static_cast<uint8_t>(flags[i] != 0 ? 1 : 0),
            });
            env->DeleteLocalRef(speaker);
            env->DeleteLocalRef(text);
        }
        std::vector<cohavora_minutes_line> c_lines;
        c_lines.reserve(owned_lines.size());
        for (const auto& line : owned_lines) {
            c_lines.push_back({
                line.speaker.c_str(),
                line.text.c_str(),
                line.final_caption,
                line.is_caption,
            });
        }
        std::vector<jint> result;
        const auto status = cohavora_minutes_extract(
            c_lines.empty() ? nullptr : c_lines.data(),
            c_lines.size(),
            5,
            6,
            [](const size_t* highlights, size_t highlight_count,
               const size_t* decisions, size_t decision_count,
               const size_t* tasks, size_t task_count,
               void* user_data) {
                auto* out_vec = static_cast<std::vector<jint>*>(user_data);
                out_vec->reserve(3 + highlight_count + decision_count + task_count);
                auto append_section = [out_vec](const size_t* items, size_t count) {
                    out_vec->push_back(static_cast<jint>(count));
                    for (size_t i = 0; i < count; ++i) {
                        out_vec->push_back(static_cast<jint>(items[i]));
                    }
                };
                append_section(highlights, highlight_count);
                append_section(decisions, decision_count);
                append_section(tasks, task_count);
            },
            &result);
        if (status != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        auto out = env->NewIntArray(static_cast<jsize>(result.size()));
        if (!out || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        if (!result.empty()) {
            env->SetIntArrayRegion(out, 0, static_cast<jsize>(result.size()), result.data());
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                env->DeleteLocalRef(out);
                return nullptr;
            }
        }
        return out;
    });
}

extern "C" JNIEXPORT jint JNICALL Java_com_cohavora_kernel_DeviceCheckNative_evaluate(
    JNIEnv* env, jclass, jint observation, jlong age_ms, jboolean same_device, jboolean available) {
    return JniBoundary<jint>(env, 0, [&]() -> jint {
        return static_cast<jint>(cohavora_prejoin_evaluate_device_check(
            observation,
            age_ms,
            same_device == JNI_TRUE ? 1 : 0,
            available == JNI_TRUE ? 1 : 0));
    });
}
ENTRY(jint, installEvents)(JNIEnv *e, jclass, jlong h, jobject listener) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(h);
        auto *owner = room_access.get();
        auto *r = room_access.raw_room();
        if (!owner || !r || !listener || owner->events)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        jclass cls = e->GetObjectClass(listener);
        EventMethodCache cache{};
        auto resolve = [&](const char *name, const char *sig, jmethodID &out) -> bool {
            if (!cls || e->ExceptionCheck()) return false;
            out = e->GetMethodID(cls, name, sig);
            return out && !e->ExceptionCheck();
        };
        const bool resolved =
            resolve("onSubscribed", "(" STR STR STR "II)V", cache.on_subscribed) &&
            resolve("onUnsubscribed", "(" STR STR STR "I)V", cache.on_unsubscribed) &&
            resolve("onVideo", "(" STR STR STR "J)V", cache.on_video) &&
            resolve("onAudio", "(" STR STR STR "[SII)V", cache.on_audio) &&
            resolve("onRemoteVoiceActivity", "(" STR STR STR "Z)V", cache.on_remote_voice_activity) &&
            resolve("onPacket", "(I" STR STR STR "[B)V", cache.on_packet) &&
            resolve("onText", "(" STR STR STR STR "[B)V", cache.on_text) &&
            resolve("onTranscription", "(" STR STR STR STR STR STR "JZZ)V", cache.on_transcription) &&
            resolve("onSipDtmf", "(" STR "I" STR ")V", cache.on_sip_dtmf) &&
            resolve("onDataTrack", "(" STR STR STR STR "Z)V", cache.on_data_track) &&
            resolve("onDataTrackRemoved", "(" STR STR STR ")V", cache.on_data_track_removed) &&
            resolve("onDataTrackFrame", "(" STR STR STR "J[BZJ)V", cache.on_data_track_frame) &&
            resolve("onDataTrackClosed", "(" STR STR STR "JI" STR ")V", cache.on_data_track_closed) &&
            resolve("onEncryption", "(" STR STR "I)V", cache.on_encryption) &&
            resolve("onRpc", "(" STR STR STR "[BJ)Lcom/cohavora/kernel/KernelV1$RpcReply;", cache.on_rpc) &&
            resolve("onRemoteCatalogChanged", "(JJ[Lcom/cohavora/kernel/KernelV1$RemotePublication;)V",
                    cache.on_remote_catalog_changed) &&
            resolve("onRemoteMediaPlanApplied", "(Lcom/cohavora/kernel/KernelV1$RemoteMediaPlanResult;)V",
                    cache.on_remote_media_plan_applied);
        if (cls) e->DeleteLocalRef(cls);
        if (!resolved || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        cache.populated = true;
        auto events_ref = e->NewGlobalRef(listener);
        if (!events_ref || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        owner->event_methods = cache;
        owner->events = events_ref;
        cohavora_room_media_callbacks_v2 media{sizeof(media), owner, subscribed, unsubscribed, video, audio};
        cohavora_room_data_callbacks_v3 data{sizeof(data),
            {sizeof(cohavora_room_data_callbacks), owner, nullptr, nullptr, nullptr, nullptr, nullptr, sipDtmf},
            packet, textStream, transcription, dataTrack, removed};
        cohavora_room_e2ee_callbacks crypto{sizeof(crypto), owner, encryption};
        auto status = cohavora_room_set_media_callbacks_v2(r, &media);
        if (status == COHAVORA_STATUS_OK) {
            status = cohavora_room_set_data_callbacks_v3(r, &data);
            if (status != COHAVORA_STATUS_OK)
                cohavora_room_set_media_callbacks_v2(r, nullptr);
        }
        if (status == COHAVORA_STATUS_OK) {
            status = cohavora_room_set_e2ee_callbacks(r, &crypto);
            if (status != COHAVORA_STATUS_OK) {
                cohavora_room_set_data_callbacks_v3(r, nullptr);
                cohavora_room_set_media_callbacks_v2(r, nullptr);
            }
        }
        if (status == COHAVORA_STATUS_OK) {
            status = cohavora_room_set_remote_voice_activity_callback_v2(r, voiceActivity, owner);
            if (status != COHAVORA_STATUS_OK) {
                cohavora_room_set_e2ee_callbacks(r, nullptr);
                cohavora_room_set_data_callbacks_v3(r, nullptr);
                cohavora_room_set_media_callbacks_v2(r, nullptr);
            }
        }
        if (status != COHAVORA_STATUS_OK) {
            owner->event_methods = {};
            e->DeleteGlobalRef(owner->events);
            owner->events = nullptr;
        }
        return status;
    });
}
ENTRY(jint, connectionState)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INVALID_ARGUMENT, [&]() -> jint {
        auto r = room(h);
        return cohavora_room_connection_state(r.raw_room());
    });
}
ENTRY(jobjectArray, roomParticipants)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jobjectArray>(e, nullptr, [&]() -> jobjectArray {
        struct Participant { std::string identity; std::string name; bool local; int32_t kind; std::string sid; };
        std::vector<Participant> participants;
        auto r = room(h);
        if (!r || cohavora_room_visit_participants_v3(r.raw_room(), [](const char* identity, const char* name,
                uint8_t is_local, int32_t kind, const char* sid, void* user_data) {
            static_cast<std::vector<Participant>*>(user_data)->push_back(
                {identity ? identity : "", name ? name : "", is_local != 0, kind, sid ? sid : ""});
        }, &participants) != COHAVORA_STATUS_OK || participants.size() > INT32_MAX) return nullptr;
        const auto type = e->FindClass("com/cohavora/kernel/KernelV1$RoomParticipant");
        if (!type || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return nullptr;
        }
        const auto constructor = e->GetMethodID(type, "<init>", "(" STR STR "ZI" STR ")V");
        if (!constructor || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            e->DeleteLocalRef(type);
            return nullptr;
        }
        const auto result = e->NewObjectArray(static_cast<jsize>(participants.size()), type, nullptr);
        if (!result || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            e->DeleteLocalRef(type);
            return nullptr;
        }
        for (jsize i = 0; i < static_cast<jsize>(participants.size()); ++i) {
            if (e->PushLocalFrame(4) != JNI_OK) {
                ClearPendingJavaException(e);
                e->DeleteLocalRef(result);
                e->DeleteLocalRef(type);
                return nullptr;
            }
            const auto& participant = participants[i];
            const auto id = SafeNewStringUtf(e, participant.identity.c_str());
            const auto name = SafeNewStringUtf(e, participant.name.c_str());
            const auto sid = SafeNewStringUtf(e, participant.sid.c_str());
            const auto value = (id && name && sid && !e->ExceptionCheck())
                ? e->NewObject(type, constructor, id, name, jboolean(participant.local), static_cast<jint>(participant.kind), sid)
                : nullptr;
            bool ok = value && !e->ExceptionCheck();
            if (ok) {
                e->SetObjectArrayElement(result, i, value);
                ok = !e->ExceptionCheck();
            }
            if (!ok) ClearPendingJavaException(e);
            e->PopLocalFrame(nullptr);
            if (!ok) {
                e->DeleteLocalRef(result);
                e->DeleteLocalRef(type);
                return nullptr;
            }
        }
        e->DeleteLocalRef(type);
        return result;
    });
}
ENTRY(jstring, roomSid)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        auto r = room(h);
        char sid[256]{};
        return r && cohavora_room_get_sid(r.raw_room(), sid, sizeof(sid)) == COHAVORA_STATUS_OK
            ? SafeNewStringUtf(e, sid) : nullptr;
    });
}
ENTRY(jlong, createInviteKey)(JNIEnv* e, jclass, jlong h, jbyteArray localKey) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        if (h) {
            auto r = room(h);
            return r ? reinterpret_cast<jlong>(livekit::CreateRoomInviteKey(r.raw_room()).release()) : 0;
        }
        const SensitiveKeyInput key(e, localKey);
        if (!key.ok() || !key.size()) return 0;
        auto result = std::make_unique<JniInviteKey>();
        result->exchange = livekit::InviteKeyConfirmation::Create(false, {key.raw(), key.size()});
        return result->exchange ? reinterpret_cast<jlong>(result.release()) : 0;
    });
}
ENTRY(void, destroyInviteKey)(JNIEnv*, jclass, jlong h) { delete pointer<JniInviteKey>(h); }
ENTRY(jstring, inviteKeyRoomSid)(JNIEnv* e, jclass, jlong h) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        auto* key = pointer<JniInviteKey>(h);
        return key && key->usable() ? SafeNewStringUtf(e, key->sid.c_str()) : nullptr;
    });
}
ENTRY(jbyteArray, inviteKeyMessage)(JNIEnv* e, jclass, jlong h) {
    return JniBoundary<jbyteArray>(e, nullptr, [&]() -> jbyteArray {
        auto* key = pointer<JniInviteKey>(h);
        if (!key || !key->usable()) return nullptr;
        const auto& message = key->exchange->message();
        return bytes(e, message.data(), message.size());
    });
}
ENTRY(jbyteArray, inviteKeyRespond)(JNIEnv* e, jclass, jlong h, jobjectArray fields,
                                   jbyteArray peer, jbyteArray peerProof) {
    return JniBoundary<jbyteArray>(e, nullptr, [&]() -> jbyteArray {
        auto* key = pointer<JniInviteKey>(h);
        if (!key || !key->usable()) return nullptr;
        const auto binding = InviteBinding(e, fields);
        const auto msg = ReadInviteMessage(e, peer);
        const bool inviter = static_cast<bool>(key->epoch);
        if (binding.empty() || !msg || !key->exchange->Process(*msg)) return nullptr;
        if (inviter) {
            const auto proof = ReadInviteMessage(e, peerProof);
            if (!proof || !key->exchange->Verify(false, binding, *proof)) return nullptr;
        }
        const auto proof = key->exchange->Proof(inviter, binding);
        return key->usable() ? bytes(e, proof.data(), proof.size()) : nullptr;
    });
}
ENTRY(jboolean, inviteKeyVerify)(JNIEnv* e, jclass, jlong h, jobjectArray fields, jbyteArray confirmation) {
    return JniBoundary<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
        auto* key = pointer<JniInviteKey>(h);
        if (!key || key->epoch) return JNI_FALSE;
        const auto binding = InviteBinding(e, fields);
        const auto proof = ReadInviteMessage(e, confirmation);
        return !binding.empty() && proof && key->exchange->Verify(true, binding, *proof);
    });
}
ENTRY(jstring, roomMetadata)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        auto r = room(h);
        if (!r) return nullptr;
        size_t cap = 4096;
        while (cap <= 65536) {
            std::string buf(cap, '\0');
            const cohavora_status st = cohavora_room_get_metadata(r.raw_room(), buf.data(), buf.size());
            if (st == COHAVORA_STATUS_OK) {
                return buf[0] != '\0' ? SafeNewStringUtf(e, buf.c_str()) : nullptr;
            }
            if (st != COHAVORA_STATUS_BUFFER_TOO_SMALL) {
                return nullptr;
            }
            cap *= 2;
        }
        return nullptr;
    });
}
ENTRY(jlong, roomSessionGeneration)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        auto r = room(h);
        uint64_t generation = 0;
        if (!r || cohavora_room_get_session_generation(r.raw_room(), &generation) != COHAVORA_STATUS_OK ||
            generation > static_cast<uint64_t>(INT64_MAX)) {
            return 0;
        }
        return static_cast<jlong>(generation);
    });
}
ENTRY(jstring, resolveLocalTrackSid)(JNIEnv *e, jclass, jlong h, jstring sid) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        char resolved[256]{};
        const auto id = JStringToUtf8(e, sid);
        if (id.empty()) return nullptr;
        auto r = room(h);
        return r && cohavora_room_resolve_local_track_sid(r.raw_room(), id.c_str(), resolved, sizeof(resolved)) ==
                        COHAVORA_STATUS_OK
                   ? SafeNewStringUtf(e, resolved)
                   : nullptr;
    });
}
ENTRY(jlong, reliableBufferedAmount)(JNIEnv *, jclass, jlong h) {
    auto r = room(h);
    uint64_t bytes = 0;
    return r && cohavora_room_get_reliable_buffered_amount(r.raw_room(), &bytes) == COHAVORA_STATUS_OK
        ? static_cast<jlong>(bytes) : -1;
}
ENTRY(jstring, roomStatsJson)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        auto r = room(h);
        if (!r)
            return nullptr;
        cohavora_room_stats_snapshot_v2 snapV2{};
        snapV2.struct_size = sizeof(snapV2);
        if (cohavora_room_get_stats_snapshot_v2(r.raw_room(), &snapV2) != COHAVORA_STATUS_OK)
            return nullptr;
        const auto &snap = snapV2.base;
        std::ostringstream os;
        os.imbue(std::locale::classic());
        auto finiteOrNeg = [](double v) { return std::isfinite(v) ? v : -1.0; };
        auto finiteOrZero = [](double v) { return (std::isfinite(v) && v >= 0.0) ? v : 0.0; };
        const int32_t qualityTier = (snapV2.quality_tier == COHAVORA_QOS_TIER_UNKNOWN)
            ? -1 : static_cast<int32_t>(snapV2.quality_tier);
        os << '{'
           << "\"timestampMs\":" << snap.timestamp_ms
           << ",\"nativeTimestampMs\":" << snapV2.native_timestamp_ms
           << ",\"monotonicSampledMs\":" << snapV2.monotonic_sampled_ms
           << ",\"statsCachedReport\":" << (snapV2.stats_cached_report ? "true" : "false")
           << ",\"windowReady\":" << (snapV2.window_ready ? "true" : "false")
           << ",\"qualityTier\":" << qualityTier
           << ",\"rttMs\":" << std::fixed << std::setprecision(2) << finiteOrNeg(snap.rtt_ms)
           << ",\"jitterMs\":" << finiteOrNeg(snap.jitter_ms)
           << ",\"packetLossPercent\":" << finiteOrNeg(snap.packet_loss_percent)
           << ",\"windowPacketLossPercent\":" << finiteOrNeg(snapV2.window_packet_loss_percent)
           << ",\"totalBytesSent\":" << snap.total_bytes_sent
           << ",\"totalBytesReceived\":" << snap.total_bytes_received
           << ",\"uplinkKbps\":" << std::setprecision(2) << finiteOrNeg(snapV2.uplink_kbps)
           << ",\"downlinkKbps\":" << finiteOrNeg(snapV2.downlink_kbps)
           << ",\"availableOutgoingBitrateBps\":" << std::setprecision(1) << finiteOrNeg(snap.available_outgoing_bitrate_bps)
           << ",\"inboundPacketsReceived\":" << snap.inbound_packets_received
           << ",\"inboundPacketsLost\":" << snap.inbound_packets_lost
           << ",\"outboundPacketsSent\":" << snap.outbound_packets_sent
           << ",\"retransmittedPacketsSent\":" << snap.retransmitted_packets_sent
           << ",\"videoSendWidth\":" << snap.video_send_width
           << ",\"videoSendHeight\":" << snap.video_send_height
           << ",\"videoSendFps\":" << std::setprecision(1) << finiteOrZero(snap.video_send_fps)
           << ",\"videoRecvWidth\":" << snap.video_recv_width
           << ",\"videoRecvHeight\":" << snap.video_recv_height
           << ",\"videoRecvFps\":" << finiteOrZero(snap.video_recv_fps)
           << ",\"videoFreezeCount\":" << snap.video_freeze_count
           << ",\"videoFramesDropped\":" << snap.video_frames_dropped
           << ",\"audioJitterBufferDelayMs\":" << std::setprecision(2) << finiteOrNeg(snap.audio_jitter_buffer_delay_ms)
           << ",\"windowAudioJitterBufferDelayMs\":" << finiteOrNeg(snapV2.window_audio_jitter_buffer_delay_ms)
           << ",\"windowAudioConcealmentPercent\":" << finiteOrNeg(snapV2.window_audio_concealment_percent)
           << ",\"audioConcealedSamples\":" << snap.audio_concealed_samples
           << ",\"audioTotalSamples\":" << snap.audio_total_samples
           << ",\"powerEfficientEncoder\":" << (snap.power_efficient_encoder ? "true" : "false")
           << ",\"powerEfficientDecoder\":" << (snap.power_efficient_decoder ? "true" : "false")
           << ",\"peerConnectionCount\":" << snap.peer_connection_count
           << ",\"successfulPeerConnectionCount\":" << snap.successful_peer_connection_count
           << ",\"videoEncoderImpl\":";
        AppendJsonEscaped(os, snapV2.video_encoder_impl[0] != '\0' ? snapV2.video_encoder_impl : snap.video_encoder_impl);
        os << ",\"videoDecoderImpl\":";
        AppendJsonEscaped(os, snapV2.video_decoder_impl[0] != '\0' ? snapV2.video_decoder_impl : snap.video_decoder_impl);
        os << ",\"videoSendCodec\":";
        AppendJsonEscaped(os, snap.video_send_codec);
        os << ",\"videoRecvCodec\":";
        AppendJsonEscaped(os, snap.video_recv_codec);
        os << ",\"audioCodec\":";
        AppendJsonEscaped(os, snap.audio_codec);
        os << ",\"qualityLimitationReason\":";
        AppendJsonEscaped(os, snap.quality_limitation_reason);
        os << ",\"transportProtocol\":";
        AppendJsonEscaped(os, snap.transport_protocol);
        std::string pipelineV2;
        if (ReadPipelineLatencyV2Json(r.raw_room(), pipelineV2) && !pipelineV2.empty() && pipelineV2.front() == '[') {
            os << ",\"pipelineLatencyV2\":" << pipelineV2;
        }
        os << '}';
        const std::string json = os.str();
        return SafeNewStringUtf(e, json);
    });
}
ENTRY(void, videoFrameNotifyRendered)(JNIEnv *, jclass, jlong frame, jlong drawUs) {
    cohavora_video_frame_notify_rendered_v1(pointer<cohavora_video_frame>(frame), drawUs);
}
ENTRY(jint, setFrameTraceConfig)(JNIEnv *e, jclass, jlong h, jint mode,
                                 jint sample_interval_ms, jint diagnostic_duration_ms,
                                 jint max_bytes_per_sec, jboolean sfu_trailer_strip_verified,
                                 jobjectArray target_track_sids) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (sample_interval_ms < 0 || diagnostic_duration_ms < 0 || max_bytes_per_sec < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto r = room(h);
        if (!r) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::vector<std::string> owned_sids;
        std::vector<const char *> sid_ptrs;
        if (target_track_sids) {
            const jsize n = e->GetArrayLength(target_track_sids);
            if (e->ExceptionCheck() || n < 0 || n > 2) {
                ClearPendingJavaException(e);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            owned_sids.reserve(static_cast<size_t>(n));
            sid_ptrs.reserve(static_cast<size_t>(n));
            for (jsize i = 0; i < n; ++i) {
                auto jstr = static_cast<jstring>(e->GetObjectArrayElement(target_track_sids, i));
                if (e->ExceptionCheck() || !jstr) {
                    ClearPendingJavaException(e);
                    if (jstr) e->DeleteLocalRef(jstr);
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                owned_sids.push_back(JStringToUtf8(e, jstr));
                e->DeleteLocalRef(jstr);
            }
            for (const auto &s : owned_sids) {
                sid_ptrs.push_back(s.c_str());
            }
        }
        cohavora_frame_trace_config_v1 cfg{};
        cfg.struct_size = sizeof(cfg);
        cfg.mode = mode;
        cfg.sample_interval_ms = static_cast<uint32_t>(sample_interval_ms);
        cfg.diagnostic_duration_ms = static_cast<uint32_t>(diagnostic_duration_ms);
        cfg.max_bytes_per_sec = static_cast<uint32_t>(max_bytes_per_sec);
        cfg.sfu_trailer_strip_verified = (sfu_trailer_strip_verified == JNI_TRUE) ? 1u : 0u;
        cfg.target_track_count = static_cast<uint8_t>(sid_ptrs.size());
        cfg.target_track_sids = sid_ptrs.empty() ? nullptr : sid_ptrs.data();
        return cohavora_room_set_frame_trace_config_v1(r.raw_room(), &cfg);
    });
}
ENTRY(jstring, frameTraceSnapshotJson)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        auto r = room(h);
        if (!r) {
            return nullptr;
        }
        char stack_buf[32768]{};
        size_t required = 0;
        cohavora_status st = cohavora_room_get_frame_trace_snapshot_v1(
            r.raw_room(), stack_buf, sizeof(stack_buf), &required);
        if (st == COHAVORA_STATUS_OK) {
            return SafeNewStringUtf(e, stack_buf);
        }
        if (st == COHAVORA_STATUS_BUFFER_TOO_SMALL && required > 1 && required <= 512u * 1024u) {
            std::string buf(required, '\0');
            size_t actual_required = 0;
            if (cohavora_room_get_frame_trace_snapshot_v1(
                    r.raw_room(), buf.data(), buf.size(), &actual_required) == COHAVORA_STATUS_OK) {
                buf.resize(std::strlen(buf.c_str()));
                return SafeNewStringUtf(e, buf);
            }
        }
        return nullptr;
    });
}
ENTRY(jlong, videoFrameTraceId)(JNIEnv *, jclass, jlong frame) {
    auto *f = pointer<cohavora_video_frame>(frame);
    if (!f) {
        return 0;
    }
    cohavora_video_frame_metadata meta{};
    meta.struct_size = sizeof(meta);
    if (cohavora_video_frame_get_metadata(f, &meta) != COHAVORA_STATUS_OK ||
        !meta.has_frame_id || meta.frame_id == 0u) {
        return 0;
    }
    return static_cast<jlong>(meta.frame_id);
}
ENTRY(jint, reportFramePresentation)(
    JNIEnv *e, jclass, jlong h, jlong frameId, jint status, jint source,
    jlong presentId, jint presentRefreshCount, jint syncRefreshCount,
    jlong presentedAtSteadyUs, jstring trackSid) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INVALID_ARGUMENT, [&]() -> jint {
        auto r = room(h);
        if (!r || frameId <= 0 || frameId > 0xFFFFFFFFLL ||
            presentId < 0 || presentId > 0xFFFFFFFFLL ||
            presentRefreshCount < 0 || syncRefreshCount < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const std::string sid = trackSid ? JStringToUtf8(e, trackSid) : std::string();
        cohavora_frame_presentation_v1 pres{};
        pres.struct_size = sizeof(pres);
        pres.frame_id = static_cast<uint32_t>(frameId);
        pres.status = static_cast<int32_t>(status);
        pres.source = static_cast<int32_t>(source);
        pres.present_id = static_cast<uint32_t>(presentId);
        pres.present_refresh_count = static_cast<uint32_t>(presentRefreshCount);
        pres.sync_refresh_count = static_cast<uint32_t>(syncRefreshCount);
        pres.presented_at_steady_us = static_cast<int64_t>(presentedAtSteadyUs);
        pres.track_sid = sid.empty() ? nullptr : sid.c_str();
        return cohavora_room_report_frame_presentation_v1(r.raw_room(), &pres);
    });
}
ENTRY(jint, setEncoder)(JNIEnv *e, jclass, jstring name) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return cohavora_kernel_set_video_encoder_preference(JStringToUtf8(e, name).c_str());
    });
}
ENTRY(jstring, getEncoder)(JNIEnv *e, jclass) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        char value[128]{};
        return cohavora_kernel_get_video_encoder_preference(value, sizeof(value)) == COHAVORA_STATUS_OK
                   ? SafeNewStringUtf(e, value)
                   : nullptr;
    });
}
ENTRY(jboolean, hasE2ee)(JNIEnv *e, jclass) {
    return JniBoundary<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
        return cohavora_kernel_e2ee_backend_available() != 0;
    });
}
ENTRY(jint, enableE2ee)(JNIEnv *e, jclass, jlong h, jint type, jbyteArray key, jint index, jint ring,
                        jboolean shared) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        SensitiveKeyInput input(e, key);
        if (!input.ok() || (key && !input.raw()))
            return COHAVORA_STATUS_INTERNAL_ERROR;
        cohavora_e2ee_options opt{};
        opt.struct_size = sizeof(opt);
        opt.encryption_type = type;
        opt.shared_key = input.raw();
        opt.shared_key_len = input.size();
        opt.key_index = index;
        opt.key_ring_size = ring;
        opt.shared_key_mode = shared;
        auto r = room(h);
        return cohavora_room_e2ee_enable(r.raw_room(), &opt);
    });
}
ENTRY(jint, setKey)(JNIEnv *e, jclass, jlong h, jbyteArray key, jint index) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        SensitiveKeyInput input(e, key);
        if (!input.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        auto r = room(h);
        return cohavora_room_e2ee_set_shared_key(r.raw_room(), input.raw(), input.size(), index);
    });
}
ENTRY(jint, recoverSharedKey)(JNIEnv *e, jclass, jlong h, jbyteArray key, jlong expectedGeneration) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (!key)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        if (expectedGeneration <= 0)
            return COHAVORA_STATUS_INVALID_STATE;
        SensitiveKeyInput input(e, key);
        if (!input.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        auto r = room(h);
        return cohavora_room_e2ee_recover_shared_key(
            r.raw_room(), input.raw(), input.size(), static_cast<uint64_t>(expectedGeneration));
    });
}
ENTRY(jint, ratchetKey)(JNIEnv *e, jclass, jlong h, jint index, jbyteArray output) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (!output)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        const jsize out_len = e->GetArrayLength(output);
        if (e->ExceptionCheck() || out_len != 32) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        uint8_t key[32]{};
        struct WipeGuard {
            uint8_t *buf;
            size_t len;
            ~WipeGuard() { SecureZeroBytes(buf, len); }
        } wipe{key, sizeof(key)};
        size_t size = 0;
        auto r = room(h);
        auto status = cohavora_room_e2ee_ratchet_shared_key(r.raw_room(), index, key, sizeof(key), &size);
        if (status == COHAVORA_STATUS_OK) {
            e->SetByteArrayRegion(output, 0, static_cast<jsize>(size), reinterpret_cast<jbyte *>(key));
            if (e->ExceptionCheck()) {
                ClearPendingJavaException(e);
                return COHAVORA_STATUS_INTERNAL_ERROR;
            }
        }
        return status;
    });
}
ENTRY(jlongArray, encryptionStatus)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jlongArray>(e, nullptr, [&]() -> jlongArray {
        cohavora_e2ee_status status{};
        status.struct_size = sizeof(status);
        auto r = room(h);
        if (!r || cohavora_room_e2ee_get_status(r.raw_room(), &status) != COHAVORA_STATUS_OK)
            return nullptr;
        return longs(e, {status.backend_available, status.enabled, status.encryption_type,
                         jlong(status.policy_revision), jlong(status.install_epoch), status.active_track_count,
                         status.protected_track_count});
    });
}
ENTRY(jlong, createVideo)(JNIEnv *e, jclass, jlong h, jint width, jint height) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        auto rt = runtime(h);
        cohavora_video_source *source = nullptr;
        if (!rt || cohavora_video_source_create(rt.raw_runtime(), width, height, &source) != COHAVORA_STATUS_OK ||
            !source) {
            return 0;
        }
        RegisterLiveVideoSource(source);
        return reinterpret_cast<jlong>(source);
    });
}
ENTRY(jlong, createAudio)(JNIEnv *e, jclass, jlong h, jint rate, jint channels, jint queue) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        auto rt = runtime(h);
        cohavora_audio_source *source = nullptr;
        if (!rt || cohavora_audio_source_create(rt.raw_runtime(), rate, channels, queue, &source) != COHAVORA_STATUS_OK ||
            !source) {
            return 0;
        }
        RegisterLiveAudioSource(source);
        return reinterpret_cast<jlong>(source);
    });
}
ENTRY(void, destroyVideo)(JNIEnv *e, jclass, jlong h) {
    JniBoundaryVoid(e, [&]() {
        RetireLiveVideoSource(h);
    });
}
ENTRY(void, destroyAudio)(JNIEnv *e, jclass, jlong h) {
    JniBoundaryVoid(e, [&]() {
        RetireLiveAudioSource(h);
    });
}
ENTRY(jint, pushAudio)(JNIEnv *e, jclass, jlong h, jshortArray samples, jint rate, jint channels,
                       jint timeout) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto src = AcquireLiveAudioSource(h);
        if (!src || !samples || channels <= 0)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto length = e->GetArrayLength(samples);
        if (e->ExceptionCheck() || length <= 0 || length % channels) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto pcm = e->GetShortArrayElements(samples, nullptr);
        if (!pcm || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            if (pcm) e->ReleaseShortArrayElements(samples, pcm, JNI_ABORT);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        cohavora_audio_frame_view frame{sizeof(frame), pcm, size_t(length / channels), rate, channels};
        auto status = cohavora_audio_source_push_pcm(src.get(), &frame, timeout);
        e->ReleaseShortArrayElements(samples, pcm, JNI_ABORT);
        return status;
    });
}
namespace {
bool FillJniVideoMetadata(JNIEnv *e, jboolean has_ts, jlong user_ts, jboolean has_id, jint frame_id,
                          jbyteArray user_data, std::vector<uint8_t> &owned_data,
                          cohavora_video_frame_metadata &out, bool &has_meta) {
    has_meta = false;
    if (has_ts == JNI_FALSE && has_id == JNI_FALSE && !user_data) {
        return true;
    }
    owned_data.clear();
    if (user_data) {
        const jsize len = e->GetArrayLength(user_data);
        if (e->ExceptionCheck() || len < 0 || len > 232) {
            ClearPendingJavaException(e);
            return false;
        }
        if (len > 0) {
            owned_data.resize(static_cast<size_t>(len));
            e->GetByteArrayRegion(user_data, 0, len, reinterpret_cast<jbyte *>(owned_data.data()));
            if (e->ExceptionCheck()) {
                ClearPendingJavaException(e);
                return false;
            }
        }
    }
    out = {};
    out.struct_size = sizeof(out);
    out.has_user_timestamp_us = (has_ts == JNI_TRUE) ? 1u : 0u;
    out.has_frame_id = (has_id == JNI_TRUE) ? 1u : 0u;
    out.user_timestamp_us = static_cast<uint64_t>(user_ts);
    out.frame_id = static_cast<uint32_t>(frame_id);
    out.user_data_len = static_cast<uint32_t>(owned_data.size());
    out.user_data = owned_data.empty() ? nullptr : owned_data.data();
    has_meta = (out.has_user_timestamp_us != 0 || out.has_frame_id != 0 || out.user_data_len > 0);
    return true;
}

jint SubmitPushVideo(JNIEnv *e, jlong h, jint format, jint width, jint height, jint rotation,
                     jlong ts, jobjectArray planes, jintArray strides,
                     const cohavora_video_frame_metadata *metadata) {
    if (!planes || !strides || width <= 0 || height <= 0)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto count = e->GetArrayLength(planes);
    auto strides_len = !e->ExceptionCheck() ? e->GetArrayLength(strides) : 0;
    if (e->ExceptionCheck() || count < 1 || count > 3 || count != strides_len) {
        ClearPendingJavaException(e);
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    jint stride[3]{};
    e->GetIntArrayRegion(strides, 0, count, stride);
    if (e->ExceptionCheck()) {
        ClearPendingJavaException(e);
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    cohavora_video_frame_view frame{};
    frame.struct_size = sizeof(frame);
    frame.pixel_format = format;
    frame.width = width;
    frame.height = height;
    frame.rotation_degrees = rotation;
    frame.timestamp_us = ts;
    frame.plane_count = count;
    std::vector<jobject> local_buffers;
    local_buffers.reserve(count);
    auto release_locals = [&]() {
        for (jobject buf : local_buffers) {
            e->DeleteLocalRef(buf);
        }
    };
    for (int i = 0; i < count; ++i) {
        auto buffer = e->GetObjectArrayElement(planes, i);
        if (buffer)
            local_buffers.push_back(buffer);
        if (!buffer || stride[i] <= 0 || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            release_locals();
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto capacity = e->GetDirectBufferCapacity(buffer);
        auto addr = !e->ExceptionCheck() ? e->GetDirectBufferAddress(buffer) : nullptr;
        if (e->ExceptionCheck() || capacity <= 0 || capacity > UINT32_MAX || !addr) {
            ClearPendingJavaException(e);
            release_locals();
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        frame.planes[i].data = static_cast<const uint8_t *>(addr);
        frame.planes[i].stride_bytes = stride[i];
        frame.planes[i].byte_count = static_cast<uint32_t>(capacity);
    }
    auto src = AcquireLiveVideoSource(h);
    if (!src) {
        release_locals();
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    const auto status = cohavora_video_source_push_frame_with_metadata(
        src.get(), &frame, metadata);
    release_locals();
    return status;
}

jint SubmitPublishVideo(JNIEnv *e, jlong h, jlong source, jint kind, jstring name, jstring codec,
                        jboolean simulcast, jint frame_metadata_flags, jint encoder_backend,
                        jobject cb) {
    if (frame_metadata_flags < 0 || frame_metadata_flags > 7 ||
        encoder_backend < 0 || encoder_backend > COHAVORA_VIDEO_ENCODER_BACKEND_PRE_ENCODED) {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    auto src = AcquireLiveVideoSource(source);
    if (!src) {
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    }
    auto trackName = JStringToUtf8(e, name);
    auto videoCodec = JStringToUtf8(e, codec);
    cohavora_video_publish_options opt{
        sizeof(opt),
        kind,
        trackName.c_str(),
        videoCodec.c_str(),
        simulcast,
        static_cast<uint8_t>(frame_metadata_flags),
        static_cast<uint8_t>(encoder_backend),
        0};
    return async(e, h, cb, [&](auto *r, auto *ctx) {
        return cohavora_room_publish_video_track_async(r, src.get(), &opt,
                                                       published, ctx);
    });
}
} // namespace

ENTRY(jint, pushVideo)(JNIEnv *e, jclass, jlong h, jint format, jint width, jint height, jint rotation,
                       jlong ts, jobjectArray planes, jintArray strides) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return SubmitPushVideo(e, h, format, width, height, rotation, ts, planes, strides, nullptr);
    });
}
ENTRY(jint, pushVideoWithMetadata)(JNIEnv *e, jclass, jlong h, jint format, jint width, jint height,
                                   jint rotation, jlong ts, jobjectArray planes, jintArray strides,
                                   jboolean has_user_ts, jlong user_ts, jboolean has_frame_id,
                                   jint frame_id, jbyteArray user_data) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        std::vector<uint8_t> owned_data;
        cohavora_video_frame_metadata meta{};
        bool has_meta = false;
        if (!FillJniVideoMetadata(e, has_user_ts, user_ts, has_frame_id, frame_id, user_data,
                                  owned_data, meta, has_meta)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        return SubmitPushVideo(e, h, format, width, height, rotation, ts, planes, strides,
                               has_meta ? &meta : nullptr);
    });
}
ENTRY(jlong, createEncodedVideo)(JNIEnv *e, jclass, jlong rt, jint width, jint height, jstring codec) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        const auto codec_str = JStringToUtf8(e, codec);
        auto rt_access = runtime(rt);
        cohavora_video_source *source = nullptr;
        if (!rt_access ||
            cohavora_encoded_video_source_create(rt_access.raw_runtime(), width, height, codec_str.c_str(),
                                                 &source) != COHAVORA_STATUS_OK ||
            !source) {
            return 0;
        }
        RegisterLiveVideoSource(source);
        return reinterpret_cast<jlong>(source);
    });
}
ENTRY(jint, pushEncodedVideo)(JNIEnv *e, jclass, jlong h, jbyteArray data, jlong ts, jint rtp_ts,
                              jboolean is_key_frame, jint encoded_width, jint encoded_height,
                              jint rotation, jboolean has_user_ts, jlong user_ts,
                              jboolean has_frame_id, jint frame_id, jbyteArray user_data) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto src = AcquireLiveVideoSource(h);
        if (!src) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        Input encoded(e, data);
        if (!encoded.ok() || encoded.size == 0 || encoded.size > UINT32_MAX ||
            encoded_width < 0 || encoded_height < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::vector<uint8_t> owned_meta;
        cohavora_video_frame_metadata meta{};
        bool has_meta = false;
        if (!FillJniVideoMetadata(e, has_user_ts, user_ts, has_frame_id, frame_id, user_data,
                                  owned_meta, meta, has_meta)) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        cohavora_encoded_video_packet pkt{};
        pkt.struct_size = sizeof(pkt);
        pkt.rtp_timestamp = static_cast<uint32_t>(rtp_ts);
        pkt.data = encoded.raw();
        pkt.data_len = static_cast<uint32_t>(encoded.size);
        pkt.encoded_width = encoded_width;
        pkt.timestamp_us = ts;
        pkt.encoded_height = encoded_height;
        pkt.rotation_degrees = static_cast<uint32_t>(rotation);
        pkt.is_key_frame = (is_key_frame == JNI_TRUE) ? 1u : 0u;
        pkt.metadata = has_meta ? &meta : nullptr;
        return cohavora_encoded_video_source_push(src.get(), &pkt);
    });
}
ENTRY(jobject, takeEncodedVideoFeedback)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jobject>(e, nullptr, [&]() -> jobject {
        auto src = AcquireLiveVideoSource(h);
        if (!src) {
            return nullptr;
        }
        cohavora_encoded_video_feedback fb{};
        fb.struct_size = sizeof(fb);
        if (cohavora_encoded_video_source_take_feedback(src.get(), &fb) !=
            COHAVORA_STATUS_OK) {
            return nullptr;
        }
        jclass cls = e->FindClass("com/cohavora/kernel/KernelV1$EncodedVideoFeedback");
        jmethodID ctor = (cls && !e->ExceptionCheck()) ? e->GetMethodID(cls, "<init>", "(ZZIZD)V") : nullptr;
        jobject obj = (cls && ctor && !e->ExceptionCheck())
            ? e->NewObject(cls, ctor,
                           static_cast<jboolean>(fb.request_key_frame != 0 ? JNI_TRUE : JNI_FALSE),
                           static_cast<jboolean>(fb.has_target_bitrate_bps != 0 ? JNI_TRUE : JNI_FALSE),
                           static_cast<jint>(fb.target_bitrate_bps),
                           static_cast<jboolean>(fb.has_target_fps != 0 ? JNI_TRUE : JNI_FALSE),
                           static_cast<jdouble>(fb.target_fps))
            : nullptr;
        if (cls) e->DeleteLocalRef(cls);
        if (e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            if (obj) e->DeleteLocalRef(obj);
            return nullptr;
        }
        return obj;
    });
}
ENTRY(jint, publishVideo)(JNIEnv *e, jclass, jlong h, jlong source, jint kind, jstring name, jstring codec,
                          jboolean simulcast, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return SubmitPublishVideo(e, h, source, kind, name, codec, simulcast, 0,
                                  COHAVORA_VIDEO_ENCODER_BACKEND_DEFAULT, cb);
    });
}
ENTRY(jint, publishVideoEx)(JNIEnv *e, jclass, jlong h, jlong source, jint kind, jstring name, jstring codec,
                            jboolean simulcast, jint frame_metadata_flags, jint encoder_backend, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return SubmitPublishVideo(e, h, source, kind, name, codec, simulcast,
                                  frame_metadata_flags, encoder_backend, cb);
    });
}
ENTRY(jint, publishAudio)(JNIEnv *e, jclass, jlong h, jlong source, jint kind, jstring name, jstring codec,
                          jint bitrate, jboolean dtx, jboolean red, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto src = AcquireLiveAudioSource(source);
        if (!src) return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto trackName = JStringToUtf8(e, name);
        auto audioCodec = JStringToUtf8(e, codec);
        cohavora_audio_publish_options opt{sizeof(opt), kind, trackName.c_str(), audioCodec.c_str(), bitrate, dtx,
                                           red,         {}};
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_publish_audio_track_async(r, src.get(), &opt,
                                                           published, ctx);
        });
    });
}
ENTRY(jint, unpublish)(JNIEnv *e, jclass, jlong h, jstring sid, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto id = JStringToUtf8(e, sid);
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_unpublish_track_async(r, id.c_str(), unpublished, ctx);
        });
    });
}
ENTRY(jint, setLocalTrackMuted)(JNIEnv *e, jclass, jlong h, jstring sid, jboolean muted, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        const auto id = JStringToUtf8(e, sid);
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_set_local_track_muted_async(r, id.c_str(), muted != JNI_FALSE, unpublished, ctx);
        });
    });
}
ENTRY(void, muteAudioOnReconnect)(JNIEnv *e, jclass, jlong source) {
    JniBoundaryVoid(e, [&]() {
        auto src = AcquireLiveAudioSource(source);
        if (!src) return;
        cohavora_audio_source_mute_on_reconnect(src.get());
    });
}
ENTRY(jint, setLocalAudioMuted)(JNIEnv *e, jclass, jlong h, jlong source, jboolean muted, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto src = AcquireLiveAudioSource(source);
        if (!src) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_set_local_audio_muted_async(r, src.get(),
                                                             muted != JNI_FALSE, unpublished, ctx);
        });
    });
}
ENTRY(void, muteVideoOnReconnect)(JNIEnv *e, jclass, jlong source) {
    JniBoundaryVoid(e, [&]() {
        auto src = AcquireLiveVideoSource(source);
        if (!src) return;
        cohavora_video_source_mute_on_reconnect(src.get());
    });
}
ENTRY(jint, setLocalVideoMuted)(JNIEnv *e, jclass, jlong h, jlong source, jboolean muted, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto src = AcquireLiveVideoSource(source);
        if (!src) return COHAVORA_STATUS_INVALID_ARGUMENT;
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_set_local_video_muted_async(r, src.get(),
                                                             muted != JNI_FALSE, unpublished, ctx);
        });
    });
}
ENTRY(jint, setAudioOutputMuted)(JNIEnv *e, jclass, jlong h, jboolean muted) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto r = room(h);
        return cohavora_room_set_audio_output_muted(r.raw_room(), muted != JNI_FALSE ? 1 : 0);
    });
}
ENTRY(jboolean, isAudioOutputMuted)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
        auto r = room(h);
        uint8_t out = 0;
        if (!r || cohavora_room_is_audio_output_muted(r.raw_room(), &out) != COHAVORA_STATUS_OK) {
            return JNI_FALSE;
        }
        return out != 0 ? JNI_TRUE : JNI_FALSE;
    });
}
ENTRY(jlong, copyAsI420)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(cohavora_video_frame_copy_i420(pointer<cohavora_video_frame>(h)));
    });
}
ENTRY(jlong, retainFrame)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(cohavora_video_frame_retain(pointer<cohavora_video_frame>(h)));
    });
}
ENTRY(void, releaseFrame)(JNIEnv *e, jclass, jlong h, jint kind, jlong value, jlong handle, jint fd) {
    JniBoundaryVoid(e, [&]() {
        lk_native_sync_token sync{sizeof(sync), uint32_t(kind), uint64_t(value), uintptr_t(handle), fd, 0};
        cohavora_video_frame_release_with_sync(pointer<cohavora_video_frame>(h), kind ? &sync : nullptr);
    });
}
ENTRY(jlongArray, frameInfo)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jlongArray>(e, nullptr, [&]() -> jlongArray {
        cohavora_video_frame_view f{};
        f.struct_size = sizeof(f);
        if (cohavora_video_frame_get_view(pointer<cohavora_video_frame>(h), &f) != COHAVORA_STATUS_OK)
            return nullptr;
        return longs(e, {f.pixel_format, f.width, f.height, f.rotation_degrees, f.color_matrix, f.color_range,
                         f.timestamp_us, f.plane_count, f.planes[0].stride_bytes, f.planes[1].stride_bytes,
                         f.planes[2].stride_bytes});
    });
}
ENTRY(jlongArray, nativeFrameInfo)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jlongArray>(e, nullptr, [&]() -> jlongArray {
        cohavora_video_frame_view f{};
        f.struct_size = sizeof(f);
        if (cohavora_video_frame_get_view(pointer<cohavora_video_frame>(h), &f) != COHAVORA_STATUS_OK ||
            !f.has_native_descriptor)
            return nullptr;
        auto &d = f.native_descriptor;
        return longs(e, {d.frame_kind, d.path, jlong(d.native_handle), jlong(d.allocation_id),
                         d.ready_sync.sync_kind, jlong(d.ready_sync.value), jlong(d.ready_sync.handle),
                         d.ready_sync.fd});
    });
}
ENTRY(jobject, frameMetadata)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jobject>(e, nullptr, [&]() -> jobject {
        cohavora_video_frame_metadata meta{};
        meta.struct_size = sizeof(meta);
        if (cohavora_video_frame_get_metadata(pointer<cohavora_video_frame>(h), &meta) !=
            COHAVORA_STATUS_OK) {
            return nullptr;
        }
        jbyteArray user_data = meta.user_data_len > 0
            ? bytes(e, meta.user_data, meta.user_data_len)
            : nullptr;
        if (meta.user_data_len > 0 && !user_data) {
            return nullptr;
        }
        jclass cls = e->FindClass("com/cohavora/kernel/KernelV1$VideoFrameMetadata");
        jmethodID ctor = (cls && !e->ExceptionCheck()) ? e->GetMethodID(cls, "<init>", "(ZJZI[B)V") : nullptr;
        jobject obj = (cls && ctor && !e->ExceptionCheck())
            ? e->NewObject(cls, ctor,
                           static_cast<jboolean>(meta.has_user_timestamp_us != 0 ? JNI_TRUE : JNI_FALSE),
                           static_cast<jlong>(meta.user_timestamp_us),
                           static_cast<jboolean>(meta.has_frame_id != 0 ? JNI_TRUE : JNI_FALSE),
                           static_cast<jint>(meta.frame_id),
                           user_data)
            : nullptr;
        if (user_data) e->DeleteLocalRef(user_data);
        if (cls) e->DeleteLocalRef(cls);
        if (e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            if (obj) e->DeleteLocalRef(obj);
            return nullptr;
        }
        return obj;
    });
}
ENTRY(jbyteArray, copyPlane)(JNIEnv *e, jclass, jlong h, jint index) {
    return JniBoundary<jbyteArray>(e, nullptr, [&]() -> jbyteArray {
        cohavora_video_frame_view f{};
        f.struct_size = sizeof(f);
        if (cohavora_video_frame_get_view(pointer<cohavora_video_frame>(h), &f) != COHAVORA_STATUS_OK ||
            index < 0 || index >= 3 || unsigned(index) >= f.plane_count)
            return nullptr;
        return bytes(e, f.planes[index].data, f.planes[index].byte_count);
    });
}
ENTRY(jint, copyPlaneInto)(JNIEnv *e, jclass, jlong h, jint index, jobject destination) {
    return JniBoundary<jint>(e, -1, [&]() -> jint {
        if (!e || !destination)
            return -1;
        void *dst = e->GetDirectBufferAddress(destination);
        const jlong cap = e->GetDirectBufferCapacity(destination);
        if (e->ExceptionCheck() || !dst || cap <= 0) {
            ClearPendingJavaException(e);
            return -1;
        }
        cohavora_video_frame_view f{};
        f.struct_size = sizeof(f);
        if (cohavora_video_frame_get_view(pointer<cohavora_video_frame>(h), &f) != COHAVORA_STATUS_OK ||
            index < 0 || index >= 3 || unsigned(index) >= f.plane_count)
            return -1;
        const auto &plane = f.planes[index];
        if (!plane.data || plane.byte_count == 0 ||
            plane.byte_count > static_cast<size_t>(cap) ||
            plane.byte_count > static_cast<size_t>(INT32_MAX))
            return -1;
        std::memcpy(dst, plane.data, plane.byte_count);
        return static_cast<jint>(plane.byte_count);
    });
}
ENTRY(jint, sendPacket)(JNIEnv *e, jclass, jlong h, jstring topic, jbyteArray payload, jboolean reliable,
                        jobjectArray destinations) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        Input data(e, payload);
        if (!data.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        auto channel = JStringToUtf8(e, topic);
        auto count = destinations ? e->GetArrayLength(destinations) : 0;
        if (e->ExceptionCheck() || count < 0) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        std::vector<std::string> ids(count);
        std::vector<const char *> refs(count);
        for (jsize i = 0; i < count; ++i) {
            auto name = static_cast<jstring>(e->GetObjectArrayElement(destinations, i));
            if (e->ExceptionCheck()) {
                if (name) e->DeleteLocalRef(name);
                ClearPendingJavaException(e);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            ids[i] = JStringToUtf8(e, name);
            if (name) e->DeleteLocalRef(name);
            if (ids[i].empty())
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            refs[i] = ids[i].c_str();
        }
        cohavora_data_publish_options opt{sizeof(opt), channel.c_str(), refs.data(), refs.size(), reliable, {}};
        auto r = room(h);
        return cohavora_room_publish_data(r.raw_room(), &opt, data.raw(), data.size);
    });
}
ENTRY(jint, sendText)(JNIEnv *e, jclass, jlong h, jstring topic, jbyteArray payload) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        Input data(e, payload);
        if (!data.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        const auto topic_str = JStringToUtf8(e, topic);
        auto r = room(h);
        return cohavora_room_send_text(r.raw_room(), topic_str.c_str(), data.chars(), data.size);
    });
}
ENTRY(jint, prepareCaptionAgent)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto r = room(h);
        return cohavora_room_prepare_caption_agent(r.raw_room());
    });
}
ENTRY(jint, setRemoteAudioPcmEnabled)(JNIEnv *e, jclass, jlong h, jboolean enabled) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto r = room(h);
        return cohavora_room_set_remote_audio_pcm_enabled(r.raw_room(), enabled == JNI_TRUE ? 1u : 0u);
    });
}
ENTRY(jboolean, hasRemoteParticipant)(JNIEnv *e, jclass, jlong h, jstring identity, jstring participant_sid) {
    return JniBoundary<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
        if (!identity || !participant_sid) return JNI_FALSE;
        const auto id = JStringToUtf8(e, identity);
        if (id.empty() || id.find('\0') != std::string::npos || e->ExceptionCheck()) return JNI_FALSE;
        const auto sid = JStringToUtf8(e, participant_sid);
        if (sid.empty() || sid.find('\0') != std::string::npos || e->ExceptionCheck()) return JNI_FALSE;
        auto r = room(h);
        return cohavora_room_has_remote_participant_v1(r.raw_room(), id.c_str(), sid.c_str()) ? JNI_TRUE : JNI_FALSE;
    });
}
ENTRY(jint, setParticipantVolume)(JNIEnv *e, jclass, jlong h, jstring identity, jdouble volume) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (!identity)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        const auto id_str = JStringToUtf8(e, identity);
        if (id_str.empty())
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto r = room(h);
        return cohavora_room_set_participant_volume(r.raw_room(), id_str.c_str(), static_cast<double>(volume));
    });
}
ENTRY(jint, setParticipantMuted)(JNIEnv *e, jclass, jlong h, jstring identity, jboolean muted) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (!identity)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        const auto id_str = JStringToUtf8(e, identity);
        if (id_str.empty())
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto r = room(h);
        return cohavora_room_set_participant_muted(r.raw_room(), id_str.c_str(), muted == JNI_TRUE ? 1u : 0u);
    });
}
ENTRY(jint, publishTranslatedAgentCaption)(JNIEnv *e, jclass, jlong h, jstring speaker, jstring track,
                                           jstring segment, jstring text, jstring language, jboolean final,
                                           jboolean translated, jstring sourceText, jstring sourceLanguage) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        const auto who = JStringToUtf8(e, speaker);
        const auto sid = JStringToUtf8(e, track);
        const auto id = JStringToUtf8(e, segment);
        const auto body = JStringToUtf8(e, text);
        const auto lang = JStringToUtf8(e, language);
        const auto src = JStringToUtf8(e, sourceText);
        const auto srcLang = JStringToUtf8(e, sourceLanguage);
        auto r = room(h);
        return cohavora_room_publish_agent_caption_ex(
            r.raw_room(), who.c_str(), sid.c_str(), id.c_str(), body.c_str(), lang.c_str(),
            final == JNI_TRUE, translated == JNI_TRUE, src.c_str(), srcLang.c_str());
    });
}
ENTRY(jint, publishDtmf)(JNIEnv *e, jclass, jlong h, jint code, jstring digit, jobjectArray destinations) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (code < 0)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        const auto d_str = JStringToUtf8(e, digit);
        std::vector<std::string> dest_strs;
        std::vector<const char *> dest_ptrs;
        if (destinations) {
            dest_strs = JStringArrayToVector(e, destinations);
            if (e->ExceptionCheck()) {
                ClearPendingJavaException(e);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            dest_ptrs.reserve(dest_strs.size());
            for (const auto &s : dest_strs) {
                dest_ptrs.push_back(s.c_str());
            }
        }
        auto r = room(h);
        return cohavora_room_publish_dtmf(
            r.raw_room(),
            static_cast<uint32_t>(code),
            digit ? d_str.c_str() : nullptr,
            dest_ptrs.empty() ? nullptr : dest_ptrs.data(),
            dest_ptrs.size());
    });
}
ENTRY(jint, publishDataTrack)(JNIEnv *e, jclass, jlong h, jstring name, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto id = JStringToUtf8(e, name);
        cohavora_data_track_publish_options opt{sizeof(opt), id.c_str()};
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_publish_data_track_async(r, &opt, trackPublished, ctx);
        });
    });
}
ENTRY(jint, pushDataTrack)(JNIEnv *e, jclass, jlong h, jbyteArray payload, jboolean hasTime,
                           jlong timestamp) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        Input data(e, payload);
        if (!data.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        return cohavora_data_track_try_push(pointer<cohavora_local_data_track>(h), data.raw(), data.size, hasTime,
                                            timestamp);
    });
}
ENTRY(jstring, dataTrackSid)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        char sid[256]{};
        return cohavora_data_track_sid(pointer<cohavora_local_data_track>(h), sid, sizeof(sid)) ==
                       COHAVORA_STATUS_OK
                   ? SafeNewStringUtf(e, sid)
                   : nullptr;
    });
}
ENTRY(void, unpublishDataTrack)(JNIEnv *e, jclass, jlong h) {
    JniBoundaryVoid(e, [&]() {
        cohavora_data_track_unpublish(pointer<cohavora_local_data_track>(h));
    });
}
ENTRY(void, destroyDataTrack)(JNIEnv *e, jclass, jlong h) {
    JniBoundaryVoid(e, [&]() {
        cohavora_data_track_destroy(pointer<cohavora_local_data_track>(h));
    });
}
ENTRY(jint, subscribeDataTrack)(JNIEnv *e, jclass, jlong h, jstring sid, jint buffer_size,
                              jboolean has_target_fps, jdouble target_fps,
                              jint max_partial_frames, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (buffer_size < 0 || max_partial_frames < 0)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto room_access = AcquireLiveRoom(h);
        auto *owner = room_access.get();
        auto *r = room_access.raw_room();
        if (!owner || !r || !owner->events)
            return COHAVORA_STATUS_INVALID_STATE;
        auto track_sid = JStringToUtf8(e, sid);
        cohavora_data_track_subscribe_options opt{};
        opt.struct_size = sizeof(opt);
        opt.buffer_size = static_cast<uint32_t>(buffer_size > 0 ? (std::min)(buffer_size, static_cast<jint>(kMaxInFlightDataTrackFrames)) : static_cast<jint>(kMaxInFlightDataTrackFrames));
        opt.has_target_fps = (has_target_fps == JNI_TRUE) ? 1u : 0u;
        opt.max_partial_frames = max_partial_frames > 0
            ? (std::min)(static_cast<uint32_t>(max_partial_frames), kMaxInFlightDataTrackFrames)
            : kMaxInFlightDataTrackFrames;
        opt.target_fps = target_fps;
        return asyncWithRoom(e, room_access, cb, [&](auto *room_ptr, auto *ctx) {
            return cohavora_room_subscribe_data_track_async_v2(
                room_ptr, track_sid.c_str(), &opt,
                &remoteDataTrackFrame, &remoteDataTrackClosed, owner,
                &remoteTrackSubscribed, ctx);
        });
    });
}
ENTRY(jlong, remoteDataTrackSubscriptionId)(JNIEnv *e, jclass, jlong stream_h) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        return static_cast<jlong>(cohavora_remote_data_track_subscription_id_v1(
            pointer<cohavora_remote_data_track_stream>(stream_h)));
    });
}
ENTRY(jboolean, isRemoteDataTrackCurrent)(JNIEnv *e, jclass, jlong stream_h) {
    return JniBoundary<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
        return cohavora_remote_data_track_is_current_v1(pointer<cohavora_remote_data_track_stream>(stream_h))
            ? JNI_TRUE : JNI_FALSE;
    });
}
ENTRY(jint, setRemoteDataTrackPipelineOptions)(JNIEnv *e, jclass, jlong stream_h, jint max_partial_frames) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (max_partial_frames <= 0)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        return cohavora_remote_data_track_set_pipeline_options(
            pointer<cohavora_remote_data_track_stream>(stream_h),
            static_cast<uint32_t>(max_partial_frames));
    });
}
ENTRY(void, closeRemoteDataTrack)(JNIEnv *e, jclass, jlong stream_h) {
    JniBoundaryVoid(e, [&]() {
        cohavora_remote_data_track_close(pointer<cohavora_remote_data_track_stream>(stream_h));
    });
}
ENTRY(void, destroyRemoteDataTrack)(JNIEnv *e, jclass, jlong stream_h) {
    JniBoundaryVoid(e, [&]() {
        cohavora_remote_data_track_destroy(pointer<cohavora_remote_data_track_stream>(stream_h));
    });
}
ENTRY(jint, registerRpc)(JNIEnv *e, jclass, jlong h, jstring name) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(h);
        auto *owner = room_access.get();
        auto *r = room_access.raw_room();
        if (!owner || !r || !owner->events)
            return COHAVORA_STATUS_INVALID_STATE;
        const auto method_name = JStringToUtf8(e, name);
        return cohavora_room_register_rpc_method_v2(r, method_name.c_str(), rpc, owner);
    });
}
ENTRY(jint, unregisterRpc)(JNIEnv *e, jclass, jlong h, jstring name) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        const auto method_name = JStringToUtf8(e, name);
        auto r = room(h);
        return cohavora_room_unregister_rpc_method(r.raw_room(), method_name.c_str());
    });
}
ENTRY(jint, performRpcV2)(JNIEnv *e, jclass, jlong h, jstring who, jstring name, jbyteArray payload,
                          jint timeout, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (timeout < 0)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto room_access = AcquireLiveRoom(h);
        auto *owner = room_access.get();
        auto *r = room_access.raw_room();
        if (!owner || !r || !cb)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto destination = JStringToUtf8(e, who);
        auto method = JStringToUtf8(e, name);
        Input data(e, payload);
        if (!data.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        auto cls = e->GetObjectClass(cb);
        auto mid = (cls && !e->ExceptionCheck())
            ? e->GetMethodID(cls, "onRpcResult", "(II[B[B" STR ")V")
            : nullptr;
        if (cls)
            e->DeleteLocalRef(cls);
        if (!mid || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto ref = e->NewGlobalRef(cb);
        if (!ref || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        auto *ctx = new CompletionContext{owner, ref, mid};
        {
            std::lock_guard lock(owner->completions_mutex);
            owner->pending_completions.push_back(ctx);
        }
        const cohavora_status st = cohavora_room_perform_rpc_v2_async(
            r, destination.c_str(), method.c_str(), data.chars(), data.size,
            static_cast<uint32_t>(timeout), &rpcDoneV2, ctx);
        if (st != COHAVORA_STATUS_OK)
            ReleaseRoomCompletion(ctx, e);
        return static_cast<jint>(st);
    });
}
ENTRY(jlong, capabilities)(JNIEnv *e, jclass) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        return static_cast<jlong>(cohavora_kernel_capabilities());
    });
}
namespace {
struct OwnedIceServerStorage {
    std::vector<std::string> urls;
    std::vector<const char *> url_ptrs;
    std::string username;
    std::string credential;
    ~OwnedIceServerStorage() {
        if (!credential.empty()) {
            SecureZeroBytes(credential.data(), credential.size());
        }
    }
};

jint SubmitConnectAsync(JNIEnv *e, jlong h, jstring url, jstring token, jint timeout_ms,
                        jboolean auto_subscribe, jboolean allow_insecure, jboolean signaling_only,
                        bool has_extended, jboolean adaptive_stream, jboolean auto_subscribe_data_track,
                        jboolean enable_packet_trailer, jobject rtc_config_obj, jobject completion) {
    auto room_access = AcquireLiveRoom(h);
    auto *wrapper = room_access.get();
    auto *r = room_access.raw_room();
    if (!wrapper || !r) return COHAVORA_STATUS_INVALID_ARGUMENT;

    const std::string url_str = JStringToUtf8(e, url);
    const std::string token_str = JStringToUtf8(e, token);

    cohavora_rtc_config c_rtc{};
    std::vector<OwnedIceServerStorage> server_storage;
    std::vector<cohavora_ice_server> c_servers;
    bool has_rtc = false;

    if (rtc_config_obj) {
        if (e->PushLocalFrame(16) != JNI_OK) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        jclass rtc_cls = e->GetObjectClass(rtc_config_obj);
        jfieldID f_servers = rtc_cls ? e->GetFieldID(rtc_cls, "iceServers", "[Lcom/cohavora/kernel/KernelV1$IceServer;") : nullptr;
        jfieldID f_transport = rtc_cls ? e->GetFieldID(rtc_cls, "iceTransportType", "I") : nullptr;
        jfieldID f_gather = rtc_cls ? e->GetFieldID(rtc_cls, "continualGatheringPolicy", "I") : nullptr;
        jfieldID f_relay = rtc_cls ? e->GetFieldID(rtc_cls, "forceRelay", "Z") : nullptr;
        if (!f_servers || !f_transport || !f_gather || !f_relay || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            e->PopLocalFrame(nullptr);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        c_rtc.struct_size = sizeof(c_rtc);
        c_rtc.ice_transport_type = e->GetIntField(rtc_config_obj, f_transport);
        c_rtc.continual_gathering_policy = e->GetIntField(rtc_config_obj, f_gather);
        c_rtc.force_relay = (e->GetBooleanField(rtc_config_obj, f_relay) == JNI_TRUE) ? 1u : 0u;
        auto servers_arr = static_cast<jobjectArray>(e->GetObjectField(rtc_config_obj, f_servers));
        if (e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            e->PopLocalFrame(nullptr);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        if (servers_arr) {
            const jsize count = e->GetArrayLength(servers_arr);
            if (e->ExceptionCheck() || count < 0 || count > 32) {
                ClearPendingJavaException(e);
                e->PopLocalFrame(nullptr);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            server_storage.resize(static_cast<size_t>(count));
            c_servers.resize(static_cast<size_t>(count));
            jclass srv_cls = e->FindClass("com/cohavora/kernel/KernelV1$IceServer");
            jfieldID f_urls = srv_cls ? e->GetFieldID(srv_cls, "urls", "[Ljava/lang/String;") : nullptr;
            jfieldID f_user = srv_cls ? e->GetFieldID(srv_cls, "username", STR) : nullptr;
            jfieldID f_cred = srv_cls ? e->GetFieldID(srv_cls, "credential", STR) : nullptr;
            if (!srv_cls || !f_urls || !f_user || !f_cred || e->ExceptionCheck()) {
                ClearPendingJavaException(e);
                e->PopLocalFrame(nullptr);
                return COHAVORA_STATUS_INVALID_ARGUMENT;
            }
            for (jsize i = 0; i < count; ++i) {
                if (e->PushLocalFrame(8) != JNI_OK) {
                    ClearPendingJavaException(e);
                    e->PopLocalFrame(nullptr);
                    return COHAVORA_STATUS_INTERNAL_ERROR;
                }
                jobject srv_obj = e->GetObjectArrayElement(servers_arr, i);
                if (!srv_obj || e->ExceptionCheck()) {
                    ClearPendingJavaException(e);
                    e->PopLocalFrame(nullptr);
                    e->PopLocalFrame(nullptr);
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                auto urls_arr = static_cast<jobjectArray>(e->GetObjectField(srv_obj, f_urls));
                auto user_str = static_cast<jstring>(e->GetObjectField(srv_obj, f_user));
                auto cred_str = static_cast<jstring>(e->GetObjectField(srv_obj, f_cred));
                if (e->ExceptionCheck()) {
                    ClearPendingJavaException(e);
                    e->PopLocalFrame(nullptr);
                    e->PopLocalFrame(nullptr);
                    return COHAVORA_STATUS_INVALID_ARGUMENT;
                }
                auto &store = server_storage[static_cast<size_t>(i)];
                store.urls = JStringArrayToVector(e, urls_arr);
                store.url_ptrs.reserve(store.urls.size());
                for (const auto &u : store.urls) store.url_ptrs.push_back(u.c_str());
                store.username = JStringToUtf8(e, user_str);
                store.credential = JStringToUtf8(e, cred_str);

                auto &cs = c_servers[static_cast<size_t>(i)];
                cs.struct_size = sizeof(cs);
                cs.url_count = static_cast<uint32_t>(store.url_ptrs.size());
                cs.urls = store.url_ptrs.empty() ? nullptr : store.url_ptrs.data();
                cs.username = store.username.empty() ? nullptr : store.username.c_str();
                cs.credential = store.credential.empty() ? nullptr : store.credential.c_str();
                e->PopLocalFrame(nullptr);
            }
            c_rtc.ice_server_count = static_cast<uint32_t>(c_servers.size());
            c_rtc.ice_servers = c_servers.empty() ? nullptr : c_servers.data();
        }
        e->PopLocalFrame(nullptr);
        has_rtc = true;
    }

    CompletionContext *comp_ctx = nullptr;
    if (completion) {
        jclass cls = e->GetObjectClass(completion);
        jmethodID mid = (cls && !e->ExceptionCheck())
            ? e->GetMethodID(cls, "onComplete", "(ILjava/lang/String;)V")
            : nullptr;
        if (cls) e->DeleteLocalRef(cls);
        if (!mid || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        jobject cb_ref = e->NewGlobalRef(completion);
        if (!cb_ref || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            if (cb_ref) e->DeleteGlobalRef(cb_ref);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        comp_ctx = new CompletionContext();
        comp_ctx->owner = wrapper;
        comp_ctx->callback_ref = cb_ref;
        comp_ctx->on_complete = mid;
        std::lock_guard lock(wrapper->completions_mutex);
        wrapper->pending_completions.push_back(comp_ctx);
    }

    cohavora_connect_options opts{};
    opts.struct_size = sizeof(opts);
    opts.url = url_str.c_str();
    opts.token = token_str.c_str();
    opts.connect_timeout_ms = timeout_ms > 0 ? static_cast<uint32_t>(timeout_ms) : 0;
    opts.auto_subscribe = (auto_subscribe == JNI_TRUE) ? 1 : 0;
    opts.allow_insecure_transport = (allow_insecure == JNI_TRUE) ? 1 : 0;
    opts.signaling_only = (signaling_only == JNI_TRUE) ? 1 : 0;
    if (has_extended) {
        opts.adaptive_stream = (adaptive_stream == JNI_TRUE) ? 1 : 0;
        opts.auto_subscribe_data_track = (auto_subscribe_data_track == JNI_TRUE) ? 1 : 0;
        opts.has_extended_options = 1u;
        opts.enable_packet_trailer = (enable_packet_trailer == JNI_TRUE) ? 1 : 0;
    }
    opts.rtc_config = has_rtc ? &c_rtc : nullptr;

    const cohavora_status status = cohavora_room_connect_async(
        r,
        &opts,
        comp_ctx ? &connectComplete : nullptr,
        comp_ctx);
    if (status != COHAVORA_STATUS_OK && comp_ctx) {
        ReleaseRoomCompletion(comp_ctx, e);
    }
    return static_cast<jint>(status);
}
} // namespace

ENTRY(jint, connectAsync)(JNIEnv *e, jclass, jlong h, jstring url, jstring token, jint timeout_ms,
                          jboolean auto_subscribe, jboolean allow_insecure, jboolean signaling_only,
                          jobject completion) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return SubmitConnectAsync(e, h, url, token, timeout_ms, auto_subscribe, allow_insecure,
                                  signaling_only, false, JNI_FALSE, JNI_FALSE, JNI_FALSE, nullptr, completion);
    });
}
ENTRY(jint, connectAsyncWithConfig)(JNIEnv *e, jclass, jlong h, jstring url, jstring token, jint timeout_ms,
                                    jboolean auto_subscribe, jboolean allow_insecure, jboolean signaling_only,
                                    jboolean adaptive_stream, jboolean auto_subscribe_data_track,
                                    jobject rtc_config, jobject completion) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return SubmitConnectAsync(e, h, url, token, timeout_ms, auto_subscribe, allow_insecure,
                                  signaling_only, true, adaptive_stream, auto_subscribe_data_track,
                                  JNI_FALSE, rtc_config, completion);
    });
}
ENTRY(jint, connectAsyncV2)(JNIEnv *e, jclass, jlong h, jstring url, jstring token, jint timeout_ms,
                            jboolean auto_subscribe, jboolean allow_insecure, jboolean signaling_only,
                            jboolean adaptive_stream, jboolean auto_subscribe_data_track,
                            jboolean enable_packet_trailer, jobject rtc_config, jobject completion) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return SubmitConnectAsync(e, h, url, token, timeout_ms, auto_subscribe, allow_insecure,
                                  signaling_only, true, adaptive_stream, auto_subscribe_data_track,
                                  enable_packet_trailer, rtc_config, completion);
    });
}
ENTRY(jint, configureRemoteMediaPlan)(JNIEnv *e, jclass, jlong h, jint video_budget,
                                      jint default_grid_page_size, jint sidebar_limit,
                                      jint coalesce_window_ms) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto room_access = AcquireLiveRoom(h);
        auto *owner = room_access.get();
        auto *r = room_access.raw_room();
        if (!owner || !r || !owner->events)
            return COHAVORA_STATUS_INVALID_STATE;
        if (!ensureRemoteMediaJniCache(e))
            return COHAVORA_STATUS_INTERNAL_ERROR;
        cohavora_remote_media_plan_config cfg{};
        cfg.struct_size = sizeof(cfg);
        cfg.video_budget = video_budget > 0 ? static_cast<uint32_t>(video_budget) : 0u;
        cfg.default_grid_page_size = default_grid_page_size > 0 ? static_cast<uint32_t>(default_grid_page_size) : 0u;
        cfg.sidebar_limit = sidebar_limit > 0 ? static_cast<uint32_t>(sidebar_limit) : 0u;
        cfg.coalesce_window_ms = coalesce_window_ms > 0 ? static_cast<uint32_t>(coalesce_window_ms) : 0u;

        cohavora_remote_media_callbacks_v2 cbs{};
        cbs.struct_size = sizeof(cbs);
        cbs.user_data = owner;
        cbs.on_plan_applied = &remoteMediaPlanApplied;
        cbs.on_catalog_changed = &remoteCatalogChanged;
        return cohavora_room_configure_remote_media_plan_v2(r, &cfg, &cbs);
    });
}
ENTRY(jint, updateRemoteMediaPlanBudget)(JNIEnv *e, jclass, jlong h, jint video_budget,
                                         jint default_grid_page_size, jint sidebar_limit) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (video_budget <= 0 || default_grid_page_size <= 0 || sidebar_limit <= 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto r = room(h);
        return cohavora_room_update_remote_media_plan_budget(
            r.raw_room(),
            static_cast<uint32_t>(video_budget),
            static_cast<uint32_t>(default_grid_page_size),
            static_cast<uint32_t>(sidebar_limit));
    });
}
ENTRY(jint, submitViewportIntent)(
    JNIEnv *e, jclass, jlong h, jlong view_revision, jint layout_mode, jint speaker_layout,
    jint stage_content, jint page, jint page_size, jint stage_width, jint stage_height,
    jdouble dpr, jboolean remote_video_enabled, jboolean window_visible, jboolean minimized,
    jboolean speaking_only, jboolean local_participant_present, jboolean local_screen_share_present,
    jint pinned_local_target, jstring pinned_identity, jstring pinned_sid, jint pinned_source,
    jstring share_identity, jstring share_sid, jboolean detached_share_active,
    jboolean detached_share_visible, jint detached_share_width, jint detached_share_height,
    jstring detached_share_identity, jstring detached_share_sid) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (view_revision < 0 || page < 0 || page_size < 0 ||
            stage_width < 0 || stage_height < 0 ||
            detached_share_width < 0 || detached_share_height < 0) {
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        const auto p_id = JStringToUtf8(e, pinned_identity);
        const auto p_sid = JStringToUtf8(e, pinned_sid);
        const auto s_id = JStringToUtf8(e, share_identity);
        const auto s_sid = JStringToUtf8(e, share_sid);
        const auto ds_id = JStringToUtf8(e, detached_share_identity);
        const auto ds_sid = JStringToUtf8(e, detached_share_sid);

        cohavora_viewport_intent intent{};
        intent.struct_size = sizeof(intent);
        intent.view_revision = static_cast<uint64_t>(view_revision);
        intent.layout_mode = layout_mode;
        intent.speaker_layout = speaker_layout;
        intent.stage_content = stage_content;
        intent.page = static_cast<uint32_t>(page);
        intent.page_size = static_cast<uint32_t>(page_size);
        intent.stage_width = stage_width;
        intent.stage_height = stage_height;
        intent.device_pixel_ratio = dpr;
        intent.remote_video_enabled = (remote_video_enabled == JNI_TRUE) ? 1u : 0u;
        intent.window_visible = (window_visible == JNI_TRUE) ? 1u : 0u;
        intent.minimized = (minimized == JNI_TRUE) ? 1u : 0u;
        intent.speaking_only = (speaking_only == JNI_TRUE) ? 1u : 0u;
        intent.local_participant_present = (local_participant_present == JNI_TRUE) ? 1u : 0u;
        intent.local_screen_share_present = (local_screen_share_present == JNI_TRUE) ? 1u : 0u;
        intent.pinned_local_target = pinned_local_target;
        intent.pinned.participant_identity = p_id.empty() ? nullptr : p_id.c_str();
        intent.pinned.publication_sid = p_sid.empty() ? nullptr : p_sid.c_str();
        intent.pinned.preferred_source = pinned_source;
        intent.selected_share.participant_identity = s_id.empty() ? nullptr : s_id.c_str();
        intent.selected_share.publication_sid = s_sid.empty() ? nullptr : s_sid.c_str();
        intent.selected_share.preferred_source = COHAVORA_TRACK_SOURCE_SCREEN_SHARE_VIDEO;
        intent.detached_share.active = (detached_share_active == JNI_TRUE) ? 1u : 0u;
        intent.detached_share.visible = (detached_share_visible == JNI_TRUE) ? 1u : 0u;
        intent.detached_share.width = detached_share_width;
        intent.detached_share.height = detached_share_height;
        intent.detached_share.device_pixel_ratio = dpr;
        intent.detached_share.track.participant_identity = ds_id.empty() ? nullptr : ds_id.c_str();
        intent.detached_share.track.publication_sid = ds_sid.empty() ? nullptr : ds_sid.c_str();
        intent.detached_share.track.preferred_source = COHAVORA_TRACK_SOURCE_SCREEN_SHARE_VIDEO;
        auto r = room(h);
        return cohavora_room_submit_viewport_intent(r.raw_room(), &intent);
    });
}

namespace {
void ReleaseTokenFetchContext(TokenFetchContext *ctx, JNIEnv *env) {
    if (!ctx) return;
    auto *owner = ctx->owner;
    if (owner) {
        std::lock_guard lock(owner->fetches_mutex);
        auto &list = owner->pending_fetches;
        list.erase(std::remove(list.begin(), list.end(), ctx), list.end());
    }
    if (ctx->callback_ref && env) {
        env->DeleteGlobalRef(ctx->callback_ref);
    }
    delete ctx;
}

void TokenFetchCompleteStatic(
    cohavora_status status,
    int32_t http_status,
    const char *server_url,
    const char *participant_token,
    const char *participant_name,
    const char *room_name,
    const char *safe_detail,
    void *user_data) {
    auto *ctx = static_cast<TokenFetchContext *>(user_data);
    if (!ctx || !ctx->owner) return;
    auto *owner = ctx->owner;
    jobject cb_ref = nullptr;
    jmethodID method = nullptr;
    {
        std::lock_guard lock(owner->fetches_mutex);
        auto &list = owner->pending_fetches;
        auto it = std::find(list.begin(), list.end(), ctx);
        if (it == list.end()) return;
        list.erase(it);
        cb_ref = ctx->callback_ref;
        method = ctx->on_token_result;
        ctx->callback_ref = nullptr;
    }
    delete ctx;
    if (!cb_ref) return;
    ScopedJniEnv attached;
    if (auto *e = attached.get()) {
        if (e->PushLocalFrame(8) == JNI_OK) {
            auto j_url = SafeNewStringUtf(e, server_url);
            auto j_tok = SafeNewStringUtf(e, participant_token);
            auto j_pname = SafeNewStringUtf(e, participant_name);
            auto j_rname = SafeNewStringUtf(e, room_name);
            auto j_detail = SafeNewStringUtf(e, safe_detail);
            if (!e->ExceptionCheck()) {
                e->CallVoidMethod(cb_ref, method, static_cast<jint>(status),
                                  static_cast<jint>(http_status), j_url, j_tok, j_pname,
                                  j_rname, j_detail);
            }
            ClearPendingJavaException(e);
            e->PopLocalFrame(nullptr);
        }
        e->DeleteGlobalRef(cb_ref);
    }
}
} // namespace

ENTRY(jlong, createEndpointTokenSource)(JNIEnv *e, jclass, jlong rt, jstring url, jstring method,
                                        jstring headers_json, jint timeout_ms,
                                        jint cache_refresh_margin_s, jboolean allow_insecure) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        if (timeout_ms < 0 || cache_refresh_margin_s < 0)
            return 0;
        const auto url_str = JStringToUtf8(e, url);
        const auto method_str = JStringToUtf8(e, method);
        const auto headers_str = JStringToUtf8(e, headers_json);
        cohavora_token_endpoint_options opts{};
        opts.struct_size = sizeof(opts);
        opts.timeout_ms = static_cast<uint32_t>(timeout_ms);
        opts.url = url_str.c_str();
        opts.method = method ? method_str.c_str() : nullptr;
        opts.headers_json = headers_json ? headers_str.c_str() : nullptr;
        opts.cache_refresh_margin_s = static_cast<uint32_t>(cache_refresh_margin_s);
        opts.allow_insecure_transport = (allow_insecure == JNI_TRUE) ? 1u : 0u;

        auto rt_access = runtime(rt);
        cohavora_token_source *src = nullptr;
        if (!rt_access ||
            cohavora_token_source_create_endpoint(rt_access.raw_runtime(), &opts, &src) != COHAVORA_STATUS_OK ||
            !src) {
            return 0;
        }
        auto *wrapper = new JniTokenSourceWrapper();
        wrapper->source.store(src, std::memory_order_release);
        RegisterLiveTokenSourceWrapper(wrapper);
        return reinterpret_cast<jlong>(wrapper);
    });
}
ENTRY(jint, fetchTokenAsync)(JNIEnv *e, jclass, jlong h, jstring request_options_json, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto ts_access = AcquireLiveTokenSource(h);
        auto *wrapper = ts_access.get();
        auto *raw_source = ts_access.raw_source();
        if (!wrapper || !raw_source || !cb)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto cls = e->GetObjectClass(cb);
        auto mid = (cls && !e->ExceptionCheck())
            ? e->GetMethodID(cls, "onTokenResult", "(II" STR STR STR STR STR ")V")
            : nullptr;
        if (cls) e->DeleteLocalRef(cls);
        if (!mid || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        }
        auto ref = e->NewGlobalRef(cb);
        if (!ref || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return COHAVORA_STATUS_INTERNAL_ERROR;
        }
        auto *ctx = new TokenFetchContext{wrapper, ref, mid};
        {
            std::lock_guard lock(wrapper->fetches_mutex);
            wrapper->pending_fetches.push_back(ctx);
        }
        const auto req_str = JStringToUtf8(e, request_options_json);
        const cohavora_status st = cohavora_token_source_fetch_async(
            raw_source,
            request_options_json ? req_str.c_str() : nullptr,
            &TokenFetchCompleteStatic,
            ctx);
        if (st != COHAVORA_STATUS_OK) {
            ReleaseTokenFetchContext(ctx, e);
        }
        return static_cast<jint>(st);
    });
}
ENTRY(jint, invalidateTokenSource)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto ts_access = AcquireLiveTokenSource(h);
        return cohavora_token_source_invalidate(ts_access.raw_source());
    });
}
ENTRY(void, destroyTokenSource)(JNIEnv *e, jclass, jlong h) {
    JniBoundaryVoid(e, [&]() {
        RetireLiveTokenSource(h, e);
    });
}
