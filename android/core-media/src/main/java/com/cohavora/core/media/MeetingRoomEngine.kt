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
import com.cohavora.core.model.CopilotContextChipKind
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotSessionData
import com.cohavora.core.model.CopilotSummaryUi
import com.cohavora.core.model.FrameTraceSnapshotUi
import com.cohavora.core.model.LifecycleTrackKind
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.MediaIntentActions
import com.cohavora.core.model.MediaIntentDriver
import com.cohavora.core.model.MediaIntentSnapshot
import com.cohavora.core.model.MediaPrepState
import com.cohavora.core.model.MediaInterruptReasons
import com.cohavora.core.model.MeetingDisconnectNoticeFormatter
import com.cohavora.core.model.MeetingLiveTickerUi
import com.cohavora.core.model.MeetingPipPolicy
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.MeetingAssistantUi
import com.cohavora.core.model.MeetingAssistantReadContext
import com.cohavora.core.model.MeetingSpeechMode
import com.cohavora.core.model.NetworkQualityTier
import com.cohavora.core.model.ParticipantKind
import com.cohavora.core.model.ParticipantUi
import com.cohavora.core.model.QosHistorySample
import com.cohavora.core.model.ReconnectMediaPolicy
import com.cohavora.core.model.RemoteControlUiState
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
import com.cohavora.core.model.StartupOutcome
import com.cohavora.core.model.StartupPhase
import com.cohavora.core.model.TrackStartupRequirement
import com.cohavora.core.model.TrackStartupState
import com.cohavora.core.model.VideoCodecPreference
import com.cohavora.core.model.CameraVideoPreset
import com.cohavora.core.model.VideoFrameSize
import com.cohavora.core.model.ViewportIntentUi
import com.cohavora.core.model.WhiteboardPageProjection
import com.cohavora.core.model.WhiteboardPageTarget
import com.cohavora.core.model.WhiteboardProjectionState
import com.cohavora.core.model.WhiteboardStrokeUi
import com.cohavora.kernel.AndroidTlsTrustBridge
import com.cohavora.kernel.CohavoraKernelBridge
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.KernelV1
import com.cohavora.kernel.ProtocolNative
import com.cohavora.kernel.runCatchingLogged
import java.io.File
import java.util.UUID
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.ScheduledThreadPoolExecutor
import java.util.concurrent.ThreadFactory
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicReference
import kotlinx.coroutines.flow.MutableSharedFlow
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharedFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asSharedFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.filter
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.flow.update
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
    fun setParticipantVolume(roomHandle: Long, identity: String, volume: Double): Int = 0
    fun setParticipantMuted(roomHandle: Long, identity: String, muted: Boolean): Int = 0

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
    fun hasRemoteParticipant(roomHandle: Long, identity: String, participantSid: String): Boolean =
        roomParticipants(roomHandle)?.singleOrNull { it.identity == identity && !it.isLocal }?.sid == participantSid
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

    override fun setParticipantVolume(roomHandle: Long, identity: String, volume: Double): Int =
        KernelV1.setParticipantVolume(roomHandle, identity, volume)

    override fun setParticipantMuted(roomHandle: Long, identity: String, muted: Boolean): Int =
        KernelV1.setParticipantMuted(roomHandle, identity, muted)

    override fun disconnectAsync(
        roomHandle: Long,
        onComplete: (Int, String?) -> Unit
    ): Int = CohavoraKernelBridge.nativeDisconnectAsync(roomHandle) { status, detail ->
        onComplete(status, detail)
    }

    override fun roomParticipants(roomHandle: Long): Array<KernelV1.RoomParticipant>? =
        KernelV1.roomParticipants(roomHandle)

    override fun hasRemoteParticipant(roomHandle: Long, identity: String, participantSid: String): Boolean =
        KernelV1.hasRemoteParticipant(roomHandle, identity, participantSid)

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

interface CaptureControl {
    /** Synchronous starters already own a running capture when they return. */
    fun start(onReady: () -> Unit) = onReady()
    fun setPreviewSurface(surface: Surface?, onCompleted: (() -> Unit)? = null) {
        onCompleted?.invoke()
    }
    fun setOnPreviewAspectChanged(listener: ((Float) -> Unit)?) {}
    fun setOnPreviewGeometryChanged(listener: ((CameraPreviewGeometry) -> Unit)?) {}
    fun setOnAvailabilityChanged(listener: ((available: Boolean, reason: String?) -> Unit)?) {}
    fun setProfileGuard(
        guard: (request: Long, requestedFront: Boolean, selectedFront: Boolean, size: Pair<Int, Int>) -> Boolean
    ) {}
    fun switchCamera(front: Boolean, request: Long) = switchCamera(front)
    fun switchCamera(front: Boolean) {}
    fun close()
}

/**
 * Single-logical-owner in-meeting room state engine:
 * - A single-threaded owner strand (`cohavora-room-owner`) serializes room state, startup transactions, and native handle destruction;
 * - Strictly rejects stale callbacks by generation counter;
 * - WebRTC ADM owns remote playback. RoomRemoteAudio routes PCM to recording, speech and optional sinks.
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
    enqueueRemoteAudio: (sid: String, pcm: ShortArray, sampleRate: Int, channels: Int) -> Unit = NOOP_REMOTE_AUDIO_SINK,
    removeRemoteAudio: (sid: String) -> Unit = {},
    clearRemoteAudio: () -> Unit = {},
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
    deferStartupPermissionPrompt: Boolean = false,
    private val assistantStreamCallFactory: ((okhttp3.Request) -> Call)? = null,
    val danmakuPollController: DanmakuPollController = DanmakuPollController(),
    val mediaEffectsController: MediaEffectsController = MediaEffectsController(),
    private val attachmentCacheRootProvider: () -> File? = {
        runCatchingLogged(E2E_LOG_TAG, "read_att_cache_dir") { appContextForScreen?.cacheDir }.getOrNull()
            ?.let { File(it, "chat_attachments") }
    },
    private val cameraSourceSize: (Boolean, CameraVideoPreset) -> Pair<Int, Int>? = { _, _ -> null },
    private val localTrackTimeoutMillis: Long = 10_000L,
    private val reconnectPolicy: ReconnectMediaPolicy = ReconnectMediaPolicy.MuteOnReconnect,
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
        cameraSourceSize = { front, preset -> Camera2VideoCapturer.plannedSize(context, front, preset) },
        camStarter = { source, front, preset, onFailure ->
            val cam = Camera2VideoCapturer(context, source, front, onFailure, preset = preset)
            object : CaptureControl {
                override fun start(onReady: () -> Unit) = cam.start(onReady)
                override fun setPreviewSurface(surface: Surface?, onCompleted: (() -> Unit)?) =
                    cam.setPreviewSurface(surface, onCompleted)
                override fun setOnPreviewAspectChanged(listener: ((Float) -> Unit)?) =
                    cam.setOnPreviewAspectChanged(listener)
                override fun setOnPreviewGeometryChanged(listener: ((CameraPreviewGeometry) -> Unit)?) =
                    cam.setOnPreviewGeometryChanged(listener)
                override fun setOnAvailabilityChanged(listener: ((available: Boolean, reason: String?) -> Unit)?) =
                    cam.setOnAvailabilityChanged(listener)
                override fun setProfileGuard(guard: (Long, Boolean, Boolean, Pair<Int, Int>) -> Boolean) {
                    cam.acceptProfile = guard
                }
                override fun switchCamera(front: Boolean, request: Long) = cam.switchCamera(front, request)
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
    private var connectionEpoch: Long = 0L
    private var initialConnectionEpoch: Long = 0L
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
    private val assistantExternalActionBusy: Boolean get() = meetingAssistant.hasActiveActions()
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
        micTrackSidProvider = { microphone.sid },
        allowsSpeechProvider = ::allowsSpeech,
        speakerNameResolver = ::speakerDisplayNameForIdentity,
        speakerSidForCapture = ::speakerSidForCapture,
        startNativeCaptionAgentRoom = ::startNativeCaptionAgentRoomLocked,
    )
    private var remoteControlTickTask: ScheduledFuture<*>? = null
    private var systemNetworkMonitor: SystemNetworkMonitor? = null
    private var systemNetworkHintTimer: ScheduledFuture<*>? = null
    private val viewport = RoomViewport(api, E2E_LOG_TAG, TRACK_SOURCE_CAMERA)
    private val remoteMediaPlanEnabled get() = viewport.enabled
    private val remoteControlController: RemoteControlSession = NativeRemoteControlSession(
        sendPacket = ::sendRemoteControlPacketLocked,
        peerStamp = { peer ->
            roster.active[peer]?.takeIf {
                it.generation > 0 && it.generation == nativeRoomGeneration &&
                    mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
            }?.let { it.generation to it.incarnation }
        },
        displayName = ::speakerDisplayNameForIdentity,
        isViewVisible = remoteControlViewVisible ?: {
            remoteControlForeground && remoteControlWindowFocused && viewport.meetingVisible &&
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

    private val mutableSessionEnded = MutableSharedFlow<Pair<String, String?>>(extraBufferCapacity = 8)
    val sessionEnded: SharedFlow<Pair<String, String?>> = mutableSessionEnded.asSharedFlow()
    private data class RoomEnd(val key: RoomSessionKey, val event: Pair<String, String?>)
    private val roomEnds = MutableSharedFlow<RoomEnd>(
        extraBufferCapacity = 1,
        onBufferOverflow = kotlinx.coroutines.channels.BufferOverflow.DROP_OLDEST,
    )
    @Volatile
    var latestSessionKey: RoomSessionKey? = null
        private set
    val currentSessionEnded = roomEnds.filter { it.key === latestSessionKey }.map { it.event }

    private fun publishSessionEnded(sessionKey: RoomSessionKey?, meetingId: String, reason: String?) {
        val event = meetingId to reason
        if (sessionKey != null) roomEnds.tryEmit(RoomEnd(sessionKey, event))
        mutableSessionEnded.tryEmit(event)
    }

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
    private var bannerIsStartupMediaDegraded: Boolean = false
    private var runtimeHandle: Long = 0L
    private var roomHandle: Long = 0L
    private var nativeRoomGeneration: Long = 0L
    @Volatile private var encryptionRoom: InboundRoom? = null
    @Volatile private var inboundRoom: InboundRoom? = null
    private val remoteAudio: RoomRemoteAudio = RoomRemoteAudio(
        api, { if (closed.get()) null else inboundRoom }, speechTranscriptCoordinator, localRecorder,
        enqueueRemoteAudio.takeUnless { it === NOOP_REMOTE_AUDIO_SINK }, removeRemoteAudio, clearRemoteAudio
    )
    private fun retireInboundRoom(keepTracePanel: Boolean = false) {
        encryptionRoom = null
        if (inboundRoom == null) return
        inboundRoom = null
        frameTrace.retire(keepPanel = keepTracePanel)
        remoteAudio.retire()
    }
    private val operations = RoomOperationOwner(owner, { generation }, closed::get)
    private val settingsPreview = SettingsPreviewSources(
        submit = ::submitTask,
        closed = closed::get,
        create = { width, height ->
            ensureMediaEffectsRuntimeBoundLocked(e2eeRequired = mutableUiState.value.e2eeEnabled)
            if (runtimeHandle == 0L || closed.get()) 0L else api.createVideoSource(runtimeHandle, width, height)
        },
        attach = mediaEffectsController::attachVideoSource,
        detach = mediaEffectsController::detachVideoSource,
        destroy = api::destroyVideoSource,
    )
    private fun localTrack(kind: LifecycleTrackKind) = LocalMediaTrack(
        kind, api, mediaEffectsController.takeIf { api === NativeKernelRoomApi }, operations, ::post, localTrackTimeoutMillis
    )
    private val microphone = localTrack(LifecycleTrackKind.Audio)
    private val camera = localTrack(LifecycleTrackKind.Video)
    private val startupPermissions = RoomStartupPermissions(
        deferPrompt = deferStartupPermissionPrompt,
        permissionChecker = permissionChecker,
        canContinue = { epoch -> generation == epoch && roomHandle != 0L && !startupRollbackInFlight },
        connected = { roomHandle != 0L && mutableUiState.value.connectionState == RoomConnectionBannerState.Connected },
        unresolved = { if (it == LifecycleTrackKind.Audio) !startupAudioResolved else !startupVideoResolved },
        onDecision = ::applyStartupPermissionLocked,
    )
    val pendingStartupPermissions: StateFlow<StartupPermissionRequest?> = startupPermissions.pending

    private val sharePublication = ScreenSharePublication(
        api = api, manager = screenShareManager, context = appContextForScreen, mediaIntent = mediaIntent,
        operations = operations, timeoutMillis = screenShareStartupTimeoutMillis, post = ::post,
        connected = { roomHandle != 0L && mutableUiState.value.connectionState == RoomConnectionBannerState.Connected },
        audioSupported = systemAudioSupportedProvider,
        audioPermitted = { permissionChecker(Manifest.permission.RECORD_AUDIO) },
        banner = { message -> mutableUiState.update { it.copy(bannerMessage = message) } },
        trackChanged = { syncAnnotationSource() },
        participantsChanged = { rebuildParticipants() },
        diagnostic = ::diagnosticEvent,
    )
    private val screenVideoPublishedSid: String get() = sharePublication.videoSid
    private var annotationRevision = 0L
    private val frameTrace = RoomFrameTrace(
        api = api,
        state = mutableUiState,
        connectedRoom = ::connectedStatsRoom,
        lifetimeLock = statsLifetimeLock,
        installReporter = videoRenderRouter::setPresentationReporter,
        trackSid = { key -> parseTrackKey(key).second ?: key.takeIf { it.isNotBlank() } },
        operations = operations,
    )
    val frameTraceSnapshot: StateFlow<FrameTraceSnapshotUi?> = frameTrace.snapshot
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
    private var localPreviewSurface: Surface? = null
    private var speakingRefreshTask: ScheduledFuture<*>? = null
    private var tickerTask: ScheduledFuture<*>? = null
    private val disconnect = operations.Slot()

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
    private val transfers = MeetingAttachmentTransfers(
        owner = owner,
        operations = operations,
        api = api,
        connectedRoom = {
            val current = mutableUiState.value
            if (current.connectionState == RoomConnectionBannerState.Connected &&
                current.sessionKey === latestSessionKey
            ) roomHandle else 0L
        },
        roster = { lastSnapshotParticipants },
        onProgress = ::updateOutgoingProgressLocked,
        canSend = ::canSendAttachment,
        cacheRoot = attachmentCacheRootProvider,
        diskWriter = attachmentDiskWriter,
    )
    private val chat: RoomChatSession = RoomChatSession(
        api = api,
        state = mutableUiState,
        latestSession = { latestSessionKey },
        post = ::post,
        room = ::chatRoom,
        participants = { roster },
        refreshPeer = ::refreshAttachmentPeer,
        localName = ::effectiveLocalDisplayName,
        resolveName = ::resolveParticipantName,
        transfers = transfers,
        messagesChanged = speechTranscriptCoordinator::refreshCopilotSummaryLocked,
        publicSent = { id, text -> danmakuPollController.onLocalPublicChat(id, text) },
    )
    private fun chatRoom() = RoomChatSession.Room(
        generation, roomHandle, nativeRoomGeneration, activeRoomSid, localIdentity, encryption.revision
    )
    private val encryption = RoomEncryptionOperations(
        api = api,
        state = mutableUiState,
        latestSession = { latestSessionKey },
        room = { if (closed.get()) null else encryptionRoom },
        submit = ::submitTask,
        invalidateChat = chat::onEncryptionChanged,
    )
    private var danmakuPollConfigured: Boolean = false
    private var localCohostIdentities: Set<String> = emptySet()
    private var pendingMicDesiredAfterBusy: Boolean? = null
    private var pendingCamDesiredAfterBusy: Boolean? = null
    @Volatile internal var participantRebuildsForTesting: Long = 0L
    private val roster: RoomParticipants = RoomParticipants(
        resolveParticipantName = ::resolveParticipantName,
        needsParticipantNameLookup = ::needsParticipantNameLookup,
        onPeerRetired = chat.attachments::peerRetired,
        onAudioSubscribed = { peer, sid, source ->
            if (source == TRACK_SOURCE_MICROPHONE) speechTranscriptCoordinator.onRemoteAudioSubscribed(peer, sid)
            applyParticipantAudioPolicyToRoomLocked(peer)
        },
        onAudioRemoved = remoteAudio::removed
    )
    private val lastSnapshotParticipants get() = roster.snapshot
    private fun connectedStatsRoom(): InboundRoom? {
        val state = mutableUiState.value
        if (closed.get() || state.sessionKey !== latestSessionKey ||
            state.connectionState != RoomConnectionBannerState.Connected
        ) return null
        return inboundRoom?.takeUnless { it.reconnecting }
    }

    private val qos = RoomQosSampler(
        api = api,
        lifetimeLock = statsLifetimeLock,
        connectedRoom = ::connectedStatsRoom,
        post = ::post,
        ticker = mutableLiveTicker,
        ui = uiState,
        roster = roster,
        refreshSpeaking = ::refreshSpeaking,
    )

    private var reconnectPreviousNativeGeneration: Long = 0L
    private var appWindowVisible: Boolean = true
    private var remoteControlForeground = true
    private var remoteControlWindowFocused = true
    private val visibleRemoteSurfaces = mutableMapOf<String, java.lang.ref.WeakReference<Surface>>()

    fun setRemoteControlWindowFocused(focused: Boolean) = post {
        remoteControlWindowFocused = focused
        remoteControlController.onVisibilityChanged()
    }

    init {
        val initialAssistant = meetingAssistant.currentUiSnapshot()
        mutableAssistantState.value = initialAssistant
        mutableUiState.update { it.copy(assistant = initialAssistant) }
        videoRenderRouter.setOnTrackSizeChangedListener { bindingKey, w, h ->
            if (w <= 0 || h <= 0) return@setOnTrackSizeChangedListener
            mutableUiState.update { st ->
                if (bindingKey !in st.subscribedVideoTrackKeys && bindingKey != st.activeScreenShareTrackKey) return@update st
                val newSize = VideoFrameSize(w, h)
                val remoteChanged = st.remoteVideoSizes[bindingKey] != newSize
                val shareChanged = st.activeScreenShareTrackKey == bindingKey && st.activeScreenShareSize != newSize
                if (!remoteChanged && !shareChanged) {
                    st
                } else {
                    st.copy(
                        remoteVideoSizes = if (remoteChanged) {
                            st.remoteVideoSizes + (bindingKey to newSize)
                        } else {
                            st.remoteVideoSizes
                        },
                        activeScreenShareSize = if (shareChanged) newSize else st.activeScreenShareSize
                    )
                }
            }
        }
        videoRenderRouter.setOnFirstFrameRenderedListener { bindingKey ->
            if (closed.get()) return@setOnFirstFrameRenderedListener
            mutableUiState.update { st ->
                if (bindingKey !in st.subscribedVideoTrackKeys || bindingKey in st.renderedVideoTrackKeys) st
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

    private fun postJoin(key: RoomSessionKey, action: () -> Unit) {
        // Retire queued host callbacks synchronously, even before the room owner starts the join.
        latestSessionKey = key
        post(action)
    }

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
        sessionKey: RoomSessionKey = RoomSessionKey(),
    ) = postJoin(sessionKey) {
        cleanupCurrentSession(keepRuntime = true)
        initialConnectionEpoch = connectionEpoch

        val epoch = ++generation
        startupRollbackInFlight = false
        startupAudioOpRev = 0L
        startupVideoOpRev = 0L
        startupAudioFailureReason = null
        startupVideoFailureReason = null
        bannerIsStartupMediaDegraded = false
        startupPermissions.clear()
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
                reconnectPolicy = reconnectPolicy,
                encryptionRequired = enableE2ee,
                audioRequirement = audioReq,
                videoRequirement = videoReq
            )
        )
        logLifecycle(epoch, "begin", beginResult.snapshot)
        diagnosticEvent(epoch, MeetingDiagnosticEvent.ConnectStarted, MeetingDiagnosticStage.ConnectingRoom)
        mediaIntent.beginSession(
            sessionGeneration = epoch,
            reconnectPolicy = reconnectPolicy,
            initialMicDesired = autoMicOnJoin,
            initialCamDesired = autoCamOnJoin
        )
        if (!autoMicOnJoin) mediaIntent.markPrepState(epoch, false, MediaPrepState.SkippedByIntent)
        if (!autoCamOnJoin) mediaIntent.markPrepState(epoch, true, MediaPrepState.SkippedByIntent)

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
            sessionKey = sessionKey,
            meetingTitle = title.ifBlank { AppStrings.get(S.media_meeting_default_title) },
            meetingCode = code.ifBlank { credentials.meetingId },
            connectionState = RoomConnectionBannerState.Connecting,
            frontCamera = initialFrontCamera,
            e2eeEnabled = false,
            e2eeStatusLabel = if (enableE2ee) AppStrings.get(S.media_e2ee_configuring) else "TLS + DTLS-SRTP",
            participants = listOf(buildLocalParticipant()),
            audioRoute = audioRoute,
            activeAudioDeviceLabel = AppStrings.get(S.media_audio_confirming),
            rendererMetrics = videoRenderRouter.metrics.value,
            assistant = meetingAssistant.currentUiSnapshot(),
        ).withLifecycle(beginResult.snapshot)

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
                it.withLifecycle(terminal).copy(
                    connectionState = RoomConnectionBannerState.Idle,
                    bannerMessage = AppStrings.get(S.media_room_missing_credentials)
                )
            }
            return@postJoin
        }

        try {
            if (runtimeHandle == 0L) {
                runtimeHandle = api.initRuntime(Build.VERSION.RELEASE ?: "Android", Build.MODEL ?: "Android")
            }
            if (runtimeHandle == 0L) {
                rollbackStartupLocked(epoch, AppStrings.get(S.media_room_runtime_init_failed), MeetingDiagnosticError.RuntimeUnavailable)
                return@postJoin
            }
            ensureMediaEffectsRuntimeBoundLocked(e2eeRequired = enableE2ee)

            applyCodecPreference(codecPreference)
            videoRenderRouter.bindEpoch(epoch)

            roomHandle = api.createRoom(runtimeHandle, KernelEventsBridge(epoch))
            if (roomHandle == 0L) {
                rollbackStartupLocked(epoch, AppStrings.get(S.media_room_create_failed), MeetingDiagnosticError.CreateRoomFailed)
                return@postJoin
            }
            remoteAudio.created(roomHandle)

            if (enableE2ee && !encryption.enable(roomHandle, e2eeSharedKey)) {
                rollbackStartupLocked(epoch, AppStrings.get(S.media_room_e2ee_setup_failed),
                    MeetingDiagnosticError.EncryptionSetupFailed)
                return@postJoin
            }

            val kernelCaps = runCatchingLogged(E2E_LOG_TAG, "query_kernel_caps") { api.capabilities() }.getOrDefault(0L)
            val supportsChatAttachments = (kernelCaps and KernelV1.CAP_CHAT_ATTACHMENTS) != 0L
            viewport.configure(roomHandle, kernelCaps) {
                appContextForScreen?.resources?.configuration?.smallestScreenWidthDp ?: 0
            }
            reconnectPreviousNativeGeneration = 0L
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
                enablePacketTrailer = frameTrace.packetTrailer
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

    fun leaveRoomForSession(key: RoomSessionKey) = post {
        if (key !== mutableUiState.value.sessionKey) return@post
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
        retireInboundRoom()
        sharePublication.stop()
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
        startupPermissions.clear()
        microphone.advance(roomHandle)
        camera.advance(roomHandle)
        transfers.beginLeave()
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
                activeScreenShareSize = null,
                remoteVideoSizes = emptyMap(),
                canRecoverE2eeKey = false,
                micEnabled = false,
                micBusy = false,
                camEnabled = false,
                camBusy = false
            )
        }
        stopLocalMediaCapturers()
        videoRenderRouter.bindEpoch(null)
        speakingRefreshTask?.cancel(false)
        speakingRefreshTask = null
        tickerTask?.cancel(false)
        tickerTask = null
        if (remoteEndReason != null) {
            publishSessionEnded(st.sessionKey, endedId, remoteEndReason)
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
        val ticket = disconnect.start(6_000L) { completeLeave(MeetingDiagnosticOutcome.Timeout) }
        val submitStatus = runCatchingLogged(E2E_LOG_TAG, "disconnect_room_async") {
            api.disconnectAsync(activeRoom) { status, _ ->
                post {
                    if (ticket.claim()) {
                        completeLeave(if (status == 0) MeetingDiagnosticOutcome.Success else MeetingDiagnosticOutcome.Failure)
                    }
                }
            }
        }.getOrDefault(-1)

        if (submitStatus != 0 && ticket.claim()) completeLeave(MeetingDiagnosticOutcome.Failure)
    }

    fun setMicrophone(enabled: Boolean) = setMicrophoneForSession(latestSessionKey, enabled)

    fun enableInitialMicrophoneForSession(key: RoomSessionKey) = post {
        // A StateFlow collector may miss Reconnecting, or this command may arrive after recovery.
        val room = mutableUiState.value
        if (key !== latestSessionKey || key !== room.sessionKey || !room.operationalReady ||
            initialConnectionEpoch != connectionEpoch
        ) return@post
        setMicrophoneLocked(enabled = true, expectedEpoch = generation, fromStartup = false)
    }

    fun setMicrophoneForSession(key: RoomSessionKey?, enabled: Boolean) = post {
        if (key == null || key !== mutableUiState.value.sessionKey) return@post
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
        if (roomHandle == 0L) return
        if (st.connectionState == RoomConnectionBannerState.Reconnecting && !enabled && !fromSystemResume) {
            mediaIntent.setUserMicDesired(expectedEpoch, false)
        }
        if (st.connectionState != RoomConnectionBannerState.Connected) return
        if (!enabled) speechTranscriptCoordinator.incrementSpeechMicEpoch()
        if (!enabled && !fromStartup && !fromSystemResume) {
            if (mediaIntent.snapshot().micDesired) mediaIntent.setUserMicDesired(expectedEpoch, false)
            if (st.pausedMicForInterruption) {
                mutableUiState.update { it.copy(pausedMicForInterruption = false) }
            }
        }
        if (st.micBusy) {
            if (!fromStartup && !fromSystemResume) {
                if (!enabled || permissionChecker(Manifest.permission.RECORD_AUDIO)) {
                    if (enabled && !mediaIntent.snapshot().micDesired) mediaIntent.setUserMicDesired(expectedEpoch, true)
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
        if (enabled && !checkCapturePermissionLocked(microphone, expectedEpoch, fromStartup)) return
        if (enabled && st.micEnabled && !microphone.resolve(roomHandle)) {
            stopMicCaptureOnly()
            microphone.releaseSource()
            mutableUiState.update { it.copy(micEnabled = false) }
            rebuildParticipants()
        }
        if (st.micEnabled == enabled && (!enabled || microphone.published)) {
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

        val epoch = expectedEpoch
        if (enabled) {
            val intent = mediaIntent.snapshot()
            val effective = if (!fromSystemResume && (!intent.micDesired || !intent.micEffective)) {
                mediaIntent.setUserMicDesired(epoch, true).snapshot.micEffective
            } else intent.micEffective
            if (!effective) {
                if (fromStartup && !startupAudioResolved) {
                    reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Failed)
                }
                return
            }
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

        val rev = microphone.advance(roomHandle)
        if (fromStartup) {
            startupAudioOpRev = rev
            startupAudioResolved = false
        }
        bannerIsStartupMediaDegraded = false
        mutableUiState.update { it.copy(micBusy = true, bannerMessage = null) }

        if (!enabled) {
            stopMicCaptureOnly()
            mutableUiState.update { it.copy(micEnabled = false) }
            rebuildParticipants()
        }
        updateLocalTrackLocked(microphone, epoch, rev, enabled, fromStartup)
    }

    private fun checkCapturePermissionLocked(track: LocalMediaTrack, epoch: Long, fromStartup: Boolean): Boolean {
        val video = track.video
        val allowed = if (video) permissionChecker(Manifest.permission.CAMERA) else {
            MediaOperationCapabilities.microphone(permissionChecker(Manifest.permission.RECORD_AUDIO)) !=
                MediaOperationCapability.NeedsMicrophonePermission
        }
        if (allowed) return true
        mediaIntent.onPermissionDenied(epoch, video)
        if (video) {
            pendingCamDesiredAfterBusy = null
            stopCamCaptureOnly()
            finishCamUpdate(false, null)
        } else {
            pendingMicDesiredAfterBusy = null
            stopMicCaptureOnly()
            finishMicUpdate(false, null)
        }
        mutePublishedQuietly(track)
        if (fromStartup) {
            val reason = if (video) S.media_cam_permission_not_granted else S.media_mic_permission_not_granted
            reportTrackStartupResultLocked(epoch, track.kind, TrackStartupState.PermissionDenied, AppStrings.get(reason))
        } else {
            val banner = if (video) S.media_cam_permission_required_banner else S.media_mic_permission_required_banner
            bannerIsStartupMediaDegraded = true
            mutableUiState.update { it.copy(bannerMessage = AppStrings.get(banner)) }
        }
        return false
    }

    private fun plannedCameraSize(front: Boolean): Pair<Int, Int> =
        runCatchingLogged(E2E_LOG_TAG, "select_camera_size") {
            cameraSourceSize(front, activeCameraPreset)
        }.getOrNull()?.takeIf { it.first > 0 && it.second > 0 }
            ?: (activeCameraPreset.width to activeCameraPreset.height)

    private fun updateLocalTrackLocked(
        track: LocalMediaTrack,
        epoch: Long,
        rev: Long,
        enabled: Boolean,
        fromStartup: Boolean,
        selectedSize: Pair<Int, Int>? = null,
    ) {
        val video = track.video
        val request = if (enabled) mediaIntent.markPrepState(epoch, video, MediaPrepState.Attempted).snapshot
            else mediaIntent.snapshot()
        val intentRev = if (video) request.camMuteRevision else request.micMuteRevision
        val room = roomHandle

        fun finishOff(error: String? = null) {
            if (video) finishCamUpdate(false, error) else finishMicUpdate(false, error)
        }

        fun failed(error: String, status: Int = -1, detail: String? = null) {
            finishOff(error)
            if (fromStartup) {
                failPendingTrackLocked(epoch, rev, track.kind, error, encryption.isFatalError(status, detail))
            }
        }

        val front = mutableUiState.value.frontCamera
        val dimensions = if (video && enabled) selectedSize ?: plannedCameraSize(front) else null

        fun startCapture() {
            if (!video) {
                startMicCaptureLocked(epoch, rev, intentRev, fromStartup)
                return
            }
            // A lens selection may have overtaken a native publish or unmute.
            val selected = mutableUiState.value.frontCamera
            if (selected != front && track.needsNewCameraSource(plannedCameraSize(selected)) &&
                pendingCamDesiredAfterBusy != false && mediaIntent.snapshot().camEffective) {
                updateLocalTrackLocked(track, epoch, rev, enabled = true, fromStartup = fromStartup)
                return
            }
            startCamCaptureLocked(epoch, rev, intentRev, fromStartup, corrected = selectedSize != null && selected == front)
        }

        fun publish() {
            val created = track.createSource(dimensions) {
                if (video) api.createVideoSource(runtimeHandle, checkNotNull(dimensions).first, dimensions.second)
                else api.createAudioSource(runtimeHandle, MicrophoneCapturer.SAMPLE_RATE, 1, 80)
            }
            if (!created) {
                failed(AppStrings.get(if (video) S.media_cam_create_source_failed else S.media_mic_create_source_failed))
                return
            }
            track.publish(
                epoch, room,
                submit = { source, callback ->
                    if (video) {
                        api.publishVideoEx(
                            room, source, TRACK_SOURCE_CAMERA, "camera", resolveVideoCodecName(activeCodecPref),
                            simulcast = true,
                            frameMetadataFlags = if (frameTrace.packetTrailer && !mutableUiState.value.e2eeEnabled) 2 else 0,
                            onResult = callback
                        )
                    } else {
                        api.publishAudio(
                            room, source, TRACK_SOURCE_MICROPHONE, "microphone", "opus",
                            bitrate = 0, dtx = true, red = false, onResult = callback
                        )
                    }
                },
                onStaleStartup = {
                    // Preserve native stale-event accounting without touching a reused source handle.
                    if (fromStartup && (generation != epoch || lifecycle.snapshot().startupTerminal)) {
                        reportTrackStartupResultLocked(epoch, track.kind, TrackStartupState.Ready)
                    }
                }
            ) { status, detail ->
                if (track.published) startCapture() else {
                    val message = if (video) S.media_cam_publish_failed else S.media_mic_publish_failed
                    failed(detail ?: AppStrings.get(message, status), status, detail)
                }
            }
        }

        if (!track.published) {
            if (enabled) publish() else finishOff()
            return
        }
        if (dimensions != null && track.needsNewCameraSource(dimensions)) {
            val previousSid = track.sid
            track.retireCamera(room) { status, detail ->
                if (room != roomHandle || epoch != generation || rev != track.revision) return@retireCamera
                if (track.sid != previousSid || status != 0) {
                    failed(detail ?: AppStrings.get(S.media_cam_toggle_failed, status), status, detail)
                    return@retireCamera
                }
                track.releaseSource()
                if (startupRollbackInFlight || pendingCamDesiredAfterBusy == false ||
                    mutableUiState.value.connectionState != RoomConnectionBannerState.Connected ||
                    !mediaIntent.snapshot().camEffective) {
                    finishOff()
                    if (fromStartup) failPendingTrackLocked(epoch, rev, track.kind)
                } else if (checkCapturePermissionLocked(track, epoch, fromStartup)) {
                    // Re-read the latest lens after asynchronous retirement.
                    updateLocalTrackLocked(
                        track, epoch, rev, enabled = true, fromStartup = fromStartup,
                        selectedSize = selectedSize?.takeIf { mutableUiState.value.frontCamera == front }
                    )
                }
            }
            return
        }
        track.mute(room, muted = !enabled) { status, detail ->
            when {
                isLocalTrackNotFound(status, detail) -> {
                    track.releaseSource()
                    val pending = if (video) pendingCamDesiredAfterBusy else pendingMicDesiredAfterBusy
                    if (enabled && pending != false && !startupRollbackInFlight &&
                        mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
                    ) {
                        publish()
                    } else {
                        finishOff()
                        failPendingTrackLocked(epoch, rev, track.kind)
                    }
                }
                status != 0 -> {
                    val message = if (video) S.media_cam_toggle_failed else S.media_mic_toggle_failed
                    failed(detail ?: AppStrings.get(message, status), status, detail)
                }
                enabled -> startCapture()
                else -> {
                    mediaIntent.onMuteApplied(epoch, video, intentRev)
                    finishOff()
                }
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
        startupPermissions.resolve(sessionGeneration, micGranted, camGranted)
    }

    private fun applyStartupPermissionLocked(epoch: Long, track: LifecycleTrackKind, granted: Boolean) {
        val video = track == LifecycleTrackKind.Video
        if (!granted) {
            mediaIntent.onPermissionDenied(epoch, video)
            val reason = if (video) S.media_cam_permission_not_granted else S.media_mic_permission_not_granted
            reportTrackStartupResultLocked(epoch, track, TrackStartupState.PermissionDenied, AppStrings.get(reason))
        } else if (video) {
            setCameraLocked(enabled = true, expectedEpoch = epoch, fromStartup = true)
        } else {
            setMicrophoneLocked(enabled = true, expectedEpoch = epoch, fromStartup = true)
        }
    }

    private fun setCameraLocked(
        enabled: Boolean,
        expectedEpoch: Long,
        fromStartup: Boolean,
        fromSystemResume: Boolean = false,
        refreshProfile: Boolean = false,
    ) {
        val st = mutableUiState.value
        if (expectedEpoch != generation || startupRollbackInFlight) return
        if (roomHandle == 0L) return
        if (st.connectionState == RoomConnectionBannerState.Reconnecting && !enabled && !fromSystemResume) {
            mediaIntent.setUserCamDesired(expectedEpoch, false)
            if (st.pausedCamForBackground) mutableUiState.update { it.copy(pausedCamForBackground = false) }
        }
        if (st.connectionState != RoomConnectionBannerState.Connected) return
        if (!enabled && !fromStartup && !fromSystemResume) {
            if (mediaIntent.snapshot().camDesired) mediaIntent.setUserCamDesired(expectedEpoch, false)
            if (st.pausedCamForBackground) {
                mutableUiState.update { it.copy(pausedCamForBackground = false) }
            }
            if (!st.camEnabled && camera.capture != null) {
                stopCamCaptureOnly()
                if (st.camBusy) {
                    pendingCamDesiredAfterBusy = null
                    val interruptedRev = camera.revision
                    updateLocalTrackLocked(camera, expectedEpoch, camera.advance(roomHandle), enabled = false, fromStartup = false)
                    failPendingTrackLocked(expectedEpoch, interruptedRev, LifecycleTrackKind.Video)
                    return
                }
            }
        }
        if (st.camBusy) {
            if (!fromStartup && !fromSystemResume) {
                if (!enabled || permissionChecker(Manifest.permission.CAMERA)) {
                    if (enabled && !mediaIntent.snapshot().camDesired) mediaIntent.setUserCamDesired(expectedEpoch, true)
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
        if (enabled && !checkCapturePermissionLocked(camera, expectedEpoch, fromStartup)) return
        if (enabled && st.camEnabled && !camera.resolve(roomHandle)) {
            stopCamCaptureOnly()
            camera.releaseSource()
            mutableUiState.update { it.copy(camEnabled = false) }
            rebuildParticipants()
        }
        if (!refreshProfile && st.camEnabled == enabled && (!enabled || camera.published)) {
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

        val epoch = expectedEpoch
        if (enabled) {
            val current = mediaIntent.snapshot()
            val intent = if (!fromSystemResume && (!current.camDesired || !current.camEffective)) {
                mediaIntent.setUserCamDesired(epoch, true).snapshot
            } else current
            if (!intent.camEffective) {
                val bgPaused = (intent.activeInterrupts and MediaInterruptReasons.APP_BACKGROUND) != 0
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
                if (fromStartup && !startupVideoResolved) {
                    reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Failed)
                }
                return
            }
        }
        val rev = camera.advance(roomHandle)
        if (fromStartup) {
            startupVideoOpRev = rev
            startupVideoResolved = false
        }
        bannerIsStartupMediaDegraded = false
        mutableUiState.update { it.copy(camBusy = true, pausedCamForBackground = false, bannerMessage = null) }

        // The unavailable-camera observer belongs to the old capture as well.
        stopCamCaptureOnly()
        if (st.camEnabled) {
            mutableUiState.update { it.copy(camEnabled = false) }
            rebuildParticipants()
        }
        updateLocalTrackLocked(camera, epoch, rev, enabled, fromStartup)
    }

    fun switchCamera() = post {
        val nextFront = !mutableUiState.value.frontCamera
        mutableUiState.update { it.copy(frontCamera = nextFront) }
        applyCameraFacingLocked()
    }

    private fun applyCameraFacingLocked() {
        val state = mutableUiState.value
        if (camera.capture == null) return
        if (state.camBusy || !state.camEnabled ||
            state.connectionState != RoomConnectionBannerState.Connected ||
            !mediaIntent.snapshot().camEffective) return
        if (camera.needsNewCameraSource(plannedCameraSize(state.frontCamera))) {
            setCameraLocked(true, generation, fromStartup = false, fromSystemResume = true, refreshProfile = true)
        } else {
            camera.switchCamera(state.frontCamera)
        }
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
        api.sendSipDtmfOnOwner(
            mutableUiState.value, roomHandle, code, digit, destinations, onResult, E2E_LOG_TAG
        )
    }

    fun sendChatMessage(rawText: String, recipientIdentity: String = "") =
        chat.enqueue { sendText(rawText, recipientIdentity) }

    fun sendChatAttachment(
        mediaType: String,
        fileName: String,
        payloadBytes: ByteArray,
        recipientIdentity: String = ""
    ) = chat.enqueue { sendAttachment(mediaType, fileName, payloadBytes, recipientIdentity) }

    // File pickers and asynchronous readers must retain the original target.
    fun sendChatAttachmentForSession(
        key: RoomSessionKey,
        mediaType: String,
        fileName: String,
        payloadBytes: ByteArray,
        recipientIdentity: String = ""
    ) = chat.enqueue(key) { sendAttachment(mediaType, fileName, payloadBytes, recipientIdentity) }

    fun cancelChatAttachment(messageOrTransferId: String) =
        chat.enqueue { cancelAttachment(messageOrTransferId) }

    fun recallChatMessage(messageId: String) = chat.enqueue { recall(messageId) }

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
        meetingAssistant.cancelActiveTurn()
    }

    fun setVoiceInputPcmTap(listener: ((ShortArray, Int, Int) -> Unit)?) {
        localVoiceInputTap?.set(listener)
    }

    fun resetAssistantSession() = post { resetMeetingAssistantLocked() }

    private fun resetMeetingAssistantLocked() {
        ++assistantEpoch
        meetingAssistant.reset()
    }

    private fun dispatchAssistantActionLocked(
        id: Long,
        command: MeetingAssistantCommand,
        onExternalAction: (MeetingAssistantCommand, Long, (Boolean, String) -> Unit) -> Unit,
    ) {
        val roomEpoch = generation
        val epoch = assistantEpoch
        val complete: (Boolean, String) -> Unit = { ok, message ->
            post {
                if (assistantEpoch != epoch || generation != roomEpoch) return@post
                val transition = ok && (command.toolId == MeetingAssistantTools.Tool.Leave.id ||
                    command.toolId == MeetingAssistantTools.Tool.JoinOrStartMeeting.id)
                meetingAssistant.completeAction(id, ok, message, isMeetingTransition = transition)
            }
        }
        try {
            onExternalAction(command, epoch, complete)
        } catch (_: Exception) {
            // Route synchronous dispatch failure through the same one-shot completion.
            complete(false, AppStrings.get(S.media_assistant_exec_failed))
        }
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
        fun dispatchExternal(command: MeetingAssistantCommand) {
            dispatchAssistantActionLocked(id, command, onExternalAction)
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
                finishLocalAssistantAction(id, chat.sendText(action.text))
            }
            MeetingAssistantTools.Tool.Collaboration -> {
                if (action.shareQuality != null) {
                    sharePublication.setQuality(action.shareQuality)
                    finishLocalAssistantAction(id, true)
                } else if (action.value) {
                    dispatchExternal(MeetingAssistantCommand("activate_whiteboard"))
                } else {
                    sharePublication.stop()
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
                dispatchAssistantActionLocked(id, MeetingAssistantCommand(action.tool.id, action.args), onExternalAction)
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

    private fun speakerSidForCapture(identity: String) =
        lastSnapshotParticipants.singleOrNull { it.identity == identity }?.sid?.takeIf { it.isNotEmpty() }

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
        applyParticipantAudioPolicyToRoomLocked(null)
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
    ) = submitScreenShare(projection, shareSystemAudio, qualityMode, onStartupResult)

    internal fun startScreenShareForTesting(
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
        onStartupResult: (Boolean) -> Unit = {}
    ) = submitScreenShare(null, shareSystemAudio, qualityMode, onStartupResult)

    private fun submitScreenShare(
        projection: MediaProjection?,
        shareSystemAudio: Boolean,
        qualityMode: ShareQualityMode,
        onStartupResult: (Boolean) -> Unit,
    ) {
        val reject = { ScreenSharePublication.reject(projection, onStartupResult) }
        val submitted = submitTask(onDiscard = reject) {
            sharePublication.start(
                generation, roomHandle, runtimeHandle, mutableUiState.value.operationalReady,
                resolveVideoCodecName(activeCodecPref), projection, shareSystemAudio, qualityMode, onStartupResult
            )
        }
        if (!submitted) reject()
    }

    fun updateShareCallProtection(enabled: Boolean) = post {
        shareCallProtectionEnabled = enabled
    }

    fun updateShareStatusBarMask(enabled: Boolean, statusBarHeightPx: Int) = post {
        sharePublication.updateStatusBarMask(enabled, statusBarHeightPx)
    }

    fun setScreenShareAudioEnabled(enabled: Boolean) = post { sharePublication.setAudioEnabled(enabled) }

    fun setScreenSharePaused(paused: Boolean) = post { sharePublication.setPaused(paused) }

    fun setScreenShareQuality(mode: ShareQualityMode) = post { sharePublication.setQuality(mode) }

    fun stopScreenShare() = post {
        sharePublication.stop()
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

    fun submitWhiteboardStroke(stroke: WhiteboardStrokeUi) =
        submitWhiteboardStroke(stroke, whiteboardState.value.editTarget)

    fun submitWhiteboardStroke(stroke: WhiteboardStrokeUi, target: WhiteboardPageTarget?) = post {
        whiteboardCoordinator.submitStroke(stroke, target)
    }

    fun undoWhiteboard() = post {
        whiteboardCoordinator.undo()
    }

    fun redoWhiteboard() = post {
        whiteboardCoordinator.redo()
    }

    fun eraseWhiteboardObject(objectId: String) =
        eraseWhiteboardObject(objectId, whiteboardState.value.editTarget)

    fun eraseWhiteboardObject(objectId: String, target: WhiteboardPageTarget?) = post {
        whiteboardCoordinator.eraseObject(objectId, target)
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
        viewport.update(intent)
        submitEffectiveViewportIntentLocked(force = false)
    }

    fun setMeetingVideoRouteVisible(visible: Boolean) = setMeetingVideoRouteVisible(visible, null)

    fun setMeetingVideoRouteVisible(visible: Boolean, channelStage: RoomSessionKey?) = post {
        if (viewport.setRoute(visible, channelStage)) remoteControlController.onVisibilityChanged()
        submitEffectiveViewportIntentLocked(force = false)
    }

    private fun submitEffectiveViewportIntentLocked(force: Boolean) {
        if (!remoteMediaPlanEnabled || roomHandle == 0L) return
        viewport.submit(
            room = roomHandle,
            session = mutableUiState.value.sessionKey?.takeIf { it === latestSessionKey },
            localIdentity = localIdentity,
            windowVisible = appWindowVisible,
            whiteboard = whiteboardCoordinator.whiteboardSessionWanted,
            force = force,
        )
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
                camera.capture?.setPreviewSurface(surface)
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
                            val activeCam = camera.capture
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

    fun setFrameTracePanelVisible(visible: Boolean) = post { frameTrace.setPanelVisible(visible) }

    fun refreshFrameTraceSnapshot() = post(frameTrace::refresh)

    fun setFrameTraceConfig(
        mode: Int,
        enablePacketTrailer: Boolean = mode != 0,
        sampleIntervalMs: Int = 0,
        diagnosticDurationMs: Int = 0,
        maxBytesPerSec: Int = 0,
        sfuTrailerStripVerified: Boolean = false,
        targetTrackSids: List<String> = emptyList(),
        onResult: (status: Int, applied: Boolean) -> Unit = { _, _ -> }
    ) {
        val next = RoomFrameTrace.Config(
            mode, enablePacketTrailer, sampleIntervalMs, diagnosticDurationMs, maxBytesPerSec,
            sfuTrailerStripVerified, targetTrackSids
        )
        post { frameTrace.configure(roomHandle, next, onResult) }
    }

    fun getFrameTraceSnapshotJson(onResult: (String?) -> Unit) = post { onResult(frameTrace.rawSnapshot()) }

    private fun handleConnected(epoch: Long) {
        if (epoch != generation || roomHandle == 0L || startupRollbackInFlight) return
        val curState = mutableUiState.value.connectionState
        if (curState == RoomConnectionBannerState.Connected || curState == RoomConnectionBannerState.Leaving) {
            return
        }

        val recovered = lifecycle.snapshot().reconnectPending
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

        // Reconcile visibility while the network interrupt still blocks capture.
        // Only the core's subsequent network resume may authorize a restart.
        if (recovered || !appWindowVisible) syncCameraBackgroundLocked(epoch, paused = !appWindowVisible)
        val resumed = if (recovered) mediaIntent.onReconnected(epoch) else null
        if (recovered) {
            val prevGen = reconnectPreviousNativeGeneration
            reconnectPreviousNativeGeneration = 0L
            if (prevGen <= 0L || prevGen != nativeRoomGeneration) retireInboundRoom(keepTracePanel = true)
            if (nativeRoomGeneration > 0L) {
                roster.clearStaleTracks(nativeRoomGeneration)
            } else if (prevGen > 0L) {
                roster.clearStaleTracks(Long.MAX_VALUE)
            }
            videoRenderRouter.bindEpoch(epoch)
            syncLocalTrackSidsAfterReconnect(roomHandle)
            if ((transition.actions and SessionLifecycleActions.STOP_AND_MUTE_LOCAL_MEDIA) != 0L) {
                mutePublishedAudioQuietly()
                mutePublishedVideoQuietly()
            }
        }
        if (desiredSpeakerMuted) {
            runCatchingLogged(E2E_LOG_TAG, "restore_speaker_muted") { api.setAudioOutputMuted(roomHandle, true) }
        }
        remoteAudio.syncDemand(roomHandle)

        if (remoteMediaPlanEnabled) {
            submitEffectiveViewportIntentLocked(force = true)
        }

        // A collector may submit a key operation synchronously from the Connected
        // update. Publish its receipt now, keeping media gated until the roster is ready.
        val connectedRoom = InboundRoom(epoch, roomHandle, nativeRoomGeneration, reconnecting = false)
        frameTrace.connected(connectedRoom, recovered)
        encryptionRoom = connectedRoom
        mutableUiState.update {
            it.withLifecycle(transition.snapshot).copy(
                connectionState = RoomConnectionBannerState.Connected,
                micEnabled = if (recovered) false else it.micEnabled,
                micBusy = if (recovered) false else it.micBusy,
                speakerMuted = desiredSpeakerMuted,
                camEnabled = if (recovered) false else it.camEnabled,
                camBusy = if (recovered) false else it.camBusy,
                pausedMicForInterruption = if (recovered) false else it.pausedMicForInterruption,
                pausedCamForBackground = if (resumed != null) !appWindowVisible && resumed.snapshot.camDesired
                    else it.pausedCamForBackground,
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
        // Refresh the local identity before replaying account-scoped remote gains.
        applyParticipantAudioPolicyToRoomLocked()
        configureOrUpdateDanmakuPollLocked()
        inboundRoom = connectedRoom
        roster.bindSpeaking(epoch)
        startTickerIfNeeded(epoch)
        if (recovered) {
            transfers.startSending(epoch)
            chat.attachments.recover(nativeRoomGeneration, force = true)
            if (resumed != null && transition.snapshot.allowAutoResumeMediaAfterReconnect) {
                resumeLocalTracksLocked(epoch, transition.snapshot, resumed.actions)
            }
        }

        if (!recovered && (transition.actions and SessionLifecycleActions.START_LOCAL_MEDIA) != 0L) {
            startupPermissions.begin(epoch, desiredAutoMic, desiredAutoCam)
        }
    }

    private fun resumeLocalTracksLocked(epoch: Long, snap: SessionLifecycleSnapshot, actions: Long) {
        // Reconnect can interrupt the very first startup. Only a still-pending
        // track may report a startup outcome after the network returns.
        val audioPending = snap.audioState == TrackStartupState.Pending
        val videoPending = snap.videoState == TrackStartupState.Pending
        if ((actions and MediaIntentActions.RESUME_MIC) != 0L) {
            setMicrophoneLocked(true, epoch, fromStartup = audioPending, fromSystemResume = true)
        } else if (audioPending) {
            reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Failed)
        }
        if (generation != epoch || startupRollbackInFlight || roomHandle == 0L) return
        if ((actions and (MediaIntentActions.RESUME_CAM or MediaIntentActions.RECOVER_CAMERA)) != 0L) {
            setCameraLocked(true, epoch, fromStartup = videoPending, fromSystemResume = true)
        } else if (videoPending) {
            reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Failed)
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
        encryptionRoom = null
        inboundRoom = inboundRoom?.copy(reconnecting = true)
        frameTrace.retire(keepPanel = true)
        ++connectionEpoch
        qos.reset()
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
        reconnectPreviousNativeGeneration = nativeRoomGeneration
        transfers.stopSending()
        nativeRoomGeneration = 0L
        microphone.advance(roomHandle)
        camera.advance(roomHandle)
        pendingMicDesiredAfterBusy = null
        pendingCamDesiredAfterBusy = null
        startupAudioOpRev = 0L
        startupVideoOpRev = 0L
        startupAudioResolved = transition.snapshot.audioState != TrackStartupState.Pending
        startupVideoResolved = transition.snapshot.videoState != TrackStartupState.Pending
        bannerIsStartupMediaDegraded = false
        startupPermissions.clear()
        val interrupted = mediaIntent.onReconnectStarted(epoch).snapshot
        stopLocalMediaCapturers()
        mutePublishedAudioQuietly()
        mutePublishedVideoQuietly()
        roster.bindSpeaking(null)
        videoRenderRouter.bindEpoch(null)

        if ((transition.actions and SessionLifecycleActions.ROLLBACK_ROOM) != 0L) {
            rollbackStartupLocked(epoch, AppStrings.get(S.media_room_required_media_interrupted_reconnect))
            return
        }

        logLifecycle(epoch, "reconnecting", transition.snapshot)
        if (transition.snapshot.startupTerminal) recordSettledStartup(epoch, transition.snapshot)
        mutableUiState.update {
            it.withLifecycle(transition.snapshot).copy(
                canRecoverE2eeKey = false,
                micEnabled = false,
                micBusy = false,
                camEnabled = false,
                camBusy = false,
                pausedMicForInterruption = false,
                pausedCamForBackground = !appWindowVisible && interrupted.camDesired,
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

    private fun syncCameraBackgroundLocked(epoch: Long, paused: Boolean) =
        if (paused) mediaIntent.onSystemInterrupt(epoch, MediaInterruptReasons.APP_BACKGROUND)
        else mediaIntent.onSystemResume(epoch, MediaInterruptReasons.APP_BACKGROUND)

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
        val reconnecting = st.connectionState == RoomConnectionBannerState.Reconnecting
        if (roomHandle == 0L || (!reconnecting && st.connectionState != RoomConnectionBannerState.Connected)) return@post
        val inBgWithoutPip = MeetingPipPolicy.shouldPauseCameraInBackground(inForeground, inPipMode, camEnabled = true)
        val tr = syncCameraBackgroundLocked(generation, paused = inBgWithoutPip)
        if (reconnecting) {
            mutableUiState.update { it.copy(pausedCamForBackground = inBgWithoutPip && tr.snapshot.camDesired) }
            return@post
        }
        if (inBgWithoutPip) {
            if ((tr.actions and MediaIntentActions.SUSPEND_CAM) != 0L) {
                val interruptedRev = camera.revision
                camera.advance(roomHandle)
                pendingCamDesiredAfterBusy = null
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
                failPendingTrackLocked(generation, interruptedRev, LifecycleTrackKind.Video)
            }
        } else {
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
                val hadActiveMic = st.micEnabled || (st.micBusy && microphone.capture != null)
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
                    val interruptedRev = microphone.revision
                    microphone.advance(roomHandle)
                    pendingMicDesiredAfterBusy = null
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
                    failPendingTrackLocked(epoch, interruptedRev, LifecycleTrackKind.Audio)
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

    private fun failPendingTrackLocked(
        epoch: Long, rev: Long, track: LifecycleTrackKind, reason: String? = null, fatalEncryptionError: Boolean = false
    ) {
        if (epoch != generation || rev == 0L || startupRollbackInFlight) return
        val pending = if (track == LifecycleTrackKind.Audio) {
            rev == startupAudioOpRev && !startupAudioResolved
        } else rev == startupVideoOpRev && !startupVideoResolved
        if (pending) reportTrackStartupResultLocked(epoch, track, TrackStartupState.Failed, reason, fatalEncryptionError)
    }

    private fun startMicCaptureLocked(epoch: Long, rev: Long, intentRev: Long, isStartupTrack: Boolean) {
        stopMicCaptureOnly()
        val intent = mediaIntent.snapshot()
        if (intent.micMuteRevision != intentRev || !intent.micEffective) {
            // Do not open capture under a superseded PTT request. Serialize the latest
            // effective setting after the publish/unmute that actually completed.
            pendingMicDesiredAfterBusy = null
            updateLocalTrackLocked(microphone, epoch, microphone.advance(roomHandle), intent.micEffective, fromStartup = false)
            failPendingTrackLocked(epoch, rev, LifecycleTrackKind.Audio)
            return
        }
        if (!checkCapturePermissionLocked(microphone, epoch, isStartupTrack)) return
        val lease = microphone.beginCapture()
        try {
            val capture = micStarter(
                microphone.source,
                { speaking ->
                    forEpoch(epoch) {
                        if (lease.current && localSpeaking != speaking) {
                            localSpeaking = speaking
                            refreshSpeaking()
                        }
                    }
                },
                {
                    forEpoch(epoch) {
                        if (!lease.current) return@forEpoch
                        stopMicCaptureOnly()
                        finishMicUpdate(on = false, error = AppStrings.get(S.media_mic_capture_stopped_unexpectedly))
                        mutePublishedAudioQuietly()
                    }
                }
            )
            lease.attach(capture)
        } catch (_: Exception) {
            stopMicCaptureOnly()
            finishMicUpdate(on = false, error = AppStrings.get(S.media_mic_start_check_perm))
            mutePublishedAudioQuietly()
            failPendingTrackLocked(epoch, rev, LifecycleTrackKind.Audio, AppStrings.get(S.media_mic_start_check_perm))
            return
        }
        // MicrophoneCapturer.start verifies AudioRecord.RECORDSTATE_RECORDING.
        if (!mediaIntent.onMuteApplied(epoch, false, intentRev).accepted) {
            stopMicCaptureOnly()
            finishMicUpdate(on = false, error = AppStrings.get(S.media_mic_start_check_perm))
            mutePublishedAudioQuietly()
            failPendingTrackLocked(epoch, rev, LifecycleTrackKind.Audio)
            return
        }
        finishMicUpdate(on = true, error = null)
        if (isStartupTrack && rev == startupAudioOpRev && !startupAudioResolved) {
            reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Audio, TrackStartupState.Ready)
        }
    }

    private fun startCamCaptureLocked(
        epoch: Long, rev: Long, intentRev: Long, isStartupTrack: Boolean, corrected: Boolean
    ) {
        stopCamCaptureOnly()
        val intent = mediaIntent.snapshot()
        if (intent.camMuteRevision != intentRev || !intent.camEffective) {
            pendingCamDesiredAfterBusy = null
            updateLocalTrackLocked(camera, epoch, camera.advance(roomHandle), intent.camEffective, fromStartup = false)
            failPendingTrackLocked(epoch, rev, LifecycleTrackKind.Video)
            return
        }
        if (!checkCapturePermissionLocked(camera, epoch, isStartupTrack)) return
        val lease = camera.beginCapture()
        fun failed(reason: String) {
            if (generation != epoch || !lease.current) return
            stopCamCaptureOnly()
            finishCamUpdate(on = false, error = reason)
            mutePublishedVideoQuietly()
            failPendingTrackLocked(epoch, rev, LifecycleTrackKind.Video, reason)
        }
        try {
            val front = mutableUiState.value.frontCamera
            val capture = camStarter(camera.source, front, activeCameraPreset) { reason ->
                forEpoch(epoch) { failed(reason) }
            }
            lease.attach(capture)
            val publishedSize = checkNotNull(camera.sourceSize)
            var openedFront = front
            var awaitingFirstFrame = true
            capture.setProfileGuard { request, requested, selected, size ->
                val compatible = size == publishedSize
                if (!compatible || requested != selected) forEpoch(epoch) {
                    if (!lease.current || request != lease.facingRequest) return@forEpoch
                    val state = mutableUiState.value
                    if (state.connectionState != RoomConnectionBannerState.Connected ||
                        !mediaIntent.snapshot().camEffective || startupRollbackInFlight) return@forEpoch
                    // A newer manual switch on a running capture already owns its next open.
                    if (state.frontCamera != requested && !awaitingFirstFrame) return@forEpoch
                    if (state.frontCamera == requested && requested != selected) {
                        mutableUiState.update { it.copy(frontCamera = selected) }
                    }
                    openedFront = selected
                    if (compatible) return@forEpoch
                    if (corrected && awaitingFirstFrame) {
                        failed(AppStrings.get(S.media_cam_start_check_perm))
                        return@forEpoch
                    }
                    val starting = isStartupTrack && !startupVideoResolved && rev == startupVideoOpRev
                    stopCamCaptureOnly()
                    if (!checkCapturePermissionLocked(camera, epoch, starting)) return@forEpoch
                    mutableUiState.update { it.copy(camBusy = true, camEnabled = false) }
                    rebuildParticipants()
                    updateLocalTrackLocked(
                        camera, epoch, rev, enabled = true, fromStartup = starting,
                        selectedSize = size.takeIf { mutableUiState.value.frontCamera == selected }
                    )
                }
                compatible
            }
            capture.setOnPreviewAspectChanged { aspect ->
                if (aspect > 0f) {
                    forEpoch(epoch) {
                        if (!lease.current) return@forEpoch
                        mutableUiState.update { it.copy(localCameraAspectRatio = aspect) }
                    }
                }
            }
            capture.setOnPreviewGeometryChanged { geometry ->
                forEpoch(epoch) {
                    if (!lease.current) return@forEpoch
                    mutableUiState.update { it.copy(localCameraGeometry = geometry) }
                }
            }
            capture.setOnAvailabilityChanged { available, reason ->
                forEpoch(epoch) {
                    if (!lease.current) return@forEpoch
                    handleCameraAvailabilityLocked(epoch, rev, available, reason)
                }
            }
            localPreviewSurface?.let { capture.setPreviewSurface(it) }
            val ticket = lease.awaitFirstFrame {
                failed(AppStrings.get(S.media_cam_start_check_perm))
            }
            capture.start {
                forEpoch(epoch) {
                    if (!lease.current || !ticket.claim()) return@forEpoch
                    if (!checkCapturePermissionLocked(camera, epoch, isStartupTrack)) return@forEpoch
                    if (!mediaIntent.onMuteApplied(epoch, true, intentRev).accepted) {
                        failed(AppStrings.get(S.media_cam_start_check_perm))
                        return@forEpoch
                    }
                    awaitingFirstFrame = false
                    finishCamUpdate(on = true, error = null)
                    if (isStartupTrack && rev == startupVideoOpRev && !startupVideoResolved) {
                        reportTrackStartupResultLocked(epoch, LifecycleTrackKind.Video, TrackStartupState.Ready)
                    }
                    if (lease.current && mutableUiState.value.frontCamera != openedFront) applyCameraFacingLocked()
                }
            }
        } catch (_: Exception) {
            failed(AppStrings.get(S.media_cam_start_check_perm))
        }
    }

    private fun handleCameraAvailabilityLocked(
        epoch: Long,
        expectedRev: Long,
        available: Boolean,
        reason: String?
    ) {
        if (epoch != generation || expectedRev != camera.revision || roomHandle == 0L) return
        if (!available) {
            camera.cancelFirstFrame()
            pendingCamDesiredAfterBusy = null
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
            failPendingTrackLocked(epoch, expectedRev, LifecycleTrackKind.Video, reason)
        } else {
            val tr = mediaIntent.onSystemResume(epoch, MediaInterruptReasons.CAMERA_UNAVAILABLE)
            if ((tr.actions and MediaIntentActions.RECOVER_CAMERA) != 0L &&
                mutableUiState.value.connectionState == RoomConnectionBannerState.Connected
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

    private fun syncLocalTrackSidsAfterReconnect(room: Long) {
        if (microphone.published && !microphone.resolve(room)) {
            stopMicCaptureOnly()
            microphone.releaseSource()
        }
        if (camera.published && !camera.resolve(room)) {
            stopCamCaptureOnly()
            camera.releaseSource()
        }
        sharePublication.syncTrackSids(room)
    }

    private val participantAudio = RoomParticipantAudio(api, E2E_LOG_TAG)

    fun setParticipantLocalAudioConfig(identity: String, volumePercent: Int, locallyMuted: Boolean) {
        val clean = identity.trim()
        if (clean.isEmpty()) return
        post {
            participantAudio.set(clean, volumePercent, locallyMuted)
            applyParticipantAudioPolicyToRoomLocked(clean)
        }
    }

    fun replaceParticipantLocalAudioConfigs(
        configs: Map<String, com.cohavora.core.model.ParticipantLocalAudioPref>
    ) {
        val snapshot = configs.toMap()
        post {
            val removed = participantAudio.replace(snapshot)
            applyParticipantAudioPolicyToRoomLocked(removed = removed)
        }
    }

    fun clearParticipantLocalAudioConfigs() = replaceParticipantLocalAudioConfigs(emptyMap())

    private fun applyParticipantAudioPolicyToRoomLocked(
        targetIdentity: String? = null,
        removed: Set<String> = emptySet(),
    ) {
        val state = mutableUiState.value.connectionState
        if (state == RoomConnectionBannerState.Idle || state == RoomConnectionBannerState.Leaving) return
        participantAudio.apply(roomHandle, localIdentity, desiredSpeakerMuted, roster.audioPeers, targetIdentity, removed)
    }

    private fun syncRemoteAudioPcmDemandLocked() = remoteAudio.syncDemand(roomHandle)

    private fun mutePublishedAudioQuietly() = mutePublishedQuietly(microphone)
    private fun mutePublishedVideoQuietly() = mutePublishedQuietly(camera)

    private fun mutePublishedQuietly(track: LocalMediaTrack) {
        if (roomHandle == 0L || !track.published) return
        val epoch = generation
        val intent = mediaIntent.snapshot()
        val revision = if (track.video) intent.camMuteRevision else intent.micMuteRevision
        val muted = !(if (track.video) intent.camEffective else intent.micEffective)
        track.mute(roomHandle, muted = true, quietly = true) { status, _ ->
            if (status == 0 && muted) mediaIntent.onMuteApplied(epoch, track.video, revision)
        }
    }

    private fun stopMicCaptureOnly() {
        speechTranscriptCoordinator.incrementSpeechMicEpoch()
        microphone.stopCapture()
        localSpeaking = false
    }

    private fun stopCamCaptureOnly() = camera.stopCapture()

    private fun stopLocalMediaCapturers() {
        stopMicCaptureOnly()
        stopCamCaptureOnly()
    }

    private fun startTickerIfNeeded(epoch: Long) {
        if (tickerTask != null) return
        speakingRefreshTask = owner.scheduleWithFixedDelay({
            if (generation == epoch && roster.hasSpeaking(epoch)) {
                refreshSpeaking()
            }
        }, 100L, 100L, TimeUnit.MILLISECONDS)
        tickerTask = owner.scheduleWithFixedDelay({
            forEpoch(epoch) {
                refreshRoster(onlyIfChanged = true)
                chat.attachments.recover(nativeRoomGeneration, force = false)
                qos.tick()
                frameTrace.tick()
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

    internal fun pollQosStatsForTesting(): Boolean {
        if (closed.get()) return false
        post(qos::poll)
        return flushOwnerForTesting() && qos.drainForTesting() && flushOwnerForTesting()
    }

    private fun readRoster(inbound: InboundRoom? = null): Array<KernelV1.RoomParticipant>? {
        val room = roomHandle
        if (room == 0L || (inbound == null && mutableUiState.value.connectionState != RoomConnectionBannerState.Connected)) return null
        return runCatchingLogged(E2E_LOG_TAG, "read_room_participants") { api.roomParticipants(room) }.getOrNull()
    }

    private fun forIncoming(epoch: Long, action: (InboundRoom) -> Unit) {
        val received = inboundRoom
        forEpoch(epoch) {
            val active = inboundRoom ?: return@forEpoch
            if (closed.get() || active.epoch != epoch || active.room != roomHandle ||
                (received != null && received.nativeGeneration != active.nativeGeneration) ||
                (active.reconnecting && active.nativeGeneration <= 0L) ||
                api.roomSessionGeneration(active.room) != active.nativeGeneration
            ) return@forEpoch
            action(active)
        }
    }

    // A queued packet can outlive a same-identity replacement, even before
    // the next UI roster poll. Read a full roster only on a membership change.
    private fun eventPeer(active: InboundRoom, identity: String, participantSid: String): RoomPeer? {
        if (identity.isBlank() || participantSid.isBlank() || active.nativeGeneration <= 0L) return null
        val current = roster.active[identity]
        val valid = api.hasRemoteParticipant(active.room, identity, participantSid)
        if (!valid && current?.sid != participantSid) return null
        if (valid && current?.sid == participantSid && current.generation == active.nativeGeneration) return current
        val snapshot = readRoster(active) ?: return null
        if (api.roomSessionGeneration(active.room) != active.nativeGeneration) return null
        if (roster.sync(snapshot, active.nativeGeneration, onlyIfChanged = true)) rebuildParticipants()
        return roster.active[identity]?.takeIf { valid && it.sid == participantSid }
    }

    private fun refreshAttachmentPeer(identity: String): RoomPeer? {
        val snapshot = readRoster() ?: return null
        val remote = snapshot.singleOrNull { !it.isLocal && it.identity == identity }
        val current = roster.active[identity]
        // Identity-only send, legacy receive or a new sender before the first poll.
        if (remote == null && current == null) return null
        if (remote != null && current != null && current.generation == nativeRoomGeneration &&
            current.sid == remote.sid && (current.sid.isNotEmpty() ||
                roster.snapshot.any { !it.isLocal && it.identity == identity && it.sid == remote.sid })
        ) return current
        if (roster.sync(snapshot, nativeRoomGeneration, onlyIfChanged = true)) rebuildParticipants()
        return if (remote == null) null else roster.active[identity]
    }

    private fun syncRoster(onlyIfChanged: Boolean = false): Boolean {
        val snapshot = readRoster() ?: return false
        snapshot.firstOrNull { it.isLocal }?.let { localIdentity = it.identity }
        return roster.sync(snapshot, nativeRoomGeneration, onlyIfChanged)
    }

    private fun refreshRoster(onlyIfChanged: Boolean = false) {
        if (syncRoster(onlyIfChanged)) {
            rebuildParticipants()
        } else if (onlyIfChanged) {
            val metrics = videoRenderRouter.metrics.value
            mutableUiState.update { if (it.rendererMetrics == metrics) it else it.copy(rendererMetrics = metrics) }
        }
    }

    private fun refreshSpeaking() {
        mutableUiState.update { state ->
            val rows = roster.refreshSpeaking(state.participants, localSpeaking)
            if (rows === state.participants) state else state.copy(participants = rows)
        }
    }

    private fun rebuildParticipants() {
        ++participantRebuildsForTesting
        val projection = roster.project(
            remoteMediaPlanEnabled,
            kindOf = { ParticipantKind.fromNative(api.participantKind(roomHandle, it)) },
            local = { participant, kind ->
                if (participant == null) buildLocalParticipant() else buildLocalParticipant(
                    identityOverride = participant.identity,
                    nameOverride = resolveParticipantName(participant.name, effectiveLocalDisplayName()),
                    kindOverride = kind
                )
            }
        )
        val screenShareKey = projection.shareKey
        val subscribedKeys = projection.subscribedKeys
        val list = projection.rows
        val localIsHostNow = isLocalHostOrCohostLocked()
        mutableUiState.update {
            val nextShareSize = if (screenShareKey == it.activeScreenShareTrackKey) it.activeScreenShareSize else null
            val nextRemoteSizes = if (it.remoteVideoSizes.isEmpty()) {
                it.remoteVideoSizes
            } else {
                it.remoteVideoSizes.filterKeys { key -> key in subscribedKeys || key == screenShareKey }
            }
            val nextSpotlight = it.spotlightParticipantId?.takeIf { spotId ->
                list.any { member -> member.identity == spotId }
            }
            it.copy(
                participants = list,
                activeScreenShareTrackKey = screenShareKey,
                activeScreenShareSize = nextShareSize,
                remoteVideoSizes = nextRemoteSizes,
                rendererMetrics = videoRenderRouter.metrics.value,
                subscribedVideoTrackKeys = subscribedKeys,
                renderedVideoTrackKeys = it.renderedVideoTrackKeys.intersect(subscribedKeys),
                localIsHost = localIsHostNow,
                spotlightParticipantId = nextSpotlight
            )
        }
        remoteControlController.onRemoteShareTrackChanged(projection.sharePeerId, projection.shareSid)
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

    private fun buildDegradedBannerMessage(snap: SessionLifecycleSnapshot): String {
        if (snap.listenOnly) {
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

    private fun MeetingRoomUiState.withLifecycle(snap: SessionLifecycleSnapshot) = copy(
        startupPhase = mapLifecyclePhase(snap.phase),
        startupOutcome = snap.startupOutcome,
        audioStartupState = snap.audioState,
        videoStartupState = snap.videoState,
        startupCommitted = snap.startupCommitted,
        operationalReady = snap.operationalReady,
        connectionState = if (snap.reconnectPending) RoomConnectionBannerState.Reconnecting else connectionState
    )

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
        startupPermissions.clear()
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
        val endedKey = mutableUiState.value.sessionKey
        cleanupCurrentSession(keepRuntime = true)
        val terminal = lifecycle.completeTeardown(expectedEpoch).snapshot
        logLifecycle(expectedEpoch, "rollback", terminal)
        mutableUiState.update {
            MeetingRoomUiState(
                connectionState = RoomConnectionBannerState.Idle,
                bannerMessage = reason,
                rendererMetrics = videoRenderRouter.metrics.value,
                assistant = meetingAssistant.currentUiSnapshot(),
            ).withLifecycle(terminal)
        }
        publishSessionEnded(endedKey, endedId, reason)
    }

    private fun reportTrackStartupResultLocked(
        expectedEpoch: Long,
        track: LifecycleTrackKind,
        result: TrackStartupState,
        failureReason: String? = null,
        fatalEncryptionError: Boolean = false,
    ) {
        val tr = lifecycle.onTrackStartupResult(expectedEpoch, track, result, fatalEncryptionError)
        if (!tr.accepted) {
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
            if (tr.snapshot.listenOnly &&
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
        mutableUiState.update { it.withLifecycle(tr.snapshot).copy(bannerMessage = banner ?: it.bannerMessage) }
        if ((tr.actions and (SessionLifecycleActions.NOTIFY_OPERATIONAL_READY or SessionLifecycleActions.NOTIFY_DEGRADED)) != 0L) {
            recordSettledStartup(expectedEpoch, tr.snapshot)
            logLifecycle(expectedEpoch, "startup_settled", tr.snapshot)
        } else {
            logLifecycle(expectedEpoch, "track_${track.name}_${result.name}", tr.snapshot)
        }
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
        retireInboundRoom()
        if (disconnect.cancel()) {
            diagnosticEvent(generation, MeetingDiagnosticEvent.SessionStopped, MeetingDiagnosticStage.Leaving,
                MeetingDiagnosticOutcome.Cancelled)
            lifecycle.completeTeardown(generation)
        }
        sharePublication.stop()
        bannerIsStartupMediaDegraded = false
        startupPermissions.clear()
        speechTranscriptCoordinator.cleanupSessionLocked()
        resetMeetingAssistantLocked()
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
        microphone.advance(roomHandle)
        camera.advance(roomHandle)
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
        chat.resetOnLeave()
        roster.reset()
        encryption.reset()
        qos.reset()
        ++connectionEpoch
        mutableLiveTicker.value = MeetingLiveTickerUi()
        audioInterruptedBySystem = false
        desiredSpeakerMuted = false
        preferredAudioRoute = AudioRoute.SystemDefault
        mediaIntent.reset()

        stopLocalMediaCapturers()
        videoRenderRouter.bindEpoch(null)
        runCatchingLogged(E2E_LOG_TAG, "abandon_audio_focus") { audioFocusAbandoner() }
        runCatchingLogged(E2E_LOG_TAG, "stop_audio_hotplug") { audioHotplugStopper() }
        runCatchingLogged(E2E_LOG_TAG, "release_audio_route") { audioRouteReleaser() }

        if (danmakuPollConfigured) {
            runCatchingLogged(E2E_LOG_TAG, "retire_danmaku_poll") { danmakuPollController.retire() }
            danmakuPollConfigured = false
        }
        localCohostIdentities = emptySet()
        if (api === NativeKernelRoomApi) {
            runCatchingLogged(E2E_LOG_TAG, "retire_media_effects") {
                mediaEffectsController.retire()
                settingsPreview.effectsRetiredOnOwner()
            }
        }
        if (roomHandle != 0L) {
            whiteboardCoordinator.retireOnRoomDestroy(roomHandle)
            synchronized(statsLifetimeLock) {
                runCatchingLogged(E2E_LOG_TAG, "destroy_room") { api.destroyRoom(roomHandle) }
                roomHandle = 0L
            }
        }
        whiteboardCoordinator.resetState()
        microphone.releaseSource(effectsRetired = true)
        camera.releaseSource(effectsRetired = true)
        localIdentity = ""
        activeRoomSid = ""
        nativeRoomGeneration = 0L
        pendingMicDesiredAfterBusy = null
        pendingCamDesiredAfterBusy = null
        participantNameResolver = { null }
        reconnectPreviousNativeGeneration = 0L
        viewport.retireRoom()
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
        if (changed && roomHandle != 0L && (camera.published || screenVideoPublishedSid.isNotEmpty())) {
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
    fun recoverEncryptionKey(keyBytes: ByteArray, onResult: ((Boolean) -> Unit)? = null) =
        encryption.recover(keyBytes, onResult)

    suspend fun createInviteKeyForActiveRoom(): Long = encryption.createInviteKey()

    private fun submitTask(action: () -> Unit): Boolean = submitTask(onDiscard = {}, action = action)

    private fun submitTask(onDiscard: () -> Unit, action: () -> Unit): Boolean {
        if (closed.get()) return false
        pendingOneShotTasks.incrementAndGet()
        val submitted = runCatchingLogged(E2E_LOG_TAG, "submit_owner_task") {
            owner.execute {
                try {
                    if (closed.get()) onDiscard() else action()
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
        handleCameraAvailabilityLocked(generation, camera.revision, available, reason)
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
                    settingsPreview.closeOnOwner()
                    cleanupCurrentSession(keepRuntime = false)
                    closeOwnedResources()
                } finally {
                    runCatchingLogged(E2E_LOG_TAG, "close_danmaku_poll") { danmakuPollController.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_media_effects") { mediaEffectsController.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_speech_transcript") { speechTranscriptCoordinator.close() }
                    runCatchingLogged(E2E_LOG_TAG, "destroy_text_dedup") { chat.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_attachment_transfers") { transfers.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_lifecycle") { lifecycle.close() }
                    runCatchingLogged(E2E_LOG_TAG, "close_media_intent") { mediaIntent.close() }
                    owner.shutdown()
                    qos.close()
                }
            }
        }
    }

    private fun applyRemoteMedia(epoch: Long, action: (RoomMediaSnapshot) -> Boolean) = forEpoch(epoch) {
        val state = mutableUiState.value.connectionState
        if (state == RoomConnectionBannerState.Leaving || state == RoomConnectionBannerState.Idle) return@forEpoch
        val changed = syncRoster(onlyIfChanged = true)
        val snapshot = RoomMediaSnapshot(state, nativeRoomGeneration, reconnectPreviousNativeGeneration, remoteMediaPlanEnabled)
        if (action(snapshot) || changed) rebuildParticipants()
    }

    private inner class KernelEventsBridge(private val epoch: Long) : RoomMediaEvents(
        epoch = epoch,
        peers = roster,
        video = videoRenderRouter,
        live = { generation == epoch && !closed.get() },
        audio = remoteAudio,
        update = { applyRemoteMedia(epoch, it) },
        readGeneration = {
            runCatchingLogged(E2E_LOG_TAG, "read_room_gen_subscribed") { api.roomSessionGeneration(roomHandle) }
                .getOrDefault(0L)
        },
    ) {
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
            val endedKey = mutableUiState.value.sessionKey
            cleanupCurrentSession(keepRuntime = true)
            val terminal = lifecycle.completeTeardown(epoch).snapshot
            logLifecycle(epoch, "disconnected", terminal)
            mutableUiState.value = MeetingRoomUiState(
                bannerMessage = msg,
                rendererMetrics = videoRenderRouter.metrics.value,
                assistant = meetingAssistant.currentUiSnapshot(),
            ).withLifecycle(terminal)
            publishSessionEnded(endedKey, endedId, msg)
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

        override fun onPacket(origin: Int, participant: String, topic: String, payload: ByteArray) =
            onPacket(origin, participant, null, topic, payload)

        override fun onPacket(
            origin: Int, participant: String, participantSid: String?, topic: String, payload: ByteArray,
        ) = forIncoming(epoch) { active ->
            val peer = when (origin) {
                KernelV1.Events.SENDER_REMOTE -> {
                    if (participantSid == null) {
                        if (active.reconnecting) return@forIncoming
                        null
                    } else eventPeer(active, participant, participantSid) ?: return@forIncoming
                }
                KernelV1.Events.SENDER_SERVER -> {
                    if (participant.isNotEmpty() || !participantSid.isNullOrEmpty()) return@forIncoming
                    null
                }
                KernelV1.Events.SENDER_LOCAL -> {
                    if (participant != localIdentity) return@forIncoming
                    null
                }
                else -> return@forIncoming
            }
            val cleanTopic = topic.trim()
            val effectiveHost = whiteboardCoordinator.trustedWhiteboardAuthority.trim()
            if (topic == "system") {
                val server = origin == KernelV1.Events.SENDER_SERVER && participant.isEmpty()
                if (!server) return@forIncoming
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
                return@forIncoming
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
                    return@forIncoming
                }
            }
            if ((cleanTopic == CONTROL_TOPIC || cleanTopic == MODERATION_TOPIC ||
                    cleanTopic == AnnotationPacketCodec.SCOPED_TOPIC || cleanTopic == RemoteControlProtocol.TOPIC) &&
                (origin != KernelV1.Events.SENDER_REMOTE || participant.isBlank())) return@forIncoming
            if (cleanTopic == CONTROL_TOPIC) {
                val obj = runCatchingLogged(E2E_LOG_TAG, "parse_control_packet") { JSONObject(payload.toString(Charsets.UTF_8)) }.getOrNull() ?: return@forIncoming
                if (obj.optString("type") == "hand") {
                    roster.setHand(participant, obj.optBoolean("raised", false))
                    rebuildParticipants()
                }
            } else if (cleanTopic == MODERATION_TOPIC) {
                if (participant.isBlank() || participant == localIdentity) return@forIncoming
                val handCmd = if (api === NativeKernelRoomApi) {
                    ProtocolNative.moderationDecodeHandCommand(payload, System.currentTimeMillis())
                        ?.let { runCatching { JSONObject(it) }.getOrNull() }
                } else {
                    null
                }
                if (handCmd != null) {
                    if (handCmd.optBoolean("raise")) {
                        roster.setHand(participant, handCmd.optBoolean("raised"))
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
                        if (!allowed) return@forIncoming
                        if (target.isEmpty()) {
                            if (MeetingModerationCodec.authorizeAction(
                                    false, participant, participant, localIdentity,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                )
                            ) {
                                mutableUiState.update { it.copy(handRaised = false) }
                            }
                            roster.raised.toList().forEach { uid ->
                                if (MeetingModerationCodec.authorizeAction(
                                        false, participant, participant, uid,
                                        effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                    )
                                ) {
                                    roster.setHand(uid, false)
                                }
                            }
                        } else {
                            if (target == localIdentity) {
                                mutableUiState.update { it.copy(handRaised = false) }
                            }
                            roster.setHand(target, false)
                        }
                    }
                    rebuildParticipants()
                } else {
                    val modObj = runCatchingLogged(E2E_LOG_TAG, "parse_moderation_json") {
                        JSONObject(payload.toString(Charsets.UTF_8))
                    }.getOrNull() ?: return@forIncoming
                    val cmdName = modObj.optString("command", "").trim()
                    val claimedSender = modObj.optString("senderIdentity", "").trim()
                    if (claimedSender.isNotEmpty() && claimedSender != participant) return@forIncoming
                    val target = modObj.optString("targetIdentity", "").trim()
                    when (cmdName) {
                        "mute_all" -> {
                            val senderAuthorizedForRoom = MeetingModerationCodec.authorizeAction(
                                false, participant, claimedSender, "__room__",
                                effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_UNMUTE_ALL,
                            )
                            if (!senderAuthorizedForRoom) return@forIncoming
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
                            ) return@forIncoming
                            mutableUiState.update { it.copy(allMutedByHost = false) }
                        }
                        "mute_participant" -> {
                            if (target != localIdentity || !MeetingModerationCodec.authorizeAction(
                                    false, participant, claimedSender, localIdentity,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_MUTE_PARTICIPANT,
                                )
                            ) return@forIncoming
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
                            ) return@forIncoming
                            val nextSpot = target.takeIf { it.isNotEmpty() }
                            mutableUiState.update { it.copy(spotlightParticipantId = nextSpot) }
                        }
                        "raise_hand" -> {
                            roster.setHand(participant, modObj.optBoolean("valueBool", true))
                            rebuildParticipants()
                        }
                        "lower_hand" -> {
                            if (!MeetingModerationCodec.authorizeAction(
                                    false, participant, claimedSender, target,
                                    effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                )
                            ) return@forIncoming
                            if (target.isEmpty()) {
                                if (MeetingModerationCodec.authorizeAction(
                                        false, participant, claimedSender, localIdentity,
                                        effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                    )
                                ) {
                                    mutableUiState.update { it.copy(handRaised = false) }
                                }
                                roster.raised.toList().forEach { uid ->
                                    if (MeetingModerationCodec.authorizeAction(
                                            false, participant, claimedSender, uid,
                                            effectiveHost, localCohostIdentities, ProtocolNative.MOD_ACTION_LOWER_HAND,
                                        )
                                    ) {
                                        roster.setHand(uid, false)
                                    }
                                }
                            } else {
                                if (target == localIdentity) {
                                    mutableUiState.update { it.copy(handRaised = false) }
                                }
                                roster.setHand(target, false)
                            }
                            rebuildParticipants()
                        }
                    }
                }
            } else if (cleanTopic == AnnotationPacketCodec.SCOPED_TOPIC) {
                val (owner, sid) = syncAnnotationSource() ?: return@forIncoming
                val msg = AnnotationPacketCodec.decode(participant, payload) ?: return@forIncoming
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
                chat.receivePacket(participant, peer, payload)
            } else if (cleanTopic in CHAT_TOPICS) {
                chat.receiveText(participant, payload.toString(Charsets.UTF_8))
            }
        }

        override fun onTranscription(
            speaker: String, segmentId: String, text: String, sourceText: String,
            language: String, timestampMs: Long, isFinal: Boolean, translated: Boolean,
        ) = onTranscription(speaker, null, segmentId, text, sourceText, language, timestampMs, isFinal, translated)

        override fun onTranscription(
            speaker: String, speakerSid: String?, segmentId: String, text: String, sourceText: String,
            language: String, timestampMs: Long, isFinal: Boolean, translated: Boolean,
        ) = forIncoming(epoch) { active ->
            val local = speakerSid != "" && speaker.isNotEmpty() && speaker == localIdentity
            // The caption agent may differ from the speaker. Unbound system
            // segments have no subject SID and retain their original label.
            if (!speakerSid.isNullOrEmpty()) {
                if (local) {
                    val member = readRoster(active)?.singleOrNull { it.isLocal && it.identity == speaker }
                    if (member?.sid != speakerSid || api.roomSessionGeneration(active.room) != active.nativeGeneration) {
                        return@forIncoming
                    }
                } else if (eventPeer(active, speaker, speakerSid) == null) return@forIncoming
            }
            speechTranscriptCoordinator.ingestNativeTranscriptionLocked(
                speaker, segmentId, text, sourceText, language, timestampMs, isFinal, translated,
                local, speakerSid,
            )
        }

        override fun onText(participant: String, topic: String, streamId: String, utf8: ByteArray) =
            onText(participant, null, topic, streamId, utf8)

        override fun onText(
            participant: String, participantSid: String?, topic: String, streamId: String, utf8: ByteArray,
        ) = forIncoming(epoch) { active ->
            if (participant.isNotEmpty() && participant != localIdentity) {
                if (participantSid == null) {
                    if (active.reconnecting) return@forIncoming
                } else if (eventPeer(active, participant, participantSid) == null) return@forIncoming
            }
            val cleanTopic = topic.trim()
            if (cleanTopic in LiveTranscriptAggregator.CAPTION_TOPICS) {
                val isLocal = participant.isNotEmpty() && participant == localIdentity
                speechTranscriptCoordinator.ingestCaptionTextStreamLocked(participant, streamId, utf8, isLocal)
            } else if (cleanTopic in CHAT_TOPICS) {
                chat.receiveText(participant, utf8.toString(Charsets.UTF_8))
            }
        }

        override fun onDataTrack(participant: String, sid: String, name: String, encrypted: Boolean) = Unit
        override fun onDataTrackRemoved(participant: String, sid: String) = Unit

        override fun onSipDtmf(participant: String, code: Int, digit: String) = forEpoch(epoch) {
            // Validated by active room epoch; keep tone values unlogged.
        }

        override fun onEncryption(participant: String, sid: String, state: Int) = forEpoch(epoch) {
            encryption.onEncryption(participant, localIdentity, state)
        }

        override fun onRpc(
            requestId: String,
            caller: String,
            method: String,
            payload: ByteArray,
            timeoutMs: Long
        ): KernelV1.RpcReply = KernelV1.RpcReply.failure(-32601, "Method not handled")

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
        if (api !== NativeKernelRoomApi) return 0L
        return settingsPreview.acquire(width, height)
    }

    fun releaseSettingsPreviewVideoSource(sourceHandle: Long) {
        if (api === NativeKernelRoomApi) settingsPreview.release(sourceHandle)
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

    private fun canSendAttachment(step: OutboundAttachmentStep) = chat.attachments.canSend(generation, step)

    private fun updateOutgoingProgressLocked(step: OutboundAttachmentStep) {
        chat.attachments.progress(generation, step)
    }

    companion object {
        private const val E2E_LOG_TAG = "CohavoraE2E"
        private const val PLACEHOLDER_PARTICIPANT_NAME = "participant-name"

        const val LOCAL_CAMERA_KEY = "__local_camera__"
        const val WINDOWS_CHAT_TOPIC = "chat"
        const val CHAT_TOPIC = "lk.chat"
        const val CONTROL_TOPIC = "cohavora.control"
        const val MODERATION_TOPIC = "cohavora.moderation"

        private val CHAT_TOPICS = setOf("lk.chat", "")

        private const val CONN_CONNECTED = 2
        private const val CONN_RECONNECTING = 3

        private const val TRACK_SOURCE_CAMERA = 1
        private const val TRACK_SOURCE_MICROPHONE = 2

        @JvmOverloads
        fun createForHostTest(
            context: Context,
            api: KernelRoomApi = NativeKernelRoomApi,
            microphonePermissionGranted: Boolean = false,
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
                permissionChecker = { it == Manifest.permission.RECORD_AUDIO && microphonePermissionGranted },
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
