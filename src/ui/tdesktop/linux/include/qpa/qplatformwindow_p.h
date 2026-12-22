// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/qglobal.h>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include_next <qpa/qplatformwindow_p.h>
#else
// The toolkit includes this Qt 6 header before its feature-guarded Wayland
// implementation. Qt 5 exposes the common window API in qplatformwindow.h.
#include <qpa/qplatformwindow.h>
#endif
