// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import android.app.LocaleManager
import android.content.Context
import android.content.ContextWrapper
import android.content.res.AssetManager
import android.content.res.Configuration
import android.content.res.Resources
import android.os.Build
import android.os.LocaleList
import java.util.Locale

/**
 * Context wrapper that redirects resource and asset lookups to a locale-pinned configuration
 * context while preserving the underlying Activity chain in [getBaseContext].
 */
class LocalizedContextWrapper(
    base: Context,
    private val localized: Context
) : ContextWrapper(base) {
    override fun getResources(): Resources = localized.resources
    override fun getAssets(): AssetManager = localized.assets
}

/**
 * Central locale resolver and resource cache for Android runtime and pure-JVM unit tests.
 */
object AppLocale {
    @Volatile
    private var appContext: Context? = null

    @Volatile
    private var selectedLanguage: AppLanguage = AppLanguage.System

    @Volatile
    private var testSystemLocaleOverride: Locale? = null

    @Volatile
    private var minimalLocalesOverrideForTest: Boolean? = null

    @Volatile
    private var cachedLocale: Locale? = null

    @Volatile
    private var cachedSystemVersion: Int = 0

    @Volatile
    private var cachedResources: Resources? = null

    val isAndroidInitialized: Boolean
        get() = appContext != null

    fun init(applicationContext: Context, initialLanguage: AppLanguage) {
        appContext = applicationContext.applicationContext
        selectedLanguage = initialLanguage
        invalidateCache()
    }

    fun currentSystemLocale(): Locale {
        testSystemLocaleOverride?.let { return it }
        val ctx = appContext
        if (ctx != null) {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                // On API 33+, Resources.getSystem() mirrors per-app locales, so query LocaleManager.systemLocales first.
                val managerLocale = runCatching {
                    val locales = ctx.getSystemService(LocaleManager::class.java)?.systemLocales
                    if (locales != null && !locales.isEmpty) locales[0] else null
                }.getOrNull()
                if (managerLocale != null) {
                    return managerLocale
                }
            }
            val sysLocale = runCatching {
                val locales = Resources.getSystem().configuration.locales
                if (!locales.isEmpty) locales[0] else null
            }.getOrNull()
            if (sysLocale != null) {
                return sysLocale
            }
        }
        return Locale.getDefault()
    }

    fun isMinimalLocalesBuild(): Boolean = minimalLocalesOverrideForTest ?: BuildConfig.MINIMAL_LOCALES

    fun resolveFromLocale(locale: Locale): ResolvedAppLanguage {
        val lang = locale.language.lowercase(Locale.ROOT)
        if (isMinimalLocalesBuild()) {
            return if (lang == "zh") ResolvedAppLanguage.Chinese else ResolvedAppLanguage.English
        }
        val script = locale.script.lowercase(Locale.ROOT)
        val country = locale.country.uppercase(Locale.ROOT)
        return when (lang) {
            "zh" -> if (script == "hant" || country == "TW" || country == "HK" || country == "MO") {
                ResolvedAppLanguage.TraditionalChinese
            } else {
                ResolvedAppLanguage.Chinese
            }
            "ja" -> ResolvedAppLanguage.Japanese
            "de" -> ResolvedAppLanguage.German
            "es" -> ResolvedAppLanguage.Spanish
            "fr" -> ResolvedAppLanguage.French
            "it" -> ResolvedAppLanguage.Italian
            "ko" -> ResolvedAppLanguage.Korean
            "pt" -> ResolvedAppLanguage.PortugueseBrazil
            "ru" -> ResolvedAppLanguage.Russian
            "tr" -> ResolvedAppLanguage.Turkish
            "pl" -> ResolvedAppLanguage.Polish
            "cs" -> ResolvedAppLanguage.Czech
            "ar" -> ResolvedAppLanguage.Arabic
            "vi" -> ResolvedAppLanguage.Vietnamese
            "id", "in" -> ResolvedAppLanguage.Indonesian
            else -> ResolvedAppLanguage.English
        }
    }

    fun resolveEffectiveLanguage(
        preference: AppLanguage = selectedLanguage,
        systemLocale: Locale = currentSystemLocale()
    ): ResolvedAppLanguage = when (AppLanguage.coerceSupported(preference, isMinimalLocalesBuild())) {
        AppLanguage.System -> resolveFromLocale(systemLocale)
        AppLanguage.English -> ResolvedAppLanguage.English
        AppLanguage.Chinese -> ResolvedAppLanguage.Chinese
        AppLanguage.TraditionalChinese -> ResolvedAppLanguage.TraditionalChinese
        AppLanguage.Japanese -> ResolvedAppLanguage.Japanese
        AppLanguage.German -> ResolvedAppLanguage.German
        AppLanguage.Spanish -> ResolvedAppLanguage.Spanish
        AppLanguage.French -> ResolvedAppLanguage.French
        AppLanguage.Italian -> ResolvedAppLanguage.Italian
        AppLanguage.Korean -> ResolvedAppLanguage.Korean
        AppLanguage.PortugueseBrazil -> ResolvedAppLanguage.PortugueseBrazil
        AppLanguage.Russian -> ResolvedAppLanguage.Russian
        AppLanguage.Turkish -> ResolvedAppLanguage.Turkish
        AppLanguage.Polish -> ResolvedAppLanguage.Polish
        AppLanguage.Czech -> ResolvedAppLanguage.Czech
        AppLanguage.Arabic -> ResolvedAppLanguage.Arabic
        AppLanguage.Vietnamese -> ResolvedAppLanguage.Vietnamese
        AppLanguage.Indonesian -> ResolvedAppLanguage.Indonesian
    }

    fun localeFor(
        preference: AppLanguage = selectedLanguage,
        systemLocale: Locale = currentSystemLocale()
    ): Locale = resolveEffectiveLanguage(preference, systemLocale).locale

    fun selectedLanguage(): AppLanguage = selectedLanguage

    fun setSelectedLanguage(language: AppLanguage) {
        if (selectedLanguage != language) {
            selectedLanguage = language
            invalidateCache()
        }
    }

    fun refreshSystemLocale() {
        invalidateCache()
    }

    fun currentResources(): Resources? {
        val ctx = appContext ?: return null
        val targetLocale = localeFor(selectedLanguage, currentSystemLocale())
        val version = cachedSystemVersion
        val current = cachedResources
        if (current != null && cachedLocale == targetLocale) {
            return current
        }
        synchronized(this) {
            val recheck = cachedResources
            if (recheck != null && cachedLocale == targetLocale && cachedSystemVersion == version) {
                return recheck
            }
            val config = Configuration(ctx.resources.configuration)
            config.setLocale(targetLocale)
            config.setLocales(LocaleList(targetLocale))
            // Keep LTR layout chrome across all locales (including Arabic with BiDi text).
            config.setLayoutDirection(Locale.US)
            val res = ctx.createConfigurationContext(config).resources
            cachedLocale = targetLocale
            cachedResources = res
            return res
        }
    }

    fun localizedContext(
        base: Context,
        locale: Locale = localeFor(selectedLanguage, currentSystemLocale())
    ): Context {
        val config = Configuration(base.resources.configuration)
        config.setLocale(locale)
        config.setLocales(LocaleList(locale))
        // Keep LTR layout chrome across all locales (including Arabic with BiDi text).
        config.setLayoutDirection(Locale.US)
        val localized = base.createConfigurationContext(config)
        return LocalizedContextWrapper(base, localized)
    }

    fun syncPlatformPerAppLocale(context: Context, preference: AppLanguage) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return
        runCatching {
            val manager = context.getSystemService(LocaleManager::class.java) ?: return
            val coerced = AppLanguage.coerceSupported(preference, isMinimalLocalesBuild())
            val targetList = if (coerced == AppLanguage.System) {
                LocaleList.getEmptyLocaleList()
            } else {
                val resolved = resolveEffectiveLanguage(coerced)
                LocaleList.forLanguageTags(resolved.androidPerAppTag)
            }
            if (manager.applicationLocales != targetList) {
                manager.applicationLocales = targetList
            }
        }
    }

    fun readPlatformPerAppLocale(context: Context): AppLanguage? {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return null
        return runCatching {
            val manager = context.getSystemService(LocaleManager::class.java) ?: return null
            val locales = manager.applicationLocales
            if (locales.isEmpty) {
                AppLanguage.System
            } else {
                val primary = locales[0]
                val parsed = AppLanguage.fromId(primary.toLanguageTag())
                if (parsed == AppLanguage.System) {
                    null
                } else {
                    parsed.takeIf { AppLanguage.isSupportedInBuild(it, isMinimalLocalesBuild()) }
                }
            }
        }.getOrNull()
    }

    fun setLanguageForTest(language: AppLanguage, systemLocale: Locale? = null) {
        selectedLanguage = language
        testSystemLocaleOverride = systemLocale
        invalidateCache()
    }

    fun setMinimalLocalesForTest(enabled: Boolean?) {
        minimalLocalesOverrideForTest = enabled
        invalidateCache()
    }

    fun resetForTest() {
        selectedLanguage = AppLanguage.System
        testSystemLocaleOverride = null
        minimalLocalesOverrideForTest = null
        invalidateCache()
    }

    inline fun <T> withLanguageForTest(
        language: AppLanguage,
        systemLocale: Locale? = null,
        block: () -> T
    ): T {
        val prevLang = selectedLanguage()
        val prevOverride = currentTestSystemLocaleOverride()
        return try {
            setLanguageForTest(language, systemLocale)
            block()
        } finally {
            setLanguageForTest(prevLang, prevOverride)
        }
    }

    @PublishedApi
    internal fun currentTestSystemLocaleOverride(): Locale? = testSystemLocaleOverride

    private fun invalidateCache() {
        synchronized(this) {
            cachedSystemVersion++
            cachedLocale = null
            cachedResources = null
        }
    }
}
