// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"

#include <cstring>

namespace {
using cohavora::jni::ClearPendingJavaException;
using cohavora::jni::JniBoundary;
using cohavora::jni::JniBoundaryVoid;
using cohavora::jni::JStringToUtf8;
using cohavora::jni::SafeNewStringUtf;

class AndroidRuntime final {
public:
    AndroidRuntime(JNIEnv* env, jobject host) {
        if (!env || !host || env->ExceptionCheck()) return;
        const auto cls = env->GetObjectClass(host);
        if (!cls || env->ExceptionCheck()) {
            if (cls) env->DeleteLocalRef(cls);
            ClearPendingJavaException(env);
            return;
        }
        send_ = env->GetMethodID(cls, "send", "(Ljava/lang/String;[B)Z");
        current_ = (send_ && !env->ExceptionCheck())
            ? env->GetMethodID(cls, "peerCurrent", "(Ljava/lang/String;JJ)Z")
            : nullptr;
        newId_ = (current_ && !env->ExceptionCheck())
            ? env->GetMethodID(cls, "newId", "()Ljava/lang/String;")
            : nullptr;
        project_ = (newId_ && !env->ExceptionCheck())
            ? env->GetMethodID(cls, "project",
                "(IILjava/lang/String;Ljava/lang/String;Ljava/lang/String;IIJZZ)V")
            : nullptr;
        env->DeleteLocalRef(cls);
        if (env->ExceptionCheck() || !methodsReady()) {
            ClearPendingJavaException(env);
            send_ = nullptr;
            current_ = nullptr;
            newId_ = nullptr;
            project_ = nullptr;
            return;
        }
        cohavora_rc_runtime_callbacks cb{};
        cb.struct_size = sizeof(cb);
        cb.user_data = this;
        cb.send_wire = &OnSendWire;
        cb.peer_current = &OnPeerCurrent;
        cb.new_id = &OnNewId;
        cb.on_projection = &OnProjection;
        cb.query_capabilities = &OnQueryCapabilities;
        runtime = cohavora_rc_runtime_create(&cb);
    }

    ~AndroidRuntime() {
        if (runtime) {
            cohavora_rc_runtime_destroy(runtime);
            runtime = nullptr;
        }
    }

    bool ready() const { return methodsReady() && runtime != nullptr; }

    struct Call {
        Call(AndroidRuntime& rt, JNIEnv* env, jobject host) : runtime(rt) {
            runtime.env_ = env;
            runtime.host_ = host;
        }
        ~Call() { runtime.host_ = nullptr; runtime.env_ = nullptr; }
        AndroidRuntime& runtime;
    };

    cohavora_rc_runtime* runtime = nullptr;

private:
    bool methodsReady() const { return send_ && current_ && newId_ && project_; }

    static uint8_t OnSendWire(
        const char* peer_identity,
        const uint8_t* wire,
        size_t wire_len,
        void* user_data) {
        auto* self = static_cast<AndroidRuntime*>(user_data);
        if (!self || !self->env_ || !self->host_ || self->env_->ExceptionCheck() ||
            self->env_->PushLocalFrame(10) != JNI_OK) {
            if (self) ClearPendingJavaException(self->env_);
            return 0;
        }
        JNIEnv* env = self->env_;
        const auto identity = SafeNewStringUtf(env, peer_identity ? peer_identity : "");
        const auto bytes = (identity && !env->ExceptionCheck())
            ? env->NewByteArray(static_cast<jsize>(wire_len))
            : nullptr;
        if (bytes && !env->ExceptionCheck() && wire && wire_len > 0) {
            env->SetByteArrayRegion(
                bytes, 0, static_cast<jsize>(wire_len), reinterpret_cast<const jbyte*>(wire));
        }
        const bool sent = bytes && !env->ExceptionCheck() &&
            env->CallBooleanMethod(self->host_, self->send_, identity, bytes);
        const bool ok = !env->ExceptionCheck();
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
        return (sent && ok) ? 1 : 0;
    }

    static uint8_t OnPeerCurrent(
        const char* peer_identity,
        uint64_t generation,
        uint64_t incarnation,
        void* user_data) {
        auto* self = static_cast<AndroidRuntime*>(user_data);
        if (!self || !self->env_ || !self->host_ || self->env_->ExceptionCheck() ||
            self->env_->PushLocalFrame(8) != JNI_OK) {
            if (self) ClearPendingJavaException(self->env_);
            return 0;
        }
        JNIEnv* env = self->env_;
        const auto identity = SafeNewStringUtf(env, peer_identity ? peer_identity : "");
        const bool current = identity && !env->ExceptionCheck() &&
            env->CallBooleanMethod(
                self->host_,
                self->current_,
                identity,
                static_cast<jlong>(generation),
                static_cast<jlong>(incarnation));
        const bool ok = !env->ExceptionCheck();
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
        return (current && ok) ? 1 : 0;
    }

    static void OnNewId(char* out_buf, size_t out_cap, void* user_data) {
        if (!out_buf || out_cap == 0) return;
        out_buf[0] = '\0';
        auto* self = static_cast<AndroidRuntime*>(user_data);
        if (!self || !self->env_ || !self->host_ || self->env_->ExceptionCheck() ||
            self->env_->PushLocalFrame(8) != JNI_OK) {
            if (self) ClearPendingJavaException(self->env_);
            return;
        }
        JNIEnv* env = self->env_;
        const auto id = static_cast<jstring>(env->CallObjectMethod(self->host_, self->newId_));
        const auto result = env->ExceptionCheck() ? std::string{} : JStringToUtf8(env, id);
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
        const size_t n = result.size() < (out_cap - 1u) ? result.size() : (out_cap - 1u);
        if (n > 0) {
            std::memcpy(out_buf, result.data(), n);
        }
        out_buf[n] = '\0';
    }

    static void OnProjection(const cohavora_rc_projection* p, void* user_data) {
        auto* self = static_cast<AndroidRuntime*>(user_data);
        if (!self || !p || !self->env_ || !self->host_ || self->env_->ExceptionCheck() ||
            self->env_->PushLocalFrame(20) != JNI_OK) {
            if (self) ClearPendingJavaException(self->env_);
            return;
        }
        JNIEnv* env = self->env_;
        const auto peer = SafeNewStringUtf(env, p->peer);
        const auto grant = (peer && !env->ExceptionCheck()) ? SafeNewStringUtf(env, p->grant) : nullptr;
        const auto track = (grant && !env->ExceptionCheck()) ? SafeNewStringUtf(env, p->track) : nullptr;
        if (track && !env->ExceptionCheck()) {
            env->CallVoidMethod(
                self->host_,
                self->project_,
                static_cast<jint>(p->state),
                static_cast<jint>(p->reason),
                peer,
                grant,
                track,
                static_cast<jint>(p->width),
                static_cast<jint>(p->height),
                static_cast<jlong>(p->input_epoch),
                static_cast<jboolean>(p->input_paused != 0),
                static_cast<jboolean>(p->hosting != 0));
        }
        ClearPendingJavaException(env);
        env->PopLocalFrame(nullptr);
    }

    static void OnQueryCapabilities(cohavora_rc_capabilities* out_caps, void*) {
        if (!out_caps) return;
        out_caps->struct_size = sizeof(*out_caps);
        out_caps->controller_status = COHAVORA_RC_CAP_AVAILABLE;
        out_caps->host_status = COHAVORA_RC_CAP_UNSUPPORTED_PLATFORM;
        out_caps->controller_keys = COHAVORA_RC_KEYS_POINTER_ONLY;
    }

    JNIEnv* env_ = nullptr;
    jobject host_ = nullptr;
    jmethodID send_ = nullptr, current_ = nullptr, newId_ = nullptr, project_ = nullptr;
};

template<class Fn>
void WithRuntime(JNIEnv* env, jobject host, jlong handle, Fn fn) {
    auto* bridge = reinterpret_cast<AndroidRuntime*>(handle);
    if (!bridge || !bridge->runtime || !host) return;
    AndroidRuntime::Call call(*bridge, env, host);
    try { fn(*bridge); }
    catch (...) {
        cohavora_rc_runtime_stop(bridge->runtime, COHAVORA_RC_REASON_PROTOCOL);
    }
}
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_RemoteControlNative_create(JNIEnv* env, jclass, jobject host) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        if (!host) return 0;
        auto bridge = std::make_unique<AndroidRuntime>(env, host);
        if (bridge->ready()) return reinterpret_cast<jlong>(bridge.release());
        return 0;
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_destroy(JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&] {
        delete reinterpret_cast<AndroidRuntime*>(handle);
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_request(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring identity, jlong generation, jlong incarnation, jstring track, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (generation <= 0 || incarnation <= 0 || now < 0) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            const std::string id = JStringToUtf8(env, identity);
            const std::string trk = JStringToUtf8(env, track);
            cohavora_rc_peer peer{id.c_str(), static_cast<uint64_t>(generation), static_cast<uint64_t>(incarnation)};
            cohavora_rc_runtime_request(bridge.runtime, &peer, trk.c_str(), static_cast<uint64_t>(now));
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_receive(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring identity, jlong generation, jlong incarnation, jbyteArray wire, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (!wire || generation <= 0 || incarnation <= 0 || now < 0) return;
        const auto size = env->GetArrayLength(wire);
        if (!size || size > COHAVORA_RC_MAX_WIRE_BYTES) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            std::string data(static_cast<size_t>(size), '\0');
            env->GetByteArrayRegion(wire, 0, size, reinterpret_cast<jbyte*>(data.data()));
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return;
            }
            cohavora_rc_message msg{};
            msg.struct_size = sizeof(msg);
            if (cohavora_rc_decode_message(
                    reinterpret_cast<const uint8_t*>(data.data()), data.size(), &msg) != COHAVORA_BIZ_STATUS_OK) {
                return;
            }
            const std::string id = JStringToUtf8(env, identity);
            cohavora_rc_peer peer{id.c_str(), static_cast<uint64_t>(generation), static_cast<uint64_t>(incarnation)};
            cohavora_rc_runtime_receive(bridge.runtime, &msg, &peer, static_cast<uint64_t>(now));
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_activate(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring grant, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (now < 0) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            const std::string grantId = JStringToUtf8(env, grant);
            cohavora_rc_runtime_activate(bridge.runtime, grantId.c_str(), static_cast<uint64_t>(now));
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_pause(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring grant, jboolean paused, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (now < 0) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            const std::string grantId = JStringToUtf8(env, grant);
            cohavora_rc_runtime_pause(
                bridge.runtime, paused == JNI_TRUE ? 1 : 0, grantId.c_str(), static_cast<uint64_t>(now));
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_click(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring grant, jlong epoch, jint x, jint y, jint button, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (epoch <= 0 || now < 0 || x < 0 || x > 65535 || y < 0 || y > 65535 || button < 1 || button > 3) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            const auto id = JStringToUtf8(env, grant);
            const auto now_u = static_cast<uint64_t>(now);
            const auto ep_u = static_cast<uint64_t>(epoch);
            cohavora_rc_input move{};
            move.struct_size = sizeof(move);
            move.kind = COHAVORA_RC_INPUT_MOVE;
            move.x = static_cast<uint16_t>(x);
            move.y = static_cast<uint16_t>(y);
            cohavora_rc_runtime_input(bridge.runtime, &move, id.c_str(), now_u, ep_u);

            cohavora_rc_input btn{};
            btn.struct_size = sizeof(btn);
            btn.kind = COHAVORA_RC_INPUT_BUTTON;
            btn.x = static_cast<uint16_t>(x);
            btn.y = static_cast<uint16_t>(y);
            btn.code = button;
            btn.down = 1;
            cohavora_rc_runtime_input(bridge.runtime, &btn, id.c_str(), now_u, ep_u);

            btn.down = 0;
            cohavora_rc_runtime_input(bridge.runtime, &btn, id.c_str(), now_u, ep_u);
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_scroll(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring grant, jlong epoch, jint x, jint y, jint delta, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (epoch <= 0 || now < 0 || x < 0 || x > 65535 || y < 0 || y > 65535 ||
            delta == 0 || delta < -1200 || delta > 1200) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            const auto id = JStringToUtf8(env, grant);
            const auto now_u = static_cast<uint64_t>(now);
            const auto ep_u = static_cast<uint64_t>(epoch);
            cohavora_rc_input move{};
            move.struct_size = sizeof(move);
            move.kind = COHAVORA_RC_INPUT_MOVE;
            move.x = static_cast<uint16_t>(x);
            move.y = static_cast<uint16_t>(y);
            cohavora_rc_runtime_input(bridge.runtime, &move, id.c_str(), now_u, ep_u);

            cohavora_rc_input wheel{};
            wheel.struct_size = sizeof(wheel);
            wheel.kind = COHAVORA_RC_INPUT_WHEEL;
            wheel.x = static_cast<uint16_t>(x);
            wheel.y = static_cast<uint16_t>(y);
            wheel.code = delta;
            cohavora_rc_runtime_input(bridge.runtime, &wheel, id.c_str(), now_u, ep_u);
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_tick(JNIEnv* env, jclass, jlong handle, jobject host, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (now < 0) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            cohavora_rc_runtime_tick(bridge.runtime, static_cast<uint64_t>(now));
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_stop(JNIEnv* env, jclass, jlong handle, jobject host) {
    JniBoundaryVoid(env, [&] {
        WithRuntime(env, host, handle, [](AndroidRuntime& bridge) {
            cohavora_rc_runtime_stop(bridge.runtime, COHAVORA_RC_REASON_CANCELLED);
        });
    });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_KernelV1_validateRemoteControlPacket(JNIEnv* env, jclass, jstring packet) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        if (!packet || env->GetStringLength(packet) > COHAVORA_RC_MAX_WIRE_BYTES) return JNI_FALSE;
        const auto utf8 = JStringToUtf8(env, packet);
        if (utf8.empty()) return JNI_FALSE;
        cohavora_rc_message msg{};
        msg.struct_size = sizeof(msg);
        if (cohavora_rc_decode_message(
                reinterpret_cast<const uint8_t*>(utf8.data()), utf8.size(), &msg) != COHAVORA_BIZ_STATUS_OK) {
            return JNI_FALSE;
        }
        return (msg.kind != COHAVORA_RC_MSG_GRANT || cohavora_rc_accepts_grant(&msg) != 0)
            ? JNI_TRUE : JNI_FALSE;
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_KernelV1_classifyRemoteControlSequence(JNIEnv* env, jclass, jlong previous, jlong incoming) {
    return JniBoundary<jint>(env, 0, [&]() -> jint {
        if (previous < 0 || incoming < 0) return 0;
        return static_cast<jint>(cohavora_rc_classify_sequence(
            static_cast<uint64_t>(previous), static_cast<uint64_t>(incoming)));
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_KernelV1_classifyRemoteControlInputAdmission(JNIEnv* env, jclass, jlong focus,
        jlong incomingFocus, jlong epoch, jlong incomingEpoch) {
    return JniBoundary<jint>(env, COHAVORA_RC_ADMISSION_REVOKE, [&]() -> jint {
        if (focus < 0 || incomingFocus < 0 || epoch < 0 || incomingEpoch < 0)
            return COHAVORA_RC_ADMISSION_REVOKE;
        return static_cast<jint>(cohavora_rc_classify_input_admission(
            static_cast<uint64_t>(focus),
            static_cast<uint64_t>(incomingFocus),
            static_cast<uint64_t>(epoch),
            static_cast<uint64_t>(incomingEpoch)));
    });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_KernelV1_shouldProjectShareAnnotation(JNIEnv* env, jclass,
        jstring selectedOwner, jstring selectedTrack, jstring sender, jstring owner,
        jstring track, jlong previous, jlong revision, jboolean inVideo) {
    if (previous < 0 || revision <= 0) return JNI_FALSE;
    try {
        const auto author = JStringToUtf8(env, sender);
        const auto shareOwner = JStringToUtf8(env, owner);
        const auto shareTrack = JStringToUtf8(env, track);
        const auto selOwner = JStringToUtf8(env, selectedOwner);
        const auto selTrack = JStringToUtf8(env, selectedTrack);
        const uint8_t videoFlag = (inVideo == JNI_TRUE) ? 1 : 0;
        const bool ok =
            cohavora_annotation_valid_envelope(
                author.c_str(), shareOwner.c_str(), shareTrack.c_str(),
                static_cast<uint64_t>(revision), videoFlag) != 0 &&
            cohavora_annotation_should_project(
                selOwner.c_str(), selTrack.c_str(), shareOwner.c_str(), shareTrack.c_str(),
                static_cast<uint64_t>(previous), static_cast<uint64_t>(revision), videoFlag) != 0;
        return ok ? JNI_TRUE : JNI_FALSE;
    } catch (...) {
        return JNI_FALSE;
    }
}

namespace {
struct RcShaperJniBox {
    std::mutex mutex;
    cohavora_rc_input_shaper* shaper = nullptr;

    RcShaperJniBox() : shaper(cohavora_rc_input_shaper_create()) {}
    ~RcShaperJniBox() {
        if (shaper) {
            cohavora_rc_input_shaper_destroy(shaper);
            shaper = nullptr;
        }
    }
};

jintArray PackShaperBatch(
    JNIEnv* env,
    const cohavora_rc_input* items,
    size_t count) {
    if (!env) return nullptr;
    constexpr size_t kFieldsPerInput = 7;
    const jsize total = static_cast<jsize>(count * kFieldsPerInput);
    jintArray out = env->NewIntArray(total);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    if (count > 0) {
        std::vector<jint> packed(static_cast<size_t>(total));
        for (size_t i = 0; i < count; ++i) {
            const size_t base = i * kFieldsPerInput;
            packed[base + 0] = static_cast<jint>(items[i].kind);
            packed[base + 1] = static_cast<jint>(items[i].x);
            packed[base + 2] = static_cast<jint>(items[i].y);
            packed[base + 3] = static_cast<jint>(items[i].code);
            packed[base + 4] = items[i].down != 0 ? 1 : 0;
            packed[base + 5] = items[i].extended != 0 ? 1 : 0;
            packed[base + 6] = static_cast<jint>(items[i].key_encoding);
        }
        env->SetIntArrayRegion(out, 0, total, packed.data());
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
    }
    return out;
}
} // namespace

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_input(
    JNIEnv* env, jclass, jlong handle, jobject host,
    jstring grant, jlong inputEpoch,
    jint kind, jint x, jint y, jint code,
    jboolean down, jboolean extended, jint keyEncoding, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (inputEpoch <= 0 || now < 0 || x < 0 || x > 65535 || y < 0 || y > 65535 ||
            keyEncoding < 0 || keyEncoding > 255) {
            return;
        }
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            const auto id = JStringToUtf8(env, grant);
            cohavora_rc_input in{};
            in.struct_size = sizeof(in);
            in.kind = static_cast<int32_t>(kind);
            in.x = static_cast<uint16_t>(x);
            in.y = static_cast<uint16_t>(y);
            in.code = static_cast<int32_t>(code);
            in.down = (down == JNI_TRUE) ? 1u : 0u;
            in.extended = (extended == JNI_TRUE) ? 1u : 0u;
            in.key_encoding = static_cast<uint8_t>(keyEncoding);
            cohavora_rc_runtime_input(
                bridge.runtime,
                &in,
                id.c_str(),
                static_cast<uint64_t>(now),
                static_cast<uint64_t>(inputEpoch));
        });
    });
}

extern "C" JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_RemoteControlNative_shaperCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, []() -> jlong {
        auto* box = new RcShaperJniBox();
        if (!box->shaper) {
            delete box;
            return 0;
        }
        return reinterpret_cast<jlong>(box);
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_shaperDestroy(
    JNIEnv* env, jclass, jlong shaperHandle) {
    JniBoundaryVoid(env, [&] {
        if (shaperHandle != 0) {
            delete reinterpret_cast<RcShaperJniBox*>(shaperHandle);
        }
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_shaperReset(
    JNIEnv* env, jclass, jlong shaperHandle) {
    JniBoundaryVoid(env, [&] {
        if (shaperHandle != 0) {
            auto* box = reinterpret_cast<RcShaperJniBox*>(shaperHandle);
            std::lock_guard<std::mutex> lock(box->mutex);
            if (box->shaper) {
                cohavora_rc_input_shaper_reset(box->shaper);
            }
        }
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_com_cohavora_kernel_RemoteControlNative_shaperOffer(
    JNIEnv* env, jclass, jlong shaperHandle,
    jint kind, jint x, jint y, jint code,
    jboolean down, jboolean extended, jint keyEncoding,
    jlong nowMs, jboolean softBackpressure) {
    return JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        if (shaperHandle == 0 || nowMs < 0 || x < 0 || x > 65535 || y < 0 || y > 65535 ||
            keyEncoding < 0 || keyEncoding > 255) {
            return nullptr;
        }
        auto* box = reinterpret_cast<RcShaperJniBox*>(shaperHandle);
        cohavora_rc_input in{};
        in.struct_size = sizeof(in);
        in.kind = static_cast<int32_t>(kind);
        in.x = static_cast<uint16_t>(x);
        in.y = static_cast<uint16_t>(y);
        in.code = static_cast<int32_t>(code);
        in.down = (down == JNI_TRUE) ? 1u : 0u;
        in.extended = (extended == JNI_TRUE) ? 1u : 0u;
        in.key_encoding = static_cast<uint8_t>(keyEncoding);

        cohavora_rc_input batch[4]{};
        size_t outCount = 0;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        {
            std::lock_guard<std::mutex> lock(box->mutex);
            if (!box->shaper) return nullptr;
            st = cohavora_rc_input_shaper_offer(
                box->shaper,
                &in,
                static_cast<uint64_t>(nowMs),
                softBackpressure == JNI_TRUE ? 1u : 0u,
                batch,
                sizeof(batch) / sizeof(batch[0]),
                &outCount);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        return PackShaperBatch(env, batch, outCount);
    });
}

extern "C" JNIEXPORT jintArray JNICALL
Java_com_cohavora_kernel_RemoteControlNative_shaperFlush(
    JNIEnv* env, jclass, jlong shaperHandle,
    jlong nowMs, jboolean softBackpressure) {
    return JniBoundary<jintArray>(env, nullptr, [&]() -> jintArray {
        if (shaperHandle == 0 || nowMs < 0) {
            return nullptr;
        }
        auto* box = reinterpret_cast<RcShaperJniBox*>(shaperHandle);
        cohavora_rc_input batch[4]{};
        size_t outCount = 0;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INVALID_ARGUMENT;
        {
            std::lock_guard<std::mutex> lock(box->mutex);
            if (!box->shaper) return nullptr;
            st = cohavora_rc_input_shaper_flush(
                box->shaper,
                static_cast<uint64_t>(nowMs),
                softBackpressure == JNI_TRUE ? 1u : 0u,
                batch,
                sizeof(batch) / sizeof(batch[0]),
                &outCount);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        return PackShaperBatch(env, batch, outCount);
    });
}
