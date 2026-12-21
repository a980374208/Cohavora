// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.selection.SelectionContainer
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.ContentCopy
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.TextUnit
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import kotlinx.coroutines.delay

private sealed interface MdBlock {
    data class Heading(val level: Int, val text: String) : MdBlock
    data class BlockQuote(val lines: List<String>) : MdBlock
    data class ListItem(val marker: String, val indentLevel: Int, val text: String) : MdBlock
    data class CodeBlock(val language: String, val code: String) : MdBlock
    data class Paragraph(val text: String) : MdBlock
    data object Divider : MdBlock
}

private val MD_HEADING_REGEX = Regex("""^(#{1,4})\s+(.+)$""")
private val MD_UNORDERED_LIST_REGEX = Regex("""^(\s*)[-*+]\s+(.+)$""")
private val MD_ORDERED_LIST_REGEX = Regex("""^(\s*)(\d+\.)\s+(.+)$""")
private val MD_HR_REGEX = Regex("""^([-*_])\1{2,}\s*$""")

@Composable
fun CopilotMarkdownText(
    markdown: String,
    modifier: Modifier = Modifier,
    textColor: Color = CohavoraThemeTokens.palette.text,
    fontSize: TextUnit = 13.sp,
    lineHeight: TextUnit = 19.sp,
) {
    val p = CohavoraThemeTokens.palette
    val blocks = remember(markdown) { parseMarkdownBlocks(markdown) }
    if (blocks.isEmpty()) return

    val inlineCodeBg = if (p.isDark) Color(0xFF283244) else p.surface
    val inlineCodeFg = if (p.isDark) p.accent else p.accent2
    val inlineCodeFontSize = (fontSize.value * 0.92f).sp

    SelectionContainer(modifier = modifier) {
        Column(
            verticalArrangement = Arrangement.spacedBy(6.dp)
        ) {
        blocks.forEach { block ->
            when (block) {
                is MdBlock.Heading -> {
                    val headingSize = when (block.level) {
                        1 -> (fontSize.value + 4f).sp
                        2 -> (fontSize.value + 2.5f).sp
                        3 -> (fontSize.value + 1f).sp
                        else -> fontSize
                    }
                    val headingLineHeight = (headingSize.value + 5f).sp
                    val annotated = remember(block.text, inlineCodeBg, inlineCodeFg, p.accent, headingSize) {
                        buildMarkdownAnnotatedString(
                            text = block.text,
                            codeBg = inlineCodeBg,
                            codeFg = inlineCodeFg,
                            linkColor = p.accent,
                            codeFontSize = (headingSize.value * 0.92f).sp
                        )
                    }
                    Text(
                        text = annotated,
                        color = textColor,
                        fontSize = headingSize,
                        lineHeight = headingLineHeight,
                        fontWeight = FontWeight.Bold
                    )
                }

                is MdBlock.BlockQuote -> {
                    val quoteBg = if (p.isDark) p.surface.copy(alpha = 0.72f) else p.surface.copy(alpha = 0.85f)
                    val quoteText = block.lines.joinToString("\n")
                    val annotated = remember(quoteText, inlineCodeBg, inlineCodeFg, p.accent, inlineCodeFontSize) {
                        buildMarkdownAnnotatedString(
                            text = quoteText,
                            codeBg = inlineCodeBg,
                            codeFg = inlineCodeFg,
                            linkColor = p.accent,
                            codeFontSize = inlineCodeFontSize
                        )
                    }
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .height(IntrinsicSize.Min)
                            .clip(RoundedCornerShape(8.dp))
                            .background(quoteBg)
                    ) {
                        Box(
                            modifier = Modifier
                                .width(3.dp)
                                .fillMaxHeight()
                                .background(p.accent.copy(alpha = 0.75f))
                        )
                        Text(
                            text = annotated,
                            color = p.textSub,
                            fontSize = fontSize,
                            lineHeight = lineHeight,
                            modifier = Modifier.padding(horizontal = 10.dp, vertical = 7.dp)
                        )
                    }
                }

                is MdBlock.ListItem -> {
                    val annotated = remember(block.text, inlineCodeBg, inlineCodeFg, p.accent, inlineCodeFontSize) {
                        buildMarkdownAnnotatedString(
                            text = block.text,
                            codeBg = inlineCodeBg,
                            codeFg = inlineCodeFg,
                            linkColor = p.accent,
                            codeFontSize = inlineCodeFontSize
                        )
                    }
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(start = (block.indentLevel * 12).dp),
                        verticalAlignment = Alignment.Top,
                        horizontalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        Text(
                            text = block.marker,
                            color = p.accent,
                            fontSize = fontSize,
                            lineHeight = lineHeight,
                            fontWeight = FontWeight.Bold
                        )
                        Text(
                            text = annotated,
                            color = textColor,
                            fontSize = fontSize,
                            lineHeight = lineHeight,
                            modifier = Modifier.weight(1f)
                        )
                    }
                }

                is MdBlock.CodeBlock -> {
                    MarkdownCodeBlockCard(
                        language = block.language,
                        code = block.code
                    )
                }

                is MdBlock.Paragraph -> {
                    val annotated = remember(block.text, inlineCodeBg, inlineCodeFg, p.accent, inlineCodeFontSize) {
                        buildMarkdownAnnotatedString(
                            text = block.text,
                            codeBg = inlineCodeBg,
                            codeFg = inlineCodeFg,
                            linkColor = p.accent,
                            codeFontSize = inlineCodeFontSize
                        )
                    }
                    Text(
                        text = annotated,
                        color = textColor,
                        fontSize = fontSize,
                        lineHeight = lineHeight
                    )
                }

                MdBlock.Divider -> {
                    HorizontalDivider(
                        modifier = Modifier.padding(vertical = 2.dp),
                        color = p.border
                    )
                }
            }
        }
        }
    }
}

@Composable
private fun MarkdownCodeBlockCard(
    language: String,
    code: String
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    var copied by remember(code) { mutableStateOf(false) }

    LaunchedEffect(copied) {
        if (copied) {
            delay(1800L)
            copied = false
        }
    }

    val containerBg = if (p.isDark) Color(0xFF0A0E14) else p.surface
    val headerBg = if (p.isDark) p.surface else p.surfaceAlt.copy(alpha = 0.72f)
    val shape = RoundedCornerShape(12.dp)

    Column(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(containerBg)
            .border(1.dp, p.border, shape)
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(headerBg)
                .padding(horizontal = 10.dp, vertical = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Box(
                modifier = Modifier
                    .clip(RoundedCornerShape(6.dp))
                    .background(p.accentSoft)
                    .padding(horizontal = 7.dp, vertical = 2.dp)
            ) {
                Text(
                    text = language.ifBlank { tr(S.ds_copilot_code_label) },
                    color = p.accent,
                    fontSize = 10.5.sp,
                    fontWeight = FontWeight.Bold,
                    fontFamily = FontFamily.Monospace,
                    maxLines = 1
                )
            }
            Row(
                modifier = Modifier
                    .clip(RoundedCornerShape(8.dp))
                    .clickable {
                        copyTextToSystemClipboard(context, "CopilotCode", code)
                        copied = true
                    }
                    .padding(horizontal = 6.dp, vertical = 3.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp)
            ) {
                Icon(
                    imageVector = if (copied) Icons.Rounded.Check else Icons.Rounded.ContentCopy,
                    contentDescription = tr(S.ds_copilot_copy_code_cd),
                    tint = if (copied) p.success else p.textSub,
                    modifier = Modifier.size(13.dp)
                )
                Text(
                    text = tr(if (copied) S.ds_copilot_copied else S.ds_copilot_copy_btn),
                    color = if (copied) p.success else p.textSub,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.SemiBold
                )
            }
        }
        HorizontalDivider(color = p.border)
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .horizontalScroll(rememberScrollState())
                .padding(horizontal = 12.dp, vertical = 10.dp)
        ) {
            Text(
                text = code,
                color = p.text,
                fontSize = 12.sp,
                lineHeight = 17.sp,
                fontFamily = FontFamily.Monospace
            )
        }
    }
}

internal fun copyTextToSystemClipboard(context: Context, label: String, text: String) {
    val cm = context.getSystemService(Context.CLIPBOARD_SERVICE) as? ClipboardManager ?: return
    cm.setPrimaryClip(ClipData.newPlainText(label, text))
}

private fun parseMarkdownBlocks(markdown: String): List<MdBlock> {
    if (markdown.isBlank()) return emptyList()
    val lines = markdown.replace("\r\n", "\n").split('\n')
    val blocks = mutableListOf<MdBlock>()
    var i = 0

    while (i < lines.size) {
        val rawLine = lines[i]
        val trimmedStart = rawLine.trimStart()

        if (trimmedStart.isEmpty()) {
            i++
            continue
        }

        if (trimmedStart.startsWith("```")) {
            val fenceLen = trimmedStart.takeWhile { it == '`' }.length
            val lang = trimmedStart.drop(fenceLen).trim()
            val codeLines = mutableListOf<String>()
            i++
            while (i < lines.size) {
                val candidate = lines[i].trim()
                if (candidate.length >= fenceLen && candidate.all { it == '`' }) {
                    i++
                    break
                }
                codeLines += lines[i]
                i++
            }
            blocks += MdBlock.CodeBlock(language = lang, code = codeLines.joinToString("\n"))
            continue
        }

        if (MD_HR_REGEX.matches(trimmedStart)) {
            blocks += MdBlock.Divider
            i++
            continue
        }

        val headingMatch = MD_HEADING_REGEX.matchEntire(trimmedStart)
        if (headingMatch != null) {
            blocks += MdBlock.Heading(
                level = headingMatch.groupValues[1].length,
                text = headingMatch.groupValues[2].trim()
            )
            i++
            continue
        }

        if (trimmedStart.startsWith(">")) {
            val quoteLines = mutableListOf<String>()
            while (i < lines.size) {
                val qTrimmed = lines[i].trimStart()
                if (!qTrimmed.startsWith(">")) break
                val stripped = qTrimmed.drop(1).let { if (it.startsWith(' ')) it.drop(1) else it }
                quoteLines += stripped
                i++
            }
            blocks += MdBlock.BlockQuote(quoteLines)
            continue
        }

        val unorderedMatch = MD_UNORDERED_LIST_REGEX.matchEntire(rawLine)
        if (unorderedMatch != null) {
            val indent = (unorderedMatch.groupValues[1].length / 2).coerceAtMost(3)
            blocks += MdBlock.ListItem(
                marker = "•",
                indentLevel = indent,
                text = unorderedMatch.groupValues[2]
            )
            i++
            continue
        }

        val orderedMatch = MD_ORDERED_LIST_REGEX.matchEntire(rawLine)
        if (orderedMatch != null) {
            val indent = (orderedMatch.groupValues[1].length / 2).coerceAtMost(3)
            blocks += MdBlock.ListItem(
                marker = orderedMatch.groupValues[2],
                indentLevel = indent,
                text = orderedMatch.groupValues[3]
            )
            i++
            continue
        }

        val paraLines = mutableListOf<String>()
        while (i < lines.size) {
            val cur = lines[i]
            val curTrimmed = cur.trimStart()
            if (curTrimmed.isEmpty() || isBlockStarter(cur, curTrimmed)) {
                break
            }
            paraLines += cur
            i++
        }
        if (paraLines.isNotEmpty()) {
            blocks += MdBlock.Paragraph(paraLines.joinToString("\n"))
        } else {
            blocks += MdBlock.Paragraph(rawLine)
            i++
        }
    }
    return blocks
}

private fun isBlockStarter(rawLine: String, trimmedStart: String): Boolean {
    return trimmedStart.startsWith("```") ||
        trimmedStart.startsWith(">") ||
        MD_HR_REGEX.matches(trimmedStart) ||
        MD_HEADING_REGEX.matches(trimmedStart) ||
        MD_UNORDERED_LIST_REGEX.matches(rawLine) ||
        MD_ORDERED_LIST_REGEX.matches(rawLine)
}

private fun buildMarkdownAnnotatedString(
    text: String,
    codeBg: Color,
    codeFg: Color,
    linkColor: Color,
    codeFontSize: TextUnit,
): AnnotatedString = buildAnnotatedString {
    appendMarkdownInline(
        text = text,
        codeBg = codeBg,
        codeFg = codeFg,
        linkColor = linkColor,
        codeFontSize = codeFontSize
    )
}

private fun AnnotatedString.Builder.appendMarkdownInline(
    text: String,
    codeBg: Color,
    codeFg: Color,
    linkColor: Color,
    codeFontSize: TextUnit,
) {
    var i = 0
    while (i < text.length) {
        val ch = text[i]
        if (ch == '`') {
            val tickCount = if (i + 1 < text.length && text[i + 1] == '`') 2 else 1
            val marker = if (tickCount == 2) "``" else "`"
            val end = text.indexOf(marker, i + tickCount)
            if (end > i + tickCount) {
                val inner = text.substring(i + tickCount, end)
                withStyle(
                    SpanStyle(
                        fontFamily = FontFamily.Monospace,
                        fontSize = codeFontSize,
                        background = codeBg,
                        color = codeFg,
                        fontWeight = FontWeight.Medium
                    )
                ) {
                    append(inner)
                }
                i = end + tickCount
                continue
            }
            append(marker)
            i += tickCount
            continue
        }

        if (i + 1 < text.length && ((ch == '*' && text[i + 1] == '*') || (ch == '_' && text[i + 1] == '_'))) {
            val marker = text.substring(i, i + 2)
            val end = findClosingMarkerOutsideCode(text, i + 2, marker)
            if (end > i + 2) {
                withStyle(SpanStyle(fontWeight = FontWeight.Bold)) {
                    appendMarkdownInline(
                        text = text.substring(i + 2, end),
                        codeBg = codeBg,
                        codeFg = codeFg,
                        linkColor = linkColor,
                        codeFontSize = codeFontSize
                    )
                }
                i = end + 2
                continue
            }
            append(marker)
            i += 2
            continue
        }

        if (ch == '[') {
            val labelEnd = text.indexOf("](", i + 1)
            val urlEnd = if (labelEnd > i + 1) text.indexOf(')', labelEnd + 2) else -1
            if (labelEnd > i + 1 && urlEnd > labelEnd + 2) {
                val label = text.substring(i + 1, labelEnd)
                val url = text.substring(labelEnd + 2, urlEnd)
                if (!label.contains('\n') && !url.contains('\n') && !url.contains(' ')) {
                    withStyle(
                        SpanStyle(
                            color = linkColor,
                            fontWeight = FontWeight.SemiBold,
                            textDecoration = TextDecoration.Underline
                        )
                    ) {
                        append(label)
                    }
                    i = urlEnd + 1
                    continue
                }
            }
        }

        append(ch)
        i++
    }
}

private fun findClosingMarkerOutsideCode(text: String, start: Int, marker: String): Int {
    var i = start
    while (i <= text.length - marker.length) {
        if (text[i] == '`') {
            val closeTick = text.indexOf('`', i + 1)
            if (closeTick > i) {
                i = closeTick + 1
                continue
            }
        }
        if (text.startsWith(marker, i)) {
            return i
        }
        i++
    }
    return -1
}
