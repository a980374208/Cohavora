// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.app.ApplicationExitInfo
import android.os.Build
import androidx.annotation.RequiresApi
import java.io.ByteArrayInputStream
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder

class CrashEvidenceStoreTest {

    @get:Rule
    val tempFolder = TemporaryFolder()

    @Test
    fun formatsUncaughtExceptionWithFullSecretRedactionAndBoundedPreview() {
        val cause = IllegalArgumentException(
            """nested {"password":"pwSecret888","sharedKey":"e2eeSecret777"} Bearer bearerCause999"""
        )
        val root = IllegalStateException(
            "connect failed url=https://lk.example.com/rtc?access_token=urlTok111&room=42 " +
                "token=inlineTok222 password=inlinePw333 sharedKey=inlineKey444 " +
                "Authorization: Bearer headerSecret555",
            cause
        )
        root.stackTrace = Array(40) { idx ->
            StackTraceElement("com.cohavora.core.media.FakeCaller", "step$idx", "FakeCaller.kt", idx + 1)
        }

        val record = CrashEvidenceStorage.formatUncaughtException(
            threadName = "rtc-worker",
            throwable = root,
            appVersion = "1.2.3",
            processName = "com.cohavora.android",
            timestampMs = 1_735_000_000_000L
        )

        assertEquals(CrashEvidenceStorage.SOURCE_UNCAUGHT_EXCEPTION, record.source)
        assertEquals(CrashEvidenceStorage.REASON_JAVA_EXCEPTION, record.reason)
        assertEquals(1_735_000_000_000L, record.timestampMs)
        assertEquals("1.2.3", record.appVersion)
        assertEquals("com.cohavora.android", record.processName)
        assertEquals("rtc-worker", record.threadName)
        assertEquals("java.lang.IllegalStateException", record.exceptionClass)
        assertEquals(0, record.exitStatus)

        val serialized = record.toRedactedJsonObject().toString()
        val forbiddenSecrets = listOf(
            "urlTok111",
            "inlineTok222",
            "inlinePw333",
            "inlineKey444",
            "headerSecret555",
            "pwSecret888",
            "e2eeSecret777",
            "bearerCause999"
        )
        for (secret in forbiddenSecrets) {
            assertFalse("summary leaked $secret", record.summary.contains(secret))
            assertFalse("stackPreview leaked $secret", record.stackPreview.contains(secret))
            assertFalse("json leaked $secret", serialized.contains(secret))
        }
        assertTrue(record.summary.contains("https://lk.example.com/rtc?<redacted>"))
        assertTrue(record.stackPreview.lines().size <= CrashEvidenceStorage.MAX_STACK_PREVIEW_LINES)
        assertTrue(record.stackPreview.toByteArray(Charsets.UTF_8).size <= CrashEvidenceStorage.MAX_STACK_PREVIEW_BYTES)
    }

    @Test
    fun storagePersistsReloadsAndToleratesCorruptFiles() {
        val dir = tempFolder.newFolder("crash-evidence")
        val storage = CrashEvidenceStorage(dir, maxRecords = 5)
        val rawRecord = CrashEvidenceRecord(
            source = CrashEvidenceStorage.SOURCE_UNCAUGHT_EXCEPTION,
            reason = CrashEvidenceStorage.REASON_JAVA_EXCEPTION,
            timestampMs = 10_000L,
            appVersion = "1.0.0",
            processName = "com.cohavora.android",
            threadName = "main",
            exceptionClass = "java.lang.RuntimeException",
            summary = "failed wss://meet.cohavora.io/ws?token=diskSecret123",
            stackPreview = "java.lang.RuntimeException: sharedKey=diskKey456\n\tat com.cohavora.App.run(App.kt:10)"
        )

        storage.save(rawRecord)

        // Simulate truncated corrupt JSON, invalid schema, empty file, oversized file, and leftover .tmp file
        File(dir, "crash-corrupt-truncated.json").writeText("{ \"source\": \"uncaught", Charsets.UTF_8)
        File(dir, "crash-array.json").writeText("[]", Charsets.UTF_8)
        File(dir, "crash-missing-fields.json").writeText("""{"source":"","reason":"CRASH","timestamp_ms":5}""", Charsets.UTF_8)
        File(dir, "crash-bad-ts.json").writeText("""{"source":"process_exit","reason":"CRASH","timestamp_ms":"oops"}""", Charsets.UTF_8)
        File(dir, "crash-empty.json").writeText("", Charsets.UTF_8)
        File(dir, "crash-oversized.json").writeText("x".repeat(CrashEvidenceStorage.MAX_RECORD_FILE_BYTES + 128), Charsets.UTF_8)
        File(dir, "stale.json.tmp").writeText("partial", Charsets.UTF_8)

        val reloaded = CrashEvidenceStorage(dir, maxRecords = 5).loadAll()
        assertEquals(1, reloaded.size)
        val loaded = reloaded[0]
        assertEquals(10_000L, loaded.timestampMs)
        assertEquals("java.lang.RuntimeException", loaded.exceptionClass)
        assertFalse(loaded.summary.contains("diskSecret123"))
        assertFalse(loaded.stackPreview.contains("diskKey456"))

        val persistedText = File(dir, CrashEvidenceStorage.fileNameFor(loaded)).readText(Charsets.UTF_8)
        assertFalse(persistedText.contains("diskSecret123"))
        assertFalse(persistedText.contains("diskKey456"))
    }

    @Test
    fun storageDeduplicatesSameTimestampAndReasonAndEvictsOldestBeyondCap() {
        val dir = tempFolder.newFolder("crash-evict")
        val storage = CrashEvidenceStorage(dir, maxRecords = 5)

        // Same timestamp + reason (differing in case) should deduplicate; blank stackPreview can be filled in by a more complete record with the same key
        storage.save(
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_PROCESS_EXIT,
                reason = "crash_native",
                timestampMs = 1_000L,
                appVersion = "1.0.0",
                summary = "first"
            )
        )
        storage.save(
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_PROCESS_EXIT,
                reason = "CRASH_NATIVE",
                timestampMs = 1_000L,
                appVersion = "1.0.0",
                summary = "first",
                stackPreview = "native_tombstone_binary_omitted(bytes_sampled=64)"
            )
        )
        // Same timestamp but different reason is retained as an independent record
        storage.save(
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_UNCAUGHT_EXCEPTION,
                reason = CrashEvidenceStorage.REASON_JAVA_EXCEPTION,
                timestampMs = 1_000L,
                appVersion = "1.0.0",
                summary = "java crash"
            )
        )

        val afterDedup = storage.loadAll()
        assertEquals(2, afterDedup.size)
        val nativeRec = afterDedup.first { it.reason == "CRASH_NATIVE" }
        assertTrue(nativeRec.stackPreview.contains("native_tombstone_binary_omitted"))

        // Consecutively write newer records exceeding maxRecords=5; oldest records must be evicted and disk file count remains bounded
        for (ts in listOf(2_000L, 3_000L, 4_000L, 5_000L, 6_000L, 7_000L)) {
            storage.save(
                CrashEvidenceRecord(
                    source = CrashEvidenceStorage.SOURCE_UNCAUGHT_EXCEPTION,
                    reason = CrashEvidenceStorage.REASON_JAVA_EXCEPTION,
                    timestampMs = ts,
                    appVersion = "1.0.0",
                    summary = "crash-$ts"
                )
            )
        }
        // A late-arriving older record must not evict the existing 5 newest records
        storage.save(
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_PROCESS_EXIT,
                reason = CrashEvidenceStorage.REASON_ANR,
                timestampMs = 500L,
                appVersion = "1.0.0",
                summary = "ancient-anr"
            )
        )

        val kept = storage.loadAll()
        assertEquals(listOf(7_000L, 6_000L, 5_000L, 4_000L, 3_000L), kept.map { it.timestampMs })
        val jsonFiles = dir.listFiles { f -> f.isFile && f.name.endsWith(".json") }.orEmpty()
        assertEquals(5, jsonFiles.size)
    }

    @Test
    fun uncaughtExceptionHandlerPersistsAndUnconditionallyForwardsToPreviousHandler() {
        val dir = tempFolder.newFolder("crash-handler")
        val storage = CrashEvidenceStorage(dir, maxRecords = 5)
        var forwardedThread: Thread? = null
        var forwardedThrowable: Throwable? = null
        val previous = Thread.UncaughtExceptionHandler { t, e ->
            forwardedThread = t
            forwardedThrowable = e
        }
        var callbackCount = 0

        val handler = CrashEvidenceStorage.createUncaughtExceptionHandler(
            storage = storage,
            appVersion = "2.0.0",
            processName = "com.cohavora.android",
            previousHandler = previous,
            onPersisted = { callbackCount = it.size },
            clock = { 99_000L }
        )

        val boom = RuntimeException("boom password=handlerSecret777")
        val currentThread = Thread.currentThread()
        handler.uncaughtException(currentThread, boom)

        assertSame(currentThread, forwardedThread)
        assertSame(boom, forwardedThrowable)
        assertEquals(1, callbackCount)
        val saved = storage.loadAll()
        assertEquals(1, saved.size)
        assertEquals(99_000L, saved[0].timestampMs)
        assertFalse(saved[0].summary.contains("handlerSecret777"))

        // Even if the storage directory is unwritable (passing a regular file to simulate write failure), never swallow original exception forwarding
        val blockedDir = tempFolder.newFile("not-a-directory")
        var forwardedOnFailure = false
        val failingHandler = CrashEvidenceStorage.createUncaughtExceptionHandler(
            storage = CrashEvidenceStorage(blockedDir, maxRecords = 5),
            appVersion = "2.0.0",
            processName = "com.cohavora.android",
            previousHandler = Thread.UncaughtExceptionHandler { _, _ -> forwardedOnFailure = true }
        )
        failingHandler.uncaughtException(currentThread, IllegalStateException("secondary io failure"))
        assertTrue(forwardedOnFailure)
    }

    @Test
    @RequiresApi(Build.VERSION_CODES.R)
    fun filtersNormalExitsAndHandlesNativeBinaryTombstoneAndRedactedAnrTrace() {
        assertNull(CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_EXIT_SELF))
        assertNull(CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_USER_REQUESTED))
        assertNull(CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_USER_STOPPED))
        assertNull(CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_PERMISSION_CHANGE))
        assertNull(CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_OTHER))

        assertEquals("CRASH", CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_CRASH))
        assertEquals("CRASH_NATIVE", CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_CRASH_NATIVE))
        assertEquals("ANR", CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_ANR))
        assertEquals("LOW_MEMORY", CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_LOW_MEMORY))
        assertEquals("SIGNALED", CrashEvidenceStore.mapAbnormalExitReason(ApplicationExitInfo.REASON_SIGNALED))

        // Native crash binary Tombstone Proto: exporting raw binary/memory is forbidden; preserve signal and redacted description
        val fakeTombstoneProto = byteArrayOf(0x08, 0x02, 0x12, 0x04, 0x00, 0x01, 0x02, 0x03, 0x1A, 0x05)
        val nativeTrace = CrashEvidenceStorage.readBoundedTrace(ByteArrayInputStream(fakeTombstoneProto))
        val nativeRecord = CrashEvidenceStorage.buildProcessExitRecord(
            reason = CrashEvidenceStorage.REASON_CRASH_NATIVE,
            timestampMs = 50_000L,
            appVersion = "1.0.0",
            processName = "com.cohavora.android",
            description = "Native crash while opening https://lk.example.com/rtc?token=nativeSecret1",
            exitStatus = 11,
            rawTrace = nativeTrace,
            isNativeCrash = true
        )
        assertEquals(CrashEvidenceStorage.SOURCE_PROCESS_EXIT, nativeRecord.source)
        assertEquals("CRASH_NATIVE", nativeRecord.reason)
        assertEquals("SIGSEGV", nativeRecord.exceptionClass)
        assertEquals(11, nativeRecord.exitStatus)
        assertFalse(nativeRecord.summary.contains("nativeSecret1"))
        assertTrue(nativeRecord.summary.contains("SIGSEGV(11)"))
        assertTrue(nativeRecord.stackPreview.startsWith("native_tombstone_binary_omitted("))

        // ANR text trace (with UTF-8 Chinese text and oversized truncation): must not be misclassified as binary, and must be fully redacted
        val anrText = buildString {
            appendLine("DALVIK THREADS (主线程阻塞):")
            appendLine("Authorization: Bearer anrBearerSecret123")
            appendLine("""payload={"sharedKey":"anrKey456","password":"anrPw789"}""")
            repeat(500) { idx ->
                appendLine("  at com.cohavora.MeetingRoom.loop(MeetingRoom.kt:$idx) token=frameSecret$idx")
            }
        }
        val anrTrace = CrashEvidenceStorage.readBoundedTrace(
            ByteArrayInputStream(anrText.toByteArray(Charsets.UTF_8)),
            maxBytes = 2048
        )
        assertNotNull(anrTrace)
        assertTrue(anrTrace!!.truncated)
        val anrRecord = CrashEvidenceStorage.buildProcessExitRecord(
            reason = CrashEvidenceStorage.REASON_ANR,
            timestampMs = 60_000L,
            appVersion = "1.0.0",
            processName = "com.cohavora.android",
            description = "Input dispatching timed out",
            exitStatus = 0,
            rawTrace = anrTrace,
            isNativeCrash = false
        )
        assertTrue(anrRecord.stackPreview.contains("DALVIK THREADS (主线程阻塞):"))
        assertFalse(anrRecord.stackPreview.contains("anrBearerSecret123"))
        assertFalse(anrRecord.stackPreview.contains("anrKey456"))
        assertFalse(anrRecord.stackPreview.contains("anrPw789"))
        assertFalse(anrRecord.stackPreview.contains("frameSecret0"))
        assertTrue(anrRecord.stackPreview.lines().size <= CrashEvidenceStorage.MAX_STACK_PREVIEW_LINES)
        assertTrue(anrRecord.stackPreview.toByteArray(Charsets.UTF_8).size <= CrashEvidenceStorage.MAX_STACK_PREVIEW_BYTES)
    }

    @Test
    fun consumeUnreportedLatestOnlyEmitsEachLatestCrashOnce() {
        val dir = tempFolder.newFolder("crash-reported")
        val storage = CrashEvidenceStorage(dir, maxRecords = 5)
        val diagBuf = DiagnosticEventBuffer(maxEvents = 10)

        storage.save(
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_UNCAUGHT_EXCEPTION,
                reason = CrashEvidenceStorage.REASON_JAVA_EXCEPTION,
                timestampMs = 1_000L,
                appVersion = "1.0.0",
                exceptionClass = "java.lang.IllegalStateException",
                summary = "IllegalStateException: token=reportSecret1"
            )
        )

        val first = storage.consumeUnreportedLatest()
        assertNotNull(first)
        diagBuf.record(
            category = "Crash",
            level = "ERROR",
            message = CrashEvidenceStorage.formatDiagnosticEventMessage(first!!),
            timestampMs = first.timestampMs
        )
        val lines = diagBuf.formatLines(5)
        assertEquals(1, lines.size)
        assertTrue(lines[0].contains("[ERROR/Crash]"))
        assertFalse(lines[0].contains("reportSecret1"))

        // After restarting and rereading the same directory, do not report again if no new crash occurred
        assertNull(CrashEvidenceStorage(dir, maxRecords = 5).consumeUnreportedLatest())

        // Report again once a newer crash occurs
        storage.save(
            CrashEvidenceRecord(
                source = CrashEvidenceStorage.SOURCE_PROCESS_EXIT,
                reason = CrashEvidenceStorage.REASON_CRASH_NATIVE,
                timestampMs = 2_000L,
                appVersion = "1.0.0",
                exceptionClass = "SIGSEGV",
                summary = "Native crash",
                exitStatus = 11
            )
        )
        val second = CrashEvidenceStorage(dir, maxRecords = 5).consumeUnreportedLatest()
        assertNotNull(second)
        assertEquals(2_000L, second!!.timestampMs)
    }
}
