// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.hardware.camera2.CameraCharacteristics
import android.hardware.camera2.CameraManager
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.media.projection.MediaProjection
import android.os.Build
import android.view.Surface
import android.view.WindowManager
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AnnotationSyncAction
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AssistantAppUpdateSnapshot
import com.cohavora.core.model.AssistantMediaDeviceInfo
import com.cohavora.core.model.AssistantMediaDevicesSnapshot
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.CameraPreviewGeometry
import com.cohavora.core.model.ChatMessageKind
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.core.model.ChatTransferStatus
import com.cohavora.core.model.CopilotContextChipKind
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotSessionData
import com.cohavora.core.model.CopilotSummaryUi
import com.cohavora.core.model.FrameTraceModeUi
import com.cohavora.core.model.FrameTraceSnapshotUi
import com.cohavora.core.model.LifecycleTrackKind
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.MediaIntentActions
import com.cohavora.core.model.MediaIntentDriver
import com.cohavora.core.model.MediaIntentSnapshot
import com.cohavora.core.model.MediaInterruptReasons
import com.cohavora.core.model.MeetingDisconnectNoticeFormatter
import com.cohavora.core.model.MeetingLayoutMode
import com.cohavora.core.model.MeetingLiveTickerUi
import com.cohavora.core.model.MeetingPipPolicy
import com.cohavora.core.model.MeetingQosMetrics
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.MeetingAssistantUi
import com.cohavora.core.model.MeetingAssistantReadContext
import com.cohavora.core.model.MeetingSpeechMode
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.ParticipantKind
import com.cohavora.core.model.ParticipantUi
import com.cohavora.core.model.QosHistorySample
import com.cohavora.core.model.ReconnectMediaPolicy
import com.cohavora.core.model.RemoteControlUiState
import com.cohavora.core.model.MeetingStageSelector
import com.cohavora.core.model.RemoteMediaPlanStatusUi
import com.cohavora.core.model.RoomAgentTranslationConfig
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.model.SystemNetworkHint
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.SessionLifecycleActions
import com.cohavora.core.model.SessionLifecycleDriver
import com.cohavora.core.model.SessionLifecyclePhase
import com.cohavora.core.model.SessionLifecycleSnapshot
import com.cohavora.core.model.SessionStartConfig
import com.cohavora.core.model.SessionStartupMode
import com.cohavora.core.model.ShareQualityMode
import com.cohavora.core.model.ShareQualityStatus
import com.cohavora.core.model.StartupOutcome
import com.cohavora.core.model.StartupPhase
import com.cohavora.core.model.TrackStartupRequirement
import com.cohavora.core.model.TrackStartupState
import com.cohavora.core.model.VideoCodecPreference
import com.cohavora.core.model.CameraVideoPreset
import com.cohavora.core.model.VideoFrameSize
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.WhiteboardPageProjection
import com.cohavora.core.model.WhiteboardProjectionState
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.kernel.AndroidTlsTrustBridge
import com.cohavora.kernel.ChatAttachmentNative
import com.cohavora.kernel.CohavoraKernelBridge
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.KernelV1
import com.cohavora.kernel.ProtocolNative
import com.cohavora.kernel.runCatchingLogged
import java.io.File
import java.io.FileOutputStream
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.UUID
import java.util.concurrent.Executors
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.ScheduledThreadPoolExecutor
import java.util.concurrent.ThreadFactory
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicReference
import kotlin.math.abs
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withTimeoutOrNull
import org.json.JSONObject
import okhttp3.Call

/**
 * Abstraction over C++ kernel Room calls so JVM unit tests can drive the full lifecycle state machine with pure in-memory doubles.
 */
interface KernelRoomApi {
    fun initRuntime(osVersion: String, deviceModel: String): Long
    fun shutdownRuntime(runtimeHandle: Long)
    fun hasE2ee(): Boolean
    fun setEncoderPreference(preference: String): Int
    fun createRoom(runtimeHandle: Long, events: KernelV1.Events): Long
    fun destroyRoom(roomHandle: Long)
    fun capabilities(): Long = 0L
    fun connectAsync(
        roomHandle: Long,
        url: String,
        token: String,
        timeoutMs: Int,
        allowInsecure: Boolean,
        signalingOnly: Boolean,
        onComplete: (status: Int, safeDetail: String?) -> Unit
    ): Int

    fun connectAsync(
        roomHandle: Long,
        url: String,
        token: String,
        timeoutMs: Int,
        allowInsecure: Boolean,
        signalingOnly: Boolean,
        autoSubscribe: Boolean,
        onComplete: (status: Int, safeDetail: String?) -> Unit
    ): Int = connectAsync(roomHandle, url, token, timeoutMs, allowInsecure, signalingOnly, onComplete)

    fun connectAsyncV2(
        roomHandle: Long,
        url: String,
        token: String,
        timeoutMs: Int,
        allowInsecure: Boolean,
        signalingOnly: Boolean,
        autoSubscribe: Boolean,
        enablePacketTrailer: Boolean,
        onComplete: (status: Int, safeDetail: String?) -> Unit
    ): Int = connectAsync(roomHandle, url, token, timeoutMs, allowInsecure, signalingOnly, autoSubscribe, onComplete)

    fun configureRemoteMediaPlan(
        roomHandle: Long,
        videoBudget: Int,
        defaultGridPageSize: Int,
        sidebarLimit: Int,
        coalesceWindowMs: Int
    ): Int = -1

    fun updateRemoteMediaPlanBudget(
        roomHandle: Long,
        videoBudget: Int,
        defaultGridPageSize: Int,
        sidebarLimit: Int
    ): Int = 0

    fun setRemoteAudioPcmEnabled(roomHandle: Long, enabled: Boolean): Int = 0

    fun submitViewportIntent(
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
    ): Int = -1

    fun disconnectAsync(
        roomHandle: Long,
        onComplete: (status: Int, safeDetail: String?) -> Unit
    ): Int

    fun roomParticipants(roomHandle: Long): Array<KernelV1.RoomParticipant>?
    fun participantKind(roomHandle: Long, participant: KernelV1.RoomParticipant): Int =
        ParticipantKind.Standard.nativeValue
    fun roomSid(roomHandle: Long): String? = null
    fun roomMetadata(roomHandle: Long): String? = null
    fun whiteboardPolicyFlags(roomHandle: Long): Int = -1
    fun roomSessionGeneration(roomHandle: Long): Long = 0L
    fun resolveLocalTrackSid(roomHandle: Long, sid: String): String? = sid
    fun createAudioSource(runtimeHandle: Long, rate: Int, channels: Int, queueMs: Int): Long
    fun destroyAudioSource(sourceHandle: Long)
    fun muteAudioOnReconnect(sourceHandle: Long)
    fun publishAudio(
        roomHandle: Long,
        sourceHandle: Long,
        kind: Int,
        name: String,
        codec: String,
        bitrate: Int,
        dtx: Boolean,
        red: Boolean,
        onResult: (status: Int, sid: String?, detail: String?) -> Unit
    ): Int

    fun setLocalAudioMuted(
        roomHandle: Long,
        sourceHandle: Long,
        muted: Boolean,
        onResult: (status: Int, detail: String?) -> Unit
    ): Int

    fun createVideoSource(runtimeHandle: Long, width: Int, height: Int): Long
    fun createEncodedVideoSource(runtimeHandle: Long, width: Int, height: Int, codec: String): Long = 0L
    fun destroyVideoSource(sourceHandle: Long)
    fun muteVideoOnReconnect(sourceHandle: Long) = Unit
    fun publishVideo(
        roomHandle: Long,
        sourceHandle: Long,
        kind: Int,
        name: String,
        codec: String,
        simulcast: Boolean,
        onResult: (status: Int, sid: String?, detail: String?) -> Unit
    ): Int

    fun publishVideoEx(
        roomHandle: Long,
        sourceHandle: Long,
        kind: Int,
        name: String,
        codec: String,
        simulcast: Boolean,
        frameMetadataFlags: Int,
        onResult: (status: Int, sid: String?, detail: String?) -> Unit
    ): Int = publishVideo(roomHandle, sourceHandle, kind, name, codec, simulcast, onResult)

    fun setLocalTrackMuted(
        roomHandle: Long,
        sid: String,
        muted: Boolean,
        onResult: (status: Int, detail: String?) -> Unit
    ): Int

    fun setLocalVideoMuted(
        roomHandle: Long,
        sourceHandle: Long,
        muted: Boolean,
        onResult: (status: Int, detail: String?) -> Unit
    ): Int = -1

    fun setAudioOutputMuted(roomHandle: Long, muted: Boolean): Int = 0

    fun sendText(roomHandle: Long, topic: String, utf8: ByteArray): Int
    fun sendPacket(
        roomHandle: Long,
        topic: String,
        payload: ByteArray,
        reliable: Boolean,
        destinations: Array<String>?
    ): Int
    fun publishDtmf(
        roomHandle: Long,
        code: Int,
        digit: String,
        destinations: Array<String>? = null
    ): Int = 0

    fun enableE2ee(
        roomHandle: Long,
        type: Int,
        key: ByteArray,
        index: Int,
        ringSize: Int,
        shared: Boolean
    ): Int

    fun recoverE2eeSharedKey(
        roomHandle: Long,
        key: ByteArray,
        expectedGeneration: Long
    ): Int = 13

    fun unpublishTrack(
        roomHandle: Long,
        sid: String,
        onResult: (status: Int, detail: String?) -> Unit
    ): Int

    fun deriveWhiteboardDocumentId(meetingId: String, roomSid: String): String?

    fun configureWhiteboard(
        roomHandle: Long,
        documentId: String,
        localIdentity: String,
        authorityIdentity: String,
        tickMs: Int,
        listener: CohavoraKernelBridge.WhiteboardListener
    ): Int

    fun submitWhiteboardStroke(
        roomHandle: Long,
        commandId: String,
        objectId: String,
        pageId: String,
        pageEpoch: Long,
        interactionEpoch: Long,
        colorArgb: Int,
        width: Double,
        pointsXY: DoubleArray
    ): Int

    fun retireWhiteboard(roomHandle: Long)

    fun reliableBufferedAmount(roomHandle: Long): Long = 0L
    fun roomStatsJson(roomHandle: Long): String? = null
    fun fillDirectTelemetryV4(roomHandle: Long, directBuf: java.nio.ByteBuffer): Int = -1
    fun fillDirectAudioLevelsV4(roomHandle: Long, directBuf: java.nio.ByteBuffer): Int = -1
    fun setFrameTraceConfig(
        roomHandle: Long,
        mode: Int,
        sampleIntervalMs: Int = 0,
        diagnosticDurationMs: Int = 0,
        maxBytesPerSec: Int = 0,
        sfuTrailerStripVerified: Boolean = false
    ): Int = 13

    fun setFrameTraceConfig(
        roomHandle: Long,
        mode: Int,
        sampleIntervalMs: Int = 0,
        diagnosticDurationMs: Int = 0,
        maxBytesPerSec: Int = 0,
        sfuTrailerStripVerified: Boolean = false,
        targetTrackSids: List<String>
    ): Int = setFrameTraceConfig(
        roomHandle,
        mode,
        sampleIntervalMs,
        diagnosticDurationMs,
        maxBytesPerSec,
        sfuTrailerStripVerified
    )

    fun frameTraceSnapshotJson(roomHandle: Long): String? = null
    fun videoFrameTraceId(frameHandle: Long): Long = 0L
    fun reportFramePresentation(
        roomHandle: Long,
        frameId: Long,
        status: Int,
        source: Int,
        presentId: Long,
        presentRefreshCount: Int = 0,
        syncRefreshCount: Int = 0,
        presentedAtSteadyUs: Long = 0L,
        trackSid: String? = null
    ): Int = 0

    fun submitWhiteboardCommand(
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
    ): Int = -1

    fun setWhiteboardLocked(roomHandle: Long, locked: Boolean): Int = -1
    fun setWhiteboardWritersOpen(roomHandle: Long, open: Boolean): Int = -1
    fun publishTranslatedAgentCaption(
        roomHandle: Long,
        speaker: String,
        track: String,
        segment: String,
        text: String,
        language: String,
        isFinal: Boolean,
        translated: Boolean,
        sourceText: String,
        sourceLanguage: String,
    ): Int = -1
}

object NativeKernelRoomApi : KernelRoomApi {
    override fun initRuntime(osVersion: String, deviceModel: String): Long =
        CohavoraKernelBridge.nativeInit(osVersion, deviceModel, AndroidTlsTrustBridge())

    override fun shutdownRuntime(runtimeHandle: Long) {
        CohavoraKernelBridge.nativeShutdown(runtimeHandle)
    }

    override fun hasE2ee(): Boolean = KernelV1.hasE2ee()

    override fun setEncoderPreference(preference: String): Int =
        KernelV1.setEncoder(preference)

    override fun createRoom(runtimeHandle: Long, events: KernelV1.Events): Long =
        KernelV1.createRoom(runtimeHandle, events)

    override fun destroyRoom(roomHandle: Long) {
        CohavoraKernelBridge.nativeDestroyRoom(roomHandle)
    }

    override fun capabilities(): Long = KernelV1.capabilities()

    override fun connectAsync(
        roomHandle: Long,
        url: String,
        token: String,
        timeoutMs: Int,
        allowInsecure: Boolean,
        signalingOnly: Boolean,
        onComplete: (Int, String?) -> Unit
    ): Int = CohavoraKernelBridge.nativeConnectAsync(
        roomHandle,
        url,
        token,
        timeoutMs,
        allowInsecure,
        signalingOnly
    ) { status, detail -> onComplete(status, detail) }

    override fun connectAsync(
        roomHandle: Long,
        url: String,
        token: String,
        timeoutMs: Int,
        allowInsecure: Boolean,
        signalingOnly: Boolean,
        autoSubscribe: Boolean,
        onComplete: (Int, String?) -> Unit
    ): Int = KernelV1.connectAsync(
        roomHandle,
        url,
        token,
        timeoutMs,
        autoSubscribe,
        allowInsecure,
        signalingOnly
    ) { status, detail -> onComplete(status, detail) }

    override fun connectAsyncV2(
        roomHandle: Long,
        url: String,
        token: String,
        timeoutMs: Int,
        allowInsecure: Boolean,
        signalingOnly: Boolean,
        autoSubscribe: Boolean,
        enablePacketTrailer: Boolean,
        onComplete: (Int, String?) -> Unit
    ): Int = if (enablePacketTrailer) {
        KernelV1.connectAsyncV2(
            roomHandle,
            url,
            token,
            timeoutMs,
            autoSubscribe,
            allowInsecure,
            signalingOnly,
            false,
            false,
            true,
            null
        ) { status, detail -> onComplete(status, detail) }
    } else {
        connectAsync(roomHandle, url, token, timeoutMs, allowInsecure, signalingOnly, autoSubscribe, onComplete)
    }

    override fun configureRemoteMediaPlan(
        roomHandle: Long,
        videoBudget: Int,
        defaultGridPageSize: Int,
        sidebarLimit: Int,
        coalesceWindowMs: Int
    ): Int = KernelV1.configureRemoteMediaPlan(
        roomHandle,
        videoBudget,
        defaultGridPageSize,
        sidebarLimit,
        coalesceWindowMs
    )

    override fun updateRemoteMediaPlanBudget(
        roomHandle: Long,
        videoBudget: Int,
        defaultGridPageSize: Int,
        sidebarLimit: Int
    ): Int = KernelV1.updateRemoteMediaPlanBudget(
        roomHandle,
        videoBudget,
        defaultGridPageSize,
        sidebarLimit
    )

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
    ): Int = KernelV1.submitViewportIntent(
        roomHandle,
        viewRevision,
        layoutMode,
        speakerLayout,
        stageContent,
        page,
        pageSize,
        stageWidth,
        stageHeight,
        devicePixelRatio,
        remoteVideoEnabled,
        windowVisible,
        minimized,
        speakingOnly,
        localParticipantPresent,
        localScreenSharePresent,
        pinnedLocalTarget,
        pinnedIdentity,
        pinnedSid,
        pinnedSource,
        shareIdentity,
        shareSid,
        detachedShareActive,
        detachedShareVisible,
        detachedShareWidth,
        detachedShareHeight,
        detachedShareIdentity,
        detachedShareSid
    )

    override fun setRemoteAudioPcmEnabled(roomHandle: Long, enabled: Boolean): Int =
        KernelV1.setRemoteAudioPcmEnabled(roomHandle, enabled)

    override fun disconnectAsync(
        roomHandle: Long,
        onComplete: (Int, String?) -> Unit
    ): Int = CohavoraKernelBridge.nativeDisconnectAsync(roomHandle) { status, detail ->
        onComplete(status, detail)
    }

    override fun roomParticipants(roomHandle: Long): Array<KernelV1.RoomParticipant>? =
        KernelV1.roomParticipants(roomHandle)

    override fun participantKind(roomHandle: Long, participant: KernelV1.RoomParticipant): Int =
        participant.kind

    override fun roomSid(roomHandle: Long): String? =
        KernelV1.roomSid(roomHandle)

    override fun roomMetadata(roomHandle: Long): String? =
        KernelV1.roomMetadata(roomHandle)

    override fun whiteboardPolicyFlags(roomHandle: Long): Int =
        CohavoraKernelBridge.nativeWhiteboardPolicyFlags(roomHandle)

    override fun roomSessionGeneration(roomHandle: Long): Long =
        KernelV1.roomSessionGeneration(roomHandle)

    override fun resolveLocalTrackSid(roomHandle: Long, sid: String): String? =
        KernelV1.resolveLocalTrackSid(roomHandle, sid)

    override fun createAudioSource(runtimeHandle: Long, rate: Int, channels: Int, queueMs: Int): Long =
        KernelV1.createAudio(runtimeHandle, rate, channels, queueMs)

    override fun destroyAudioSource(sourceHandle: Long) {
        KernelV1.destroyAudio(sourceHandle)
    }

    override fun muteAudioOnReconnect(sourceHandle: Long) {
        KernelV1.muteAudioOnReconnect(sourceHandle)
    }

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
    ): Int = KernelV1.publishAudio(roomHandle, sourceHandle, kind, name, codec, bitrate, dtx, red) { status, _, sid, _, _, detail ->
        onResult(status, sid, detail)
    }

    override fun setLocalAudioMuted(
        roomHandle: Long,
        sourceHandle: Long,
        muted: Boolean,
        onResult: (Int, String?) -> Unit
    ): Int = KernelV1.setLocalAudioMuted(roomHandle, sourceHandle, muted) { status, _, _, _, _, detail ->
        onResult(status, detail)
    }

    override fun createVideoSource(runtimeHandle: Long, width: Int, height: Int): Long =
        KernelV1.createVideo(runtimeHandle, width, height)

    override fun createEncodedVideoSource(runtimeHandle: Long, width: Int, height: Int, codec: String): Long =
        KernelV1.createEncodedVideo(runtimeHandle, width, height, codec)

    override fun destroyVideoSource(sourceHandle: Long) {
        KernelV1.destroyVideo(sourceHandle)
    }

    override fun muteVideoOnReconnect(sourceHandle: Long) {
        KernelV1.muteVideoOnReconnect(sourceHandle)
    }

    override fun publishVideo(
        roomHandle: Long,
        sourceHandle: Long,
        kind: Int,
        name: String,
        codec: String,
        simulcast: Boolean,
        onResult: (Int, String?, String?) -> Unit
    ): Int = KernelV1.publishVideo(roomHandle, sourceHandle, kind, name, codec, simulcast) { status, _, sid, _, _, detail ->
        onResult(status, sid, detail)
    }

    override fun publishVideoEx(
        roomHandle: Long,
        sourceHandle: Long,
        kind: Int,
        name: String,
        codec: String,
        simulcast: Boolean,
        frameMetadataFlags: Int,
        onResult: (Int, String?, String?) -> Unit
    ): Int = if (frameMetadataFlags != 0) {
        KernelV1.publishVideoEx(
            roomHandle,
            sourceHandle,
            kind,
            name,
            codec,
            simulcast,
            frameMetadataFlags,
            0
        ) { status, _, sid, _, _, detail ->
            onResult(status, sid, detail)
        }
    } else {
        publishVideo(roomHandle, sourceHandle, kind, name, codec, simulcast, onResult)
    }

    override fun setLocalTrackMuted(
        roomHandle: Long,
        sid: String,
        muted: Boolean,
        onResult: (Int, String?) -> Unit
    ): Int = KernelV1.setLocalTrackMuted(roomHandle, sid, muted) { status, _, _, _, _, detail ->
        onResult(status, detail)
    }

    override fun setLocalVideoMuted(
        roomHandle: Long,
        sourceHandle: Long,
        muted: Boolean,
        onResult: (Int, String?) -> Unit
    ): Int = KernelV1.setLocalVideoMuted(roomHandle, sourceHandle, muted) { status, _, _, _, _, detail ->
        onResult(status, detail)
    }

    override fun setAudioOutputMuted(roomHandle: Long, muted: Boolean): Int =
        KernelV1.setAudioOutputMuted(roomHandle, muted)

    override fun sendText(roomHandle: Long, topic: String, utf8: ByteArray): Int =
        KernelV1.sendText(roomHandle, topic, utf8)

    override fun sendPacket(
        roomHandle: Long,
        topic: String,
        payload: ByteArray,
        reliable: Boolean,
        destinations: Array<String>?
    ): Int = KernelV1.sendPacket(roomHandle, topic, payload, reliable, destinations)

    override fun publishDtmf(
        roomHandle: Long,
        code: Int,
        digit: String,
        destinations: Array<String>?
    ): Int = KernelV1.publishDtmf(roomHandle, code, digit, destinations)

    override fun enableE2ee(
        roomHandle: Long,
        type: Int,
        key: ByteArray,
        index: Int,
        ringSize: Int,
        shared: Boolean
    ): Int = KernelV1.enableE2ee(roomHandle, type, key, index, ringSize, shared)

    override fun recoverE2eeSharedKey(
        roomHandle: Long,
        key: ByteArray,
        expectedGeneration: Long
    ): Int = KernelV1.recoverSharedKey(roomHandle, key, expectedGeneration)

    override fun unpublishTrack(
        roomHandle: Long,
        sid: String,
        onResult: (Int, String?) -> Unit
    ): Int = KernelV1.unpublish(roomHandle, sid) { status, _, _, _, _, detail ->
        onResult(status, detail)
    }

    override fun deriveWhiteboardDocumentId(meetingId: String, roomSid: String): String? =
        CohavoraKernelBridge.nativeDeriveDocumentId(meetingId, roomSid)

    override fun configureWhiteboard(
        roomHandle: Long,
        documentId: String,
        localIdentity: String,
        authorityIdentity: String,
        tickMs: Int,
        listener: CohavoraKernelBridge.WhiteboardListener
    ): Int = CohavoraKernelBridge.nativeConfigureWhiteboard(
        roomHandle,
        documentId,
        localIdentity,
        authorityIdentity,
        tickMs,
        listener
    )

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
    ): Int = CohavoraKernelBridge.nativeSubmitWhiteboardStroke(
        roomHandle,
        commandId,
        objectId,
        pageId,
        pageEpoch,
        interactionEpoch,
        colorArgb,
        width,
        pointsXY
    )

    override fun retireWhiteboard(roomHandle: Long) {
        CohavoraKernelBridge.nativeRetireWhiteboard(roomHandle)
    }

    override fun reliableBufferedAmount(roomHandle: Long) = KernelV1.reliableBufferedAmount(roomHandle)
    override fun roomStatsJson(roomHandle: Long): String? =
        KernelV1.roomStatsJson(roomHandle)
    override fun fillDirectTelemetryV4(roomHandle: Long, directBuf: java.nio.ByteBuffer): Int =
        CohavoraKernelBridge.nativeFillDirectTelemetryV4(roomHandle, directBuf)
    override fun fillDirectAudioLevelsV4(roomHandle: Long, directBuf: java.nio.ByteBuffer): Int =
        CohavoraKernelBridge.nativeFillDirectAudioLevelsV4(roomHandle, directBuf)
    override fun setFrameTraceConfig(
        roomHandle: Long,
        mode: Int,
        sampleIntervalMs: Int,
        diagnosticDurationMs: Int,
        maxBytesPerSec: Int,
        sfuTrailerStripVerified: Boolean,
        targetTrackSids: List<String>
    ): Int {
        val cleaned = targetTrackSids
            .asSequence()
            .map { it.trim() }
            .filter { it.isNotEmpty() }
            .take(2)
            .toList()
        return KernelV1.setFrameTraceConfig(
            roomHandle,
            mode,
            sampleIntervalMs,
            diagnosticDurationMs,
            maxBytesPerSec,
            sfuTrailerStripVerified,
            cleaned.takeIf { it.isNotEmpty() }?.toTypedArray()
        )
    }

    override fun frameTraceSnapshotJson(roomHandle: Long): String? =
        KernelV1.frameTraceSnapshotJson(roomHandle)

    override fun videoFrameTraceId(frameHandle: Long): Long =
        KernelV1.videoFrameTraceId(frameHandle)

    override fun reportFramePresentation(
        roomHandle: Long,
        frameId: Long,
        status: Int,
        source: Int,
        presentId: Long,
        presentRefreshCount: Int,
        syncRefreshCount: Int,
        presentedAtSteadyUs: Long,
        trackSid: String?
    ): Int = KernelV1.reportFramePresentation(
        roomHandle,
        frameId,
        status,
        source,
        presentId,
        presentRefreshCount,
        syncRefreshCount,
        presentedAtSteadyUs,
        trackSid
    )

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
    ): Int = CohavoraKernelBridge.nativeSubmitWhiteboardCommand(
        roomHandle,
        commandKind,
        commandId,
        pageId,
        pageEpoch,
        interactionEpoch,
        targetId,
        objectId,
        objectKind,
        colorArgb,
        width,
        fontSize,
        text,
        pointsXY
    )

    override fun setWhiteboardLocked(roomHandle: Long, locked: Boolean): Int =
        CohavoraKernelBridge.nativeSetWhiteboardLocked(roomHandle, locked)

    override fun setWhiteboardWritersOpen(roomHandle: Long, open: Boolean): Int =
        CohavoraKernelBridge.nativeSetWhiteboardWritersOpen(roomHandle, open)

    override fun publishTranslatedAgentCaption(
        roomHandle: Long,
        speaker: String,
        track: String,
        segment: String,
        text: String,
        language: String,
        isFinal: Boolean,
        translated: Boolean,
        sourceText: String,
        sourceLanguage: String,
    ): Int = KernelV1.publishTranslatedAgentCaption(
        roomHandle, speaker, track, segment, text, language, isFinal, translated, sourceText, sourceLanguage
    )
}

data class StartupPermissionRequest(
    val sessionGeneration: Long,
    val requestMic: Boolean,
    val requestCamera: Boolean
)

interface CaptureControl {
    fun setPreviewSurface(surface: Surface?, onCompleted: (() -> Unit)? = null) {
        onCompleted?.invoke()
    }
    fun setOnPreviewAspectChanged(listener: ((Float) -> Unit)?) {}
    fun setOnPreviewGeometryChanged(listener: ((CameraPreviewGeometry) -> Unit)?) {}
    fun setOnAvailabilityChanged(listener: ((available: Boolean, reason: String?) -> Unit)?) {}
    fun switchCamera(front: Boolean) {}
    fun close()
}

/**
 * Single-logical-owner in-meeting room state engine:
 * - A single-threaded owner strand (`cohavora-room-owner`) serializes room state, startup transactions, and native handle destruction;
 * - Strictly rejects stale callbacks by generation counter;
 * - Integrates zero-copy VideoRenderRouter, MicrophoneCapturer, and Camera2VideoCapturer; remote audio mixing and playback are exclusively owned by native WebRTC ADM (OpenSLESPlayer), while `onAudio` only drives remote speaking-state detection.
 */
private val NOOP_REMOTE_AUDIO_SINK: (String, ShortArray, Int, Int) -> Unit = { _, _, _, _ -> }

class MeetingRoomEngine internal constructor(
    private val api: KernelRoomApi,
    private val videoRenderRouter: VideoRenderRouter,
    private val audioRouteApplier: (AudioRoute) -> AudioRoute?,
    private val audioRouteReleaser: () -> Unit,
    private val audioRouteLabelProvider: (AudioRoute) -> String = { it.label },
    private val audioHotplugStarter: ((AudioRoute?, String) -> Unit) -> Unit = {},
    private val audioHotplugStopper: () -> Unit = {},
    private val audioFocusAcquirer: ((AudioInterruptionEvent) -> Unit) -> Boolean = { true },
    private val audioFocusAbandoner: () -> Unit = {},
    private val enqueueRemoteAudio: (sid: String, pcm: ShortArray, sampleRate: Int, channels: Int) -> Unit = NOOP_REMOTE_AUDIO_SINK,
    private val removeRemoteAudio: (sid: String) -> Unit = {},
    private val clearRemoteAudio: () -> Unit = {},
    private val permissionChecker: (String) -> Boolean,
    private val micStarter: (audioSource: Long, onSpeaking: (Boolean) -> Unit, onFailure: () -> Unit) -> CaptureControl,
    private val camStarter: (videoSource: Long, front: Boolean, preset: CameraVideoPreset,
        onFailure: (String) -> Unit) -> CaptureControl,
    private val screenShareManager: ScreenShareController? = null,
    private val appContextForScreen: Context? = null,
    private val closeOwnedResources: () -> Unit,
    private val localRecorder: LocalMeetingRecorder = LocalMeetingRecorder(),
    private val recordingsDirProvider: () -> File? = {
        appContextForScreen?.let { File(it.cacheDir, "recordings") }
    },
    private val minutesDirProvider: () -> File? = {
        appContextForScreen?.let { File(it.cacheDir, "minutes") }
    },
    private val remoteControlClockMs: () -> Long = { System.nanoTime() / 1_000_000L },
    private val remoteControlIdGenerator: () -> String = {
        UUID.randomUUID().toString().replace("-", "").take(16)
    },
    private val systemAudioSupportedProvider: () -> Boolean = { AudioPlaybackCaptureCapturer.isSupported() },
    private val lifecycle: SessionLifecycleDriver = NativeSessionLifecycleDriver.create(),
    private val mediaIntent: MediaIntentDriver = NativeMediaIntentDriver.create(),
    private val remoteControlViewVisible: (() -> Boolean)? = null,
    private val screenShareStartupTimeoutMillis: Long = 5_000L,
    private val localSpeechTap: AtomicReference<((ShortArray, Int, Int) -> Unit)?>? = null,
    private val localVoiceInputTap: AtomicReference<((ShortArray, Int, Int) -> Unit)?>? = null,
    private val deferStartupPermissionPrompt: Boolean = false,
    private val assistantStreamCallFactory: (okhttp3.Request) -> Call = MeetingAiTransport.client::newCall,
    val danmakuPollController: DanmakuPollController = DanmakuPollController(),
    val mediaEffectsController: MediaEffectsController = MediaEffectsController(),
    private val attachmentCacheRootProvider: () -> File? = {
        runCatchingLogged(E2E_LOG_TAG, "read_att_cache_dir") { appContextForScreen?.cacheDir }.getOrNull()
            ?.let { File(it, "chat_attachments") }
    },
    private val attachmentDiskWriter: ((dir: File, targetFileName: String, bytes: ByteArray) -> String)? = null,
) : AutoCloseable {

    constructor(context: Context) : this(
        api = NativeKernelRoomApi,
        videoRenderRouter = VideoRenderRouter(),
        audioRouteController = AudioRouteController(context.applicationContext),
        audioFocusController = AudioFocusController(context.applicationContext),
        screenShareHolder = ScreenShareManager(),
        recorder = LocalMeetingRecorder(),
        context = context.applicationContext,
        speechTap = AtomicReference(),
        voiceInputTap = AtomicReference(),
        effectsController = MediaEffectsController(),
    )

    private constructor(
        api: KernelRoomApi,
        videoRenderRouter: VideoRenderRouter,
        audioRouteController: AudioRouteController,
        audioFocusController: AudioFocusController,
        screenShareHolder: ScreenShareManager,
        recorder: LocalMeetingRecorder,
        context: Context,
        speechTap: AtomicReference<((ShortArray, Int, Int) -> Unit)?>,
        voiceInputTap: AtomicReference<((ShortArray, Int, Int) -> Unit)?> = AtomicReference(),
        effectsController: MediaEffectsController = MediaEffectsController(),
    ) : this(
        api = api,
        videoRenderRouter = videoRenderRouter,
        audioRouteApplier = audioRouteController::applyRoute,
        audioRouteReleaser = audioRouteController::release,
        audioRouteLabelProvider = audioRouteController::describeRoute,
        audioHotplugStarter = audioRouteController::startMonitoring,
        audioHotplugStopper = audioRouteController::stopMonitoring,
        audioFocusAcquirer = audioFocusController::acquire,
        audioFocusAbandoner = audioFocusController::abandon,
        enqueueRemoteAudio = NOOP_REMOTE_AUDIO_SINK,
        removeRemoteAudio = {},
        clearRemoteAudio = {},
        permissionChecker = { perm ->
            context.checkSelfPermission(perm) == PackageManager.PERMISSION_GRANTED
        },
        micStarter = { source, onSpeaking, onFailure ->
            val initialDirective = effectsController.get3aDirectiveForCapturer(source)
            val directiveProvider = effectsController.create3aDirectiveProvider()
            val mic = MicrophoneCapturer.start(
                audioSourceHandle = source,
                onSpeakingChanged = onSpeaking,
                onFailure = onFailure,
                onPcmFrame = { pcm, rate, channels ->
                    recorder.feedLocalPcm(pcm, rate, channels)
                    speechTap.get()?.invoke(pcm, rate, channels)
                    voiceInputTap.get()?.invoke(pcm, rate, channels)
                },
                initial3aDirective = initialDirective,
                directiveProvider = directiveProvider,
            )
            object : CaptureControl {
                override fun close() = mic.close()
            }
        },
        camStarter = { source, front, preset, onFailure ->
            val cam = Camera2VideoCapturer(context, source, front, onFailure, preset = preset).apply { start() }
            object : CaptureControl {
                override fun setPreviewSurface(surface: Surface?, onCompleted: (() -> Unit)?) =
                    cam.setPreviewSurface(surface, onCompleted)
                override fun setOnPreviewAspectChanged(listener: ((Float) -> Unit)?) =
                    cam.setOnPreviewAspectChanged(listener)
                override fun setOnPreviewGeometryChanged(listener: ((CameraPreviewGeometry) -> Unit)?) =
                    cam.setOnPreviewGeometryChanged(listener)
                override fun setOnAvailabilityChanged(listener: ((available: Boolean, reason: String?) -> Unit)?) =
                    cam.setOnAvailabilityChanged(listener)
                override fun switchCamera(front: Boolean) = cam.switchCamera(front)
                override fun close() = cam.close()
            }
        },
        screenShareManager = screenShareHolder,
        appContextForScreen = context.applicationContext,
        closeOwnedResources = {
            recorder.stop()
            screenShareHolder.close()
            videoRenderRouter.close()
            audioFocusController.abandon()
            audioRouteController.release()
        },
        localRecorder = recorder,
        lifecycle = NativeSessionLifecycleDriver.create(),
        mediaIntent = NativeMediaIntentDriver.create(),
        localSpeechTap = speechTap,
        localVoiceInputTap = voiceInputTap,
        deferStartupPermissionPrompt = true,
        mediaEffectsController = effectsController,
    )

    private val owner = ScheduledThreadPoolExecutor(1, ThreadFactory { r ->
        Thread(r, "cohavora-room-owner")
    }).apply {
        removeOnCancelPolicy = true
        executeExistingDelayedTasksAfterShutdownPolicy = false
    }

    private val statsLifetimeLock = Any()
    private val statsExecutor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "cohavora-qos-stats").apply { isDaemon = true }
    }
    private val attachmentIoExecutor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "cohavora-att-io").apply { isDaemon = true }
    }
    private val pendingInboundDiskSaves = HashSet<String>()
    private val statsPollInFlight = AtomicBoolean(false)
    private val qosTracker = QosStatsTracker()
    private val directTelemetryBuf: java.nio.ByteBuffer =
        java.nio.ByteBuffer.allocateDirect(QosStatsTracker.DIRECT_TELEMETRY_V4_BYTES)
            .order(java.nio.ByteOrder.LITTLE_ENDIAN)
    private val directAudioLevelsBuf: java.nio.ByteBuffer =
        java.nio.ByteBuffer.allocateDirect(QosStatsTracker.DIRECT_AUDIO_LEVEL_SLOT_BYTES * 64)
            .order(java.nio.ByteOrder.LITTLE_ENDIAN)
    private var directTelemetrySamplesSinceJson: Int = 0
    private var statsTickCounter: Long = 0L
    private var hasStatsSample: Boolean = false
    private var lastStatsSampleMonoNanos: Long = 0L
    private var qosConnectionEpoch: Long = 0L
    private val mutableUiState = MutableStateFlow(MeetingRoomUiState())
    val uiState: StateFlow<MeetingRoomUiState> = mutableUiState.asStateFlow()
    private val mutableAssistantState = MutableStateFlow(MeetingAssistantUi())
    val assistantState: StateFlow<MeetingAssistantUi> = mutableAssistantState.asStateFlow()
    private val meetingAssistant = MeetingAssistantSession(
        post = ::post,
        project = { assistant ->
            mutableAssistantState.value = assistant
            val isStreaming = assistant.busy || assistant.conversation.messages.any { it.isStreaming }
            if (!isStreaming) {
                mutableUiState.update { cur ->
                    if (cur.assistant == assistant) cur else cur.copy(assistant = assistant)
                }
            }
        },
        streamCallFactory = assistantStreamCallFactory,
        postDelayed = { delayMs, block ->
            if (closed.get()) {
                null
            } else {
                runCatchingLogged(E2E_LOG_TAG, "assistant_post_delayed") {
                    owner.schedule({ if (!closed.get()) block() }, delayMs, TimeUnit.MILLISECONDS)
                }.getOrNull()
            }
        },
        cancelDelayed = { token ->
            (token as? ScheduledFuture<*>)?.cancel(false)
        },
    )
    @Volatile private var assistantEpoch = 0L
    private var assistantExternalActionBusy = false
    private var assistantExternalActionSeq = 0L
    private val speechTranscriptCoordinator = MeetingSpeechTranscriptCoordinator(
        api = api,
        post = ::post,
        forEpoch = ::forEpoch,
        scheduleDelayed = { delayMs, block ->
            if (closed.get()) {
                null
            } else {
                runCatchingLogged(E2E_LOG_TAG, "transcript_schedule_delayed") {
                    owner.schedule(block, delayMs, TimeUnit.MILLISECONDS)
                }.getOrNull()
            }
        },
        appContextProvider = { appContextForScreen },
        minutesDirProvider = minutesDirProvider,
        localSpeechTap = localSpeechTap,
        uiStateProvider = { mutableUiState.value },
        updateUiState = { transform ->
            mutableUiState.update(transform)
            syncRemoteAudioPcmDemandLocked()
        },
        generationProvider = { generation },
        runtimeHandleProvider = { runtimeHandle },
        roomHandleProvider = { roomHandle },
        localIdentityProvider = { localIdentity },
        micTrackSidProvider = { micTrackSid },
        allowsSpeechProvider = ::allowsSpeech,
        speakerNameResolver = ::speakerDisplayNameForIdentity,
        startNativeCaptionAgentRoom = ::startNativeCaptionAgentRoomLocked,
    )
    private var remoteControlTickTask: ScheduledFuture<*>? = null
    private var systemNetworkMonitor: SystemNetworkMonitor? = null
    private var systemNetworkHintTimer: ScheduledFuture<*>? = null
    private val remoteControlController: RemoteControlSession = NativeRemoteControlSession(
        sendPacket = ::sendRemoteControlPacketLocked,
        peerStamp = { peer ->
            activePeerIncarnations[peer]?.takeIf {
                it.first > 0 && it.first == nativeRoomGeneration &&
                    mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
            }?.let { it.first to it.second }
        },
        displayName = ::speakerDisplayNameForIdentity,
        isViewVisible = remoteControlViewVisible ?: {
            remoteControlForeground && remoteControlWindowFocused && routeShowsVideo &&
                visibleRemoteSurfaces[mutableUiState.value.activeScreenShareTrackKey.orEmpty()]
                    ?.get()?.isValid == true
        },
        onStateChanged = ::onRemoteControlStateChangedLocked,
        clockMs = remoteControlClockMs,
        idGenerator = remoteControlIdGenerator
    )

    private val closed = AtomicBoolean(false)
    private val pendingOneShotTasks = AtomicInteger(0)

    private val mutableLiveTicker = MutableStateFlow(MeetingLiveTickerUi())
    val liveTicker: StateFlow<MeetingLiveTickerUi> = mutableLiveTicker.asStateFlow()

    private val mutableFrameTraceSnapshot = MutableStateFlow<FrameTraceSnapshotUi?>(null)
    val frameTraceSnapshot: StateFlow<FrameTraceSnapshotUi?> = mutableFrameTraceSnapshot.asStateFlow()

    private val mutableSessionEnded = MutableSharedFlow<Pair<String, String?>>(extraBufferCapacity = 8)
    val sessionEnded: SharedFlow<Pair<String, String?>> = mutableSessionEnded.asSharedFlow()

    private val mutableWhiteboardState = MutableStateFlow(WhiteboardProjectionState(canEdit = false, canAdmin = false))
    val whiteboardState: StateFlow<WhiteboardProjectionState> = mutableWhiteboardState.asStateFlow()
    private val whiteboardCoordinator = WhiteboardProjectionCoordinator(
        api = api,
        mutableWhiteboardState = mutableWhiteboardState,
        forEpoch = ::forEpoch,
        roomHandleProvider = { roomHandle },
        generationProvider = { generation },
        meetingIdProvider = { mutableUiState.value.meetingId },
        isConnectedProvider = { mutableUiState.value.connectionState == RoomConnectionBannerState.Connected },
        localIdentityProvider = { localIdentity },
        activeRoomSidProvider = { activeRoomSid },
        activeRoomSidUpdater = { activeRoomSid = it },
        onWantSessionChanged = {
            if (remoteMediaPlanEnabled && roomHandle != 0L) {
                submitEffectiveViewportIntentLocked(force = false)
            }
        },
    )

    val danmakuState: StateFlow<DanmakuUiState> = danmakuPollController.danmakuState
    val pollState: StateFlow<PollRoomUiState> = danmakuPollController.pollState
    val mediaEffectsState: StateFlow<MediaEffectsUiState> = mediaEffectsController.state

    private val fallbackShareState = MutableStateFlow(ScreenShareSessionState())
    val screenShareState: StateFlow<ScreenShareSessionState> =
        screenShareManager?.state ?: fallbackShareState.asStateFlow()

    private val mutablePendingStartupPermissions = MutableStateFlow<StartupPermissionRequest?>(null)
    val pendingStartupPermissions: StateFlow<StartupPermissionRequest?> =
        mutablePendingStartupPermissions.asStateFlow()

    // All mutable fields below are accessed only on the owner thread (generation is read across threads by audio callback threads and must ensure visibility)
    @Volatile
    private var generation: Long = 0L
    private var startupDiagnosticTerminalEpoch = 0L
    private var reconnectDiagnosticRevision = 0L
    private var reconnectDiagnosticPending = false
    private var startupRollbackInFlight: Boolean = false
    private var startupAudioOpRev: Long = 0L
    private var startupVideoOpRev: Long = 0L
    private var startupAudioResolved: Boolean = true
    private var startupVideoResolved: Boolean = true
    private var startupAudioFailureReason: String? = null
    private var startupVideoFailureReason: String? = null
    private var awaitingStartupMicPerm: Boolean = false
    private var awaitingStartupCamPerm: Boolean = false
    private var bannerIsStartupMediaDegraded: Boolean = false

    private fun clearPendingStartupPermissionsLocked() {
        awaitingStartupMicPerm = false
        awaitingStartupCamPerm = false
        mutablePendingStartupPermissions.value = null
    }
    private var runtimeHandle: Long = 0L
    private var roomHandle: Long = 0L
    private var nativeRoomGeneration: Long = 0L
    private var audioSource: Long = 0L
    private var videoSource: Long = 0L
    private var audioPublished: Boolean = false
    private var micTrackSid = ""
    private var videoPublished: Boolean = false
    private var videoTrackSid: String = ""
    private var screenVideoSource: Long = 0L
    private var screenAudioSource: Long = 0L
    private var screenVideoPublishedSid: String = ""
    private var annotationRevision = 0L
    private var frameTraceEnablePacketTrailer: Boolean = false
    private var frameTraceMode: Int = 0
    private var frameTraceSampleIntervalMs: Int = 0
    private var frameTraceDiagnosticDurationMs: Int = 0
    private var frameTraceMaxBytesPerSec: Int = 0
    private var frameTraceSfuStripVerified: Boolean = false
    private var frameTraceTargetTrackSids: List<String> = emptyList()
    private var frameTraceUiVisible: Boolean = false
    private var frameTraceWarmupTask: ScheduledFuture<*>? = null
    @Volatile private var annotationSource: Pair<String, String>? = null
    private val annotationReceived = mutableMapOf<Pair<Pair<String, String>, Pair<String, Boolean>>, Long>()

    private fun currentAnnotationSource(): Pair<String, String>? {
        // While publishing, the annotation controls target the local share.
        if (localIdentity.isNotEmpty() && screenVideoPublishedSid.isNotEmpty()) {
            return if (screenShareState.value.paused) null else localIdentity to screenVideoPublishedSid
        }
        val (identity, sid) = parseTrackKey(mutableUiState.value.activeScreenShareTrackKey)
        if (!identity.isNullOrEmpty() && !sid.isNullOrEmpty()) return identity to sid
        return null
    }

    private fun syncAnnotationSource(): Pair<String, String>? {
        val source = currentAnnotationSource()
        if (source != annotationSource) {
            annotationSource = source
            AnnotationSyncBus.resetToDefaultForMeeting(clearStrokes = true)
        }
        return source
    }
    private var screenAudioPublishedSid: String = ""
    private var micRevision: Long = 0L
    private var camRevision: Long = 0L
    private var micCapture: CaptureControl? = null
    private var camCapture: CaptureControl? = null
    private var localPreviewSurface: Surface? = null
    private var speakingRefreshTask: ScheduledFuture<*>? = null
    private var tickerTask: ScheduledFuture<*>? = null
    private var leaveTimeoutTask: ScheduledFuture<*>? = null

    private var localDisplayName: String = ""
    private var hasCustomMeetingTitle: Boolean = false
    private var localIdentity: String = ""
    private var activeRoomSid: String = ""
    private var participantNameResolver: (String) -> String? = { null }
    private var desiredAutoMic: Boolean = false
    private var desiredSpeakerMuted: Boolean = false
    private var preferredAudioRoute = AudioRoute.SystemDefault
    private var desiredAutoCam: Boolean = true
    private var activeCodecPref: VideoCodecPreference = VideoCodecPreference.H264Hardware
    private var activeCameraPreset = CameraVideoPreset.Hd
    private var localSpeaking: Boolean = false
    private var audioInterruptedBySystem: Boolean = false
    private var shareCallProtectionEnabled: Boolean = false
    private var shareStatusBarMaskEnabled: Boolean = false
    private var shareStatusBarHeightPx: Int = 0
    private var screenAudioRevision: Long = 0L
    private var msgSeq: Long = 0L
    private var lastChatSeq: Long = 0L
    private var chatDisplayOrderCounter: Long = 0L
    private var remoteChatCounter: Long = 0L
    private var textDedupHandle: Long = ChatAttachmentNative.nativeTextDedupCreate()
    private val attachmentCoordinator = ChatAttachmentCoordinatorBridge()
    private var attachmentSendTask: ScheduledFuture<*>? = null
    private var encryptionRevision: Long = 0L
    private var danmakuPollConfigured: Boolean = false
    private var localCohostIdentities: Set<String> = emptySet()
    private var pendingMicDesiredAfterBusy: Boolean? = null
    private var pendingCamDesiredAfterBusy: Boolean? = null
    @Volatile internal var participantRebuildsForTesting: Long = 0L
    private var participantIncarnationCounter: Long = 0L
    private val activePeerIncarnations = HashMap<String, Triple<Long, Long, String>>()
    private val reconnectRetiredPeers = HashMap<String, Triple<Long, Long, String>>()
    private var attachmentReconnectGeneration: Long = 0L

    private data class PublishedRemoteTrack(
        val sid: String,
        val kind: Int,
        val source: Int,
        val muted: Boolean,
        val subscriptionAllowed: Boolean,
        val mediaAvailable: Boolean,
        val sourceWidth: Int,
        val sourceHeight: Int
    )

    private data class KernelViewportPayload(
        val layoutMode: Int,
        val speakerLayout: Int,
        val stageContent: Int,
        val page: Int,
        val pageSize: Int,
        val stageWidth: Int,
        val stageHeight: Int,
        val devicePixelRatio: Double,
        val remoteVideoEnabled: Boolean,
        val windowVisible: Boolean,
        val minimized: Boolean,
        val speakingOnly: Boolean,
        val localParticipantPresent: Boolean,
        val localScreenSharePresent: Boolean,
        val pinnedLocalTarget: Int,
        val pinnedIdentity: String?,
        val pinnedSid: String?,
        val pinnedSource: Int,
        val shareIdentity: String?,
        val shareSid: String?,
        val detachedShareActive: Boolean,
        val detachedShareVisible: Boolean,
        val detachedShareWidth: Int,
        val detachedShareHeight: Int,
        val detachedShareIdentity: String?,
        val detachedShareSid: String?
    )

    private var lastSnapshotParticipants: Array<KernelV1.RoomParticipant> = emptyArray()
    private val publishedRemoteTracks = LinkedHashMap<String, LinkedHashMap<String, PublishedRemoteTrack>>()
    private val remoteVideoTracks = LinkedHashMap<String, LinkedHashMap<String, Int>>()
    private val remoteAudioTracks = LinkedHashMap<String, LinkedHashSet<String>>()
    private val remoteVideoTrackGenerations = HashMap<String, Long>()
    private val remoteAudioTrackGenerations = HashMap<String, Long>()
    private val remoteSpeakingUntilMs = java.util.concurrent.ConcurrentHashMap<String, Long>()
    @Volatile private var speakingEpoch: Long? = null
    private val resolvedFallbackNames = HashMap<String, String>()
    private val remoteHandRaised = HashMap<String, Boolean>()

    private var remoteMediaPlanEnabled: Boolean = false
    private var lastCatalogGeneration: Long = 0L
    private var lastCatalogRevision: Long = 0L
    private var reconnectPreviousNativeGeneration: Long = 0L
    private var viewportViewRevision: Long = 0L
    private data class MediaPlanBudgetConfig(
        val videoBudget: Int,
        val defaultGridPageSize: Int,
        val sidebarLimit: Int
    )

    private var lastUiViewportIntent: ViewportIntentUi = ViewportIntentUi()
    private var lastSubmittedKernelPayload: KernelViewportPayload? = null
    private var lastConfiguredMediaBudget: MediaPlanBudgetConfig? = null
    private var hasMeasuredUiViewport: Boolean = false
    private var appWindowVisible: Boolean = true
    private var remoteControlForeground = true
    private var remoteControlWindowFocused = true
    private val visibleRemoteSurfaces = mutableMapOf<String, java.lang.ref.WeakReference<Surface>>()

    fun setRemoteControlWindowFocused(focused: Boolean) = post {
        remoteControlWindowFocused = focused
        remoteControlController.onVisibilityChanged()
    }
    private var routeShowsVideo: Boolean = true

    init {
        val initialAssistant = meetingAssistant.currentUiSnapshot()
        mutableAssistantState.value = initialAssistant
        mutableUiState.update { it.copy(assistant = initialAssistant) }
        videoRenderRouter.setOnTrackSizeChangedListener { bindingKey, w, h ->
            if (w <= 0 || h <= 0) return@setOnTrackSizeChangedListener
            mutableUiState.update { st ->
                if (st.activeScreenShareTrackKey == bindingKey &&
                    (st.activeScreenShareSize?.width != w || st.activeScreenShareSize?.height != h)
                ) {
                    st.copy(activeScreenShareSize = VideoFrameSize(w, h))
                } else {
                    st
                }
            }
        }
        videoRenderRouter.setOnFirstFrameRenderedListener { bindingKey ->
            if (closed.get()) return@setOnFirstFrameRenderedListener
            mutableUiState.update { st ->
                if (bindingKey in st.renderedVideoTrackKeys) st
                else st.copy(renderedVideoTrackKeys = st.renderedVideoTrackKeys + bindingKey)
            }
        }
        AnnotationSyncBus.setOutboundSender { msg ->
            val epoch = generation
            val sourceAtInput = annotationSource
            post {
                if (epoch != generation) return@post
                val room = roomHandle
                if (room != 0L &&
                    mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
                ) {
                    val source = syncAnnotationSource() ?: return@post
                    if (sourceAtInput != null && sourceAtInput != source) return@post
                    val share = screenShareManager?.state?.value
                    val inVideo = msg.inVideo &&
                        Build.VERSION.SDK_INT < Build.VERSION_CODES.UPSIDE_DOWN_CAKE &&
                        source.first == localIdentity &&
                        source.second == screenVideoPublishedSid &&
                        share != null && (share.starting || share.active) && !share.paused
                    val packet = msg.copy(
                        shareOwner = source.first,
                        shareTrackSid = source.second,
                        revision = ++annotationRevision,
                        inVideo = inVideo
                    )
                    val bytes = AnnotationPacketCodec.encode(packet)
                    if (bytes.isEmpty() || bytes.size > AnnotationPacketCodec.MAX_PACKET_BYTES) return@post
                    val reliable = msg.action != AnnotationSyncAction.Laser || msg.laserPoint == null
                    runCatchingLogged(E2E_LOG_TAG, "send_annotation_packet") {
                        api.sendPacket(room, AnnotationPacketCodec.SCOPED_TOPIC, bytes, reliable, null)
                    }
                }
            }
        }
    }

    val rendererMetrics = videoRenderRouter.metrics

    fun joinRoom(
        credentials: LiveKitAuthCredentials,
        title: String,
        code: String,
        localDisplayName: String,
        allowInsecureHttp: Boolean,
        autoMicOnJoin: Boolean,
        autoCamOnJoin: Boolean,
        enableE2ee: Boolean,
        codecPreference: VideoCodecPreference,
        audioRoute: AudioRoute,
        e2eeSharedKey: ByteArray? = null,
        participantNameResolver: (String) -> String? = { null },
        initialFrontCamera: Boolean = true,
        audioRequired: Boolean = false,
        videoRequired: Boolean = false,
        cameraPreset: CameraVideoPreset = CameraVideoPreset.Hd,
    ) = post {
        cleanupCurrentSession(keepRuntime = true)

        val epoch = ++generation
        startupRollbackInFlight = false
        startupAudioOpRev = 0L
        startupVideoOpRev = 0L
        startupAudioFailureReason = null
        startupVideoFailureReason = null
        bannerIsStartupMediaDegraded = false
        clearPendingStartupPermissionsLocked()
        val audioReq = when {
            !autoMicOnJoin -> TrackStartupRequirement.NotRequested
            audioRequired -> TrackStartupRequirement.Required
            else -> TrackStartupRequirement.Optional
        }
        val videoReq = when {
            !autoCamOnJoin -> TrackStartupRequirement.NotRequested
            videoRequired -> TrackStartupRequirement.Required
            else -> TrackStartupRequirement.Optional
        }
        startupAudioResolved = (audioReq == TrackStartupRequirement.NotRequested)
        startupVideoResolved = (videoReq == TrackStartupRequirement.NotRequested)
        val beginResult = lifecycle.beginSession(
            SessionStartConfig(
                sessionGeneration = epoch,
                startupMode = SessionStartupMode.PerTrackIndependent,
                reconnectPolicy = ReconnectMediaPolicy.MuteOnReconnect,
                encryptionRequired = enableE2ee,
                audioRequirement = audioReq,
                videoRequirement = videoReq
            )
        )
        logLifecycle(epoch, "begin", beginResult.snapshot)
        diagnosticEvent(epoch, MeetingDiagnosticEvent.ConnectStarted, MeetingDiagnosticStage.ConnectingRoom)
        mediaIntent.beginSession(
            sessionGeneration = epoch,
            reconnectPolicy = ReconnectMediaPolicy.MuteOnReconnect,
            initialMicDesired = autoMicOnJoin,
            initialCamDesired = autoCamOnJoin
        )

        this.localDisplayName = localDisplayName.trim()
        this.hasCustomMeetingTitle = title.isNotBlank()
        whiteboardCoordinator.clearStateCode()
        this.participantNameResolver = participantNameResolver
        this.desiredAutoMic = autoMicOnJoin
        this.desiredSpeakerMuted = false
        this.desiredAutoCam = autoCamOnJoin
        this.activeCodecPref = codecPreference
        this.activeCameraPreset = cameraPreset

        preferredAudioRoute = audioRoute
        mutableUiState.value = MeetingRoomUiState(
            meetingId = credentials.meetingId,
            meetingTitle = title.ifBlank { AppStrings.get(S.media_meeting_default_title) },
            meetingCode = code.ifBlank { credentials.meetingId },
            startupPhase = mapLifecyclePhase(beginResult.snapshot.phase),
            startupOutcome = beginResult.snapshot.startupOutcome,
            audioStartupState = beginResult.snapshot.audioState,
            videoStartupState = beginResult.snapshot.videoState,
            startupCommitted = beginResult.snapshot.startupCommitted,
            operationalReady = beginResult.snapshot.operationalReady,
            connectionState = RoomConnectionBannerState.Connecting,
            frontCamera = initialFrontCamera,
            e2eeEnabled = false,
            e2eeStatusLabel = if (enableE2ee) AppStrings.get(S.media_e2ee_configuring) else "TLS + DTLS-SRTP",
            participants = listOf(buildLocalParticipant()),
            audioRoute = audioRoute,
            activeAudioDeviceLabel = AppStrings.get(S.media_audio_confirming),
            rendererMetrics = videoRenderRouter.metrics.value,
            assistant = meetingAssistant.currentUiSnapshot(),
        )

        CohavoraLog.i(
            E2E_LOG_TAG,
            "Room", "joinRoom meetingRef=${CohavoraLog.ref(credentials.meetingId)} allowInsecure=$allowInsecureHttp e2ee=$enableE2ee"
        )
        DiagnosticEventRingBuffer.record(
            "Room",
            "INFO",
            "joinRoom meetingRef=${CohavoraLog.ref(credentials.meetingId)} codec=${codecPreference.name} frontCam=$initialFrontCamera e2ee=$enableE2ee"
        )
        val url = credentials.url.trim()
        val token = credentials.token.trim()
        if (url.isEmpty() || token.isEmpty()) {
            diagnosticEvent(epoch, MeetingDiagnosticEvent.ConnectTerminal, MeetingDiagnosticStage.StartingRoom,
                MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.MissingCredentials)
            recordStartupTerminal(epoch, MeetingDiagnosticStage.StartingRoom,
                MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.MissingCredentials)
            lifecycle.onConnectFailed(epoch)
            val terminal = lifecycle.completeTeardown(epoch).snapshot
            logLifecycle(epoch, "missing_credentials", terminal)
            mutableUiState.update {
                it.copy(
                    startupPhase = mapLifecyclePhase(terminal.phase),
                    startupOutcome = terminal.startupOutcome,
                    audioStartupState = terminal.audioState,
                    videoStartupState = terminal.videoState,
                    startupCommitted = terminal.startupCommitted,
                    operationalReady = terminal.operationalReady,
                    connectionState = RoomConnectionBannerState.Idle,
                    bannerMessage = AppStrings.get(S.media_room_missing_credentials)
                )
            }
            return@post
        }

        try {
            if (runtimeHandle == 0L) {
                runtimeHandle = api.initRuntime(Build.VERSION.RELEASE ?: "Android", Build.MODEL ?: "Android")
            }
            if (runtimeHandle == 0L) {
                rollbackStartupLocked(epoch, AppStrings.get(S.media_room_runtime_init_failed), MeetingDiagnosticError.RuntimeUnavailable)
                return@post
            }
            ensureMediaEffectsRuntimeBoundLocked(e2eeRequired = enableE2ee)

            applyCodecPreference(codecPreference)
            videoRenderRouter.bindEpoch(epoch)

            roomHandle = api.createRoom(runtimeHandle, KernelEventsBridge(epoch))
            if (roomHandle == 0L) {
                rollbackStartupLocked(epoch, AppStrings.get(S.media_room_create_failed), MeetingDiagnosticError.CreateRoomFailed)
                return@post
            }
            lastSyncedRemoteAudioPcmEnabled = null
            syncRemoteAudioPcmDemandLocked()

            if (enableE2ee) {
                if (e2eeSharedKey == null || e2eeSharedKey.isEmpty() || !api.hasE2ee() ||
                    api.enableE2ee(roomHandle, 1, e2eeSharedKey, 0, 16, true) != 0
                ) {
                    rollbackStartupLocked(epoch, AppStrings.get(S.media_room_e2ee_setup_failed),
                        MeetingDiagnosticError.EncryptionSetupFailed)
                    return@post
                }
                mutableUiState.update { it.copy(e2eeEnabled = true, e2eeStatusLabel = "E2EE AES-GCM") }
            }

            val kernelCaps = runCatchingLogged(E2E_LOG_TAG, "query_kernel_caps") { api.capabilities() }.getOrDefault(0L)
            val supportsMediaPlan = (kernelCaps and KernelV1.CAP_VIEWPORT_MEDIA_PLAN) != 0L
            val supportsChatAttachments = (kernelCaps and KernelV1.CAP_CHAT_ATTACHMENTS) != 0L
            val initialShortestDp = resolveInitialFormFactorShortestDp()
            val initialBudget = MediaPlanBudgetConfig(
                videoBudget = MeetingStageSelector.resolveVideoBudget(initialShortestDp),
                defaultGridPageSize = MeetingStageSelector.resolveGridPageSize(initialShortestDp),
                sidebarLimit = MeetingStageSelector.resolveSidebarLimit(initialShortestDp)
            )
            remoteMediaPlanEnabled = if (supportsMediaPlan) {
                api.configureRemoteMediaPlan(
                    roomHandle,
                    initialBudget.videoBudget,
                    initialBudget.defaultGridPageSize,
                    initialBudget.sidebarLimit,
                    15
                ) == 0
            } else {
                false
            }
            lastConfiguredMediaBudget = if (remoteMediaPlanEnabled) initialBudget else null
            lastCatalogGeneration = 0L
            lastCatalogRevision = 0L
            reconnectPreviousNativeGeneration = 0L
            viewportViewRevision = 0L
            lastSubmittedKernelPayload = null
            publishedRemoteTracks.clear()
            remoteVideoTrackGenerations.clear()
            remoteAudioTrackGenerations.clear()
            mutableUiState.update {
                it.copy(
                    chatAttachmentsSupported = supportsChatAttachments,
                    remoteMediaPlan = RemoteMediaPlanStatusUi(enabled = remoteMediaPlanEnabled),
                    subscribedVideoTrackKeys = emptySet()
                )
            }
            if (remoteMediaPlanEnabled) {
                submitEffectiveViewportIntentLocked(force = true)
            }

            val submitStatus = api.connectAsyncV2(
                roomHandle = roomHandle,
                url = url,
                token = token,
                timeoutMs = 15_000,
                allowInsecure = allowInsecureHttp,
                signalingOnly = false,
                autoSubscribe = !remoteMediaPlanEnabled,
                enablePacketTrailer = frameTraceEnablePacketTrailer
            ) { result, detail ->
                forEpoch(epoch) {
                    if (startupRollbackInFlight ||
                        mutableUiState.value.connectionState == RoomConnectionBannerState.Leaving
                    ) {
                        return@forEpoch
                    }
                    if (result == 0) {
                        handleConnected(epoch)
                    } else {
                        val reason = detail?.takeIf { it.isNotBlank() } ?: AppStrings.get(S.media_room_connect_failed, result)
                        rollbackStartupLocked(epoch, reason, MeetingDiagnosticError.ConnectFailed)
                    }
                }
            }
            if (submitStatus != 0) {
                rollbackStartupLocked(epoch, AppStrings.get(S.media_room_submit_join_failed, submitStatus), MeetingDiagnosticError.ConnectFailed)
            }
        } catch (_: LinkageError) {
            rollbackStartupLocked(epoch, AppStrings.get(S.media_room_jni_load_failed), MeetingDiagnosticError.RuntimeUnavailable)
        } catch (ex: Throwable) {
            rollbackStartupLocked(epoch, AppStrings.get(S.media_room_join_init_exception, ex.message ?: ex.javaClass.simpleName))
        }
    }

    fun leaveRoom() = post {
        leaveRoomLocked(remoteEndReason = null)
    }

    private fun leaveRoomLocked(remoteEndReason: String?) {
        val st = mutableUiState.value
        val endedId = st.meetingId
        CohavoraLog.i(E2E_LOG_TAG, "Room", "leaveRoom meetingRef=${CohavoraLog.ref(endedId)}")
        val activeRoom = roomHandle
        if (activeRoom == 0L) {
            cleanupCurrentSession(keepRuntime = true)
            mutableUiState.value = MeetingRoomUiState(assistant = meetingAssistant.currentUiSnapshot())
            return
        }
        if (st.connectionState == RoomConnectionBannerState.Leaving) return
        val remoteNoticeMsg = remoteEndReason?.let {
            MeetingDisconnectNoticeFormatter.fromDisconnectReason(it)?.message
        }
        stopSystemNetworkHints()
        speechTranscriptCoordinator.stopSpeechLocked()
        resetMeetingAssistantLocked()

        stopLocalRecordingLocked()
        remoteControlController.stop(null)
        val leaveEpoch = generation
        diagnosticEvent(leaveEpoch, MeetingDiagnosticEvent.LeaveRequested, MeetingDiagnosticStage.Leaving)
        if (st.connectionState == RoomConnectionBannerState.Connecting) {
            diagnosticEvent(leaveEpoch, MeetingDiagnosticEvent.ConnectTerminal, MeetingDiagnosticStage.ConnectingRoom,
                MeetingDiagnosticOutcome.Cancelled)
        }
        recordStartupTerminal(leaveEpoch, MeetingDiagnosticStage.Leaving, MeetingDiagnosticOutcome.Cancelled)
        finishReconnectDiagnostic(leaveEpoch, MeetingDiagnosticOutcome.Cancelled)
        nativeRoomGeneration = 0L
        startupAudioOpRev = 0L
        startupVideoOpRev = 0L
        startupAudioResolved = true
        startupVideoResolved = true
        bannerIsStartupMediaDegraded = false
        clearPendingStartupPermissionsLocked()
        ++micRevision
        ++camRevision
        val leaveTransition = lifecycle.onCancelOrLeave(leaveEpoch)
        logLifecycle(leaveEpoch, "leave_requested", leaveTransition.snapshot)
        mutableUiState.update {
            it.copy(
                startupPhase = StartupPhase.Idle,
                startupCommitted = false,
                operationalReady = false,
                connectionState = RoomConnectionBannerState.Leaving,
                bannerMessage = remoteNoticeMsg ?: it.bannerMessage,
                participants = emptyList(),
                spotlightParticipantId = null,
                activeScreenShareTrackKey = null,
                canRecoverE2eeKey = false,
                micEnabled = false,
                micBusy = false,
                camEnabled = false,
                camBusy = false
            )
        }
        stopLocalMediaCapturers()
        videoRenderRouter.bindEpoch(null)
        videoRenderRouter.setPresentationReporter(null)
        speakingRefreshTask?.cancel(false)
        speakingRefreshTask = null
        tickerTask?.cancel(false)
        tickerTask = null
        if (remoteEndReason != null) {
            mutableSessionEnded.tryEmit(endedId to remoteEndReason)
        }

        val completeLeave: (MeetingDiagnosticOutcome) -> Unit = { outcome ->
            if (generation == leaveEpoch) {
                diagnosticEvent(leaveEpoch, MeetingDiagnosticEvent.SessionStopped, MeetingDiagnosticStage.Leaving, outcome,
                    when (outcome) {
                        MeetingDiagnosticOutcome.Timeout -> MeetingDiagnosticError.OperationTimeout
                        MeetingDiagnosticOutcome.Failure -> MeetingDiagnosticError.Disconnected
                        else -> null
                    })
                val terminal = lifecycle.completeTeardown(leaveEpoch).snapshot
                logLifecycle(leaveEpoch, "leave_complete", terminal)
                cleanupCurrentSession(keepRuntime = true)
                mutableUiState.value = MeetingRoomUiState(
                    bannerMessage = remoteNoticeMsg,
                    assistant = meetingAssistant.currentUiSnapshot()
                )
            }
        }
        val submitStatus = runCatchingLogged(E2E_LOG_TAG, "disconnect_room_async") {
            api.disconnectAsync(activeRoom) { status, _ ->
                post { completeLeave(if (status == 0) MeetingDiagnosticOutcome.Success else MeetingDiagnosticOutcome.Failure) }
            }
        }.getOrDefault(-1)

        if (submitStatus != 0) {
            completeLeave(MeetingDiagnosticOutcome.Failure)
        } else {
            leaveTimeoutTask = owner.schedule({
                post {
                    if (generation == leaveEpoch && roomHandle != 0L) {
                        completeLeave(MeetingDiagnosticOutcome.Timeout)
                    }
                }
            }, 6, TimeUnit.SECONDS)
        }
    }

    fun setMicrophone(enabled: Boolean) = post {
        setMicrophoneLocked(enabled = enabled, expectedEpoch = generation, fromStartup = false, fromSystemResume = false)
    }

    private fun setMicrophoneLocked(
        enabled: Boolean,
        expectedEpoch: Long,
        fromStartup: Boolean,
        fromSystemResume: Boolean = false
    ) {
        val st = mutableUiState.value
        if (expectedEpoch != generation || startupRollbackInFlight) return
        if (roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected) return
        if (!enabled) speechTranscriptCoordinator.incrementSpeechMicEpoch()
        if (!enabled && !fromStartup && !fromSystemResume) {
            mediaIntent.setUserMicDesired(expectedEpoch, false)
            if (st.pausedMicForInterruption) {
                mutableUiState.update { it.copy(pausedMicForInterruption = false) }
            }
        }
        if (st.micBusy) {
            if (!fromStartup && !fromSystemResume) {
                if (!enabled || permissionChecker(Manifest.permission.RECORD_AUDIO)) {
                    mediaIntent.setUserMicDesired(expectedEpoch, enabled)
                    pendingMicDesiredAfterBusy = enabled
                }
            }
            if (fromStartup && !startupAudioResolved) {
                reportTrackStartupResultLocked(
                    expectedEpoch,
                    LifecycleTrackKind.Audio,
                    if (st.micEnabled) TrackStartupState.Ready else TrackStartupState.Failed,
                    if (st.micEnabled) null else AppStrings.get(S.media_mic_busy_cannot_start)
                )
            }
            return
        }
        if (enabled && st.micEnabled && audioPublished && micTrackSid.isNotEmpty()) {
            val activeSid = runCatchingLogged(E2E_LOG_TAG, "verify_mic_sid") {
                api.resolveLocalTrackSid(roomHandle, micTrackSid)?.trim()
            }.getOrNull()
            if (activeSid.isNullOrEmpty()) {
                audioPublished = false
                micTrackSid = ""
            }
        }
        if (st.micEnabled == enabled && (!enabled || audioPublished)) {
            pendingMicDesiredAfterBusy = null
            if (fromStartup && !startupAudioResolved) {
                reportTrackStartupResultLocked(
                    expectedEpoch,
                    LifecycleTrackKind.Audio,
                    if (st.micEnabled) TrackStartupState.Ready else TrackStartupState.Failed,
                    if (st.micEnabled) null else AppStrings.get(S.media_mic_busy_cannot_start)
                )
            }
            return
        }
        if (enabled && MediaOperationCapabilities.microphone(permissionChecker(Manifest.permission.RECORD_AUDIO)) ==
            MediaOperationCapability.NeedsMicrophonePermission) {
            if (!fromSystemResume) {
                mediaIntent.onPermissionDenied(expectedEpoch, isVideo = false)
            }
            if (fromStartup) {
                reportTrackStartupResultLocked(
                    expectedEpoch,
                    LifecycleTrackKind.Audio,
                    TrackStartupState.PermissionDenied,
                    AppStrings.get(S.media_mic_permission_not_granted)
                )
            } else {
                bannerIsStartupMediaDegraded = true
                mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_mic_permission_required_banner)) }
            }
            return
        }

        val epoch = expectedEpoch
        if (enabled && !fromSystemResume) {
            val intentTr = mediaIntent.setUserMicDesired(epoch, true)
            if (intentTr.accepted && !intentTr.snapshot.micEffective) {
                return
            }
        }
        if (enabled) {
            if (audioInterruptedBySystem) {
                audioInterruptedBySystem = false
                runCatchingLogged(E2E_LOG_TAG, "acquire_audio_focus") {
                    audioFocusAcquirer { event -> forEpoch(epoch) { handleAudioFocusEventLocked(epoch, event) } }
                }
                applyPreferredAudioRoute()
            }
            mutableUiState.update {
                it.copy(
                    audioInterrupted = false,
                    audioInterruptionLabel = null,
                    pausedMicForInterruption = false
                )
            }
        }

        val rev = ++micRevision
        if (fromStartup) {
            startupAudioOpRev = rev
            startupAudioResolved = false
        }
        bannerIsStartupMediaDegraded = false
        mutableUiState.update { it.copy(micBusy = true, bannerMessage = null) }

        if (!enabled) {
            stopMicCaptureOnly()
        }

        if (audioPublished) {
            val attemptedRoom = roomHandle
            val attemptedSid = micTrackSid
            val res = try {
                api.setLocalAudioMuted(roomHandle, audioSource, !enabled) { status, detail ->
                    forEpoch(epoch) {
                        if (isLocalTrackNotFound(status, detail)) {
                            if (roomHandle == attemptedRoom && micTrackSid == attemptedSid) {
                                audioPublished = false
                                micTrackSid = ""
                            }
                            if (rev != micRevision) return@forEpoch
                            if (enabled && roomHandle != 0L && !startupRollbackInFlight &&
                                mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
                            ) {
                                publishMicrophoneTrackLocked(epoch, rev, fromStartup)
                            } else {
                                finishMicUpdate(on = false, error = null)
                            }
                            return@forEpoch
                        }
                        if (rev != micRevision) return@forEpoch
                        if (status == 0 && enabled) {
                            startMicCaptureLocked(epoch, rev, fromStartup && rev == startupAudioOpRev && !startupAudioResolved)
                        } else if (status == 0) {
                            finishMicUpdate(on = false, error = null)
                        } else {
                            val err = detail ?: AppStrings.get(S.media_mic_toggle_failed, status)
                            finishMicUpdate(on = false, error = err)
                            if (fromStartup && rev == startupAudioOpRev && !startupAudioResolved) {
                                reportTrackStartupResultLocked(
                                    epoch,
                                    LifecycleTrackKind.Audio,
                                    TrackStartupState.Failed,
                                    err,
                                    fatalEncryptionError = isFatalEncryptionError(status, detail)
                                )
                            }
                        }
                    }
                }
            } catch (t: Throwable) {
                if (isLocalTrackNotFoundError(t)) {
                    MediaEffectsController.COHAVORA_STATUS_NOT_FOUND
                } else {
                    throw t
                }
            }
            if (res != 0) {
                if (isLocalTrackNotFound(res)) {
                    audioPublished = false
                    micTrackSid = ""
                    if (enabled) {
                        publishMicrophoneTrackLocked(epoch, rev, fromStartup)
                    } else {
                        finishMicUpdate(on = false, error = null)
                    }
                    return
                }
                val err = AppStrings.get(S.media_mic_toggle_failed, res)
                finishMicUpdate(on = false, error = err)
                if (fromStartup && rev == startupAudioOpRev && !startupAudioResolved) {
                    reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Failed, err)
                }
            }
        } else if (enabled) {
            publishMicrophoneTrackLocked(epoch, rev, fromStartup)
        } else {
            finishMicUpdate(on = false, error = null)
        }
    }

    private fun publishMicrophoneTrackLocked(
        epoch: Long,
        rev: Long,
        fromStartup: Boolean
    ) {
        if (audioSource == 0L) {
            audioSource = api.createAudioSource(runtimeHandle, MicrophoneCapturer.SAMPLE_RATE, 1, 80)
            if (api === NativeKernelRoomApi && audioSource != 0L) {
                mediaEffectsController.bindAudioSource(audioSource, applyCurrentMode = true)
            }
        }
        if (audioSource == 0L) {
            finishMicUpdate(on = false, error = AppStrings.get(S.media_mic_create_source_failed))
            if (fromStartup && rev == startupAudioOpRev && !startupAudioResolved) {
                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Failed, AppStrings.get(S.media_mic_create_source_failed))
            }
            return
        }
        api.muteAudioOnReconnect(audioSource)
        val capturedRoom = roomHandle
        val capturedSource = audioSource
        val res = api.publishAudio(
            roomHandle = capturedRoom,
            sourceHandle = capturedSource,
            kind = TRACK_SOURCE_MICROPHONE,
            name = "microphone",
            codec = "opus",
            bitrate = 0,
            dtx = true,
            red = false
        ) { status, sid, detail ->
            val delivery: () -> Unit = {
                val isSameSession = (generation == epoch && roomHandle == capturedRoom && roomHandle != 0L &&
                    mutableUiState.value.connectionState == RoomConnectionBannerState.Connected)
                val isStartupPending = fromStartup && rev == startupAudioOpRev && !startupAudioResolved
                if (status == 0 && !sid.isNullOrEmpty()) {
                    if (isSameSession) {
                        audioPublished = true
                        micTrackSid = sid
                        if (rev == micRevision) {
                            startMicCaptureLocked(epoch, rev, isStartupPending)
                        } else {
                            mutePublishedAudioQuietly()
                            finishMicUpdate(on = false, error = null)
                            if (isStartupPending) {
                                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Ready)
                            }
                        }
                    } else if (fromStartup) {
                        reportTrackStartupResultLocked(
                            expectedEpoch = epoch,
                            track = LifecycleTrackKind.Audio,
                            result = TrackStartupState.Ready,
                            liveRoomToCleanup = capturedRoom,
                            liveAudioSrcToCleanup = capturedSource,
                            liveTrackSidToCleanup = sid
                        )
                    }
                } else {
                    val err = detail ?: AppStrings.get(S.media_mic_publish_failed, status)
                    if (isSameSession && rev == micRevision) {
                        finishMicUpdate(on = false, error = err)
                    }
                    if (isStartupPending) {
                        reportTrackStartupResultLocked(
                            expectedEpoch = epoch,
                            track = LifecycleTrackKind.Audio,
                            result = TrackStartupState.Failed,
                            failureReason = err,
                            fatalEncryptionError = isFatalEncryptionError(status, detail)
                        )
                    }
                }
            }
            if (fromStartup) {
                post(delivery)
            } else {
                forEpoch(epoch, delivery)
            }
        }
        if (res != 0) {
            val err = AppStrings.get(S.media_mic_publish_failed, res)
            finishMicUpdate(on = false, error = err)
            if (fromStartup && rev == startupAudioOpRev && !startupAudioResolved) {
                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Failed, err)
            }
        }
    }

    fun setCamera(enabled: Boolean) = post {
        setCameraLocked(enabled = enabled, expectedEpoch = generation, fromStartup = false, fromSystemResume = false)
    }

    fun resolveStartupPermissions(
        sessionGeneration: Long,
        micGranted: Boolean,
        camGranted: Boolean
    ) = post {
        if (sessionGeneration != generation || startupRollbackInFlight) return@post
        val pendingMic = awaitingStartupMicPerm
        val pendingCam = awaitingStartupCamPerm
        if (!pendingMic && !pendingCam) return@post
        clearPendingStartupPermissionsLocked()
        if (roomHandle == 0L || mutableUiState.value.connectionState != RoomConnectionBannerState.Connected) {
            return@post
        }
        if (pendingMic && !startupAudioResolved) {
            val granted = micGranted && permissionChecker(Manifest.permission.RECORD_AUDIO)
            if (granted) {
                setMicrophoneLocked(enabled = true, expectedEpoch = sessionGeneration, fromStartup = true)
            } else {
                mediaIntent.onPermissionDenied(sessionGeneration, isVideo = false)
                reportTrackStartupResultLocked(
                    sessionGeneration,
                    LifecycleTrackKind.Audio,
                    TrackStartupState.PermissionDenied,
                    AppStrings.get(S.media_mic_permission_not_granted)
                )
            }
        }
        if (sessionGeneration == generation && roomHandle != 0L && !startupRollbackInFlight &&
            pendingCam && !startupVideoResolved
        ) {
            val granted = camGranted && permissionChecker(Manifest.permission.CAMERA)
            if (granted) {
                setCameraLocked(enabled = true, expectedEpoch = sessionGeneration, fromStartup = true)
            } else {
                mediaIntent.onPermissionDenied(sessionGeneration, isVideo = true)
                reportTrackStartupResultLocked(
                    sessionGeneration,
                    LifecycleTrackKind.Video,
                    TrackStartupState.PermissionDenied,
                    AppStrings.get(S.media_cam_permission_not_granted)
                )
            }
        }
    }

    private fun setCameraLocked(
        enabled: Boolean,
        expectedEpoch: Long,
        fromStartup: Boolean,
        fromSystemResume: Boolean = false
    ) {
        val st = mutableUiState.value
        if (expectedEpoch != generation || startupRollbackInFlight) return
        if (roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected) return
        if (!enabled && !fromStartup && !fromSystemResume) {
            mediaIntent.setUserCamDesired(expectedEpoch, false)
            if (st.pausedCamForBackground) {
                mutableUiState.update { it.copy(pausedCamForBackground = false) }
            }
            if (!st.camEnabled && camCapture != null) {
                stopCamCaptureOnly()
            }
        }
        if (st.camBusy) {
            if (!fromStartup && !fromSystemResume) {
                if (!enabled || permissionChecker(Manifest.permission.CAMERA)) {
                    mediaIntent.setUserCamDesired(expectedEpoch, enabled)
                    pendingCamDesiredAfterBusy = enabled
                }
            }
            if (fromStartup && !startupVideoResolved) {
                reportTrackStartupResultLocked(
                    expectedEpoch,
                    LifecycleTrackKind.Video,
                    if (st.camEnabled) TrackStartupState.Ready else TrackStartupState.Failed,
                    if (st.camEnabled) null else AppStrings.get(S.media_cam_busy_cannot_start)
                )
            }
            return
        }
        if (enabled && st.camEnabled && videoPublished && videoTrackSid.isNotEmpty()) {
            val activeSid = runCatchingLogged(E2E_LOG_TAG, "verify_video_sid") {
                api.resolveLocalTrackSid(roomHandle, videoTrackSid)?.trim()
            }.getOrNull()
            if (activeSid.isNullOrEmpty()) {
                videoPublished = false
                videoTrackSid = ""
            }
        }
        if (st.camEnabled == enabled && (!enabled || videoPublished)) {
            pendingCamDesiredAfterBusy = null
            if (fromStartup && !startupVideoResolved) {
                reportTrackStartupResultLocked(
                    expectedEpoch,
                    LifecycleTrackKind.Video,
                    if (st.camEnabled) TrackStartupState.Ready else TrackStartupState.Failed,
                    if (st.camEnabled) null else AppStrings.get(S.media_cam_busy_cannot_start)
                )
            }
            return
        }
        if (enabled && !permissionChecker(Manifest.permission.CAMERA)) {
            if (!fromSystemResume) {
                mediaIntent.onPermissionDenied(expectedEpoch, isVideo = true)
            }
            if (fromStartup) {
                reportTrackStartupResultLocked(
                    expectedEpoch,
                    LifecycleTrackKind.Video,
                    TrackStartupState.PermissionDenied,
                    AppStrings.get(S.media_cam_permission_not_granted)
                )
            } else {
                bannerIsStartupMediaDegraded = true
                mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_cam_permission_required_banner)) }
            }
            return
        }

        val epoch = expectedEpoch
        if (enabled && !fromSystemResume) {
            val intentTr = mediaIntent.setUserCamDesired(epoch, true)
            if (intentTr.accepted && !intentTr.snapshot.camEffective) {
                val bgPaused = (intentTr.snapshot.activeInterrupts and MediaInterruptReasons.APP_BACKGROUND) != 0
                val clearDegraded = bannerIsStartupMediaDegraded
                if (clearDegraded) {
                    bannerIsStartupMediaDegraded = false
                }
                mutableUiState.update {
                    it.copy(
                        pausedCamForBackground = bgPaused,
                        bannerMessage = if (clearDegraded) null else it.bannerMessage
                    )
                }
                return
            }
        }
        val rev = ++camRevision
        if (fromStartup) {
            startupVideoOpRev = rev
            startupVideoResolved = false
        }
        bannerIsStartupMediaDegraded = false
        mutableUiState.update { it.copy(camBusy = true, pausedCamForBackground = false, bannerMessage = null) }

        if (!enabled) {
            stopCamCaptureOnly()
        }

        if (videoPublished && (videoSource != 0L || videoTrackSid.isNotEmpty())) {
            val attemptedRoom = roomHandle
            val attemptedSid = videoTrackSid
            val muteCallback: (Int, String?) -> Unit = { status, detail ->
                forEpoch(epoch) {
                    if (isLocalTrackNotFound(status, detail)) {
                        if (roomHandle == attemptedRoom && videoTrackSid == attemptedSid) {
                            videoPublished = false
                            videoTrackSid = ""
                        }
                        if (rev != camRevision) return@forEpoch
                        if (enabled && roomHandle != 0L && !startupRollbackInFlight &&
                            mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
                        ) {
                            publishCameraTrackLocked(epoch, rev, fromStartup)
                        } else {
                            finishCamUpdate(on = false, error = null)
                        }
                        return@forEpoch
                    }
                    if (rev != camRevision) return@forEpoch
                    if (status == 0 && enabled) {
                        startCamCaptureLocked(epoch, rev, fromStartup && rev == startupVideoOpRev && !startupVideoResolved)
                    } else if (status == 0) {
                        finishCamUpdate(on = false, error = null)
                    } else {
                        val err = detail ?: AppStrings.get(S.media_cam_toggle_failed, status)
                        finishCamUpdate(on = false, error = err)
                        if (fromStartup && rev == startupVideoOpRev && !startupVideoResolved) {
                            reportTrackStartupResultLocked(
                                epoch,
                                LifecycleTrackKind.Video,
                                TrackStartupState.Failed,
                                err,
                                fatalEncryptionError = isFatalEncryptionError(status, detail)
                            )
                        }
                    }
                }
            }
            val res = try {
                if (videoSource != 0L) {
                    api.setLocalVideoMuted(roomHandle, videoSource, !enabled, muteCallback)
                } else {
                    api.setLocalTrackMuted(roomHandle, videoTrackSid, !enabled, muteCallback)
                }
            } catch (t: Throwable) {
                if (isLocalTrackNotFoundError(t)) {
                    MediaEffectsController.COHAVORA_STATUS_NOT_FOUND
                } else {
                    throw t
                }
            }
            if (res != 0) {
                if (isLocalTrackNotFound(res)) {
                    videoPublished = false
                    videoTrackSid = ""
                    if (enabled) {
                        publishCameraTrackLocked(epoch, rev, fromStartup)
                    } else {
                        finishCamUpdate(on = false, error = null)
                    }
                    return
                }
                val err = AppStrings.get(S.media_cam_toggle_failed, res)
                finishCamUpdate(on = false, error = err)
                if (fromStartup && rev == startupVideoOpRev && !startupVideoResolved) {
                    reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Failed, err)
                }
            }
        } else if (enabled) {
            publishCameraTrackLocked(epoch, rev, fromStartup)
        } else {
            finishCamUpdate(on = false, error = null)
        }
    }

    private fun publishCameraTrackLocked(
        epoch: Long,
        rev: Long,
        fromStartup: Boolean
    ) {
        if (videoSource == 0L) {
            videoSource = api.createVideoSource(runtimeHandle, activeCameraPreset.width, activeCameraPreset.height)
            if (api === NativeKernelRoomApi && videoSource != 0L) {
                mediaEffectsController.attachVideoSource(videoSource)
            }
        }
        if (videoSource == 0L) {
            finishCamUpdate(on = false, error = AppStrings.get(S.media_cam_create_source_failed))
            if (fromStartup && rev == startupVideoOpRev && !startupVideoResolved) {
                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Failed, AppStrings.get(S.media_cam_create_source_failed))
            }
            return
        }
        api.muteVideoOnReconnect(videoSource)
        val codecName = resolveVideoCodecName(activeCodecPref)
        val capturedRoom = roomHandle
        val capturedSource = videoSource
        val res = api.publishVideoEx(
            roomHandle = capturedRoom,
            sourceHandle = capturedSource,
            kind = TRACK_SOURCE_CAMERA,
            name = "camera",
            codec = codecName,
            simulcast = true,
            frameMetadataFlags = if (frameTraceEnablePacketTrailer && !mutableUiState.value.e2eeEnabled) 2 else 0
        ) { status, sid, detail ->
            val delivery: () -> Unit = {
                val isSameSession = (generation == epoch && roomHandle == capturedRoom && roomHandle != 0L &&
                    mutableUiState.value.connectionState == RoomConnectionBannerState.Connected)
                val isStartupPending = fromStartup && rev == startupVideoOpRev && !startupVideoResolved
                if (status == 0 && !sid.isNullOrEmpty()) {
                    if (isSameSession) {
                        videoPublished = true
                        videoTrackSid = sid
                        if (rev == camRevision) {
                            startCamCaptureLocked(epoch, rev, isStartupPending)
                        } else {
                            mutePublishedVideoQuietly()
                            finishCamUpdate(on = false, error = null)
                            if (isStartupPending) {
                                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Ready)
                            }
                        }
                    } else if (fromStartup) {
                        reportTrackStartupResultLocked(
                            expectedEpoch = epoch,
                            track = LifecycleTrackKind.Video,
                            result = TrackStartupState.Ready,
                            liveRoomToCleanup = capturedRoom,
                            liveVideoSrcToCleanup = capturedSource,
                            liveTrackSidToCleanup = sid
                        )
                    }
                } else {
                    val err = detail ?: AppStrings.get(S.media_cam_publish_failed, status)
                    if (isSameSession && rev == camRevision) {
                        finishCamUpdate(on = false, error = err)
                    }
                    if (isStartupPending) {
                        reportTrackStartupResultLocked(
                            expectedEpoch = epoch,
                            track = LifecycleTrackKind.Video,
                            result = TrackStartupState.Failed,
                            failureReason = err,
                            fatalEncryptionError = isFatalEncryptionError(status, detail)
                        )
                    }
                }
            }
            if (fromStartup) {
                post(delivery)
            } else {
                forEpoch(epoch, delivery)
            }
        }
        if (res != 0) {
            val err = AppStrings.get(S.media_cam_publish_failed, res)
            finishCamUpdate(on = false, error = err)
            if (fromStartup && rev == startupVideoOpRev && !startupVideoResolved) {
                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Failed, err)
            }
        }
    }

    fun switchCamera() = post {
        val nextFront = !mutableUiState.value.frontCamera
        mutableUiState.update { it.copy(frontCamera = nextFront) }
        camCapture?.switchCamera(nextFront)
    }

    fun toggleHandRaised() = post {
        val next = !mutableUiState.value.handRaised
        mutableUiState.update { it.copy(handRaised = next) }
        rebuildParticipants()
        val room = roomHandle
        if (room != 0L &&
            mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
        ) {
            val payload = JSONObject()
                .put("type", "hand")
                .put("raised", next)
                .toString()
                .toByteArray(Charsets.UTF_8)
            runCatchingLogged(E2E_LOG_TAG, "send_control_hand") {
                api.sendPacket(room, CONTROL_TOPIC, payload, true, null)
                if (api === NativeKernelRoomApi && localIdentity.isNotBlank()) {
                    ProtocolNative.moderationEncodeLocalHand(localIdentity, next, System.currentTimeMillis())
                        ?.let { api.sendPacket(room, MODERATION_TOPIC, it.toByteArray(Charsets.UTF_8), true, null) }
                }
            }
        }
    }

    fun sendSipDtmf(
        code: Int,
        digit: String,
        destinations: List<String> = emptyList(),
        onResult: ((Boolean, String?) -> Unit)? = null
    ) = post {
        val st = mutableUiState.value
        val room = roomHandle
        if (room == 0L || !st.operationalReady ||
            st.connectionState != RoomConnectionBannerState.Connected
        ) {
            onResult?.invoke(false, AppStrings.get(S.media_dtmf_not_ready))
            return@post
        }
        if (st.e2eeEnabled) {
            onResult?.invoke(false, AppStrings.get(S.media_dtmf_e2ee_unsupported))
            return@post
        }
        val destList = destinations.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        if (destList.isEmpty()) {
            onResult?.invoke(false, AppStrings.get(com.cohavora.core.model.S.model_dtmf_target_required))
            return@post
        }
        val status = runCatchingLogged(E2E_LOG_TAG, "publish_dtmf") {
            api.publishDtmf(room, code, digit, destList.toTypedArray())
        }.getOrDefault(-1)
        when (status) {
            0 -> onResult?.invoke(true, null)
            13 -> onResult?.invoke(false, AppStrings.get(S.media_dtmf_e2ee_unsupported))
            else -> onResult?.invoke(false, AppStrings.get(S.media_dtmf_send_failed, status))
        }
    }

    fun sendChatMessage(rawText: String, recipientIdentity: String = "") = post {
        sendChatMessageLocked(rawText, recipientIdentity)
    }

    private fun sendChatMessageLocked(rawText: String, recipientIdentity: String = "") {
        val text = rawText.trim()
        if (text.isEmpty()) return
        val st = mutableUiState.value
        val cleanRecipient = recipientIdentity.trim().takeUnless { it == localIdentity }.orEmpty()
        val isPrivate = cleanRecipient.isNotEmpty()
        val recipientName = if (isPrivate) {
            val rawName = lastSnapshotParticipants.firstOrNull { it.identity == cleanRecipient }?.name
            resolveParticipantName(rawName, cleanRecipient, cleanRecipient)
        } else {
            ""
        }
        val msgId = "android-${System.currentTimeMillis()}-${++msgSeq}"
        val seq = maxOf(lastChatSeq + 1L, System.currentTimeMillis() * 1000L)
        lastChatSeq = seq
        val outgoing = ChatMessageUi(
            id = msgId,
            senderName = effectiveLocalDisplayName(),
            timeLabel = formatTimeNow(),
            content = text,
            isMine = true,
            isPrivate = isPrivate,
            senderIdentity = localIdentity,
            displayOrder = nextChatDisplayOrderLocked(),
            recipientIdentity = cleanRecipient,
            recipientName = recipientName
        )
        mutableUiState.update { it.copy(chatMessages = appendSortedChatMessages(it.chatMessages, outgoing)) }
        speechTranscriptCoordinator.refreshCopilotSummaryLocked()

        if (roomHandle != 0L && st.connectionState == RoomConnectionBannerState.Connected) {
            val payload = attachmentCoordinator.buildChatTextJson(
                messageId = msgId,
                text = text,
                seq = seq,
                isPrivate = isPrivate,
                toIdentity = cleanRecipient
            ).toByteArray(Charsets.UTF_8)
            val dests = if (isPrivate) arrayOf(cleanRecipient) else null
            val status = runCatchingLogged(E2E_LOG_TAG, "send_chat_packet") {
                api.sendPacket(roomHandle, WINDOWS_CHAT_TOPIC, payload, true, dests)
            }.getOrDefault(-1)
            if (status != 0) {
                mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_send_failed, status)) }
            } else if (!isPrivate) {
                danmakuPollController.onLocalPublicChat(msgId, text)
            }
        }
    }

    fun sendChatAttachment(
        mediaType: String,
        fileName: String,
        payloadBytes: ByteArray,
        recipientIdentity: String = ""
    ) = post {
        val st = mutableUiState.value
        val normType = if (mediaType == "image") "image" else "file"
        val cleanName = fileName.trim().ifBlank { if (normType == "image") "image.png" else "attachment.bin" }
        if (!st.hasActiveMeeting) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_not_in_room)) }
            return@post
        }
        if (!st.chatAttachmentsSupported) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_unsupported)) }
            return@post
        }
        if (payloadBytes.isEmpty() || payloadBytes.size > ChatAttachmentNative.MAX_FILE_BYTES) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_size_limit)) }
            return@post
        }

        if (roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_not_connected)) }
            return@post
        }

        val epoch = generation
        val msgId = "android-att-${System.currentTimeMillis()}-${++msgSeq}"
        val seq = maxOf(lastChatSeq + 1L, System.currentTimeMillis() * 1000L)
        lastChatSeq = seq
        val kind = if (normType == "image") ChatMessageKind.Image else ChatMessageKind.File
        val summaryText = if (normType == "image") {
            AppStrings.get(S.media_chat_image_summary, cleanName)
        } else {
            AppStrings.get(S.media_chat_file_summary, cleanName)
        }

        val authorizedRecipients = if (recipientIdentity.isNotBlank()) listOf(recipientIdentity.trim()) else lastSnapshotParticipants
            .filter { !it.isLocal && it.identity.isNotBlank() }
            .map { it.identity }
        val enqueued = attachmentCoordinator.enqueueOutgoing(
            messageId = msgId,
            mediaType = normType,
            fileName = cleanName,
            payloadBytes = payloadBytes,
            seq = seq,
            recipientIdentity = recipientIdentity.trim(),
            authorizedRecipients = authorizedRecipients,
            nowMs = System.currentTimeMillis()
        )
        if (!enqueued.accepted) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_chat_att_prepare_failed, enqueued.errorCode)) }
            return@post
        }

        val targetCacheFileName = attachmentCoordinator.buildCacheFileName(msgId, cleanName)
        val meetingIdSnapshot = st.meetingId
        val cleanRecipient = recipientIdentity.trim().takeUnless { it == localIdentity }.orEmpty()
        val recipientName = if (cleanRecipient.isNotEmpty()) {
            val rawName = lastSnapshotParticipants.firstOrNull { it.identity == cleanRecipient }?.name
            resolveParticipantName(rawName, cleanRecipient, cleanRecipient)
        } else {
            ""
        }
        val outgoing = ChatMessageUi(
            id = msgId,
            senderName = effectiveLocalDisplayName(),
            timeLabel = formatTimeNow(),
            content = summaryText,
            isMine = true,
            kind = kind,
            transferStatus = ChatTransferStatus.Sending,
            progress = 0,
            fileName = cleanName,
            fileSizeBytes = payloadBytes.size.toLong(),
            fileHashHex = enqueued.fileHashHex,
            localFilePath = "",
            isPrivate = cleanRecipient.isNotEmpty(),
            senderIdentity = localIdentity,
            attachmentSequence = seq,
            displayOrder = nextChatDisplayOrderLocked(),
            recipientIdentity = cleanRecipient,
            recipientName = recipientName
        )
        mutableUiState.update { it.copy(chatMessages = appendSortedChatMessages(it.chatMessages, outgoing)) }
        enqueueAttachmentCacheWrite(
            epoch = epoch,
            meetingId = meetingIdSnapshot,
            targetFileName = targetCacheFileName,
            bytes = payloadBytes
        ) { savedPath ->
            if (savedPath.isNotEmpty()) {
                mutableUiState.update { cur ->
                    cur.copy(
                        chatMessages = cur.chatMessages.map { msg ->
                            if (msg.id == msgId) msg.copy(localFilePath = savedPath) else msg
                        }
                    )
                }
            }
        }

        val dests = recipientIdentity.trim().takeIf { it.isNotEmpty() }?.let { arrayOf(it) }
        runCatchingLogged(E2E_LOG_TAG, "send_chat_att_start") {
            api.sendPacket(
                roomHandle,
                WINDOWS_CHAT_TOPIC,
                enqueued.startPacketJson.toByteArray(Charsets.UTF_8),
                true,
                dests
            )
        }
        startAttachmentSendLoopIfNeededLocked(epoch)
    }

    fun cancelChatAttachment(messageOrTransferId: String) = post {
        val id = messageOrTransferId.trim()
        if (id.isEmpty()) return@post
        val outCancelled = attachmentCoordinator.cancelOutbound(id)
        val inCancelled = if (outCancelled == null) {
            attachmentCoordinator.cancelInbound(id, System.currentTimeMillis())
        } else null
        val pendingSaveCancelled = (outCancelled == null && inCancelled == null && pendingInboundDiskSaves.remove(id))
        if (outCancelled == null && inCancelled == null && !pendingSaveCancelled) return@post

        val targetId = outCancelled?.messageId?.takeIf { it.isNotEmpty() }
            ?: inCancelled?.uiTransferId?.takeIf { it.isNotEmpty() }
            ?: id
        mutableUiState.update { state ->
            state.copy(
                chatMessages = state.chatMessages.map { msg ->
                    if (msg.id == targetId) {
                        msg.copy(
                            transferStatus = ChatTransferStatus.Cancelled,
                            failureReason = AppStrings.get(S.media_chat_att_cancelled)
                        )
                    } else msg
                }
            )
        }
    }

    fun recallChatMessage(messageId: String) = post {
        val id = messageId.trim()
        if (id.isEmpty()) return@post
        val st = mutableUiState.value
        val target = st.chatMessages.firstOrNull { it.id == id && it.isMine } ?: return@post
        if (target.kind != ChatMessageKind.Text) {
            attachmentCoordinator.cancelOutbound(id)
        }
        mutableUiState.update { state ->
            state.copy(chatMessages = state.chatMessages.filterNot { it.id == id })
        }
        speechTranscriptCoordinator.refreshCopilotSummaryLocked()

        if (roomHandle != 0L && st.connectionState == RoomConnectionBannerState.Connected) {
            val wireMessageId = if (target.kind != ChatMessageKind.Text && target.attachmentSequence > 0L) {
                "attachment-seq/${target.attachmentSequence}"
            } else {
                target.id
            }
            val isPriv = target.isPrivate && target.recipientIdentity.isNotBlank()
            val toId = if (isPriv) target.recipientIdentity else ""
            val payload = attachmentCoordinator.buildChatRecallJson(wireMessageId, isPriv, toId)
                .toByteArray(Charsets.UTF_8)
            val dests = if (isPriv) arrayOf(toId) else null
            runCatchingLogged(E2E_LOG_TAG, "send_chat_recall") {
                api.sendPacket(roomHandle, WINDOWS_CHAT_TOPIC, payload, true, dests)
            }
        }
    }

    fun toggleLocalRecording() = post {
        if (localRecorder.isActive()) {
            stopLocalRecordingLocked()
        } else {
            startLocalRecordingLocked()
        }
    }

    fun startLocalRecording() = post {
        startLocalRecordingLocked()
    }

    fun stopLocalRecording() = post {
        stopLocalRecordingLocked()
    }

    private fun startLocalRecordingLocked() {
        val st = mutableUiState.value
        if (!st.hasActiveMeeting) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_rec_join_first)) }
            return
        }
        if (localRecorder.isActive()) return
        val dir = recordingsDirProvider()
        if (dir == null) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_rec_storage_unsupported)) }
            return
        }
        runCatchingLogged(E2E_LOG_TAG, "start_local_recording") {
            localRecorder.start(dir, st.meetingCode.ifBlank { st.meetingId })
        }.onSuccess { file ->
            DiagnosticEventRingBuffer.record("Recording", "INFO", "started")
            syncRemoteAudioPcmDemandLocked()
            mutableLiveTicker.update { it.copy(localRecordingSeconds = 0L) }
            mutableUiState.update {
                it.copy(
                    localRecordingActive = true,
                    localRecordingSummary = AppStrings.get(S.media_rec_recording_summary, file.name),
                    localRecordingFilePath = null,
                    bannerMessage = AppStrings.get(S.media_rec_started_banner)
                )
            }
        }.onFailure { ex ->
            DiagnosticEventRingBuffer.record("Recording", "ERR", "start failed: ${ex.javaClass.simpleName}")
            mutableLiveTicker.update { it.copy(localRecordingSeconds = 0L) }
            mutableUiState.update {
                it.copy(
                    localRecordingActive = false,
                    localRecordingFilePath = null,
                    bannerMessage = AppStrings.get(S.media_rec_start_failed, ex.message ?: ex.javaClass.simpleName)
                )
            }
        }
    }

    private fun stopLocalRecordingLocked() {
        val result = runCatchingLogged(E2E_LOG_TAG, "stop_local_recording") { localRecorder.stop() }.getOrNull()
        syncRemoteAudioPcmDemandLocked()
        if (result == null && !mutableUiState.value.localRecordingActive) return
        if (result == null || !result.completed) {
            val partial = result?.takeIf { it.bytesWritten > 0 && it.file.isFile }
            val message = if (partial != null) AppStrings.get(S.media_rec_partial, partial.file.name)
                else AppStrings.get(S.media_rec_write_failed)
            mutableLiveTicker.update { it.copy(localRecordingSeconds = 0L) }
            mutableUiState.update { it.copy(localRecordingActive = false, localRecordingSummary = message,
                localRecordingFilePath = partial?.file?.absolutePath, bannerMessage = message) }
        } else {
            val kb = maxOf(1L, (result.bytesWritten + 1023L) / 1024L)
            val summary = AppStrings.get(S.media_rec_saved_summary, result.file.name, kb)
            DiagnosticEventRingBuffer.record("Recording", "INFO", "stopped bytes=${result.bytesWritten}")
            mutableLiveTicker.update { it.copy(localRecordingSeconds = 0L) }
            mutableUiState.update {
                it.copy(
                    localRecordingActive = false,
                    localRecordingSummary = summary,
                    localRecordingFilePath = result.file.absolutePath,
                    bannerMessage = AppStrings.get(S.media_rec_saved_banner, result.file.name)
                )
            }
        }
    }

    internal fun flushLocalRecordingForTesting(): Int =
        localRecorder.flushPendingFrameForTesting()

    fun updateCopilotAutoMinutes(enabled: Boolean) = post {
        speechTranscriptCoordinator.updateCopilotAutoMinutesLocked(enabled)
    }

    fun setAssistantSessions(activeSessionId: String, sessions: List<CopilotSessionData>) =
        meetingAssistant.setSessions(activeSessionId, sessions)

    fun setAssistantSessionPersistenceListener(listener: ((String, List<CopilotSessionData>) -> Unit)?) =
        meetingAssistant.setPersistenceListener(listener)

    fun setAssistantChatMode(mode: AiChatMode) =
        meetingAssistant.setChatMode(mode)

    fun setAssistantE2eeAuthorized(authorized: Boolean) =
        meetingAssistant.setE2eeAuthorized(authorized)

    fun createAssistantSession(): String =
        meetingAssistant.createSession()

    fun switchAssistantSession(sessionId: String): Boolean =
        meetingAssistant.switchSession(sessionId)

    fun renameAssistantSession(sessionId: String, title: String): Boolean =
        meetingAssistant.renameSession(sessionId, title)

    fun deleteAssistantSession(sessionId: String): Boolean =
        meetingAssistant.deleteSession(sessionId)

    fun clearCurrentAssistantSession() =
        meetingAssistant.clearCurrentSession()

    fun exportCurrentAssistantSessionMarkdown(): String =
        meetingAssistant.exportCurrentSessionMarkdown()

    fun retryLastAssistantTurn(
        profile: AiAgentProfile? = null,
        endpoint: String? = null,
        model: String? = null,
        key: String? = null,
        allowActions: Boolean? = null,
        host: Boolean? = null,
        context: MeetingAssistantReadContext? = null,
        inMeeting: Boolean? = null,
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)? = null,
        accountCurrent: (() -> Boolean)? = null,
    ) = post {
        if (assistantExternalActionBusy) return@post
        val effProfile = resolveOptionalAssistantProfile(profile, endpoint, model)
        val asyncRead = wrapCheckUpdatesAsyncRead(onCheckUpdates)
        val currentFn = accountCurrent?.let { wrapAssistantCurrent(inMeeting, it) }
        meetingAssistant.retryLastTurn(
            profile = effProfile,
            apiKey = key,
            writes = allowActions,
            host = host,
            context = context,
            inMeeting = inMeeting,
            asyncRead = asyncRead,
            current = currentFn,
        )
    }

    fun regenerateAssistantMessage(
        messageId: String,
        profile: AiAgentProfile? = null,
        endpoint: String? = null,
        model: String? = null,
        key: String? = null,
        allowActions: Boolean? = null,
        host: Boolean? = null,
        context: MeetingAssistantReadContext? = null,
        inMeeting: Boolean? = null,
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)? = null,
        accountCurrent: (() -> Boolean)? = null,
    ) = post {
        if (assistantExternalActionBusy) return@post
        val effProfile = resolveOptionalAssistantProfile(profile, endpoint, model)
        val asyncRead = wrapCheckUpdatesAsyncRead(onCheckUpdates)
        val currentFn = accountCurrent?.let { wrapAssistantCurrent(inMeeting, it) }
        meetingAssistant.regenerateMessage(
            assistantMessageId = messageId,
            profile = effProfile,
            apiKey = key,
            writes = allowActions,
            host = host,
            context = context,
            inMeeting = inMeeting,
            asyncRead = asyncRead,
            current = currentFn,
        )
    }

    fun editAndResendAssistantMessage(
        messageId: String,
        newPrompt: String,
        contextChips: List<CopilotContextChipKind>? = null,
        profile: AiAgentProfile? = null,
        endpoint: String? = null,
        model: String? = null,
        key: String? = null,
        allowActions: Boolean? = null,
        host: Boolean? = null,
        context: MeetingAssistantReadContext? = null,
        inMeeting: Boolean? = null,
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)? = null,
        accountCurrent: (() -> Boolean)? = null,
    ) = post {
        if (assistantExternalActionBusy) return@post
        val effProfile = resolveOptionalAssistantProfile(profile, endpoint, model)
        val asyncRead = wrapCheckUpdatesAsyncRead(onCheckUpdates)
        val currentFn = accountCurrent?.let { wrapAssistantCurrent(inMeeting, it) }
        meetingAssistant.editAndResendMessage(
            userMessageId = messageId,
            newPrompt = newPrompt,
            contextChips = contextChips,
            profile = effProfile,
            apiKey = key,
            writes = allowActions,
            host = host,
            context = context,
            inMeeting = inMeeting,
            asyncRead = asyncRead,
            current = currentFn,
        )
    }

    private fun resolveEffectiveAssistantProfile(
        profile: AiAgentProfile?,
        endpoint: String,
        model: String,
    ): AiAgentProfile = profile?.copy(
        endpoint = profile.endpoint.ifBlank { endpoint },
        model = profile.model.ifBlank { model },
    ) ?: AiAgentProfile(
        id = AiAgentProfile.DEFAULT_PROFILE_ID,
        protocol = AiProtocolDialect.OpenAiChatSse,
        endpoint = endpoint,
        model = model,
    )

    private fun resolveOptionalAssistantProfile(
        profile: AiAgentProfile?,
        endpoint: String?,
        model: String?,
    ): AiAgentProfile? {
        if (profile != null) {
            return profile.copy(
                endpoint = profile.endpoint.ifBlank { endpoint.orEmpty() },
                model = profile.model.ifBlank { model.orEmpty() },
            )
        }
        if (endpoint != null && model != null) {
            return AiAgentProfile(
                id = AiAgentProfile.DEFAULT_PROFILE_ID,
                protocol = AiProtocolDialect.OpenAiChatSse,
                endpoint = endpoint,
                model = model,
            )
        }
        return null
    }

    private fun wrapCheckUpdatesAsyncRead(
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)?,
    ): ((MeetingAssistantTools.Invocation, (JSONObject) -> Unit) -> (() -> Unit)?)? =
        onCheckUpdates?.let { checkFn ->
            { invocation, finish ->
                if (invocation.tool == MeetingAssistantTools.Tool.CheckForUpdates) {
                    checkFn { snap -> finish(MeetingAssistantTools.formatAppUpdateStatus(snap, includeOk = true)) }
                } else null
            }
        }

    private fun wrapAssistantCurrent(
        inMeeting: Boolean?,
        accountCurrent: () -> Boolean,
    ): () -> MeetingRoomUiState? {
        val roomEpoch = generation
        val sessEpoch = assistantEpoch
        val expectedInMeeting = inMeeting ?: mutableUiState.value.hasActiveMeeting
        val targetMeetingId = mutableUiState.value.meetingId
        return {
            val current = mutableUiState.value
            if (expectedInMeeting) {
                current.takeIf {
                    generation == roomEpoch &&
                        assistantEpoch == sessEpoch &&
                        it.meetingId == targetMeetingId &&
                        allowsSpeech(it) &&
                        accountCurrent()
                }?.let { st ->
                    val ticker = mutableLiveTicker.value
                    st.copy(
                        elapsedSeconds = ticker.elapsedSeconds,
                        localRecordingSeconds = ticker.localRecordingSeconds,
                        qosMetrics = ticker.qosMetrics,
                        rendererMetrics = videoRenderRouter.metrics.value,
                    )
                }
            } else {
                current.takeIf {
                    generation == roomEpoch &&
                        assistantEpoch == sessEpoch &&
                        !it.hasActiveMeeting &&
                        it.connectionState == RoomConnectionBannerState.Idle &&
                        accountCurrent()
                }
            }
        }
    }

    fun sendMeetingAssistantFollowup(
        meetingId: String,
        endpoint: String,
        model: String,
        key: String,
        followup: com.cohavora.core.model.CopilotFollowupUi,
        allowActions: Boolean,
        host: Boolean,
        context: MeetingAssistantReadContext,
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)? = null,
        profile: AiAgentProfile? = null,
        chatMode: AiChatMode = meetingAssistant.currentChatMode(),
        accountCurrent: () -> Boolean,
    ) = post {
        if (assistantExternalActionBusy) return@post
        val curState = mutableUiState.value
        val allowed = meetingAssistant.validateAndConsumeFollowupClick(
            followup = followup,
            inMeeting = true,
            writes = allowActions,
            host = host,
            accountDirAllowed = context.accountDirectoryAllowed,
            encryptedMeeting = curState.e2eeEnabled,
        )
        if (!allowed) return@post
        askMeetingAssistant(
            meetingId = meetingId,
            endpoint = endpoint,
            model = model,
            key = key,
            prompt = followup.prompt,
            allowActions = allowActions,
            host = host,
            context = context,
            onCheckUpdates = onCheckUpdates,
            profile = profile,
            images = emptyList(),
            contextChips = emptyList(),
            chatMode = chatMode,
            accountCurrent = accountCurrent,
        )
    }

    fun sendLobbyAssistantFollowup(
        endpoint: String,
        model: String,
        key: String,
        followup: com.cohavora.core.model.CopilotFollowupUi,
        allowActions: Boolean,
        context: MeetingAssistantReadContext,
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)? = null,
        profile: AiAgentProfile? = null,
        chatMode: AiChatMode = meetingAssistant.currentChatMode(),
        accountCurrent: () -> Boolean,
    ) = post {
        if (assistantExternalActionBusy) return@post
        val allowed = meetingAssistant.validateAndConsumeFollowupClick(
            followup = followup,
            inMeeting = false,
            writes = allowActions,
            host = false,
            accountDirAllowed = context.accountDirectoryAllowed,
            encryptedMeeting = false,
        )
        if (!allowed) return@post
        askLobbyAssistant(
            endpoint = endpoint,
            model = model,
            key = key,
            prompt = followup.prompt,
            allowActions = allowActions,
            context = context,
            onCheckUpdates = onCheckUpdates,
            profile = profile,
            images = emptyList(),
            contextChips = emptyList(),
            chatMode = chatMode,
            accountCurrent = accountCurrent,
        )
    }

    fun askMeetingAssistant(
        meetingId: String,
        endpoint: String,
        model: String,
        key: String,
        prompt: String,
        allowActions: Boolean,
        host: Boolean,
        context: MeetingAssistantReadContext,
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)? = null,
        profile: AiAgentProfile? = null,
        images: List<CopilotImageAttachment> = emptyList(),
        contextChips: List<CopilotContextChipKind> = emptyList(),
        chatMode: AiChatMode = meetingAssistant.currentChatMode(),
        accountCurrent: () -> Boolean,
    ) = post {
        if (assistantExternalActionBusy) return@post
        val roomEpoch = generation
        val sessEpoch = assistantEpoch
        val effectiveProfile = resolveEffectiveAssistantProfile(profile, endpoint, model)
        val asyncRead = wrapCheckUpdatesAsyncRead(onCheckUpdates)
        meetingAssistant.sendMessage(
            profile = effectiveProfile,
            apiKey = key,
            prompt = prompt,
            writes = allowActions,
            host = host,
            context = context,
            inMeeting = true,
            images = images,
            contextChips = contextChips,
            chatMode = chatMode,
            asyncRead = asyncRead,
        ) {
            val current = mutableUiState.value
            current.takeIf {
                generation == roomEpoch &&
                    assistantEpoch == sessEpoch &&
                    it.meetingId == meetingId &&
                    allowsSpeech(it) &&
                    accountCurrent()
            }?.let { st ->
                val ticker = mutableLiveTicker.value
                st.copy(
                    elapsedSeconds = ticker.elapsedSeconds,
                    localRecordingSeconds = ticker.localRecordingSeconds,
                    qosMetrics = ticker.qosMetrics,
                    rendererMetrics = videoRenderRouter.metrics.value
                )
            }
        }
    }

    fun askLobbyAssistant(
        endpoint: String,
        model: String,
        key: String,
        prompt: String,
        allowActions: Boolean,
        context: MeetingAssistantReadContext,
        onCheckUpdates: (((AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)?)? = null,
        profile: AiAgentProfile? = null,
        images: List<CopilotImageAttachment> = emptyList(),
        contextChips: List<CopilotContextChipKind> = emptyList(),
        chatMode: AiChatMode = meetingAssistant.currentChatMode(),
        accountCurrent: () -> Boolean,
    ) = post {
        if (assistantExternalActionBusy) return@post
        val currentState = mutableUiState.value
        if (currentState.hasActiveMeeting ||
            currentState.connectionState != RoomConnectionBannerState.Idle
        ) {
            return@post
        }
        val roomEpoch = generation
        val sessEpoch = assistantEpoch
        val effectiveProfile = resolveEffectiveAssistantProfile(profile, endpoint, model)
        val asyncRead = wrapCheckUpdatesAsyncRead(onCheckUpdates)
        meetingAssistant.sendMessage(
            profile = effectiveProfile,
            apiKey = key,
            prompt = prompt,
            writes = allowActions,
            host = false,
            context = context,
            inMeeting = false,
            images = images,
            contextChips = contextChips,
            chatMode = chatMode,
            asyncRead = asyncRead,
        ) {
            val current = mutableUiState.value
            current.takeIf {
                generation == roomEpoch &&
                    assistantEpoch == sessEpoch &&
                    !it.hasActiveMeeting &&
                    it.connectionState == RoomConnectionBannerState.Idle &&
                    accountCurrent()
            }
        }
    }

    fun cancelMeetingAssistant() = post {
        ++assistantEpoch
        assistantExternalActionBusy = false
        ++assistantExternalActionSeq
        meetingAssistant.cancelActiveTurn()
    }

    fun setVoiceInputPcmTap(listener: ((ShortArray, Int, Int) -> Unit)?) {
        localVoiceInputTap?.set(listener)
    }

    fun resetAssistantSession() = post { resetMeetingAssistantLocked() }

    private fun resetMeetingAssistantLocked() {
        ++assistantEpoch
        assistantExternalActionBusy = false
        ++assistantExternalActionSeq
        meetingAssistant.reset()
    }

    fun resolveMeetingAssistantAction(
        id: Long,
        approved: Boolean,
        host: Boolean,
        onExternalAction: (command: MeetingAssistantCommand, epoch: Long, complete: (Boolean, String) -> Unit) -> Unit,
    ) = post {
        val current = mutableUiState.value
        if (!allowsSpeech(current)) {
            resetMeetingAssistantLocked()
            return@post
        }
        val action = meetingAssistant.take(id, approved, expectedInMeeting = true) ?: return@post
        if (current.e2eeEnabled && !meetingAssistant.isE2eeContextAuthorized() &&
            !action.tool.isAvailableIn(inMeeting = true, allowInMeetingTools = false)
        ) {
            meetingAssistant.completeAction(id, false, AppStrings.get(S.media_assistant_exec_not_allowed))
            return@post
        }
        val roomEpoch = generation
        val epoch = assistantEpoch
        fun dispatchExternal(command: MeetingAssistantCommand) {
            val seq = ++assistantExternalActionSeq
            assistantExternalActionBusy = true
            meetingAssistant.projectBusy()
            onExternalAction(command, epoch) { ok, message ->
                post {
                    if (assistantExternalActionSeq != seq) return@post
                    assistantExternalActionBusy = false
                    val isTransition = (command.toolId == MeetingAssistantTools.Tool.Leave.id && ok)
                    if (!isTransition &&
                        (assistantEpoch != epoch || generation != roomEpoch || !allowsSpeech(mutableUiState.value))
                    ) {
                        meetingAssistant.reset()
                        return@post
                    }
                    val finalMsg = message.ifBlank { AppStrings.get(if (ok) S.media_assistant_exec_ok else S.media_assistant_exec_failed) }
                    meetingAssistant.completeAction(id, ok, finalMsg, isMeetingTransition = isTransition)
                }
            }
        }
        when (action.tool) {
            MeetingAssistantTools.Tool.Mic -> {
                val ok = !current.micBusy && run {
                    setMicrophoneLocked(!action.value, generation, fromStartup = false)
                    true
                }
                finishLocalAssistantAction(id, ok)
            }
            MeetingAssistantTools.Tool.Camera -> {
                val ok = !current.camBusy && run {
                    setCameraLocked(action.value, generation, fromStartup = false)
                    true
                }
                finishLocalAssistantAction(id, ok)
            }
            MeetingAssistantTools.Tool.Send -> {
                sendChatMessageLocked(action.text)
                finishLocalAssistantAction(id, true)
            }
            MeetingAssistantTools.Tool.Collaboration -> {
                if (action.shareQuality != null) {
                    setScreenShareQualityLocked(action.shareQuality)
                    finishLocalAssistantAction(id, true)
                } else if (action.value) {
                    dispatchExternal(MeetingAssistantCommand("activate_whiteboard"))
                } else {
                    stopScreenShareLocked()
                    rebuildParticipants()
                    finishLocalAssistantAction(id, true)
                }
            }
            MeetingAssistantTools.Tool.Leave -> {
                if (action.value && !host) finishLocalAssistantAction(id, false)
                else dispatchExternal(MeetingAssistantCommand(action.tool.id, action.args))
            }
            MeetingAssistantTools.Tool.Moderation -> {
                if (!host) {
                    finishLocalAssistantAction(id, false)
                    return@post
                }
                val modAction = action.args.optString("action")
                when (modAction) {
                    "whiteboard_access" -> {
                        val ok = whiteboardCoordinator.applyModerationAccess(
                            hasLocked = action.args.has("whiteboard_locked"),
                            locked = action.args.optBoolean("whiteboard_locked"),
                            hasWritersOpen = action.args.has("whiteboard_writers_open"),
                            writersOpen = action.args.optBoolean("whiteboard_writers_open"),
                        )
                        finishLocalAssistantAction(id, ok)
                    }
                    "mute_all" -> {
                        val remoteIds = current.participants
                            .filter { !it.isLocal && !it.identity.startsWith("lk-agent-") && it.identity.isNotBlank() }
                            .map { it.identity }
                        if (remoteIds.isEmpty()) {
                            meetingAssistant.completeAction(id, false, AppStrings.get(S.media_assistant_no_other_participants))
                        } else {
                            val muted = action.args.optBoolean("muted", true)
                            val ok = sendHostStreamModerationLocked(remoteIds, cameraOn = null, microphoneOn = !muted)
                            finishLocalAssistantAction(id, ok)
                        }
                    }
                    "set_participant_mic", "set_participant_camera" -> {
                        val targetId = action.args.optString("target_user_id").trim()
                        val target = current.participants.firstOrNull { it.identity == targetId && !it.isLocal }
                        if (target == null) {
                            finishLocalAssistantAction(id, false)
                        } else {
                            val enabled = action.args.optBoolean("enabled")
                            val ok = if (modAction == "set_participant_mic") {
                                sendHostStreamModerationLocked(listOf(targetId), cameraOn = null, microphoneOn = enabled)
                            } else {
                                sendHostStreamModerationLocked(listOf(targetId), cameraOn = enabled, microphoneOn = null)
                            }
                            finishLocalAssistantAction(id, ok)
                        }
                    }
                    "transfer_host", "kick_participant" -> {
                        val targetId = action.args.optString("target_user_id").trim()
                        val target = current.participants.firstOrNull { it.identity == targetId && !it.isLocal }
                        if (target == null) finishLocalAssistantAction(id, false)
                        else dispatchExternal(MeetingAssistantCommand(action.tool.id, action.args))
                    }
                    else -> finishLocalAssistantAction(id, false)
                }
            }
            MeetingAssistantTools.Tool.UpdatePreferences,
            MeetingAssistantTools.Tool.ControlAppUpdate,
            MeetingAssistantTools.Tool.ScheduleMeeting,
            MeetingAssistantTools.Tool.UpdateScheduledMeeting,
            MeetingAssistantTools.Tool.CancelScheduledMeeting,
            MeetingAssistantTools.Tool.ManageContactGroup,
            MeetingAssistantTools.Tool.UpdateContactRelation,
            MeetingAssistantTools.Tool.ManageContactRequest,
            MeetingAssistantTools.Tool.UpdateMyProfile,
            MeetingAssistantTools.Tool.CallContact -> dispatchExternal(MeetingAssistantCommand(action.tool.id, action.args))
            else -> finishLocalAssistantAction(id, false)
        }
    }

    fun resolveLobbyAssistantAction(
        id: Long,
        approved: Boolean,
        onExternalAction: (command: MeetingAssistantCommand, epoch: Long, complete: (Boolean, String) -> Unit) -> Unit,
    ) = post {
        val current = mutableUiState.value
        if (current.hasActiveMeeting ||
            current.connectionState != RoomConnectionBannerState.Idle
        ) {
            resetMeetingAssistantLocked()
            return@post
        }
        val action = meetingAssistant.take(id, approved, expectedInMeeting = false) ?: return@post
        val roomEpoch = generation
        val epoch = assistantEpoch
        when (action.tool) {
            MeetingAssistantTools.Tool.UpdatePreferences,
            MeetingAssistantTools.Tool.ControlAppUpdate,
            MeetingAssistantTools.Tool.JoinOrStartMeeting,
            MeetingAssistantTools.Tool.ScheduleMeeting,
            MeetingAssistantTools.Tool.UpdateScheduledMeeting,
            MeetingAssistantTools.Tool.CancelScheduledMeeting,
            MeetingAssistantTools.Tool.ManageContactGroup,
            MeetingAssistantTools.Tool.UpdateContactRelation,
            MeetingAssistantTools.Tool.ManageContactRequest,
            MeetingAssistantTools.Tool.UpdateMyProfile,
            MeetingAssistantTools.Tool.CallContact -> {
                val seq = ++assistantExternalActionSeq
                assistantExternalActionBusy = true
                meetingAssistant.projectBusy()
                onExternalAction(MeetingAssistantCommand(action.tool.id, action.args), epoch) { ok, message ->
                    post {
                        if (assistantExternalActionSeq != seq) return@post
                        assistantExternalActionBusy = false
                        val isTransition = (action.tool == MeetingAssistantTools.Tool.JoinOrStartMeeting && ok)
                        if (!isTransition && (assistantEpoch != epoch || generation != roomEpoch)) {
                            return@post
                        }
                        val finalMsg = message.ifBlank { AppStrings.get(if (ok) S.media_assistant_exec_ok else S.media_assistant_exec_failed) }
                        meetingAssistant.completeAction(id, ok, finalMsg, isMeetingTransition = isTransition)
                    }
                }
            }
            else -> finishLocalAssistantAction(id, false)
        }
    }

    private fun finishLocalAssistantAction(actionId: Long, executed: Boolean) {
        meetingAssistant.completeAction(
            actionId,
            executed,
            if (executed) AppStrings.get(S.media_assistant_exec_submitted) else AppStrings.get(S.media_assistant_exec_not_allowed),
        )
    }

    private fun isLocalStrictHostLocked(): Boolean {
        val localId = localIdentity.ifBlank {
            lastSnapshotParticipants.firstOrNull { it.isLocal }?.identity.orEmpty()
        }.trim()
        if (localId.isEmpty()) return false
        val hostId = whiteboardCoordinator.trustedWhiteboardAuthority.trim()
        return hostId.isNotEmpty() && hostId == localId
    }

    private fun isLocalHostOrCohostLocked(): Boolean {
        val localId = localIdentity.ifBlank {
            lastSnapshotParticipants.firstOrNull { it.isLocal }?.identity.orEmpty()
        }.trim()
        if (localId.isEmpty()) return false
        val hostId = whiteboardCoordinator.trustedWhiteboardAuthority.trim()
        return (hostId.isNotEmpty() && hostId == localId) || localId in localCohostIdentities
    }

    private fun canLocalModerateTargetLocked(targetIdentity: String): Boolean {
        val localId = localIdentity.ifBlank {
            lastSnapshotParticipants.firstOrNull { it.isLocal }?.identity.orEmpty()
        }.trim()
        val cleanTarget = targetIdentity.trim()
        if (localId.isEmpty() || cleanTarget.isEmpty() || cleanTarget == localId || cleanTarget.startsWith("lk-agent-")) {
            return false
        }
        return MeetingModerationCodec.authorizeAction(
            originIsServer = false,
            senderIdentity = localId,
            claimedOperatorId = localId,
            targetIdentity = cleanTarget,
            effectiveHostId = whiteboardCoordinator.trustedWhiteboardAuthority.trim(),
            coHostIds = localCohostIdentities,
            actionKind = ProtocolNative.MOD_ACTION_STREAM_OPERATE,
        )
    }

    private fun syncLocalHostStateLocked() {
        val isHost = isLocalHostOrCohostLocked()
        mutableUiState.update { state ->
            if (state.localIsHost == isHost) state else state.copy(localIsHost = isHost)
        }
    }

    private fun sendModerationJsonLocked(
        command: String,
        targetIdentity: String = "",
        valueBool: Boolean = true,
    ): Boolean {
        val room = roomHandle
        val st = mutableUiState.value
        if (closed.get() || room == 0L || st.connectionState != RoomConnectionBannerState.Connected) {
            return false
        }
        val payload = JSONObject()
            .put("command", command)
            .put("senderIdentity", localIdentity)
            .put("targetIdentity", targetIdentity)
            .put("valueBool", valueBool)
            .put("timestampMs", System.currentTimeMillis())
            .toString()
            .toByteArray(Charsets.UTF_8)
        return runCatchingLogged(E2E_LOG_TAG, "send_moderation_json") {
            api.sendPacket(room, MODERATION_TOPIC, payload, true, null) == 0
        }.getOrDefault(false)
    }

    fun setAllParticipantsMuted(muteAll: Boolean) = post {
        val st = mutableUiState.value
        if (closed.get() || roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected ||
            !isLocalHostOrCohostLocked()
        ) {
            return@post
        }
        val remoteIds = st.participants
            .filter {
                !it.isLocal &&
                    it.participantKind != ParticipantKind.Agent &&
                    !it.identity.startsWith("lk-agent-") &&
                    it.identity.isNotBlank() &&
                    canLocalModerateTargetLocked(it.identity)
            }
            .map { it.identity }
        if (remoteIds.isNotEmpty()) {
            sendHostStreamModerationLocked(remoteIds, cameraOn = null, microphoneOn = !muteAll)
        }
        sendModerationJsonLocked(if (muteAll) "mute_all" else "unmute_all", "", muteAll)
        mutableUiState.update { it.copy(allMutedByHost = muteAll) }
    }

    fun muteParticipant(targetIdentity: String) = post {
        val cleanTarget = targetIdentity.trim()
        val st = mutableUiState.value
        if (cleanTarget.isEmpty() || cleanTarget == localIdentity ||
            closed.get() || roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected ||
            !canLocalModerateTargetLocked(cleanTarget)
        ) {
            return@post
        }
        sendHostStreamModerationLocked(listOf(cleanTarget), cameraOn = null, microphoneOn = false)
        sendModerationJsonLocked("mute_participant", cleanTarget, true)
    }

    fun spotlightParticipant(targetIdentity: String?) = post {
        val st = mutableUiState.value
        if (closed.get() || roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected ||
            !isLocalHostOrCohostLocked()
        ) {
            return@post
        }
        val cleanTarget = targetIdentity?.trim().orEmpty()
        val nextSpotlight = cleanTarget.takeIf { it.isNotEmpty() }
        mutableUiState.update { it.copy(spotlightParticipantId = nextSpotlight) }
        sendModerationJsonLocked("spotlight", cleanTarget, nextSpotlight != null)
    }

    fun sendRemoveParticipantModeration(targetIdentity: String) = post {
        val cleanTarget = targetIdentity.trim()
        if (cleanTarget.isEmpty() || cleanTarget == localIdentity || !canLocalModerateTargetLocked(cleanTarget)) return@post
        sendModerationJsonLocked("remove_participant", cleanTarget, true)
    }

    private fun sendHostStreamModerationLocked(
        targetUserIds: List<String>,
        cameraOn: Boolean?,
        microphoneOn: Boolean?,
    ): Boolean {
        val room = roomHandle
        val st = mutableUiState.value
        if (closed.get() || room == 0L || st.connectionState != RoomConnectionBannerState.Connected) {
            return false
        }
        val payload = runCatchingLogged(E2E_LOG_TAG, "encode_stream_moderation") {
            MeetingModerationCodec.encodeStreamOperate(localIdentity, targetUserIds, cameraOn, microphoneOn)
        }.getOrNull() ?: return false
        return runCatchingLogged(E2E_LOG_TAG, "send_stream_moderation") {
            api.sendPacket(room, "", payload, true, null) == 0
        }.getOrDefault(false)
    }

    fun currentAssistantEpochForTesting(): Long = assistantEpoch

    fun isCurrentAssistantSession(epoch: Long, inMeeting: Boolean = true): Boolean {
        val st = mutableUiState.value
        if (assistantEpoch != epoch) return false
        return if (inMeeting) {
            st.connectionState == RoomConnectionBannerState.Connected
        } else {
            !st.hasActiveMeeting && st.connectionState == RoomConnectionBannerState.Idle
        }
    }

    fun snapshotMediaDevices(settings: AppSettingsState): AssistantMediaDevicesSnapshot {
        val room = mutableUiState.value
        val fallbackRoute = if (room.hasActiveMeeting && room.activeAudioDeviceLabel.isNotBlank()) {
            room.activeAudioDeviceLabel
        } else {
            settings.audioRoute.label
        }
        val ctx = appContextForScreen ?: return AssistantMediaDevicesSnapshot(activeAudioRoute = fallbackRoute)
        val preferFront = if (room.hasActiveMeeting) room.frontCamera else settings.preferFrontCamera

        val cameras = ArrayList<AssistantMediaDeviceInfo>()
        var selectedCameraId = ""
        runCatchingLogged(E2E_LOG_TAG, "enumerate_cameras") {
            val cm = ctx.getSystemService(Context.CAMERA_SERVICE) as? CameraManager ?: return@runCatchingLogged
            val preferredFacing = if (preferFront) CameraCharacteristics.LENS_FACING_FRONT else CameraCharacteristics.LENS_FACING_BACK
            val parsed = cm.cameraIdList.orEmpty().map { id ->
                val facing = runCatchingLogged(E2E_LOG_TAG, "read_camera_facing") {
                    cm.getCameraCharacteristics(id).get(CameraCharacteristics.LENS_FACING)
                }.getOrNull()
                val (kind, label) = when (facing) {
                    CameraCharacteristics.LENS_FACING_FRONT -> "front" to AppStrings.get(S.media_device_cam_front, id)
                    CameraCharacteristics.LENS_FACING_BACK -> "back" to AppStrings.get(S.media_device_cam_back, id)
                    CameraCharacteristics.LENS_FACING_EXTERNAL -> "external" to AppStrings.get(S.media_device_cam_external, id)
                    else -> "unknown" to AppStrings.get(S.media_device_cam_generic, id)
                }
                Triple(id, label, kind to facing)
            }
            selectedCameraId = parsed.firstOrNull { it.third.second == preferredFacing }?.first
                ?: parsed.firstOrNull()?.first.orEmpty()
            parsed.forEach { (id, label, kindPair) ->
                cameras.add(AssistantMediaDeviceInfo(id = id, name = label, isDefault = id == selectedCameraId, kind = kindPair.first))
            }
        }

        val microphones = ArrayList<AssistantMediaDeviceInfo>()
        val speakers = ArrayList<AssistantMediaDeviceInfo>()
        var selectedMicId = ""
        var selectedSpeakerId = ""
        var activeRouteLabel = fallbackRoute
        runCatchingLogged(E2E_LOG_TAG, "enumerate_audio_devices") {
            val am = ctx.getSystemService(Context.AUDIO_SERVICE) as? AudioManager ?: return@runCatchingLogged
            val commDevice = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                runCatchingLogged(E2E_LOG_TAG, "read_comm_device") { am.communicationDevice }.getOrNull()
            } else null
            if (!room.hasActiveMeeting && commDevice != null) {
                activeRouteLabel = "${settings.audioRoute.label} (${audioDeviceDisplayLabel(commDevice)})"
            }

            val rawInputs = am.getDevices(AudioManager.GET_DEVICES_INPUTS).orEmpty().toList()
            val inputs = rawInputs.filter { isUsefulAudioInputType(it.type) }.ifEmpty { rawInputs }
            selectedMicId = pickSelectedAudioInputId(inputs, settings.audioRoute, commDevice)
            inputs.forEach { dev ->
                val id = dev.id.toString()
                microphones.add(
                    AssistantMediaDeviceInfo(
                        id = id,
                        name = audioDeviceDisplayLabel(dev),
                        isDefault = id == selectedMicId,
                        kind = audioDeviceKindName(dev.type),
                    )
                )
            }

            val rawOutputs = am.getDevices(AudioManager.GET_DEVICES_OUTPUTS).orEmpty().toList()
            val outputs = rawOutputs.filter { isUsefulAudioOutputType(it.type) }.ifEmpty { rawOutputs }
            selectedSpeakerId = pickSelectedAudioOutputId(outputs, settings.audioRoute, commDevice)
            outputs.forEach { dev ->
                val id = dev.id.toString()
                speakers.add(
                    AssistantMediaDeviceInfo(
                        id = id,
                        name = audioDeviceDisplayLabel(dev),
                        isDefault = id == selectedSpeakerId,
                        kind = audioDeviceKindName(dev.type),
                    )
                )
            }
        }

        return AssistantMediaDevicesSnapshot(
            cameras = cameras,
            microphones = microphones,
            speakers = speakers,
            selectedCameraDeviceId = selectedCameraId,
            selectedMicrophoneDeviceId = selectedMicId,
            selectedSpeakerDeviceId = selectedSpeakerId,
            activeAudioRoute = activeRouteLabel,
        )
    }

    private fun isUsefulAudioInputType(type: Int): Boolean {
        if (type == AudioDeviceInfo.TYPE_BUILTIN_MIC ||
            type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
            type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO ||
            type == AudioDeviceInfo.TYPE_USB_DEVICE
        ) return true
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && type == AudioDeviceInfo.TYPE_USB_HEADSET) return true
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && type == AudioDeviceInfo.TYPE_BLE_HEADSET
    }

    private fun isUsefulAudioOutputType(type: Int): Boolean {
        if (type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER ||
            type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE ||
            type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
            type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ||
            type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO ||
            type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP ||
            type == AudioDeviceInfo.TYPE_USB_DEVICE
        ) return true
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && type == AudioDeviceInfo.TYPE_USB_HEADSET) return true
        return Build.VERSION.SDK_INT >= Build.VERSION_CODES.S &&
            (type == AudioDeviceInfo.TYPE_BLE_HEADSET || type == AudioDeviceInfo.TYPE_BLE_SPEAKER)
    }

    private fun audioDeviceKindName(type: Int): String = when {
        type == AudioDeviceInfo.TYPE_BUILTIN_MIC -> "builtin_mic"
        type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> "speaker"
        type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE -> "earpiece"
        type == AudioDeviceInfo.TYPE_WIRED_HEADSET -> "wired_headset"
        type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> "wired_headphones"
        type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO -> "bluetooth_sco"
        type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP -> "bluetooth_a2dp"
        type == AudioDeviceInfo.TYPE_USB_DEVICE -> "usb_audio"
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && type == AudioDeviceInfo.TYPE_USB_HEADSET -> "usb_headset"
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && type == AudioDeviceInfo.TYPE_BLE_HEADSET -> "ble_headset"
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && type == AudioDeviceInfo.TYPE_BLE_SPEAKER -> "ble_speaker"
        else -> "audio_$type"
    }

    private fun audioDeviceDisplayLabel(device: AudioDeviceInfo): String {
        val base = when {
            device.type == AudioDeviceInfo.TYPE_BUILTIN_MIC -> AppStrings.get(S.media_device_builtin_mic)
            device.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER -> AppStrings.get(S.media_audio_route_speaker)
            device.type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE -> AppStrings.get(S.media_audio_route_earpiece)
            device.type == AudioDeviceInfo.TYPE_WIRED_HEADSET -> AppStrings.get(S.media_device_wired_headset)
            device.type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES -> AppStrings.get(S.media_device_wired_headphones)
            device.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO -> AppStrings.get(S.media_device_bt_sco)
            device.type == AudioDeviceInfo.TYPE_BLUETOOTH_A2DP -> AppStrings.get(S.media_device_bt_a2dp)
            device.type == AudioDeviceInfo.TYPE_USB_DEVICE -> AppStrings.get(S.media_device_usb_audio)
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && device.type == AudioDeviceInfo.TYPE_USB_HEADSET -> AppStrings.get(S.media_device_usb_headset)
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && device.type == AudioDeviceInfo.TYPE_BLE_HEADSET -> AppStrings.get(S.media_device_ble_headset)
            Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && device.type == AudioDeviceInfo.TYPE_BLE_SPEAKER -> AppStrings.get(S.media_device_ble_speaker)
            else -> AppStrings.get(S.media_device_audio_unknown, device.type)
        }
        val prod = runCatchingLogged(E2E_LOG_TAG, "read_audio_product_name") { device.productName?.toString()?.trim().orEmpty() }.getOrDefault("")
        return if (prod.isNotEmpty() && !prod.equals(Build.MODEL, ignoreCase = true) && !base.contains(prod)) {
            "$base · $prod"
        } else {
            base
        }
    }

    private fun pickSelectedAudioInputId(
        inputs: List<AudioDeviceInfo>,
        route: AudioRoute,
        commDevice: AudioDeviceInfo?,
    ): String {
        if (inputs.isEmpty()) return ""
        val preferBluetooth = route == AudioRoute.BluetoothSco ||
            (commDevice != null && (commDevice.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO ||
                (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && commDevice.type == AudioDeviceInfo.TYPE_BLE_HEADSET)))
        if (preferBluetooth) {
            inputs.firstOrNull {
                it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO ||
                    (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && it.type == AudioDeviceInfo.TYPE_BLE_HEADSET)
            }?.let { return it.id.toString() }
        }
        inputs.firstOrNull {
            it.type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
                (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && it.type == AudioDeviceInfo.TYPE_USB_HEADSET)
        }?.let { return it.id.toString() }
        return (inputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_MIC } ?: inputs.first()).id.toString()
    }

    private fun pickSelectedAudioOutputId(
        outputs: List<AudioDeviceInfo>,
        route: AudioRoute,
        commDevice: AudioDeviceInfo?,
    ): String {
        if (outputs.isEmpty()) return ""
        if (route == AudioRoute.SystemDefault && commDevice != null) {
            outputs.firstOrNull { it.id == commDevice.id }?.let { return it.id.toString() }
        }
        val preferred = when (route) {
            AudioRoute.Speaker -> outputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER }
            AudioRoute.Earpiece -> outputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_EARPIECE }
            AudioRoute.BluetoothSco -> outputs.firstOrNull {
                it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO ||
                    (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S && it.type == AudioDeviceInfo.TYPE_BLE_HEADSET)
            }
            AudioRoute.SystemDefault -> outputs.firstOrNull {
                it.type == AudioDeviceInfo.TYPE_WIRED_HEADSET ||
                    it.type == AudioDeviceInfo.TYPE_WIRED_HEADPHONES ||
                    it.type == AudioDeviceInfo.TYPE_BLUETOOTH_SCO ||
                    (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O && it.type == AudioDeviceInfo.TYPE_USB_HEADSET)
            } ?: outputs.firstOrNull { it.type == AudioDeviceInfo.TYPE_BUILTIN_SPEAKER }
        }
        return (preferred ?: outputs.first()).id.toString()
    }

    fun startDeviceCaptions() = post {
        speechTranscriptCoordinator.startSpeechLocked(false, false, null, null)
    }

    fun startRoomCaptionAgent(
        forceTakeover: Boolean,
        translation: RoomAgentTranslationConfig? = null,
        tokenRequest: (String, Boolean, String, (ApiResult<LiveKitAuthCredentials>, Boolean) -> Unit) -> Unit,
    ) = post {
        speechTranscriptCoordinator.startSpeechLocked(true, forceTakeover, translation, tokenRequest)
    }

    fun stopMeetingSpeech() = post {
        speechTranscriptCoordinator.stopSpeechLocked()
    }

    fun setTranslationIncludeLocalMic(include: Boolean) {
        speechTranscriptCoordinator.setTranslationIncludeLocalMic(include)
    }

    private fun allowsSpeech(state: MeetingRoomUiState): Boolean =
        remoteControlForeground && state.meetingId.isNotBlank() &&
            state.connectionState == RoomConnectionBannerState.Connected && roomHandle != 0L

    private fun startNativeCaptionAgentRoomLocked(
        epoch: Long,
        revision: Long,
        credentials: LiveKitAuthCredentials,
        insecure: Boolean,
        translation: RoomAgentTranslationConfig?,
        onDisconnected: () -> Unit,
        onConnected: () -> Unit,
    ): Long? {
        try {
            val agent = CohavoraKernelBridge.nativeCreateRoom(runtimeHandle, object : CohavoraKernelBridge.RoomListener {
                override fun onConnectionStateChanged(state: Int) = Unit
                override fun onConnected() = Unit
                override fun onReconnected() = Unit
                override fun onDisconnected(reasonCode: Int, safeDetail: String?) = disconnected()
                override fun onReconnecting() = disconnected()
                override fun onError(status: Int, safeDetail: String?) = disconnected()
                private fun disconnected() = forEpoch(epoch) { onDisconnected() }
            })
            check(agent != 0L && KernelV1.prepareCaptionAgent(agent) == 0)
            check(KernelV1.connectAsync(agent, credentials.url, credentials.token, 8000, false, insecure, false) { status, _ ->
                forEpoch(epoch) {
                    if (!speechTranscriptCoordinator.isActiveCaptionAgentRoom(agent)) return@forEpoch
                    val current = mutableUiState.value
                    if (status != 0 || !allowsSpeech(current) || current.e2eeEnabled) {
                        speechTranscriptCoordinator.stopSpeechLocked(
                            MeetingSpeechMode.Failed,
                            AppStrings.get(S.media_speech_agent_connect_failed),
                        )
                    } else {
                        onConnected()
                    }
                }
            } == 0)
            return agent
        } catch (_: Exception) {
            speechTranscriptCoordinator.stopSpeechLocked(
                MeetingSpeechMode.Failed,
                AppStrings.get(S.media_speech_agent_start_failed),
            )
            return null
        } catch (_: LinkageError) {
            speechTranscriptCoordinator.stopSpeechLocked(
                MeetingSpeechMode.Failed,
                AppStrings.get(S.media_speech_agent_unsupported),
            )
            return null
        }
    }

    @JvmOverloads
    fun generateAiMeetingMinutes(
        meetingId: String,
        endpoint: String,
        model: String,
        key: String,
        protocol: AiProtocolDialect = AiProtocolDialect.OpenAiChatSse,
        customHeaders: Map<String, String> = emptyMap(),
        connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
        idleTimeoutMs: Int = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
    ) = post {
        speechTranscriptCoordinator.generateAiMeetingMinutesLocked(
            meetingId = meetingId,
            endpoint = endpoint,
            model = model,
            key = key,
            protocol = protocol,
            customHeaders = customHeaders,
            connectTimeoutMs = connectTimeoutMs,
            idleTimeoutMs = idleTimeoutMs,
        )
    }

    fun cancelAiMeetingMinutes() = post {
        speechTranscriptCoordinator.cancelAiMeetingMinutesLocked()
    }

    fun exportMeetingMinutesFile(fallbackSummary: CopilotSummaryUi? = null): File? =
        speechTranscriptCoordinator.exportMeetingMinutesFile(fallbackSummary)

    fun exportMeetingMinutes(fallbackSummary: CopilotSummaryUi? = null): String =
        speechTranscriptCoordinator.exportMeetingMinutes(fallbackSummary)

    private fun speakerDisplayNameForIdentity(identity: String): String {
        val cleanId = identity.trim()
        if (cleanId.isEmpty()) return AppStrings.get(S.media_participant_fallback)
        val uiMatch = mutableUiState.value.participants.firstOrNull { it.identity == cleanId }?.displayName
        if (!uiMatch.isNullOrBlank()) return uiMatch
        val snapMatch = lastSnapshotParticipants.firstOrNull { it.identity == cleanId }?.name
        return resolveParticipantName(snapMatch, cleanId, cleanId)
    }

    fun requestRemoteControl() = post {
        val st = mutableUiState.value
        if (roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_rc_not_connected)) }
            return@post
        }
        val trackKey = st.activeScreenShareTrackKey
        val splitIdx = trackKey?.lastIndexOf(':') ?: -1
        if (trackKey == null || splitIdx <= 0 || splitIdx >= trackKey.lastIndex) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_rc_no_remote_share)) }
            return@post
        }
        val peerId = trackKey.substring(0, splitIdx)
        val trackSid = trackKey.substring(splitIdx + 1)
        val peerName = st.participants.firstOrNull { it.identity == peerId }?.displayName ?: peerId
        DiagnosticEventRingBuffer.record("RemoteCtrl", "INFO", "request participantRef=${CohavoraLog.ref(peerId)} trackRef=${CohavoraLog.ref(trackSid)}")
        remoteControlController.requestControl(peerId, peerName, trackSid)
    }

    fun stopRemoteControl() = post {
        remoteControlController.stop(AppStrings.get(S.media_rc_stopped))
    }

    fun sendRemoteControlTap(nx: Float, ny: Float) = post {
        remoteControlController.sendClick(nx, ny, button = 1)
    }

    fun sendRemoteControlRightClick(nx: Float, ny: Float) = post {
        remoteControlController.sendClick(nx, ny, button = 2)
    }

    fun sendRemoteControlScroll(nx: Float, ny: Float, delta: Int) = post {
        remoteControlController.sendScroll(nx, ny, delta)
    }

    internal fun tickRemoteControlForTesting() = post {
        remoteControlController.tick()
    }

    private fun sendRemoteControlPacketLocked(peerIdentity: String, payload: ByteArray): Boolean {
        val room = roomHandle
        val st = mutableUiState.value
        if (closed.get() || room == 0L || st.connectionState != RoomConnectionBannerState.Connected) {
            return false
        }
        return runCatchingLogged(E2E_LOG_TAG, "send_remote_control_packet") {
            api.sendPacket(
                roomHandle = room,
                topic = RemoteControlProtocol.TOPIC,
                payload = payload,
                reliable = true,
                destinations = arrayOf(peerIdentity)
            ) == 0
        }.getOrDefault(false)
    }

    private fun onRemoteControlStateChangedLocked(rcState: RemoteControlUiState) {
        mutableUiState.update { cur ->
            cur.copy(
                remoteControl = rcState,
                bannerMessage = rcState.statusNotice ?: cur.bannerMessage
            )
        }
        syncRemoteControlTickerLocked(active = rcState.isActive, epoch = generation)
    }

    private fun syncRemoteControlTickerLocked(active: Boolean, epoch: Long) {
        if (active && !closed.get()) {
            if (remoteControlTickTask == null) {
                remoteControlTickTask = owner.scheduleWithFixedDelay({
                    forEpoch(epoch) {
                        remoteControlController.tick()
                    }
                }, 250L, 250L, TimeUnit.MILLISECONDS)
            }
        } else {
            remoteControlTickTask?.cancel(false)
            remoteControlTickTask = null
        }
    }

    fun setSpeakerMuted(muted: Boolean) = post {
        val st = mutableUiState.value
        if (desiredSpeakerMuted == muted && st.speakerMuted == muted) return@post
        desiredSpeakerMuted = muted
        val room = roomHandle
        if (room == 0L || st.connectionState == RoomConnectionBannerState.Idle || st.connectionState == RoomConnectionBannerState.Leaving) {
            mutableUiState.update { it.copy(speakerMuted = muted) }
            return@post
        }
        val status = runCatchingLogged(E2E_LOG_TAG, "set_audio_output_muted") { api.setAudioOutputMuted(room, muted) }.getOrDefault(-1)
        if (status != 0) {
            CohavoraLog.warn(E2E_LOG_TAG, "Audio", "setAudioOutputMuted($muted) failed status=$status")
        }
        mutableUiState.update {
            it.copy(
                speakerMuted = muted,
                bannerMessage = if (status == 0) it.bannerMessage else AppStrings.get(S.media_speaker_mute_failed, status)
            )
        }
    }

    private fun formatAudioRouteLabel(route: AudioRoute, rawLabel: String): String {
        val clean = rawLabel.trim()
        if (route == AudioRoute.SystemDefault) {
            val sysLabel = AudioRoute.SystemDefault.label
            return when {
                clean.isEmpty() || clean == sysLabel -> sysLabel
                clean == AppStrings.get(S.media_audio_confirming) -> clean
                clean.startsWith(sysLabel) -> clean
                else -> AppStrings.get(S.media_audio_route_with_device, sysLabel, clean)
            }
        }
        return clean.ifEmpty { route.label }
    }

    fun refreshLocaleLabels() = post {
        videoRenderRouter.refreshLocaleLabels()
        if (mutableUiState.value.hasActiveMeeting) {
            rebuildParticipants()
        }
        mutableUiState.update { st ->
            val refreshedTitle = if (st.hasActiveMeeting && !hasCustomMeetingTitle) {
                AppStrings.get(S.media_meeting_default_title)
            } else {
                st.meetingTitle
            }
            val refreshedAudioLabel = if (st.hasActiveMeeting) {
                if (st.connectionState == RoomConnectionBannerState.Connected) {
                    val rawLabel = runCatchingLogged(E2E_LOG_TAG, "audio_route_label") { audioRouteLabelProvider(st.audioRoute) }.getOrDefault(st.audioRoute.label)
                    formatAudioRouteLabel(preferredAudioRoute, rawLabel)
                } else {
                    AppStrings.get(S.media_audio_confirming)
                }
            } else {
                st.activeAudioDeviceLabel
            }
            st.copy(
                meetingTitle = refreshedTitle,
                activeAudioDeviceLabel = refreshedAudioLabel,
                rendererMetrics = videoRenderRouter.metrics.value
            )
        }
        whiteboardCoordinator.refreshLocaleLabel()
    }

    fun applyAudioRoute(route: AudioRoute) = post {
        preferredAudioRoute = route
        if (roomHandle == 0L || audioInterruptedBySystem ||
            mutableUiState.value.connectionState != RoomConnectionBannerState.Connected) return@post
        applyPreferredAudioRoute()
    }

    private fun applyPreferredAudioRoute() {
        runCatchingLogged(E2E_LOG_TAG, "apply_audio_route") { audioRouteApplier(preferredAudioRoute) }.onSuccess { actual ->
            val rawLabel = actual?.let {
                runCatchingLogged(E2E_LOG_TAG, "audio_route_label_applied") { audioRouteLabelProvider(it) }.getOrDefault(it.label)
            } ?: AppStrings.get(S.media_audio_confirming)
            val formattedLabel = formatAudioRouteLabel(preferredAudioRoute, rawLabel)
            mutableUiState.update {
                it.copy(
                    audioRoute = if (preferredAudioRoute == AudioRoute.SystemDefault) AudioRoute.SystemDefault else (actual ?: it.audioRoute),
                    activeAudioDeviceLabel = formattedLabel
                )
            }
        }.onFailure { showBanner(AppStrings.get(S.media_audio_route_switch_failed)) }
    }

    fun startScreenShare(
        projection: MediaProjection,
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
        onStartupResult: (Boolean) -> Unit = {}
    ) = post {
        startScreenShareLocked(projection, shareSystemAudio, qualityMode, onStartupResult)
    }

    internal fun startScreenShareForTesting(
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
        onStartupResult: (Boolean) -> Unit = {}
    ) = post {
        startScreenShareLocked(null, shareSystemAudio, qualityMode, onStartupResult)
    }

    private fun startScreenShareLocked(
        projection: MediaProjection?,
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
        onStartupResult: (Boolean) -> Unit = {}
    ) {
        val mgr = screenShareManager ?: run {
            runCatchingLogged(E2E_LOG_TAG, "stop_projection_no_mgr") { projection?.stop() }
            onStartupResult(false)
            return
        }
        val dm = appContextForScreen?.resources?.displayMetrics
        val bounds = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            runCatchingLogged(E2E_LOG_TAG, "read_window_metrics") { appContextForScreen?.getSystemService(WindowManager::class.java)?.maximumWindowMetrics?.bounds }
                .getOrNull()
        } else {
            null
        }
        val screenW = bounds?.width()?.takeIf { it > 0 } ?: dm?.widthPixels ?: 1080
        val screenH = bounds?.height()?.takeIf { it > 0 } ?: dm?.heightPixels ?: 1920
        val dpi = dm?.densityDpi ?: 320
        val (encW, encH) = ScreenShareManager.computeAlignedCaptureSize(screenW, screenH, qualityMode)

        stopScreenShareLocked()
        pendingShareStartup = onStartupResult
        pendingShareProjection = projection

        val st = mutableUiState.value
        val epoch = generation
        val shareRevision = screenShareRevision
        pendingShareDiagnostic = epoch to shareRevision
        diagnosticEvent(epoch, MeetingDiagnosticEvent.ShareStarted, MeetingDiagnosticStage.StartingMedia,
            revision = shareRevision)
        val audioRev = ++screenAudioRevision
        val connectedRoom = roomHandle != 0L && st.connectionState == RoomConnectionBannerState.Connected
        if (!connectedRoom || !st.operationalReady || runtimeHandle == 0L) {
            finishShareDiagnostic(MeetingDiagnosticStage.StartingMedia,
                MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.InvalidState)
            stopScreenShareLocked()
            val msg = if (connectedRoom && !st.operationalReady) {
                AppStrings.get(S.media_share_wait_local_media)
            } else {
                AppStrings.get(S.media_share_video_publish_failed)
            }
            mutableUiState.update { it.copy(bannerMessage = msg) }
            return
        }
        val sysAudioSupported = systemAudioSupportedProvider()
        val hasAudioPerm = permissionChecker(Manifest.permission.RECORD_AUDIO)
        val effectiveShareAudio = when {
            !shareSystemAudio -> false
            !sysAudioSupported -> false
            connectedRoom && !hasAudioPerm -> {
                mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_mic_perm_video_only)) }
                false
            }
            else -> true
        }

        fun startCapture() {
            pendingShareProjection = null
            val started = runCatchingLogged(E2E_LOG_TAG, "start_screen_capture") {
                mgr.updateStatusBarMask(shareStatusBarMaskEnabled, shareStatusBarHeightPx)
                mgr.startWithMediaProjection(
                    projection, screenW, screenH, dpi, screenVideoSource,
                    0L, false, qualityMode,
                    onFirstFrame = {
                        post {
                            if (generation != epoch || screenShareRevision != shareRevision || !mgr.state.value.active) return@post
                            val startup = pendingShareStartup ?: return@post
                            pendingShareStartup = null
                            pendingShareStartupTimeout?.cancel(false)
                            pendingShareStartupTimeout = null
                            finishShareDiagnostic(MeetingDiagnosticStage.StartingShareCapture, MeetingDiagnosticOutcome.Success)
                            if (epoch != 0L && mediaIntent.snapshot().sessionGeneration == epoch) {
                                mediaIntent.onShareStarted(epoch, qualityMode.ordinal)
                            }
                            if (connectedRoom && effectiveShareAudio) {
                                publishScreenAudioSourceLocked(epoch, shareRevision, audioRev)
                            }
                            rebuildParticipants()
                            CohavoraLog.i("CohavoraE2E", "ScreenShare", "first-frame ready")
                            startup(true)
                        }
                    },
                    onProjectionStopped = {
                        post {
                            if (generation != epoch || screenShareRevision != shareRevision) return@post
                            stopScreenShareLocked()
                            rebuildParticipants()
                            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_stopped_by_system)) }
                        }
                    }
                )
                mgr.state.value.let { it.starting || it.active }
            }.getOrDefault(false)
            if (!started) {
                val reason = mgr.state.value.statusMessage ?: AppStrings.get(S.media_share_capture_start_failed)
                runCatchingLogged(E2E_LOG_TAG, "stop_projection_start_failed") { projection?.stop() }
                finishShareDiagnostic(MeetingDiagnosticStage.StartingShareCapture,
                    MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.CaptureStartFailed)
                stopScreenShareLocked()
                mutableUiState.update { it.copy(bannerMessage = reason) }
                return
            }
            pendingShareStartupTimeout = owner.schedule({
                if (generation == epoch && screenShareRevision == shareRevision) {
                    finishShareDiagnostic(MeetingDiagnosticStage.StartingShareCapture,
                        MeetingDiagnosticOutcome.Timeout, MeetingDiagnosticError.FirstFrameTimeout)
                    stopScreenShareLocked()
                    mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_first_frame_timeout)) }
                }
            }, screenShareStartupTimeoutMillis, TimeUnit.MILLISECONDS)
        }

        fun failVideo() {
            finishShareDiagnostic(MeetingDiagnosticStage.StartingMedia,
                MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.MediaPublishFailed)
            stopScreenShareLocked()
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_video_publish_failed)) }
        }
        if (!connectedRoom || runtimeHandle == 0L) {
            failVideo()
            return
        }
        val shareCodec = resolveVideoCodecName(activeCodecPref)
        val wantZeroCopyEncodedShare = shareCodec.equals("h264", ignoreCase = true) &&
            !shareStatusBarMaskEnabled &&
            SurfaceVideoCodecEncoder.hasHardwareAvcEncoder()
        var usingEncodedShareSource = false
        screenVideoSource = if (wantZeroCopyEncodedShare) {
            val encodedSrc = api.createEncodedVideoSource(runtimeHandle, encW, encH, "h264")
            if (encodedSrc != 0L) {
                usingEncodedShareSource = true
                encodedSrc
            } else {
                api.createVideoSource(runtimeHandle, encW, encH)
            }
        } else {
            api.createVideoSource(runtimeHandle, encW, encH)
        }
        mgr.setEncodedVideoSourceMode(usingEncodedShareSource)
        if (screenVideoSource == 0L) {
            failVideo()
            return
        }
        // The system picker does not report whether this projection includes the annotation layer.
        AnnotationSyncBus.setVectorOnlyShare(Build.VERSION.SDK_INT >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE)
        pendingShareStartupTimeout = owner.schedule({
            if (generation == epoch && screenShareRevision == shareRevision) {
                finishShareDiagnostic(MeetingDiagnosticStage.StartingMedia,
                    MeetingDiagnosticOutcome.Timeout, MeetingDiagnosticError.OperationTimeout)
                stopScreenShareLocked()
                mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_publish_timeout)) }
            }
        }, screenShareStartupTimeoutMillis, TimeUnit.MILLISECONDS)
        val result = api.publishVideo(roomHandle, screenVideoSource, TRACK_SOURCE_SCREEN_SHARE_VIDEO,
            "screen_share", resolveVideoCodecName(activeCodecPref), false) { status, sid, _ ->
            forEpoch(epoch) {
                if (screenShareRevision != shareRevision) {
                    if (status == 0 && !sid.isNullOrEmpty()) api.unpublishTrack(roomHandle, sid) { _, _ -> }
                } else {
                    pendingShareStartupTimeout?.cancel(false)
                    pendingShareStartupTimeout = null
                    if (status != 0 || sid.isNullOrEmpty()) {
                        failVideo()
                    } else {
                        screenVideoPublishedSid = sid
                        syncAnnotationSource()
                        startCapture()
                    }
                }
            }
        }
        if (result != 0) failVideo()
    }

    private fun publishScreenAudioSourceLocked(epoch: Long, shareRevision: Long, audioRev: Long) {
        val room = roomHandle
        val runtime = runtimeHandle
        if (room == 0L || runtime == 0L || screenAudioSource != 0L) return
        val createdSource = api.createAudioSource(
            runtime,
            AudioPlaybackCaptureCapturer.SAMPLE_RATE,
            AudioPlaybackCaptureCapturer.CHANNELS,
            80
        )
        fun failAudio() {
            rollbackScreenAudioSourceLocked()
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_audio_failed_video_only)) }
        }
        if (createdSource == 0L) {
            failAudio()
            return
        }
        screenAudioSource = createdSource
        val result = api.publishAudio(
            roomHandle = room,
            sourceHandle = createdSource,
            kind = TRACK_SOURCE_SCREEN_SHARE_AUDIO,
            name = "screen_share_audio",
            codec = "opus",
            bitrate = 0,
            dtx = false,
            red = false
        ) { status, sid, _ ->
            forEpoch(epoch) {
                if (status == 0 && !sid.isNullOrEmpty()) {
                    if (screenShareRevision == shareRevision &&
                        screenAudioRevision == audioRev &&
                        screenAudioSource == createdSource
                    ) {
                        screenAudioPublishedSid = sid
                        if (screenShareManager?.setSystemAudioEnabled(true, createdSource) == true) {
                            api.setLocalAudioMuted(room, createdSource, false) { _, _ -> }
                        } else {
                            failAudio()
                        }
                    } else if (roomHandle != 0L) {
                        api.unpublishTrack(roomHandle, sid) { _, _ -> }
                    }
                } else if (screenShareRevision == shareRevision && screenAudioRevision == audioRev) {
                    failAudio()
                }
            }
        }
        if (result != 0) failAudio()
    }

    private fun rollbackScreenAudioSourceLocked() {
        ++screenAudioRevision
        val room = roomHandle
        val sid = screenAudioPublishedSid
        screenAudioPublishedSid = ""
        if (room != 0L && sid.isNotEmpty()) {
            runCatchingLogged(E2E_LOG_TAG, "unpublish_screen_audio") { api.unpublishTrack(room, sid) { _, _ -> } }
        }
        if (screenAudioSource != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "destroy_screen_audio_source") { api.destroyAudioSource(screenAudioSource) }
            screenAudioSource = 0L
        }
    }

    fun updateShareCallProtection(enabled: Boolean) = post {
        shareCallProtectionEnabled = enabled
    }

    fun updateShareStatusBarMask(enabled: Boolean, statusBarHeightPx: Int) = post {
        shareStatusBarMaskEnabled = enabled
        shareStatusBarHeightPx = statusBarHeightPx.coerceAtLeast(0)
        screenShareManager?.updateStatusBarMask(enabled, shareStatusBarHeightPx)
    }

    fun setScreenShareAudioEnabled(enabled: Boolean) = post {
        val mgr = screenShareManager ?: return@post
        if (!mgr.state.value.active) return@post
        val st = mutableUiState.value
        val connectedRoom = roomHandle != 0L && st.connectionState == RoomConnectionBannerState.Connected

        if (!enabled) {
            if (screenAudioSource != 0L && screenAudioPublishedSid.isEmpty()) rollbackScreenAudioSourceLocked()
            mgr.setSystemAudioEnabled(false, 0L)
            if (connectedRoom && screenAudioSource != 0L) {
                runCatchingLogged(E2E_LOG_TAG, "mute_screen_audio") { api.setLocalAudioMuted(roomHandle, screenAudioSource, true) { _, _ -> } }
            }
            DiagnosticEventRingBuffer.record("Share", "INFO", "screenShareAudio=false")
            return@post
        }

        if (!systemAudioSupportedProvider()) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_sys_audio_requires_android_10)) }
            return@post
        }
        if (connectedRoom && !permissionChecker(Manifest.permission.RECORD_AUDIO)) {
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_share_sys_audio_perm_required)) }
            return@post
        }

        if (connectedRoom && runtimeHandle != 0L) {
            if (screenAudioSource == 0L) {
                val audioRev = ++screenAudioRevision
                publishScreenAudioSourceLocked(generation, screenShareRevision, audioRev)
                return@post
            }
            if (screenAudioPublishedSid.isEmpty()) return@post
            val ok = mgr.setSystemAudioEnabled(true, screenAudioSource)
            if (!ok) {
                val errMsg = mgr.state.value.statusMessage ?: AppStrings.get(S.media_share_sys_audio_enable_failed)
                mutableUiState.update { it.copy(bannerMessage = errMsg) }
                return@post
            }
            runCatchingLogged(E2E_LOG_TAG, "unmute_screen_audio") { api.setLocalAudioMuted(roomHandle, screenAudioSource, false) { _, _ -> } }
        } else {
            val ok = mgr.setSystemAudioEnabled(true, 0L)
            if (!ok) {
                val errMsg = mgr.state.value.statusMessage ?: AppStrings.get(S.media_share_sys_audio_unavailable)
                mutableUiState.update { it.copy(bannerMessage = errMsg) }
                return@post
            }
        }
        DiagnosticEventRingBuffer.record("Share", "INFO", "screenShareAudio=true")
    }

    fun setScreenSharePaused(paused: Boolean) = post {
        val epoch = generation
        if (epoch != 0L && mediaIntent.snapshot().shareActive) {
            mediaIntent.setUserSharePaused(epoch, paused)
        }
        screenShareManager?.setPaused(paused, bySystemCall = false)
    }

    fun setScreenShareQuality(mode: ShareQualityMode) = post { setScreenShareQualityLocked(mode) }

    private fun setScreenShareQualityLocked(mode: ShareQualityMode) {
        val mgr = screenShareManager ?: return
        val epoch = generation
        val tr = if (epoch != 0L && mediaIntent.snapshot().shareActive) {
            mediaIntent.requestShareQuality(epoch, mode.ordinal)
        } else {
            null
        }
        val rev = tr?.snapshot?.shareQualityRevision ?: 0L
        val expectedShareRevision = screenShareRevision
        mgr.updateQualityMode(mode) { actualMode ->
            if (tr?.accepted == true && rev > 0L) {
                post {
                    if (generation == epoch && screenShareRevision == expectedShareRevision) {
                        val status = if (actualMode == mode) ShareQualityStatus.Applied else ShareQualityStatus.Fallback
                        mediaIntent.onShareQualityResult(epoch, rev, actualMode.ordinal, status)
                    }
                }
            }
        }
    }

    fun stopScreenShare() = post {
        stopScreenShareLocked()
        rebuildParticipants()
    }

    fun updateMeetingHost(meetingId: String, host: String) = post {
        if (roomHandle == 0L || mutableUiState.value.meetingId != meetingId) return@post
        whiteboardCoordinator.onHostUpdated(host)
        syncLocalHostStateLocked()
        configureOrUpdateDanmakuPollLocked()
    }

    fun openWhiteboardSession() = post {
        whiteboardCoordinator.openSession()
    }

    fun submitWhiteboardStroke(stroke: WhiteboardStrokeUi) = post {
        whiteboardCoordinator.submitStroke(stroke)
    }

    fun undoWhiteboard() = post {
        whiteboardCoordinator.undo()
    }

    fun redoWhiteboard() = post {
        whiteboardCoordinator.redo()
    }

    fun eraseWhiteboardObject(objectId: String) = post {
        whiteboardCoordinator.eraseObject(objectId)
    }

    fun clearWhiteboardPage() = post {
        whiteboardCoordinator.clearPage()
    }

    fun addWhiteboardPage() = post {
        whiteboardCoordinator.addPage()
    }

    fun selectWhiteboardPage(targetPageId: String) = post {
        whiteboardCoordinator.selectPage(targetPageId)
    }

    fun setWhiteboardLocked(locked: Boolean) = post {
        whiteboardCoordinator.setLocked(locked)
    }

    fun closeWhiteboardSession() = post {
        whiteboardCoordinator.closeSession()
    }

    fun updateViewportIntent(intent: ViewportIntentUi) = post {
        if (intent.stageWidthDp > 0 && intent.stageHeightDp > 0) {
            hasMeasuredUiViewport = true
        }
        lastUiViewportIntent = intent
        if (remoteMediaPlanEnabled && roomHandle != 0L) {
            submitEffectiveViewportIntentLocked(force = false)
        }
    }

    fun setMeetingVideoRouteVisible(visible: Boolean) = post {
        if (routeShowsVideo == visible) return@post
        routeShowsVideo = visible
        remoteControlController.onVisibilityChanged()
        if (remoteMediaPlanEnabled && roomHandle != 0L) {
            submitEffectiveViewportIntentLocked(force = false)
        }
    }

    private fun resolveInitialFormFactorShortestDp(): Int {
        if (hasMeasuredUiViewport) {
            val stageShortest = minOf(lastUiViewportIntent.stageWidthDp, lastUiViewportIntent.stageHeightDp)
            if (stageShortest > 0) return stageShortest
        }
        val cfgDp = appContextForScreen?.resources?.configuration?.smallestScreenWidthDp ?: 0
        if (cfgDp > 0) return cfgDp
        val stageShortest = minOf(lastUiViewportIntent.stageWidthDp, lastUiViewportIntent.stageHeightDp)
        return if (stageShortest > 0) stageShortest else 360
    }

    private fun quantize32Dp(dp: Int): Int {
        if (dp <= 0) return 0
        return ((dp + 15) / 32).coerceAtLeast(1) * 32
    }

    private fun quantizeDpr(dpr: Double): Double {
        val clamped = dpr.coerceIn(1.0, 4.0)
        return ((clamped * 4.0) + 0.5).toInt() / 4.0
    }

    private fun parseTrackKey(trackKey: String?): Pair<String?, String?> {
        val raw = trackKey?.trim().orEmpty()
        if (raw.isEmpty()) return null to null
        val sep = raw.indexOf(':')
        if (sep <= 0 || sep >= raw.length - 1) return null to null
        return raw.substring(0, sep) to raw.substring(sep + 1)
    }

    private fun submitEffectiveViewportIntentLocked(force: Boolean) {
        val room = roomHandle
        if (!remoteMediaPlanEnabled || room == 0L) return

        val intent = lastUiViewportIntent
        val whiteboardActive = whiteboardCoordinator.whiteboardSessionWanted
        val effectiveWindowVisible = appWindowVisible && (routeShowsVideo || whiteboardActive)
        val effectiveStageContent = if (whiteboardActive) {
            KernelV1.STAGE_CONTENT_WHITEBOARD
        } else {
            KernelV1.STAGE_CONTENT_VIDEO
        }
        val effectiveRemoteVideoEnabled =
            intent.remoteVideoEnabled && !whiteboardActive && effectiveWindowVisible

        val kernelMode = when (intent.layoutMode) {
            MeetingLayoutMode.Grid2x2 -> KernelV1.VIDEO_LAYOUT_GRID
            MeetingLayoutMode.SpeakerFocus -> KernelV1.VIDEO_LAYOUT_SPEAKER
            MeetingLayoutMode.ImmersivePip -> KernelV1.VIDEO_LAYOUT_PIP
        }
        val stageW = quantize32Dp(intent.stageWidthDp.coerceAtLeast(1))
        val stageH = quantize32Dp(intent.stageHeightDp.coerceAtLeast(1))
        val dpr = quantizeDpr(intent.devicePixelRatio)

        val pinned = intent.pinnedParticipantId?.trim().orEmpty()
        val pinnedIsLocal = pinned.isNotEmpty() &&
            (pinned == "local" || (localIdentity.isNotEmpty() && pinned == localIdentity))
        val pinnedLocalTarget = if (pinnedIsLocal) KernelV1.LOCAL_VIDEO_CAMERA else KernelV1.LOCAL_VIDEO_NONE
        val pinnedIdentity = if (pinned.isNotEmpty() && !pinnedIsLocal) pinned else null
        val pinnedSource = if (pinnedIdentity != null) TRACK_SOURCE_CAMERA else 0

        val (rawShareId, rawShareSid) = parseTrackKey(intent.shareTrackKey)
        val (rawDetachedId, rawDetachedSid) = parseTrackKey(intent.detachedShareTrackKey)
        val allowDetachedShare = intent.detachedShareActive &&
            effectiveRemoteVideoEnabled &&
            effectiveWindowVisible &&
            !whiteboardActive &&
            rawDetachedId != null &&
            rawDetachedSid != null

        val effectivePageSize = intent.pageSize.coerceIn(1, 16)
        val stageShortestDp = minOf(intent.stageWidthDp, intent.stageHeightDp)
        val desiredBudget = when {
            hasMeasuredUiViewport && stageShortestDp > 0 -> MediaPlanBudgetConfig(
                videoBudget = maxOf(
                    MeetingStageSelector.resolveVideoBudget(stageShortestDp),
                    effectivePageSize
                ).coerceAtMost(49),
                defaultGridPageSize = MeetingStageSelector.resolveGridPageSize(stageShortestDp),
                sidebarLimit = MeetingStageSelector.resolveSidebarLimit(stageShortestDp)
            )
            lastConfiguredMediaBudget != null && effectivePageSize > lastConfiguredMediaBudget!!.videoBudget ->
                lastConfiguredMediaBudget!!.copy(videoBudget = effectivePageSize.coerceAtMost(49))
            else -> null
        }
        val budgetChanged = desiredBudget != null && desiredBudget != lastConfiguredMediaBudget

        val payload = KernelViewportPayload(
            layoutMode = kernelMode,
            speakerLayout = KernelV1.SPEAKER_LAYOUT_RIGHT,
            stageContent = effectiveStageContent,
            page = intent.page.coerceAtLeast(0),
            pageSize = effectivePageSize,
            stageWidth = stageW,
            stageHeight = stageH,
            devicePixelRatio = dpr,
            remoteVideoEnabled = effectiveRemoteVideoEnabled,
            windowVisible = effectiveWindowVisible,
            minimized = false,
            speakingOnly = false,
            localParticipantPresent = intent.localParticipantPresent,
            localScreenSharePresent = intent.localScreenSharePresent,
            pinnedLocalTarget = pinnedLocalTarget,
            pinnedIdentity = pinnedIdentity,
            pinnedSid = null,
            pinnedSource = pinnedSource,
            shareIdentity = rawShareId,
            shareSid = rawShareSid,
            detachedShareActive = allowDetachedShare,
            detachedShareVisible = allowDetachedShare,
            detachedShareWidth = if (allowDetachedShare) quantize32Dp(intent.detachedShareWidthDp.coerceAtLeast(160)) else 0,
            detachedShareHeight = if (allowDetachedShare) quantize32Dp(intent.detachedShareHeightDp.coerceAtLeast(90)) else 0,
            detachedShareIdentity = if (allowDetachedShare) rawDetachedId else null,
            detachedShareSid = if (allowDetachedShare) rawDetachedSid else null
        )
        if (!force && !budgetChanged && payload == lastSubmittedKernelPayload) {
            return
        }

        if (budgetChanged && desiredBudget != null) {
            val budgetRc = runCatchingLogged(E2E_LOG_TAG, "update_remote_media_plan_budget") {
                api.updateRemoteMediaPlanBudget(
                    roomHandle = room,
                    videoBudget = desiredBudget.videoBudget,
                    defaultGridPageSize = desiredBudget.defaultGridPageSize,
                    sidebarLimit = desiredBudget.sidebarLimit
                )
            }.getOrDefault(-1)
            if (budgetRc == 0) {
                lastConfiguredMediaBudget = desiredBudget
                CohavoraLog.i(
                    E2E_LOG_TAG,
                    "Room",
                    "media plan budget updated video=${desiredBudget.videoBudget} defaultPageSize=${desiredBudget.defaultGridPageSize} sidebar=${desiredBudget.sidebarLimit}"
                )
            } else {
                CohavoraLog.warn(
                    E2E_LOG_TAG,
                    "Room",
                    "media plan budget update failed rc=$budgetRc video=${desiredBudget.videoBudget}"
                )
            }
        }

        val nextRev = ++viewportViewRevision
        val rc = runCatchingLogged(E2E_LOG_TAG, "submit_viewport_intent") {
            api.submitViewportIntent(
                roomHandle = room,
                viewRevision = nextRev,
                layoutMode = payload.layoutMode,
                speakerLayout = payload.speakerLayout,
                stageContent = payload.stageContent,
                page = payload.page,
                pageSize = payload.pageSize,
                stageWidth = payload.stageWidth,
                stageHeight = payload.stageHeight,
                devicePixelRatio = payload.devicePixelRatio,
                remoteVideoEnabled = payload.remoteVideoEnabled,
                windowVisible = payload.windowVisible,
                minimized = payload.minimized,
                speakingOnly = payload.speakingOnly,
                localParticipantPresent = payload.localParticipantPresent,
                localScreenSharePresent = payload.localScreenSharePresent,
                pinnedLocalTarget = payload.pinnedLocalTarget,
                pinnedIdentity = payload.pinnedIdentity,
                pinnedSid = payload.pinnedSid,
                pinnedSource = payload.pinnedSource,
                shareIdentity = payload.shareIdentity,
                shareSid = payload.shareSid,
                detachedShareActive = payload.detachedShareActive,
                detachedShareVisible = payload.detachedShareVisible,
                detachedShareWidth = payload.detachedShareWidth,
                detachedShareHeight = payload.detachedShareHeight,
                detachedShareIdentity = payload.detachedShareIdentity,
                detachedShareSid = payload.detachedShareSid
            )
        }.getOrDefault(-1)

        if (rc == 0) {
            lastSubmittedKernelPayload = payload
            CohavoraLog.i(
                E2E_LOG_TAG,
                "Room", "viewport submit rev=$nextRev mode=${payload.layoutMode} stage=${payload.stageContent} page=${payload.page} visible=${payload.windowVisible} remoteVideo=${payload.remoteVideoEnabled} detached=${payload.detachedShareActive}"
            )
        } else {
            CohavoraLog.warn(E2E_LOG_TAG, "Room", "viewport submit failed rev=$nextRev rc=$rc")
        }
    }

    fun cycleAudioRoute() = post {
        val all = AudioRoute.entries
        val next = all[(all.indexOf(preferredAudioRoute) + 1) % all.size]
        applyAudioRoute(next)
    }

    fun attachVideoSurface(trackKey: String, surface: Surface, width: Int, height: Int) {
        if (trackKey == LOCAL_CAMERA_KEY) {
            post {
                localPreviewSurface = surface
                camCapture?.setPreviewSurface(surface)
            }
            return
        }
        videoRenderRouter.attachSurface(trackKey, surface, width, height, mirrorX = false)
        if (api === NativeKernelRoomApi) post {
            if (surface.isValid) visibleRemoteSurfaces[trackKey] = java.lang.ref.WeakReference(surface)
            remoteControlController.onVisibilityChanged()
        }
    }

    fun resizeVideoSurface(trackKey: String, width: Int, height: Int) {
        if (trackKey == LOCAL_CAMERA_KEY) return
        videoRenderRouter.resizeSurface(trackKey, width, height)
    }

    fun detachVideoSurface(
        trackKey: String,
        expectedSurface: Surface? = null,
        onDetached: () -> Unit = {}
    ) {
        if (trackKey == LOCAL_CAMERA_KEY) {
            if (closed.get()) {
                onDetached()
                return
            }
            var accepted = false
            pendingOneShotTasks.incrementAndGet()
            val submitted = runCatchingLogged(E2E_LOG_TAG, "detach_local_preview_surface") {
                owner.execute {
                    try {
                        if (!closed.get() && (expectedSurface == null || localPreviewSurface === expectedSurface)) {
                            localPreviewSurface = null
                            val activeCam = camCapture
                            if (activeCam != null) {
                                activeCam.setPreviewSurface(null, onDetached)
                                accepted = true
                            }
                        }
                    } finally {
                        pendingOneShotTasks.decrementAndGet()
                        if (!accepted) {
                            onDetached()
                        }
                    }
                }
                true
            }.getOrDefault(false)
            if (!submitted) {
                pendingOneShotTasks.decrementAndGet()
                onDetached()
            }
            return
        }
        videoRenderRouter.detachSurfaceByToken(trackKey, expectedSurface, onDetached)
        mutableUiState.update { st ->
            if (trackKey in st.renderedVideoTrackKeys) st.copy(renderedVideoTrackKeys = st.renderedVideoTrackKeys - trackKey)
            else st
        }
        if (api === NativeKernelRoomApi) post {
            val current = visibleRemoteSurfaces[trackKey]?.get()
            if (expectedSurface == null || current == null || current === expectedSurface) {
                visibleRemoteSurfaces.remove(trackKey)
                remoteControlController.onVisibilityChanged()
            }
        }
    }

    fun clearBanner() = post {
        bannerIsStartupMediaDegraded = false
        mutableUiState.update { it.copy(bannerMessage = null) }
    }

    fun showBanner(message: String) = post {
        mutableUiState.update { it.copy(bannerMessage = message) }
    }

    private fun syncPresentationReportingLocked() {
        val active = frameTraceMode != 0
        val modeUi = FrameTraceModeUi.fromWire(frameTraceMode)
        mutableUiState.update { st ->
            if (st.frameTraceActive == active && st.frameTraceMode == modeUi) {
                st
            } else {
                st.copy(frameTraceActive = active, frameTraceMode = modeUi)
            }
        }
        val activeRoom = roomHandle
        val activeEpoch = generation
        if (!active || closed.get() || activeRoom == 0L) {
            videoRenderRouter.setPresentationReporter(null)
            return
        }
        videoRenderRouter.setPresentationReporter { ev ->
            val (_, parsedSid) = parseTrackKey(ev.trackKey)
            val sid = parsedSid ?: ev.trackKey.takeIf { it.isNotBlank() }
            synchronized(statsLifetimeLock) {
                if (!closed.get() && frameTraceMode != 0 && generation == activeEpoch && roomHandle == activeRoom) {
                    api.reportFramePresentation(
                        activeRoom,
                        ev.frameId,
                        ev.status,
                        ev.source,
                        ev.presentId,
                        ev.presentRefreshCount,
                        ev.syncRefreshCount,
                        ev.presentedAtSteadyUs,
                        sid
                    )
                }
            }
        }
    }

    private fun refreshFrameTraceSnapshotLocked(epoch: Long) {
        if (closed.get() || generation != epoch || roomHandle == 0L ||
            mutableUiState.value.connectionState != RoomConnectionBannerState.Connected
        ) {
            return
        }
        val raw = runCatchingLogged(E2E_LOG_TAG, "read_frame_trace_snapshot") {
            api.frameTraceSnapshotJson(roomHandle)
        }.getOrNull() ?: return
        val parsed = FrameTraceSnapshotParser.parse(raw) ?: return
        mutableFrameTraceSnapshot.value = parsed
        if (parsed.mode == FrameTraceModeUi.Off && frameTraceMode == 2) {
            frameTraceMode = 0
            syncPresentationReportingLocked()
        }
    }

    fun setFrameTracePanelVisible(visible: Boolean) = post {
        frameTraceUiVisible = visible
        if (visible) {
            refreshFrameTraceSnapshotLocked(generation)
        }
    }

    fun refreshFrameTraceSnapshot() = post {
        refreshFrameTraceSnapshotLocked(generation)
    }

    fun setFrameTraceConfig(
        mode: Int,
        enablePacketTrailer: Boolean = mode != 0,
        sampleIntervalMs: Int = 0,
        diagnosticDurationMs: Int = 0,
        maxBytesPerSec: Int = 0,
        sfuTrailerStripVerified: Boolean = false,
        targetTrackSids: List<String> = emptyList(),
        onResult: (status: Int, applied: Boolean) -> Unit = { _, _ -> }
    ) = post {
        if (mode !in 0..2 || sampleIntervalMs < 0 || diagnosticDurationMs < 0 || maxBytesPerSec < 0) {
            onResult(1, false)
            return@post
        }
        val cleanedTargetSids = targetTrackSids
            .asSequence()
            .map { it.trim() }
            .filter { it.isNotEmpty() }
            .take(2)
            .toList()
        frameTraceWarmupTask?.cancel(false)
        frameTraceWarmupTask = null
        frameTraceMode = mode
        frameTraceEnablePacketTrailer = enablePacketTrailer
        frameTraceSampleIntervalMs = sampleIntervalMs
        frameTraceDiagnosticDurationMs = diagnosticDurationMs
        frameTraceMaxBytesPerSec = maxBytesPerSec
        frameTraceSfuStripVerified = sfuTrailerStripVerified
        frameTraceTargetTrackSids = cleanedTargetSids
        syncPresentationReportingLocked()
        val active = roomHandle
        if (active == 0L) {
            onResult(0, false)
            return@post
        }
        val rc = api.setFrameTraceConfig(
            active,
            mode,
            sampleIntervalMs,
            diagnosticDurationMs,
            maxBytesPerSec,
            sfuTrailerStripVerified,
            cleanedTargetSids
        )
        if (rc == 0 && frameTraceUiVisible) {
            val epoch = generation
            refreshFrameTraceSnapshotLocked(epoch)
            if (mode != 0) {
                frameTraceWarmupTask = owner.schedule(
                    {
                        forEpoch(epoch) {
                            if (frameTraceUiVisible && frameTraceMode != 0) {
                                refreshFrameTraceSnapshotLocked(epoch)
                            }
                        }
                    },
                    300L,
                    TimeUnit.MILLISECONDS
                )
            }
        }
        onResult(rc, rc == 0)
    }

    fun getFrameTraceSnapshotJson(onResult: (String?) -> Unit) = post {
        val active = roomHandle
        onResult(if (active != 0L) api.frameTraceSnapshotJson(active) else null)
    }

    private fun handleConnected(epoch: Long) {
        if (epoch != generation || roomHandle == 0L || startupRollbackInFlight) return
        val curState = mutableUiState.value.connectionState
        if (curState == RoomConnectionBannerState.Connected || curState == RoomConnectionBannerState.Leaving) {
            return
        }

        val recovered = curState == RoomConnectionBannerState.Reconnecting
        val latestRoomSid = runCatchingLogged(E2E_LOG_TAG, "read_room_sid") { api.roomSid(roomHandle)?.trim().orEmpty() }.getOrDefault("")
        if (latestRoomSid.isNotEmpty()) {
            activeRoomSid = latestRoomSid
        }
        val metaJson = runCatchingLogged(E2E_LOG_TAG, "read_room_metadata") { api.roomMetadata(roomHandle) }.getOrNull()
        localCohostIdentities = parseCohostUserIdsFromRoomMetadata(metaJson)
        whiteboardCoordinator.seedTrustedAuthorityIfBlank(metaJson)
        syncLocalHostStateLocked()
        val currentNativeGen = runCatchingLogged(E2E_LOG_TAG, "read_room_generation") { api.roomSessionGeneration(roomHandle) }.getOrDefault(0L)
        val resolvedNativeGen = if (currentNativeGen > 0L) currentNativeGen else 0L

        val transition = if (recovered) {
            lifecycle.onReconnected(epoch, resolvedNativeGen)
        } else {
            lifecycle.onRoomConnected(epoch, resolvedNativeGen)
        }
        if (!transition.accepted) {
            return
        }
        nativeRoomGeneration = transition.snapshot.nativeRoomGeneration
        if (recovered) {
            finishReconnectDiagnostic(epoch, MeetingDiagnosticOutcome.Success)
        } else {
            diagnosticEvent(epoch, MeetingDiagnosticEvent.ConnectTerminal, MeetingDiagnosticStage.ConnectingRoom,
                MeetingDiagnosticOutcome.Success)
            if (transition.snapshot.startupTerminal) {
                recordSettledStartup(epoch, transition.snapshot)
            }
        }

        applyPreferredAudioRoute()
        audioHotplugStarter { route, label ->
            forEpoch(epoch) {
                val prev = mutableUiState.value
                val nextRoute = if (preferredAudioRoute == AudioRoute.SystemDefault) {
                    AudioRoute.SystemDefault
                } else {
                    route ?: prev.audioRoute
                }
                val formattedLabel = formatAudioRouteLabel(preferredAudioRoute, label)
                val changed = (route != null || preferredAudioRoute == AudioRoute.SystemDefault) &&
                    (prev.audioRoute != nextRoute || prev.activeAudioDeviceLabel != formattedLabel)
                if (changed) {
                    DiagnosticEventRingBuffer.record("Audio", "INFO", "confirmed route=${nextRoute.name}")
                }
                mutableUiState.update {
                    it.copy(
                        audioRoute = nextRoute,
                        activeAudioDeviceLabel = formattedLabel
                    )
                }
            }
        }
        runCatchingLogged(E2E_LOG_TAG, "acquire_audio_focus_connected") {
            audioFocusAcquirer { event -> forEpoch(epoch) { handleAudioFocusEventLocked(epoch, event) } }
        }

        if (recovered) {
            mediaIntent.onReconnected(epoch)
            val prevGen = reconnectPreviousNativeGeneration
            reconnectPreviousNativeGeneration = 0L
            if (nativeRoomGeneration > 0L) {
                clearStaleRemoteTracksForGeneration(nativeRoomGeneration)
            } else if (prevGen > 0L) {
                clearStaleRemoteTracksForGeneration(Long.MAX_VALUE)
            }
            videoRenderRouter.bindEpoch(epoch)
            if ((transition.actions and SessionLifecycleActions.STOP_AND_MUTE_LOCAL_MEDIA) != 0L) {
                syncLocalTrackSidsAfterReconnect(roomHandle)
                mutePublishedAudioQuietly()
                mutePublishedVideoQuietly()
            }
        }
        if (desiredSpeakerMuted) {
            runCatchingLogged(E2E_LOG_TAG, "restore_speaker_muted") { api.setAudioOutputMuted(roomHandle, true) }
        }

        if (!recovered && frameTraceMode != 0) {
            val rc = runCatchingLogged(E2E_LOG_TAG, "apply_frame_trace_connected") {
                api.setFrameTraceConfig(
                    roomHandle,
                    frameTraceMode,
                    frameTraceSampleIntervalMs,
                    frameTraceDiagnosticDurationMs,
                    frameTraceMaxBytesPerSec,
                    frameTraceSfuStripVerified,
                    frameTraceTargetTrackSids
                )
            }.getOrDefault(-1)
            if (rc != 0) {
                CohavoraLog.warn(E2E_LOG_TAG, "FrameTrace", "apply_frame_trace_connected failed rc=$rc")
            }
        }
        syncPresentationReportingLocked()

        if (remoteMediaPlanEnabled) {
            submitEffectiveViewportIntentLocked(force = true)
        }

        mutableUiState.update {
            it.copy(
                startupPhase = mapLifecyclePhase(transition.snapshot.phase),
                startupOutcome = transition.snapshot.startupOutcome,
                audioStartupState = transition.snapshot.audioState,
                videoStartupState = transition.snapshot.videoState,
                startupCommitted = transition.snapshot.startupCommitted,
                operationalReady = transition.snapshot.operationalReady,
                connectionState = RoomConnectionBannerState.Connected,
                micEnabled = if (recovered) false else it.micEnabled,
                micBusy = if (recovered) false else it.micBusy,
                speakerMuted = desiredSpeakerMuted,
                camEnabled = if (recovered) false else it.camEnabled,
                camBusy = if (recovered) false else it.camBusy,
                pausedMicForInterruption = if (recovered) false else it.pausedMicForInterruption,
                pausedCamForBackground = if (recovered) false else it.pausedCamForBackground,
                canRecoverE2eeKey = it.e2eeEnabled && nativeRoomGeneration > 0L,
                bannerMessage = null
            )
        }
        bannerIsStartupMediaDegraded = false
        startSystemNetworkHints(epoch)
        logLifecycle(epoch, if (recovered) "reconnected" else "connected", transition.snapshot)
        CohavoraLog.i(
            E2E_LOG_TAG,
            "Room", "connected meetingRef=${CohavoraLog.ref(mutableUiState.value.meetingId)} recovered=$recovered e2ee=${mutableUiState.value.e2eeEnabled}"
        )
        DiagnosticEventRingBuffer.record(
            "Room",
            "INFO",
            "connected meetingRef=${CohavoraLog.ref(mutableUiState.value.meetingId)} recovered=$recovered e2ee=${mutableUiState.value.e2eeEnabled}"
        )

        whiteboardCoordinator.configureRequested()
        refreshRoster()
        configureOrUpdateDanmakuPollLocked()
        speakingEpoch = epoch
        startTickerIfNeeded(epoch)
        if (recovered) {
            startAttachmentSendLoopIfNeededLocked(epoch)
            tickAttachmentRecoveryLocked(force = true)
        }

        if (!recovered && (transition.actions and SessionLifecycleActions.START_LOCAL_MEDIA) != 0L) {
            val needMicPerm = desiredAutoMic && !permissionChecker(Manifest.permission.RECORD_AUDIO)
            val needCamPerm = desiredAutoCam && !permissionChecker(Manifest.permission.CAMERA)
            if (deferStartupPermissionPrompt && (needMicPerm || needCamPerm)) {
                if (desiredAutoMic && !needMicPerm) {
                    setMicrophoneLocked(enabled = true, expectedEpoch = epoch, fromStartup = true)
                }
                if (epoch == generation && roomHandle != 0L && !startupRollbackInFlight &&
                    desiredAutoCam && !needCamPerm
                ) {
                    setCameraLocked(enabled = true, expectedEpoch = epoch, fromStartup = true)
                }
                if (epoch == generation && roomHandle != 0L && !startupRollbackInFlight) {
                    awaitingStartupMicPerm = needMicPerm
                    awaitingStartupCamPerm = needCamPerm
                    mutablePendingStartupPermissions.value = StartupPermissionRequest(
                        sessionGeneration = epoch,
                        requestMic = needMicPerm,
                        requestCamera = needCamPerm
                    )
                }
            } else {
                if (desiredAutoMic) {
                    if (!permissionChecker(Manifest.permission.RECORD_AUDIO)) {
                        mediaIntent.onPermissionDenied(epoch, isVideo = false)
                        reportTrackStartupResultLocked(
                            epoch,
                            LifecycleTrackKind.Audio,
                            TrackStartupState.PermissionDenied,
                            AppStrings.get(S.media_mic_permission_not_granted)
                        )
                    } else {
                        setMicrophoneLocked(enabled = true, expectedEpoch = epoch, fromStartup = true)
                    }
                }
                if (epoch == generation && roomHandle != 0L && !startupRollbackInFlight && desiredAutoCam) {
                    if (!permissionChecker(Manifest.permission.CAMERA)) {
                        mediaIntent.onPermissionDenied(epoch, isVideo = true)
                        reportTrackStartupResultLocked(
                            epoch,
                            LifecycleTrackKind.Video,
                            TrackStartupState.PermissionDenied,
                            AppStrings.get(S.media_cam_permission_not_granted)
                        )
                    } else {
                        setCameraLocked(enabled = true, expectedEpoch = epoch, fromStartup = true)
                    }
                }
            }
        }
    }

    private fun handleReconnecting(epoch: Long) {
        if (epoch != generation || startupRollbackInFlight) return
        val cur = mutableUiState.value.connectionState
        if (cur == RoomConnectionBannerState.Reconnecting ||
            cur == RoomConnectionBannerState.Leaving ||
            cur == RoomConnectionBannerState.Idle
        ) {
            return
        }
        val transition = lifecycle.onReconnecting(epoch)
        if (!transition.accepted) return
        ++qosConnectionEpoch
        clearQosSampleLocked()
        speechTranscriptCoordinator.stopSpeechLocked()
        resetMeetingAssistantLocked()
        remoteControlController.resetSilently()
        onRemoteControlStateChangedLocked(com.cohavora.core.model.RemoteControlUiState())
        annotationSource = null
        AnnotationSyncBus.resetToDefaultForMeeting(clearStrokes = true)
        reconnectDiagnosticPending = true
        diagnosticEvent(epoch, MeetingDiagnosticEvent.ReconnectStarted, MeetingDiagnosticStage.Reconnecting,
            revision = ++reconnectDiagnosticRevision)

        CohavoraLog.i(E2E_LOG_TAG, "Room", "reconnecting meetingRef=${CohavoraLog.ref(mutableUiState.value.meetingId)}")
        DiagnosticEventRingBuffer.record("Room", "WARN", "reconnecting meetingRef=${CohavoraLog.ref(mutableUiState.value.meetingId)}")
        attachmentReconnectGeneration = nativeRoomGeneration
        reconnectPreviousNativeGeneration = nativeRoomGeneration
        reconnectRetiredPeers.clear()
        reconnectRetiredPeers.putAll(activePeerIncarnations)
        attachmentSendTask?.cancel(false)
        attachmentSendTask = null
        nativeRoomGeneration = 0L
        ++micRevision
        ++camRevision
        startupAudioOpRev = 0L
        startupVideoOpRev = 0L
        startupAudioResolved = true
        startupVideoResolved = true
        bannerIsStartupMediaDegraded = false
        clearPendingStartupPermissionsLocked()
        mediaIntent.onReconnectStarted(epoch)
        stopLocalMediaCapturers()
        mutePublishedAudioQuietly()
        mutePublishedVideoQuietly()
        clearRemoteAudio()
        synchronized(remoteSpeakingUntilMs) {
            speakingEpoch = null
            remoteSpeakingUntilMs.clear()
        }
        videoRenderRouter.bindEpoch(null)
        videoRenderRouter.setPresentationReporter(null)

        if ((transition.actions and SessionLifecycleActions.ROLLBACK_ROOM) != 0L) {
            rollbackStartupLocked(epoch, AppStrings.get(S.media_room_required_media_interrupted_reconnect))
            return
        }

        logLifecycle(epoch, "reconnecting", transition.snapshot)
        mutableUiState.update {
            it.copy(
                startupPhase = mapLifecyclePhase(transition.snapshot.phase),
                startupOutcome = transition.snapshot.startupOutcome,
                audioStartupState = transition.snapshot.audioState,
                videoStartupState = transition.snapshot.videoState,
                startupCommitted = transition.snapshot.startupCommitted,
                operationalReady = transition.snapshot.operationalReady,
                connectionState = RoomConnectionBannerState.Reconnecting,
                canRecoverE2eeKey = false,
                micEnabled = false,
                micBusy = false,
                camEnabled = false,
                camBusy = false,
                pausedMicForInterruption = false,
                pausedCamForBackground = false,
                bannerMessage = AppStrings.get(S.media_room_reconnecting_banner),
                remoteMediaPlan = if (remoteMediaPlanEnabled) {
                    it.remoteMediaPlan.copy(pendingReconnect = true)
                } else {
                    it.remoteMediaPlan
                }
            )
        }
        rebuildParticipants()
    }

    fun onAppForegroundChanged(inForeground: Boolean, inPipMode: Boolean) = post {
        DiagnosticEventRingBuffer.record("Lifecycle", "INFO", "foreground=$inForeground pip=$inPipMode")
        appWindowVisible = inForeground || inPipMode
        remoteControlForeground = inForeground && !inPipMode
        if (!remoteControlForeground) {
            speechTranscriptCoordinator.stopSpeechLocked()
            resetMeetingAssistantLocked()
        }
        remoteControlController.onVisibilityChanged()
        val st = mutableUiState.value
        if (remoteMediaPlanEnabled && roomHandle != 0L &&
            st.connectionState == RoomConnectionBannerState.Connected
        ) {
            submitEffectiveViewportIntentLocked(force = false)
        }
        if (roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected) {
            return@post
        }
        val inBgWithoutPip = MeetingPipPolicy.shouldPauseCameraInBackground(inForeground, inPipMode, camEnabled = true)
        if (inBgWithoutPip) {
            val tr = mediaIntent.onSystemInterrupt(generation, MediaInterruptReasons.APP_BACKGROUND)
            if ((tr.actions and MediaIntentActions.SUSPEND_CAM) != 0L) {
                ++camRevision
                stopCamCaptureOnly()
                mutePublishedVideoQuietly()
                mutableUiState.update {
                    it.copy(
                        camEnabled = false,
                        camBusy = false,
                        pausedCamForBackground = true,
                        bannerMessage = AppStrings.get(S.media_cam_paused_background_banner)
                    )
                }
                rebuildParticipants()
            }
        } else {
            val tr = mediaIntent.onSystemResume(generation, MediaInterruptReasons.APP_BACKGROUND)
            if (st.pausedCamForBackground) {
                mutableUiState.update { it.copy(pausedCamForBackground = false) }
            }
            if ((tr.actions and MediaIntentActions.RESUME_CAM) != 0L) {
                setCameraLocked(
                    enabled = true,
                    expectedEpoch = generation,
                    fromStartup = !startupVideoResolved && !startupRollbackInFlight && desiredAutoCam,
                    fromSystemResume = true
                )
            }
        }
    }

    private fun handleAudioFocusEventLocked(epoch: Long, event: AudioInterruptionEvent) {
        if (epoch != generation || roomHandle == 0L) return
        when (event) {
            is AudioInterruptionEvent.Interrupted -> {
                if (audioInterruptedBySystem && event.transient) return
                val focusReason = if (event.transient) {
                    MediaInterruptReasons.AUDIO_FOCUS_TRANSIENT
                } else {
                    MediaInterruptReasons.AUDIO_FOCUS_PERMANENT
                }
                val st = mutableUiState.value
                val hadActiveMic = st.micEnabled || (st.micBusy && micCapture != null)
                audioInterruptedBySystem = true
                val tr = mediaIntent.onSystemInterrupt(
                    epoch,
                    focusReason,
                    pauseShareOnInterrupt = shareCallProtectionEnabled
                )
                DiagnosticEventRingBuffer.record(
                    "AudioFocus",
                    "WARN",
                    "interrupted transient=${event.transient} hadMic=$hadActiveMic"
                )
                if ((tr.actions and MediaIntentActions.PAUSE_SHARE) != 0L) {
                    screenShareManager?.setPaused(true, bySystemCall = true)
                    DiagnosticEventRingBuffer.record("Share", "WARN", "paused screen share by system call")
                }
                if ((tr.actions and MediaIntentActions.SUSPEND_MIC) != 0L) {
                    ++micRevision
                    stopMicCaptureOnly()
                    mutePublishedAudioQuietly()
                    mutableUiState.update {
                        it.copy(
                            micEnabled = false,
                            micBusy = false,
                            audioInterrupted = true,
                            audioInterruptionLabel = event.reason,
                            pausedMicForInterruption = true,
                            bannerMessage = AppStrings.get(S.media_audio_interrupted_mic_suspended, event.reason)
                        )
                    }
                    rebuildParticipants()
                } else {
                    mutableUiState.update {
                        it.copy(
                            audioInterrupted = true,
                            audioInterruptionLabel = event.reason,
                            pausedMicForInterruption = false,
                            bannerMessage = event.reason
                        )
                    }
                }
            }
            is AudioInterruptionEvent.Resumed -> {
                val wasInterrupted = audioInterruptedBySystem || mutableUiState.value.audioInterrupted
                if (!wasInterrupted) return
                audioInterruptedBySystem = false
                val tr = mediaIntent.onSystemResume(
                    epoch,
                    MediaInterruptReasons.AUDIO_FOCUS_TRANSIENT or MediaInterruptReasons.AUDIO_FOCUS_PERMANENT
                )

                applyPreferredAudioRoute()
                val canRestoreMic = (tr.actions and MediaIntentActions.RESUME_MIC) != 0L &&
                    mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
                val restoreMsg = if (canRestoreMic) {
                    AppStrings.get(S.media_audio_resumed_with_mic, event.reason)
                } else {
                    AppStrings.get(S.media_audio_resumed_rerouting, event.reason)
                }
                DiagnosticEventRingBuffer.record("AudioFocus", "INFO", "resumed restoreMic=$canRestoreMic")
                mutableUiState.update {
                    it.copy(
                        audioInterrupted = false,
                        audioInterruptionLabel = null,
                        pausedMicForInterruption = false,
                        bannerMessage = restoreMsg
                    )
                }
                if (canRestoreMic) {
                    setMicrophoneLocked(
                        enabled = true,
                        expectedEpoch = epoch,
                        fromStartup = false,
                        fromSystemResume = true
                    )
                }
                if ((tr.actions and MediaIntentActions.RESUME_SHARE) != 0L &&
                    screenShareManager?.state?.value?.let { it.active && it.paused && it.pausedBySystemCall } == true
                ) {
                    screenShareManager.setPaused(false, bySystemCall = false)
                    DiagnosticEventRingBuffer.record("Share", "INFO", "resumed screen share after interruption")
                }
            }
            AudioInterruptionEvent.Ducked -> {
                DiagnosticEventRingBuffer.record("AudioFocus", "INFO", "ducked")
            }
        }
    }

    private fun startMicCaptureLocked(epoch: Long, rev: Long, isStartupTrack: Boolean = false) {
        stopMicCaptureOnly()
        try {
            micCapture = micStarter(
                audioSource,
                { speaking ->
                    forEpoch(epoch) {
                        if (rev == micRevision && localSpeaking != speaking) {
                            localSpeaking = speaking
                            refreshSpeaking()
                        }
                    }
                },
                {
                    forEpoch(epoch) {
                        if (rev != micRevision) return@forEpoch
                        stopMicCaptureOnly()
                        mutePublishedAudioQuietly()
                        finishMicUpdate(on = false, error = AppStrings.get(S.media_mic_capture_stopped_unexpectedly))
                    }
                }
            )
            finishMicUpdate(on = true, error = null)
            if (isStartupTrack && epoch == generation && rev == startupAudioOpRev && !startupAudioResolved) {
                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Ready)
            }
        } catch (_: Throwable) {
            mutePublishedAudioQuietly()
            finishMicUpdate(on = false, error = AppStrings.get(S.media_mic_start_check_perm))
            if (isStartupTrack && epoch == generation && rev == startupAudioOpRev && !startupAudioResolved) {
                reportTrackStartupResultLocked(
                    epoch,
                    LifecycleTrackKind.Audio,
                    TrackStartupState.Failed,
                    AppStrings.get(S.media_mic_start_check_perm)
                )
            }
        }
    }

    private fun startCamCaptureLocked(epoch: Long, rev: Long, isStartupTrack: Boolean = false) {
        stopCamCaptureOnly()
        try {
            val front = mutableUiState.value.frontCamera
            val capture = camStarter(videoSource, front, activeCameraPreset) { reason ->
                forEpoch(epoch) {
                    if (rev != camRevision) return@forEpoch
                    stopCamCaptureOnly()
                    mutePublishedVideoQuietly()
                    finishCamUpdate(on = false, error = reason)
                }
            }
            capture.setOnPreviewAspectChanged { aspect ->
                if (aspect > 0f) {
                    forEpoch(epoch) {
                        mutableUiState.update { it.copy(localCameraAspectRatio = aspect) }
                    }
                }
            }
            capture.setOnPreviewGeometryChanged { geometry ->
                forEpoch(epoch) {
                    mutableUiState.update { it.copy(localCameraGeometry = geometry) }
                }
            }
            capture.setOnAvailabilityChanged { available, reason ->
                forEpoch(epoch) {
                    handleCameraAvailabilityLocked(epoch, rev, available, reason)
                }
            }
            localPreviewSurface?.let { capture.setPreviewSurface(it) }
            camCapture = capture
            finishCamUpdate(on = true, error = null)
            if (isStartupTrack && epoch == generation && rev == startupVideoOpRev && !startupVideoResolved) {
                reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Ready)
            }
        } catch (_: Throwable) {
            mutePublishedVideoQuietly()
            finishCamUpdate(on = false, error = AppStrings.get(S.media_cam_start_check_perm))
            if (isStartupTrack && epoch == generation && rev == startupVideoOpRev && !startupVideoResolved) {
                reportTrackStartupResultLocked(
                    epoch,
                    LifecycleTrackKind.Video,
                    TrackStartupState.Failed,
                    AppStrings.get(S.media_cam_start_check_perm)
                )
            }
        }
    }

    private fun handleCameraAvailabilityLocked(
        epoch: Long,
        expectedRev: Long,
        available: Boolean,
        reason: String?
    ) {
        if (epoch != generation || expectedRev != camRevision || roomHandle == 0L) return
        if (!available) {
            mediaIntent.onSystemInterrupt(epoch, MediaInterruptReasons.CAMERA_UNAVAILABLE)
            mutePublishedVideoQuietly()
            mutableUiState.update { state ->
                state.copy(
                    camEnabled = false,
                    camBusy = false,
                    bannerMessage = reason ?: state.bannerMessage
                )
            }
            rebuildParticipants()
        } else {
            val tr = mediaIntent.onSystemResume(epoch, MediaInterruptReasons.CAMERA_UNAVAILABLE)
            if ((tr.actions and MediaIntentActions.RECOVER_CAMERA) != 0L &&
                mutableUiState.value.connectionState == RoomConnectionBannerState.Connected &&
                permissionChecker(Manifest.permission.CAMERA)
            ) {
                setCameraLocked(
                    enabled = true,
                    expectedEpoch = epoch,
                    fromStartup = false,
                    fromSystemResume = true
                )
            }
        }
    }

    private fun finishMicUpdate(on: Boolean, error: String?) {
        if (!on) localSpeaking = false
        if (!on && error != null && generation != 0L) {
            mediaIntent.setUserMicDesired(generation, false)
        }
        val clearDegradedBanner = on && error == null && bannerIsStartupMediaDegraded
        if (error != null || clearDegradedBanner) {
            bannerIsStartupMediaDegraded = false
        }
        mutableUiState.update { state ->
            state.copy(
                micEnabled = on,
                micBusy = false,
                bannerMessage = error ?: if (clearDegradedBanner) null else state.bannerMessage
            )
        }
        rebuildParticipants()
        val pending = pendingMicDesiredAfterBusy
        pendingMicDesiredAfterBusy = null
        if (pending != null && pending != on && error == null && roomHandle != 0L &&
            !startupRollbackInFlight &&
            mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
        ) {
            setMicrophoneLocked(pending, generation, fromStartup = false, fromSystemResume = false)
        }
    }

    private fun finishCamUpdate(on: Boolean, error: String?) {
        if (!on && error != null && generation != 0L) {
            mediaIntent.setUserCamDesired(generation, false)
        }
        val clearDegradedBanner = on && error == null && bannerIsStartupMediaDegraded
        if (error != null || clearDegradedBanner) {
            bannerIsStartupMediaDegraded = false
        }
        mutableUiState.update { state ->
            state.copy(
                camEnabled = on,
                camBusy = false,
                bannerMessage = error ?: if (clearDegradedBanner) null else state.bannerMessage
            )
        }
        rebuildParticipants()
        val pending = pendingCamDesiredAfterBusy
        pendingCamDesiredAfterBusy = null
        if (pending != null && pending != on && error == null && roomHandle != 0L &&
            !startupRollbackInFlight &&
            mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
        ) {
            setCameraLocked(pending, generation, fromStartup = false, fromSystemResume = false)
        }
    }

    private fun isLocalTrackNotFound(status: Int, detail: String? = null): Boolean =
        status == MediaEffectsController.COHAVORA_STATUS_NOT_FOUND ||
            detail?.contains("local_track_not_found", ignoreCase = true) == true

    private fun isLocalTrackNotFoundError(t: Throwable): Boolean =
        t.message?.contains("local_track_not_found", ignoreCase = true) == true

    private fun syncLocalTrackSidsAfterReconnect(room: Long) {
        if (audioPublished || micTrackSid.isNotEmpty()) {
            val resolved = if (micTrackSid.isNotEmpty()) {
                runCatchingLogged(E2E_LOG_TAG, "resolve_mic_sid") {
                    api.resolveLocalTrackSid(room, micTrackSid)?.trim()
                }.getOrNull()
            } else {
                null
            }
            if (!resolved.isNullOrEmpty()) {
                micTrackSid = resolved
            } else {
                audioPublished = false
                micTrackSid = ""
                stopMicCaptureOnly()
                if (mutableUiState.value.micEnabled) {
                    localSpeaking = false
                    mutableUiState.update { it.copy(micEnabled = false) }
                    rebuildParticipants()
                }
            }
        }
        if (videoPublished || videoTrackSid.isNotEmpty()) {
            val resolved = if (videoTrackSid.isNotEmpty()) {
                runCatchingLogged(E2E_LOG_TAG, "resolve_video_sid") {
                    api.resolveLocalTrackSid(room, videoTrackSid)?.trim()
                }.getOrNull()
            } else {
                null
            }
            if (!resolved.isNullOrEmpty()) {
                videoTrackSid = resolved
            } else {
                videoPublished = false
                videoTrackSid = ""
                stopCamCaptureOnly()
                if (mutableUiState.value.camEnabled) {
                    mutableUiState.update { it.copy(camEnabled = false) }
                    rebuildParticipants()
                }
            }
        }
        if (screenVideoPublishedSid.isNotEmpty()) {
            screenVideoPublishedSid = runCatchingLogged(E2E_LOG_TAG, "resolve_screen_video_sid") {
                api.resolveLocalTrackSid(room, screenVideoPublishedSid)?.trim().orEmpty()
            }.getOrDefault("")
        }
        if (screenAudioPublishedSid.isNotEmpty()) {
            screenAudioPublishedSid = runCatchingLogged(E2E_LOG_TAG, "resolve_screen_audio_sid") {
                api.resolveLocalTrackSid(room, screenAudioPublishedSid)?.trim().orEmpty()
            }.getOrDefault("")
        }
    }

    private var lastSyncedRemoteAudioPcmEnabled: Boolean? = null

    private fun syncRemoteAudioPcmDemandLocked() {
        val handle = roomHandle
        if (handle == 0L) {
            lastSyncedRemoteAudioPcmEnabled = null
            return
        }
        val needed = (enqueueRemoteAudio !== NOOP_REMOTE_AUDIO_SINK) ||
            localRecorder.isActive() ||
            speechTranscriptCoordinator.needsRemoteAudioPcm()
        if (lastSyncedRemoteAudioPcmEnabled == needed) return
        if (api.setRemoteAudioPcmEnabled(handle, needed) == 0) {
            lastSyncedRemoteAudioPcmEnabled = needed
        }
    }

    private fun extendRemoteSpeakingWindow(epoch: Long, participant: String) {
        if (participant.isEmpty()) return
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        if ((remoteSpeakingUntilMs[participant] ?: 0L) < now + 250L) {
            synchronized(remoteSpeakingUntilMs) {
                if (speakingEpoch == epoch) remoteSpeakingUntilMs[participant] = now + 500L
            }
        }
    }

    private fun mutePublishedAudioQuietly() {
        if (roomHandle != 0L && audioPublished && audioSource != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "mute_published_audio_quietly") { api.setLocalAudioMuted(roomHandle, audioSource, true) { _, _ -> } }
        }
    }

    private fun mutePublishedVideoQuietly() {
        if (roomHandle == 0L || !videoPublished) return
        if (videoSource != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "mute_published_video_quietly") { api.setLocalVideoMuted(roomHandle, videoSource, true) { _, _ -> } }
        } else if (videoTrackSid.isNotEmpty()) {
            runCatchingLogged(E2E_LOG_TAG, "mute_published_track_quietly") { api.setLocalTrackMuted(roomHandle, videoTrackSid, true) { _, _ -> } }
        }
    }

    private fun stopMicCaptureOnly() {
        speechTranscriptCoordinator.incrementSpeechMicEpoch()
        runCatchingLogged(E2E_LOG_TAG, "close_mic_capture") { micCapture?.close() }
        micCapture = null
        localSpeaking = false
    }

    private fun stopCamCaptureOnly() {
        runCatchingLogged(E2E_LOG_TAG, "close_cam_capture") {
            camCapture?.setPreviewSurface(null)
            camCapture?.close()
        }
        camCapture = null
    }

    private fun stopLocalMediaCapturers() {
        stopMicCaptureOnly()
        stopCamCaptureOnly()
    }

    private fun startTickerIfNeeded(epoch: Long) {
        if (tickerTask != null) return
        speakingRefreshTask = owner.scheduleWithFixedDelay({
            if (generation == epoch && speakingEpoch == epoch && remoteSpeakingUntilMs.isNotEmpty()) {
                refreshSpeaking()
            }
        }, 100L, 100L, TimeUnit.MILLISECONDS)
        tickerTask = owner.scheduleWithFixedDelay({
            forEpoch(epoch) {
                refreshRoster(onlyIfChanged = true)
                tickAttachmentRecoveryLocked(force = false)
                if (++statsTickCounter % 2L == 0L) {
                    triggerStatsSampleLocked(epoch)
                }
                if (frameTraceUiVisible && frameTraceMode != 0) {
                    refreshFrameTraceSnapshotLocked(epoch)
                }
                if (hasStatsSample &&
                    System.nanoTime() - lastStatsSampleMonoNanos !in 0L..QOS_SAMPLE_LIFETIME_NANOS
                ) {
                    clearQosSampleLocked()
                }
                if (localRecorder.hasWriteError()) stopLocalRecordingLocked()
                val recActive = localRecorder.isActive()
                val recSec = if (recActive) localRecorder.elapsedSeconds() else 0L
                mutableLiveTicker.update {
                    it.copy(
                        elapsedSeconds = it.elapsedSeconds + 1L,
                        localRecordingSeconds = recSec
                    )
                }
                if (mutableUiState.value.localRecordingActive != recActive) {
                    mutableUiState.update { it.copy(localRecordingActive = recActive) }
                }
            }
        }, 1, 1, TimeUnit.SECONDS)
    }

    private fun triggerStatsSampleLocked(epoch: Long) {
        val room = roomHandle
        if (room == 0L || mutableUiState.value.connectionState != RoomConnectionBannerState.Connected) return
        if (!statsPollInFlight.compareAndSet(false, true)) return
        val sampleGeneration = nativeRoomGeneration
        val sampleConnectionEpoch = qosConnectionEpoch
        val requestedAtNanos = System.nanoTime()
        val submitted = runCatchingLogged(E2E_LOG_TAG, "submit_stats_sample") {
            statsExecutor.execute {
                try {
                    val useDirectFastPath = hasStatsSample && (directTelemetrySamplesSinceJson < 2)
                    var directAudioCount = -1
                    val directOk: Boolean
                    val raw: String?
                    synchronized(statsLifetimeLock) {
                        if (closed.get() || generation != epoch || roomHandle != room) return@execute
                        directAudioCount = runCatching {
                            api.fillDirectAudioLevelsV4(room, directAudioLevelsBuf)
                        }.onFailure { if (it is Error) throw it }.getOrDefault(-1)
                        val directStatus = if (useDirectFastPath) {
                            runCatching { api.fillDirectTelemetryV4(room, directTelemetryBuf) }
                                .onFailure { if (it is Error) throw it }
                                .getOrDefault(-1)
                        } else {
                            -1
                        }
                        if (directStatus == 0) {
                            directOk = true
                            raw = null
                        } else {
                            directOk = false
                            raw = runCatchingLogged(E2E_LOG_TAG, "read_room_stats_json") { api.roomStatsJson(room) }.getOrNull()
                        }
                    }
                    val directAudioSnapshot: LongArray? = if (directAudioCount > 0) {
                        val capped = minOf(directAudioCount, 64)
                        val view = directAudioLevelsBuf.duplicate().order(java.nio.ByteOrder.LITTLE_ENDIAN)
                        val packed = LongArray(capped * 2)
                        for (i in 0 until capped) {
                            val base = i * QosStatsTracker.DIRECT_AUDIO_LEVEL_SLOT_BYTES
                            packed[i * 2] = view.getLong(base)
                            val q15 = view.getShort(base + 8).toInt() and 0xFFFF
                            val speakingByte = view.get(base + 10).toInt() and 0xFF
                            val isLocalByte = view.get(base + 12).toInt() and 0xFF
                            packed[i * 2 + 1] = q15.toLong() or ((speakingByte.toLong() and 1L) shl 16) or ((isLocalByte.toLong() and 1L) shl 17)
                        }
                        packed
                    } else null
                    val directMetrics: MeetingQosMetrics? = if (directOk) {
                        qosTracker.ingestDirectTelemetryV4(directTelemetryBuf, mutableLiveTicker.value.qosMetrics)
                    } else null
                    if (!directOk && raw == null) return@execute
                    forEpoch(epoch) {
                        if (roomHandle != room || nativeRoomGeneration != sampleGeneration ||
                            qosConnectionEpoch != sampleConnectionEpoch ||
                            mutableUiState.value.connectionState != RoomConnectionBannerState.Connected ||
                            System.nanoTime() - requestedAtNanos !in 0L..QOS_SAMPLE_LIFETIME_NANOS
                        ) return@forEpoch
                        val parsed = if (directMetrics != null) {
                            directTelemetrySamplesSinceJson += 1
                            directMetrics
                        } else {
                            directTelemetrySamplesSinceJson = 0
                            qosTracker.ingestRawJson(raw ?: return@forEpoch) ?: return@forEpoch
                        }
                        if (directAudioSnapshot != null) {
                            applyDirectAudioLevelsLocked(epoch, directAudioSnapshot)
                        }
                        lastStatsSampleMonoNanos = requestedAtNanos
                        hasStatsSample = true
                        mutableLiveTicker.update { it.copy(qosMetrics = parsed) }
                    }
                } finally {
                    statsPollInFlight.set(false)
                }
            }
            true
        }.getOrDefault(false)
        if (!submitted) {
            statsPollInFlight.set(false)
        }
    }

    private fun fnv1a64(text: String): Long {
        var hash = -3750763034362895579L // 0xcbf29ce484222325
        val bytes = text.toByteArray(Charsets.UTF_8)
        for (b in bytes) {
            hash = hash xor (b.toLong() and 0xFFL)
            hash *= 1099511628211L // 0x100000001b3
        }
        return hash
    }

    private fun applyDirectAudioLevelsLocked(epoch: Long, packed: LongArray) {
        if (speakingEpoch != epoch) return
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        val participants = mutableUiState.value.participants
        if (participants.isEmpty()) return
        val byHash = HashMap<Long, String>(participants.size * 2)
        for (p in participants) {
            if (!p.isLocal && p.identity.isNotEmpty()) {
                byHash[fnv1a64(p.identity)] = p.identity
            }
        }
        var anyChanged = false
        var idx = 0
        while (idx + 1 < packed.size) {
            val hash = packed[idx]
            val meta = packed[idx + 1]
            idx += 2
            val isLocalSlot = ((meta ushr 17) and 1L) != 0L
            if (isLocalSlot) continue
            val speaking = ((meta ushr 16) and 1L) != 0L
            val levelNorm = (meta and 0xFFFFL).toFloat() / 32767.0f
            val identity = byHash[hash] ?: continue
            if (speaking || levelNorm >= 0.015f) {
                synchronized(remoteSpeakingUntilMs) {
                    if (speakingEpoch == epoch) {
                        remoteSpeakingUntilMs[identity] = now + 2_200L
                    }
                }
                anyChanged = true
            }
        }
        if (anyChanged) {
            refreshSpeaking()
        }
    }

    private fun clearQosSampleLocked() {
        hasStatsSample = false
        directTelemetrySamplesSinceJson = 0
        lastStatsSampleMonoNanos = 0L
        qosTracker.reset()
        mutableLiveTicker.update { it.copy(qosMetrics = MeetingQosMetrics()) }
    }

    internal fun pollQosStatsForTesting(): Boolean {
        if (closed.get()) return false
        post { triggerStatsSampleLocked(generation) }
        if (!flushOwnerForTesting()) return false
        val drained = runCatchingLogged(E2E_LOG_TAG, "drain_stats_executor") {
            statsExecutor.submit {}.get(2_000L, TimeUnit.MILLISECONDS)
            true
        }.getOrDefault(false)
        return drained && flushOwnerForTesting()
    }

    private fun clearStaleRemoteTracksForGeneration(targetGeneration: Long) {
        if (targetGeneration <= 0L) return
        if (lastCatalogGeneration in 1L until targetGeneration) {
            publishedRemoteTracks.clear()
            lastCatalogGeneration = 0L
            lastCatalogRevision = 0L
        }
        val videoPeerIt = remoteVideoTracks.iterator()
        while (videoPeerIt.hasNext()) {
            val (peer, sidMap) = videoPeerIt.next()
            val sidIt = sidMap.iterator()
            while (sidIt.hasNext()) {
                val sid = sidIt.next().key
                val key = "$peer:$sid"
                val gen = remoteVideoTrackGenerations[key] ?: 0L
                if (gen in 1L until targetGeneration) {
                    sidIt.remove()
                    remoteVideoTrackGenerations.remove(key)
                }
            }
            if (sidMap.isEmpty()) {
                videoPeerIt.remove()
            }
        }
        val audioPeerIt = remoteAudioTracks.iterator()
        while (audioPeerIt.hasNext()) {
            val (peer, sidSet) = audioPeerIt.next()
            val sidIt = sidSet.iterator()
            while (sidIt.hasNext()) {
                val sid = sidIt.next()
                val key = "$peer:$sid"
                val gen = remoteAudioTrackGenerations[key] ?: 0L
                if (gen in 1L until targetGeneration) {
                    sidIt.remove()
                    remoteAudioTrackGenerations.remove(key)
                    speechTranscriptCoordinator.removeRemoteAudioTrack(sid, peer)
                }
            }
            if (sidSet.isEmpty()) {
                audioPeerIt.remove()
            }
        }
    }

    private fun refreshRoster(onlyIfChanged: Boolean = false) {
        val room = roomHandle
        if (room == 0L || mutableUiState.value.connectionState != RoomConnectionBannerState.Connected) return
        val snapshot = runCatchingLogged(E2E_LOG_TAG, "read_room_participants") { api.roomParticipants(room) }.getOrNull() ?: return
        val previous = lastSnapshotParticipants
        val unchanged = onlyIfChanged && previous.size == snapshot.size && snapshot.indices.all { i ->
            val old = previous[i]
            val new = snapshot[i]
            old.identity == new.identity && old.name == new.name && old.isLocal == new.isLocal && old.kind == new.kind
        } && resolvedFallbackNames.all { (id, display) -> resolveParticipantName(null, id, id) == display }
        if (!unchanged && remoteHandRaised.isNotEmpty()) {
            val present = snapshot.mapTo(HashSet()) { it.identity }
            previous.forEach { if (it.identity !in present) remoteHandRaised.remove(it.identity) }
        }
        lastSnapshotParticipants = snapshot
        snapshot.firstOrNull { it.isLocal }?.let { localIdentity = it.identity }
        syncAttachmentPeersWithRosterLocked(snapshot)
        if (unchanged) {
            val metrics = videoRenderRouter.metrics.value
            mutableUiState.update { if (it.rendererMetrics == metrics) it else it.copy(rendererMetrics = metrics) }
        } else {
            rebuildParticipants()
        }
    }

    private fun refreshSpeaking() {
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        for ((id, expiry) in remoteSpeakingUntilMs) {
            if (expiry <= now) remoteSpeakingUntilMs.remove(id, expiry)
        }
        mutableUiState.update { state ->
            var updated: MutableList<ParticipantUi>? = null
            state.participants.forEachIndexed { index, participant ->
                val speaking = if (participant.isLocal) localSpeaking
                    else (remoteSpeakingUntilMs[participant.identity] ?: 0L) > now
                if (speaking != participant.speaking) {
                    val rows = updated ?: state.participants.toMutableList().also { updated = it }
                    rows[index] = participant.copy(speaking = speaking)
                }
            }
            updated?.let { state.copy(participants = it) } ?: state
        }
    }

    private fun rebuildParticipants() {
        ++participantRebuildsForTesting
        val now = TimeUnit.NANOSECONDS.toMillis(System.nanoTime())
        resolvedFallbackNames.clear()
        val list = mutableListOf<ParticipantUi>()
        var screenShareKey: String? = null
        var screenSharePeerId: String? = null
        var screenShareSid: String? = null

        val snap = lastSnapshotParticipants
        if (snap.isEmpty()) {
            list.add(buildLocalParticipant())
        } else {
            val sorted = snap.sortedWith(
                compareByDescending<KernelV1.RoomParticipant> { it.isLocal }
                    .thenBy { resolveParticipantName(it.name, it.identity, it.identity) }
                    .thenBy { it.identity }
            )
            for (p in sorted) {
                val pKind = ParticipantKind.fromNative(api.participantKind(roomHandle, p))
                if (p.isLocal) {
                    val localUi = buildLocalParticipant(
                        identityOverride = p.identity,
                        nameOverride = resolveParticipantName(p.name, effectiveLocalDisplayName()),
                        kindOverride = pKind
                    )
                    list.add(localUi)
                } else {
                    val pubs = publishedRemoteTracks[p.identity]
                    val catalogShareSid = pubs?.entries?.firstOrNull {
                        it.value.kind == TRACK_KIND_VIDEO &&
                            it.value.source == TRACK_SOURCE_SCREEN_SHARE_VIDEO &&
                            it.value.subscriptionAllowed &&
                            !it.value.muted
                    }?.key
                    val catalogCamSid = pubs?.entries?.firstOrNull {
                        it.value.kind == TRACK_KIND_VIDEO &&
                            it.value.source != TRACK_SOURCE_SCREEN_SHARE_VIDEO &&
                            it.value.subscriptionAllowed &&
                            !it.value.muted
                    }?.key
                    val vTracks = remoteVideoTracks[p.identity]
                    val subShareSid = vTracks?.entries?.firstOrNull { it.value == TRACK_SOURCE_SCREEN_SHARE_VIDEO }?.key
                    val subCamSid = vTracks?.entries?.firstOrNull { it.value != TRACK_SOURCE_SCREEN_SHARE_VIDEO }?.key
                    val useCatalog = remoteMediaPlanEnabled && lastCatalogGeneration > 0L
                    val shareSid = if (useCatalog) catalogShareSid else subShareSid
                    val camSid = if (useCatalog) catalogCamSid else subCamSid
                    val chosenSid = shareSid ?: camSid
                    if (shareSid != null && screenShareKey == null) {
                        screenShareKey = "${p.identity}:$shareSid"
                        screenSharePeerId = p.identity
                        screenShareSid = shareSid
                    }
                    val camTrackKey = camSid?.let { "${p.identity}:$it" }
                    val shareTrackKey = shareSid?.let { "${p.identity}:$it" }
                    val display = resolveParticipantName(p.name, p.identity, p.identity)
                    if (needsParticipantNameLookup(p.name, p.identity)) {
                        resolvedFallbackNames[p.identity] = display
                    }
                    val audioPubs = pubs?.values?.filter { it.kind == TRACK_KIND_AUDIO }.orEmpty()
                    val hasAudio = if (useCatalog && audioPubs.isNotEmpty()) {
                        audioPubs.any { !it.muted }
                    } else {
                        remoteAudioTracks[p.identity]?.isNotEmpty() == true
                    }
                    val speaking = (remoteSpeakingUntilMs[p.identity] ?: 0L) > now
                    val hand = remoteHandRaised[p.identity] == true
                    list.add(
                        ParticipantUi(
                            identity = p.identity,
                            displayName = display,
                            shortName = display.firstOrNull()?.uppercaseChar()?.toString() ?: "?",
                            roleLabel = AppStrings.get(
                                if (shareSid != null) S.media_participant_role_sharing else S.media_participant_fallback,
                            ),
                            department = AppStrings.get(S.media_participant_dept_remote),
                            audioMuted = !hasAudio,
                            videoEnabled = chosenSid != null,
                            speaking = speaking,
                            handRaised = hand,
                            accentHex = accentForIdentity(p.identity),
                            deviceType = if (pKind.isSip) "SIP" else "Cohavora",
                            isLocal = false,
                            videoTrackKey = chosenSid?.let { "${p.identity}:$it" } ?: p.identity,
                            screenShareActive = shareSid != null,
                            cameraEnabled = camSid != null,
                            cameraTrackKey = camTrackKey,
                            screenShareTrackKey = shareTrackKey,
                            participantKind = pKind,
                            isSip = pKind.isSip
                        )
                    )
                }
            }
        }

        val subscribedKeys = buildSet {
            for ((peer, sids) in remoteVideoTracks) {
                for (sid in sids.keys) {
                    add("$peer:$sid")
                }
            }
        }

        val localIsHostNow = isLocalHostOrCohostLocked()
        mutableUiState.update {
            val nextShareSize = if (screenShareKey == it.activeScreenShareTrackKey) it.activeScreenShareSize else null
            val nextSpotlight = it.spotlightParticipantId?.takeIf { spotId ->
                list.any { member -> member.identity == spotId }
            }
            it.copy(
                participants = list,
                activeScreenShareTrackKey = screenShareKey,
                activeScreenShareSize = nextShareSize,
                rendererMetrics = videoRenderRouter.metrics.value,
                subscribedVideoTrackKeys = subscribedKeys,
                localIsHost = localIsHostNow,
                spotlightParticipantId = nextSpotlight
            )
        }
        remoteControlController.onRemoteShareTrackChanged(screenSharePeerId, screenShareSid)
        syncAnnotationSource()
    }

    private fun resolveParticipantName(
        rawName: String?,
        fallback: String,
        identity: String = ""
    ): String {
        val cleaned = rawName?.trim().orEmpty()
        if (!needsParticipantNameLookup(cleaned, identity)) {
            return cleaned
        }
        if (identity.isNotEmpty()) {
            val resolved = participantNameResolver(identity)?.trim().orEmpty()
            if (!needsParticipantNameLookup(resolved, identity)) {
                return resolved
            }
        }
        return fallback
    }

    private fun needsParticipantNameLookup(name: String?, identity: String): Boolean {
        val clean = name?.trim().orEmpty()
        return clean.isEmpty() || clean == identity ||
            clean.equals(PLACEHOLDER_PARTICIPANT_NAME, ignoreCase = true)
    }

    private fun effectiveLocalDisplayName(): String =
        localDisplayName.ifBlank { AppStrings.get(S.media_local_me) }

    private fun buildLocalParticipant(
        identityOverride: String = localIdentity.ifBlank { "local" },
        nameOverride: String = effectiveLocalDisplayName(),
        kindOverride: ParticipantKind = ParticipantKind.Standard
    ): ParticipantUi {
        val st = mutableUiState.value
        val meLabel = AppStrings.get(S.media_local_me)
        val resolvedName = nameOverride.ifBlank { meLabel }
        val suffix = "($meLabel)"
        val display = if (resolvedName.endsWith(suffix)) {
            resolvedName
        } else {
            AppStrings.get(S.media_participant_local_display, resolvedName, meLabel)
        }
        return ParticipantUi(
            identity = identityOverride,
            displayName = display,
            shortName = resolvedName.firstOrNull()?.uppercaseChar()?.toString() ?: meLabel,
            roleLabel = meLabel,
            department = AppStrings.get(S.media_participant_dept_local_android),
            audioMuted = !st.micEnabled,
            videoEnabled = st.camEnabled,
            speaking = localSpeaking,
            handRaised = st.handRaised,
            accentHex = 0xFF0D7A67,
            deviceType = "Android",
            isLocal = true,
            videoTrackKey = LOCAL_CAMERA_KEY,
            screenShareActive = screenShareManager?.state?.value?.active == true,
            cameraEnabled = st.camEnabled,
            cameraTrackKey = if (st.camEnabled) LOCAL_CAMERA_KEY else null,
            screenShareTrackKey = null,
            participantKind = kindOverride,
            isSip = kindOverride.isSip
        )
    }

    private fun mapLifecyclePhase(phase: SessionLifecyclePhase): StartupPhase = when (phase) {
        SessionLifecyclePhase.ConnectingRoom -> StartupPhase.ConnectingRoom
        SessionLifecyclePhase.RoomConnected -> StartupPhase.RoomConnected
        SessionLifecyclePhase.StartingLocalMedia -> StartupPhase.StartingLocalMedia
        SessionLifecyclePhase.InMeeting,
        SessionLifecyclePhase.Reconnecting -> StartupPhase.InMeeting
        SessionLifecyclePhase.Idle,
        SessionLifecyclePhase.RollingBack,
        SessionLifecyclePhase.Leaving,
        SessionLifecyclePhase.Failed -> StartupPhase.Idle
    }

    private fun logLifecycle(epoch: Long, event: String, snap: SessionLifecycleSnapshot) {
        CohavoraLog.i(
            E2E_LOG_TAG,
            "Room", "lifecycle backend=${lifecycle.backendName} gen=$epoch event=$event " +
                "phase=${snap.phase.name} outcome=${snap.startupOutcome.name} " +
                "audio=${snap.audioState.name} video=${snap.videoState.name} " +
                "ready=${snap.operationalReady} autoResume=${snap.allowAutoResumeMediaAfterReconnect} " +
                "stale=${snap.staleEventCount}"
        )
    }

    private fun diagnosticEvent(
        epoch: Long,
        event: MeetingDiagnosticEvent,
        stage: MeetingDiagnosticStage,
        outcome: MeetingDiagnosticOutcome? = null,
        error: MeetingDiagnosticError? = null,
        revision: Long = 0L
    ) {
        DiagnosticEventRingBuffer.recordMeeting(MeetingDiagnosticFact(
            event, epoch, revision, stage, outcome, error, roomGeneration = nativeRoomGeneration
        ))
    }

    private fun recordStartupTerminal(
        epoch: Long, stage: MeetingDiagnosticStage, outcome: MeetingDiagnosticOutcome,
        error: MeetingDiagnosticError? = null
    ) {
        if (startupDiagnosticTerminalEpoch == epoch) return
        startupDiagnosticTerminalEpoch = epoch
        diagnosticEvent(epoch, MeetingDiagnosticEvent.StartupTerminal, stage, outcome, error)
    }

    private fun recordSettledStartup(epoch: Long, snapshot: SessionLifecycleSnapshot) {
        val outcome = when (snapshot.startupOutcome) {
            StartupOutcome.Committed -> MeetingDiagnosticOutcome.Success
            StartupOutcome.DegradedPartialMedia, StartupOutcome.DegradedListenOnly -> MeetingDiagnosticOutcome.Degraded
            else -> return
        }
        recordStartupTerminal(epoch, MeetingDiagnosticStage.StartingMedia, outcome)
    }

    private fun finishReconnectDiagnostic(
        epoch: Long, outcome: MeetingDiagnosticOutcome, error: MeetingDiagnosticError? = null
    ) {
        if (!reconnectDiagnosticPending) return
        reconnectDiagnosticPending = false
        diagnosticEvent(epoch, MeetingDiagnosticEvent.ReconnectTerminal, MeetingDiagnosticStage.Reconnecting,
            outcome, error, revision = reconnectDiagnosticRevision)
    }

    private fun finishShareDiagnostic(
        stage: MeetingDiagnosticStage, outcome: MeetingDiagnosticOutcome, error: MeetingDiagnosticError? = null
    ) {
        val (epoch, revision) = pendingShareDiagnostic ?: return
        pendingShareDiagnostic = null
        diagnosticEvent(epoch, MeetingDiagnosticEvent.ShareTerminal, stage, outcome, error, revision)
    }

    private fun isFatalEncryptionError(status: Int, detail: String?): Boolean {
        if (!mutableUiState.value.e2eeEnabled) return false
        if (status == KernelV1.STATUS_E2EE_UNAVAILABLE || status == KernelV1.STATUS_E2EE_FAILED) {
            return true
        }
        val msg = detail.orEmpty()
        return msg.contains("e2ee", ignoreCase = true) ||
            msg.contains("encrypt", ignoreCase = true) ||
            msg.contains("key", ignoreCase = true)
    }

    private fun buildDegradedBannerMessage(snap: SessionLifecycleSnapshot): String {
        if (snap.startupOutcome == StartupOutcome.DegradedListenOnly) {
            return AppStrings.get(S.media_startup_degraded_listen_only)
        }
        val reasons = listOfNotNull(startupAudioFailureReason, startupVideoFailureReason)
        return if (reasons.isNotEmpty()) {
            val joined = reasons.joinToString(AppStrings.get(S.media_startup_reason_separator))
            AppStrings.get(S.media_startup_degraded_with_reasons, joined)
        } else {
            AppStrings.get(S.media_startup_degraded_partial)
        }
    }

    private fun projectLifecycleSnapshot(snap: SessionLifecycleSnapshot, bannerOverride: String? = null) {
        mutableUiState.update { st ->
            st.copy(
                startupPhase = mapLifecyclePhase(snap.phase),
                startupOutcome = snap.startupOutcome,
                audioStartupState = snap.audioState,
                videoStartupState = snap.videoState,
                startupCommitted = snap.startupCommitted,
                operationalReady = snap.operationalReady,
                bannerMessage = bannerOverride ?: st.bannerMessage
            )
        }
    }

    private fun rollbackStartupLocked(
        expectedEpoch: Long,
        reason: String,
        error: MeetingDiagnosticError = MeetingDiagnosticError.LocalMediaFailed
    ) {
        if (expectedEpoch != generation || startupRollbackInFlight) return
        startupRollbackInFlight = true
        startupAudioOpRev = 0L
        startupVideoOpRev = 0L
        startupAudioResolved = true
        startupVideoResolved = true
        bannerIsStartupMediaDegraded = false
        clearPendingStartupPermissionsLocked()
        val endedId = mutableUiState.value.meetingId
        CohavoraLog.warn(E2E_LOG_TAG, "Room", "rollbackStartupLocked epoch=$expectedEpoch error=${error.name}")
        val snap = lifecycle.snapshot()
        val stage = when (error) {
            MeetingDiagnosticError.RuntimeUnavailable, MeetingDiagnosticError.CreateRoomFailed,
            MeetingDiagnosticError.EncryptionSetupFailed -> MeetingDiagnosticStage.StartingRoom
            MeetingDiagnosticError.ConnectFailed -> MeetingDiagnosticStage.ConnectingRoom
            else -> if (snap.phase == SessionLifecyclePhase.ConnectingRoom) MeetingDiagnosticStage.StartingRoom
                else MeetingDiagnosticStage.StartingMedia
        }
        if (snap.phase == SessionLifecyclePhase.ConnectingRoom) {
            diagnosticEvent(expectedEpoch, MeetingDiagnosticEvent.ConnectTerminal, stage,
                MeetingDiagnosticOutcome.Failure, error)
        }
        recordStartupTerminal(expectedEpoch, stage, MeetingDiagnosticOutcome.Failure, error)
        finishReconnectDiagnostic(expectedEpoch, MeetingDiagnosticOutcome.Failure, error)
        if (snap.sessionGeneration == expectedEpoch) {
            if (snap.phase == SessionLifecyclePhase.ConnectingRoom) {
                lifecycle.onConnectFailed(expectedEpoch)
            } else if (snap.phase != SessionLifecyclePhase.RollingBack &&
                snap.phase != SessionLifecyclePhase.Leaving &&
                snap.phase != SessionLifecyclePhase.Idle &&
                snap.phase != SessionLifecyclePhase.Failed
            ) {
                lifecycle.onCancelOrLeave(expectedEpoch)
            }
        }
        cleanupCurrentSession(keepRuntime = true)
        val terminal = lifecycle.completeTeardown(expectedEpoch).snapshot
        logLifecycle(expectedEpoch, "rollback", terminal)
        mutableUiState.update {
            MeetingRoomUiState(
                startupPhase = mapLifecyclePhase(terminal.phase),
                startupOutcome = terminal.startupOutcome,
                audioStartupState = terminal.audioState,
                videoStartupState = terminal.videoState,
                startupCommitted = terminal.startupCommitted,
                operationalReady = terminal.operationalReady,
                connectionState = RoomConnectionBannerState.Idle,
                bannerMessage = reason,
                rendererMetrics = videoRenderRouter.metrics.value,
                assistant = meetingAssistant.currentUiSnapshot(),
            )
        }
        mutableSessionEnded.tryEmit(endedId to reason)
    }

    private fun reportTrackStartupResultLocked(
        expectedEpoch: Long,
        track: LifecycleTrackKind,
        result: TrackStartupState,
        failureReason: String? = null,
        fatalEncryptionError: Boolean = false,
        liveRoomToCleanup: Long = 0L,
        liveAudioSrcToCleanup: Long = 0L,
        liveVideoSrcToCleanup: Long = 0L,
        liveTrackSidToCleanup: String = ""
    ) {
        val tr = lifecycle.onTrackStartupResult(expectedEpoch, track, result, fatalEncryptionError)
        if (!tr.accepted) {
            if ((tr.actions and SessionLifecycleActions.CLEANUP_LATE_TRACK) != 0L &&
                liveRoomToCleanup != 0L &&
                roomHandle == liveRoomToCleanup
            ) {
                if (liveAudioSrcToCleanup != 0L) {
                    runCatchingLogged(E2E_LOG_TAG, "cleanup_late_audio_track") { api.setLocalAudioMuted(liveRoomToCleanup, liveAudioSrcToCleanup, true) { _, _ -> } }
                }
                if (liveVideoSrcToCleanup != 0L) {
                    runCatchingLogged(E2E_LOG_TAG, "cleanup_late_video_track") { api.setLocalVideoMuted(liveRoomToCleanup, liveVideoSrcToCleanup, true) { _, _ -> } }
                } else if (liveTrackSidToCleanup.isNotEmpty()) {
                    runCatchingLogged(E2E_LOG_TAG, "cleanup_late_track_sid") { api.setLocalTrackMuted(liveRoomToCleanup, liveTrackSidToCleanup, true) { _, _ -> } }
                }
            }
            logLifecycle(expectedEpoch, "late_${track.name}_${result.name}", tr.snapshot)
            return
        }

        if (track == LifecycleTrackKind.Audio) {
            startupAudioOpRev = 0L
            startupAudioResolved = true
            if (failureReason != null) startupAudioFailureReason = failureReason
        } else {
            startupVideoOpRev = 0L
            startupVideoResolved = true
            if (failureReason != null) startupVideoFailureReason = failureReason
        }

        if ((tr.actions and SessionLifecycleActions.ROLLBACK_ROOM) != 0L) {
            rollbackStartupLocked(expectedEpoch, failureReason ?: AppStrings.get(S.media_startup_required_media_or_e2ee_failed))
            return
        }

        val banner = if ((tr.actions and SessionLifecycleActions.NOTIFY_DEGRADED) != 0L) {
            val stNow = mutableUiState.value
            if (tr.snapshot.startupOutcome == StartupOutcome.DegradedListenOnly &&
                (stNow.micEnabled || stNow.camEnabled)
            ) {
                null
            } else {
                bannerIsStartupMediaDegraded = true
                buildDegradedBannerMessage(tr.snapshot)
            }
        } else {
            null
        }
        projectLifecycleSnapshot(tr.snapshot, banner)
        if ((tr.actions and (SessionLifecycleActions.NOTIFY_OPERATIONAL_READY or SessionLifecycleActions.NOTIFY_DEGRADED)) != 0L) {
            recordSettledStartup(expectedEpoch, tr.snapshot)
            logLifecycle(expectedEpoch, "startup_settled", tr.snapshot)
        } else {
            logLifecycle(expectedEpoch, "track_${track.name}_${result.name}", tr.snapshot)
        }
    }

    private var pendingShareStartup: ((Boolean) -> Unit)? = null
    private var pendingShareProjection: MediaProjection? = null
    private var pendingShareStartupTimeout: ScheduledFuture<*>? = null
    private var pendingShareDiagnostic: Pair<Long, Long>? = null
    private var screenShareRevision = 0L

    private fun stopScreenShareLocked() {
        finishShareDiagnostic(MeetingDiagnosticStage.InMeeting, MeetingDiagnosticOutcome.Cancelled)
        pendingShareStartupTimeout?.cancel(false)
        pendingShareStartupTimeout = null
        val startup = pendingShareStartup
        pendingShareStartup = null
        runCatchingLogged(E2E_LOG_TAG, "stop_pending_share_projection") { pendingShareProjection?.stop() }
        pendingShareProjection = null
        ++screenShareRevision
        ++screenAudioRevision
        if (generation != 0L && mediaIntent.snapshot().shareActive) {
            mediaIntent.onShareStopped(generation)
        }
        runCatchingLogged(E2E_LOG_TAG, "stop_screen_share_manager") { screenShareManager?.stop() }
        val room = roomHandle
        if (room != 0L) {
            if (screenVideoPublishedSid.isNotEmpty()) {
                val sid = screenVideoPublishedSid
                screenVideoPublishedSid = ""
                runCatchingLogged(E2E_LOG_TAG, "unpublish_screen_video") { api.unpublishTrack(room, sid) { _, _ -> } }
            }
            if (screenAudioPublishedSid.isNotEmpty()) {
                val sid = screenAudioPublishedSid
                screenAudioPublishedSid = ""
                runCatchingLogged(E2E_LOG_TAG, "unpublish_screen_audio_stop") { api.unpublishTrack(room, sid) { _, _ -> } }
            }
        } else {
            screenVideoPublishedSid = ""
            screenAudioPublishedSid = ""
        }
        if (screenVideoSource != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "destroy_screen_video_source") { api.destroyVideoSource(screenVideoSource) }
            screenVideoSource = 0L
        }
        if (screenAudioSource != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "destroy_screen_audio_source_stop") { api.destroyAudioSource(screenAudioSource) }
            screenAudioSource = 0L
        }
        syncAnnotationSource()
        AnnotationSyncBus.setVectorOnlyShare(false)
        startup?.invoke(false)
    }

    private fun startSystemNetworkHints(epoch: Long) {
        val context = appContextForScreen ?: return
        if (api !== NativeKernelRoomApi || systemNetworkMonitor != null) return
        lateinit var monitor: SystemNetworkMonitor
        monitor = SystemNetworkMonitor(context, owner) { hint ->
            if (generation == epoch && systemNetworkMonitor === monitor && !closed.get()) {
                systemNetworkHintTimer?.cancel(false)
                mutableUiState.update { it.copy(systemNetworkHint = hint) }
                systemNetworkHintTimer = if (hint == SystemNetworkHint.Missing) null else owner.schedule({
                    if (generation == epoch && systemNetworkMonitor === monitor && !closed.get())
                        mutableUiState.update { it.copy(systemNetworkHint = SystemNetworkHint.None) }
                }, 3000L, TimeUnit.MILLISECONDS)
            }
        }
        if (monitor.start()) systemNetworkMonitor = monitor
        else monitor.close()
    }

    private fun stopSystemNetworkHints() {
        systemNetworkMonitor?.close()
        systemNetworkMonitor = null
        systemNetworkHintTimer?.cancel(false)
        systemNetworkHintTimer = null
        if (mutableUiState.value.systemNetworkHint != SystemNetworkHint.None)
            mutableUiState.update { it.copy(systemNetworkHint = SystemNetworkHint.None) }
    }

    private fun cleanupCurrentSession(keepRuntime: Boolean) {
        bannerIsStartupMediaDegraded = false
        clearPendingStartupPermissionsLocked()
        speechTranscriptCoordinator.cleanupSessionLocked()
        resetMeetingAssistantLocked()
        micTrackSid = ""
        stopSystemNetworkHints()
        annotationSource = null
        annotationReceived.clear()
        visibleRemoteSurfaces.clear()
        AnnotationSyncBus.resetToDefaultForMeeting(clearStrokes = true)
        if (roomHandle != 0L && mutableUiState.value.connectionState == RoomConnectionBannerState.Connected) {
            runCatchingLogged(E2E_LOG_TAG, "stop_rc_cleanup") { remoteControlController.stop(null) }
        }
        remoteControlController.resetSilently()
        remoteControlTickTask?.cancel(false)
        remoteControlTickTask = null
        if (localRecorder.isActive()) {
            runCatchingLogged(E2E_LOG_TAG, "stop_rec_cleanup") { localRecorder.stop() }
        }
        finishReconnectDiagnostic(generation, MeetingDiagnosticOutcome.Cancelled)
        ++generation
        ++micRevision
        ++camRevision
        startupAudioOpRev = 0L
        startupVideoOpRev = 0L
        startupAudioResolved = true
        startupVideoResolved = true
        startupAudioFailureReason = null
        startupVideoFailureReason = null
        speakingRefreshTask?.cancel(false)
        speakingRefreshTask = null
        tickerTask?.cancel(false)
        tickerTask = null
        frameTraceWarmupTask?.cancel(false)
        frameTraceWarmupTask = null
        mutableFrameTraceSnapshot.value = null
        attachmentSendTask?.cancel(false)
        attachmentSendTask = null
        val cancelledAttachmentIds = ArrayList<String>().apply {
            addAll(attachmentCoordinator.resetOnLeave())
            addAll(pendingInboundDiskSaves)
        }
        pendingInboundDiskSaves.clear()
        activePeerIncarnations.clear()
        reconnectRetiredPeers.clear()
        attachmentReconnectGeneration = 0L
        encryptionRevision = 0L
        if (cancelledAttachmentIds.isNotEmpty()) {
            val idSet = cancelledAttachmentIds.toHashSet()
            mutableUiState.update { state ->
                state.copy(
                    chatMessages = state.chatMessages.map { msg ->
                        if (msg.id in idSet &&
                            (msg.transferStatus == ChatTransferStatus.Sending || msg.transferStatus == ChatTransferStatus.Receiving)
                        ) {
                            msg.copy(transferStatus = ChatTransferStatus.Cancelled, failureReason = AppStrings.get(S.media_chat_att_left_meeting))
                        } else msg
                    }
                )
            }
        }
        scheduleClearAttachmentCacheDir()
        leaveTimeoutTask?.cancel(false)
        leaveTimeoutTask = null
        statsTickCounter = 0L
        ++qosConnectionEpoch
        hasStatsSample = false
        lastStatsSampleMonoNanos = 0L
        qosTracker.reset()
        mutableLiveTicker.value = MeetingLiveTickerUi()
        audioInterruptedBySystem = false
        desiredSpeakerMuted = false
        preferredAudioRoute = AudioRoute.SystemDefault
        mediaIntent.reset()

        stopScreenShareLocked()
        stopLocalMediaCapturers()
        clearRemoteAudio()
        videoRenderRouter.bindEpoch(null)
        videoRenderRouter.setPresentationReporter(null)
        runCatchingLogged(E2E_LOG_TAG, "abandon_audio_focus") { audioFocusAbandoner() }
        runCatchingLogged(E2E_LOG_TAG, "stop_audio_hotplug") { audioHotplugStopper() }
        runCatchingLogged(E2E_LOG_TAG, "release_audio_route") { audioRouteReleaser() }

        if (danmakuPollConfigured) {
            runCatchingLogged(E2E_LOG_TAG, "retire_danmaku_poll") { danmakuPollController.retire() }
            danmakuPollConfigured = false
        }
        localCohostIdentities = emptySet()
        if (api === NativeKernelRoomApi) {
            runCatchingLogged(E2E_LOG_TAG, "retire_media_effects") { mediaEffectsController.retire() }
        }
        if (roomHandle != 0L) {
            whiteboardCoordinator.retireOnRoomDestroy(roomHandle)
            synchronized(statsLifetimeLock) {
                runCatchingLogged(E2E_LOG_TAG, "destroy_room") { api.destroyRoom(roomHandle) }
                roomHandle = 0L
            }
        }
        whiteboardCoordinator.resetState()
        if (audioSource != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "destroy_audio_source") { api.destroyAudioSource(audioSource) }
            audioSource = 0L
        }
        if (videoSource != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "destroy_video_source") { api.destroyVideoSource(videoSource) }
            videoSource = 0L
        }
        audioPublished = false
        videoPublished = false
        videoTrackSid = ""
        localIdentity = ""
        activeRoomSid = ""
        nativeRoomGeneration = 0L
        lastChatSeq = 0L
        chatDisplayOrderCounter = 0L
        remoteChatCounter = 0L
        pendingMicDesiredAfterBusy = null
        pendingCamDesiredAfterBusy = null
        if (textDedupHandle != 0L) {
            ChatAttachmentNative.nativeTextDedupClear(textDedupHandle)
        }
        participantNameResolver = { null }
        lastSnapshotParticipants = emptyArray()
        resolvedFallbackNames.clear()
        publishedRemoteTracks.clear()
        remoteVideoTracks.clear()
        remoteAudioTracks.clear()
        remoteVideoTrackGenerations.clear()
        remoteAudioTrackGenerations.clear()
        reconnectPreviousNativeGeneration = 0L
        synchronized(remoteSpeakingUntilMs) {
            speakingEpoch = null
            remoteSpeakingUntilMs.clear()
        }
        remoteHandRaised.clear()
        remoteMediaPlanEnabled = false
        lastCatalogGeneration = 0L
        lastCatalogRevision = 0L
        viewportViewRevision = 0L
        val preservedW = lastUiViewportIntent.stageWidthDp
        val preservedH = lastUiViewportIntent.stageHeightDp
        val preservedDpr = lastUiViewportIntent.devicePixelRatio
        lastUiViewportIntent = ViewportIntentUi(
            pageSize = MeetingStageSelector.resolveGridPageSize(minOf(preservedW, preservedH)),
            stageWidthDp = preservedW,
            stageHeightDp = preservedH,
            devicePixelRatio = preservedDpr
        )
        lastSubmittedKernelPayload = null
        lastConfiguredMediaBudget = null
        routeShowsVideo = true
        mutableUiState.update {
            it.copy(
                remoteMediaPlan = RemoteMediaPlanStatusUi(),
                subscribedVideoTrackKeys = emptySet(),
                renderedVideoTrackKeys = emptySet(),
                localIsHost = false,
                allMutedByHost = false,
                spotlightParticipantId = null
            )
        }

        if (!keepRuntime && runtimeHandle != 0L) {
            runCatchingLogged(E2E_LOG_TAG, "shutdown_runtime") { api.shutdownRuntime(runtimeHandle) }
            runtimeHandle = 0L
        }
    }

    fun updateCodecPreference(pref: VideoCodecPreference) = post {
        val changed = activeCodecPref != pref
        activeCodecPref = pref
        applyCodecPreference(pref)
        if (changed && roomHandle != 0L && (videoPublished || screenVideoPublishedSid.isNotEmpty())) {
            mutableUiState.update {
                it.copy(bannerMessage = AppStrings.get(S.media_codec_pref_switched_banner, pref.label))
            }
        }
    }

    private fun resolveVideoCodecName(
        pref: VideoCodecPreference,
        e2eeEnabled: Boolean = mutableUiState.value.e2eeEnabled
    ): String = when (pref) {
        VideoCodecPreference.H264Hardware -> "h264"
        VideoCodecPreference.HevcPowerSave -> if (e2eeEnabled) "h264" else "h265"
        VideoCodecPreference.Av1Fallback -> "vp8"
    }

    private fun applyCodecPreference(pref: VideoCodecPreference) {
        val value = when (pref) {
            VideoCodecPreference.Av1Fallback -> "software"
            else -> "auto"
        }
        runCatchingLogged(E2E_LOG_TAG, "set_encoder_preference") { api.setEncoderPreference(value) }
    }

    /**
     * Controlled in-meeting shared key recovery: takes effect only in a connected active E2EE room when the native Room generation matches, and zeroes the key buffer immediately upon completion.
     */
    fun recoverEncryptionKey(keyBytes: ByteArray, onResult: ((Boolean) -> Unit)? = null) {
        val localCopy = keyBytes.copyOf()
        keyBytes.fill(0)
        val submitted = submitTask {
            try {
                performRecoverEncryptionKeyLocked(localCopy, onResult)
            } finally {
                localCopy.fill(0)
            }
        }
        if (!submitted) {
            localCopy.fill(0)
            onResult?.invoke(false)
        }
    }

    @OptIn(kotlinx.coroutines.ExperimentalCoroutinesApi::class)
    suspend fun createInviteKeyForActiveRoom(): Long = withTimeoutOrNull(3_000) {
        suspendCancellableCoroutine<Long> { continuation ->
            val submitted = submitTask {
                val handle = if (roomHandle != 0L && mutableUiState.value.e2eeEnabled) {
                    KernelV1.createInviteKey(roomHandle, null)
                } else 0L
                continuation.resume(handle) { if (handle != 0L) KernelV1.destroyInviteKey(handle) }
            }
            if (!submitted) continuation.resume(0L) {}
        }
    } ?: 0L

    private fun performRecoverEncryptionKeyLocked(keyBytes: ByteArray, onResult: ((Boolean) -> Unit)?) {
        val st = mutableUiState.value
        val activeGen = nativeRoomGeneration
        val handle = roomHandle
        if (closed.get() || !st.e2eeEnabled ||
            st.connectionState != RoomConnectionBannerState.Connected ||
            handle == 0L || activeGen <= 0L || keyBytes.isEmpty()
        ) {
            DiagnosticEventRingBuffer.record(
                "Room",
                "WARN",
                "recoverKey rejected state=${st.connectionState} e2ee=${st.e2eeEnabled} gen=$activeGen"
            )
            if (st.e2eeEnabled) {
                mutableUiState.update {
                    it.copy(bannerMessage = AppStrings.get(S.media_e2ee_recover_invalid_state))
                }
            }
            onResult?.invoke(false)
            return
        }
        attachmentSendTask?.cancel(false)
        attachmentSendTask = null
        val cancelledForEnc = ArrayList<String>().apply {
            addAll(attachmentCoordinator.onEncryptionChanged())
            addAll(pendingInboundDiskSaves)
        }
        pendingInboundDiskSaves.clear()
        ++encryptionRevision
        if (textDedupHandle != 0L) {
            ChatAttachmentNative.nativeTextDedupClear(textDedupHandle)
        }
        if (cancelledForEnc.isNotEmpty()) {
            val idSet = cancelledForEnc.toHashSet()
            mutableUiState.update { state ->
                state.copy(
                    chatMessages = state.chatMessages.map { msg ->
                        if (msg.id in idSet &&
                            (msg.transferStatus == ChatTransferStatus.Sending || msg.transferStatus == ChatTransferStatus.Receiving)
                        ) {
                            msg.copy(transferStatus = ChatTransferStatus.Failed, failureReason = AppStrings.get(S.media_chat_att_encryption_changed))
                        } else msg
                    }
                )
            }
        }
        val status = runCatchingLogged(E2E_LOG_TAG, "recover_e2ee_shared_key") {
            api.recoverE2eeSharedKey(handle, keyBytes, activeGen)
        }.getOrDefault(-1)
        if (status == 0) {
            CohavoraLog.i(E2E_LOG_TAG, "Room", "recoverKey ok meetingRef=${CohavoraLog.ref(st.meetingId)} gen=$activeGen")
            DiagnosticEventRingBuffer.record("Room", "INFO", "recoverKey ok gen=$activeGen")
            mutableUiState.update {
                it.copy(
                    e2eeStatusLabel = AppStrings.get(S.media_e2ee_recover_installed_label),
                    bannerMessage = AppStrings.get(S.media_e2ee_recover_installed_banner)
                )
            }
            onResult?.invoke(true)
        } else {
            CohavoraLog.warn(E2E_LOG_TAG, "Room", "recoverKey failed meetingRef=${CohavoraLog.ref(st.meetingId)} status=$status")
            DiagnosticEventRingBuffer.record("Room", "WARN", "recoverKey failed status=$status gen=$activeGen")
            mutableUiState.update {
                it.copy(
                    e2eeStatusLabel = AppStrings.get(S.media_e2ee_recover_failed_label, status),
                    bannerMessage = AppStrings.get(S.media_e2ee_recover_failed_banner, status)
                )
            }
            onResult?.invoke(false)
        }
    }

    private fun submitTask(action: () -> Unit): Boolean {
        if (closed.get()) return false
        pendingOneShotTasks.incrementAndGet()
        val submitted = runCatchingLogged(E2E_LOG_TAG, "submit_owner_task") {
            owner.execute {
                try {
                    if (!closed.get()) action()
                } finally {
                    pendingOneShotTasks.decrementAndGet()
                }
            }
            true
        }.getOrDefault(false)
        if (!submitted) {
            pendingOneShotTasks.decrementAndGet()
        }
        return submitted
    }

    private fun post(action: () -> Unit) {
        submitTask(action)
    }

    private fun forEpoch(epoch: Long, action: () -> Unit) = post {
        if (roomHandle != 0L && generation == epoch) action()
    }

    internal fun lifecycleSnapshotForTesting(): SessionLifecycleSnapshot = lifecycle.snapshot()

    internal fun mediaIntentSnapshotForTesting(): MediaIntentSnapshot = mediaIntent.snapshot()

    internal fun onCameraHardwareAvailabilityChangedForTesting(
        available: Boolean,
        reason: String? = null
    ) = post {
        handleCameraAvailabilityLocked(generation, camRevision, available, reason)
    }

    internal fun flushOwnerForTesting(timeoutMs: Long = 2_000L): Boolean {
        if (closed.get()) return false
        repeat(16) {
            val latch = java.util.concurrent.CountDownLatch(1)
            val ok = runCatchingLogged(E2E_LOG_TAG, "flush_owner_task") {
                owner.execute { latch.countDown() }
                true
            }.getOrDefault(false)
            if (!ok || !latch.await(timeoutMs, TimeUnit.MILLISECONDS)) return false
            if (pendingOneShotTasks.get() == 0) return true
        }
        return pendingOneShotTasks.get() == 0
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        videoRenderRouter.setOnTrackSizeChangedListener(null)
        runCatchingLogged(E2E_LOG_TAG, "close_room_engine") {
            owner.execute {
                try {
                    cleanupCurrentSession(keepRuntime = false)
                    closeOwnedResources()
                } finally {
                    runCatchingLogged(E2E_LOG_TAG, "close_danmaku_poll") { danmakuPollController.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_media_effects") { mediaEffectsController.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_speech_transcript") { speechTranscriptCoordinator.close() }
                    if (textDedupHandle != 0L) {
                        runCatchingLogged(E2E_LOG_TAG, "destroy_text_dedup") { ChatAttachmentNative.nativeTextDedupDestroy(textDedupHandle) }
                        textDedupHandle = 0L
                    }
                    runCatchingLogged(E2E_LOG_TAG, "close_attachment_coord") { attachmentCoordinator.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_lifecycle") { lifecycle.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_media_intent") { mediaIntent.close() }
                    owner.shutdown()
                    statsExecutor.shutdownNow()
                    attachmentIoExecutor.shutdownNow()
                }
            }
        }
    }

    private inner class KernelEventsBridge(private val epoch: Long) : KernelV1.Events {
        override fun onConnectionStateChanged(state: Int) = forEpoch(epoch) {
            when (state) {
                CONN_CONNECTED -> handleConnected(epoch)
                CONN_RECONNECTING -> handleReconnecting(epoch)
            }
        }

        override fun onConnected() = forEpoch(epoch) {
            handleConnected(epoch)
        }

        override fun onDisconnected(reasonCode: Int, safeDetail: String?) = forEpoch(epoch) {
            val cur = mutableUiState.value.connectionState
            val endedId = mutableUiState.value.meetingId
            CohavoraLog.i(E2E_LOG_TAG, "Room", "onDisconnected state=$cur reason=$reasonCode")
            if (startupRollbackInFlight || cur == RoomConnectionBannerState.Leaving || cur == RoomConnectionBannerState.Idle) {
                return@forEpoch
            }
            val discTr = lifecycle.onDisconnected(epoch)
            if (!discTr.accepted) {
                return@forEpoch
            }
            if (cur == RoomConnectionBannerState.Connecting) {
                diagnosticEvent(epoch, MeetingDiagnosticEvent.ConnectTerminal, MeetingDiagnosticStage.ConnectingRoom,
                    MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.Disconnected)
            }
            recordStartupTerminal(epoch, MeetingDiagnosticStage.Leaving,
                MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.Disconnected)
            finishReconnectDiagnostic(epoch, MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.Disconnected)
            diagnosticEvent(epoch, MeetingDiagnosticEvent.SessionStopped, MeetingDiagnosticStage.Leaving,
                MeetingDiagnosticOutcome.Failure, MeetingDiagnosticError.Disconnected)
            val msg = safeDetail?.takeIf { it.isNotBlank() } ?: AppStrings.get(S.media_room_disconnected_code, reasonCode)
            cleanupCurrentSession(keepRuntime = true)
            val terminal = lifecycle.completeTeardown(epoch).snapshot
            logLifecycle(epoch, "disconnected", terminal)
            mutableUiState.value = MeetingRoomUiState(
                startupPhase = mapLifecyclePhase(terminal.phase),
                startupOutcome = terminal.startupOutcome,
                audioStartupState = terminal.audioState,
                videoStartupState = terminal.videoState,
                startupCommitted = terminal.startupCommitted,
                operationalReady = terminal.operationalReady,
                bannerMessage = msg,
                rendererMetrics = videoRenderRouter.metrics.value,
                assistant = meetingAssistant.currentUiSnapshot(),
            )
            mutableSessionEnded.tryEmit(endedId to msg)
        }

        override fun onReconnecting() = forEpoch(epoch) {
            handleReconnecting(epoch)
        }

        override fun onReconnected() = forEpoch(epoch) {
            handleConnected(epoch)
        }

        override fun onError(status: Int, safeDetail: String?) = forEpoch(epoch) {
            CohavoraLog.warn(E2E_LOG_TAG, "Room", "onError status=$status")
            if (!safeDetail.isNullOrBlank()) {
                mutableUiState.update { it.copy(bannerMessage = safeDetail) }
            }
        }

        override fun onSubscribed(participant: String, sid: String, kind: Int, source: Int) = forEpoch(epoch) {
            CohavoraLog.i(E2E_LOG_TAG, "Room", "onSubscribed participantRef=${CohavoraLog.ref(participant)} trackRef=${CohavoraLog.ref(sid)} kind=$kind source=$source")
            val trackKey = "$participant:$sid"
            val liveGen = if (roomHandle != 0L) {
                runCatchingLogged(E2E_LOG_TAG, "read_room_gen_subscribed") { api.roomSessionGeneration(roomHandle) }.getOrDefault(0L)
            } else {
                0L
            }
            val trackGen = if (liveGen > 0L) liveGen else nativeRoomGeneration
            when (kind) {
                TRACK_KIND_VIDEO -> {
                    val map = remoteVideoTracks.getOrPut(participant) { LinkedHashMap() }
                    map[sid] = source
                    remoteVideoTrackGenerations[trackKey] = trackGen
                }
                TRACK_KIND_AUDIO -> {
                    val set = remoteAudioTracks.getOrPut(participant) { LinkedHashSet() }
                    set.add(sid)
                    remoteAudioTrackGenerations[trackKey] = trackGen
                    if (source == TRACK_SOURCE_MICROPHONE) speechTranscriptCoordinator.onRemoteAudioSubscribed(participant, sid)
                }
            }
            refreshRoster()
        }

        override fun onUnsubscribed(participant: String, sid: String, kind: Int) = forEpoch(epoch) {
            CohavoraLog.i(E2E_LOG_TAG, "Room", "onUnsubscribed participantRef=${CohavoraLog.ref(participant)} trackRef=${CohavoraLog.ref(sid)} kind=$kind")
            val trackKey = "$participant:$sid"
            when (kind) {
                TRACK_KIND_VIDEO -> {
                    remoteVideoTracks[participant]?.remove(sid)
                    remoteVideoTrackGenerations.remove(trackKey)
                    if (remoteVideoTracks[participant]?.isEmpty() == true) {
                        remoteVideoTracks.remove(participant)
                    }
                    mutableUiState.update { st ->
                        if (trackKey in st.renderedVideoTrackKeys) st.copy(renderedVideoTrackKeys = st.renderedVideoTrackKeys - trackKey)
                        else st
                    }
                }
                TRACK_KIND_AUDIO -> {
                    speechTranscriptCoordinator.onRemoteAudioUnsubscribed(participant, sid)
                    remoteAudioTracks[participant]?.remove(sid)
                    remoteAudioTrackGenerations.remove(trackKey)
                    if (remoteAudioTracks[participant]?.isEmpty() == true) {
                        remoteAudioTracks.remove(participant)
                    }
                    removeRemoteAudio(sid)
                }
            }
            refreshRoster()
        }

        override fun onVideo(participant: String, sid: String, frame: Long) {
            videoRenderRouter.offerFrame(epoch, participant, sid, frame)
        }

        override fun onAudio(participant: String, sid: String, pcm: ShortArray, sampleRate: Int, channels: Int) {
            if (generation != epoch || closed.get()) return
            speechTranscriptCoordinator.offerRemoteAudio(participant, sid, pcm, sampleRate, channels)
            enqueueRemoteAudio(sid, pcm, sampleRate, channels)
            localRecorder.feedRemotePcm(sid, pcm, sampleRate, channels)
            // Audio callbacks only extend deadlines. The owner publishes highlights in batches.
            var peak = 0
            val step = maxOf(1, pcm.size / 32)
            var idx = 0
            while (idx < pcm.size) {
                val v = abs(pcm[idx].toInt())
                if (v > peak) peak = v
                idx += step
            }
            if (peak > 800) {
                extendRemoteSpeakingWindow(epoch, participant)
            }
        }

        override fun onRemoteVoiceActivity(participant: String, sid: String, speaking: Boolean) {
            if (!speaking || generation != epoch || closed.get()) return
            extendRemoteSpeakingWindow(epoch, participant)
        }

        private fun applyStreamOperateModeration(op: MeetingModerationCodec.StreamOperateEvent) {
            val st = mutableUiState.value
            val notSelf = op.operatorUserId != localIdentity
            val notices = ArrayList<String>(2)
            if (op.microphoneOnEntry == false) {
                val wasActive = st.micEnabled || st.micBusy
                setMicrophoneLocked(false, generation, fromStartup = false)
                if (wasActive && notSelf) {
                    notices.add(AppStrings.get(S.media_mod_host_muted_mic))
                }
            } else if (op.microphoneOnEntry == true && !st.micEnabled && notSelf) {
                notices.add(AppStrings.get(S.media_mod_host_requested_mic))
            }
            if (op.cameraOnEntry == false) {
                val wasActive = st.camEnabled || st.camBusy
                setCameraLocked(false, generation, fromStartup = false)
                if (wasActive && notSelf) {
                    notices.add(AppStrings.get(S.media_mod_host_disabled_cam))
                }
            } else if (op.cameraOnEntry == true && !st.camEnabled && notSelf) {
                notices.add(AppStrings.get(S.media_mod_host_requested_cam))
            }
            if (notices.isNotEmpty()) {
                mutableUiState.update { it.copy(bannerMessage = notices.joinToString(" ")) }
            }
        }

        override fun onPacket(origin: Int, participant: String, topic: String, payload: ByteArray) = forEpoch(epoch) {
            val cleanTopic = topic.trim()
            val effectiveHost = whiteboardCoordinator.trustedWhiteboardAuthority.trim()
            if (topic == "system") {
                val server = origin == KernelV1.Events.SENDER_SERVER && participant.isEmpty()
                if (!server) return@forEpoch
                when (val ev = MeetingModerationCodec.decodeNotifyForLocal(payload, localIdentity)) {
                    is MeetingModerationCodec.NotifyMeetingEvent.StreamOperate -> {
                        if (ev.matchedLocal) {
                            applyStreamOperateModeration(ev.event)
                        }
                    }
                    is MeetingModerationCodec.NotifyMeetingEvent.MeetingHost -> {
                        val uid = ev.userId.trim()
                        if (uid.isNotEmpty()) {
                            when (ev.hostType) {
                                "host" -> {
                                    whiteboardCoordinator.onHostUpdated(uid)
                                    localCohostIdentities = localCohostIdentities - uid
                                    syncLocalHostStateLocked()
                                    configureOrUpdateDanmakuPollLocked()
                                    rebuildParticipants()
                                }
                                "coHost" -> {
                                    if (uid != whiteboardCoordinator.trustedWhiteboardAuthority.trim()) {
                                        localCohostIdentities = localCohostIdentities + uid
                                        syncLocalHostStateLocked()
                                        configureOrUpdateDanmakuPollLocked()
                                        rebuildParticipants()
                                    }
                                }
                                "cancelCoHost" -> {
                                    if (uid in localCohostIdentities) {
                                        localCohostIdentities = localCohostIdentities - uid
                                        syncLocalHostStateLocked()
                                        configureOrUpdateDanmakuPollLocked()
                                        rebuildParticipants()
                                    }
                                }
                            }
                        }
                    }
                    is MeetingModerationCodec.NotifyMeetingEvent.KickOff -> {
                        val isHostOrSessionKick =
                            ev.reasonCode == 1 || ev.reasonCode == 2 ||
                                (ev.reasonCode < 0 && ev.reason.isNotBlank())
                        if (ev.userId == localIdentity && isHostOrSessionKick) {
                            val disconnectReason = if (
                                ev.reasonCode < 0 ||
                                ev.reasonCode == 2 ||
                                ev.reason.contains("host", ignoreCase = true)
                            ) {
                                "PARTICIPANT_REMOVED"
                            } else {
                                ev.reason.ifBlank { "PARTICIPANT_REMOVED" }
                            }
                            leaveRoomLocked(remoteEndReason = disconnectReason)
                        }
                    }
                    null -> Unit
                }
                return@forEpoch
            }
            if (cleanTopic.isEmpty()) {
                val op = MeetingModerationCodec.decodeStreamOperateForLocal(payload, localIdentity)
                if (op != null) {
                    val server = origin == KernelV1.Events.SENDER_SERVER && participant.isEmpty()
                    val remoteOk = origin == KernelV1.Events.SENDER_REMOTE && participant.isNotEmpty()
                    if ((server || remoteOk) && MeetingModerationCodec.authorizeAction(
                            originIsServer = server,
                            senderIdentity = participant,
                            claimedOperatorId = op.operatorUserId,
                            targetIdentity = localIdentity,
                            effectiveHostId = effectiveHost,
                            coHostIds = localCohostIdentities,
                            actionKind = ProtocolNative.MOD_ACTION_STREAM_OPERATE,
                        )
                    ) {
                        applyStreamOperateModeration(op)
                    }
                    return@forEpoch
                }
            }
            if ((cleanTopic == CONTROL_TOPIC || cleanTopic == MODERATION_TOPIC ||
                    cleanTopic == AnnotationPacketCodec.SCOPED_TOPIC || cleanTopic == RemoteControlProtocol.TOPIC) &&
                (origin != KernelV1.Events.SENDER_REMOTE || participant.isBlank())) return@forEpoch
            if (cleanTopic == CONTROL_TOPIC) {
                val obj = runCatchingLogged(E2E_LOG_TAG, "parse_control_packet") { JSONObject(payload.toString(Charsets.UTF_8)) }.getOrNull() ?: return@forEpoch
                if (obj.optString("type") == "hand") {
                    remoteHandRaised[participant] = obj.optBoolean("raised", false)
                    rebuildParticipants()
                }
            } else if (cleanTopic == MODERATION_TOPIC) {
                if (participant.isBlank() || participant == localIdentity) return@forEpoch
                val handCmd = if (api === NativeKernelRoomApi) {
                    ProtocolNative.moderationDecodeHandCommand(payload, System.currentTimeMillis())
                        ?.let { runCatching { JSONObject(it) }.getOrNull() }
                } else {
                    null
                }
                if (handCmd != null) {
                    if (handCmd.optBoolean("raise")) {
                        remoteHandRaised[participant] = handCmd.optBoolean("raised")
                    } else {
                        val target = handCmd.optString("target").trim()
                        val allowed = MeetingModerationCodec.authorizeAction(
                            originIsServer = false,
                            senderIdentity = participant,
                            claimedOperatorId = participant,
                            targetIdentity = target,
                            effectiveHostId = effectiveHost,
                            coHostIds = localCohostIdentities,
                            actionKind = ProtocolNative.MOD_ACTION_LOWER_HAND,
                        )
                        if (!allowed) return@forEpoch
                        if (target.isEmpty()) {
                            if (MeetingModerationCodec.authorizeAction(
                                    false, participant, participant, localIdentity,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                )
                            ) {
                                mutableUiState.update { it.copy(handRaised = false) }
                            }
                            remoteHandRaised.keys.toList().forEach { uid ->
                                if (MeetingModerationCodec.authorizeAction(
                                        false, participant, participant, uid,
                                        effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                    )
                                ) {
                                    remoteHandRaised.remove(uid)
                                }
                            }
                        } else {
                            if (target == localIdentity) {
                                mutableUiState.update { it.copy(handRaised = false) }
                            }
                            remoteHandRaised.remove(target)
                        }
                    }
                    rebuildParticipants()
                } else {
                    val modObj = runCatchingLogged(E2E_LOG_TAG, "parse_moderation_json") {
                        JSONObject(payload.toString(Charsets.UTF_8))
                    }.getOrNull() ?: return@forEpoch
                    val cmdName = modObj.optString("command", "").trim()
                    val claimedSender = modObj.optString("senderIdentity", "").trim()
                    if (claimedSender.isNotEmpty() && claimedSender != participant) return@forEpoch
                    val target = modObj.optString("targetIdentity", "").trim()
                    when (cmdName) {
                        "mute_all" -> {
                            val senderAuthorizedForRoom = MeetingModerationCodec.authorizeAction(
                                false, participant, claimedSender, "__room__",
                                effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_UNMUTE_ALL,
                            )
                            if (!senderAuthorizedForRoom) return@forEpoch
                            mutableUiState.update { it.copy(allMutedByHost = true) }
                            val stNow = mutableUiState.value
                            val localAffected = MeetingModerationCodec.authorizeAction(
                                false, participant, claimedSender, localIdentity,
                                effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_MUTE_ALL,
                            )
                            if (localAffected && (stNow.micEnabled || stNow.micBusy)) {
                                setMicrophoneLocked(false, generation, fromStartup = false)
                                mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_mod_host_muted_mic)) }
                            }
                        }
                        "unmute_all" -> {
                            if (!MeetingModerationCodec.authorizeAction(
                                    false, participant, claimedSender, localIdentity,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_UNMUTE_ALL,
                                )
                            ) return@forEpoch
                            mutableUiState.update { it.copy(allMutedByHost = false) }
                        }
                        "mute_participant" -> {
                            if (target != localIdentity || !MeetingModerationCodec.authorizeAction(
                                    false, participant, claimedSender, localIdentity,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_MUTE_PARTICIPANT,
                                )
                            ) return@forEpoch
                            val stNow = mutableUiState.value
                            if (stNow.micEnabled || stNow.micBusy) {
                                setMicrophoneLocked(false, generation, fromStartup = false)
                                mutableUiState.update { it.copy(bannerMessage = AppStrings.get(S.media_mod_host_muted_mic)) }
                            }
                        }
                        "spotlight" -> {
                            if (!MeetingModerationCodec.authorizeAction(
                                    false, participant, claimedSender, target,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_SPOTLIGHT,
                                )
                            ) return@forEpoch
                            val nextSpot = target.takeIf { it.isNotEmpty() }
                            mutableUiState.update { it.copy(spotlightParticipantId = nextSpot) }
                        }
                        "raise_hand" -> {
                            remoteHandRaised[participant] = modObj.optBoolean("valueBool", true)
                            rebuildParticipants()
                        }
                        "lower_hand" -> {
                            if (!MeetingModerationCodec.authorizeAction(
                                    false, participant, claimedSender, target,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                )
                            ) return@forEpoch
                            if (target.isEmpty()) {
                                if (MeetingModerationCodec.authorizeAction(
                                        false, participant, claimedSender, localIdentity,
                                        effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                    )
                                ) {
                                    mutableUiState.update { it.copy(handRaised = false) }
                                }
                                remoteHandRaised.keys.toList().forEach { uid ->
                                    if (MeetingModerationCodec.authorizeAction(
                                            false, participant, claimedSender, uid,
                                            effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                        )
                                    ) {
                                        remoteHandRaised.remove(uid)
                                    }
                                }
                            } else {
                                if (target == localIdentity) {
                                    mutableUiState.update { it.copy(handRaised = false) }
                                }
                                remoteHandRaised.remove(target)
                            }
                            rebuildParticipants()
                        }
                    }
                }
            } else if (cleanTopic == AnnotationPacketCodec.SCOPED_TOPIC) {
                val (owner, sid) = syncAnnotationSource() ?: return@forEpoch
                val msg = AnnotationPacketCodec.decode(participant, payload) ?: return@forEpoch
                val key = (owner to sid) to (participant to (msg.action == AnnotationSyncAction.Laser))
                val previous = annotationReceived[key] ?: 0L
                val project = KernelV1.shouldProjectShareAnnotation(
                    owner, sid, participant, msg.shareOwner, msg.shareTrackSid, previous, msg.revision, msg.inVideo
                )
                if (project && (key in annotationReceived || annotationReceived.size < 256)) {
                    annotationReceived[key] = msg.revision
                    AnnotationSyncBus.applyRemoteMessage(msg)
                }
            } else if (cleanTopic == RemoteControlProtocol.TOPIC) {
                val senderName = speakerDisplayNameForIdentity(participant)
                remoteControlController.receive(participant, senderName, payload)
            } else if (cleanTopic in LiveTranscriptAggregator.CAPTION_TOPICS) {
                val isLocal = participant.isNotEmpty() && participant == localIdentity
                speechTranscriptCoordinator.ingestCaptionPacketLocked(participant, payload, isLocal)
            } else if (cleanTopic == WINDOWS_CHAT_TOPIC) {
                handleOpenMeetingChatPacket(participant, payload)
            } else if (cleanTopic in CHAT_TOPICS) {
                appendIncomingChat(participant, payload.toString(Charsets.UTF_8))
            }
        }

        override fun onTranscription(
            speaker: String, segmentId: String, text: String, sourceText: String,
            language: String, timestampMs: Long, isFinal: Boolean, translated: Boolean,
        ) = forEpoch(epoch) {
            speechTranscriptCoordinator.ingestNativeTranscriptionLocked(
                speaker, segmentId, text, sourceText, language, timestampMs, isFinal, translated,
                speaker.isNotEmpty() && speaker == localIdentity,
            )
        }

        override fun onText(participant: String, topic: String, streamId: String, utf8: ByteArray) = forEpoch(epoch) {
            val cleanTopic = topic.trim()
            if (cleanTopic in LiveTranscriptAggregator.CAPTION_TOPICS) {
                val isLocal = participant.isNotEmpty() && participant == localIdentity
                speechTranscriptCoordinator.ingestCaptionTextStreamLocked(participant, streamId, utf8, isLocal)
            } else if (cleanTopic in CHAT_TOPICS) {
                appendIncomingChat(participant, utf8.toString(Charsets.UTF_8))
            }
        }

        override fun onDataTrack(participant: String, sid: String, name: String, encrypted: Boolean) = Unit
        override fun onDataTrackRemoved(participant: String, sid: String) = Unit

        override fun onSipDtmf(participant: String, code: Int, digit: String) = forEpoch(epoch) {
            // Validated by active room epoch; keep tone values unlogged.
        }

        override fun onEncryption(participant: String, sid: String, state: Int) = forEpoch(epoch) {
            if (state == 1 && localIdentity.isNotEmpty() && participant.isNotEmpty()) {
                val direction = if (participant == localIdentity) "send" else "receive"
                CohavoraLog.i(E2E_LOG_TAG, "E2EE", "media cryptor ok direction=$direction")
            }
            val label = when (state) {
                1 -> AppStrings.get(S.media_e2ee_encrypted)
                2, 3, 4, 5 -> AppStrings.get(S.media_e2ee_key_error, state)
                6 -> AppStrings.get(S.media_e2ee_key_rotated)
                else -> mutableUiState.value.e2eeStatusLabel
            }
            mutableUiState.update { it.copy(e2eeStatusLabel = label) }
        }

        override fun onRpc(
            requestId: String,
            caller: String,
            method: String,
            payload: ByteArray,
            timeoutMs: Long
        ): KernelV1.RpcReply = KernelV1.RpcReply.failure(-32601, "Method not handled")

        override fun onRemoteCatalogChanged(
            roomGeneration: Long,
            catalogRevision: Long,
            publications: Array<KernelV1.RemotePublication>?
        ) = forEpoch(epoch) {
            if (!remoteMediaPlanEnabled || roomGeneration <= 0L) return@forEpoch
            val activeGen = nativeRoomGeneration
            if (activeGen > 0L && roomGeneration < activeGen) return@forEpoch
            if (roomGeneration < lastCatalogGeneration ||
                (roomGeneration == lastCatalogGeneration && catalogRevision < lastCatalogRevision)
            ) {
                return@forEpoch
            }
            if (lastCatalogGeneration in 1L until roomGeneration) {
                clearStaleRemoteTracksForGeneration(roomGeneration)
            }
            lastCatalogGeneration = roomGeneration
            lastCatalogRevision = catalogRevision
            publishedRemoteTracks.clear()
            publications?.forEach { pub ->
                if (pub.kind == TRACK_KIND_VIDEO || pub.kind == TRACK_KIND_AUDIO) {
                    val peerMap = publishedRemoteTracks.getOrPut(pub.participantIdentity) { LinkedHashMap() }
                    peerMap[pub.publicationSid] = PublishedRemoteTrack(
                        sid = pub.publicationSid,
                        kind = pub.kind,
                        source = pub.source,
                        muted = pub.muted,
                        subscriptionAllowed = pub.subscriptionAllowed,
                        mediaAvailable = pub.mediaAvailable,
                        sourceWidth = pub.sourceWidth,
                        sourceHeight = pub.sourceHeight
                    )
                }
            }
            if (mutableUiState.value.connectionState == RoomConnectionBannerState.Connected) {
                refreshRoster()
            } else {
                rebuildParticipants()
            }
        }

        override fun onRemoteMediaPlanApplied(result: KernelV1.RemoteMediaPlanResult?) = forEpoch(epoch) {
            if (result == null || !remoteMediaPlanEnabled) return@forEpoch
            val activeGen = nativeRoomGeneration
            if (result.nativeRoomGeneration > 0L && activeGen > 0L && result.nativeRoomGeneration < activeGen) {
                return@forEpoch
            }
            val selectedKeys = result.selectedVideo.map {
                "${it.participantIdentity}:${it.publicationSid}"
            }.toSet()
            mutableUiState.update {
                it.copy(
                    remoteMediaPlan = RemoteMediaPlanStatusUi(
                        enabled = true,
                        roomGeneration = result.nativeRoomGeneration,
                        catalogRevision = result.catalogRevision,
                        policyRevision = result.policyRevision,
                        viewRevision = result.viewRevision,
                        page = result.page,
                        pageCount = result.pageCount,
                        effectiveMode = result.effectiveMode,
                        accepted = result.accepted,
                        pendingReconnect = result.pendingReconnect,
                        pendingSend = result.pendingSend,
                        rejectionReason = result.rejectionReason,
                        selectedVideoTrackKeys = selectedKeys,
                        selectedAudioCount = result.selectedAudioCount
                    )
                )
            }
            CohavoraLog.i(
                E2E_LOG_TAG,
                "Room", "mediaPlan applied meetingRef=${CohavoraLog.ref(mutableUiState.value.meetingId)} gen=${result.nativeRoomGeneration} cat=${result.catalogRevision} pol=${result.policyRevision} view=${result.viewRevision} mode=${result.effectiveMode} page=${result.page}/${result.pageCount} accepted=${result.accepted} pendingRec=${result.pendingReconnect} pendingSend=${result.pendingSend} reject=${result.rejectionReason} videos=${selectedKeys.size} audios=${result.selectedAudioCount}"
            )
        }
    }

    private fun nextChatDisplayOrderLocked(): Long = ++chatDisplayOrderCounter

    private fun appendSortedChatMessages(
        existing: List<ChatMessageUi>,
        item: ChatMessageUi
    ): List<ChatMessageUi> {
        val appended = existing + item
        return if (existing.isEmpty() || item.displayOrder >= existing.last().displayOrder) {
            appended
        } else {
            appended.sortedBy { it.displayOrder }
        }
    }

    private fun ensureMediaEffectsRuntimeBoundLocked(e2eeRequired: Boolean) {
        if (api !== NativeKernelRoomApi || closed.get()) return
        if (runtimeHandle == 0L) {
            runtimeHandle = runCatchingLogged(E2E_LOG_TAG, "init_runtime_media_effects") {
                api.initRuntime(Build.VERSION.RELEASE ?: "Android", Build.MODEL ?: "Android")
            }.getOrDefault(0L)
        }
        if (runtimeHandle != 0L) {
            val modelPacksDir = appContextForScreen
                ?.let { File(it.filesDir, "model_packs").apply { mkdirs() } }
            val effectPacksDir = appContextForScreen
                ?.let { File(it.filesDir, "effect_packs").apply { mkdirs() } }
            if (!mediaEffectsController.state.value.runtimeBound) {
                val inferenceDirs = appContextForScreen
                    ?.let(NativePluginLocator::resolveInferenceRuntimeDirs)
                mediaEffectsController.bindRuntime(
                    runtimeHandle = runtimeHandle,
                    e2eeRequired = e2eeRequired,
                    packDirPath = modelPacksDir?.absolutePath ?: effectPacksDir?.absolutePath,
                    inferenceRuntimeDirs = inferenceDirs
                )
                if (modelPacksDir != null) {
                    mediaEffectsController.configureVisionPackDownload(
                        packId = MediaEffectsController.BUILTIN_VISION_EFFECT_PACK_ID,
                        downloadUrl = "https://github.com/a980374208/Cohavora/releases/latest/download/cohavora.vision.effects.litert.v1.chvpack",
                        destChvpackPath = File(modelPacksDir, "cohavora.vision.effects.litert.v1.chvpack").absolutePath
                    )
                }
                if (effectPacksDir != null) {
                    mediaEffectsController.registerPackDir(effectPacksDir.absolutePath)
                }
            } else {
                mediaEffectsController.setE2eeRequired(e2eeRequired)
            }
        }
    }

    fun ensureMediaEffectsBound() = post {
        ensureMediaEffectsRuntimeBoundLocked(e2eeRequired = mutableUiState.value.e2eeEnabled)
    }

    fun acquireSettingsPreviewVideoSource(width: Int, height: Int): Long {
        if (api !== NativeKernelRoomApi || closed.get()) return 0L
        val safeW = width.coerceAtLeast(160)
        val safeH = height.coerceAtLeast(120)
        val latch = java.util.concurrent.CountDownLatch(1)
        var createdSource = 0L
        val submitted = runCatchingLogged(E2E_LOG_TAG, "acquire_settings_preview_source") {
            owner.execute {
                try {
                    if (!closed.get()) {
                        ensureMediaEffectsRuntimeBoundLocked(e2eeRequired = mutableUiState.value.e2eeEnabled)
                        if (runtimeHandle != 0L) {
                            val src = api.createVideoSource(runtimeHandle, safeW, safeH)
                            if (src != 0L) {
                                val attached = mediaEffectsController.attachVideoSource(src)
                                if (!attached) {
                                    CohavoraLog.i(E2E_LOG_TAG, "Room", "settings preview attachVideoSource returned false")
                                }
                                createdSource = src
                            }
                        }
                    }
                } finally {
                    latch.countDown()
                }
            }
            true
        }.getOrDefault(false)
        if (!submitted) return 0L
        val completed = runCatching { latch.await(5_000L, TimeUnit.MILLISECONDS) }.getOrDefault(false)
        return if (completed) createdSource else 0L
    }

    fun releaseSettingsPreviewVideoSource(sourceHandle: Long) {
        if (sourceHandle == 0L || api !== NativeKernelRoomApi || closed.get()) return
        post {
            if (runtimeHandle == 0L) return@post
            runCatchingLogged(E2E_LOG_TAG, "detach_settings_preview_source") {
                mediaEffectsController.detachVideoSource(sourceHandle)
            }
            runCatchingLogged(E2E_LOG_TAG, "destroy_settings_preview_source") {
                api.destroyVideoSource(sourceHandle)
            }
        }
    }

    private fun parseCohostUserIdsFromRoomMetadata(metadataJson: String?): Set<String> {
        val raw = metadataJson?.trim().orEmpty()
        if (raw.isEmpty()) return emptySet()
        return MeetingModerationCodec.parseRoomAuthority(raw).coHostUserIds
    }

    private fun configureOrUpdateDanmakuPollLocked() {
        if (api !== NativeKernelRoomApi || roomHandle == 0L ||
            mutableUiState.value.connectionState != RoomConnectionBannerState.Connected
        ) {
            return
        }
        val localId = localIdentity.ifBlank {
            api.roomParticipants(roomHandle)?.firstOrNull { it.isLocal }?.identity?.takeIf { it.isNotBlank() } ?: return
        }
        val hostId = whiteboardCoordinator.trustedWhiteboardAuthority
        val isHost = hostId.isNotBlank() && hostId == localId
        val isCohost = localId in localCohostIdentities
        if (!danmakuPollConfigured) {
            danmakuPollConfigured = danmakuPollController.configure(
                roomHandle = roomHandle,
                roomSid = activeRoomSid,
                localIdentity = localId,
                localDisplayName = effectiveLocalDisplayName(),
                hostIdentity = hostId,
                localIsHost = isHost,
                localIsCohost = isCohost
            )
        } else {
            danmakuPollController.setAuthority(hostId, isCohost)
        }
    }

    private fun handleOpenMeetingChatPacket(participantIdentity: String, payload: ByteArray) {
        if (participantIdentity == localIdentity && localIdentity.isNotEmpty()) return
        val parsed = attachmentCoordinator.parsePacket(payload, localIdentity)
        when (parsed.kind) {
            ChatAttachmentNative.PKT_PLAIN_TEXT -> {
                appendIncomingChat(participantIdentity, parsed.text)
            }
            ChatAttachmentNative.PKT_CHAT_TEXT -> {
                if (parsed.isPrivate &&
                    parsed.toIdentity.isNotBlank() &&
                    localIdentity.isNotBlank() &&
                    parsed.toIdentity != localIdentity
                ) {
                    return
                }
                appendIncomingChat(
                    participantIdentity = participantIdentity,
                    rawContent = parsed.text,
                    messageIdOverride = parsed.messageId.ifEmpty { null },
                    extractJson = false,
                    wireSeq = parsed.seq,
                    isPrivate = parsed.isPrivate,
                    recipientIdentity = parsed.toIdentity
                )
            }
            ChatAttachmentNative.PKT_CHAT_RECALL -> {
                val msgId = parsed.messageId
                if (msgId.isNotEmpty() && participantIdentity.isNotBlank()) {
                    val seq = msgId.takeIf { it.startsWith("attachment-seq/") }
                        ?.substringAfter('/')?.toLongOrNull()?.takeIf { it > 0 }
                    val scopedRemoteId = if (seq == null) {
                        ChatAttachmentNative.nativeFormatRemoteUiId(participantIdentity, msgId, 0L, 0L)
                    } else {
                        null
                    }
                    var recalledAny = false
                    mutableUiState.update { state ->
                        val filtered = state.chatMessages.filterNot { entry ->
                            val authorized = ChatAttachmentNative.nativeCanRemoteRecall(
                                participantIdentity,
                                entry.isMine,
                                entry.senderIdentity
                            )
                            if (!authorized) {
                                false
                            } else if (seq != null) {
                                entry.kind != ChatMessageKind.Text && entry.attachmentSequence == seq
                            } else {
                                entry.id == msgId || (!scopedRemoteId.isNullOrEmpty() && entry.id == scopedRemoteId)
                            }
                        }
                        if (filtered.size == state.chatMessages.size) {
                            state
                        } else {
                            recalledAny = true
                            state.copy(chatMessages = filtered)
                        }
                    }
                    if (recalledAny) {
                        speechTranscriptCoordinator.refreshCopilotSummaryLocked()
                    }
                }
            }
            ChatAttachmentNative.PKT_MEDIA_RESUME -> {
                val res = attachmentCoordinator.handleMediaResume(
                    senderIdentity = participantIdentity,
                    rawBytes = payload,
                    localIdentity = localIdentity,
                    nowMs = System.currentTimeMillis()
                )
                if (res.emitUnavailable && res.destinationIdentity.isNotEmpty() && roomHandle != 0L) {
                    runCatchingLogged(E2E_LOG_TAG, "send_att_unavailable") {
                        api.sendPacket(
                            roomHandle,
                            WINDOWS_CHAT_TOPIC,
                            res.unavailableJson.toByteArray(Charsets.UTF_8),
                            true,
                            arrayOf(res.destinationIdentity)
                        )
                    }
                } else if (res.queuedReplay) {
                    startAttachmentSendLoopIfNeededLocked(generation)
                }
            }
            ChatAttachmentNative.PKT_MEDIA_START,
            ChatAttachmentNative.PKT_MEDIA_CHUNK,
            ChatAttachmentNative.PKT_MEDIA_UNAVAILABLE -> {
                val peerInfo = activePeerIncarnations[participantIdentity]
                    ?: Triple(nativeRoomGeneration, ++participantIncarnationCounter, "").also {
                        if (participantIdentity.isNotEmpty()) activePeerIncarnations[participantIdentity] = it
                    }
                val rawName = lastSnapshotParticipants
                    .firstOrNull { it.identity == participantIdentity }
                    ?.name
                val senderName = resolveParticipantName(rawName, participantIdentity, participantIdentity)
                val outcome = attachmentCoordinator.onInboundPacket(
                    coordinatorSession = generation,
                    encryptionRevision = encryptionRevision,
                    senderRoomGen = peerInfo.first,
                    senderIncarnation = peerInfo.second,
                    senderSid = peerInfo.third,
                    senderIdentity = participantIdentity,
                    senderName = senderName,
                    localIdentity = localIdentity,
                    rawBytes = payload,
                    nowMs = System.currentTimeMillis()
                )
                applyInboundAttachmentOutcomeLocked(outcome)
            }
            else -> Unit
        }
    }

    private fun startAttachmentSendLoopIfNeededLocked(epoch: Long) {
        if (attachmentSendTask != null) return
        attachmentSendTask = owner.scheduleWithFixedDelay({
            forEpoch(epoch) {
                val st = mutableUiState.value
                if (roomHandle == 0L || st.connectionState != RoomConnectionBannerState.Connected) return@forEpoch
                val activePeers = lastSnapshotParticipants.filter { !it.isLocal }.map { it.identity }
                val step = attachmentCoordinator.pollNextOutbound(
                    nowMs = System.currentTimeMillis(),
                    sctpBufferedBytes = api.reliableBufferedAmount(roomHandle).takeIf { it >= 0 } ?: return@forEpoch,
                    activePeers = activePeers
                )
                when (step.action) {
                    ChatAttachmentNative.OUTBOUND_IDLE -> {
                        attachmentSendTask?.cancel(false)
                        attachmentSendTask = null
                    }
                    ChatAttachmentNative.OUTBOUND_WAIT_BACKPRESSURE -> Unit
                    ChatAttachmentNative.OUTBOUND_SEND_REPLAY,
                    ChatAttachmentNative.OUTBOUND_SEND_PRIMARY -> {
                        val sendCode = runCatchingLogged(E2E_LOG_TAG, "send_att_outbound") {
                            api.sendPacket(
                                roomHandle,
                                WINDOWS_CHAT_TOPIC,
                                step.packetJson.toByteArray(Charsets.UTF_8),
                                true,
                                step.destinations
                            )
                        }.getOrDefault(-1)
                        if (sendCode != 0) return@forEpoch
                        attachmentCoordinator.markCurrentPacketSent(System.currentTimeMillis())
                        if (step.action == ChatAttachmentNative.OUTBOUND_SEND_PRIMARY && step.messageId.isNotEmpty()) {
                            mutableUiState.update { state ->
                                state.copy(
                                    chatMessages = state.chatMessages.map { msg ->
                                        if (msg.id == step.messageId &&
                                            msg.transferStatus == ChatTransferStatus.Sending
                                        ) {
                                            msg.copy(
                                                progress = step.progress,
                                                transferStatus = if (step.completed) ChatTransferStatus.Completed else ChatTransferStatus.Sending
                                            )
                                        } else msg
                                    }
                                )
                            }
                        }
                    }
                }
            }
        }, 20L, 20L, TimeUnit.MILLISECONDS)
    }

    private fun syncAttachmentPeersWithRosterLocked(snapshot: Array<KernelV1.RoomParticipant>) {
        val nowMs = System.currentTimeMillis()
        val currentMap = HashMap<String, KernelV1.RoomParticipant>()
        for (p in snapshot) {
            if (!p.isLocal && p.identity.isNotEmpty()) currentMap[p.identity] = p
        }
        val prevIt = activePeerIncarnations.iterator()
        while (prevIt.hasNext()) {
            val (id, oldTuple) = prevIt.next()
            val cur = currentMap[id]
            if (cur == null || oldTuple.third != cur.sid) {
                if (attachmentReconnectGeneration == 0L || nativeRoomGeneration > attachmentReconnectGeneration) {
                    val failedIds = attachmentCoordinator.cancelParticipantInbound(
                        oldTuple.first, oldTuple.second, oldTuple.third, id, nowMs
                    )
                    if (failedIds.isNotEmpty()) {
                        failInboundMessagesLocked(failedIds, AppStrings.get(S.media_chat_att_sender_left_or_session_changed))
                    }
                }
                prevIt.remove()
            }
        }
        for ((id, participant) in currentMap) {
            val peerSid = participant.sid
            val existing = activePeerIncarnations[id]
            if (existing == null || existing.first != nativeRoomGeneration || existing.third != peerSid) {
                val newInc = ++participantIncarnationCounter
                val retired = reconnectRetiredPeers[id]
                if (attachmentReconnectGeneration != 0L && peerSid.isNotEmpty() &&
                    retired != null && retired.third == peerSid &&
                    nativeRoomGeneration > attachmentReconnectGeneration
                ) {
                    attachmentCoordinator.restoreParticipantInbound(
                        retired.first, retired.second, retired.third, id,
                        nativeRoomGeneration, newInc, peerSid, nowMs
                    )
                }
                activePeerIncarnations[id] = Triple(nativeRoomGeneration, newInc, peerSid)
            }
        }
        if (attachmentReconnectGeneration != 0L && nativeRoomGeneration > attachmentReconnectGeneration) {
            attachmentReconnectGeneration = 0L
            reconnectRetiredPeers.clear()
        }
    }

    private fun tickAttachmentRecoveryLocked(force: Boolean) {
        if (roomHandle == 0L || mutableUiState.value.connectionState != RoomConnectionBannerState.Connected) return
        val activeSids = HashMap<String, String>()
        val validSenders = HashSet<String>()
        for (p in lastSnapshotParticipants) {
            if (!p.isLocal && p.identity.isNotEmpty()) {
                val peer = activePeerIncarnations[p.identity] ?: continue
                if (peer.first != nativeRoomGeneration) continue
                if (peer.third.isNotEmpty()) activeSids[p.identity] = peer.third
                validSenders.add(p.identity)
            }
        }
        val tick = attachmentCoordinator.tickInboundRecovery(
            nowMs = System.currentTimeMillis(),
            force = force,
            activePeerSids = activeSids,
            validSenderIdentities = validSenders
        )
        if (tick.failedUiIds.isNotEmpty()) {
            tick.failedUiIds.forEachIndexed { idx, uiId ->
                val code = tick.failedCodes.getOrElse(idx) { ChatAttachmentNative.FAILURE_TIMEOUT }
                failInboundMessagesLocked(listOf(uiId), attachmentFailureMessage(code))
            }
        }
        for (i in tick.resumeTargets.indices) {
            val target = tick.resumeTargets[i]
            val json = tick.resumeJsons.getOrNull(i) ?: continue
            runCatchingLogged(E2E_LOG_TAG, "send_att_resume") {
                api.sendPacket(
                    roomHandle,
                    WINDOWS_CHAT_TOPIC,
                    json.toByteArray(Charsets.UTF_8),
                    true,
                    arrayOf(target)
                )
            }
        }
    }

    private fun applyInboundAttachmentOutcomeLocked(outcome: InboundAttachmentOutcome) {
        when (outcome.status) {
            ChatAttachmentNative.INBOUND_STARTED -> {
                val kind = if (outcome.mediaType == "image") ChatMessageKind.Image else ChatMessageKind.File
                val summary = AppStrings.get(
                    if (kind == ChatMessageKind.Image) S.media_chat_image_summary else S.media_chat_file_summary,
                    outcome.fileName,
                )
                val cleanRecip = outcome.recipientIdentity.trim()
                val recipName = when {
                    cleanRecip.isEmpty() -> ""
                    cleanRecip == localIdentity -> effectiveLocalDisplayName()
                    else -> {
                        val rawName = lastSnapshotParticipants.firstOrNull { it.identity == cleanRecip }?.name
                        resolveParticipantName(rawName, cleanRecip, cleanRecip)
                    }
                }
                mutableUiState.update { state ->
                    if (state.chatMessages.any { it.id == outcome.uiTransferId }) return@update state
                    val item = ChatMessageUi(
                        id = outcome.uiTransferId,
                        senderIdentity = outcome.senderIdentity,
                        attachmentSequence = outcome.seq,
                        senderName = outcome.senderName.ifBlank { outcome.senderIdentity },
                        timeLabel = formatTimeNow(),
                        content = summary,
                        isMine = false,
                        kind = kind,
                        transferStatus = ChatTransferStatus.Receiving,
                        progress = 0,
                        fileName = outcome.fileName,
                        fileSizeBytes = outcome.totalSize,
                        fileHashHex = outcome.fileHashHex,
                        isPrivate = outcome.isPrivate,
                        displayOrder = nextChatDisplayOrderLocked(),
                        recipientIdentity = cleanRecip,
                        recipientName = recipName
                    )
                    state.copy(chatMessages = appendSortedChatMessages(state.chatMessages, item))
                }
            }
            ChatAttachmentNative.INBOUND_PROGRESS -> {
                ensureAndUpdateInboundBubbleLocked(outcome, ChatTransferStatus.Receiving, outcome.progress)
            }
            ChatAttachmentNative.INBOUND_COMPLETED -> {
                val bytes = outcome.completedBytes ?: ByteArray(0)
                if (bytes.isEmpty()) {
                    ensureAndUpdateInboundBubbleLocked(
                        outcome = outcome,
                        status = ChatTransferStatus.Failed,
                        progress = 0,
                        failureReason = AppStrings.get(S.media_chat_att_err_generic)
                    )
                    return
                }
                val epoch = generation
                val meetingIdSnapshot = mutableUiState.value.meetingId
                val targetCacheFileName = attachmentCoordinator.buildCacheFileName(
                    outcome.uiTransferId,
                    outcome.fileName
                )
                pendingInboundDiskSaves.add(outcome.uiTransferId)
                ensureAndUpdateInboundBubbleLocked(
                    outcome = outcome,
                    status = ChatTransferStatus.Receiving,
                    progress = 99
                )
                enqueueAttachmentCacheWrite(
                    epoch = epoch,
                    meetingId = meetingIdSnapshot,
                    targetFileName = targetCacheFileName,
                    bytes = bytes,
                    requirePendingInboundId = outcome.uiTransferId
                ) { savedPath ->
                    if (savedPath.isNotEmpty()) {
                        ensureAndUpdateInboundBubbleLocked(
                            outcome = outcome,
                            status = ChatTransferStatus.Completed,
                            progress = 100,
                            localFilePath = savedPath
                        )
                    } else {
                        ensureAndUpdateInboundBubbleLocked(
                            outcome = outcome,
                            status = ChatTransferStatus.Failed,
                            progress = 0,
                            localFilePath = "",
                            failureReason = AppStrings.get(S.media_chat_att_err_generic)
                        )
                    }
                }
            }
            ChatAttachmentNative.INBOUND_FAILED -> {
                val reason = attachmentFailureMessage(outcome.failureCode)
                ensureAndUpdateInboundBubbleLocked(
                    outcome = outcome,
                    status = ChatTransferStatus.Failed,
                    progress = 0,
                    failureReason = reason
                )
            }
        }
    }

    private fun ensureAndUpdateInboundBubbleLocked(
        outcome: InboundAttachmentOutcome,
        status: ChatTransferStatus,
        progress: Int,
        localFilePath: String = "",
        failureReason: String = ""
    ) {
        val kind = if (outcome.mediaType == "image") ChatMessageKind.Image else ChatMessageKind.File
        val cleanName = outcome.fileName.ifBlank { "attachment.bin" }
        val summary = AppStrings.get(
            if (kind == ChatMessageKind.Image) S.media_chat_image_summary else S.media_chat_file_summary,
            cleanName,
        )
        mutableUiState.update { state ->
            val exists = state.chatMessages.any { it.id == outcome.uiTransferId }
            val next = if (exists) {
                state.chatMessages.map { msg ->
                    if (msg.id == outcome.uiTransferId) {
                        msg.copy(
                            transferStatus = status,
                            progress = progress,
                            localFilePath = localFilePath.ifEmpty { msg.localFilePath },
                            failureReason = failureReason,
                            fileHashHex = outcome.fileHashHex.ifEmpty { msg.fileHashHex }
                        )
                    } else msg
                }
            } else {
                val item = ChatMessageUi(
                    id = outcome.uiTransferId,
                    senderIdentity = outcome.senderIdentity,
                    attachmentSequence = outcome.seq,
                    senderName = outcome.senderName.ifBlank { outcome.senderIdentity.ifBlank { AppStrings.get(S.media_participant_fallback) } },
                    timeLabel = formatTimeNow(),
                    content = summary,
                    isMine = false,
                    kind = kind,
                    transferStatus = status,
                    progress = progress,
                    fileName = cleanName,
                    fileSizeBytes = outcome.totalSize,
                    fileHashHex = outcome.fileHashHex,
                    localFilePath = localFilePath,
                    failureReason = failureReason,
                    isPrivate = outcome.isPrivate,
                    displayOrder = nextChatDisplayOrderLocked()
                )
                appendSortedChatMessages(state.chatMessages, item)
            }
            state.copy(chatMessages = next)
        }
    }

    private fun failInboundMessagesLocked(uiTransferIds: List<String>, reason: String) {
        if (uiTransferIds.isEmpty()) return
        val idSet = uiTransferIds.toHashSet()
        mutableUiState.update { state ->
            state.copy(
                chatMessages = state.chatMessages.map { msg ->
                    if (msg.id in idSet && msg.transferStatus == ChatTransferStatus.Receiving) {
                        msg.copy(transferStatus = ChatTransferStatus.Failed, failureReason = reason)
                    } else msg
                }
            )
        }
    }

    private fun attachmentFailureMessage(code: Int): String = when (code) {
        ChatAttachmentNative.FAILURE_MISSING_OR_INVALID_HASH -> AppStrings.get(S.media_chat_att_err_invalid_hash)
        ChatAttachmentNative.FAILURE_HASH_MISMATCH -> AppStrings.get(S.media_chat_att_err_hash_mismatch)
        ChatAttachmentNative.FAILURE_SIZE_MISMATCH -> AppStrings.get(S.media_chat_att_err_size_mismatch)
        ChatAttachmentNative.FAILURE_UNAVAILABLE -> AppStrings.get(S.media_chat_att_err_unavailable)
        ChatAttachmentNative.FAILURE_TIMEOUT -> AppStrings.get(S.media_chat_att_err_timeout)
        ChatAttachmentNative.FAILURE_SENDER_LEFT -> AppStrings.get(S.media_chat_att_err_sender_left)
        ChatAttachmentNative.FAILURE_CANCELLED -> AppStrings.get(S.media_chat_att_cancelled)
        ChatAttachmentNative.FAILURE_ENCRYPTION_CHANGED -> AppStrings.get(S.media_chat_att_encryption_changed)
        ChatAttachmentNative.FAILURE_DECODE_ERROR -> AppStrings.get(S.media_chat_att_err_decode)
        else -> AppStrings.get(S.media_chat_att_err_generic)
    }

    private fun enqueueAttachmentCacheWrite(
        epoch: Long,
        meetingId: String,
        targetFileName: String,
        bytes: ByteArray,
        requirePendingInboundId: String? = null,
        onCommittedOnOwner: (String) -> Unit
    ) {
        if (closed.get() || targetFileName.isEmpty()) {
            if (requirePendingInboundId != null) {
                pendingInboundDiskSaves.remove(requirePendingInboundId)
            }
            onCommittedOnOwner("")
            return
        }
        val submitted = runCatchingLogged(E2E_LOG_TAG, "submit_att_cache_write") {
            attachmentIoExecutor.execute {
                if (closed.get() || generation != epoch) {
                    return@execute
                }
                val savedPath = writeAttachmentBytesAtomicallyOnIo(meetingId, targetFileName, bytes)
                val posted = runCatching {
                    owner.execute {
                        if (closed.get() || generation != epoch) {
                            deleteStaleAttachmentFileAsync(savedPath)
                            return@execute
                        }
                        if (requirePendingInboundId != null && !pendingInboundDiskSaves.remove(requirePendingInboundId)) {
                            deleteStaleAttachmentFileAsync(savedPath)
                            return@execute
                        }
                        onCommittedOnOwner(savedPath)
                    }
                    true
                }.getOrDefault(false)
                if (!posted && savedPath.isNotEmpty()) {
                    runCatching { File(savedPath).delete() }
                }
            }
            true
        }.getOrDefault(false)
        if (!submitted) {
            if (requirePendingInboundId != null) {
                pendingInboundDiskSaves.remove(requirePendingInboundId)
            }
            onCommittedOnOwner("")
        }
    }

    private fun deleteStaleAttachmentFileAsync(path: String) {
        if (path.isEmpty()) return
        runCatching {
            attachmentIoExecutor.execute {
                runCatching { File(path).delete() }
            }
        }.onFailure {
            runCatching { File(path).delete() }
        }
    }

    private fun writeAttachmentBytesAtomicallyOnIo(
        meetingId: String,
        targetFileName: String,
        bytes: ByteArray
    ): String {
        val cacheRoot = attachmentCacheRootProvider() ?: return ""
        return runCatchingLogged(E2E_LOG_TAG, "write_att_cache_file") {
            val safeMeeting = meetingId.replace(Regex("[^a-zA-Z0-9._-]"), "_").ifBlank { "room" }
            val dir = File(cacheRoot, safeMeeting)
            if (!dir.exists() && !dir.mkdirs() && !dir.isDirectory) {
                return@runCatchingLogged ""
            }
            val customWriter = attachmentDiskWriter
            if (customWriter != null) {
                return@runCatchingLogged customWriter(dir, targetFileName, bytes)
            }
            val target = File(dir, targetFileName)
            val part = File(dir, "$targetFileName.part")
            try {
                FileOutputStream(part).use { fos ->
                    fos.write(bytes)
                    fos.flush()
                    runCatching { fos.fd.sync() }
                }
                if (!part.renameTo(target)) {
                    if (target.exists() && !target.delete()) {
                        part.delete()
                        return@runCatchingLogged ""
                    }
                    if (!part.renameTo(target)) {
                        part.delete()
                        return@runCatchingLogged ""
                    }
                }
                if (target.isFile && target.length() == bytes.size.toLong()) target.absolutePath else ""
            } catch (t: Throwable) {
                runCatching { part.delete() }
                throw t
            }
        }.getOrDefault("")
    }

    private fun scheduleClearAttachmentCacheDir() {
        runCatchingLogged(E2E_LOG_TAG, "schedule_clear_att_cache_dir") {
            attachmentIoExecutor.execute {
                runCatchingLogged(E2E_LOG_TAG, "clear_att_cache_dir") {
                    val cacheRoot = attachmentCacheRootProvider() ?: return@execute
                    cacheRoot.deleteRecursively()
                }
            }
        }
    }

    private fun appendIncomingChat(
        participantIdentity: String,
        rawContent: String,
        messageIdOverride: String? = null,
        extractJson: Boolean = true,
        wireSeq: Long = 0L,
        isPrivate: Boolean = false,
        recipientIdentity: String = ""
    ) {
        if (participantIdentity == localIdentity && localIdentity.isNotEmpty()) return
        val content = if (extractJson) {
            runCatchingLogged(E2E_LOG_TAG, "parse_incoming_chat") {
                val trimmed = rawContent.trim()
                if (trimmed.startsWith("{")) {
                    val json = JSONObject(trimmed)
                    json.optString("message").ifBlank { json.optString("text", rawContent) }
                } else {
                    rawContent
                }
            }.getOrDefault(rawContent).trim()
        } else {
            rawContent.trim()
        }
        if (content.isEmpty()) return

        val peerInfo = if (participantIdentity.isNotEmpty()) {
            activePeerIncarnations[participantIdentity]
                ?: Triple(nativeRoomGeneration, ++participantIncarnationCounter, "").also {
                    activePeerIncarnations[participantIdentity] = it
                }
        } else {
            null
        }
        val wireId = messageIdOverride.orEmpty()
        if (wireId.isNotEmpty() && textDedupHandle != 0L) {
            val admitted = ChatAttachmentNative.nativeTextDedupTryAdmit(
                textDedupHandle,
                generation,
                nativeRoomGeneration,
                peerInfo?.second ?: 0L,
                encryptionRevision,
                activeRoomSid,
                participantIdentity,
                wireId,
                System.nanoTime() / 1_000_000L
            )
            if (!admitted) {
                return
            }
        }

        val localCounter = ++remoteChatCounter
        val uiId = ChatAttachmentNative.nativeFormatRemoteUiId(
            participantIdentity,
            wireId,
            wireSeq,
            localCounter
        ).takeIf { !it.isNullOrBlank() }
            ?: if (wireId.isNotEmpty()) {
                "remote:${participantIdentity.length}:$participantIdentity:$wireId"
            } else {
                "recv:$wireSeq:$localCounter"
            }

        val rawName = lastSnapshotParticipants
            .firstOrNull { it.identity == participantIdentity }
            ?.name
        val senderName = resolveParticipantName(rawName, participantIdentity, participantIdentity)

        val cleanRecip = recipientIdentity.trim()
        val recipName = when {
            cleanRecip.isEmpty() -> ""
            cleanRecip == localIdentity -> effectiveLocalDisplayName()
            else -> {
                val rawRecipName = lastSnapshotParticipants.firstOrNull { it.identity == cleanRecip }?.name
                resolveParticipantName(rawRecipName, cleanRecip, cleanRecip)
            }
        }
        val item = ChatMessageUi(
            id = uiId,
            senderIdentity = participantIdentity,
            senderName = senderName,
            timeLabel = formatTimeNow(),
            content = content,
            isMine = false,
            isPrivate = isPrivate,
            displayOrder = nextChatDisplayOrderLocked(),
            recipientIdentity = cleanRecip,
            recipientName = recipName
        )
        mutableUiState.update { it.copy(chatMessages = appendSortedChatMessages(it.chatMessages, item)) }
        speechTranscriptCoordinator.refreshCopilotSummaryLocked()
    }

    private fun formatTimeNow(): String =
        SimpleDateFormat("HH:mm", Locale.getDefault()).format(Date())

    private fun accentForIdentity(identity: String): Long {
        val idx = abs(identity.hashCode()) % AVATAR_ACCENTS.size
        return AVATAR_ACCENTS[idx]
    }

    companion object {
        private const val E2E_LOG_TAG = "CohavoraE2E"
        private const val PLACEHOLDER_PARTICIPANT_NAME = "participant-name"
        private const val QOS_SAMPLE_LIFETIME_MS = 6_000L
        private val QOS_SAMPLE_LIFETIME_NANOS = TimeUnit.MILLISECONDS.toNanos(QOS_SAMPLE_LIFETIME_MS)

        const val LOCAL_CAMERA_KEY = "__local_camera__"
        const val WINDOWS_CHAT_TOPIC = "chat"
        const val CHAT_TOPIC = "lk.chat"
        const val CONTROL_TOPIC = "cohavora.control"
        const val MODERATION_TOPIC = "cohavora.moderation"

        private val CHAT_TOPICS = setOf("lk.chat", "")
        private val AVATAR_ACCENTS = longArrayOf(
            0xFF0969DA,
            0xFF7C3AED,
            0xFFD97706,
            0xFF0891B2,
            0xFFDC2626,
            0xFF0D7A67
        )

        private const val CONN_CONNECTED = 2
        private const val CONN_RECONNECTING = 3

        private const val TRACK_KIND_AUDIO = 1
        private const val TRACK_KIND_VIDEO = 2

        private const val TRACK_SOURCE_CAMERA = 1
        private const val TRACK_SOURCE_MICROPHONE = 2
        private const val TRACK_SOURCE_SCREEN_SHARE_VIDEO = 3
        private const val TRACK_SOURCE_SCREEN_SHARE_AUDIO = 4

        @JvmOverloads
        fun createForHostTest(
            context: Context,
            api: KernelRoomApi = NativeKernelRoomApi
        ): MeetingRoomEngine {
            val router = VideoRenderRouter()
            val recorder = LocalMeetingRecorder()
            val appCtx = context.applicationContext ?: context
            val noopCapture = object : CaptureControl {
                override fun close() {}
            }
            return MeetingRoomEngine(
                api = api,
                videoRenderRouter = router,
                audioRouteApplier = { it },
                audioRouteReleaser = {},
                permissionChecker = { false },
                micStarter = { _, _, _ -> noopCapture },
                camStarter = { _, _, _, _ -> noopCapture },
                screenShareManager = null,
                appContextForScreen = appCtx,
                closeOwnedResources = {
                    recorder.stop()
                    router.close()
                },
                localRecorder = recorder,
                systemAudioSupportedProvider = { false },
                lifecycle = NativeSessionLifecycleDriver.create(),
                mediaIntent = NativeMediaIntentDriver.create(),
            )
        }
    }
}
