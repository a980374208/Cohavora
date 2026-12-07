// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.graphics.Bitmap
import android.graphics.BitmapFactory
import android.graphics.Canvas
import android.graphics.Color
import android.graphics.Matrix
import android.media.ExifInterface
import android.net.Uri
import android.provider.OpenableColumns
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CopilotImageAttachment
import java.io.ByteArrayInputStream
import java.io.ByteArrayOutputStream
import java.util.Locale
import java.util.UUID
import kotlin.math.roundToInt

object AiImageAttachmentProcessor {
    const val MAX_IMAGES_PER_MESSAGE = 4
    const val MAX_RAW_IMAGE_BYTES = 10L * 1024L * 1024L
    const val MAX_IMAGE_DIMENSION = 2048
    const val MAX_ENCODED_IMAGE_BYTES = 4 * 1024 * 1024

    private const val INITIAL_JPEG_QUALITY = 85
    private val JPEG_FALLBACK_QUALITIES = intArrayOf(INITIAL_JPEG_QUALITY, 75, 60, 45)
    private val SUPPORTED_INPUT_MIMES = setOf(
        "image/jpeg",
        "image/png",
        "image/webp",
        "image/gif",
        "image/bmp",
        "image/heic",
        "image/heif",
    )
    private const val BASE64_ALPHABET = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/"

    fun computeTargetDimensions(
        srcWidth: Int,
        srcHeight: Int,
        maxDim: Int = MAX_IMAGE_DIMENSION,
    ): Pair<Int, Int> {
        if (srcWidth <= 0 || srcHeight <= 0 || maxDim <= 0) return 0 to 0
        if (srcWidth <= maxDim && srcHeight <= maxDim) return srcWidth to srcHeight
        return if (srcWidth >= srcHeight) {
            val targetH = maxOf(1, (srcHeight.toDouble() * maxDim / srcWidth.toDouble()).roundToInt())
            maxDim to targetH
        } else {
            val targetW = maxOf(1, (srcWidth.toDouble() * maxDim / srcHeight.toDouble()).roundToInt())
            targetW to maxDim
        }
    }

    fun computeSampleSize(
        srcWidth: Int,
        srcHeight: Int,
        maxDim: Int = MAX_IMAGE_DIMENSION,
    ): Int {
        if (srcWidth <= 0 || srcHeight <= 0 || maxDim <= 0) return 1
        var sample = 1
        while ((srcWidth / sample) > maxDim * 2 || (srcHeight / sample) > maxDim * 2) {
            sample *= 2
        }
        return sample
    }

    fun normalizeMimeType(rawMime: String?, fileName: String = ""): String {
        val clean = rawMime?.substringBefore(';')?.trim()?.lowercase(Locale.ROOT).orEmpty()
        when (clean) {
            "image/jpg", "image/pjpeg" -> return "image/jpeg"
            "image/x-png" -> return "image/png"
            "image/x-ms-bmp" -> return "image/bmp"
            in SUPPORTED_INPUT_MIMES -> return clean
        }
        val ext = fileName.trim().substringAfterLast('.', "").lowercase(Locale.ROOT)
        return when (ext) {
            "jpg", "jpeg" -> "image/jpeg"
            "png" -> "image/png"
            "webp" -> "image/webp"
            "gif" -> "image/gif"
            "bmp" -> "image/bmp"
            "heic" -> "image/heic"
            "heif" -> "image/heif"
            else -> clean
        }
    }

    fun isSupportedImageMimeType(rawMime: String?, fileName: String = ""): Boolean =
        normalizeMimeType(rawMime, fileName) in SUPPORTED_INPUT_MIMES

    fun sanitizeOutputFileName(rawName: String?, ext: String = "jpg"): String {
        val baseOnly = rawName.orEmpty()
            .substringAfterLast('/')
            .substringAfterLast('\\')
            .trim()
            .filter { !it.isISOControl() }
            .replace(Regex("\\s+"), "_")
        val stem = baseOnly.substringBeforeLast('.', baseOnly)
            .replace(Regex("[^A-Za-z0-9._-]"), "_")
            .trim('_', '.')
            .take(64)
            .ifBlank { "image" }
        val cleanExt = ext.trim().lowercase(Locale.ROOT).ifBlank { "jpg" }
        return "$stem.$cleanExt"
    }

    internal fun encodeBase64(bytes: ByteArray): String {
        if (bytes.isEmpty()) return ""
        val out = StringBuilder(((bytes.size + 2) / 3) * 4)
        var i = 0
        while (i < bytes.size) {
            val b0 = bytes[i].toInt() and 0xFF
            val hasB1 = i + 1 < bytes.size
            val hasB2 = i + 2 < bytes.size
            val b1 = if (hasB1) bytes[i + 1].toInt() and 0xFF else 0
            val b2 = if (hasB2) bytes[i + 2].toInt() and 0xFF else 0
            val triplet = (b0 shl 16) or (b1 shl 8) or b2
            out.append(BASE64_ALPHABET[(triplet ushr 18) and 0x3F])
            out.append(BASE64_ALPHABET[(triplet ushr 12) and 0x3F])
            out.append(if (hasB1) BASE64_ALPHABET[(triplet ushr 6) and 0x3F] else '=')
            out.append(if (hasB2) BASE64_ALPHABET[triplet and 0x3F] else '=')
            i += 3
        }
        return out.toString()
    }

    fun loadFromUri(context: Context, uri: Uri): Result<CopilotImageAttachment> {
        val resolver = context.contentResolver
            ?: return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed)))

        var displayName = ""
        var reportedSize = -1L
        runCatching {
            resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE), null, null, null)?.use { cursor ->
                if (cursor.moveToFirst()) {
                    val nameIdx = cursor.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                    if (nameIdx >= 0 && !cursor.isNull(nameIdx)) {
                        displayName = cursor.getString(nameIdx).orEmpty()
                    }
                    val sizeIdx = cursor.getColumnIndex(OpenableColumns.SIZE)
                    if (sizeIdx >= 0 && !cursor.isNull(sizeIdx)) {
                        reportedSize = cursor.getLong(sizeIdx)
                    }
                }
            }
        }
        if (displayName.isBlank()) {
            displayName = uri.lastPathSegment.orEmpty()
        }
        if (reportedSize > MAX_RAW_IMAGE_BYTES) {
            return Result.failure(IllegalArgumentException(AppStrings.get(S.media_image_too_large_raw)))
        }

        val mime = runCatching { resolver.getType(uri) }.getOrNull()
        val normalizedMime = normalizeMimeType(mime, displayName)
        if (normalizedMime.isNotBlank() && normalizedMime !in SUPPORTED_INPUT_MIMES) {
            return Result.failure(IllegalArgumentException(AppStrings.get(S.media_image_unsupported_type)))
        }

        val rawBytes = try {
            resolver.openInputStream(uri)?.use { input ->
                val out = ByteArrayOutputStream()
                val buf = ByteArray(16 * 1024)
                var total = 0L
                while (true) {
                    val read = input.read(buf)
                    if (read <= 0) break
                    total += read
                    if (total > MAX_RAW_IMAGE_BYTES) {
                        return Result.failure(IllegalArgumentException(AppStrings.get(S.media_image_too_large_raw)))
                    }
                    out.write(buf, 0, read)
                }
                out.toByteArray()
            } ?: return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed)))
        } catch (ex: Exception) {
            return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed), ex))
        }

        if (rawBytes.isEmpty()) {
            return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed)))
        }

        val boundsOpts = BitmapFactory.Options().apply { inJustDecodeBounds = true }
        BitmapFactory.decodeByteArray(rawBytes, 0, rawBytes.size, boundsOpts)
        val srcW = boundsOpts.outWidth
        val srcH = boundsOpts.outHeight
        if (srcW <= 0 || srcH <= 0) {
            val mimeFromBounds = normalizeMimeType(boundsOpts.outMimeType, displayName)
            val err = if (mimeFromBounds.isNotBlank() && mimeFromBounds !in SUPPORTED_INPUT_MIMES) {
                AppStrings.get(S.media_image_unsupported_type)
            } else {
                AppStrings.get(S.media_image_decode_failed)
            }
            return Result.failure(IllegalArgumentException(err))
        }

        val exifOrientation = runCatching {
            ByteArrayInputStream(rawBytes).use { stream ->
                ExifInterface(stream).getAttributeInt(
                    ExifInterface.TAG_ORIENTATION,
                    ExifInterface.ORIENTATION_NORMAL,
                )
            }
        }.getOrDefault(ExifInterface.ORIENTATION_NORMAL)

        val decodeOpts = BitmapFactory.Options().apply {
            inSampleSize = computeSampleSize(srcW, srcH, MAX_IMAGE_DIMENSION)
            inPreferredConfig = Bitmap.Config.ARGB_8888
        }
        val decoded = BitmapFactory.decodeByteArray(rawBytes, 0, rawBytes.size, decodeOpts)
            ?: return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed)))

        var orientedBitmap: Bitmap? = null
        var finalBitmap: Bitmap? = null
        try {
            val matrix = buildExifMatrix(exifOrientation)
            orientedBitmap = if (!matrix.isIdentity) {
                Bitmap.createBitmap(decoded, 0, 0, decoded.width, decoded.height, matrix, true)
            } else {
                decoded
            }
            val (targetW, targetH) = computeTargetDimensions(
                orientedBitmap.width,
                orientedBitmap.height,
                MAX_IMAGE_DIMENSION,
            )
            if (targetW <= 0 || targetH <= 0) {
                return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed)))
            }

            // Always draw into a fresh opaque Bitmap so EXIF metadata is stripped and transparent pixels blend onto white.
            val cleanBitmap = Bitmap.createBitmap(targetW, targetH, Bitmap.Config.ARGB_8888)
            finalBitmap = cleanBitmap
            val canvas = Canvas(cleanBitmap)
            canvas.drawColor(Color.WHITE)
            val scaleMatrix = Matrix().apply {
                setScale(
                    targetW.toFloat() / orientedBitmap.width.toFloat(),
                    targetH.toFloat() / orientedBitmap.height.toFloat(),
                )
            }
            canvas.drawBitmap(orientedBitmap, scaleMatrix, null)

            var encodedJpeg: ByteArray? = null
            for (quality in JPEG_FALLBACK_QUALITIES) {
                val jpegOut = ByteArrayOutputStream()
                if (!cleanBitmap.compress(Bitmap.CompressFormat.JPEG, quality, jpegOut)) {
                    return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed)))
                }
                val bytes = jpegOut.toByteArray()
                if (bytes.size <= MAX_ENCODED_IMAGE_BYTES) {
                    encodedJpeg = bytes
                    break
                }
            }
            val finalBytes = encodedJpeg
                ?: return Result.failure(IllegalArgumentException(AppStrings.get(S.media_image_too_large_encoded)))

            return Result.success(
                CopilotImageAttachment(
                    id = UUID.randomUUID().toString(),
                    fileName = sanitizeOutputFileName(displayName, ext = "jpg"),
                    mimeType = "image/jpeg",
                    base64Data = encodeBase64(finalBytes),
                    width = targetW,
                    height = targetH,
                    originalSizeBytes = rawBytes.size.toLong(),
                )
            )
        } catch (ex: OutOfMemoryError) {
            return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed), ex))
        } catch (ex: Exception) {
            return Result.failure(IllegalStateException(AppStrings.get(S.media_image_decode_failed), ex))
        } finally {
            if (finalBitmap != null && finalBitmap !== orientedBitmap && finalBitmap !== decoded) {
                runCatching { finalBitmap.recycle() }
            }
            if (orientedBitmap != null && orientedBitmap !== decoded) {
                runCatching { orientedBitmap.recycle() }
            }
            runCatching { decoded.recycle() }
        }
    }

    private fun buildExifMatrix(orientation: Int): Matrix = Matrix().apply {
        when (orientation) {
            ExifInterface.ORIENTATION_FLIP_HORIZONTAL -> setScale(-1f, 1f)
            ExifInterface.ORIENTATION_ROTATE_180 -> setRotate(180f)
            ExifInterface.ORIENTATION_FLIP_VERTICAL -> {
                setRotate(180f)
                postScale(-1f, 1f)
            }
            ExifInterface.ORIENTATION_TRANSPOSE -> {
                setRotate(90f)
                postScale(-1f, 1f)
            }
            ExifInterface.ORIENTATION_ROTATE_90 -> setRotate(90f)
            ExifInterface.ORIENTATION_TRANSVERSE -> {
                setRotate(270f)
                postScale(-1f, 1f)
            }
            ExifInterface.ORIENTATION_ROTATE_270 -> setRotate(270f)
        }
    }
}
