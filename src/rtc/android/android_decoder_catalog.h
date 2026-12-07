// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <jni.h>

#include <optional>
#include <string>
#include <vector>

#include "rtc/android/android_decoder_policy.h"

namespace livekit::android {

void SetAndroidJavaVm(JavaVM* jvm);
std::vector<AndroidCodecCandidate> EnumerateAndroidDecoders(const char* mime_type);
std::optional<std::string> FindPreferredHardwareDecoder(const char* mime_type);
std::optional<std::string> FindPreferredSystemSoftwareDecoder(const char* mime_type);
bool HasHardwareDecoderForMime(const char* mime_type);
bool HasSystemSoftwareDecoderForMime(const char* mime_type);

}  // namespace livekit::android
