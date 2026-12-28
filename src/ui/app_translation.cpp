// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#include "src/ui/app_translation.h"

#include <QtCore/QCoreApplication>
#include <QtCore/QDir>
#include <QtCore/QLibraryInfo>
#include <QtCore/QList>
#include <QtCore/QPointer>
#include <QtCore/QSaveFile>
#include <QtCore/QSettings>
#include <QtCore/QStandardPaths>
#include <QtCore/QTranslator>
#include <QtCore/QVariant>

#include <cstring>

namespace MeetingUI::AppTranslation {
namespace {
constexpr auto kLanguageSetting = "ui/language";
constexpr int kMaxExternalQmBytes = 4 * 1024 * 1024;
constexpr unsigned char kQtQmMagic[16] = {
	0x3C, 0xB8, 0x64, 0x18, 0xCA, 0xEF, 0x9C, 0x95,
	0xCD, 0x21, 0x1C, 0xBF, 0x60, 0xA1, 0xBD, 0xDD
};

struct TranslatorRegistry {
	QList<QPointer<QTranslator>> translators;
	QString translationDirectory;
	QLocale activeLocale;
	bool installed = false;
};

TranslatorRegistry &registry() {
	static TranslatorRegistry state;
	return state;
}

void applyLocale(QCoreApplication &application, const QLocale &locale,
	const QString &translationDirectory) {
	auto &state = registry();
	for (const auto &translator : state.translators) {
		if (translator) {
			application.removeTranslator(translator);
			delete translator;
		}
	}
	state.translators.clear();

	QLocale::setDefault(locale);
	state.activeLocale = locale;
	QStringList searchDirs;
	if (translationDirectory.isEmpty()) {
		searchDirs.push_back(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations")));
		searchDirs.push_back(QStringLiteral(":/meeting-ui/translations"));
		const auto localDataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
		if (!localDataDir.isEmpty()) {
			searchDirs.push_back(QDir(localDataDir).filePath(QStringLiteral("translations")));
		}
	} else {
		searchDirs.push_back(translationDirectory);
		searchDirs.push_back(QStringLiteral(":/meeting-ui/translations"));
	}
	const auto load = [&](const QStringList &names, const QStringList &directories) {
		auto *translator = new QTranslator(&application);
		for (const auto &path : directories) {
			for (const auto &name : names) {
				if (translator->load(locale, name, QStringLiteral("_"), path)) {
					application.installTranslator(translator);
					state.translators.push_back(translator);
					return true;
				}
			}
		}
		delete translator; // Missing catalogs fall back to source text.
		return false;
	};
	QStringList qtSearchDirs = searchDirs;
	qtSearchDirs.push_back(QLibraryInfo::location(QLibraryInfo::TranslationsPath));
	load({ QStringLiteral("qt"), QStringLiteral("qtbase") }, qtSearchDirs);
	load({ QStringLiteral("cohavora") }, searchDirs);
	state.installed = true;
	application.setProperty("meetingUiTranslationInstalled", true);
}
Language languageFromLocaleTag(const QString &raw) {
	QString norm = raw.trimmed().toLower();
	norm.replace(QLatin1Char('-'), QLatin1Char('_'));
	if (norm.isEmpty() || norm == QStringLiteral("system") || norm == QStringLiteral("auto") ||
		norm == QStringLiteral("follow_system")) {
		return Language::System;
	}
	if (norm == QStringLiteral("zh_tw") || norm == QStringLiteral("zh_hant") ||
		norm == QStringLiteral("zh_hk") || norm == QStringLiteral("zh_mo") ||
		norm.startsWith(QStringLiteral("zh_hant_"))) {
		return Language::TraditionalChinese;
	}
	if (norm == QStringLiteral("zh") || norm.startsWith(QStringLiteral("zh_"))) {
		return Language::Chinese;
	}
	if (norm == QStringLiteral("en") || norm.startsWith(QStringLiteral("en_"))) {
		return Language::English;
	}
	if (norm == QStringLiteral("ja") || norm.startsWith(QStringLiteral("ja_"))) return Language::Japanese;
	if (norm == QStringLiteral("de") || norm.startsWith(QStringLiteral("de_"))) return Language::German;
	if (norm == QStringLiteral("es") || norm.startsWith(QStringLiteral("es_"))) return Language::Spanish;
	if (norm == QStringLiteral("fr") || norm.startsWith(QStringLiteral("fr_"))) return Language::French;
	if (norm == QStringLiteral("it") || norm.startsWith(QStringLiteral("it_"))) return Language::Italian;
	if (norm == QStringLiteral("ko") || norm.startsWith(QStringLiteral("ko_"))) return Language::Korean;
	if (norm == QStringLiteral("pt") || norm.startsWith(QStringLiteral("pt_"))) return Language::PortugueseBrazil;
	if (norm == QStringLiteral("ru") || norm.startsWith(QStringLiteral("ru_"))) return Language::Russian;
	if (norm == QStringLiteral("tr") || norm.startsWith(QStringLiteral("tr_"))) return Language::Turkish;
	if (norm == QStringLiteral("pl") || norm.startsWith(QStringLiteral("pl_"))) return Language::Polish;
	if (norm == QStringLiteral("cs") || norm.startsWith(QStringLiteral("cs_"))) return Language::Czech;
	if (norm == QStringLiteral("ar") || norm.startsWith(QStringLiteral("ar_"))) return Language::Arabic;
	if (norm == QStringLiteral("vi") || norm.startsWith(QStringLiteral("vi_"))) return Language::Vietnamese;
	if (norm == QStringLiteral("id") || norm.startsWith(QStringLiteral("id_")) ||
		norm == QStringLiteral("in") || norm.startsWith(QStringLiteral("in_"))) {
		return Language::Indonesian;
	}
	return Language::System;
}

Language languageFromQLocale(const QLocale &locale) {
	switch (locale.language()) {
	case QLocale::Chinese: {
#if QT_VERSION >= QT_VERSION_CHECK(6, 2, 0)
		const auto region = locale.territory();
#else
		const auto region = locale.country();
#endif
		if (locale.script() == QLocale::TraditionalHanScript ||
			region == QLocale::Taiwan ||
			region == QLocale::HongKong ||
			region == QLocale::Macau) {
			return Language::TraditionalChinese;
		}
		return Language::Chinese;
	}
	case QLocale::Japanese: return Language::Japanese;
	case QLocale::German: return Language::German;
	case QLocale::Spanish: return Language::Spanish;
	case QLocale::French: return Language::French;
	case QLocale::Italian: return Language::Italian;
	case QLocale::Korean: return Language::Korean;
	case QLocale::Portuguese: return Language::PortugueseBrazil;
	case QLocale::Russian: return Language::Russian;
	case QLocale::Turkish: return Language::Turkish;
	case QLocale::Polish: return Language::Polish;
	case QLocale::Czech: return Language::Czech;
	case QLocale::Arabic: return Language::Arabic;
	case QLocale::Vietnamese: return Language::Vietnamese;
	case QLocale::Indonesian: return Language::Indonesian;
	default: return Language::English;
	}
}

QLocale qLocaleForConcrete(Language language) {
	switch (language) {
	case Language::Chinese: return QLocale(QStringLiteral("zh_CN"));
	case Language::TraditionalChinese: return QLocale(QStringLiteral("zh_TW"));
	case Language::Japanese: return QLocale(QStringLiteral("ja_JP"));
	case Language::German: return QLocale(QStringLiteral("de_DE"));
	case Language::Spanish: return QLocale(QStringLiteral("es_ES"));
	case Language::French: return QLocale(QStringLiteral("fr_FR"));
	case Language::Italian: return QLocale(QStringLiteral("it_IT"));
	case Language::Korean: return QLocale(QStringLiteral("ko_KR"));
	case Language::PortugueseBrazil: return QLocale(QStringLiteral("pt_BR"));
	case Language::Russian: return QLocale(QStringLiteral("ru_RU"));
	case Language::Turkish: return QLocale(QStringLiteral("tr_TR"));
	case Language::Polish: return QLocale(QStringLiteral("pl_PL"));
	case Language::Czech: return QLocale(QStringLiteral("cs_CZ"));
	case Language::Arabic: return QLocale(QStringLiteral("ar_SA"));
	case Language::Vietnamese: return QLocale(QStringLiteral("vi_VN"));
	case Language::Indonesian: return QLocale(QStringLiteral("id_ID"));
	case Language::English:
	case Language::System:
	default:
		return QLocale(QStringLiteral("en_US"));
	}
}

} // namespace

const std::vector<LanguageOption> &supportedLanguages() {
	static const std::vector<LanguageOption> kOptions{
		{ Language::English, "en_US", "English" },
		{ Language::Chinese, "zh_CN", "简体中文" },
		{ Language::TraditionalChinese, "zh_TW", "繁體中文" },
		{ Language::Japanese, "ja_JP", "日本語" },
		{ Language::German, "de_DE", "Deutsch" },
		{ Language::Spanish, "es_ES", "Español" },
		{ Language::French, "fr_FR", "Français" },
		{ Language::Italian, "it_IT", "Italiano" },
		{ Language::Korean, "ko_KR", "한국어" },
		{ Language::PortugueseBrazil, "pt_BR", "Português (Brasil)" },
		{ Language::Russian, "ru_RU", "Русский" },
		{ Language::Turkish, "tr_TR", "Türkçe" },
		{ Language::Polish, "pl_PL", "Polski" },
		{ Language::Czech, "cs_CZ", "Čeština" },
		{ Language::Arabic, "ar_SA", "العربية" },
		{ Language::Vietnamese, "vi_VN", "Tiếng Việt" },
		{ Language::Indonesian, "id_ID", "Bahasa Indonesia" },
	};
	return kOptions;
}

QString languageId(Language language) {
	if (language == Language::System) {
		return QStringLiteral("system");
	}
	for (const auto &opt : supportedLanguages()) {
		if (opt.language == language) {
			return QString::fromLatin1(opt.id);
		}
	}
	return QStringLiteral("system");
}

Language languageFromId(const QString &id) {
	return languageFromLocaleTag(id);
}

Language selectedLanguage() {
	return languageFromId(QSettings().value(QString::fromLatin1(kLanguageSetting)).toString());
}

Language effectiveLanguage(const QLocale &systemLocale) {
	const auto &state = registry();
	if (state.installed) {
		return languageFromQLocale(state.activeLocale);
	}
	return languageFromQLocale(localeForLanguage(selectedLanguage(), systemLocale));
}

void setLanguage(Language language) {
	QSettings().setValue(QString::fromLatin1(kLanguageSetting), languageId(language));
	if (auto *app = QCoreApplication::instance(); app && registry().installed) {
		applyLanguage(*app, language);
	}
}

void applyLanguage(QCoreApplication &application, Language language) {
	applyLocale(application, localeForLanguage(language), registry().translationDirectory);
}

QLocale localeForLanguage(Language language, const QLocale &systemLocale) {
	if (language == Language::System) {
		// Prefer the OS display language over its regional formatting locale.
		const auto uiLanguages = systemLocale.uiLanguages();
		if (!uiLanguages.isEmpty()) {
			const auto resolved = languageFromLocaleTag(uiLanguages.front());
			language = resolved == Language::System ? languageFromQLocale(QLocale(uiLanguages.front())) : resolved;
		} else {
			language = languageFromQLocale(systemLocale);
		}
	}
	return qLocaleForConcrete(language);
}

QLocale startupLocale(const QStringList &arguments, const QLocale &systemLocale) {
	const auto overrideLocale = [&](const QString &id) {
		const auto parsed = languageFromLocaleTag(id);
		if (parsed == Language::System) {
			return localeForLanguage(Language::System, systemLocale);
		}
		return qLocaleForConcrete(parsed);
	};
	for (int i = 1; i < arguments.size(); ++i) {
		const auto &argument = arguments.at(i);
		if (argument.startsWith(QStringLiteral("--language="))) {
			return overrideLocale(argument.mid(11));
		}
		if (argument == QStringLiteral("--language") && i + 1 < arguments.size()) {
			return overrideLocale(arguments.at(i + 1));
		}
	}
	return localeForLanguage(selectedLanguage(), systemLocale);
}

void install(QCoreApplication &application, const QLocale &locale,
	const QString &translationDirectory) {
	auto &state = registry();
	if (state.installed && application.property("meetingUiTranslationInstalled").toBool()) return;
	state.translationDirectory = translationDirectory;
	applyLocale(application, locale, translationDirectory);
}

QString userTranslationsDirectory() {
	const auto localDataDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
	if (localDataDir.isEmpty()) {
		return QString();
	}
	return QDir(localDataDir).filePath(QStringLiteral("translations"));
}

bool isLanguageAvailableLocally(Language language) {
	const auto resolved = language == Language::System
		? languageFromQLocale(localeForLanguage(Language::System))
		: language;
	if (resolved == Language::English) {
		return true;
	}
	const auto locale = qLocaleForConcrete(resolved);
	const auto &state = registry();
	QStringList searchDirs;
	if (state.translationDirectory.isEmpty()) {
		searchDirs.push_back(QDir(QCoreApplication::applicationDirPath()).filePath(QStringLiteral("translations")));
		searchDirs.push_back(QStringLiteral(":/meeting-ui/translations"));
		const auto userDir = userTranslationsDirectory();
		if (!userDir.isEmpty()) {
			searchDirs.push_back(userDir);
		}
	} else {
		searchDirs.push_back(state.translationDirectory);
		searchDirs.push_back(QStringLiteral(":/meeting-ui/translations"));
	}
	QTranslator probe;
	for (const auto &dir : searchDirs) {
		if (probe.load(locale, QStringLiteral("cohavora"), QStringLiteral("_"), dir)) {
			return true;
		}
	}
	return false;
}

bool installExternalCatalogAtomically(Language language, const QByteArray &qmBytes,
	QString *errorOut) {
	auto fail = [errorOut](const QString &msg) {
		if (errorOut) *errorOut = msg;
		return false;
	};
	if (language == Language::System || language == Language::English) {
		return fail(QStringLiteral("Unsupported target language for external catalog"));
	}
	if (qmBytes.size() < static_cast<qsizetype>(sizeof(kQtQmMagic)) ||
		qmBytes.size() > kMaxExternalQmBytes) {
		return fail(QStringLiteral("Translation catalog size is invalid"));
	}
	if (std::memcmp(qmBytes.constData(), kQtQmMagic, sizeof(kQtQmMagic)) != 0) {
		return fail(QStringLiteral("Translation catalog header is invalid"));
	}
	QTranslator validator;
	if (!validator.load(reinterpret_cast<const uchar *>(qmBytes.constData()), qmBytes.size())) {
		return fail(QStringLiteral("Translation catalog failed Qt validation"));
	}
	auto &state = registry();
	if (!state.translationDirectory.isEmpty()) {
		return fail(QStringLiteral("External catalog installation is disabled for custom translation directories"));
	}
	const auto userDirPath = userTranslationsDirectory();
	if (userDirPath.isEmpty()) {
		return fail(QStringLiteral("User translations directory is unavailable"));
	}
	QDir userDir(userDirPath);
	if (!userDir.exists() && !userDir.mkpath(QStringLiteral("."))) {
		return fail(QStringLiteral("Failed to create user translations directory"));
	}
	const auto targetFileName = QStringLiteral("cohavora_%1.qm").arg(languageId(language));
	QSaveFile out(userDir.filePath(targetFileName));
	if (!out.open(QIODevice::WriteOnly)) {
		return fail(QStringLiteral("Failed to open translation catalog for writing"));
	}
	if (out.write(qmBytes) != qmBytes.size() || !out.commit()) {
		out.cancelWriting();
		return fail(QStringLiteral("Failed to commit translation catalog"));
	}
	if (auto *app = QCoreApplication::instance(); app && state.installed) {
		const auto targetLocale = qLocaleForConcrete(language);
		if (state.activeLocale.name() == targetLocale.name()) {
			applyLocale(*app, targetLocale, state.translationDirectory);
		}
	}
	return true;
}

} // namespace MeetingUI::AppTranslation
