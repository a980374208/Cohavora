// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import com.cohavora.core.model.CopilotContextChipKind
import com.cohavora.core.model.CopilotFollowupUi
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotMessageRole
import com.cohavora.core.model.CopilotMessageUi
import com.cohavora.core.model.CopilotSessionData
import com.cohavora.core.model.CopilotToolStepState
import com.cohavora.core.model.CopilotToolStepUi
import com.cohavora.kernel.runCatchingLogged
import java.io.File
import java.net.URI
import java.nio.charset.StandardCharsets
import java.security.MessageDigest
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import org.json.JSONArray
import org.json.JSONObject

/**
 * Multi-session AI Copilot chat history store isolated per account scope.
 * Writes atomically via temp file + renameTo, caps session/message counts, strips image base64
 * payloads on disk to prevent bloat, and exports structured Markdown transcripts.
 */
class AiSessionHistoryStore internal constructor(
    private val baseDir: File,
) {
    private val lock = Any()
    // An empty UI after a failed load is not permission to replace the archive.
    // Absent means this scope has not been checked (e.g. persistence enabled mid-session).
    // null: unreadable; zero size: absent. Never reread the whole archive on autosave.
    private data class ArchiveStamp(val size: Long, val modified: Long)
    private val archiveStamps = mutableMapOf<String, ArchiveStamp?>()

    constructor(context: Context) : this(
        baseDir = resolveDefaultBaseDir(context)
    )

    fun accountScopeKey(serverUrl: String, userId: String): String {
        val cleanUser = userId.trim()
        if (cleanUser.isEmpty()) return GUEST_SCOPE
        val normalizedServer = normalizeServerUrl(serverUrl)
        return sha256HexPrefix32("$normalizedServer|$cleanUser")
    }

    fun loadSessions(scopeKey: String): Pair<String, List<CopilotSessionData>> {
        synchronized(lock) {
            val safeScope = sanitizeScopeKey(scopeKey)
            val target = File(baseDir, "$safeScope.json")
            val backup = File(baseDir, "$safeScope.json.bak")
            archiveStamps[safeScope] = null
            val file = when {
                target.isFile -> target
                target.exists() -> return "" to emptyList()
                backup.isFile -> backup
                else -> {
                    if (!backup.exists() && (!baseDir.exists() || baseDir.canRead())) {
                        archiveStamps[safeScope] = ArchiveStamp(0L, 0L)
                    }
                    return "" to emptyList()
                }
            }
            val len = file.length()
            if (len <= 0L || len > MAX_SESSION_FILE_BYTES) return "" to emptyList()
            return runCatchingLogged<Pair<String, List<CopilotSessionData>>>(LOG_TAG, "loadSessions") {
                val root = JSONObject(file.readText(StandardCharsets.UTF_8))
                if (root.optInt("version", 0) != STORAGE_SCHEMA_VERSION) {
                    return@runCatchingLogged "" to emptyList()
                }
                val sessionsArray = root.optJSONArray("sessions") ?: return@runCatchingLogged "" to emptyList()
                val activeSessionId = root.safeString("activeSessionId")
                val sessions = ArrayList<CopilotSessionData>(
                    sessionsArray.length().coerceAtMost(MAX_PERSISTED_SESSIONS)
                )
                for (i in 0 until sessionsArray.length()) {
                    val obj = sessionsArray.optJSONObject(i) ?: continue
                    val sessionId = obj.safeString("sessionId").trim()
                    if (sessionId.isEmpty()) continue
                    val title = obj.safeString("title")
                    val updatedAtMs = obj.optLong("updatedAtMs", 0L)
                    val msgsArray = obj.optJSONArray("messages")
                    val parsedMsgs = if (msgsArray != null) {
                        val list = ArrayList<CopilotMessageUi>(msgsArray.length())
                        for (j in 0 until msgsArray.length()) {
                            val msgObj = msgsArray.optJSONObject(j) ?: continue
                            list.add(deserializeMessage(msgObj))
                        }
                        if (list.size > MAX_MESSAGES_PER_SESSION) {
                            list.takeLast(MAX_MESSAGES_PER_SESSION)
                        } else {
                            list
                        }
                    } else {
                        emptyList()
                    }
                    sessions.add(
                        CopilotSessionData(
                            sessionId = sessionId,
                            title = title,
                            updatedAtMs = updatedAtMs,
                            messages = parsedMsgs,
                        )
                    )
                    if (sessions.size >= MAX_PERSISTED_SESSIONS) break
                }
                // Recover only after validation; even a backup-only future version must stay intact.
                if (file == target || backup.renameTo(target)) {
                    archiveStamps[safeScope] = ArchiveStamp(len, target.lastModified())
                }
                activeSessionId to sessions
            }.getOrElse { "" to emptyList() }
        }
    }

    fun saveSessions(
        scopeKey: String,
        activeSessionId: String,
        sessions: List<CopilotSessionData>,
    ): Boolean {
        synchronized(lock) {
            val safeScope = sanitizeScopeKey(scopeKey)
            if (safeScope !in archiveStamps) loadSessions(safeScope)
            val expected = archiveStamps[safeScope] ?: return false
            val backup = File(baseDir, "$safeScope.json.bak")
            if (backup.exists() && !backup.isFile) return false
            if (!baseDir.exists() && !baseDir.mkdirs()) {
                return false
            }
            val boundedSessions = sessions
                .filter { it.sessionId.isNotBlank() }
                .sortedByDescending { it.updatedAtMs }
                .take(MAX_PERSISTED_SESSIONS)

            val sessionsArr = JSONArray()
            for (session in boundedSessions) {
                val boundedMessages = if (session.messages.size > MAX_MESSAGES_PER_SESSION) {
                    session.messages.takeLast(MAX_MESSAGES_PER_SESSION)
                } else {
                    session.messages
                }
                val msgsArr = JSONArray()
                for (msg in boundedMessages) {
                    msgsArr.put(serializeMessage(msg))
                }
                sessionsArr.put(
                    JSONObject()
                        .put("sessionId", session.sessionId)
                        .put("title", session.title)
                        .put("updatedAtMs", session.updatedAtMs)
                        .put("messages", msgsArr)
                )
            }

            val root = JSONObject()
                .put("version", STORAGE_SCHEMA_VERSION)
                .put("activeSessionId", activeSessionId)
                .put("sessions", sessionsArr)

            val payloadBytes = root.toString().toByteArray(StandardCharsets.UTF_8)
            if (payloadBytes.size > MAX_SESSION_FILE_BYTES) return false

            val target = File(baseDir, "$safeScope.json")
            val tmp = File(baseDir, "$safeScope.json.tmp")
            return runCatchingLogged(LOG_TAG, "saveSessions") {
                if (expected.size == 0L) {
                    if (target.exists() || backup.exists()) return@runCatchingLogged false
                } else if (!target.isFile || target.length() != expected.size ||
                    target.lastModified() != expected.modified) {
                    return@runCatchingLogged false
                }
                java.io.FileOutputStream(tmp).use { fos ->
                    fos.write(payloadBytes)
                    fos.flush()
                    runCatching { fos.fd.sync() }
                }
                if (!tmp.renameTo(target)) {
                    // Windows File.renameTo refuses to overwrite an existing destination file.
                    // Never delete the previous target unless its backup has been safely committed.
                    if (backup.exists() && !backup.delete()) {
                        tmp.delete()
                        return@runCatchingLogged false
                    }
                    val hadTarget = target.exists()
                    if (hadTarget && !target.renameTo(backup)) {
                        tmp.delete()
                        return@runCatchingLogged false
                    }
                    if (!tmp.renameTo(target)) {
                        if (hadTarget) {
                            backup.renameTo(target)
                        }
                        tmp.delete()
                        return@runCatchingLogged false
                    }
                    if (hadTarget) {
                        backup.delete()
                    }
                }
                archiveStamps[safeScope] = ArchiveStamp(payloadBytes.size.toLong(), target.lastModified())
                true
            }.getOrElse {
                tmp.delete()
                false
            }
        }
    }

    fun clearSessions(scopeKey: String): Boolean {
        synchronized(lock) {
            val safeScope = sanitizeScopeKey(scopeKey)
            for (suffix in listOf(".json.tmp", ".json.bak", ".json")) {
                val file = File(baseDir, "$safeScope$suffix")
                if (!runCatching { !file.exists() || file.delete() }.getOrDefault(false)) return false
            }
            archiveStamps.remove(safeScope)
            return true
        }
    }

    fun exportSessionMarkdown(session: CopilotSessionData): String {
        val sb = StringBuilder()
        val title = session.title.trim().ifBlank { deriveFallbackTitle(session.messages) }
        sb.append("# ").append(title).append('\n')
        if (session.updatedAtMs > 0L) {
            val dateFmt = SimpleDateFormat("yyyy-MM-dd HH:mm", Locale.US)
            sb.append("_Updated: ").append(dateFmt.format(Date(session.updatedAtMs))).append("_\n")
        }
        sb.append('\n')

        val timeFmt = SimpleDateFormat("HH:mm:ss", Locale.US)
        for (msg in session.messages) {
            val roleLabel = when (msg.role) {
                CopilotMessageRole.User -> "## User"
                CopilotMessageRole.Assistant -> "## Assistant"
            }
            sb.append(roleLabel)
            if (msg.createdAtMs > 0L) {
                sb.append(" (").append(timeFmt.format(Date(msg.createdAtMs))).append(')')
            }
            sb.append('\n')

            if (msg.contextChips.isNotEmpty()) {
                sb.append("> Context: ")
                    .append(msg.contextChips.joinToString(", ") { it.hashTag })
                    .append("\n\n")
            }

            val cleanThinking = msg.thinking.trim()
            if (cleanThinking.isNotEmpty()) {
                if (msg.thinkingDurationMs > 0L) {
                    val secs = String.format(Locale.US, "%.1fs", msg.thinkingDurationMs / 1000.0)
                    sb.append("> **Thinking** (").append(secs).append("):\n")
                } else {
                    sb.append("> **Thinking**:\n")
                }
                cleanThinking.lines().forEach { line ->
                    sb.append("> ").append(line).append('\n')
                }
                sb.append('\n')
            }

            if (msg.toolSteps.isNotEmpty()) {
                for (step in msg.toolSteps) {
                    val summarySuffix = step.summary.trim().let {
                        if (it.isNotEmpty()) " — $it" else ""
                    }
                    sb.append("- [")
                        .append(step.state.name)
                        .append("] `")
                        .append(step.toolId)
                        .append("` ")
                        .append(step.title)
                        .append(summarySuffix)
                        .append('\n')
                }
                sb.append('\n')
            }

            val body = msg.content.trim()
            if (body.isNotEmpty()) {
                sb.append(body).append('\n')
            }

            if (msg.images.isNotEmpty()) {
                val names = msg.images.joinToString(", ") { it.fileName.ifBlank { "image" } }
                sb.append("_Attachments: ").append(names).append("_\n")
            }

            if (msg.isError) {
                sb.append("> [Error]\n")
            }

            sb.append('\n')
        }

        return sb.toString().trimEnd() + "\n"
    }

    private fun serializeMessage(msg: CopilotMessageUi): JSONObject {
        val obj = JSONObject()
            .put("id", msg.id)
            .put("role", msg.role.name)
            .put("content", msg.content)
            .put("thinking", msg.thinking)
            .put("thinkingDurationMs", msg.thinkingDurationMs)
            .put("isError", msg.isError)
            .put("createdAtMs", msg.createdAtMs)

        if (msg.images.isNotEmpty()) {
            val imagesArr = JSONArray()
            for (img in msg.images) {
                imagesArr.put(
                    JSONObject()
                        .put("id", img.id)
                        .put("fileName", img.fileName)
                        .put("mimeType", img.mimeType)
                        .put("base64Data", "")
                        .put("width", img.width)
                        .put("height", img.height)
                        .put("originalSizeBytes", img.originalSizeBytes)
                )
            }
            obj.put("images", imagesArr)
        }

        if (msg.contextChips.isNotEmpty()) {
            val chipsArr = JSONArray()
            for (chip in msg.contextChips) {
                chipsArr.put(chip.name)
            }
            obj.put("contextChips", chipsArr)
        }

        if (msg.toolSteps.isNotEmpty()) {
            val stepsArr = JSONArray()
            for (step in msg.toolSteps) {
                stepsArr.put(
                    JSONObject()
                        .put("callId", step.callId)
                        .put("toolId", step.toolId)
                        .put("title", step.title)
                        .put("state", step.state.name)
                        .put("pendingId", step.pendingId)
                        .put("summary", step.summary)
                )
            }
            obj.put("toolSteps", stepsArr)
        }

        if (msg.followups.isNotEmpty()) {
            val followupsArr = JSONArray()
            for (fu in msg.followups) {
                followupsArr.put(
                    JSONObject()
                        .put("label", fu.label)
                        .put("prompt", fu.prompt)
                        .put("primary", fu.primary)
                )
            }
            obj.put("followups", followupsArr)
        }

        return obj
    }

    private fun deserializeMessage(obj: JSONObject): CopilotMessageUi {
        val roleName = obj.safeString("role")
        val role = CopilotMessageRole.entries.firstOrNull {
            it.name.equals(roleName, ignoreCase = true)
        } ?: CopilotMessageRole.User

        val imagesArr = obj.optJSONArray("images")
        val images = if (imagesArr != null) {
            val list = ArrayList<CopilotImageAttachment>(imagesArr.length())
            for (i in 0 until imagesArr.length()) {
                val imgObj = imagesArr.optJSONObject(i) ?: continue
                list.add(
                    CopilotImageAttachment(
                        id = imgObj.safeString("id"),
                        fileName = imgObj.safeString("fileName"),
                        mimeType = imgObj.safeString("mimeType"),
                        base64Data = "",
                        width = imgObj.optInt("width", 0),
                        height = imgObj.optInt("height", 0),
                        originalSizeBytes = imgObj.optLong("originalSizeBytes", 0L),
                    )
                )
            }
            list
        } else {
            emptyList()
        }

        val chipsArr = obj.optJSONArray("contextChips")
        val contextChips = if (chipsArr != null) {
            val list = ArrayList<CopilotContextChipKind>(chipsArr.length())
            for (i in 0 until chipsArr.length()) {
                val raw = chipsArr.optString(i, "")
                val kind = CopilotContextChipKind.entries.firstOrNull {
                    it.name.equals(raw, ignoreCase = true) || it.hashTag.equals(raw, ignoreCase = true)
                }
                if (kind != null) list.add(kind)
            }
            list
        } else {
            emptyList()
        }

        val stepsArr = obj.optJSONArray("toolSteps")
        val toolSteps = if (stepsArr != null) {
            val list = ArrayList<CopilotToolStepUi>(stepsArr.length())
            for (i in 0 until stepsArr.length()) {
                val stepObj = stepsArr.optJSONObject(i) ?: continue
                val stateName = stepObj.safeString("state")
                val state = CopilotToolStepState.entries.firstOrNull {
                    it.name.equals(stateName, ignoreCase = true)
                } ?: CopilotToolStepState.Failed
                list.add(
                    CopilotToolStepUi(
                        callId = stepObj.safeString("callId"),
                        toolId = stepObj.safeString("toolId"),
                        title = stepObj.safeString("title"),
                        state = state,
                        pendingId = stepObj.optLong("pendingId", 0L),
                        summary = stepObj.safeString("summary"),
                    )
                )
            }
            list
        } else {
            emptyList()
        }

        val followupsArr = obj.optJSONArray("followups")
        val followups = if (followupsArr != null) {
            val list = ArrayList<CopilotFollowupUi>(followupsArr.length())
            for (i in 0 until followupsArr.length()) {
                val fuObj = followupsArr.optJSONObject(i) ?: continue
                val label = fuObj.safeString("label")
                val prompt = fuObj.safeString("prompt")
                val primary = fuObj.optBoolean("primary", false)
                if (label.isNotEmpty() || prompt.isNotEmpty()) {
                    list.add(CopilotFollowupUi(label = label, prompt = prompt, primary = primary))
                }
            }
            list
        } else {
            emptyList()
        }

        return CopilotMessageUi(
            id = obj.safeString("id"),
            role = role,
            content = obj.safeString("content"),
            thinking = obj.safeString("thinking"),
            thinkingDurationMs = obj.optLong("thinkingDurationMs", 0L),
            isStreaming = false,
            images = images,
            contextChips = contextChips,
            toolSteps = toolSteps,
            followups = followups,
            isError = obj.optBoolean("isError", false),
            createdAtMs = obj.optLong("createdAtMs", 0L),
        )
    }

    private fun deriveFallbackTitle(messages: List<CopilotMessageUi>): String {
        val firstUserText = messages
            .firstOrNull { it.role == CopilotMessageRole.User && it.content.isNotBlank() }
            ?.content
            ?.trim()
            ?.replace('\n', ' ')
            .orEmpty()
        if (firstUserText.isEmpty()) return "Copilot Session"
        return if (firstUserText.length > 40) firstUserText.take(37) + "..." else firstUserText
    }

    private fun sanitizeScopeKey(raw: String): String {
        val trimmed = raw.trim()
        if (trimmed.isEmpty()) return GUEST_SCOPE
        if (SAFE_SCOPE_REGEX.matches(trimmed)) return trimmed
        return sha256HexPrefix32(trimmed)
    }

    private fun normalizeServerUrl(serverUrl: String): String {
        val trimmed = serverUrl.trim().trimEnd('/')
        if (trimmed.isEmpty()) return ""
        return runCatchingLogged(LOG_TAG, "normalizeServerUrl") {
            val uri = URI(trimmed)
            val scheme = uri.scheme?.lowercase(Locale.ROOT)
            val host = uri.host?.lowercase(Locale.ROOT)
            if (scheme != null && host != null) {
                val portPart = if (uri.port != -1) ":${uri.port}" else ""
                val pathPart = (uri.rawPath ?: "").trimEnd('/')
                "$scheme://$host$portPart$pathPart"
            } else {
                trimmed.lowercase(Locale.ROOT)
            }
        }.getOrElse { trimmed.lowercase(Locale.ROOT) }
    }

    private fun sha256HexPrefix32(input: String): String {
        val digest = MessageDigest.getInstance("SHA-256")
            .digest(input.toByteArray(StandardCharsets.UTF_8))
        return buildString(32) {
            for (i in 0 until 16) {
                val v = digest[i].toInt() and 0xFF
                if (v < 0x10) append('0')
                append(Integer.toHexString(v))
            }
        }
    }

    private fun JSONObject.safeString(key: String, fallback: String = ""): String =
        if (isNull(key)) fallback else optString(key, fallback)

    companion object {
        private const val LOG_TAG = "AiSessionHistoryStore"
        const val MAX_PERSISTED_SESSIONS = 20
        const val MAX_MESSAGES_PER_SESSION = 100
        private const val SESSIONS_DIR_NAME = "ai-sessions"
        private const val GUEST_SCOPE = "guest"
        private const val STORAGE_SCHEMA_VERSION = 1
        private const val MAX_SESSION_FILE_BYTES = 8 * 1024 * 1024
        private val SAFE_SCOPE_REGEX = Regex("^[A-Za-z0-9_-]{1,64}$")

        private fun resolveDefaultBaseDir(context: Context): File {
            val appCtx = context.applicationContext
            val root = runCatchingLogged(LOG_TAG, "resolveDefaultBaseDir") { appCtx.noBackupFilesDir }
                .getOrNull() ?: appCtx.filesDir
            return File(root, SESSIONS_DIR_NAME)
        }
    }
}
