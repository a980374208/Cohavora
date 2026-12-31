// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

class QWidget;

namespace MeetingUI::Platform {

void configureGameOverlayWindow(QWidget *overlayWindow, bool clickThrough);
bool isGameOverlayClickThroughSupported();

} // namespace MeetingUI::Platform
