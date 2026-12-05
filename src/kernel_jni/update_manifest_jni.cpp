// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>
#include "src/update/ed25519_signature.h"

#include <nlohmann/json.hpp>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
using Json = nlohmann::json;
constexpr jsize MaxEnvelope = 96 * 1024;
constexpr std::size_t MaxPayload = 48 * 1024;

std::string ReadBytes(JNIEnv* env, jbyteArray array, jsize maxSize) {
    if (!array) return {};
    const auto size = env->GetArrayLength(array);
    if (size == 0 || size > maxSize) return {};
    std::string result(static_cast<std::size_t>(size), '\0');
    env->GetByteArrayRegion(array, 0, size, reinterpret_cast<jbyte*>(result.data()));
    return env->ExceptionCheck() ? std::string() : result;
}

Json ParseObject(std::string_view bytes) {
    std::vector<std::set<std::string>> keys;
    auto value = Json::parse(bytes, [&](int depth, Json::parse_event_t event, Json& member) {
        if (depth > 16) throw std::invalid_argument("depth");
        if (event == Json::parse_event_t::object_start) keys.emplace_back();
        else if (event == Json::parse_event_t::object_end) keys.pop_back();
        else if (event == Json::parse_event_t::key &&
            !keys.back().insert(member.get<std::string>()).second) throw std::invalid_argument("duplicate");
        return true;
    });
    if (!value.is_object()) throw std::invalid_argument("object");
    return value;
}

std::string DecodeCanonicalBase64(const std::string& text, std::size_t limit) {
    if (text.empty() || text.size() % 4 != 0 || text.size() > 4 * ((limit + 2) / 3)) return {};
    std::string decoded(text.size() / 4 * 3, '\0');
    auto size = EVP_DecodeBlock(reinterpret_cast<unsigned char*>(decoded.data()),
        reinterpret_cast<const unsigned char*>(text.data()), static_cast<int>(text.size()));
    if (size < 0) return {};
    if (text.back() == '=') --size;
    if (text[text.size() - 2] == '=') --size;
    if (size <= 0 || static_cast<std::size_t>(size) > limit) return {};
    decoded.resize(static_cast<std::size_t>(size));
    std::string encoded(text.size() + 1, '\0');
    const auto length = EVP_EncodeBlock(reinterpret_cast<unsigned char*>(encoded.data()),
        reinterpret_cast<const unsigned char*>(decoded.data()), size);
    if (length != static_cast<int>(text.size()) || std::string_view(encoded.data(), text.size()) != text) return {};
    return decoded;
}
}

extern "C" JNIEXPORT jbyteArray JNICALL
Java_com_cohavora_kernel_UpdateManifestNative_authenticate(
        JNIEnv* env, jclass, jbyteArray envelope, jbyteArray publicKey) {
    try {
        const auto key = ReadBytes(env, publicKey, 32);
        if (key.size() != 32) return nullptr;
        const auto bytes = ReadBytes(env, envelope, MaxEnvelope);
        if (bytes.empty()) return nullptr;
        const auto root = ParseObject(bytes);
        if (root.size() != 2) return nullptr;
        const auto payload = DecodeCanonicalBase64(root.at("payload").get<std::string>(), MaxPayload);
        const auto signature = DecodeCanonicalBase64(root.at("signature").get<std::string>(), 64);
        if (payload.empty() || !Cohavora::Update::VerifyEd25519(payload, signature, key)) return nullptr;
        (void)ParseObject(payload); // Reject ambiguous JSON before passing authenticated bytes to the app.
        const auto result = env->NewByteArray(static_cast<jsize>(payload.size()));
        if (result) env->SetByteArrayRegion(result, 0, static_cast<jsize>(payload.size()),
            reinterpret_cast<const jbyte*>(payload.data()));
        return result;
    } catch (...) {
        return nullptr;
    }
}
