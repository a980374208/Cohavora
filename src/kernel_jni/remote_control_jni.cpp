// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "jni_room.h"
#include "src/core/remote_control/remote_control.h"
#include "src/core/remote_control/share_annotation.h"

namespace {
namespace rc = livekit::remote_control;
using cohavora::jni::ClearPendingJavaException;
using cohavora::jni::JniBoundary;
using cohavora::jni::JniBoundaryVoid;
using cohavora::jni::JStringToUtf8;
using cohavora::jni::SafeNewStringUtf;

class AndroidRuntime final {
public:
    AndroidRuntime(JNIEnv* env, jobject host)
        : runtime(makeHooks()) {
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
        if (env->ExceptionCheck() || !ready()) {
            ClearPendingJavaException(env);
            send_ = nullptr;
            current_ = nullptr;
            newId_ = nullptr;
            project_ = nullptr;
        }
    }
    bool ready() const { return send_ && current_ && newId_ && project_; }

    struct Call {
        Call(AndroidRuntime& runtime, JNIEnv* env, jobject host) : runtime(runtime) {
            runtime.env_ = env;
            runtime.host_ = host;
        }
        ~Call() { runtime.host_ = nullptr; runtime.env_ = nullptr; }
        AndroidRuntime& runtime;
    };
    rc::Runtime::Current currentCheck(rc::Peer peer) {
        return [this, peer = std::move(peer)] {
            if (!env_ || env_->ExceptionCheck() || env_->PushLocalFrame(8) != JNI_OK) {
                ClearPendingJavaException(env_);
                return false;
            }
            const auto identity = SafeNewStringUtf(env_, peer.identity);
            const bool current = identity && !env_->ExceptionCheck() &&
                env_->CallBooleanMethod(host_, current_, identity, jlong(peer.generation), jlong(peer.incarnation));
            const bool ok = !env_->ExceptionCheck();
            ClearPendingJavaException(env_);
            env_->PopLocalFrame(nullptr);
            return current && ok;
        };
    }

    rc::Runtime runtime;
private:
    rc::Runtime::Hooks makeHooks() {
        rc::Runtime::Hooks hooks;
        hooks.capabilities = [] {
            rc::Capabilities caps;
            caps.controller.status = rc::CapabilityStatus::Available;
            caps.controllerKeys = rc::NativeKeyEncoding::PointerOnly;
            return caps;
        };
        hooks.send = [this](std::string_view peer, std::string_view wire) {
            if (!env_ || env_->ExceptionCheck() || env_->PushLocalFrame(10) != JNI_OK) {
                ClearPendingJavaException(env_);
                return false;
            }
            const auto identity = SafeNewStringUtf(env_, peer);
            const auto bytes = (identity && !env_->ExceptionCheck())
                ? env_->NewByteArray(static_cast<jsize>(wire.size()))
                : nullptr;
            if (bytes && !env_->ExceptionCheck() && !wire.empty()) {
                env_->SetByteArrayRegion(bytes, 0, static_cast<jsize>(wire.size()),
                    reinterpret_cast<const jbyte*>(wire.data()));
            }
            const bool sent = bytes && !env_->ExceptionCheck() &&
                env_->CallBooleanMethod(host_, send_, identity, bytes);
            const bool ok = !env_->ExceptionCheck();
            ClearPendingJavaException(env_);
            env_->PopLocalFrame(nullptr);
            return sent && ok;
        };
        hooks.newId = [this] {
            if (!env_ || env_->ExceptionCheck() || env_->PushLocalFrame(8) != JNI_OK) {
                ClearPendingJavaException(env_);
                return std::string{};
            }
            const auto id = static_cast<jstring>(env_->CallObjectMethod(host_, newId_));
            const auto result = env_->ExceptionCheck() ? std::string{} : JStringToUtf8(env_, id);
            ClearPendingJavaException(env_);
            env_->PopLocalFrame(nullptr);
            return result;
        };
        hooks.project = [this](const rc::Projection& p) {
            if (!env_ || env_->ExceptionCheck() || env_->PushLocalFrame(20) != JNI_OK) {
                ClearPendingJavaException(env_);
                return;
            }
            const auto peer = SafeNewStringUtf(env_, p.peer);
            const auto grant = (peer && !env_->ExceptionCheck()) ? SafeNewStringUtf(env_, p.grant) : nullptr;
            const auto track = (grant && !env_->ExceptionCheck()) ? SafeNewStringUtf(env_, p.track) : nullptr;
            if (track && !env_->ExceptionCheck()) {
                env_->CallVoidMethod(host_, project_, jint(p.state), jint(p.reason), peer, grant, track,
                    jint(p.width), jint(p.height), jlong(p.inputEpoch), jboolean(p.inputPaused), jboolean(p.hosting));
            }
            ClearPendingJavaException(env_);
            env_->PopLocalFrame(nullptr);
        };
        return hooks;
    }
    JNIEnv* env_ = nullptr;
    jobject host_ = nullptr;
    jmethodID send_ = nullptr, current_ = nullptr, newId_ = nullptr, project_ = nullptr;
};

template<class Fn>
void WithRuntime(JNIEnv* env, jobject host, jlong handle, Fn fn) {
    auto* bridge = reinterpret_cast<AndroidRuntime*>(handle);
    if (!bridge || !host) return;
    AndroidRuntime::Call call(*bridge, env, host);
    try { fn(*bridge); }
    catch (...) {
        try { bridge->runtime.stop(rc::Reason::Protocol); } catch (...) {}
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
            rc::Peer peer{JStringToUtf8(env, identity), uint64_t(generation), uint64_t(incarnation)};
            bridge.runtime.request(peer, bridge.currentCheck(peer), JStringToUtf8(env, track), now);
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_receive(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring identity, jlong generation, jlong incarnation, jbyteArray wire, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (!wire || generation <= 0 || incarnation <= 0 || now < 0) return;
        const auto size = env->GetArrayLength(wire);
        if (!size || size > rc::MaxWireBytes) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            std::string data(static_cast<size_t>(size), '\0');
            env->GetByteArrayRegion(wire, 0, size, reinterpret_cast<jbyte*>(data.data()));
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return;
            }
            const auto message = rc::Decode(data);
            if (!message) return;
            rc::Peer peer{JStringToUtf8(env, identity), uint64_t(generation), uint64_t(incarnation)};
            bridge.runtime.receive(*message, peer, bridge.currentCheck(peer), now);
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_activate(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring grant, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (now < 0) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            bridge.runtime.activate(JStringToUtf8(env, grant), now);
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_pause(JNIEnv* env, jclass, jlong handle, jobject host,
        jstring grant, jboolean paused, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (now < 0) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) {
            bridge.runtime.pause(paused, JStringToUtf8(env, grant), now);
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
            bridge.runtime.input({rc::InputKind::Move, uint16_t(x), uint16_t(y)}, id, now, epoch);
            rc::Input input{rc::InputKind::Button, uint16_t(x), uint16_t(y), button, true, false};
            bridge.runtime.input(input, id, now, epoch);
            input.down = false;
            bridge.runtime.input(input, id, now, epoch);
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
            bridge.runtime.input({rc::InputKind::Move, uint16_t(x), uint16_t(y)}, id, now, epoch);
            bridge.runtime.input({rc::InputKind::Wheel, uint16_t(x), uint16_t(y), delta},
                id, now, epoch);
        });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_tick(JNIEnv* env, jclass, jlong handle, jobject host, jlong now) {
    JniBoundaryVoid(env, [&] {
        if (now < 0) return;
        WithRuntime(env, host, handle, [&](AndroidRuntime& bridge) { bridge.runtime.tick(now); });
    });
}

extern "C" JNIEXPORT void JNICALL
Java_com_cohavora_kernel_RemoteControlNative_stop(JNIEnv* env, jclass, jlong handle, jobject host) {
    JniBoundaryVoid(env, [&] {
        WithRuntime(env, host, handle, [](AndroidRuntime& bridge) { bridge.runtime.stop(); });
    });
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_KernelV1_validateRemoteControlPacket(JNIEnv* env, jclass, jstring packet) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        using namespace livekit::remote_control;
        if (!packet || env->GetStringLength(packet) > MaxWireBytes) return JNI_FALSE;
        const auto decoded = Decode(cohavora::jni::JStringToUtf8(env, packet));
        return decoded && (decoded->kind != Kind::Grant || AcceptsGrant(*decoded)) ? JNI_TRUE : JNI_FALSE;
    });
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_KernelV1_classifyRemoteControlSequence(JNIEnv*, jclass, jlong previous, jlong incoming) {
    using namespace livekit::remote_control;
    if (previous < 0 || incoming < 0) return 0;
    return static_cast<jint>(ClassifySequence(previous, incoming));
}

extern "C" JNIEXPORT jint JNICALL
Java_com_cohavora_kernel_KernelV1_classifyRemoteControlInputAdmission(JNIEnv*, jclass, jlong focus,
        jlong incomingFocus, jlong epoch, jlong incomingEpoch) {
    using namespace livekit::remote_control;
    if (focus < 0 || incomingFocus < 0 || epoch < 0 || incomingEpoch < 0)
        return static_cast<jint>(InputAdmissionResult::Revoke);
    return static_cast<jint>(ClassifyInputAdmission(focus, incomingFocus, epoch, incomingEpoch));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_KernelV1_shouldProjectShareAnnotation(JNIEnv* env, jclass,
        jstring selectedOwner, jstring selectedTrack, jstring sender, jstring owner,
        jstring track, jlong previous, jlong revision, jboolean inVideo) {
    if (previous < 0 || revision <= 0) return JNI_FALSE;
    try {
        using cohavora::jni::JStringToUtf8;
        const auto author = JStringToUtf8(env, sender);
        const auto shareOwner = JStringToUtf8(env, owner);
        const auto shareTrack = JStringToUtf8(env, track);
        return cohavora::annotation::validEnvelope(author, shareOwner, shareTrack, revision, inVideo)
            && cohavora::annotation::shouldProject(JStringToUtf8(env, selectedOwner),
                JStringToUtf8(env, selectedTrack), shareOwner, shareTrack, previous, revision, inVideo);
    } catch (...) {
        return JNI_FALSE;
    }
}
