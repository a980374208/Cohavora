// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include <jni.h>

#include "cohavora_business_c.h"

extern "C" JNIEXPORT jlong JNICALL
Java_com_cohavora_kernel_UserEventRetryNative_delayMs(JNIEnv*, jclass, jlong initialMs,
                                                      jlong maximumMs, jint attempt,
                                                      jint jitterPermille) {
    return cohavora_events_retry_delay_ms(initialMs, maximumMs, attempt, jitterPermille);
}
