// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import com.cohavora.kernel.OfflineAsrNative
import java.io.File
import java.io.InterruptedIOException
import java.util.concurrent.atomic.AtomicBoolean

internal class OfflineMeetingSpeech(
    private val context: Context,
    private val onReady: () -> Unit,
    private val onCaption: (Caption) -> Unit,
    private val onFailure: () -> Unit,
) : AutoCloseable {
    data class Caption(val speaker: String, val track: String, val id: String,
                       val text: String, val language: String, val final: Boolean)

    private data class PendingPcm(
        val speaker: String,
        val track: String,
        val pcm: ShortArray,
        val rate: Int,
        val channels: Int,
    )

    private val closed = AtomicBoolean()
    private val handleLock = Any()
    private val prebuffer = ArrayDeque<PendingPcm>()
    private var nativeHandle: Long = 0L
    private var activeNativeCalls: Int = 0
    private var destroyPending: Boolean = false
    private val worker = Thread(::run, "cohavora-offline-asr")

    fun start() = worker.start()

    private fun releaseNativeCall(handle: Long) {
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
            OfflineAsrNative.nativeDestroy(toDestroy)
        }
    }

    fun offer(speaker: String, track: String, pcm: ShortArray, rate: Int, channels: Int) {
        if (closed.get() || pcm.size !in 1..8192 || channels !in 1..2 || rate !in 8000..48000) {
            return
        }
        val targetHandle: Long
        synchronized(handleLock) {
            if (closed.get() || destroyPending) return
            val h = nativeHandle
            if (h != 0L) {
                activeNativeCalls += 1
                targetHandle = h
            } else {
                // Keep a bounded copy until nativeCreate publishes the handle so
                // cold-start opening words are not dropped during asset unpacking.
                while (prebuffer.size >= MAX_PREBUFFER_FRAMES) {
                    prebuffer.removeFirst()
                }
                prebuffer.addLast(PendingPcm(speaker, track, pcm.copyOf(), rate, channels))
                return
            }
        }
        try {
            OfflineAsrNative.nativeOfferPcm(targetHandle, speaker, track, pcm, rate, channels)
        } finally {
            releaseNativeCall(targetHandle)
        }
    }

    override fun close() {
        closed.set(true)
        worker.interrupt()
        val toStop: Long
        synchronized(handleLock) {
            prebuffer.clear()
            destroyPending = true
            val h = nativeHandle
            if (h != 0L) {
                activeNativeCalls += 1
                toStop = h
            } else {
                toStop = 0L
            }
        }
        if (toStop != 0L) {
            try {
                OfflineAsrNative.nativeStop(toStop)
            } finally {
                releaseNativeCall(toStop)
            }
        }
    }

    private fun run() {
        try {
            val runtimeDirs = NativePluginLocator.resolveAsrRuntimeDirs(context)
            OfflineAsrNative.nativeSetRuntimeSearchDir(runtimeDirs)
            if (!OfflineAsrNative.nativeIsBackendAvailable()) {
                if (!closed.get()) onFailure()
                return
            }
            val (path, language) = provision()
            if (closed.get()) return
            val listener = OfflineAsrNative.CaptionListener { speaker, track, segmentId, text, lang, isFinal ->
                if (!closed.get() && text.isNotBlank()) {
                    onCaption(Caption(speaker, track, segmentId, text, lang, isFinal))
                }
            }
            val created = OfflineAsrNative.nativeCreate(
                path.absolutePath,
                language,
                350L,
                listener,
            )
            if (created == 0L) {
                if (!closed.get()) onFailure()
                return
            }
            val buffered: List<PendingPcm>
            var installed = false
            synchronized(handleLock) {
                if (!closed.get() && !destroyPending) {
                    nativeHandle = created
                    activeNativeCalls += 1
                    buffered = prebuffer.toList()
                    prebuffer.clear()
                    installed = true
                } else {
                    prebuffer.clear()
                    buffered = emptyList()
                }
            }
            if (!installed) {
                OfflineAsrNative.nativeStop(created)
                OfflineAsrNative.nativeDestroy(created)
                return
            }
            try {
                for (item in buffered) {
                    if (closed.get()) break
                    OfflineAsrNative.nativeOfferPcm(
                        created, item.speaker, item.track, item.pcm, item.rate, item.channels
                    )
                }
                val ready = OfflineAsrNative.nativeWaitUntilReady(created)
                if (!ready) {
                    synchronized(handleLock) {
                        destroyPending = true
                    }
                    OfflineAsrNative.nativeStop(created)
                    if (!closed.get()) onFailure()
                    return
                }
                if (!closed.get()) onReady()
            } finally {
                releaseNativeCall(created)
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
