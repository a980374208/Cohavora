// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import org.json.JSONObject
import org.vosk.Model
import org.vosk.Recognizer
import java.io.File
import java.io.InterruptedIOException
import java.util.UUID
import java.util.concurrent.ArrayBlockingQueue
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

internal class OfflineMeetingSpeech(
    private val context: Context,
    private val onReady: () -> Unit,
    private val onCaption: (Caption) -> Unit,
    private val onFailure: () -> Unit,
) : AutoCloseable {
    data class Caption(val speaker: String, val track: String, val id: String,
                       val text: String, val language: String, val final: Boolean)

    private data class Frame(val speaker: String, val track: String, val pcm: ShortArray,
                             val rate: Int, val channels: Int)
    private class Decoder(val recognizer: Recognizer, val rate: Int) {
        var segment = UUID.randomUUID().toString()
        var previous = ""
        var partialAt = 0L
    }

    private val closed = AtomicBoolean()
    private val frames = ArrayBlockingQueue<Frame>(48)
    private val worker = Thread(::run, "cohavora-offline-asr")

    fun start() = worker.start()

    fun offer(speaker: String, track: String, pcm: ShortArray, rate: Int, channels: Int) {
        if (!closed.get() && pcm.size in 1..8192 && channels in 1..2 && rate in 8000..48000 &&
            frames.remainingCapacity() > 0) {
            frames.offer(Frame(speaker, track, pcm.copyOf(), rate, channels))
        }
    }

    override fun close() {
        closed.set(true)
        worker.interrupt()
        frames.clear()
    }

    private fun run() {
        try {
            val (path, language) = provision()
            if (closed.get()) return
            Model(path.absolutePath).use { model ->
                if (closed.get()) return
                val decoders = LinkedHashMap<Pair<String, String>, Decoder>(8, 0.75f, true)
                try {
                    onReady()
                    while (!closed.get()) {
                        val frame = frames.poll(200, TimeUnit.MILLISECONDS) ?: continue
                        val key = frame.speaker to frame.track
                        var decoder = decoders[key]
                        if (decoder != null && decoder.rate != frame.rate) {
                            decoders.remove(key)?.recognizer?.close()
                            decoder = null
                        }
                        if (decoder == null) {
                            if (decoders.size == 8) {
                                val entry = decoders.entries.iterator()
                                entry.next().value.recognizer.close()
                                entry.remove()
                            }
                            decoder = Decoder(Recognizer(model, frame.rate.coerceAtLeast(16000).toFloat()), frame.rate)
                            decoders[key] = decoder
                        }
                        decode(frame, decoder, language)
                    }
                } finally {
                    decoders.values.forEach { it.recognizer.close() }
                }
            }
        } catch (_: Exception) {
            if (!closed.get()) onFailure()
        } catch (_: LinkageError) {
            if (!closed.get()) onFailure()
        } finally {
            close()
        }
    }

    private fun decode(frame: Frame, decoder: Decoder, language: String) {
        val mono = if (frame.channels == 1) frame.pcm else ShortArray(frame.pcm.size / 2) {
            ((frame.pcm[2 * it].toInt() + frame.pcm[2 * it + 1]) / 2).toShort()
        }
        if (mono.isEmpty()) return
        val pcm = if (frame.rate >= 16000) mono else ShortArray(mono.size * 16000 / frame.rate) { index ->
            val position = index * frame.rate
            val left = position / 16000
            val fraction = position % 16000
            val right = (left + 1).coerceAtMost(mono.lastIndex)
            ((mono[left] * (16000 - fraction) + mono[right] * fraction) / 16000).toShort()
        }
        val final = decoder.recognizer.acceptWaveForm(pcm, pcm.size)
        val now = System.nanoTime()
        if (!final && now - decoder.partialAt < 350_000_000L) return
        decoder.partialAt = now
        val json = if (final) decoder.recognizer.result else decoder.recognizer.partialResult
        val text = JSONObject(json).optString(if (final) "text" else "partial").trim().take(1024)
        if (!closed.get() && text.isNotEmpty() && (final || text != decoder.previous)) {
            onCaption(Caption(frame.speaker, frame.track, decoder.segment, text, language, final))
        }
        decoder.previous = if (final) "" else text
        if (final) decoder.segment = UUID.randomUUID().toString()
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

        fun available(context: Context): Boolean =
            runCatching { assetText(context, "id").isNotBlank() }.getOrDefault(false)

        private fun assetText(context: Context, name: String): String =
            context.assets.open("$ASSETS/$name").bufferedReader().use { it.readLine().orEmpty().trim() }
    }
}
