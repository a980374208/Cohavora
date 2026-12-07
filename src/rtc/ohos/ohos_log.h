// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <hilog/log.h>

namespace livekit::ohos {

inline constexpr unsigned int kHilogDomain = 0xD001;
inline constexpr const char* kHilogTag = "CohavoraOhos";

} // namespace livekit::ohos

#define COHAVORA_OHOS_LOGI(fmt, ...) \
    OH_LOG_Print(LOG_APP, LOG_INFO, livekit::ohos::kHilogDomain, livekit::ohos::kHilogTag, fmt, ##__VA_ARGS__)
#define COHAVORA_OHOS_LOGW(fmt, ...) \
    OH_LOG_Print(LOG_APP, LOG_WARN, livekit::ohos::kHilogDomain, livekit::ohos::kHilogTag, fmt, ##__VA_ARGS__)
#define COHAVORA_OHOS_LOGE(fmt, ...) \
    OH_LOG_Print(LOG_APP, LOG_ERROR, livekit::ohos::kHilogDomain, livekit::ohos::kHilogTag, fmt, ##__VA_ARGS__)
