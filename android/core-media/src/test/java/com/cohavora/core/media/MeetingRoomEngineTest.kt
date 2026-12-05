// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.core.model.AnnotationSyncAction
import com.cohavora.core.model.AnnotationSyncMessage
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.ChatMessageKind
import com.cohavora.core.model.ChatTransferStatus
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.NormalizedPoint
import com.cohavora.core.model.MeetingLayoutMode
import com.cohavora.core.model.RemoteControlPhase
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.SessionLifecyclePhase
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.StartupOutcome
import com.cohavora.core.model.StartupPhase
import com.cohavora.core.model.TrackStartupState
import com.cohavora.core.model.VideoCodecPreference
import com.cohavora.core.model.VideoFrameSize
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.core.model.WhiteboardTool
import com.cohavora.kernel.CohavoraKernelBridge
import com.cohavora.kernel.KernelV1
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import kotlinx.coroutines.CoroutineStart
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.json.JSONObject

class MeetingRoomEngineTest {

    private class FakeKernelRoomApi : KernelRoomApi {
        var nextRuntime = 11L
        var nextRoom = 22L
        var capabilitiesMask = 0L
        var connectCalls = 0
        var lastAutoSubscribe: Boolean? = null
        var connectStatus = 0
        var completeAsyncStatus = 0
        val configurePlanCalls = mutableListOf<List<Int>>()
        data class SubmittedViewportRecord(
            val roomHandle: Long,
            val viewRevision: Long,
            val layoutMode: Int,
            val stageContent: Int,
            val page: Int,
            val pageSize: Int,
            val stageWidth: Int,
            val stageHeight: Int,
            val devicePixelRatio: Double,
            val remoteVideoEnabled: Boolean,
            val windowVisible: Boolean,
            val speakingOnly: Boolean,
            val pinnedLocalTarget: Int,
            val pinnedIdentity: String?,
            val shareIdentity: String?,
            val shareSid: String?,
            val detachedShareActive: Boolean,
            val detachedShareVisible: Boolean,
            val detachedShareWidth: Int,
            val detachedShareHeight: Int,
            val detachedShareIdentity: String?,
            val detachedShareSid: String?
        )
        val submittedIntents = mutableListOf<SubmittedViewportRecord>()
        var lastEvents: KernelV1.Events? = null
        var onStatsRead: () -> Unit = {}
        val destroyed = CountDownLatch(1)
        var destroyedRooms = 0
        var nextAudioSourceHandle = 301L
        var audioPublishSeq = 0
        var audioPublishReturn = 0
        var deferAudioPublishResult = false
        var pendingAudioPublishResult: ((Int, String?, String?) -> Unit)? = null
        val publishedAudioKinds = mutableListOf<Int>()
        var audioMutedCalls = mutableListOf<Boolean>()
        val audioOutputMutedCalls = mutableListOf<Boolean>()
        val audioSourceMutedCalls = mutableListOf<Pair<Long, Boolean>>()
        var videoMutedCalls = mutableListOf<Boolean>()
        var trackMutedCalls = mutableListOf<Pair<String, Boolean>>()
        var videoMuteOnReconnectCount = 0
        var publishVideoCount = 0
        val publishedVideoCodecs = mutableListOf<String>()
        var videoPublishReturn = 0
        var deferVideoPublishResult = false
        var pendingVideoPublishResult: ((Int, String?, String?) -> Unit)? = null
        var nextPublishedVideoSid = "TR_video_1"
        var roomSidValue: String? = "RM_default"
        var nextNativeGeneration = 1L
        val sessionGenerationByRoom = mutableMapOf<Long, Long>()
        var recoverStatus = 0
        val recoverCalls = mutableListOf<Triple<Long, String, Long>>()
        val resolvedTrackSids = mutableMapOf<String, String?>()
        val unpublishedSids = mutableListOf<String>()
        var sentTexts = mutableListOf<Pair<String, String>>()
        val sentPackets = mutableListOf<Pair<String, ByteArray>>()
        var lastWbListener: CohavoraKernelBridge.WhiteboardListener? = null
        var wbConfigureCalls = mutableListOf<Triple<String, String, String>>()
        val derivedWhiteboardArgs = mutableListOf<Pair<String, String>>()
        var deriveDocIdOverride: ((String, String) -> String)? = null
        var submittedWbStrokes = mutableListOf<DoubleArray>()
        var wbRetiredCount = 0
        var encoderPref = "auto"
        var useUnifiedWbCommand = false
        val wbCommandLog = mutableListOf<Triple<Int, String?, Int>>()
        val wbLockedLog = mutableListOf<Boolean>()
        val statsResponses = ArrayDeque<String>()

        var participants = arrayOf(
            KernelV1.RoomParticipant("local-u1", "林晨", true),
            KernelV1.RoomParticipant("remote-u2", "周明", false)
        )

        override fun initRuntime(osVersion: String, deviceModel: String): Long = nextRuntime
        override fun shutdownRuntime(runtimeHandle: Long) = Unit
        override fun hasE2ee(): Boolean = true
        override fun capabilities(): Long = capabilitiesMask
        override fun setEncoderPreference(preference: String): Int {
            encoderPref = preference
            return 0
        }

        override fun createRoom(runtimeHandle: Long, events: KernelV1.Events): Long {
            lastEvents = events
            return nextRoom++
        }

        override fun destroyRoom(roomHandle: Long) {
            destroyedRooms++
            destroyed.countDown()
        }

        override fun connectAsync(
            roomHandle: Long,
            url: String,
            token: String,
            timeoutMs: Int,
            allowInsecure: Boolean,
            signalingOnly: Boolean,
            autoSubscribe: Boolean,
            onComplete: (Int, String?) -> Unit
        ): Int {
            lastAutoSubscribe = autoSubscribe
            return connectAsync(roomHandle, url, token, timeoutMs, allowInsecure, signalingOnly, onComplete)
        }

        override fun configureRemoteMediaPlan(
            roomHandle: Long,
            videoBudget: Int,
            defaultGridPageSize: Int,
            sidebarLimit: Int,
            coalesceWindowMs: Int
        ): Int {
            configurePlanCalls.add(listOf(videoBudget, defaultGridPageSize, sidebarLimit, coalesceWindowMs))
            return 0
        }

        override fun submitViewportIntent(
            roomHandle: Long,
            viewRevision: Long,
            layoutMode: Int,
            speakerLayout: Int,
            stageContent: Int,
            page: Int,
            pageSize: Int,
            stageWidth: Int,
            stageHeight: Int,
            devicePixelRatio: Double,
            remoteVideoEnabled: Boolean,
            windowVisible: Boolean,
            minimized: Boolean,
            speakingOnly: Boolean,
            localParticipantPresent: Boolean,
            localScreenSharePresent: Boolean,
            pinnedLocalTarget: Int,
            pinnedIdentity: String?,
            pinnedSid: String?,
            pinnedSource: Int,
            shareIdentity: String?,
            shareSid: String?,
            detachedShareActive: Boolean,
            detachedShareVisible: Boolean,
            detachedShareWidth: Int,
            detachedShareHeight: Int,
            detachedShareIdentity: String?,
            detachedShareSid: String?
        ): Int {
            submittedIntents.add(
                SubmittedViewportRecord(
                    roomHandle = roomHandle,
                    viewRevision = viewRevision,
                    layoutMode = layoutMode,
                    stageContent = stageContent,
                    page = page,
                    pageSize = pageSize,
                    stageWidth = stageWidth,
                    stageHeight = stageHeight,
                    devicePixelRatio = devicePixelRatio,
                    remoteVideoEnabled = remoteVideoEnabled,
                    windowVisible = windowVisible,
                    speakingOnly = speakingOnly,
                    pinnedLocalTarget = pinnedLocalTarget,
                    pinnedIdentity = pinnedIdentity,
                    shareIdentity = shareIdentity,
                    shareSid = shareSid,
                    detachedShareActive = detachedShareActive,
                    detachedShareVisible = detachedShareVisible,
                    detachedShareWidth = detachedShareWidth,
                    detachedShareHeight = detachedShareHeight,
                    detachedShareIdentity = detachedShareIdentity,
                    detachedShareSid = detachedShareSid
                )
            )
            return 0
        }

        override fun connectAsync(
            roomHandle: Long,
            url: String,
            token: String,
            timeoutMs: Int,
            allowInsecure: Boolean,
            signalingOnly: Boolean,
            onComplete: (Int, String?) -> Unit
        ): Int {
            connectCalls++
            if (connectStatus == 0) {
                if (completeAsyncStatus == 0) {
                    sessionGenerationByRoom[roomHandle] = nextNativeGeneration++
                }
                onComplete(completeAsyncStatus, if (completeAsyncStatus == 0) null else "auth_rejected")
            }
            return connectStatus
        }

        override fun disconnectAsync(roomHandle: Long, onComplete: (Int, String?) -> Unit): Int {
            sessionGenerationByRoom.remove(roomHandle)
            onComplete(0, null)
            return 0
        }

        override fun roomParticipants(roomHandle: Long): Array<KernelV1.RoomParticipant> = participants
        override fun roomSid(roomHandle: Long): String? = roomSidValue
        override fun roomSessionGeneration(roomHandle: Long): Long = sessionGenerationByRoom[roomHandle] ?: 0L
        override fun resolveLocalTrackSid(roomHandle: Long, sid: String): String? =
            if (resolvedTrackSids.containsKey(sid)) resolvedTrackSids[sid] else sid
        override fun createAudioSource(runtimeHandle: Long, rate: Int, channels: Int, queueMs: Int): Long =
            nextAudioSourceHandle++
        override fun destroyAudioSource(sourceHandle: Long) = Unit
        override fun muteAudioOnReconnect(sourceHandle: Long) = Unit

        override fun publishAudio(
            roomHandle: Long,
            sourceHandle: Long,
            kind: Int,
            name: String,
            codec: String,
            bitrate: Int,
            dtx: Boolean,
            red: Boolean,
            onResult: (Int, String?, String?) -> Unit
        ): Int {
            publishedAudioKinds.add(kind)
            if (audioPublishReturn != 0) return audioPublishReturn
            if (deferAudioPublishResult) {
                pendingAudioPublishResult = onResult
                return 0
            }
            audioPublishSeq++
            onResult(0, "TR_audio_$audioPublishSeq", null)
            return 0
        }

        override fun setLocalAudioMuted(
            roomHandle: Long,
            sourceHandle: Long,
            muted: Boolean,
            onResult: (Int, String?) -> Unit
        ): Int {
            audioMutedCalls.add(muted)
            audioSourceMutedCalls.add(sourceHandle to muted)
            onResult(0, null)
            return 0
        }

        override fun setAudioOutputMuted(roomHandle: Long, muted: Boolean): Int {
            audioOutputMutedCalls.add(muted)
            return 0
        }

        override fun createVideoSource(runtimeHandle: Long, width: Int, height: Int): Long = 401L
        override fun destroyVideoSource(sourceHandle: Long) = Unit
        override fun muteVideoOnReconnect(sourceHandle: Long) {
            videoMuteOnReconnectCount++
        }

        override fun publishVideo(
            roomHandle: Long,
            sourceHandle: Long,
            kind: Int,
            name: String,
            codec: String,
            simulcast: Boolean,
            onResult: (Int, String?, String?) -> Unit
        ): Int {
            publishVideoCount++
            publishedVideoCodecs.add(codec)
            if (videoPublishReturn != 0) return videoPublishReturn
            if (deferVideoPublishResult) {
                pendingVideoPublishResult = onResult
                return 0
            }
            onResult(0, nextPublishedVideoSid, null)
            return 0
        }

        override fun setLocalTrackMuted(
            roomHandle: Long,
            sid: String,
            muted: Boolean,
            onResult: (Int, String?) -> Unit
        ): Int {
            trackMutedCalls.add(sid to muted)
            onResult(0, null)
            return 0
        }

        override fun setLocalVideoMuted(
            roomHandle: Long,
            sourceHandle: Long,
            muted: Boolean,
            onResult: (Int, String?) -> Unit
        ): Int {
            videoMutedCalls.add(muted)
            onResult(0, null)
            return 0
        }

        override fun sendText(roomHandle: Long, topic: String, utf8: ByteArray): Int {
            sentTexts.add(topic to utf8.toString(Charsets.UTF_8))
            return 0
        }

        override fun sendPacket(
            roomHandle: Long,
            topic: String,
            payload: ByteArray,
            reliable: Boolean,
            destinations: Array<String>?
        ): Int {
            sentPackets.add(topic to payload)
            return 0
        }

        override fun enableE2ee(
            roomHandle: Long,
            type: Int,
            key: ByteArray,
            index: Int,
            ringSize: Int,
            shared: Boolean
        ): Int = 0

        override fun recoverE2eeSharedKey(roomHandle: Long, key: ByteArray, expectedGeneration: Long): Int {
            recoverCalls.add(Triple(roomHandle, key.toString(Charsets.US_ASCII), expectedGeneration))
            val curGen = sessionGenerationByRoom[roomHandle] ?: 0L
            if (curGen == 0L || curGen != expectedGeneration) return 2
            return recoverStatus
        }

        override fun unpublishTrack(roomHandle: Long, sid: String, onResult: (Int, String?) -> Unit): Int {
            unpublishedSids.add(sid)
            onResult(0, null)
            return 0
        }

        override fun deriveWhiteboardDocumentId(meetingId: String, roomSid: String): String {
            derivedWhiteboardArgs.add(meetingId to roomSid)
            return deriveDocIdOverride?.invoke(meetingId, roomSid) ?: "doc-$meetingId"
        }

        override fun configureWhiteboard(
            roomHandle: Long,
            documentId: String,
            localIdentity: String,
            authorityIdentity: String,
            tickMs: Int,
            listener: CohavoraKernelBridge.WhiteboardListener
        ): Int {
            lastWbListener = listener
            wbConfigureCalls.add(Triple(documentId, localIdentity, authorityIdentity))
            return 0
        }

        override fun submitWhiteboardStroke(
            roomHandle: Long,
            commandId: String,
            objectId: String,
            pageId: String,
            pageEpoch: Long,
            interactionEpoch: Long,
            colorArgb: Int,
            width: Double,
            pointsXY: DoubleArray
        ): Int {
            submittedWbStrokes.add(pointsXY)
            return 0
        }

        override fun retireWhiteboard(roomHandle: Long) {
            wbRetiredCount++
        }

        override fun roomStatsJson(roomHandle: Long): String? {
            onStatsRead()
            return if (statsResponses.isEmpty()) null else statsResponses.removeFirst()
        }

        override fun submitWhiteboardCommand(
            roomHandle: Long,
            commandKind: Int,
            commandId: String,
            pageId: String,
            pageEpoch: Long,
            interactionEpoch: Long,
            targetId: String?,
            objectId: String?,
            objectKind: Int,
            colorArgb: Int,
            width: Double,
            fontSize: Double,
            text: String?,
            pointsXY: DoubleArray?
        ): Int {
            if (!useUnifiedWbCommand) return -1
            wbCommandLog.add(Triple(commandKind, targetId, objectKind))
            return 0
        }

        override fun setWhiteboardLocked(roomHandle: Long, locked: Boolean): Int {
            wbLockedLog.add(locked)
            return 0
        }
    }

    private fun createEngine(api: FakeKernelRoomApi): MeetingRoomEngine {
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        return MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            enqueueRemoteAudio = { _, _, _, _ -> },
            removeRemoteAudio = {},
            clearRemoteAudio = {},
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = { router.close() }
        )
    }

    @Test
    fun joinTransitionsToInMeetingReceivesTrackAndChatAndIgnoresStaleCallbacks() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "lk-tok", "842910365"),
                title = "Phase 2 测试会议",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = true,
                enableE2ee = true,
                e2eeSharedKey = ByteArray(32) { 1 },
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            val st = engine.uiState.value
            assertEquals(StartupPhase.InMeeting, st.startupPhase)
            assertEquals(RoomConnectionBannerState.Connected, st.connectionState)
            assertTrue(st.micEnabled)
            assertTrue(st.camEnabled)
            assertEquals(2, st.participants.size)

            val firstEvents = api.lastEvents!!
            firstEvents.onSubscribed("remote-u2", "TR_remote_v1", 2, 1)
            firstEvents.onText("remote-u2", "lk.chat", "s1", "hello from remote".toByteArray())
            engine.sendChatMessage("hi team")
            engine.flushOwnerForTesting()

            val updated = engine.uiState.value
            val remote = updated.participants.first { it.identity == "remote-u2" }
            assertTrue(remote.videoEnabled)
            assertEquals("remote-u2:TR_remote_v1", remote.videoTrackKey)
            assertEquals(2, updated.chatMessages.size)
            assertEquals("hello from remote", updated.chatMessages[0].content)
            assertEquals("hi team", updated.chatMessages[1].content)
            assertTrue(updated.chatMessages[1].isMine)
            val chatPkt = api.sentPackets.last { it.first == MeetingRoomEngine.WINDOWS_CHAT_TOPIC }
            val chatJson = JSONObject(chatPkt.second.toString(Charsets.UTF_8))
            assertEquals("chat_text", chatJson.getString("om_type"))
            assertEquals("hi team", chatJson.getString("text"))
            assertTrue(chatJson.getString("msgId").isNotBlank())
            assertTrue(chatJson.getLong("seq") > 0L)

            // Reconnect then recover
            firstEvents.onReconnecting()
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Reconnecting, engine.uiState.value.connectionState)
            assertFalse(engine.uiState.value.micEnabled)

            firstEvents.onReconnected()
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Connected, engine.uiState.value.connectionState)

            // Leave and confirm stale callback from old epoch does not alter state
            engine.leaveRoom()
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Idle, engine.uiState.value.connectionState)
            assertTrue(api.destroyedRooms >= 1)

            firstEvents.onText("remote-u2", "lk.chat", "s2", "late stale message".toByteArray())
            engine.flushOwnerForTesting()
            assertEquals(0, engine.uiState.value.chatMessages.size)
        } finally {
            engine.close()
        }
    }

    @Test
    fun requiredEncryptionWithoutKeyRetiresRoomBeforeConnect() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                LiveKitAuthCredentials("wss://lk.example.com", "token", "111"),
                "meeting", "111", "local", false, true, true, true,
                VideoCodecPreference.Av1Fallback, AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            assertEquals(0, api.connectCalls)
            assertEquals(1, api.destroyedRooms)
            assertEquals(StartupPhase.Idle, engine.uiState.value.startupPhase)
        } finally { engine.close() }
    }

    @Test
    fun connectFailureRollsBackTransactionToIdle() {
        DiagnosticEventRingBuffer.clear()
        val api = FakeKernelRoomApi().apply { completeAsyncStatus = 5 }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "bad-tok", "111"),
                title = "失败回滚测试",
                code = "111",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.Av1Fallback,
                audioRoute = AudioRoute.Earpiece
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            val st = engine.uiState.value
            assertEquals(StartupPhase.Idle, st.startupPhase)
            assertEquals(RoomConnectionBannerState.Idle, st.connectionState)
            assertEquals("auth_rejected", st.bannerMessage)
            assertEquals("software", api.encoderPref)
            assertEquals(1, api.destroyedRooms)
            val facts = DiagnosticEventRingBuffer.snapshot().mapNotNull { it.meeting }
            val started = facts.single { it.event == MeetingDiagnosticEvent.ConnectStarted }
            val failed = facts.single { it.event == MeetingDiagnosticEvent.ConnectTerminal }
            assertEquals(started.sessionGeneration, failed.sessionGeneration)
            assertEquals(started.operationRevision, failed.operationRevision)
            assertEquals(MeetingDiagnosticOutcome.Failure, failed.outcome)
            assertEquals(MeetingDiagnosticStage.ConnectingRoom, failed.stage)
            assertEquals(MeetingDiagnosticError.ConnectFailed, failed.error)
        } finally {
            engine.close()
            DiagnosticEventRingBuffer.clear()
        }
    }

    @Test
    fun whiteboardProjectionAndStrokeSubmissionFlow() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "lk-tok", "842910365"),
                title = "白板测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()

            engine.updateMeetingHost("842910365", "remote-u2")
            engine.openWhiteboardSession()
            engine.flushOwnerForTesting()

            val snapJson = """
                {
                  "version": 2, "id": "doc-842910365", "owner": "remote-u2", "active": "page-1",
                  "interactionEpoch": "2",
                  "pages": [{
                    "id": "page-1", "epoch": "3", "width": 1920.0, "height": 1080.0,
                    "objects": [{
                      "id": "obj-1", "author": "remote-u2", "kind": 0, "color": 255, "width": 4.0,
                      "fontSize": 28.0, "points": [[192.0, 270.0], [960.0, 540.0]], "text": ""
                    }]
                  }]
                }
            """.trimIndent()
            api.lastWbListener!!.onProjection(1L, 1, true, false, true, "doc-842910365", "local-u1", "remote-u2", "page-1", 3L, 2L, snapJson)
            engine.flushOwnerForTesting()

            val wb = engine.whiteboardState.value
            assertTrue(wb.connectedToKernel)
            assertEquals(1, wb.pages.size)
            assertEquals(1, wb.pages[0].strokes.size)
            assertEquals(0.5f, wb.pages[0].strokes[0].points[1].x, 0.001f)

            engine.submitWhiteboardStroke(
                WhiteboardStrokeUi(
                    id = "s-local",
                    tool = WhiteboardTool.Pen,
                    colorArgb = 0xFFE11D48,
                    strokeWidthDp = 4f,
                    points = listOf(NormalizedPoint(0.25f, 0.5f), NormalizedPoint(0.5f, 1.0f))
                )
            )
            engine.flushOwnerForTesting()
            assertEquals(1, api.submittedWbStrokes.size)
            assertEquals(480.0, api.submittedWbStrokes[0][0], 0.01)
            assertEquals(1080.0, api.submittedWbStrokes[0][3], 0.01)

            engine.closeWhiteboardSession()
            engine.flushOwnerForTesting()
            assertEquals(1, api.wbRetiredCount)
        } finally {
            engine.close()
        }
    }

    @Test
    fun whiteboardIgnoresPeerSuppliedDocumentAndAuthority() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "lk-tok", "842910365"),
                title = "白板自动重绑测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()

            engine.openWhiteboardSession()
            engine.flushOwnerForTesting()
            assertTrue(api.wbConfigureCalls.isEmpty())
            assertFalse(engine.whiteboardState.value.canAdmin)
            engine.updateMeetingHost("842910365", "remote-u2")
            engine.openWhiteboardSession()
            engine.flushOwnerForTesting()
            assertEquals(1, api.wbConfigureCalls.size)
            assertEquals("doc-842910365", api.wbConfigureCalls[0].first)

            val descriptorPacket = """
                {"v":1,"kind":"descriptor","documentId":"board-desktop-sid-123","authority":"host-desktop","seq":"1","locked":false,"writersOpen":true,"writers":[],"snapshotHash":"0123456789abcdef"}
            """.trimIndent().toByteArray(Charsets.UTF_8)
            api.lastEvents!!.onPacket("host-desktop", "whiteboard.v1.control", descriptorPacket)
            engine.flushOwnerForTesting()

            assertEquals(1, api.wbConfigureCalls.size)
            assertEquals(Triple("doc-842910365", "local-u1", "remote-u2"), api.wbConfigureCalls.single())

            engine.updateMeetingHost("842910365", "new-host")
            engine.flushOwnerForTesting()
            assertEquals("new-host", api.wbConfigureCalls.last().third)
        } finally {
            engine.close()
        }
    }

    @Test
    fun annotationSyncBusReceivesRemoteAndTransmitsLocalPackets() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            AnnotationSyncBus.resetToDefaultForMeeting(clearStrokes = true)
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "lk-tok", "842910365"),
                title = "批注同步测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()

            val remoteMsg = AnnotationSyncMessage(
                action = AnnotationSyncAction.Add,
                stroke = WhiteboardStrokeUi(
                    id = "rem-1",
                    tool = WhiteboardTool.Rectangle,
                    colorArgb = 0xFF0969DAL,
                    strokeWidthDp = 3f,
                    start = NormalizedPoint(0.1f, 0.2f),
                    end = NormalizedPoint(0.6f, 0.7f)
                )
            )
            api.lastEvents!!.onPacket("remote-u2", AnnotationPacketCodec.TOPIC, AnnotationPacketCodec.encode(remoteMsg))
            engine.flushOwnerForTesting()
            assertEquals(1, AnnotationSyncBus.strokes.value.size)
            assertEquals("rem-1", AnnotationSyncBus.strokes.value[0].id)

            AnnotationSyncBus.addLocalStroke(
                WhiteboardStrokeUi(
                    id = "loc-1",
                    tool = WhiteboardTool.Pen,
                    colorArgb = 0xFFE11D48L,
                    strokeWidthDp = 4f,
                    points = listOf(NormalizedPoint(0.2f, 0.3f), NormalizedPoint(0.4f, 0.5f))
                )
            )
            engine.flushOwnerForTesting()
            assertEquals(1, api.sentPackets.count { it.first == AnnotationPacketCodec.TOPIC })
            assertEquals(2, AnnotationSyncBus.strokes.value.size)
        } finally {
            AnnotationSyncBus.setOutboundSender(null)
            AnnotationSyncBus.resetToDefaultForMeeting(clearStrokes = true)
            engine.close()
        }
    }

    @Test
    fun `placeholder participant-name falls back to local displayName and remote resolver`() {
        for (lang in listOf(AppLanguage.Chinese, AppLanguage.English)) {
            AppLocale.withLanguageForTest(lang) {
                val api = FakeKernelRoomApi().apply {
                    participants = arrayOf(
                        KernelV1.RoomParticipant("00010006", "participant-name", true),
                        KernelV1.RoomParticipant("00010000", "participant-name", false),
                        KernelV1.RoomParticipant("00010009", "participant-name", false)
                    )
                }
                val engine = createEngine(api)
                try {
                    engine.joinRoom(
                        credentials = LiveKitAuthCredentials("wss://lk.example.com", "lk-tok", "000000411"),
                        title = "t6 的快速会议",
                        code = "000 000 411",
                        localDisplayName = "t6",
                        allowInsecureHttp = true,
                        autoMicOnJoin = false,
                        autoCamOnJoin = false,
                        enableE2ee = false,
                        codecPreference = VideoCodecPreference.H264Hardware,
                        audioRoute = AudioRoute.Speaker,
                        participantNameResolver = { uid -> if (uid == "00010000") "张工" else null }
                    )
                    engine.flushOwnerForTesting()
                    api.lastEvents!!.onConnected()
                    engine.flushOwnerForTesting()

                    val participants = engine.uiState.value.participants
                    assertEquals(3, participants.size)
                    val expectedLocalDisplay = if (lang == AppLanguage.Chinese) "t6 (我)" else "t6 (Me)"
                    assertEquals(expectedLocalDisplay, participants[0].displayName)
                    val byId = participants.associateBy { it.identity }
                    assertEquals(expectedLocalDisplay, byId["00010006"]?.displayName)
                    assertEquals("张工", byId["00010000"]?.displayName)
                    assertEquals("00010009", byId["00010009"]?.displayName)
                    assertFalse(participants.any { it.displayName.contains("participant-name", ignoreCase = true) })
                } finally {
                    engine.close()
                }
            }
        }
    }

    @Test
    fun `emits sessionEnded on connection failure rollback and disconnect`() = runBlocking {
        val api = FakeKernelRoomApi().apply { completeAsyncStatus = 5 }
        val engine = createEngine(api)
        val events = mutableListOf<Pair<String, String?>>()
        val job = launch(Dispatchers.Unconfined, start = CoroutineStart.UNDISPATCHED) {
            engine.sessionEnded.collect { events.add(it) }
        }
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "bad-tok", "842910365"),
                title = "失败事件测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertEquals(listOf("842910365" to "auth_rejected"), events)

            api.completeAsyncStatus = 0
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "good-tok", "842910365"),
                title = "断线事件测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            api.lastEvents!!.onDisconnected(4001, "room_closed")
            engine.flushOwnerForTesting()
            assertEquals(2, events.size)
            assertEquals("842910365" to "room_closed", events[1])
        } finally {
            job.cancel()
            engine.close()
        }
    }

    @Test
    fun `concurrent onAudio and session lifecycle transitions do not race`() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        val stop = java.util.concurrent.atomic.AtomicBoolean(false)
        val audioErrors = java.util.concurrent.atomic.AtomicInteger(0)
        val loudPcm = ShortArray(480) { 2000 }
        val audioThreads = (1..2).map { idx ->
            Thread({
                while (!stop.get()) {
                    try {
                        api.lastEvents?.onAudio("remote-u$idx", "TR_a$idx", loudPcm, 48_000, 1)
                    } catch (_: Throwable) {
                        audioErrors.incrementAndGet()
                    }
                    Thread.yield()
                }
            }, "test-audio-spam-$idx").apply { start() }
        }
        try {
            repeat(5) { round ->
                engine.joinRoom(
                    credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok-$round", "900$round"),
                    title = "并发压测 $round",
                    code = "900 $round",
                    localDisplayName = "林晨",
                    allowInsecureHttp = false,
                    autoMicOnJoin = false,
                    autoCamOnJoin = false,
                    enableE2ee = false,
                    codecPreference = VideoCodecPreference.H264Hardware,
                    audioRoute = AudioRoute.Speaker
                )
                engine.flushOwnerForTesting()
                engine.flushOwnerForTesting()
                Thread.sleep(10)
                engine.leaveRoom()
                engine.flushOwnerForTesting()
            }
            assertEquals(0, audioErrors.get())
            assertEquals(RoomConnectionBannerState.Idle, engine.uiState.value.connectionState)
        } finally {
            stop.set(true)
            audioThreads.forEach { it.join(1_000L) }
            engine.close()
        }
    }

    @Test
    fun windowsChatEnvelopeHandlesTextRecallPrivateAndIgnoresMediaChunks() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "聊天互通测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            val events = api.lastEvents!!

            // 1. Group chat JSON from desktop client and duplicate msgId deduplication
            val pubMsg = """{"om_type":"chat_text","seq":101,"msgId":"w-1","text":"大家好"}""".toByteArray(Charsets.UTF_8)
            events.onPacket("remote-u2", "chat", pubMsg)
            events.onPacket("remote-u2", "chat", pubMsg)

            // 2. Private chat to other participants should be filtered out; private chat to local-u1 is displayed normally
            events.onPacket(
                "remote-u2",
                "chat",
                """{"om_type":"chat_text","seq":102,"msgId":"w-2","text":"密语","private":true,"to":"other-u3"}""".toByteArray(Charsets.UTF_8)
            )
            events.onPacket(
                "remote-u2",
                "chat",
                """{"om_type":"chat_text","seq":103,"msgId":"w-3","text":"私聊给你","private":true,"to":"local-u1"}""".toByteArray(Charsets.UTF_8)
            )

            // 3. Media transport control chunks must not pollute the chat message list
            events.onPacket(
                "remote-u2",
                "chat",
                """{"om_type":"media_start","transferId":"t1","totalChunks":2}""".toByteArray(Charsets.UTF_8)
            )
            events.onPacket(
                "remote-u2",
                "chat",
                """{"om_type":"media_chunk","transferId":"t1","chunkIndex":0}""".toByteArray(Charsets.UTF_8)
            )
            engine.flushOwnerForTesting()

            val mid = engine.uiState.value.chatMessages
            assertEquals(listOf("w-1", "w-3"), mid.map { it.id })
            assertEquals(listOf("大家好", "私聊给你"), mid.map { it.content })
            assertEquals("周明", mid[0].senderName)

            // 4. Recalled message removes the corresponding chat bubble
            events.onPacket(
                "remote-u2",
                "chat",
                """{"om_type":"chat_recall","msgId":"w-1"}""".toByteArray(Charsets.UTF_8)
            )
            engine.flushOwnerForTesting()

            val afterRecall = engine.uiState.value.chatMessages
            assertEquals(listOf("w-3"), afterRecall.map { it.id })
        } finally {
            engine.close()
        }
    }

    @Test
    fun reconnectSyncsRoomSidLocalTrackSidsAndWhiteboardDocumentId() {
        DiagnosticEventRingBuffer.clear()
        val api = FakeKernelRoomApi().apply {
            roomSidValue = "RM_init"
            deriveDocIdOverride = { m, sid -> "doc-$m-$sid" }
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "重连同步测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertEquals(1, api.videoMuteOnReconnectCount)
            assertEquals(1, api.publishVideoCount)

            engine.updateMeetingHost("842910365", "remote-u2")
            engine.openWhiteboardSession()
            engine.flushOwnerForTesting()
            assertEquals("842910365" to "RM_init", api.derivedWhiteboardArgs.last())
            assertEquals("doc-842910365-RM_init", api.wbConfigureCalls.last().first)

            // Simulate full disconnect/reconnect causing roomSid and locally published video track SID to change
            val events = api.lastEvents!!
            events.onReconnecting()
            engine.flushOwnerForTesting()

            api.roomSidValue = "RM_reconn"
            api.resolvedTrackSids["TR_video_1"] = "TR_video_2"
            events.onReconnected()
            engine.flushOwnerForTesting()

            assertTrue(api.audioMutedCalls.last())
            assertTrue(api.videoMutedCalls.last())
            assertEquals("842910365" to "RM_reconn", api.derivedWhiteboardArgs.last())
            assertEquals("doc-842910365-RM_reconn", api.wbConfigureCalls.last().first)

            // When restoring the camera toggle, prefer mute control based on videoSource
            engine.setCamera(true)
            engine.flushOwnerForTesting()
            assertFalse(api.videoMutedCalls.last())
            assertEquals(1, api.publishVideoCount)

            // If the published video track SID cannot be resolved after reconnect, reset state so next enable calls publishVideo again
            events.onReconnecting()
            engine.flushOwnerForTesting()
            api.resolvedTrackSids["TR_video_1"] = null
            api.resolvedTrackSids["TR_video_2"] = null
            api.nextPublishedVideoSid = "TR_video_3"
            events.onReconnected()
            engine.flushOwnerForTesting()

            engine.setCamera(true)
            engine.flushOwnerForTesting()
            assertEquals(2, api.publishVideoCount)
            engine.leaveRoom()
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            val facts = DiagnosticEventRingBuffer.snapshot().mapNotNull { it.meeting }
            val reconnects = facts.filter { it.event == MeetingDiagnosticEvent.ReconnectStarted }
            val recovered = facts.filter { it.event == MeetingDiagnosticEvent.ReconnectTerminal }
            assertEquals(2, reconnects.map { it.operationRevision }.distinct().size)
            assertEquals(reconnects.map { it.operationRevision }, recovered.map { it.operationRevision })
            assertTrue(recovered.all { it.outcome == MeetingDiagnosticOutcome.Success })
            val left = facts.single { it.event == MeetingDiagnosticEvent.SessionStopped }
            assertEquals(MeetingDiagnosticOutcome.Success, left.outcome)
            assertTrue(facts.all { it.sessionGeneration == left.sessionGeneration })
        } finally {
            engine.close()
            DiagnosticEventRingBuffer.clear()
        }
    }

    @Test
    fun onAudioDrivesSpeakingIndicatorWithoutExternalAudioPlayback() {
        val api = FakeKernelRoomApi()
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = { router.close() }
        )
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "音频指示测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()

            val loudPcm = ShortArray(480) { 3000 }
            api.lastEvents!!.onAudio("remote-u2", "TR_audio_remote", loudPcm, 48_000, 1)
            engine.flushOwnerForTesting()

            assertTrue(engine.uiState.value.participants.first { it.identity == "remote-u2" }.speaking)

            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.participants.first { it.identity == "remote-u2" }.speaking)
        } finally {
            engine.close()
        }
    }

    @Test
    fun codecPreferenceInitialFrontCameraAndAudioHotplugUpdateRoomState() {
        for (lang in listOf(AppLanguage.Chinese, AppLanguage.English)) {
            AppLocale.withLanguageForTest(lang) {
                val api = FakeKernelRoomApi()
                val router = VideoRenderRouter(
                    frameBackend = object : FrameAccessBackend {
                        override fun frameInfo(frameHandle: Long): LongArray? = null
                        override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                        override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                        override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
                    },
                    glBackend = object : GlRendererBackend {
                        override val isAvailable: Boolean = false
                        override fun createContext(): Long = 0L
                        override fun destroyContext(ctxHandle: Long) {}
                        override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                        override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                        override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                        override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                        override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                        override fun closeFd(fd: Int) {}
                    }
                )
                var hotplugCallback: ((AudioRoute?, String) -> Unit)? = null
                var hotplugStartCount = 0
                var hotplugStopCount = 0
                val routeRequests = mutableListOf<AudioRoute>()
                val camFrontHistory = mutableListOf<Boolean>()
                val engine = MeetingRoomEngine(
                    api = api,
                    videoRenderRouter = router,
                    audioRouteApplier = {
                        routeRequests.add(it)
                        if (it == AudioRoute.BluetoothSco) null else it
                    },
                    audioRouteReleaser = {},
                    audioRouteLabelProvider = { route ->
                        if (route == AudioRoute.Speaker) AppStrings.get(S.media_audio_route_speaker) else route.label
                    },
                    audioHotplugStarter = { cb ->
                        hotplugStartCount++
                        hotplugCallback = cb
                    },
                    audioHotplugStopper = {
                        hotplugStopCount++
                        hotplugCallback = null
                    },
                    permissionChecker = { true },
                    micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
                    camStarter = { _, front, _ ->
                        camFrontHistory.add(front)
                        object : CaptureControl { override fun close() {} }
                    },
                    closeOwnedResources = { router.close() }
                )
                try {
                    engine.applyAudioRoute(AudioRoute.BluetoothSco)
                    engine.flushOwnerForTesting()
                    assertTrue(routeRequests.isEmpty())
                    engine.joinRoom(
                        credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                        title = "热插拔与编码测试",
                        code = "842 910 365",
                        localDisplayName = "林晨",
                        allowInsecureHttp = false,
                        autoMicOnJoin = false,
                        autoCamOnJoin = false,
                        enableE2ee = false,
                        codecPreference = VideoCodecPreference.HevcPowerSave,
                        audioRoute = AudioRoute.Speaker,
                        initialFrontCamera = false
                    )
                    engine.flushOwnerForTesting()

                    assertFalse(engine.uiState.value.frontCamera)
                    assertEquals("auto", api.encoderPref)

                    api.lastEvents!!.onConnected()
                    engine.flushOwnerForTesting()
                    assertTrue(hotplugStartCount == 1 && hotplugCallback != null)
                    assertEquals(
                        if (lang == AppLanguage.Chinese) "扬声器" else "Speaker",
                        engine.uiState.value.activeAudioDeviceLabel
                    )

                    engine.setCamera(true)
                    engine.flushOwnerForTesting()
                    assertEquals(listOf(false), camFrontHistory)
                    assertEquals("h265", api.publishedVideoCodecs.last())

                    engine.applyAudioRoute(AudioRoute.BluetoothSco)
                    engine.flushOwnerForTesting()
                    assertEquals(AudioRoute.Speaker, engine.uiState.value.audioRoute)
                    assertEquals(
                        if (lang == AppLanguage.Chinese) "正在确认音频设备" else "Checking audio device",
                        engine.uiState.value.activeAudioDeviceLabel
                    )
                    hotplugCallback!!.invoke(AudioRoute.BluetoothSco, "蓝牙耳机 (WH-1000XM5)")
                    engine.flushOwnerForTesting()
                    assertEquals(AudioRoute.BluetoothSco, engine.uiState.value.audioRoute)
                    assertEquals("蓝牙耳机 (WH-1000XM5)", engine.uiState.value.activeAudioDeviceLabel)
                    assertTrue(engine.uiState.value.bannerMessage?.contains("蓝牙耳机 (WH-1000XM5)") == true)

                    engine.updateCodecPreference(VideoCodecPreference.Av1Fallback)
                    engine.flushOwnerForTesting()
                    assertEquals("software", api.encoderPref)
                    assertTrue(engine.uiState.value.bannerMessage?.contains(VideoCodecPreference.Av1Fallback.label) == true)

                    engine.leaveRoom()
                    engine.flushOwnerForTesting()
                    assertTrue(hotplugStopCount >= 1)
                } finally {
                    engine.close()
                }
            }
        }
    }

    @Test
    fun closeDrainsActiveStatsReadBeforeDestroyingRoom() {
        val entered = CountDownLatch(1)
        val release = CountDownLatch(1)
        val api = FakeKernelRoomApi()
        api.onStatsRead = {
            entered.countDown()
            release.await(5, TimeUnit.SECONDS)
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                "stats", "842910365", "local", false, false, false, false,
                VideoCodecPreference.H264Hardware, AudioRoute.Speaker)
            assertTrue(engine.flushOwnerForTesting())
            val poll = Thread { engine.pollQosStatsForTesting() }.apply { start() }
            assertTrue(entered.await(2, TimeUnit.SECONDS))
            engine.close()
            assertFalse(api.destroyed.await(150, TimeUnit.MILLISECONDS))
            release.countDown()
            assertTrue(api.destroyed.await(2, TimeUnit.SECONDS))
            poll.join(2_000)
        } finally {
            release.countDown()
            engine.close()
        }
    }

    @Test
    fun qosStatsPollingAndFullWhiteboardCommandsUpdateRoomAndWhiteboardState() {
        val api = FakeKernelRoomApi().apply {
            useUnifiedWbCommand = true
            statsResponses.addLast(
                """{"timestampMs":1000,"rttMs":32.0,"jitterMs":4.0,"packetLossPercent":0.0,"totalBytesSent":10000,"totalBytesReceived":20000,"videoSendWidth":1280,"videoSendHeight":720,"videoSendFps":30.0,"videoSendCodec":"H264","powerEfficientEncoder":true}"""
            )
            statsResponses.addLast(
                """{"timestampMs":3000,"rttMs":42.0,"jitterMs":4.5,"packetLossPercent":0.0,"totalBytesSent":260000,"totalBytesReceived":520000,"inboundPacketsReceived":500,"inboundPacketsLost":0,"videoSendWidth":1280,"videoSendHeight":720,"videoSendFps":30.0,"videoSendCodec":"H264","powerEfficientEncoder":true}"""
            )
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "P2 QoS 与白板测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()

            assertTrue(engine.pollQosStatsForTesting())
            assertTrue(engine.pollQosStatsForTesting())
            val qos = engine.liveTicker.value.qosMetrics
            assertFalse(engine.uiState.value.qosMetrics.available)
            assertTrue(qos.available)
            assertEquals(1000, qos.uplinkKbps)
            assertEquals(2000, qos.downlinkKbps)
            assertEquals(2, qos.history.size)

            engine.updateMeetingHost("842910365", "local-u1")
            engine.openWhiteboardSession()
            engine.flushOwnerForTesting()
            assertFalse(engine.whiteboardState.value.canAdmin)
            api.lastWbListener!!.onProjection(1L, 1, true, true, false, "doc-842910365",
                "local-u1", "local-u1", "page-1", 1L, 1L, "{}")
            engine.flushOwnerForTesting()
            engine.submitWhiteboardStroke(
                WhiteboardStrokeUi(
                    id = "rect-1",
                    tool = WhiteboardTool.Rectangle,
                    colorArgb = 0xFF0969DA,
                    strokeWidthDp = 3f,
                    start = com.cohavora.core.model.NormalizedPoint(0.2f, 0.2f),
                    end = com.cohavora.core.model.NormalizedPoint(0.6f, 0.6f)
                )
            )
            engine.undoWhiteboard()
            engine.redoWhiteboard()
            engine.eraseWhiteboardObject("rect-1")
            engine.clearWhiteboardPage()
            engine.addWhiteboardPage()
            engine.selectWhiteboardPage("page-2")
            engine.setWhiteboardLocked(true)
            engine.flushOwnerForTesting()

            assertEquals(listOf(0, 2, 3, 1, 4, 5, 6), api.wbCommandLog.map { it.first })
            assertEquals(3, api.wbCommandLog[0].third) // Rectangle kind == 3
            assertEquals("rect-1", api.wbCommandLog[3].second)
            assertEquals("page-2", api.wbCommandLog[6].second)
            assertEquals(listOf(true), api.wbLockedLog)

            engine.leaveRoom()
            engine.flushOwnerForTesting()
            assertFalse(engine.liveTicker.value.qosMetrics.available)
            assertFalse(engine.uiState.value.qosMetrics.available)
        } finally {
            engine.close()
        }
    }

    @Test
    fun audioFocusInterruptionAndBackgroundCameraLifecycleRespectUserIntent() {
        val api = FakeKernelRoomApi()
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        var routeApplyCount = 0
        var focusAcquireCount = 0
        var focusAbandonCount = 0
        var focusCallback: ((AudioInterruptionEvent) -> Unit)? = null
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = {
                routeApplyCount++
                it
            },
            audioRouteReleaser = {},
            audioFocusAcquirer = { cb ->
                focusAcquireCount++
                focusCallback = cb
                true
            },
            audioFocusAbandoner = {
                focusAbandonCount++
                focusCallback = null
            },
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = { router.close() }
        )
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "PiP与音频焦点测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()

            assertTrue(focusAcquireCount == 1 && focusCallback != null)
            assertTrue(engine.uiState.value.micEnabled)
            assertTrue(engine.uiState.value.camEnabled)

            // 1. Transient audio focus loss (e.g., incoming system call): pause active mic, then reroute and auto-unmute upon recovery
            focusCallback!!.invoke(AudioInterruptionEvent.Interrupted("检测到系统来电/通话", transient = true))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)
            assertTrue(engine.uiState.value.audioInterrupted)
            assertTrue(engine.uiState.value.pausedMicForInterruption)

            val routesBeforeResume = routeApplyCount
            focusCallback!!.invoke(AudioInterruptionEvent.Resumed("系统通话已结束"))
            engine.flushOwnerForTesting()
            assertTrue(routeApplyCount > routesBeforeResume)
            assertFalse(engine.uiState.value.audioInterrupted)
            assertFalse(engine.uiState.value.pausedMicForInterruption)
            assertTrue(engine.uiState.value.micEnabled)

            // 2. Interruption and recovery while already muted: stay muted and reroute
            engine.setMicrophone(false)
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)
            focusCallback!!.invoke(AudioInterruptionEvent.Interrupted("检测到系统来电/通话", transient = true))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.pausedMicForInterruption)
            focusCallback!!.invoke(AudioInterruptionEvent.Resumed("系统通话已结束"))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)

            // 3. Permanent audio focus loss: after pausing active mic, subsequent GAIN must not auto-unmute
            engine.setMicrophone(true)
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.micEnabled)
            focusCallback!!.invoke(AudioInterruptionEvent.Interrupted("其他应用占用了音频焦点", transient = false))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)
            focusCallback!!.invoke(AudioInterruptionEvent.Resumed("音频焦点已恢复"))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)
            assertFalse(engine.uiState.value.audioInterrupted)

            // 4. Keep camera active when moving to background in PiP mode; pause on normal backgrounding and auto-resume on foreground
            engine.onAppForegroundChanged(inForeground = false, inPipMode = true)
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.camEnabled)
            assertFalse(engine.uiState.value.pausedCamForBackground)

            engine.onAppForegroundChanged(inForeground = false, inPipMode = false)
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.camEnabled)
            assertTrue(engine.uiState.value.pausedCamForBackground)

            engine.onAppForegroundChanged(inForeground = true, inPipMode = false)
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.camEnabled)
            assertFalse(engine.uiState.value.pausedCamForBackground)

            engine.leaveRoom()
            engine.flushOwnerForTesting()
            assertTrue(focusAbandonCount >= 1)
        } finally {
            engine.close()
        }
    }

    @Test
    fun localRecordingLiveCaptionsMinutesAndRemoteControlIntegrateEndToEnd() {
        val api = FakeKernelRoomApi()
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        val rootTmp = java.nio.file.Files.createTempDirectory("cohavora-engine-opt-test").toFile()
        val recDir = java.io.File(rootTmp, "recordings")
        val minDir = java.io.File(rootTmp, "minutes")
        var rcNowMs = 100_000L
        val recorder = LocalMeetingRecorder(maxRetainedFiles = 4, clockMs = { rcNowMs })
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = {
                recorder.stop()
                router.close()
            },
            localRecorder = recorder,
            recordingsDirProvider = { recDir },
            minutesDirProvider = { minDir },
            remoteControlClockMs = { rcNowMs },
            remoteControlIdGenerator = { "rc-engine-1" },
            remoteControlViewVisible = { true }
        )
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "可选能力集成测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()

            // 1. Remote desktop publishes screen-share video track + audio track
            api.lastEvents!!.onSubscribed("remote-u2", "TR_screen_win", 2, 3)
            api.lastEvents!!.onSubscribed("remote-u2", "TR_audio_win", 1, 2)
            engine.flushOwnerForTesting()
            assertEquals("remote-u2:TR_screen_win", engine.uiState.value.activeScreenShareTrackKey)

            // 2. Start local meeting recording -> feed remote PCM -> stop to produce a valid RIFF/WAVE file
            AppLocale.withLanguageForTest(AppLanguage.Chinese) {
                engine.startLocalRecording()
                engine.flushOwnerForTesting()
                assertTrue(engine.uiState.value.localRecordingActive)
                api.lastEvents!!.onAudio("remote-u2", "TR_audio_win", ShortArray(320) { 6_000 }, 16_000, 2)
                engine.flushLocalRecordingForTesting()
                engine.stopLocalRecording()
                engine.flushOwnerForTesting()
                assertFalse(engine.uiState.value.localRecordingActive)
                assertTrue(engine.uiState.value.localRecordingSummary?.startsWith("已保存：") == true)
                val wavFiles = recDir.listFiles { f -> f.isFile && f.name.endsWith(".wav") }?.toList().orEmpty()
                assertEquals(1, wavFiles.size)
                assertEquals(wavFiles[0].absolutePath, engine.uiState.value.localRecordingFilePath)
                assertTrue(wavFiles[0].length() > 44L)
                val headerBytes = wavFiles[0].readBytes().copyOf(12)
                assertEquals("RIFF", String(headerBytes, 0, 4, Charsets.US_ASCII))
                assertEquals("WAVE", String(headerBytes, 8, 4, Charsets.US_ASCII))
            }
            AppLocale.withLanguageForTest(AppLanguage.English) {
                engine.startLocalRecording()
                engine.flushOwnerForTesting()
                assertTrue(engine.uiState.value.localRecordingActive)
                api.lastEvents!!.onAudio("remote-u2", "TR_audio_win", ShortArray(320) { 6_000 }, 16_000, 2)
                engine.flushLocalRecordingForTesting()
                engine.stopLocalRecording()
                engine.flushOwnerForTesting()
                assertFalse(engine.uiState.value.localRecordingActive)
                assertTrue(engine.uiState.value.localRecordingSummary?.startsWith("Saved: ") == true)
            }

            // 3. AI real-time caption stream and minutes export (including action-item extraction and credential redaction)
            api.lastEvents!!.onText(
                "remote-u2",
                "lk.transcription",
                "cap-1",
                """{"segmentId":"cap-1","text":"请林晨明天完成 Android 构建与联调 Bearer secret-tok","translatedText":"Completed tomorrow","isFinal":true}""".toByteArray()
            )
            engine.flushOwnerForTesting()
            assertEquals(1, engine.uiState.value.captions.size)
            assertEquals("周明", engine.uiState.value.captions[0].speakerName)
            assertFalse(engine.uiState.value.captions[0].text.contains("secret-tok"))
            assertTrue(engine.uiState.value.copilotSummary?.actionItems?.isNotEmpty() == true)

            AppLocale.withLanguageForTest(AppLanguage.Chinese) {
                val exportTip = engine.exportMeetingMinutes()
                assertTrue(exportTip.startsWith("已导出脱敏纪要："))
                val exportedFile = engine.exportMeetingMinutesFile()
                assertTrue(exportedFile != null && exportedFile.exists())
                val mdFiles = minDir.listFiles { f -> f.isFile && f.name.endsWith(".md") }?.toList().orEmpty()
                assertEquals(2, mdFiles.size)
                assertFalse(mdFiles[0].readText(Charsets.UTF_8).contains("secret-tok"))
            }
            AppLocale.withLanguageForTest(AppLanguage.English) {
                val exportTipEn = engine.exportMeetingMinutes()
                assertTrue(exportTipEn.startsWith("Exported redacted minutes: "))
            }

            // 4. Full remote control v2 controller flow and safe Deny response to peer Request
            engine.requestRemoteControl()
            engine.flushOwnerForTesting()
            assertEquals(RemoteControlPhase.Requesting, engine.uiState.value.remoteControl.phase)
            val reqPkt = api.sentPackets.last { it.first == RemoteControlProtocol.TOPIC }
            val reqMsg = RemoteControlWireTestCodec.decode(reqPkt.second.toString(Charsets.UTF_8))!!
            assertEquals(RemoteControlWireTestCodec.Kind.Request, reqMsg.kind)
            assertEquals("TR_screen_win", reqMsg.track)

            val grantWire = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.Grant,
                    request = reqMsg.request,
                    grant = "grant-win-1",
                    track = "TR_screen_win",
                    share = "share-1",
                    epoch = 1L,
                    sequence = 0L,
                    width = 1920,
                    height = 1080
                )
            )
            api.lastEvents!!.onPacket("remote-u2", RemoteControlProtocol.TOPIC, grantWire.toByteArray())
            val inputStateWire = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.InputState,
                    request = reqMsg.request,
                    grant = "grant-win-1",
                    track = "TR_screen_win",
                    share = "share-1",
                    epoch = 1L,
                    sequence = 1L,
                    challenge = 0L,
                    width = 1920,
                    height = 1080,
                    inputEpoch = 1L,
                    paused = false
                )
            )
            api.lastEvents!!.onPacket("remote-u2", RemoteControlProtocol.TOPIC, inputStateWire.toByteArray())
            engine.flushOwnerForTesting()
            assertEquals(RemoteControlPhase.Controlling, engine.uiState.value.remoteControl.phase)
            assertTrue(engine.uiState.value.remoteControl.canSendInput)

            engine.sendRemoteControlTap(0.5f, 0.5f)
            engine.flushOwnerForTesting()
            val inputPkts = api.sentPackets
                .filter { it.first == RemoteControlProtocol.TOPIC }
                .mapNotNull { RemoteControlWireTestCodec.decode(it.second.toString(Charsets.UTF_8)) }
                .filter { it.kind == RemoteControlWireTestCodec.Kind.Input }
            assertEquals(3, inputPkts.size)
            assertEquals(32768, inputPkts[0].input.x)

            engine.stopRemoteControl()
            engine.flushOwnerForTesting()
            assertEquals(RemoteControlPhase.Idle, engine.uiState.value.remoteControl.phase)

            // Receiving reverse Request from peer -> force Deny rejection
            val countBeforeDeny = api.sentPackets.count { it.first == RemoteControlProtocol.TOPIC }
            val peerReq = RemoteControlWireTestCodec.encode(
                RemoteControlWireTestCodec.RemoteControlMessage(
                    kind = RemoteControlWireTestCodec.Kind.Request,
                    request = "peer-req-reverse",
                    grant = "",
                    track = "TR_android_screen"
                )
            )
            api.lastEvents!!.onPacket("remote-u2", RemoteControlProtocol.TOPIC, peerReq.toByteArray())
            engine.flushOwnerForTesting()
            val rcAfter = api.sentPackets.filter { it.first == RemoteControlProtocol.TOPIC }
            assertEquals(countBeforeDeny + 1, rcAfter.size)
            val denyDecoded = RemoteControlWireTestCodec.decode(rcAfter.last().second.toString(Charsets.UTF_8))!!
            assertEquals(RemoteControlWireTestCodec.Kind.Deny, denyDecoded.kind)
            assertEquals("peer-req-reverse", denyDecoded.request)

            engine.leaveRoom()
            engine.flushOwnerForTesting()
        } finally {
            engine.close()
            rootTmp.deleteRecursively()
        }
    }

    private class FakeScreenShareController(
        var failAudioEnable: Boolean = false
    ) : ScreenShareController {
        private val mutableState = MutableStateFlow(ScreenShareSessionState())
        override val state: StateFlow<ScreenShareSessionState> = mutableState.asStateFlow()
        var lastAudioSourceHandle: Long = 0L
        var pausedFlag: Boolean = false
        var userAudioEnabled: Boolean = true
        var stopCount: Int = 0
        var projectionStopped: (() -> Unit)? = null
        var deferFirstFrame = false
        var firstFrame: (() -> Unit)? = null
        var deferQualityResult = false
        var pendingQualityResult: (() -> Unit)? = null

        override fun currentState(): ScreenShareCodecPipelineState = when {
            !mutableState.value.active -> ScreenShareCodecPipelineState.Idle
            mutableState.value.paused -> ScreenShareCodecPipelineState.Paused
            else -> ScreenShareCodecPipelineState.ActiveSurfaceStreaming
        }

        override fun startWithMediaProjection(
            projection: android.media.projection.MediaProjection?,
            screenWidth: Int,
            screenHeight: Int,
            densityDpi: Int,
            screenVideoSource: Long,
            screenAudioSource: Long,
            shareSystemAudio: Boolean,
            qualityMode: ShareQualityMode,
            onFirstFrame: () -> Unit,
            onProjectionStopped: () -> Unit
        ) {
            projectionStopped = onProjectionStopped
            firstFrame = onFirstFrame
            pausedFlag = false
            lastAudioSourceHandle = screenAudioSource
            val audioActive = shareSystemAudio && !failAudioEnable
            userAudioEnabled = audioActive
            mutableState.value = ScreenShareSessionState(
                starting = true,
                paused = false,
                shareSystemAudio = audioActive,
                systemAudioSupported = true,
                pausedBySystemCall = false,
                qualityMode = qualityMode,
                width = screenWidth,
                height = screenHeight,
                targetFps = if (qualityMode == ShareQualityMode.Smooth) 30 else 20
            )
            if (!deferFirstFrame) emitFirstFrame()
        }

        fun emitFirstFrame() {
            mutableState.update { it.copy(active = true, starting = false) }
            firstFrame?.invoke()
        }

        override fun setPaused(paused: Boolean, bySystemCall: Boolean) {
            if (!mutableState.value.active) return
            pausedFlag = paused
            mutableState.update {
                it.copy(
                    paused = paused,
                    pausedBySystemCall = if (paused) bySystemCall else false
                )
            }
        }

        override fun setSystemAudioEnabled(enabled: Boolean, screenAudioSource: Long): Boolean {
            if (!mutableState.value.active) return false
            if (!enabled) {
                userAudioEnabled = false
                mutableState.update { it.copy(shareSystemAudio = false, statusMessage = null) }
                return true
            }
            if (failAudioEnable) {
                mutableState.update { it.copy(shareSystemAudio = false, statusMessage = AppStrings.get(S.media_share_sys_audio_enable_failed)) }
                return false
            }
            if (screenAudioSource != 0L) lastAudioSourceHandle = screenAudioSource
            userAudioEnabled = true
            mutableState.update { it.copy(shareSystemAudio = true, statusMessage = null) }
            return true
        }

        override fun updateQualityMode(mode: ShareQualityMode, onComplete: (ShareQualityMode) -> Unit) {
            val complete = {
                mutableState.update { it.copy(qualityMode = mode) }
                onComplete(mode)
            }
            if (deferQualityResult) pendingQualityResult = complete else complete()
        }

        override fun stop() {
            stopCount++
            pausedFlag = false
            userAudioEnabled = true
            lastAudioSourceHandle = 0L
            mutableState.value = ScreenShareSessionState(systemAudioSupported = true)
        }

        override fun close() {
            stop()
        }
    }

    private fun createShareTestEngine(
        api: FakeKernelRoomApi,
        shareController: FakeScreenShareController,
        screenShareStartupTimeoutMillis: Long = 5_000L,
        onFocusCallback: ((AudioInterruptionEvent) -> Unit) -> Unit = {}
    ): MeetingRoomEngine {
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        return MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            audioFocusAcquirer = { cb ->
                onFocusCallback(cb)
                true
            },
            audioFocusAbandoner = {},
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            screenShareManager = shareController,
            closeOwnedResources = {
                shareController.close()
                router.close()
            },
            systemAudioSupportedProvider = { true },
            screenShareStartupTimeoutMillis = screenShareStartupTimeoutMillis
        )
    }

    @Test
    fun shareStartupTimeoutAndLateCallbacksDoNotAffectReplacementShare() {
        for (lang in listOf(AppLanguage.Chinese, AppLanguage.English)) {
            AppLocale.withLanguageForTest(lang) {
                DiagnosticEventRingBuffer.clear()
                val api = FakeKernelRoomApi()
                val shareController = FakeScreenShareController()
                val engine = createShareTestEngine(api, shareController, screenShareStartupTimeoutMillis = 300L)
                try {
                    engine.joinRoom(
                        credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                        title = "Projection stop",
                        code = "842 910 365",
                        localDisplayName = "Host",
                        allowInsecureHttp = false,
                        autoMicOnJoin = false,
                        autoCamOnJoin = false,
                        enableE2ee = false,
                        codecPreference = VideoCodecPreference.H264Hardware,
                        audioRoute = AudioRoute.Speaker
                    )
                    engine.flushOwnerForTesting()
                    api.lastEvents!!.onConnected()
                    engine.flushOwnerForTesting()

                    api.deferVideoPublishResult = true
                    val timedOut = java.util.concurrent.CompletableFuture<Boolean>()
                    engine.startScreenShareForTesting(false, ShareQualityMode.Smooth) { timedOut.complete(it) }
                    engine.flushOwnerForTesting()
                    assertFalse(timedOut.get(3, java.util.concurrent.TimeUnit.SECONDS))
                    engine.flushOwnerForTesting()
                    assertEquals(
                        if (lang == AppLanguage.Chinese) "屏幕共享发布超时，请重试" else "Screen share publish timed out; please retry",
                        engine.uiState.value.bannerMessage
                    )
                    assertFalse(engine.screenShareState.value.active)
                    val latePublish = requireNotNull(api.pendingVideoPublishResult)
                    api.deferVideoPublishResult = false

                    shareController.deferFirstFrame = true
                    api.nextPublishedVideoSid = "TR_no_frame"
                    val noFrame = java.util.concurrent.CompletableFuture<Boolean>()
                    engine.startScreenShareForTesting(false, ShareQualityMode.Smooth) { noFrame.complete(it) }
                    engine.flushOwnerForTesting()
                    assertTrue(engine.screenShareState.value.starting)
                    assertFalse(engine.screenShareState.value.active)
                    assertFalse(noFrame.isDone)
                    val lateFirstFrame = requireNotNull(shareController.firstFrame)
                    assertFalse(noFrame.get(3, java.util.concurrent.TimeUnit.SECONDS))
                    engine.flushOwnerForTesting()
                    assertEquals(
                        if (lang == AppLanguage.Chinese) "等待屏幕共享首帧超时，请重试" else "Timed out waiting for first screen share frame; please retry",
                        engine.uiState.value.bannerMessage
                    )
                    assertEquals(listOf("TR_no_frame"), api.unpublishedSids)

                    api.nextPublishedVideoSid = "TR_first_share"
                    val started = java.util.concurrent.CompletableFuture<Boolean>()
                    engine.startScreenShareForTesting(false, ShareQualityMode.Smooth) { started.complete(it) }
                    engine.flushOwnerForTesting()
                    lateFirstFrame()
                    engine.flushOwnerForTesting()
                    assertFalse(started.isDone)
                    shareController.emitFirstFrame()
                    engine.flushOwnerForTesting()
                    assertTrue(started.get(3, java.util.concurrent.TimeUnit.SECONDS))
                    val firstStop = requireNotNull(shareController.projectionStopped)

                    shareController.deferFirstFrame = false
                    api.nextPublishedVideoSid = "TR_second_share"
                    engine.startScreenShareForTesting(false, ShareQualityMode.Smooth)
                    engine.flushOwnerForTesting()
                    val secondStop = requireNotNull(shareController.projectionStopped)

                    latePublish(0, "TR_timed_out", null)
                    firstStop()
                    engine.flushOwnerForTesting()
                    assertTrue(engine.screenShareState.value.active)
                    assertEquals(listOf("TR_no_frame", "TR_first_share", "TR_timed_out"), api.unpublishedSids)

                    secondStop()
                    secondStop()
                    engine.flushOwnerForTesting()
                    assertFalse(engine.screenShareState.value.active)
                    assertEquals(listOf("TR_no_frame", "TR_first_share", "TR_timed_out", "TR_second_share"), api.unpublishedSids)
                    assertEquals(
                        if (lang == AppLanguage.Chinese) "系统已停止屏幕共享，请重新授权" else "Screen sharing was stopped by the system; please authorize again",
                        engine.uiState.value.bannerMessage
                    )
                    val facts = DiagnosticEventRingBuffer.snapshot().mapNotNull { it.meeting }
                    val shareStarts = facts.filter { it.event == MeetingDiagnosticEvent.ShareStarted }
                    val shareEnds = facts.filter { it.event == MeetingDiagnosticEvent.ShareTerminal }
                    assertEquals(4, shareStarts.size)
                    assertEquals(shareStarts.map { it.operationRevision }, shareEnds.map { it.operationRevision })
                    assertEquals(listOf(MeetingDiagnosticError.OperationTimeout, MeetingDiagnosticError.FirstFrameTimeout,
                        null, null), shareEnds.map { it.error })
                    assertEquals(listOf(MeetingDiagnosticOutcome.Timeout, MeetingDiagnosticOutcome.Timeout,
                        MeetingDiagnosticOutcome.Success, MeetingDiagnosticOutcome.Success), shareEnds.map { it.outcome })
                } finally {
                    engine.close()
                    DiagnosticEventRingBuffer.clear()
                }
            }
        }
    }

    @Test
    fun screenShareAudioToggleMidSessionMutesAndLazyPublishesAudioTrack() {
        val api = FakeKernelRoomApi()
        val shareController = FakeScreenShareController()
        val engine = createShareTestEngine(api, shareController)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "屏幕共享音频测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()

            api.videoPublishReturn = 1
            engine.startScreenShareForTesting(false, ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.active)
            api.videoPublishReturn = 0
            api.nextPublishedVideoSid = ""
            engine.startScreenShareForTesting(false, ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.active)
            api.nextPublishedVideoSid = "TR_screen"
            api.nextAudioSourceHandle = 0L
            engine.startScreenShareForTesting(true, ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.active)
            assertFalse(engine.screenShareState.value.shareSystemAudio)
            assertTrue(api.publishedAudioKinds.isEmpty())

            // 1. Start video-only screen share (without publishing screen audio)
            engine.startScreenShareForTesting(shareSystemAudio = false, qualityMode = ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.active)
            assertFalse(engine.screenShareState.value.shareSystemAudio)
            assertFalse(api.publishedAudioKinds.contains(4))

            // 2. Enable device audio mid-share -> roll back with no leftover track on failure
            shareController.failAudioEnable = true
            engine.setScreenShareAudioEnabled(true)
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.shareSystemAudio)
            assertTrue(api.unpublishedSids.isNotEmpty())

            // 3. Enable device audio after recovery -> lazily publish TRACK_SOURCE_SCREEN_SHARE_AUDIO (kind=4)
            shareController.failAudioEnable = false
            engine.setScreenShareAudioEnabled(true)
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.shareSystemAudio)
            assertTrue(api.publishedAudioKinds.contains(4))
            val screenAudioSrc = shareController.lastAudioSourceHandle
            assertTrue(screenAudioSrc != 0L)
            assertTrue(api.audioSourceMutedCalls.contains(screenAudioSrc to false))

            // 4. Disable then re-enable device audio mid-share -> mute/unmute the screen audio source
            engine.setScreenShareAudioEnabled(false)
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.shareSystemAudio)
            assertTrue(api.audioSourceMutedCalls.contains(screenAudioSrc to true))

            engine.setScreenShareAudioEnabled(true)
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.shareSystemAudio)
            assertEquals(screenAudioSrc to false, api.audioSourceMutedCalls.last())

            engine.stopScreenShare()
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.active)
        } finally {
            engine.close()
        }
    }

    @Test
    fun screenShareCallProtectionPausesAndResumesWithoutOverridingUserAudioChoice() {
        val api = FakeKernelRoomApi()
        val shareController = FakeScreenShareController()
        var focusCb: ((AudioInterruptionEvent) -> Unit)? = null
        val engine = createShareTestEngine(api, shareController) { focusCb = it }
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "屏幕共享通话保护测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()

            engine.startScreenShareForTesting(shareSystemAudio = true, qualityMode = ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.active)
            assertTrue(engine.screenShareState.value.shareSystemAudio)

            // User manually disables shared audio
            engine.setScreenShareAudioEnabled(false)
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.shareSystemAudio)

            // Incoming system call interruption: auto-pause and mark pausedBySystemCall when call protection is enabled
            focusCb!!.invoke(AudioInterruptionEvent.Interrupted("检测到系统来电/通话", transient = true))
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.paused)
            assertTrue(engine.screenShareState.value.pausedBySystemCall)

            // Call ended and resumed: auto-resume sharing while preserving the user's choice to disable audio
            focusCb!!.invoke(AudioInterruptionEvent.Resumed("系统通话已结束"))
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.paused)
            assertFalse(engine.screenShareState.value.pausedBySystemCall)
            assertFalse(engine.screenShareState.value.shareSystemAudio)
            assertFalse(shareController.userAudioEnabled)

            // After disabling call protection, subsequent incoming call interruptions do not pause sharing
            engine.updateShareCallProtection(false)
            engine.flushOwnerForTesting()
            focusCb!!.invoke(AudioInterruptionEvent.Interrupted("检测到系统来电/通话", transient = true))
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.paused)
            assertFalse(engine.screenShareState.value.pausedBySystemCall)
        } finally {
            engine.close()
        }
    }

    @Test
    fun remoteCameraAndScreenShareTracksDoNotCollideAndReportShareDimensions() {
        val api = FakeKernelRoomApi()
        val frames = object : FrameAccessBackend {
            override fun frameInfo(frameHandle: Long): LongArray? =
                if (frameHandle == 77L) longArrayOf(5L, 2560L, 1440L, 0L, 1L, 1L, 1000L, 0L, 0L, 0L, 0L) else null
            override fun nativeFrameInfo(frameHandle: Long): LongArray? =
                if (frameHandle == 77L) longArrayOf(6L, 3L, 0xABCDL, 1L, 0L, 0L, 0L, -1L) else null
            override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
            override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
        }
        val gl = object : GlRendererBackend {
            override val isAvailable: Boolean = true
            override fun createContext(): Long = 1L
            override fun destroyContext(ctxHandle: Long) {}
            override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
            override fun attachTestWindow(ctxHandle: Long, bindingKey: String): Long = 200L
            override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
            override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
            override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = -1
            override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
            override fun closeFd(fd: Int) {}
        }
        val router = VideoRenderRouter(frameBackend = frames, glBackend = gl)
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = { router.close() }
        )
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "双轨解耦测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()

            // Remote participant simultaneously publishes camera (source=1) and screen share (source=3)
            api.lastEvents!!.onSubscribed("remote-u2", "TR_cam", 2, 1)
            api.lastEvents!!.onSubscribed("remote-u2", "TR_screen", 2, 3)
            engine.flushOwnerForTesting()

            val remote = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertTrue(remote.screenShareActive)
            assertTrue(remote.cameraEnabled)
            assertEquals("remote-u2:TR_cam", remote.cameraTrackKey)
            assertEquals("remote-u2:TR_screen", remote.screenShareTrackKey)
            assertEquals("remote-u2:TR_screen", engine.uiState.value.activeScreenShareTrackKey)

            // Pushing a 2560x1440 frame to the share track -> activeScreenShareSize must refresh in sync
            router.attachTestSurface("remote-u2:TR_screen", 1080, 1920)
            router.flushForTesting()
            api.lastEvents!!.onVideo("remote-u2", "TR_screen", 77L)
            router.flushForTesting()
            assertEquals(VideoFrameSize(2560, 1440), engine.uiState.value.activeScreenShareSize)

            // Unsubscribing the share track -> reset activeScreenShareTrackKey and activeScreenShareSize while keeping camera
            api.lastEvents!!.onUnsubscribed("remote-u2", "TR_screen", 2)
            engine.flushOwnerForTesting()
            val afterStop = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertFalse(afterStop.screenShareActive)
            assertTrue(afterStop.cameraEnabled)
            assertEquals("remote-u2:TR_cam", afterStop.cameraTrackKey)
            assertEquals(null, engine.uiState.value.activeScreenShareTrackKey)
            assertEquals(null, engine.uiState.value.activeScreenShareSize)
        } finally {
            engine.close()
        }
    }

    @Test
    fun recoverEncryptionKeyTracksGenerationClearsBufferAndRejectsStaleOrNonE2eeStates() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            // 1. Plaintext room rejects recovery and keeps canRecoverE2eeKey=false
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok-plain", "842910365"),
                title = "明文会议",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.canRecoverE2eeKey)
            var plainResult: Boolean? = null
            val plainKey = "RecoveryKey1".toByteArray(Charsets.US_ASCII)
            engine.recoverEncryptionKey(plainKey) { plainResult = it }
            engine.flushOwnerForTesting()
            assertEquals(false, plainResult)
            assertTrue(plainKey.all { it == 0.toByte() })
            assertEquals(0, api.recoverCalls.size)

            // 2. E2EE room captures generation #2 and recovers key while wiping input array
            engine.leaveRoom()
            engine.flushOwnerForTesting()
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok-e2ee-1", "842910366"),
                title = "加密会议 1",
                code = "842 910 366",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = true,
                e2eeSharedKey = "InitKey-1".toByteArray(Charsets.US_ASCII),
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.canRecoverE2eeKey)

            var okResult: Boolean? = null
            val key1 = "RecoveryKey-A".toByteArray(Charsets.US_ASCII)
            engine.recoverEncryptionKey(key1) { okResult = it }
            engine.flushOwnerForTesting()
            assertEquals(true, okResult)
            assertTrue(key1.all { it == 0.toByte() })
            assertEquals(1, api.recoverCalls.size)
            assertEquals("RecoveryKey-A", api.recoverCalls[0].second)
            val genRoom1 = api.recoverCalls[0].third
            assertTrue(genRoom1 >= 2L)

            // 3. Reconnecting disables recovery and rejects calls
            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.canRecoverE2eeKey)
            var reconnectingResult: Boolean? = null
            val keyRecon = "RecoveryKey-Recon".toByteArray(Charsets.US_ASCII)
            engine.recoverEncryptionKey(keyRecon) { reconnectingResult = it }
            engine.flushOwnerForTesting()
            assertEquals(false, reconnectingResult)
            assertTrue(keyRecon.all { it == 0.toByte() })
            assertEquals(1, api.recoverCalls.size)

            // 4. Native reconnect bumps generation before recovery succeeds again
            val firstRoomHandle = api.recoverCalls[0].first
            api.sessionGenerationByRoom[firstRoomHandle] = genRoom1 + 1L
            api.lastEvents!!.onReconnected()
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.canRecoverE2eeKey)
            var reconnectedResult: Boolean? = null
            engine.recoverEncryptionKey("RecoveryKey-B".toByteArray(Charsets.US_ASCII)) { reconnectedResult = it }
            engine.flushOwnerForTesting()
            assertEquals(true, reconnectedResult)
            assertEquals(genRoom1 + 1L, api.recoverCalls.last().third)

            // 5. After leaving room, recovery is rejected even if kernel still exists
            engine.leaveRoom()
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.canRecoverE2eeKey)
            var afterLeaveResult: Boolean? = null
            engine.recoverEncryptionKey("RecoveryKey-After".toByteArray(Charsets.US_ASCII)) { afterLeaveResult = it }
            engine.flushOwnerForTesting()
            assertEquals(false, afterLeaveResult)
            assertEquals(2, api.recoverCalls.size)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `legacy capability falls back to autoSubscribe true without configuring media plan`() {
        val api = FakeKernelRoomApi().apply { capabilitiesMask = 0L }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("ws://127.0.0.1:7880", "tok", "m-legacy-cap"),
                title = "旧内核回退",
                code = "123456",
                localDisplayName = "林晨",
                allowInsecureHttp = true,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                e2eeSharedKey = null,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertEquals(true, api.lastAutoSubscribe)
            assertEquals(0, api.configurePlanCalls.size)
            assertEquals(0, api.submittedIntents.size)
            assertFalse(engine.uiState.value.remoteMediaPlan.enabled)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `viewport plan configures initial intent separates catalog from subscriptions and enforces Option A safety`() {
        val api = FakeKernelRoomApi().apply {
            capabilitiesMask = KernelV1.CAP_VIEWPORT_MEDIA_PLAN
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("ws://127.0.0.1:7880", "tok", "m-viewport-plan"),
                title = "按视口订阅",
                code = "654321",
                localDisplayName = "林晨",
                allowInsecureHttp = true,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                e2eeSharedKey = null,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            assertEquals(false, api.lastAutoSubscribe)
            assertEquals(1, api.configurePlanCalls.size)
            assertEquals(listOf(0, 4, 3, 15), api.configurePlanCalls[0])
            assertTrue(api.submittedIntents.size >= 1)
            assertTrue(engine.uiState.value.remoteMediaPlan.enabled)

            val gen1 = api.roomSessionGeneration(22L)
            api.lastEvents!!.onRemoteCatalogChanged(
                gen1,
                1L,
                arrayOf(
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_audio_u2", 1, 2, false, true, true, 0, 0),
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_cam_u2", 2, 1, false, true, true, 1280, 720),
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_share_u2", 2, 3, false, true, true, 1920, 1080)
                )
            )
            engine.flushOwnerForTesting()

            val remoteAfterCatalog = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertTrue(remoteAfterCatalog.cameraEnabled)
            assertEquals("remote-u2:TR_cam_u2", remoteAfterCatalog.cameraTrackKey)
            assertTrue(remoteAfterCatalog.screenShareActive)
            assertEquals("remote-u2:TR_share_u2", engine.uiState.value.activeScreenShareTrackKey)
            assertTrue(engine.uiState.value.subscribedVideoTrackKeys.isEmpty())

            api.lastEvents!!.onRemoteMediaPlanApplied(
                KernelV1.RemoteMediaPlanResult(
                    gen1,
                    1L,
                    2L,
                    1L,
                    0,
                    1,
                    KernelV1.VIDEO_LAYOUT_PIP,
                    true,
                    false,
                    true,
                    0,
                    arrayOf(KernelV1.PlannedVideoTrack("remote-u2", "TR_share_u2", 3, 0, 1920, 1080, 4, 30, 450)),
                    1
                )
            )
            api.lastEvents!!.onRemoteCatalogChanged(
                gen1 - 1L,
                99L,
                arrayOf(KernelV1.RemotePublication("stale", "Stale", "TR_stale", 2, 1, false, true, true, 640, 360))
            )
            engine.flushOwnerForTesting()
            assertEquals(setOf("remote-u2:TR_share_u2"), engine.uiState.value.remoteMediaPlan.selectedVideoTrackKeys)
            assertFalse(engine.uiState.value.participants.any { it.identity == "stale" })

            api.lastEvents!!.onSubscribed("remote-u2", "TR_share_u2", 2, 3)
            engine.flushOwnerForTesting()
            assertEquals(setOf("remote-u2:TR_share_u2"), engine.uiState.value.subscribedVideoTrackKeys)

            val gridWithShare = ViewportIntentUi(
                layoutMode = MeetingLayoutMode.Grid2x2,
                page = 0,
                pageSize = 4,
                stageWidthDp = 365,
                stageHeightDp = 720,
                devicePixelRatio = 2.0,
                remoteVideoEnabled = true,
                detachedShareActive = true,
                detachedShareWidthDp = 365,
                detachedShareHeightDp = 720,
                detachedShareTrackKey = "remote-u2:TR_share_u2"
            )
            engine.updateViewportIntent(gridWithShare)
            engine.flushOwnerForTesting()
            val afterSwipe = api.submittedIntents.last()
            assertEquals(KernelV1.VIDEO_LAYOUT_GRID, afterSwipe.layoutMode)
            assertEquals(352, afterSwipe.stageWidth)
            assertTrue(afterSwipe.detachedShareActive)
            assertTrue(afterSwipe.detachedShareVisible)
            assertEquals("remote-u2", afterSwipe.detachedShareIdentity)
            assertEquals("TR_share_u2", afterSwipe.detachedShareSid)

            val countBeforeJitter = api.submittedIntents.size
            engine.updateViewportIntent(gridWithShare.copy(stageWidthDp = 360))
            engine.flushOwnerForTesting()
            assertEquals(countBeforeJitter, api.submittedIntents.size)

            engine.updateViewportIntent(gridWithShare.copy(remoteVideoEnabled = false, detachedShareActive = false))
            engine.flushOwnerForTesting()
            val voiceIntent = api.submittedIntents.last()
            assertFalse(voiceIntent.remoteVideoEnabled)
            assertFalse(voiceIntent.speakingOnly)
            assertFalse(voiceIntent.detachedShareActive)

            engine.updateViewportIntent(gridWithShare)
            engine.flushOwnerForTesting()
            assertTrue(api.submittedIntents.last().detachedShareActive)

            engine.openWhiteboardSession()
            engine.flushOwnerForTesting()
            val wbIntent = api.submittedIntents.last()
            assertEquals(KernelV1.STAGE_CONTENT_WHITEBOARD, wbIntent.stageContent)
            assertFalse(wbIntent.remoteVideoEnabled)
            assertFalse(wbIntent.detachedShareActive)

            engine.closeWhiteboardSession()
            engine.flushOwnerForTesting()
            val afterWbIntent = api.submittedIntents.last()
            assertEquals(KernelV1.STAGE_CONTENT_VIDEO, afterWbIntent.stageContent)
            assertTrue(afterWbIntent.remoteVideoEnabled)
            assertTrue(afterWbIntent.detachedShareActive)

            engine.onAppForegroundChanged(inForeground = false, inPipMode = false)
            engine.flushOwnerForTesting()
            val bgIntent = api.submittedIntents.last()
            assertFalse(bgIntent.windowVisible)
            assertFalse(bgIntent.remoteVideoEnabled)
            assertFalse(bgIntent.detachedShareActive)

            engine.onAppForegroundChanged(inForeground = true, inPipMode = false)
            engine.flushOwnerForTesting()
            val fgIntent = api.submittedIntents.last()
            assertTrue(fgIntent.windowVisible)
            assertTrue(fgIntent.remoteVideoEnabled)
            assertTrue(fgIntent.detachedShareActive)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `zero-track listen-only encrypted join commits immediately on connected`() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-0track"),
                title = "零轨加密听会",
                code = "000111",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = true,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker,
                e2eeSharedKey = ByteArray(32) { 7 }
            )
            engine.flushOwnerForTesting()
            val st = engine.uiState.value
            assertEquals(StartupPhase.InMeeting, st.startupPhase)
            assertEquals(StartupOutcome.Committed, st.startupOutcome)
            assertEquals(TrackStartupState.Skipped, st.audioStartupState)
            assertEquals(TrackStartupState.Skipped, st.videoStartupState)
            assertTrue(st.startupCommitted)
            assertTrue(st.operationalReady)
            assertTrue(st.canStartScreenShare)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `permission denied camera and optional failure degrade cleanly without auto retry`() {
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        val api = FakeKernelRoomApi()
        val granted = mutableSetOf(android.Manifest.permission.RECORD_AUDIO)
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            permissionChecker = { perm -> perm in granted },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = { router.close() }
        )
        try {
            // 1. Camera permission denied, audio granted -> DegradedPartialMedia
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-perm"),
                title = "部分降级",
                code = "111222",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            var st = engine.uiState.value
            assertEquals(StartupOutcome.DegradedPartialMedia, st.startupOutcome)
            assertEquals(TrackStartupState.Ready, st.audioStartupState)
            assertEquals(TrackStartupState.PermissionDenied, st.videoStartupState)
            assertTrue(st.micEnabled)
            assertFalse(st.camEnabled)
            assertTrue(st.operationalReady)
            assertEquals(0, api.publishVideoCount)

            // 2. Grant camera, fail video publish -> DegradedPartialMedia; fail both -> DegradedListenOnly
            granted.add(android.Manifest.permission.CAMERA)
            api.videoPublishReturn = 1
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-cam-fail"),
                title = "摄败降级",
                code = "111223",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            st = engine.uiState.value
            assertEquals(StartupOutcome.DegradedPartialMedia, st.startupOutcome)
            assertEquals(TrackStartupState.Failed, st.videoStartupState)
            assertTrue(st.micEnabled)
            assertTrue(st.operationalReady)

            api.audioPublishReturn = 1
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-listen-only"),
                title = "双轨失败只听",
                code = "111224",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            st = engine.uiState.value
            assertEquals(RoomConnectionBannerState.Connected, st.connectionState)
            assertEquals(StartupOutcome.DegradedListenOnly, st.startupOutcome)
            assertFalse(st.micEnabled)
            assertFalse(st.camEnabled)
            assertTrue(st.operationalReady)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `required track failure rolls back room and emits sessionEnded once`() = runBlocking {
        val api = FakeKernelRoomApi().apply { audioPublishReturn = 1 }
        val engine = createEngine(api)
        val events = mutableListOf<Pair<String, String?>>()
        val job = launch(Dispatchers.Unconfined, start = CoroutineStart.UNDISPATCHED) {
            engine.sessionEnded.collect { events.add(it) }
        }
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-req-fail"),
                title = "必需轨回滚",
                code = "222333",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = false,
                enableE2ee = true,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker,
                e2eeSharedKey = ByteArray(32) { 3 },
                audioRequired = true
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            val st = engine.uiState.value
            assertEquals(RoomConnectionBannerState.Idle, st.connectionState)
            assertEquals(StartupPhase.Idle, st.startupPhase)
            assertEquals(StartupOutcome.Failed, st.startupOutcome)
            assertFalse(st.operationalReady)
            assertEquals(1, api.destroyedRooms)
            assertEquals(1, events.size)
            assertEquals("m-req-fail", events[0].first)
        } finally {
            job.cancel()
            engine.close()
        }
    }

    @Test
    fun `leave during pending startup rejects late track completion and protects screen share readiness`() {
        val api = FakeKernelRoomApi().apply { deferAudioPublishResult = true }
        val shareController = FakeScreenShareController()
        val engine = createShareTestEngine(api, shareController)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-late"),
                title = "迟到回调与共享门禁",
                code = "333444",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()

            // Connected in Stage 1, but Stage 2 local audio startup still pending -> screen share gated off
            assertEquals(RoomConnectionBannerState.Connected, engine.uiState.value.connectionState)
            assertFalse(engine.uiState.value.operationalReady)
            assertFalse(engine.uiState.value.canStartScreenShare)
            engine.startScreenShareForTesting(false, ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            assertFalse(engine.screenShareState.value.active)

            // Leave while audio publish is still in-flight, then deliver stale callback
            engine.leaveRoom()
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Idle, engine.uiState.value.connectionState)
            assertEquals(SessionLifecyclePhase.Idle, engine.lifecycleSnapshotForTesting().phase)

            api.pendingAudioPublishResult!!.invoke(0, "TR_late_orphan", null)
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Idle, engine.uiState.value.connectionState)
            assertTrue(engine.lifecycleSnapshotForTesting().staleEventCount >= 1)

            // Next room commits cleanly and unlocks screen share
            api.deferAudioPublishResult = false
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-next"),
                title = "重入恢复共享",
                code = "333445",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.operationalReady)
            assertTrue(engine.uiState.value.canStartScreenShare)
            engine.startScreenShareForTesting(false, ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.active)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `network reconnect enforces mute privacy even when prior audio focus resumes afterwards`() {
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        val api = FakeKernelRoomApi()
        var focusCb: ((AudioInterruptionEvent) -> Unit)? = null
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            audioFocusAcquirer = { cb -> focusCb = cb; true },
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = { router.close() }
        )
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-reconn-privacy"),
                title = "重连隐私策略",
                code = "444555",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.micEnabled)
            assertTrue(engine.uiState.value.camEnabled)

            // Transient audio interruption sets resume-after-interruption intent
            focusCb!!.invoke(AudioInterruptionEvent.Interrupted("来电暂停", transient = true))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)

            // Network drops and reconnects -> MuteOnReconnect must clear prior auto-resume flags
            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            api.lastEvents!!.onReconnected()
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Connected, engine.uiState.value.connectionState)
            assertTrue(engine.uiState.value.operationalReady)
            assertFalse(engine.uiState.value.micEnabled)
            assertFalse(engine.uiState.value.camEnabled)

            // Stale focus resume after network reconnect must NOT unmute mic
            focusCb!!.invoke(AudioInterruptionEvent.Resumed("系统通话结束"))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)

            // Explicit user action restores mic & cam
            engine.setMicrophone(true)
            engine.setCamera(true)
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.micEnabled)
            assertTrue(engine.uiState.value.camEnabled)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `e2ee failure status without keyword in detail triggers fatal rollback`() {
        val api = FakeKernelRoomApi().apply {
            deferVideoPublishResult = true
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-e2ee-status"),
                title = "加密失败状态码回滚",
                code = "666777",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = true,
                enableE2ee = true,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker,
                e2eeSharedKey = ByteArray(32) { 9 }
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            val publishCb = api.pendingVideoPublishResult
            assertTrue("Expected pending video publish callback", publishCb != null)
            publishCb!!.invoke(KernelV1.STATUS_E2EE_FAILED, null, "")
            engine.flushOwnerForTesting()

            val st = engine.uiState.value
            assertEquals(StartupOutcome.Failed, st.startupOutcome)
            assertEquals(RoomConnectionBannerState.Idle, st.connectionState)
            assertFalse(st.operationalReady)
            assertTrue(api.destroyedRooms >= 1)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `manual mute during audio focus loss prevents auto unmute on resume`() {
        val api = FakeKernelRoomApi()
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        var focusCb: ((AudioInterruptionEvent) -> Unit)? = null
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            audioFocusAcquirer = { cb ->
                focusCb = cb
                true
            },
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            closeOwnedResources = { router.close() }
        )
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-mute-interrupt"),
                title = "静音覆盖中断",
                code = "444555",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = true,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.micEnabled)

            focusCb!!.invoke(AudioInterruptionEvent.Interrupted("系统来电", transient = true))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)
            assertTrue(engine.uiState.value.pausedMicForInterruption)

            // User explicitly mutes while interrupted -> resume MUST NOT unmute.
            engine.setMicrophone(false)
            engine.flushOwnerForTesting()
            assertFalse(engine.mediaIntentSnapshotForTesting().micDesired)

            focusCb!!.invoke(AudioInterruptionEvent.Resumed("系统通话结束"))
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.micEnabled)
            assertFalse(engine.uiState.value.audioInterrupted)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `manual camera off in background and user paused share prevent auto resume`() {
        val api = FakeKernelRoomApi()
        val shareController = FakeScreenShareController()
        var focusCb: ((AudioInterruptionEvent) -> Unit)? = null
        val engine = createShareTestEngine(api, shareController) { focusCb = it }
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-bg-share"),
                title = "后台关摄与用户暂停",
                code = "555666",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.camEnabled)

            // Background pauses camera, user turns camera OFF, foreground must NOT reopen.
            engine.onAppForegroundChanged(inForeground = false, inPipMode = false)
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.camEnabled)
            assertTrue(engine.uiState.value.pausedCamForBackground)

            engine.setCamera(false)
            engine.flushOwnerForTesting()
            assertFalse(engine.mediaIntentSnapshotForTesting().camDesired)

            engine.onAppForegroundChanged(inForeground = true, inPipMode = false)
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.camEnabled)
            assertFalse(engine.uiState.value.pausedCamForBackground)

            // User pauses share before call -> stays paused after call ends.
            engine.startScreenShareForTesting(shareSystemAudio = false, qualityMode = ShareQualityMode.Smooth)
            engine.flushOwnerForTesting()
            engine.setScreenSharePaused(true)
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.paused)

            focusCb!!.invoke(AudioInterruptionEvent.Interrupted("系统来电", transient = true))
            engine.flushOwnerForTesting()
            focusCb!!.invoke(AudioInterruptionEvent.Resumed("系统通话结束"))
            engine.flushOwnerForTesting()
            assertTrue(engine.screenShareState.value.paused)

            // Quality update syncs ShareQualityStatus.Applied into MediaIntentDriver.
            shareController.deferQualityResult = true
            engine.setScreenShareQuality(ShareQualityMode.Clarity)
            engine.flushOwnerForTesting()
            assertEquals(ShareQualityMode.Smooth, engine.screenShareState.value.qualityMode)
            assertEquals(com.cohavora.core.model.ShareQualityStatus.Pending, engine.mediaIntentSnapshotForTesting().shareQualityStatus)
            requireNotNull(shareController.pendingQualityResult).invoke()
            engine.flushOwnerForTesting()
            assertEquals(ShareQualityMode.Clarity, engine.screenShareState.value.qualityMode)
            assertEquals(com.cohavora.core.model.ShareQualityStatus.Applied, engine.mediaIntentSnapshotForTesting().shareQualityStatus)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `camera hardware availability recovery obeys foreground and user intent`() {
        val api = FakeKernelRoomApi()
        val router = VideoRenderRouter(
            frameBackend = object : FrameAccessBackend {
                override fun frameInfo(frameHandle: Long): LongArray? = null
                override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
            },
            glBackend = object : GlRendererBackend {
                override val isAvailable: Boolean = false
                override fun createContext(): Long = 0L
                override fun destroyContext(ctxHandle: Long) {}
                override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                override fun closeFd(fd: Int) {}
            }
        )
        var camStartCount = 0
        val engine = MeetingRoomEngine(
            api = api,
            videoRenderRouter = router,
            audioRouteApplier = { it },
            audioRouteReleaser = {},
            permissionChecker = { true },
            micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
            camStarter = { _, _, _ ->
                camStartCount++
                object : CaptureControl { override fun close() {} }
            },
            closeOwnedResources = { router.close() }
        )
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "m-cam-avail"),
                title = "相机热插拔恢复",
                code = "777888",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = true,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertEquals(1, camStartCount)
            assertTrue(engine.uiState.value.camEnabled)

            // Disconnect while foreground & cam desired -> waits, then recovers when available.
            engine.onCameraHardwareAvailabilityChangedForTesting(false, "摄像头已断开")
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.camEnabled)
            assertTrue(engine.mediaIntentSnapshotForTesting().camDesired)

            engine.onCameraHardwareAvailabilityChangedForTesting(true, null)
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertEquals(2, camStartCount)
            assertTrue(engine.uiState.value.camEnabled)

            // Disconnect, then app goes background -> camera becoming available MUST defer until foreground.
            engine.onCameraHardwareAvailabilityChangedForTesting(false, "摄像头已断开")
            engine.flushOwnerForTesting()
            engine.onAppForegroundChanged(inForeground = false, inPipMode = false)
            engine.flushOwnerForTesting()
            engine.onCameraHardwareAvailabilityChangedForTesting(true, null)
            engine.flushOwnerForTesting()
            assertEquals(2, camStartCount)
            assertFalse(engine.uiState.value.camEnabled)

            engine.onAppForegroundChanged(inForeground = true, inPipMode = false)
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()
            assertEquals(3, camStartCount)
            assertTrue(engine.uiState.value.camEnabled)

            // Disconnect, then user turns camera OFF -> available MUST NOT reopen.
            engine.onCameraHardwareAvailabilityChangedForTesting(false, "摄像头已断开")
            engine.flushOwnerForTesting()
            engine.setCamera(false)
            engine.flushOwnerForTesting()
            engine.onCameraHardwareAvailabilityChangedForTesting(true, null)
            engine.flushOwnerForTesting()
            assertEquals(3, camStartCount)
            assertFalse(engine.uiState.value.camEnabled)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `chat attachment capability gates sending and strict SHA-256 validates OOO chunks resume and cancel`() {
        val disabledApi = FakeKernelRoomApi().apply { capabilitiesMask = 0L }
        val gatedEngine = createEngine(disabledApi)
        try {
            gatedEngine.joinRoom(
                credentials = LiveKitAuthCredentials("ws://127.0.0.1:7880", "tok", "m-cap-off"),
                title = "附件关闭校验",
                code = "111222",
                localDisplayName = "林晨",
                allowInsecureHttp = true,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                e2eeSharedKey = null,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            gatedEngine.flushOwnerForTesting()
            assertFalse(gatedEngine.uiState.value.chatAttachmentsSupported)
            gatedEngine.sendChatAttachment("file", "blocked.txt", "abc".toByteArray())
            gatedEngine.flushOwnerForTesting()
            assertTrue(gatedEngine.uiState.value.chatMessages.isEmpty())
            assertFalse(disabledApi.sentPackets.any { it.first == MeetingRoomEngine.WINDOWS_CHAT_TOPIC })
        } finally {
            gatedEngine.close()
        }

        val api = FakeKernelRoomApi().apply { capabilitiesMask = KernelV1.CAP_CHAT_ATTACHMENTS }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("ws://127.0.0.1:7880", "tok", "m-att-ok"),
                title = "附件收发测试",
                code = "333444",
                localDisplayName = "林晨",
                allowInsecureHttp = true,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                e2eeSharedKey = null,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.chatAttachmentsSupported)

            // 1. Outbound attachment -> media_start + media_chunk carrying strict SHA-256 fileHash
            val outPayload = ByteArray(12000) { (it % 97 + 1).toByte() }
            engine.sendChatAttachment("file", "multi.bin", outPayload)
            engine.flushOwnerForTesting()
            Thread.sleep(90)
            engine.flushOwnerForTesting()

            val chatPackets = api.sentPackets.filter { it.first == MeetingRoomEngine.WINDOWS_CHAT_TOPIC }
            assertTrue(chatPackets.size >= 3)
            val startJson = JSONObject(chatPackets.first().second.toString(Charsets.UTF_8))
            assertEquals("media_start", startJson.getString("om_type"))
            val transferId = startJson.getString("transferId")
            val fileHash = startJson.getString("fileHash")
            assertEquals(64, fileHash.length)

            val outMsg = engine.uiState.value.chatMessages.single()
            assertEquals(ChatMessageKind.File, outMsg.kind)
            assertEquals(ChatTransferStatus.Completed, outMsg.transferStatus)
            assertEquals(100, outMsg.progress)

            // 2. Completed attachment cancel is a safe no-op; cancelling an in-flight attachment transitions to Cancelled and clears cache.
            engine.cancelChatAttachment(outMsg.id)
            engine.flushOwnerForTesting()
            assertEquals(ChatTransferStatus.Completed, engine.uiState.value.chatMessages.single().transferStatus)

            val inFlightPayload = ByteArray(100000) { (it % 73 + 1).toByte() }
            engine.sendChatAttachment("file", "cancel-in-flight.bin", inFlightPayload)
            engine.flushOwnerForTesting()
            val inFlightMsg = engine.uiState.value.chatMessages.last()
            assertEquals(ChatTransferStatus.Sending, inFlightMsg.transferStatus)
            val cancelStartJson = JSONObject(
                api.sentPackets.last {
                    it.first == MeetingRoomEngine.WINDOWS_CHAT_TOPIC &&
                        JSONObject(it.second.toString(Charsets.UTF_8)).optString("om_type") == "media_start"
                }.second.toString(Charsets.UTF_8)
            )
            val cancelTransferId = cancelStartJson.getString("transferId")

            engine.cancelChatAttachment(inFlightMsg.id)
            engine.flushOwnerForTesting()
            assertEquals(ChatTransferStatus.Cancelled, engine.uiState.value.chatMessages.last().transferStatus)

            val resumeReq = JSONObject()
                .put("om_type", "media_resume")
                .put("transferId", cancelTransferId)
                .put("missing", org.json.JSONArray().put(0))
                .toString()
                .toByteArray(Charsets.UTF_8)
            api.lastEvents!!.onPacket("remote-u2", MeetingRoomEngine.WINDOWS_CHAT_TOPIC, resumeReq)
            engine.flushOwnerForTesting()
            val lastWire = JSONObject(api.sentPackets.last().second.toString(Charsets.UTF_8))
            assertEquals("media_unavailable", lastWire.getString("om_type"))

            // 3. Inbound missing fileHash MUST be rejected immediately under strict mode
            val badNoHash = JSONObject()
                .put("om_type", "media_start")
                .put("transferId", "rx-nohash")
                .put("totalChunks", 1)
                .put("mediaType", "file")
                .put("fileName", "legacy.bin")
                .put("totalSize", 5)
                .toString()
                .toByteArray(Charsets.UTF_8)
            api.lastEvents!!.onPacket("remote-u2", MeetingRoomEngine.WINDOWS_CHAT_TOPIC, badNoHash)
            engine.flushOwnerForTesting()
            val failedNoHash = engine.uiState.value.chatMessages.last()
            assertEquals(ChatTransferStatus.Failed, failedNoHash.transferStatus)

            // 4. Inbound valid out-of-order multi-chunk -> SHA-256 verified + duplicate ignored
            val chunkPackets = chatPackets.drop(1).map { it.second }
            assertEquals(2, chunkPackets.size)
            val rxStart = JSONObject(chatPackets.first().second.toString(Charsets.UTF_8))
                .put("transferId", "rx-ooo-1")
                .toString()
                .toByteArray(Charsets.UTF_8)
            val rxChunk1 = JSONObject(chunkPackets[1].toString(Charsets.UTF_8))
                .put("transferId", "rx-ooo-1")
                .toString()
                .toByteArray(Charsets.UTF_8)
            val rxChunk0 = JSONObject(chunkPackets[0].toString(Charsets.UTF_8))
                .put("transferId", "rx-ooo-1")
                .toString()
                .toByteArray(Charsets.UTF_8)

            api.lastEvents!!.onPacket("remote-u2", MeetingRoomEngine.WINDOWS_CHAT_TOPIC, rxChunk1)
            api.lastEvents!!.onPacket("remote-u2", MeetingRoomEngine.WINDOWS_CHAT_TOPIC, rxStart)
            api.lastEvents!!.onPacket("remote-u2", MeetingRoomEngine.WINDOWS_CHAT_TOPIC, rxChunk0)
            engine.flushOwnerForTesting()

            val completedRx = engine.uiState.value.chatMessages.last()
            assertEquals(ChatTransferStatus.Completed, completedRx.transferStatus)
            assertEquals(100, completedRx.progress)
            assertEquals(fileHash, completedRx.fileHashHex)

            val countBeforeDup = engine.uiState.value.chatMessages.size
            api.lastEvents!!.onPacket("remote-u2", MeetingRoomEngine.WINDOWS_CHAT_TOPIC, rxChunk0)
            engine.flushOwnerForTesting()
            assertEquals(countBeforeDup, engine.uiState.value.chatMessages.size)

            // 5. E2EE recovery key change fails active unverified inbound transfer
            for (lang in listOf(AppLanguage.Chinese, AppLanguage.English)) {
                AppLocale.withLanguageForTest(lang) {
                    engine.leaveRoom()
                    engine.flushOwnerForTesting()
                    engine.joinRoom(
                        credentials = LiveKitAuthCredentials("wss://127.0.0.1:7880", "tok-e2ee", "m-att-e2ee"),
                        title = "加密附件测试",
                        code = "555666",
                        localDisplayName = "林晨",
                        allowInsecureHttp = true,
                        autoMicOnJoin = false,
                        autoCamOnJoin = false,
                        enableE2ee = true,
                        e2eeSharedKey = "InitKey-1".toByteArray(Charsets.US_ASCII),
                        codecPreference = VideoCodecPreference.H264Hardware,
                        audioRoute = AudioRoute.Speaker
                    )
                    engine.flushOwnerForTesting()
                    engine.flushOwnerForTesting()
                    val rxE2eeStart = JSONObject(chatPackets.first().second.toString(Charsets.UTF_8))
                        .put("transferId", "rx-e2ee-${lang.name}")
                        .toString()
                        .toByteArray(Charsets.UTF_8)
                    api.lastEvents!!.onPacket("remote-u2", MeetingRoomEngine.WINDOWS_CHAT_TOPIC, rxE2eeStart)
                    engine.flushOwnerForTesting()
                    val pendingMsg = engine.uiState.value.chatMessages.last()
                    assertEquals(ChatTransferStatus.Receiving, pendingMsg.transferStatus)

                    var recovered = false
                    engine.recoverEncryptionKey("NextKey-2".toByteArray(Charsets.US_ASCII)) { recovered = it }
                    engine.flushOwnerForTesting()
                    assertTrue(recovered)
                    val afterKeyChange = engine.uiState.value.chatMessages.last()
                    assertEquals(ChatTransferStatus.Failed, afterKeyChange.transferStatus)
                    assertTrue(
                        afterKeyChange.failureReason.contains(if (lang == AppLanguage.Chinese) "密钥" else "Encryption key")
                    )
                }
            }
        } finally {
            engine.close()
        }
    }

    @Test
    fun speakerMuteCallsKernelApiReplaysOnReconnectAndResetsOnLeave() {
        val api = FakeKernelRoomApi()
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                title = "扬声器静音测试",
                code = "842 910 365",
                localDisplayName = "林晨",
                allowInsecureHttp = false,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.SystemDefault
            )
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()

            engine.setSpeakerMuted(true)
            engine.flushOwnerForTesting()
            assertEquals(listOf(true), api.audioOutputMutedCalls)
            assertTrue(engine.uiState.value.speakerMuted)

            api.lastEvents!!.onConnectionStateChanged(3) // CONN_RECONNECTING
            engine.flushOwnerForTesting()
            api.lastEvents!!.onConnected()
            engine.flushOwnerForTesting()
            assertTrue(api.audioOutputMutedCalls.size >= 2)
            assertEquals(true, api.audioOutputMutedCalls.last())
            assertTrue(engine.uiState.value.speakerMuted)

            engine.setSpeakerMuted(false)
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.speakerMuted)
            assertEquals(false, api.audioOutputMutedCalls.last())

            engine.setSpeakerMuted(true)
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.speakerMuted)

            engine.leaveRoom()
            engine.flushOwnerForTesting()
            assertFalse(engine.uiState.value.speakerMuted)
        } finally {
            engine.close()
        }
    }

    @Test
    fun systemDefaultAudioRoutePreservesSelectionAcrossApplyAndHotplug() {
        for (lang in listOf(AppLanguage.Chinese, AppLanguage.English)) {
            AppLocale.withLanguageForTest(lang) {
                val api = FakeKernelRoomApi()
                val router = VideoRenderRouter(
                    frameBackend = object : FrameAccessBackend {
                        override fun frameInfo(frameHandle: Long): LongArray? = null
                        override fun nativeFrameInfo(frameHandle: Long): LongArray? = null
                        override fun copyPlane(frameHandle: Long, index: Int): ByteArray? = null
                        override fun releaseFrame(frameHandle: Long, syncKind: Int, value: Long, handle: Long, fd: Int) {}
                    },
                    glBackend = object : GlRendererBackend {
                        override val isAvailable: Boolean = false
                        override fun createContext(): Long = 0L
                        override fun destroyContext(ctxHandle: Long) {}
                        override fun attachWindow(ctxHandle: Long, surface: android.view.Surface): Long = 0L
                        override fun resizeWindow(windowHandle: Long, width: Int, height: Int) {}
                        override fun detachWindow(ctxHandle: Long, windowHandle: Long) {}
                        override fun drawHardwareBuffer(ctxHandle: Long, windowHandle: Long, ahbHandle: Long, readySyncKind: Int, readySyncFd: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, mirrorX: Boolean): Int = Int.MIN_VALUE
                        override fun drawI420(ctxHandle: Long, windowHandle: Long, yArr: ByteArray, yStride: Int, uArr: ByteArray, uStride: Int, vArr: ByteArray, vStride: Int, srcWidth: Int, srcHeight: Int, rotationDeg: Int, colorMatrix: Int, colorRange: Int, mirrorX: Boolean): Boolean = false
                        override fun closeFd(fd: Int) {}
                    }
                )
                var hotplugCallback: ((AudioRoute?, String) -> Unit)? = null
                val engine = MeetingRoomEngine(
                    api = api,
                    videoRenderRouter = router,
                    audioRouteApplier = { requested ->
                        if (requested == AudioRoute.SystemDefault) AudioRoute.Speaker else requested
                    },
                    audioRouteReleaser = {},
                    audioRouteLabelProvider = { route ->
                        if (route == AudioRoute.Speaker) AppStrings.get(S.media_audio_route_speaker) else route.label
                    },
                    audioHotplugStarter = { cb -> hotplugCallback = cb },
                    audioHotplugStopper = { hotplugCallback = null },
                    permissionChecker = { true },
                    micStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
                    camStarter = { _, _, _ -> object : CaptureControl { override fun close() {} } },
                    closeOwnedResources = { router.close() }
                )
                try {
                    engine.joinRoom(
                        credentials = LiveKitAuthCredentials("wss://lk.example.com", "tok", "842910365"),
                        title = "跟随系统路由测试",
                        code = "842 910 365",
                        localDisplayName = "林晨",
                        allowInsecureHttp = false,
                        autoMicOnJoin = false,
                        autoCamOnJoin = false,
                        enableE2ee = false,
                        codecPreference = VideoCodecPreference.H264Hardware,
                        audioRoute = AudioRoute.SystemDefault
                    )
                    engine.flushOwnerForTesting()
                    api.lastEvents!!.onConnected()
                    engine.flushOwnerForTesting()

                    assertEquals(AudioRoute.SystemDefault, engine.uiState.value.audioRoute)
                    val sysLabel = AudioRoute.SystemDefault.label
                    assertEquals(
                        if (lang == AppLanguage.Chinese) "${sysLabel}（扬声器）" else "$sysLabel (Speaker)",
                        engine.uiState.value.activeAudioDeviceLabel
                    )

                    hotplugCallback!!.invoke(AudioRoute.BluetoothSco, "蓝牙耳机 (WH-1000XM5)")
                    engine.flushOwnerForTesting()
                    assertEquals(AudioRoute.SystemDefault, engine.uiState.value.audioRoute)
                    assertEquals(
                        if (lang == AppLanguage.Chinese) "${sysLabel}（蓝牙耳机 (WH-1000XM5)）" else "$sysLabel (蓝牙耳机 (WH-1000XM5))",
                        engine.uiState.value.activeAudioDeviceLabel
                    )
                } finally {
                    engine.close()
                }
            }
        }
    }

    @Test
    fun `fast ice resume preserves remote video and share without re-emitting catalog`() {
        val api = FakeKernelRoomApi().apply {
            capabilitiesMask = KernelV1.CAP_VIEWPORT_MEDIA_PLAN
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("ws://127.0.0.1:7880", "tok", "m-ice-resume"),
                title = "快速重连保留远端视图",
                code = "654321",
                localDisplayName = "林晨",
                allowInsecureHttp = true,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                e2eeSharedKey = null,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            val gen1 = api.roomSessionGeneration(22L)
            assertTrue(gen1 > 0L)
            api.lastEvents!!.onRemoteCatalogChanged(
                gen1,
                1L,
                arrayOf(
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_audio_u2", 1, 2, false, true, true, 0, 0),
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_cam_u2", 2, 1, false, true, true, 1280, 720),
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_share_u2", 2, 3, false, true, true, 1920, 1080)
                )
            )
            api.lastEvents!!.onSubscribed("remote-u2", "TR_cam_u2", 2, 1)
            api.lastEvents!!.onSubscribed("remote-u2", "TR_audio_u2", 1, 2)
            engine.flushOwnerForTesting()

            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Reconnecting, engine.uiState.value.connectionState)
            val duringReconnect = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertTrue(duringReconnect.cameraEnabled)
            assertEquals("remote-u2:TR_cam_u2", duringReconnect.cameraTrackKey)
            assertEquals("remote-u2:TR_share_u2", engine.uiState.value.activeScreenShareTrackKey)
            assertEquals(setOf("remote-u2:TR_cam_u2"), engine.uiState.value.subscribedVideoTrackKeys)

            // Same generation quick ICE resume does not re-emit catalog or onSubscribed
            api.lastEvents!!.onReconnected()
            engine.flushOwnerForTesting()
            assertEquals(RoomConnectionBannerState.Connected, engine.uiState.value.connectionState)
            val afterReconnect = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertTrue(afterReconnect.cameraEnabled)
            assertEquals("remote-u2:TR_cam_u2", afterReconnect.cameraTrackKey)
            assertEquals("remote-u2:TR_share_u2", engine.uiState.value.activeScreenShareTrackKey)
            assertEquals(setOf("remote-u2:TR_cam_u2"), engine.uiState.value.subscribedVideoTrackKeys)
            assertFalse(afterReconnect.audioMuted)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `full restart clears stale generation tracks regardless of callback ordering`() {
        val api = FakeKernelRoomApi().apply {
            capabilitiesMask = KernelV1.CAP_VIEWPORT_MEDIA_PLAN
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("ws://127.0.0.1:7880", "tok", "m-full-restart"),
                title = "跨代重连清理旧轨道",
                code = "654321",
                localDisplayName = "林晨",
                allowInsecureHttp = true,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                e2eeSharedKey = null,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            val gen1 = api.roomSessionGeneration(22L)
            api.lastEvents!!.onRemoteCatalogChanged(
                gen1,
                1L,
                arrayOf(
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_aud_1", 1, 2, false, true, true, 0, 0),
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_cam_1", 2, 1, false, true, true, 1280, 720)
                )
            )
            api.lastEvents!!.onSubscribed("remote-u2", "TR_cam_1", 2, 1)
            engine.flushOwnerForTesting()

            // Subcase A: onReconnected arrives before new generation's catalog
            val gen2 = gen1 + 1L
            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            api.sessionGenerationByRoom[22L] = gen2
            api.lastEvents!!.onReconnected()
            engine.flushOwnerForTesting()

            val cleared = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertFalse(cleared.cameraEnabled)
            assertTrue(cleared.audioMuted)
            assertTrue(engine.uiState.value.subscribedVideoTrackKeys.isEmpty())

            api.lastEvents!!.onRemoteCatalogChanged(
                gen2,
                1L,
                arrayOf(
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_aud_2", 1, 2, false, true, true, 0, 0),
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_cam_2", 2, 1, false, true, true, 1280, 720)
                )
            )
            api.lastEvents!!.onSubscribed("remote-u2", "TR_cam_2", 2, 1)
            engine.flushOwnerForTesting()
            val recoveredGen2 = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertTrue(recoveredGen2.cameraEnabled)
            assertEquals("remote-u2:TR_cam_2", recoveredGen2.cameraTrackKey)
            assertEquals(setOf("remote-u2:TR_cam_2"), engine.uiState.value.subscribedVideoTrackKeys)

            // Subcase B: onRemoteCatalogChanged(gen3) and onSubscribed(gen3) arrive before onReconnected
            val gen3 = gen1 + 2L
            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            api.sessionGenerationByRoom[22L] = gen3
            api.lastEvents!!.onRemoteCatalogChanged(
                gen3,
                1L,
                arrayOf(
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_aud_3", 1, 2, false, true, true, 0, 0),
                    KernelV1.RemotePublication("remote-u2", "周明", "TR_cam_3", 2, 1, false, true, true, 1280, 720)
                )
            )
            api.lastEvents!!.onSubscribed("remote-u2", "TR_cam_3", 2, 1)
            api.lastEvents!!.onReconnected()
            engine.flushOwnerForTesting()

            val preservedGen3 = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertTrue(preservedGen3.cameraEnabled)
            assertEquals("remote-u2:TR_cam_3", preservedGen3.cameraTrackKey)
            assertEquals(setOf("remote-u2:TR_cam_3"), engine.uiState.value.subscribedVideoTrackKeys)
        } finally {
            engine.close()
        }
    }

    @Test
    fun `legacy autoSubscribe mode preserves tracks on fast reconnect and clears on generation bump`() {
        val api = FakeKernelRoomApi().apply {
            capabilitiesMask = 0L
        }
        val engine = createEngine(api)
        try {
            engine.joinRoom(
                credentials = LiveKitAuthCredentials("ws://127.0.0.1:7880", "tok", "m-legacy-recon"),
                title = "旧模式重连行为",
                code = "654321",
                localDisplayName = "林晨",
                allowInsecureHttp = true,
                autoMicOnJoin = false,
                autoCamOnJoin = false,
                enableE2ee = false,
                e2eeSharedKey = null,
                codecPreference = VideoCodecPreference.H264Hardware,
                audioRoute = AudioRoute.Speaker
            )
            engine.flushOwnerForTesting()
            engine.flushOwnerForTesting()

            val gen1 = api.roomSessionGeneration(22L)
            api.lastEvents!!.onSubscribed("remote-u2", "TR_legacy_cam1", 2, 1)
            engine.flushOwnerForTesting()
            assertTrue(engine.uiState.value.participants.first { it.identity == "remote-u2" }.cameraEnabled)

            // Same generation quick reconnect preserves tracks
            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            api.lastEvents!!.onReconnected()
            engine.flushOwnerForTesting()
            val afterQuick = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertTrue(afterQuick.cameraEnabled)
            assertEquals("remote-u2:TR_legacy_cam1", afterQuick.cameraTrackKey)
            assertEquals(setOf("remote-u2:TR_legacy_cam1"), engine.uiState.value.subscribedVideoTrackKeys)

            // Cross-generation reconnect clears stale generation tracks
            api.lastEvents!!.onReconnecting()
            engine.flushOwnerForTesting()
            api.sessionGenerationByRoom[22L] = gen1 + 1L
            api.lastEvents!!.onReconnected()
            engine.flushOwnerForTesting()
            val afterFull = engine.uiState.value.participants.first { it.identity == "remote-u2" }
            assertFalse(afterFull.cameraEnabled)
            assertTrue(engine.uiState.value.subscribedVideoTrackKeys.isEmpty())
        } finally {
            engine.close()
        }
    }
}
