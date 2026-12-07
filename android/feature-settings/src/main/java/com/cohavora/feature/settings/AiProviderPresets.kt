// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.settings

import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings

data class AiChatProviderPreset(
    val id: String,
    val titleRef: AppStringRef,
    val subtitleRef: AppStringRef,
    val protocol: AiProtocolDialect,
    val endpoint: String,
    val defaultModel: String,
) {
    val title: String
        get() = AppStrings.get(titleRef)

    val subtitle: String
        get() = AppStrings.get(subtitleRef)
}

data class AiVoiceProviderPreset(
    val id: String,
    val titleRef: AppStringRef,
    val subtitleRef: AppStringRef,
    val endpoint: String,
    val defaultModel: String,
) {
    val title: String
        get() = AppStrings.get(titleRef)

    val subtitle: String
        get() = AppStrings.get(subtitleRef)
}

object AiProviderPresets {

    val CHAT_PROVIDER_PRESETS: List<AiChatProviderPreset> = listOf(
        AiChatProviderPreset(
            id = "zhipu_paas",
            titleRef = S.settings_ai_preset_zhipu_paas_title,
            subtitleRef = S.settings_ai_preset_zhipu_paas_sub,
            protocol = AiProtocolDialect.OpenAiChatSse,
            endpoint = "https://open.bigmodel.cn/api/paas/v4",
            defaultModel = "glm-4.5",
        ),
        AiChatProviderPreset(
            id = "zhipu_coding",
            titleRef = S.settings_ai_preset_zhipu_coding_title,
            subtitleRef = S.settings_ai_preset_zhipu_coding_sub,
            protocol = AiProtocolDialect.OpenAiChatSse,
            endpoint = "https://open.bigmodel.cn/api/coding/paas/v4",
            defaultModel = "glm-5.4",
        ),
        AiChatProviderPreset(
            id = "deepseek",
            titleRef = S.settings_ai_preset_deepseek_title,
            subtitleRef = S.settings_ai_preset_deepseek_sub,
            protocol = AiProtocolDialect.OpenAiChatSse,
            endpoint = "https://api.deepseek.com/v1",
            defaultModel = "deepseek-chat",
        ),
        AiChatProviderPreset(
            id = "dashscope",
            titleRef = S.settings_ai_preset_dashscope_title,
            subtitleRef = S.settings_ai_preset_dashscope_sub,
            protocol = AiProtocolDialect.OpenAiChatSse,
            endpoint = "https://dashscope.aliyuncs.com/compatible-mode/v1",
            defaultModel = "qwen-plus",
        ),
        AiChatProviderPreset(
            id = "siliconflow",
            titleRef = S.settings_ai_preset_siliconflow_title,
            subtitleRef = S.settings_ai_preset_siliconflow_sub,
            protocol = AiProtocolDialect.OpenAiChatSse,
            endpoint = "https://api.siliconflow.cn/v1",
            defaultModel = "Qwen/Qwen2.5-72B-Instruct",
        ),
        AiChatProviderPreset(
            id = "openai",
            titleRef = S.settings_ai_preset_openai_title,
            subtitleRef = S.settings_ai_preset_openai_sub,
            protocol = AiProtocolDialect.OpenAiChatSse,
            endpoint = "https://api.openai.com/v1",
            defaultModel = "gpt-4o-mini",
        ),
        AiChatProviderPreset(
            id = "anthropic",
            titleRef = S.settings_ai_preset_anthropic_title,
            subtitleRef = S.settings_ai_preset_anthropic_sub,
            protocol = AiProtocolDialect.AnthropicMessagesSse,
            endpoint = "https://api.anthropic.com/v1",
            defaultModel = "claude-sonnet-4-20250514",
        ),
        AiChatProviderPreset(
            id = "gemini",
            titleRef = S.settings_ai_preset_gemini_title,
            subtitleRef = S.settings_ai_preset_gemini_sub,
            protocol = AiProtocolDialect.GeminiSse,
            endpoint = "https://generativelanguage.googleapis.com/v1beta",
            defaultModel = "gemini-2.5-flash",
        ),
    )

    val VOICE_PROVIDER_PRESETS: List<AiVoiceProviderPreset> = listOf(
        AiVoiceProviderPreset(
            id = "reuse_chat",
            titleRef = S.settings_ai_voice_preset_reuse_title,
            subtitleRef = S.settings_ai_voice_preset_reuse_sub,
            endpoint = "",
            defaultModel = "",
        ),
        AiVoiceProviderPreset(
            id = "zhipu_asr",
            titleRef = S.settings_ai_voice_preset_zhipu_title,
            subtitleRef = S.settings_ai_voice_preset_zhipu_sub,
            endpoint = "https://open.bigmodel.cn/api/paas/v4",
            defaultModel = "glm-asr-2512",
        ),
        AiVoiceProviderPreset(
            id = "siliconflow_asr",
            titleRef = S.settings_ai_voice_preset_siliconflow_title,
            subtitleRef = S.settings_ai_voice_preset_siliconflow_sub,
            endpoint = "https://api.siliconflow.cn/v1",
            defaultModel = "FunAudioLLM/SenseVoiceSmall",
        ),
        AiVoiceProviderPreset(
            id = "groq_asr",
            titleRef = S.settings_ai_voice_preset_groq_title,
            subtitleRef = S.settings_ai_voice_preset_groq_sub,
            endpoint = "https://api.groq.com/openai/v1",
            defaultModel = "whisper-large-v3-turbo",
        ),
        AiVoiceProviderPreset(
            id = "openai_asr",
            titleRef = S.settings_ai_voice_preset_openai_title,
            subtitleRef = S.settings_ai_voice_preset_openai_sub,
            endpoint = "https://api.openai.com/v1",
            defaultModel = "whisper-1",
        ),
    )

    fun matchChatProviderPreset(endpoint: String, protocol: AiProtocolDialect): AiChatProviderPreset? {
        val norm = endpoint.trim().trimEnd('/').lowercase()
        if (norm.isEmpty()) return null
        return CHAT_PROVIDER_PRESETS.firstOrNull { preset ->
            preset.protocol == protocol && preset.endpoint.trimEnd('/').lowercase() == norm
        } ?: CHAT_PROVIDER_PRESETS.firstOrNull { preset ->
            val base = preset.endpoint.trimEnd('/').lowercase()
            preset.protocol == protocol && (norm == base || norm.startsWith("$base/"))
        }
    }

    fun matchVoiceProviderPreset(endpoint: String, model: String): AiVoiceProviderPreset? {
        val cleanEp = endpoint.trim().trimEnd('/').lowercase()
        val cleanModel = model.trim()
        if (cleanEp.isEmpty() && cleanModel.isEmpty()) {
            return VOICE_PROVIDER_PRESETS.first()
        }
        if (cleanEp.isEmpty()) {
            return null
        }
        return VOICE_PROVIDER_PRESETS.drop(1).firstOrNull { preset ->
            val base = preset.endpoint.trimEnd('/').lowercase()
            cleanEp == base || cleanEp.startsWith("$base/")
        }
    }
}
