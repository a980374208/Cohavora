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

    fun resolveEffectiveLanguage(
        preference: AppLanguage = selectedLanguage,
        systemLocale: Locale = currentSystemLocale()
    ): ResolvedAppLanguage = when (preference) {
        AppLanguage.Chinese -> ResolvedAppLanguage.Chinese
        AppLanguage.English -> ResolvedAppLanguage.English
        AppLanguage.System -> {
            if (systemLocale.language.equals("zh", ignoreCase = true)) {
                ResolvedAppLanguage.Chinese
            } else {
                ResolvedAppLanguage.English
            }
        }
    }

    fun localeFor(
        preference: AppLanguage = selectedLanguage,
        systemLocale: Locale = currentSystemLocale()
    ): Locale = when (resolveEffectiveLanguage(preference, systemLocale)) {
        ResolvedAppLanguage.Chinese -> Locale.SIMPLIFIED_CHINESE
        ResolvedAppLanguage.English -> Locale.US
    }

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
            config.setLayoutDirection(targetLocale)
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
        config.setLayoutDirection(locale)
        val localized = base.createConfigurationContext(config)
        return LocalizedContextWrapper(base, localized)
    }

    fun syncPlatformPerAppLocale(context: Context, preference: AppLanguage) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.TIRAMISU) return
        runCatching {
            val manager = context.getSystemService(LocaleManager::class.java) ?: return
            val targetList = when (preference) {
                AppLanguage.System -> LocaleList.getEmptyLocaleList()
                AppLanguage.Chinese -> LocaleList.forLanguageTags("zh-CN")
                AppLanguage.English -> LocaleList.forLanguageTags("en-US")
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
                if (primary.language.equals("zh", ignoreCase = true)) {
                    AppLanguage.Chinese
                } else {
                    AppLanguage.English
                }
            }
        }.getOrNull()
    }

    fun setLanguageForTest(language: AppLanguage, systemLocale: Locale? = null) {
        selectedLanguage = language
        testSystemLocaleOverride = systemLocale
        invalidateCache()
    }

    fun resetForTest() {
        selectedLanguage = AppLanguage.System
        testSystemLocaleOverride = null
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
