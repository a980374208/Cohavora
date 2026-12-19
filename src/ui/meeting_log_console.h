// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtWidgets/QWidget>
#include "src/ui/window/app_dialog.h"
#include <QtWidgets/QPlainTextEdit>
#include <QtWidgets/QPushButton>
#include <QtWidgets/QLabel>
#include <QtWidgets/QLineEdit>
#include <QtWidgets/QCheckBox>
#include <QtWidgets/QComboBox>
#include <QtCore/QDateTime>
#include <QtCore/QTimer>
#include <QtCore/QElapsedTimer>
#include "src/telemetry/diagnostic_event.h"
#include "src/telemetry/diagnostic_file_sink.h"
#include <atomic>
#include <deque>
#include <chrono>
#include <functional>
#include <future>
#include <memory>
#include <mutex>

namespace MeetingUI {

enum class LogCategory {
	General,
	Connection,
	Signal,
	WebRTC,
	Media,
	Track,
	Participant,
	Error
};

class MeetingLogConsoleWindow : public MeetingUI::Window::AppDialog {
	Q_OBJECT
public:
	static MeetingLogConsoleWindow& Instance();
	static void DestroyInstance();
	// Startup-only, on the Qt thread; rejects replacement and an active console.
	static bool ConfigureStorageRoots(std::filesystem::path diagnostics,
		std::filesystem::path crashEvidence);

	explicit MeetingLogConsoleWindow(QWidget *parent = nullptr);
	~MeetingLogConsoleWindow() override;

	void appendLog(LogCategory category, const QString &tag, const QString &message);
	static std::function<void(const livekit::diagnostic::Event&)> diagnosticMirror();
	static void enqueueLog(LogCategory category, const QString &tag, const QString &message);
	static MeetingLogConsoleWindow *Active() noexcept;

public slots:
	void clearLogs();
	void copyAllLogs();
	void onFilterChanged(const QString &filterText);
	void drainPending();
	void ensureDrainTimerRunning();

protected:
	void resizeEvent(QResizeEvent *e) override;
	void showEvent(QShowEvent *e) override;
	void closeEvent(QCloseEvent *e) override;

private:
	friend struct MeetingLogConsoleInspectionAccess;
	struct LogEntry {
		quint64 id = 0;
		QString timeStr;
		LogCategory category;
		QString tag;
		QString message;
		QString severity;
		QString component;
		QString sessionId;
		QString operationId;
		size_t chargeBytes = 0;
	};
	struct PendingEntry {
		LogCategory category = LogCategory::General;
		QString tag;
		QString message;
		QString timeStr;
		QString severity;
		QString component;
		QString sessionId;
		QString operationId;
		size_t chargeBytes = 0;
	};
	struct SharedQueue {
		std::mutex mutex;
		std::deque<PendingEntry> pending;
		std::future<livekit::diagnostic::DiagnosticClearResult> clearFuture;
		size_t pendingBytes = 0;
		quint64 dropped = 0;
		quint64 pipelineDropped = 0;
		std::atomic<bool> drainScheduled{false};
		bool closed = false;
	};
	static std::shared_ptr<SharedQueue> sharedQueue();

	void initUi();
	void copyTextToClipboard(QString text);
	void tryCopyTextToClipboard(QString text, quint64 generation,
		quint64 revision, int attempt);
	quint64 clipboardRevision() const;
	quint64 _clipboardCopyGeneration = 0;
	quint64 _clipboardRevision = 0;
	bool _clipboardCopyPending = false;
	QMetaObject::Connection _clipboardChangeConnection;
	static void offer(const std::shared_ptr<SharedQueue> &queue, PendingEntry entry);
	void appendVisible(PendingEntry entry);
	void renderVisible(QElapsedTimer &elapsed, bool allowHidden = false);
	void trimVisible();
	QString formatLogHtml(const QString &timeStr, LogCategory category, const QString &tag, const QString &message);
	void rebuildLogView(bool allowHidden = false);
	bool matchesFilter(const LogEntry &entry) const;
	void refreshStatus();
	void showStorageMessage(QString message);

	const std::filesystem::path _diagnosticRoot;
	const std::filesystem::path _crashRoot;
	QPlainTextEdit *_logView = nullptr;
	QPushButton *_clearBtn = nullptr;
	QPushButton *_copyBtn = nullptr;
	QCheckBox *_autoScrollBox = nullptr;
	QLabel *_statusLabel = nullptr;
	QLineEdit *_filterInput = nullptr;
	QLineEdit *_sessionInput = nullptr;
	QLineEdit *_operationInput = nullptr;
	QComboBox *_severityFilter = nullptr;
	QComboBox *_componentFilter = nullptr;
	QComboBox *_copyScope = nullptr;
	QCheckBox *_saveLogsBox = nullptr;
	QCheckBox *_crashCollectionBox = nullptr;
	QCheckBox *_diagnosticModeBox = nullptr;
	QPushButton *_clearSavedBtn = nullptr;
	QLabel *_storageStatusLabel = nullptr;
	std::chrono::steady_clock::time_point _storageMessageUntil{};
	QString _pendingStorageMessage;
	std::function<void()> _refreshThemeProjection;
	bool _pendingRebuild = false;

	std::deque<LogEntry> _logEntries;
	std::deque<quint64> _visibleIds;
	quint64 _nextEntryId = 1;
	quint64 _nextVisibleId = 1;
	size_t _cacheBytes = 0;
	size_t _visibleCount = 0;
	QString _currentFilter;
	static constexpr size_t kMaxLogEntries = 2000;
	static constexpr size_t kMaxCacheBytes = 2 * 1024 * 1024;
	static constexpr size_t kMaxPendingEntries = 2048;
	static constexpr size_t kMaxPendingBytes = 2 * 1024 * 1024;
	static constexpr size_t kMaxDormantPendingEntries = 256;
	static constexpr size_t kMaxDormantPendingBytes = 256 * 1024;

	std::shared_ptr<SharedQueue> _queue = sharedQueue();
	QTimer *_drainTimer = nullptr;
	QTimer *_filterTimer = nullptr;
};

// Global convenience log output helper
void LogToConsole(LogCategory cat, const QString &tag, const QString &msg);

} // namespace MeetingUI
