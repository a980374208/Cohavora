// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.media.AudioDeviceInfo
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AudioRoute
import org.junit.Assert.assertEquals
import org.junit.Test

class AudioRoutePolicyTest {
    @Test
    fun explicitSpeakerAndSystemDefaultSurviveHotplug() {
        for (route in listOf(AudioRoute.Speaker, AudioRoute.SystemDefault)) {
            assertEquals(route, AudioRoutePolicy.resolveRequestedRoute(route, true, true).route)
            assertEquals(route, AudioRoutePolicy.resolveRequestedRoute(route, false, false).route)
        }
    }

    @Test
    fun unpluggedBluetoothFallsBackWithoutDiscardingPreference() {
        val preferred = AudioRoute.BluetoothSco
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            val wired = AudioRoutePolicy.resolveRequestedRoute(preferred, false, true)
            assertEquals(AudioRoute.Earpiece, wired.route)
            assertEquals("有线/USB 耳机", wired.deviceLabel)
        }
        AppLocale.withLanguageForTest(AppLanguage.English) {
            val wired = AudioRoutePolicy.resolveRequestedRoute(preferred, false, true)
            assertEquals(AudioRoute.Earpiece, wired.route)
            assertEquals("Wired/USB headset", wired.deviceLabel)
        }
        assertEquals(AudioRoute.Speaker, AudioRoutePolicy.resolveRequestedRoute(preferred, false, false).route)
        assertEquals(preferred, AudioRoutePolicy.resolveRequestedRoute(preferred, true, false).route)
    }

    @Test
    fun communicationRouteIgnoresMediaOnlyBluetoothAndRestoresPreferredDevice() {
        val speaker = AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
        val wired = AudioDeviceInfo.TYPE_USB_HEADSET
        val sco = AudioDeviceInfo.TYPE_BLUETOOTH_SCO
        val ble = AudioDeviceInfo.TYPE_BLE_HEADSET
        val afterUnplug = listOf(AudioDeviceInfo.TYPE_BLUETOOTH_A2DP, speaker, wired)
        val requested = AudioRoute.BluetoothSco

        assertEquals(wired, AudioRoutePolicy.selectCommunicationDeviceType(requested, afterUnplug))
        assertEquals(speaker, AudioRoutePolicy.selectCommunicationDeviceType(requested, afterUnplug - wired))
        assertEquals(sco, AudioRoutePolicy.selectCommunicationDeviceType(requested, afterUnplug + sco))
        assertEquals(ble, AudioRoutePolicy.selectCommunicationDeviceType(requested, afterUnplug + ble))
        assertEquals(speaker, AudioRoutePolicy.selectCommunicationDeviceType(AudioRoute.Speaker, afterUnplug))
        assertEquals(null, AudioRoutePolicy.selectCommunicationDeviceType(AudioRoute.SystemDefault, afterUnplug))

        val earpiece = AudioDeviceInfo.TYPE_BUILTIN_EARPIECE
        assertEquals(wired, AudioRoutePolicy.selectCommunicationDeviceType(AudioRoute.Earpiece, listOf(speaker, earpiece, wired)))
        assertEquals(earpiece, AudioRoutePolicy.selectCommunicationDeviceType(AudioRoute.Earpiece, listOf(speaker, earpiece)))
    }

    @Test
    fun systemDefaultIsPreservedAcrossPeripheralHotplugAndUnplug() {
        assertEquals(
            AudioRoute.SystemDefault,
            AudioRoutePolicy.resolveRouteAfterHotplug(AudioRoute.SystemDefault, AudioRoute.BluetoothSco)
        )
        assertEquals(
            AudioRoute.SystemDefault,
            AudioRoutePolicy.resolveRouteAfterHotplug(AudioRoute.SystemDefault, AudioRoute.Earpiece)
        )
        assertEquals(
            AudioRoute.SystemDefault,
            AudioRoutePolicy.resolveRouteAfterHotplug(AudioRoute.SystemDefault, null)
        )

        assertEquals(
            AudioRoute.BluetoothSco,
            AudioRoutePolicy.resolveRouteAfterHotplug(AudioRoute.Speaker, AudioRoute.BluetoothSco)
        )
        assertEquals(
            AudioRoute.Earpiece,
            AudioRoutePolicy.resolveRouteAfterHotplug(AudioRoute.Speaker, AudioRoute.Earpiece)
        )
        assertEquals(
            AudioRoute.BluetoothSco,
            AudioRoutePolicy.resolveRouteAfterHotplug(AudioRoute.BluetoothSco, null)
        )
        assertEquals(
            AudioRoute.Speaker,
            AudioRoutePolicy.resolveRouteAfterHotplug(AudioRoute.Speaker, null)
        )
    }
}
