// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <memory>

class QCoreApplication;

namespace MeetingUI::Platform {

// Ensures HWND-associated UI Automation providers and event maps are released
// cleanly when top-level or native child windows receive WM_DESTROY on Windows.
class ScopedUiaWindowCleanup final {
public:
#if defined(_WIN32)
	explicit ScopedUiaWindowCleanup(QCoreApplication &app);
	~ScopedUiaWindowCleanup();
#else
	explicit ScopedUiaWindowCleanup(QCoreApplication &) noexcept {}
	~ScopedUiaWindowCleanup() = default;
#endif

	ScopedUiaWindowCleanup(const ScopedUiaWindowCleanup &) = delete;
	ScopedUiaWindowCleanup &operator=(const ScopedUiaWindowCleanup &) = delete;
	ScopedUiaWindowCleanup(ScopedUiaWindowCleanup &&) = delete;
	ScopedUiaWindowCleanup &operator=(ScopedUiaWindowCleanup &&) = delete;

private:
#if defined(_WIN32)
	struct Impl;
	std::unique_ptr<Impl> _impl;
#endif
};

} // namespace MeetingUI::Platform
