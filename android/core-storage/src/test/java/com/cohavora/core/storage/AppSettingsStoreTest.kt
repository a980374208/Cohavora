// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.SharedPreferences
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.VideoCodecPreference
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class AppSettingsStoreTest {

    internal class InMemorySharedPreferences : SharedPreferences {
        private val data = LinkedHashMap<String, Any?>()
        var rejectNextWrite = false

        private inner class InMemoryEditor : SharedPreferences.Editor {
            private val pending = LinkedHashMap<String, Any?>()
            private var clearAll = false

            override fun putString(key: String, value: String?): SharedPreferences.Editor = apply {
                pending[key] = value
            }

            override fun putStringSet(key: String, values: MutableSet<String>?): SharedPreferences.Editor = apply {
                pending[key] = values?.toSet()
            }

            override fun putInt(key: String, value: Int): SharedPreferences.Editor = apply {
                pending[key] = value
            }

            override fun putLong(key: String, value: Long): SharedPreferences.Editor = apply {
                pending[key] = value
            }

            override fun putFloat(key: String, value: Float): SharedPreferences.Editor = apply {
                pending[key] = value
            }

            override fun putBoolean(key: String, value: Boolean): SharedPreferences.Editor = apply {
                pending[key] = value
            }

            override fun remove(key: String): SharedPreferences.Editor = apply {
                pending[key] = null
            }

            override fun clear(): SharedPreferences.Editor = apply {
                clearAll = true
                pending.clear()
            }

            override fun commit(): Boolean {
                synchronized(this@InMemorySharedPreferences) {
                    if (rejectNextWrite) {
                        rejectNextWrite = false
                        return false
                    }
                    if (clearAll) data.clear()
                    for ((k, v) in pending) {
                        if (v == null) data.remove(k) else data[k] = v
                    }
                }
                return true
            }

            override fun apply() {
                commit()
            }
        }

        override fun getAll(): MutableMap<String, *> = synchronized(this) { LinkedHashMap(data) }

        override fun getString(key: String, defValue: String?): String? = synchronized(this) {
            (data[key] as? String) ?: defValue
        }

        @Suppress("UNCHECKED_CAST")
        override fun getStringSet(key: String, defValues: MutableSet<String>?): MutableSet<String>? = synchronized(this) {
            (data[key] as? Set<String>)?.toMutableSet() ?: defValues
        }

        override fun getInt(key: String, defValue: Int): Int = synchronized(this) {
            (data[key] as? Int) ?: defValue
        }

        override fun getLong(key: String, defValue: Long): Long = synchronized(this) {
            (data[key] as? Long) ?: defValue
        }

        override fun getFloat(key: String, defValue: Float): Float = synchronized(this) {
            (data[key] as? Float) ?: defValue
        }

        override fun getBoolean(key: String, defValue: Boolean): Boolean = synchronized(this) {
            (data[key] as? Boolean) ?: defValue
        }

        override fun contains(key: String): Boolean = synchronized(this) { data.containsKey(key) }

        override fun edit(): SharedPreferences.Editor = InMemoryEditor()

        override fun registerOnSharedPreferenceChangeListener(
            listener: SharedPreferences.OnSharedPreferenceChangeListener?
        ) = Unit

        override fun unregisterOnSharedPreferenceChangeListener(
            listener: SharedPreferences.OnSharedPreferenceChangeListener?
        ) = Unit
    }

    @Test
    fun loadsDefaultStateWhenPrefsEmpty() {
        val prefs = InMemorySharedPreferences()
        val store = AppSettingsStore(prefs)
        val state = store.state.value

        assertEquals(AppearanceMode.Obsidian, state.appearanceMode)
        assertFalse(state.autoMicOnJoin)
        assertTrue(state.autoCamOnJoin)
        assertTrue(state.keepScreenOn)
        assertTrue(state.camMirror)
        assertTrue(state.preferFrontCamera)
        assertEquals(VideoCodecPreference.H264Hardware, state.codecPreference)
        assertEquals(AudioRoute.SystemDefault, state.audioRoute)
        assertFalse(state.e2eeDefault)
        assertTrue(state.sharePrivacyShield)
        assertEquals(ShareQualityMode.Smooth, state.shareQualityMode)
        assertTrue(state.shareSystemAudioDefault)
        assertTrue(state.shareCallProtection)
        assertTrue(state.shareFloatingBar)
        assertFalse(state.skipSharePreSheet)
        assertTrue(state.copilotAutoCaptions)
        assertFalse(state.copilotTranslate)
        assertTrue(state.copilotAutoMinutes)
        assertEquals("", state.aiAssistantEndpoint)
        assertEquals("", state.aiAssistantModel)
        assertFalse(state.aiAssistantAllowActions)
        assertFalse(state.aiAssistantAllowDirectory)
        assertEquals(3, prefs.getInt("prefs_schema_version", 0))
    }

    @Test
    fun persistsAllUpdatedFieldsAcrossReload() {
        val prefs = InMemorySharedPreferences()
        val store = AppSettingsStore(prefs)

        store.update { current ->
            current.copy(
                appearanceMode = AppearanceMode.Teal,
                autoMicOnJoin = true,
                autoCamOnJoin = false,
                keepScreenOn = false,
                camMirror = false,
                preferFrontCamera = false,
                codecPreference = VideoCodecPreference.HevcPowerSave,
                audioRoute = AudioRoute.BluetoothSco,
                e2eeDefault = true,
                sharePrivacyShield = false,
                shareQualityMode = ShareQualityMode.Clarity,
                copilotAutoCaptions = false,
                copilotTranslate = true,
                copilotAutoMinutes = false,
                aiAssistantEndpoint = "https://api.cohavora.dev/v1/chat/completions",
                aiAssistantModel = "gpt-4o-mini",
                aiAssistantAllowActions = true,
                aiAssistantAllowDirectory = true
            )
        }
        store.setPreferFrontCamera(true)
        store.setShareQualityMode(ShareQualityMode.Clarity)
        store.setSharePrivacyShield(true)
        store.setShareSystemAudioDefault(false)
        store.setShareCallProtection(false)
        store.setShareFloatingBar(false)
        store.setSkipSharePreSheet(true)
        store.setCodecPreference(VideoCodecPreference.Av1Fallback)
        store.setAudioRoute(AudioRoute.Earpiece)
        store.setAppearanceMode(AppearanceMode.BusinessLight)

        val reloaded = AppSettingsStore(prefs).state.value
        assertEquals(AppearanceMode.BusinessLight, reloaded.appearanceMode)
        assertTrue(reloaded.autoMicOnJoin)
        assertFalse(reloaded.autoCamOnJoin)
        assertFalse(reloaded.keepScreenOn)
        assertFalse(reloaded.camMirror)
        assertTrue(reloaded.preferFrontCamera)
        assertEquals(VideoCodecPreference.Av1Fallback, reloaded.codecPreference)
        assertEquals(AudioRoute.Earpiece, reloaded.audioRoute)
        assertTrue(reloaded.e2eeDefault)
        assertTrue(reloaded.sharePrivacyShield)
        assertEquals(ShareQualityMode.Clarity, reloaded.shareQualityMode)
        assertFalse(reloaded.shareSystemAudioDefault)
        assertFalse(reloaded.shareCallProtection)
        assertFalse(reloaded.shareFloatingBar)
        assertTrue(reloaded.skipSharePreSheet)
        assertFalse(reloaded.copilotAutoCaptions)
        assertTrue(reloaded.copilotTranslate)
        assertFalse(reloaded.copilotAutoMinutes)
        assertEquals("https://api.cohavora.dev/v1/chat/completions", reloaded.aiAssistantEndpoint)
        assertEquals("gpt-4o-mini", reloaded.aiAssistantModel)
        assertTrue(reloaded.aiAssistantAllowActions)
        assertTrue(reloaded.aiAssistantAllowDirectory)
    }

    @Test
    fun fallsBackForUnknownEnumValuesAndMigratesLegacySchemaV1() {
        val prefs = InMemorySharedPreferences()
        prefs.edit()
            .putInt("prefs_schema_version", 1)
            .putBoolean("e2ee_default", true)
            .putBoolean("prefer_front_camera", false)
            .putBoolean("cam_mirror", false)
            .putString("codec_pref", "NON_EXISTENT_CODEC")
            .putString("audio_route", "NON_EXISTENT_ROUTE")
            .putString("share_quality_mode", "NON_EXISTENT_QUALITY")
            .apply()

        val state = AppSettingsStore(prefs).state.value
        assertEquals(3, prefs.getInt("prefs_schema_version", 0))
        assertFalse(state.e2eeDefault)
        assertFalse(state.preferFrontCamera)
        assertFalse(state.camMirror)
        assertEquals(VideoCodecPreference.H264Hardware, state.codecPreference)
        assertEquals(AudioRoute.SystemDefault, state.audioRoute)
        assertEquals(ShareQualityMode.Smooth, state.shareQualityMode)
    }

    @Test
    fun migratesLegacySchemaV2AudioRouteToSystemDefault() {
        val prefs = InMemorySharedPreferences()
        prefs.edit()
            .putInt("prefs_schema_version", 2)
            .putString("audio_route", AudioRoute.Speaker.name)
            .apply()

        val state = AppSettingsStore(prefs).state.value
        assertEquals(3, prefs.getInt("prefs_schema_version", 0))
        assertEquals(AudioRoute.SystemDefault, state.audioRoute)
    }
}
