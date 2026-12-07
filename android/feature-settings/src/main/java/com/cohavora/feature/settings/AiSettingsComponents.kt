// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.settings

import android.content.ClipboardManager
import android.content.Context
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.CheckCircle
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material.icons.rounded.ContentPaste
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material.icons.rounded.Warning
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.tr
import com.cohavora.core.media.AiModelCapabilitiesResolver
import com.cohavora.core.media.AiModelCatalogClient
import com.cohavora.core.media.SystemSpeechCapability
import com.cohavora.core.media.VoiceInputSupport
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiCapabilitySupport
import com.cohavora.core.model.AiCaptionDisplayMode
import com.cohavora.core.model.AiChatMode
import com.cohavora.core.model.AiKeyEndpointMismatch
import com.cohavora.core.model.AiKeyEndpointMismatchKind
import com.cohavora.core.model.AiKeyEndpointMismatchSeverity
import com.cohavora.core.model.AiKeyStoragePolicy
import com.cohavora.core.model.AiModelCapabilities
import com.cohavora.core.model.AiProtocolDialect
import com.cohavora.core.model.AiReasoningEffort
import com.cohavora.core.model.AiSpeechProfile
import com.cohavora.core.model.AiSpeechSourceMode
import com.cohavora.core.model.AiTranslationWorkingMode
import com.cohavora.core.model.AiVoiceInputMode
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CopilotProbeResultUi
import java.net.URI
import java.util.Locale
import kotlin.math.roundToInt

internal object AiLocalTestTags {
    const val AI_TAB_CONFIG = "cohavora_settings_ai_tab_config"
    const val AI_TAB_SPEECH = "cohavora_settings_ai_tab_speech"
    const val AI_TAB_TRANSLATION = "cohavora_settings_ai_tab_translation"
    const val AI_SPEECH_PROBE_BTN = "cohavora_settings_ai_speech_probe_btn"
    const val AI_SPEECH_PROFILE_ADD_BTN = "cohavora_settings_ai_speech_profile_add_btn"
    const val AI_SPEECH_PROFILE_DUPLICATE_BTN = "cohavora_settings_ai_speech_profile_duplicate_btn"
    const val AI_SPEECH_PROFILE_DELETE_BTN = "cohavora_settings_ai_speech_profile_delete_btn"
    const val AI_SPEECH_KEY_SAVE_BTN = "cohavora_settings_ai_speech_key_save_btn"
    const val AI_SPEECH_KEY_CLEAR_BTN = "cohavora_settings_ai_speech_key_clear_btn"
    const val AI_SPEECH_ADVANCED_RESET_BTN = "cohavora_settings_ai_speech_advanced_reset_btn"
    const val AI_TRANSLATION_ADVANCED_RESET_BTN = "cohavora_settings_ai_translation_advanced_reset_btn"
}

internal fun readAiClipboardPlainText(context: Context): String {
    val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager ?: return ""
    val item = cm.primaryClip?.takeIf { it.itemCount > 0 }?.getItemAt(0) ?: return ""
    return item.coerceToText(context)?.toString().orEmpty().trim()
}

internal fun isLoopbackAiEndpoint(rawUrl: String): Boolean {
    val clean = rawUrl.trim()
    if (clean.isEmpty()) return false
    val host = runCatching { URI(clean).host.orEmpty() }.getOrDefault("")
    return host.isNotEmpty() && AiModelCapabilitiesResolver.isLoopbackHost(host)
}

internal fun resolveAiReadinessKey(
    draftKey: String,
    savedKey: String,
    hasSavedKey: Boolean,
): String {
    val draft = draftKey.trim()
    if (draft.isNotEmpty()) return draft
    val saved = savedKey.trim()
    if (saved.isNotEmpty()) return saved
    return if (hasSavedKey) "sk-saved-key-placeholder" else ""
}

internal fun normalizeCommitableAiApiKey(draftKey: String): String? {
    val clean = draftKey.trim()
    if (clean.isEmpty()) return null
    return runCatching { AiModelCatalogClient.validateApiKey(clean) }.getOrNull()
}

internal fun resolveEffectiveSpeechApiKey(
    sourceMode: AiSpeechSourceMode,
    chatEndpoint: String,
    speechEndpoint: String,
    draftChatKey: String,
    savedChatKey: String,
    draftSpeechKey: String,
    savedSpeechKey: String,
): String {
    val chatKey = draftChatKey.trim().ifEmpty { savedChatKey.trim() }
    if (sourceMode == AiSpeechSourceMode.FollowChat) {
        return chatKey
    }
    val speechKey = draftSpeechKey.trim().ifEmpty { savedSpeechKey.trim() }
    if (speechKey.isNotEmpty()) {
        return speechKey
    }
    val cleanSpeechEp = speechEndpoint.trim()
    val cleanChatEp = chatEndpoint.trim()
    if (cleanSpeechEp.isNotEmpty() &&
        cleanChatEp.isNotEmpty() &&
        AiModelCapabilitiesResolver.isSameSpeechOrigin(cleanSpeechEp, cleanChatEp)
    ) {
        return chatKey
    }
    return ""
}

internal fun hasEffectiveInheritedChatKey(
    chatHasSavedKey: Boolean,
    savedChatKey: String,
    draftChatKey: String,
): Boolean = chatHasSavedKey || savedChatKey.isNotBlank() || draftChatKey.isNotBlank()

internal fun aiProtocolHintRef(dialect: AiProtocolDialect): AppStringRef = when (dialect) {
    AiProtocolDialect.OpenAiChatSse -> S.settings_ai_protocol_hint_openai_chat
    AiProtocolDialect.OpenAiResponsesSse -> S.settings_ai_protocol_hint_openai_responses
    AiProtocolDialect.AnthropicMessagesSse -> S.settings_ai_protocol_hint_anthropic
    AiProtocolDialect.GeminiSse -> S.settings_ai_protocol_hint_gemini
}

internal fun aiReasoningDescRef(effort: AiReasoningEffort): AppStringRef = when (effort) {
    AiReasoningEffort.Default -> S.settings_ai_reasoning_default_desc
    AiReasoningEffort.Low -> S.settings_ai_reasoning_low_desc
    AiReasoningEffort.Medium -> S.settings_ai_reasoning_medium_desc
    AiReasoningEffort.High -> S.settings_ai_reasoning_high_desc
    AiReasoningEffort.Extra -> S.settings_ai_reasoning_extra_desc
}

internal fun aiEndpointPlaceholder(protocol: AiProtocolDialect): String = when (protocol) {
    AiProtocolDialect.OpenAiChatSse -> "https://api.openai.com/v1"
    AiProtocolDialect.OpenAiResponsesSse -> "https://api.openai.com/v1/responses"
    AiProtocolDialect.AnthropicMessagesSse -> "https://api.anthropic.com/v1"
    AiProtocolDialect.GeminiSse -> "https://generativelanguage.googleapis.com/v1beta"
}

internal fun resolveProtocolChatPreviewUrl(
    endpoint: String,
    protocol: AiProtocolDialect,
    model: String,
): String = runCatching {
    when (protocol) {
        AiProtocolDialect.OpenAiChatSse -> AiModelCatalogClient.resolveChatCompletionsUrl(endpoint)
        AiProtocolDialect.OpenAiResponsesSse -> AiModelCatalogClient.resolveResponsesUrl(endpoint)
        AiProtocolDialect.AnthropicMessagesSse -> AiModelCatalogClient.resolveAnthropicMessagesUrl(endpoint)
        AiProtocolDialect.GeminiSse -> {
            val cleanModel = model.trim().ifBlank { "gemini-2.5-flash" }
            AiModelCatalogClient.resolveGeminiStreamGenerateUrl(endpoint, cleanModel)
        }
    }
}.getOrNull().orEmpty()

@Composable
internal fun AiHighlightCard(
    highlighted: Boolean,
    modifier: Modifier = Modifier,
    cornerRadius: Dp = 18.dp,
    contentPadding: PaddingValues = PaddingValues(14.dp),
    content: @Composable ColumnScope.() -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val borderColor by animateColorAsState(
        targetValue = if (highlighted) p.accent else p.border,
        animationSpec = tween(250),
        label = "aiHighlightCardBorder",
    )
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft.copy(alpha = 0.35f) else p.surface,
        animationSpec = tween(250),
        label = "aiHighlightCardBg",
    )
    CohavoraCard(
        modifier = modifier,
        containerColor = bgColor,
        borderColor = borderColor,
        cornerRadius = cornerRadius,
        contentPadding = contentPadding,
        content = content,
    )
}

@Composable
internal fun AiHighlightRow(
    highlighted: Boolean,
    cornerRadius: Dp = 0.dp,
    content: @Composable () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft else Color.Transparent,
        animationSpec = tween(250),
        label = "aiHighlightRowBg",
    )
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .background(bgColor, RoundedCornerShape(cornerRadius)),
    ) {
        content()
    }
}

@Composable
internal fun AiSectionHeaderRow(
    title: String,
    scopeLabel: String? = null,
    scopeTone: BadgeTone = BadgeTone.Accent,
    onInfoClick: (() -> Unit)? = null,
    trailing: (@Composable () -> Unit)? = null,
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .padding(start = 4.dp, top = 2.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Row(
            modifier = Modifier.weight(1f),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            Text(
                text = title,
                color = p.textMuted,
                fontSize = 11.5.sp,
                fontWeight = FontWeight.Bold,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            if (!scopeLabel.isNullOrBlank()) {
                StatusBadgePill(text = scopeLabel, tone = scopeTone)
            }
            if (onInfoClick != null) {
                Icon(
                    imageVector = Icons.Rounded.Info,
                    contentDescription = tr(S.settings_ai_info_cd),
                    tint = p.textMuted,
                    modifier = Modifier
                        .size(16.dp)
                        .clip(RoundedCornerShape(999.dp))
                        .clickable(onClick = onInfoClick),
                )
            }
        }
        if (trailing != null) {
            Spacer(Modifier.width(8.dp))
            trailing()
        }
    }
}

@Composable
internal fun AiDropdownPill(
    text: String,
    onClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(p.accentSoft)
            .clickable(onClick = onClick)
            .padding(start = 12.dp, end = 8.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(2.dp),
    ) {
        Text(text, color = p.accent, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
        Icon(Icons.Rounded.ExpandMore, contentDescription = null, tint = p.accent, modifier = Modifier.size(15.dp))
    }
}

@Composable
internal fun AiSelectorRowCard(
    label: String,
    value: String,
    pillText: String,
    onClick: () -> Unit,
    subtitle: String? = null,
    onInfoClick: (() -> Unit)? = null,
) {
    val p = CohavoraThemeTokens.palette
    Surface(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(14.dp))
            .clickable(onClick = onClick),
        shape = RoundedCornerShape(14.dp),
        color = p.surfaceAlt,
        border = BorderStroke(1.dp, p.border),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 11.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Column(
                modifier = Modifier.weight(1f),
                verticalArrangement = Arrangement.spacedBy(2.dp),
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Text(
                        text = label,
                        color = p.textSub,
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.Medium,
                    )
                    if (onInfoClick != null) {
                        Icon(
                            imageVector = Icons.Rounded.Info,
                            contentDescription = tr(S.settings_ai_info_cd),
                            tint = p.textMuted,
                            modifier = Modifier
                                .size(15.dp)
                                .clip(RoundedCornerShape(999.dp))
                                .clickable(onClick = onInfoClick),
                        )
                    }
                }
                Text(
                    text = value,
                    color = p.text,
                    fontSize = 13.5.sp,
                    fontWeight = FontWeight.Bold,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                if (!subtitle.isNullOrBlank()) {
                    Text(
                        text = subtitle,
                        color = p.textMuted,
                        fontSize = 11.sp,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
            Spacer(Modifier.width(8.dp))
            AiDropdownPill(pillText, onClick = onClick)
        }
    }
}

@Composable
internal fun AiProbeResultBanner(
    result: CopilotProbeResultUi,
    probingText: String,
    successText: String,
) {
    val p = CohavoraThemeTokens.palette
    if (result.probing) {
        Spacer(Modifier.height(8.dp))
        LinearProgressIndicator(
            modifier = Modifier
                .fillMaxWidth()
                .height(3.dp)
                .clip(RoundedCornerShape(999.dp)),
            color = p.accent,
            trackColor = p.surfaceAlt,
        )
        Spacer(Modifier.height(4.dp))
        Text(
            text = probingText,
            color = p.accent,
            fontSize = 11.5.sp,
        )
    } else if (result.success != null) {
        val ok = result.success == true
        Spacer(Modifier.height(8.dp))
        CohavoraCard(
            containerColor = if (ok) p.successSoft else p.dangerSoft,
            borderColor = if (ok) p.success else p.danger,
            cornerRadius = 12.dp,
            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 8.dp),
        ) {
            val detail = result.message?.trim().orEmpty()
            Text(
                text = if (detail.isNotEmpty()) "$successText · $detail" else successText,
                color = if (ok) p.success else p.danger,
                fontSize = 11.5.sp,
                lineHeight = 16.sp,
            )
        }
    }
}

@Composable
internal fun AiActionPillButton(
    text: String,
    icon: ImageVector,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    enabled: Boolean = true,
    accentStyle: Boolean = false,
    dangerStyle: Boolean = false,
) {
    val p = CohavoraThemeTokens.palette
    val container = when {
        !enabled -> p.surfaceAlt
        dangerStyle -> p.dangerSoft
        accentStyle -> p.accentSoft
        else -> p.surfaceAlt
    }
    val border = when {
        !enabled -> p.border
        dangerStyle -> p.danger
        accentStyle -> p.accent
        else -> p.border
    }
    val fg = when {
        !enabled -> p.textMuted
        dangerStyle -> p.danger
        accentStyle -> p.accent
        else -> p.text
    }
    Surface(
        modifier = modifier
            .clip(RoundedCornerShape(999.dp))
            .let { if (enabled) it.clickable(onClick = onClick) else it },
        shape = RoundedCornerShape(999.dp),
        color = container,
        border = BorderStroke(1.dp, border),
    ) {
        Row(
            modifier = Modifier.padding(horizontal = 10.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            Icon(icon, contentDescription = null, tint = fg, modifier = Modifier.size(14.dp))
            Text(
                text = text,
                color = fg,
                fontSize = 11.5.sp,
                fontWeight = FontWeight.SemiBold,
                maxLines = 1,
            )
        }
    }
}

@Composable
internal fun AiReadinessSummaryCard(
    activeProfile: AiAgentProfile,
    isReady: Boolean,
    isLoopback: Boolean,
    hasSavedKey: Boolean,
    apiKeyPersisted: Boolean,
) {
    val p = CohavoraThemeTokens.palette
    val encryptedSelected = activeProfile.keyStoragePolicy == AiKeyStoragePolicy.EncryptedStore
    val (keyTextRef, keyTone) = when {
        hasSavedKey && apiKeyPersisted -> S.settings_ai_key_badge_persisted to BadgeTone.Success
        hasSavedKey -> S.settings_ai_key_badge_session_ready to BadgeTone.Warning
        encryptedSelected -> S.settings_ai_key_badge_short_empty to BadgeTone.Accent
        else -> S.settings_ai_key_badge_short_memory to BadgeTone.Warning
    }

    CohavoraCard(
        containerColor = if (isReady) p.successSoft.copy(alpha = 0.45f) else p.surface,
        borderColor = if (isReady) p.success.copy(alpha = 0.65f) else p.border,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(
                modifier = Modifier.weight(1f),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                Icon(
                    imageVector = if (isReady) Icons.Rounded.CheckCircle else Icons.Rounded.SmartToy,
                    contentDescription = null,
                    tint = if (isReady) p.success else p.accent,
                    modifier = Modifier.size(20.dp),
                )
                Text(
                    text = tr(if (isReady) S.settings_ai_readiness_title_ready else S.settings_ai_readiness_title_pending),
                    color = p.text,
                    fontSize = 14.sp,
                    fontWeight = FontWeight.Bold,
                )
            }
            StatusBadgePill(
                text = tr(if (isReady) S.settings_ai_status_ready else S.settings_ai_status_pending),
                tone = if (isReady) BadgeTone.Success else BadgeTone.Accent,
            )
        }
        Spacer(Modifier.height(4.dp))
        Text(
            text = tr(
                when {
                    isReady && isLoopback && !hasSavedKey -> S.settings_ai_readiness_sub_loopback
                    isReady -> S.settings_ai_readiness_sub_ready
                    else -> S.settings_ai_readiness_sub_pending
                }
            ),
            color = p.textSub,
            fontSize = 11.5.sp,
            lineHeight = 16.sp,
        )
        Spacer(Modifier.height(10.dp))
        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            Surface(
                modifier = Modifier.weight(1f),
                shape = RoundedCornerShape(12.dp),
                color = p.surfaceAlt,
                border = BorderStroke(1.dp, p.border),
            ) {
                Column(
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
                    verticalArrangement = Arrangement.spacedBy(2.dp),
                ) {
                    Text(
                        text = tr(S.settings_ai_readiness_primary_model),
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                        fontWeight = FontWeight.Medium,
                    )
                    Text(
                        text = activeProfile.model.trim().ifBlank { tr(S.settings_ai_profile_model_unset) },
                        color = p.text,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
            Surface(
                modifier = Modifier.weight(1f),
                shape = RoundedCornerShape(12.dp),
                color = p.surfaceAlt,
                border = BorderStroke(1.dp, p.border),
            ) {
                Column(
                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 8.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Text(
                        text = tr(S.settings_ai_readiness_key_security),
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                        fontWeight = FontWeight.Medium,
                    )
                    StatusBadgePill(text = tr(keyTextRef), tone = keyTone)
                }
            }
        }
    }
}

@Composable
internal fun AiProfileToolbarCard(
    sectionTitle: String,
    displayName: String,
    subtitle: String,
    profileCount: Int,
    maxProfiles: Int,
    highlighted: Boolean,
    addBtnTag: String,
    duplicateBtnTag: String,
    deleteBtnTag: String,
    onOpenPicker: () -> Unit,
    onCreateClick: () -> Unit,
    onDuplicateClick: () -> Unit,
    onDeleteClick: () -> Unit,
) {
    AiSectionHeaderRow(title = sectionTitle)
    AiHighlightCard(
        highlighted = highlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(12.dp),
    ) {
        AiProfileToolbarBody(
            displayName = displayName,
            subtitle = subtitle,
            profileCount = profileCount,
            maxProfiles = maxProfiles,
            addBtnTag = addBtnTag,
            duplicateBtnTag = duplicateBtnTag,
            deleteBtnTag = deleteBtnTag,
            onOpenPicker = onOpenPicker,
            onCreateClick = onCreateClick,
            onDuplicateClick = onDuplicateClick,
            onDeleteClick = onDeleteClick,
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun AiProfileToolbarBody(
    displayName: String,
    subtitle: String,
    profileCount: Int,
    maxProfiles: Int,
    addBtnTag: String,
    duplicateBtnTag: String,
    deleteBtnTag: String,
    onOpenPicker: () -> Unit,
    onCreateClick: () -> Unit,
    onDuplicateClick: () -> Unit,
    onDeleteClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .clickable(onClick = onOpenPicker)
            .padding(horizontal = 4.dp, vertical = 2.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        Box(
            modifier = Modifier
                .size(34.dp)
                .clip(RoundedCornerShape(10.dp))
                .background(p.accentSoft),
            contentAlignment = Alignment.Center,
        ) {
            Icon(
                imageVector = Icons.Rounded.SmartToy,
                contentDescription = null,
                tint = p.accent,
                modifier = Modifier.size(18.dp),
            )
        }
        Column(
            modifier = Modifier.weight(1f),
            verticalArrangement = Arrangement.spacedBy(2.dp),
        ) {
            Text(
                text = displayName,
                color = p.text,
                fontSize = 14.sp,
                fontWeight = FontWeight.Bold,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
            Text(
                text = subtitle,
                color = p.textSub,
                fontSize = 11.5.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
        AiDropdownPill(tr(S.settings_ai_switch_btn), onClick = onOpenPicker)
    }
    Spacer(Modifier.height(10.dp))
    FlowRow(
        modifier = Modifier.fillMaxWidth(),
        horizontalArrangement = Arrangement.spacedBy(8.dp),
        verticalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        AiActionPillButton(
            text = tr(S.settings_ai_profile_add_btn),
            icon = Icons.Rounded.Add,
            onClick = onCreateClick,
            enabled = profileCount < maxProfiles,
            accentStyle = true,
            modifier = Modifier.testTag(addBtnTag),
        )
        AiActionPillButton(
            text = tr(S.settings_ai_profile_duplicate_btn),
            icon = Icons.Rounded.ContentCopy,
            onClick = onDuplicateClick,
            enabled = profileCount < maxProfiles,
            modifier = Modifier.testTag(duplicateBtnTag),
        )
        AiActionPillButton(
            text = tr(S.settings_ai_profile_delete_btn),
            icon = Icons.Rounded.DeleteOutline,
            onClick = onDeleteClick,
            enabled = profileCount > 1,
            dangerStyle = profileCount > 1,
            modifier = Modifier.testTag(deleteBtnTag),
        )
    }
}

@Composable
internal fun AiSecretKeyEditor(
    draftKey: String,
    onDraftKeyChange: (String) -> Unit,
    hasSavedKey: Boolean,
    keyPersisted: Boolean,
    keyStoragePolicy: AiKeyStoragePolicy,
    showKey: Boolean,
    onToggleShowKey: () -> Unit,
    onSaveKey: (String) -> Unit,
    onClearKey: () -> Unit,
    onChangeKeyStoragePolicy: (AiKeyStoragePolicy) -> Unit,
    saveBtnTag: String,
    clearBtnTag: String,
    storageSwitchTag: String? = null,
    highlightKeyRow: Boolean = false,
    highlightStorageRow: Boolean = false,
    keyLabel: String = tr(S.settings_ai_api_key_label),
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    var actionFeedback by remember { mutableStateOf<String?>(null) }
    val encryptedSelected = keyStoragePolicy == AiKeyStoragePolicy.EncryptedStore
    val commitableDraftKey = normalizeCommitableAiApiKey(draftKey)
    val draftValid = commitableDraftKey != null
    val commitDraftKey: () -> Unit = {
        commitableDraftKey?.let { clean ->
            onSaveKey(clean)
            onDraftKeyChange("")
            actionFeedback = AppStrings.get(S.settings_ai_key_saved_toast)
        }
    }

    AiHighlightRow(
        highlighted = highlightKeyRow,
        cornerRadius = 14.dp,
    ) {
        Column(modifier = Modifier.fillMaxWidth()) {
            OutlinedTextField(
                value = draftKey,
                onValueChange = {
                    actionFeedback = null
                    onDraftKeyChange(it.take(4096))
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(keyLabel) },
                placeholder = {
                    Text(
                        text = tr(
                            if (hasSavedKey) S.settings_ai_api_key_placeholder_saved
                            else S.settings_ai_api_key_placeholder_empty
                        ),
                        fontSize = 11.5.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                },
                singleLine = true,
                keyboardOptions = KeyboardOptions(
                    keyboardType = KeyboardType.Password,
                    autoCorrect = false,
                    imeAction = ImeAction.Done,
                ),
                keyboardActions = KeyboardActions(
                    onDone = { commitDraftKey() },
                ),
                visualTransformation = if (showKey) VisualTransformation.None else PasswordVisualTransformation(),
                trailingIcon = {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        if (draftKey.isNotEmpty()) {
                            IconButton(onClick = { onDraftKeyChange("") }) {
                                Icon(
                                    imageVector = Icons.Rounded.Close,
                                    contentDescription = tr(S.settings_ai_clear_text_cd),
                                    tint = p.textSub,
                                    modifier = Modifier.size(18.dp),
                                )
                            }
                        }
                        IconButton(onClick = {
                            val pasted = readAiClipboardPlainText(context)
                            if (pasted.isNotEmpty()) {
                                actionFeedback = null
                                onDraftKeyChange(pasted.take(4096))
                            }
                        }) {
                            Icon(
                                imageVector = Icons.Rounded.ContentPaste,
                                contentDescription = tr(S.settings_ai_paste_key_cd),
                                tint = p.accent,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                        IconButton(onClick = onToggleShowKey) {
                            Icon(
                                imageVector = if (showKey) Icons.Rounded.VisibilityOff else Icons.Rounded.Visibility,
                                contentDescription = tr(S.settings_ai_toggle_key_cd),
                                tint = p.textSub,
                                modifier = Modifier.size(19.dp),
                            )
                        }
                    }
                },
                shape = RoundedCornerShape(14.dp),
            )
            Spacer(Modifier.height(6.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                val (badgeRef, badgeTone) = when {
                    draftValid -> S.settings_ai_key_badge_unsaved to BadgeTone.Warning
                    hasSavedKey && keyPersisted -> S.settings_ai_key_badge_persisted to BadgeTone.Success
                    hasSavedKey -> S.settings_ai_key_badge_session_ready to BadgeTone.Warning
                    encryptedSelected -> S.settings_ai_key_badge_keystore_empty to BadgeTone.Accent
                    else -> S.settings_ai_key_badge_memory_only to BadgeTone.Warning
                }
                StatusBadgePill(text = tr(badgeRef), tone = badgeTone)
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    AiActionPillButton(
                        text = tr(S.settings_ai_key_save_btn),
                        icon = Icons.Rounded.Check,
                        onClick = commitDraftKey,
                        enabled = draftValid,
                        accentStyle = draftValid,
                        modifier = Modifier.testTag(saveBtnTag),
                    )
                    AiActionPillButton(
                        text = tr(S.settings_ai_key_clear_btn),
                        icon = Icons.Rounded.DeleteOutline,
                        onClick = {
                            onDraftKeyChange("")
                            onClearKey()
                            actionFeedback = AppStrings.get(S.settings_ai_key_cleared_toast)
                        },
                        enabled = hasSavedKey || draftKey.isNotEmpty(),
                        dangerStyle = hasSavedKey,
                        modifier = Modifier.testTag(clearBtnTag),
                    )
                }
            }
            if (draftKey.isNotBlank() && !draftValid) {
                Spacer(Modifier.height(4.dp))
                Text(
                    text = tr(S.settings_ai_invalid_key_hint),
                    color = p.danger,
                    fontSize = 11.sp,
                )
            } else if (!actionFeedback.isNullOrBlank()) {
                Spacer(Modifier.height(4.dp))
                Text(
                    text = actionFeedback.orEmpty(),
                    color = p.accent,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.SemiBold,
                )
            }
        }
    }

    Spacer(Modifier.height(8.dp))

    AiHighlightRow(
        highlighted = highlightStorageRow,
        cornerRadius = 12.dp,
    ) {
        CohavoraSwitchRow(
            title = tr(S.settings_ai_key_storage_title),
            subtitle = tr(
                if (encryptedSelected) S.settings_ai_key_storage_sub_encrypted
                else S.settings_ai_key_storage_sub_memory
            ),
            checked = encryptedSelected,
            onCheckedChange = { useEncrypted ->
                onChangeKeyStoragePolicy(
                    if (useEncrypted) AiKeyStoragePolicy.EncryptedStore else AiKeyStoragePolicy.MemoryOnly
                )
            },
            switchTag = storageSwitchTag,
        )
    }
}

@Composable
internal fun AiMismatchWarningBanner(
    mismatch: AiKeyEndpointMismatch,
    onSwitchEndpoint: (String) -> Unit,
) {
    if (mismatch.severity == AiKeyEndpointMismatchSeverity.None ||
        mismatch.kind == AiKeyEndpointMismatchKind.None
    ) {
        return
    }
    val p = CohavoraThemeTokens.palette
    val critical = mismatch.severity == AiKeyEndpointMismatchSeverity.Critical
    val container = if (critical) p.dangerSoft else p.warningSoft
    val border = if (critical) p.danger else p.warning
    val titleRef = if (critical) S.settings_ai_mismatch_title_critical else S.settings_ai_mismatch_title_warning
    val bodyRef = when (mismatch.kind) {
        AiKeyEndpointMismatchKind.BailianCodingKeyWithStandardEndpoint -> S.settings_ai_mismatch_bailian_coding_on_std
        AiKeyEndpointMismatchKind.BailianStandardKeyWithCodingEndpoint -> S.settings_ai_mismatch_bailian_std_on_coding
        AiKeyEndpointMismatchKind.GroqKeyWithNonGroqEndpoint -> S.settings_ai_mismatch_groq_on_non_groq
        AiKeyEndpointMismatchKind.None -> return
    }
    Spacer(Modifier.height(8.dp))
    CohavoraCard(
        containerColor = container,
        borderColor = border,
        cornerRadius = 14.dp,
        contentPadding = PaddingValues(12.dp),
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            Icon(Icons.Rounded.Warning, contentDescription = null, tint = border, modifier = Modifier.size(17.dp))
            Text(tr(titleRef), color = border, fontSize = 12.5.sp, fontWeight = FontWeight.Bold)
        }
        Spacer(Modifier.height(4.dp))
        Text(tr(bodyRef), color = p.text, fontSize = 11.5.sp, lineHeight = 16.sp)
        if (mismatch.suggestedEndpoint.isNotBlank()) {
            Spacer(Modifier.height(8.dp))
            AiActionPillButton(
                text = tr(S.settings_ai_mismatch_switch_btn),
                icon = Icons.Rounded.Refresh,
                onClick = { onSwitchEndpoint(mismatch.suggestedEndpoint) },
                accentStyle = true,
            )
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun AiCapabilityBadgesRow(
    capabilities: AiModelCapabilities,
    modifier: Modifier = Modifier,
) {
    val hasReasoning = capabilities.reasoningSupport != AiCapabilitySupport.Unknown
    val hasVision = capabilities.visionSupport != AiCapabilitySupport.Unknown
    if (!hasReasoning && !hasVision) return
    FlowRow(
        modifier = modifier,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        when (capabilities.reasoningSupport) {
            AiCapabilitySupport.Supported -> StatusBadgePill(
                text = tr(S.settings_ai_cap_reasoning_supported),
                tone = BadgeTone.Success,
            )
            AiCapabilitySupport.Unsupported -> StatusBadgePill(
                text = tr(S.settings_ai_cap_reasoning_unsupported),
                tone = BadgeTone.Warning,
            )
            AiCapabilitySupport.Unknown -> Unit
        }
        when (capabilities.visionSupport) {
            AiCapabilitySupport.Supported -> StatusBadgePill(
                text = tr(S.settings_ai_cap_vision_supported),
                tone = BadgeTone.Accent,
            )
            AiCapabilitySupport.Unsupported -> StatusBadgePill(
                text = tr(S.settings_ai_cap_vision_unsupported),
                tone = BadgeTone.Warning,
            )
            AiCapabilitySupport.Unknown -> Unit
        }
    }
}

@Composable
internal fun AiCustomHeadersEditor(
    headers: Map<String, String>,
    profileKey: String,
    onCommitHeaders: (Map<String, String>) -> Unit,
    highlighted: Boolean = false,
) {
    val p = CohavoraThemeTokens.palette
    var draftText by rememberSaveable(profileKey) {
        mutableStateOf(AiModelCapabilitiesResolver.formatCustomHeaders(headers))
    }
    LaunchedEffect(profileKey, headers) {
        val currentParsed = AiModelCapabilitiesResolver.parseCustomHeaders(draftText)
        val currentInvalid = AiModelCapabilitiesResolver.findInvalidCustomHeaderLines(draftText)
        if (currentInvalid.isEmpty() && currentParsed != headers) {
            draftText = AiModelCapabilitiesResolver.formatCustomHeaders(headers)
        }
    }
    val invalidLines = remember(draftText) {
        AiModelCapabilitiesResolver.findInvalidCustomHeaderLines(draftText)
    }
    AiHighlightRow(highlighted = highlighted, cornerRadius = 14.dp) {
        Column(modifier = Modifier.fillMaxWidth()) {
            OutlinedTextField(
                value = draftText,
                onValueChange = { raw ->
                    val clipped = raw.take(4000)
                    draftText = clipped
                    onCommitHeaders(AiModelCapabilitiesResolver.parseCustomHeaders(clipped))
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_custom_headers_label)) },
                placeholder = { Text(tr(S.settings_ai_custom_headers_placeholder), fontSize = 11.5.sp) },
                minLines = 2,
                maxLines = 4,
                isError = invalidLines.isNotEmpty(),
                shape = RoundedCornerShape(14.dp),
            )
            if (invalidLines.isNotEmpty()) {
                Spacer(Modifier.height(4.dp))
                Text(
                    text = tr(S.settings_ai_custom_headers_invalid, invalidLines.take(2).joinToString("; ")),
                    color = p.danger,
                    fontSize = 11.sp,
                    lineHeight = 15.sp,
                )
            }
        }
    }
}

@Composable
internal fun AiTimeoutsEditor(
    connectTimeoutMs: Int,
    idleTimeoutMs: Int,
    profileKey: String,
    onCommitTimeouts: (connectMs: Int, idleMs: Int) -> Unit,
    highlighted: Boolean = false,
) {
    val p = CohavoraThemeTokens.palette
    val externalConnectSec = (connectTimeoutMs / 1000).coerceIn(1, 120)
    val externalIdleSec = (idleTimeoutMs / 1000).coerceIn(5, 600)
    var connectText by rememberSaveable(profileKey) { mutableStateOf(externalConnectSec.toString()) }
    var idleText by rememberSaveable(profileKey) { mutableStateOf(externalIdleSec.toString()) }

    LaunchedEffect(profileKey, connectTimeoutMs, idleTimeoutMs) {
        if (connectText.toIntOrNull()?.coerceIn(1, 120) != externalConnectSec) {
            connectText = externalConnectSec.toString()
        }
        if (idleText.toIntOrNull()?.coerceIn(5, 600) != externalIdleSec) {
            idleText = externalIdleSec.toString()
        }
    }

    AiHighlightRow(highlighted = highlighted, cornerRadius = 14.dp) {
        Column(modifier = Modifier.fillMaxWidth()) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                OutlinedTextField(
                    value = connectText,
                    onValueChange = { raw ->
                        val digits = raw.filter { it.isDigit() }.take(3)
                        connectText = digits
                        val parsed = digits.toIntOrNull()
                        if (parsed != null) {
                            onCommitTimeouts(parsed.coerceIn(1, 120) * 1000, idleTimeoutMs)
                        }
                    },
                    modifier = Modifier.weight(1f),
                    label = { Text(tr(S.settings_ai_connect_timeout_label), maxLines = 1) },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    singleLine = true,
                    shape = RoundedCornerShape(14.dp),
                )
                OutlinedTextField(
                    value = idleText,
                    onValueChange = { raw ->
                        val digits = raw.filter { it.isDigit() }.take(3)
                        idleText = digits
                        val parsed = digits.toIntOrNull()
                        if (parsed != null) {
                            onCommitTimeouts(connectTimeoutMs, parsed.coerceIn(5, 600) * 1000)
                        }
                    },
                    modifier = Modifier.weight(1f),
                    label = { Text(tr(S.settings_ai_idle_timeout_label), maxLines = 1) },
                    keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Number),
                    singleLine = true,
                    shape = RoundedCornerShape(14.dp),
                )
            }
            Spacer(Modifier.height(4.dp))
            Text(
                text = tr(S.settings_ai_timeouts_hint),
                color = p.textSub,
                fontSize = 11.sp,
                lineHeight = 15.sp,
            )
        }
    }
}

@Composable
internal fun AiConnectionAndModelCard(
    activeProfile: AiAgentProfile,
    draftApiKey: String,
    onDraftApiKeyChange: (String) -> Unit,
    savedApiKey: String,
    hasSavedKey: Boolean,
    apiKeyPersisted: Boolean,
    showApiKey: Boolean,
    onToggleShowApiKey: () -> Unit,
    aiProbeResult: CopilotProbeResultUi,
    fetchingModels: Boolean,
    fetchedModels: List<String>,
    fetchedCapabilities: Map<String, AiModelCapabilities>,
    hasFetchedModels: Boolean,
    modelFetchError: String?,
    highlightedItemId: String?,
    onOpenPresetPicker: () -> Unit,
    onOpenProtocolPicker: () -> Unit,
    onOpenReasoningPicker: () -> Unit,
    onOpenModelPicker: () -> Unit,
    onOpenInfo: (titleRef: AppStringRef, bodyRef: AppStringRef) -> Unit,
    onUpdateActiveProfile: ((AiAgentProfile) -> AiAgentProfile) -> Unit,
    onSaveApiKey: (String) -> Unit,
    onClearApiKey: () -> Unit,
    onChangeKeyStoragePolicy: (AiKeyStoragePolicy) -> Unit,
    onRefreshModels: () -> Unit,
    onProbeConnection: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val endpointTrimmed = activeProfile.endpoint.trim()
    val resolvedModelsResult = remember(endpointTrimmed, activeProfile.protocol) {
        if (endpointTrimmed.isEmpty()) null
        else runCatching { AiModelCatalogClient.resolveModelsUrl(endpointTrimmed, activeProfile.protocol) }
    }
    val endpointAllowed = remember(endpointTrimmed) {
        endpointTrimmed.isEmpty() || AiModelCapabilitiesResolver.isAllowedAiEndpointUri(endpointTrimmed)
    }
    val matchedPreset = remember(endpointTrimmed, activeProfile.protocol) {
        AiProviderPresets.matchChatProviderPreset(endpointTrimmed, activeProfile.protocol)
    }
    val effectiveKeyForMismatch = draftApiKey.trim().ifBlank { savedApiKey.trim() }
    val mismatch = remember(endpointTrimmed, effectiveKeyForMismatch) {
        if (endpointTrimmed.isEmpty() || effectiveKeyForMismatch.isEmpty()) AiKeyEndpointMismatch()
        else AiModelCapabilitiesResolver.detectKeyEndpointMismatch(endpointTrimmed, effectiveKeyForMismatch)
    }
    val currentModelTrimmed = activeProfile.model.trim()
    val activeCapabilities = remember(currentModelTrimmed, fetchedCapabilities) {
        if (currentModelTrimmed.isEmpty()) null
        else fetchedCapabilities[currentModelTrimmed]
            ?: fetchedCapabilities.entries.firstOrNull { it.key.equals(currentModelTrimmed, ignoreCase = true) }?.value
            ?: AiModelCapabilitiesResolver.inferModelCapabilities(currentModelTrimmed)
    }

    AiSectionHeaderRow(
        title = tr(S.settings_ai_connection_section),
        scopeLabel = tr(S.settings_ai_scope_profile),
        onInfoClick = {
            onOpenInfo(S.settings_ai_info_protocol_title, S.settings_ai_info_protocol_body)
        },
        trailing = {
            OutlinedButton(
                onClick = onProbeConnection,
                enabled = !aiProbeResult.probing,
                modifier = Modifier
                    .height(32.dp)
                    .testTag(CohavoraTestTags.SETTINGS_AI_PROBE_BTN),
                shape = RoundedCornerShape(999.dp),
                border = BorderStroke(1.dp, p.accent),
                colors = ButtonDefaults.outlinedButtonColors(
                    containerColor = p.accentSoft,
                    contentColor = p.accent,
                    disabledContainerColor = p.surfaceAlt,
                    disabledContentColor = p.textMuted,
                ),
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 0.dp),
            ) {
                Text(
                    text = tr(if (aiProbeResult.probing) S.settings_ai_probing_btn else S.settings_ai_probe_btn),
                    fontSize = 11.5.sp,
                    fontWeight = FontWeight.Bold,
                    maxLines = 1,
                )
            }
        },
    )

    CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(14.dp)) {
        AiProbeResultBanner(
            result = aiProbeResult,
            probingText = tr(S.settings_ai_probe_in_progress),
            successText = if (aiProbeResult.success == true) {
                tr(S.settings_ai_probe_success, aiProbeResult.latencyMs)
            } else {
                tr(S.settings_ai_probe_failed, aiProbeResult.latencyMs)
            },
        )
        if (aiProbeResult.probing || aiProbeResult.success != null) {
            Spacer(Modifier.height(10.dp))
        }

        OutlinedTextField(
            value = activeProfile.name,
            onValueChange = { raw ->
                val clean = raw.take(64)
                onUpdateActiveProfile { it.copy(name = clean) }
            },
            modifier = Modifier.fillMaxWidth(),
            label = { Text(tr(S.settings_ai_profile_name_label)) },
            placeholder = { Text(activeProfile.displayName, fontSize = 12.sp) },
            singleLine = true,
            shape = RoundedCornerShape(14.dp),
        )

        Spacer(Modifier.height(10.dp))

        AiSelectorRowCard(
            label = tr(S.settings_ai_provider_preset_label),
            value = matchedPreset?.title ?: tr(S.settings_ai_provider_custom),
            subtitle = matchedPreset?.subtitle ?: tr(S.settings_ai_provider_custom_sub),
            pillText = tr(S.settings_select_btn),
            onClick = onOpenPresetPicker,
        )

        Spacer(Modifier.height(8.dp))

        AiSelectorRowCard(
            label = tr(S.settings_ai_protocol_label),
            value = activeProfile.protocol.label,
            subtitle = tr(aiProtocolHintRef(activeProfile.protocol)),
            pillText = tr(S.settings_select_btn),
            onClick = onOpenProtocolPicker,
            onInfoClick = {
                onOpenInfo(S.settings_ai_info_protocol_title, S.settings_ai_info_protocol_body)
            },
        )

        Spacer(Modifier.height(10.dp))

        AiHighlightRow(
            highlighted = highlightedItemId == "ai_endpoint",
            cornerRadius = 14.dp,
        ) {
            OutlinedTextField(
                value = activeProfile.endpoint,
                onValueChange = { raw ->
                    val clean = raw.take(2048)
                    if (clean != activeProfile.endpoint) {
                        onUpdateActiveProfile { it.copy(endpoint = clean) }
                    }
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_endpoint_label)) },
                placeholder = { Text(aiEndpointPlaceholder(activeProfile.protocol), fontSize = 12.sp) },
                trailingIcon = {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        IconButton(onClick = {
                            val pasted = readAiClipboardPlainText(context)
                            if (pasted.isNotEmpty()) {
                                onUpdateActiveProfile { it.copy(endpoint = pasted.take(2048)) }
                            }
                        }) {
                            Icon(
                                imageVector = Icons.Rounded.ContentPaste,
                                contentDescription = tr(S.settings_ai_paste_url_cd),
                                tint = p.accent,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                        if (activeProfile.endpoint.isNotEmpty()) {
                            IconButton(onClick = { onUpdateActiveProfile { it.copy(endpoint = "") } }) {
                                Icon(
                                    imageVector = Icons.Rounded.Close,
                                    contentDescription = tr(S.settings_ai_clear_text_cd),
                                    tint = p.textSub,
                                    modifier = Modifier.size(18.dp),
                                )
                            }
                        }
                    }
                },
                singleLine = true,
                shape = RoundedCornerShape(14.dp),
            )
        }
        if (endpointTrimmed.isNotEmpty() && (!endpointAllowed || resolvedModelsResult?.isFailure == true)) {
            Spacer(Modifier.height(4.dp))
            val errMsg = resolvedModelsResult?.exceptionOrNull()?.message
                ?.takeIf { it.isNotBlank() }
                ?: tr(S.settings_ai_invalid_url_hint)
            Text(
                text = errMsg,
                color = p.danger,
                fontSize = 11.5.sp,
                lineHeight = 16.sp,
            )
        }

        Spacer(Modifier.height(10.dp))

        AiSecretKeyEditor(
            draftKey = draftApiKey,
            onDraftKeyChange = onDraftApiKeyChange,
            hasSavedKey = hasSavedKey,
            keyPersisted = apiKeyPersisted,
            keyStoragePolicy = activeProfile.keyStoragePolicy,
            showKey = showApiKey,
            onToggleShowKey = onToggleShowApiKey,
            onSaveKey = onSaveApiKey,
            onClearKey = onClearApiKey,
            onChangeKeyStoragePolicy = { next ->
                onChangeKeyStoragePolicy(next)
                onUpdateActiveProfile { it.copy(keyStoragePolicy = next) }
            },
            saveBtnTag = CohavoraTestTags.SETTINGS_AI_KEY_SAVE_BTN,
            clearBtnTag = CohavoraTestTags.SETTINGS_AI_KEY_CLEAR_BTN,
            storageSwitchTag = CohavoraTestTags.SETTINGS_AI_KEY_STORAGE_SWITCH,
            highlightKeyRow = highlightedItemId == "ai_api_key",
            highlightStorageRow = highlightedItemId == "ai_key_storage",
        )

        AiMismatchWarningBanner(
            mismatch = mismatch,
            onSwitchEndpoint = { suggested ->
                onUpdateActiveProfile { it.copy(endpoint = suggested) }
            },
        )

        Spacer(Modifier.height(10.dp))

        AiHighlightRow(
            highlighted = highlightedItemId == "ai_model",
            cornerRadius = 14.dp,
        ) {
            OutlinedTextField(
                value = activeProfile.model,
                onValueChange = { raw ->
                    val clean = raw.take(160)
                    onUpdateActiveProfile { it.copy(model = clean) }
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_model_label)) },
                placeholder = { Text(tr(S.settings_ai_model_placeholder), fontSize = 11.5.sp) },
                trailingIcon = {
                    if (activeProfile.model.isNotEmpty()) {
                        IconButton(onClick = { onUpdateActiveProfile { it.copy(model = "") } }) {
                            Icon(
                                imageVector = Icons.Rounded.Close,
                                contentDescription = tr(S.settings_ai_clear_text_cd),
                                tint = p.textSub,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }
                },
                singleLine = true,
                shape = RoundedCornerShape(14.dp),
            )
        }
        if (activeCapabilities != null) {
            Spacer(Modifier.height(6.dp))
            AiCapabilityBadgesRow(capabilities = activeCapabilities)
        }

        Spacer(Modifier.height(8.dp))

        Row(
            modifier = Modifier.fillMaxWidth(),
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            OutlinedButton(
                onClick = onRefreshModels,
                enabled = !fetchingModels,
                modifier = Modifier
                    .weight(1f)
                    .height(40.dp)
                    .testTag(CohavoraTestTags.SETTINGS_AI_FETCH_MODELS_BTN),
                shape = RoundedCornerShape(12.dp),
                border = BorderStroke(1.dp, p.accent),
                colors = ButtonDefaults.outlinedButtonColors(
                    containerColor = p.accentSoft,
                    contentColor = p.accent,
                    disabledContainerColor = p.surfaceAlt,
                    disabledContentColor = p.textMuted,
                ),
                contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
            ) {
                Text(
                    text = tr(if (fetchingModels) S.settings_ai_fetching_btn else S.settings_ai_refresh_models_btn),
                    fontWeight = FontWeight.Bold,
                    fontSize = 12.5.sp,
                    maxLines = 1,
                )
            }
            if (fetchedModels.isNotEmpty()) {
                OutlinedButton(
                    onClick = onOpenModelPicker,
                    modifier = Modifier
                        .weight(1f)
                        .height(40.dp),
                    shape = RoundedCornerShape(12.dp),
                    border = BorderStroke(1.dp, p.border),
                    colors = ButtonDefaults.outlinedButtonColors(
                        containerColor = p.surfaceAlt,
                        contentColor = p.text,
                    ),
                    contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
                ) {
                    Text(
                        text = tr(S.settings_ai_pick_model_btn, fetchedModels.size),
                        fontWeight = FontWeight.SemiBold,
                        fontSize = 12.5.sp,
                        maxLines = 1,
                    )
                }
            }
        }

        if (fetchingModels) {
            Spacer(Modifier.height(6.dp))
            LinearProgressIndicator(
                modifier = Modifier
                    .fillMaxWidth()
                    .height(3.dp)
                    .clip(RoundedCornerShape(999.dp)),
                color = p.accent,
                trackColor = p.surfaceAlt,
            )
            Spacer(Modifier.height(4.dp))
            Text(tr(S.settings_ai_fetching_progress), color = p.accent, fontSize = 11.5.sp)
        } else if (!modelFetchError.isNullOrBlank()) {
            Spacer(Modifier.height(6.dp))
            Text(modelFetchError, color = p.danger, fontSize = 11.5.sp, lineHeight = 16.sp)
        } else if (hasFetchedModels && fetchedModels.isEmpty()) {
            Spacer(Modifier.height(6.dp))
            Text(tr(S.settings_ai_fetch_empty_chat), color = p.warning, fontSize = 11.5.sp)
        }

        Spacer(Modifier.height(10.dp))

        AiHighlightRow(
            highlighted = highlightedItemId == "ai_reasoning_effort",
            cornerRadius = 14.dp,
        ) {
            Column(modifier = Modifier.fillMaxWidth()) {
                AiSelectorRowCard(
                    label = tr(S.settings_ai_reasoning_label),
                    value = activeProfile.reasoningEffort.label,
                    subtitle = tr(aiReasoningDescRef(activeProfile.reasoningEffort)),
                    pillText = tr(S.settings_select_btn),
                    onClick = onOpenReasoningPicker,
                )
                Spacer(Modifier.height(10.dp))
                OutlinedTextField(
                    value = activeProfile.systemPrompt,
                    onValueChange = { raw ->
                        val clean = raw.take(2000)
                        onUpdateActiveProfile { it.copy(systemPrompt = clean) }
                    },
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text(tr(S.settings_ai_system_prompt_label)) },
                    placeholder = { Text(tr(S.settings_ai_system_prompt_placeholder), fontSize = 11.5.sp) },
                    minLines = 2,
                    maxLines = 4,
                    shape = RoundedCornerShape(14.dp),
                )
            }
        }

        if (endpointAllowed && resolvedModelsResult?.isSuccess == true) {
            val modelsUrl = resolvedModelsResult.getOrNull().orEmpty()
            val chatUrl = remember(endpointTrimmed, activeProfile.protocol, activeProfile.model) {
                resolveProtocolChatPreviewUrl(endpointTrimmed, activeProfile.protocol, activeProfile.model)
            }
            if (modelsUrl.isNotBlank() || chatUrl.isNotBlank()) {
                Spacer(Modifier.height(8.dp))
                if (modelsUrl.isNotBlank()) {
                    Text(
                        text = tr(S.settings_ai_models_endpoint_preview, modelsUrl),
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                        fontFamily = FontFamily.Monospace,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
                if (chatUrl.isNotBlank()) {
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = tr(S.settings_ai_chat_endpoint_preview, chatUrl),
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                        fontFamily = FontFamily.Monospace,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }
        }
    }
}

@Composable
internal fun AiAdvancedRuntimeCard(
    activeProfile: AiAgentProfile,
    expanded: Boolean,
    onToggleExpanded: () -> Unit,
    highlightedItemId: String?,
    onUpdateActiveProfile: ((AiAgentProfile) -> AiAgentProfile) -> Unit,
    onResetDefaults: () -> Unit,
    onRequestClearHistory: () -> Unit,
    historyClearedFeedback: Boolean,
) {
    val p = CohavoraThemeTokens.palette
    val tempFormatted = remember(activeProfile.temperature) {
        String.format(Locale.US, "%.2f", activeProfile.temperature)
    }
    val connectSec = (activeProfile.connectTimeoutMs / 1000).coerceIn(1, 120)
    val idleSec = (activeProfile.idleTimeoutMs / 1000).coerceIn(5, 600)
    val cardHighlighted = highlightedItemId in setOf(
        "ai_advanced_runtime",
        "ai_context_history",
        "ai_clear_history",
        "ai_custom_headers",
        "ai_timeouts",
    )

    AiHighlightCard(
        highlighted = cardHighlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .background(p.surfaceAlt)
                .testTag(CohavoraTestTags.SETTINGS_AI_ADVANCED_TOGGLE)
                .clickable(onClick = onToggleExpanded)
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = tr(S.settings_ai_advanced_title),
                    color = p.text,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.Bold,
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = tr(
                        S.settings_ai_advanced_summary_v3,
                        activeProfile.reasoningEffort.label,
                        activeProfile.maxContextMessages,
                        tempFormatted,
                        connectSec,
                        idleSec,
                    ),
                    color = p.textSub,
                    fontSize = 11.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Icon(
                imageVector = if (expanded) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                contentDescription = null,
                tint = p.textSub,
                modifier = Modifier.size(18.dp),
            )
        }

        if (expanded) {
            Spacer(Modifier.height(10.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.End,
            ) {
                AiActionPillButton(
                    text = tr(S.settings_ai_reset_defaults_btn),
                    icon = Icons.Rounded.Refresh,
                    onClick = onResetDefaults,
                    modifier = Modifier.testTag(CohavoraTestTags.SETTINGS_AI_ADVANCED_RESET_BTN),
                )
            }

            Spacer(Modifier.height(8.dp))

            Text(
                text = tr(S.settings_ai_temperature_label, tempFormatted),
                color = p.text,
                fontSize = 12.sp,
                fontWeight = FontWeight.SemiBold,
            )
            Slider(
                value = activeProfile.temperature.toFloat().coerceIn(0f, 2f),
                onValueChange = { raw ->
                    val rounded = (raw * 20f).roundToInt() / 20.0
                    onUpdateActiveProfile { it.copy(temperature = rounded) }
                },
                valueRange = 0f..2f,
                steps = 39,
                colors = SliderDefaults.colors(
                    thumbColor = p.accent,
                    activeTrackColor = p.accent,
                    inactiveTrackColor = p.surfaceAlt,
                ),
            )
            Text(
                text = tr(S.settings_ai_temperature_hint),
                color = p.textSub,
                fontSize = 11.sp,
                lineHeight = 15.sp,
            )

            Spacer(Modifier.height(10.dp))

            AiHighlightRow(
                highlighted = highlightedItemId == "ai_context_history" || highlightedItemId == "ai_clear_history",
                cornerRadius = 12.dp,
            ) {
                Column(modifier = Modifier.fillMaxWidth()) {
                    Text(
                        text = tr(S.settings_ai_max_context_label, activeProfile.maxContextMessages),
                        color = p.text,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                    )
                    Slider(
                        value = activeProfile.maxContextMessages.toFloat().coerceIn(4f, 40f),
                        onValueChange = { raw ->
                            val rounded = raw.roundToInt().coerceIn(4, 40)
                            onUpdateActiveProfile { it.copy(maxContextMessages = rounded) }
                        },
                        valueRange = 4f..40f,
                        steps = 35,
                        colors = SliderDefaults.colors(
                            thumbColor = p.accent,
                            activeTrackColor = p.accent,
                            inactiveTrackColor = p.surfaceAlt,
                        ),
                    )
                    Text(
                        text = tr(S.settings_ai_max_context_hint),
                        color = p.textSub,
                        fontSize = 11.sp,
                        lineHeight = 15.sp,
                    )
                    Spacer(Modifier.height(6.dp))
                    CohavoraSwitchRow(
                        title = tr(S.settings_ai_persist_history_title),
                        subtitle = tr(S.settings_ai_persist_history_sub),
                        checked = activeProfile.persistHistory,
                        onCheckedChange = { enabled ->
                            onUpdateActiveProfile { it.copy(persistHistory = enabled) }
                        },
                    )
                    Spacer(Modifier.height(6.dp))
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        AiActionPillButton(
                            text = tr(S.settings_ai_clear_history_btn),
                            icon = Icons.Rounded.DeleteOutline,
                            onClick = onRequestClearHistory,
                            dangerStyle = true,
                            modifier = Modifier.testTag(CohavoraTestTags.SETTINGS_AI_CLEAR_HISTORY_BTN),
                        )
                        if (historyClearedFeedback) {
                            Text(
                                text = tr(S.settings_ai_history_cleared_toast),
                                color = p.accent,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.SemiBold,
                            )
                        }
                    }
                }
            }

            Spacer(Modifier.height(10.dp))

            AiCustomHeadersEditor(
                headers = activeProfile.customHeaders,
                profileKey = "chat_${activeProfile.id}",
                onCommitHeaders = { parsed ->
                    onUpdateActiveProfile { it.copy(customHeaders = parsed) }
                },
                highlighted = highlightedItemId == "ai_custom_headers",
            )

            Spacer(Modifier.height(10.dp))

            AiTimeoutsEditor(
                connectTimeoutMs = activeProfile.connectTimeoutMs,
                idleTimeoutMs = activeProfile.idleTimeoutMs,
                profileKey = "chat_timeout_${activeProfile.id}",
                onCommitTimeouts = { connectMs, idleMs ->
                    onUpdateActiveProfile {
                        it.copy(connectTimeoutMs = connectMs, idleTimeoutMs = idleMs)
                    }
                },
                highlighted = highlightedItemId == "ai_timeouts",
            )
        }
    }
}

@Composable
internal fun AiPermissionsCard(
    allowActions: Boolean,
    allowDirectory: Boolean,
    highlightedItemId: String?,
    onToggleActions: (Boolean) -> Unit,
    onToggleDirectory: (Boolean) -> Unit,
    onInfoClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    AiSectionHeaderRow(
        title = tr(S.settings_ai_permissions_section),
        scopeLabel = tr(S.settings_ai_scope_global),
        onInfoClick = onInfoClick,
    )
    CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
        AiHighlightRow(highlighted = highlightedItemId == "ai_allow_actions") {
            CohavoraSwitchRow(
                title = tr(S.settings_ai_allow_actions_title),
                subtitle = tr(S.settings_ai_allow_actions_sub),
                checked = allowActions,
                onCheckedChange = onToggleActions,
            )
        }
        HorizontalDivider(color = p.border)
        AiHighlightRow(highlighted = highlightedItemId == "ai_allow_directory") {
            CohavoraSwitchRow(
                title = tr(S.settings_ai_allow_directory_title),
                subtitle = tr(S.settings_ai_allow_directory_sub),
                checked = allowDirectory,
                onCheckedChange = onToggleDirectory,
            )
        }
    }
}

@Composable
internal fun AiVoiceModeCard(
    voiceInputMode: AiVoiceInputMode,
    speechSourceMode: AiSpeechSourceMode,
    highlighted: Boolean,
    onSelectMode: (AiVoiceInputMode) -> Unit,
    onInfoClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val sysSpeechCap = remember(context) {
        VoiceInputSupport.probeSystemSpeechCapability(context)
    }
    val (capRef, capTone) = when (sysSpeechCap) {
        SystemSpeechCapability.Standard -> S.settings_ai_voice_sys_ready to BadgeTone.Success
        SystemSpeechCapability.OnDevice -> S.settings_ai_voice_sys_ondevice to BadgeTone.Success
        SystemSpeechCapability.Unavailable -> S.settings_ai_voice_sys_unavailable to BadgeTone.Warning
    }
    val scopeRef = when {
        voiceInputMode == AiVoiceInputMode.System -> S.settings_ai_scope_system_speech
        speechSourceMode == AiSpeechSourceMode.CustomProfile -> S.settings_ai_scope_speech_profile
        else -> S.settings_ai_scope_follow_chat
    }

    AiSectionHeaderRow(
        title = tr(S.settings_ai_voice_section),
        scopeLabel = tr(scopeRef),
        onInfoClick = onInfoClick,
    )
    AiHighlightCard(
        highlighted = highlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Text(
                text = tr(S.settings_ai_voice_mode_label),
                color = p.text,
                fontSize = 13.5.sp,
                fontWeight = FontWeight.SemiBold,
                modifier = Modifier.weight(1f),
            )
            Spacer(Modifier.width(8.dp))
            StatusBadgePill(text = tr(capRef), tone = capTone)
        }
        Spacer(Modifier.height(4.dp))
        Text(
            text = tr(S.settings_ai_voice_mode_sub),
            color = p.textSub,
            fontSize = 11.5.sp,
            lineHeight = 16.sp,
        )
        Spacer(Modifier.height(10.dp))
        AiSegmentedChoiceRow(
            options = AiVoiceInputMode.entries,
            selected = voiceInputMode,
            labelOf = { it.label },
            onSelect = onSelectMode,
        )
    }
}

@Composable
internal fun <T> AiSegmentedChoiceRow(
    options: List<T>,
    selected: T,
    labelOf: (T) -> String,
    tagOf: ((T) -> String)? = null,
    onSelect: (T) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(12.dp),
        color = p.surfaceAlt,
        border = BorderStroke(1.dp, p.border),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(3.dp),
            horizontalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            options.forEach { option ->
                val active = option == selected
                val tag = tagOf?.invoke(option)
                Surface(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(9.dp))
                        .let { if (tag != null) it.testTag(tag) else it }
                        .clickable { onSelect(option) },
                    shape = RoundedCornerShape(9.dp),
                    color = if (active) p.accent else Color.Transparent,
                ) {
                    Text(
                        text = labelOf(option),
                        color = if (active) p.onAccent else p.textSub,
                        fontSize = 12.sp,
                        fontWeight = if (active) FontWeight.Bold else FontWeight.Medium,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.padding(horizontal = 6.dp, vertical = 7.dp),
                        textAlign = TextAlign.Center,
                    )
                }
            }
        }
    }
}

internal fun inferDefaultSpeechModelForEndpoint(rawEndpoint: String): String {
    val clean = rawEndpoint.trim()
    if (clean.isEmpty()) return "whisper-1"
    return VoiceInputSupport.inferDefaultSpeechModel(clean)
}

@Composable
private fun AiSpeechModelComboField(
    modelValue: String,
    inferredDefaultModel: String,
    fetchingSpeechModels: Boolean,
    fetchedSpeechModels: List<String>,
    hasFetchedSpeechModels: Boolean,
    speechModelFetchError: String?,
    onModelChange: (String) -> Unit,
    onOpenModelPicker: () -> Unit,
    onRefreshModels: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        OutlinedTextField(
            value = modelValue,
            onValueChange = { raw ->
                onModelChange(raw.take(160))
            },
            modifier = Modifier.weight(1f),
            label = {
                Text(
                    text = tr(S.settings_ai_voice_model_label),
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            },
            placeholder = {
                Text(
                    text = tr(S.settings_ai_speech_model_auto_placeholder, inferredDefaultModel),
                    fontSize = 11.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            },
            trailingIcon = {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    if (modelValue.isNotEmpty()) {
                        IconButton(
                            onClick = { onModelChange("") },
                            modifier = Modifier.size(32.dp),
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.Close,
                                contentDescription = tr(S.settings_ai_clear_text_cd),
                                tint = p.textSub,
                                modifier = Modifier.size(17.dp),
                            )
                        }
                    }
                    IconButton(
                        onClick = onOpenModelPicker,
                        modifier = Modifier.size(34.dp),
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.ExpandMore,
                            contentDescription = tr(S.settings_ai_speech_model_open_picker_cd),
                            tint = p.accent,
                            modifier = Modifier.size(20.dp),
                        )
                    }
                }
            },
            singleLine = true,
            shape = RoundedCornerShape(14.dp),
        )
        OutlinedButton(
            onClick = onRefreshModels,
            enabled = !fetchingSpeechModels,
            modifier = Modifier
                .padding(top = 6.dp)
                .height(48.dp)
                .testTag(CohavoraTestTags.SETTINGS_AI_SPEECH_FETCH_MODELS_BTN),
            shape = RoundedCornerShape(12.dp),
            border = BorderStroke(1.dp, p.accent),
            colors = ButtonDefaults.outlinedButtonColors(
                containerColor = p.accentSoft,
                contentColor = p.accent,
                disabledContainerColor = p.surfaceAlt,
                disabledContentColor = p.textMuted,
            ),
            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 0.dp),
        ) {
            Icon(
                imageVector = Icons.Rounded.Refresh,
                contentDescription = null,
                modifier = Modifier.size(15.dp),
            )
            Spacer(Modifier.width(4.dp))
            Text(
                text = tr(if (fetchingSpeechModels) S.settings_ai_fetching_btn else S.settings_ai_speech_refresh_btn),
                fontWeight = FontWeight.Bold,
                fontSize = 12.sp,
                maxLines = 1,
            )
        }
    }

    if (fetchingSpeechModels) {
        Spacer(Modifier.height(6.dp))
        LinearProgressIndicator(
            modifier = Modifier
                .fillMaxWidth()
                .height(3.dp)
                .clip(RoundedCornerShape(999.dp)),
            color = p.accent,
            trackColor = p.surfaceAlt,
        )
        Spacer(Modifier.height(4.dp))
        Text(
            text = tr(S.settings_ai_speech_fetching_progress),
            color = p.accent,
            fontSize = 11.5.sp,
        )
    } else if (!speechModelFetchError.isNullOrBlank()) {
        Spacer(Modifier.height(6.dp))
        Text(
            text = speechModelFetchError,
            color = p.danger,
            fontSize = 11.5.sp,
            lineHeight = 16.sp,
        )
    } else if (hasFetchedSpeechModels) {
        Spacer(Modifier.height(6.dp))
        Text(
            text = if (fetchedSpeechModels.isNotEmpty()) {
                tr(S.settings_ai_speech_fetch_count_hint, fetchedSpeechModels.size)
            } else {
                tr(S.settings_ai_speech_fetch_empty_hint)
            },
            color = p.textSub,
            fontSize = 11.5.sp,
            lineHeight = 16.sp,
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun AiSpeechSourceCard(
    settings: AppSettingsState,
    activeChatProfile: AiAgentProfile,
    activeSpeechProfile: AiSpeechProfile,
    speechProfiles: List<AiSpeechProfile>,
    chatHasSavedKey: Boolean,
    savedChatKey: String,
    draftChatKey: String = "",
    draftSpeechKey: String,
    onDraftSpeechKeyChange: (String) -> Unit,
    savedSpeechKey: String,
    speechHasSavedKey: Boolean,
    speechKeyPersisted: Boolean,
    showSpeechKey: Boolean,
    onToggleShowSpeechKey: () -> Unit,
    voiceProbeResult: CopilotProbeResultUi,
    fetchingSpeechModels: Boolean,
    fetchedSpeechModels: List<String>,
    hasFetchedSpeechModels: Boolean,
    speechModelFetchError: String?,
    highlighted: Boolean,
    onSetSourceMode: (AiSpeechSourceMode) -> Unit,
    onOpenSpeechProfilePicker: () -> Unit,
    onCreateSpeechProfileClick: () -> Unit,
    onDuplicateSpeechProfileClick: () -> Unit,
    onDeleteSpeechProfileClick: () -> Unit,
    onOpenVoicePresetPicker: () -> Unit,
    onOpenSpeechModelPicker: () -> Unit,
    onRefreshSpeechModels: () -> Unit,
    onSaveSpeechProfile: (AiSpeechProfile) -> Unit,
    onSaveSpeechKey: (String) -> Unit,
    onClearSpeechKey: () -> Unit,
    onChangeSpeechKeyStoragePolicy: (AiKeyStoragePolicy) -> Unit,
    onProbeSpeech: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val sourceMode = settings.aiSpeechSourceMode

    AiSectionHeaderRow(
        title = tr(S.settings_ai_speech_source_section),
        scopeLabel = tr(
            if (sourceMode == AiSpeechSourceMode.CustomProfile) S.settings_ai_scope_speech_profile
            else S.settings_ai_scope_follow_chat
        ),
        trailing = {
            OutlinedButton(
                onClick = onProbeSpeech,
                enabled = !voiceProbeResult.probing && settings.aiVoiceInputMode != AiVoiceInputMode.System,
                modifier = Modifier
                    .height(32.dp)
                    .testTag(AiLocalTestTags.AI_SPEECH_PROBE_BTN),
                shape = RoundedCornerShape(999.dp),
                border = BorderStroke(1.dp, p.accent),
                colors = ButtonDefaults.outlinedButtonColors(
                    containerColor = p.accentSoft,
                    contentColor = p.accent,
                    disabledContainerColor = p.surfaceAlt,
                    disabledContentColor = p.textMuted,
                ),
                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 0.dp),
            ) {
                Text(
                    text = tr(if (voiceProbeResult.probing) S.settings_ai_voice_probing_btn else S.settings_ai_voice_probe_btn),
                    fontSize = 11.5.sp,
                    fontWeight = FontWeight.Bold,
                    maxLines = 1,
                )
            }
        },
    )

    AiHighlightCard(
        highlighted = highlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        if (settings.aiVoiceInputMode == AiVoiceInputMode.System) {
            Text(
                text = tr(S.settings_ai_speech_system_inactive_note),
                color = p.warning,
                fontSize = 11.5.sp,
                lineHeight = 16.sp,
            )
            Spacer(Modifier.height(8.dp))
        }

        AiSegmentedChoiceRow(
            options = AiSpeechSourceMode.entries,
            selected = sourceMode,
            labelOf = { it.label },
            tagOf = { mode ->
                when (mode) {
                    AiSpeechSourceMode.FollowChat -> CohavoraTestTags.SETTINGS_AI_SPEECH_SOURCE_FOLLOW
                    AiSpeechSourceMode.CustomProfile -> CohavoraTestTags.SETTINGS_AI_SPEECH_SOURCE_CUSTOM
                }
            },
            onSelect = onSetSourceMode,
        )
        Spacer(Modifier.height(4.dp))
        Text(
            text = tr(
                if (sourceMode == AiSpeechSourceMode.FollowChat) S.settings_ai_speech_source_follow_sub
                else S.settings_ai_speech_source_custom_sub
            ),
            color = p.textSub,
            fontSize = 11.5.sp,
            lineHeight = 16.sp,
        )

        Spacer(Modifier.height(10.dp))

        if (sourceMode == AiSpeechSourceMode.FollowChat) {
            val chatEp = activeChatProfile.endpoint.trim()
            val speechPlanResult = remember(chatEp, activeSpeechProfile.model) {
                if (chatEp.isEmpty()) null
                else runCatching {
                    VoiceInputSupport.resolveSpeechEndpointPlan(
                        endpoint = chatEp,
                        model = activeSpeechProfile.model,
                        usedCustomEndpoint = false,
                    )
                }
            }
            val speechPlan = speechPlanResult?.getOrNull()
            val transUrl = speechPlan?.resolvedUrl.orEmpty()
            val isLoopback = isLoopbackAiEndpoint(chatEp)
            val placeholderModel = remember(chatEp) {
                if (chatEp.isNotEmpty()) VoiceInputSupport.inferDefaultSpeechModel(chatEp)
                else "whisper-1"
            }

            CohavoraCard(
                containerColor = p.surfaceAlt,
                borderColor = p.border,
                cornerRadius = 14.dp,
                contentPadding = PaddingValues(12.dp),
            ) {
                Text(
                    text = tr(S.settings_ai_speech_inherited_card_title, activeChatProfile.displayName),
                    color = p.text,
                    fontSize = 13.sp,
                    fontWeight = FontWeight.Bold,
                )
                Spacer(Modifier.height(4.dp))
                when {
                    chatEp.isEmpty() -> Text(
                        text = tr(S.settings_ai_speech_inherited_unset),
                        color = p.warning,
                        fontSize = 11.5.sp,
                    )
                    speechPlanResult?.isFailure == true -> Text(
                        text = speechPlanResult.exceptionOrNull()?.message?.takeIf { it.isNotBlank() }
                            ?: tr(S.settings_ai_invalid_url_hint),
                        color = p.danger,
                        fontSize = 11.5.sp,
                    )
                    else -> {
                        Text(
                            text = tr(S.settings_ai_speech_inherited_endpoint, transUrl),
                            color = p.textSub,
                            fontSize = 11.sp,
                            fontFamily = FontFamily.Monospace,
                            maxLines = 2,
                            overflow = TextOverflow.Ellipsis,
                        )
                        val unsupportedWarn = speechPlan?.unsupportedReason
                        if (!unsupportedWarn.isNullOrBlank()) {
                            Spacer(Modifier.height(4.dp))
                            Text(
                                text = unsupportedWarn,
                                color = p.warning,
                                fontSize = 11.5.sp,
                                lineHeight = 16.sp,
                            )
                        }
                    }
                }
                Spacer(Modifier.height(4.dp))
                val hasEffectiveChatKey = hasEffectiveInheritedChatKey(
                    chatHasSavedKey = chatHasSavedKey,
                    savedChatKey = savedChatKey,
                    draftChatKey = draftChatKey,
                )
                val keyStatusRef = when {
                    hasEffectiveChatKey -> S.settings_ai_speech_inherited_key_ok
                    isLoopback -> S.settings_ai_speech_inherited_key_loopback
                    else -> S.settings_ai_speech_inherited_key_missing
                }
                Text(
                    text = tr(keyStatusRef),
                    color = if (hasEffectiveChatKey || isLoopback) p.textSub else p.warning,
                    fontSize = 11.5.sp,
                )
            }

            Spacer(Modifier.height(10.dp))

            AiSpeechModelComboField(
                modelValue = activeSpeechProfile.model,
                inferredDefaultModel = placeholderModel,
                fetchingSpeechModels = fetchingSpeechModels,
                fetchedSpeechModels = fetchedSpeechModels,
                hasFetchedSpeechModels = hasFetchedSpeechModels,
                speechModelFetchError = speechModelFetchError,
                onModelChange = { updatedModel ->
                    onSaveSpeechProfile(activeSpeechProfile.copy(model = updatedModel))
                },
                onOpenModelPicker = onOpenSpeechModelPicker,
                onRefreshModels = onRefreshSpeechModels,
            )
        } else {
            val speechEpTrimmed = activeSpeechProfile.endpoint.trim()
            val resolvedPlanResult = remember(speechEpTrimmed, activeSpeechProfile.model) {
                if (speechEpTrimmed.isEmpty()) null
                else runCatching {
                    VoiceInputSupport.resolveSpeechEndpointPlan(
                        endpoint = speechEpTrimmed,
                        model = activeSpeechProfile.model,
                        usedCustomEndpoint = true,
                    )
                }
            }
            val resolvedSpeechPlan = resolvedPlanResult?.getOrNull()
            val endpointAllowed = remember(speechEpTrimmed) {
                speechEpTrimmed.isEmpty() || AiModelCapabilitiesResolver.isAllowedSpeechEndpointUri(speechEpTrimmed)
            }
            val sameOrigin = remember(speechEpTrimmed, activeChatProfile.endpoint) {
                speechEpTrimmed.isNotEmpty() &&
                    activeChatProfile.endpoint.isNotBlank() &&
                    AiModelCapabilitiesResolver.isSameSpeechOrigin(speechEpTrimmed, activeChatProfile.endpoint)
            }
            val effectiveSpeechKey = draftSpeechKey.trim().ifBlank { savedSpeechKey.trim() }
            val mismatch = remember(speechEpTrimmed, effectiveSpeechKey) {
                if (speechEpTrimmed.isEmpty() || effectiveSpeechKey.isEmpty()) AiKeyEndpointMismatch()
                else AiModelCapabilitiesResolver.detectKeyEndpointMismatch(speechEpTrimmed, effectiveSpeechKey)
            }
            val matchedVoicePreset = remember(speechEpTrimmed, activeSpeechProfile.model) {
                AiProviderPresets.matchVoiceProviderPreset(speechEpTrimmed, activeSpeechProfile.model)
            }
            val modelPlaceholder = remember(speechEpTrimmed) {
                if (speechEpTrimmed.isNotEmpty()) VoiceInputSupport.inferDefaultSpeechModel(speechEpTrimmed) else "whisper-1"
            }

            Surface(
                modifier = Modifier.fillMaxWidth(),
                shape = RoundedCornerShape(14.dp),
                color = p.surfaceAlt,
                border = BorderStroke(1.dp, p.border),
            ) {
                Column(modifier = Modifier.padding(12.dp)) {
                    Text(
                        text = tr(S.settings_ai_speech_profiles_label),
                        color = p.textMuted,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                    )
                    Spacer(Modifier.height(6.dp))
                    AiProfileToolbarBody(
                        displayName = activeSpeechProfile.displayName,
                        subtitle = activeSpeechProfile.model.trim().ifBlank { modelPlaceholder },
                        profileCount = speechProfiles.size,
                        maxProfiles = AiSpeechProfile.MAX_SPEECH_PROFILES,
                        addBtnTag = AiLocalTestTags.AI_SPEECH_PROFILE_ADD_BTN,
                        duplicateBtnTag = AiLocalTestTags.AI_SPEECH_PROFILE_DUPLICATE_BTN,
                        deleteBtnTag = AiLocalTestTags.AI_SPEECH_PROFILE_DELETE_BTN,
                        onOpenPicker = onOpenSpeechProfilePicker,
                        onCreateClick = onCreateSpeechProfileClick,
                        onDuplicateClick = onDuplicateSpeechProfileClick,
                        onDeleteClick = onDeleteSpeechProfileClick,
                    )
                }
            }

            Spacer(Modifier.height(10.dp))

            AiSelectorRowCard(
                label = tr(S.settings_ai_voice_preset_label),
                value = matchedVoicePreset?.title ?: tr(S.settings_ai_voice_preset_custom),
                subtitle = matchedVoicePreset?.subtitle ?: tr(S.settings_ai_voice_preset_custom_sub),
                pillText = tr(S.settings_select_btn),
                onClick = onOpenVoicePresetPicker,
            )

            Spacer(Modifier.height(10.dp))

            OutlinedTextField(
                value = activeSpeechProfile.name,
                onValueChange = { raw ->
                    onSaveSpeechProfile(activeSpeechProfile.copy(name = raw.take(64)))
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_profile_name_label)) },
                placeholder = { Text(activeSpeechProfile.displayName, fontSize = 12.sp) },
                singleLine = true,
                shape = RoundedCornerShape(14.dp),
            )

            Spacer(Modifier.height(10.dp))

            OutlinedTextField(
                value = activeSpeechProfile.endpoint,
                onValueChange = { raw ->
                    onSaveSpeechProfile(activeSpeechProfile.copy(endpoint = raw.take(2048)))
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_voice_endpoint_label)) },
                placeholder = { Text("https://api.openai.com/v1", fontSize = 12.sp) },
                trailingIcon = {
                    Row(verticalAlignment = Alignment.CenterVertically) {
                        IconButton(onClick = {
                            val pasted = readAiClipboardPlainText(context)
                            if (pasted.isNotEmpty()) {
                                onSaveSpeechProfile(activeSpeechProfile.copy(endpoint = pasted.take(2048)))
                            }
                        }) {
                            Icon(
                                imageVector = Icons.Rounded.ContentPaste,
                                contentDescription = tr(S.settings_ai_paste_url_cd),
                                tint = p.accent,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                        if (activeSpeechProfile.endpoint.isNotEmpty()) {
                            IconButton(onClick = { onSaveSpeechProfile(activeSpeechProfile.copy(endpoint = "")) }) {
                                Icon(
                                    imageVector = Icons.Rounded.Close,
                                    contentDescription = tr(S.settings_ai_clear_text_cd),
                                    tint = p.textSub,
                                    modifier = Modifier.size(18.dp),
                                )
                            }
                        }
                    }
                },
                singleLine = true,
                shape = RoundedCornerShape(14.dp),
            )
            if (speechEpTrimmed.isNotEmpty() && (!endpointAllowed || resolvedPlanResult?.isFailure == true)) {
                Spacer(Modifier.height(4.dp))
                val errMsg = resolvedPlanResult?.exceptionOrNull()?.message?.takeIf { it.isNotBlank() }
                    ?: tr(S.settings_ai_invalid_url_hint)
                Text(errMsg, color = p.danger, fontSize = 11.5.sp, lineHeight = 16.sp)
            } else {
                val customUnsupportedWarn = resolvedSpeechPlan?.unsupportedReason
                if (!customUnsupportedWarn.isNullOrBlank()) {
                    Spacer(Modifier.height(4.dp))
                    Text(customUnsupportedWarn, color = p.warning, fontSize = 11.5.sp, lineHeight = 16.sp)
                }
                if (sameOrigin) {
                    Spacer(Modifier.height(6.dp))
                    CohavoraCard(
                        containerColor = p.warningSoft,
                        borderColor = p.warning,
                        cornerRadius = 12.dp,
                        contentPadding = PaddingValues(10.dp),
                    ) {
                        Text(
                            text = tr(S.settings_ai_speech_same_origin_warn),
                            color = p.text,
                            fontSize = 11.5.sp,
                            lineHeight = 16.sp,
                        )
                    }
                }
            }

            Spacer(Modifier.height(10.dp))

            AiSecretKeyEditor(
                draftKey = draftSpeechKey,
                onDraftKeyChange = onDraftSpeechKeyChange,
                hasSavedKey = speechHasSavedKey,
                keyPersisted = speechKeyPersisted,
                keyStoragePolicy = activeSpeechProfile.keyStoragePolicy,
                showKey = showSpeechKey,
                onToggleShowKey = onToggleShowSpeechKey,
                onSaveKey = onSaveSpeechKey,
                onClearKey = onClearSpeechKey,
                onChangeKeyStoragePolicy = { next ->
                    onChangeSpeechKeyStoragePolicy(next)
                    onSaveSpeechProfile(activeSpeechProfile.copy(keyStoragePolicy = next))
                },
                saveBtnTag = AiLocalTestTags.AI_SPEECH_KEY_SAVE_BTN,
                clearBtnTag = AiLocalTestTags.AI_SPEECH_KEY_CLEAR_BTN,
                keyLabel = tr(S.settings_ai_voice_key_label),
            )

            AiMismatchWarningBanner(
                mismatch = mismatch,
                onSwitchEndpoint = { suggested ->
                    onSaveSpeechProfile(activeSpeechProfile.copy(endpoint = suggested))
                },
            )

            Spacer(Modifier.height(10.dp))

            AiSpeechModelComboField(
                modelValue = activeSpeechProfile.model,
                inferredDefaultModel = modelPlaceholder,
                fetchingSpeechModels = fetchingSpeechModels,
                fetchedSpeechModels = fetchedSpeechModels,
                hasFetchedSpeechModels = hasFetchedSpeechModels,
                speechModelFetchError = speechModelFetchError,
                onModelChange = { updatedModel ->
                    onSaveSpeechProfile(activeSpeechProfile.copy(model = updatedModel))
                },
                onOpenModelPicker = onOpenSpeechModelPicker,
                onRefreshModels = onRefreshSpeechModels,
            )
        }

        AiProbeResultBanner(
            result = voiceProbeResult,
            probingText = tr(S.settings_ai_voice_probe_in_progress),
            successText = if (voiceProbeResult.success == true) {
                tr(S.settings_ai_voice_probe_success, voiceProbeResult.latencyMs)
            } else {
                tr(S.settings_ai_voice_probe_failed, voiceProbeResult.latencyMs)
            },
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun AiSpeechAdvancedCard(
    settings: AppSettingsState,
    activeSpeechProfile: AiSpeechProfile,
    expanded: Boolean,
    onToggleExpanded: () -> Unit,
    highlightedItemId: String?,
    onSetVadConfig: (autoSegment: Boolean, thresholdDb: Int, silenceCommitMs: Int) -> Unit,
    onSetLanguageAndPrompt: (language: String, prompt: String) -> Unit,
    onSaveSpeechProfile: (AiSpeechProfile) -> Unit,
    onResetDefaults: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val currentLanguage = if (settings.aiSpeechSourceMode == AiSpeechSourceMode.CustomProfile) {
        activeSpeechProfile.language
    } else {
        settings.aiVoiceInputLanguage
    }
    val currentPrompt = if (settings.aiSpeechSourceMode == AiSpeechSourceMode.CustomProfile) {
        activeSpeechProfile.prompt
    } else {
        settings.aiVoiceInputPrompt
    }
    val idleSec = (activeSpeechProfile.idleTimeoutMs / 1000).coerceIn(5, 600)
    val langSummary = if (currentLanguage.isBlank() || currentLanguage.equals("auto", ignoreCase = true)) {
        tr(S.settings_ai_speech_lang_auto)
    } else {
        currentLanguage
    }
    val vadSummary = if (settings.aiVadAutoSegment) {
        tr(S.settings_ai_speech_vad_on_short, settings.aiVadThresholdDb, settings.aiVadSilenceCommitMs)
    } else {
        tr(S.settings_ai_speech_vad_off_short)
    }
    val cardHighlighted = highlightedItemId in setOf(
        "ai_vad_segmentation",
        "ai_speech_language",
        "ai_speech_advanced",
    )

    AiHighlightCard(
        highlighted = cardHighlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .background(p.surfaceAlt)
                .testTag(CohavoraTestTags.SETTINGS_AI_SPEECH_ADVANCED_TOGGLE)
                .clickable(onClick = onToggleExpanded)
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = tr(S.settings_ai_speech_advanced_title),
                    color = p.text,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.Bold,
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = tr(S.settings_ai_speech_advanced_summary, langSummary, vadSummary, idleSec),
                    color = p.textSub,
                    fontSize = 11.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Icon(
                imageVector = if (expanded) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                contentDescription = null,
                tint = p.textSub,
                modifier = Modifier.size(18.dp),
            )
        }

        if (expanded) {
            Spacer(Modifier.height(10.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.End,
            ) {
                AiActionPillButton(
                    text = tr(S.settings_ai_reset_defaults_btn),
                    icon = Icons.Rounded.Refresh,
                    onClick = onResetDefaults,
                    modifier = Modifier.testTag(AiLocalTestTags.AI_SPEECH_ADVANCED_RESET_BTN),
                )
            }

            Spacer(Modifier.height(8.dp))

            AiHighlightRow(
                highlighted = highlightedItemId == "ai_speech_language",
                cornerRadius = 14.dp,
            ) {
                Column(modifier = Modifier.fillMaxWidth()) {
                    Text(
                        text = tr(S.settings_ai_speech_lang_label),
                        color = p.text,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                    )
                    Spacer(Modifier.height(6.dp))
                    val presetLangs = listOf(
                        "auto" to tr(S.settings_ai_speech_lang_auto),
                        "zh" to tr(S.settings_ai_lang_zh),
                        "en" to tr(S.settings_ai_lang_en),
                        "ja" to tr(S.settings_ai_lang_ja),
                        "ko" to tr(S.settings_ai_lang_ko),
                    )
                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        presetLangs.forEach { (code, label) ->
                            val selected = currentLanguage.trim().equals(code, ignoreCase = true)
                            Surface(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .clickable { onSetLanguageAndPrompt(code, currentPrompt) },
                                shape = RoundedCornerShape(999.dp),
                                color = if (selected) p.accent else p.surfaceAlt,
                                border = BorderStroke(1.dp, if (selected) p.accent else p.border),
                            ) {
                                Text(
                                    text = label,
                                    color = if (selected) p.onAccent else p.textSub,
                                    fontSize = 11.5.sp,
                                    fontWeight = FontWeight.SemiBold,
                                    modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                                )
                            }
                        }
                    }
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = currentLanguage,
                        onValueChange = { raw ->
                            onSetLanguageAndPrompt(raw.take(24), currentPrompt)
                        },
                        modifier = Modifier.fillMaxWidth(),
                        label = { Text(tr(S.settings_ai_speech_lang_label)) },
                        placeholder = { Text(tr(S.settings_ai_speech_lang_placeholder), fontSize = 11.5.sp) },
                        singleLine = true,
                        shape = RoundedCornerShape(14.dp),
                    )
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = currentPrompt,
                        onValueChange = { raw ->
                            onSetLanguageAndPrompt(currentLanguage, raw.take(500))
                        },
                        modifier = Modifier.fillMaxWidth(),
                        label = { Text(tr(S.settings_ai_speech_prompt_label)) },
                        placeholder = { Text(tr(S.settings_ai_speech_prompt_placeholder), fontSize = 11.5.sp) },
                        minLines = 1,
                        maxLines = 3,
                        shape = RoundedCornerShape(14.dp),
                    )
                }
            }

            Spacer(Modifier.height(10.dp))

            AiHighlightRow(
                highlighted = highlightedItemId == "ai_vad_segmentation",
                cornerRadius = 14.dp,
            ) {
                Column(modifier = Modifier.fillMaxWidth()) {
                    CohavoraSwitchRow(
                        title = tr(S.settings_ai_vad_title),
                        subtitle = tr(S.settings_ai_vad_sub),
                        checked = settings.aiVadAutoSegment,
                        onCheckedChange = { enabled ->
                            onSetVadConfig(enabled, settings.aiVadThresholdDb, settings.aiVadSilenceCommitMs)
                        },
                        switchTag = CohavoraTestTags.SETTINGS_AI_VAD_SWITCH,
                    )
                    Spacer(Modifier.height(6.dp))
                    Text(
                        text = tr(S.settings_ai_vad_threshold_label, settings.aiVadThresholdDb),
                        color = p.text,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                    )
                    Slider(
                        value = settings.aiVadThresholdDb.toFloat().coerceIn(-70f, -15f),
                        onValueChange = { raw ->
                            val db = raw.roundToInt().coerceIn(-70, -15)
                            onSetVadConfig(settings.aiVadAutoSegment, db, settings.aiVadSilenceCommitMs)
                        },
                        valueRange = -70f..-15f,
                        steps = 54,
                        enabled = settings.aiVadAutoSegment,
                        colors = SliderDefaults.colors(
                            thumbColor = p.accent,
                            activeTrackColor = p.accent,
                            inactiveTrackColor = p.surfaceAlt,
                        ),
                    )
                    Text(
                        text = tr(S.settings_ai_vad_threshold_hint),
                        color = p.textSub,
                        fontSize = 11.sp,
                        lineHeight = 15.sp,
                    )

                    Spacer(Modifier.height(8.dp))
                    Text(
                        text = tr(S.settings_ai_vad_silence_label, settings.aiVadSilenceCommitMs),
                        color = p.text,
                        fontSize = 12.sp,
                        fontWeight = FontWeight.SemiBold,
                    )
                    Slider(
                        value = settings.aiVadSilenceCommitMs.toFloat().coerceIn(200f, 3000f),
                        onValueChange = { raw ->
                            val snapped = ((raw / 50f).roundToInt() * 50).coerceIn(200, 3000)
                            onSetVadConfig(settings.aiVadAutoSegment, settings.aiVadThresholdDb, snapped)
                        },
                        valueRange = 200f..3000f,
                        steps = 55,
                        enabled = settings.aiVadAutoSegment,
                        colors = SliderDefaults.colors(
                            thumbColor = p.accent,
                            activeTrackColor = p.accent,
                            inactiveTrackColor = p.surfaceAlt,
                        ),
                    )
                    Text(
                        text = tr(S.settings_ai_vad_silence_hint),
                        color = p.textSub,
                        fontSize = 11.sp,
                        lineHeight = 15.sp,
                    )
                }
            }

            if (settings.aiSpeechSourceMode == AiSpeechSourceMode.CustomProfile) {
                Spacer(Modifier.height(10.dp))
                AiCustomHeadersEditor(
                    headers = activeSpeechProfile.customHeaders,
                    profileKey = "speech_${activeSpeechProfile.id}",
                    onCommitHeaders = { parsed ->
                        onSaveSpeechProfile(activeSpeechProfile.copy(customHeaders = parsed))
                    },
                    highlighted = highlightedItemId == "ai_speech_advanced",
                )
                Spacer(Modifier.height(10.dp))
                AiTimeoutsEditor(
                    connectTimeoutMs = activeSpeechProfile.connectTimeoutMs,
                    idleTimeoutMs = activeSpeechProfile.idleTimeoutMs,
                    profileKey = "speech_timeout_${activeSpeechProfile.id}",
                    onCommitTimeouts = { connectMs, idleMs ->
                        onSaveSpeechProfile(
                            activeSpeechProfile.copy(
                                connectTimeoutMs = connectMs,
                                idleTimeoutMs = idleMs,
                            )
                        )
                    },
                    highlighted = highlightedItemId == "ai_speech_advanced",
                )
            }
        }
    }
}

@Composable
internal fun AiChatModeCard(
    chatMode: AiChatMode,
    highlighted: Boolean,
    onSelectMode: (AiChatMode) -> Unit,
    onInfoClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    AiSectionHeaderRow(
        title = tr(S.settings_ai_chat_mode_section),
        scopeLabel = tr(S.settings_ai_scope_conversation),
        onInfoClick = onInfoClick,
    )
    AiHighlightCard(
        highlighted = highlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        AiSegmentedChoiceRow(
            options = AiChatMode.entries,
            selected = chatMode,
            labelOf = { it.label },
            onSelect = onSelectMode,
        )
        Spacer(Modifier.height(6.dp))
        Text(
            text = tr(
                if (chatMode == AiChatMode.Agent) S.settings_ai_chat_mode_agent_desc
                else S.settings_ai_chat_mode_ask_desc
            ),
            color = p.textSub,
            fontSize = 11.5.sp,
            lineHeight = 16.sp,
        )
    }
}

@Composable
internal fun AiCopilotTogglesCard(
    settings: AppSettingsState,
    highlightedItemId: String?,
    onUpdateSettings: ((AppSettingsState) -> AppSettingsState) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    AiSectionHeaderRow(title = tr(S.settings_copilot_section))
    CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
        AiHighlightRow(highlighted = highlightedItemId == "copilot_captions") {
            CohavoraSwitchRow(
                tr(S.settings_copilot_captions_title),
                tr(S.settings_copilot_captions_sub),
                settings.copilotAutoCaptions,
                { v -> onUpdateSettings { it.copy(copilotAutoCaptions = v) } },
            )
        }
        HorizontalDivider(color = p.border)
        AiHighlightRow(highlighted = highlightedItemId == "copilot_translate") {
            CohavoraSwitchRow(
                tr(S.settings_copilot_translate_title),
                tr(S.settings_copilot_translate_sub),
                settings.copilotTranslate,
                { v -> onUpdateSettings { it.copy(copilotTranslate = v) } },
            )
        }
        HorizontalDivider(color = p.border)
        AiHighlightRow(highlighted = highlightedItemId == "copilot_minutes") {
            CohavoraSwitchRow(
                tr(S.settings_copilot_minutes_title),
                tr(S.settings_copilot_minutes_sub),
                settings.copilotAutoMinutes,
                { v -> onUpdateSettings { it.copy(copilotAutoMinutes = v) } },
            )
        }
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun AiLiveTranslationCard(
    settings: AppSettingsState,
    highlighted: Boolean,
    highlightWorkingMode: Boolean = false,
    onSetCaptionDisplayMode: (AiCaptionDisplayMode) -> Unit,
    onUpdateTranslationConfig: (
        targetLanguage: String,
        workingMode: AiTranslationWorkingMode,
        preferRoomAgent: Boolean,
        includeLocalMic: Boolean,
    ) -> Unit,
    onInfoClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val currentMode = settings.aiTranslationWorkingMode
    val derivedPreferRoomAgent = currentMode == AiTranslationWorkingMode.RoomAgentIfAvailable
    AiSectionHeaderRow(
        title = tr(S.settings_ai_translation_section),
        scopeLabel = tr(S.settings_ai_scope_global),
        onInfoClick = onInfoClick,
    )
    AiHighlightCard(
        highlighted = highlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        Text(
            text = tr(S.settings_ai_caption_style_label),
            color = p.text,
            fontSize = 12.sp,
            fontWeight = FontWeight.SemiBold,
        )
        Spacer(Modifier.height(6.dp))
        AiSegmentedChoiceRow(
            options = AiCaptionDisplayMode.entries,
            selected = settings.aiCaptionDisplayMode,
            labelOf = { it.label },
            onSelect = onSetCaptionDisplayMode,
        )

        Spacer(Modifier.height(10.dp))

        Text(
            text = tr(S.settings_ai_translation_lang_label),
            color = p.text,
            fontSize = 12.sp,
            fontWeight = FontWeight.SemiBold,
        )
        Spacer(Modifier.height(6.dp))
        val targetLangPresets = listOf(
            "zh" to tr(S.settings_ai_lang_zh),
            "en" to tr(S.settings_ai_lang_en),
            "ja" to tr(S.settings_ai_lang_ja),
            "ko" to tr(S.settings_ai_lang_ko),
        )
        FlowRow(
            horizontalArrangement = Arrangement.spacedBy(6.dp),
            verticalArrangement = Arrangement.spacedBy(6.dp),
        ) {
            targetLangPresets.forEach { (code, label) ->
                val selected = settings.aiTranslationTargetLanguage.trim().equals(code, ignoreCase = true)
                Surface(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .clickable {
                            onUpdateTranslationConfig(
                                code,
                                currentMode,
                                derivedPreferRoomAgent,
                                settings.aiTranslationIncludeLocalMic,
                            )
                        },
                    shape = RoundedCornerShape(999.dp),
                    color = if (selected) p.accent else p.surfaceAlt,
                    border = BorderStroke(1.dp, if (selected) p.accent else p.border),
                ) {
                    Text(
                        text = label,
                        color = if (selected) p.onAccent else p.textSub,
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.SemiBold,
                        modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                    )
                }
            }
        }
        Spacer(Modifier.height(8.dp))
        OutlinedTextField(
            value = settings.aiTranslationTargetLanguage,
            onValueChange = { raw ->
                onUpdateTranslationConfig(
                    raw.take(24),
                    currentMode,
                    derivedPreferRoomAgent,
                    settings.aiTranslationIncludeLocalMic,
                )
            },
            modifier = Modifier.fillMaxWidth(),
            label = { Text(tr(S.settings_ai_translation_lang_label)) },
            placeholder = { Text(tr(S.settings_ai_translation_lang_placeholder), fontSize = 11.5.sp) },
            singleLine = true,
            shape = RoundedCornerShape(14.dp),
        )

        Spacer(Modifier.height(10.dp))

        AiHighlightRow(
            highlighted = highlightWorkingMode,
            cornerRadius = 12.dp,
        ) {
            Column(modifier = Modifier.fillMaxWidth()) {
                Text(
                    text = tr(S.settings_ai_translation_working_mode_label),
                    color = p.text,
                    fontSize = 12.sp,
                    fontWeight = FontWeight.SemiBold,
                )
                Spacer(Modifier.height(6.dp))
                AiSegmentedChoiceRow(
                    options = AiTranslationWorkingMode.entries,
                    selected = currentMode,
                    labelOf = { it.label },
                    onSelect = { mode ->
                        onUpdateTranslationConfig(
                            settings.aiTranslationTargetLanguage,
                            mode,
                            mode == AiTranslationWorkingMode.RoomAgentIfAvailable,
                            settings.aiTranslationIncludeLocalMic,
                        )
                    },
                )
                Spacer(Modifier.height(6.dp))
                Text(
                    text = tr(
                        when (currentMode) {
                            AiTranslationWorkingMode.RoomAgentIfAvailable -> S.settings_ai_translation_mode_room_agent_desc
                            AiTranslationWorkingMode.LocalOnly -> S.settings_ai_translation_mode_local_only_desc
                        }
                    ),
                    color = p.textSub,
                    fontSize = 11.5.sp,
                    lineHeight = 16.sp,
                )
            }
        }

        Spacer(Modifier.height(8.dp))
        HorizontalDivider(color = p.border)
        CohavoraSwitchRow(
            title = tr(S.settings_ai_translation_local_mic_title),
            subtitle = tr(S.settings_ai_translation_local_mic_sub),
            checked = settings.aiTranslationIncludeLocalMic,
            onCheckedChange = { checked ->
                onUpdateTranslationConfig(
                    settings.aiTranslationTargetLanguage,
                    currentMode,
                    derivedPreferRoomAgent,
                    checked,
                )
            },
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
internal fun AiTranslationOverrideCard(
    settings: AppSettingsState,
    chatProfiles: List<AiAgentProfile>,
    fetchedModels: List<String>,
    expanded: Boolean,
    highlighted: Boolean,
    onToggleExpanded: () -> Unit,
    onOpenProfilePicker: () -> Unit,
    onUpdateOverride: (profileId: String, modelOverride: String, systemPrompt: String) -> Unit,
    onResetDefaults: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val selectedProfile = chatProfiles.firstOrNull { it.id == settings.aiTranslationProfileId.trim() }
    val profileDisplay = selectedProfile?.displayName ?: tr(S.settings_ai_translation_profile_follow)
    val modelOverrideTrimmed = settings.aiTranslationModelOverride.trim()
    val hasOverrides = settings.aiTranslationProfileId.isNotBlank() ||
        modelOverrideTrimmed.isNotBlank() ||
        settings.aiTranslationSystemPrompt.isNotBlank()
    val summaryText = if (!hasOverrides) {
        tr(S.settings_ai_translation_override_summary_default)
    } else {
        tr(
            S.settings_ai_translation_override_summary_custom,
            profileDisplay,
            modelOverrideTrimmed.ifBlank { tr(S.settings_ai_model_default_tag) },
        )
    }

    AiHighlightCard(
        highlighted = highlighted,
        cornerRadius = 18.dp,
        contentPadding = PaddingValues(14.dp),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(12.dp))
                .background(p.surfaceAlt)
                .testTag(CohavoraTestTags.SETTINGS_AI_TRANSLATION_ADVANCED_TOGGLE)
                .clickable(onClick = onToggleExpanded)
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = tr(S.settings_ai_translation_override_title),
                    color = p.text,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.Bold,
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = summaryText,
                    color = p.textSub,
                    fontSize = 11.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Icon(
                imageVector = if (expanded) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                contentDescription = null,
                tint = p.textSub,
                modifier = Modifier.size(18.dp),
            )
        }

        if (expanded) {
            Spacer(Modifier.height(10.dp))
            Row(
                modifier = Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.End,
            ) {
                AiActionPillButton(
                    text = tr(S.settings_ai_reset_defaults_btn),
                    icon = Icons.Rounded.Refresh,
                    onClick = onResetDefaults,
                    modifier = Modifier.testTag(AiLocalTestTags.AI_TRANSLATION_ADVANCED_RESET_BTN),
                )
            }
            Spacer(Modifier.height(8.dp))

            AiSelectorRowCard(
                label = tr(S.settings_ai_translation_profile_label),
                value = profileDisplay,
                subtitle = selectedProfile?.model?.trim()?.ifBlank { tr(S.settings_ai_profile_model_unset) },
                pillText = tr(S.settings_select_btn),
                onClick = onOpenProfilePicker,
            )

            Spacer(Modifier.height(10.dp))

            OutlinedTextField(
                value = settings.aiTranslationModelOverride,
                onValueChange = { raw ->
                    onUpdateOverride(
                        settings.aiTranslationProfileId,
                        raw.take(160),
                        settings.aiTranslationSystemPrompt,
                    )
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_translation_model_label)) },
                placeholder = { Text(tr(S.settings_ai_translation_model_placeholder), fontSize = 11.5.sp) },
                trailingIcon = {
                    if (settings.aiTranslationModelOverride.isNotEmpty()) {
                        IconButton(onClick = {
                            onUpdateOverride(
                                settings.aiTranslationProfileId,
                                "",
                                settings.aiTranslationSystemPrompt,
                            )
                        }) {
                            Icon(
                                imageVector = Icons.Rounded.Close,
                                contentDescription = tr(S.settings_ai_clear_text_cd),
                                tint = p.textSub,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }
                },
                singleLine = true,
                shape = RoundedCornerShape(14.dp),
            )

            val suggestedModels = remember(fetchedModels, selectedProfile, settings) {
                val baseList = if (fetchedModels.isNotEmpty()) fetchedModels.take(6) else listOfNotNull(
                    selectedProfile?.model?.trim()?.takeIf { it.isNotEmpty() },
                    settings.activeAiProfile().model.trim().takeIf { it.isNotEmpty() },
                )
                baseList.distinct()
            }
            if (suggestedModels.isNotEmpty()) {
                Spacer(Modifier.height(6.dp))
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    suggestedModels.forEach { candidate ->
                        val active = modelOverrideTrimmed == candidate
                        Surface(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .clickable {
                                    onUpdateOverride(
                                        settings.aiTranslationProfileId,
                                        candidate,
                                        settings.aiTranslationSystemPrompt,
                                    )
                                },
                            shape = RoundedCornerShape(999.dp),
                            color = if (active) p.accentSoft else p.surfaceAlt,
                            border = BorderStroke(1.dp, if (active) p.accent else p.border),
                        ) {
                            Text(
                                text = candidate,
                                color = if (active) p.accent else p.textSub,
                                fontSize = 11.sp,
                                fontFamily = FontFamily.Monospace,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                                modifier = Modifier.padding(horizontal = 10.dp, vertical = 5.dp),
                            )
                        }
                    }
                }
            }

            Spacer(Modifier.height(10.dp))

            OutlinedTextField(
                value = settings.aiTranslationSystemPrompt,
                onValueChange = { raw ->
                    onUpdateOverride(
                        settings.aiTranslationProfileId,
                        settings.aiTranslationModelOverride,
                        raw.take(2000),
                    )
                },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_translation_prompt_label)) },
                placeholder = { Text(tr(S.settings_ai_translation_prompt_placeholder), fontSize = 11.5.sp) },
                minLines = 2,
                maxLines = 4,
                shape = RoundedCornerShape(14.dp),
            )
        }
    }
}

@Composable
internal fun AiCreateProfileDialog(
    title: String,
    onConfirm: (String) -> Unit,
    onDismiss: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    var draftName by remember { mutableStateOf("") }
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
        titleContentColor = p.text,
        textContentColor = p.textSub,
        title = { Text(title, fontWeight = FontWeight.Bold, fontSize = 16.sp) },
        text = {
            OutlinedTextField(
                value = draftName,
                onValueChange = { draftName = it.take(64) },
                modifier = Modifier.fillMaxWidth(),
                label = { Text(tr(S.settings_ai_profile_new_name_label)) },
                placeholder = { Text(tr(S.settings_ai_profile_new_name_placeholder), fontSize = 12.sp) },
                singleLine = true,
                shape = RoundedCornerShape(14.dp),
            )
        },
        confirmButton = {
            TextButton(
                onClick = {
                    val clean = draftName.trim()
                    if (clean.isNotEmpty()) onConfirm(clean)
                },
                enabled = draftName.isNotBlank(),
            ) {
                Text(tr(S.settings_ai_profile_create_confirm), fontWeight = FontWeight.Bold)
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text(tr(S.settings_cancel), color = p.textSub)
            }
        },
    )
}

@Composable
internal fun AiConfirmActionDialog(
    title: String,
    body: String,
    destructive: Boolean = true,
    onConfirm: () -> Unit,
    onDismiss: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
        titleContentColor = p.text,
        textContentColor = p.textSub,
        title = { Text(title, fontWeight = FontWeight.Bold, fontSize = 16.sp) },
        text = { Text(body, fontSize = 13.sp, lineHeight = 18.sp) },
        confirmButton = {
            TextButton(onClick = onConfirm) {
                Text(
                    text = tr(S.settings_ai_confirm_btn),
                    color = if (destructive) p.danger else p.accent,
                    fontWeight = FontWeight.Bold,
                )
            }
        },
        dismissButton = {
            TextButton(onClick = onDismiss) {
                Text(tr(S.settings_cancel), color = p.textSub)
            }
        },
    )
}

@Composable
internal fun AiInfoDialog(
    title: String,
    body: String,
    onDismiss: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    AlertDialog(
        onDismissRequest = onDismiss,
        containerColor = p.surface,
        titleContentColor = p.text,
        textContentColor = p.textSub,
        title = { Text(title, fontWeight = FontWeight.Bold, fontSize = 16.sp) },
        text = { Text(body, fontSize = 13.sp, lineHeight = 19.sp) },
        confirmButton = {
            TextButton(onClick = onDismiss) {
                Text(tr(S.settings_close), color = p.accent, fontWeight = FontWeight.Bold)
            }
        },
    )
}

@Composable
internal fun AiProfilePickerRowCard(
    title: String,
    subtitle: String,
    selected: Boolean,
    canDelete: Boolean,
    onSelect: () -> Unit,
    onDelete: (() -> Unit)? = null,
) {
    val p = CohavoraThemeTokens.palette
    CohavoraCard(
        modifier = Modifier.fillMaxWidth(),
        containerColor = if (selected) p.accentSoft else p.surfaceAlt,
        borderColor = if (selected) p.accent else p.border,
        cornerRadius = 14.dp,
        onClick = onSelect,
        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp),
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    color = if (selected) p.accent else p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = subtitle,
                    color = p.textSub,
                    fontSize = 11.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                if (canDelete && onDelete != null) {
                    IconButton(onClick = onDelete, modifier = Modifier.size(32.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.DeleteOutline,
                            contentDescription = tr(S.settings_ai_profile_delete_btn),
                            tint = p.danger,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                }
                if (selected) {
                    Icon(
                        imageVector = Icons.Rounded.Check,
                        contentDescription = tr(S.settings_selected_cd),
                        tint = p.accent,
                        modifier = Modifier.size(18.dp),
                    )
                }
            }
        }
    }
}

@Composable
internal fun AiModelPickerSheetContent(
    selectedModel: String,
    fetchedModels: List<String>,
    fetchedCapabilities: Map<String, AiModelCapabilities>,
    filteredNonChatCount: Int,
    modelFilterQuery: String,
    onFilterChange: (String) -> Unit,
    onSelectModel: (String) -> Unit,
    onClose: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val needle = modelFilterQuery.trim().lowercase()
    val filteredModels = remember(fetchedModels, needle) {
        if (needle.isEmpty()) fetchedModels
        else fetchedModels.filter { it.lowercase().contains(needle) }
    }
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(tr(S.settings_picker_ai_model_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
        StatusBadgePill(text = "${filteredModels.size} / ${fetchedModels.size}", tone = BadgeTone.Accent)
    }
    if (filteredNonChatCount > 0) {
        Text(
            text = tr(S.settings_ai_picker_filtered_note, filteredNonChatCount),
            color = p.textSub,
            fontSize = 11.5.sp,
        )
    }
    OutlinedTextField(
        value = modelFilterQuery,
        onValueChange = onFilterChange,
        modifier = Modifier.fillMaxWidth(),
        label = { Text(tr(S.settings_ai_picker_filter_label)) },
        placeholder = { Text(tr(S.settings_ai_picker_filter_placeholder), fontSize = 12.sp) },
        leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, modifier = Modifier.size(18.dp)) },
        trailingIcon = {
            if (modelFilterQuery.isNotEmpty()) {
                IconButton(onClick = { onFilterChange("") }) {
                    Icon(
                        Icons.Rounded.Close,
                        contentDescription = tr(S.settings_ai_picker_clear_filter_cd),
                        modifier = Modifier.size(18.dp),
                    )
                }
            }
        },
        singleLine = true,
        shape = RoundedCornerShape(14.dp),
    )
    if (filteredModels.isEmpty()) {
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .padding(vertical = 18.dp),
            contentAlignment = Alignment.Center,
        ) {
            Text(
                text = if (needle.isEmpty()) tr(S.settings_ai_picker_empty)
                else tr(S.settings_ai_picker_no_match, modelFilterQuery),
                color = p.textMuted,
                fontSize = 12.5.sp,
            )
        }
    } else {
        LazyColumn(
            modifier = Modifier
                .fillMaxWidth()
                .heightIn(min = 120.dp, max = 380.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            items(filteredModels, key = { it }) { modelId ->
                val selected = selectedModel == modelId
                val caps = fetchedCapabilities[modelId]
                    ?: fetchedCapabilities.entries.firstOrNull { it.key.equals(modelId, ignoreCase = true) }?.value
                    ?: AiModelCapabilitiesResolver.inferModelCapabilities(modelId)
                CohavoraCard(
                    modifier = Modifier.fillMaxWidth(),
                    containerColor = if (selected) p.accentSoft else p.surfaceAlt,
                    borderColor = if (selected) p.accent else p.border,
                    cornerRadius = 14.dp,
                    onClick = { onSelectModel(modelId) },
                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = modelId,
                                color = if (selected) p.accent else p.text,
                                fontWeight = FontWeight.Bold,
                                fontSize = 13.5.sp,
                                fontFamily = FontFamily.Monospace,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis,
                            )
                            AiCapabilityBadgesRow(
                                capabilities = caps,
                                modifier = Modifier.padding(top = 4.dp),
                            )
                        }
                        if (selected) {
                            Spacer(Modifier.width(8.dp))
                            Icon(
                                imageVector = Icons.Rounded.Check,
                                contentDescription = tr(S.settings_selected_cd),
                                tint = p.accent,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }
                }
            }
        }
    }
    Box(modifier = Modifier.fillMaxWidth(), contentAlignment = Alignment.CenterEnd) {
        TextButton(onClick = onClose) {
            Text(tr(S.settings_close), color = p.textSub)
        }
    }
}

@Composable
internal fun AiSpeechModelPickerSheetContent(
    selectedModel: String,
    effectiveSpeechEndpoint: String,
    inferredDefaultModel: String,
    fetchingSpeechModels: Boolean,
    fetchedSpeechModels: List<String>,
    hasFetchedSpeechModels: Boolean,
    speechModelFetchError: String?,
    filterQuery: String,
    onFilterChange: (String) -> Unit,
    onRefreshModels: () -> Unit,
    onSelectModel: (String) -> Unit,
    onClose: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val candidateModels = remember(effectiveSpeechEndpoint, fetchedSpeechModels) {
        AiModelCatalogClient.suggestedSpeechModelsForEndpoint(
            endpoint = effectiveSpeechEndpoint,
            fetchedSpeechModels = fetchedSpeechModels,
        )
    }
    val serverModelLowerSet = remember(fetchedSpeechModels) {
        fetchedSpeechModels.map { it.lowercase() }.toSet()
    }
    val trimmedQuery = filterQuery.trim()
    val needle = trimmedQuery.lowercase()
    val filteredCandidates = remember(candidateModels, needle) {
        if (needle.isEmpty()) candidateModels
        else candidateModels.filter { it.lowercase().contains(needle) }
    }
    val showCustomRow = trimmedQuery.isNotEmpty() &&
        candidateModels.none { it.equals(trimmedQuery, ignoreCase = true) }
    val normalizedSelected = selectedModel.trim()

    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween,
    ) {
        Text(
            text = tr(S.settings_picker_ai_speech_model_title),
            color = p.text,
            fontWeight = FontWeight.Bold,
            fontSize = 16.sp,
            modifier = Modifier.weight(1f),
        )
        Spacer(Modifier.width(8.dp))
        AiActionPillButton(
            text = tr(if (fetchingSpeechModels) S.settings_ai_fetching_btn else S.settings_ai_speech_refresh_btn),
            icon = Icons.Rounded.Refresh,
            onClick = onRefreshModels,
            enabled = !fetchingSpeechModels,
            accentStyle = true,
        )
    }

    if (fetchingSpeechModels) {
        LinearProgressIndicator(
            modifier = Modifier
                .fillMaxWidth()
                .height(3.dp)
                .clip(RoundedCornerShape(999.dp)),
            color = p.accent,
            trackColor = p.surfaceAlt,
        )
        Text(
            text = tr(S.settings_ai_speech_fetching_progress),
            color = p.accent,
            fontSize = 11.5.sp,
        )
    } else if (!speechModelFetchError.isNullOrBlank()) {
        Text(
            text = speechModelFetchError,
            color = p.danger,
            fontSize = 11.5.sp,
            lineHeight = 16.sp,
        )
    } else if (hasFetchedSpeechModels) {
        Text(
            text = if (fetchedSpeechModels.isNotEmpty()) {
                tr(S.settings_ai_speech_fetch_count_hint, fetchedSpeechModels.size)
            } else {
                tr(S.settings_ai_speech_fetch_empty_hint)
            },
            color = p.textSub,
            fontSize = 11.5.sp,
        )
    }

    OutlinedTextField(
        value = filterQuery,
        onValueChange = onFilterChange,
        modifier = Modifier.fillMaxWidth(),
        label = { Text(tr(S.settings_ai_picker_filter_label)) },
        placeholder = { Text(tr(S.settings_ai_speech_picker_filter_placeholder), fontSize = 12.sp) },
        leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, modifier = Modifier.size(18.dp)) },
        trailingIcon = {
            if (filterQuery.isNotEmpty()) {
                IconButton(onClick = { onFilterChange("") }) {
                    Icon(
                        Icons.Rounded.Close,
                        contentDescription = tr(S.settings_ai_picker_clear_filter_cd),
                        modifier = Modifier.size(18.dp),
                    )
                }
            }
        },
        singleLine = true,
        shape = RoundedCornerShape(14.dp),
    )

    LazyColumn(
        modifier = Modifier
            .fillMaxWidth()
            .heightIn(min = 120.dp, max = 380.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        item(key = "__auto_default__") {
            val autoSelected = normalizedSelected.isEmpty()
            CohavoraCard(
                modifier = Modifier.fillMaxWidth(),
                containerColor = if (autoSelected) p.accentSoft else p.surfaceAlt,
                borderColor = if (autoSelected) p.accent else p.border,
                cornerRadius = 14.dp,
                onClick = { onSelectModel("") },
                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Column(modifier = Modifier.weight(1f)) {
                        Text(
                            text = tr(S.settings_ai_speech_picker_auto_title, inferredDefaultModel),
                            color = if (autoSelected) p.accent else p.text,
                            fontWeight = FontWeight.Bold,
                            fontSize = 13.5.sp,
                        )
                        Spacer(Modifier.height(2.dp))
                        Text(
                            text = tr(S.settings_ai_speech_picker_auto_sub),
                            color = p.textSub,
                            fontSize = 11.5.sp,
                        )
                    }
                    if (autoSelected) {
                        Spacer(Modifier.width(8.dp))
                        Icon(
                            imageVector = Icons.Rounded.Check,
                            contentDescription = tr(S.settings_selected_cd),
                            tint = p.accent,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                }
            }
        }

        if (showCustomRow) {
            item(key = "__custom_query__") {
                val customSelected = normalizedSelected == trimmedQuery
                CohavoraCard(
                    modifier = Modifier.fillMaxWidth(),
                    containerColor = if (customSelected) p.accentSoft else p.surfaceAlt,
                    borderColor = if (customSelected) p.accent else p.border,
                    cornerRadius = 14.dp,
                    onClick = { onSelectModel(trimmedQuery.take(160)) },
                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp),
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Column(modifier = Modifier.weight(1f)) {
                            Text(
                                text = tr(S.settings_ai_speech_picker_use_custom, trimmedQuery),
                                color = if (customSelected) p.accent else p.text,
                                fontWeight = FontWeight.Bold,
                                fontSize = 13.5.sp,
                                maxLines = 2,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                        Spacer(Modifier.width(8.dp))
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            StatusBadgePill(
                                text = tr(S.settings_ai_speech_badge_custom),
                                tone = BadgeTone.Accent,
                            )
                            if (customSelected) {
                                Icon(
                                    imageVector = Icons.Rounded.Check,
                                    contentDescription = tr(S.settings_selected_cd),
                                    tint = p.accent,
                                    modifier = Modifier.size(18.dp),
                                )
                            }
                        }
                    }
                }
            }
        }

        items(filteredCandidates, key = { "speech_candidate_$it" }) { modelId ->
            val selected = normalizedSelected == modelId
            val isServerModel = fetchedSpeechModels.contains(modelId) ||
                serverModelLowerSet.contains(modelId.lowercase())
            CohavoraCard(
                modifier = Modifier.fillMaxWidth(),
                containerColor = if (selected) p.accentSoft else p.surfaceAlt,
                borderColor = if (selected) p.accent else p.border,
                cornerRadius = 14.dp,
                onClick = { onSelectModel(modelId) },
                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp),
            ) {
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Text(
                        text = modelId,
                        color = if (selected) p.accent else p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 13.5.sp,
                        fontFamily = FontFamily.Monospace,
                        maxLines = 2,
                        overflow = TextOverflow.Ellipsis,
                        modifier = Modifier.weight(1f),
                    )
                    Spacer(Modifier.width(8.dp))
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        StatusBadgePill(
                            text = tr(
                                if (isServerModel) S.settings_ai_speech_badge_server
                                else S.settings_ai_speech_badge_recommended
                            ),
                            tone = if (isServerModel) BadgeTone.Success else BadgeTone.Accent,
                        )
                        if (selected) {
                            Icon(
                                imageVector = Icons.Rounded.Check,
                                contentDescription = tr(S.settings_selected_cd),
                                tint = p.accent,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }
                }
            }
        }
    }

    Box(modifier = Modifier.fillMaxWidth(), contentAlignment = Alignment.CenterEnd) {
        TextButton(onClick = onClose) {
            Text(tr(S.settings_close), color = p.textSub)
        }
    }
}
