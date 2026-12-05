// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.host

import android.Manifest
import android.app.Application
import android.content.pm.PackageManager
import android.os.Build
import android.util.Log
import androidx.lifecycle.AndroidViewModel
import com.cohavora.kernel.AndroidTlsTrustBridge
import com.cohavora.kernel.CohavoraKernelBridge
import com.cohavora.kernel.KernelV1
import java.net.URI
import java.util.concurrent.RejectedExecutionException
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.ScheduledThreadPoolExecutor
import java.util.concurrent.ThreadFactory
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.update

internal enum class Phase { Idle, Joining, Connected, Reconnecting, Leaving }
internal data class Member(val identity: String, val name: String, val isLocal: Boolean)
internal data class RoomUiState(
    val phase: Phase = Phase.Idle,
    val members: List<Member> = emptyList(),
    val microphoneOn: Boolean = false,
    val microphoneBusy: Boolean = false,
    val message: String? = null,
)

internal class RoomViewModel(application: Application) : AndroidViewModel(application) {
    private val owner = ScheduledThreadPoolExecutor(1, ThreadFactory { Thread(it, "cohavora-room-owner") }).apply {
        removeOnCancelPolicy = true
        executeExistingDelayedTasksAfterShutdownPolicy = false
    }
    private val closed = AtomicBoolean(false)
    private val renderer = SessionVideoRenderer()
    private val mutableState = MutableStateFlow(RoomUiState())
    val state = mutableState.asStateFlow()
    val preview = renderer.preview

    // Native Room, microphone source and all control operations belong to owner.
    private var runtime = 0L
    private var room = 0L
    private var generation = 0L
    private var rosterTask: ScheduledFuture<*>? = null
    private var leaveTimeout: ScheduledFuture<*>? = null
    private var audioSource = 0L
    private var audioPublished = false
    private var capture: MicrophoneCapture? = null
    private var micRevision = 0L
    private var foreground = true
    @Volatile private var completedLeaveEpoch = 0L

    fun setForeground(visible: Boolean) = post {
        if (foreground == visible) return@post
        foreground = visible
        if (room == 0L || state.value.phase == Phase.Leaving) return@post
        renderer.bind(if (visible && state.value.phase != Phase.Reconnecting) generation else null)
        if (!visible && (state.value.microphoneOn || state.value.microphoneBusy)) {
            ++micRevision
            stopCapture()
            mutePublishedTrack()
            finishMicrophone(false, null)
        }
    }

    fun join(endpoint: String, accessToken: String) = post {
        if (state.value.phase != Phase.Idle) return@post
        val url = endpoint.trim()
        val token = accessToken.trim()
        val uri = runCatching { URI(url) }.getOrNull()
        val localDebug = BuildConfig.DEBUG && uri?.scheme == "ws" &&
            uri.host in listOf("localhost", "127.0.0.1", "[::1]")
        if (uri?.host.isNullOrEmpty() || uri?.userInfo != null || token.isEmpty() ||
            (uri?.scheme != "wss" && !localDebug)) {
            message("请输入 WSS 服务器地址和房间令牌")
            return@post
        }
        mutableState.value = RoomUiState(phase = Phase.Joining)
        val epoch = ++generation
        try {
            if (runtime == 0L) runtime = CohavoraKernelBridge.nativeInit(
                Build.VERSION.RELEASE, Build.MODEL, AndroidTlsTrustBridge())
            if (runtime == 0L) return@post finishRoom("会议内核初始化失败")
            renderer.bind(epoch)
            room = KernelV1.createRoom(runtime, Events(epoch))
            if (room == 0L) return@post finishRoom("无法创建房间")
            val status = CohavoraKernelBridge.nativeConnectAsync(room, url, token, 15_000, localDebug, false) { result, _ ->
                forRoom(epoch) {
                    if (state.value.phase != Phase.Leaving) {
                        if (result == 0) connected() else finishRoom("加入失败，请检查服务器和房间令牌（$result）")
                    }
                }
            }
            if (status != 0) finishRoom("无法提交入会请求（$status）")
        } catch (_: LinkageError) {
            finishRoom("无法加载 Android 会议内核")
        } catch (_: Exception) {
            finishRoom("无法初始化会议连接")
        }
    }

    fun leave() = post {
        if (room == 0L || state.value.phase == Phase.Leaving) return@post
        mutableState.update { it.copy(phase = Phase.Leaving, microphoneOn = false, microphoneBusy = false, message = null) }
        stopCapture()
        renderer.bind(null)
        rosterTask?.cancel(false)
        val epoch = generation
        val status = CohavoraKernelBridge.nativeDisconnectAsync(room) { result, _ ->
            if (BuildConfig.DEBUG && result == 0) {
                completedLeaveEpoch = epoch
                Log.d("CohavoraSession", "leave_completed epoch=$epoch")
            }
            forRoom(epoch) { finishRoom(if (result == 0) null else "退房结束（$result）") }
        }
        if (status != 0) {
            finishRoom(null)
        } else {
            leaveTimeout = owner.schedule({
                if (generation == epoch && room != 0L) finishRoom("退房超时，已释放本地会话")
            }, 8, TimeUnit.SECONDS)
        }
    }

    fun permissionDenied() = post { message("启用麦克风需要录音权限") }

    fun setMicrophone(enabled: Boolean) = post {
        if (!foreground || state.value.phase != Phase.Connected || state.value.microphoneBusy ||
            state.value.microphoneOn == enabled) return@post
        if (enabled && getApplication<Application>().checkSelfPermission(Manifest.permission.RECORD_AUDIO) !=
            PackageManager.PERMISSION_GRANTED) return@post message("启用麦克风需要录音权限")
        val epoch = generation
        val revision = ++micRevision
        mutableState.update { it.copy(microphoneBusy = true, message = null) }
        if (!enabled) stopCapture()
        if (audioPublished) {
            val status = KernelV1.setLocalAudioMuted(room, audioSource, !enabled) { result, _, _, _, _, _ ->
                forRoom(epoch) {
                    if (revision != micRevision) return@forRoom
                    if (result == 0 && enabled) startCapture(epoch, revision)
                    else finishMicrophone(false, if (result == 0) null else "麦克风状态更新失败（$result）")
                }
            }
            if (status != 0) finishMicrophone(false, "麦克风状态更新失败（$status）")
        } else if (enabled) {
            if (audioSource == 0L) audioSource = KernelV1.createAudio(runtime, MicrophoneCapture.RATE, 1, 80)
            if (audioSource == 0L) return@post finishMicrophone(false, "无法创建麦克风音轨")
            KernelV1.muteAudioOnReconnect(audioSource)
            val status = KernelV1.publishAudio(room, audioSource, 2, "microphone", "opus", 0, true, false) { result, _, publishedSid, _, _, _ ->
                forRoom(epoch) {
                    if (result == 0 && !publishedSid.isNullOrEmpty()) {
                        audioPublished = true
                        if (revision == micRevision && state.value.phase == Phase.Connected) startCapture(epoch, revision)
                        else mutePublishedTrack()
                    } else if (revision == micRevision) {
                        finishMicrophone(false, "麦克风发布失败（$result）")
                    }
                }
            }
            if (status != 0) finishMicrophone(false, "麦克风发布失败（$status）")
        } else {
            finishMicrophone(false, null)
        }
    }

    private fun startCapture(epoch: Long, revision: Long) {
        try {
            capture = MicrophoneCapture.start(audioSource) {
                forRoom(epoch) {
                    if (revision != micRevision) return@forRoom
                    stopCapture()
                    mutePublishedTrack()
                    finishMicrophone(false, "麦克风采集已停止")
                }
            }
            finishMicrophone(true, null)
        } catch (_: Exception) {
            mutePublishedTrack()
            finishMicrophone(false, "无法启动麦克风，请检查权限和设备")
        }
    }

    private fun stopCapture() {
        capture?.close()
        capture = null
    }

    private fun mutePublishedTrack() {
        if (state.value.phase != Phase.Connected) return
        if (audioPublished) KernelV1.setLocalAudioMuted(room, audioSource, true) { _, _, _, _, _, _ -> }
    }

    private fun finishMicrophone(on: Boolean, failure: String?) {
        mutableState.update { it.copy(microphoneOn = on, microphoneBusy = false, message = failure) }
    }

    private fun connected() {
        if (state.value.phase == Phase.Connected || state.value.phase == Phase.Leaving) return
        val recovered = state.value.phase == Phase.Reconnecting
        if (recovered && foreground) renderer.bind(generation)
        mutableState.update { it.copy(phase = Phase.Connected, message = null) }
        refreshMembers()
        if (rosterTask == null) rosterTask = owner.scheduleWithFixedDelay(::refreshMembers, 1, 1, TimeUnit.SECONDS)
        if (recovered) mutePublishedTrack()
    }

    private fun refreshMembers() {
        if (room == 0L || state.value.phase != Phase.Connected) return
        val snapshot = KernelV1.roomParticipants(room) ?: return
        val members = snapshot.map { Member(it.identity, it.name.ifBlank { it.identity }, it.isLocal) }
            .sortedWith(compareByDescending<Member> { it.isLocal }.thenBy { it.name }.thenBy { it.identity })
        mutableState.update { it.copy(members = members) }
    }

    private fun reconnecting() {
        if (state.value.phase != Phase.Connected) return
        ++micRevision
        stopCapture()
        renderer.bind(null)
        mutableState.update { it.copy(phase = Phase.Reconnecting, members = emptyList(),
            microphoneOn = false, microphoneBusy = false) }
    }

    private fun finishRoom(failure: String?) {
        ++generation
        ++micRevision
        rosterTask?.cancel(false)
        rosterTask = null
        leaveTimeout?.cancel(false)
        leaveTimeout = null
        renderer.bind(null)
        stopCapture()
        if (room != 0L) CohavoraKernelBridge.nativeDestroyRoom(room)
        room = 0L
        if (audioSource != 0L) KernelV1.destroyAudio(audioSource)
        audioSource = 0L
        audioPublished = false
        mutableState.value = RoomUiState(message = failure)
    }

    private fun message(text: String) = mutableState.update { it.copy(message = text) }

    private fun post(action: () -> Unit) {
        if (closed.get()) return
        try {
            owner.execute { if (!closed.get()) action() }
        } catch (_: RejectedExecutionException) {
            // ViewModel teardown won the race with the callback.
        }
    }

    private fun forRoom(epoch: Long, action: () -> Unit) = post {
        if (room != 0L && generation == epoch) action()
    }

    override fun onCleared() {
        if (!closed.compareAndSet(false, true)) return
        renderer.close()
        owner.execute {
            try {
                finishRoom(null)
                if (runtime != 0L) CohavoraKernelBridge.nativeShutdown(runtime)
            } finally {
                runtime = 0
                owner.shutdown()
            }
        }
    }

    private inner class Events(private val epoch: Long) : KernelV1.Events {
        override fun onConnectionStateChanged(state: Int) = forRoom(epoch) {
            when (state) {
                2 -> connected()
                3 -> reconnecting()
            }
        }
        override fun onConnected() = forRoom(epoch, ::connected)
        override fun onDisconnected(reasonCode: Int, safeDetail: String?) = forRoom(epoch) {
            if (state.value.phase == Phase.Connected || state.value.phase == Phase.Reconnecting) {
                finishRoom("会议连接已断开")
            }
        }
        override fun onReconnecting() = forRoom(epoch, ::reconnecting)
        override fun onReconnected() = forRoom(epoch, ::connected)
        override fun onError(status: Int, safeDetail: String?) = Unit
        override fun onSubscribed(participant: String, sid: String, kind: Int, source: Int) = forRoom(epoch, ::refreshMembers)
        override fun onUnsubscribed(participant: String, sid: String, kind: Int) {
            renderer.removeTrack(epoch, sid)
            forRoom(epoch, ::refreshMembers)
        }
        override fun onVideo(participant: String, sid: String, frame: Long) {
            if (BuildConfig.DEBUG && completedLeaveEpoch == epoch) {
                Log.w("CohavoraSession", "frame_after_leave epoch=$epoch")
            }
            renderer.offer(epoch, participant, sid, frame)
        }
        override fun onAudio(participant: String?, sid: String?, pcm: ShortArray?, sampleRate: Int, channels: Int) = Unit
        override fun onPacket(participant: String?, topic: String?, payload: ByteArray?) = Unit
        override fun onText(participant: String?, topic: String?, streamId: String?, utf8: ByteArray?) = Unit
        override fun onDataTrack(participant: String?, sid: String?, name: String?, encrypted: Boolean) = Unit
        override fun onDataTrackRemoved(participant: String?, sid: String?) = Unit
        override fun onEncryption(participant: String?, sid: String?, state: Int) = Unit
        override fun onRpc(requestId: String?, caller: String?, method: String?, payload: ByteArray?, timeoutMs: Long) =
            KernelV1.RpcReply.failure(1500, "Unsupported method")
    }
}
