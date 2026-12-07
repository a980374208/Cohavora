// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <atomic>
#include <memory>

class QCoreApplication;
class QObject;

namespace MeetingUI::Platform {

// Ensures HWND-associated UI Automation providers and COM/RPC channels are
// released cleanly across transient window lifecycles on Windows.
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

#if defined(_WIN32)
namespace detail {
using DisconnectUiaTreeFn = void (*)(QObject *) noexcept;
using ScheduleUiaIdleFn = void (*)() noexcept;

struct UiaCleanupHooks {
	std::atomic<DisconnectUiaTreeFn> disconnectTree{nullptr};
	std::atomic<ScheduleUiaIdleFn> scheduleIdle{nullptr};
};

inline UiaCleanupHooks &uiaCleanupHooks() noexcept {
	static UiaCleanupHooks hooks;
	return hooks;
}
} // namespace detail

// Disconnects cached UIA providers rooted under `root` while their
// QAccessibleInterface objects are still valid (before ~QWidget tears them down).
inline void DisconnectUiaForWidgetTree(QObject *root) noexcept {
	if (const auto fn = detail::uiaCleanupHooks().disconnectTree.load(std::memory_order_acquire)) {
		fn(root);
	}
}
// Coalesces an idle UIA provider flush after top-level dialogs or meetings close.
inline void ScheduleUiaIdleCleanup() noexcept {
	if (const auto fn = detail::uiaCleanupHooks().scheduleIdle.load(std::memory_order_acquire)) {
		fn();
	}
}
#else
inline void DisconnectUiaForWidgetTree(QObject *) noexcept {}
inline void ScheduleUiaIdleCleanup() noexcept {}
#endif

} // namespace MeetingUI::Platform
