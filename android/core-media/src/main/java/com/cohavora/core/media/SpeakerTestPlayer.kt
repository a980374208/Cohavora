// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.annotation.SuppressLint
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.media.AudioAttributes
import android.media.AudioDeviceInfo
import android.media.AudioFocusRequest
import android.media.AudioFormat
import android.media.AudioManager
import android.media.AudioTrack
import android.os.Build
import android.util.Log
import androidx.annotation.RequiresApi
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AudioRoute
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import kotlin.math.PI
import kotlin.math.cos
import kotlin.math.roundToInt
import kotlin.math.sin

internal data class AudioOutputEndpoint(
    val id: Int,
    val type: Int,
    val label: String = ""
)

@SuppressLint("InlinedApi")
internal object SpeakerRouteMatcher {
    fun isBluetoothCommunicationType(type: Int): Boolean =
        type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO || type == AudioDeviceInfo.TYPE_BLE_HEADSET

    fun isWiredOrUsbOutputType(type: Int): Boolean =
        type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
            type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ||
            type == AudioDeviceInfo.TYPE_USB_HEADSET ||
            type == AudioDeviceInfo.TYPE_USB_DEVICE

    fun matchingEndpoints(route: AudioRoute, outputs: List<AudioOutputEndpoint>): List<AudioOutputEndpoint> {
        if (outputs.isEmpty()) return emptyList()
        return when (route) {
            AudioRoute.Speaker -> outputs.filter { it.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER }
            AudioRoute.BluetoothSco -> outputs.filter { isBluetoothCommunicationType(it.type) }
            AudioRoute.Earpiece -> {
                val builtIn = outputs.filter { it.type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE }
                if (builtIn.isNotEmpty()) builtIn else outputs.filter { isWiredOrUsbOutputType(it.type) }
            }
            AudioRoute.SystemDefault -> outputs.filter { it.type != AudioDeviceInfo.TYPE_TELEPHONY }
        }
    }

    fun selectEndpoint(route: AudioRoute, outputs: List<AudioOutputEndpoint>): AudioOutputEndpoint? {
        val candidates = matchingEndpoints(route, outputs)
        if (route != AudioRoute.SystemDefault) return candidates.firstOrNull()
        return candidates.firstOrNull { isBluetoothCommunicationType(it.type) }
            ?: candidates.firstOrNull { isWiredOrUsbOutputType(it.type) }
            ?: candidates.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER }
            ?: candidates.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE }
            ?: candidates.firstOrNull()
    }

    fun unavailableReason(route: AudioRoute, outputs: List<AudioOutputEndpoint>): String {
        val playable = outputs.filter { it.type != AudioDeviceInfo.TYPE_TELEPHONY }
        if (playable.isEmpty()) return AppStrings.get(S.media_speaker_test_no_output)
        return AppStrings.get(
            when (route) {
                AudioRoute.Speaker -> S.media_speaker_test_no_builtin_speaker
                AudioRoute.BluetoothSco -> S.media_speaker_test_no_bt_sco
                AudioRoute.Earpiece -> S.media_speaker_test_no_earpiece_or_wired
                AudioRoute.SystemDefault -> S.media_speaker_test_no_output
            }
        )
    }
}

internal interface SpeakerToneSink {
    fun play(): Boolean
    fun write(samples: ShortArray, offset: Int, count: Int): Int
    fun routedDeviceId(): Int?
    fun playbackHeadFrames(): Long
    fun stop()
    fun release()
}

internal sealed class SpeakerSessionPrep {
    data class Ready(
        val sink: SpeakerToneSink,
        val fallbackEndpointId: Int?,
        val drainTimeoutMs: Long,
        val restore: () -> Unit
    ) : SpeakerSessionPrep()

    data class Failed(val reason: String) : SpeakerSessionPrep()
}

internal interface SpeakerPlaybackBackend {
    fun precheck(route: AudioRoute): String?
    fun prepare(route: AudioRoute, cancelled: AtomicBoolean, cancelSignal: CountDownLatch): SpeakerSessionPrep
}

private class AndroidAudioToneSink(
    private val track: AudioTrack
) : SpeakerToneSink {
    override fun play(): Boolean {
        track.play()
        return track.playState == AudioTrack.PLAYSTATE_PLAYING
    }

    override fun write(samples: ShortArray, offset: Int, count: Int): Int =
        track.write(samples, offset, count, AudioTrack.WRITE_BLOCKING)

    override fun routedDeviceId(): Int? =
        runCatching { track.routedDevice?.id }.getOrNull()?.takeIf { it > 0 }

    override fun playbackHeadFrames(): Long =
        runCatching { track.playbackHeadPosition.toLong() and 0xFFFFFFFFL }.getOrDefault(0L)

    override fun stop() {
        runCatching { track.pause() }
        runCatching { track.flush() }
        runCatching { track.stop() }
    }

    override fun release() {
        runCatching { track.release() }
    }
}

private class AndroidSpeakerPlaybackBackend(
    context: Context
) : SpeakerPlaybackBackend {
    private val appContext = context.applicationContext
    private val audioManager = appContext.getSystemService(AudioManager::class.java)

    override fun precheck(route: AudioRoute): String? {
        val am = audioManager ?: return AppStrings.get(S.media_speaker_test_audio_service_unavailable)
        val mode = runCatching { am.mode }.getOrDefault(AudioManager.MODE_NORMAL)
        if (mode == AudioManager.MODE_IN_CALL || mode == AudioManager.MODE_RINGTONE) {
            return AppStrings.get(S.media_speaker_test_in_call)
        }
        val outputs = readOutputs(am)
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && route != AudioRoute.SystemDefault) {
            val commEndpoints = Api31RouteHelper.availableDevices(am).map(::toEndpoint)
            if (SpeakerRouteMatcher.selectEndpoint(route, commEndpoints) == null) {
                return SpeakerRouteMatcher.unavailableReason(route, outputs)
            }
            return null
        }
        if (SpeakerRouteMatcher.selectEndpoint(route, outputs) == null) {
            return SpeakerRouteMatcher.unavailableReason(route, outputs)
        }
        return null
    }

    @Suppress("DEPRECATION")
    override fun prepare(
        route: AudioRoute,
        cancelled: AtomicBoolean,
        cancelSignal: CountDownLatch
    ): SpeakerSessionPrep {
        val am = audioManager ?: return SpeakerSessionPrep.Failed(
            AppStrings.get(S.media_speaker_test_audio_service_unavailable)
        )
        val previousMode = runCatching { am.mode }.getOrDefault(AudioManager.MODE_NORMAL)
        if (previousMode == AudioManager.MODE_IN_CALL || previousMode == AudioManager.MODE_RINGTONE) {
            return SpeakerSessionPrep.Failed(AppStrings.get(S.media_speaker_test_in_call))
        }

        val focusListener = AudioManager.OnAudioFocusChangeListener { }
        val focusRequestO: Any? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            Api26FocusHelper.buildTransientRequest(focusListener).also { req ->
                runCatching { am.requestAudioFocus(req) }
            }
        } else {
            runCatching {
                am.requestAudioFocus(
                    focusListener,
                    AudioManager.STREAM_VOICE_CALL,
                    AudioManager.AUDIOFOCUS_GAIN_TRANSIENT
                )
            }
            null
        }

        val previousCommDevice = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            Api31RouteHelper.currentDevice(am)
        } else {
            null
        }
        val previousSpeakerphone = if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
            runCatching { am.isSpeakerphoneOn }.getOrDefault(false)
        } else {
            false
        }
        val previousScoOn = if (Build.VERSION.SDK_INT < Build.VERSION_CODES.S) {
            runCatching { am.isBluetoothScoOn }.getOrDefault(false)
        } else {
            false
        }
        var startedSco = false
        val restored = AtomicBoolean(false)

        val restoreState: () -> Unit = {
            if (restored.compareAndSet(false, true)) {
                runCatching {
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                        val restoreTarget = previousCommDevice.takeIf {
                            previousMode == AudioManager.MODE_IN_COMMUNICATION
                        }
                        Api31RouteHelper.restoreDevice(am, restoreTarget)
                    } else {
                        if (startedSco && !previousScoOn) {
                            am.isBluetoothScoOn = false
                            am.stopBluetoothSco()
                        } else if (previousScoOn && !am.isBluetoothScoOn) {
                            am.startBluetoothSco()
                            am.isBluetoothScoOn = true
                        }
                        am.isSpeakerphoneOn = previousSpeakerphone
                    }
                    am.mode = previousMode
                }
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                    focusRequestO?.let { Api26FocusHelper.abandon(am, it) }
                } else {
                    runCatching { am.abandonAudioFocus(focusListener) }
                }
            }
        }

        val outputs = readOutputs(am)
        var targetDevice: AudioDeviceInfo? = null
        var fallbackEndpointId: Int? = null

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            if (route == AudioRoute.SystemDefault) {
                val commDevices = Api31RouteHelper.availableDevices(am)
                val chosenComm = SpeakerRouteMatcher.selectEndpoint(route, commDevices.map(::toEndpoint))
                val chosenDevice = chosenComm?.let { ep -> commDevices.firstOrNull { it.id == ep.id } }
                if (chosenDevice != null) {
                    fallbackEndpointId = chosenDevice.id
                    runCatching { am.mode = AudioManager.MODE_IN_COMMUNICATION }
                    if (Api31RouteHelper.setDevice(am, chosenDevice)) {
                        targetDevice = chosenDevice
                    } else {
                        Api31RouteHelper.clearDevice(am)
                    }
                } else {
                    val chosen = SpeakerRouteMatcher.selectEndpoint(route, outputs)
                        ?: run {
                            restoreState()
                            return SpeakerSessionPrep.Failed(SpeakerRouteMatcher.unavailableReason(route, outputs))
                        }
                    fallbackEndpointId = chosen.id
                    runCatching { am.mode = AudioManager.MODE_IN_COMMUNICATION }
                    Api31RouteHelper.clearDevice(am)
                }
            } else {
                val commDevices = Api31RouteHelper.availableDevices(am)
                val chosen = SpeakerRouteMatcher.selectEndpoint(route, commDevices.map(::toEndpoint))
                val chosenDevice = chosen?.let { ep -> commDevices.firstOrNull { it.id == ep.id } }
                if (chosenDevice == null) {
                    restoreState()
                    return SpeakerSessionPrep.Failed(SpeakerRouteMatcher.unavailableReason(route, outputs))
                }
                targetDevice = chosenDevice
                fallbackEndpointId = chosenDevice.id
                runCatching { am.mode = AudioManager.MODE_IN_COMMUNICATION }
                if (!Api31RouteHelper.setDevice(am, chosenDevice)) {
                    restoreState()
                    return SpeakerSessionPrep.Failed(
                        AppStrings.get(S.media_speaker_test_route_rejected, route.label)
                    )
                }
            }
        } else {
            val rawOutputs = runCatching { am.getDevices(AudioManager.GET_DEVICES_OUTPUTS) }.getOrDefault(emptyArray())
            val chosen = SpeakerRouteMatcher.selectEndpoint(route, rawOutputs.map(::toEndpoint))
            if (chosen == null) {
                restoreState()
                return SpeakerSessionPrep.Failed(SpeakerRouteMatcher.unavailableReason(route, outputs))
            }
            targetDevice = rawOutputs.firstOrNull { it.id == chosen.id }
            fallbackEndpointId = chosen.id
            runCatching { am.mode = AudioManager.MODE_IN_COMMUNICATION }
            when (route) {
                AudioRoute.Speaker -> {
                    if (previousScoOn) {
                        runCatching { am.isBluetoothScoOn = false; am.stopBluetoothSco() }
                    }
                    runCatching { am.isSpeakerphoneOn = true }
                }
                AudioRoute.Earpiece -> {
                    if (previousScoOn) {
                        runCatching { am.isBluetoothScoOn = false; am.stopBluetoothSco() }
                    }
                    runCatching { am.isSpeakerphoneOn = false }
                }
                AudioRoute.BluetoothSco -> {
                    runCatching { am.isSpeakerphoneOn = false }
                    val connected = awaitLegacyScoConnected(am, cancelled, cancelSignal) {
                        startedSco = true
                    }
                    if (cancelled.get()) {
                        restoreState()
                        return SpeakerSessionPrep.Failed(AppStrings.get(S.media_speaker_test_cancelled))
                    }
                    if (!connected) {
                        restoreState()
                        return SpeakerSessionPrep.Failed(AppStrings.get(S.media_speaker_test_sco_timeout))
                    }
                }
                AudioRoute.SystemDefault -> {
                    val hasBluetooth = rawOutputs.any { SpeakerRouteMatcher.isBluetoothCommunicationType(it.type) }
                    val hasWired = rawOutputs.any { SpeakerRouteMatcher.isWiredOrUsbOutputType(it.type) }
                    if (hasBluetooth) {
                        runCatching { am.isSpeakerphoneOn = false }
                        val connected = awaitLegacyScoConnected(am, cancelled, cancelSignal) {
                            startedSco = true
                        }
                        if (cancelled.get()) {
                            restoreState()
                            return SpeakerSessionPrep.Failed(AppStrings.get(S.media_speaker_test_cancelled))
                        }
                        if (!connected) {
                            if (startedSco && !previousScoOn) {
                                runCatching { am.isBluetoothScoOn = false; am.stopBluetoothSco() }
                                startedSco = false
                            }
                            runCatching { am.isSpeakerphoneOn = !hasWired }
                            val fallback = if (hasWired) {
                                rawOutputs.firstOrNull { SpeakerRouteMatcher.isWiredOrUsbOutputType(it.type) }
                            } else {
                                rawOutputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER }
                            }
                            if (fallback != null) {
                                targetDevice = fallback
                                fallbackEndpointId = fallback.id
                            }
                        }
                    } else {
                        if (previousScoOn) {
                            runCatching { am.isBluetoothScoOn = false; am.stopBluetoothSco() }
                        }
                        runCatching { am.isSpeakerphoneOn = !hasWired }
                    }
                }
            }
        }

        if (cancelled.get()) {
            restoreState()
            return SpeakerSessionPrep.Failed(AppStrings.get(S.media_speaker_test_cancelled))
        }

        val minBuf = AudioTrack.getMinBufferSize(
            SpeakerTestPlayer.SAMPLE_RATE,
            AudioFormat.CHANNEL_OUT_MONO,
            AudioFormat.ENCODING_PCM_16BIT
        )
        if (minBuf <= 0) {
            restoreState()
            return SpeakerSessionPrep.Failed(AppStrings.get(S.media_speaker_test_unsupported_format))
        }
        val bufBytes = maxOf(minBuf, SpeakerTestPlayer.SAMPLE_RATE / 10 * 2)
        val track = runCatching {
            AudioTrack.Builder()
                .setAudioAttributes(
                    AudioAttributes.Builder()
                        .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                        .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                        .build()
                )
                .setAudioFormat(
                    AudioFormat.Builder()
                        .setSampleRate(SpeakerTestPlayer.SAMPLE_RATE)
                        .setChannelMask(AudioFormat.CHANNEL_OUT_MONO)
                        .setEncoding(AudioFormat.ENCODING_PCM_16BIT)
                        .build()
                )
                .setTransferMode(AudioTrack.MODE_STREAM)
                .setBufferSizeInBytes(bufBytes)
                .build()
        }.getOrElse { err ->
            restoreState()
            return SpeakerSessionPrep.Failed(
                AppStrings.get(S.media_speaker_test_init_failed, err.message ?: err.javaClass.simpleName)
            )
        }

        if (track.state != AudioTrack.STATE_INITIALIZED) {
            runCatching { track.release() }
            restoreState()
            return SpeakerSessionPrep.Failed(AppStrings.get(S.media_speaker_test_hardware_not_ready))
        }
        val preferredDevice = targetDevice
        if (preferredDevice != null) {
            runCatching { track.setPreferredDevice(preferredDevice) }
        }
        val bufDurationMs = (bufBytes.toLong() * 1000L) / (SpeakerTestPlayer.SAMPLE_RATE.toLong() * 2L)
        return SpeakerSessionPrep.Ready(
            sink = AndroidAudioToneSink(track),
            fallbackEndpointId = fallbackEndpointId,
            drainTimeoutMs = maxOf(bufDurationMs + 250L, 400L),
            restore = restoreState
        )
    }

    @Suppress("DEPRECATION")
    private fun awaitLegacyScoConnected(
        am: AudioManager,
        cancelled: AtomicBoolean,
        cancelSignal: CountDownLatch,
        onStartedSco: () -> Unit
    ): Boolean {
        val connectedLatch = CountDownLatch(1)
        val receiver = object : BroadcastReceiver() {
            override fun onReceive(context: Context, intent: Intent) {
                val state = intent.getIntExtra(AudioManager.EXTRA_SCO_AUDIO_STATE, -1)
                if (state == AudioManager.SCO_AUDIO_STATE_CONNECTED) {
                    connectedLatch.countDown()
                }
            }
        }
        var registered = false
        try {
            val initial = runCatching {
                appContext.registerReceiver(receiver, IntentFilter(AudioManager.ACTION_SCO_AUDIO_STATE_UPDATED)).also {
                    registered = true
                }
            }.getOrNull()
            if (initial?.getIntExtra(AudioManager.EXTRA_SCO_AUDIO_STATE, -1) == AudioManager.SCO_AUDIO_STATE_CONNECTED) {
                runCatching { am.isBluetoothScoOn = true }
                return true
            }
            onStartedSco()
            runCatching {
                am.startBluetoothSco()
                am.isBluetoothScoOn = true
            }.onFailure { return false }

            val deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(SCO_CONNECT_TIMEOUT_MS)
            while (!cancelled.get() && System.nanoTime() < deadline) {
                if (connectedLatch.count == 0L) return true
                val remainingMs = TimeUnit.NANOSECONDS.toMillis(deadline - System.nanoTime()).coerceAtLeast(1L)
                runCatching {
                    if (connectedLatch.await(minOf(remainingMs, 50L), TimeUnit.MILLISECONDS)) {
                        return true
                    }
                    if (cancelSignal.count == 0L) return false
                }
            }
            return connectedLatch.count == 0L
        } finally {
            if (registered) {
                runCatching { appContext.unregisterReceiver(receiver) }
            }
        }
    }

    private fun readOutputs(am: AudioManager): List<AudioOutputEndpoint> = runCatching {
        am.getDevices(AudioManager.GET_DEVICES_OUTPUTS).orEmpty().map(::toEndpoint)
    }.getOrDefault(emptyList())

    private fun toEndpoint(info: AudioDeviceInfo): AudioOutputEndpoint =
        AudioOutputEndpoint(id = info.id, type = info.type, label = info.productName?.toString().orEmpty())

    @RequiresApi(Build.VERSION_CODES.O)
    private object Api26FocusHelper {
        fun buildTransientRequest(listener: AudioManager.OnAudioFocusChangeListener): AudioFocusRequest {
            val attrs = AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                .build()
            return AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN_TRANSIENT)
                .setAudioAttributes(attrs)
                .setOnAudioFocusChangeListener(listener)
                .build()
        }

        fun abandon(am: AudioManager, raw: Any) {
            val req = raw as? AudioFocusRequest ?: return
            runCatching { am.abandonAudioFocusRequest(req) }
        }
    }

    @RequiresApi(Build.VERSION_CODES.S)
    private object Api31RouteHelper {
        fun availableDevices(am: AudioManager): List<AudioDeviceInfo> =
            runCatching { am.availableCommunicationDevices }.getOrDefault(emptyList())

        fun currentDevice(am: AudioManager): AudioDeviceInfo? =
            runCatching { am.communicationDevice }.getOrNull()

        fun setDevice(am: AudioManager, device: AudioDeviceInfo): Boolean =
            runCatching { am.setCommunicationDevice(device) }.getOrDefault(false)

        fun clearDevice(am: AudioManager) {
            runCatching { am.clearCommunicationDevice() }
        }

        fun restoreDevice(am: AudioManager, previous: AudioDeviceInfo?) {
            if (previous != null) {
                runCatching { am.setCommunicationDevice(previous) }
            } else {
                runCatching { am.clearCommunicationDevice() }
            }
        }
    }

    private companion object {
        const val SCO_CONNECT_TIMEOUT_MS = 2_000L
    }
}

/**
 * Pre-meeting speaker test player: plays a gentle dual-tone prompt via VOICE_COMMUNICATION 48kHz mono PCM16 AudioTrack,
 * configures communication output per AudioRoute, and restores the prior system audio state upon completion or cancellation.
 */
class SpeakerTestPlayer internal constructor(
    private val backend: SpeakerPlaybackBackend,
    private val pcmSupplier: () -> ShortArray = { synthesizeTestTonePcm() }
) : AutoCloseable {

    constructor(context: Context) : this(AndroidSpeakerPlaybackBackend(context))

    private val sessionLock = Any()
    private var activeSession: ActivePlayback? = null

    val isPlaying: Boolean
        get() = synchronized(sessionLock) { activeSession != null }

    fun start(
        route: AudioRoute,
        onCompleted: (endpointId: Int?) -> Unit,
        onError: (String) -> Unit
    ): Boolean {
        stop()
        backend.precheck(route)?.let { reason ->
            onError(reason)
            return false
        }
        val session = ActivePlayback(route, onCompleted, onError)
        synchronized(sessionLock) {
            activeSession = session
        }
        session.start()
        return true
    }

    fun stop() {
        val session = synchronized(sessionLock) {
            activeSession.also { activeSession = null }
        } ?: return
        session.cancelAndAwait()
    }

    override fun close() = stop()

    private inner class ActivePlayback(
        private val route: AudioRoute,
        private val onCompleted: (endpointId: Int?) -> Unit,
        private val onError: (String) -> Unit
    ) {
        private val cancelled = AtomicBoolean(false)
        private val cancelSignal = CountDownLatch(1)
        private val cleaned = AtomicBoolean(false)

        @Volatile
        private var sink: SpeakerToneSink? = null

        @Volatile
        private var restoreAudio: (() -> Unit)? = null

        private val worker = Thread(::runPlayback, "cohavora-speaker-test")

        fun start() {
            worker.start()
        }

        fun cancelAndAwait() {
            cancelled.set(true)
            cancelSignal.countDown()
            runCatching { sink?.stop() }
            worker.interrupt()
            if (Thread.currentThread() !== worker) {
                runCatching { worker.join(STOP_JOIN_TIMEOUT_MS) }
            }
        }

        private fun cleanupOnce() {
            if (!cleaned.compareAndSet(false, true)) return
            runCatching { sink?.stop() }
            runCatching { sink?.release() }
            runCatching { restoreAudio?.invoke() }
        }

        private fun runPlayback() {
            var completed = false
            var completedEndpointId: Int? = null
            var errorMessage: String? = null
            try {
                if (cancelled.get()) return
                when (val prep = backend.prepare(route, cancelled, cancelSignal)) {
                    is SpeakerSessionPrep.Failed -> {
                        if (!cancelled.get()) errorMessage = prep.reason
                        return
                    }
                    is SpeakerSessionPrep.Ready -> {
                        sink = prep.sink
                        restoreAudio = prep.restore
                        if (cancelled.get()) return
                        val activeSink = prep.sink
                        if (!activeSink.play()) {
                            if (!cancelled.get()) errorMessage = AppStrings.get(S.media_speaker_test_play_failed)
                            return
                        }
                        val pcm = pcmSupplier()
                        if (pcm.isEmpty()) {
                            if (!cancelled.get()) errorMessage = AppStrings.get(S.media_speaker_test_empty_pcm)
                            return
                        }
                        runCatching { Log.i(TAG, "[SettingsSpeaker] started route=$route samples=${pcm.size}") }

                        var offset = 0
                        var zeroWrites = 0
                        var observedEndpoint = prep.fallbackEndpointId
                        while (offset < pcm.size && !cancelled.get()) {
                            val toWrite = minOf(CHUNK_SAMPLES, pcm.size - offset)
                            val written = activeSink.write(pcm, offset, toWrite)
                            if (written < 0) {
                                if (!cancelled.get()) {
                                    errorMessage = AppStrings.get(S.media_speaker_test_write_failed, written)
                                }
                                return
                            }
                            if (written == 0) {
                                if (++zeroWrites > MAX_ZERO_WRITES) {
                                    if (!cancelled.get()) errorMessage = AppStrings.get(S.media_speaker_test_write_timeout)
                                    return
                                }
                                if (!sleepUnlessCancelled(10L)) return
                                continue
                            }
                            zeroWrites = 0
                            offset += written
                            if (observedEndpoint == null || offset == written) {
                                activeSink.routedDeviceId()?.let { observedEndpoint = it }
                            }
                        }
                        if (cancelled.get()) return

                        val drainDeadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(prep.drainTimeoutMs)
                        while (!cancelled.get() &&
                            activeSink.playbackHeadFrames() < pcm.size &&
                            System.nanoTime() < drainDeadline
                        ) {
                            activeSink.routedDeviceId()?.let { observedEndpoint = it }
                            if (!sleepUnlessCancelled(20L)) return
                        }
                        if (cancelled.get()) return
                        activeSink.routedDeviceId()?.let { observedEndpoint = it }
                        completed = true
                        completedEndpointId = observedEndpoint
                    }
                }
            } catch (t: Throwable) {
                if (!cancelled.get()) {
                    errorMessage = AppStrings.get(
                        S.media_speaker_test_error,
                        t.message ?: t.javaClass.simpleName
                    )
                }
            } finally {
                cleanupOnce()
                synchronized(sessionLock) {
                    if (activeSession === this) activeSession = null
                }
                runCatching { Log.i(TAG, "[SettingsSpeaker] stopped route=$route completed=$completed") }
                if (!cancelled.get()) {
                    if (completed) {
                        onCompleted(completedEndpointId)
                    } else {
                        errorMessage?.let(onError)
                    }
                }
            }
        }

        private fun sleepUnlessCancelled(ms: Long): Boolean {
            if (cancelled.get()) return false
            return try {
                !cancelSignal.await(ms, TimeUnit.MILLISECONDS) && !cancelled.get()
            } catch (_: InterruptedException) {
                false
            }
        }
    }

    companion object {
        private const val TAG = "CohavoraE2E"
        const val SAMPLE_RATE = 48_000
        internal const val DEFAULT_AMPLITUDE = 0.28
        internal const val FIRST_TONE_HZ = 440.0
        internal const val SECOND_TONE_HZ = 660.0
        internal const val FIRST_TONE_MS = 600
        internal const val GAP_MS = 150
        internal const val SECOND_TONE_MS = 650
        internal const val FADE_MS = 25
        internal const val TOTAL_DURATION_MS = FIRST_TONE_MS + GAP_MS + SECOND_TONE_MS
        private const val CHUNK_SAMPLES = SAMPLE_RATE / 25 // 40ms
        private const val MAX_ZERO_WRITES = 50
        private const val STOP_JOIN_TIMEOUT_MS = 800L

        /**
         * Synthesizes a gentle dual-tone test PCM with half-cosine fade-in/fade-out (440Hz 600ms + 150ms silence + 660Hz 650ms, total 1.4s).
         */
        internal fun synthesizeTestTonePcm(
            sampleRate: Int = SAMPLE_RATE,
            amplitude: Double = DEFAULT_AMPLITUDE
        ): ShortArray {
            if (sampleRate <= 0) return ShortArray(0)
            val clampedAmp = amplitude.coerceIn(0.0, 0.95)
            val firstSamples = sampleRate * FIRST_TONE_MS / 1000
            val gapSamples = sampleRate * GAP_MS / 1000
            val secondSamples = sampleRate * SECOND_TONE_MS / 1000
            val pcm = ShortArray(firstSamples + gapSamples + secondSamples)
            if (clampedAmp == 0.0) return pcm

            writeToneSegment(pcm, 0, firstSamples, sampleRate, FIRST_TONE_HZ, clampedAmp)
            writeToneSegment(pcm, firstSamples + gapSamples, secondSamples, sampleRate, SECOND_TONE_HZ, clampedAmp)
            return pcm
        }

        private fun writeToneSegment(
            dst: ShortArray,
            offset: Int,
            count: Int,
            sampleRate: Int,
            frequencyHz: Double,
            amplitude: Double
        ) {
            if (count <= 0) return
            val fadeSamples = minOf(sampleRate * FADE_MS / 1000, count / 2)
            val twoPiFreqOverRate = 2.0 * PI * frequencyHz / sampleRate.toDouble()
            for (i in 0 until count) {
                val env = when {
                    fadeSamples > 1 && i < fadeSamples ->
                        0.5 * (1.0 - cos(PI * i.toDouble() / (fadeSamples - 1).toDouble()))
                    fadeSamples > 1 && i >= count - fadeSamples ->
                        0.5 * (1.0 - cos(PI * (count - 1 - i).toDouble() / (fadeSamples - 1).toDouble()))
                    fadeSamples == 1 && (i == 0 || i == count - 1) -> 0.0
                    else -> 1.0
                }
                val sample = sin(twoPiFreqOverRate * i.toDouble()) * amplitude * env * Short.MAX_VALUE
                dst[offset + i] = sample.roundToInt()
                    .coerceIn(Short.MIN_VALUE.toInt(), Short.MAX_VALUE.toInt())
                    .toShort()
            }
        }
    }
}
