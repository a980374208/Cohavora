// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QLocale>
#include <QtCore/QStringList>
#include <vector>

class QCoreApplication;

namespace MeetingUI::AppTranslation {

enum class Language {
	System,
	Chinese,
	English,
	TraditionalChinese,
	Japanese,
	German,
	Spanish,
	French,
	Italian,
	Korean,
	PortugueseBrazil,
	Russian,
	Turkish,
	Polish,
	Czech,
	Arabic,
	Vietnamese,
	Indonesian,
};

struct LanguageOption {
	Language language;
	const char *id;
	const char *nativeName;
};

const std::vector<LanguageOption> &supportedLanguages();
QString languageId(Language language);
Language languageFromId(const QString &id);
Language selectedLanguage();
// Returns the resolved concrete UI language (never Language::System),
// respecting active installed translators (including --language CLI override) and Language::System.
Language effectiveLanguage(const QLocale &systemLocale = QLocale::system());
// Save the preference and immediately switch the active translators when installed.
void setLanguage(Language language);
void applyLanguage(QCoreApplication &application, Language language);
QLocale localeForLanguage(Language language, const QLocale &systemLocale = QLocale::system());
// --language overrides the saved preference for this launch only.
QLocale startupLocale(const QStringList &arguments, const QLocale &systemLocale = QLocale::system());
void install(QCoreApplication &application, const QLocale &locale,
	const QString &translationDirectory = QString());
QString userTranslationsDirectory();
bool isLanguageAvailableLocally(Language language);
bool installExternalCatalogAtomically(Language language, const QByteArray &qmBytes,
	QString *errorOut = nullptr);

} // namespace MeetingUI::AppTranslation
