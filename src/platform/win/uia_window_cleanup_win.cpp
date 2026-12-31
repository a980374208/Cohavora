// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/platform/uia_window_cleanup.h"

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <UIAutomation.h>
#include <oleauto.h>

#include <QtCore/QAbstractNativeEventFilter>
#include <QtCore/QByteArray>
#include <QtCore/QCoreApplication>
#include <QtCore/QDebug>
#include <QtCore/QEvent>
#include <QtCore/QHash>
#include <QtCore/QMetaObject>
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QtCore/QMutex>
#include <QtCore/QMutexLocker>
#include <QtCore/private/qcomobject_p.h>
#include <QtCore/private/qcomptr_p.h>
#endif
#include <QtCore/QPointer>
#include <QtCore/QScopedValueRollback>
#include <QtCore/QThread>
#include <QtCore/QTimer>
#include <QtGui/QAccessible>
#include <QtGui/QGuiApplication>
#include <QtGui/QWindow>

#include <algorithm>
#include <atomic>
#include <cstring>
#include <type_traits>
#include <utility>
#include <vector>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
QT_BEGIN_NAMESPACE
class QAccessibleInterface;

// Mirrors Qt 6.11's QWindowsUiaBaseProvider / QWindowsUiaMainProvider /
// QWindowsUiaProviderCache in statically linked qwindows.lib.
class QWindowsUiaBaseProvider : public QObject {
public:
	explicit QWindowsUiaBaseProvider(QAccessible::Id id);
	~QWindowsUiaBaseProvider() override;
	QAccessibleInterface *accessibleInterface() const;
	QAccessible::Id id() const;

private:
	QAccessible::Id m_id = 0;
};

class QWindowsUiaMainProvider
	: public QWindowsUiaBaseProvider,
	  public QComObject<IRawElementProviderSimple,
	                    IRawElementProviderFragment,
	                    IRawElementProviderFragmentRoot> {
public:
	~QWindowsUiaMainProvider() override;
};

class QWindowsUiaProviderCache : public QObject {
public:
	static QWindowsUiaProviderCache *instance();
	ComPtr<QWindowsUiaMainProvider> providerForId(QAccessible::Id id) const;
};
QT_END_NAMESPACE

static_assert(std::is_same_v<QAccessible::Id, unsigned int>,
	"QAccessible::Id must match qwindows.lib providerForId(unsigned int) ABI");
#if defined(_M_X64)
static_assert(sizeof(QWindowsUiaBaseProvider) == 24,
	"Unexpected QWindowsUiaBaseProvider size on x64");
#endif
#elif QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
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

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
struct MirrorProviderCache final : public QObject {
	mutable QMutex tableMutex;
	QHash<QAccessible::Id, QWindowsUiaMainProvider *> providerTable;
	QHash<QObject *, QAccessible::Id> inverseTable;
};

static_assert(sizeof(MirrorProviderCache) == sizeof(QObject) + sizeof(QMutex) + 2 * sizeof(void *),
	"Unexpected Qt 6 QWindowsUiaProviderCache layout");
#else
struct MirrorProviderCache final : public QObject {
	QHash<QAccessible::Id, QWindowsUiaBaseProvider *> providerTable;
	QHash<QObject *, QAccessible::Id> inverseTable;
};

static_assert(sizeof(MirrorProviderCache) == sizeof(QObject) + 2 * sizeof(void *),
	"Unexpected QWindowsUiaProviderCache layout");
#endif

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

bool IsSafeForIdleDisconnectAll() noexcept {
	if (QCoreApplication::closingDown() || IsInInboundSendMessage()) {
		return false;
	}
	if (QGuiApplication::modalWindow() != nullptr) {
		return false;
	}
	const auto windows = QGuiApplication::topLevelWindows();
	for (const QWindow *win : windows) {
		if (!win) {
			continue;
		}
		if (win->objectName().startsWith(QLatin1String("MeetingRoomWindow"))) {
			return false;
		}
		if (win->isVisible() &&
				(win->type() != Qt::Window ||
				 (win->objectName() != QLatin1String("MeetingMainWindowWindow") &&
				  win->objectName() != QLatin1String("ChannelMainWindowWindow")))) {
			return false;
		}
	}
	return true;
}

std::atomic<bool> g_mirrorTableVerificationFailedLogged{false};

void ReportMirrorTableVerificationFailure(const char *reason) noexcept {
	if (!g_mirrorTableVerificationFailedLogged.exchange(true, std::memory_order_acq_rel)) {
		qWarning("[UiaWindowCleanup] QWindowsUiaProviderCache mirror verification failed (%s); Qt=%s. Skipping mirror sweep.",
			reason ? reason : "unknown",
			qVersion());
	}
}

bool VerifyMirrorTable(
		QWindowsUiaProviderCache *cache,
		std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> *out) {
	if (!cache || !out) {
		return false;
	}
	const auto *mirror = reinterpret_cast<const MirrorProviderCache *>(cache);
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	out->clear();
	{
		QMutexLocker locker(&mirror->tableMutex);
		const qsizetype count = mirror->providerTable.size();
		if (count < 0 || count > 200000) {
			ReportMirrorTableVerificationFailure("table_size_out_of_bounds");
			return false;
		}
		out->reserve(static_cast<std::size_t>(count));
		for (auto it = mirror->providerTable.constBegin(); it != mirror->providerTable.constEnd(); ++it) {
			const QAccessible::Id id = it.key();
			QWindowsUiaBaseProvider *base = it.value();
			if (id < kFirstAccessibleId || !base) {
				out->clear();
				ReportMirrorTableVerificationFailure("invalid_entry_in_provider_table");
				return false;
			}
			out->emplace_back(id, QPointer<QWindowsUiaBaseProvider>(base));
		}
	}
	for (const auto &entry : *out) {
		QWindowsUiaBaseProvider *base = entry.second.data();
		if (!base) {
			out->clear();
			return false;
		}
		auto pinned = cache->providerForId(entry.first);
		if (pinned.Get() != base || base->id() != entry.first) {
			out->clear();
			ReportMirrorTableVerificationFailure("provider_cross_check_mismatch");
			return false;
		}
	}
	return true;
#else
	const int count = mirror->providerTable.size();
	if (count < 0 || count > 200000) {
		ReportMirrorTableVerificationFailure("table_size_out_of_bounds");
		return false;
	}
	out->clear();
	out->reserve(static_cast<std::size_t>(count));
	for (auto it = mirror->providerTable.constBegin(); it != mirror->providerTable.constEnd(); ++it) {
		const QAccessible::Id id = it.key();
		QWindowsUiaBaseProvider *base = it.value();
		if (id < kFirstAccessibleId || !base || cache->providerForId(id) != base || base->id() != id) {
			out->clear();
			ReportMirrorTableVerificationFailure("provider_cross_check_mismatch");
			return false;
		}
		out->emplace_back(id, QPointer<QWindowsUiaBaseProvider>(base));
	}
	return true;
#endif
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

	static constexpr int kMaxDeferredDeleteRetries = 8;

	void scheduleDeferredFlush(int delayMs = 25) {
		if (QCoreApplication::closingDown()) {
			return;
		}
		if (QThread::currentThread() != thread()) {
			return;
		}
		if (_deferredRoots.empty() && _deferredTargets.empty() &&
				_deferredDeleteWidgets.empty() && !_pendingIdleSweep) {
			return;
		}
		if (!::GetModuleHandleW(L"uiautomationcore.dll") || !QAccessible::isActive()) {
			_deferredRoots.clear();
			_deferredTargets.clear();
			_pendingIdleSweep = false;
			if (_deferredDeleteWidgets.empty()) {
				_deferredDeleteRetries.clear();
				return;
			}
		}
		_idleTimer.start(delayMs);
	}

	void scheduleIdleSweep(int delayMs = 100) {
		if (QCoreApplication::closingDown()) {
			return;
		}
		if (QThread::currentThread() != thread()) {
			return;
		}
		if (!::GetModuleHandleW(L"uiautomationcore.dll") || !QAccessible::isActive()) {
			_pendingIdleSweep = false;
			return;
		}
		_pendingIdleSweep = true;
		if (_deferredRoots.empty() && _deferredTargets.empty() && _deferredDeleteWidgets.empty()) {
			_idleTimer.start(delayMs);
		} else if (!_idleTimer.isActive()) {
			_idleTimer.start(delayMs);
		}
	}

	void stopSweep() {
		_idleTimer.stop();
		_deferredRoots.clear();
		_deferredTargets.clear();
		_deferredDeleteWidgets.clear();
		_deferredDeleteRetries.clear();
		_pendingIdleSweep = false;
	}

	bool inDisconnect() const noexcept {
		return _disconnectDepth.load(std::memory_order_acquire) > 0;
	}

	bool disconnectWidgetTree(QObject *root, bool pruneTreeCells = true) noexcept {
		if (!root || QCoreApplication::closingDown() || QThread::currentThread() != thread()) {
			return true;
		}
		const HMODULE uiaModule = ::GetModuleHandleW(L"uiautomationcore.dll");
		if (!uiaModule || !QAccessible::isActive()) {
			return true;
		}
		const auto disconnectProvider = reinterpret_cast<UiaDisconnectProviderFn>(
			::GetProcAddress(uiaModule, "UiaDisconnectProvider"));
		if (!disconnectProvider) {
			return true;
		}

#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
		auto *cache = QWindowsUiaProviderCache::instance();
		if (!cache) {
			return true;
		}
		std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> all;
		if (!VerifyMirrorTable(cache, &all)) {
			enqueueDeferredRoot(root);
			scheduleDeferredFlush(25);
			return false;
		}
		std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> targets;
		targets.reserve(all.size());
		for (const auto &entry : all) {
			if (IsAccessibleInSubtree(entry.first, root)) {
				targets.push_back(entry);
			}
		}
		if (targets.empty()) {
			return true;
		}
		if (IsInInboundSendMessage()) {
			enqueueDeferredTargets(targets);
			enqueueDeferredRoot(root);
			scheduleDeferredFlush(25);
			return false;
		}
		disconnectTargetBatch(disconnectProvider, targets, pruneTreeCells);
		return true;
#else
		Q_UNUSED(disconnectProvider);
		Q_UNUSED(pruneTreeCells);
		return true;
#endif
	}

	bool shouldDelayDeferredDelete(QObject *watched) noexcept {
		if (disconnectWidgetTree(watched, /*pruneTreeCells=*/true)) {
			eraseDeferredDeleteRetry(watched);
			return false;
		}
		if (QCoreApplication::closingDown()) {
			eraseDeferredDeleteRetry(watched);
			return false;
		}
		int &retries = retryCountFor(watched);
		if (retries < kMaxDeferredDeleteRetries) {
			++retries;
			enqueueDeferredDeleteWidget(watched);
			scheduleDeferredFlush(25);
			return true;
		}
		eraseDeferredDeleteRetry(watched);
		return false;
	}

	void flushIdleProviders() noexcept {
		if (_flushing || QCoreApplication::closingDown() || QThread::currentThread() != thread()) {
			return;
		}
		if (_deferredRoots.empty() && _deferredTargets.empty() &&
				_deferredDeleteWidgets.empty() && !_pendingIdleSweep) {
			return;
		}
		const HMODULE uiaModule = ::GetModuleHandleW(L"uiautomationcore.dll");
		const bool uiaActive = uiaModule != nullptr && QAccessible::isActive();
		const auto disconnectProvider = uiaActive
			? reinterpret_cast<UiaDisconnectProviderFn>(
				::GetProcAddress(uiaModule, "UiaDisconnectProvider"))
			: nullptr;
		if (!uiaActive || !disconnectProvider) {
			_deferredRoots.clear();
			_deferredTargets.clear();
			_pendingIdleSweep = false;
			if (_deferredDeleteWidgets.empty()) {
				_deferredDeleteRetries.clear();
				return;
			}
		}
		if (IsInInboundSendMessage()) {
			scheduleDeferredFlush(25);
			return;
		}
		QScopedValueRollback<bool> flushGuard(_flushing, true);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
		bool hadDeferredDeletes = false;
		if (!_deferredDeleteWidgets.empty()) {
			const auto *currentThread = QThread::currentThread();
			if (currentThread && currentThread->loopLevel() > 1) {
				scheduleDeferredFlush(25);
			} else {
				std::vector<QPointer<QObject>> deleteBatch;
				deleteBatch.swap(_deferredDeleteWidgets);
				for (const auto &ptr : deleteBatch) {
					QObject *obj = ptr.data();
					if (!obj) {
						continue;
					}
					const auto *iterThread = QThread::currentThread();
					if (IsInInboundSendMessage() || (iterThread && iterThread->loopLevel() > 1)) {
						enqueueDeferredDeleteWidget(obj);
						continue;
					}
					if (uiaActive && disconnectProvider &&
							!disconnectWidgetTree(obj, /*pruneTreeCells=*/true)) {
						if (IsInInboundSendMessage()) {
							enqueueDeferredDeleteWidget(obj);
							continue;
						}
						int &retries = retryCountFor(obj);
						if (retries < kMaxDeferredDeleteRetries) {
							++retries;
							enqueueDeferredDeleteWidget(obj);
							continue;
						}
					}
					eraseDeferredDeleteRetry(obj);
					if (obj->inherits("QDialog") ||
							obj->inherits("MeetingUI::MeetingRoomWindow")) {
						_pendingIdleSweep = true;
					}
					// A filtered QEvent::DeferredDelete leaves Qt's internal
					// deleteLaterCalled latch set, so a second deleteLater()
					// would be silently dropped. Delete directly once at a
					// safe top-level turn; QPointer entries in deleteBatch
					// auto-null if deleting a parent destroys queued children.
					delete obj;
					hadDeferredDeletes = true;
				}
			}
		}

		if (uiaActive && disconnectProvider && !IsInInboundSendMessage()) {
			std::vector<QPointer<QObject>> roots;
			roots.swap(_deferredRoots);
			std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> batch;
			batch.swap(_deferredTargets);

			if (!roots.empty()) {
				if (auto *cache = QWindowsUiaProviderCache::instance()) {
					std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> all;
					if (VerifyMirrorTable(cache, &all)) {
						for (const auto &rootPtr : roots) {
							if (const QObject *rootObj = rootPtr.data()) {
								for (const auto &entry : all) {
									if (IsAccessibleInSubtree(entry.first, rootObj)) {
										const bool exists = std::any_of(
											batch.begin(),
											batch.end(),
											[id = entry.first](const auto &item) { return item.first == id; });
										if (!exists) {
											batch.push_back(entry);
										}
									}
								}
							}
						}
					}
				}
			}
			if (!batch.empty()) {
				disconnectTargetBatch(disconnectProvider, batch, /*pruneTreeCells=*/false);
			}
		}
#else
		const bool hadDeferredDeletes = false;
		_deferredRoots.clear();
		_deferredTargets.clear();
		_deferredDeleteWidgets.clear();
		_deferredDeleteRetries.clear();
		Q_UNUSED(disconnectProvider);
#endif
		if (!_deferredDeleteWidgets.empty() || !_deferredRoots.empty() || !_deferredTargets.empty()) {
			scheduleDeferredFlush(25);
		} else if (_pendingIdleSweep) {
			if (hadDeferredDeletes) {
				_idleTimer.start(100);
			} else {
				_pendingIdleSweep = false;
				if (uiaActive && IsSafeForIdleDisconnectAll()) {
					const auto disconnectAll = reinterpret_cast<UiaDisconnectAllProvidersFn>(
						::GetProcAddress(uiaModule, "UiaDisconnectAllProviders"));
					if (disconnectAll) {
						DisconnectDepthGuard disconnectGuard(_disconnectDepth);
						disconnectAll();
					}
				}
			}
		}
	}

	void disconnectAllProvidersForShutdown() noexcept {
		if (_flushing || QThread::currentThread() != thread()) {
			return;
		}
		const HMODULE uiaModule = ::GetModuleHandleW(L"uiautomationcore.dll");
		if (!uiaModule || IsInInboundSendMessage()) {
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
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
	void enqueueDeferredRoot(QObject *root) {
		if (!root) {
			return;
		}
		for (const auto &existing : _deferredRoots) {
			if (existing.data() == root) {
				return;
			}
		}
		_deferredRoots.emplace_back(root);
	}

	void enqueueDeferredTargets(
			const std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> &targets) {
		for (const auto &entry : targets) {
			const bool exists = std::any_of(
				_deferredTargets.begin(),
				_deferredTargets.end(),
				[id = entry.first](const auto &item) { return item.first == id; });
			if (!exists) {
				_deferredTargets.push_back(entry);
			}
		}
	}

	void enqueueDeferredDeleteWidget(QObject *obj) {
		if (!obj) {
			return;
		}
		for (const auto &existing : _deferredDeleteWidgets) {
			if (existing.data() == obj) {
				return;
			}
		}
		_deferredDeleteWidgets.emplace_back(obj);
	}

	int &retryCountFor(QObject *obj) {
		_deferredDeleteRetries.erase(
			std::remove_if(
				_deferredDeleteRetries.begin(),
				_deferredDeleteRetries.end(),
				[](const auto &entry) { return entry.first.isNull(); }),
			_deferredDeleteRetries.end());
		for (auto &entry : _deferredDeleteRetries) {
			if (entry.first.data() == obj) {
				return entry.second;
			}
		}
		_deferredDeleteRetries.emplace_back(QPointer<QObject>(obj), 0);
		return _deferredDeleteRetries.back().second;
	}

	void eraseDeferredDeleteRetry(QObject *obj) {
		_deferredDeleteRetries.erase(
			std::remove_if(
				_deferredDeleteRetries.begin(),
				_deferredDeleteRetries.end(),
				[obj](const auto &entry) { return entry.first.isNull() || entry.first.data() == obj; }),
			_deferredDeleteRetries.end());
	}

	void disconnectTargetBatch(
			UiaDisconnectProviderFn disconnectProvider,
			const std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> &targets,
			bool pruneTreeCells) noexcept {
		std::vector<QAccessible::Id> treeCellsToDelete;
		{
			DisconnectDepthGuard guard(_disconnectDepth);
			for (const auto &entry : targets) {
				QWindowsUiaBaseProvider *base = entry.second.data();
				if (!base) {
					continue;
				}
				// Only disconnect while QAccessibleInterface is still valid; Qt 5 returns
				// UIA_E_ELEMENTNOTAVAILABLE from GetRuntimeId once accessible is gone.
				QAccessibleInterface *acc = QAccessible::accessibleInterface(entry.first);
				if (acc == nullptr) {
					continue;
				}
				const QMetaObject *meta = base->metaObject();
				if (!meta || std::strcmp(meta->className(), "QWindowsUiaMainProvider") != 0) {
					continue;
				}
				// Qt 5.15 QAccessibleTree::child() registers QAccessibleTableCell /
				// QAccessibleTableHeaderCell (object()==nullptr) in global QAccessibleCache
				// without adding them to childToId, so ~QAccessibleTable() leaks them.
				const bool isLeakedTreeVirtualChild = pruneTreeCells &&
					acc->object() == nullptr &&
					acc->isValid() &&
					acc->parent() != nullptr &&
					acc->parent()->role() == QAccessible::Tree;
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
				auto *rawSimple = static_cast<IRawElementProviderSimple *>(
					static_cast<QWindowsUiaMainProvider *>(base));
#else
				auto *rawSimple = reinterpret_cast<IRawElementProviderSimple *>(
					reinterpret_cast<char *>(base) + sizeof(QWindowsUiaBaseProvider));
#endif
				disconnectProvider(rawSimple);
				if (isLeakedTreeVirtualChild) {
					treeCellsToDelete.push_back(entry.first);
				}
			}
		}
		for (const QAccessible::Id cellId : treeCellsToDelete) {
			QAccessible::deleteAccessibleInterface(cellId);
		}
	}
#endif

	QTimer _idleTimer;
	std::vector<QPointer<QObject>> _deferredRoots;
	std::vector<std::pair<QAccessible::Id, QPointer<QWindowsUiaBaseProvider>>> _deferredTargets;
	std::vector<QPointer<QObject>> _deferredDeleteWidgets;
	std::vector<std::pair<QPointer<QObject>, int>> _deferredDeleteRetries;
	std::atomic<int> _disconnectDepth{0};
	bool _flushing = false;
	bool _pendingIdleSweep = false;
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
			if (_sweepState.shouldDelayDeferredDelete(watched)) {
				return true;
			}
			if (watched->inherits("QDialog") ||
					watched->inherits("MeetingUI::MeetingRoomWindow")) {
				_sweepState.scheduleIdleSweep(100);
			}
		} else if (event->type() == QEvent::Hide && !event->spontaneous() && watched->isWidgetType()) {
			if ((watched->inherits("QDialog") || watched->inherits("QMenu")) &&
					!IsInInboundSendMessage()) {
				_sweepState.disconnectWidgetTree(watched, /*pruneTreeCells=*/false);
			}
		}
		return false;
	}

private:
	UiaProviderSweepState &_sweepState;
};

void DisconnectUiaTreeImpl(QObject *root) noexcept {
	if (auto *state = g_activeSweepState.load(std::memory_order_acquire)) {
		state->disconnectWidgetTree(root, /*pruneTreeCells=*/true);
	}
}

void ScheduleUiaIdleImpl() noexcept {
	if (auto *state = g_activeSweepState.load(std::memory_order_acquire)) {
		state->scheduleIdleSweep(100);
	}
}

void NotifyUiaStatusImpl(QObject *object, const QString &text) noexcept {
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0) && QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
	const auto app = QCoreApplication::instance();
	const auto sweep = g_activeSweepState.load(std::memory_order_acquire);
	if (!object || !app || QThread::currentThread() != app->thread()
		|| !sweep || sweep->inDisconnect() || QCoreApplication::closingDown()
		|| IsInInboundSendMessage() || !QAccessible::isActive()) {
		return;
	}
	const auto module = ::GetModuleHandleW(L"uiautomationcore.dll");
	if (!module) return;
	const auto raise = reinterpret_cast<decltype(&::UiaRaiseNotificationEvent)>(
		::GetProcAddress(module, "UiaRaiseNotificationEvent"));
	if (!raise) return;

	const auto accessible = QAccessible::queryAccessibleInterface(object);
	const auto cache = QWindowsUiaProviderCache::instance();
	const auto base = accessible && accessible->isValid() && cache
		? cache->providerForId(QAccessible::uniqueId(accessible)) : nullptr;
	if (!base || std::strcmp(base->metaObject()->className(), "QWindowsUiaMainProvider") != 0) return;
	// Use the existing Qt 5.15 provider while the control is alive.
	auto *provider = reinterpret_cast<IRawElementProviderSimple *>(
		reinterpret_cast<char *>(base) + sizeof(QWindowsUiaBaseProvider));
	const auto message = ::SysAllocStringLen(reinterpret_cast<const OLECHAR *>(text.utf16()), text.size());
	const auto activity = ::SysAllocString(L"CohavoraDevicePopup");
	if (message && activity) {
		provider->AddRef();
		raise(provider, NotificationKind_ActionCompleted, NotificationProcessing_All, message, activity);
		provider->Release();
	}
	::SysFreeString(activity);
	::SysFreeString(message);
#else
	Q_UNUSED(object);
	Q_UNUSED(text);
#endif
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
	hooks.notify.store(&NotifyUiaStatusImpl, std::memory_order_release);
	app.installNativeEventFilter(&_impl->nativeFilter);
	app.installEventFilter(&_impl->qtFilter);
}

ScopedUiaWindowCleanup::~ScopedUiaWindowCleanup() {
	if (_impl) {
		auto &hooks = detail::uiaCleanupHooks();
		hooks.disconnectTree.store(nullptr, std::memory_order_release);
		hooks.scheduleIdle.store(nullptr, std::memory_order_release);
		hooks.notify.store(nullptr, std::memory_order_release);
		g_activeSweepState.store(nullptr, std::memory_order_release);
		_impl->sweepState.stopSweep();
		if (_impl->app) {
			_impl->app->removeEventFilter(&_impl->qtFilter);
			_impl->app->removeNativeEventFilter(&_impl->nativeFilter);
		}
		_impl->sweepState.disconnectAllProvidersForShutdown();
	}
}

} // namespace MeetingUI::Platform
