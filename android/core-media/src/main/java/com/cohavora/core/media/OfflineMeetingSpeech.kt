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

    private val closed = AtomicBoolean()
    private val handleLock = Any()
    @Volatile
    private var nativeHandle: Long = 0L
    private val worker = Thread(::run, "cohavora-offline-asr")

    fun start() = worker.start()

    fun offer(speaker: String, track: String, pcm: ShortArray, rate: Int, channels: Int) {
        if (closed.get() || pcm.size !in 1..8192 || channels !in 1..2 || rate !in 8000..48000) {
            return
        }
        synchronized(handleLock) {
            val h = nativeHandle
            if (!closed.get() && h != 0L) {
                OfflineAsrNative.nativeOfferPcm(h, speaker, track, pcm, rate, channels)
            }
        }
    }

    override fun close() {
        closed.set(true)
        worker.interrupt()
        val toDestroy: Long
        synchronized(handleLock) {
            toDestroy = nativeHandle
            nativeHandle = 0L
        }
        if (toDestroy != 0L) {
            OfflineAsrNative.nativeStop(toDestroy)
            OfflineAsrNative.nativeDestroy(toDestroy)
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
            var installed = false
            synchronized(handleLock) {
                if (!closed.get()) {
                    nativeHandle = created
                    installed = true
                }
            }
            if (!installed) {
                OfflineAsrNative.nativeStop(created)
                OfflineAsrNative.nativeDestroy(created)
                return
            }
            onReady()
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
