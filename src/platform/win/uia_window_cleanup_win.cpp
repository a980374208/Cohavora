// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/uia_window_cleanup.h"

#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QMetaObject>
#include <QtCore/QPointer>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtGui/QAccessible>

#include <algorithm>
#include <cstring>
#include <type_traits>
#include <unordered_set>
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
constexpr unsigned int kMaxTrailingMisses = 4096u;
constexpr unsigned int kMaxProbePerSweep = 65536u;
constexpr unsigned int kMaxPrefixWindow = 16384u;

using UiaReturnRawElementProviderFn = LRESULT(WINAPI *)(HWND, WPARAM, LPARAM, void *);
using UiaDisconnectProviderFn = HRESULT(WINAPI *)(IRawElementProviderSimple *);

bool DisconnectDeadMainProvider(
		QWindowsUiaBaseProvider *base,
		UiaDisconnectProviderFn disconnectProvider) {
	if (!base || !disconnectProvider) {
		return false;
	}
	const QMetaObject *meta = base->metaObject();
	if (!meta || std::strcmp(meta->className(), "QWindowsUiaMainProvider") != 0) {
		return false;
	}
	auto *rawSimple = reinterpret_cast<IRawElementProviderSimple *>(
		reinterpret_cast<char *>(base) + sizeof(QWindowsUiaBaseProvider));
	disconnectProvider(rawSimple);
	return true;
}

class UiaProviderSweepState final : public QObject {
public:
	explicit UiaProviderSweepState(QObject *parent = nullptr)
		: QObject(parent) {
		_timer.setSingleShot(true);
		_timer.setInterval(0);
		connect(&_timer, &QTimer::timeout, this, &UiaProviderSweepState::sweepDeadProviders);
	}

	void scheduleSweep() {
		if (QCoreApplication::closingDown()) {
			return;
		}
		if (QThread::currentThread() != thread()) {
			return;
		}
		if (!_timer.isActive()) {
			_timer.start();
		}
	}

	void stopSweep() {
		_timer.stop();
	}

	void sweepDeadProviders() {
		if (_sweeping) {
			return;
		}
		QScopedValueRollback<bool> guard(_sweeping, true);
		const HMODULE uiaModule = ::GetModuleHandleW(L"uiautomationcore.dll");
		if (!uiaModule || !QAccessible::isActive()) {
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

		auto tryInspectId = [&](QAccessible::Id id, bool fromTracked) -> bool {
			QWindowsUiaBaseProvider *base = cache->providerForId(id);
			if (!base) {
				if (fromTracked) {
					_trackedSet.erase(id);
				}
				return false;
			}
			if (QAccessible::accessibleInterface(id) == nullptr) {
				DisconnectDeadMainProvider(base, disconnectProvider);
				if (fromTracked) {
					_trackedSet.erase(id);
				}
				return true;
			}
			if (!fromTracked && _trackedSet.insert(id).second) {
				_trackedIds.push_back(id);
			}
			return true;
		};

		// 1. Re-check providers that were previously observed alive; disconnect any whose
		// widget/interface has since been destroyed (e.g. room controls, dialogs, lists).
		std::size_t writeIndex = 0;
		for (std::size_t i = 0; i < _trackedIds.size(); ++i) {
			const QAccessible::Id id = _trackedIds[i];
			tryInspectId(id, true);
			if (_trackedSet.find(id) != _trackedSet.end()) {
				_trackedIds[writeIndex++] = id;
			}
		}
		_trackedIds.resize(writeIndex);

		// 2. Scan a bounded prefix slice for early-created IDs queried later in the session.
		if (_highWaterEnd > kFirstAccessibleId) {
			const QAccessible::Id totalPrefix = _highWaterEnd - kFirstAccessibleId;
			const unsigned int budget = static_cast<unsigned int>(
				std::min<QAccessible::Id>(totalPrefix, kMaxPrefixWindow));
			if (_prefixCursor < kFirstAccessibleId || _prefixCursor >= _highWaterEnd) {
				_prefixCursor = kFirstAccessibleId;
			}
			for (unsigned int checked = 0; checked < budget; ++checked) {
				const QAccessible::Id id = _prefixCursor;
				++_prefixCursor;
				if (_prefixCursor >= _highWaterEnd) {
					_prefixCursor = kFirstAccessibleId;
				}
				if (_trackedSet.find(id) == _trackedSet.end()) {
					tryInspectId(id, false);
				}
			}
		}

		// 3. Advance the monotonic high-water frontier through newly allocated UIA IDs.
		QAccessible::Id cursor = _highWaterEnd;
		QAccessible::Id lastHitEnd = _highWaterEnd;
		unsigned int consecutiveMisses = 0;
		for (unsigned int step = 0; step < kMaxProbePerSweep; ++step, ++cursor) {
			if (cursor < kFirstAccessibleId) {
				break;
			}
			if (tryInspectId(cursor, false)) {
				lastHitEnd = cursor + 1;
				consecutiveMisses = 0;
			} else {
				++consecutiveMisses;
				if (consecutiveMisses >= kMaxTrailingMisses) {
					break;
				}
			}
		}
		if (lastHitEnd > _highWaterEnd) {
			_highWaterEnd = lastHitEnd;
		}
#else
		Q_UNUSED(disconnectProvider);
#endif
	}

private:
	QTimer _timer;
	std::vector<QAccessible::Id> _trackedIds;
	std::unordered_set<QAccessible::Id> _trackedSet;
	QAccessible::Id _highWaterEnd = kFirstAccessibleId;
	QAccessible::Id _prefixCursor = kFirstAccessibleId;
	bool _sweeping = false;
};

class WindowsUiaWindowCleanupFilter final : public QAbstractNativeEventFilter {
public:
	explicit WindowsUiaWindowCleanupFilter(UiaProviderSweepState &sweepState)
		: _sweepState(sweepState) {}

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	bool nativeEventFilter(const QByteArray &eventType, void *message, qintptr *) override {
#else
	bool nativeEventFilter(const QByteArray &eventType, void *message, long *) override {
#endif
		if (!message || _inCleanup || eventType != "windows_generic_MSG") {
			return false;
		}
		const auto *msg = static_cast<const MSG *>(message);
		if (msg->message != WM_DESTROY || !msg->hwnd) {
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
		// Coalesce a deferred sweep after WM_DESTROY finishes to UiaDisconnectProvider
		// orphaned child QWindowsUiaMainProvider COM wrappers whose widgets are gone.
		_sweepState.scheduleSweep();
		return false;
	}

private:
	UiaProviderSweepState &_sweepState;
	bool _inCleanup = false;
};

} // namespace

struct ScopedUiaWindowCleanup::Impl final {
	explicit Impl(QCoreApplication &targetApp)
		: app(&targetApp)
		, filter(sweepState) {}

	QPointer<QCoreApplication> app;
	UiaProviderSweepState sweepState;
	WindowsUiaWindowCleanupFilter filter;
};

ScopedUiaWindowCleanup::ScopedUiaWindowCleanup(QCoreApplication &app)
	: _impl(std::make_unique<Impl>(app)) {
	app.installNativeEventFilter(&_impl->filter);
}

ScopedUiaWindowCleanup::~ScopedUiaWindowCleanup() {
	if (_impl) {
		_impl->sweepState.stopSweep();
		_impl->sweepState.sweepDeadProviders();
		if (_impl->app) {
			_impl->app->removeNativeEventFilter(&_impl->filter);
		}
	}
}

} // namespace MeetingUI::Platform
