// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.channel

import android.graphics.BitmapFactory
import android.util.Base64
import android.util.LruCache
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.automirrored.rounded.Reply
import androidx.compose.material.icons.automirrored.rounded.Send
import androidx.compose.material.icons.automirrored.rounded.VolumeUp
import androidx.compose.material.icons.rounded.Block
import androidx.compose.material.icons.rounded.Call
import androidx.compose.material.icons.rounded.ChatBubbleOutline
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.EmojiEmotions
import androidx.compose.material.icons.rounded.Favorite
import androidx.compose.material.icons.rounded.FavoriteBorder
import androidx.compose.material.icons.rounded.Group
import androidx.compose.material.icons.rounded.Image
import androidx.compose.material.icons.rounded.MoreVert
import androidx.compose.material.icons.rounded.NotificationsOff
import androidx.compose.material.icons.rounded.PersonAdd
import androidx.compose.material.icons.rounded.PushPin
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Tag
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.alpha
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.scale
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.ImageBitmap
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStringRef
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.ChannelMessageUi
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.DmMessageUi
import com.cohavora.core.model.DmThreadUi
import com.cohavora.core.model.GuildChannelUi
import com.cohavora.core.model.GuildMemberUi
import com.cohavora.core.model.GuildPermissions
import com.cohavora.core.model.GuildSnapshotUi
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.ResolvedAppLanguage
import com.cohavora.core.network.OpenMeetingEndpoints
import com.cohavora.kernel.GuildPolicyNative
import java.io.ByteArrayOutputStream
import java.net.HttpURLConnection
import java.net.Proxy
import java.net.URL
import java.security.KeyStore
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import javax.net.ssl.HttpsURLConnection
import javax.net.ssl.SSLContext
import javax.net.ssl.SSLSocketFactory
import javax.net.ssl.TrustManagerFactory
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.withContext

private val QUICK_REACTION_EMOJIS = listOf("👍", "❤️", "🔥", "🎉", "😂", "👀")

private data class StickerVisualSpec(
    val emoji: String,
    val labelRef: AppStringRef?,
    val fallbackText: String,
    val accent: Color,
)

private fun resolveStickerVisual(rawKey: String, fallbackAccent: Color): StickerVisualSpec {
    val key = rawKey.trim().lowercase(Locale.ROOT)
    return when (key) {
        "fist_pump" -> StickerVisualSpec("✊", S.ch_sticker_fist_pump, "", Color(0xFFF59E0B))
        "laugh_slap" -> StickerVisualSpec("🤣", S.ch_sticker_laugh_slap, "", Color(0xFFFBBF24))
        "fire_hype" -> StickerVisualSpec("🔥", S.ch_sticker_fire_hype, "", Color(0xFFEF4444))
        "heart_pulse" -> StickerVisualSpec("💖", S.ch_sticker_heart_pulse, "", Color(0xFFEC4899))
        "party_cheers" -> StickerVisualSpec("🎉", S.ch_sticker_party_cheers, "", Color(0xFF8B5CF6))
        "peek_eyes" -> StickerVisualSpec("👀", S.ch_sticker_peek_eyes, "", Color(0xFF38BDF8))
        "trophy_gg" -> StickerVisualSpec("🏆", S.ch_sticker_trophy_gg, "", Color(0xFF22C55E))
        "sleep_fish" -> StickerVisualSpec("🐟", S.ch_sticker_sleep_fish, "", Color(0xFF14B8A6))
        else -> StickerVisualSpec("✨", null, rawKey.trim(), fallbackAccent)
    }
}

internal object ChannelInlineBitmapCache {
    private const val MAX_CACHE_KIB = 12 * 1024
    private const val MAX_DOWNLOAD_BYTES = 4 * 1024 * 1024
    private const val MAX_BASE64_CHARS = (MAX_DOWNLOAD_BYTES * 4 / 3) + 1024
    private const val MAX_IMAGE_DIMENSION = 8192
    private const val MAX_IMAGE_PIXELS = 33_554_432L
    private val trustedSslSocketFactory: SSLSocketFactory? by lazy {
        runCatching {
            val tmf = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm())
            tmf.init(null as KeyStore?)
            val ctx = SSLContext.getInstance("TLS")
            ctx.init(null, tmf.trustManagers, null)
            ctx.socketFactory
        }.getOrNull()
    }
    private val cache = object : LruCache<String, ImageBitmap>(MAX_CACHE_KIB) {
        override fun sizeOf(key: String, value: ImageBitmap): Int {
            val bytes = value.width.toLong() * value.height.toLong() * 4L
            return ((bytes + 1023L) / 1024L).coerceAtLeast(1L).coerceAtMost(MAX_CACHE_KIB.toLong()).toInt()
        }
    }

    fun get(key: String): ImageBitmap? = synchronized(cache) { cache.get(key) }

    fun put(key: String, bmp: ImageBitmap) {
        synchronized(cache) { cache.put(key, bmp) }
    }

    fun clearCache() {
        synchronized(cache) { cache.evictAll() }
    }

    fun decodeFromUrl(rawUrl: String, maxDimPx: Int): ImageBitmap? {
        val resolvedUrl = OpenMeetingEndpoints.resolveMediaUrl(rawUrl)
        if (resolvedUrl.isEmpty()) return null
        val cacheKey = "$maxDimPx|$resolvedUrl"
        get(cacheKey)?.let { return it }
        val bytes: ByteArray = when {
            resolvedUrl.startsWith("data:image/", ignoreCase = true) -> {
                val comma = resolvedUrl.indexOf(',')
                if (comma < 0) return null
                val payload = resolvedUrl.substring(comma + 1)
                if (payload.length > MAX_BASE64_CHARS) return null
                runCatching { Base64.decode(payload, Base64.DEFAULT) }.getOrNull()
                    ?.takeIf { it.isNotEmpty() && it.size <= MAX_DOWNLOAD_BYTES }
                    ?: return null
            }
            resolvedUrl.startsWith("https://", ignoreCase = true) ||
                resolvedUrl.startsWith("http://", ignoreCase = true) -> {
                downloadBoundedBytes(resolvedUrl) ?: return null
            }
            else -> return null
        }
        val decoded = decodeSampledBitmap(bytes, maxDimPx) ?: return null
        put(cacheKey, decoded)
        return decoded
    }

    private fun downloadBoundedBytes(urlStr: String): ByteArray? {
        if (!OpenMeetingEndpoints.isSafeResolvedExternalMediaTarget(urlStr)) return null
        var conn: HttpURLConnection? = null
        return try {
            conn = (URL(urlStr).openConnection(Proxy.NO_PROXY) as? HttpURLConnection) ?: return null
            if (conn is HttpsURLConnection) {
                trustedSslSocketFactory?.let { conn.sslSocketFactory = it }
                conn.hostnameVerifier = HttpsURLConnection.getDefaultHostnameVerifier()
            }
            conn.connectTimeout = 4000
            conn.readTimeout = 4000
            conn.instanceFollowRedirects = false
            if (conn.responseCode !in 200..299) return null
            val len = conn.contentLength
            if (len > MAX_DOWNLOAD_BYTES) return null
            conn.inputStream.use { input ->
                val out = ByteArrayOutputStream()
                val buf = ByteArray(8192)
                var total = 0
                while (true) {
                    val read = input.read(buf)
                    if (read <= 0) break
                    total += read
                    if (total > MAX_DOWNLOAD_BYTES) return null
                    out.write(buf, 0, read)
                }
                out.toByteArray()
            }
        } catch (_: Exception) {
            null
        } finally {
            conn?.disconnect()
        }
    }

    private fun decodeSampledBitmap(bytes: ByteArray, maxDimPx: Int): ImageBitmap? {
        return try {
            val bounds = BitmapFactory.Options().apply { inJustDecodeBounds = true }
            BitmapFactory.decodeByteArray(bytes, 0, bytes.size, bounds)
            val w = bounds.outWidth
            val h = bounds.outHeight
            if (w <= 0 || h <= 0 ||
                w > MAX_IMAGE_DIMENSION ||
                h > MAX_IMAGE_DIMENSION ||
                w.toLong() * h.toLong() > MAX_IMAGE_PIXELS
            ) {
                return null
            }
            var sample = 1
            while ((w / sample) > maxDimPx || (h / sample) > maxDimPx) {
                sample *= 2
            }
            val opts = BitmapFactory.Options().apply { inSampleSize = sample }
            BitmapFactory.decodeByteArray(bytes, 0, bytes.size, opts)?.asImageBitmap()
        } catch (_: Exception) {
            null
        }
    }
}

@Composable
internal fun ChannelAvatarImageOrInitials(
    avatarUrl: String,
    initials: String,
    backgroundColor: Color,
    size: Dp,
    status: PresenceStatus? = null,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val resolvedUrl = OpenMeetingEndpoints.resolveMediaUrl(avatarUrl)
    val decodedBitmap by produceState<ImageBitmap?>(
        initialValue = if (resolvedUrl.isNotEmpty()) ChannelInlineBitmapCache.get("128|$resolvedUrl") else null,
        key1 = resolvedUrl,
    ) {
        if (resolvedUrl.isEmpty()) {
            value = null
        } else if (value == null) {
            value = withContext(Dispatchers.IO) {
                ChannelInlineBitmapCache.decodeFromUrl(resolvedUrl, maxDimPx = 128)
            }
        }
    }
    if (decodedBitmap == null) {
        AvatarCircle(
            initials = initials,
            backgroundColor = backgroundColor,
            size = size,
            status = status,
            modifier = modifier,
        )
    } else {
        Box(modifier = modifier.size(size), contentAlignment = Alignment.Center) {
            Image(
                bitmap = decodedBitmap!!,
                contentDescription = initials,
                contentScale = ContentScale.Crop,
                modifier = Modifier
                    .size(size)
                    .clip(CircleShape)
                    .background(backgroundColor),
            )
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
                        .background(dotColor, CircleShape),
                )
            }
        }
    }
}

@Composable
internal fun ChannelImageAttachmentCard(
    imageUrl: String,
    imageWidth: Int,
    imageHeight: Int,
    caption: String = "",
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val cleanUrl = imageUrl.trim()
    val resolvedUrl = OpenMeetingEndpoints.resolveMediaUrl(cleanUrl)
    val decodedBitmap by produceState<ImageBitmap?>(
        initialValue = if (resolvedUrl.isNotEmpty()) ChannelInlineBitmapCache.get("640|$resolvedUrl") else null,
        key1 = resolvedUrl,
    ) {
        if (resolvedUrl.isEmpty()) {
            value = null
        } else if (value == null) {
            value = withContext(Dispatchers.IO) {
                ChannelInlineBitmapCache.decodeFromUrl(resolvedUrl, maxDimPx = 640)
            }
        }
    }
    val ratio = remember(imageWidth, imageHeight) {
        if (imageWidth > 0 && imageHeight > 0) {
            (imageWidth.toFloat() / imageHeight.toFloat()).coerceIn(0.65f, 2.0f)
        } else {
            1.5f
        }
    }
    val dimBadge = if (imageWidth > 0 && imageHeight > 0) "${imageWidth}×${imageHeight}" else ""

    Column(
        modifier = modifier,
        verticalArrangement = Arrangement.spacedBy(4.dp),
    ) {
        Surface(
            modifier = Modifier
                .widthIn(min = 156.dp, max = 240.dp)
                .aspectRatio(ratio),
            shape = RoundedCornerShape(14.dp),
            color = p.surfaceAlt,
            border = BorderStroke(1.dp, p.border),
        ) {
            val bmp = decodedBitmap
            if (bmp != null) {
                Box(modifier = Modifier.fillMaxSize()) {
                    Image(
                        bitmap = bmp,
                        contentDescription = caption.ifBlank { "Image" },
                        contentScale = ContentScale.Crop,
                        modifier = Modifier.fillMaxSize(),
                    )
                    if (dimBadge.isNotEmpty()) {
                        Box(
                            modifier = Modifier
                                .align(Alignment.BottomEnd)
                                .padding(6.dp)
                                .clip(RoundedCornerShape(6.dp))
                                .background(Color(0x990F172A))
                                .padding(horizontal = 5.dp, vertical = 1.5.dp),
                        ) {
                            Text(
                                text = dimBadge,
                                color = Color.White,
                                fontSize = 9.5.sp,
                                fontWeight = FontWeight.Medium,
                            )
                        }
                    }
                }
            } else {
                Column(
                    modifier = Modifier
                        .fillMaxSize()
                        .padding(14.dp),
                    verticalArrangement = Arrangement.Center,
                    horizontalAlignment = Alignment.CenterHorizontally,
                ) {
                    Icon(
                        imageVector = Icons.Rounded.Image,
                        contentDescription = null,
                        tint = p.textMuted,
                        modifier = Modifier.size(28.dp),
                    )
                    if (dimBadge.isNotEmpty()) {
                        Spacer(Modifier.height(4.dp))
                        Text(
                            text = dimBadge,
                            color = p.textMuted,
                            fontSize = 10.5.sp,
                            fontWeight = FontWeight.SemiBold,
                        )
                    }
                }
            }
        }
        if (caption.isNotBlank() && caption != cleanUrl) {
            Text(
                text = caption,
                color = p.text,
                fontSize = 13.sp,
                lineHeight = 18.sp,
            )
        }
    }
}

@Composable
internal fun ChannelStickerBadgeCard(
    stickerKey: String,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val spec = remember(stickerKey, p.accent) { resolveStickerVisual(stickerKey, p.accent) }
    val labelText = spec.labelRef?.let { tr(it) } ?: spec.fallbackText.ifBlank { tr(S.ch_sticker_fallback) }
    val infiniteTransition = rememberInfiniteTransition(label = "sticker_pulse")
    val pulseScale by infiniteTransition.animateFloat(
        initialValue = 0.94f,
        targetValue = 1.08f,
        animationSpec = infiniteRepeatable(
            animation = tween(durationMillis = 1150, easing = FastOutSlowInEasing),
            repeatMode = RepeatMode.Reverse,
        ),
        label = "sticker_scale",
    )

    Surface(
        modifier = modifier.padding(top = 2.dp),
        shape = RoundedCornerShape(18.dp),
        color = spec.accent.copy(alpha = 0.13f),
        border = BorderStroke(1.dp, spec.accent.copy(alpha = 0.34f)),
    ) {
        Column(
            modifier = Modifier.padding(horizontal = 18.dp, vertical = 12.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(5.dp),
        ) {
            Text(
                text = spec.emoji,
                fontSize = 42.sp,
                modifier = Modifier.scale(pulseScale),
            )
            Text(
                text = labelText,
                color = spec.accent,
                fontWeight = FontWeight.Bold,
                fontSize = 12.sp,
                maxLines = 1,
            )
        }
    }
}

private sealed interface ChatTimelineEntry {
    val stableKey: String

    data class DateDivider(override val stableKey: String, val dateText: String) : ChatTimelineEntry
    data class MessageItem(override val stableKey: String, val message: ChannelMessageUi) : ChatTimelineEntry
}

private val dateHeaderFormatter = ThreadLocal<Pair<Locale, SimpleDateFormat>>()
private val clockTimeFormatter = ThreadLocal<Pair<Locale, SimpleDateFormat>>()

private fun formatDateHeader(epochMs: Long, locale: Locale = AppLocale.localeFor()): String {
    if (epochMs <= 0L) return ""
    val cached = dateHeaderFormatter.get()
    val fmt = if (cached != null && cached.first == locale) {
        cached.second
    } else {
        SimpleDateFormat("yyyy-MM-dd", locale).also { dateHeaderFormatter.set(locale to it) }
    }
    return fmt.format(Date(epochMs))
}

private fun formatClockTime(epochMs: Long, locale: Locale = AppLocale.localeFor()): String {
    if (epochMs <= 0L) return ""
    val cached = clockTimeFormatter.get()
    val fmt = if (cached != null && cached.first == locale) {
        cached.second
    } else {
        SimpleDateFormat("HH:mm", locale).also { clockTimeFormatter.set(locale to it) }
    }
    return fmt.format(Date(epochMs))
}

private fun isMentionEndBoundary(ch: Char): Boolean {
    if (ch.isWhitespace()) return true
    if (ch == '_') return false
    val type = Character.getType(ch)
    return type == Character.DASH_PUNCTUATION.toInt() ||
        type == Character.START_PUNCTUATION.toInt() ||
        type == Character.END_PUNCTUATION.toInt() ||
        type == Character.INITIAL_QUOTE_PUNCTUATION.toInt() ||
        type == Character.FINAL_QUOTE_PUNCTUATION.toInt() ||
        type == Character.OTHER_PUNCTUATION.toInt() ||
        ch == '@'
}

internal fun extractMentionedUserIds(text: String, members: List<GuildMemberUi>): List<String> {
    if (text.isEmpty() || members.isEmpty() || '@' !in text) return emptyList()
    val sortedCandidates = members
        .filter { it.displayName.isNotBlank() }
        .sortedByDescending { it.displayName.length }
    if (sortedCandidates.isEmpty()) return emptyList()

    val consumed = BooleanArray(text.length)
    val mentioned = LinkedHashSet<String>()
    for (member in sortedCandidates) {
        val token = "@${member.displayName}"
        var searchFrom = 0
        while (searchFrom < text.length) {
            val idx = text.indexOf(token, startIndex = searchFrom)
            if (idx < 0) break
            val endIdx = idx + token.length
            var overlaps = false
            for (pos in idx until endIdx) {
                if (consumed[pos]) {
                    overlaps = true
                    break
                }
            }
            if (!overlaps && (endIdx == text.length || isMentionEndBoundary(text[endIdx]))) {
                for (pos in idx until endIdx) consumed[pos] = true
                mentioned.add(member.userId)
                searchFrom = endIdx
            } else {
                searchFrom = idx + 1
            }
        }
    }
    return mentioned.toList()
}

private fun buildChannelChatTimeline(
    messages: List<ChannelMessageUi>,
    locale: Locale = AppLocale.localeFor(),
): List<ChatTimelineEntry> {
    if (messages.isEmpty()) return emptyList()
    val out = ArrayList<ChatTimelineEntry>(messages.size + 4)
    var prevDate = ""
    for (msg in messages) {
        if (msg.deleted) continue
        val day = formatDateHeader(msg.createdAtMs, locale)
        if (day.isNotEmpty() && day != prevDate) {
            prevDate = day
            out.add(ChatTimelineEntry.DateDivider("date_${day}_${msg.seq}", day))
        }
        out.add(ChatTimelineEntry.MessageItem("msg_${msg.messageId}", msg))
    }
    return out
}

/**
 * Figure 1: Text Channel Main View:
 * - Top toolbar (#channel, topic, pin drawer, search, roster toggle, channel menu);
 * - Pinned messages collapsible bar & in-channel search overlay;
 * - LazyColumn message stream (date dividers, reply quotes, Emoji Reactions, clickable Voice Invite Cards, pin, delete);
 * - Collapsible 218dp Online/Offline Member Roster (sidebar on tablet, modal sheet on compact phone).
 */
@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun ChannelTextStageView(
    guild: GuildSnapshotUi,
    channel: GuildChannelUi,
    uiState: ChannelWorkspaceUiState,
    currentUserId: String,
    isExpandedLayout: Boolean,
    bottomInsetPadding: Dp = 0.dp,
    onBackInCompact: (() -> Unit)?,
    onOpenChannelMenu: (GuildChannelUi) -> Unit,
    onTogglePinnedDrawer: () -> Unit,
    onSetSearchOpen: (Boolean) -> Unit,
    onSearchKeywordChanged: (String) -> Unit,
    onToggleMemberRoster: () -> Unit,
    onDismissMemberRosterSheet: () -> Unit,
    onSendTextMessage: (content: String, mentions: List<String>) -> Unit,
    onSendActiveVoiceInviteToChannel: () -> Unit,
    onJoinVoiceFromCard: (voiceChannelId: String) -> Unit,
    onToggleReaction: (ChannelMessageUi, String) -> Unit,
    onReplyToMessage: (ChannelMessageUi) -> Unit,
    onClearReplyDraft: () -> Unit,
    onTogglePinMessage: (ChannelMessageUi) -> Unit,
    onDeleteMessage: (ChannelMessageUi) -> Unit,
    onConsumePendingMention: () -> Unit,
    onOpenGuildMemberMenu: (GuildMemberUi) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val lang = LocalAppLanguage.current
    val nowMs = rememberDndClockMs(remember(channel.muteUntilMs) { listOf(channel.muteUntilMs) })
    val isChannelDnd = GuildPolicyNative.isDndMutedAt(channel.muteUntilMs, nowMs)
    val canManageMsg = guild.hasPermission(GuildPermissions.MANAGE_MSG, currentUserId)

    val messages = uiState.channelMessages[channel.channelId].orEmpty()
    val timeline = remember(messages, lang) { buildChannelChatTimeline(messages, lang.locale) }
    val listState = rememberLazyListState()

    var draftText by rememberSaveable(channel.channelId) { mutableStateOf("") }
    var activeEmojiPickerMsgId by remember { mutableStateOf<String?>(null) }

    LaunchedEffect(uiState.pendingMentionInsertion) {
        val mention = uiState.pendingMentionInsertion
        if (!mention.isNullOrEmpty()) {
            draftText = if (draftText.isEmpty() || draftText.endsWith(' ')) {
                draftText + mention
            } else {
                "$draftText $mention"
            }
            onConsumePendingMention()
        }
    }

    LaunchedEffect(timeline.size, channel.channelId) {
        if (timeline.isNotEmpty()) {
            listState.scrollToItem((timeline.size - 1).coerceAtLeast(0))
        }
    }

    val members = uiState.guildMembersByGuildId[guild.guildId].orEmpty()

    Row(
        modifier = modifier
            .fillMaxSize()
            .background(p.bg),
    ) {
        Column(
            modifier = Modifier
                .weight(1f)
                .fillMaxHeight()
                .statusBarsPadding()
                .imePadding()
                .padding(bottom = bottomInsetPadding),
        ) {
            // Top Channel Toolbar
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surface)
                    .padding(horizontal = 12.dp, vertical = 9.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(
                    modifier = Modifier.weight(1f),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    if (onBackInCompact != null) {
                        IconButton(onClick = onBackInCompact, modifier = Modifier.size(30.dp)) {
                            Icon(
                                imageVector = Icons.AutoMirrored.Rounded.ArrowBack,
                                contentDescription = tr(S.ch_back_cd),
                                tint = p.text,
                                modifier = Modifier.size(19.dp),
                            )
                        }
                    }
                    Icon(
                        imageVector = Icons.Rounded.Tag,
                        contentDescription = null,
                        tint = p.accent,
                        modifier = Modifier.size(18.dp),
                    )
                    Column(modifier = Modifier.weight(1f)) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(5.dp),
                        ) {
                            Text(
                                text = channel.name,
                                color = p.text,
                                fontWeight = FontWeight.ExtraBold,
                                fontSize = 15.sp,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                            if (isChannelDnd) {
                                Icon(
                                    imageVector = Icons.Rounded.NotificationsOff,
                                    contentDescription = null,
                                    tint = p.textMuted,
                                    modifier = Modifier.size(13.dp),
                                )
                            }
                        }
                        if (channel.topic.isNotBlank()) {
                            Text(
                                text = channel.topic,
                                color = p.textSub,
                                fontSize = 11.sp,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        }
                    }
                }

                val rosterActive = if (isExpandedLayout) {
                    uiState.memberRosterRailExpanded
                } else {
                    uiState.memberRosterSheetOpen
                }
                Row(verticalAlignment = Alignment.CenterVertically) {
                    IconButton(onClick = onTogglePinnedDrawer, modifier = Modifier.size(32.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.PushPin,
                            contentDescription = tr(S.ch_pinned_messages_cd),
                            tint = if (uiState.pinnedDrawerOpen) p.accent else p.textSub,
                            modifier = Modifier.size(17.dp),
                        )
                    }
                    IconButton(
                        onClick = { onSetSearchOpen(!uiState.channelSearchOpen) },
                        modifier = Modifier.size(32.dp),
                    ) {
                        Icon(
                            imageVector = Icons.Rounded.Search,
                            contentDescription = tr(S.ch_search_in_channel_cd),
                            tint = if (uiState.channelSearchOpen) p.accent else p.textSub,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    IconButton(onClick = onToggleMemberRoster, modifier = Modifier.size(32.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.Group,
                            contentDescription = tr(S.ch_member_roster_cd),
                            tint = if (rosterActive) p.accent else p.textSub,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    IconButton(onClick = { onOpenChannelMenu(channel) }, modifier = Modifier.size(32.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.MoreVert,
                            contentDescription = tr(S.ch_channel_menu_cd),
                            tint = p.textSub,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                }
            }
            HorizontalDivider(color = p.border)

            // Optional In-Channel Search Bar & Results
            if (uiState.channelSearchOpen) {
                Surface(color = p.surfaceAlt, modifier = Modifier.fillMaxWidth()) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(10.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        OutlinedTextField(
                            value = uiState.channelSearchKeyword,
                            onValueChange = onSearchKeywordChanged,
                            modifier = Modifier.fillMaxWidth(),
                            placeholder = {
                                Text(
                                    text = tr(S.ch_search_in_channel_placeholder, channel.name),
                                    fontSize = 12.5.sp,
                                )
                            },
                            leadingIcon = {
                                Icon(Icons.Rounded.Search, contentDescription = null, tint = p.textSub, modifier = Modifier.size(17.dp))
                            },
                            trailingIcon = {
                                IconButton(onClick = { onSetSearchOpen(false) }) {
                                    Icon(Icons.Rounded.Close, contentDescription = null, tint = p.textSub, modifier = Modifier.size(17.dp))
                                }
                            },
                            singleLine = true,
                            shape = RoundedCornerShape(12.dp),
                        )
                        if (uiState.channelSearchKeyword.isNotBlank()) {
                            Text(
                                text = tr(S.ch_search_results_count, uiState.channelSearchResults.size),
                                color = p.textMuted,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.SemiBold,
                            )
                            uiState.channelSearchResults.take(5).forEach { hit ->
                                val hitTime = remember(hit.createdAtMs, lang) {
                                    formatClockTime(hit.createdAtMs, lang.locale)
                                }
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clip(RoundedCornerShape(8.dp))
                                        .background(p.surface)
                                        .padding(8.dp),
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(hit.displaySender, color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.Bold)
                                        Text(hit.content, color = p.text, fontSize = 12.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
                                    }
                                    Text(hitTime, color = p.textMuted, fontSize = 10.sp)
                                }
                            }
                        }
                    }
                }
                HorizontalDivider(color = p.border)
            }

            // Optional Pinned Messages Collapsible Panel
            if (uiState.pinnedDrawerOpen) {
                val pinnedList = uiState.pinnedMessagesByChannelId[channel.channelId]
                    ?: messages.filter { it.pinned }
                Surface(color = p.surfaceAlt, modifier = Modifier.fillMaxWidth()) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(10.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp),
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween,
                        ) {
                            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(5.dp)) {
                                Icon(Icons.Rounded.PushPin, contentDescription = null, tint = p.warning, modifier = Modifier.size(15.dp))
                                Text(
                                    text = tr(S.ch_pinned_messages_count, pinnedList.size),
                                    color = p.text,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 12.5.sp,
                                )
                            }
                            IconButton(onClick = onTogglePinnedDrawer, modifier = Modifier.size(24.dp)) {
                                Icon(Icons.Rounded.Close, contentDescription = null, tint = p.textSub, modifier = Modifier.size(15.dp))
                            }
                        }
                        if (pinnedList.isEmpty()) {
                            Text(
                                text = tr(S.ch_no_pinned_messages),
                                color = p.textMuted,
                                fontSize = 11.5.sp,
                            )
                        } else {
                            pinnedList.take(4).forEach { pin ->
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .clip(RoundedCornerShape(8.dp))
                                        .background(p.surface)
                                        .padding(8.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween,
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(pin.displaySender, color = p.accent, fontWeight = FontWeight.Bold, fontSize = 11.sp)
                                        Text(pin.content, color = p.text, fontSize = 12.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
                                    }
                                    if (canManageMsg) {
                                        IconButton(onClick = { onTogglePinMessage(pin) }, modifier = Modifier.size(26.dp)) {
                                            Icon(Icons.Rounded.Close, contentDescription = null, tint = p.textMuted, modifier = Modifier.size(14.dp))
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
                HorizontalDivider(color = p.border)
            }

            // Main Chat Message Stream
            LazyColumn(
                state = listState,
                modifier = Modifier
                    .weight(1f)
                    .fillMaxWidth(),
                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 10.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                if (timeline.isEmpty()) {
                    item(key = "welcome_empty_${channel.channelId}") {
                        Column(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(vertical = 24.dp),
                            verticalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            Text(
                                text = tr(S.ch_welcome_channel_title, channel.name),
                                color = p.text,
                                fontWeight = FontWeight.ExtraBold,
                                fontSize = 18.sp,
                            )
                            Text(
                                text = channel.topic.ifBlank {
                                    tr(S.ch_welcome_channel_sub, channel.name)
                                },
                                color = p.textSub,
                                fontSize = 12.5.sp,
                            )
                        }
                    }
                } else {
                    items(items = timeline, key = { it.stableKey }) { entry ->
                        when (entry) {
                            is ChatTimelineEntry.DateDivider -> {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .padding(vertical = 4.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                                ) {
                                    HorizontalDivider(color = p.border, modifier = Modifier.weight(1f))
                                    Text(
                                        text = entry.dateText,
                                        color = p.textMuted,
                                        fontSize = 11.sp,
                                        fontWeight = FontWeight.SemiBold,
                                    )
                                    HorizontalDivider(color = p.border, modifier = Modifier.weight(1f))
                                }
                            }
                            is ChatTimelineEntry.MessageItem -> {
                                ChannelMessageCard(
                                    message = entry.message,
                                    guild = guild,
                                    currentUserId = currentUserId,
                                    canManageMsg = canManageMsg,
                                    emojiPickerExpanded = activeEmojiPickerMsgId == entry.message.messageId,
                                    onToggleEmojiPicker = {
                                        activeEmojiPickerMsgId =
                                            if (activeEmojiPickerMsgId == entry.message.messageId) null
                                            else entry.message.messageId
                                    },
                                    onToggleReaction = { emoji ->
                                        activeEmojiPickerMsgId = null
                                        onToggleReaction(entry.message, emoji)
                                    },
                                    onReply = { onReplyToMessage(entry.message) },
                                    onTogglePin = { onTogglePinMessage(entry.message) },
                                    onDelete = { onDeleteMessage(entry.message) },
                                    onJoinVoiceInvite = { vcId -> onJoinVoiceFromCard(vcId) },
                                )
                            }
                        }
                    }
                }
            }

            // Reply Draft Bar + Message Composer
            HorizontalDivider(color = p.border)
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surface)
                    .padding(horizontal = 10.dp, vertical = 8.dp),
                verticalArrangement = Arrangement.spacedBy(6.dp),
            ) {
                val reply = uiState.replyDraft
                if (reply != null) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(8.dp))
                            .background(p.surfaceAlt)
                            .padding(horizontal = 10.dp, vertical = 5.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Text(
                            text = tr(S.ch_replying_to, reply.senderName, reply.preview),
                            color = p.accent,
                            fontSize = 11.5.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f),
                        )
                        IconButton(onClick = onClearReplyDraft, modifier = Modifier.size(22.dp)) {
                            Icon(Icons.Rounded.Close, contentDescription = null, tint = p.textSub, modifier = Modifier.size(14.dp))
                        }
                    }
                }

                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    if (uiState.isVoiceConnected && uiState.connectedGuildId == guild.guildId) {
                        Box(
                            modifier = Modifier
                                .size(38.dp)
                                .clip(RoundedCornerShape(11.dp))
                                .background(OopzNeonGreen.copy(alpha = 0.16f))
                                .clickable(onClick = onSendActiveVoiceInviteToChannel),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(
                                imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                                contentDescription = tr(S.ch_send_voice_invite_card_cd),
                                tint = OopzNeonGreenStrong,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }

                    OutlinedTextField(
                        value = draftText,
                        onValueChange = { draftText = it },
                        modifier = Modifier.weight(1f),
                        placeholder = {
                            Text(
                                text = tr(S.ch_message_channel_placeholder, channel.name),
                                fontSize = 13.sp,
                                maxLines = 1,
                                overflow = TextOverflow.Ellipsis,
                            )
                        },
                        maxLines = 4,
                        shape = RoundedCornerShape(14.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.border,
                        ),
                    )

                    Box(
                        modifier = Modifier
                            .size(40.dp)
                            .clip(RoundedCornerShape(12.dp))
                            .background(if (draftText.isNotBlank()) p.accent else p.surfaceAlt)
                            .clickable(enabled = draftText.isNotBlank()) {
                                val text = draftText.trim()
                                if (text.isNotEmpty()) {
                                    val mentionedIds = extractMentionedUserIds(text, members)
                                    onSendTextMessage(text, mentionedIds)
                                    draftText = ""
                                }
                            },
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(
                            imageVector = Icons.AutoMirrored.Rounded.Send,
                            contentDescription = tr(S.ch_send_cd),
                            tint = if (draftText.isNotBlank()) p.onAccent else p.textMuted,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                }
            }
        }

        // Expanded Tablet 218.dp Collapsible Online / Offline Member Roster Sidebar
        if (isExpandedLayout && uiState.memberRosterRailExpanded) {
            Box(
                modifier = Modifier
                    .width(1.dp)
                    .fillMaxHeight()
                    .background(p.border),
            )
            GuildMemberRosterPane(
                members = members,
                onSelectMember = onOpenGuildMemberMenu,
                modifier = Modifier
                    .width(218.dp)
                    .fillMaxHeight()
                    .statusBarsPadding(),
            )
        }
    }

    // Compact Phone Member Roster Modal Drawer (closed by default; opened explicitly via toolbar toggle)
    if (!isExpandedLayout && uiState.memberRosterSheetOpen) {
        ModalBottomSheet(
            onDismissRequest = onDismissMemberRosterSheet,
            containerColor = p.surface,
        ) {
            GuildMemberRosterPane(
                members = members,
                onSelectMember = { member ->
                    onDismissMemberRosterSheet()
                    onOpenGuildMemberMenu(member)
                },
                modifier = Modifier
                    .fillMaxWidth()
                    .height(420.dp),
            )
        }
    }
}

@OptIn(ExperimentalFoundationApi::class, ExperimentalLayoutApi::class)
@Composable
private fun ChannelMessageCard(
    message: ChannelMessageUi,
    guild: GuildSnapshotUi,
    currentUserId: String,
    canManageMsg: Boolean,
    emojiPickerExpanded: Boolean,
    onToggleEmojiPicker: () -> Unit,
    onToggleReaction: (String) -> Unit,
    onReply: () -> Unit,
    onTogglePin: () -> Unit,
    onDelete: () -> Unit,
    onJoinVoiceInvite: (String) -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val lang = LocalAppLanguage.current
    val nameColor = if (message.senderRoleColor.isNotBlank()) {
        parseGuildHexColor(message.senderRoleColor, p.text)
    } else {
        p.text
    }
    val canDelete = canManageMsg || message.senderUserId == currentUserId

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(12.dp))
            .combinedClickable(
                onClick = {},
                onLongClick = onToggleEmojiPicker,
            )
            .padding(vertical = 2.dp),
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        ChannelAvatarImageOrInitials(
            avatarUrl = message.senderAvatarUrl,
            initials = message.displaySender.take(1).uppercase(),
            backgroundColor = parseGuildHexColor(message.senderRoleColor, p.accent),
            size = 36.dp,
        )

        Column(
            modifier = Modifier.weight(1f),
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween,
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Text(
                        text = message.displaySender,
                        color = nameColor,
                        fontWeight = FontWeight.Bold,
                        fontSize = 13.sp,
                    )
                    val formattedTime = remember(message.createdAtMs, lang) {
                        formatClockTime(message.createdAtMs, lang.locale)
                    }
                    Text(
                        text = formattedTime,
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                    )
                    if (message.pinned) {
                        Icon(
                            imageVector = Icons.Rounded.PushPin,
                            contentDescription = null,
                            tint = p.warning,
                            modifier = Modifier.size(12.dp),
                        )
                    }
                }

                // Inline quick message actions
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(2.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .size(24.dp)
                            .clip(CircleShape)
                            .clickable(onClick = onToggleEmojiPicker),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(Icons.Rounded.EmojiEmotions, contentDescription = null, tint = p.textMuted, modifier = Modifier.size(14.dp))
                    }
                    Box(
                        modifier = Modifier
                            .size(24.dp)
                            .clip(CircleShape)
                            .clickable(onClick = onReply),
                        contentAlignment = Alignment.Center,
                    ) {
                        Icon(Icons.AutoMirrored.Rounded.Reply, contentDescription = null, tint = p.textMuted, modifier = Modifier.size(14.dp))
                    }
                    if (canManageMsg) {
                        Box(
                            modifier = Modifier
                                .size(24.dp)
                                .clip(CircleShape)
                                .clickable(onClick = onTogglePin),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(
                                imageVector = Icons.Rounded.PushPin,
                                contentDescription = null,
                                tint = if (message.pinned) p.warning else p.textMuted,
                                modifier = Modifier.size(13.5.dp),
                            )
                        }
                    }
                    if (canDelete) {
                        Box(
                            modifier = Modifier
                                .size(24.dp)
                                .clip(CircleShape)
                                .clickable(onClick = onDelete),
                            contentAlignment = Alignment.Center,
                        ) {
                            Icon(Icons.Rounded.DeleteOutline, contentDescription = null, tint = p.textMuted, modifier = Modifier.size(14.dp))
                        }
                    }
                }
            }

            // Reply Quote Block
            if (message.replyToId.isNotBlank() || message.replyPreview.isNotBlank()) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(8.dp))
                        .background(p.surfaceAlt)
                        .padding(horizontal = 8.dp, vertical = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Box(
                        modifier = Modifier
                            .width(3.dp)
                            .height(16.dp)
                            .clip(RoundedCornerShape(2.dp))
                            .background(p.accent),
                    )
                    Text(
                        text = buildString {
                            if (message.replySenderName.isNotBlank()) append("@${message.replySenderName}: ")
                            append(message.replyPreview)
                        },
                        color = p.textSub,
                        fontSize = 11.5.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                }
            }

            when {
                message.kind.equals("sticker", ignoreCase = true) -> {
                    ChannelStickerBadgeCard(stickerKey = message.content)
                }
                message.kind.equals("image", ignoreCase = true) -> {
                    val resolvedImageUrl = message.imageUrl.ifBlank { message.content }
                    ChannelImageAttachmentCard(
                        imageUrl = resolvedImageUrl,
                        imageWidth = message.imageWidth,
                        imageHeight = message.imageHeight,
                        caption = if (message.imageUrl.isNotBlank()) message.content else "",
                    )
                }
                message.content.isNotBlank() -> {
                    Text(
                        text = message.content,
                        color = p.text,
                        fontSize = 13.5.sp,
                        lineHeight = 19.sp,
                    )
                }
            }

            // Clickable Voice Invite Card
            if (message.isVoiceInvite && message.inviteChannelId.isNotBlank()) {
                val targetVoice = guild.channels.firstOrNull { it.channelId == message.inviteChannelId }
                val channelLabel = message.inviteChannelName.ifBlank { targetVoice?.name.orEmpty() }
                    .ifBlank { message.inviteChannelId }
                val activeCount = guild.voiceStates.count { it.channelId == message.inviteChannelId }

                Surface(
                    modifier = Modifier
                        .fillMaxWidth()
                        .padding(top = 2.dp),
                    shape = RoundedCornerShape(14.dp),
                    color = OopzNeonGreen.copy(alpha = 0.10f),
                    border = BorderStroke(1.dp, OopzNeonGreen.copy(alpha = 0.45f)),
                ) {
                    Row(
                        modifier = Modifier
                            .fillMaxWidth()
                            .padding(12.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween,
                    ) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(8.dp),
                            modifier = Modifier.weight(1f),
                        ) {
                            Box(
                                modifier = Modifier
                                    .size(36.dp)
                                    .clip(RoundedCornerShape(10.dp))
                                    .background(OopzNeonGreenStrong.copy(alpha = 0.22f)),
                                contentAlignment = Alignment.Center,
                            ) {
                                Icon(
                                    imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                                    contentDescription = null,
                                    tint = OopzNeonGreenStrong,
                                    modifier = Modifier.size(19.dp),
                                )
                            }
                            Column {
                                Text(
                                    text = channelLabel,
                                    color = p.text,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 13.5.sp,
                                )
                                Text(
                                    text = tr(S.ch_in_voice_count, activeCount),
                                    color = OopzNeonGreenStrong,
                                    fontSize = 11.sp,
                                    fontWeight = FontWeight.SemiBold,
                                )
                            }
                        }

                        Row(
                            modifier = Modifier
                                .clip(RoundedCornerShape(10.dp))
                                .background(OopzNeonGreenStrong)
                                .clickable { onJoinVoiceInvite(message.inviteChannelId) }
                                .padding(horizontal = 12.dp, vertical = 7.dp),
                            verticalAlignment = Alignment.CenterVertically,
                        ) {
                            Text(
                                text = tr(S.ch_join_voice_btn),
                                color = Color(0xFF042F16),
                                fontWeight = FontWeight.ExtraBold,
                                fontSize = 12.sp,
                            )
                        }
                    }
                }
            }

            // Quick Emoji Reaction Picker Bar
            if (emojiPickerExpanded) {
                Row(
                    modifier = Modifier
                        .clip(RoundedCornerShape(999.dp))
                        .background(p.surfaceAlt)
                        .border(1.dp, p.border, RoundedCornerShape(999.dp))
                        .padding(horizontal = 8.dp, vertical = 4.dp),
                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                ) {
                    QUICK_REACTION_EMOJIS.forEach { emoji ->
                        Text(
                            text = emoji,
                            fontSize = 16.sp,
                            modifier = Modifier
                                .clip(CircleShape)
                                .clickable { onToggleReaction(emoji) }
                                .padding(3.dp),
                        )
                    }
                }
            }

            // Existing Reactions Pills
            if (message.reactions.isNotEmpty()) {
                FlowRow(
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    message.reactions.forEach { reaction ->
                        Row(
                            modifier = Modifier
                                .clip(RoundedCornerShape(999.dp))
                                .background(if (reaction.me) p.accentSoft else p.surfaceAlt)
                                .border(
                                    1.dp,
                                    if (reaction.me) p.accent else p.border,
                                    RoundedCornerShape(999.dp)
                                )
                                .clickable { onToggleReaction(reaction.emoji) }
                                .padding(horizontal = 8.dp, vertical = 3.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(4.dp),
                        ) {
                            Text(text = reaction.emoji, fontSize = 12.5.sp)
                            Text(
                                text = reaction.count.toString(),
                                color = if (reaction.me) p.accent else p.textSub,
                                fontSize = 11.sp,
                                fontWeight = FontWeight.Bold,
                            )
                        }
                    }
                }
            }
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun GuildMemberRosterPane(
    members: List<GuildMemberUi>,
    onSelectMember: (GuildMemberUi) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val onlineMembers = remember(members) { members.filter { it.online } }
    val offlineMembers = remember(members) { members.filterNot { it.online } }

    Surface(
        modifier = modifier,
        color = p.surface,
    ) {
        LazyColumn(
            modifier = Modifier.fillMaxSize(),
            contentPadding = PaddingValues(horizontal = 10.dp, vertical = 10.dp),
            verticalArrangement = Arrangement.spacedBy(4.dp),
        ) {
            item(key = "roster_online_hdr") {
                Text(
                    text = tr(S.ch_roster_online_hdr, onlineMembers.size),
                    color = p.textMuted,
                    fontSize = 11.sp,
                    fontWeight = FontWeight.Bold,
                    modifier = Modifier.padding(horizontal = 4.dp, vertical = 4.dp),
                )
            }
            items(items = onlineMembers, key = { "roster_on_${it.userId}" }) { member ->
                RosterMemberRow(member = member, onClick = { onSelectMember(member) })
            }

            if (offlineMembers.isNotEmpty()) {
                item(key = "roster_offline_hdr") {
                    Spacer(Modifier.height(8.dp))
                    Text(
                        text = tr(S.ch_roster_offline_hdr, offlineMembers.size),
                        color = p.textMuted,
                        fontSize = 11.sp,
                        fontWeight = FontWeight.Bold,
                        modifier = Modifier.padding(horizontal = 4.dp, vertical = 4.dp),
                    )
                }
                items(items = offlineMembers, key = { "roster_off_${it.userId}" }) { member ->
                    RosterMemberRow(member = member, onClick = { onSelectMember(member) })
                }
            }
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun RosterMemberRow(
    member: GuildMemberUi,
    onClick: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette
    val roleColor = if (member.roleColor.isNotBlank()) {
        parseGuildHexColor(member.roleColor, p.text)
    } else {
        p.text
    }

    Row(
        modifier = Modifier
            .fillMaxWidth()
            .alpha(if (member.online) 1f else 0.45f)
            .clip(RoundedCornerShape(10.dp))
            .combinedClickable(
                onClick = onClick,
                onLongClick = onClick,
            )
            .padding(horizontal = 6.dp, vertical = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        ChannelAvatarImageOrInitials(
            avatarUrl = member.avatarUrl,
            initials = member.displayName.take(1).uppercase(),
            backgroundColor = parseGuildHexColor(member.avatarColor, p.accent),
            size = 32.dp,
            status = if (member.online) PresenceStatus.Online else null,
        )
        Column(modifier = Modifier.weight(1f)) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(4.dp),
            ) {
                Text(
                    text = member.displayName,
                    color = if (member.online) roleColor else p.textMuted,
                    fontWeight = FontWeight.SemiBold,
                    fontSize = 12.8.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f, fill = false),
                )
                if (member.isOwner) {
                    Box(
                        modifier = Modifier
                            .clip(RoundedCornerShape(5.dp))
                            .background(Color(0x26F59E0B))
                            .padding(horizontal = 4.dp, vertical = 0.5.dp),
                    ) {
                        Text(
                            text = "👑",
                            fontSize = 9.5.sp,
                            color = Color(0xFFF59E0B),
                        )
                    }
                }
                if (member.roleBadge.isNotBlank()) {
                    Text(
                        text = member.roleBadge,
                        color = if (member.online) p.accent else p.textMuted,
                        fontSize = 9.5.sp,
                        fontWeight = FontWeight.Bold,
                    )
                }
            }
            val subText = if (member.activeChannelName.isNotBlank()) {
                "🔊 ${member.activeChannelName}"
            } else {
                member.signature
            }
            if (subText.isNotBlank()) {
                Text(
                    text = subText,
                    color = if (member.online && member.activeChannelName.isNotBlank()) OopzNeonGreenStrong else p.textMuted,
                    fontSize = 10.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}

/**
 * Right-hand main pane when Friends / Direct Messages is active:
 * - Friend Cards list across the 5 filters (Online / All / Intimate / Requests / Blocked) with
 *   Send DM, Pull into Voice, 1v1 Audio/Video Call (`CallSignalingCoordinator`), Intimate toggle, Block/Unblock,
 *   and Request Accept/Ignore;
 * - Or active 1v1 Direct Message conversation view with clickable Voice Invite cards.
 */
@Composable
fun FriendsAndDmMainPane(
    uiState: ChannelWorkspaceUiState,
    currentUserId: String,
    contacts: List<ContactUi>,
    blockedContacts: List<ContactUi>,
    contactRequests: List<ContactRequestUi>,
    bottomInsetPadding: Dp = 0.dp,
    onBackInCompact: (() -> Unit)?,
    onOpenAddFriend: () -> Unit,
    onStartDmWithPeer: (String) -> Unit,
    onInvitePeerToActiveVoice: (String) -> Unit,
    onStartDirectCall: (peerUserId: String, mediaType: CallMediaType) -> Unit,
    onToggleIntimate: (ContactUi) -> Unit,
    onSetBlocked: (userId: String, blocked: Boolean) -> Unit,
    onHandleFriendRequest: (requestId: String, accept: Boolean) -> Unit,
    onSendDmText: (threadId: String, peerUserId: String, content: String) -> Unit,
    onJoinVoiceInviteFromDm: (guildId: String, channelId: String) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette

    when (val mode = uiState.friendsPaneMode) {
        FriendsMainPaneMode.FriendCards -> {
            val filteredFriends = remember(uiState.friendFilter, contacts, blockedContacts) {
                when (uiState.friendFilter) {
                    ChannelFriendFilter.ONLINE -> contacts.filter { !it.isBlocked && it.status != PresenceStatus.Offline }
                    ChannelFriendFilter.ALL -> contacts.filter { !it.isBlocked }
                    ChannelFriendFilter.INTIMATE -> contacts.filter { !it.isBlocked && it.isIntimate }
                    ChannelFriendFilter.BLOCKED -> blockedContacts
                    ChannelFriendFilter.REQUESTS -> emptyList()
                }
            }

            Column(
                modifier = modifier
                    .fillMaxSize()
                    .background(p.bg)
                    .statusBarsPadding()
                    .padding(bottom = bottomInsetPadding),
            ) {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .background(p.surface)
                        .padding(horizontal = 14.dp, vertical = 11.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween,
                ) {
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        if (onBackInCompact != null) {
                            IconButton(onClick = onBackInCompact, modifier = Modifier.size(30.dp)) {
                                Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = null, tint = p.text, modifier = Modifier.size(19.dp))
                            }
                        }
                        Text(
                            text = "${tr(S.ch_friends_title)} · ${tr(uiState.friendFilter.labelRef)}",
                            color = p.text,
                            fontWeight = FontWeight.ExtraBold,
                            fontSize = 16.sp,
                        )
                    }
                    CohavoraOutlineButton(
                        text = tr(S.ch_add_friend),
                        icon = Icons.Rounded.PersonAdd,
                        height = 34.dp,
                        onClick = onOpenAddFriend,
                    )
                }
                HorizontalDivider(color = p.border)

                LazyColumn(
                    modifier = Modifier
                        .weight(1f)
                        .fillMaxWidth(),
                    contentPadding = PaddingValues(14.dp),
                    verticalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    if (uiState.friendFilter == ChannelFriendFilter.REQUESTS) {
                        if (contactRequests.isEmpty()) {
                            item(key = "empty_requests") {
                                Text(
                                    text = tr(S.ch_no_pending_requests),
                                    color = p.textMuted,
                                    fontSize = 13.sp,
                                )
                            }
                        } else {
                            items(items = contactRequests, key = { "req_${it.requestId}" }) { req ->
                                Surface(
                                    modifier = Modifier.fillMaxWidth(),
                                    shape = RoundedCornerShape(16.dp),
                                    color = p.surface,
                                    border = BorderStroke(1.dp, p.border),
                                ) {
                                    Row(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .padding(14.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(12.dp),
                                    ) {
                                        AvatarCircle(
                                            initials = req.shortName,
                                            backgroundColor = Color(req.avatarColorHex.toInt()),
                                            size = 42.dp,
                                        )
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(req.name, color = p.text, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                                            Text(req.greeting, color = p.textSub, fontSize = 12.sp, maxLines = 2, overflow = TextOverflow.Ellipsis)
                                        }
                                        Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                            CohavoraPrimaryButton(
                                                text = tr(S.ch_accept_btn),
                                                icon = Icons.Rounded.Check,
                                                height = 34.dp,
                                                onClick = { onHandleFriendRequest(req.requestId, true) },
                                            )
                                            CohavoraOutlineButton(
                                                text = tr(S.ch_ignore_btn),
                                                height = 34.dp,
                                                onClick = { onHandleFriendRequest(req.requestId, false) },
                                            )
                                        }
                                    }
                                }
                            }
                        }
                    } else if (filteredFriends.isEmpty()) {
                        item(key = "empty_friends_${uiState.friendFilter.name}") {
                            Text(
                                text = tr(S.ch_no_contacts_in_filter),
                                color = p.textMuted,
                                fontSize = 13.sp,
                            )
                        }
                    } else {
                        items(items = filteredFriends, key = { "friend_${it.userId}" }) { contact ->
                            FriendActionCard(
                                contact = contact,
                                isVoiceConnected = uiState.isVoiceConnected,
                                onSendDm = { onStartDmWithPeer(contact.userId) },
                                onPullIntoVoice = { onInvitePeerToActiveVoice(contact.userId) },
                                onAudioCall = { onStartDirectCall(contact.userId, CallMediaType.Audio) },
                                onVideoCall = { onStartDirectCall(contact.userId, CallMediaType.Video) },
                                onToggleIntimate = { onToggleIntimate(contact) },
                                onToggleBlocked = { onSetBlocked(contact.userId, !contact.isBlocked) },
                            )
                        }
                    }
                }
            }
        }

        is FriendsMainPaneMode.DirectMessage -> {
            val thread = uiState.dmThreads.firstOrNull { it.threadId == mode.threadId }
            if (thread == null) {
                Box(modifier.fillMaxSize(), contentAlignment = Alignment.Center) {
                    Text(tr(S.ch_select_conversation), color = p.textMuted)
                }
            } else {
                DirectMessageChatPane(
                    thread = thread,
                    messages = uiState.dmMessagesByThreadId[thread.threadId].orEmpty(),
                    currentUserId = currentUserId,
                    isVoiceConnected = uiState.isVoiceConnected,
                    bottomInsetPadding = bottomInsetPadding,
                    onBackInCompact = onBackInCompact,
                    onAudioCall = { onStartDirectCall(thread.peerUserId, CallMediaType.Audio) },
                    onVideoCall = { onStartDirectCall(thread.peerUserId, CallMediaType.Video) },
                    onPullIntoVoice = { onInvitePeerToActiveVoice(thread.peerUserId) },
                    onSendText = { text -> onSendDmText(thread.threadId, thread.peerUserId, text) },
                    onJoinVoiceInvite = onJoinVoiceInviteFromDm,
                    modifier = modifier,
                )
            }
        }
    }
}

@Composable
private fun FriendActionCard(
    contact: ContactUi,
    isVoiceConnected: Boolean,
    onSendDm: () -> Unit,
    onPullIntoVoice: () -> Unit,
    onAudioCall: () -> Unit,
    onVideoCall: () -> Unit,
    onToggleIntimate: () -> Unit,
    onToggleBlocked: () -> Unit,
) {
    val p = CohavoraThemeTokens.palette

    Surface(
        modifier = Modifier.fillMaxWidth(),
        shape = RoundedCornerShape(16.dp),
        color = p.surface,
        border = BorderStroke(1.dp, p.border),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .padding(horizontal = 14.dp, vertical = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            AvatarCircle(
                initials = contact.shortName,
                backgroundColor = Color(contact.avatarColorHex.toInt()),
                size = 42.dp,
                status = if (contact.isBlocked) null else contact.status,
            )

            Column(modifier = Modifier.weight(1f)) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    Text(
                        text = contact.name,
                        color = p.text,
                        fontWeight = FontWeight.Bold,
                        fontSize = 14.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis,
                    )
                    if (contact.isIntimate && !contact.isBlocked) {
                        Box(
                            modifier = Modifier
                                .clip(RoundedCornerShape(6.dp))
                                .background(Color(0x26EC4899))
                                .padding(horizontal = 5.dp, vertical = 1.dp),
                        ) {
                            Text(
                                text = tr(S.ch_intimate_badge),
                                color = Color(0xFFEC4899),
                                fontSize = 10.sp,
                                fontWeight = FontWeight.Bold,
                            )
                        }
                    }
                }
                val subtitle = contact.signature.ifBlank {
                    listOf(contact.status.label, contact.department).filter { it.isNotBlank() }.joinToString(" · ")
                }
                Text(
                    text = subtitle,
                    color = p.textSub,
                    fontSize = 11.5.sp,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }

            if (contact.isBlocked) {
                CohavoraOutlineButton(
                    text = tr(S.ch_unblock_btn),
                    height = 34.dp,
                    onClick = onToggleBlocked,
                )
            } else {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    IconButton(onClick = onSendDm, modifier = Modifier.size(34.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.ChatBubbleOutline,
                            contentDescription = tr(S.ch_send_dm_cd),
                            tint = p.accent,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    if (isVoiceConnected) {
                        IconButton(onClick = onPullIntoVoice, modifier = Modifier.size(34.dp)) {
                            Icon(
                                imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                                contentDescription = tr(S.ch_invite_to_voice_cd),
                                tint = OopzNeonGreenStrong,
                                modifier = Modifier.size(18.dp),
                            )
                        }
                    }
                    IconButton(onClick = onAudioCall, modifier = Modifier.size(34.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.Call,
                            contentDescription = tr(S.ch_voice_call_1v1_cd),
                            tint = p.textSub,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    IconButton(onClick = onVideoCall, modifier = Modifier.size(34.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.Videocam,
                            contentDescription = tr(S.ch_video_call_1v1_cd),
                            tint = p.textSub,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    IconButton(onClick = onToggleIntimate, modifier = Modifier.size(34.dp)) {
                        Icon(
                            imageVector = if (contact.isIntimate) Icons.Rounded.Favorite else Icons.Rounded.FavoriteBorder,
                            contentDescription = tr(S.ch_intimate_cd),
                            tint = if (contact.isIntimate) Color(0xFFEC4899) else p.textMuted,
                            modifier = Modifier.size(18.dp),
                        )
                    }
                    IconButton(onClick = onToggleBlocked, modifier = Modifier.size(32.dp)) {
                        Icon(
                            imageVector = Icons.Rounded.Block,
                            contentDescription = tr(S.ch_block_cd),
                            tint = p.textMuted,
                            modifier = Modifier.size(16.dp),
                        )
                    }
                }
            }
        }
    }
}

@Composable
private fun DirectMessageChatPane(
    thread: DmThreadUi,
    messages: List<DmMessageUi>,
    currentUserId: String,
    isVoiceConnected: Boolean,
    bottomInsetPadding: Dp,
    onBackInCompact: (() -> Unit)?,
    onAudioCall: () -> Unit,
    onVideoCall: () -> Unit,
    onPullIntoVoice: () -> Unit,
    onSendText: (String) -> Unit,
    onJoinVoiceInvite: (guildId: String, channelId: String) -> Unit,
    modifier: Modifier = Modifier,
) {
    val p = CohavoraThemeTokens.palette
    val lang = LocalAppLanguage.current
    var draft by rememberSaveable(thread.threadId) { mutableStateOf("") }
    val listState = rememberLazyListState()

    LaunchedEffect(messages.size, thread.threadId) {
        if (messages.isNotEmpty()) {
            listState.scrollToItem((messages.size - 1).coerceAtLeast(0))
        }
    }

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(p.bg)
            .statusBarsPadding()
            .imePadding()
            .padding(bottom = bottomInsetPadding),
    ) {
        Row(
            modifier = Modifier
                .fillMaxWidth()
                .background(p.surface)
                .padding(horizontal = 12.dp, vertical = 10.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween,
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
                modifier = Modifier.weight(1f),
            ) {
                if (onBackInCompact != null) {
                    IconButton(onClick = onBackInCompact, modifier = Modifier.size(30.dp)) {
                        Icon(Icons.AutoMirrored.Rounded.ArrowBack, contentDescription = tr(S.ch_back_cd), tint = p.text, modifier = Modifier.size(19.dp))
                    }
                }
                AvatarCircle(
                    initials = thread.displayName.take(1).uppercase(),
                    backgroundColor = p.accent2,
                    size = 34.dp,
                    status = if (thread.online) PresenceStatus.Online else PresenceStatus.Offline,
                )
                Column {
                    Text(thread.displayName, color = p.text, fontWeight = FontWeight.Bold, fontSize = 15.sp)
                    if (thread.peerSignature.isNotBlank()) {
                        Text(thread.peerSignature, color = p.textSub, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                }
            }

            if (!thread.isSystem) {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    if (isVoiceConnected) {
                        IconButton(onClick = onPullIntoVoice, modifier = Modifier.size(34.dp)) {
                            Icon(
                                imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                                contentDescription = tr(S.ch_invite_to_active_voice_cd),
                                tint = OopzNeonGreenStrong,
                                modifier = Modifier.size(19.dp),
                            )
                        }
                    }
                    IconButton(onClick = onAudioCall, modifier = Modifier.size(34.dp)) {
                        Icon(Icons.Rounded.Call, contentDescription = tr(S.ch_voice_call_1v1_cd), tint = p.textSub, modifier = Modifier.size(19.dp))
                    }
                    IconButton(onClick = onVideoCall, modifier = Modifier.size(34.dp)) {
                        Icon(Icons.Rounded.Videocam, contentDescription = tr(S.ch_video_call_1v1_cd), tint = p.textSub, modifier = Modifier.size(19.dp))
                    }
                }
            }
        }
        HorizontalDivider(color = p.border)

        LazyColumn(
            state = listState,
            modifier = Modifier
                .weight(1f)
                .fillMaxWidth(),
            contentPadding = PaddingValues(14.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            items(items = messages, key = { "dm_msg_${it.messageId}" }) { msg ->
                val isMine = msg.senderUserId == currentUserId
                val msgTime = remember(msg.createdAtMs, lang) {
                    formatClockTime(msg.createdAtMs, lang.locale)
                }
                Column(
                    modifier = Modifier.fillMaxWidth(),
                    horizontalAlignment = if (isMine) Alignment.End else Alignment.Start,
                ) {
                    Text(
                        text = "${msg.displaySender} · $msgTime",
                        color = p.textMuted,
                        fontSize = 10.5.sp,
                        modifier = Modifier.padding(horizontal = 4.dp, vertical = 2.dp),
                    )
                    Surface(
                        shape = RoundedCornerShape(14.dp),
                        color = if (isMine) p.accentSoft else p.surface,
                        border = BorderStroke(1.dp, if (isMine) p.accent.copy(alpha = 0.4f) else p.border),
                    ) {
                        Column(
                            modifier = Modifier.padding(horizontal = 12.dp, vertical = 9.dp),
                            verticalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            when {
                                msg.kind.equals("sticker", ignoreCase = true) -> {
                                    ChannelStickerBadgeCard(stickerKey = msg.content)
                                }
                                msg.kind.equals("image", ignoreCase = true) -> {
                                    val resolvedImageUrl = msg.imageUrl.ifBlank { msg.content }
                                    ChannelImageAttachmentCard(
                                        imageUrl = resolvedImageUrl,
                                        imageWidth = msg.imageWidth,
                                        imageHeight = msg.imageHeight,
                                        caption = if (msg.imageUrl.isNotBlank()) msg.content else "",
                                    )
                                }
                                msg.content.isNotBlank() -> {
                                    Text(text = msg.content, color = p.text, fontSize = 13.5.sp)
                                }
                            }
                            if (msg.isVoiceInvite && msg.inviteChannelId.isNotBlank()) {
                                Row(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(10.dp))
                                        .background(OopzNeonGreenStrong)
                                        .clickable {
                                            onJoinVoiceInvite(msg.inviteGuildId, msg.inviteChannelId)
                                        }
                                        .padding(horizontal = 12.dp, vertical = 7.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                                ) {
                                    Icon(
                                        imageVector = Icons.AutoMirrored.Rounded.VolumeUp,
                                        contentDescription = null,
                                        tint = Color(0xFF042F16),
                                        modifier = Modifier.size(16.dp),
                                    )
                                    val fallbackVoiceLabel = tr(S.ch_voice_channel_fallback)
                                    Text(
                                        text = tr(
                                            S.ch_join_dm_voice_invite,
                                            msg.inviteChannelName.ifBlank { fallbackVoiceLabel }
                                        ),
                                        color = Color(0xFF042F16),
                                        fontWeight = FontWeight.ExtraBold,
                                        fontSize = 12.sp,
                                    )
                                }
                            }
                        }
                    }
                }
            }
        }

        if (!thread.isSystem) {
            HorizontalDivider(color = p.border)
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surface)
                    .padding(horizontal = 10.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp),
            ) {
                OutlinedTextField(
                    value = draft,
                    onValueChange = { draft = it },
                    modifier = Modifier.weight(1f),
                    placeholder = {
                        Text(
                            text = tr(S.ch_message_dm_placeholder, thread.displayName),
                            fontSize = 13.sp,
                        )
                    },
                    maxLines = 4,
                    shape = RoundedCornerShape(14.dp),
                )
                Box(
                    modifier = Modifier
                        .size(40.dp)
                        .clip(RoundedCornerShape(12.dp))
                        .background(if (draft.isNotBlank()) p.accent else p.surfaceAlt)
                        .clickable(enabled = draft.isNotBlank()) {
                            val text = draft.trim()
                            if (text.isNotEmpty()) {
                                onSendText(text)
                                draft = ""
                            }
                        },
                    contentAlignment = Alignment.Center,
                ) {
                    Icon(
                        imageVector = Icons.AutoMirrored.Rounded.Send,
                        contentDescription = tr(S.ch_send_cd),
                        tint = if (draft.isNotBlank()) p.onAccent else p.textMuted,
                        modifier = Modifier.size(18.dp),
                    )
                }
            }
        }
    }
}
