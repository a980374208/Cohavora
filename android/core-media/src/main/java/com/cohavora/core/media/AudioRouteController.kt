// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.content.BroadcastReceiver
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AudioRoute

internal object AudioRoutePolicy {
    data class AudioHotplugResult(
        val route: AudioRoute,
        val deviceLabel: String
    )

    fun resolveDeviceLabel(
        route: AudioRoute,
        hasBluetooth: Boolean,
        hasWiredHeadset: Boolean,
        bluetoothName: String? = null
    ): String {
        return when (route) {
            AudioRoute.BluetoothSco -> {
                if (hasBluetooth) {
                    val clean = bluetoothName?.trim().orEmpty()
                    if (clean.isNotEmpty()) {
                        AppStrings.get(S.media_audio_route_bluetooth_named, clean)
                    } else {
                        AppStrings.get(S.media_audio_route_bluetooth)
                    }
                } else {
                    AudioRoute.BluetoothSco.label
                }
            }
            AudioRoute.Earpiece -> if (hasWiredHeadset) {
                AppStrings.get(S.media_audio_route_wired_usb)
            } else {
                AppStrings.get(S.media_audio_route_earpiece)
            }
            AudioRoute.Speaker -> AppStrings.get(S.media_audio_route_speaker)
            AudioRoute.SystemDefault -> AudioRoute.SystemDefault.label
        }
    }

    fun resolveRequestedRoute(
        requested: AudioRoute,
        hasBluetooth: Boolean,
        hasWired: Boolean,
        bluetoothName: String? = null
    ): AudioHotplugResult {
        val next = if (requested == AudioRoute.BluetoothSco && !hasBluetooth) {
            if (hasWired) AudioRoute.Earpiece else AudioRoute.Speaker
        } else {
            requested
        }
        return AudioHotplugResult(next, resolveDeviceLabel(next, hasBluetooth, hasWired, bluetoothName))
    }

    fun selectCommunicationDeviceType(route: AudioRoute, types: List<Int>): Int? {
        val speaker = AudioDeviceInfo.TYPE_BUILTIN_SPEAKER
        val firstBluetooth = types.firstOrNull {
            it == AudioDeviceInfo.TYPE_BLUETOOTH_SCO || it == AudioDeviceInfo.TYPE_BLE_HEADSET
        }
        val firstWiredOrUsb = types.firstOrNull {
            it == AudioDeviceInfo.TYPE_WIRED_HEADSET || it == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ||
                it == AudioDeviceInfo.TYPE_USB_DEVICE || it == AudioDeviceInfo.TYPE_USB_HEADSET
        }
        return when (route) {
            AudioRoute.BluetoothSco -> firstBluetooth ?: firstWiredOrUsb ?: speaker.takeIf(types::contains)
            AudioRoute.Speaker -> speaker.takeIf(types::contains)
            AudioRoute.Earpiece -> firstWiredOrUsb ?: AudioDeviceInfo.TYPE_BUILTIN_EARPIECE.takeIf(types::contains)
            AudioRoute.SystemDefault -> firstBluetooth
                ?: firstWiredOrUsb
                ?: speaker.takeIf(types::contains)
                ?: AudioDeviceInfo.TYPE_BUILTIN_EARPIECE.takeIf(types::contains)
        }
    }

    fun resolveRouteAfterHotplug(
        preferredRoute: AudioRoute,
        newlyConnectedRoute: AudioRoute?
    ): AudioRoute = if (preferredRoute != AudioRoute.SystemDefault && newlyConnectedRoute != null) {
        newlyConnectedRoute
    } else {
        preferredRoute
    }
}

/**
 * Encapsulates Android AudioManager in-meeting audio route switching (speaker / earpiece / Bluetooth SCO) and adaptive peripheral hot-plug monitoring.
 * Uses availableCommunicationDevices / setCommunicationDevice on API 31+, falling back to legacy APIs on older versions.
 */
class AudioRouteController(context: Context) {
    private val appContext = context.applicationContext
    private val audioManager = appContext.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val mainHandler = Handler(Looper.getMainLooper())

    private var deviceCallback: AudioDeviceCallback? = null
    private var communicationListener: AudioManager.OnCommunicationDeviceChangedListener? = null
    private var scoReceiver: BroadcastReceiver? = null
    private var scoConnected = false
    private var scoRequested = false
    private var hotplugListener: ((AudioRoute?, String) -> Unit)? = null
    private var preferredRoute: AudioRoute = AudioRoute.SystemDefault
    private val scoTimeout = Runnable {
        synchronized(this) {
            if (scoRequested && !scoConnected) {
                runCatching { stopUnconfirmedSco() }
                publishActiveRoute()
            }
        }
    }

    private data class OutputSnapshot(
        val hasBluetooth: Boolean,
        val hasWired: Boolean,
        val bluetoothName: String?
    )

    private fun isBluetoothType(type: Int): Boolean {
        if (type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO || type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP) {
            return true
        }
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && type == AudioDeviceInfo.TYPE_BLE_HEADSET
    }

    private fun isWiredOrUsbType(type: Int): Boolean {
        if (type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
            type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ||
            type == AudioDeviceInfo.TYPE_USB_DEVICE
        ) {
            return true
        }
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && type == AudioDeviceInfo.TYPE_USB_HEADSET
    }

    private fun inspectOutputDevices(): OutputSnapshot {
        val outputs = runCatching { audioManager.getDevices(AudioManager.GET_DEVICES_OUTPUTS) }
            .getOrDefault(emptyArray())
        var hasBt = false
        var hasWired = false
        var btName: String? = null
        for (dev in outputs) {
            if (isBluetoothType(dev.type)) {
                hasBt = true
                if (btName == null) {
                    btName = dev.productName?.toString()?.takeIf { it.isNotBlank() }
                }
            } else if (isWiredOrUsbType(dev.type)) {
                hasWired = true
            }
        }
        return OutputSnapshot(hasBt, hasWired, btName)
    }

    fun describeRoute(route: AudioRoute): String {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val device = audioManager.communicationDevice
            if (device != null && routeForDevice(device) == route) {
                return when (route) {
                    AudioRoute.Earpiece -> if (isWiredOrUsbType(device.type)) {
                        AppStrings.get(S.media_audio_route_wired_usb)
                    } else {
                        AppStrings.get(S.media_audio_route_earpiece)
                    }
                    AudioRoute.BluetoothSco -> AudioRoutePolicy.resolveDeviceLabel(
                        route, true, false, device.productName?.toString()
                    )
                    else -> route.label
                }
            }
            return route.label
        }
        val snap = inspectOutputDevices()
        return AudioRoutePolicy.resolveDeviceLabel(route, snap.hasBluetooth, snap.hasWired, snap.bluetoothName)
    }

    private fun routeForDevice(device: AudioDeviceInfo): AudioRoute = when {
        device.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> AudioRoute.Speaker
        isBluetoothType(device.type) -> AudioRoute.BluetoothSco
        device.type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE || isWiredOrUsbType(device.type) -> AudioRoute.Earpiece
        else -> AudioRoute.SystemDefault
    }

    @Suppress("DEPRECATION")
    fun startMonitoring(onRouteChanged: (AudioRoute?, String) -> Unit) {
        synchronized(this) {
            stopMonitoringLocked()
            hotplugListener = onRouteChanged
            val cb = object : AudioDeviceCallback() {
                override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
                    val sinkAdded = addedDevices.filter { it.isSink }
                    if (sinkAdded.isNotEmpty()) {
                        val addedRoute = when {
                            sinkAdded.any { isBluetoothType(it.type) } -> AudioRoute.BluetoothSco
                            sinkAdded.any { isWiredOrUsbType(it.type) } -> AudioRoute.Earpiece
                            else -> null
                        }
                        handleDeviceChange(this, addedRoute)
                    }
                }

                override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
                    if (removedDevices.any { it.isSink }) handleDeviceChange(this)
                }
            }
            val ok = runCatching {
                audioManager.registerAudioDeviceCallback(cb, mainHandler)
                true
            }.getOrDefault(false)
            if (ok) {
                deviceCallback = cb
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                val listener = object : AudioManager.OnCommunicationDeviceChangedListener {
                    override fun onCommunicationDeviceChanged(device: AudioDeviceInfo?) {
                        synchronized(this@AudioRouteController) {
                            if (communicationListener === this) publishActiveRoute()
                        }
                    }
                }
                if (runCatching {
                        audioManager.addOnCommunicationDeviceChangedListener(appContext.mainExecutor, listener)
                    }.isSuccess) communicationListener = listener
            } else {
                val receiver = object : BroadcastReceiver() {
                    override fun onReceive(context: Context, intent: Intent) {
                        synchronized(this@AudioRouteController) {
                            if (scoReceiver !== this) return
                            val state = intent.getIntExtra(AudioManager.EXTRA_SCO_AUDIO_STATE, -1)
                            val wasConnected = scoConnected
                            scoConnected = state == AudioManager.SCO_AUDIO_STATE_CONNECTED
                            if (scoConnected) mainHandler.removeCallbacks(scoTimeout)
                            if (scoRequested && wasConnected && state == AudioManager.SCO_AUDIO_STATE_DISCONNECTED) {
                                runCatching { stopUnconfirmedSco() }
                            }
                            publishActiveRoute()
                        }
                    }
                }
                scoReceiver = receiver
                val initial = appContext.registerReceiver(receiver, IntentFilter(AudioManager.ACTION_SCO_AUDIO_STATE_UPDATED))
                scoConnected = initial?.getIntExtra(AudioManager.EXTRA_SCO_AUDIO_STATE, -1) ==
                    AudioManager.SCO_AUDIO_STATE_CONNECTED
                if (scoRequested && !scoConnected) mainHandler.postDelayed(scoTimeout, 5000L)
            }
            publishActiveRoute()
        }
    }

    private fun handleDeviceChange(
        callback: AudioDeviceCallback,
        newlyConnectedRoute: AudioRoute? = null
    ) = synchronized(this) {
        if (deviceCallback !== callback) return@synchronized
        preferredRoute = AudioRoutePolicy.resolveRouteAfterHotplug(preferredRoute, newlyConnectedRoute)
        runCatching { applyHardwareRoute(preferredRoute) }.onFailure {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                runCatching { audioManager.clearCommunicationDevice() }
            }
        }
        publishActiveRoute()
    }

    private fun publishActiveRoute() {
        val actual = runCatching { readActiveRoute() }.getOrNull()
        val label = actual?.let(::describeRoute) ?: AppStrings.get(S.media_audio_confirming)
        hotplugListener?.invoke(actual, label)
    }

    fun stopMonitoring() {
        synchronized(this) {
            stopMonitoringLocked()
        }
    }

    private fun stopMonitoringLocked() {
        hotplugListener = null
        mainHandler.removeCallbacks(scoTimeout)
        deviceCallback?.let { cb ->
            runCatching { audioManager.unregisterAudioDeviceCallback(cb) }
        }
        deviceCallback = null
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            communicationListener?.let { runCatching { audioManager.removeOnCommunicationDeviceChangedListener(it) } }
            communicationListener = null
        }
        scoReceiver?.let { runCatching { appContext.unregisterReceiver(it) } }
        scoReceiver = null
        scoConnected = false
    }

    fun applyRoute(route: AudioRoute): AudioRoute? = synchronized(this) {
        preferredRoute = route
        applyHardwareRoute(route)
        readActiveRoute()
    }

    @Suppress("DEPRECATION")
    private fun applyHardwareRoute(route: AudioRoute) {
        audioManager.mode = AudioManager.MODE_IN_COMMUNICATION
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            val devices = audioManager.availableCommunicationDevices
            val type = AudioRoutePolicy.selectCommunicationDeviceType(route, devices.map { it.type })
            val preferred = devices.firstOrNull { it.type == type }
            if (preferred == null) {
                audioManager.clearCommunicationDevice()
            } else if (!audioManager.setCommunicationDevice(preferred)) {
                throw IllegalStateException("Communication device request rejected")
            }
            return
        }

        val snap = inspectOutputDevices()
        val effectiveRoute = AudioRoutePolicy.resolveRequestedRoute(route, snap.hasBluetooth, snap.hasWired).route
        val wantsSco = effectiveRoute == AudioRoute.BluetoothSco ||
            (effectiveRoute == AudioRoute.SystemDefault && snap.hasBluetooth)
        audioManager.isSpeakerphoneOn = effectiveRoute == AudioRoute.Speaker ||
            (effectiveRoute == AudioRoute.SystemDefault && !snap.hasBluetooth && !snap.hasWired)
        if (wantsSco != scoRequested) {
            if (wantsSco) audioManager.startBluetoothSco() else audioManager.stopBluetoothSco()
            scoRequested = wantsSco
            audioManager.isBluetoothScoOn = wantsSco
        }
        mainHandler.removeCallbacks(scoTimeout)
        if (scoRequested && !scoConnected) mainHandler.postDelayed(scoTimeout, 5000L)
    }

    @Suppress("DEPRECATION")
    private fun stopUnconfirmedSco() {
        scoRequested = false
        audioManager.isBluetoothScoOn = false
        audioManager.stopBluetoothSco()
        audioManager.isSpeakerphoneOn = !inspectOutputDevices().hasWired
    }

    @Suppress("DEPRECATION")
    private fun readActiveRoute(): AudioRoute? {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            return audioManager.communicationDevice?.let(::routeForDevice)
        }
        return when {
            scoRequested && scoConnected -> AudioRoute.BluetoothSco
            scoRequested -> null
            audioManager.isSpeakerphoneOn -> AudioRoute.Speaker
            else -> AudioRoute.Earpiece
        }
    }

    @Suppress("DEPRECATION")
    fun release() = synchronized(this) {
        stopMonitoring()
        scoRequested = false
        runCatching {
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                audioManager.clearCommunicationDevice()
            } else {
                audioManager.isBluetoothScoOn = false
                audioManager.stopBluetoothSco()
                audioManager.isSpeakerphoneOn = false
            }
            audioManager.mode = AudioManager.MODE_NORMAL
        }
    }
}
