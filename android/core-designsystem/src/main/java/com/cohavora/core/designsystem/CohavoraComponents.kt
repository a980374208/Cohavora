// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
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
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.withTransform
import androidx.compose.ui.graphics.vector.ImageVector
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
    Canvas(modifier = modifier.size(size)) {
        val sx = this.size.width / 256f
        val sy = this.size.height / 256f
        withTransform({
            scale(sx, sy, pivot = androidx.compose.ui.geometry.Offset.Zero)
            translate(left = 25f, top = 0f)
        }) {
            val darkTeal = Color(0xFF137A77)
            val brightTeal = Color(0xFF29A69B)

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
    Surface(
        modifier = mod,
        shape = shape,
        color = containerColor ?: p.surface,
        border = BorderStroke(1.dp, borderColor ?: p.border)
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
    val gradient = if (p.isDark) {
        Brush.linearGradient(
            listOf(Color(0x3858B4FF), Color(0x282DD4BF))
        )
    } else {
        Brush.linearGradient(
            listOf(p.accentSoft, p.surfaceTonal)
        )
    }
    val borderCol = if (p.isDark) Color(0x4D58B4FF) else p.border
    val shape = RoundedCornerShape(22.dp)
    Box(
        modifier = modifier
            .fillMaxWidth()
            .clip(shape)
            .background(gradient)
            .border(1.dp, borderCol, shape)
            .padding(16.dp)
    ) {
        Column(content = content)
    }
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
                    .size(11.dp)
                    .clip(CircleShape)
                    .background(dotColor)
                    .border(2.dp, p.surface, CircleShape)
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
    switchTag: String? = null
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = modifier
            .fillMaxWidth()
            .clickable { onCheckedChange(!checked) }
            .padding(horizontal = 14.dp, vertical = 11.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Column(modifier = Modifier.weight(1f)) {
            Text(title, color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
            if (!subtitle.isNullOrBlank()) {
                Spacer(Modifier.height(2.dp))
                Text(subtitle, color = p.textSub, fontSize = 11.5.sp)
            }
        }
        Spacer(Modifier.width(10.dp))
        Switch(
            checked = checked,
            onCheckedChange = onCheckedChange,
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

/**
 * Variant C bottom floating rounded frosted-glass pill navigation island (automatically adapts light/dark palette and border across all three themes).
 */
@Composable
fun FloatingGlassNavBar(
    currentTab: MainNavTab,
    onSelectTab: (MainNavTab) -> Unit,
    showMeetingTab: Boolean = false,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    Surface(
        modifier = modifier
            .fillMaxWidth()
            .navigationBarsPadding()
            .padding(horizontal = 16.dp, vertical = 10.dp)
            .testTag(CohavoraTestTags.NAV_BAR),
        shape = RoundedCornerShape(999.dp),
        color = p.glassBg,
        border = BorderStroke(1.dp, p.glassBorder),
        shadowElevation = if (p.isDark) 14.dp else 8.dp
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 8.dp, vertical = 6.dp),
            horizontalArrangement = Arrangement.SpaceAround,
            verticalAlignment = Alignment.CenterVertically
        ) {
            val items = buildList {
                add(MainNavTab.Home to Icons.Rounded.CalendarMonth)
                add(MainNavTab.Contacts to Icons.Rounded.Contacts)
                if (showMeetingTab) {
                    add(MainNavTab.Meeting to Icons.Rounded.Videocam)
                }
                add(MainNavTab.Settings to Icons.Rounded.Settings)
            }
            items.forEach { (tab, icon) ->
                val isSelected = tab == currentTab
                val tabTag = when (tab) {
                    MainNavTab.Home -> CohavoraTestTags.NAV_TAB_HOME
                    MainNavTab.Contacts -> CohavoraTestTags.NAV_TAB_CONTACTS
                    MainNavTab.Meeting -> CohavoraTestTags.NAV_TAB_MEETING
                    MainNavTab.Settings -> CohavoraTestTags.NAV_TAB_SETTINGS
                }
                val tabLabel = tr(tab.labelRef)
                Column(
                    modifier = Modifier
                        .weight(1f)
                        .clip(RoundedCornerShape(999.dp))
                        .testTag(tabTag)
                        .semantics { selected = isSelected }
                        .clickable { onSelectTab(tab) }
                        .padding(vertical = 4.dp),
                    horizontalAlignment = Alignment.CenterHorizontally
                ) {
                    Box(
                        modifier = Modifier
                            .width(48.dp)
                            .height(28.dp)
                            .clip(RoundedCornerShape(999.dp))
                            .background(if (isSelected) p.accentSoft else Color.Transparent),
                        contentAlignment = Alignment.Center
                    ) {
                        Icon(
                            imageVector = icon,
                            contentDescription = tabLabel,
                            tint = if (isSelected) p.accent else p.textMuted,
                            modifier = Modifier.size(19.dp)
                        )
                        if (tab == MainNavTab.Meeting) {
                            Box(
                                modifier = Modifier
                                    .align(Alignment.TopEnd)
                                    .padding(top = 4.dp, end = 8.dp)
                                    .size(6.dp)
                                    .clip(CircleShape)
                                    .background(p.success)
                            )
                        }
                    }
                    Spacer(Modifier.height(2.dp))
                    Text(
                        text = tabLabel,
                        color = if (isSelected) p.accent else p.textMuted,
                        fontSize = 10.5.sp,
                        fontWeight = if (isSelected) FontWeight.Bold else FontWeight.SemiBold,
                        maxLines = 1
                    )
                }
            }
        }
    }
}
