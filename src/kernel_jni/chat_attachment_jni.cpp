// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "src/core/chat_attachment_core.h"
#include "src/kernel_jni/jni_room.h"

namespace {

using namespace cohavora::jni;
using namespace cohavora::chat;

struct ChatAttachmentJniSession {
    std::mutex mutex;
    InboundAttachmentAssembler inbound;
    OutboundAttachmentQueue outbound;
};

ChatAttachmentJniSession* SessionFromHandle(jlong handle) {
    return handle != 0 ? reinterpret_cast<ChatAttachmentJniSession*>(handle) : nullptr;
}

std::string BytesToStdString(JNIEnv* env, jbyteArray bytes) {
    if (!env || !bytes) return {};
    const jsize len = env->GetArrayLength(bytes);
    if (env->ExceptionCheck() || len <= 0) {
        ClearPendingJavaException(env);
        return {};
    }
    std::string out(static_cast<std::size_t>(len), '\0');
    env->GetByteArrayRegion(bytes, 0, len, reinterpret_cast<jbyte*>(out.data()));
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return {};
    }
    return out;
}

jbyteArray SafeBytesToJByteArray(JNIEnv* env, const std::vector<std::uint8_t>& bytes) {
    if (!env) return nullptr;
    jbyteArray out = env->NewByteArray(static_cast<jsize>(bytes.size()));
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    if (!bytes.empty()) {
        env->SetByteArrayRegion(
            out, 0, static_cast<jsize>(bytes.size()),
            reinterpret_cast<const jbyte*>(bytes.data()));
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
    }
    return out;
}

jobjectArray PackInboundStep(JNIEnv* env, const InboundStepResult& step) {
    if (!env) return nullptr;
    jclass objCls = env->FindClass("java/lang/Object");
    if (!objCls || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }
    jobjectArray out = env->NewObjectArray(3, objCls, nullptr);
    env->DeleteLocalRef(objCls);
    if (!out || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        return nullptr;
    }

    const jlong scalars[6] = {
        static_cast<jlong>(step.status),
        static_cast<jlong>(step.failure_code),
        static_cast<jlong>(step.total_size),
        static_cast<jlong>(step.seq),
        static_cast<jlong>(step.progress),
        step.is_private ? 1LL : 0LL,
    };
    jlongArray scalarArr = env->NewLongArray(6);
    if (!scalarArr || env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }
    env->SetLongArrayRegion(scalarArr, 0, 6, scalars);
    if (!env->ExceptionCheck()) {
        env->SetObjectArrayElement(out, 0, scalarArr);
    }
    env->DeleteLocalRef(scalarArr);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }

    jobjectArray metaArr = PackStringArray(env, {
        step.ui_transfer_id,
        step.sender_identity,
        step.sender_name,
        step.media_type,
        step.file_name,
        step.file_hash_hex,
        step.recipient_identity,
    });
    if (!metaArr) {
        env->DeleteLocalRef(out);
        return nullptr;
    }
    env->SetObjectArrayElement(out, 1, metaArr);
    env->DeleteLocalRef(metaArr);
    if (env->ExceptionCheck()) {
        ClearPendingJavaException(env);
        env->DeleteLocalRef(out);
        return nullptr;
    }

    if (step.status == InboundStatus::Completed && !step.completed_bytes.empty()) {
        jbyteArray dataArr = SafeBytesToJByteArray(env, step.completed_bytes);
        if (!dataArr) {
            env->DeleteLocalRef(out);
            return nullptr;
        }
        env->SetObjectArrayElement(out, 2, dataArr);
        env->DeleteLocalRef(dataArr);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
    }
    return out;
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        return reinterpret_cast<jlong>(new ChatAttachmentJniSession());
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeDestroy(JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        delete SessionFromHandle(handle);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeSha256Hex(
    JNIEnv* env, jclass, jbyteArray data) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string raw = BytesToStdString(env, data);
        const auto digest = ComputeSha256Bytes(
            reinterpret_cast<const std::uint8_t*>(raw.data()),
            raw.size());
        const std::string hex = FormatSha256HexLower(digest);
        return SafeNewStringUtf(env, hex);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeBuildChatTextJson(
    JNIEnv* env, jclass, jstring messageId, jstring text, jlong seq,
    jboolean isPrivate, jstring toIdentity) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string json = BuildChatTextJson(
            JStringToUtf8(env, messageId),
            JStringToUtf8(env, text),
            static_cast<std::int64_t>(seq),
            isPrivate == JNI_TRUE,
            JStringToUtf8(env, toIdentity));
        return SafeNewStringUtf(env, json);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeBuildChatRecallJson(
    JNIEnv* env, jclass, jstring messageId, jboolean isPrivate, jstring toIdentity) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string json = BuildChatRecallJson(
            JStringToUtf8(env, messageId),
            isPrivate == JNI_TRUE,
            JStringToUtf8(env, toIdentity));
        return SafeNewStringUtf(env, json);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeParsePacket(
    JNIEnv* env, jclass, jbyteArray rawBytes, jstring localIdentity) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        const std::string raw = BytesToStdString(env, rawBytes);
        const std::string localId = JStringToUtf8(env, localIdentity);
        const ParsedChatPacket pkt = ParseChatPacket(raw, localId);

        jclass objCls = env->FindClass("java/lang/Object");
        if (!objCls || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        jobjectArray out = env->NewObjectArray(3, objCls, nullptr);
        env->DeleteLocalRef(objCls);
        if (!out || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }

        const jlong scalars[4] = {
            static_cast<jlong>(pkt.kind),
            pkt.is_private ? 1LL : 0LL,
            static_cast<jlong>(pkt.seq),
            static_cast<jlong>(pkt.total_size),
        };
        jlongArray scalarArr = env->NewLongArray(4);
        if (!scalarArr || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        env->SetLongArrayRegion(scalarArr, 0, 4, scalars);
        if (!env->ExceptionCheck()) {
            env->SetObjectArrayElement(out, 0, scalarArr);
        }
        env->DeleteLocalRef(scalarArr);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }

        jobjectArray strs = PackStringArray(env, {
            pkt.to_identity,
            pkt.message_id,
            pkt.text,
            pkt.transfer_id,
            pkt.media_type,
            pkt.file_name,
            pkt.file_hash_hex,
        });
        if (!strs) {
            env->DeleteLocalRef(out);
            return nullptr;
        }
        env->SetObjectArrayElement(out, 1, strs);
        env->DeleteLocalRef(strs);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        return out;
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeEnqueueOutgoing(
    JNIEnv* env, jclass, jlong handle,
    jstring messageId, jstring mediaType, jstring fileName,
    jbyteArray payloadBytes, jlong seq, jstring recipientIdentity,
    jobjectArray authorizedRecipients, jlong nowMs) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;

        const jsize len = payloadBytes ? env->GetArrayLength(payloadBytes) : 0;
        if (env->ExceptionCheck() || len < 0) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        std::vector<std::uint8_t> buf;
        if (len > 0) {
            buf.resize(static_cast<std::size_t>(len));
            env->GetByteArrayRegion(payloadBytes, 0, len, reinterpret_cast<jbyte*>(buf.data()));
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return nullptr;
            }
        }
        const auto msgId = JStringToUtf8(env, messageId);
        const auto mType = JStringToUtf8(env, mediaType);
        const auto fName = JStringToUtf8(env, fileName);
        const auto recip = JStringToUtf8(env, recipientIdentity);
        const auto authSet = JStringArrayToSet(env, authorizedRecipients);

        OutboundEnqueueResult res;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            res = sess->outbound.Enqueue(
                msgId,
                mType,
                fName,
                buf.data(),
                buf.size(),
                static_cast<std::int64_t>(seq),
                recip,
                authSet,
                static_cast<std::int64_t>(nowMs));
        }
        std::vector<std::uint8_t>{}.swap(buf);

        return PackStringArray(env, {
            res.accepted ? "1" : "0",
            res.error_code,
            res.transfer_id,
            res.file_hash_hex,
            std::to_string(res.total_chunks),
            res.start_packet_json,
        });
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativePollNextOutbound(
    JNIEnv* env, jclass, jlong handle, jlong nowMs,
    jlong sctpBufferedBytes, jobjectArray activePeerIdentities) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        const auto peers = JStringArrayToSet(env, activePeerIdentities);

        OutboundSendStep step;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            step = sess->outbound.PollNextPacket(
                static_cast<std::int64_t>(nowMs),
                static_cast<std::uint64_t>(sctpBufferedBytes > 0 ? sctpBufferedBytes : 0),
                peers);
        }

        jclass objCls = env->FindClass("java/lang/Object");
        if (!objCls || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        jobjectArray out = env->NewObjectArray(3, objCls, nullptr);
        env->DeleteLocalRef(objCls);
        if (!out || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }

        const jlong scalars[4] = {
            static_cast<jlong>(step.action),
            static_cast<jlong>(step.progress),
            step.completed ? 1LL : 0LL,
            static_cast<jlong>(step.total_size),
        };
        jlongArray scalarArr = env->NewLongArray(4);
        if (!scalarArr || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        env->SetLongArrayRegion(scalarArr, 0, 4, scalars);
        if (!env->ExceptionCheck()) {
            env->SetObjectArrayElement(out, 0, scalarArr);
        }
        env->DeleteLocalRef(scalarArr);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }

        jobjectArray metaArr = PackStringArray(env, {
            step.message_id,
            step.transfer_id,
            step.media_type,
            step.packet_json,
        });
        if (!metaArr) {
            env->DeleteLocalRef(out);
            return nullptr;
        }
        env->SetObjectArrayElement(out, 1, metaArr);
        env->DeleteLocalRef(metaArr);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }

        jobjectArray destArr = StdVectorToJStringArray(env, step.destinations);
        if (!destArr) {
            env->DeleteLocalRef(out);
            return nullptr;
        }
        env->SetObjectArrayElement(out, 2, destArr);
        env->DeleteLocalRef(destArr);
        if (env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        return out;
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeMarkCurrentPacketSent(
    JNIEnv* env, jclass, jlong handle, jlong nowMs) {
    JniBoundaryVoid(env, [&]() {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return;
        std::lock_guard<std::mutex> lock(sess->mutex);
        sess->outbound.MarkCurrentPacketSent(static_cast<std::int64_t>(nowMs));
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeHandleMediaResume(
    JNIEnv* env, jclass, jlong handle, jstring senderIdentity,
    jbyteArray rawBytes, jstring localIdentity, jlong nowMs) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        const ParsedChatPacket pkt = ParseChatPacket(
            BytesToStdString(env, rawBytes),
            JStringToUtf8(env, localIdentity));
        const std::string senderId = JStringToUtf8(env, senderIdentity);

        OutboundResumeHandleResult res;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            res = sess->outbound.HandleResumeRequest(senderId, pkt, static_cast<std::int64_t>(nowMs));
        }
        return PackStringArray(env, {
            res.queued_replay ? "1" : "0",
            res.emit_unavailable ? "1" : "0",
            res.destination_identity,
            res.unavailable_packet_json,
        });
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeCancelOutboundById(
    JNIEnv* env, jclass, jlong handle, jstring id) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        const auto cancelId = JStringToUtf8(env, id);
        std::optional<OutboundCancelledItem> res;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            res = sess->outbound.CancelById(cancelId);
        }
        if (!res) return nullptr;
        return PackStringArray(env, {
            res->message_id,
            res->transfer_id,
            res->media_type,
            std::to_string(res->total_size),
        });
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeOnInboundPacket(
    JNIEnv* env, jclass, jlong handle,
    jlong coordinatorSession, jlong encryptionRevision,
    jlong senderRoomGen, jlong senderIncarnation,
    jstring senderSid, jstring senderIdentity, jstring senderName,
    jstring localIdentity, jbyteArray rawBytes, jlong nowMs) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;

        const std::string raw = BytesToStdString(env, rawBytes);
        const std::string localId = JStringToUtf8(env, localIdentity);
        const ParsedChatPacket pkt = ParseChatPacket(raw, localId);
        ParticipantIdentityKey sender{
            static_cast<std::uint64_t>(senderRoomGen),
            static_cast<std::uint64_t>(senderIncarnation),
            JStringToUtf8(env, senderSid),
            JStringToUtf8(env, senderIdentity),
        };
        const std::string sName = JStringToUtf8(env, senderName);

        InboundStepResult step;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (pkt.kind == ChatPacketKind::MediaUnavailable) {
                step = sess->inbound.OnMediaUnavailable(
                    static_cast<std::uint64_t>(coordinatorSession),
                    static_cast<std::uint64_t>(encryptionRevision),
                    sender,
                    pkt.transfer_id,
                    static_cast<std::int64_t>(nowMs));
            } else {
                step = sess->inbound.OnMediaPacket(
                    static_cast<std::uint64_t>(coordinatorSession),
                    static_cast<std::uint64_t>(encryptionRevision),
                    sender,
                    sName,
                    pkt,
                    static_cast<std::int64_t>(nowMs));
            }
        }
        return PackInboundStep(env, step);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeCancelInboundTransfer(
    JNIEnv* env, jclass, jlong handle, jstring uiTransferId, jlong nowMs) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        const auto tid = JStringToUtf8(env, uiTransferId);
        InboundStepResult step;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            step = sess->inbound.CancelTransfer(
                tid,
                static_cast<std::int64_t>(nowMs));
        }
        if (step.status == InboundStatus::Ignored) return nullptr;
        return PackInboundStep(env, step);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeCancelInboundParticipant(
    JNIEnv* env, jclass, jlong handle,
    jlong senderRoomGen, jlong senderIncarnation,
    jstring senderSid, jstring senderIdentity, jlong nowMs) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        ParticipantIdentityKey key{
            static_cast<std::uint64_t>(senderRoomGen),
            static_cast<std::uint64_t>(senderIncarnation),
            JStringToUtf8(env, senderSid),
            JStringToUtf8(env, senderIdentity),
        };
        std::vector<InboundStepResult> steps;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            steps = sess->inbound.CancelParticipantTransfers(key, static_cast<std::int64_t>(nowMs));
        }
        std::vector<std::string> ids;
        ids.reserve(steps.size());
        for (const auto& s : steps) ids.push_back(s.ui_transfer_id);
        return StdVectorToJStringArray(env, ids);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeRestoreParticipant(
    JNIEnv* env, jclass, jlong handle,
    jlong oldRoomGen, jlong oldIncarnation, jstring oldSid, jstring identity,
    jlong newRoomGen, jlong newIncarnation, jstring newSid, jlong nowMs) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        const std::string ident = JStringToUtf8(env, identity);
        ParticipantIdentityKey oldKey{
            static_cast<std::uint64_t>(oldRoomGen),
            static_cast<std::uint64_t>(oldIncarnation),
            JStringToUtf8(env, oldSid),
            ident,
        };
        ParticipantIdentityKey newKey{
            static_cast<std::uint64_t>(newRoomGen),
            static_cast<std::uint64_t>(newIncarnation),
            JStringToUtf8(env, newSid),
            ident,
        };
        std::vector<InboundStepResult> steps;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            steps = sess->inbound.RestoreParticipantTransfers(
                oldKey, newKey, static_cast<std::int64_t>(nowMs));
        }
        std::vector<std::string> ids;
        ids.reserve(steps.size());
        for (const auto& s : steps) ids.push_back(s.ui_transfer_id);
        return StdVectorToJStringArray(env, ids);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeResetOnLeave(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        std::vector<std::string> cancelledIds;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            const auto out = sess->outbound.ClearAll();
            const auto in = sess->inbound.ClearAll();
            cancelledIds.reserve(out.size() + in.size());
            for (const auto& item : out) cancelledIds.push_back(item.message_id);
            for (const auto& item : in) cancelledIds.push_back(item.ui_transfer_id);
        }
        return StdVectorToJStringArray(env, cancelledIds);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeOnEncryptionChanged(
    JNIEnv* env, jclass, jlong handle) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        std::vector<std::string> cancelledIds;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            const auto out = sess->outbound.ClearAll();
            const auto in = sess->inbound.OnEncryptionChanged();
            cancelledIds.reserve(out.size() + in.size());
            for (const auto& item : out) cancelledIds.push_back(item.message_id);
            for (const auto& item : in) cancelledIds.push_back(item.ui_transfer_id);
        }
        return StdVectorToJStringArray(env, cancelledIds);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeTickInboundRecovery(
    JNIEnv* env, jclass, jlong handle, jlong nowMs, jboolean force,
    jobjectArray activePeerIdentitySidPairs, jobjectArray validSenderIdentities) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;

        std::map<std::string, std::string> activePeers;
        if (activePeerIdentitySidPairs) {
            const jsize len = env->GetArrayLength(activePeerIdentitySidPairs);
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                return nullptr;
            }
            for (jsize i = 0; i + 1 < len; i += 2) {
                auto idObj = static_cast<jstring>(env->GetObjectArrayElement(activePeerIdentitySidPairs, i));
                auto sidObj = !env->ExceptionCheck()
                    ? static_cast<jstring>(env->GetObjectArrayElement(activePeerIdentitySidPairs, i + 1))
                    : nullptr;
                if (env->ExceptionCheck()) {
                    if (idObj) env->DeleteLocalRef(idObj);
                    if (sidObj) env->DeleteLocalRef(sidObj);
                    ClearPendingJavaException(env);
                    break;
                }
                std::string id = JStringToUtf8(env, idObj);
                std::string sid = JStringToUtf8(env, sidObj);
                if (idObj) env->DeleteLocalRef(idObj);
                if (sidObj) env->DeleteLocalRef(sidObj);
                if (!id.empty() && !sid.empty()) activePeers.emplace(std::move(id), std::move(sid));
            }
        }
        const auto validSenders = JStringArrayToSet(env, validSenderIdentities);

        InboundRecoveryTickResult tick;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            tick = sess->inbound.TickRecovery(
                static_cast<std::int64_t>(nowMs),
                force == JNI_TRUE,
                activePeers,
                validSenders);
        }

        jclass objCls = env->FindClass("java/lang/Object");
        if (!objCls || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }
        jobjectArray out = env->NewObjectArray(4, objCls, nullptr);
        env->DeleteLocalRef(objCls);
        if (!out || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            return nullptr;
        }

        std::vector<std::string> failedIds;
        std::vector<jint> failedCodes;
        failedIds.reserve(tick.failures.size());
        failedCodes.reserve(tick.failures.size());
        for (const auto& f : tick.failures) {
            failedIds.push_back(f.ui_transfer_id);
            failedCodes.push_back(static_cast<jint>(f.failure_code));
        }

        std::vector<std::string> resumeTargets;
        std::vector<std::string> resumeJsons;
        resumeTargets.reserve(tick.resume_requests.size());
        resumeJsons.reserve(tick.resume_requests.size());
        for (const auto& r : tick.resume_requests) {
            resumeTargets.push_back(r.sender_key.identity);
            resumeJsons.push_back(r.request_json);
        }

        jobjectArray fIdArr = StdVectorToJStringArray(env, failedIds);
        jintArray fCodeArr = fIdArr ? env->NewIntArray(static_cast<jsize>(failedCodes.size())) : nullptr;
        if (!fCodeArr || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (fIdArr) env->DeleteLocalRef(fIdArr);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        if (!failedCodes.empty()) {
            env->SetIntArrayRegion(fCodeArr, 0, static_cast<jsize>(failedCodes.size()), failedCodes.data());
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                env->DeleteLocalRef(fCodeArr);
                env->DeleteLocalRef(fIdArr);
                env->DeleteLocalRef(out);
                return nullptr;
            }
        }
        jobjectArray rTgtArr = StdVectorToJStringArray(env, resumeTargets);
        jobjectArray rJsonArr = rTgtArr ? StdVectorToJStringArray(env, resumeJsons) : nullptr;
        if (!rTgtArr || !rJsonArr) {
            if (rTgtArr) env->DeleteLocalRef(rTgtArr);
            if (rJsonArr) env->DeleteLocalRef(rJsonArr);
            env->DeleteLocalRef(fCodeArr);
            env->DeleteLocalRef(fIdArr);
            env->DeleteLocalRef(out);
            return nullptr;
        }

        env->SetObjectArrayElement(out, 0, fIdArr);
        env->DeleteLocalRef(fIdArr);
        bool ok = !env->ExceptionCheck();
        if (ok) {
            env->SetObjectArrayElement(out, 1, fCodeArr);
            ok = !env->ExceptionCheck();
        }
        env->DeleteLocalRef(fCodeArr);
        if (ok) {
            env->SetObjectArrayElement(out, 2, rTgtArr);
            ok = !env->ExceptionCheck();
        }
        env->DeleteLocalRef(rTgtArr);
        if (ok) {
            env->SetObjectArrayElement(out, 3, rJsonArr);
            ok = !env->ExceptionCheck();
        }
        env->DeleteLocalRef(rJsonArr);
        if (!ok) {
            ClearPendingJavaException(env);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        return out;
    });
}

} // extern "C"
