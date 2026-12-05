// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioFocusRequest
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import androidx.annotation.RequiresApi
import com.cohavora.core.model.AppStrings
import java.util.concurrent.Executor

// AOSP @SystemApi constant AUDIOFOCUS_LOSS_TRANSIENT_EXCLUSIVE has value -4 and is not exposed in public compileSdk 35
private const val AUDIOFOCUS_LOSS_TRANSIENT_EXCLUSIVE_CODE = -4

sealed class AudioInterruptionEvent {
    data class Interrupted(val reason: String, val transient: Boolean) : AudioInterruptionEvent()
    data class Resumed(val reason: String) : AudioInterruptionEvent()
    data object Ducked : AudioInterruptionEvent()
}

/**
 * Pure state machine: reconciles AudioManager audio focus callbacks with system Telecom call/ring mode transitions to prevent duplicate notifications and premature resume.
 */
internal class AudioFocusPolicy {
    var interruptedByFocus: Boolean = false
        private set
    var interruptedByTelecomMode: Boolean = false
        private set
    var lastWasTransient: Boolean = true
        private set

    val isInterrupted: Boolean
        get() = interruptedByFocus || interruptedByTelecomMode

    fun onAudioFocusChange(focusChange: Int): AudioInterruptionEvent? {
        return when (focusChange) {
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT,
            AUDIOFOCUS_LOSS_TRANSIENT_EXCLUSIVE_CODE -> {
                val wasInterrupted = isInterrupted
                interruptedByFocus = true
                lastWasTransient = true
                if (!wasInterrupted) {
                    AudioInterruptionEvent.Interrupted(AppStrings.get(S.media_audio_focus_lost_transient), transient = true)
                } else {
                    null
                }
            }
            AudioManager.AUDIOFOCUS_LOSS -> {
                val wasInterrupted = isInterrupted
                interruptedByFocus = true
                lastWasTransient = false
                if (!wasInterrupted) {
                    AudioInterruptionEvent.Interrupted(AppStrings.get(S.media_audio_focus_lost_permanent), transient = false)
                } else {
                    null
                }
            }
            AudioManager.AUDIOFOCUS_GAIN -> {
                if (!interruptedByFocus) return null
                interruptedByFocus = false
                if (!interruptedByTelecomMode) {
                    AudioInterruptionEvent.Resumed(AppStrings.get(S.media_audio_focus_resumed))
                } else {
                    null
                }
            }
            AudioManager.AUDIOFOCUS_LOSS_TRANSIENT_CAN_DUCK -> AudioInterruptionEvent.Ducked
            else -> null
        }
    }

    fun onAudioModeChanged(mode: Int): AudioInterruptionEvent? {
        return if (mode == AudioManager.MODE_IN_CALL || mode == AudioManager.MODE_RINGTONE) {
            val wasInterrupted = isInterrupted
            interruptedByTelecomMode = true
            lastWasTransient = true
            if (!wasInterrupted) {
                AudioInterruptionEvent.Interrupted(AppStrings.get(S.media_audio_focus_telecom_active), transient = true)
            } else {
                null
            }
        } else {
            if (!interruptedByTelecomMode) return null
            interruptedByTelecomMode = false
            if (!interruptedByFocus) {
                AudioInterruptionEvent.Resumed(AppStrings.get(S.media_audio_focus_telecom_ended))
            } else {
                null
            }
        }
    }

    fun reset() {
        interruptedByFocus = false
        interruptedByTelecomMode = false
        lastWasTransient = true
    }
}

/**
 * Encapsulates Android AudioFocus requests and system call-mode change listeners to automatically pause and resume in-meeting audio during incoming system calls or media focus preemption.
 */
class AudioFocusController(context: Context) {
    private val audioManager = context.applicationContext.getSystemService(Context.AUDIO_SERVICE) as AudioManager
    private val mainHandler = Handler(Looper.getMainLooper())
    private val policy = AudioFocusPolicy()

    private var eventListener: ((AudioInterruptionEvent) -> Unit)? = null
    private var legacyFocusListener: AudioManager.OnAudioFocusChangeListener? = null
    private var focusRequestO: Any? = null
    private var modeListenerS: Any? = null

    private val focusChangeListener = AudioManager.OnAudioFocusChangeListener { focusChange ->
        val (listener, event) = synchronized(this) {
            eventListener to policy.onAudioFocusChange(focusChange)
        }
        if (listener != null && event != null) {
            listener(event)
        }
    }

    fun acquire(onEvent: (AudioInterruptionEvent) -> Unit): Boolean {
        val (result, initialEvent) = synchronized(this) {
            abandonLocked()
            eventListener = onEvent

            val grantedResult: Int = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
                val req = Api26AudioFocusHelper.buildRequest(focusChangeListener, mainHandler)
                focusRequestO = req
                runCatching { audioManager.requestAudioFocus(req) }
                    .getOrDefault(AudioManager.AUDIOFOCUS_REQUEST_FAILED)
            } else {
                legacyFocusListener = focusChangeListener
                @Suppress("DEPRECATION")
                runCatching {
                    audioManager.requestAudioFocus(
                        focusChangeListener,
                        AudioManager.STREAM_VOICE_CALL,
                        AudioManager.AUDIOFOCUS_GAIN
                    )
                }.getOrDefault(AudioManager.AUDIOFOCUS_REQUEST_FAILED)
            }

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                val registered = Api31ModeHelper.register(audioManager, mainHandler) { mode ->
                    val (cb, modeEv) = synchronized(this@AudioFocusController) {
                        eventListener to policy.onAudioModeChanged(mode)
                    }
                    if (cb != null && modeEv != null) {
                        cb(modeEv)
                    }
                }
                modeListenerS = registered
            }

            val currentMode = runCatching { audioManager.mode }.getOrDefault(AudioManager.MODE_NORMAL)
            val initEv = policy.onAudioModeChanged(currentMode)
                ?: if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
                    grantedResult == AudioManager.AUDIOFOCUS_REQUEST_DELAYED
                ) {
                    policy.onAudioFocusChange(AudioManager.AUDIOFOCUS_LOSS_TRANSIENT)
                } else {
                    null
                }
            (grantedResult == AudioManager.AUDIOFOCUS_REQUEST_GRANTED) to initEv
        }

        if (initialEvent != null) {
            onEvent(initialEvent)
        }
        return result
    }

    fun abandon() {
        synchronized(this) {
            abandonLocked()
        }
    }

    private fun abandonLocked() {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            modeListenerS?.let { Api31ModeHelper.unregister(audioManager, it) }
        }
        modeListenerS = null

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            (focusRequestO as? AudioFocusRequest)?.let { req ->
                runCatching { audioManager.abandonAudioFocusRequest(req) }
            }
        } else {
            legacyFocusListener?.let { l ->
                @Suppress("DEPRECATION")
                runCatching { audioManager.abandonAudioFocus(l) }
            }
        }
        focusRequestO = null
        legacyFocusListener = null
        eventListener = null
        policy.reset()
    }

    @RequiresApi(Build.VERSION_CODES.O)
    private object Api26AudioFocusHelper {
        fun buildRequest(
            listener: AudioManager.OnAudioFocusChangeListener,
            handler: Handler
        ): AudioFocusRequest {
            val attrs = AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_VOICE_COMMUNICATION)
                .setContentType(AudioAttributes.CONTENT_TYPE_SPEECH)
                .build()
            return AudioFocusRequest.Builder(AudioManager.AUDIOFOCUS_GAIN)
                .setAudioAttributes(attrs)
                .setAcceptsDelayedFocusGain(true)
                .setWillPauseWhenDucked(false)
                .setOnAudioFocusChangeListener(listener, handler)
                .build()
        }
    }

    @RequiresApi(Build.VERSION_CODES.S)
    private object Api31ModeHelper {
        fun register(
            audioManager: AudioManager,
            handler: Handler,
            onModeChanged: (Int) -> Unit
        ): AudioManager.OnModeChangedListener? {
            val listener = AudioManager.OnModeChangedListener { mode -> onModeChanged(mode) }
            val executor = Executor { r -> handler.post(r) }
            return if (runCatching { audioManager.addOnModeChangedListener(executor, listener); true }.getOrDefault(false)) {
                listener
            } else {
                null
            }
        }

        fun unregister(audioManager: AudioManager, raw: Any) {
            val listener = raw as? AudioManager.OnModeChangedListener ?: return
            runCatching { audioManager.removeOnModeChangedListener(listener) }
        }
    }
}
