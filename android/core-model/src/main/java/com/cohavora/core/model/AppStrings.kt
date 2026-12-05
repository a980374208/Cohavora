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
        val locale = if (lang == ResolvedAppLanguage.Chinese) Locale.SIMPLIFIED_CHINESE else Locale.US
        val template = JvmTestStringCatalog.get(ref.key, lang)
        return String.format(locale, template, *args)
    }
}

/**
 * Pure-JVM fallback catalog reading module `src/main/res/values[-zh]/strings.xml` when running
 * unit tests outside an Android runtime (where library R stubs equal 0).
 */
internal object JvmTestStringCatalog {
    private data class CatalogPair(
        val en: Map<String, String>,
        val zh: Map<String, String>
    )

    @Volatile
    private var cached: CatalogPair? = null

    fun get(key: String, language: ResolvedAppLanguage): String {
        val pair = catalog()
        val value = when (language) {
            ResolvedAppLanguage.Chinese -> pair.zh[key] ?: pair.en[key]
            ResolvedAppLanguage.English -> pair.en[key]
        }
        return value ?: error("Missing i18n string resource for key '$key' ($language)")
    }

    private fun catalog(): CatalogPair {
        cached?.let { return it }
        synchronized(this) {
            cached?.let { return it }
            val androidRoot = locateAndroidRoot()
            val enMap = hashMapOf<String, String>()
            val zhMap = hashMapOf<String, String>()
            val factory = DocumentBuilderFactory.newInstance()
            androidRoot.listFiles()?.filter { it.isDirectory }?.forEach { modDir ->
                loadStringsXml(factory, File(modDir, "src/main/res/values/strings.xml"), enMap)
                loadStringsXml(factory, File(modDir, "src/main/res/values-zh/strings.xml"), zhMap)
            }
            val pair = CatalogPair(enMap, zhMap)
            cached = pair
            return pair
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
