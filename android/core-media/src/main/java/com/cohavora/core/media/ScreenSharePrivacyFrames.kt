// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.graphics.Bitmap
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Paint
import android.graphics.Typeface
import java.nio.ByteBuffer
import kotlin.math.roundToInt

/**
 * Pure pixel-buffer and frame-synthesis helpers for screen-share privacy protection:
 * - Portrait full-screen status bar row cropping calculation;
 * - Zero-copy direct ByteBuffer top-row slicing;
 * - Local RGBA privacy frame generation when sharing is paused.
 */
object ScreenSharePrivacyFrames {
    private const val PRIVACY_BG_R: Byte = 0x13
    private const val PRIVACY_BG_G: Byte = 0x17
    private const val PRIVACY_BG_B: Byte = 0x20
    private const val PRIVACY_BG_A: Byte = 0xFF.toByte()

    fun computeStatusBarCropRows(
        maskEnabled: Boolean,
        statusBarHeightPx: Int,
        displayWidth: Int,
        displayHeight: Int,
        capturedWidth: Int,
        capturedHeight: Int,
        encWidth: Int,
        encHeight: Int
    ): Int {
        if (!maskEnabled ||
            statusBarHeightPx <= 0 ||
            displayWidth <= 0 ||
            displayHeight <= 0 ||
            encWidth <= 0 ||
            encHeight <= 0 ||
            capturedWidth != displayWidth ||
            capturedHeight != displayHeight ||
            capturedHeight <= capturedWidth
        ) {
            return 0
        }
        val rawScaled = statusBarHeightPx * (encHeight.toDouble() / displayHeight.toDouble())
        val maxCrop = encHeight / 4
        val scaled = rawScaled.roundToInt().coerceAtMost(maxCrop)
        if (scaled <= 0) return 0
        var cropRows = ((scaled + 1) / 2) * 2
        if (cropRows > maxCrop) {
            cropRows = (maxCrop / 2) * 2
        }
        if (cropRows < 2) return 0
        val remaining = encHeight - cropRows
        if (remaining < 64 || remaining % 2 != 0) return 0
        return cropRows
    }

    fun sliceTopRowsZeroCopy(
        srcBuf: ByteBuffer,
        rowStride: Int,
        cropRows: Int,
        remainingRows: Int,
        rowBytes: Int
    ): ByteBuffer? {
        if (cropRows <= 0 || remainingRows <= 0 || rowBytes <= 0 || rowStride < rowBytes) {
            return null
        }
        val offset = cropRows.toLong() * rowStride
        val needed = offset + (remainingRows - 1).toLong() * rowStride + rowBytes
        if (srcBuf.remaining().toLong() < needed) {
            return null
        }
        return srcBuf.duplicate().apply { position(position() + offset.toInt()) }.slice()
    }

    fun buildPausedPrivacyFrameRgba(
        width: Int,
        height: Int,
        title: String,
        subtitle: String
    ): ByteBuffer {
        val totalBytesLong = width.toLong() * height.toLong() * 4L
        require(width > 0 && height > 0 && totalBytesLong <= Int.MAX_VALUE) {
            "Invalid privacy frame dimensions ${width}x${height}"
        }
        val totalBytes = totalBytesLong.toInt()
        val buf = ByteBuffer.allocateDirect(totalBytes)

        var bitmap: Bitmap? = null
        val rendered = runCatching {
            val bmp = checkNotNull(Bitmap.createBitmap(width, height, Bitmap.Config.ARGB_8888))
            bitmap = bmp
            val canvas = Canvas(bmp)
            canvas.drawColor(Color.rgb(0x13, 0x17, 0x20))

            val minDim = minOf(width, height).toFloat()
            val maxTextWidth = (width * 0.84f).coerceAtLeast(32f)

            val titlePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                color = 0xFFF3F6FC.toInt()
                textAlign = Paint.Align.CENTER
                typeface = Typeface.DEFAULT_BOLD
                textSize = (minDim * 0.048f).coerceIn(18f, 52f)
            }
            val subtitlePaint = Paint(Paint.ANTI_ALIAS_FLAG).apply {
                color = 0xFF9FB0C9.toInt()
                textAlign = Paint.Align.CENTER
                typeface = Typeface.DEFAULT
                textSize = (minDim * 0.032f).coerceIn(13f, 34f)
            }

            val titleLines = wrapLines(title, titlePaint, maxTextWidth)
            val subtitleLines = wrapLines(subtitle, subtitlePaint, maxTextWidth)
            val titleMetrics = titlePaint.fontMetrics
            val subtitleMetrics = subtitlePaint.fontMetrics
            val titleLineHeight = titleMetrics.descent - titleMetrics.ascent
            val subtitleLineHeight = subtitleMetrics.descent - subtitleMetrics.ascent
            val lineGap = (minDim * 0.012f).coerceIn(4f, 16f)
            val sectionGap = if (titleLines.isNotEmpty() && subtitleLines.isNotEmpty()) {
                (minDim * 0.025f).coerceIn(10f, 32f)
            } else {
                0f
            }

            val totalTitleHeight = if (titleLines.isNotEmpty()) {
                titleLines.size * titleLineHeight + (titleLines.size - 1) * lineGap
            } else {
                0f
            }
            val totalSubtitleHeight = if (subtitleLines.isNotEmpty()) {
                subtitleLines.size * subtitleLineHeight + (subtitleLines.size - 1) * lineGap
            } else {
                0f
            }
            val blockHeight = totalTitleHeight + sectionGap + totalSubtitleHeight
            val centerX = width / 2f
            var y = (height - blockHeight) / 2f

            for ((idx, line) in titleLines.withIndex()) {
                val baseline = y - titleMetrics.ascent
                canvas.drawText(line, centerX, baseline, titlePaint)
                y += titleLineHeight
                if (idx + 1 < titleLines.size) y += lineGap
            }
            y += sectionGap
            for ((idx, line) in subtitleLines.withIndex()) {
                val baseline = y - subtitleMetrics.ascent
                canvas.drawText(line, centerX, baseline, subtitlePaint)
                y += subtitleLineHeight
                if (idx + 1 < subtitleLines.size) y += lineGap
            }

            buf.clear()
            bmp.copyPixelsToBuffer(buf)
            check(buf.position() == totalBytes)
            buf.rewind()
            true
        }.getOrDefault(false)
        runCatching { bitmap?.recycle() }

        if (!rendered) {
            fillFlatSlateRgba(buf, width, height)
        }
        return buf
    }

    private fun wrapLines(text: String, paint: Paint, maxWidth: Float): List<String> {
        val trimmed = text.trim()
        if (trimmed.isEmpty()) return emptyList()
        val lines = ArrayList<String>(4)
        var start = 0
        while (start < trimmed.length) {
            while (start < trimmed.length && trimmed[start].isWhitespace()) start++
            if (start >= trimmed.length) break
            var count = paint.breakText(trimmed, start, trimmed.length, true, maxWidth, null)
            if (count <= 0) count = 1
            var end = start + count
            if (end < trimmed.length && !trimmed[end].isWhitespace()) {
                val spaceIdx = trimmed.lastIndexOf(' ', end - 1)
                if (spaceIdx > start) {
                    end = spaceIdx
                }
            }
            val line = trimmed.substring(start, end).trim()
            if (line.isNotEmpty()) lines += line
            start = end
        }
        return lines
    }

    private fun fillFlatSlateRgba(buf: ByteBuffer, width: Int, height: Int) {
        buf.clear()
        val row = ByteArray(width * 4)
        var i = 0
        while (i < row.size) {
            row[i] = PRIVACY_BG_R
            row[i + 1] = PRIVACY_BG_G
            row[i + 2] = PRIVACY_BG_B
            row[i + 3] = PRIVACY_BG_A
            i += 4
        }
        for (y in 0 until height) {
            buf.put(row)
        }
        buf.rewind()
    }
}
