// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import java.io.File
import java.util.Locale
import javax.xml.parsers.DocumentBuilderFactory
import org.w3c.dom.Element

/**
 * Dual-mode string descriptor holding both the Android generated resource ID (for runtime
 * [android.content.res.Resources] resolution) and the resource key (for pure-JVM unit tests).
 */
class AppStringRef(
    val resId: Int,
    val key: String
)

/**
 * Resolves localized strings across both Android runtime and pure-JVM unit tests.
 */
object AppStrings {
    fun get(ref: AppStringRef): String {
        if (AppLocale.isAndroidInitialized && ref.resId != 0) {
            AppLocale.currentResources()?.let { res ->
                return res.getString(ref.resId)
            }
        }
        return JvmTestStringCatalog.get(ref.key, AppLocale.resolveEffectiveLanguage())
    }

    fun get(ref: AppStringRef, vararg args: Any): String {
        if (args.isEmpty()) {
            return get(ref)
        }
        if (AppLocale.isAndroidInitialized && ref.resId != 0) {
            AppLocale.currentResources()?.let { res ->
                return res.getString(ref.resId, *args)
            }
        }
        val lang = AppLocale.resolveEffectiveLanguage()
        val template = JvmTestStringCatalog.get(ref.key, lang)
        return String.format(lang.locale, template, *args)
    }
}

/**
 * Pure-JVM fallback catalog reading module `src/main/res/values[-qual]/strings.xml` when running
 * unit tests outside an Android runtime (where library R stubs equal 0).
 */
internal object JvmTestStringCatalog {
    @Volatile
    private var cached: Map<ResolvedAppLanguage, Map<String, String>>? = null

    fun get(key: String, language: ResolvedAppLanguage): String {
        val all = catalog()
        val value = all[language]?.get(key) ?: all[ResolvedAppLanguage.English]?.get(key)
        return value ?: error("Missing i18n string resource for key '$key' ($language)")
    }

    private fun catalog(): Map<ResolvedAppLanguage, Map<String, String>> {
        cached?.let { return it }
        synchronized(this) {
            cached?.let { return it }
            val androidRoot = locateAndroidRoot()
            val byLang = hashMapOf<ResolvedAppLanguage, HashMap<String, String>>()
            val factory = DocumentBuilderFactory.newInstance()
            val dirs = androidRoot.listFiles()?.filter { it.isDirectory }.orEmpty()
            for (lang in ResolvedAppLanguage.entries) {
                val map = hashMapOf<String, String>()
                dirs.forEach { modDir ->
                    loadStringsXml(factory, File(modDir, "src/main/res/${lang.androidValuesDir}/strings.xml"), map)
                }
                byLang[lang] = map
            }
            cached = byLang
            return byLang
        }
    }

    private fun locateAndroidRoot(): File {
        System.getProperty("cohavora.i18n.androidRoot")?.takeIf { it.isNotBlank() }?.let { path ->
            val dir = File(path)
            if (File(dir, "core-model/src/main/res").isDirectory) {
                return dir
            }
        }
        var cur: File? = File(System.getProperty("user.dir") ?: ".").canonicalFile
        while (cur != null) {
            if (File(cur, "core-model/src/main/res").isDirectory) {
                return cur
            }
            val sub = File(cur, "android")
            if (File(sub, "core-model/src/main/res").isDirectory) {
                return sub
            }
            cur = cur.parentFile
        }
        error("Unable to locate android/ root directory for JvmTestStringCatalog")
    }

    private fun loadStringsXml(
        factory: DocumentBuilderFactory,
        file: File,
        target: MutableMap<String, String>
    ) {
        if (!file.isFile) return
        val doc = factory.newDocumentBuilder().parse(file)
        val nodes = doc.documentElement.getElementsByTagName("string")
        for (i in 0 until nodes.length) {
            val el = nodes.item(i) as? Element ?: continue
            val name = el.getAttribute("name").trim()
            if (name.isNotEmpty()) {
                target[name] = unescapeAndroidXmlString(el.textContent ?: "")
            }
        }
    }

    internal fun unescapeAndroidXmlString(raw: String): String {
        val trimmed = raw.trim()
        val unwrapped = if (trimmed.length >= 2 && trimmed.startsWith("\"") && trimmed.endsWith("\"")) {
            trimmed.substring(1, trimmed.length - 1)
        } else {
            foldWhitespace(trimmed)
        }
        val sb = StringBuilder(unwrapped.length)
        var i = 0
        while (i < unwrapped.length) {
            val c = unwrapped[i]
            if (c == '\\' && i + 1 < unwrapped.length) {
                when (val next = unwrapped[i + 1]) {
                    'n' -> sb.append('\n')
                    't' -> sb.append('\t')
                    '\'', '"', '\\' -> sb.append(next)
                    else -> sb.append(next)
                }
                i += 2
            } else {
                sb.append(c)
                i++
            }
        }
        return sb.toString()
    }

    private fun foldWhitespace(text: String): String {
        val sb = StringBuilder(text.length)
        var inSpace = false
        var i = 0
        while (i < text.length) {
            val c = text[i]
            if (c == '\\' && i + 1 < text.length) {
                sb.append(c).append(text[i + 1])
                inSpace = false
                i += 2
            } else if (c.isWhitespace()) {
                if (!inSpace) {
                    sb.append(' ')
                    inSpace = true
                }
                i++
            } else {
                sb.append(c)
                inSpace = false
                i++
            }
        }
        return sb.toString()
    }
}
