// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QCoreApplication>

#include "base/basic_types.h"
#include "ui/integration.h"
#include "ui/effects/animations.h"
#include <QtCore/QObject>
#include <QtCore/QStandardPaths>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QTimer>
#include <QtWidgets/QWidget>

namespace MeetingUI {

class MeetingUiIntegration final : public Ui::Integration {
public:
	explicit MeetingUiIntegration(QString emojiCache = {})
		: _emojiCache(std::move(emojiCache)) {}
	~MeetingUiIntegration() = default;

	void postponeCall(FnMut<void()> &&callable) override {
		if (auto *app = QCoreApplication::instance()) {
			QTimer::singleShot(0, app, [c = std::move(callable)]() mutable {
				c();
			});
		}
	}

	void registerLeaveSubscription(not_null<QWidget*> widget) override {
	}
	void unregisterLeaveSubscription(not_null<QWidget*> widget) override {
	}

	QString emojiCacheFolder() override {
		// Only enable disk sprite caching when bundled webp emoji resources exist;
		// otherwise Ui::Emoji::Instance::generateCache() asserts on empty sprites.
		if (!QFile::exists(QStringLiteral(":/gui/emoji/emoji_1.webp"))) {
			return QString();
		}
		const auto path = _emojiCache.isEmpty()
			? QStandardPaths::writableLocation(QStandardPaths::CacheLocation) + "/emoji"
			: _emojiCache;
		QDir().mkpath(path);
		return path;
	}
	QString openglCheckFilePath() override {
		return QString();
	}
	QString angleBackendFilePath() override {
		return QString();
	}

	void textActionsUpdated() override {
	}
	void activationFromTopPanel() override {
	}

	void touchCounterIncrement() override {
		++_touchCounter;
	}
	int touchCounterNow() override {
		return _touchCounter;
	}

	bool screenIsLocked() override {
		return false;
	}

	QString phraseContextCopyText() override { return QCoreApplication::translate("MeetingUI", "Copy"); }
	QString phraseContextCopyEmail() override { return QCoreApplication::translate("MeetingUI", "Copy Email"); }
	QString phraseContextCopyLink() override { return QCoreApplication::translate("MeetingUI", "Copy Link"); }
	QString phraseContextCopySelected() override { return QCoreApplication::translate("MeetingUI", "Copy Selection"); }
	QString phraseFormattingTitle() override { return QCoreApplication::translate("MeetingUI", "Formatting"); }
	QString phraseFormattingLinkCreate() override { return QCoreApplication::translate("MeetingUI", "Create Link"); }
	QString phraseFormattingLinkEdit() override { return QCoreApplication::translate("MeetingUI", "Edit Link"); }
	QString phraseFormattingClear() override { return QCoreApplication::translate("MeetingUI", "Clear Formatting"); }
	QString phraseFormattingBold() override { return QCoreApplication::translate("MeetingUI", "Bold"); }
	QString phraseFormattingItalic() override { return QCoreApplication::translate("MeetingUI", "Italic"); }
	QString phraseFormattingUnderline() override { return QCoreApplication::translate("MeetingUI", "Underline"); }
	QString phraseFormattingStrikeOut() override { return QCoreApplication::translate("MeetingUI", "Strikethrough"); }
	QString phraseFormattingBlockquote() override { return QCoreApplication::translate("MeetingUI", "Quote"); }
	QString phraseFormattingMonospace() override { return QCoreApplication::translate("MeetingUI", "Monospace"); }
	QString phraseFormattingSpoiler() override { return QCoreApplication::translate("MeetingUI", "Spoiler"); }
	QString phraseFormattingDate() override { return QCoreApplication::translate("MeetingUI", "Date"); }
	QString phraseButtonOk() override { return QCoreApplication::translate("MeetingUI", "OK"); }
	QString phraseButtonClose() override { return QCoreApplication::translate("MeetingUI", "Close"); }
	QString phraseButtonCancel() override { return QCoreApplication::translate("MeetingUI", "Cancel"); }
	QString phrasePanelCloseWarning() override { return QCoreApplication::translate("MeetingUI", "Warning"); }
	QString phrasePanelCloseUnsaved() override { return QCoreApplication::translate("MeetingUI", "Unsaved Changes"); }
	QString phrasePanelCloseAnyway() override { return QCoreApplication::translate("MeetingUI", "Close Anyway"); }
	QString phraseBotSharePhone() override { return QCoreApplication::translate("MeetingUI", "Share Phone Number"); }
	QString phraseBotSharePhoneTitle() override { return QCoreApplication::translate("MeetingUI", "Share Phone Number"); }
	QString phraseBotSharePhoneConfirm() override { return QCoreApplication::translate("MeetingUI", "Confirm Sharing"); }
	QString phraseBotAllowWrite() override { return QCoreApplication::translate("MeetingUI", "Allow Messages"); }
	QString phraseBotAllowWriteTitle() override { return QCoreApplication::translate("MeetingUI", "Permission Request"); }
	QString phraseBotAllowWriteConfirm() override { return QCoreApplication::translate("MeetingUI", "Confirm"); }
	QString phraseQuoteHeaderCopy() override { return QCoreApplication::translate("MeetingUI", "Copy Quote"); }
	QString phraseMinimize() override { return QCoreApplication::translate("MeetingUI", "Minimize"); }
	QString phraseMaximize() override { return QCoreApplication::translate("MeetingUI", "Maximize"); }
	QString phraseRestore() override { return QCoreApplication::translate("MeetingUI", "Restore"); }

private:
	const QString _emojiCache;
	int _touchCounter = 0;
	Ui::Animations::Manager _animationsManager;
};

} // namespace MeetingUI
