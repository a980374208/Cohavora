// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include "src/core/user_event_retry_policy.h"

extern "C" JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_UserEventRetryNative_delayMs(JNIEnv*, jclass, jlong initialMs,
                                                      jlong maximumMs, jint attempt,
                                                      jint jitterPermille) {
    return cohavora::events::RetryDelayMs(initialMs, maximumMs, attempt, jitterPermille);
}
