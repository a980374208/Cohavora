// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import com.cohavora.kernel.OfflineAsrNative
import java.io.File
import java.io.InterruptedIOException
import java.util.concurrent.Executor
import java.util.concurrent.LinkedBlockingQueue
import java.util.concurrent.RejectedExecutionException
import java.util.concurrent.ThreadPoolExecutor
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger

internal class OfflineMeetingSpeech(
    private val context: Context,
    private val onReady: () -> Unit,
    private val onCaption: (Caption) -> Unit,
    private val onFailure: () -> Unit,
) : AutoCloseable {
    data class Caption(
        val speaker: String,
        val track: String,
        val id: String,
        val text: String,
        val language: String,
        val final: Boolean,
    )

    internal interface NativeBridge {
        fun setRuntimeSearchDir(dir: String)
        fun isBackendAvailable(): Boolean
        fun create(
            modelPath: String,
            language: String,
            partialThrottleMs: Long,
            listener: OfflineAsrNative.CaptionListener,
        ): Long
        fun waitUntilReady(handle: Long): Boolean
        fun offerPcm(
            handle: Long,
            speaker: String,
            track: String,
            pcm: ShortArray,
            sampleRate: Int,
            channels: Int,
        ): Boolean
        fun stop(handle: Long)
        fun destroy(handle: Long)
    }

    private object DefaultNativeBridge : NativeBridge {
        override fun setRuntimeSearchDir(dir: String) =
            OfflineAsrNative.nativeSetRuntimeSearchDir(dir)

        override fun isBackendAvailable(): Boolean =
            OfflineAsrNative.nativeIsBackendAvailable()

        override fun create(
            modelPath: String,
            language: String,
            partialThrottleMs: Long,
            listener: OfflineAsrNative.CaptionListener,
        ): Long = OfflineAsrNative.nativeCreate(modelPath, language, partialThrottleMs, listener)

        override fun waitUntilReady(handle: Long): Boolean =
            OfflineAsrNative.nativeWaitUntilReady(handle)

        override fun offerPcm(
            handle: Long,
            speaker: String,
            track: String,
            pcm: ShortArray,
            sampleRate: Int,
            channels: Int,
        ): Boolean = OfflineAsrNative.nativeOfferPcm(handle, speaker, track, pcm, sampleRate, channels)

        override fun stop(handle: Long) = OfflineAsrNative.nativeStop(handle)

        override fun destroy(handle: Long) = OfflineAsrNative.nativeDestroy(handle)
    }

    private enum class State {
        BUFFERING,
        LIVE,
        CLOSED,
    }

    private data class PendingPcm(
        val speaker: String,
        val track: String,
        val pcm: ShortArray,
        val rate: Int,
        val channels: Int,
    )

    private var bridge: NativeBridge = DefaultNativeBridge
    private var provisioner: () -> Pair<File, String> = ::provision
    private var cleanupExecutor: Executor = defaultCleanupExecutor

    private val closed = AtomicBoolean()
    private val handleLock = Any()
    private val prebuffer = ArrayDeque<PendingPcm>()
    private var state: State = State.BUFFERING
    private var nativeHandle: Long = 0L
    private var activeNativeCalls: Int = 0
    private var destroyPending: Boolean = false
    private var stopDispatched: Boolean = false
    private val worker = Thread(::run, "cohavora-offline-asr")

    internal constructor(
        context: Context,
        onReady: () -> Unit,
        onCaption: (Caption) -> Unit,
        onFailure: () -> Unit,
        bridge: NativeBridge,
        provisioner: () -> Pair<File, String>,
        cleanupExecutor: Executor = defaultCleanupExecutor,
    ) : this(context, onReady, onCaption, onFailure) {
        this.bridge = bridge
        this.provisioner = provisioner
        this.cleanupExecutor = cleanupExecutor
    }

    fun start() = worker.start()

    private fun releaseNativeCall(handle: Long, inlineDestroy: Boolean) {
        val toDestroy: Long
        synchronized(handleLock) {
            if (activeNativeCalls > 0) {
                activeNativeCalls -= 1
            }
            if (activeNativeCalls == 0 && destroyPending && nativeHandle == handle) {
                nativeHandle = 0L
                toDestroy = handle
            } else {
                toDestroy = 0L
            }
        }
        if (toDestroy != 0L) {
            if (inlineDestroy) {
                bridge.destroy(toDestroy)
            } else {
                dispatchAsyncCleanup {
                    bridge.destroy(toDestroy)
                }
            }
        }
    }

    private fun dispatchAsyncCleanup(task: () -> Unit) {
        try {
            cleanupExecutor.execute(task)
        } catch (_: RejectedExecutionException) {
            Thread(task, "cohavora-offline-asr-close").apply {
                isDaemon = true
            }.start()
        }
    }

    private fun markClosedAndClaimStop(): Boolean {
        synchronized(handleLock) {
            state = State.CLOSED
            destroyPending = true
            prebuffer.clear()
            return if (!stopDispatched) {
                stopDispatched = true
                true
            } else {
                false
            }
        }
    }

    fun offer(speaker: String, track: String, pcm: ShortArray, rate: Int, channels: Int) {
        if (closed.get() || pcm.size !in 1..8192 || channels !in 1..2 || rate !in 8000..48000) {
            return
        }
        val targetHandle: Long
        synchronized(handleLock) {
            if (state == State.CLOSED || closed.get() || destroyPending) return
            when (state) {
                State.LIVE -> {
                    val h = nativeHandle
                    if (h == 0L) return
                    activeNativeCalls += 1
                    targetHandle = h
                }
                State.BUFFERING -> {
                    // Keep a bounded copy until prebuffer drain completes and state transitions to
                    // LIVE so cold-start frames are neither dropped nor reordered ahead of backlog.
                    while (prebuffer.size >= MAX_PREBUFFER_FRAMES) {
                        prebuffer.removeFirst()
                    }
                    prebuffer.addLast(PendingPcm(speaker, track, pcm.copyOf(), rate, channels))
                    return
                }
                State.CLOSED -> return
            }
        }
        try {
            bridge.offerPcm(targetHandle, speaker, track, pcm, rate, channels)
        } finally {
            releaseNativeCall(targetHandle, inlineDestroy = false)
        }
    }

    override fun close() {
        closed.set(true)
        worker.interrupt()
        val handleToStop: Long
        synchronized(handleLock) {
            state = State.CLOSED
            prebuffer.clear()
            destroyPending = true
            val h = nativeHandle
            if (h != 0L && !stopDispatched) {
                stopDispatched = true
                activeNativeCalls += 1
                handleToStop = h
            } else {
                handleToStop = 0L
            }
        }
        if (handleToStop != 0L) {
            dispatchAsyncCleanup {
                try {
                    bridge.stop(handleToStop)
                } finally {
                    releaseNativeCall(handleToStop, inlineDestroy = true)
                }
            }
        }
    }

    private fun run() {
        try {
            val runtimeDirs = NativePluginLocator.resolveAsrRuntimeDirs(context)
            bridge.setRuntimeSearchDir(runtimeDirs)
            if (!bridge.isBackendAvailable()) {
                if (!closed.get()) onFailure()
                return
            }
            val (path, language) = provisioner()
            if (closed.get()) return
            val listener = OfflineAsrNative.CaptionListener { speaker, track, segmentId, text, lang, isFinal ->
                if (!closed.get() && text.isNotBlank()) {
                    onCaption(Caption(speaker, track, segmentId, text, lang, isFinal))
                }
            }
            val created = bridge.create(
                path.absolutePath,
                language,
                350L,
                listener,
            )
            if (created == 0L) {
                if (!closed.get()) onFailure()
                return
            }
            val installed: Boolean
            synchronized(handleLock) {
                if (state != State.CLOSED && !closed.get() && !destroyPending) {
                    nativeHandle = created
                    activeNativeCalls += 1
                    installed = true
                } else {
                    prebuffer.clear()
                    installed = false
                }
            }
            if (!installed) {
                try {
                    bridge.stop(created)
                } finally {
                    bridge.destroy(created)
                }
                return
            }
            try {
                var wentLive = false
                while (true) {
                    val batch: List<PendingPcm>? = synchronized(handleLock) {
                        if (state == State.CLOSED || closed.get() || destroyPending) {
                            prebuffer.clear()
                            null
                        } else if (prebuffer.isEmpty()) {
                            state = State.LIVE
                            wentLive = true
                            emptyList()
                        } else {
                            val snapshot = prebuffer.toList()
                            prebuffer.clear()
                            snapshot
                        }
                    }
                    if (batch == null) return
                    if (batch.isEmpty()) break
                    for (item in batch) {
                        if (closed.get()) break
                        bridge.offerPcm(
                            created, item.speaker, item.track, item.pcm, item.rate, item.channels
                        )
                    }
                }
                if (!wentLive || closed.get()) return
                val ready = bridge.waitUntilReady(created)
                if (!ready) {
                    if (markClosedAndClaimStop()) {
                        bridge.stop(created)
                    }
                    if (!closed.get()) onFailure()
                    return
                }
                if (!closed.get()) onReady()
            } catch (_: Exception) {
                if (markClosedAndClaimStop()) {
                    try {
                        bridge.stop(created)
                    } catch (_: Exception) {
                        // Still proceed to releaseNativeCall in finally so native handle never leaks.
                    }
                }
                if (!closed.get()) onFailure()
            } finally {
                releaseNativeCall(created, inlineDestroy = true)
            }
        } catch (_: Exception) {
            if (!closed.get()) onFailure()
        }
    }

    private fun provision(): Pair<File, String> {
        val version = assetText(context, "id")
        val language = assetText(context, "language")
        require(version.matches(Regex("[a-zA-Z0-9_-]{1,64}")) && language.matches(Regex("[a-zA-Z0-9-]{1,32}")))
        val base = File(context.noBackupFilesDir, "meeting-asr")
        val model = File(base, version)
        synchronized(provisionLock) {
            if (!model.isDirectory) {
                check(base.isDirectory || base.mkdirs())
                val pending = File(base, "unpack-$version")
                try {
                    check(!pending.exists() || pending.deleteRecursively())
                    copyAssets("$ASSETS/model", pending)
                    check(pending.renameTo(model))
                } finally {
                    if (pending.exists()) pending.deleteRecursively()
                }
            }
        }
        return model to language
    }

    private fun copyAssets(path: String, output: File) {
        if (closed.get()) throw InterruptedIOException()
        val children = context.assets.list(path).orEmpty()
        if (children.isEmpty()) {
            context.assets.open(path).use { input -> output.outputStream().use { input.copyTo(it) } }
        } else {
            check(output.isDirectory || output.mkdirs())
            children.forEach { child -> copyAssets("$path/$child", File(output, child)) }
        }
    }

    companion object {
        private const val ASSETS = "meeting-asr"
        private const val MAX_PREBUFFER_FRAMES = 48
        private val provisionLock = Any()
        private val cleanupThreadSeq = AtomicInteger(1)

        // corePoolSize=4 with allowCoreThreadTimeOut(true) yields 0 idle threads and up to 4
        // concurrent daemon cleanup workers under LinkedBlockingQueue (unlike corePoolSize=0).
        private val defaultCleanupExecutor: Executor = ThreadPoolExecutor(
            4,
            4,
            30L,
            TimeUnit.SECONDS,
            LinkedBlockingQueue(),
        ) { runnable ->
            Thread(runnable, "cohavora-offline-asr-close-${cleanupThreadSeq.getAndIncrement()}").apply {
                isDaemon = true
            }
        }.apply {
            allowCoreThreadTimeOut(true)
        }

        fun available(context: Context): Boolean {
            val hasAssets = runCatching { assetText(context, "id").isNotBlank() }.getOrDefault(false)
            if (!hasAssets) return false
            OfflineAsrNative.nativeSetRuntimeSearchDir(NativePluginLocator.resolveAsrRuntimeDirs(context))
            return OfflineAsrNative.nativeIsBackendAvailable()
        }

        private fun assetText(context: Context, name: String): String =
            context.assets.open("$ASSETS/$name").bufferedReader().use { it.readLine().orEmpty().trim() }
    }
}
