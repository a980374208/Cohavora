// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtGui/qwindowdefs.h>

namespace MeetingUI::Platform {
void ApplyAnnotationWindowMode(WId window, bool passThrough);
bool HandleAnnotationNativeEvent(void *message, long *result, bool passThrough);
}
