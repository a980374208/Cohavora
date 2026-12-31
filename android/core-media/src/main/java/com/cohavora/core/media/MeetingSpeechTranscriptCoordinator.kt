// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CopilotSummaryUi
import com.cohavora.core.model.LiveKitAuthCredentials
import com.cohavora.core.model.MeetingCaptionEntry
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.MeetingSpeechMode
import com.cohavora.core.model.RoomAgentTranslationConfig
import com.cohavora.core.model.RoomConnectionBannerState
import com.cohavora.core.network.SafeLogRedactor
import com.cohavora.kernel.CohavoraKernelBridge
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import okhttp3.Call
import okhttp3.Callback
import okhttp3.Response
import org.json.JSONArray
import org.json.JSONObject
import java.io.File
import java.io.IOException
import java.util.concurrent.ConcurrentHashMap
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.atomic.AtomicLong
import java.util.concurrent.atomic.AtomicReference

/**
 * Single-owner coordinator for offline speech recognition, room caption agent
 * publishing/translation, live transcript aggregation (80ms partial throttle +
 * 500ms trailing minutes extraction debounce), and minutes export.
 */
internal class MeetingSpeechTranscriptCoordinator(
    private val api: KernelRoomApi,
    private val post: (() -> Unit) -> Unit,
    private val forEpoch: (Long, () -> Unit) -> Unit,
    private val scheduleDelayed: (Long, () -> Unit) -> ScheduledFuture<*>?,
    private val appContextProvider: () -> Context?,
    private val minutesDirProvider: () -> File?,
    private val localSpeechTap: AtomicReference<((ShortArray, Int, Int) -> Unit)?>?,
    private val uiStateProvider: () -> MeetingRoomUiState,
    private val updateUiState: ((MeetingRoomUiState) -> MeetingRoomUiState) -> Unit,
    private val generationProvider: () -> Long,
    private val runtimeHandleProvider: () -> Long,
    private val roomHandleProvider: () -> Long,
    private val localIdentityProvider: () -> String,
    private val micTrackSidProvider: () -> String,
    private val allowsSpeechProvider: (MeetingRoomUiState) -> Boolean,
    private val speakerNameResolver: (String) -> String,
    private val speakerSidForCapture: (String) -> String?,
    private val startNativeCaptionAgentRoom: (
        epoch: Long,
        revision: Long,
        credentials: LiveKitAuthCredentials,
        insecure: Boolean,
        translation: RoomAgentTranslationConfig?,
        onDisconnected: () -> Unit,
        onConnected: () -> Unit,
    ) -> Long?,
    private val clockMs: () -> Long = System::currentTimeMillis,
) {
    private val transcriptAggregator = LiveTranscriptAggregator()
    private var minutesCall: Call? = null

    @Volatile
    private var speech: OfflineMeetingSpeech? = null
    private val speechMicTracks = ConcurrentHashMap<String, String>()
    private val speechMicEpoch = AtomicLong()
    private var speechRevision = 0L
    private var captionAgentRoom = 0L
    private val roomAgentTranslator = RoomAgentTranslationQueue(post)
    private var roomAgentTargetLanguage = ""

    @Volatile
    private var translationIncludeLocalMic: Boolean = true
    private var copilotAutoMinutesEnabled: Boolean = true

    private var captionThrottleTask: ScheduledFuture<*>? = null
    private var lastCaptionPublishMs: Long = 0L
    private var minutesDebounceTask: ScheduledFuture<*>? = null
    private var latestPublishedCaptions: List<MeetingCaptionEntry> = emptyList()

    fun setTranslationIncludeLocalMic(include: Boolean) {
        translationIncludeLocalMic = include
    }

    fun incrementSpeechMicEpoch() {
        speechMicEpoch.incrementAndGet()
    }

    fun onRemoteAudioSubscribed(participant: String, sid: String) {
        speechMicTracks[sid] = participant
    }

    fun onRemoteAudioUnsubscribed(participant: String, sid: String) {
        speechMicTracks.remove(sid, participant)
    }

    fun removeRemoteAudioTrack(sid: String, peer: String) {
        speechMicTracks.remove(sid, peer)
    }

    fun needsRemoteAudioPcm(): Boolean = speech != null

    fun offerRemoteAudio(participant: String, sid: String, pcm: ShortArray, sampleRate: Int, channels: Int) {
        val speechMode = uiStateProvider().speechMode
        if ((speechMode == MeetingSpeechMode.Device || speechMode == MeetingSpeechMode.RoomAgent) &&
            speechMicTracks[sid] == participant
        ) {
            speech?.offer(participant, sid, pcm, sampleRate, channels)
        }
    }

    fun startSpeechLocked(
        publish: Boolean,
        forceTakeover: Boolean,
        translation: RoomAgentTranslationConfig?,
        tokenRequest: ((String, Boolean, String, (ApiResult<LiveKitAuthCredentials>, Boolean) -> Unit) -> Unit)?,
    ) {
        val st = uiStateProvider()
        val context = appContextProvider() ?: return
        if (!allowsSpeechProvider(st) || speech != null || (publish && st.e2eeEnabled) ||
            (forceTakeover && st.speechMode != MeetingSpeechMode.Conflict)
        ) {
            return
        }
        if (translation != null && (!publish || st.e2eeEnabled || !MeetingCaptionTranslator.validateConfig(translation))) {
            stopSpeechLocked(MeetingSpeechMode.Failed, AppStrings.get(S.media_speech_invalid_translation_config))
            return
        }
        if (!OfflineMeetingSpeech.available(context)) {
            stopSpeechLocked(MeetingSpeechMode.Failed, AppStrings.get(S.media_speech_model_missing))
            return
        }
        val targetLang = translation?.targetLanguage?.trim().orEmpty()
        val epoch = generationProvider()
        val revision = ++speechRevision
        val worker = OfflineMeetingSpeech(
            context,
            onReady = {
                forEpoch(epoch) {
                    if (speechRevision != revision || !allowsSpeechProvider(uiStateProvider())) return@forEpoch
                    if (tokenRequest == null) {
                        updateUiState { it.copy(speechMode = MeetingSpeechMode.Device, speechTargetLanguage = "") }
                    } else {
                        tokenRequest(st.meetingId, forceTakeover, targetLang) { result, insecure ->
                            forEpoch(epoch) { onCaptionAgentTokenLocked(revision, result, insecure, translation) }
                        }
                    }
                }
            },
            onCaption = { caption ->
                forEpoch(epoch) {
                    if (speechRevision == revision) onDeviceCaptionLocked(caption)
                }
            },
            onFailure = {
                forEpoch(epoch) {
                    if (speechRevision == revision) {
                        stopSpeechLocked(MeetingSpeechMode.Failed, AppStrings.get(S.media_speech_model_failed))
                    }
                }
            },
        )
        speech = worker
        localSpeechTap?.set { pcm, rate, channels ->
            val micEpoch = speechMicEpoch.get().toString()
            val current = uiStateProvider()
            if (current.micEnabled && !current.micBusy &&
                current.speechMode in listOf(MeetingSpeechMode.Device, MeetingSpeechMode.RoomAgent)
            ) {
                worker.offer("", micEpoch, pcm, rate, channels)
            }
        }
        updateUiState {
            it.copy(speechMode = MeetingSpeechMode.Starting, speechStatus = null, speechTargetLanguage = targetLang)
        }
        worker.start()
    }

    private fun onCaptionAgentTokenLocked(
        revision: Long,
        result: ApiResult<LiveKitAuthCredentials>,
        insecure: Boolean,
        translation: RoomAgentTranslationConfig?,
    ) {
        val st = uiStateProvider()
        if (speechRevision != revision || !allowsSpeechProvider(st) || st.e2eeEnabled) return
        if (result is ApiResult.Failure) {
            val conflict = result.error.businessCode == 200005 || result.error.code == 200005
            stopSpeechLocked(
                if (conflict) MeetingSpeechMode.Conflict else MeetingSpeechMode.Failed,
                if (conflict) AppStrings.get(S.media_speech_agent_conflict) else AppStrings.get(S.media_speech_agent_token_failed),
            )
            return
        }
        val credentials = (result as ApiResult.Success).data
        if (credentials.meetingId != st.meetingId) {
            stopSpeechLocked(MeetingSpeechMode.Failed, AppStrings.get(S.media_speech_agent_token_mismatch))
            return
        }
        val epoch = generationProvider()
        val startedRoom = startNativeCaptionAgentRoom(
            epoch,
            revision,
            credentials,
            insecure,
            translation,
            {
                if (speechRevision == revision) {
                    stopSpeechLocked(MeetingSpeechMode.Failed, AppStrings.get(S.media_speech_agent_disconnected))
                }
            },
            {
                if (speechRevision != revision || captionAgentRoom == 0L) return@startNativeCaptionAgentRoom
                if (translation != null) {
                    roomAgentTargetLanguage = translation.targetLanguage.trim()
                    roomAgentTranslator.configure(translation, ::onRoomAgentTranslationDeliveredLocked)
                } else {
                    roomAgentTargetLanguage = ""
                    roomAgentTranslator.cancelAll()
                }
                updateUiState {
                    it.copy(
                        speechMode = MeetingSpeechMode.RoomAgent,
                        speechTargetLanguage = roomAgentTargetLanguage,
                    )
                }
            },
        )
        if (startedRoom != null) {
            captionAgentRoom = startedRoom
        }
    }

    fun isActiveCaptionAgentRoom(agentHandle: Long): Boolean = captionAgentRoom == agentHandle

    private fun onDeviceCaptionLocked(caption: OfflineMeetingSpeech.Caption) {
        val st = uiStateProvider()
        if (!allowsSpeechProvider(st) || st.speechMode !in listOf(MeetingSpeechMode.Device, MeetingSpeechMode.RoomAgent)) return
        val local = caption.speaker.isEmpty()
        if (local && (!st.micEnabled || st.micBusy || caption.track != speechMicEpoch.get().toString())) return
        val speaker = if (local) localIdentityProvider() else caption.speaker
        if (speaker.isEmpty() || (!local && speechMicTracks[caption.track] != speaker)) return
        val track = if (local) micTrackSidProvider() else caption.track
        val safeSource = SafeLogRedactor.redactText(caption.text).trim()
        if (safeSource.isEmpty()) return
        val shouldTranslate = caption.final &&
            (!local || translationIncludeLocalMic) &&
            st.speechMode == MeetingSpeechMode.RoomAgent &&
            !st.e2eeEnabled &&
            captionAgentRoom != 0L &&
            roomAgentTranslator.isActive() &&
            roomAgentTargetLanguage.isNotBlank()
        val immediateFinal = caption.final && !shouldTranslate
        val speakerSid = speakerSidForCapture(speaker)
        if (transcriptAggregator.ingestNativeSegment(
                speaker, transcriptAggregator.segmentKey(caption.id, speakerSid),
                safeSource, "", caption.language, 0, immediateFinal,
                translated = false, isLocalSpeaker = local, speakerNameResolver = speakerNameResolver,
            )
        ) {
            onTranscriptUpdatedLocked(isFinal = immediateFinal)
        }
        if (st.speechMode == MeetingSpeechMode.RoomAgent && !st.e2eeEnabled && captionAgentRoom != 0L) {
            if (api.publishTranslatedAgentCaption(
                    captionAgentRoom, speaker, track, caption.id, safeSource, caption.language,
                    immediateFinal, false, "", caption.language,
                ) != 0
            ) {
                stopSpeechLocked(MeetingSpeechMode.Failed, AppStrings.get(S.media_speech_publish_caption_failed))
                return
            }
            if (shouldTranslate) {
                roomAgentTranslator.enqueue(
                    RoomAgentTranslationQueue.Job(
                        epoch = generationProvider(),
                        revision = speechRevision,
                        speaker = speaker,
                        track = track,
                        segmentId = caption.id,
                        sourceText = safeSource,
                        sourceLanguage = caption.language,
                        isLocal = local,
                        targetLanguage = roomAgentTargetLanguage,
                        speakerSid = speakerSid,
                    ),
                )
            }
        }
    }

    private fun onRoomAgentTranslationDeliveredLocked(
        job: RoomAgentTranslationQueue.Job,
        translated: String?,
        degraded: Boolean,
    ) {
        val st = uiStateProvider()
        if (generationProvider() != job.epoch || speechRevision != job.revision ||
            !allowsSpeechProvider(st) || st.e2eeEnabled || st.speechMode != MeetingSpeechMode.RoomAgent ||
            captionAgentRoom == 0L
        ) {
            return
        }
        if (job.speakerSid != null && speakerSidForCapture(job.speaker) != job.speakerSid) return
        val cleanTranslated = translated?.trim().orEmpty()
        val hasTranslation = cleanTranslated.isNotEmpty()
        val finalText = if (hasTranslation) cleanTranslated else job.sourceText
        val finalLang = if (hasTranslation) job.targetLanguage else job.sourceLanguage
        val isTranslated = hasTranslation && cleanTranslated != job.sourceText
        val sourceForWire = if (isTranslated) job.sourceText.take(512) else ""
        if (transcriptAggregator.ingestNativeSegment(
                job.speaker, transcriptAggregator.segmentKey(job.segmentId, job.speakerSid),
                finalText, if (isTranslated) job.sourceText else "",
                finalLang, 0, isFinal = true, translated = isTranslated, isLocalSpeaker = job.isLocal,
                speakerNameResolver = speakerNameResolver,
            )
        ) {
            onTranscriptUpdatedLocked(isFinal = true)
        }
        if (api.publishTranslatedAgentCaption(
                captionAgentRoom, job.speaker, job.track, job.segmentId, finalText, finalLang,
                true, isTranslated, sourceForWire, job.sourceLanguage,
            ) != 0
        ) {
            stopSpeechLocked(MeetingSpeechMode.Failed, AppStrings.get(S.media_speech_publish_translated_failed))
            return
        }
        if (degraded) {
            roomAgentTargetLanguage = ""
            updateUiState {
                it.copy(
                    speechTargetLanguage = "",
                    speechStatus = AppStrings.get(S.media_speech_translation_degraded),
                )
            }
        }
    }

    fun stopSpeechLocked(mode: MeetingSpeechMode = MeetingSpeechMode.Off, status: String? = null) {
        ++speechRevision
        roomAgentTranslator.cancelAll()
        roomAgentTargetLanguage = ""
        localSpeechTap?.set(null)
        runCatchingLogged(TAG, "close_offline_speech") { speech?.close() }
        speech = null
        if (captionAgentRoom != 0L) {
            val retired = captionAgentRoom
            captionAgentRoom = 0
            runCatchingLogged(TAG, "destroy_caption_agent_room") { CohavoraKernelBridge.nativeDestroyRoom(retired) }
        }
        updateUiState { it.copy(speechMode = mode, speechStatus = status, speechTargetLanguage = "") }
    }

    fun ingestCaptionPacketLocked(participant: String, payload: ByteArray, isLocal: Boolean) {
        if (transcriptAggregator.ingestPacket(
                participantIdentity = participant,
                payload = payload,
                speakerNameResolver = speakerNameResolver,
                isLocalSpeaker = isLocal,
            )
        ) {
            onTranscriptUpdatedLocked(isFinal = isLikelyFinalCaptionPayload(payload))
        }
    }

    fun ingestNativeTranscriptionLocked(
        speaker: String,
        segmentId: String,
        text: String,
        sourceText: String,
        language: String,
        timestampMs: Long,
        isFinal: Boolean,
        translated: Boolean,
        isLocal: Boolean,
        speakerSid: String?,
    ) {
        // Null means legacy dispatch. An explicit empty SID is unbound:
        // a later roster must not supply its display name.
        val resolver: (String) -> String = if (speakerSid == "") ({ it }) else speakerNameResolver
        if (transcriptAggregator.ingestNativeSegment(
                speaker, transcriptAggregator.segmentKey(segmentId, speakerSid),
                text, sourceText, language, timestampMs, isFinal, translated,
                isLocal, resolver,
            )
        ) {
            onTranscriptUpdatedLocked(isFinal = isFinal)
        }
    }

    fun ingestCaptionTextStreamLocked(
        participant: String,
        streamId: String,
        utf8: ByteArray,
        isLocal: Boolean,
    ) {
        if (transcriptAggregator.ingestTextStream(
                participantIdentity = participant,
                streamId = streamId,
                utf8 = utf8,
                speakerNameResolver = speakerNameResolver,
                isLocalSpeaker = isLocal,
            )
        ) {
            onTranscriptUpdatedLocked(isFinal = isLikelyFinalCaptionPayload(utf8))
        }
    }

    fun updateCopilotAutoMinutesLocked(enabled: Boolean) {
        copilotAutoMinutesEnabled = enabled
        cancelPendingTranscriptTimersLocked()
        publishTranscriptStateLocked(extractMinutesNow = true)
    }

    fun generateAiMeetingMinutesLocked(
        meetingId: String,
        endpoint: String,
        model: String,
        key: String,
        protocol: AiProtocolDialect = AiProtocolDialect.OpenAiChatSse,
        customHeaders: Map<String, String> = emptyMap(),
        connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
        idleTimeoutMs: Int = AiAgentProfile.DEFAULT_IDLE_TIMEOUT_MS,
    ) {
        val state = uiStateProvider()
        if (state.meetingId != meetingId || meetingId.isBlank() ||
            state.e2eeEnabled || state.connectionState != RoomConnectionBannerState.Connected || minutesCall != null
        ) {
            return
        }
        val request = runCatchingLogged(TAG, "build_ai_minutes_request") {
            AiMeetingMinutes.request(
                endpoint = endpoint,
                model = model,
                key = key,
                captions = state.captions,
                customHeaders = customHeaders,
                connectTimeoutMs = connectTimeoutMs,
                idleTimeoutMs = idleTimeoutMs,
                protocol = protocol,
            )
        }.getOrNull()
        if (request == null) {
            updateUiState { it.copy(copilotAiMessage = AppStrings.get(S.media_minutes_ai_prereq)) }
            return
        }
        val epoch = generationProvider()
        minutesCall = request
        updateUiState { it.copy(copilotAiBusy = true, copilotAiMessage = null) }
        request.enqueue(object : Callback {
            override fun onFailure(call: Call, e: IOException) = finish(null)

            override fun onResponse(call: Call, response: Response) {
                finish(runCatchingLogged(TAG, "parse_ai_minutes") { response.use(AiMeetingMinutes::parse) }.getOrNull())
            }

            private fun finish(summary: CopilotSummaryUi?) = post {
                if (generationProvider() != epoch || minutesCall !== request) return@post
                minutesCall = null
                updateUiState {
                    it.copy(
                        copilotAiBusy = false,
                        copilotAiSummary = if (it.e2eeEnabled) null else summary ?: it.copilotAiSummary,
                        copilotAiMessage = if (summary == null) AppStrings.get(S.media_minutes_ai_failed) else null,
                    )
                }
            }
        })
    }

    fun cancelAiMeetingMinutesLocked() {
        minutesCall?.cancel()
        minutesCall = null
        updateUiState { it.copy(copilotAiBusy = false, copilotAiMessage = null) }
    }

    fun exportMeetingMinutesFile(fallbackSummary: CopilotSummaryUi? = null): File? {
        val dir = minutesDirProvider() ?: return null
        val st = uiStateProvider()
        val summary = st.copilotAiSummary?.takeUnless { st.e2eeEnabled } ?: st.copilotSummary
            ?: transcriptAggregator.buildCopilotSummary(st.chatMessages, captions = st.captions)
            ?: fallbackSummary
        return runCatchingLogged(TAG, "export_minutes_file") {
            val file = transcriptAggregator.exportMinutesToDirectory(
                dir = dir,
                meetingTitle = st.meetingTitle,
                meetingCode = st.meetingCode,
                summary = summary,
                chatMessages = st.chatMessages,
                captions = st.captions,
            )
            DiagnosticEventRingBuffer.record("Copilot", "INFO", "exported ${file.name}")
            file
        }.getOrNull()
    }

    fun exportMeetingMinutes(fallbackSummary: CopilotSummaryUi? = null): String {
        if (minutesDirProvider() == null) return AppStrings.get(S.media_minutes_export_dir_unsupported)
        val file = exportMeetingMinutesFile(fallbackSummary) ?: return AppStrings.get(S.media_minutes_export_failed)
        val kb = maxOf(1L, (file.length() + 1023L) / 1024L)
        return AppStrings.get(S.media_minutes_exported_banner, file.name, kb)
    }

    private fun onTranscriptUpdatedLocked(isFinal: Boolean) {
        if (isFinal) {
            cancelPendingTranscriptTimersLocked()
            publishTranscriptStateLocked(extractMinutesNow = true)
            return
        }
        val now = clockMs()
        val elapsed = now - lastCaptionPublishMs
        if (lastCaptionPublishMs == 0L || elapsed >= CAPTION_PARTIAL_THROTTLE_MS) {
            captionThrottleTask?.cancel(false)
            captionThrottleTask = null
            publishTranscriptStateLocked(extractMinutesNow = false)
        } else if (captionThrottleTask == null) {
            val delayMs = (CAPTION_PARTIAL_THROTTLE_MS - elapsed).coerceIn(1L, CAPTION_PARTIAL_THROTTLE_MS)
            val expectedEpoch = generationProvider()
            captionThrottleTask = scheduleDelayed(delayMs) {
                forEpoch(expectedEpoch) {
                    captionThrottleTask = null
                    publishTranscriptStateLocked(extractMinutesNow = false)
                }
            }
        }
        scheduleMinutesExtractionDebounceLocked()
    }

    private fun scheduleMinutesExtractionDebounceLocked() {
        if (!copilotAutoMinutesEnabled) return
        minutesDebounceTask?.cancel(false)
        val expectedEpoch = generationProvider()
        minutesDebounceTask = scheduleDelayed(MINUTES_EXTRACT_DEBOUNCE_MS) {
            forEpoch(expectedEpoch) {
                minutesDebounceTask = null
                refreshCopilotSummaryLocked()
            }
        }
    }

    private fun publishTranscriptStateLocked(extractMinutesNow: Boolean) {
        val st = uiStateProvider()
        val captionList = transcriptAggregator.entries()
        latestPublishedCaptions = captionList
        lastCaptionPublishMs = clockMs()
        if (extractMinutesNow) {
            val summary = transcriptAggregator.buildCopilotSummary(
                chatMessages = st.chatMessages,
                enabled = copilotAutoMinutesEnabled,
                captions = captionList,
            )
            updateUiState {
                it.copy(
                    captions = captionList,
                    copilotSummary = summary,
                )
            }
        } else {
            updateUiState {
                it.copy(captions = captionList)
            }
        }
    }

    fun refreshCopilotSummaryLocked() {
        minutesDebounceTask?.cancel(false)
        minutesDebounceTask = null
        val st = uiStateProvider()
        val captionsSnapshot = if (latestPublishedCaptions.isNotEmpty() || st.captions.isEmpty()) {
            latestPublishedCaptions
        } else {
            st.captions
        }
        val summary = transcriptAggregator.buildCopilotSummary(
            chatMessages = st.chatMessages,
            enabled = copilotAutoMinutesEnabled,
            captions = captionsSnapshot,
        )
        updateUiState { it.copy(copilotSummary = summary) }
    }

    private fun cancelPendingTranscriptTimersLocked() {
        captionThrottleTask?.cancel(false)
        captionThrottleTask = null
        minutesDebounceTask?.cancel(false)
        minutesDebounceTask = null
    }

    fun cleanupSessionLocked() {
        cancelPendingTranscriptTimersLocked()
        lastCaptionPublishMs = 0L
        latestPublishedCaptions = emptyList()
        stopSpeechLocked()
        speechMicTracks.clear()
        minutesCall?.cancel()
        minutesCall = null
        transcriptAggregator.clear()
    }

    fun close() {
        cancelPendingTranscriptTimersLocked()
        runCatchingLogged(TAG, "close_transcript_aggregator") { transcriptAggregator.close() }
    }

    companion object {
        private const val TAG = "MeetingSpeechTranscript"
        private const val CAPTION_PARTIAL_THROTTLE_MS = 80L
        private const val MINUTES_EXTRACT_DEBOUNCE_MS = 500L

        internal fun isLikelyFinalCaptionPayload(bytes: ByteArray): Boolean {
            var idx = 0
            while (idx < bytes.size && bytes[idx].toInt().toChar().isWhitespace()) {
                idx++
            }
            if (idx >= bytes.size) return true
            val first = bytes[idx].toInt().toChar()
            if (first != '{' && first != '[') return true
            val raw = bytes.toString(Charsets.UTF_8).trim()
            return try {
                if (raw.startsWith("{")) {
                    val obj = JSONObject(raw)
                    val arr = obj.optJSONArray("segments")
                    if (arr != null) {
                        var anyFinal = false
                        for (i in 0 until arr.length()) {
                            val item = arr.optJSONObject(i) ?: continue
                            if (item.optBoolean("isFinal", true)) {
                                anyFinal = true
                                break
                            }
                        }
                        anyFinal || arr.length() == 0
                    } else {
                        obj.optBoolean("isFinal", true)
                    }
                } else {
                    val arr = JSONArray(raw)
                    var anyFinal = false
                    for (i in 0 until arr.length()) {
                        val item = arr.optJSONObject(i) ?: continue
                        if (item.optBoolean("isFinal", true)) {
                            anyFinal = true
                            break
                        }
                    }
                    anyFinal || arr.length() == 0
                }
            } catch (_: Throwable) {
                true
            }
        }
    }
}
