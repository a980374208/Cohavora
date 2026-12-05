// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.Context
import android.content.ContextWrapper
import android.content.SharedPreferences
import android.content.pm.PackageManager
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.storage.AppSettingsStore
import com.cohavora.core.storage.ContactSnapshotCache
import com.cohavora.kernel.CohavoraKernelBridge
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.launch
import okhttp3.mockwebserver.Dispatcher
import okhttp3.mockwebserver.MockResponse
import okhttp3.mockwebserver.MockWebServer
import okhttp3.mockwebserver.RecordedRequest
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.rules.TemporaryFolder
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicInteger

class AppSessionControllerTest {

    @Rule
    @JvmField
    val tempFolder = TemporaryFolder()

    @Before
    fun ensureKernelLoaded() {
        assertTrue(CohavoraKernelBridge.nativeAbiTag().isNotBlank())
    }

    @After
    fun resetLocale() {
        AppLocale.resetForTest()
    }

    private class InMemorySharedPreferences : SharedPreferences {
        private val values = ConcurrentHashMap<String, Any>()

        override fun getAll(): MutableMap<String, *> = HashMap(values)
        override fun getString(key: String?, defValue: String?): String? = values[key] as? String ?: defValue
        override fun getStringSet(key: String?, defValues: MutableSet<String>?): MutableSet<String>? =
            @Suppress("UNCHECKED_CAST") (values[key] as? Set<String>)?.toMutableSet() ?: defValues
        override fun getInt(key: String?, defValue: Int): Int = values[key] as? Int ?: defValue
        override fun getLong(key: String?, defValue: Long): Long = values[key] as? Long ?: defValue
        override fun getFloat(key: String?, defValue: Float): Float = values[key] as? Float ?: defValue
        override fun getBoolean(key: String?, defValue: Boolean): Boolean = values[key] as? Boolean ?: defValue
        override fun contains(key: String?): Boolean = key != null && values.containsKey(key)
        override fun registerOnSharedPreferenceChangeListener(listener: SharedPreferences.OnSharedPreferenceChangeListener?) {}
        override fun unregisterOnSharedPreferenceChangeListener(listener: SharedPreferences.OnSharedPreferenceChangeListener?) {}

        override fun edit(): SharedPreferences.Editor = object : SharedPreferences.Editor {
            private val updates = HashMap<String, Any?>()
            private var clearAll = false

            override fun putString(key: String?, value: String?): SharedPreferences.Editor = apply {
                if (key != null) updates[key] = value
            }
            override fun putStringSet(key: String?, values: MutableSet<String>?): SharedPreferences.Editor = apply {
                if (key != null) updates[key] = values?.toSet()
            }
            override fun putInt(key: String?, value: Int): SharedPreferences.Editor = apply {
                if (key != null) updates[key] = value
            }
            override fun putLong(key: String?, value: Long): SharedPreferences.Editor = apply {
                if (key != null) updates[key] = value
            }
            override fun putFloat(key: String?, value: Float): SharedPreferences.Editor = apply {
                if (key != null) updates[key] = value
            }
            override fun putBoolean(key: String?, value: Boolean): SharedPreferences.Editor = apply {
                if (key != null) updates[key] = value
            }
            override fun remove(key: String?): SharedPreferences.Editor = apply {
                if (key != null) updates[key] = null
            }
            override fun clear(): SharedPreferences.Editor = apply { clearAll = true }
            override fun commit(): Boolean {
                if (clearAll) values.clear()
                updates.forEach { (k, v) -> if (v == null) values.remove(k) else values[k] = v }
                return true
            }
            override fun apply() { commit() }
        }
    }

    private fun testContext(): ContextWrapper {
        val prefsMap = ConcurrentHashMap<String, InMemorySharedPreferences>()
        return object : ContextWrapper(null) {
            override fun getApplicationContext(): Context = this
            override fun getPackageName(): String = "com.cohavora.android"
            override fun getFilesDir() = tempFolder.root
            override fun getCacheDir() = tempFolder.root
            override fun checkSelfPermission(permission: String): Int = PackageManager.PERMISSION_DENIED
            override fun getSystemService(name: String): Any? = null
            override fun getSystemServiceName(serviceClass: Class<*>): String? = null
            override fun getSharedPreferences(name: String?, mode: Int): SharedPreferences =
                prefsMap.computeIfAbsent(name ?: "default") { InMemorySharedPreferences() }
        }
    }

    private fun awaitCondition(timeoutMs: Long = 5_000L, predicate: () -> Boolean) {
        val deadline = System.nanoTime() + TimeUnit.MILLISECONDS.toNanos(timeoutMs)
        while (System.nanoTime() < deadline) {
            if (predicate()) return
            Thread.sleep(10)
        }
        assertTrue("Timed out waiting for condition", predicate())
    }

    @Test
    fun runSuspendCatchingRethrowsCancellationAndCapturesRegularFailure() {
        val ctx = testContext()
        val settings = AppSettingsStore(ctx)
        val engine = MeetingRoomEngine.createForHostTest(ctx)
        val controller = AppSessionController(
            context = ctx,
            settingsStore = settings,
            meetingEngine = engine,
            mainDispatcher = Dispatchers.Unconfined,
            overlayStopper = {},
        )
        try {
            var threwCancellation = false
            try {
                controller.runSuspendCatching { throw CancellationException("cancelled") }
            } catch (_: CancellationException) {
                threwCancellation = true
            }
            assertTrue(threwCancellation)

            val failure = controller.runSuspendCatching<Unit> { throw IllegalStateException("boom") }
            assertTrue(failure.isFailure)
        } finally {
            controller.closeForTest()
            engine.close()
        }
    }

    @Test
    fun logoutImmediatelyClearsLocalAuthCacheAndKeyEvenWhileHttpBlocks() {
        val ctx = testContext()
        val settings = AppSettingsStore(ctx)
        val engine = MeetingRoomEngine.createForHostTest(ctx)
        val overlayStops = AtomicInteger(0)
        val logoutArrived = CountDownLatch(1)
        val releaseLogout = CountDownLatch(1)
        val server = MockWebServer()
        server.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                return when (request.path) {
                    "/user/login" -> MockResponse().setBody(
                        """{"errCode":0,"data":{"token":"tok-u1","userID":"u1","nickname":"Alice","faceURL":""}}"""
                    )
                    "/user/logout" -> {
                        logoutArrived.countDown()
                        releaseLogout.await(5, TimeUnit.SECONDS)
                        MockResponse().setBody("""{"errCode":0,"data":{}}""")
                    }
                    else -> MockResponse().setResponseCode(404).setBody("""{"errCode":404}""")
                }
            }
        }
        server.start()
        val baseUrl = server.url("/").toString().trimEnd('/')
        val controller = AppSessionController(
            context = ctx,
            settingsStore = settings,
            meetingEngine = engine,
            mainDispatcher = Dispatchers.Unconfined,
            overlayStopper = { overlayStops.incrementAndGet() },
        )
        try {
            controller.login(
                account = "alice@cohavora.io",
                password = "password123",
                serverUrl = baseUrl,
                regUrl = baseUrl,
                allowInsecureHttp = true,
                remember = false,
                autoLogin = false,
            )
            awaitCondition { controller.uiState.value.isAuthenticated }

            val cache = ContactSnapshotCache(ctx)
            cache.saveEventSeq(baseUrl, "u1", 12L)
            assertEquals(12L, cache.loadEventSeq(baseUrl, "u1"))
            assertTrue(controller.setMeetingKey("test-key-material"))
            assertTrue(controller.uiState.value.hasMeetingKey)
            controller.setAiAssistantApiKey("sk-in-memory-secret")
            assertEquals("sk-in-memory-secret", controller.aiAssistantApiKey.value)

            controller.logout()
            // Before releaseLogout unlocks the HTTP response, local session & sensitive state must already be cleared.
            assertFalse(controller.uiState.value.isAuthenticated)
            assertNull(controller.uiState.value.currentUser)
            assertFalse(controller.uiState.value.hasMeetingKey)
            assertEquals("", controller.aiAssistantApiKey.value)
            assertEquals(0L, cache.loadEventSeq(baseUrl, "u1"))
            assertTrue(overlayStops.get() >= 1)
            assertTrue(logoutArrived.await(5, TimeUnit.SECONDS))
        } finally {
            releaseLogout.countDown()
            controller.closeForTest()
            engine.close()
            server.shutdown()
        }
    }

    @Test
    fun unauthenticatedSessionExitNavigatesToLoginAcrossLeaveAndEnded() {
        val ctx = testContext()
        val settings = AppSettingsStore(ctx)
        val engine = MeetingRoomEngine.createForHostTest(ctx)
        val overlayStops = AtomicInteger(0)
        val sessionEndedTrigger = MutableSharedFlow<Pair<String, String?>>(extraBufferCapacity = 4)
        val navEvents = java.util.concurrent.CopyOnWriteArrayList<AppNavEvent>()
        val controller = AppSessionController(
            context = ctx,
            settingsStore = settings,
            meetingEngine = engine,
            mainDispatcher = Dispatchers.Unconfined,
            overlayStopper = { overlayStops.incrementAndGet() },
            sessionEndedFlow = sessionEndedTrigger,
        )
        val collectorScope = kotlinx.coroutines.CoroutineScope(kotlinx.coroutines.SupervisorJob() + kotlinx.coroutines.Dispatchers.Unconfined)
        collectorScope.launch { controller.navEvents.collect { navEvents.add(it) } }
        try {
            controller.leaveActiveMeeting()
            assertEquals("", controller.uiState.value.activeMeetingId)
            assertTrue(overlayStops.get() >= 1)
            assertEquals(AppNavEvent.NavigateLogin, navEvents.lastOrNull())

            navEvents.clear()
            assertTrue(sessionEndedTrigger.tryEmit("" to "ended"))
            assertEquals(AppNavEvent.NavigateLogin, navEvents.lastOrNull())
        } finally {
            collectorScope.cancel()
            controller.closeForTest()
            engine.close()
        }
    }

    @Test
    fun aiAssistantApiKeyStaysInMemoryAndClearsOnAccountSwitch() {
        val ctx = testContext()
        val settings = AppSettingsStore(ctx)
        val engine = MeetingRoomEngine.createForHostTest(ctx)
        var currentUserId = "u1"
        val server = MockWebServer()
        server.dispatcher = object : Dispatcher() {
            override fun dispatch(request: RecordedRequest): MockResponse {
                return when (request.path) {
                    "/user/login" -> MockResponse().setBody(
                        """{"errCode":0,"data":{"token":"tok-$currentUserId","userID":"$currentUserId","nickname":"User-$currentUserId","faceURL":""}}"""
                    )
                    else -> MockResponse().setResponseCode(404).setBody("""{"errCode":404}""")
                }
            }
        }
        server.start()
        val baseUrl = server.url("/").toString().trimEnd('/')
        val controller = AppSessionController(
            context = ctx,
            settingsStore = settings,
            meetingEngine = engine,
            mainDispatcher = Dispatchers.Unconfined,
            overlayStopper = {},
        )
        try {
            controller.login("u1@cohavora.io", "password123", baseUrl, baseUrl, allowInsecureHttp = true, remember = false, autoLogin = false)
            awaitCondition { controller.uiState.value.currentUser?.userId == "u1" }

            controller.setAiAssistantApiKey("sk-temp-u1-key")
            assertEquals("sk-temp-u1-key", controller.aiAssistantApiKey.value)
            val allStoredPrefs = ctx.getSharedPreferences("cohavora_settings", Context.MODE_PRIVATE).all
            assertFalse(allStoredPrefs.values.any { it?.toString()?.contains("sk-temp-u1-key") == true })

            currentUserId = "u2"
            controller.login("u2@cohavora.io", "password123", baseUrl, baseUrl, allowInsecureHttp = true, remember = false, autoLogin = false)
            awaitCondition { controller.uiState.value.currentUser?.userId == "u2" }
            assertEquals("", controller.aiAssistantApiKey.value)
        } finally {
            controller.closeForTest()
            engine.close()
            server.shutdown()
        }
    }

    @Test
    fun appLanguageChangesRefreshDefaultGroupsTitleAndTrackStatusIsError() {
        AppLocale.withLanguageForTest(AppLanguage.English) {
            val ctx = testContext()
            val settings = AppSettingsStore(ctx)
            val engine = MeetingRoomEngine.createForHostTest(ctx)
            val controller = AppSessionController(
                context = ctx,
                settingsStore = settings,
                meetingEngine = engine,
                mainDispatcher = Dispatchers.Unconfined,
                overlayStopper = {},
            )
            try {
                assertEquals("Cohavora Meeting", controller.uiState.value.activeMeetingTitle)
                assertEquals("Client & Kernel Core", controller.uiState.value.contactGroups[0].name)
                assertEquals("Server & External Collab", controller.uiState.value.contactGroups[1].name)

                settings.setAppLanguage(AppLanguage.Chinese)
                assertEquals("Cohavora 会议", controller.uiState.value.activeMeetingTitle)
                assertEquals("客户端与内核核心组", controller.uiState.value.contactGroups[0].name)
                assertEquals("服务端与外部协作", controller.uiState.value.contactGroups[1].name)

                settings.setAppLanguage(AppLanguage.English)
                assertEquals("Cohavora Meeting", controller.uiState.value.activeMeetingTitle)
                assertEquals("Client & Kernel Core", controller.uiState.value.contactGroups[0].name)

                controller.createContactGroup("")
                assertTrue(controller.uiState.value.statusIsError)
                assertTrue(!controller.uiState.value.statusMessage.isNullOrBlank())
                controller.clearStatusMessage()
                assertFalse(controller.uiState.value.statusIsError)
                assertNull(controller.uiState.value.statusMessage)
            } finally {
                controller.closeForTest()
                engine.close()
            }
        }
    }
}
