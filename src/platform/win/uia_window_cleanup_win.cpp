// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/uia_window_cleanup.h"

#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QEvent>
#include <QtCore/QHash>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtGui/QAccessible>
#include <QtGui/QGuiApplication>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

struct IRawElementProviderSimple;

#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
QT_BEGIN_NAMESPACE
class QAccessibleInterface;

// Mirrors Qt 5.15.18's QWindowsUiaBaseProvider in statically linked qwindows.lib:
// QObject base + QAccessible::Id m_id immediately preceding QWindowsUiaMainProvider's
// COM subobjects (IRawElementProviderSimple sits at +sizeof(QWindowsUiaBaseProvider)).
class QWindowsUiaBaseProvider : public QObject {
public:
	explicit QWindowsUiaBaseProvider(QAccessible::Id id);
	~QWindowsUiaBaseProvider() override;
	QAccessibleInterface *accessibleInterface() const;
	QAccessible::Id id() const;

private:
	QAccessible::Id m_id = 0;
};

class QWindowsUiaProviderCache : public QObject {
public:
	static QWindowsUiaProviderCache *instance();
	QWindowsUiaBaseProvider *providerForId(QAccessible::Id id) const;
};
QT_END_NAMESPACE

static_assert(std::is_same_v<QAccessible::Id, unsigned int>,
	"QAccessible::Id must match qwindows.lib providerForId(unsigned int) ABI");
#if defined(_M_X64)
static_assert(sizeof(QWindowsUiaBaseProvider) == 24,
	"Unexpected QWindowsUiaBaseProvider size vs QWindowsUiaMainProvider x64 COM offset");
#endif
#endif

namespace MeetingUI::Platform {
namespace {

constexpr QAccessible::Id kFirstAccessibleId = 0x80000000u;
constexpr LONG kUiaRootObjectId = -25; // UIA UiaRootObjectId

struct MirrorProviderCache final : public QObject {
	QHash<QAccessible::Id, QWindowsUiaBaseProvider *> providerTable;
	QHash<QObject *, QAccessible::Id> inverseTable;
};

static_assert(sizeof(MirrorProviderCache) == sizeof(QObject) + 2 * sizeof(void *),
	"Unexpected QWindowsUiaProviderCache layout");

using UiaReturnRawElementProviderFn = LRESULT(WINAPI *)(HWND, WPARAM, LPARAM, void *);
using UiaDisconnectProviderFn = HRESULT(WINAPI *)(IRawElementProviderSimple *);
using UiaDisconnectAllProvidersFn = HRESULT(WINAPI *)();

struct DisconnectDepthGuard final {
	explicit DisconnectDepthGuard(std::atomic<int> &counter) noexcept
		: _counter(counter) {
		_counter.fetch_add(1, std::memory_order_acq_rel);
	}
	~DisconnectDepthGuard() {
		_counter.fetch_sub(1, std::memory_order_acq_rel);
	}
	std::atomic<int> &_counter;
};

bool IsInInboundSendMessage() noexcept {
	return (::InSendMessageEx(nullptr) & (ISMEX_REPLIED | ISMEX_SEND)) == ISMEX_SEND;
}

bool VerifyMirrorTable(
		QWindowsUiaProviderCache *cache,
		std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> *out) {
	if (!cache || !out) {
		return false;
	}
	const auto *mirror = reinterpret_cast<const MirrorProviderCache *>(cache);
	const int count = mirror->providerTable.size();
	if (count < 0 || count > 200000) {
		return false;
	}
	out->clear();
	out->reserve(static_cast<std::size_t>(count));
	for (auto it = mirror->providerTable.constBegin(); it != mirror->providerTable.constEnd(); ++it) {
		const QAccessible::Id id = it.key();
		QWindowsUiaBaseProvider *base = it.value();
		if (id < kFirstAccessibleId || !base || cache->providerForId(id) != base || base->id() != id) {
			out->clear();
			return false;
		}
		out->emplace_back(id, QPointer<QWindowsUiaBaseProvider>(base));
	}
	return true;
}

bool IsAccessibleInSubtree(QAccessible::Id id, const QObject *root) {
	if (!root) {
		return false;
	}
	QAccessibleInterface *acc = QAccessible::accessibleInterface(id);
	if (!acc || !acc->isValid()) {
		return false;
	}
	for (int depth = 0; acc && depth < 32; ++depth) {
		if (QObject *obj = acc->object()) {
			for (const QObject *cur = obj; cur; cur = cur->parent()) {
				if (cur == root) {
					return true;
				}
			}
			return false;
		}
		acc = acc->parent();
	}
	return false;
}

class UiaProviderSweepState;
std::atomic<UiaProviderSweepState *> g_activeSweepState{nullptr};

class UiaProviderSweepState final : public QObject {
public:
	explicit UiaProviderSweepState(QObject *parent = nullptr)
		: QObject(parent) {
		_idleTimer.setSingleShot(true);
		_idleTimer.setInterval(25);
		connect(&_idleTimer, &QTimer::timeout, this, &UiaProviderSweepState::flushIdleProviders);
	}

	void scheduleIdleFlush(int delayMs = 25) {
		if (QCoreApplication::closingDown()) {
			return;
		}
		if (QThread::currentThread() != thread()) {
			return;
		}
		if (!::GetModuleHandleW(L"uiautomationcore.dll") || !QAccessible::isActive()) {
			return;
		}
		_idleTimer.start(delayMs);
	}

	void stopSweep() {
		_idleTimer.stop();
	}

	bool inDisconnect() const noexcept {
		return _disconnectDepth.load(std::memory_order_acquire) > 0;
	}

	void disconnectWidgetTree(QObject *root) noexcept {
		if (!root || QCoreApplication::closingDown() || QThread::currentThread() != thread()) {
			return;
		}
		const HMODULE uiaModule = ::GetModuleHandleW(L"uiautomationcore.dll");
		if (!uiaModule || !QAccessible::isActive()) {
			return;
		}
		if (IsInInboundSendMessage()) {
			scheduleIdleFlush(25);
			return;
		}
		const auto disconnectProvider = reinterpret_cast<UiaDisconnectProviderFn>(
			::GetProcAddress(uiaModule, "UiaDisconnectProvider"));
		if (!disconnectProvider) {
			return;
		}

#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
		auto *cache = QWindowsUiaProviderCache::instance();
		if (!cache) {
			return;
		}
		std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> all;
		if (!VerifyMirrorTable(cache, &all)) {
			scheduleIdleFlush(25);
			return;
		}
		std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> targets;
		targets.reserve(all.size());
		for (const auto &entry : all) {
			if (IsAccessibleInSubtree(entry.first, root)) {
				targets.push_back(entry);
			}
		}
		if (targets.empty()) {
			return;
		}
		DisconnectDepthGuard guard(_disconnectDepth);
		for (const auto &entry : targets) {
			QWindowsUiaBaseProvider *base = entry.second.data();
			if (!base) {
				continue;
			}
			// Only disconnect while QAccessibleInterface is still valid; Qt 5 returns
			// UIA_E_ELEMENTNOTAVAILABLE from GetRuntimeId once accessible is gone.
			if (QAccessible::accessibleInterface(entry.first) == nullptr) {
				continue;
			}
			const QMetaObject *meta = base->metaObject();
			if (!meta || std::strcmp(meta->className(), "QWindowsUiaMainProvider") != 0) {
				continue;
			}
			auto *rawSimple = reinterpret_cast<IRawElementProviderSimple *>(
				reinterpret_cast<char *>(base) + sizeof(QWindowsUiaBaseProvider));
			disconnectProvider(rawSimple);
		}
#else
		Q_UNUSED(disconnectProvider);
#endif
	}

	void flushIdleProviders() noexcept {
		if (_flushing || QCoreApplication::closingDown() || QThread::currentThread() != thread()) {
			return;
		}
		const HMODULE uiaModule = ::GetModuleHandleW(L"uiautomationcore.dll");
		if (!uiaModule || !QAccessible::isActive()) {
			return;
		}
		if (IsInInboundSendMessage()) {
			scheduleIdleFlush(25);
			return;
		}
		if (QGuiApplication::modalWindow() != nullptr) {
			scheduleIdleFlush(50);
			return;
		}
		const auto disconnectAll = reinterpret_cast<UiaDisconnectAllProvidersFn>(
			::GetProcAddress(uiaModule, "UiaDisconnectAllProviders"));
		if (!disconnectAll) {
			return;
		}
		QScopedValueRollback<bool> flushGuard(_flushing, true);
		DisconnectDepthGuard disconnectGuard(_disconnectDepth);
		disconnectAll();
	}

private:
	QTimer _idleTimer;
	std::atomic<int> _disconnectDepth{0};
	bool _flushing = false;
};

class WindowsUiaWindowCleanupFilter final : public QAbstractNativeEventFilter {
public:
	explicit WindowsUiaWindowCleanupFilter(UiaProviderSweepState &sweepState)
		: _sweepState(sweepState) {}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *result) override {
#else
	bool nativeEventFilter(const QByteArray &eventType, void *message, long *result) override {
#endif
		if (!message || eventType != "windows_generic_MSG") {
			return false;
		}
		const auto *msg = static_cast<const MSG *>(message);
		// Per MSDN UiaDisconnectProvider / UiaDisconnectAllProviders remarks, do not
		// return a provider from a re-entrant WM_GETOBJECT while disconnecting.
		if (_sweepState.inDisconnect() && msg->message == WM_GETOBJECT &&
				static_cast<LONG>(msg->lParam) == kUiaRootObjectId) {
			if (result) {
				*result = 0;
			}
			return true;
		}
		if (_inCleanup || msg->message != WM_DESTROY || !msg->hwnd) {
			return false;
		}
		// Never load uiautomationcore.dll on demand; only flush UIA maps when UIA is already active.
		const HMODULE uiaModule = ::GetModuleHandleW(L"uiautomationcore.dll");
		if (!uiaModule) {
			return false;
		}
		const auto returnProvider = reinterpret_cast<UiaReturnRawElementProviderFn>(
			::GetProcAddress(uiaModule, "UiaReturnRawElementProvider"));
		if (returnProvider) {
			QScopedValueRollback<bool> guard(_inCleanup, true);
			returnProvider(msg->hwnd, 0, 0, nullptr);
		}
		return false;
	}

private:
	UiaProviderSweepState &_sweepState;
	bool _inCleanup = false;
};

class DeferredWidgetUiaCleanupFilter final : public QObject {
public:
	explicit DeferredWidgetUiaCleanupFilter(UiaProviderSweepState &sweepState)
		: _sweepState(sweepState) {}

	bool eventFilter(QObject *watched, QEvent *event) override {
		if (!event || !watched || QCoreApplication::closingDown()) {
			return false;
		}
		if (event->type() == QEvent::DeferredDelete && watched->isWidgetType()) {
			_sweepState.disconnectWidgetTree(watched);
			if (watched->inherits("QDialog") ||
					watched->inherits("MeetingUI::MeetingRoomWindow")) {
				_sweepState.scheduleIdleFlush(25);
			}
		}
		return false;
	}

private:
	UiaProviderSweepState &_sweepState;
};

void DisconnectUiaTreeImpl(QObject *root) noexcept {
	if (auto *state = g_activeSweepState.load(std::memory_order_acquire)) {
		state->disconnectWidgetTree(root);
	}
}

void ScheduleUiaIdleImpl() noexcept {
	if (auto *state = g_activeSweepState.load(std::memory_order_acquire)) {
		state->scheduleIdleFlush(25);
	}
}

} // namespace

struct ScopedUiaWindowCleanup::Impl final {
	explicit Impl(QCoreApplication &targetApp)
		: app(&targetApp)
		, nativeFilter(sweepState)
		, qtFilter(sweepState) {}

	QPointer<QCoreApplication> app;
	UiaProviderSweepState sweepState;
	WindowsUiaWindowCleanupFilter nativeFilter;
	DeferredWidgetUiaCleanupFilter qtFilter;
};

ScopedUiaWindowCleanup::ScopedUiaWindowCleanup(QCoreApplication &app)
	: _impl(std::make_unique<Impl>(app)) {
	g_activeSweepState.store(&_impl->sweepState, std::memory_order_release);
	auto &hooks = detail::uiaCleanupHooks();
	hooks.disconnectTree.store(&DisconnectUiaTreeImpl, std::memory_order_release);
	hooks.scheduleIdle.store(&ScheduleUiaIdleImpl, std::memory_order_release);
	app.installNativeEventFilter(&_impl->nativeFilter);
	app.installEventFilter(&_impl->qtFilter);
}

ScopedUiaWindowCleanup::~ScopedUiaWindowCleanup() {
	if (_impl) {
		auto &hooks = detail::uiaCleanupHooks();
		hooks.disconnectTree.store(nullptr, std::memory_order_release);
		hooks.scheduleIdle.store(nullptr, std::memory_order_release);
		g_activeSweepState.store(nullptr, std::memory_order_release);
		_impl->sweepState.stopSweep();
		if (_impl->app) {
			_impl->app->removeEventFilter(&_impl->qtFilter);
			_impl->app->removeNativeEventFilter(&_impl->nativeFilter);
		}
		_impl->sweepState.flushIdleProviders();
	}
}

} // namespace MeetingUI::Platform
