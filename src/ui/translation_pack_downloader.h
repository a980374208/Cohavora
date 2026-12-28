// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "src/ui/app_translation.h"

#include <QtCore/QByteArray>
#include <QtCore/QObject>
#include <QtCore/QPointer>
#include <QtCore/QString>
#include <QtCore/QUrl>

#include <cstdint>

class QNetworkAccessManager;
class QNetworkReply;
class QTimer;

namespace MeetingUI {

// Downloads verified desktop Qt .qm catalogs on demand from <origin>/downloads/i18n
// (falling back to https://cohavora.com/downloads/i18n) when a locale is not bundled.
class TranslationPackDownloader final : public QObject {
	Q_OBJECT

public:
	explicit TranslationPackDownloader(
		QString serverBaseUrl = QString(),
		QObject *parent = nullptr,
		QNetworkAccessManager *network = nullptr);
	~TranslationPackDownloader() override;

	void setServerBaseUrl(const QString &serverBaseUrl);
	void ensureLanguageAvailable(AppTranslation::Language language);
	void cancel();

signals:
	void languageReady(MeetingUI::AppTranslation::Language language, bool downloaded);
	void downloadFailed(MeetingUI::AppTranslation::Language language, const QString &reason);

private:
	enum class Stage { None, Manifest, Catalog };

	void startBaseAttempt(quint64 generation);
	void issueRequest(const QUrl &url, quint64 generation, Stage stage);
	void handleFinished(QNetworkReply *reply, quint64 generation, Stage stage);
	void abortActive();
	bool tryFallbackBase(quint64 generation);
	void fail(AppTranslation::Language language, const QString &reason);
	static QString normalizeBaseUrl(const QString &serverBaseUrl);
	static bool isAllowedUrl(const QUrl &url);

	QString _serverBaseUrl;
	QNetworkAccessManager *_network = nullptr;
	QPointer<QNetworkReply> _reply;
	QTimer *_timeoutTimer = nullptr;
	quint64 _generation = 0;
	Stage _stage = Stage::None;
	AppTranslation::Language _targetLanguage = AppTranslation::Language::System;
	QStringList _baseCandidates;
	qsizetype _baseIndex = 0;
	int _redirectCount = 0;
	QByteArray _buffer;
	qint64 _expectedSize = 0;
	QString _expectedSha256Hex;
	QUrl _currentRequestUrl;
	bool _limitExceeded = false;
};

} // namespace MeetingUI
