// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.Context
import android.media.AudioAttributes
import android.media.AudioManager
import android.media.Ringtone
import android.media.RingtoneManager
import android.media.ToneGenerator
import android.os.Build
import android.os.Handler
import android.os.Looper

/**
 * 1v1 outgoing/incoming call ringtone controller:
 * - Uses the system default ringtone for incoming calls (respects silent/vibrate modes, playing only in normal ringer mode);
 * - Plays a gentle periodic ringback tone via ToneGenerator for outgoing calls;
 * - Guarantees idempotent release of system audio resources on component disposal or call state transitions.
 */
class CallRingtonePlayer(context: Context) {
    private val appContext = context.applicationContext
    private val mainHandler = Handler(Looper.getMainLooper())
    private var ringtone: Ringtone? = null
    private var toneGenerator: ToneGenerator? = null
    private var ringbackRunnable: Runnable? = null

    fun startIncoming() {
        stop()
        val audioManager = appContext.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
        if (audioManager != null && audioManager.ringerMode != AudioManager.RINGER_MODE_NORMAL) {
            return
        }
        runCatching {
            val uri = RingtoneManager.getDefaultUri(RingtoneManager.TYPE_RINGTONE)
                ?: RingtoneManager.getDefaultUri(RingtoneManager.TYPE_NOTIFICATION)
                ?: return
            val r = RingtoneManager.getRingtone(appContext, uri) ?: return
            r.audioAttributes = AudioAttributes.Builder()
                .setUsage(AudioAttributes.USAGE_NOTIFICATION_RINGTONE)
                .setContentType(AudioAttributes.CONTENT_TYPE_SONIFICATION)
                .build()
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
                r.isLooping = true
            }
            r.play()
            ringtone = r
        }
    }

    fun startOutgoing() {
        stop()
        val audioManager = appContext.getSystemService(Context.AUDIO_SERVICE) as? AudioManager
        if (audioManager != null && audioManager.ringerMode == AudioManager.RINGER_MODE_SILENT) {
            return
        }
        runCatching {
            val gen = ToneGenerator(AudioManager.STREAM_VOICE_CALL, 35)
            toneGenerator = gen
            val task = object : Runnable {
                override fun run() {
                    if (toneGenerator !== gen) return
                    runCatching { gen.startTone(ToneGenerator.TONE_SUP_RINGTONE, 900) }
                    mainHandler.postDelayed(this, 2600L)
                }
            }
            ringbackRunnable = task
            mainHandler.post(task)
        }
    }

    fun stop() {
        ringbackRunnable?.let { mainHandler.removeCallbacks(it) }
        ringbackRunnable = null
        runCatching { ringtone?.stop() }
        ringtone = null
        runCatching { toneGenerator?.stopTone() }
        runCatching { toneGenerator?.release() }
        toneGenerator = null
    }
}
