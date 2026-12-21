// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>
#include "cohavora_business_c.h"

#include <cstdint>
#include <string>
#include <vector>

namespace {
constexpr jsize kMaxEnvelopeBytes = 96 * 1024;
constexpr std::size_t kMaxPayloadBytes = 48 * 1024;

std::string ReadBytes(JNIEnv* env, jbyteArray array, jsize max_size) {
    if (!array) return {};
    const auto size = env->GetArrayLength(array);
    if (size <= 0 || size > max_size) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    env->GetByteArrayRegion(array, 0, size, reinterpret_cast<jbyte*>(result.data()));
    return env->ExceptionCheck() ? std::string() : result;
}
} // namespace

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_cohavora_kernel_UpdateManifestNative_authenticate(
        JNIEnv* env, jclass, jbyteArray envelope, jbyteArray publicKey) {
    try {
        const auto key = ReadBytes(env, publicKey, 32);
        if (key.size() != 32u) return nullptr;
        const auto bytes = ReadBytes(env, envelope, kMaxEnvelopeBytes);
        if (bytes.empty()) return nullptr;

        std::vector<uint8_t> payload(kMaxPayloadBytes);
        size_t payload_len = 0;
        const auto status = cohavora_update_authenticate_envelope(
            reinterpret_cast<const uint8_t*>(bytes.data()),
            bytes.size(),
            reinterpret_cast<const uint8_t*>(key.data()),
            key.size(),
            payload.data(),
            payload.size(),
            &payload_len);
        if (status != COHAVORA_BIZ_STATUS_OK || payload_len == 0u || payload_len > kMaxPayloadBytes) {
            return nullptr;
        }
        const auto result = env->NewByteArray(static_cast<jsize>(payload_len));
        if (result) {
            env->SetByteArrayRegion(
                result,
                0,
                static_cast<jsize>(payload_len),
                reinterpret_cast<const jbyte*>(payload.data()));
        }
        return result;
    } catch (...) {
        return nullptr;
    }
}
