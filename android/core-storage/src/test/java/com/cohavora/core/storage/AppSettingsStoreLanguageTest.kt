// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.SharedPreferences
import com.cohavora.core.model.AppLanguage
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class AppSettingsStoreLanguageTest {

    private class MemoryPrefs(
        initial: Map<String, Any?> = emptyMap()
    ) : SharedPreferences {
        val values = initial.toMutableMap()

        override fun getAll(): MutableMap<String, *> = values.toMutableMap()
        override fun getString(key: String?, defValue: String?): String? =
            (values[key] as? String) ?: defValue
        override fun getStringSet(key: String?, defValues: MutableSet<String>?): MutableSet<String>? = defValues
        override fun getInt(key: String?, defValue: Int): Int = (values[key] as? Int) ?: defValue
        override fun getLong(key: String?, defValue: Long): Long = (values[key] as? Long) ?: defValue
        override fun getFloat(key: String?, defValue: Float): Float = (values[key] as? Float) ?: defValue
        override fun getBoolean(key: String?, defValue: Boolean): Boolean = (values[key] as? Boolean) ?: defValue
        override fun contains(key: String?): Boolean = values.containsKey(key)
        override fun edit(): SharedPreferences.Editor = EditorImpl()
        override fun registerOnSharedPreferenceChangeListener(listener: SharedPreferences.OnSharedPreferenceChangeListener?) {}
        override fun unregisterOnSharedPreferenceChangeListener(listener: SharedPreferences.OnSharedPreferenceChangeListener?) {}

        private inner class EditorImpl : SharedPreferences.Editor {
            private val staged = mutableMapOf<String, Any?>()
            private val removed = mutableSetOf<String>()
            private var clearAll = false

            override fun putString(key: String?, value: String?) = apply { if (key != null) staged[key] = value }
            override fun putStringSet(key: String?, values: MutableSet<String>?) = apply { }
            override fun putInt(key: String?, value: Int) = apply { if (key != null) staged[key] = value }
            override fun putLong(key: String?, value: Long) = apply { if (key != null) staged[key] = value }
            override fun putFloat(key: String?, value: Float) = apply { if (key != null) staged[key] = value }
            override fun putBoolean(key: String?, value: Boolean) = apply { if (key != null) staged[key] = value }
            override fun remove(key: String?) = apply { if (key != null) removed.add(key) }
            override fun clear() = apply { clearAll = true }
            override fun commit(): Boolean { apply(); return true }
            override fun apply() {
                if (clearAll) values.clear()
                removed.forEach { values.remove(it) }
                staged.forEach { (k, v) -> if (v == null) values.remove(k) else values[k] = v }
            }
        }
    }

    @Test
    fun defaultsToSystemAndPersistsLanguageSwitches() {
        val prefs = MemoryPrefs()
        val store = AppSettingsStore(prefs)
        assertFalse(store.hasStoredAppLanguage())
        assertEquals(AppLanguage.System, store.state.value.appLanguage)

        store.setAppLanguage(AppLanguage.Chinese)
        assertTrue(store.hasStoredAppLanguage())
        assertEquals(AppLanguage.Chinese, store.state.value.appLanguage)
        assertEquals("zh_CN", prefs.getString("ui_language", null))

        val reloaded = AppSettingsStore(prefs)
        assertEquals(AppLanguage.Chinese, reloaded.state.value.appLanguage)

        reloaded.update { it.copy(appLanguage = AppLanguage.English) }
        assertEquals(AppLanguage.English, reloaded.state.value.appLanguage)
        assertEquals("en_US", prefs.getString("ui_language", null))

        reloaded.setAppLanguage(AppLanguage.System)
        assertEquals("system", prefs.getString("ui_language", null))
    }

    @Test
    fun fallsBackToSystemOnUnknownStoredLanguage() {
        val prefs = MemoryPrefs(mapOf("ui_language" to "fr_FR"))
        val store = AppSettingsStore(prefs)
        assertEquals(AppLanguage.System, store.state.value.appLanguage)
    }
}
