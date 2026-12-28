// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/translation_pack_downloader.h"

#include <QtCore/QCryptographicHash>
#include <QtCore/QJsonDocument>
#include <QtCore/QJsonObject>
#include <QtCore/QJsonParseError>
#include <QtCore/QTimer>
#include <QtNetwork/QNetworkAccessManager>
#include <QtNetwork/QNetworkReply>
#include <QtNetwork/QNetworkRequest>

#include <algorithm>

namespace MeetingUI {
namespace {

constexpr auto kDefaultI18nBaseUrl = "https://cohavora.com/downloads/i18n";
constexpr qint64 kMaxManifestBytes = 1 * 1024 * 1024;
constexpr qint64 kMaxCatalogBytes = 4 * 1024 * 1024;
constexpr int kManifestTimeoutMs = 10 * 1000;
constexpr int kCatalogTimeoutMs = 30 * 1000;
constexpr int kMaxRedirects = 3;

bool isLoopbackHost(const QString &host) {
	const auto lower = host.trimmed().toLower();
	return lower == QStringLiteral("127.0.0.1") ||
		lower == QStringLiteral("localhost") ||
		lower == QStringLiteral("::1");
}

bool sameOrigin(const QUrl &a, const QUrl &b) {
	return a.scheme().compare(b.scheme(), Qt::CaseInsensitive) == 0 &&
		a.host().compare(b.host(), Qt::CaseInsensitive) == 0 &&
		a.port(a.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 ? 443 : 80) ==
			b.port(b.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 ? 443 : 80);
}

bool isValidSha256Hex(const QString &hex) {
	if (hex.size() != 64) {
		return false;
	}
	return std::all_of(hex.cbegin(), hex.cend(), [](QChar c) {
		const ushort u = c.unicode();
		return (u >= '0' && u <= '9') || (u >= 'a' && u <= 'f') || (u >= 'A' && u <= 'F');
	});
}

} // namespace

TranslationPackDownloader::TranslationPackDownloader(
	QString serverBaseUrl,
	QObject *parent,
	QNetworkAccessManager *network)
	: QObject(parent)
	, _serverBaseUrl(std::move(serverBaseUrl))
	, _network(network ? network : new QNetworkAccessManager(this))
	, _timeoutTimer(new QTimer(this)) {
	if (_network->parent() == nullptr) {
		_network->setParent(this);
	}
	_timeoutTimer->setSingleShot(true);
	connect(_timeoutTimer, &QTimer::timeout, this, [this] {
		if (_reply) {
			const auto lang = _targetLanguage;
			const auto gen = _generation;
			abortActive();
			if (gen == _generation) {
				fail(lang, QStringLiteral("Translation download timed out"));
			}
		}
	});
}

TranslationPackDownloader::~TranslationPackDownloader() {
	cancel();
}

void TranslationPackDownloader::setServerBaseUrl(const QString &serverBaseUrl) {
	_serverBaseUrl = serverBaseUrl;
}

QString TranslationPackDownloader::normalizeBaseUrl(const QString &serverBaseUrl) {
	const auto trimmed = serverBaseUrl.trimmed();
	if (trimmed.isEmpty()) {
		return QString();
	}
	const QUrl parsed(trimmed);
	if (!parsed.isValid() || !isAllowedUrl(parsed)) {
		return QString();
	}
	QUrl origin;
	origin.setScheme(parsed.scheme().toLower());
	origin.setHost(parsed.host());
	if (parsed.port() != -1) {
		origin.setPort(parsed.port());
	}
	origin.setPath(QStringLiteral("/downloads/i18n"));
	return origin.toString();
}

bool TranslationPackDownloader::isAllowedUrl(const QUrl &url) {
	if (!url.isValid() || url.host().isEmpty() || !url.userInfo().isEmpty() || url.hasFragment()) {
		return false;
	}
	const auto scheme = url.scheme().toLower();
	if (scheme == QStringLiteral("https")) {
		return true;
	}
	return scheme == QStringLiteral("http") && isLoopbackHost(url.host());
}

void TranslationPackDownloader::abortActive() {
	_timeoutTimer->stop();
	if (_reply) {
		auto *active = _reply.data();
		_reply = nullptr;
		active->disconnect(this);
		active->abort();
		active->deleteLater();
	}
	_buffer.clear();
	_limitExceeded = false;
	_stage = Stage::None;
}

void TranslationPackDownloader::cancel() {
	++_generation;
	abortActive();
	_baseCandidates.clear();
	_baseIndex = 0;
	_expectedSize = 0;
	_expectedSha256Hex.clear();
}

void TranslationPackDownloader::ensureLanguageAvailable(AppTranslation::Language language) {
	const auto resolved = language == AppTranslation::Language::System
		? AppTranslation::languageFromId(
			AppTranslation::localeForLanguage(AppTranslation::Language::System).name())
		: language;
	if (AppTranslation::isLanguageAvailableLocally(resolved)) {
		cancel();
		emit languageReady(resolved, false);
		return;
	}

	cancel();
	const quint64 generation = _generation;
	_targetLanguage = resolved;

	const auto primaryBase = normalizeBaseUrl(_serverBaseUrl);
	const auto fallbackBase = QString::fromLatin1(kDefaultI18nBaseUrl);
	// Avoid leaking client IP/locale to cohavora.com when a custom private server is configured.
	if (!primaryBase.isEmpty()) {
		_baseCandidates.push_back(primaryBase);
	} else {
		_baseCandidates.push_back(fallbackBase);
	}
	_baseIndex = 0;
	startBaseAttempt(generation);
}

void TranslationPackDownloader::startBaseAttempt(quint64 generation) {
	if (generation != _generation || _baseIndex >= _baseCandidates.size()) {
		return;
	}
	_redirectCount = 0;
	_expectedSize = 0;
	_expectedSha256Hex.clear();
	const QUrl manifestUrl(_baseCandidates.at(_baseIndex) + QStringLiteral("/manifest.json"));
	issueRequest(manifestUrl, generation, Stage::Manifest);
}

bool TranslationPackDownloader::tryFallbackBase(quint64 generation) {
	if (generation != _generation) {
		return false;
	}
	if (_baseIndex + 1 < _baseCandidates.size()) {
		++_baseIndex;
		startBaseAttempt(generation);
		return true;
	}
	return false;
}

void TranslationPackDownloader::issueRequest(const QUrl &url, quint64 generation, Stage stage) {
	if (generation != _generation) {
		return;
	}
	if (!isAllowedUrl(url)) {
		fail(_targetLanguage, QStringLiteral("Blocked insecure translation download URL"));
		return;
	}
	abortActive();
	_stage = stage;
	_currentRequestUrl = url;
	_limitExceeded = false;
	_buffer.clear();

	QNetworkRequest req(url);
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
	req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Cohavora-Desktop-i18n/1"));
	if (stage == Stage::Manifest) {
		req.setRawHeader("Cache-Control", "no-cache");
	}
	QNetworkReply *reply = _network->get(req);
	_reply = reply;
	const qint64 limit = stage == Stage::Manifest ? kMaxManifestBytes : kMaxCatalogBytes;
	reply->setReadBufferSize(limit + 1);
	connect(reply, &QNetworkReply::readyRead, this, [this, reply, generation, limit] {
		if (generation != _generation || _reply != reply) {
			return;
		}
		const auto chunk = reply->readAll();
		if (_buffer.size() + chunk.size() > limit) {
			_limitExceeded = true;
			reply->abort();
			return;
		}
		_buffer.append(chunk);
	});
	connect(reply, &QNetworkReply::finished, this, [this, reply, generation, stage] {
		handleFinished(reply, generation, stage);
	});
	_timeoutTimer->start(stage == Stage::Manifest ? kManifestTimeoutMs : kCatalogTimeoutMs);
}

void TranslationPackDownloader::handleFinished(QNetworkReply *reply, quint64 generation, Stage stage) {
	if (generation != _generation || _reply != reply) {
		reply->deleteLater();
		return;
	}
	_timeoutTimer->stop();
	const QByteArray payload = _buffer + reply->readAll();
	const bool limitExceeded = _limitExceeded;
	const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const QUrl redirectTarget = reply->attribute(QNetworkRequest::RedirectionTargetAttribute).toUrl();
	const auto netError = reply->error();
	const auto targetLang = _targetLanguage;
	_reply = nullptr;
	_buffer.clear();
	_limitExceeded = false;
	_stage = Stage::None;
	reply->deleteLater();

	if (limitExceeded || payload.size() > (stage == Stage::Manifest ? kMaxManifestBytes : kMaxCatalogBytes)) {
		fail(targetLang, QStringLiteral("Translation payload exceeded size limit"));
		return;
	}

	if (redirectTarget.isValid()) {
		if (_redirectCount >= kMaxRedirects) {
			fail(targetLang, QStringLiteral("Too many redirects while downloading translation"));
			return;
		}
		const QUrl resolved = _currentRequestUrl.resolved(redirectTarget);
		if (!isAllowedUrl(resolved) || !sameOrigin(_currentRequestUrl, resolved)) {
			fail(targetLang, QStringLiteral("Rejected cross-origin or insecure translation redirect"));
			return;
		}
		if (_currentRequestUrl.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) == 0 &&
			resolved.scheme().compare(QStringLiteral("https"), Qt::CaseInsensitive) != 0) {
			fail(targetLang, QStringLiteral("Rejected HTTPS downgrade redirect"));
			return;
		}
		++_redirectCount;
		issueRequest(resolved, generation, stage);
		return;
	}

	if (netError != QNetworkReply::NoError || statusCode != 200) {
		if (stage == Stage::Manifest && statusCode == 404 && tryFallbackBase(generation)) {
			return;
		}
		fail(targetLang, QStringLiteral("Failed to download translation (HTTP %1)").arg(statusCode));
		return;
	}

	if (stage == Stage::Manifest) {
		QJsonParseError parseError{};
		const auto doc = QJsonDocument::fromJson(payload, &parseError);
		if (parseError.error != QJsonParseError::NoError || !doc.isObject()) {
			fail(targetLang, QStringLiteral("Invalid translation manifest JSON"));
			return;
		}
		const auto root = doc.object();
		if (root.value(QStringLiteral("schema")).toInt(-1) != 1) {
			fail(targetLang, QStringLiteral("Unsupported translation manifest schema"));
			return;
		}
		const auto files = root.value(QStringLiteral("files")).toObject();
		const auto langId = AppTranslation::languageId(targetLang);
		const auto entry = files.value(langId).toObject();
		const auto filename = entry.value(QStringLiteral("filename")).toString();
		const auto expectedName = QStringLiteral("cohavora_%1.qm").arg(langId);
		const qint64 size = entry.value(QStringLiteral("size")).toInteger(-1);
		const auto sha256Hex = entry.value(QStringLiteral("sha256")).toString().trimmed().toLower();
		if (filename != expectedName || size <= 0 || size > kMaxCatalogBytes || !isValidSha256Hex(sha256Hex)) {
			fail(targetLang, QStringLiteral("Translation manifest entry is missing or invalid"));
			return;
		}
		_expectedSize = size;
		_expectedSha256Hex = sha256Hex;
		_redirectCount = 0;
		const QUrl catalogUrl(_baseCandidates.at(_baseIndex) + QLatin1Char('/') + expectedName);
		issueRequest(catalogUrl, generation, Stage::Catalog);
		return;
	}

	if (payload.size() != _expectedSize) {
		fail(targetLang, QStringLiteral("Downloaded translation catalog size mismatch"));
		return;
	}
	const auto actualHex = QString::fromLatin1(
		QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex());
	if (actualHex.compare(_expectedSha256Hex, Qt::CaseInsensitive) != 0) {
		fail(targetLang, QStringLiteral("Downloaded translation catalog checksum mismatch"));
		return;
	}
	QPointer<TranslationPackDownloader> self(this);
	QString installError;
	if (!AppTranslation::installExternalCatalogAtomically(targetLang, payload, &installError)) {
		if (!self) return;
		fail(targetLang, installError.isEmpty()
			? QStringLiteral("Failed to install translation catalog")
			: installError);
		return;
	}
	if (!self) return;
	emit languageReady(targetLang, true);
}

void TranslationPackDownloader::fail(AppTranslation::Language language, const QString &reason) {
	emit downloadFailed(language, reason);
}

} // namespace MeetingUI
