// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.app.ActivityManager
import android.app.Application
import android.app.ApplicationExitInfo
import android.content.Context
import android.os.Build
import androidx.annotation.RequiresApi
import com.cohavora.core.network.SafeLogRedactor
import java.io.ByteArrayOutputStream
import java.io.File
import java.io.InputStream
import java.security.MessageDigest
import java.util.Locale
import java.util.concurrent.atomic.AtomicBoolean
import org.json.JSONObject

/**
 * Redacted Android process-level crash / abnormal exit evidence record.
 */
data class CrashEvidenceRecord(
    val source: String,
    val reason: String,
    val timestampMs: Long,
    val appVersion: String,
    val processName: String = "",
    val threadName: String = "",
    val exceptionClass: String = "",
    val summary: String = "",
    val stackPreview: String = "",
    val exitStatus: Int = 0
) {
    fun sanitized(): CrashEvidenceRecord = CrashEvidenceRecord(
        source = CrashEvidenceStorage.sanitizeSingleLine(source, CrashEvidenceStorage.MAX_FIELD_CHARS)
            .ifBlank { "unknown" },
        reason = CrashEvidenceStorage.sanitizeSingleLine(reason, CrashEvidenceStorage.MAX_FIELD_CHARS)
            .ifBlank { "UNKNOWN" },
        timestampMs = timestampMs.coerceAtLeast(0L),
        appVersion = CrashEvidenceStorage.sanitizeSingleLine(appVersion, CrashEvidenceStorage.MAX_FIELD_CHARS),
        processName = CrashEvidenceStorage.sanitizeSingleLine(processName, CrashEvidenceStorage.MAX_FIELD_CHARS),
        threadName = CrashEvidenceStorage.sanitizeSingleLine(threadName, CrashEvidenceStorage.MAX_FIELD_CHARS),
        exceptionClass = CrashEvidenceStorage.sanitizeSingleLine(exceptionClass, CrashEvidenceStorage.MAX_FIELD_CHARS),
        summary = CrashEvidenceStorage.sanitizeSingleLine(summary, CrashEvidenceStorage.MAX_SUMMARY_CHARS),
        stackPreview = CrashEvidenceStorage.sanitizeStackPreview(stackPreview),
        exitStatus = exitStatus
    )

    fun toRedactedJsonObject(): JSONObject {
        val clean = sanitized()
        return JSONObject().apply {
            put("schema_version", CrashEvidenceStorage.SCHEMA_VERSION)
            put("source", clean.source)
            put("reason", clean.reason)
            put("timestamp_ms", clean.timestampMs)
            put("app_version", clean.appVersion)
            put("process_name", clean.processName)
            put("thread_name", clean.threadName)
            put("exception_class", clean.exceptionClass)
            put("summary", clean.summary)
            put("stack_preview", clean.stackPreview)
            put("exit_status", clean.exitStatus)
        }
    }
}

internal class BoundedTraceBytes(
    val bytes: ByteArray,
    val truncated: Boolean
)

/**
 * Pure-JVM testable bounded crash evidence storage: handles redaction, truncation, deduplication, atomic disk writes, corruption tolerance, and eviction.
 */
class CrashEvidenceStorage(
    private val dir: File,
    maxRecords: Int = DEFAULT_MAX_RECORDS
) {
    private val maxRecordsLimit = maxRecords.coerceAtLeast(1)
    private val lastReportedMarkerFile: File
        get() = File(dir, LAST_REPORTED_MARKER)

    @Synchronized
    fun loadAll(): List<CrashEvidenceRecord> = loadAllLocked().map { it.record }

    @Synchronized
    fun save(record: CrashEvidenceRecord): List<CrashEvidenceRecord> = merge(listOf(record))

    @Synchronized
    fun merge(incoming: List<CrashEvidenceRecord>): List<CrashEvidenceRecord> {
        val loaded = loadAllLocked()
        val byKey = LinkedHashMap<String, StoredRecord>()
        for (entry in loaded) {
            byKey[entry.key] = entry
        }

        val dirtyKeys = HashSet<String>()
        for (raw in incoming) {
            val clean = raw.sanitized()
            val key = dedupKey(clean)
            val existing = byKey[key]
            if (existing == null) {
                byKey[key] = StoredRecord(key = key, record = clean, fileName = fileNameFor(clean))
                dirtyKeys.add(key)
            } else if (existing.record.stackPreview.isBlank() && clean.stackPreview.isNotBlank()) {
                byKey[key] = StoredRecord(key = key, record = clean, fileName = fileNameFor(clean))
                dirtyKeys.add(key)
            }
        }

        val kept = byKey.values
            .sortedWith(RECORD_COMPARATOR)
            .take(maxRecordsLimit)

        val keptFileNames = HashSet<String>(kept.size)
        for (entry in kept) {
            val canonicalName = fileNameFor(entry.record)
            keptFileNames.add(canonicalName)
            val target = File(dir, canonicalName)
            if (entry.key in dirtyKeys || entry.fileName != canonicalName || !target.isFile) {
                writeAtomically(target, entry.record.toRedactedJsonObject().toString(2))
            }
        }

        pruneOwnedFilesLocked(keptFileNames)
        return kept.map { it.record }
    }

    @Synchronized
    fun consumeUnreportedLatest(): CrashEvidenceRecord? {
        val latest = loadAllLocked().firstOrNull() ?: return null
        val prevKey = runCatching {
            if (lastReportedMarkerFile.isFile && lastReportedMarkerFile.length() in 1..512) {
                lastReportedMarkerFile.readText(Charsets.UTF_8).trim()
            } else {
                null
            }
        }.getOrNull()
        if (prevKey == latest.key) return null
        runCatching { writeAtomically(lastReportedMarkerFile, latest.key) }
        return latest.record
    }

    private fun loadAllLocked(): List<StoredRecord> {
        if (!dir.isDirectory) return emptyList()
        val files = dir.listFiles() ?: return emptyList()
        val byKey = LinkedHashMap<String, StoredRecord>()
        for (file in files) {
            if (!file.isFile || !file.name.endsWith(FILE_SUFFIX)) continue
            val len = file.length()
            if (len <= 0L || len > MAX_RECORD_FILE_BYTES) continue
            val parsed = parseRecordFile(file) ?: continue
            val key = dedupKey(parsed)
            val existing = byKey[key]
            if (existing == null || shouldPrefer(parsed, existing.record)) {
                byKey[key] = StoredRecord(key = key, record = parsed, fileName = file.name)
            }
        }
        return byKey.values
            .sortedWith(RECORD_COMPARATOR)
            .take(maxRecordsLimit)
    }

    private fun pruneOwnedFilesLocked(keptFileNames: Set<String>) {
        if (!dir.isDirectory) return
        val files = dir.listFiles() ?: return
        for (file in files) {
            if (!file.isFile) continue
            val name = file.name
            val isStaleTmp = name.endsWith(".tmp")
            val isEvictedRecord = name.startsWith(FILE_PREFIX) &&
                name.endsWith(FILE_SUFFIX) &&
                name !in keptFileNames
            if (isStaleTmp || isEvictedRecord) {
                runCatching { file.delete() }
            }
        }
    }

    private fun parseRecordFile(file: File): CrashEvidenceRecord? = runCatching {
        val text = file.readText(Charsets.UTF_8)
        val obj = JSONObject(text)
        val source = (obj.opt("source") as? String)?.trim().orEmpty()
        val reason = (obj.opt("reason") as? String)?.trim().orEmpty()
        val timestampMs = when (val rawTs = obj.opt("timestamp_ms")) {
            is Long -> rawTs
            is Int -> rawTs.toLong()
            else -> return null
        }
        if (source.isBlank() || reason.isBlank() || timestampMs < 0L) return null
        val exitStatus = when (val rawStatus = obj.opt("exit_status")) {
            is Int -> rawStatus
            is Long -> rawStatus.toInt()
            else -> 0
        }
        CrashEvidenceRecord(
            source = source,
            reason = reason,
            timestampMs = timestampMs,
            appVersion = (obj.opt("app_version") as? String).orEmpty(),
            processName = (obj.opt("process_name") as? String).orEmpty(),
            threadName = (obj.opt("thread_name") as? String).orEmpty(),
            exceptionClass = (obj.opt("exception_class") as? String).orEmpty(),
            summary = (obj.opt("summary") as? String).orEmpty(),
            stackPreview = (obj.opt("stack_preview") as? String).orEmpty(),
            exitStatus = exitStatus
        ).sanitized()
    }.getOrNull()

    private fun writeAtomically(target: File, content: String): Boolean {
        val parent = target.parentFile ?: return false
        if (!parent.isDirectory && !parent.mkdirs() && !parent.isDirectory) return false
        val tmp = File(parent, "${target.name}.${System.nanoTime()}.tmp")
        return try {
            tmp.outputStream().use { out ->
                out.write(content.toByteArray(Charsets.UTF_8))
                out.flush()
                runCatching { out.fd.sync() }
            }
            if (tmp.renameTo(target)) {
                true
            } else {
                // On Windows JVM unit tests, renameTo fails to overwrite when the target file already exists; delete before renaming.
                if (target.exists()) {
                    target.delete()
                }
                val renamed = tmp.renameTo(target)
                if (!renamed) {
                    runCatching { tmp.delete() }
                }
                renamed
            }
        } catch (_: Throwable) {
            runCatching { tmp.delete() }
            false
        }
    }

    private data class StoredRecord(
        val key: String,
        val record: CrashEvidenceRecord,
        val fileName: String
    )

    companion object {
        const val SCHEMA_VERSION = 1
        const val DEFAULT_MAX_RECORDS = 5
        const val SOURCE_UNCAUGHT_EXCEPTION = "uncaught_exception"
        const val SOURCE_PROCESS_EXIT = "process_exit"

        const val REASON_JAVA_EXCEPTION = "JAVA_EXCEPTION"
        const val REASON_CRASH = "CRASH"
        const val REASON_CRASH_NATIVE = "CRASH_NATIVE"
        const val REASON_ANR = "ANR"
        const val REASON_LOW_MEMORY = "LOW_MEMORY"
        const val REASON_SIGNALED = "SIGNALED"
        const val REASON_INITIALIZATION_FAILURE = "INITIALIZATION_FAILURE"
        const val REASON_EXCESSIVE_RESOURCE_USAGE = "EXCESSIVE_RESOURCE_USAGE"
        const val REASON_DEPENDENCY_DIED = "DEPENDENCY_DIED"

        const val MAX_FIELD_CHARS = 160
        const val MAX_SUMMARY_CHARS = 320
        const val MAX_STACK_PREVIEW_LINES = 24
        const val MAX_STACK_PREVIEW_BYTES = 2048
        const val MAX_RAW_TRACE_BYTES = 16 * 1024
        const val MAX_RECORD_FILE_BYTES = 32 * 1024
        private const val MAX_CAUSE_DEPTH = 4
        private const val MAX_FRAMES_PER_THROWABLE = 16
        private const val FILE_PREFIX = "crash-"
        private const val FILE_SUFFIX = ".json"
        private const val LAST_REPORTED_MARKER = ".last-reported-key"

        private val UNTERMINATED_SENSITIVE_JSON_REGEX = Regex(
            """("(?:password|token|accessToken|access_token|refreshToken|refresh_token|roomToken|secret|clientSecret|apiKey|sharedKey|meetingKey|passcode)"\s*:\s*")[^"\r\n]*$""",
            RegexOption.IGNORE_CASE
        )
        private val EXCEPTION_CLASS_PREFIX_REGEX =
            Regex("""^([A-Za-z0-9_$.]+(?:Exception|Error))\b""")
        private val WHITESPACE_COLLAPSE_REGEX = Regex("""\s+""")

        private val RECORD_COMPARATOR = Comparator<StoredRecord> { a, b ->
            val tsCmp = b.record.timestampMs.compareTo(a.record.timestampMs)
            if (tsCmp != 0) return@Comparator tsCmp
            val reasonCmp = a.record.reason.compareTo(b.record.reason)
            if (reasonCmp != 0) return@Comparator reasonCmp
            a.record.source.compareTo(b.record.source)
        }

        internal fun dedupKey(record: CrashEvidenceRecord): String =
            "${record.timestampMs.coerceAtLeast(0L)}|${record.reason.trim().uppercase(Locale.US)}"

        internal fun fileNameFor(record: CrashEvidenceRecord): String {
            val ts = record.timestampMs.coerceAtLeast(0L).toString().padStart(16, '0')
            return "$FILE_PREFIX$ts-${shortSha256Hex(dedupKey(record))}$FILE_SUFFIX"
        }

        internal fun redactTextSafely(raw: String): String {
            if (raw.isEmpty()) return ""
            val redacted = SafeLogRedactor.redactText(raw)
            return UNTERMINATED_SENSITIVE_JSON_REGEX.replace(redacted) { m -> "${m.groupValues[1]}***" }
        }

        internal fun sanitizeSingleLine(raw: String, maxChars: Int): String {
            if (raw.isEmpty() || maxChars <= 0) return ""
            val redacted = redactTextSafely(raw)
            val cleaned = buildString(redacted.length) {
                for (ch in redacted) {
                    val code = ch.code
                    append(if (code < 0x20 || code == 0x7F) ' ' else ch)
                }
            }
            val normalized = WHITESPACE_COLLAPSE_REGEX.replace(cleaned, " ").trim()
            if (normalized.length <= maxChars) return normalized
            var cut = (maxChars - 3).coerceAtLeast(0)
            if (cut > 0 && Character.isHighSurrogate(normalized[cut - 1])) {
                cut--
            }
            return if (cut > 0) normalized.substring(0, cut).trimEnd() + "..." else normalized.take(maxChars)
        }

        internal fun sanitizeStackPreview(raw: String): String {
            if (raw.isBlank()) return ""
            val redacted = redactTextSafely(raw)
            val normalized = redacted.replace("\r\n", "\n").replace('\r', '\n')
            val cleaned = buildString(normalized.length) {
                for (ch in normalized) {
                    val code = ch.code
                    when {
                        ch == '\n' || ch == '\t' -> append(ch)
                        code < 0x20 || code == 0x7F -> append(' ')
                        else -> append(ch)
                    }
                }
            }
            val lines = cleaned.split('\n').dropLastWhile { it.isBlank() }
            if (lines.isEmpty()) return ""
            val bounded = if (lines.size > MAX_STACK_PREVIEW_LINES) {
                val kept = lines.take(MAX_STACK_PREVIEW_LINES - 1)
                (kept + "... (${lines.size - kept.size} more lines)").joinToString("\n")
            } else {
                lines.joinToString("\n")
            }
            return truncateUtf8(bounded, MAX_STACK_PREVIEW_BYTES, "\n...<truncated>")
        }

        internal fun formatUncaughtException(
            threadName: String,
            throwable: Throwable,
            appVersion: String,
            processName: String = "",
            timestampMs: Long = System.currentTimeMillis()
        ): CrashEvidenceRecord {
            val exClass = sanitizeSingleLine(throwable.javaClass.name, MAX_FIELD_CHARS)
            val safeMessage = sanitizeSingleLine(throwable.message.orEmpty(), MAX_SUMMARY_CHARS)
            val summary = if (safeMessage.isNotBlank()) {
                sanitizeSingleLine("$exClass: $safeMessage", MAX_SUMMARY_CHARS)
            } else {
                exClass
            }
            val stackPreview = buildBoundedThrowablePreview(throwable)
            return CrashEvidenceRecord(
                source = SOURCE_UNCAUGHT_EXCEPTION,
                reason = REASON_JAVA_EXCEPTION,
                timestampMs = timestampMs,
                appVersion = appVersion,
                processName = processName,
                threadName = threadName,
                exceptionClass = exClass,
                summary = summary,
                stackPreview = stackPreview,
                exitStatus = 0
            ).sanitized()
        }

        internal fun buildProcessExitRecord(
            reason: String,
            timestampMs: Long,
            appVersion: String,
            processName: String,
            description: String,
            exitStatus: Int,
            rawTrace: BoundedTraceBytes? = null,
            isNativeCrash: Boolean = reason == REASON_CRASH_NATIVE
        ): CrashEvidenceRecord {
            val normalizedReason = sanitizeSingleLine(reason, MAX_FIELD_CHARS)
                .uppercase(Locale.US)
                .ifBlank { "UNKNOWN" }
            val signalLabel = if (normalizedReason == REASON_CRASH_NATIVE || normalizedReason == REASON_SIGNALED) {
                formatSignalName(exitStatus)
            } else {
                ""
            }
            val redactedDescription = sanitizeSingleLine(description, MAX_SUMMARY_CHARS)
            val exceptionClass = when {
                signalLabel.isNotBlank() -> signalLabel
                normalizedReason == REASON_CRASH ->
                    EXCEPTION_CLASS_PREFIX_REGEX.find(redactedDescription)?.groupValues?.get(1).orEmpty()
                else -> ""
            }
            val summary = when {
                redactedDescription.isNotBlank() && signalLabel.isNotBlank() &&
                    !redactedDescription.contains(signalLabel, ignoreCase = true) ->
                    sanitizeSingleLine("$signalLabel($exitStatus): $redactedDescription", MAX_SUMMARY_CHARS)
                redactedDescription.isNotBlank() -> redactedDescription
                signalLabel.isNotBlank() -> "process exit $normalizedReason $signalLabel($exitStatus)"
                exitStatus != 0 -> "process exit $normalizedReason status=$exitStatus"
                else -> "process exit $normalizedReason"
            }
            val stackPreview = formatTracePreview(rawTrace, isNativeCrash)
            return CrashEvidenceRecord(
                source = SOURCE_PROCESS_EXIT,
                reason = normalizedReason,
                timestampMs = timestampMs,
                appVersion = appVersion,
                processName = processName,
                threadName = "",
                exceptionClass = exceptionClass,
                summary = summary,
                stackPreview = stackPreview,
                exitStatus = exitStatus
            ).sanitized()
        }

        internal fun readBoundedTrace(
            stream: InputStream?,
            maxBytes: Int = MAX_RAW_TRACE_BYTES
        ): BoundedTraceBytes? {
            if (stream == null || maxBytes <= 0) return null
            val out = ByteArrayOutputStream(minOf(maxBytes, 4096))
            val buf = ByteArray(4096)
            var total = 0
            var truncated = false
            stream.use { input ->
                while (true) {
                    val read = input.read(buf)
                    if (read < 0) break
                    if (read == 0) continue
                    val remaining = maxBytes - total
                    if (remaining <= 0) {
                        truncated = true
                        break
                    }
                    if (read > remaining) {
                        out.write(buf, 0, remaining)
                        total += remaining
                        truncated = true
                        break
                    }
                    out.write(buf, 0, read)
                    total += read
                }
            }
            return BoundedTraceBytes(bytes = out.toByteArray(), truncated = truncated)
        }

        internal fun formatSignalName(status: Int): String = when (status) {
            4 -> "SIGILL"
            5 -> "SIGTRAP"
            6 -> "SIGABRT"
            7 -> "SIGBUS"
            8 -> "SIGFPE"
            9 -> "SIGKILL"
            11 -> "SIGSEGV"
            13 -> "SIGPIPE"
            15 -> "SIGTERM"
            else -> if (status > 0) "SIGNAL_$status" else ""
        }

        internal fun formatBriefDetail(record: CrashEvidenceRecord): String {
            val clean = record.sanitized()
            return when {
                clean.summary.isNotBlank() && clean.exceptionClass.isNotBlank() &&
                    !clean.summary.startsWith(clean.exceptionClass) ->
                    "${clean.exceptionClass}: ${clean.summary}"
                clean.summary.isNotBlank() -> clean.summary
                clean.exceptionClass.isNotBlank() -> clean.exceptionClass
                else -> ""
            }
        }

        internal fun formatDiagnosticEventMessage(record: CrashEvidenceRecord): String {
            val clean = record.sanitized()
            val statusPart = if (clean.exitStatus != 0) " status=${clean.exitStatus}" else ""
            val detail = formatBriefDetail(clean).ifBlank { "abnormal process termination" }
            return sanitizeSingleLine(
                "prev crash (${clean.source}/${clean.reason}$statusPart) $detail",
                MAX_SUMMARY_CHARS
            )
        }

        internal fun createUncaughtExceptionHandler(
            storage: CrashEvidenceStorage,
            appVersion: String,
            processName: String,
            previousHandler: Thread.UncaughtExceptionHandler?,
            onPersisted: ((List<CrashEvidenceRecord>) -> Unit)? = null,
            clock: () -> Long = { System.currentTimeMillis() }
        ): Thread.UncaughtExceptionHandler {
            val reentering = ThreadLocal<Boolean>()
            return Thread.UncaughtExceptionHandler { thread, throwable ->
                if (reentering.get() == true) {
                    return@UncaughtExceptionHandler
                }
                reentering.set(true)
                try {
                    runCatching {
                        val record = formatUncaughtException(
                            threadName = thread.name,
                            throwable = throwable,
                            appVersion = appVersion,
                            processName = processName,
                            timestampMs = clock()
                        )
                        val updated = storage.save(record)
                        onPersisted?.invoke(updated)
                    }
                } finally {
                    try {
                        previousHandler?.uncaughtException(thread, throwable)
                    } finally {
                        reentering.remove()
                    }
                }
            }
        }

        private fun buildBoundedThrowablePreview(root: Throwable): String {
            val lines = ArrayList<String>(MAX_STACK_PREVIEW_LINES)
            val visited = ArrayList<Throwable>(MAX_CAUSE_DEPTH)
            var current: Throwable? = root
            var depth = 0
            while (current != null && depth < MAX_CAUSE_DEPTH && lines.size < MAX_STACK_PREVIEW_LINES) {
                if (visited.any { it === current }) break
                visited.add(current)
                val prefix = if (depth == 0) "" else "Caused by: "
                val msg = sanitizeSingleLine(current.message.orEmpty(), MAX_SUMMARY_CHARS)
                val header = if (msg.isNotBlank()) {
                    "$prefix${current.javaClass.name}: $msg"
                } else {
                    "$prefix${current.javaClass.name}"
                }
                lines.add(header)

                val frames = current.stackTrace
                val maxFrames = minOf(
                    frames.size,
                    MAX_FRAMES_PER_THROWABLE,
                    (MAX_STACK_PREVIEW_LINES - lines.size).coerceAtLeast(0)
                )
                for (i in 0 until maxFrames) {
                    lines.add("\tat ${frames[i]}")
                }
                if (frames.size > maxFrames && lines.size < MAX_STACK_PREVIEW_LINES) {
                    lines.add("\t... (${frames.size - maxFrames} more)")
                }
                current = current.cause
                depth++
            }
            return sanitizeStackPreview(lines.joinToString("\n"))
        }

        private fun formatTracePreview(rawTrace: BoundedTraceBytes?, isNativeCrash: Boolean): String {
            if (rawTrace == null || rawTrace.bytes.isEmpty()) return ""
            val suffix = if (rawTrace.truncated) "+" else ""
            if (isLikelyBinary(rawTrace.bytes)) {
                // On Android 12+, traceInputStream for REASON_CRASH_NATIVE is a binary Tombstone Proto; exporting raw memory/binary data is forbidden.
                return if (isNativeCrash) {
                    "native_tombstone_binary_omitted(bytes_sampled=${rawTrace.bytes.size}$suffix)"
                } else {
                    "binary_trace_omitted(bytes_sampled=${rawTrace.bytes.size}$suffix)"
                }
            }
            var text = String(rawTrace.bytes, Charsets.UTF_8)
            if (rawTrace.truncated) {
                val lastNewline = text.lastIndexOf('\n')
                if (lastNewline > 0) {
                    text = text.substring(0, lastNewline)
                }
            }
            return sanitizeStackPreview(text)
        }

        internal fun isLikelyBinary(bytes: ByteArray): Boolean {
            if (bytes.isEmpty()) return false
            val sampleLen = minOf(bytes.size, 512)
            var controlCount = 0
            for (i in 0 until sampleLen) {
                val u = bytes[i].toInt() and 0xFF
                if (u == 0) return true
                if ((u < 0x20 && u != 0x09 && u != 0x0A && u != 0x0D) || u == 0x7F) {
                    controlCount++
                }
            }
            return controlCount >= 4 || controlCount * 20 > sampleLen
        }

        internal fun truncateUtf8(text: String, maxBytes: Int, suffix: String = ""): String {
            if (maxBytes <= 0 || text.isEmpty()) return ""
            if (text.toByteArray(Charsets.UTF_8).size <= maxBytes) return text
            val suffixBytes = suffix.toByteArray(Charsets.UTF_8)
            val budget = (maxBytes - suffixBytes.size).coerceAtLeast(0)
            val sb = StringBuilder()
            var used = 0
            var i = 0
            while (i < text.length) {
                val cp = text.codePointAt(i)
                val charCount = Character.charCount(cp)
                val cpBytes = when {
                    cp <= 0x7F -> 1
                    cp <= 0x7FF -> 2
                    cp <= 0xFFFF -> 3
                    else -> 4
                }
                if (used + cpBytes > budget) break
                sb.appendCodePoint(cp)
                used += cpBytes
                i += charCount
            }
            if (suffix.isNotEmpty() && suffixBytes.size <= maxBytes) {
                sb.append(suffix)
            }
            return sb.toString()
        }

        private fun shouldPrefer(candidate: CrashEvidenceRecord, existing: CrashEvidenceRecord): Boolean =
            existing.stackPreview.isBlank() && candidate.stackPreview.isNotBlank()

        private fun shortSha256Hex(value: String): String {
            val digest = MessageDigest.getInstance("SHA-256").digest(value.toByteArray(Charsets.UTF_8))
            val hex = StringBuilder(12)
            for (i in 0 until 6) {
                hex.append(String.format(Locale.US, "%02x", digest[i].toInt() and 0xFF))
            }
            return hex.toString()
        }
    }
}

/**
 * Unified entry point for Android process-level crash evidence:
 * 1. Loads local bounded redacted records;
 * 2. Collects ActivityManager abnormal process exits on API 30+ (including CRASH / CRASH_NATIVE / ANR / LOW_MEMORY / SIGNALED);
 * 3. Installs a synchronously persisting UncaughtExceptionHandler and unconditionally forwards to the original handler;
 * 4. Writes the latest unreported crash summary into DiagnosticEventRingBuffer.
 */
object CrashEvidenceStore {
    private const val STORAGE_RELATIVE_PATH = "diagnostics/crash-evidence"
    private const val MAX_EXIT_REASONS_QUERY = 5

    private val installed = AtomicBoolean(false)

    @Volatile
    private var cachedRecords: List<CrashEvidenceRecord> = emptyList()

    fun installAndCollect(context: Context, appVersion: String) {
        val appContext = context.applicationContext ?: context
        val filesDir = runCatching { appContext.filesDir }.getOrNull() ?: return
        if (!installed.compareAndSet(false, true)) return
        val safeVersion = CrashEvidenceStorage.sanitizeSingleLine(
            appVersion.ifBlank { "unknown" },
            CrashEvidenceStorage.MAX_FIELD_CHARS
        )
        val processName = resolveProcessName(appContext)
        val storage = CrashEvidenceStorage(
            dir = File(filesDir, STORAGE_RELATIVE_PATH),
            maxRecords = CrashEvidenceStorage.DEFAULT_MAX_RECORDS
        )

        var records = runCatching { storage.loadAll() }.getOrDefault(emptyList())

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            runCatching {
                val exitRecords = collectHistoricalProcessExitsApi30(appContext, safeVersion)
                if (exitRecords.isNotEmpty()) {
                    records = storage.merge(exitRecords)
                }
            }
        }

        cachedRecords = records

        runCatching {
            val previousHandler = Thread.getDefaultUncaughtExceptionHandler()
            val handler = CrashEvidenceStorage.createUncaughtExceptionHandler(
                storage = storage,
                appVersion = safeVersion,
                processName = processName,
                previousHandler = previousHandler,
                onPersisted = { updated -> cachedRecords = updated }
            )
            Thread.setDefaultUncaughtExceptionHandler(handler)
        }

        runCatching {
            storage.consumeUnreportedLatest()?.let { latest ->
                DiagnosticEventRingBuffer.record(
                    category = "Crash",
                    level = "ERROR",
                    message = CrashEvidenceStorage.formatDiagnosticEventMessage(latest),
                    timestampMs = latest.timestampMs
                )
            }
        }
    }

    fun snapshot(limit: Int = CrashEvidenceStorage.DEFAULT_MAX_RECORDS): List<CrashEvidenceRecord> {
        if (limit <= 0) return emptyList()
        return cachedRecords.take(limit)
    }

    private fun resolveProcessName(context: Context): String {
        val fromApp = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.P) {
            runCatching { Application.getProcessName() }.getOrNull().orEmpty()
        } else {
            ""
        }
        return fromApp.ifBlank { context.packageName.orEmpty() }
    }

    @RequiresApi(Build.VERSION_CODES.R)
    internal fun mapAbnormalExitReason(reason: Int): String? = when (reason) {
        ApplicationExitInfo.REASON_CRASH -> CrashEvidenceStorage.REASON_CRASH
        ApplicationExitInfo.REASON_CRASH_NATIVE -> CrashEvidenceStorage.REASON_CRASH_NATIVE
        ApplicationExitInfo.REASON_ANR -> CrashEvidenceStorage.REASON_ANR
        ApplicationExitInfo.REASON_LOW_MEMORY -> CrashEvidenceStorage.REASON_LOW_MEMORY
        ApplicationExitInfo.REASON_SIGNALED -> CrashEvidenceStorage.REASON_SIGNALED
        ApplicationExitInfo.REASON_INITIALIZATION_FAILURE -> CrashEvidenceStorage.REASON_INITIALIZATION_FAILURE
        ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE -> CrashEvidenceStorage.REASON_EXCESSIVE_RESOURCE_USAGE
        ApplicationExitInfo.REASON_DEPENDENCY_DIED -> CrashEvidenceStorage.REASON_DEPENDENCY_DIED
        else -> null
    }

    @RequiresApi(Build.VERSION_CODES.R)
    private fun collectHistoricalProcessExitsApi30(
        context: Context,
        appVersion: String
    ): List<CrashEvidenceRecord> {
        val am = context.getSystemService(ActivityManager::class.java) ?: return emptyList()
        val exits = am.getHistoricalProcessExitReasons(context.packageName, 0, MAX_EXIT_REASONS_QUERY)
        if (exits.isEmpty()) return emptyList()
        val records = ArrayList<CrashEvidenceRecord>(exits.size)
        for (info in exits) {
            val reasonName = mapAbnormalExitReason(info.reason) ?: continue
            val rawTrace = runCatching {
                CrashEvidenceStorage.readBoundedTrace(info.traceInputStream)
            }.getOrNull()
            records.add(
                CrashEvidenceStorage.buildProcessExitRecord(
                    reason = reasonName,
                    timestampMs = info.timestamp,
                    appVersion = appVersion,
                    processName = info.processName.orEmpty(),
                    description = info.description.orEmpty(),
                    exitStatus = info.status,
                    rawTrace = rawTrace,
                    isNativeCrash = info.reason == ApplicationExitInfo.REASON_CRASH_NATIVE
                )
            )
        }
        return records
    }
}
