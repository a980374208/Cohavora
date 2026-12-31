// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import android.provider.Settings
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.spring
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.CalendarMonth
import androidx.compose.material.icons.rounded.Contacts
import androidx.compose.material.icons.rounded.Settings
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Icon
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.Surface
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.withTransform
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.hapticfeedback.HapticFeedbackType
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInParent
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalHapticFeedback
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.VisualEffectMode

enum class MainNavTab(val route: String) {
    Home("home"),
    Contacts("contacts"),
    Meeting("meeting"),
    Settings("settings");

    val labelRef: AppStringRef
        get() = when (this) {
            Home -> S.ds_nav_home
            Contacts -> S.ds_nav_contacts
            Meeting -> S.ds_nav_meeting
            Settings -> S.ds_nav_settings
        }

    val label: String
        get() = AppStrings.get(labelRef)
}

/**
 * Precisely draws the official Cohavora C-shaped teal geometric logo (aligned with src/ui/icons/cohavora.svg).
 */
@Composable
fun CohavoraLogoMark(
    size: Dp = 28.dp,
    modifier: Modifier = Modifier
) {
    val isDark = CohavoraThemeTokens.palette.isDark
    Canvas(modifier = modifier.size(size)) {
        val sx = this.size.width / 256f
        val sy = this.size.height / 256f
        withTransform({
            scale(sx, sy, pivot = androidx.compose.ui.geometry.Offset.Zero)
            translate(left = 25f, top = 0f)
        }) {
            val darkTeal = if (isDark) Color(0xFF28C9BC) else Color(0xFF137A77)
            val brightTeal = if (isDark) Color(0xFF56EFE0) else Color(0xFF29A69B)

            val topArc = Path().apply {
                moveTo(190f, 32f)
                lineTo(120f, 32f)
                cubicTo(78f, 32f, 47f, 50f, 26f, 82f)
                quadraticBezierTo(23f, 87f, 28f, 90f)
                lineTo(56f, 108f)
                quadraticBezierTo(61f, 111f, 65f, 105f)
                cubicTo(78f, 84f, 96f, 74f, 121f, 74f)
                lineTo(190f, 74f)
                quadraticBezierTo(198f, 74f, 198f, 66f)
                lineTo(198f, 40f)
                quadraticBezierTo(198f, 32f, 190f, 32f)
                close()
            }
            drawPath(topArc, color = darkTeal)

            val midBlade = Path().apply {
                moveTo(15f, 109f)
                quadraticBezierTo(11f, 107f, 9f, 112f)
                cubicTo(6f, 123f, 6f, 133f, 9f, 144f)
                quadraticBezierTo(11f, 149f, 15f, 147f)
                lineTo(47f, 135f)
                quadraticBezierTo(55f, 132f, 55f, 128f)
                quadraticBezierTo(55f, 124f, 47f, 121f)
                close()
            }
            drawPath(midBlade, color = brightTeal)

            val bottomArc = Path().apply {
                moveTo(190f, 224f)
                lineTo(120f, 224f)
                cubicTo(78f, 224f, 47f, 206f, 26f, 174f)
                quadraticBezierTo(23f, 169f, 28f, 166f)
                lineTo(56f, 148f)
                quadraticBezierTo(61f, 145f, 65f, 151f)
                cubicTo(78f, 172f, 96f, 182f, 121f, 182f)
                lineTo(190f, 182f)
                quadraticBezierTo(198f, 182f, 198f, 190f)
                lineTo(198f, 216f)
                quadraticBezierTo(198f, 224f, 190f, 224f)
                close()
            }
            drawPath(bottomArc, color = darkTeal)
        }
    }
}

@Composable
fun CohavoraCard(
    modifier: Modifier = Modifier,
    containerColor: Color? = null,
    borderColor: Color? = null,
    cornerRadius: Dp = 20.dp,
    onClick: (() -> Unit)? = null,
    contentPadding: PaddingValues = PaddingValues(14.dp),
    content: @Composable ColumnScope.() -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val shape = RoundedCornerShape(cornerRadius)
    val mod = modifier
        .fillMaxWidth()
        .clip(shape)
        .then(if (onClick != null) Modifier.clickable(onClick = onClick) else Modifier)
    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    Surface(
        modifier = mod,
        shape = shape,
        color = containerColor ?: p.cardGlass,
        border = BorderStroke(1.dp, borderColor ?: if (isSimpleFx) p.border else p.glassBorder)
    ) {
        Column(
            modifier = Modifier
                .fillMaxWidth()
                .padding(contentPadding),
            content = content
        )
    }
}

@Composable
fun CohavoraHeroCard(
    modifier: Modifier = Modifier,
    content: @Composable ColumnScope.() -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    val shape = RoundedCornerShape(22.dp)
    Column(
        modifier = modifier
            .fillMaxWidth()
            .clip(shape)
            .background(p.scheduleGlass)
            .border(1.dp, if (isSimpleFx) p.border else p.glassBorder, shape)
            .padding(16.dp),
        content = content
    )
}

@Composable
fun CohavoraPrimaryButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    icon: ImageVector? = null,
    height: Dp = 44.dp,
    enabled: Boolean = true
) {
    val p = CohavoraThemeTokens.palette
    Button(
        onClick = onClick,
        enabled = enabled,
        modifier = modifier.height(height),
        shape = RoundedCornerShape(14.dp),
        colors = ButtonDefaults.buttonColors(
            containerColor = p.accent,
            contentColor = p.onAccent,
            disabledContainerColor = p.accent.copy(alpha = 0.45f),
            disabledContentColor = p.onAccent.copy(alpha = 0.7f)
        ),
        contentPadding = PaddingValues(horizontal = 14.dp)
    ) {
        if (icon != null) {
            Icon(icon, contentDescription = null, modifier = Modifier.size(17.dp))
            Spacer(Modifier.width(6.dp))
        }
        Text(text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

@Composable
fun CohavoraOutlineButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    icon: ImageVector? = null,
    height: Dp = 44.dp
) {
    val p = CohavoraThemeTokens.palette
    OutlinedButton(
        onClick = onClick,
        modifier = modifier.height(height),
        shape = RoundedCornerShape(14.dp),
        border = BorderStroke(1.dp, p.border),
        colors = ButtonDefaults.outlinedButtonColors(
            containerColor = p.surface,
            contentColor = p.text
        ),
        contentPadding = PaddingValues(horizontal = 14.dp)
    ) {
        if (icon != null) {
            Icon(icon, contentDescription = null, modifier = Modifier.size(17.dp))
            Spacer(Modifier.width(6.dp))
        }
        Text(text, fontWeight = FontWeight.SemiBold, fontSize = 13.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

enum class BadgeTone { Accent, Success, Danger, Warning }

@Composable
fun StatusBadgePill(
    text: String,
    tone: BadgeTone = BadgeTone.Accent,
    icon: ImageVector? = null,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val (bg, fg) = when (tone) {
        BadgeTone.Accent -> p.accentSoft to p.accent
        BadgeTone.Success -> p.successSoft to p.success
        BadgeTone.Danger -> p.dangerSoft to p.danger
        BadgeTone.Warning -> p.warningSoft to p.warning
    }
    Row(
        modifier = modifier
            .clip(RoundedCornerShape(999.dp))
            .background(bg)
            .padding(horizontal = 8.dp, vertical = 3.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(4.dp)
    ) {
        if (icon != null) {
            Icon(icon, contentDescription = null, tint = fg, modifier = Modifier.size(11.dp))
        }
        Text(text = text, color = fg, fontSize = 10.5.sp, fontWeight = FontWeight.Bold, maxLines = 1)
    }
}

@Composable
fun AvatarCircle(
    initials: String,
    backgroundColor: Color,
    size: Dp = 40.dp,
    status: PresenceStatus? = null,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    Box(modifier = modifier.size(size), contentAlignment = Alignment.Center) {
        Box(
            modifier = Modifier
                .size(size)
                .clip(CircleShape)
                .background(backgroundColor),
            contentAlignment = Alignment.Center
        ) {
            Text(
                text = initials,
                color = Color.White,
                fontWeight = FontWeight.Bold,
                fontSize = (size.value * 0.38f).sp
            )
        }
        if (status != null) {
            val dotColor = when (status) {
                PresenceStatus.Online -> Color(0xFF22C55E)
                PresenceStatus.InMeeting -> Color(0xFF3B82F6)
                PresenceStatus.Away, PresenceStatus.Busy -> Color(0xFFF59E0B)
                PresenceStatus.Offline -> Color(0xFF94A3B8)
            }
            Box(
                modifier = Modifier
                    .align(Alignment.BottomEnd)
                    .size(12.dp)
                    .background(p.surface, CircleShape)
                    .padding(1.5.dp)
                    .background(dotColor, CircleShape)
            )
        }
    }
}

@Composable
fun CohavoraSwitchRow(
    title: String,
    subtitle: String? = null,
    checked: Boolean,
    onCheckedChange: (Boolean) -> Unit,
    modifier: Modifier = Modifier,
    switchTag: String? = null,
    enabled: Boolean = true
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = modifier
            .fillMaxWidth()
            .then(if (enabled) Modifier.clickable { onCheckedChange(!checked) } else Modifier)
            .padding(horizontal = 14.dp, vertical = 11.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(title, color = if (enabled) p.text else p.textMuted, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
            if (!subtitle.isNullOrBlank()) {
                Spacer(Modifier.height(2.dp))
                Text(subtitle, color = p.textSub, fontSize = 11.5.sp)
            }
        }
        Spacer(Modifier.width(10.dp))
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
            enabled = enabled,
            modifier = if (!switchTag.isNullOrBlank()) Modifier.testTag(switchTag) else Modifier,
            colors = SwitchDefaults.colors(
                checkedThumbColor = Color.White,
                checkedTrackColor = p.accent,
                uncheckedThumbColor = Color.White,
                uncheckedTrackColor = p.border
            )
        )
    }
}

// On short windows the keyboard may leave less than a toolbar plus one text field.
@Composable
fun hasCompactImeViewport(): Boolean {
    val density = LocalDensity.current
    val ime = WindowInsets.ime.getBottom(density)
    return ime > 0 && LocalConfiguration.current.screenHeightDp.dp - with(density) { ime.toDp() } < 240.dp
}

const val EXPANDED_LAYOUT_MIN_WIDTH_DP = 600

@Composable
fun rememberIsExpandedLayout(): Boolean =
    LocalConfiguration.current.screenWidthDp >= EXPANDED_LAYOUT_MIN_WIDTH_DP

private data class NavBarItemSpec(
    val tab: MainNavTab,
    val icon: ImageVector,
    val testTag: String
)

private fun buildNavBarItems(
    showMeetingTab: Boolean,
    showContactsTab: Boolean = true
): List<NavBarItemSpec> = buildList {
    add(NavBarItemSpec(MainNavTab.Home, Icons.Rounded.CalendarMonth, CohavoraTestTags.NAV_TAB_HOME))
    if (showContactsTab) {
        add(NavBarItemSpec(MainNavTab.Contacts, Icons.Rounded.Contacts, CohavoraTestTags.NAV_TAB_CONTACTS))
    }
    if (showMeetingTab) {
        add(NavBarItemSpec(MainNavTab.Meeting, Icons.Rounded.Videocam, CohavoraTestTags.NAV_TAB_MEETING))
    }
    add(NavBarItemSpec(MainNavTab.Settings, Icons.Rounded.Settings, CohavoraTestTags.NAV_TAB_SETTINGS))
}

@Composable
fun rememberReduceMotionEnabled(): Boolean {
    val context = LocalContext.current
    return remember(context) {
        runCatching {
            Settings.Global.getFloat(
                context.contentResolver,
                Settings.Global.ANIMATOR_DURATION_SCALE,
                1f
            ) == 0f
        }.getOrDefault(false)
    }
}

@Composable
private fun NavBarItemContent(
    item: NavBarItemSpec,
    isSelected: Boolean,
    singleLineEllipsis: Boolean = false,
    drawSelectionPill: Boolean = true,
    badgeCount: Int = 0,
    showWarningDot: Boolean = false
) {
    val p = CohavoraThemeTokens.palette
    val tabLabel = tr(item.tab.labelRef)
    Box(
        modifier = Modifier
            .width(48.dp)
            .height(28.dp)
            .clip(RoundedCornerShape(999.dp))
            .background(if (drawSelectionPill && isSelected) p.accentSoft else Color.Transparent),
        contentAlignment = Alignment.Center
    ) {
        Icon(
            imageVector = item.icon,
            contentDescription = tabLabel,
            tint = if (isSelected) p.accent else p.textMuted,
            modifier = Modifier.size(19.dp)
        )
        if (item.tab == MainNavTab.Meeting) {
            Box(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(top = 4.dp, end = 8.dp)
                    .size(6.dp)
                    .clip(CircleShape)
                    .background(p.success)
            )
        } else if (showWarningDot) {
            Box(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(top = 3.dp, end = 7.dp)
                    .size(7.dp)
                    .clip(CircleShape)
                    .background(p.warning)
            )
        } else if (badgeCount > 0) {
            Box(
                modifier = Modifier
                    .align(Alignment.TopEnd)
                    .padding(top = 1.dp, end = 4.dp)
                    .clip(RoundedCornerShape(999.dp))
                    .background(p.danger)
                    .padding(horizontal = 4.dp, vertical = 0.5.dp),
                contentAlignment = Alignment.Center
            ) {
                Text(
                    text = if (badgeCount > 99) "99+" else badgeCount.toString(),
                    color = Color.White,
                    fontSize = 8.5.sp,
                    fontWeight = FontWeight.Bold,
                    lineHeight = 10.sp
                )
            }
        }
    }
    Spacer(Modifier.height(2.dp))
    Text(
        text = tabLabel,
        color = if (isSelected) p.accent else p.textMuted,
        fontSize = 10.5.sp,
        fontWeight = if (isSelected) FontWeight.Bold else FontWeight.SemiBold,
        maxLines = 1,
        overflow = if (singleLineEllipsis) TextOverflow.Ellipsis else TextOverflow.Clip
    )
}

/**
 * Variant C bottom floating rounded frosted-glass pill navigation island (automatically adapts light/dark palette and border across all three themes).
 */
@Composable
fun FloatingGlassNavBar(
    currentTab: MainNavTab,
    onSelectTab: (MainNavTab) -> Unit,
    showMeetingTab: Boolean = false,
    showContactsTab: Boolean = true,
    contactsBadgeCount: Int = 0,
    settingsRestartPending: Boolean = false,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val haptic = LocalHapticFeedback.current
    val reduceMotion = rememberReduceMotionEnabled()
    val items = remember(showMeetingTab, showContactsTab) {
        buildNavBarItems(showMeetingTab = showMeetingTab, showContactsTab = showContactsTab)
    }
    val selectedIndex = items.indexOfFirst { it.tab == currentTab }.coerceAtLeast(0)
    val animatedIndex by animateFloatAsState(
        targetValue = selectedIndex.toFloat(),
        animationSpec = if (reduceMotion) snap() else spring(dampingRatio = 0.82f, stiffness = 420f),
        label = "floatingNavPill"
    )
    val pillBg = p.accentSoft
    Box(
        modifier = modifier.fillMaxWidth(),
        contentAlignment = Alignment.BottomCenter
    ) {
        Surface(
            modifier = Modifier
                .widthIn(max = 460.dp)
                .fillMaxWidth()
                .navigationBarsPadding()
                .padding(horizontal = 16.dp, vertical = 10.dp)
                .testTag(CohavoraTestTags.NAV_BAR),
            shape = RoundedCornerShape(999.dp),
            color = p.navGlass,
            border = BorderStroke(1.dp, p.glassBorder),
            shadowElevation = if (p.isDark) 14.dp else 8.dp
        ) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 8.dp, vertical = 6.dp)
                    .drawBehind {
                        if (items.isNotEmpty() && size.width > 0f) {
                            val slotWidth = size.width / items.size.toFloat()
                            val pillW = 48.dp.toPx()
                            val pillH = 28.dp.toPx()
                            val centerX = (animatedIndex.coerceIn(0f, (items.size - 1).toFloat()) + 0.5f) * slotWidth
                            val topY = 4.dp.toPx()
                            val radius = pillH * 0.5f
                            drawRoundRect(
                                color = pillBg,
                                topLeft = Offset(centerX - pillW * 0.5f, topY),
                                size = Size(pillW, pillH),
                                cornerRadius = CornerRadius(radius, radius)
                            )
                        }
                    },
                horizontalArrangement = Arrangement.SpaceAround,
                verticalAlignment = Alignment.CenterVertically
            ) {
                items.forEach { item ->
                    val isSelected = item.tab == currentTab
                    Column(
                        modifier = Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(999.dp))
                            .testTag(item.testTag)
                            .semantics { selected = isSelected }
                            .clickable {
                                if (item.tab != currentTab) {
                                    haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                    onSelectTab(item.tab)
                                }
                            }
                            .padding(vertical = 4.dp),
                        horizontalAlignment = Alignment.CenterHorizontally
                    ) {
                        NavBarItemContent(
                            item = item,
                            isSelected = isSelected,
                            drawSelectionPill = false,
                            badgeCount = if (item.tab == MainNavTab.Contacts) contactsBadgeCount else 0,
                            showWarningDot = item.tab == MainNavTab.Settings && settingsRestartPending
                        )
                    }
                }
            }
        }
    }
}

/**
 * Vertical left navigation rail for expanded screens (tablets, foldables, and landscape devices >= 600dp).
 */
@Composable
fun CohavoraNavigationRail(
    currentTab: MainNavTab,
    onSelectTab: (MainNavTab) -> Unit,
    showMeetingTab: Boolean = false,
    showContactsTab: Boolean = true,
    contactsBadgeCount: Int = 0,
    settingsRestartPending: Boolean = false,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val haptic = LocalHapticFeedback.current
    val reduceMotion = rememberReduceMotionEnabled()
    val items = remember(showMeetingTab, showContactsTab) {
        buildNavBarItems(showMeetingTab = showMeetingTab, showContactsTab = showContactsTab)
    }
    val selectedIndex = items.indexOfFirst { it.tab == currentTab }.coerceAtLeast(0)
    val slotTopsPx = remember { FloatArray(4) { -1f } }
    val itemTopPadPx = with(LocalDensity.current) { 6.dp.toPx() }
    val animatedIndex by animateFloatAsState(
        targetValue = selectedIndex.toFloat(),
        animationSpec = if (reduceMotion) snap() else spring(dampingRatio = 0.82f, stiffness = 420f),
        label = "navRailPill"
    )
    val pillBg = p.accentSoft
    Surface(
        modifier = modifier
            .width(80.dp)
            .fillMaxHeight()
            .testTag(CohavoraTestTags.NAV_BAR),
        color = p.navGlass
    ) {
        Row(modifier = Modifier.fillMaxSize()) {
            Column(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
                    .statusBarsPadding()
                    .navigationBarsPadding()
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 6.dp, vertical = 14.dp)
                    .drawBehind {
                        if (items.isNotEmpty() && size.width > 0f) {
                            val clamped = animatedIndex.coerceIn(0f, (items.size - 1).toFloat())
                            val idxLow = clamped.toInt().coerceIn(0, items.size - 1)
                            val idxHigh = (idxLow + 1).coerceIn(0, items.size - 1)
                            val frac = clamped - idxLow
                            val yLow = slotTopsPx[idxLow]
                            val yHigh = slotTopsPx[idxHigh]
                            if (yLow >= 0f) {
                                val resolvedHigh = if (yHigh >= 0f) yHigh else yLow
                                val topY = yLow + (resolvedHigh - yLow) * frac
                                val pillW = 48.dp.toPx()
                                val pillH = 28.dp.toPx()
                                val leftX = (size.width - pillW) * 0.5f
                                val radius = pillH * 0.5f
                                drawRoundRect(
                                    color = pillBg,
                                    topLeft = Offset(leftX, topY),
                                    size = Size(pillW, pillH),
                                    cornerRadius = CornerRadius(radius, radius)
                                )
                            }
                        }
                    },
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                items.forEachIndexed { index, item ->
                    val isSelected = item.tab == currentTab
                    val fallbackPillActive = slotTopsPx.getOrElse(index) { -1f } < 0f
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .onGloballyPositioned { coords ->
                                if (index in slotTopsPx.indices) {
                                    slotTopsPx[index] = coords.positionInParent().y + itemTopPadPx
                                }
                            }
                            .clip(RoundedCornerShape(16.dp))
                            .testTag(item.testTag)
                            .semantics { selected = isSelected }
                            .clickable {
                                if (item.tab != currentTab) {
                                    haptic.performHapticFeedback(HapticFeedbackType.TextHandleMove)
                                    onSelectTab(item.tab)
                                }
                            }
                            .padding(vertical = 6.dp, horizontal = 2.dp),
                        horizontalAlignment = Alignment.CenterHorizontally
                    ) {
                        NavBarItemContent(
                            item = item,
                            isSelected = isSelected,
                            singleLineEllipsis = true,
                            drawSelectionPill = fallbackPillActive,
                            badgeCount = if (item.tab == MainNavTab.Contacts) contactsBadgeCount else 0,
                            showWarningDot = item.tab == MainNavTab.Settings && settingsRestartPending
                        )
                    }
                }
            }
            Box(
                modifier = Modifier
                    .width(1.dp)
                    .fillMaxHeight()
                    .background(p.glassBorder)
            )
        }
    }
}
