#include "jni_room.h"

#include <algorithm>
#include <cstdint>
#include <cstring>

using namespace cohavora::jni;

namespace {
template <typename T> T *pointer(jlong handle) { return reinterpret_cast<T *>(handle); }
cohavora_room *room(jlong handle) {
    auto *wrapper = pointer<JniRoomWrapper>(handle);
    return wrapper ? wrapper->room : nullptr;
}
cohavora_kernel_runtime *runtime(jlong handle) {
    auto *wrapper = pointer<JniRuntimeWrapper>(handle);
    return wrapper ? wrapper->runtime : nullptr;
}
jbyteArray bytes(JNIEnv *env, const void *data, size_t length) {
    if (length > INT32_MAX || (length && !data))
        return nullptr;
    auto result = env->NewByteArray(static_cast<jsize>(length));
    if (result && length)
        env->SetByteArrayRegion(result, 0, length, static_cast<const jbyte *>(data));
    return result;
}
jlongArray longs(JNIEnv *env, std::initializer_list<jlong> values) {
    auto result = env->NewLongArray(values.size());
    if (result)
        env->SetLongArrayRegion(result, 0, values.size(), values.begin());
    return result;
}
class Input {
  public:
    Input(JNIEnv *env, jbyteArray array) : env_(env), array_(array) {
        if (array) {
            size = env->GetArrayLength(array);
            data = env->GetByteArrayElements(array, nullptr);
        }
    }
    ~Input() {
        if (data)
            env_->ReleaseByteArrayElements(array_, data, JNI_ABORT);
    }
    const uint8_t *raw() const { return reinterpret_cast<const uint8_t *>(data); }
    const char *chars() const { return reinterpret_cast<const char *>(data); }
    jsize size = 0;
    jbyte *data = nullptr;

  private:
    JNIEnv *env_;
    jbyteArray array_;
};

template <class F> bool invoke(jobject listener, const char *name, const char *signature, F call) {
    ScopedJniEnv attached;
    JNIEnv *env = attached.get();
    if (!env || !listener || env->PushLocalFrame(20) != JNI_OK)
        return false;
    auto cls = env->GetObjectClass(listener);
    auto method = cls ? env->GetMethodID(cls, name, signature) : nullptr;
    if (method)
        call(env, method);
    bool success = method && !env->ExceptionCheck();
    ClearPendingJavaException(env);
    env->PopLocalFrame(nullptr);
    return success;
}
jobject events(void *ctx) { return static_cast<JniRoomWrapper *>(ctx)->events; }
#define STR "Ljava/lang/String;"
void subscribed(const char *who, const char *sid, int32_t kind, int32_t source, void *ctx) {
    invoke(events(ctx), "onSubscribed", "(" STR STR "II)V", [&](JNIEnv *e, jmethodID m) {
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, sid), kind, source);
    });
}
void unsubscribed(const char *who, const char *sid, int32_t kind, void *ctx) {
    invoke(events(ctx), "onUnsubscribed", "(" STR STR "I)V", [&](JNIEnv *e, jmethodID m) {
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, sid), kind);
    });
}
void video(const char *who, const char *sid, cohavora_video_frame *frame, void *ctx) {
    bool delivered = false;
    invoke(events(ctx), "onVideo", "(" STR STR "J)V", [&](JNIEnv *e, jmethodID m) {
        auto participant = SafeNewStringUtf(e, who);
        auto track = SafeNewStringUtf(e, sid);
        if (e->ExceptionCheck())
            return;
        delivered = true;
        e->CallVoidMethod(events(ctx), m, participant, track, reinterpret_cast<jlong>(frame));
    });
    if (!delivered)
        cohavora_video_frame_release(frame);
}
void audio(const char *who, const char *sid, const cohavora_audio_frame_view *f, void *ctx) {
    if (!f || !f->samples || f->num_channels < 1 ||
        f->samples_per_channel > size_t(INT32_MAX / f->num_channels))
        return;
    invoke(events(ctx), "onAudio", "(" STR STR "[SII)V", [&](JNIEnv *e, jmethodID m) {
        auto size = static_cast<jsize>(f->samples_per_channel * f->num_channels);
        auto pcm = e->NewShortArray(size);
        if (!pcm)
            return;
        e->SetShortArrayRegion(pcm, 0, size, f->samples);
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, sid), pcm,
                          f->sample_rate, f->num_channels);
    });
}
void packet(const char *who, const char *topic, const uint8_t *data, size_t len, void *ctx) {
    invoke(events(ctx), "onPacket", "(" STR STR "[B)V", [&](JNIEnv *e, jmethodID m) {
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, topic),
                          bytes(e, data, len));
    });
}
void textStream(const char *who, const char *topic, const char *id, const char *data, size_t len, void *ctx) {
    invoke(events(ctx), "onText", "(" STR STR STR "[B)V", [&](JNIEnv *e, jmethodID m) {
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, topic),
                          SafeNewStringUtf(e, id), bytes(e, data, len));
    });
}
void dataTrack(const char *who, const char *sid, const char *name, uint8_t encrypted, void *ctx) {
    invoke(events(ctx), "onDataTrack", "(" STR STR STR "Z)V", [&](JNIEnv *e, jmethodID m) {
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, sid),
                          SafeNewStringUtf(e, name), encrypted != 0);
    });
}
void removed(const char *who, const char *sid, void *ctx) {
    invoke(events(ctx), "onDataTrackRemoved", "(" STR STR ")V", [&](JNIEnv *e, jmethodID m) {
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, sid));
    });
}
void encryption(const char *who, const char *sid, int32_t state, void *ctx) {
    invoke(events(ctx), "onEncryption", "(" STR STR "I)V", [&](JNIEnv *e, jmethodID m) {
        e->CallVoidMethod(events(ctx), m, SafeNewStringUtf(e, who), SafeNewStringUtf(e, sid), state);
    });
}
cohavora_status rpc(const cohavora_rpc_invocation *request, cohavora_rpc_handler_result *result, void *ctx) {
    cohavora_status status = COHAVORA_STATUS_RPC_ERROR;
    bool ok = invoke(
        events(ctx), "onRpc", "(" STR STR STR "[BJ)Lcom/cohavora/kernel/KernelV1$RpcReply;",
        [&](JNIEnv *e, jmethodID m) {
            auto reply = e->CallObjectMethod(events(ctx), m, SafeNewStringUtf(e, request->request_id),
                                             SafeNewStringUtf(e, request->caller_identity),
                                             SafeNewStringUtf(e, request->method),
                                             bytes(e, request->payload, request->payload_len),
                                             static_cast<jlong>(request->response_timeout_ms));
            if (e->ExceptionCheck() || !reply)
                return;
            auto cls = e->GetObjectClass(reply);
            auto code = e->GetFieldID(cls, "errorCode", "I");
            if (!code)
                return;
            result->rpc_error_code = e->GetIntField(reply, code);
            if (result->rpc_error_code != 0) {
                auto field = e->GetFieldID(cls, "errorMessage", STR);
                if (!field)
                    return;
                auto message = static_cast<jstring>(e->GetObjectField(reply, field));
                auto detail = JStringToUtf8(e, message);
                if (result->out_error_cap) {
                    const auto n = std::min(detail.size(), result->out_error_cap - 1);
                    std::memcpy(result->out_error_buf, detail.data(), n);
                    result->out_error_buf[n] = 0;
                }
                return;
            }
            auto field = e->GetFieldID(cls, "payload", "[B");
            if (!field)
                return;
            auto response = static_cast<jbyteArray>(e->GetObjectField(reply, field));
            if (!response) {
                status = COHAVORA_STATUS_OK;
                return;
            }
            auto len = e->GetArrayLength(response);
            if (static_cast<size_t>(len) > result->out_payload_cap)
                return;
            e->GetByteArrayRegion(response, 0, len, reinterpret_cast<jbyte *>(result->out_payload_buf));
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
        if (!e->ExceptionCheck()) {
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

template <class F> jint async(JNIEnv *e, jlong handle, jobject callback, F submit) {
    auto *owner = pointer<JniRoomWrapper>(handle);
    if (!owner || !callback)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto cls = e->GetObjectClass(callback);
    auto method = e->GetMethodID(cls, "onResult", "(II" STR "J[B" STR ")V");
    if (!method)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto ref = e->NewGlobalRef(callback);
    if (!ref)
        return COHAVORA_STATUS_INTERNAL_ERROR;
    auto *ctx = new CompletionContext{owner, ref, method};
    {
        std::lock_guard lock(owner->completions_mutex);
        owner->pending_completions.push_back(ctx);
    }
    auto status = submit(owner->room, ctx);
    if (status != COHAVORA_STATUS_OK)
        ReleaseRoomCompletion(ctx, e);
    return status;
}
} // namespace

#define ENTRY(type, name) extern "C" JNIEXPORT type JNICALL Java_com_cohavora_kernel_KernelV1_##name
ENTRY(jint, installEvents)(JNIEnv *e, jclass, jlong h, jobject listener) {
    auto *owner = pointer<JniRoomWrapper>(h);
    if (!owner || !listener || owner->events)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    owner->events = e->NewGlobalRef(listener);
    if (!owner->events)
        return COHAVORA_STATUS_INTERNAL_ERROR;
    cohavora_room_media_callbacks media{sizeof(media), owner, subscribed, unsubscribed, video, audio};
    cohavora_room_data_callbacks data{sizeof(data), owner, packet, dataTrack, removed, textStream};
    cohavora_room_e2ee_callbacks crypto{sizeof(crypto), owner, encryption};
    auto status = cohavora_room_set_media_callbacks(owner->room, &media);
    if (status == COHAVORA_STATUS_OK)
        status = cohavora_room_set_data_callbacks(owner->room, &data);
    if (status == COHAVORA_STATUS_OK)
        status = cohavora_room_set_e2ee_callbacks(owner->room, &crypto);
    return status;
}
ENTRY(jint, connectionState)(JNIEnv *, jclass, jlong h) { return cohavora_room_connection_state(room(h)); }
ENTRY(jint, setEncoder)(JNIEnv *e, jclass, jstring name) {
    return cohavora_kernel_set_video_encoder_preference(JStringToUtf8(e, name).c_str());
}
ENTRY(jstring, getEncoder)(JNIEnv *e, jclass) {
    char value[128]{};
    return cohavora_kernel_get_video_encoder_preference(value, sizeof(value)) == COHAVORA_STATUS_OK
               ? SafeNewStringUtf(e, value)
               : nullptr;
}
ENTRY(jboolean, hasE2ee)(JNIEnv *, jclass) { return cohavora_kernel_e2ee_backend_available() != 0; }
ENTRY(jint, enableE2ee)(JNIEnv *e, jclass, jlong h, jint type, jbyteArray key, jint index, jint ring,
                        jboolean shared) {
    Input input(e, key);
    if (key && !input.data)
        return COHAVORA_STATUS_INTERNAL_ERROR;
    cohavora_e2ee_options opt{};
    opt.struct_size = sizeof(opt);
    opt.encryption_type = type;
    opt.shared_key = input.raw();
    opt.shared_key_len = input.size;
    opt.key_index = index;
    opt.key_ring_size = ring;
    opt.shared_key_mode = shared;
    return cohavora_room_e2ee_enable(room(h), &opt);
}
ENTRY(jint, setKey)(JNIEnv *e, jclass, jlong h, jbyteArray key, jint index) {
    Input input(e, key);
    return cohavora_room_e2ee_set_shared_key(room(h), input.raw(), input.size, index);
}
ENTRY(jint, ratchetKey)(JNIEnv *e, jclass, jlong h, jint index, jbyteArray output) {
    if (!output || e->GetArrayLength(output) != 32)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    uint8_t key[32]{};
    size_t size = 0;
    auto status = cohavora_room_e2ee_ratchet_shared_key(room(h), index, key, sizeof(key), &size);
    if (status == COHAVORA_STATUS_OK)
        e->SetByteArrayRegion(output, 0, size, reinterpret_cast<jbyte *>(key));
    return status;
}
ENTRY(jlongArray, encryptionStatus)(JNIEnv *e, jclass, jlong h) {
    cohavora_e2ee_status status{};
    status.struct_size = sizeof(status);
    if (cohavora_room_e2ee_get_status(room(h), &status) != COHAVORA_STATUS_OK)
        return nullptr;
    return longs(e, {status.backend_available, status.enabled, status.encryption_type,
                     jlong(status.policy_revision), jlong(status.install_epoch), status.active_track_count,
                     status.protected_track_count});
}
ENTRY(jlong, createVideo)(JNIEnv *, jclass, jlong h, jint width, jint height) {
    cohavora_video_source *source = nullptr;
    cohavora_video_source_create(runtime(h), width, height, &source);
    return reinterpret_cast<jlong>(source);
}
ENTRY(jlong, createAudio)(JNIEnv *, jclass, jlong h, jint rate, jint channels, jint queue) {
    cohavora_audio_source *source = nullptr;
    cohavora_audio_source_create(runtime(h), rate, channels, queue, &source);
    return reinterpret_cast<jlong>(source);
}
ENTRY(void, destroyVideo)(JNIEnv *, jclass, jlong h) {
    cohavora_video_source_destroy(pointer<cohavora_video_source>(h));
}
ENTRY(void, destroyAudio)(JNIEnv *, jclass, jlong h) {
    cohavora_audio_source_destroy(pointer<cohavora_audio_source>(h));
}
ENTRY(jint, pushAudio)(JNIEnv *e, jclass, jlong h, jshortArray samples, jint rate, jint channels,
                       jint timeout) {
    if (!samples || channels <= 0)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto length = e->GetArrayLength(samples);
    if (!length || length % channels)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto pcm = e->GetShortArrayElements(samples, nullptr);
    if (!pcm)
        return COHAVORA_STATUS_INTERNAL_ERROR;
    cohavora_audio_frame_view frame{sizeof(frame), pcm, size_t(length / channels), rate, channels};
    auto status = cohavora_audio_source_push_pcm(pointer<cohavora_audio_source>(h), &frame, timeout);
    e->ReleaseShortArrayElements(samples, pcm, JNI_ABORT);
    return status;
}
ENTRY(jint, pushVideo)(JNIEnv *e, jclass, jlong h, jint format, jint width, jint height, jint rotation,
                       jlong ts, jobjectArray planes, jintArray strides) {
    if (!planes || !strides || width <= 0 || height <= 0)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto count = e->GetArrayLength(planes);
    if (count < 1 || count > 3 || count != e->GetArrayLength(strides))
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    jint stride[3]{};
    e->GetIntArrayRegion(strides, 0, count, stride);
    cohavora_video_frame_view frame{};
    frame.struct_size = sizeof(frame);
    frame.pixel_format = format;
    frame.width = width;
    frame.height = height;
    frame.rotation_degrees = rotation;
    frame.timestamp_us = ts;
    frame.plane_count = count;
    for (int i = 0; i < count; ++i) {
        auto buffer = e->GetObjectArrayElement(planes, i);
        if (!buffer || stride[i] <= 0)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        auto capacity = e->GetDirectBufferCapacity(buffer);
        if (capacity <= 0 || capacity > UINT32_MAX)
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        frame.planes[i].data = static_cast<const uint8_t *>(e->GetDirectBufferAddress(buffer));
        frame.planes[i].stride_bytes = stride[i];
        frame.planes[i].byte_count = static_cast<uint32_t>(capacity);
    }
    return cohavora_video_source_push_frame(pointer<cohavora_video_source>(h), &frame);
}
ENTRY(jint, publishVideo)(JNIEnv *e, jclass, jlong h, jlong source, jint kind, jstring name, jstring codec,
                          jboolean simulcast, jobject cb) {
    auto trackName = JStringToUtf8(e, name);
    auto videoCodec = JStringToUtf8(e, codec);
    cohavora_video_publish_options opt{sizeof(opt),        kind,      trackName.c_str(),
                                       videoCodec.c_str(), simulcast, {}};
    return async(e, h, cb, [&](auto *r, auto *ctx) {
        return cohavora_room_publish_video_track_async(r, pointer<cohavora_video_source>(source), &opt,
                                                       published, ctx);
    });
}
ENTRY(jint, publishAudio)(JNIEnv *e, jclass, jlong h, jlong source, jint kind, jstring name, jstring codec,
                          jint bitrate, jboolean dtx, jboolean red, jobject cb) {
    auto trackName = JStringToUtf8(e, name);
    auto audioCodec = JStringToUtf8(e, codec);
    cohavora_audio_publish_options opt{sizeof(opt), kind, trackName.c_str(), audioCodec.c_str(), bitrate, dtx,
                                       red,         {}};
    return async(e, h, cb, [&](auto *r, auto *ctx) {
        return cohavora_room_publish_audio_track_async(r, pointer<cohavora_audio_source>(source), &opt,
                                                       published, ctx);
    });
}
ENTRY(jint, unpublish)(JNIEnv *e, jclass, jlong h, jstring sid, jobject cb) {
    auto id = JStringToUtf8(e, sid);
    return async(e, h, cb, [&](auto *r, auto *ctx) {
        return cohavora_room_unpublish_track_async(r, id.c_str(), unpublished, ctx);
    });
}
ENTRY(jlong, retainFrame)(JNIEnv *, jclass, jlong h) {
    return reinterpret_cast<jlong>(cohavora_video_frame_retain(pointer<cohavora_video_frame>(h)));
}
ENTRY(void, releaseFrame)(JNIEnv *, jclass, jlong h, jint kind, jlong value, jlong handle, jint fd) {
    lk_native_sync_token sync{sizeof(sync), uint32_t(kind), uint64_t(value), uintptr_t(handle), fd, 0};
    cohavora_video_frame_release_with_sync(pointer<cohavora_video_frame>(h), kind ? &sync : nullptr);
}
ENTRY(jlongArray, frameInfo)(JNIEnv *e, jclass, jlong h) {
    cohavora_video_frame_view f{};
    f.struct_size = sizeof(f);
    if (cohavora_video_frame_get_view(pointer<cohavora_video_frame>(h), &f) != COHAVORA_STATUS_OK)
        return nullptr;
    return longs(e, {f.pixel_format, f.width, f.height, f.rotation_degrees, f.color_matrix, f.color_range,
                     f.timestamp_us, f.plane_count, f.planes[0].stride_bytes, f.planes[1].stride_bytes,
                     f.planes[2].stride_bytes});
}
ENTRY(jlongArray, nativeFrameInfo)(JNIEnv *e, jclass, jlong h) {
    cohavora_video_frame_view f{};
    f.struct_size = sizeof(f);
    if (cohavora_video_frame_get_view(pointer<cohavora_video_frame>(h), &f) != COHAVORA_STATUS_OK ||
        !f.has_native_descriptor)
        return nullptr;
    auto &d = f.native_descriptor;
    return longs(e, {d.frame_kind, d.path, jlong(d.native_handle), jlong(d.allocation_id),
                     d.ready_sync.sync_kind, jlong(d.ready_sync.value), jlong(d.ready_sync.handle),
                     d.ready_sync.fd});
}
ENTRY(jbyteArray, copyPlane)(JNIEnv *e, jclass, jlong h, jint index) {
    cohavora_video_frame_view f{};
    f.struct_size = sizeof(f);
    if (cohavora_video_frame_get_view(pointer<cohavora_video_frame>(h), &f) != COHAVORA_STATUS_OK ||
        index < 0 || index >= 3 || unsigned(index) >= f.plane_count)
        return nullptr;
    return bytes(e, f.planes[index].data, f.planes[index].byte_count);
}
ENTRY(jint, sendPacket)(JNIEnv *e, jclass, jlong h, jstring topic, jbyteArray payload, jboolean reliable,
                        jobjectArray destinations) {
    Input data(e, payload);
    auto channel = JStringToUtf8(e, topic);
    auto count = destinations ? e->GetArrayLength(destinations) : 0;
    std::vector<std::string> ids(count);
    std::vector<const char *> refs(count);
    for (jsize i = 0; i < count; ++i) {
        auto name = static_cast<jstring>(e->GetObjectArrayElement(destinations, i));
        ids[i] = JStringToUtf8(e, name);
        e->DeleteLocalRef(name);
        if (ids[i].empty() || e->ExceptionCheck())
            return COHAVORA_STATUS_INVALID_ARGUMENT;
        refs[i] = ids[i].c_str();
    }
    cohavora_data_publish_options opt{sizeof(opt), channel.c_str(), refs.data(), refs.size(), reliable, {}};
    return cohavora_room_publish_data(room(h), &opt, data.raw(), data.size);
}
ENTRY(jint, sendText)(JNIEnv *e, jclass, jlong h, jstring topic, jbyteArray payload) {
    Input data(e, payload);
    return cohavora_room_send_text(room(h), JStringToUtf8(e, topic).c_str(), data.chars(), data.size);
}
ENTRY(jint, publishDataTrack)(JNIEnv *e, jclass, jlong h, jstring name, jobject cb) {
    auto id = JStringToUtf8(e, name);
    cohavora_data_track_publish_options opt{sizeof(opt), id.c_str()};
    return async(e, h, cb, [&](auto *r, auto *ctx) {
        return cohavora_room_publish_data_track_async(r, &opt, trackPublished, ctx);
    });
}
ENTRY(jint, pushDataTrack)(JNIEnv *e, jclass, jlong h, jbyteArray payload, jboolean hasTime,
                           jlong timestamp) {
    Input data(e, payload);
    return cohavora_data_track_try_push(pointer<cohavora_local_data_track>(h), data.raw(), data.size, hasTime,
                                        timestamp);
}
ENTRY(jstring, dataTrackSid)(JNIEnv *e, jclass, jlong h) {
    char sid[256]{};
    return cohavora_data_track_sid(pointer<cohavora_local_data_track>(h), sid, sizeof(sid)) ==
                   COHAVORA_STATUS_OK
               ? SafeNewStringUtf(e, sid)
               : nullptr;
}
ENTRY(void, unpublishDataTrack)(JNIEnv *, jclass, jlong h) {
    cohavora_data_track_unpublish(pointer<cohavora_local_data_track>(h));
}
ENTRY(void, destroyDataTrack)(JNIEnv *, jclass, jlong h) {
    cohavora_data_track_destroy(pointer<cohavora_local_data_track>(h));
}
ENTRY(jint, registerRpc)(JNIEnv *e, jclass, jlong h, jstring name) {
    auto owner = pointer<JniRoomWrapper>(h);
    if (!owner || !owner->events)
        return COHAVORA_STATUS_INVALID_STATE;
    return cohavora_room_register_rpc_method(room(h), JStringToUtf8(e, name).c_str(), rpc, owner);
}
ENTRY(jint, unregisterRpc)(JNIEnv *e, jclass, jlong h, jstring name) {
    return cohavora_room_unregister_rpc_method(room(h), JStringToUtf8(e, name).c_str());
}
ENTRY(jint, performRpc)(JNIEnv *e, jclass, jlong h, jstring who, jstring name, jbyteArray payload,
                        jint timeout, jobject cb) {
    if (timeout < 0)
        return COHAVORA_STATUS_INVALID_ARGUMENT;
    auto destination = JStringToUtf8(e, who);
    auto method = JStringToUtf8(e, name);
    Input data(e, payload);
    return async(e, h, cb, [&](auto *r, auto *ctx) {
        return cohavora_room_perform_rpc_async(r, destination.c_str(), method.c_str(), data.chars(),
                                               data.size, timeout, rpcDone, ctx);
    });
}
