// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.designsystem

import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.VisualEffectMode
import android.animation.ValueAnimator
import android.content.Context
import android.graphics.RuntimeShader
import android.graphics.SurfaceTexture
import android.net.Uri
import android.os.Build
import android.view.Surface
import android.view.TextureView
import android.view.View
import androidx.annotation.RequiresApi
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Modifier
import androidx.compose.ui.MotionDurationScale
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.graphics.ShaderBrush
import androidx.compose.ui.graphics.toArgb
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.boundsInWindow
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalInspectionMode
import androidx.compose.ui.viewinterop.AndroidView
import java.io.ByteArrayOutputStream
import java.io.File
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

// Explicit values match the native Scene and State enums.
enum class EffectScene(val code: Int) {
    Login(0),
    Home(1),
    Hero(2),
    Assistant(3),
    Minutes(4),
    Panel(5),
    FullWindow(6),
    FullSidebar(7),
    RoomPerimeter(8),
}
enum class EffectState(val code: Int) { Idle(0), Processing(1), Completed(2), Failed(3), Suspended(4) }

object EffectBridge {
    init { System.loadLibrary("cohavora_kernel_jni") }
    external fun attach(surface: Surface, scene: Int): Int
    external fun configure(id: Int, state: Int, background: Int, accent: Int, density: Float, effect: Int)
    external fun touch(id: Int, x: Float, y: Float, active: Boolean)
    external fun detach(id: Int)
    external fun validateThemeZip(zipBytes: ByteArray): Array<String>
    external fun validateThemeShareCode(code: String): Array<String>
    external fun setCustomThemeZip(id: Int, zipBytes: ByteArray): Array<String>
    external fun setCustomThemeShareCode(id: Int, code: String): Array<String>
    external fun clearCustomTheme(id: Int)
    external fun setMobileIdlePowerSave(enabled: Boolean)
    external fun resolveEffectiveTone(userTone: Int, tonePolicy: Int, bgRgb: Int, meanLuma: Float): Int
}

data class CustomThemeApplyResult(
    val ok: Boolean,
    val errorCode: String,
    val errorMessage: String,
    val themeName: String,
    val tonePolicy: Int = 0,
    val backgroundRgb: Int = 0,
    val meanLuma: Float = -1f,
)

enum class CustomThemeRestoreStatus {
    Restored,
    EmptyOrInvalid,
    TransientIoError,
}

internal interface CustomThemeNativePort {
    fun validateThemeZip(zipBytes: ByteArray): Array<String>
    fun validateThemeShareCode(code: String): Array<String>
    fun setCustomThemeZip(id: Int, zipBytes: ByteArray): Array<String>
    fun setCustomThemeShareCode(id: Int, code: String): Array<String>
    fun clearCustomTheme(id: Int)
    fun resolveEffectiveTone(userTone: Int, tonePolicy: Int, bgRgb: Int, meanLuma: Float): Int
}

private object DefaultCustomThemeNativePort : CustomThemeNativePort {
    override fun validateThemeZip(zipBytes: ByteArray): Array<String> =
        EffectBridge.validateThemeZip(zipBytes)
    override fun validateThemeShareCode(code: String): Array<String> =
        EffectBridge.validateThemeShareCode(code)
    override fun setCustomThemeZip(id: Int, zipBytes: ByteArray): Array<String> =
        EffectBridge.setCustomThemeZip(id, zipBytes)
    override fun setCustomThemeShareCode(id: Int, code: String): Array<String> =
        EffectBridge.setCustomThemeShareCode(id, code)
    override fun clearCustomTheme(id: Int) =
        EffectBridge.clearCustomTheme(id)
    override fun resolveEffectiveTone(userTone: Int, tonePolicy: Int, bgRgb: Int, meanLuma: Float): Int =
        EffectBridge.resolveEffectiveTone(userTone, tonePolicy, bgRgb, meanLuma)
}

object CustomThemeHost {
    private const val MAX_ARCHIVE_BYTES = 20 * 1024 * 1024
    private const val DIR_NAME = "visual_effects"
    private const val POINTER_FILE = "active_theme.ptr"
    private const val LEGACY_ZIP_FILE_NAME = "custom_theme.cohatheme"
    private const val LEGACY_SHARE_FILE_NAME = "custom_theme.share"
    private const val LEGACY_ACTIVE_SOURCE_FILE = "active_source.txt"

    @Volatile
    internal var nativePort: CustomThemeNativePort = DefaultCustomThemeNativePort

    private val requestSeq = AtomicLong(0L)
    private val fileSeq = AtomicLong(0L)
    private val persistLock = Any()
    private val nativeLock = Any()
    private val persistExecutor = Executors.newSingleThreadExecutor { r ->
        Thread(r, "cohavora-theme-persist").apply { isDaemon = true }
    }

    @Volatile
    private var restoredOnProcess = false

    var loadedThemeName by mutableStateOf("")
        private set
    var hasCustomThemeLoaded by mutableStateOf(false)
        private set
    var loadedTonePolicy by mutableStateOf(0)
        private set
    var loadedBackgroundRgb by mutableStateOf(0)
        private set
    var loadedMeanLuma by mutableStateOf(-1f)
        private set

    fun beginRequest(): Long = requestSeq.incrementAndGet()
    fun invalidatePendingRequests(): Long = requestSeq.incrementAndGet()
    fun currentRequestSeq(): Long = requestSeq.get()

    internal fun awaitPersistForTest() {
        persistExecutor.submit {}.get()
    }

    internal fun resetForTest() {
        awaitPersistForTest()
        synchronized(persistLock) {
            synchronized(nativeLock) {
                nativePort = DefaultCustomThemeNativePort
                loadedThemeName = ""
                loadedTonePolicy = 0
                loadedBackgroundRgb = 0
                loadedMeanLuma = -1f
                hasCustomThemeLoaded = false
                restoredOnProcess = false
            }
        }
    }

    fun resolveEffectiveAppearance(
        userSelected: AppearanceMode,
        visualEffectMode: VisualEffectMode,
    ): AppearanceMode {
        if (visualEffectMode != VisualEffectMode.Custom || !hasCustomThemeLoaded) {
            return userSelected
        }
        val userTone = when (userSelected) {
            AppearanceMode.Obsidian -> 1
            AppearanceMode.Teal -> 2
            else -> 0
        }
        return when (nativePort.resolveEffectiveTone(userTone, loadedTonePolicy, loadedBackgroundRgb, loadedMeanLuma)) {
            1 -> AppearanceMode.Obsidian
            2 -> AppearanceMode.Teal
            else -> AppearanceMode.BusinessLight
        }
    }

    private fun parseNativeResult(arr: Array<String>?): CustomThemeApplyResult {
        if (arr == null || arr.isEmpty()) {
            return CustomThemeApplyResult(false, "NATIVE_ERROR", "Theme validation failed.", "")
        }
        val ok = arr.getOrNull(0) == "1"
        val code = arr.getOrNull(1).orEmpty()
        val msg = arr.getOrNull(2).orEmpty()
        val name = arr.getOrNull(3).orEmpty()
        val tonePolicy = arr.getOrNull(4)?.toIntOrNull() ?: 0
        val bgRgb = arr.getOrNull(5)?.toLongOrNull()?.toInt() ?: 0
        val meanLuma = arr.getOrNull(6)?.toFloatOrNull()?.takeIf { it.isFinite() } ?: -1f
        return CustomThemeApplyResult(ok, code, msg, name, tonePolicy, bgRgb, meanLuma)
    }

    private fun themeDir(context: Context): File =
        File(context.applicationContext.filesDir, DIR_NAME)

    fun readBoundedUriBytes(context: Context, uri: Uri): ByteArray? {
        return try {
            context.contentResolver.openInputStream(uri)?.use { stream ->
                val out = ByteArrayOutputStream()
                val buf = ByteArray(16384)
                var total = 0
                while (true) {
                    val read = stream.read(buf)
                    if (read <= 0) break
                    total += read
                    if (total > MAX_ARCHIVE_BYTES) return null
                    out.write(buf, 0, read)
                }
                if (total <= 0) null else out.toByteArray()
            }
        } catch (_: Exception) {
            null
        }
    }

    private fun writeAtomicBytes(dir: File, fileName: String, bytes: ByteArray): Boolean {
        return try {
            if (!dir.exists() && !dir.mkdirs()) return false
            val target = File(dir, fileName)
            val tmp = File(dir, "$fileName.tmp")
            try {
                java.io.FileOutputStream(tmp).use { fos ->
                    fos.write(bytes)
                    fos.flush()
                    fos.fd.sync()
                }
                if (tmp.length() != bytes.size.toLong()) {
                    tmp.delete()
                    return false
                }
                if (tmp.renameTo(target)) {
                    true
                } else {
                    // Fallback on filesystems that refuse rename over an existing target.
                    val backup = File(dir, "$fileName.bak")
                    if (backup.exists()) backup.delete()
                    val hadTarget = target.exists()
                    if (hadTarget && !target.renameTo(backup)) {
                        tmp.delete()
                        return false
                    }
                    if (tmp.renameTo(target)) {
                        if (hadTarget) backup.delete()
                        true
                    } else {
                        if (hadTarget && backup.exists()) backup.renameTo(target)
                        tmp.delete()
                        false
                    }
                }
            } catch (_: Throwable) {
                runCatching { tmp.delete() }
                false
            }
        } catch (_: Throwable) {
            false
        }
    }

    private fun isSafeSingleSegmentName(name: String): Boolean {
        return name.isNotEmpty() &&
            !name.contains('/') &&
            !name.contains('\\') &&
            !name.contains("..") &&
            !name.contains('\u0000')
    }

    private fun sweepOldThemeFiles(dir: File, keepFileName: String?) {
        runCatching {
            dir.listFiles()?.forEach { f ->
                if (!f.isFile) return@forEach
                val n = f.name
                if (n == POINTER_FILE || (keepFileName != null && n == keepFileName)) return@forEach
                if (n.startsWith("theme_") ||
                    n == LEGACY_ZIP_FILE_NAME ||
                    n == LEGACY_SHARE_FILE_NAME ||
                    n == LEGACY_ACTIVE_SOURCE_FILE ||
                    n.endsWith(".tmp") ||
                    n.endsWith(".bak")
                ) {
                    runCatching { f.delete() }
                }
            }
        }
    }

    private fun readZipForRestore(zipFile: File): Pair<CustomThemeRestoreStatus, CustomThemeApplyResult?> {
        if (!zipFile.isFile) return CustomThemeRestoreStatus.EmptyOrInvalid to null
        val len = zipFile.length()
        if (len !in 1..MAX_ARCHIVE_BYTES) return CustomThemeRestoreStatus.EmptyOrInvalid to null
        val bytes = try {
            zipFile.readBytes()
        } catch (_: Throwable) {
            return CustomThemeRestoreStatus.TransientIoError to null
        }
        if (bytes.isEmpty()) return CustomThemeRestoreStatus.EmptyOrInvalid to null
        val res = parseNativeResult(nativePort.validateThemeZip(bytes))
        return if (res.ok) CustomThemeRestoreStatus.Restored to res.copy(errorMessage = "")
        else CustomThemeRestoreStatus.EmptyOrInvalid to null
    }

    private fun readShareForRestore(shareFile: File): Pair<CustomThemeRestoreStatus, String?> {
        if (!shareFile.isFile) return CustomThemeRestoreStatus.EmptyOrInvalid to null
        val code = try {
            shareFile.readText(Charsets.UTF_8).trim()
        } catch (_: Throwable) {
            return CustomThemeRestoreStatus.TransientIoError to null
        }
        if (code.isEmpty()) return CustomThemeRestoreStatus.EmptyOrInvalid to null
        val res = parseNativeResult(nativePort.validateThemeShareCode(code))
        return if (res.ok) CustomThemeRestoreStatus.Restored to code
        else CustomThemeRestoreStatus.EmptyOrInvalid to null
    }

    private fun commitRestoredZipLocked(zipFile: File, expectedSeq: Long): CustomThemeRestoreStatus {
        val len = zipFile.length()
        if (len !in 1..MAX_ARCHIVE_BYTES) return CustomThemeRestoreStatus.EmptyOrInvalid
        val bytes = try {
            zipFile.readBytes()
        } catch (_: Throwable) {
            return CustomThemeRestoreStatus.TransientIoError
        }
        if (bytes.isEmpty()) return CustomThemeRestoreStatus.EmptyOrInvalid
        val valid = parseNativeResult(nativePort.validateThemeZip(bytes))
        if (!valid.ok) return CustomThemeRestoreStatus.EmptyOrInvalid
        return synchronized(nativeLock) {
            if (expectedSeq != requestSeq.get()) return@synchronized CustomThemeRestoreStatus.EmptyOrInvalid
            val res = parseNativeResult(nativePort.setCustomThemeZip(0, bytes))
            if (!res.ok) return@synchronized CustomThemeRestoreStatus.EmptyOrInvalid
            loadedThemeName = res.themeName
            loadedTonePolicy = res.tonePolicy
            loadedBackgroundRgb = res.backgroundRgb
            loadedMeanLuma = res.meanLuma
            hasCustomThemeLoaded = true
            restoredOnProcess = true
            CustomThemeRestoreStatus.Restored
        }
    }

    private fun commitRestoredShareLocked(shareFile: File, expectedSeq: Long): CustomThemeRestoreStatus {
        val code = try {
            shareFile.readText(Charsets.UTF_8).trim()
        } catch (_: Throwable) {
            return CustomThemeRestoreStatus.TransientIoError
        }
        if (code.isEmpty()) return CustomThemeRestoreStatus.EmptyOrInvalid
        val valid = parseNativeResult(nativePort.validateThemeShareCode(code))
        if (!valid.ok) return CustomThemeRestoreStatus.EmptyOrInvalid
        return synchronized(nativeLock) {
            if (expectedSeq != requestSeq.get()) return@synchronized CustomThemeRestoreStatus.EmptyOrInvalid
            val res = parseNativeResult(nativePort.setCustomThemeShareCode(0, code))
            if (!res.ok) return@synchronized CustomThemeRestoreStatus.EmptyOrInvalid
            loadedThemeName = res.themeName
            loadedTonePolicy = res.tonePolicy
            loadedBackgroundRgb = res.backgroundRgb
            loadedMeanLuma = res.meanLuma
            hasCustomThemeLoaded = true
            restoredOnProcess = true
            CustomThemeRestoreStatus.Restored
        }
    }

    fun restoreIfSavedDetailed(context: Context): CustomThemeRestoreStatus =
        restoreIfSavedDetailedInDir(themeDir(context))

    internal fun restoreIfSavedDetailedInDir(dir: File): CustomThemeRestoreStatus {
        val expectedSeq = requestSeq.get()
        if (restoredOnProcess) {
            return if (hasCustomThemeLoaded) CustomThemeRestoreStatus.Restored
            else CustomThemeRestoreStatus.EmptyOrInvalid
        }
        val ptrFile = File(dir, POINTER_FILE)
        val status: CustomThemeRestoreStatus = synchronized(persistLock) {
            if (expectedSeq != requestSeq.get()) return@synchronized CustomThemeRestoreStatus.EmptyOrInvalid
            if (restoredOnProcess) {
                return@synchronized if (hasCustomThemeLoaded) CustomThemeRestoreStatus.Restored
                else CustomThemeRestoreStatus.EmptyOrInvalid
            }
            if (ptrFile.exists()) {
                val ptr = try {
                    ptrFile.readText(Charsets.UTF_8).trim()
                } catch (_: Throwable) {
                    return@synchronized CustomThemeRestoreStatus.TransientIoError
                }
                if (ptr.isEmpty() || ptr == "none") {
                    CustomThemeRestoreStatus.EmptyOrInvalid
                } else if (ptr.startsWith("zip:")) {
                    val fileName = ptr.removePrefix("zip:").trim()
                    if (!isSafeSingleSegmentName(fileName)) CustomThemeRestoreStatus.EmptyOrInvalid
                    else commitRestoredZipLocked(File(dir, fileName), expectedSeq)
                } else if (ptr.startsWith("share:")) {
                    val fileName = ptr.removePrefix("share:").trim()
                    if (!isSafeSingleSegmentName(fileName)) CustomThemeRestoreStatus.EmptyOrInvalid
                    else commitRestoredShareLocked(File(dir, fileName), expectedSeq)
                } else {
                    CustomThemeRestoreStatus.EmptyOrInvalid
                }
            } else {
                // Legacy one-time fallback before active_theme.ptr existed.
                val legacyZip = File(dir, LEGACY_ZIP_FILE_NAME)
                val legacyShare = File(dir, LEGACY_SHARE_FILE_NAME)
                val activeSource = runCatching {
                    File(dir, LEGACY_ACTIVE_SOURCE_FILE).readText(Charsets.UTF_8).trim().lowercase()
                }.getOrNull().orEmpty()
                val first = if (activeSource == "share") {
                    commitRestoredShareLocked(legacyShare, expectedSeq)
                } else {
                    commitRestoredZipLocked(legacyZip, expectedSeq)
                }
                if (first == CustomThemeRestoreStatus.Restored) {
                    val target = if (activeSource == "share") "share:$LEGACY_SHARE_FILE_NAME" else "zip:$LEGACY_ZIP_FILE_NAME"
                    writeAtomicBytes(dir, POINTER_FILE, target.toByteArray(Charsets.UTF_8))
                    first
                } else {
                    val second = if (activeSource == "share") {
                        commitRestoredZipLocked(legacyZip, expectedSeq)
                    } else {
                        commitRestoredShareLocked(legacyShare, expectedSeq)
                    }
                    if (second == CustomThemeRestoreStatus.Restored) {
                        val target = if (activeSource == "share") "zip:$LEGACY_ZIP_FILE_NAME" else "share:$LEGACY_SHARE_FILE_NAME"
                        writeAtomicBytes(dir, POINTER_FILE, target.toByteArray(Charsets.UTF_8))
                    }
                    second
                }
            }
        }
        if (status == CustomThemeRestoreStatus.Restored) return status
        if (status == CustomThemeRestoreStatus.TransientIoError) return status
        synchronized(nativeLock) {
            if (expectedSeq == requestSeq.get()) {
                loadedThemeName = ""
                loadedTonePolicy = 0
                loadedBackgroundRgb = 0
                loadedMeanLuma = -1f
                hasCustomThemeLoaded = false
                restoredOnProcess = true
            }
        }
        return CustomThemeRestoreStatus.EmptyOrInvalid
    }

    fun restoreIfSaved(context: Context): Boolean =
        restoreIfSavedDetailed(context) == CustomThemeRestoreStatus.Restored

    fun applyZipBytes(context: Context, bytes: ByteArray, reqSeq: Long = beginRequest()): CustomThemeApplyResult =
        applyZipBytesInDir(themeDir(context), bytes, reqSeq)

    internal fun applyZipBytesInDir(dir: File, bytes: ByteArray, reqSeq: Long = beginRequest()): CustomThemeApplyResult {
        val check = parseNativeResult(nativePort.validateThemeZip(bytes))
        if (!check.ok) return check
        if (reqSeq != requestSeq.get()) {
            return CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
        }
        val candidateName = "theme_${System.currentTimeMillis()}_${fileSeq.incrementAndGet()}.cohatheme"
        val candidateFile = File(dir, candidateName)
        return synchronized(persistLock) {
            if (reqSeq != requestSeq.get()) {
                return@synchronized CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
            }
            if (!writeAtomicBytes(dir, candidateName, bytes)) {
                runCatching { candidateFile.delete() }
                return@synchronized CustomThemeApplyResult(false, "WRITE_FAILED", "Failed to save theme package.", "")
            }
            if (reqSeq != requestSeq.get()) {
                runCatching { candidateFile.delete() }
                return@synchronized CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
            }
            val prevPtrBytes = runCatching {
                val p = File(dir, POINTER_FILE)
                if (p.isFile) p.readBytes() else null
            }.getOrNull()
            val ptrBytes = "zip:$candidateName".toByteArray(Charsets.UTF_8)
            if (!writeAtomicBytes(dir, POINTER_FILE, ptrBytes)) {
                runCatching { candidateFile.delete() }
                return@synchronized CustomThemeApplyResult(false, "WRITE_FAILED", "Failed to commit active theme pointer.", "")
            }
            val nativeOutcome = synchronized(nativeLock) {
                if (reqSeq != requestSeq.get()) {
                    return@synchronized CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
                }
                val res = parseNativeResult(nativePort.setCustomThemeZip(0, bytes))
                if (res.ok) {
                    loadedThemeName = res.themeName
                    loadedTonePolicy = res.tonePolicy
                    loadedBackgroundRgb = res.backgroundRgb
                    loadedMeanLuma = res.meanLuma
                    hasCustomThemeLoaded = true
                    restoredOnProcess = true
                }
                res
            }
            if (!nativeOutcome.ok) {
                if (prevPtrBytes != null) writeAtomicBytes(dir, POINTER_FILE, prevPtrBytes)
                else runCatching { File(dir, POINTER_FILE).delete() }
                runCatching { candidateFile.delete() }
                return@synchronized nativeOutcome
            }
            sweepOldThemeFiles(dir, candidateName)
            nativeOutcome
        }
    }

    fun applyShareCode(context: Context, rawCode: String, reqSeq: Long = beginRequest()): CustomThemeApplyResult =
        applyShareCodeInDir(themeDir(context), rawCode, reqSeq)

    internal fun applyShareCodeInDir(dir: File, rawCode: String, reqSeq: Long = beginRequest()): CustomThemeApplyResult {
        val code = rawCode.trim()
        val check = parseNativeResult(nativePort.validateThemeShareCode(code))
        if (!check.ok) return check
        if (reqSeq != requestSeq.get()) {
            return CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
        }
        val candidateName = "theme_${System.currentTimeMillis()}_${fileSeq.incrementAndGet()}.share"
        val candidateFile = File(dir, candidateName)
        return synchronized(persistLock) {
            if (reqSeq != requestSeq.get()) {
                return@synchronized CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
            }
            if (!writeAtomicBytes(dir, candidateName, code.toByteArray(Charsets.UTF_8))) {
                runCatching { candidateFile.delete() }
                return@synchronized CustomThemeApplyResult(false, "WRITE_FAILED", "Failed to save theme share code.", "")
            }
            if (reqSeq != requestSeq.get()) {
                runCatching { candidateFile.delete() }
                return@synchronized CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
            }
            val prevPtrBytes = runCatching {
                val p = File(dir, POINTER_FILE)
                if (p.isFile) p.readBytes() else null
            }.getOrNull()
            val ptrBytes = "share:$candidateName".toByteArray(Charsets.UTF_8)
            if (!writeAtomicBytes(dir, POINTER_FILE, ptrBytes)) {
                runCatching { candidateFile.delete() }
                return@synchronized CustomThemeApplyResult(false, "WRITE_FAILED", "Failed to commit active theme pointer.", "")
            }
            val nativeOutcome = synchronized(nativeLock) {
                if (reqSeq != requestSeq.get()) {
                    return@synchronized CustomThemeApplyResult(false, "STALE_REQUEST", "", "")
                }
                val res = parseNativeResult(nativePort.setCustomThemeShareCode(0, code))
                if (res.ok) {
                    loadedThemeName = res.themeName
                    loadedTonePolicy = res.tonePolicy
                    loadedBackgroundRgb = res.backgroundRgb
                    loadedMeanLuma = res.meanLuma
                    hasCustomThemeLoaded = true
                    restoredOnProcess = true
                }
                res
            }
            if (!nativeOutcome.ok) {
                if (prevPtrBytes != null) writeAtomicBytes(dir, POINTER_FILE, prevPtrBytes)
                else runCatching { File(dir, POINTER_FILE).delete() }
                runCatching { candidateFile.delete() }
                return@synchronized nativeOutcome
            }
            sweepOldThemeFiles(dir, candidateName)
            nativeOutcome
        }
    }

    fun clear(context: Context) {
        clearInDir(themeDir(context))
    }

    internal fun clearInDir(dir: File) {
        val reqSeq = invalidatePendingRequests()
        synchronized(nativeLock) {
            nativePort.clearCustomTheme(0)
            loadedThemeName = ""
            loadedTonePolicy = 0
            loadedBackgroundRgb = 0
            loadedMeanLuma = -1f
            hasCustomThemeLoaded = false
            restoredOnProcess = true
        }
        persistExecutor.execute {
            synchronized(persistLock) {
                if (reqSeq != requestSeq.get()) return@synchronized
                writeAtomicBytes(dir, POINTER_FILE, "none".toByteArray(Charsets.UTF_8))
                sweepOldThemeFiles(dir, null)
            }
        }
    }
}

private class EffectTexture(context: Context, val scene: EffectScene) :
    TextureView(context), TextureView.SurfaceTextureListener {
    private var id = 0
    private var backgroundColor = 0
    private var accentColor = 0
    private var effect = VisualEffectMode.Nebula
    private var mode = EffectState.Idle
    private var onScreen = false

    init {
        isOpaque = false
        alpha = 0f
        importantForAccessibility = View.IMPORTANT_FOR_ACCESSIBILITY_NO
        surfaceTextureListener = this
    }

    fun applyStyle(background: Int, accent: Int, state: EffectState, style: VisualEffectMode) {
        if (backgroundColor == background && accentColor == accent && mode == state && effect == style) return
        effect = style
        backgroundColor = background
        accentColor = accent
        mode = state
        refresh()
    }

    fun visible(value: Boolean) {
        if (value == onScreen) return
        onScreen = value
        refresh()
    }

    fun point(x: Float, y: Float, pressed: Boolean) {
        if (id != 0) EffectBridge.touch(id, x, y, pressed)
    }

    private fun refresh() {
        if (id == 0) return
        val current = if (onScreen && isShown && windowVisibility == VISIBLE) mode else EffectState.Suspended
        EffectBridge.configure(id, current.code, backgroundColor, accentColor, resources.displayMetrics.density, effect.code)
    }

    override fun onVisibilityAggregated(isVisible: Boolean) {
        super.onVisibilityAggregated(isVisible)
        if (isVisible) refresh() else if (id != 0) {
            EffectBridge.configure(id, EffectState.Suspended.code, backgroundColor, accentColor, 1f, effect.code)
        }
    }

    override fun onSurfaceTextureAvailable(texture: SurfaceTexture, width: Int, height: Int) {
        releaseEffect()
        val window = Surface(texture)
        try {
            id = EffectBridge.attach(window, scene.code)
        } finally {
            window.release()
        }
        refresh()
    }

    override fun onSurfaceTextureSizeChanged(texture: SurfaceTexture, width: Int, height: Int) = refresh()
    override fun onSurfaceTextureUpdated(texture: SurfaceTexture) {
        if (id != 0 && alpha == 0f) alpha = 1f
    }

    fun releaseEffect() {
        if (id != 0) EffectBridge.detach(id)
        id = 0
        alpha = 0f
    }

    override fun onSurfaceTextureDestroyed(texture: SurfaceTexture): Boolean {
        releaseEffect()
        return true
    }
}

private const val AGSL_AMBIENT_SHADER = """
uniform float2 uRes;
uniform float uTime;
uniform float4 uBg;
uniform float4 uAccent;
uniform float uStyle;

half4 main(float2 fragCoord) {
    float2 uv = fragCoord / max(uRes, float2(1.0, 1.0));
    float2 p = uv * 2.0 - 1.0;
    float t = uTime * 0.35;
    float w1 = sin(p.x * 2.1 + t) * cos(p.y * 1.7 - t * 0.8);
    float w2 = cos((p.x + p.y) * 1.8 - t * 0.65);
    float glow = clamp(0.18 + 0.14 * w1 + 0.10 * w2, 0.0, 0.42);
    float aura = (uStyle > 0.5) ? smoothstep(0.95, 0.10, length(p - float2(0.18 * sin(t), 0.14 * cos(t)))) * 0.28 : 0.0;
    float3 col = mix(uBg.rgb, uAccent.rgb, clamp(glow + aura, 0.0, 0.55));
    return half4(half3(col), 1.0h);
}
"""

@RequiresApi(Build.VERSION_CODES.TIRAMISU)
@Composable
private fun AgslAmbientBackdrop(
    bgArgb: Int,
    accentArgb: Int,
    style: VisualEffectMode,
    active: Boolean,
    modifier: Modifier = Modifier,
) {
    val shader = remember { RuntimeShader(AGSL_AMBIENT_SHADER) }
    var elapsedSec by remember { mutableFloatStateOf(0f) }
    LaunchedEffect(active) {
        if (!active) return@LaunchedEffect
        var startNs = 0L
        while (true) {
            withFrameNanos { frameNs ->
                if (startNs == 0L) startNs = frameNs
                elapsedSec = ((frameNs - startNs) / 1_000_000_000.0).toFloat() % 3600f
            }
        }
    }
    val bgR = ((bgArgb shr 16) and 0xFF) / 255f
    val bgG = ((bgArgb shr 8) and 0xFF) / 255f
    val bgB = (bgArgb and 0xFF) / 255f
    val acR = ((accentArgb shr 16) and 0xFF) / 255f
    val acG = ((accentArgb shr 8) and 0xFF) / 255f
    val acB = (accentArgb and 0xFF) / 255f
    val styleCode = if (style == VisualEffectMode.Nebula) 1f else 0f

    Box(
        modifier = modifier.drawWithCache {
            shader.setFloatUniform("uRes", size.width.coerceAtLeast(1f), size.height.coerceAtLeast(1f))
            shader.setFloatUniform("uBg", bgR, bgG, bgB, 1f)
            shader.setFloatUniform("uAccent", acR, acG, acB, 1f)
            shader.setFloatUniform("uStyle", styleCode)
            val brush = ShaderBrush(shader)
            onDrawBehind {
                shader.setFloatUniform("uTime", elapsedSec)
                drawRect(brush = brush)
            }
        }
    )
}

@Composable
fun EffectBox(
    scene: EffectScene,
    modifier: Modifier = Modifier,
    state: EffectState = EffectState.Idle,
    renderBackground: Boolean = true,
    content: @Composable BoxScope.() -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val appContext = LocalContext.current.applicationContext
    // Observe the window's existing scale, including changes while this page is open.
    val motionScale = rememberCoroutineScope().coroutineContext[MotionDurationScale]
    val reduced = motionScale?.let { it.scaleFactor <= 0f } ?: rememberReduceMotionEnabled()
    val effect = LocalVisualEffectMode.current
    val enabled = effect != VisualEffectMode.Simple && renderBackground && !LocalInspectionMode.current && !reduced &&
        (Build.VERSION.SDK_INT < 26 || ValueAnimator.areAnimatorsEnabled())
    LaunchedEffect(effect) {
        if (effect == VisualEffectMode.Custom) {
            withContext(Dispatchers.IO) { CustomThemeHost.restoreIfSaved(appContext) }
        }
    }
    val host = remember(scene) { arrayOfNulls<EffectTexture>(1) }
    val input = if (!enabled || state == EffectState.Suspended || scene == EffectScene.Assistant || scene == EffectScene.Minutes) Modifier
    else Modifier.pointerInput(scene) {
        try {
            awaitPointerEventScope {
                while (true) {
                    val change = awaitPointerEvent(PointerEventPass.Final).changes.firstOrNull() ?: continue
                    val w = size.width.coerceAtLeast(1).toFloat()
                    val h = size.height.coerceAtLeast(1).toFloat()
                    val normX = (change.position.x / w).coerceIn(0f, 1f)
                    val normY = (change.position.y / h).coerceIn(0f, 1f)
                    if (normX.isFinite() && normY.isFinite()) {
                        host[0]?.point(
                            normX,
                            normY,
                            change.pressed && !change.isConsumed
                        )
                    }
                }
            }
        } finally {
            host[0]?.point(0f, 0f, false)
        }
    }
    val useAgslGpuBackdrop = enabled &&
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
        effect != VisualEffectMode.Custom &&
        scene != EffectScene.Hero &&
        scene != EffectScene.Login
    val bgArgb = (if (scene == EffectScene.Home || scene == EffectScene.Login || scene == EffectScene.FullWindow || scene == EffectScene.RoomPerimeter) p.bg else p.surface).toArgb()
    val accentArgb = p.accent.toArgb()

    Box(modifier.then(input)) {
        if (useAgslGpuBackdrop && Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            AgslAmbientBackdrop(
                bgArgb = bgArgb,
                accentArgb = accentArgb,
                style = effect,
                active = state != EffectState.Suspended,
                modifier = Modifier.matchParentSize()
            )
        } else if (enabled) {
            AndroidView(
                factory = { context -> EffectTexture(context, scene).also { host[0] = it } },
                modifier = Modifier.matchParentSize().onGloballyPositioned {
                    host[0]?.visible(!it.boundsInWindow().isEmpty)
                },
                onRelease = {
                    it.releaseEffect()
                    if (host[0] === it) host[0] = null
                },
                update = { it.applyStyle(bgArgb, accentArgb, state, effect) }
            )
        }
        if (enabled && effect == VisualEffectMode.Custom) {
            Box(
                modifier = Modifier
                    .matchParentSize()
                    .background(p.bg.copy(alpha = if (p.isDark) 0.16f else 0.12f))
            )
        }
        content()
    }
}
