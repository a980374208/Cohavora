// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <QtCore/QLocale>
#include <QtCore/QStringList>

class QCoreApplication;

namespace MeetingUI::AppTranslation {

enum class Language { System, Chinese, English };

QString languageId(Language language);
Language languageFromId(const QString &id);
Language selectedLanguage();
// Returns the resolved concrete UI language (Language::Chinese or Language::English),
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

} // namespace MeetingUI::AppTranslation
