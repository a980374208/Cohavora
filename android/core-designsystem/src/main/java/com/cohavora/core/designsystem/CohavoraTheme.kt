// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.Typography
import androidx.compose.material3.darkColorScheme
import androidx.compose.material3.lightColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.ReadOnlyComposable
import androidx.compose.runtime.compositionLocalOf
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.sp
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.ResolvedAppLanguage

@Immutable
data class CohavoraPalette(
    val bg: Color,
    val surface: Color,
    val surfaceAlt: Color,
    val surfaceTonal: Color,
    val border: Color,
    val text: Color,
    val textSub: Color,
    val textMuted: Color,
    val accent: Color,
    val accent2: Color,
    val accentSoft: Color,
    val onAccent: Color,
    val danger: Color,
    val dangerSoft: Color,
    val success: Color,
    val successSoft: Color,
    val warning: Color,
    val warningSoft: Color,
    val stageBg: Color,
    val stageCard: Color,
    val glassBg: Color,
    val glassBorder: Color,
    val isDark: Boolean
)

val ObsidianPalette = CohavoraPalette(
    bg = Color(0xFF0D1117),
    surface = Color(0xFF161C26),
    surfaceAlt = Color(0xFF1E2634),
    surfaceTonal = Color(0xFF182A3C),
    border = Color(0x18FFFFFF),
    text = Color(0xFFF0F6FC),
    textSub = Color(0xFFB1BAC7),
    textMuted = Color(0xFF7D8899),
    accent = Color(0xFF58B4FF),
    accent2 = Color(0xFF2DD4BF),
    accentSoft = Color(0x2E58B4FF),
    onAccent = Color(0xFF061826),
    danger = Color(0xFFFF6B78),
    dangerSoft = Color(0x29FF6B78),
    success = Color(0xFF4ADE80),
    successSoft = Color(0x294ADE80),
    warning = Color(0xFFFBBF24),
    warningSoft = Color(0x29FBBF24),
    stageBg = Color(0xFF070A0F),
    stageCard = Color(0xFF141C27),
    glassBg = Color(0xE0181F2B),
    glassBorder = Color(0x24FFFFFF),
    isDark = true
)

val TealPalette = CohavoraPalette(
    bg = Color(0xFFEFF6F3),
    surface = Color(0xFFFFFFFF),
    surfaceAlt = Color(0xFFE3EFEA),
    surfaceTonal = Color(0xFFD4ECE4),
    border = Color(0xFFCDE0D9),
    text = Color(0xFF13241F),
    textSub = Color(0xFF436158),
    textMuted = Color(0xFF6C877F),
    accent = Color(0xFF0D7A67),
    accent2 = Color(0xFF29A69B),
    accentSoft = Color(0xFFD7EFE8),
    onAccent = Color(0xFFFFFFFF),
    danger = Color(0xFFD9363E),
    dangerSoft = Color(0xFFFDEBEC),
    success = Color(0xFF15803D),
    successSoft = Color(0xFFE6F6EC),
    warning = Color(0xFFB45309),
    warningSoft = Color(0xFFFEF3C7),
    stageBg = Color(0xFF12241F),
    stageCard = Color(0xFF1D352E),
    glassBg = Color(0xF0FFFFFF),
    glassBorder = Color(0xFFCDE0D9),
    isDark = false
)

val BusinessLightPalette = CohavoraPalette(
    bg = Color(0xFFF5F7FA),
    surface = Color(0xFFFFFFFF),
    surfaceAlt = Color(0xFFEEF1F6),
    surfaceTonal = Color(0xFFEAF3FF),
    border = Color(0xFFDFE3E8),
    text = Color(0xFF1F2329),
    textSub = Color(0xFF4E5969),
    textMuted = Color(0xFF788292),
    accent = Color(0xFF0969DA),
    accent2 = Color(0xFF0759B8),
    accentSoft = Color(0xFFEAF3FF),
    onAccent = Color(0xFFFFFFFF),
    danger = Color(0xFFD9363E),
    dangerSoft = Color(0xFFFDEBEC),
    success = Color(0xFF15803D),
    successSoft = Color(0xFFE8F5EE),
    warning = Color(0xFFB45309),
    warningSoft = Color(0xFFFEF3C7),
    stageBg = Color(0xFF121820),
    stageCard = Color(0xFF1F2733),
    glassBg = Color(0xF2FFFFFF),
    glassBorder = Color(0xFFDFE3E8),
    isDark = false
)

val LocalVisualEffectMode = staticCompositionLocalOf { VisualEffectMode.Simple }
val LocalCohavoraPalette = staticCompositionLocalOf { ObsidianPalette }
val LocalPanelOpacityDelta = compositionLocalOf { 0 }

val LocalAppLanguage = staticCompositionLocalOf { ResolvedAppLanguage.English }

@Composable
@ReadOnlyComposable
fun tr(ref: AppStringRef): String {
    LocalAppLanguage.current
    return stringResource(ref.resId)
}

@Composable
@ReadOnlyComposable
fun tr(ref: AppStringRef, vararg args: Any): String {
    LocalAppLanguage.current
    return stringResource(ref.resId, *args)
}

object CohavoraThemeTokens {
    val palette: CohavoraPalette
        @Composable
        @ReadOnlyComposable
        get() = LocalCohavoraPalette.current
}

private val CohavoraTypography = Typography(
    titleLarge = TextStyle(fontSize = 20.sp, fontWeight = FontWeight.Bold),
    titleMedium = TextStyle(fontSize = 16.sp, fontWeight = FontWeight.Bold),
    titleSmall = TextStyle(fontSize = 14.sp, fontWeight = FontWeight.Bold),
    bodyMedium = TextStyle(fontSize = 13.5.sp, fontWeight = FontWeight.Normal),
    bodySmall = TextStyle(fontSize = 12.sp, fontWeight = FontWeight.Normal),
    labelMedium = TextStyle(fontSize = 11.5.sp, fontWeight = FontWeight.SemiBold),
    labelSmall = TextStyle(fontSize = 10.5.sp, fontWeight = FontWeight.Medium)
)

fun resolveBaseAppearance(mode: AppearanceMode, systemDark: Boolean): AppearanceMode =
    if (mode == AppearanceMode.System) {
        if (systemDark) AppearanceMode.Obsidian else AppearanceMode.BusinessLight
    } else {
        mode
    }

fun paletteFor(mode: AppearanceMode, systemDark: Boolean = false): CohavoraPalette =
    when (resolveBaseAppearance(mode, systemDark)) {
        AppearanceMode.Obsidian -> ObsidianPalette
        AppearanceMode.Teal -> TealPalette
        AppearanceMode.BusinessLight -> BusinessLightPalette
        AppearanceMode.System -> if (systemDark) ObsidianPalette else BusinessLightPalette
    }

@Composable
fun CohavoraTheme(
    appearanceMode: AppearanceMode = AppearanceMode.System,
    visualEffectMode: VisualEffectMode = VisualEffectMode.Simple,
    panelOpacityDelta: Int = 0,
    content: @Composable () -> Unit
) {
    val systemDark = isSystemInDarkTheme()
    val p = paletteFor(appearanceMode, systemDark)
    val colorScheme = if (p.isDark) {
        darkColorScheme(
            primary = p.accent,
            onPrimary = p.onAccent,
            secondary = p.accent2,
            background = p.bg,
            onBackground = p.text,
            surface = p.surface,
            onSurface = p.text,
            surfaceVariant = p.surfaceAlt,
            onSurfaceVariant = p.textSub,
            outline = p.border,
            error = p.danger,
            onError = Color.White
        )
    } else {
        lightColorScheme(
            primary = p.accent,
            onPrimary = p.onAccent,
            secondary = p.accent2,
            background = p.bg,
            onBackground = p.text,
            surface = p.surface,
            onSurface = p.text,
            surfaceVariant = p.surfaceAlt,
            onSurfaceVariant = p.textSub,
            outline = p.border,
            error = p.danger,
            onError = Color.White
        )
    }

    CompositionLocalProvider(
        LocalCohavoraPalette provides p,
        LocalVisualEffectMode provides visualEffectMode,
        LocalPanelOpacityDelta provides panelOpacityDelta.coerceIn(-32, 28)
    ) {
        MaterialTheme(
            colorScheme = colorScheme,
            typography = CohavoraTypography,
            content = content
        )
    }
}

private fun adjustGlassAlpha(base: Float, deltaPercent: Int, minVal: Float, maxVal: Float): Float =
    (base + deltaPercent.coerceIn(-32, 28) / 100f).coerceIn(minVal, maxVal)

val CohavoraPalette.scheduleGlass: Color
    @Composable
    @ReadOnlyComposable
    get() = when (LocalVisualEffectMode.current) {
        VisualEffectMode.Simple -> surface
        VisualEffectMode.Custom -> surface.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.78f else 0.85f, LocalPanelOpacityDelta.current, 0.30f, 0.98f)
        )
        else -> {
            val base = when {
                isDark -> 0.68f
                accent.green > accent.blue -> 0.73f
                else -> 0.78f
            }
            surface.copy(alpha = adjustGlassAlpha(base, LocalPanelOpacityDelta.current, 0.30f, 0.98f))
        }
    }

val CohavoraPalette.cardGlass: Color
    @Composable
    @ReadOnlyComposable
    get() = when (LocalVisualEffectMode.current) {
        VisualEffectMode.Simple -> surface
        VisualEffectMode.Custom -> surface.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.80f else 0.86f, LocalPanelOpacityDelta.current, 0.30f, 0.98f)
        )
        else -> {
            val base = when {
                isDark -> 0.72f
                accent.green > accent.blue -> 0.78f
                else -> 0.82f
            }
            surface.copy(alpha = adjustGlassAlpha(base, LocalPanelOpacityDelta.current, 0.30f, 0.98f))
        }
    }

val CohavoraPalette.cardAltGlass: Color
    @Composable
    @ReadOnlyComposable
    get() = when (LocalVisualEffectMode.current) {
        VisualEffectMode.Simple -> surfaceAlt
        VisualEffectMode.Custom -> surfaceAlt.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.84f else 0.88f, LocalPanelOpacityDelta.current, 0.32f, 0.98f)
        )
        else -> surfaceAlt.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.76f else 0.82f, LocalPanelOpacityDelta.current, 0.32f, 0.98f)
        )
    }

val CohavoraPalette.headerGlass: Color
    @Composable
    @ReadOnlyComposable
    get() = when (LocalVisualEffectMode.current) {
        VisualEffectMode.Simple -> surface
        VisualEffectMode.Custom -> {
            val base = if (isDark) 0.42f else 0.54f
            val target = if (isDark) bg else surface
            target.copy(alpha = adjustGlassAlpha(base, LocalPanelOpacityDelta.current, 0.16f, 0.96f))
        }
        else -> {
            val base = if (isDark) 0.28f else 0.40f
            val target = if (isDark) bg else surface
            target.copy(alpha = adjustGlassAlpha(base, LocalPanelOpacityDelta.current, 0.16f, 0.96f))
        }
    }

val CohavoraPalette.controlPillGlass: Color
    @Composable
    @ReadOnlyComposable
    get() = when (LocalVisualEffectMode.current) {
        VisualEffectMode.Simple -> Color.Transparent
        VisualEffectMode.Custom -> surface.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.76f else 0.86f, LocalPanelOpacityDelta.current, 0.25f, 0.96f)
        )
        else -> surface.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.56f else 0.72f, LocalPanelOpacityDelta.current, 0.25f, 0.96f)
        )
    }

val CohavoraPalette.inputGlass: Color
    @Composable
    @ReadOnlyComposable
    get() = when (LocalVisualEffectMode.current) {
        VisualEffectMode.Simple -> surface
        VisualEffectMode.Custom -> surface.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.86f else 0.92f, LocalPanelOpacityDelta.current, 0.40f, 0.98f)
        )
        else -> surface.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.80f else 0.88f, LocalPanelOpacityDelta.current, 0.40f, 0.98f)
        )
    }

val CohavoraPalette.navGlass: Color
    @Composable
    @ReadOnlyComposable
    get() = when (LocalVisualEffectMode.current) {
        VisualEffectMode.Simple -> surface
        else -> glassBg.copy(
            alpha = adjustGlassAlpha(if (isDark) 0.88f else 0.94f, LocalPanelOpacityDelta.current, 0.35f, 0.98f)
        )
    }
