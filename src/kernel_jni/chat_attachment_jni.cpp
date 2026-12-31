// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "jni_room.h"

namespace {

using namespace cohavora::jni;

struct ChatAttachmentJniSession {
    std::mutex mutex;
    cohavora_attachment_assembler* inbound = nullptr;
    cohavora_outbound_attachment_queue* outbound = nullptr;

    ChatAttachmentJniSession()
        : inbound(cohavora_attachment_assembler_create()),
          outbound(cohavora_outbound_queue_create()) {}

    ~ChatAttachmentJniSession() {
        if (inbound) cohavora_attachment_assembler_destroy(inbound);
        if (outbound) cohavora_outbound_queue_destroy(outbound);
    }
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

struct InboundStepCopy {
    int32_t status = COHAVORA_INBOUND_IGNORED;
    int32_t failure_code = COHAVORA_INBOUND_FAIL_NONE;
    int64_t total_size = 0;
    int64_t seq = 0;
    int32_t progress = 0;
    bool is_private = false;
    std::string ui_transfer_id;
    std::string sender_identity;
    std::string sender_name;
    std::string media_type;
    std::string file_name;
    std::string file_hash_hex;
    std::string recipient_identity;
    std::vector<std::uint8_t> completed_bytes;
};

void VisitCopyInboundStep(const cohavora_attachment_step_view* step, void* user_data) {
    if (!step || !user_data) return;
    auto* out = static_cast<InboundStepCopy*>(user_data);
    out->status = step->status;
    out->failure_code = step->failure_code;
    out->total_size = step->total_size;
    out->seq = step->seq;
    out->progress = step->progress;
    out->is_private = (step->is_private != 0);
    out->ui_transfer_id = step->ui_transfer_id ? step->ui_transfer_id : "";
    out->sender_identity = step->sender_identity ? step->sender_identity : "";
    out->sender_name = step->sender_name ? step->sender_name : "";
    out->media_type = step->media_type ? step->media_type : "";
    out->file_name = step->file_name ? step->file_name : "";
    out->file_hash_hex = step->file_hash_hex ? step->file_hash_hex : "";
    out->recipient_identity = step->recipient_identity ? step->recipient_identity : "";
    out->completed_bytes.clear();
    if (step->status == COHAVORA_INBOUND_COMPLETED && step->completed_bytes && step->completed_bytes_len > 0) {
        out->completed_bytes.assign(
            step->completed_bytes, step->completed_bytes + step->completed_bytes_len);
    }
}

jobjectArray PackInboundStep(JNIEnv* env, const InboundStepCopy& step) {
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

    if (step.status == COHAVORA_INBOUND_COMPLETED && !step.completed_bytes.empty()) {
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

struct ParsedPacketCopy {
    int32_t kind = COHAVORA_CHAT_PACKET_IGNORE;
    bool is_private = false;
    int64_t seq = 0;
    int64_t total_size = 0;
    std::string to_identity;
    std::string message_id;
    std::string text;
    std::string transfer_id;
    std::string media_type;
    std::string file_name;
    std::string file_hash_hex;
};

void VisitCopyParsedPacket(const cohavora_chat_parsed_packet_view* view, void* user_data) {
    if (!view || !user_data) return;
    auto* out = static_cast<ParsedPacketCopy*>(user_data);
    out->kind = view->kind;
    out->is_private = (view->is_private != 0);
    out->seq = view->seq;
    out->total_size = view->total_size;
    out->to_identity = view->to_identity ? view->to_identity : "";
    out->message_id = view->message_id ? view->message_id : "";
    out->text = view->text ? view->text : "";
    out->transfer_id = view->transfer_id ? view->transfer_id : "";
    out->media_type = view->media_type ? view->media_type : "";
    out->file_name = view->file_name ? view->file_name : "";
    out->file_hash_hex = view->file_hash_hex ? view->file_hash_hex : "";
}

std::vector<const char*> ToCStringPointers(const std::vector<std::string>& items) {
    std::vector<const char*> ptrs;
    ptrs.reserve(items.size());
    for (const auto& s : items) {
        ptrs.push_back(s.c_str());
    }
    return ptrs;
}

} // namespace

extern "C" {

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, [&]() -> jlong {
        auto* sess = new ChatAttachmentJniSession();
        if (!sess->inbound || !sess->outbound) {
            delete sess;
            return 0;
        }
        return reinterpret_cast<jlong>(sess);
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
        uint8_t digest[32]{};
        cohavora_chat_compute_sha256(
            raw.empty() ? nullptr : reinterpret_cast<const uint8_t*>(raw.data()),
            raw.size(),
            digest);
        char hex[65]{};
        if (cohavora_chat_format_sha256_hex_lower(digest, hex, sizeof(hex)) != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }
        return SafeNewStringUtf(env, hex);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeBuildChatTextJson(
    JNIEnv* env, jclass, jstring messageId, jstring text, jlong seq,
    jboolean isPrivate, jstring toIdentity) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const auto msgId = JStringToUtf8(env, messageId);
        const auto body = JStringToUtf8(env, text);
        const auto toId = JStringToUtf8(env, toIdentity);
        std::string json;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_chat_build_text_json(
                    msgId.c_str(),
                    body.c_str(),
                    static_cast<int64_t>(seq),
                    isPrivate == JNI_TRUE ? 1 : 0,
                    toId.c_str(),
                    buf,
                    cap,
                    out_len);
            }, json)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, json);
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeBuildChatRecallJson(
    JNIEnv* env, jclass, jstring messageId, jboolean isPrivate, jstring toIdentity) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const auto msgId = JStringToUtf8(env, messageId);
        const auto toId = JStringToUtf8(env, toIdentity);
        std::string json;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_chat_build_recall_json(
                    msgId.c_str(),
                    isPrivate == JNI_TRUE ? 1 : 0,
                    toId.c_str(),
                    buf,
                    cap,
                    out_len);
            }, json)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, json);
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeParsePacket(
    JNIEnv* env, jclass, jbyteArray rawBytes, jstring localIdentity) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        const std::string raw = BytesToStdString(env, rawBytes);
        const std::string localId = JStringToUtf8(env, localIdentity);
        ParsedPacketCopy pkt;
        if (cohavora_chat_parse_packet(
                raw.empty() ? "" : raw.data(),
                raw.size(),
                localId.c_str(),
                &VisitCopyParsedPacket,
                &pkt) != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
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
        const auto authVec = JStringArrayToVector(env, authorizedRecipients);
        const auto authPtrs = ToCStringPointers(authVec);

        struct EnqueueCopy {
            bool accepted = false;
            std::string error_code;
            std::string transfer_id;
            std::string file_hash_hex;
            int32_t total_chunks = 0;
            std::string start_packet_json;
        } res;

        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = cohavora_outbound_queue_enqueue(
                sess->outbound,
                msgId.c_str(),
                mType.c_str(),
                fName.c_str(),
                buf.empty() ? nullptr : buf.data(),
                buf.size(),
                static_cast<int64_t>(seq),
                recip.c_str(),
                authPtrs.empty() ? nullptr : authPtrs.data(),
                authPtrs.size(),
                static_cast<int64_t>(nowMs),
                [](const cohavora_outbound_enqueue_view* view, void* user_data) {
                    if (!view || !user_data) return;
                    auto* dst = static_cast<EnqueueCopy*>(user_data);
                    dst->accepted = (view->accepted != 0);
                    dst->error_code = view->error_code ? view->error_code : "";
                    dst->transfer_id = view->transfer_id ? view->transfer_id : "";
                    dst->file_hash_hex = view->file_hash_hex ? view->file_hash_hex : "";
                    dst->total_chunks = view->total_chunks;
                    if (view->start_packet_json && view->start_packet_json_len > 0) {
                        dst->start_packet_json.assign(view->start_packet_json, view->start_packet_json_len);
                    }
                },
                &res);
        }
        std::vector<std::uint8_t>{}.swap(buf);
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;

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
        const auto peersVec = JStringArrayToVector(env, activePeerIdentities);
        const auto peerPtrs = ToCStringPointers(peersVec);

        struct SendStepCopy {
            int32_t action = COHAVORA_OUTBOUND_IDLE;
            int32_t progress = 0;
            bool completed = false;
            int64_t total_size = 0;
            std::string message_id;
            std::string transfer_id;
            std::string media_type;
            std::string packet_json;
            std::vector<std::string> destinations;
        } step;

        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = cohavora_outbound_queue_poll_next_packet(
                sess->outbound,
                static_cast<int64_t>(nowMs),
                static_cast<uint64_t>(sctpBufferedBytes > 0 ? sctpBufferedBytes : 0),
                peerPtrs.empty() ? nullptr : peerPtrs.data(),
                peerPtrs.size(),
                [](const cohavora_outbound_send_step_view* view, void* user_data) {
                    if (!view || !user_data) return;
                    auto* dst = static_cast<SendStepCopy*>(user_data);
                    dst->action = view->action;
                    dst->progress = view->progress;
                    dst->completed = (view->completed != 0);
                    dst->total_size = view->total_size;
                    dst->message_id = view->message_id ? view->message_id : "";
                    dst->transfer_id = view->transfer_id ? view->transfer_id : "";
                    dst->media_type = view->media_type ? view->media_type : "";
                    if (view->packet_json && view->packet_json_len > 0) {
                        dst->packet_json.assign(view->packet_json, view->packet_json_len);
                    }
                    dst->destinations.reserve(view->destination_count);
                    for (size_t i = 0; i < view->destination_count; ++i) {
                        dst->destinations.emplace_back(
                            view->destinations && view->destinations[i] ? view->destinations[i] : "");
                    }
                },
                &step);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;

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
        cohavora_outbound_queue_mark_current_packet_sent(sess->outbound, static_cast<int64_t>(nowMs));
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeHandleMediaResume(
    JNIEnv* env, jclass, jlong handle, jstring senderIdentity,
    jbyteArray rawBytes, jstring localIdentity, jlong nowMs) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        const std::string raw = BytesToStdString(env, rawBytes);
        const std::string localId = JStringToUtf8(env, localIdentity);
        const std::string senderId = JStringToUtf8(env, senderIdentity);

        struct ResumeCopy {
            bool queued_replay = false;
            bool emit_unavailable = false;
            std::string destination_identity;
            std::string unavailable_packet_json;
        } res;

        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = cohavora_outbound_queue_handle_resume_request_raw(
                sess->outbound,
                senderId.c_str(),
                localId.c_str(),
                raw.empty() ? "" : raw.data(),
                raw.size(),
                static_cast<int64_t>(nowMs),
                [](const cohavora_outbound_resume_view* view, void* user_data) {
                    if (!view || !user_data) return;
                    auto* dst = static_cast<ResumeCopy*>(user_data);
                    dst->queued_replay = (view->queued_replay != 0);
                    dst->emit_unavailable = (view->emit_unavailable != 0);
                    dst->destination_identity = view->destination_identity ? view->destination_identity : "";
                    if (view->unavailable_packet_json && view->unavailable_packet_json_len > 0) {
                        dst->unavailable_packet_json.assign(
                            view->unavailable_packet_json, view->unavailable_packet_json_len);
                    }
                },
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;
        return PackStringArray(env, {
            res.queued_replay ? "1" : "0",
            res.emit_unavailable ? "1" : "0",
            res.destination_identity,
            res.unavailable_packet_json,
        });
    });
}

static jobjectArray RetireOutboundById(
    JNIEnv* env, jlong handle, jstring id, decltype(&cohavora_outbound_queue_cancel_by_id) retire) {
    return JniBoundary<jobjectArray>(env, nullptr, [&]() -> jobjectArray {
        auto* sess = SessionFromHandle(handle);
        if (!sess) return nullptr;
        const auto cancelId = JStringToUtf8(env, id);

        struct CancelledCopy {
            bool visited = false;
            std::string message_id;
            std::string transfer_id;
            std::string media_type;
            int64_t total_size = 0;
        } res;

        cohavora_business_status st = COHAVORA_BIZ_STATUS_NOT_FOUND;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = retire(
                sess->outbound,
                cancelId.c_str(),
                [](const cohavora_outbound_cancelled_view* item, void* user_data) {
                    if (!item || !user_data) return;
                    auto* dst = static_cast<CancelledCopy*>(user_data);
                    dst->visited = true;
                    dst->message_id = item->message_id ? item->message_id : "";
                    dst->transfer_id = item->transfer_id ? item->transfer_id : "";
                    dst->media_type = item->media_type ? item->media_type : "";
                    dst->total_size = item->total_size;
                },
                &res);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || !res.visited) return nullptr;
        return PackStringArray(env, {
            res.message_id,
            res.transfer_id,
            res.media_type,
            std::to_string(res.total_size),
        });
    });
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeCancelOutboundById(
    JNIEnv* env, jclass, jlong handle, jstring id) {
    return RetireOutboundById(env, handle, id, cohavora_outbound_queue_cancel_by_id);
}

JNIEXPORT jobjectArray JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeRecallOutboundByTransferId(
    JNIEnv* env, jclass, jlong handle, jstring transferId) {
    return RetireOutboundById(env, handle, transferId, cohavora_outbound_queue_recall_by_transfer_id);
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
        ParsedPacketCopy pkt;
        if (cohavora_chat_parse_packet(
                raw.empty() ? "" : raw.data(),
                raw.size(),
                localId.c_str(),
                &VisitCopyParsedPacket,
                &pkt) != COHAVORA_BIZ_STATUS_OK) {
            return nullptr;
        }

        const std::string sSid = JStringToUtf8(env, senderSid);
        const std::string sIdent = JStringToUtf8(env, senderIdentity);
        const std::string sName = JStringToUtf8(env, senderName);
        cohavora_participant_identity_key sender{
            static_cast<uint64_t>(senderRoomGen),
            static_cast<uint64_t>(senderIncarnation),
            sSid.c_str(),
            sIdent.c_str(),
        };

        InboundStepCopy step;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            if (pkt.kind == COHAVORA_CHAT_PACKET_MEDIA_UNAVAILABLE) {
                st = cohavora_attachment_assembler_on_media_unavailable(
                    sess->inbound,
                    static_cast<uint64_t>(coordinatorSession),
                    static_cast<uint64_t>(encryptionRevision),
                    &sender,
                    pkt.transfer_id.c_str(),
                    static_cast<int64_t>(nowMs),
                    &VisitCopyInboundStep,
                    &step);
            } else {
                st = cohavora_attachment_assembler_on_media_packet_raw(
                    sess->inbound,
                    static_cast<uint64_t>(coordinatorSession),
                    static_cast<uint64_t>(encryptionRevision),
                    &sender,
                    sName.c_str(),
                    localId.c_str(),
                    raw.empty() ? "" : raw.data(),
                    raw.size(),
                    static_cast<int64_t>(nowMs),
                    &VisitCopyInboundStep,
                    &step);
            }
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;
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
        InboundStepCopy step;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = cohavora_attachment_assembler_cancel_transfer(
                sess->inbound,
                tid.c_str(),
                static_cast<int64_t>(nowMs),
                &VisitCopyInboundStep,
                &step);
        }
        if (st != COHAVORA_BIZ_STATUS_OK || step.status == COHAVORA_INBOUND_IGNORED) return nullptr;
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
        const std::string sSid = JStringToUtf8(env, senderSid);
        const std::string sIdent = JStringToUtf8(env, senderIdentity);
        cohavora_participant_identity_key key{
            static_cast<uint64_t>(senderRoomGen),
            static_cast<uint64_t>(senderIncarnation),
            sSid.c_str(),
            sIdent.c_str(),
        };
        std::vector<std::string> ids;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = cohavora_attachment_assembler_cancel_participant_transfers(
                sess->inbound,
                &key,
                static_cast<int64_t>(nowMs),
                [](const cohavora_attachment_step_view* s, void* user_data) {
                    if (s && user_data) {
                        static_cast<std::vector<std::string>*>(user_data)->emplace_back(
                            s->ui_transfer_id ? s->ui_transfer_id : "");
                    }
                },
                &ids);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;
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
        const std::string oldSidStr = JStringToUtf8(env, oldSid);
        const std::string newSidStr = JStringToUtf8(env, newSid);
        cohavora_participant_identity_key oldKey{
            static_cast<uint64_t>(oldRoomGen),
            static_cast<uint64_t>(oldIncarnation),
            oldSidStr.c_str(),
            ident.c_str(),
        };
        cohavora_participant_identity_key newKey{
            static_cast<uint64_t>(newRoomGen),
            static_cast<uint64_t>(newIncarnation),
            newSidStr.c_str(),
            ident.c_str(),
        };
        std::vector<std::string> ids;
        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = cohavora_attachment_assembler_restore_participant_transfers(
                sess->inbound,
                &oldKey,
                &newKey,
                static_cast<int64_t>(nowMs),
                [](const cohavora_attachment_step_view* s, void* user_data) {
                    if (s && user_data) {
                        static_cast<std::vector<std::string>*>(user_data)->emplace_back(
                            s->ui_transfer_id ? s->ui_transfer_id : "");
                    }
                },
                &ids);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;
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
        cohavora_business_status st1 = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        cohavora_business_status st2 = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st1 = cohavora_outbound_queue_clear_all(
                sess->outbound,
                [](const cohavora_outbound_cancelled_view* item, void* user_data) {
                    if (item && user_data) {
                        static_cast<std::vector<std::string>*>(user_data)->emplace_back(
                            item->message_id ? item->message_id : "");
                    }
                },
                &cancelledIds);
            st2 = cohavora_attachment_assembler_clear_all(
                sess->inbound,
                [](const cohavora_attachment_step_view* s, void* user_data) {
                    if (s && user_data) {
                        static_cast<std::vector<std::string>*>(user_data)->emplace_back(
                            s->ui_transfer_id ? s->ui_transfer_id : "");
                    }
                },
                &cancelledIds);
        }
        if (st1 != COHAVORA_BIZ_STATUS_OK || st2 != COHAVORA_BIZ_STATUS_OK) return nullptr;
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
        cohavora_business_status st1 = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        cohavora_business_status st2 = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st1 = cohavora_outbound_queue_clear_all(
                sess->outbound,
                [](const cohavora_outbound_cancelled_view* item, void* user_data) {
                    if (item && user_data) {
                        static_cast<std::vector<std::string>*>(user_data)->emplace_back(
                            item->message_id ? item->message_id : "");
                    }
                },
                &cancelledIds);
            st2 = cohavora_attachment_assembler_on_encryption_changed(
                sess->inbound,
                [](const cohavora_attachment_step_view* s, void* user_data) {
                    if (s && user_data) {
                        static_cast<std::vector<std::string>*>(user_data)->emplace_back(
                            s->ui_transfer_id ? s->ui_transfer_id : "");
                    }
                },
                &cancelledIds);
        }
        if (st1 != COHAVORA_BIZ_STATUS_OK || st2 != COHAVORA_BIZ_STATUS_OK) return nullptr;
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

        std::vector<std::string> peerIds;
        std::vector<std::string> peerSids;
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
                if (!id.empty() && !sid.empty()) {
                    peerIds.push_back(std::move(id));
                    peerSids.push_back(std::move(sid));
                }
            }
        }
        const auto peerIdPtrs = ToCStringPointers(peerIds);
        const auto peerSidPtrs = ToCStringPointers(peerSids);
        const auto validSenders = JStringArrayToVector(env, validSenderIdentities);
        const auto validSenderPtrs = ToCStringPointers(validSenders);

        struct TickCopy {
            std::vector<std::string> failed_ids;
            std::vector<jint> failed_codes;
            std::vector<std::string> resume_targets;
            std::vector<std::string> resume_jsons;
        } tick;

        cohavora_business_status st = COHAVORA_BIZ_STATUS_INTERNAL_ERROR;
        {
            std::lock_guard<std::mutex> lock(sess->mutex);
            st = cohavora_attachment_assembler_tick_recovery(
                sess->inbound,
                static_cast<int64_t>(nowMs),
                force == JNI_TRUE ? 1 : 0,
                peerIdPtrs.empty() ? nullptr : peerIdPtrs.data(),
                peerSidPtrs.empty() ? nullptr : peerSidPtrs.data(),
                peerIdPtrs.size(),
                validSenderPtrs.empty() ? nullptr : validSenderPtrs.data(),
                validSenderPtrs.size(),
                nullptr,
                nullptr,
                [](const cohavora_attachment_step_view* f, void* user_data) {
                    if (!f || !user_data) return;
                    auto* dst = static_cast<TickCopy*>(user_data);
                    dst->failed_ids.emplace_back(f->ui_transfer_id ? f->ui_transfer_id : "");
                    dst->failed_codes.push_back(static_cast<jint>(f->failure_code));
                },
                [](const cohavora_attachment_resume_view* r, void* user_data) {
                    if (!r || !user_data) return;
                    auto* dst = static_cast<TickCopy*>(user_data);
                    dst->resume_targets.emplace_back(r->sender_key.identity ? r->sender_key.identity : "");
                    if (r->request_json && r->request_json_len > 0) {
                        dst->resume_jsons.emplace_back(r->request_json, r->request_json_len);
                    } else {
                        dst->resume_jsons.emplace_back();
                    }
                },
                &tick);
        }
        if (st != COHAVORA_BIZ_STATUS_OK) return nullptr;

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

        jobjectArray fIdArr = StdVectorToJStringArray(env, tick.failed_ids);
        jintArray fCodeArr = fIdArr ? env->NewIntArray(static_cast<jsize>(tick.failed_codes.size())) : nullptr;
        if (!fCodeArr || env->ExceptionCheck()) {
            ClearPendingJavaException(env);
            if (fIdArr) env->DeleteLocalRef(fIdArr);
            env->DeleteLocalRef(out);
            return nullptr;
        }
        if (!tick.failed_codes.empty()) {
            env->SetIntArrayRegion(fCodeArr, 0, static_cast<jsize>(tick.failed_codes.size()), tick.failed_codes.data());
            if (env->ExceptionCheck()) {
                ClearPendingJavaException(env);
                env->DeleteLocalRef(fCodeArr);
                env->DeleteLocalRef(fIdArr);
                env->DeleteLocalRef(out);
                return nullptr;
            }
        }
        jobjectArray rTgtArr = StdVectorToJStringArray(env, tick.resume_targets);
        jobjectArray rJsonArr = rTgtArr ? StdVectorToJStringArray(env, tick.resume_jsons) : nullptr;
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

namespace {
struct ChatTextDedupJniBox {
    std::mutex mutex;
    cohavora_chat_text_dedup* dedup = nullptr;

    ChatTextDedupJniBox() : dedup(cohavora_chat_text_dedup_create()) {}
    ~ChatTextDedupJniBox() {
        if (dedup) {
            cohavora_chat_text_dedup_destroy(dedup);
            dedup = nullptr;
        }
    }
};
} // namespace

JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeTextDedupCreate(JNIEnv* env, jclass) {
    return JniBoundary<jlong>(env, 0, []() -> jlong {
        auto* box = new ChatTextDedupJniBox();
        if (!box->dedup) {
            delete box;
            return 0;
        }
        return reinterpret_cast<jlong>(box);
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeTextDedupDestroy(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        if (handle != 0) {
            delete reinterpret_cast<ChatTextDedupJniBox*>(handle);
        }
    });
}

JNIEXPORT void JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeTextDedupClear(
    JNIEnv* env, jclass, jlong handle) {
    JniBoundaryVoid(env, [&]() {
        if (handle != 0) {
            auto* box = reinterpret_cast<ChatTextDedupJniBox*>(handle);
            std::lock_guard<std::mutex> lock(box->mutex);
            if (box->dedup) {
                cohavora_chat_text_dedup_clear(box->dedup);
            }
        }
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeTextDedupTryAdmit(
    JNIEnv* env, jclass, jlong handle,
    jlong coordinatorSession, jlong nativeRoomGeneration,
    jlong participantIncarnation, jlong encryptionRevision,
    jstring roomSid, jstring senderIdentity, jstring wireMsgId, jlong nowMs) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        if (handle == 0 || coordinatorSession < 0 || nativeRoomGeneration < 0 ||
            participantIncarnation < 0 || encryptionRevision < 0) {
            return JNI_FALSE;
        }
        auto* box = reinterpret_cast<ChatTextDedupJniBox*>(handle);
        const std::string rSid = JStringToUtf8(env, roomSid);
        const std::string sId = JStringToUtf8(env, senderIdentity);
        const std::string wId = JStringToUtf8(env, wireMsgId);
        uint8_t admitted = 0;
        {
            std::lock_guard<std::mutex> lock(box->mutex);
            if (!box->dedup) return JNI_FALSE;
            admitted = cohavora_chat_text_dedup_try_admit(
                box->dedup,
                static_cast<uint64_t>(coordinatorSession),
                static_cast<uint64_t>(nativeRoomGeneration),
                static_cast<uint64_t>(participantIncarnation),
                static_cast<uint64_t>(encryptionRevision),
                rSid.c_str(),
                sId.c_str(),
                wId.c_str(),
                static_cast<int64_t>(nowMs));
        }
        return admitted != 0 ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeFormatRemoteUiId(
    JNIEnv* env, jclass,
    jstring senderIdentity, jstring wireMsgId, jlong seq, jlong localCounter) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        if (localCounter < 0) return nullptr;
        const std::string sId = JStringToUtf8(env, senderIdentity);
        const std::string wId = JStringToUtf8(env, wireMsgId);
        std::string uiId;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_chat_format_remote_ui_id(
                    sId.c_str(),
                    wId.c_str(),
                    static_cast<int64_t>(seq),
                    static_cast<uint64_t>(localCounter),
                    buf,
                    cap,
                    out_len);
            }, uiId)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, uiId);
    });
}

JNIEXPORT jboolean JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeCanRemoteRecall(
    JNIEnv* env, jclass,
    jstring actorIdentity, jboolean entryIsMine, jstring entrySenderIdentity) {
    return JniBoundary<jboolean>(env, JNI_FALSE, [&]() -> jboolean {
        const std::string actorId = JStringToUtf8(env, actorIdentity);
        const std::string entrySenderId = JStringToUtf8(env, entrySenderIdentity);
        const uint8_t allowed = cohavora_chat_can_remote_recall(
            actorId.c_str(),
            entryIsMine == JNI_TRUE ? 1u : 0u,
            entrySenderId.c_str());
        return allowed != 0 ? JNI_TRUE : JNI_FALSE;
    });
}

JNIEXPORT jstring JNICALL
Java_com_cohavora_kernel_ChatAttachmentNative_nativeBuildAttachmentCacheFileName(
    JNIEnv* env, jclass,
    jstring scopeId, jstring rawFileName) {
    return JniBoundary<jstring>(env, nullptr, [&]() -> jstring {
        const std::string scope = JStringToUtf8(env, scopeId);
        const std::string rawName = JStringToUtf8(env, rawFileName);
        std::string outName;
        if (!FetchBusinessString([&](char* buf, size_t cap, size_t* out_len) {
                return cohavora_chat_build_attachment_cache_filename(
                    scope.c_str(),
                    rawName.c_str(),
                    buf,
                    cap,
                    out_len);
            }, outName)) {
            return nullptr;
        }
        return SafeNewStringUtf(env, outName);
    });
}

} // extern "C"
