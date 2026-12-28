// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import java.util.Locale

/**
 * User-selected UI language preference, aligned with desktop `MeetingUI::AppTranslation::Language`
 * and `build/i18n/locales.json`.
 */
enum class AppLanguage(
    val id: String,
    val nativeEndonym: String,
    val bcp47Tag: String,
    val englishName: String,
    val androidValuesDir: String
) {
    System("system", "Follow system", "", "System", ""),
    English("en_US", "English", "en-US", "English", "values"),
    Chinese("zh_CN", "简体中文", "zh-CN", "Simplified Chinese", "values-zh"),
    TraditionalChinese("zh_TW", "繁體中文", "zh-TW", "Traditional Chinese", "values-zh-rTW"),
    Japanese("ja_JP", "日本語", "ja-JP", "Japanese", "values-ja"),
    German("de_DE", "Deutsch", "de-DE", "German", "values-de"),
    Spanish("es_ES", "Español", "es-ES", "Spanish", "values-es"),
    French("fr_FR", "Français", "fr-FR", "French", "values-fr"),
    Italian("it_IT", "Italiano", "it-IT", "Italian", "values-it"),
    Korean("ko_KR", "한국어", "ko-KR", "Korean", "values-ko"),
    PortugueseBrazil("pt_BR", "Português (Brasil)", "pt-BR", "Portuguese (Brazil)", "values-pt"),
    Russian("ru_RU", "Русский", "ru-RU", "Russian", "values-ru"),
    Turkish("tr_TR", "Türkçe", "tr-TR", "Turkish", "values-tr"),
    Polish("pl_PL", "Polski", "pl-PL", "Polish", "values-pl"),
    Czech("cs_CZ", "Čeština", "cs-CZ", "Czech", "values-cs"),
    Arabic("ar_SA", "العربية", "ar-SA", "Arabic", "values-ar"),
    Vietnamese("vi_VN", "Tiếng Việt", "vi-VN", "Vietnamese", "values-vi"),
    Indonesian("id_ID", "Bahasa Indonesia", "id-ID", "Indonesian", "values-in");

    val displayNameRef: AppStringRef
        get() = when (this) {
            System -> S.model_lang_follow_system
            Chinese -> S.model_lang_zh_cn
            English -> S.model_lang_en_us
            else -> S.model_lang_en_us
        }

    val displayName: String
        get() = if (this == System) AppStrings.get(S.model_lang_follow_system) else nativeEndonym

    companion object {
        val minimalEntries: List<AppLanguage> = listOf(System, English, Chinese)

        fun availableEntries(minimalOnly: Boolean = BuildConfig.MINIMAL_LOCALES): List<AppLanguage> =
            if (minimalOnly) minimalEntries else entries

        fun isSupportedInBuild(
            language: AppLanguage,
            minimalOnly: Boolean = BuildConfig.MINIMAL_LOCALES
        ): Boolean = !minimalOnly || language in minimalEntries

        fun coerceSupported(
            language: AppLanguage,
            minimalOnly: Boolean = BuildConfig.MINIMAL_LOCALES
        ): AppLanguage = if (isSupportedInBuild(language, minimalOnly)) language else System

        fun fromId(id: String?): AppLanguage {
            val norm = id?.trim()?.lowercase(Locale.ROOT)?.replace('-', '_') ?: return System
            if (norm.isEmpty() || norm == "system" || norm == "auto" || norm == "follow_system") return System
            if (norm == "zh_tw" || norm == "zh_hant" || norm == "zh_hk" || norm == "zh_mo" || norm.startsWith("zh_hant_")) {
                return TraditionalChinese
            }
            if (norm == "zh" || norm.startsWith("zh_")) return Chinese
            if (norm == "en" || norm.startsWith("en_")) return English
            if (norm == "ja" || norm.startsWith("ja_")) return Japanese
            if (norm == "de" || norm.startsWith("de_")) return German
            if (norm == "es" || norm.startsWith("es_")) return Spanish
            if (norm == "fr" || norm.startsWith("fr_")) return French
            if (norm == "it" || norm.startsWith("it_")) return Italian
            if (norm == "ko" || norm.startsWith("ko_")) return Korean
            if (norm == "pt" || norm.startsWith("pt_")) return PortugueseBrazil
            if (norm == "ru" || norm.startsWith("ru_")) return Russian
            if (norm == "tr" || norm.startsWith("tr_")) return Turkish
            if (norm == "pl" || norm.startsWith("pl_")) return Polish
            if (norm == "cs" || norm.startsWith("cs_")) return Czech
            if (norm == "ar" || norm.startsWith("ar_")) return Arabic
            if (norm == "vi" || norm.startsWith("vi_")) return Vietnamese
            if (norm == "id" || norm.startsWith("id_") || norm == "in" || norm.startsWith("in_")) return Indonesian
            return System
        }
    }
}

/**
 * Concrete UI language after resolving [AppLanguage.System] against the host locale.
 */
enum class ResolvedAppLanguage(
    val canonicalId: String,
    val bcp47Tag: String,
    val androidPerAppTag: String,
    val nativeEndonym: String,
    val englishName: String,
    val androidValuesDir: String,
    val locale: Locale
) {
    English("en_US", "en-US", "en-US", "English", "English", "values", Locale.US),
    Chinese("zh_CN", "zh-CN", "zh-CN", "简体中文", "Simplified Chinese", "values-zh", Locale.SIMPLIFIED_CHINESE),
    TraditionalChinese("zh_TW", "zh-TW", "zh-TW", "繁體中文", "Traditional Chinese", "values-zh-rTW", Locale.TRADITIONAL_CHINESE),
    Japanese("ja_JP", "ja-JP", "ja", "日本語", "Japanese", "values-ja", Locale.JAPAN),
    German("de_DE", "de-DE", "de", "Deutsch", "German", "values-de", Locale.GERMANY),
    Spanish("es_ES", "es-ES", "es", "Español", "Spanish", "values-es", Locale.forLanguageTag("es-ES")),
    French("fr_FR", "fr-FR", "fr", "Français", "French", "values-fr", Locale.FRANCE),
    Italian("it_IT", "it-IT", "it", "Italiano", "Italian", "values-it", Locale.ITALY),
    Korean("ko_KR", "ko-KR", "ko", "한국어", "Korean", "values-ko", Locale.KOREA),
    PortugueseBrazil("pt_BR", "pt-BR", "pt-BR", "Português (Brasil)", "Portuguese (Brazil)", "values-pt", Locale.forLanguageTag("pt-BR")),
    Russian("ru_RU", "ru-RU", "ru", "Русский", "Russian", "values-ru", Locale.forLanguageTag("ru-RU")),
    Turkish("tr_TR", "tr-TR", "tr", "Türkçe", "Turkish", "values-tr", Locale.forLanguageTag("tr-TR")),
    Polish("pl_PL", "pl-PL", "pl", "Polski", "Polish", "values-pl", Locale.forLanguageTag("pl-PL")),
    Czech("cs_CZ", "cs-CZ", "cs", "Čeština", "Czech", "values-cs", Locale.forLanguageTag("cs-CZ")),
    Arabic("ar_SA", "ar-SA", "ar", "العربية", "Arabic", "values-ar", Locale.forLanguageTag("ar-SA")),
    Vietnamese("vi_VN", "vi-VN", "vi", "Tiếng Việt", "Vietnamese", "values-vi", Locale.forLanguageTag("vi-VN")),
    Indonesian("id_ID", "id-ID", "id", "Bahasa Indonesia", "Indonesian", "values-in", Locale.forLanguageTag("id-ID"));
}
