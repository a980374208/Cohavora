// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

enum class AiProtocolDialect(val wireId: String) {
    OpenAiChatSse("openai_chat_sse"),
    OpenAiResponsesSse("openai_responses_sse"),
    AnthropicMessagesSse("anthropic_messages_sse"),
    GeminiSse("gemini_sse");

    val labelRef: AppStringRef
        get() = when (this) {
            OpenAiChatSse -> S.model_ai_protocol_openai_chat
            OpenAiResponsesSse -> S.model_ai_protocol_openai_responses
            AnthropicMessagesSse -> S.model_ai_protocol_anthropic
            GeminiSse -> S.model_ai_protocol_gemini
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromWireOrName(raw: String?): AiProtocolDialect {
            val clean = raw?.trim().orEmpty()
            return entries.firstOrNull {
                it.name.equals(clean, ignoreCase = true) || it.wireId.equals(clean, ignoreCase = true)
            } ?: OpenAiChatSse
        }
    }
}

enum class AiKeyStoragePolicy {
    EncryptedStore,
    MemoryOnly;

    val labelRef: AppStringRef
        get() = when (this) {
            EncryptedStore -> S.model_ai_key_policy_encrypted
            MemoryOnly -> S.model_ai_key_policy_memory
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromName(raw: String?): AiKeyStoragePolicy =
            entries.firstOrNull { it.name.equals(raw?.trim(), ignoreCase = true) } ?: EncryptedStore
    }
}

enum class AiReasoningEffort(val wireValue: String) {
    Default(""),
    Low("low"),
    Medium("medium"),
    High("high"),
    Extra("xhigh");

    val labelRef: AppStringRef
        get() = when (this) {
            Default -> S.model_ai_reasoning_default
            Low -> S.model_ai_reasoning_low
            Medium -> S.model_ai_reasoning_medium
            High -> S.model_ai_reasoning_high
            Extra -> S.model_ai_reasoning_extra
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromName(raw: String?): AiReasoningEffort =
            entries.firstOrNull {
                it.name.equals(raw?.trim(), ignoreCase = true) ||
                    (it.wireValue.isNotEmpty() && it.wireValue.equals(raw?.trim(), ignoreCase = true))
            } ?: Default
    }
}

enum class AiChatMode {
    Agent,
    Ask;

    val labelRef: AppStringRef
        get() = when (this) {
            Agent -> S.model_ai_chat_mode_agent
            Ask -> S.model_ai_chat_mode_ask
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromName(raw: String?): AiChatMode =
            entries.firstOrNull { it.name.equals(raw?.trim(), ignoreCase = true) } ?: Agent
    }
}

data class AiAgentProfile(
    val id: String = DEFAULT_PROFILE_ID,
    val name: String = "",
    val protocol: AiProtocolDialect = AiProtocolDialect.OpenAiChatSse,
    val endpoint: String = "",
    val model: String = "",
    val systemPrompt: String = "",
    val temperature: Double = DEFAULT_TEMPERATURE,
    val maxContextMessages: Int = DEFAULT_MAX_CONTEXT_MESSAGES,
    val keyStoragePolicy: AiKeyStoragePolicy = AiKeyStoragePolicy.EncryptedStore,
    val reasoningEffort: AiReasoningEffort = AiReasoningEffort.Default,
    val persistHistory: Boolean = true,
    val enableSemanticFollowups: Boolean = true,
    val customHeaders: Map<String, String> = emptyMap(),
    val connectTimeoutMs: Int = DEFAULT_CONNECT_TIMEOUT_MS,
    val idleTimeoutMs: Int = DEFAULT_IDLE_TIMEOUT_MS,
) {
    val displayName: String
        get() = name.trim().ifBlank { AppStrings.get(S.model_ai_default_profile_name) }

    companion object {
        const val DEFAULT_PROFILE_ID = "default"
        const val DEFAULT_TEMPERATURE = 0.7
        const val DEFAULT_MAX_CONTEXT_MESSAGES = 16
        const val DEFAULT_CONNECT_TIMEOUT_MS = 10_000
        const val DEFAULT_IDLE_TIMEOUT_MS = 30_000
        const val MAX_PROFILES = 12
    }
}

enum class AiSpeechSourceMode(val wireValue: String) {
    FollowChat("follow_chat"),
    CustomProfile("custom_profile");

    val labelRef: AppStringRef
        get() = when (this) {
            FollowChat -> S.model_ai_speech_source_follow_chat
            CustomProfile -> S.model_ai_speech_source_custom_profile
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromWire(raw: String?): AiSpeechSourceMode =
            entries.firstOrNull {
                it.name.equals(raw?.trim(), ignoreCase = true) ||
                    it.wireValue.equals(raw?.trim(), ignoreCase = true)
            } ?: FollowChat
    }
}

data class AiSpeechProfile(
    val id: String = DEFAULT_SPEECH_PROFILE_ID,
    val name: String = "",
    val endpoint: String = "",
    val model: String = "",
    val language: String = "auto",
    val prompt: String = "",
    val keyStoragePolicy: AiKeyStoragePolicy = AiKeyStoragePolicy.EncryptedStore,
    val customHeaders: Map<String, String> = emptyMap(),
    val connectTimeoutMs: Int = AiAgentProfile.DEFAULT_CONNECT_TIMEOUT_MS,
    val idleTimeoutMs: Int = DEFAULT_SPEECH_IDLE_TIMEOUT_MS,
) {
    val displayName: String
        get() = name.trim().ifBlank { AppStrings.get(S.model_ai_default_speech_profile_name) }

    companion object {
        const val DEFAULT_SPEECH_PROFILE_ID = "speech_default"
        const val DEFAULT_SPEECH_IDLE_TIMEOUT_MS = 60_000
        const val MAX_SPEECH_PROFILES = 12
    }
}

enum class AiCaptionDisplayMode(val wireValue: String) {
    Bilingual("bilingual"),
    TranslatedOnly("translated_only"),
    OriginalOnly("original_only");

    val labelRef: AppStringRef
        get() = when (this) {
            Bilingual -> S.model_ai_caption_bilingual
            TranslatedOnly -> S.model_ai_caption_translated_only
            OriginalOnly -> S.model_ai_caption_original_only
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromWire(raw: String?): AiCaptionDisplayMode =
            entries.firstOrNull {
                it.name.equals(raw?.trim(), ignoreCase = true) ||
                    it.wireValue.equals(raw?.trim(), ignoreCase = true)
            } ?: Bilingual
    }
}

enum class AiTranslationWorkingMode(val wireValue: String) {
    LocalOnly("local_only"),
    RoomAgentIfAvailable("room_agent_if_available");

    val labelRef: AppStringRef
        get() = when (this) {
            LocalOnly -> S.model_ai_translation_mode_local_only
            RoomAgentIfAvailable -> S.model_ai_translation_mode_room_agent
        }

    val label: String
        get() = AppStrings.get(labelRef)

    companion object {
        fun fromWire(raw: String?): AiTranslationWorkingMode =
            entries.firstOrNull {
                it.name.equals(raw?.trim(), ignoreCase = true) ||
                    it.wireValue.equals(raw?.trim(), ignoreCase = true)
            } ?: RoomAgentIfAvailable
    }
}

enum class AiCapabilitySupport {
    Unknown,
    Supported,
    Unsupported,
}

data class AiModelCapabilities(
    val modelId: String = "",
    val reasoningSupport: AiCapabilitySupport = AiCapabilitySupport.Unknown,
    val visionSupport: AiCapabilitySupport = AiCapabilitySupport.Unknown,
    val source: String = "",
) {
    val supportsReasoning: Boolean
        get() = reasoningSupport == AiCapabilitySupport.Supported

    val supportsVision: Boolean
        get() = visionSupport == AiCapabilitySupport.Supported
}

enum class AiKeyEndpointMismatchSeverity {
    None,
    Warning,
    Critical,
}

enum class AiKeyEndpointMismatchKind {
    None,
    BailianCodingKeyWithStandardEndpoint,
    BailianStandardKeyWithCodingEndpoint,
    GroqKeyWithNonGroqEndpoint,
}

data class AiKeyEndpointMismatch(
    val severity: AiKeyEndpointMismatchSeverity = AiKeyEndpointMismatchSeverity.None,
    val kind: AiKeyEndpointMismatchKind = AiKeyEndpointMismatchKind.None,
    val suggestedEndpoint: String = "",
)

enum class CopilotContextChipKind(
    val hashTag: String,
    val inMeetingOnly: Boolean,
) {
    MeetingChat("#meeting-chat", true),
    Transcript("#transcript", true),
    Telemetry("#telemetry", true),
    Participants("#participants", true),
    Schedule("#schedule", false);

    val labelRef: AppStringRef
        get() = when (this) {
            MeetingChat -> S.model_copilot_chip_chat
            Transcript -> S.model_copilot_chip_transcript
            Telemetry -> S.model_copilot_chip_telemetry
            Participants -> S.model_copilot_chip_participants
            Schedule -> S.model_copilot_chip_schedule
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

enum class CopilotSlashCommand(
    val command: String,
    val inMeetingOnly: Boolean,
    val immediateAction: Boolean,
    val autoChips: List<CopilotContextChipKind>,
) {
    Summary(
        command = "/summary",
        inMeetingOnly = true,
        immediateAction = false,
        autoChips = listOf(CopilotContextChipKind.MeetingChat, CopilotContextChipKind.Transcript),
    ),
    Transcript(
        command = "/transcript",
        inMeetingOnly = true,
        immediateAction = false,
        autoChips = listOf(CopilotContextChipKind.Transcript),
    ),
    Diagnose(
        command = "/diagnose",
        inMeetingOnly = true,
        immediateAction = false,
        autoChips = listOf(CopilotContextChipKind.Telemetry),
    ),
    Schedule(
        command = "/schedule",
        inMeetingOnly = false,
        immediateAction = false,
        autoChips = listOf(CopilotContextChipKind.Schedule),
    ),
    Prefs(
        command = "/prefs",
        inMeetingOnly = false,
        immediateAction = false,
        autoChips = emptyList(),
    ),
    Ask(
        command = "/ask",
        inMeetingOnly = false,
        immediateAction = true,
        autoChips = emptyList(),
    ),
    Agent(
        command = "/agent",
        inMeetingOnly = false,
        immediateAction = true,
        autoChips = emptyList(),
    ),
    Clear(
        command = "/clear",
        inMeetingOnly = false,
        immediateAction = true,
        autoChips = emptyList(),
    );

    val descriptionRef: AppStringRef
        get() = when (this) {
            Summary -> S.model_copilot_cmd_summary_desc
            Transcript -> S.model_copilot_cmd_transcript_desc
            Diagnose -> S.model_copilot_cmd_diagnose_desc
            Schedule -> S.model_copilot_cmd_schedule_desc
            Prefs -> S.model_copilot_cmd_prefs_desc
            Ask -> S.model_copilot_cmd_ask_desc
            Agent -> S.model_copilot_cmd_agent_desc
            Clear -> S.model_copilot_cmd_clear_desc
        }

    val promptTemplateRef: AppStringRef?
        get() = when (this) {
            Summary -> S.model_copilot_cmd_summary_prompt
            Transcript -> S.model_copilot_cmd_transcript_prompt
            Diagnose -> S.model_copilot_cmd_diagnose_prompt
            Schedule -> S.model_copilot_cmd_schedule_prompt
            Prefs -> S.model_copilot_cmd_prefs_prompt
            Ask, Agent, Clear -> null
        }

    val description: String
        get() = AppStrings.get(descriptionRef)

    val promptTemplate: String
        get() = promptTemplateRef?.let(AppStrings::get).orEmpty()

    companion object {
        fun matching(prefix: String, inMeeting: Boolean): List<CopilotSlashCommand> {
            val clean = prefix.trim().lowercase()
            return entries.filter { cmd ->
                (!cmd.inMeetingOnly || inMeeting) &&
                    (clean.isEmpty() || cmd.command.startsWith(clean))
            }
        }
    }
}

data class CopilotImageAttachment(
    val id: String,
    val fileName: String,
    val mimeType: String,
    val base64Data: String,
    val width: Int,
    val height: Int,
    val originalSizeBytes: Long = 0L,
) {
    val isValid: Boolean
        get() = mimeType.startsWith("image/") && base64Data.isNotBlank() && width > 0 && height > 0

    fun toDataUrl(): String = "data:$mimeType;base64,$base64Data"
}

enum class CopilotToolStepState {
    Running,
    WaitingConfirm,
    Completed,
    Rejected,
    Failed,
}

data class CopilotToolStepUi(
    val callId: String,
    val toolId: String,
    val title: String,
    val state: CopilotToolStepState = CopilotToolStepState.Running,
    val pendingId: Long = 0L,
    val summary: String = "",
)

enum class CopilotFollowupSubmitMode {
    Send,
    Prefill,
    ContinueTurn,
}

enum class CopilotFollowupEffect {
    Read,
    WriteProposal,
    ConfirmContinue,
}

data class CopilotFollowupUi(
    val label: String,
    val prompt: String,
    val primary: Boolean = false,
    val id: String = "",
    val intent: String = "",
    val submitMode: CopilotFollowupSubmitMode = CopilotFollowupSubmitMode.Send,
    val effect: CopilotFollowupEffect = CopilotFollowupEffect.Read,
    val targetToolId: String = "",
    val requiredArgsJson: String = "",
    val contextSource: String = "",
    val sessionId: String = "",
    val assistantMessageId: String = "",
    val turnGen: Long = 0L,
    val meetingGen: Long = 0L,
    val authGen: Long = 0L,
)

enum class CopilotMessageRole {
    User,
    Assistant,
}

data class CopilotMessageUi(
    val id: String,
    val role: CopilotMessageRole,
    val content: String,
    val thinking: String = "",
    val thinkingDurationMs: Long = 0L,
    val isStreaming: Boolean = false,
    val images: List<CopilotImageAttachment> = emptyList(),
    val contextChips: List<CopilotContextChipKind> = emptyList(),
    val toolSteps: List<CopilotToolStepUi> = emptyList(),
    val followups: List<CopilotFollowupUi> = emptyList(),
    val isError: Boolean = false,
    val createdAtMs: Long = 0L,
)

data class CopilotPendingActionUi(
    val pendingId: Long,
    val callId: String = "",
    val toolId: String = "",
    val preview: String,
    val inMeeting: Boolean = false,
)

data class CopilotSessionSummaryUi(
    val sessionId: String,
    val title: String,
    val updatedAtMs: Long = 0L,
    val messageCount: Int = 0,
)

data class CopilotSessionData(
    val sessionId: String,
    val title: String,
    val updatedAtMs: Long = 0L,
    val messages: List<CopilotMessageUi> = emptyList(),
    val pendingActions: List<CopilotPendingActionUi> = emptyList(),
)

data class CopilotProbeResultUi(
    val probing: Boolean = false,
    val success: Boolean? = null,
    val latencyMs: Long = 0L,
    val message: String? = null,
)

data class CopilotConversationUiState(
    val sessionId: String = "",
    val sessionTitle: String = "",
    val sessions: List<CopilotSessionSummaryUi> = emptyList(),
    val messages: List<CopilotMessageUi> = emptyList(),
    val pendingActions: List<CopilotPendingActionUi> = emptyList(),
    val busy: Boolean = false,
    val chatMode: AiChatMode = AiChatMode.Agent,
    val e2eeContextAuthorized: Boolean = false,
    val canRetryLastTurn: Boolean = false,
)
