// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.kernel.DanmakuPollNative
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.getAndUpdate
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext
import org.json.JSONArray
import org.json.JSONObject
import java.util.concurrent.atomic.AtomicLong

/**
 * Controlled 8-color danmaku palette synchronized with `danmaku_protocol.cpp`.
 */
object DanmakuPalette {
    val hexColors: List<String> = listOf(
        "#FFFFFF", // 0: Pure White
        "#2DD4BF", // 1: Teal Accent
        "#FBBF24", // 2: Warm Amber
        "#FB7185", // 3: Coral Rose
        "#38BDF8", // 4: Sky Blue
        "#4ADE80", // 5: Mint Green
        "#C084FC", // 6: Soft Purple
        "#F472B6"  // 7: Soft Pink
    )

    fun hexAt(index: Int): String =
        hexColors.getOrElse(index) { hexColors[0] }
}

enum class DanmakuStyleUi(val code: Int) {
    Scroll(DanmakuPollNative.DANMAKU_STYLE_SCROLL),
    TopPinned(DanmakuPollNative.DANMAKU_STYLE_TOP_PINNED);

    companion object {
        fun fromCode(code: Int): DanmakuStyleUi =
            entries.firstOrNull { it.code == code } ?: Scroll
    }
}

enum class DanmakuSizeTierUi(val code: Int, val pixelSize: Float) {
    Normal(DanmakuPollNative.DANMAKU_SIZE_NORMAL, 14f),
    Large(DanmakuPollNative.DANMAKU_SIZE_LARGE, 18f);

    companion object {
        fun fromCode(code: Int): DanmakuSizeTierUi =
            entries.firstOrNull { it.code == code } ?: Normal
    }
}

enum class DanmakuSendRejectionReason {
    None,
    NotConfigured,
    InvalidInput,
    PolicyDisabled,
    HostOnlyRestricted,
    RateLimited,
    InternalError
}

data class DanmakuLaunchedItemUi(
    val id: String,
    val trackIndex: Int,
    val startTimeMs: Long,
    val launchMonoNanos: Long,
    val durationMs: Int,
    val speedPxPerSec: Float,
    val estimatedWidthPx: Float,
    val colorIndex: Int,
    val sizeTier: DanmakuSizeTierUi,
    val style: DanmakuStyleUi,
    val isLocal: Boolean,
    val senderIdentity: String,
    val senderName: String,
    val text: String,
    val hexColor: String
)

data class DanmakuPolicyUi(
    val enabled: Boolean = true,
    val hostOnly: Boolean = false,
    val epoch: Long = 0L,
    val revision: Long = 0L
)

data class DanmakuSendOutcome(
    val ok: Boolean,
    val status: Int,
    val retryAfterMs: Int = 0,
    val reason: DanmakuSendRejectionReason = DanmakuSendRejectionReason.None
)

data class DanmakuUiState(
    val configured: Boolean = false,
    val localIsAuthority: Boolean = false,
    val localVisible: Boolean = true,
    val policy: DanmakuPolicyUi = DanmakuPolicyUi(),
    val activeItems: List<DanmakuLaunchedItemUi> = emptyList(),
    val cooldownUntilMonoMs: Long = 0L,
    val lastRejectionReason: DanmakuSendRejectionReason = DanmakuSendRejectionReason.None
)

enum class PollStatusUi(val code: Int) {
    Open(0),
    Closed(1),
    Published(2),
    Cancelled(3),
    Archived(4);

    companion object {
        fun fromCode(code: Int): PollStatusUi =
            entries.firstOrNull { it.code == code } ?: Open
    }
}

enum class PollChoiceModeUi(val code: Int) {
    SingleChoice(0),
    MultipleChoice(1);

    companion object {
        fun fromCode(code: Int): PollChoiceModeUi =
            entries.firstOrNull { it.code == code } ?: SingleChoice
    }
}

enum class PollVisibilityUi(val code: Int) {
    LivePublic(0),
    AfterVote(1),
    HostOnlyUntilPublished(2);

    companion object {
        fun fromCode(code: Int): PollVisibilityUi =
            entries.firstOrNull { it.code == code } ?: LivePublic
    }
}

enum class PollManageActionUi(val nativeAction: Int) {
    Close(DanmakuPollNative.POLL_ACTION_CLOSE),
    Publish(DanmakuPollNative.POLL_ACTION_PUBLISH),
    Unpublish(DanmakuPollNative.POLL_ACTION_UNPUBLISH),
    Cancel(DanmakuPollNative.POLL_ACTION_CANCEL),
    Archive(DanmakuPollNative.POLL_ACTION_ARCHIVE)
}

enum class PollExportFormatUi(
    val nativeFormat: Int,
    val mimeType: String,
    val fileExtension: String
) {
    Json(DanmakuPollNative.POLL_EXPORT_JSON, "application/json", "json"),
    Csv(DanmakuPollNative.POLL_EXPORT_CSV, "text/csv", "csv")
}

data class PollOptionUi(
    val index: Int,
    val text: String,
    val count: Int,
    val percentage: Double,
    val voters: List<String> = emptyList()
)

data class PollItemUi(
    val pollId: String,
    val revision: Long,
    val title: String,
    val status: PollStatusUi,
    val choiceMode: PollChoiceModeUi,
    val minChoices: Int,
    val maxChoices: Int,
    val anonymous: Boolean,
    val allowChangeVote: Boolean,
    val visibility: PollVisibilityUi,
    val publishOnClose: Boolean,
    val createdAtMs: Long,
    val deadlineMs: Long,
    val creatorIdentity: String,
    val totalVoters: Int,
    val totalVotes: Int,
    val countsVisible: Boolean,
    val hasVoted: Boolean,
    val myOptions: List<Int>,
    val options: List<PollOptionUi>
)

data class PollDetailUi(
    val pollId: String,
    val nextOffset: Long,
    val totalVoters: Int,
    val hasMore: Boolean,
    val optionVoters: List<List<String>>
)

data class PollCreateInput(
    val title: String,
    val options: List<String>,
    val choiceMode: PollChoiceModeUi = PollChoiceModeUi.SingleChoice,
    val minChoices: Int = 1,
    val maxChoices: Int = 1,
    val anonymous: Boolean = false,
    val allowChangeVote: Boolean = false,
    val visibility: PollVisibilityUi = PollVisibilityUi.LivePublic,
    val durationSec: Int = 0,
    val publishOnClose: Boolean = false
) {
    fun toJsonString(): String = JSONObject().apply {
        put("title", title)
        put("options", JSONArray(options))
        put("choice_mode", choiceMode.code)
        put("min_choices", minChoices)
        put("max_choices", maxChoices)
        put("anonymous", anonymous)
        put("allow_change_vote", allowChangeVote)
        put("visibility", visibility.code)
        put("duration_sec", durationSec)
        put("publish_on_close", publishOnClose)
    }.toString()
}

data class PollActionResultUi(
    val ok: Boolean,
    val status: Int,
    val pollId: String,
    val detail: String
)

data class PollRoomUiState(
    val configured: Boolean = false,
    val epoch: Long = 0L,
    val roomRevision: Long = 0L,
    val hostIdentity: String = "",
    val localIsHost: Boolean = false,
    val localIsAuthority: Boolean = false,
    val polls: List<PollItemUi> = emptyList(),
    val pendingActionPollId: String? = null,
    val activeDetail: PollDetailUi? = null,
    val loadingDetailPollId: String? = null,
    val detailFailed: Boolean = false,
    internal val detailRequestId: Long = 0,
    val lastActionStatus: Int = 0,
    val lastActionDetail: String? = null,
    val lastActionError: Boolean = false
) {
    val openUnvotedCount: Int
        get() = polls.count { it.status == PollStatusUi.Open && !it.hasVoted }
}

/**
 * Single-source-of-truth controller bridging `DanmakuPollNative` (C++ `cohavora_kernel_c` / `cohavora_business_core`)
 * into Compose `StateFlow` streams. All protocol encoding, rate limiting, deduplication, lane allocation,
 * vote tallying, anonymization, and RFC 4180 CSV / JSON export live strictly in C++.
 */
class DanmakuPollController(
    private val ioDispatcher: CoroutineDispatcher = Dispatchers.IO
) {
    companion object {
        private const val COHAVORA_STATUS_OK = 0
        private const val COHAVORA_STATUS_INVALID_ARGUMENT = 1
        private const val COHAVORA_STATUS_INVALID_STATE = 2
        private const val COHAVORA_STATUS_QUEUE_FULL = 14
        private const val MAX_ACTIVE_DANMAKU = 64
        private const val DEFAULT_DURATION_MS = 7500
        private const val MAX_DISPATCH_LAG_MS = 500L
    }

    private val lock = Any()
    private val scope = CoroutineScope(SupervisorJob() + ioDispatcher)
    private val sessionGen = AtomicLong(0L)
    private val detailRequests = AtomicLong(0L)

    @Volatile
    private var boundRoomHandle: Long = 0L

    private val _danmakuState = MutableStateFlow(DanmakuUiState())
    val danmakuState: StateFlow<DanmakuUiState> = _danmakuState.asStateFlow()

    private val _pollState = MutableStateFlow(PollRoomUiState())
    val pollState: StateFlow<PollRoomUiState> = _pollState.asStateFlow()

    fun configure(
        roomHandle: Long,
        roomSid: String,
        localIdentity: String,
        localDisplayName: String,
        hostIdentity: String,
        localIsHost: Boolean,
        localIsCohost: Boolean,
        localDanmakuVisible: Boolean = true
    ): Boolean {
        if (roomHandle == 0L || localIdentity.isBlank()) {
            return false
        }
        val gen = sessionGen.incrementAndGet()
        synchronized(lock) {
            boundRoomHandle = roomHandle
        }

        val isAuthority = localIsHost || localIsCohost ||
            (hostIdentity.isNotBlank() && hostIdentity == localIdentity)

        val danmakuListener = object : DanmakuPollNative.DanmakuListener {
            override fun onItemLaunched(
                trackIndex: Int,
                startTimeMs: Long,
                durationMs: Int,
                speedPxPerSec: Float,
                estimatedWidthPx: Float,
                colorIndex: Int,
                sizeTier: Int,
                style: Int,
                isLocal: Boolean,
                id: String,
                senderIdentity: String,
                senderName: String,
                text: String
            ) {
                if (sessionGen.get() != gen) return
                val nowNanos = System.nanoTime()
                val wallLagMs = (System.currentTimeMillis() - startTimeMs).coerceIn(0L, MAX_DISPATCH_LAG_MS)
                val launchNanos = nowNanos - wallLagMs * 1_000_000L
                val safeDuration = if (durationMs > 0) durationMs else DEFAULT_DURATION_MS
                val item = DanmakuLaunchedItemUi(
                    id = id.ifBlank { "${nowNanos}_$trackIndex" },
                    trackIndex = trackIndex,
                    startTimeMs = startTimeMs,
                    launchMonoNanos = launchNanos,
                    durationMs = safeDuration,
                    speedPxPerSec = speedPxPerSec,
                    estimatedWidthPx = estimatedWidthPx,
                    colorIndex = colorIndex,
                    sizeTier = DanmakuSizeTierUi.fromCode(sizeTier),
                    style = DanmakuStyleUi.fromCode(style),
                    isLocal = isLocal,
                    senderIdentity = senderIdentity,
                    senderName = senderName,
                    text = text,
                    hexColor = DanmakuPalette.hexAt(colorIndex)
                )
                _danmakuState.update { cur ->
                    if (!cur.localVisible) return@update cur
                    val pruned = cur.activeItems.filter { active ->
                        nowNanos < active.launchMonoNanos + active.durationMs * 1_000_000L
                    }
                    val nextList = (pruned + item).takeLast(MAX_ACTIVE_DANMAKU)
                    cur.copy(activeItems = nextList)
                }
            }

            override fun onPolicyChanged(
                enabled: Boolean,
                hostOnly: Boolean,
                epoch: Long,
                revision: Long
            ) {
                if (sessionGen.get() != gen) return
                _danmakuState.update { cur ->
                    cur.copy(
                        policy = DanmakuPolicyUi(
                            enabled = enabled,
                            hostOnly = hostOnly,
                            epoch = epoch,
                            revision = revision
                        )
                    )
                }
            }
        }

        val pollListener = object : DanmakuPollNative.PollListener {
            override fun onStateJson(stateJson: String, revision: Long) {
                if (sessionGen.get() != gen) return
                val parsed = parseLocalPollStateJson(stateJson) ?: return
                _pollState.update { cur ->
                    if (sessionGen.get() != gen) return@update cur
                    val detailPollId = cur.loadingDetailPollId ?: cur.activeDetail?.pollId
                    val keepDetail = detailPollId == null || parsed.polls.any {
                        it.pollId == detailPollId && !it.anonymous && it.countsVisible
                    }
                    cur.copy(
                        configured = true,
                        epoch = parsed.epoch,
                        roomRevision = maxOf(revision, parsed.roomRevision),
                        localIsHost = parsed.localIsHost,
                        localIsAuthority = parsed.localIsAuthority,
                        polls = parsed.polls,
                        activeDetail = cur.activeDetail.takeIf { keepDetail },
                        loadingDetailPollId = cur.loadingDetailPollId.takeIf { keepDetail },
                        detailFailed = cur.detailFailed && keepDetail,
                        detailRequestId = if (keepDetail) cur.detailRequestId else 0
                    )
                }
            }

            override fun onAuthorityChanged(hostIdentity: String, localIsAuthority: Boolean) {
                if (sessionGen.get() != gen) return
                _pollState.update { cur ->
                    cur.copy(
                        hostIdentity = hostIdentity,
                        localIsAuthority = localIsAuthority,
                        localIsHost = hostIdentity.isNotBlank() && hostIdentity == localIdentity
                    )
                }
                _danmakuState.update { cur ->
                    cur.copy(localIsAuthority = localIsAuthority)
                }
            }
        }

        val danmakuSt = DanmakuPollNative.nativeConfigureDanmaku(
            roomHandle,
            localIsHost,
            localIsCohost,
            localDanmakuVisible,
            localIdentity,
            localDisplayName,
            hostIdentity,
            danmakuListener
        )
        val pollSt = DanmakuPollNative.nativeConfigurePoll(
            roomHandle,
            localIsHost,
            localIsCohost,
            roomSid,
            localIdentity,
            hostIdentity,
            pollListener
        )

        val danmakuOk = danmakuSt == COHAVORA_STATUS_OK
        val pollOk = pollSt == COHAVORA_STATUS_OK

        if (!danmakuOk || !pollOk) {
            if (danmakuOk) {
                DanmakuPollNative.nativeRetireDanmaku(roomHandle)
            }
            if (pollOk) {
                DanmakuPollNative.nativeRetirePoll(roomHandle)
            }
            synchronized(lock) {
                if (boundRoomHandle == roomHandle && sessionGen.get() == gen) {
                    boundRoomHandle = 0L
                }
            }
            _danmakuState.value = DanmakuUiState(
                configured = false,
                localIsAuthority = isAuthority,
                localVisible = localDanmakuVisible
            )
            _pollState.update { cur ->
                cur.copy(
                    configured = false,
                    hostIdentity = hostIdentity,
                    localIsHost = localIsHost,
                    localIsAuthority = isAuthority
                )
            }
            return false
        }

        _danmakuState.value = DanmakuUiState(
            configured = true,
            localIsAuthority = isAuthority,
            localVisible = localDanmakuVisible
        )
        _pollState.update { cur ->
            cur.copy(
                configured = true,
                hostIdentity = hostIdentity,
                localIsHost = localIsHost,
                localIsAuthority = isAuthority
            )
        }
        return true
    }

    fun updateViewport(
        widthPx: Int,
        heightPx: Int,
        trackCount: Int,
        safeTopInsetPx: Int = 0,
        durationMs: Int = DEFAULT_DURATION_MS
    ) {
        val handle = boundRoomHandle
        if (handle == 0L || widthPx <= 0 || heightPx <= 0) return
        DanmakuPollNative.nativeUpdateDanmakuViewport(
            handle,
            widthPx,
            heightPx,
            trackCount.coerceIn(1, 24),
            safeTopInsetPx.coerceAtLeast(0),
            durationMs.coerceAtLeast(500)
        )
    }

    suspend fun sendDanmaku(
        text: String,
        style: DanmakuStyleUi = DanmakuStyleUi.Scroll,
        colorIndex: Int = 0,
        sizeTier: DanmakuSizeTierUi = DanmakuSizeTierUi.Normal
    ): DanmakuSendOutcome {
        val handle = boundRoomHandle
        if (handle == 0L) {
            val outcome = DanmakuSendOutcome(
                ok = false,
                status = COHAVORA_STATUS_INVALID_STATE,
                reason = DanmakuSendRejectionReason.NotConfigured
            )
            _danmakuState.update { it.copy(lastRejectionReason = outcome.reason) }
            return outcome
        }

        val nativeResult = withContext(ioDispatcher) {
            DanmakuPollNative.sendDanmaku(
                handle,
                style.code,
                colorIndex,
                sizeTier.code,
                text
            )
        }

        val outcome = mapSendResult(nativeResult)
        _danmakuState.update { cur ->
            val nextCooldown = if (outcome.reason == DanmakuSendRejectionReason.RateLimited && outcome.retryAfterMs > 0) {
                monotonicNowMs() + outcome.retryAfterMs
            } else {
                cur.cooldownUntilMonoMs
            }
            cur.copy(
                cooldownUntilMonoMs = nextCooldown,
                lastRejectionReason = outcome.reason
            )
        }
        return outcome
    }

    fun sendDanmakuAsync(
        text: String,
        style: DanmakuStyleUi = DanmakuStyleUi.Scroll,
        colorIndex: Int = 0,
        sizeTier: DanmakuSizeTierUi = DanmakuSizeTierUi.Normal,
        onComplete: ((DanmakuSendOutcome) -> Unit)? = null
    ) {
        scope.launch {
            val res = sendDanmaku(text, style, colorIndex, sizeTier)
            onComplete?.invoke(res)
        }
    }

    fun clearLastDanmakuRejection() {
        _danmakuState.update { it.copy(lastRejectionReason = DanmakuSendRejectionReason.None) }
    }

    fun setDanmakuPolicy(enabled: Boolean, hostOnly: Boolean): Boolean {
        val handle = boundRoomHandle
        if (handle == 0L) return false
        return DanmakuPollNative.nativeSetDanmakuPolicy(handle, enabled, hostOnly) == COHAVORA_STATUS_OK
    }

    fun setDanmakuLocalVisible(visible: Boolean): Boolean {
        val handle = boundRoomHandle
        if (handle == 0L) return false
        val st = DanmakuPollNative.nativeSetDanmakuLocalVisible(handle, visible)
        if (st == COHAVORA_STATUS_OK) {
            _danmakuState.update { cur ->
                cur.copy(
                    localVisible = visible,
                    activeItems = if (visible) cur.activeItems else emptyList()
                )
            }
            return true
        }
        return false
    }

    fun onLocalPublicChat(messageId: String, text: String): Boolean {
        val cleanText = text.trim()
        val handle = boundRoomHandle
        if (cleanText.isEmpty() || handle == 0L) return false
        return DanmakuPollNative.nativeOnLocalPublicChat(handle, messageId, cleanText) == COHAVORA_STATUS_OK
    }

    fun setAuthority(hostIdentity: String, localIsCohost: Boolean) {
        val handle = boundRoomHandle
        if (handle == 0L) return
        DanmakuPollNative.nativeSetDanmakuAuthority(handle, hostIdentity, localIsCohost)
        DanmakuPollNative.nativeSetPollAuthority(handle, hostIdentity, localIsCohost)
    }

    fun pruneExpiredDanmaku(nowMonoNanos: Long = System.nanoTime()) {
        _danmakuState.update { cur ->
            if (cur.activeItems.isEmpty()) return@update cur
            val remaining = cur.activeItems.filter { item ->
                nowMonoNanos < item.launchMonoNanos + item.durationMs * 1_000_000L
            }
            if (remaining.size == cur.activeItems.size) {
                cur
            } else {
                cur.copy(activeItems = remaining)
            }
        }
    }

    fun createPoll(
        input: PollCreateInput,
        onComplete: ((PollActionResultUi) -> Unit)? = null
    ): Boolean {
        val handle = boundRoomHandle
        if (handle == 0L) {
            val err = PollActionResultUi(false, COHAVORA_STATUS_INVALID_STATE, "", "not_configured")
            onComplete?.invoke(err)
            return false
        }
        val gen = sessionGen.get()
        _pollState.update { it.copy(pendingActionPollId = "__create__", lastActionDetail = null) }
        val submitStatus = DanmakuPollNative.nativeCreatePollAsync(
            handle,
            input.toJsonString()
        ) { status, pollId, safeDetail ->
            if (sessionGen.get() != gen) return@nativeCreatePollAsync
            val ok = status == COHAVORA_STATUS_OK
            val detail = safeDetail.orEmpty()
            _pollState.update { cur ->
                cur.copy(
                    pendingActionPollId = null,
                    lastActionStatus = status,
                    lastActionDetail = if (ok) null else detail.ifBlank { "error_$status" },
                    lastActionError = !ok
                )
            }
            onComplete?.invoke(PollActionResultUi(ok, status, pollId.orEmpty(), detail))
        }
        if (submitStatus != COHAVORA_STATUS_OK) {
            _pollState.update { cur ->
                cur.copy(
                    pendingActionPollId = null,
                    lastActionStatus = submitStatus,
                    lastActionDetail = "error_$submitStatus",
                    lastActionError = true
                )
            }
            onComplete?.invoke(PollActionResultUi(false, submitStatus, "", "error_$submitStatus"))
            return false
        }
        return true
    }

    fun castVote(
        pollId: String,
        optionIndices: List<Int>,
        onComplete: ((PollActionResultUi) -> Unit)? = null
    ): Boolean {
        val handle = boundRoomHandle
        if (handle == 0L || pollId.isBlank() || optionIndices.isEmpty()) {
            onComplete?.invoke(PollActionResultUi(false, COHAVORA_STATUS_INVALID_ARGUMENT, pollId, "invalid_argument"))
            return false
        }
        val gen = sessionGen.get()
        _pollState.update { it.copy(pendingActionPollId = pollId, lastActionDetail = null) }
        val submitStatus = DanmakuPollNative.nativeCastPollVoteAsync(
            handle,
            pollId,
            optionIndices.toIntArray()
        ) { status, outPollId, safeDetail ->
            if (sessionGen.get() != gen) return@nativeCastPollVoteAsync
            val ok = status == COHAVORA_STATUS_OK
            val detail = safeDetail.orEmpty()
            _pollState.update { cur ->
                cur.copy(
                    pendingActionPollId = null,
                    lastActionStatus = status,
                    lastActionDetail = if (ok) null else detail.ifBlank { "error_$status" },
                    lastActionError = !ok
                )
            }
            onComplete?.invoke(PollActionResultUi(ok, status, outPollId.orEmpty().ifBlank { pollId }, detail))
        }
        if (submitStatus != COHAVORA_STATUS_OK) {
            _pollState.update { cur ->
                cur.copy(
                    pendingActionPollId = null,
                    lastActionStatus = submitStatus,
                    lastActionDetail = "error_$submitStatus",
                    lastActionError = true
                )
            }
            onComplete?.invoke(PollActionResultUi(false, submitStatus, pollId, "error_$submitStatus"))
            return false
        }
        return true
    }

    fun managePoll(
        pollId: String,
        action: PollManageActionUi,
        onComplete: ((PollActionResultUi) -> Unit)? = null
    ): Boolean {
        val handle = boundRoomHandle
        if (handle == 0L || pollId.isBlank()) {
            onComplete?.invoke(PollActionResultUi(false, COHAVORA_STATUS_INVALID_ARGUMENT, pollId, "invalid_argument"))
            return false
        }
        val gen = sessionGen.get()
        _pollState.update { it.copy(pendingActionPollId = pollId, lastActionDetail = null) }
        val submitStatus = DanmakuPollNative.nativeManagePollAsync(
            handle,
            pollId,
            action.nativeAction
        ) { status, outPollId, safeDetail ->
            if (sessionGen.get() != gen) return@nativeManagePollAsync
            val ok = status == COHAVORA_STATUS_OK
            val detail = safeDetail.orEmpty()
            _pollState.update { cur ->
                cur.copy(
                    pendingActionPollId = null,
                    lastActionStatus = status,
                    lastActionDetail = if (ok) null else detail.ifBlank { "error_$status" },
                    lastActionError = !ok
                )
            }
            onComplete?.invoke(PollActionResultUi(ok, status, outPollId.orEmpty().ifBlank { pollId }, detail))
        }
        if (submitStatus != COHAVORA_STATUS_OK) {
            _pollState.update { cur ->
                cur.copy(
                    pendingActionPollId = null,
                    lastActionStatus = submitStatus,
                    lastActionDetail = "error_$submitStatus",
                    lastActionError = true
                )
            }
            onComplete?.invoke(PollActionResultUi(false, submitStatus, pollId, "error_$submitStatus"))
            return false
        }
        return true
    }

    fun requestPollDetail(pollId: String) {
        val gen = sessionGen.get()
        val handle = boundRoomHandle
        if (handle == 0L || pollId.isBlank()) return
        val requestId = detailRequests.incrementAndGet()
        val previous = _pollState.getAndUpdate { state ->
            if (sessionGen.get() != gen || state.polls.none {
                it.pollId == pollId && !it.anonymous && it.countsVisible
            }) return@getAndUpdate state
            val detail = state.activeDetail?.takeIf { it.pollId == pollId }
            if (state.loadingDetailPollId == pollId || detail?.hasMore == false) state
            else state.copy(
                loadingDetailPollId = pollId,
                activeDetail = detail,
                detailFailed = false,
                detailRequestId = requestId
            )
        }
        if (_pollState.value.detailRequestId != requestId) return
        val loaded = previous.activeDetail?.takeIf { it.pollId == pollId }
        val offset = loaded?.nextOffset ?: 0L
        val submitStatus = DanmakuPollNative.nativeRequestPollDetailAsync(
            handle,
            pollId,
            offset
        ) { status, outPollId, detailJson, safeDetail ->
            if (sessionGen.get() != gen || _pollState.value.detailRequestId != requestId) {
                return@nativeRequestPollDetailAsync
            }
            val page = if (status == COHAVORA_STATUS_OK && outPollId == pollId && !detailJson.isNullOrBlank()) {
                parsePollDetailJson(detailJson)?.takeIf {
                    it.pollId == pollId && it.optionVoters.isNotEmpty() &&
                        it.nextOffset >= offset && (!it.hasMore || it.nextOffset > offset)
                }
            } else {
                null
            }
            val merged = page?.let { detail ->
                detail.copy(optionVoters = detail.optionVoters.mapIndexed { index, voters ->
                    (loaded?.optionVoters?.getOrNull(index).orEmpty() + voters).distinct()
                })
            }
            _pollState.update { cur ->
                if (sessionGen.get() != gen || cur.detailRequestId != requestId) return@update cur
                cur.copy(
                    loadingDetailPollId = null,
                    activeDetail = if (safeDetail == "detail_unavailable") null else merged ?: cur.activeDetail,
                    detailFailed = merged == null
                )
            }
        }
        if (submitStatus != COHAVORA_STATUS_OK) {
            _pollState.update { cur ->
                if (sessionGen.get() != gen || cur.detailRequestId != requestId) cur
                else cur.copy(loadingDetailPollId = null, detailFailed = true)
            }
        }
    }

    fun clearActivePollDetail() {
        _pollState.update {
            it.copy(activeDetail = null, loadingDetailPollId = null, detailFailed = false, detailRequestId = 0)
        }
    }

    fun clearPollActionMessage() {
        _pollState.update { it.copy(lastActionDetail = null, lastActionError = false) }
    }

    fun exportSnapshot(pollId: String, format: PollExportFormatUi): String? {
        val handle = boundRoomHandle
        if (handle == 0L || pollId.isBlank()) return null
        return DanmakuPollNative.nativeExportPollSnapshot(handle, pollId, format.nativeFormat)
    }

    fun retire() {
        sessionGen.incrementAndGet()
        val prevHandle = synchronized(lock) {
            val h = boundRoomHandle
            boundRoomHandle = 0L
            h
        }
        if (prevHandle != 0L) {
            DanmakuPollNative.nativeRetireDanmaku(prevHandle)
            DanmakuPollNative.nativeRetirePoll(prevHandle)
        }
        _danmakuState.value = DanmakuUiState()
        _pollState.value = PollRoomUiState()
    }

    fun close() {
        retire()
        scope.cancel()
    }

    private fun mapSendResult(res: DanmakuPollNative.DanmakuSendResult): DanmakuSendOutcome {
        return when (res.status) {
            COHAVORA_STATUS_OK -> DanmakuSendOutcome(
                ok = true,
                status = res.status,
                retryAfterMs = 0,
                reason = DanmakuSendRejectionReason.None
            )
            COHAVORA_STATUS_QUEUE_FULL -> DanmakuSendOutcome(
                ok = false,
                status = res.status,
                retryAfterMs = res.retryAfterMs.coerceAtLeast(0),
                reason = DanmakuSendRejectionReason.RateLimited
            )
            COHAVORA_STATUS_INVALID_ARGUMENT -> DanmakuSendOutcome(
                ok = false,
                status = res.status,
                reason = DanmakuSendRejectionReason.InvalidInput
            )
            COHAVORA_STATUS_INVALID_STATE -> {
                val snapshot = _danmakuState.value
                val reason = when {
                    !snapshot.configured -> DanmakuSendRejectionReason.NotConfigured
                    !snapshot.policy.enabled -> DanmakuSendRejectionReason.PolicyDisabled
                    snapshot.policy.hostOnly && !snapshot.localIsAuthority -> DanmakuSendRejectionReason.HostOnlyRestricted
                    else -> DanmakuSendRejectionReason.NotConfigured
                }
                DanmakuSendOutcome(
                    ok = false,
                    status = res.status,
                    reason = reason
                )
            }
            else -> DanmakuSendOutcome(
                ok = false,
                status = res.status,
                reason = DanmakuSendRejectionReason.InternalError
            )
        }
    }

    private fun monotonicNowMs(): Long = System.nanoTime() / 1_000_000L

    private data class ParsedPollRoomState(
        val epoch: Long,
        val roomRevision: Long,
        val localIsHost: Boolean,
        val localIsAuthority: Boolean,
        val polls: List<PollItemUi>
    )

    private fun parseLocalPollStateJson(rawJson: String): ParsedPollRoomState? {
        if (rawJson.isBlank()) return null
        val root = runCatching { JSONObject(rawJson) }.getOrNull() ?: return null
        val epoch = root.optLong("epoch", 0L)
        val roomRev = root.optLong("room_rev", 0L)
        val localIsHost = root.optBoolean("local_is_host", false)
        val localIsAuthority = root.optBoolean("local_is_authority", false)
        val pollsArr = root.optJSONArray("polls") ?: JSONArray()
        val polls = ArrayList<PollItemUi>(pollsArr.length())

        for (i in 0 until pollsArr.length()) {
            val pObj = pollsArr.optJSONObject(i) ?: continue
            val pollId = pObj.optString("poll_id", "")
            if (pollId.isBlank()) continue

            val myOptsArr = pObj.optJSONArray("my_options")
            val myOptions = if (myOptsArr != null) {
                List(myOptsArr.length()) { idx -> myOptsArr.optInt(idx, -1) }.filter { it >= 0 }
            } else {
                emptyList()
            }

            val optsArr = pObj.optJSONArray("options") ?: JSONArray()
            val options = ArrayList<PollOptionUi>(optsArr.length())
            for (j in 0 until optsArr.length()) {
                val oObj = optsArr.optJSONObject(j) ?: continue
                val votersArr = oObj.optJSONArray("voters")
                val voters = if (votersArr != null) {
                    buildList(votersArr.length()) {
                        for (k in 0 until votersArr.length()) {
                            val v = votersArr.optString(k, "")
                            if (v.isNotEmpty()) add(v)
                        }
                    }
                } else {
                    emptyList()
                }
                options.add(
                    PollOptionUi(
                        index = oObj.optInt("index", j),
                        text = oObj.optString("text", ""),
                        count = oObj.optInt("count", 0),
                        percentage = oObj.optDouble("percentage", 0.0),
                        voters = voters
                    )
                )
            }

            polls.add(
                PollItemUi(
                    pollId = pollId,
                    revision = pObj.optLong("rev", 1L),
                    title = pObj.optString("title", ""),
                    status = PollStatusUi.fromCode(pObj.optInt("status_code", 0)),
                    choiceMode = PollChoiceModeUi.fromCode(pObj.optInt("choice_mode", 0)),
                    minChoices = pObj.optInt("min_choices", 1),
                    maxChoices = pObj.optInt("max_choices", 1),
                    anonymous = pObj.optBoolean("anonymous", false),
                    allowChangeVote = pObj.optBoolean("allow_change_vote", false),
                    visibility = PollVisibilityUi.fromCode(pObj.optInt("visibility", 0)),
                    publishOnClose = pObj.optBoolean("publish_on_close", false),
                    createdAtMs = pObj.optLong("created_at_ms", 0L),
                    deadlineMs = pObj.optLong("deadline_ms", 0L),
                    creatorIdentity = pObj.optString("creator_identity", ""),
                    totalVoters = pObj.optInt("total_voters", 0),
                    totalVotes = pObj.optInt("total_votes", 0),
                    countsVisible = pObj.optBoolean("counts_visible", true),
                    hasVoted = pObj.optBoolean("has_voted", myOptions.isNotEmpty()),
                    myOptions = myOptions,
                    options = options
                )
            )
        }

        return ParsedPollRoomState(
            epoch = epoch,
            roomRevision = roomRev,
            localIsHost = localIsHost,
            localIsAuthority = localIsAuthority,
            polls = polls
        )
    }

    private fun parsePollDetailJson(rawJson: String): PollDetailUi? {
        val root = runCatching { JSONObject(rawJson) }.getOrNull() ?: return null
        if (!root.optBoolean("ok", true)) return null
        val pollId = root.optString("detail_poll_id")
        val nextOffset = root.optLong("detail_next_offset", -1L)
        val totalVoters = root.optInt("detail_total_voters", 0)
        val hasMore = root.optBoolean("detail_has_more", false)
        val matrixArr = root.optJSONArray("detail_option_voters") ?: JSONArray()
        val optionVoters = ArrayList<List<String>>(matrixArr.length())
        for (i in 0 until matrixArr.length()) {
            val rowArr = matrixArr.optJSONArray(i)
            val voters = if (rowArr != null) {
                buildList(rowArr.length()) {
                    for (j in 0 until rowArr.length()) {
                        val name = rowArr.optString(j, "")
                        if (name.isNotEmpty()) add(name)
                    }
                }
            } else {
                emptyList()
            }
            optionVoters.add(voters)
        }
        return PollDetailUi(
            pollId = pollId,
            nextOffset = nextOffset,
            totalVoters = totalVoters,
            hasMore = hasMore,
            optionVoters = optionVoters
        )
    }
}
