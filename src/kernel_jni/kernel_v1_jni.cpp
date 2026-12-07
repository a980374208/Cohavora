// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iomanip>
#include <locale>
#include <mutex>
#include <sstream>
#include <vector>

using namespace cohavora::jni;

namespace {
template <typename T> T *pointer(jlong handle) { return reinterpret_cast<T *>(handle); }
cohavora_room *room(jlong handle) {
    auto *wrapper = pointer<JniRoomWrapper>(handle);
    return wrapper ? wrapper->room.load(std::memory_order_acquire) : nullptr;
}
cohavora_kernel_runtime *runtime(jlong handle) {
    auto *wrapper = pointer<JniRuntimeWrapper>(handle);
    return wrapper ? wrapper->runtime : nullptr;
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
void subscribed(const char *who, const char *sid, int32_t kind, int32_t source, void *ctx) {
    invoke(ctx, &EventMethodCache::on_subscribed, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        if ((who && !participant) || (sid && !track) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, track, kind, source);
    });
}
void unsubscribed(const char *who, const char *sid, int32_t kind, void *ctx) {
    invoke(ctx, &EventMethodCache::on_unsubscribed, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        if ((who && !participant) || (sid && !track) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, track, kind);
    });
}
void video(const char *who, const char *sid, cohavora_video_frame *frame, void *ctx) {
    bool delivered = false;
    invoke(ctx, &EventMethodCache::on_video, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        if ((who && !participant) || (sid && !track) || e->ExceptionCheck())
            return;
        delivered = true;
        e->CallVoidMethod(listener, m, participant, track, reinterpret_cast<jlong>(frame));
    });
    if (!delivered)
        cohavora_video_frame_release(frame);
}
void audio(const char *who, const char *sid, const cohavora_audio_frame_view *f, void *ctx) {
    if (!f || !f->samples || f->num_channels < 1 ||
        f->samples_per_channel > size_t(INT32_MAX / f->num_channels))
        return;
    invoke(ctx, &EventMethodCache::on_audio, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto size = static_cast<jsize>(f->samples_per_channel * f->num_channels);
        auto pcm = e->NewShortArray(size);
        if (!pcm || e->ExceptionCheck())
            return;
        e->SetShortArrayRegion(pcm, 0, size, f->samples);
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        if ((who && !participant) || (sid && !track) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, track, pcm, f->sample_rate, f->num_channels);
    });
}
void packet(const char *who, const char *topic, const uint8_t *data, size_t len, void *ctx) {
    invoke(ctx, &EventMethodCache::on_packet, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto channel = SafeNewStringUtf(e, topic);
        auto payload = bytes(e, data, len);
        if ((who && !participant) || (topic && !channel) || (len && data && !payload) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, channel, payload);
    });
}
void textStream(const char *who, const char *topic, const char *id, const char *data, size_t len, void *ctx) {
    invoke(ctx, &EventMethodCache::on_text, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto channel = SafeNewStringUtf(e, topic);
        auto streamId = SafeNewStringUtf(e, id);
        auto payload = bytes(e, data, len);
        if ((who && !participant) || (topic && !channel) || (id && !streamId) || (len && data && !payload) ||
            e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, channel, streamId, payload);
    });
}
void transcription(const char *speaker, const char *id, const char *text, const char *source,
                   const char *language, int64_t timestamp, uint8_t final, uint8_t translated,
                   void *ctx) {
    invoke(ctx, &EventMethodCache::on_transcription, [&](JNIEnv *e, jobject listener, jmethodID m) {
        const auto who = SafeNewStringUtf(e, speaker);
        const auto segment = SafeNewStringUtf(e, id);
        const auto body = SafeNewStringUtf(e, text);
        const auto original = SafeNewStringUtf(e, source);
        const auto lang = SafeNewStringUtf(e, language);
        if ((speaker && !who) || (id && !segment) || (text && !body) ||
            (source && !original) || (language && !lang) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, who, segment, body, original, lang,
            static_cast<jlong>(timestamp), static_cast<jboolean>(final), static_cast<jboolean>(translated));
    });
}
void dataTrack(const char *who, const char *sid, const char *name, uint8_t encrypted, void *ctx) {
    invoke(ctx, &EventMethodCache::on_data_track, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        auto trackName = SafeNewStringUtf(e, name);
        if ((who && !participant) || (sid && !track) || (name && !trackName) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, track, trackName, encrypted != 0);
    });
}
void removed(const char *who, const char *sid, void *ctx) {
    invoke(ctx, &EventMethodCache::on_data_track_removed, [&](JNIEnv *e, jobject listener, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        if ((who && !participant) || (sid && !track) || e->ExceptionCheck())
            return;
        e->CallVoidMethod(listener, m, participant, track);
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
cohavora_status rpc(const cohavora_rpc_invocation *request, cohavora_rpc_handler_result *result, void *ctx) {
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
void rpcDone(cohavora_status s, int32_t err, const char *data, size_t len, const char *detail, void *ctx) {
    complete(ctx, s, err, nullptr, nullptr, data, len, detail);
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
                           "(" STR STR STR "IIZZZII)V", pub_ctor) &&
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
    const cohavora_remote_publication_view *pubs,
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
                const auto &p = pubs[i];
                jstring pid = SafeNewStringUtf(e, p.participant_identity);
                jstring pname = SafeNewStringUtf(e, p.participant_name);
                jstring psid = SafeNewStringUtf(e, p.publication_sid);
                jobject item = (pid && pname && psid && !e->ExceptionCheck())
                    ? e->NewObject(
                          pub_cls,
                          ctor,
                          pid,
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

template <class F> jint async(JNIEnv *e, jlong handle, jobject callback, F submit) {
    auto *owner = pointer<JniRoomWrapper>(handle);
    auto *r = owner ? owner->room.load(std::memory_order_acquire) : nullptr;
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
        auto *owner = pointer<JniRoomWrapper>(h);
        auto *r = owner ? owner->room.load(std::memory_order_acquire) : nullptr;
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
            resolve("onSubscribed", "(" STR STR "II)V", cache.on_subscribed) &&
            resolve("onUnsubscribed", "(" STR STR "I)V", cache.on_unsubscribed) &&
            resolve("onVideo", "(" STR STR "J)V", cache.on_video) &&
            resolve("onAudio", "(" STR STR "[SII)V", cache.on_audio) &&
            resolve("onPacket", "(" STR STR "[B)V", cache.on_packet) &&
            resolve("onText", "(" STR STR STR "[B)V", cache.on_text) &&
            resolve("onTranscription", "(" STR STR STR STR STR "JZZ)V", cache.on_transcription) &&
            resolve("onDataTrack", "(" STR STR STR "Z)V", cache.on_data_track) &&
            resolve("onDataTrackRemoved", "(" STR STR ")V", cache.on_data_track_removed) &&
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
        cohavora_room_media_callbacks media{sizeof(media), owner, subscribed, unsubscribed, video, audio};
        cohavora_room_data_callbacks data{sizeof(data), owner, packet, dataTrack, removed, textStream, transcription};
        cohavora_room_e2ee_callbacks crypto{sizeof(crypto), owner, encryption};
        auto status = cohavora_room_set_media_callbacks(r, &media);
        if (status == COHAVORA_STATUS_OK) {
            status = cohavora_room_set_data_callbacks(r, &data);
            if (status != COHAVORA_STATUS_OK)
                cohavora_room_set_media_callbacks(r, nullptr);
        }
        if (status == COHAVORA_STATUS_OK) {
            status = cohavora_room_set_e2ee_callbacks(r, &crypto);
            if (status != COHAVORA_STATUS_OK) {
                cohavora_room_set_data_callbacks(r, nullptr);
                cohavora_room_set_media_callbacks(r, nullptr);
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
        return cohavora_room_connection_state(room(h));
    });
}
ENTRY(jobjectArray, roomParticipants)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jobjectArray>(e, nullptr, [&]() -> jobjectArray {
        struct Participant { std::string identity; std::string name; bool local; };
        std::vector<Participant> participants;
        if (cohavora_room_visit_participants(room(h), [](const char* identity, const char* name,
                uint8_t is_local, void* user_data) {
            static_cast<std::vector<Participant>*>(user_data)->push_back(
                {identity ? identity : "", name ? name : "", is_local != 0});
        }, &participants) != COHAVORA_STATUS_OK || participants.size() > INT32_MAX) return nullptr;
        const auto type = e->FindClass("com/cohavora/kernel/KernelV1$RoomParticipant");
        if (!type || e->ExceptionCheck()) {
            ClearPendingJavaException(e);
            return nullptr;
        }
        const auto constructor = e->GetMethodID(type, "<init>", "(" STR STR "Z)V");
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
            const auto value = (id && name && !e->ExceptionCheck())
                ? e->NewObject(type, constructor, id, name, jboolean(participant.local))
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
        char sid[256]{};
        return cohavora_room_get_sid(room(h), sid, sizeof(sid)) == COHAVORA_STATUS_OK
            ? SafeNewStringUtf(e, sid) : nullptr;
    });
}
ENTRY(jlong, roomSessionGeneration)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        uint64_t generation = 0;
        if (cohavora_room_get_session_generation(room(h), &generation) != COHAVORA_STATUS_OK ||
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
        return !id.empty() && cohavora_room_resolve_local_track_sid(room(h), id.c_str(), resolved, sizeof(resolved)) ==
                                  COHAVORA_STATUS_OK
                   ? SafeNewStringUtf(e, resolved)
                   : nullptr;
    });
}
ENTRY(jlong, reliableBufferedAmount)(JNIEnv *, jclass, jlong h) {
    uint64_t bytes = 0;
    return cohavora_room_get_reliable_buffered_amount(room(h), &bytes) == COHAVORA_STATUS_OK
        ? static_cast<jlong>(bytes) : -1;
}
ENTRY(jstring, roomStatsJson)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jstring>(e, nullptr, [&]() -> jstring {
        auto *r = room(h);
        if (!r)
            return nullptr;
        cohavora_room_stats_snapshot snap{};
        snap.struct_size = sizeof(snap);
        if (cohavora_room_get_stats_snapshot(r, &snap) != COHAVORA_STATUS_OK)
            return nullptr;
        std::ostringstream os;
        os.imbue(std::locale::classic());
        auto finiteOrNeg = [](double v) { return std::isfinite(v) ? v : -1.0; };
        auto finiteOrZero = [](double v) { return (std::isfinite(v) && v >= 0.0) ? v : 0.0; };
        os << '{'
           << "\"timestampMs\":" << snap.timestamp_ms
           << ",\"rttMs\":" << std::fixed << std::setprecision(2) << finiteOrNeg(snap.rtt_ms)
           << ",\"jitterMs\":" << finiteOrNeg(snap.jitter_ms)
           << ",\"packetLossPercent\":" << finiteOrNeg(snap.packet_loss_percent)
           << ",\"totalBytesSent\":" << snap.total_bytes_sent
           << ",\"totalBytesReceived\":" << snap.total_bytes_received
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
           << ",\"audioConcealedSamples\":" << snap.audio_concealed_samples
           << ",\"audioTotalSamples\":" << snap.audio_total_samples
           << ",\"powerEfficientEncoder\":" << (snap.power_efficient_encoder ? "true" : "false")
           << ",\"powerEfficientDecoder\":" << (snap.power_efficient_decoder ? "true" : "false")
           << ",\"peerConnectionCount\":" << snap.peer_connection_count
           << ",\"successfulPeerConnectionCount\":" << snap.successful_peer_connection_count
           << ",\"videoEncoderImpl\":";
        AppendJsonEscaped(os, snap.video_encoder_impl);
        os << ",\"videoDecoderImpl\":";
        AppendJsonEscaped(os, snap.video_decoder_impl);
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
        os << '}';
        const std::string json = os.str();
        return SafeNewStringUtf(e, json);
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
        return cohavora_room_e2ee_enable(room(h), &opt);
    });
}
ENTRY(jint, setKey)(JNIEnv *e, jclass, jlong h, jbyteArray key, jint index) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        SensitiveKeyInput input(e, key);
        if (!input.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        return cohavora_room_e2ee_set_shared_key(room(h), input.raw(), input.size(), index);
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
        return cohavora_room_e2ee_recover_shared_key(
            room(h), input.raw(), input.size(), static_cast<uint64_t>(expectedGeneration));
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
        auto status = cohavora_room_e2ee_ratchet_shared_key(room(h), index, key, sizeof(key), &size);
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
        if (cohavora_room_e2ee_get_status(room(h), &status) != COHAVORA_STATUS_OK)
            return nullptr;
        return longs(e, {status.backend_available, status.enabled, status.encryption_type,
                         jlong(status.policy_revision), jlong(status.install_epoch), status.active_track_count,
                         status.protected_track_count});
    });
}
ENTRY(jlong, createVideo)(JNIEnv *e, jclass, jlong h, jint width, jint height) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        cohavora_video_source *source = nullptr;
        cohavora_video_source_create(runtime(h), width, height, &source);
        return reinterpret_cast<jlong>(source);
    });
}
ENTRY(jlong, createAudio)(JNIEnv *e, jclass, jlong h, jint rate, jint channels, jint queue) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        cohavora_audio_source *source = nullptr;
        cohavora_audio_source_create(runtime(h), rate, channels, queue, &source);
        return reinterpret_cast<jlong>(source);
    });
}
ENTRY(void, destroyVideo)(JNIEnv *e, jclass, jlong h) {
    JniBoundaryVoid(e, [&]() {
        cohavora_video_source_destroy(pointer<cohavora_video_source>(h));
    });
}
ENTRY(void, destroyAudio)(JNIEnv *e, jclass, jlong h) {
    JniBoundaryVoid(e, [&]() {
        cohavora_audio_source_destroy(pointer<cohavora_audio_source>(h));
    });
}
ENTRY(jint, pushAudio)(JNIEnv *e, jclass, jlong h, jshortArray samples, jint rate, jint channels,
                       jint timeout) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (!samples || channels <= 0)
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
        auto status = cohavora_audio_source_push_pcm(pointer<cohavora_audio_source>(h), &frame, timeout);
        e->ReleaseShortArrayElements(samples, pcm, JNI_ABORT);
        return status;
    });
}
ENTRY(jint, pushVideo)(JNIEnv *e, jclass, jlong h, jint format, jint width, jint height, jint rotation,
                       jlong ts, jobjectArray planes, jintArray strides) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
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
        const auto status = cohavora_video_source_push_frame(pointer<cohavora_video_source>(h), &frame);
        release_locals();
        return status;
    });
}
ENTRY(jint, publishVideo)(JNIEnv *e, jclass, jlong h, jlong source, jint kind, jstring name, jstring codec,
                          jboolean simulcast, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto trackName = JStringToUtf8(e, name);
        auto videoCodec = JStringToUtf8(e, codec);
        cohavora_video_publish_options opt{sizeof(opt),        kind,      trackName.c_str(),
                                           videoCodec.c_str(), simulcast, {}};
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_publish_video_track_async(r, pointer<cohavora_video_source>(source), &opt,
                                                           published, ctx);
        });
    });
}
ENTRY(jint, publishAudio)(JNIEnv *e, jclass, jlong h, jlong source, jint kind, jstring name, jstring codec,
                          jint bitrate, jboolean dtx, jboolean red, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto trackName = JStringToUtf8(e, name);
        auto audioCodec = JStringToUtf8(e, codec);
        cohavora_audio_publish_options opt{sizeof(opt), kind, trackName.c_str(), audioCodec.c_str(), bitrate, dtx,
                                           red,         {}};
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_publish_audio_track_async(r, pointer<cohavora_audio_source>(source), &opt,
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
        cohavora_audio_source_mute_on_reconnect(pointer<cohavora_audio_source>(source));
    });
}
ENTRY(jint, setLocalAudioMuted)(JNIEnv *e, jclass, jlong h, jlong source, jboolean muted, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_set_local_audio_muted_async(r, pointer<cohavora_audio_source>(source),
                                                             muted != JNI_FALSE, unpublished, ctx);
        });
    });
}
ENTRY(void, muteVideoOnReconnect)(JNIEnv *e, jclass, jlong source) {
    JniBoundaryVoid(e, [&]() {
        cohavora_video_source_mute_on_reconnect(pointer<cohavora_video_source>(source));
    });
}
ENTRY(jint, setLocalVideoMuted)(JNIEnv *e, jclass, jlong h, jlong source, jboolean muted, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_set_local_video_muted_async(r, pointer<cohavora_video_source>(source),
                                                             muted != JNI_FALSE, unpublished, ctx);
        });
    });
}
ENTRY(jint, setAudioOutputMuted)(JNIEnv *e, jclass, jlong h, jboolean muted) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return cohavora_room_set_audio_output_muted(room(h), muted != JNI_FALSE ? 1 : 0);
    });
}
ENTRY(jboolean, isAudioOutputMuted)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jboolean>(e, JNI_FALSE, [&]() -> jboolean {
        uint8_t out = 0;
        if (cohavora_room_is_audio_output_muted(room(h), &out) != COHAVORA_STATUS_OK) {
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
        return cohavora_room_publish_data(room(h), &opt, data.raw(), data.size);
    });
}
ENTRY(jint, sendText)(JNIEnv *e, jclass, jlong h, jstring topic, jbyteArray payload) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        Input data(e, payload);
        if (!data.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        return cohavora_room_send_text(room(h), JStringToUtf8(e, topic).c_str(), data.chars(), data.size);
    });
}
ENTRY(jint, prepareCaptionAgent)(JNIEnv *e, jclass, jlong h) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return cohavora_room_prepare_caption_agent(room(h));
    });
}
ENTRY(jint, publishAgentCaption)(JNIEnv *e, jclass, jlong h, jstring speaker, jstring track,
                               jstring segment, jstring text, jstring language, jboolean final) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        const auto who = JStringToUtf8(e, speaker);
        const auto sid = JStringToUtf8(e, track);
        const auto id = JStringToUtf8(e, segment);
        const auto body = JStringToUtf8(e, text);
        const auto lang = JStringToUtf8(e, language);
        return cohavora_room_publish_agent_caption(room(h), who.c_str(), sid.c_str(), id.c_str(),
                                                  body.c_str(), lang.c_str(), final == JNI_TRUE);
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
        return cohavora_room_publish_agent_caption_ex(
            room(h), who.c_str(), sid.c_str(), id.c_str(), body.c_str(), lang.c_str(),
            final == JNI_TRUE, translated == JNI_TRUE, src.c_str(), srcLang.c_str());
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
ENTRY(jint, registerRpc)(JNIEnv *e, jclass, jlong h, jstring name) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto owner = pointer<JniRoomWrapper>(h);
        auto *r = owner ? owner->room.load(std::memory_order_acquire) : nullptr;
        if (!owner || !r || !owner->events)
            return COHAVORA_STATUS_INVALID_STATE;
        return cohavora_room_register_rpc_method(r, JStringToUtf8(e, name).c_str(), rpc, owner);
    });
}
ENTRY(jint, unregisterRpc)(JNIEnv *e, jclass, jlong h, jstring name) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        return cohavora_room_unregister_rpc_method(room(h), JStringToUtf8(e, name).c_str());
    });
}
ENTRY(jint, performRpc)(JNIEnv *e, jclass, jlong h, jstring who, jstring name, jbyteArray payload,
                        jint timeout, jobject cb) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        if (timeout < 0)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto destination = JStringToUtf8(e, who);
        auto method = JStringToUtf8(e, name);
        Input data(e, payload);
        if (!data.ok())
            return COHAVORA_STATUS_INTERNAL_ERROR;
        return async(e, h, cb, [&](auto *r, auto *ctx) {
            return cohavora_room_perform_rpc_async(r, destination.c_str(), method.c_str(), data.chars(),
                                                   data.size, timeout, rpcDone, ctx);
        });
    });
}
ENTRY(jlong, capabilities)(JNIEnv *e, jclass) {
    return JniBoundary<jlong>(e, 0, [&]() -> jlong {
        return static_cast<jlong>(cohavora_kernel_capabilities());
    });
}
ENTRY(jint, connectAsync)(JNIEnv *e, jclass, jlong h, jstring url, jstring token, jint timeout_ms,
                          jboolean auto_subscribe, jboolean allow_insecure, jboolean signaling_only,
                          jobject completion) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto *wrapper = pointer<JniRoomWrapper>(h);
        auto *r = wrapper ? wrapper->room.load(std::memory_order_acquire) : nullptr;
        if (!wrapper || !r) return COHAVORA_STATUS_INVALID_ARGUMENT;

        const std::string url_str = JStringToUtf8(e, url);
        const std::string token_str = JStringToUtf8(e, token);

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

        const cohavora_status status = cohavora_room_connect_async(
            r,
            &opts,
            comp_ctx ? &connectComplete : nullptr,
            comp_ctx);
        if (status != COHAVORA_STATUS_OK && comp_ctx) {
            ReleaseRoomCompletion(comp_ctx, e);
        }
        return static_cast<jint>(status);
    });
}
ENTRY(jint, configureRemoteMediaPlan)(JNIEnv *e, jclass, jlong h, jint video_budget,
                                      jint default_grid_page_size, jint sidebar_limit,
                                      jint coalesce_window_ms) {
    return JniBoundary<jint>(e, COHAVORA_STATUS_INTERNAL_ERROR, [&]() -> jint {
        auto *owner = pointer<JniRoomWrapper>(h);
        auto *r = owner ? owner->room.load(std::memory_order_acquire) : nullptr;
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

        cohavora_remote_media_callbacks cbs{};
        cbs.struct_size = sizeof(cbs);
        cbs.user_data = owner;
        cbs.on_plan_applied = &remoteMediaPlanApplied;
        cbs.on_catalog_changed = &remoteCatalogChanged;
        return cohavora_room_configure_remote_media_plan(r, &cfg, &cbs);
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
        return cohavora_room_submit_viewport_intent(room(h), &intent);
    });
}
