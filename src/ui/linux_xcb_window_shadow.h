// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

class QWindow;
class QSize;

namespace MeetingUI {

// Restrict input to the visible body without clipping its translucent shadow.
// A zero margin restores the default input region and removes the CSD hint.
bool configureXcbFrame(QWindow &body, const QSize &size, int margin, bool resizeOnly = false);

} // namespace MeetingUI
