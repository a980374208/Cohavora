// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/annotation_window_support.h"

namespace MeetingUI::Platform {
void ApplyAnnotationWindowMode(WId, bool) {}
bool HandleAnnotationNativeEvent(void *, long *, bool) { return false; }
}
