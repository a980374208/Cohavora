// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.network.SafeLogRedactor
import com.cohavora.kernel.LocalMeetingRecorderNative
import java.io.Closeable
import java.io.File
import java.io.IOException
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.locks.ReentrantReadWriteLock
import kotlin.concurrent.withLock

data class LocalRecordingResult(
    val file: File,
    val durationMs: Long,
    val bytesWritten: Long,
    val completed: Boolean = true
)

/**
 * Local meeting PCM16 mixed WAV recorder:
 * - Does not allocate a second AudioRecord hardware channel, avoiding conflicts with VOICE_COMMUNICATION call capture;
 * - Reuses the shared pure C++ cohavora_business_core mixing and WAV writer core uniformly via LocalMeetingRecorderNative;
 * - Supports automatic file rotation (retaining the latest 10 files by default), pause/resume, and patching the standard 44-byte RIFF/WAVE header on stop or error.
 */
class LocalMeetingRecorder private constructor(
    private val maxRetainedFiles: Int,
    private val clockMs: () -> Long,
    private val backend: RecorderBackend
) : Closeable {

    constructor(
        maxRetainedFiles: Int = 10,
        clockMs: () -> Long = System::currentTimeMillis
    ) : this(maxRetainedFiles, clockMs, createDefaultBackend(DefaultNativeBridge))

    internal data class BackendSnapshot(
        val state: Int = LocalMeetingRecorderNative.STATE_IDLE,
        val durationMs: Long = 0L,
        val bytesWritten: Long = 0L,
        val droppedSamples: Long = 0L,
        val lastError: String? = null
    )

    internal interface NativeBridge {
        fun create(): Long
        fun destroy(handle: Long)
        fun tryStart(handle: Long, filePath: String, enableBackgroundThread: Boolean, frameMs: Int): Boolean
        fun pause(handle: Long): Boolean
        fun resume(handle: Long): Boolean
        fun feedLocalPcm(handle: Long, pcm: ShortArray, length: Int, sampleRate: Int, channels: Int)
        fun feedRemotePcm(
            handle: Long,
            sourceKey: String,
            pcm: ShortArray,
            length: Int,
            sampleRate: Int,
            channels: Int
        )
        fun flushPendingFrames(handle: Long, maxFrames: Int): Int
        fun snapshot(handle: Long): Array<Any?>?
        fun stop(handle: Long): Array<Any?>?
    }

    internal interface RecorderBackend {
        val isNative: Boolean
        fun start(file: File, enableBackgroundThread: Boolean, frameMs: Int)
        fun pause(): Boolean
        fun resume(): Boolean
        fun feedLocalPcm(pcm: ShortArray, sampleRate: Int, channels: Int)
        fun feedRemotePcm(sourceKey: String, pcm: ShortArray, sampleRate: Int, channels: Int)
        fun flushPendingFrames(maxFrames: Int): Int
        fun snapshot(): BackendSnapshot
        fun stop(): BackendSnapshot
    }

    private object DefaultNativeBridge : NativeBridge {
        override fun create(): Long = LocalMeetingRecorderNative.nativeCreate()
        override fun destroy(handle: Long) = LocalMeetingRecorderNative.nativeDestroy(handle)
        override fun tryStart(
            handle: Long,
            filePath: String,
            enableBackgroundThread: Boolean,
            frameMs: Int
        ): Boolean = LocalMeetingRecorderNative.nativeTryStart(handle, filePath, enableBackgroundThread, frameMs)

        override fun pause(handle: Long): Boolean = LocalMeetingRecorderNative.nativePause(handle)
        override fun resume(handle: Long): Boolean = LocalMeetingRecorderNative.nativeResume(handle)

        override fun feedLocalPcm(handle: Long, pcm: ShortArray, length: Int, sampleRate: Int, channels: Int) {
            LocalMeetingRecorderNative.nativeFeedLocalPcm(handle, pcm, length, sampleRate, channels)
        }

        override fun feedRemotePcm(
            handle: Long,
            sourceKey: String,
            pcm: ShortArray,
            length: Int,
            sampleRate: Int,
            channels: Int
        ) {
            LocalMeetingRecorderNative.nativeFeedRemotePcm(handle, sourceKey, pcm, length, sampleRate, channels)
        }

        override fun flushPendingFrames(handle: Long, maxFrames: Int): Int =
            LocalMeetingRecorderNative.nativeFlushPendingFrames(handle, maxFrames)

        override fun snapshot(handle: Long): Array<Any?>? =
            LocalMeetingRecorderNative.nativeSnapshot(handle)

        override fun stop(handle: Long): Array<Any?>? =
            LocalMeetingRecorderNative.nativeStop(handle)
    }

    private class NativeRecorderBackend(
        private val bridge: NativeBridge
    ) : RecorderBackend {
        override val isNative: Boolean = true

        private val lifecycleLock = Any()
        private val handleLock = ReentrantReadWriteLock()
        private val acceptingAudio = AtomicBoolean(false)

        @Volatile
        private var nativeHandle: Long = 0L

        @Volatile
        private var lastSnapshot: BackendSnapshot = BackendSnapshot()

        override fun start(file: File, enableBackgroundThread: Boolean, frameMs: Int) {
            synchronized(lifecycleLock) {
                if (nativeHandle != 0L) {
                    stop()
                }
                val h = bridge.create()
                if (h == 0L) {
                    val err = "Failed to allocate native local meeting recorder"
                    lastSnapshot = BackendSnapshot(
                        state = LocalMeetingRecorderNative.STATE_ERROR,
                        lastError = err
                    )
                    throw IOException(err)
                }
                try {
                    if (!bridge.tryStart(h, file.absolutePath, enableBackgroundThread, frameMs)) {
                        val detail = bridge.snapshot(h)?.getOrNull(1) as? String
                        throw IOException(detail?.takeIf { it.isNotBlank() } ?: "Failed to start local meeting recorder")
                    }
                } catch (t: Throwable) {
                    runCatching { bridge.destroy(h) }
                    lastSnapshot = BackendSnapshot(
                        state = LocalMeetingRecorderNative.STATE_ERROR,
                        lastError = t.message ?: t.javaClass.simpleName
                    )
                    throw t
                }
                handleLock.writeLock().withLock {
                    nativeHandle = h
                }
                acceptingAudio.set(true)
                lastSnapshot = BackendSnapshot(state = LocalMeetingRecorderNative.STATE_RECORDING)
            }
        }

        override fun pause(): Boolean = synchronized(lifecycleLock) {
            val h = nativeHandle
            if (h == 0L) return false
            val ok = bridge.pause(h)
            if (ok) {
                acceptingAudio.set(false)
                lastSnapshot = parseSnapshot(bridge.snapshot(h))
            }
            ok
        }

        override fun resume(): Boolean = synchronized(lifecycleLock) {
            val h = nativeHandle
            if (h == 0L) return false
            val ok = bridge.resume(h)
            if (ok) {
                acceptingAudio.set(true)
                lastSnapshot = parseSnapshot(bridge.snapshot(h))
            }
            ok
        }

        override fun feedLocalPcm(pcm: ShortArray, sampleRate: Int, channels: Int) {
            if (!acceptingAudio.get() || pcm.isEmpty() || sampleRate <= 0 || channels <= 0) return
            handleLock.readLock().withLock {
                val h = nativeHandle
                if (h != 0L && acceptingAudio.get()) {
                    bridge.feedLocalPcm(h, pcm, pcm.size, sampleRate, channels)
                }
            }
        }

        override fun feedRemotePcm(sourceKey: String, pcm: ShortArray, sampleRate: Int, channels: Int) {
            if (!acceptingAudio.get() || sourceKey.isBlank() || pcm.isEmpty() || sampleRate <= 0 || channels <= 0) return
            handleLock.readLock().withLock {
                val h = nativeHandle
                if (h != 0L && acceptingAudio.get()) {
                    bridge.feedRemotePcm(h, sourceKey, pcm, pcm.size, sampleRate, channels)
                }
            }
        }

        override fun flushPendingFrames(maxFrames: Int): Int {
            if (maxFrames <= 0) return 0
            return handleLock.readLock().withLock {
                val h = nativeHandle
                if (h != 0L) bridge.flushPendingFrames(h, maxFrames) else 0
            }
        }

        override fun snapshot(): BackendSnapshot {
            return handleLock.readLock().withLock {
                val h = nativeHandle
                if (h != 0L) {
                    parseSnapshot(bridge.snapshot(h)).also { lastSnapshot = it }
                } else {
                    lastSnapshot
                }
            }
        }

        override fun stop(): BackendSnapshot = synchronized(lifecycleLock) {
            acceptingAudio.set(false)
            val h = nativeHandle
            if (h == 0L) {
                return lastSnapshot
            }
            // Finalize C++ recorder before acquiring writeLock so any in-flight feed exits immediately.
            val finalSnap = runCatching { parseSnapshot(bridge.stop(h), finalizing = true) }
                .getOrElse { ex ->
                    BackendSnapshot(
                        state = LocalMeetingRecorderNative.STATE_ERROR,
                        lastError = ex.message ?: ex.javaClass.simpleName
                    )
                }
            handleLock.writeLock().withLock {
                nativeHandle = 0L
            }
            runCatching { bridge.destroy(h) }
            lastSnapshot = finalSnap
            finalSnap
        }

        private fun parseSnapshot(raw: Array<Any?>?, finalizing: Boolean = false): BackendSnapshot {
            val scalars = raw?.getOrNull(0) as? LongArray
            val err = (raw?.getOrNull(1) as? String)?.takeIf { it.isNotEmpty() }
            return if (raw != null && raw.size >= 2 && scalars != null && scalars.size >= 4) {
                BackendSnapshot(
                    state = scalars[0].toInt(),
                    durationMs = maxOf(0L, scalars[1]),
                    bytesWritten = maxOf(0L, scalars[2]),
                    droppedSamples = maxOf(0L, scalars[3]),
                    lastError = err
                )
            } else if (finalizing) {
                // A cached progress report cannot attest that the WAV header was finalized.
                lastSnapshot.copy(
                    state = LocalMeetingRecorderNative.STATE_ERROR,
                    lastError = err ?: "Failed to finalize local meeting recorder"
                )
            } else {
                lastSnapshot.copy(lastError = err ?: lastSnapshot.lastError)
            }
        }
    }

    private val stateLock = Any()
    private val active = AtomicBoolean(false)

    private var currentFile: File? = null
    private var paused: Boolean = false
    private var accumulatedWallMs: Long = 0L
    private var resumedAtMs: Long = 0L
    private var fileSeq: Long = 0L
    private var lastErrorMessage: String? = null

    internal fun isUsingNativeBackend(): Boolean = backend.isNative

    fun isActive(): Boolean = active.get()

    fun hasWriteError(): Boolean = active.get() && backend.snapshot().state == LocalMeetingRecorderNative.STATE_ERROR

    fun isPaused(): Boolean = synchronized(stateLock) { active.get() && paused }

    fun lastError(): String? = synchronized(stateLock) {
        lastErrorMessage ?: backend.snapshot().lastError
    }

    fun elapsedSeconds(): Long {
        if (!active.get()) return 0L
        val wallMs = synchronized(stateLock) {
            if (!active.get()) {
                0L
            } else if (paused) {
                accumulatedWallMs
            } else {
                accumulatedWallMs + maxOf(0L, clockMs() - resumedAtMs)
            }
        }
        val audioSec = backend.snapshot().bytesWritten / BYTE_RATE.toLong()
        return maxOf(wallMs / 1000L, audioSec)
    }

    fun start(recordingsDir: File, meetingCode: String = ""): File =
        startInternal(recordingsDir, meetingCode, enableBackgroundTimer = true)

    internal fun startForTesting(recordingsDir: File, meetingCode: String = "", enableTimer: Boolean = false): File =
        startInternal(recordingsDir, meetingCode, enableBackgroundTimer = enableTimer)

    private fun startInternal(recordingsDir: File, meetingCode: String, enableBackgroundTimer: Boolean): File {
        stop()
        synchronized(stateLock) {
            recordingsDir.mkdirs()

            val safeCode = SafeLogRedactor.redactText(
                meetingCode.substringBefore('?').substringBefore('#')
            )
                .replace(Regex("[^A-Za-z0-9_-]"), "")
                .take(24)
                .ifBlank { "meeting" }
            val stamp = SimpleDateFormat("yyyyMMdd-HHmmss-SSS", Locale.US).format(Date(clockMs()))
            var targetFile = File(recordingsDir, "cohavora-rec-$stamp-$safeCode.wav")
            if (targetFile.exists()) {
                targetFile = File(recordingsDir, "cohavora-rec-$stamp-$safeCode-${++fileSeq}.wav")
            }

            try {
                backend.start(targetFile, enableBackgroundTimer, FRAME_MS)
            } catch (ex: Throwable) {
                lastErrorMessage = ex.message ?: ex.javaClass.simpleName
                currentFile = null
                paused = false
                active.set(false)
                throw ex
            }

            pruneOldRecordings(
                recordingsDir,
                keepCount = maxOf(0, maxRetainedFiles - 1),
                excludeFile = targetFile
            )

            currentFile = targetFile
            paused = false
            accumulatedWallMs = 0L
            resumedAtMs = clockMs()
            lastErrorMessage = null
            active.set(true)
            return targetFile
        }
    }

    fun pause(): Boolean = synchronized(stateLock) {
        if (!active.get() || paused) return false
        if (!backend.pause()) return false
        accumulatedWallMs += maxOf(0L, clockMs() - resumedAtMs)
        paused = true
        true
    }

    fun resume(): Boolean = synchronized(stateLock) {
        if (!active.get() || !paused) return false
        if (!backend.resume()) return false
        resumedAtMs = clockMs()
        paused = false
        true
    }

    fun feedLocalPcm(pcm: ShortArray, sampleRate: Int, channels: Int) {
        if (!active.get() || pcm.isEmpty() || sampleRate <= 0 || channels <= 0) return
        backend.feedLocalPcm(pcm, sampleRate, channels)
    }

    fun feedRemotePcm(sourceKey: String, pcm: ShortArray, sampleRate: Int, channels: Int) {
        if (!active.get() || sourceKey.isBlank() || pcm.isEmpty() || sampleRate <= 0 || channels <= 0) return
        backend.feedRemotePcm(sourceKey, pcm, sampleRate, channels)
    }

    internal fun flushPendingFrameForTesting(maxFrames: Int = 64): Int =
        backend.flushPendingFrames(maxFrames)

    fun stop(): LocalRecordingResult? {
        if (!active.getAndSet(false)) {
            return null
        }
        synchronized(stateLock) {
            val file = currentFile
            val wallDurationMs = if (paused) {
                accumulatedWallMs
            } else {
                accumulatedWallMs + maxOf(0L, clockMs() - resumedAtMs)
            }
            val finalSnap = backend.stop()
            lastErrorMessage = finalSnap.lastError
            currentFile = null
            paused = false
            accumulatedWallMs = 0L
            resumedAtMs = 0L
            if (file == null) {
                return null
            }
            val totalBytes = finalSnap.bytesWritten
            val audioDurationMs = maxOf(finalSnap.durationMs, (totalBytes * 1000L) / BYTE_RATE.toLong())
            return LocalRecordingResult(
                file = file,
                durationMs = maxOf(wallDurationMs, audioDurationMs),
                bytesWritten = totalBytes,
                completed = finalSnap.state == LocalMeetingRecorderNative.STATE_COMPLETED && finalSnap.lastError.isNullOrEmpty()
            )
        }
    }

    override fun close() {
        stop()
    }

    private fun pruneOldRecordings(dir: File, keepCount: Int, excludeFile: File? = null) {
        val excludedName = excludeFile?.name
        val existing = dir.listFiles { f ->
            f.isFile &&
                f.name.endsWith(".wav", ignoreCase = true) &&
                (excludedName == null || f.name != excludedName)
        }
            ?.sortedByDescending { it.lastModified() }
            ?: return
        if (existing.size > keepCount) {
            existing.drop(keepCount).forEach { runCatching { it.delete() } }
        }
    }

    companion object {
        const val TARGET_SAMPLE_RATE = 48_000
        const val TARGET_CHANNELS = 1
        const val BITS_PER_SAMPLE = 16
        const val BYTE_RATE = TARGET_SAMPLE_RATE * TARGET_CHANNELS * (BITS_PER_SAMPLE / 8)
        const val FRAME_MS = 10
        const val FRAME_SAMPLES = TARGET_SAMPLE_RATE * FRAME_MS / 1000
        const val WAV_HEADER_BYTES = 44

        private fun createDefaultBackend(bridge: NativeBridge): RecorderBackend {
            val probe = bridge.create()
            check(probe != 0L) { "Failed to initialize native LocalMeetingRecorder" }
            runCatching { bridge.destroy(probe) }
            return NativeRecorderBackend(bridge)
        }

        internal fun createForTesting(
            maxRetainedFiles: Int = 10,
            clockMs: () -> Long = System::currentTimeMillis,
            nativeBridge: NativeBridge? = null
        ): LocalMeetingRecorder = LocalMeetingRecorder(
            maxRetainedFiles = maxRetainedFiles,
            clockMs = clockMs,
            backend = createDefaultBackend(nativeBridge ?: DefaultNativeBridge)
        )
    }
}
