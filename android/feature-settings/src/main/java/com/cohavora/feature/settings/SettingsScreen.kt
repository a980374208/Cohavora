// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.settings

import android.Manifest
import android.content.pm.PackageManager
import android.media.AudioDeviceCallback
import android.media.AudioDeviceInfo
import android.media.AudioManager
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.util.Log
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.animation.animateColorAsState
import androidx.compose.animation.core.tween
import androidx.compose.foundation.BorderStroke
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.automirrored.rounded.ArrowBack
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Close
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Info
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Security
import androidx.compose.material.icons.rounded.Shield
import androidx.compose.material.icons.rounded.SmartToy
import androidx.compose.material.icons.rounded.Tune
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Surface
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.tr
import com.cohavora.core.kernel.KernelInfoProvider
import com.cohavora.core.media.AiModelCatalogClient
import com.cohavora.core.media.MicrophoneLevelMonitor
import com.cohavora.core.media.NativeSurfaceRendererBridge
import com.cohavora.core.media.PrejoinDeviceChecks
import com.cohavora.core.media.SettingsCameraPreviewView
import com.cohavora.core.media.SpeakerTestPlayer
import com.cohavora.core.media.SurfaceVideoCodecEncoder
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.AppUpdateStage
import com.cohavora.core.model.AppUpdateUi
import com.cohavora.core.model.AppearanceMode
import com.cohavora.core.model.AudioRoute
import com.cohavora.core.model.EventStreamConnectionState
import com.cohavora.core.model.PresenceStatus
import com.cohavora.core.model.ResolvedAppLanguage
import com.cohavora.core.model.UserProfileDetail
import com.cohavora.core.model.VideoCodecPreference
import kotlin.math.roundToInt
import kotlinx.coroutines.delay

private enum class SettingsPickerSheet { Language, Codec, AudioRoute, ProfileEdit, AiModel }

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class)
@Composable
fun SettingsScreen(
    settings: AppSettingsState,
    userName: String = "",
    userSubtitle: String = "",
    userInitials: String = "",
    userProfile: UserProfileDetail = UserProfileDetail(),
    streamState: EventStreamConnectionState = EventStreamConnectionState.Disconnected,
    syncSeq: Long = 0L,
    appVersionName: String = "1.0.0",
    isMeetingCameraActive: Boolean = false,
    isMeetingMicActive: Boolean = false,
    deviceChecks: PrejoinDeviceChecks? = null,
    e2eeSessionActive: Boolean = false,
    activeMeetingCode: String? = null,
    onSelectAppearance: (AppearanceMode) -> Unit,
    onSelectLanguage: (AppLanguage) -> Unit = {},
    onUpdateSettings: ((AppSettingsState) -> AppSettingsState) -> Unit,
    onSelectCodec: (VideoCodecPreference) -> Unit,
    onSelectAudioRoute: (AudioRoute) -> Unit,
    onSetMeetingKey: (String) -> Boolean = { false },
    recentDiagnosticEvents: List<String> = emptyList(),
    onExportDiagnostics: () -> String? = { null },
    onCopyDiagnosticSummary: () -> String? = { null },
    onUpdateProfile: (nickname: String, signature: String, email: String, phone: String) -> Unit = { _, _, _, _ -> },
    onLogout: () -> Unit = {},
    bottomBarPadding: PaddingValues = PaddingValues(0.dp),
    modifier: Modifier = Modifier,
    appUpdate: AppUpdateUi? = null,
    onCheckUpdate: () -> Unit = {},
    onDownloadUpdate: () -> Unit = {},
    onInstallUpdate: () -> Unit = {},
    onCancelUpdate: () -> Unit = {},
    aiAssistantApiKey: String = "",
    onUpdateAiAssistantApiKey: (String) -> Unit = {},
    navRequest: SettingsNavRequest? = null,
    onConsumeNavRequest: () -> Unit = {},
    onSubPageActiveChanged: (Boolean) -> Unit = {},
) {
    val p = CohavoraThemeTokens.palette
    val currentLanguage = LocalAppLanguage.current
    val systemResolved = if (settings.appLanguage == AppLanguage.System) {
        currentLanguage
    } else if (AppLocale.isAndroidInitialized) {
        AppLocale.resolveEffectiveLanguage(AppLanguage.System)
    } else {
        currentLanguage
    }
    val systemSubtitle = when (systemResolved) {
        ResolvedAppLanguage.Chinese -> tr(S.settings_language_system_sub_zh)
        ResolvedAppLanguage.English -> tr(S.settings_language_system_sub_en)
    }
    val context = LocalContext.current
    var kernelDiag by remember { mutableStateOf(KernelInfoProvider.probe()) }
    var hwAvcName by remember { mutableStateOf(SurfaceVideoCodecEncoder.probeHardwareAvcName()) }
    var rendererReady by remember { mutableStateOf(NativeSurfaceRendererBridge.isAvailable) }

    var currentPage by rememberSaveable { mutableStateOf(SettingsPage.Root) }
    var avSubTab by rememberSaveable { mutableStateOf(AvSubTab.Audio) }
    var shareSecuritySubTab by rememberSaveable { mutableStateOf(ShareSecuritySubTab.Share) }
    var aiSubTab by rememberSaveable { mutableStateOf(AiSubTab.Config) }
    var aboutSubTab by rememberSaveable { mutableStateOf(AboutSubTab.Update) }
    var searchQuery by rememberSaveable { mutableStateOf("") }

    var highlightedItemId by remember { mutableStateOf<String?>(null) }
    var highlightNonce by remember { mutableLongStateOf(0L) }

    var activePicker by rememberSaveable { mutableStateOf<SettingsPickerSheet?>(null) }
    var camPreviewEnabled by rememberSaveable { mutableStateOf(false) }
    val previewFrontCamera = settings.preferFrontCamera
    var camPreviewStatus by remember { mutableStateOf<String?>(null) }
    var camPreviewRes by remember { mutableStateOf<String?>(null) }
    var micTesting by rememberSaveable { mutableStateOf(false) }
    var micLevel by remember { mutableFloatStateOf(0f) }
    var micHasSamples by remember { mutableStateOf(false) }
    val mainHandler = remember { Handler(Looper.getMainLooper()) }
    var micStatusMessage by remember { mutableStateOf<String?>(null) }
    val isMeetingAudioActive = !activeMeetingCode.isNullOrBlank() || isMeetingMicActive
    val audioManager = remember(context) { context.applicationContext.getSystemService(AudioManager::class.java) }
    val speakerPlayer = remember(context) { SpeakerTestPlayer(context) }
    var speakerTesting by remember { mutableStateOf(false) }
    var speakerStatusMessage by remember { mutableStateOf<String?>(null) }
    var speakerStatusError by remember { mutableStateOf(false) }
    var speakerCheckVersion by remember { mutableIntStateOf(0) }
    var speakerTestToken by remember { mutableIntStateOf(0) }
    val postToMain: (() -> Unit) -> Unit = { action ->
        if (Looper.myLooper() == Looper.getMainLooper()) action() else mainHandler.post(action)
    }
    var diagToast by rememberSaveable { mutableStateOf<String?>(null) }
    var profileToast by rememberSaveable { mutableStateOf<String?>(null) }
    var e2eeKeyToast by rememberSaveable { mutableStateOf<String?>(null) }
    var e2eeKeyError by rememberSaveable { mutableStateOf(false) }
    var showDiagTimeline by rememberSaveable { mutableStateOf(false) }
    var profileNick by rememberSaveable { mutableStateOf("") }
    var profileSig by rememberSaveable { mutableStateOf("") }
    var profileEmail by rememberSaveable { mutableStateOf("") }
    var profilePhone by rememberSaveable { mutableStateOf("") }

    // AI assistant model catalog fetch state
    var showAiApiKey by rememberSaveable { mutableStateOf(false) }
    var fetchingModels by remember { mutableStateOf(false) }
    var fetchedModels by remember { mutableStateOf<List<String>>(emptyList()) }
    var filteredNonChatCount by remember { mutableIntStateOf(0) }
    var hasFetchedModels by remember { mutableStateOf(false) }
    var modelFetchError by remember { mutableStateOf<String?>(null) }
    var modelFilterQuery by remember { mutableStateOf("") }
    var activeFetchCancel by remember { mutableStateOf<(() -> Unit)?>(null) }
    var fetchEpoch by remember { mutableIntStateOf(0) }
    var lastCachedEndpoint by remember { mutableStateOf(settings.aiAssistantEndpoint) }

    val cancelInFlightModelFetch = {
        fetchEpoch++
        activeFetchCancel?.invoke()
        activeFetchCancel = null
        fetchingModels = false
    }

    LaunchedEffect(settings.aiAssistantEndpoint) {
        if (settings.aiAssistantEndpoint != lastCachedEndpoint) {
            lastCachedEndpoint = settings.aiAssistantEndpoint
            cancelInFlightModelFetch()
            fetchedModels = emptyList()
            filteredNonChatCount = 0
            hasFetchedModels = false
            modelFetchError = null
            if (activePicker == SettingsPickerSheet.AiModel) {
                activePicker = null
            }
        }
    }

    var hasCamPermission by remember {
        mutableStateOf(context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED)
    }
    var hasMicPermission by remember {
        mutableStateOf(context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED)
    }

    val camPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        hasCamPermission = granted
        if (granted) {
            camPreviewStatus = null
            camPreviewRes = null
            camPreviewEnabled = true
        } else {
            deviceChecks?.recordCamera(null, previewFrontCamera)
            camPreviewStatus = AppStrings.get(S.settings_cam_perm_denied)
        }
    }
    val micPermLauncher = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
        hasMicPermission = granted
        if (granted) {
            micStatusMessage = null
            micTesting = true
        } else {
            deviceChecks?.recordMicrophone(null, settings.audioRoute)
            micStatusMessage = AppStrings.get(S.settings_mic_perm_denied)
        }
    }

    LaunchedEffect(navRequest) {
        val req = navRequest ?: return@LaunchedEffect
        currentPage = req.page
        if (req.page == SettingsPage.AiAssistant && req.aiSubTab != null) {
            aiSubTab = req.aiSubTab
        }
        searchQuery = ""
        highlightedItemId = null
        onConsumeNavRequest()
    }

    LaunchedEffect(currentPage) {
        onSubPageActiveChanged(currentPage != SettingsPage.Root)
    }

    DisposableEffect(Unit) {
        onDispose {
            onSubPageActiveChanged(false)
            fetchEpoch++
            activeFetchCancel?.invoke()
            activeFetchCancel = null
        }
    }

    BackHandler(enabled = currentPage != SettingsPage.Root) {
        currentPage = SettingsPage.Root
    }

    LaunchedEffect(currentPage, avSubTab) {
        val onVideoTab = currentPage == SettingsPage.AudioVideo && avSubTab == AvSubTab.Video
        val onAudioTab = currentPage == SettingsPage.AudioVideo && avSubTab == AvSubTab.Audio
        if (!onVideoTab && camPreviewEnabled) {
            camPreviewEnabled = false
        }
        if (!onAudioTab) {
            if (micTesting) micTesting = false
            if (speakerTesting) {
                speakerTestToken++
                speakerPlayer.stop()
                speakerTesting = false
            }
        }
    }

    LaunchedEffect(isMeetingCameraActive) {
        if (isMeetingCameraActive && camPreviewEnabled) {
            camPreviewEnabled = false
            camPreviewStatus = AppStrings.get(S.settings_camera_released_in_meeting)
        }
    }

    LaunchedEffect(isMeetingMicActive) {
        if (isMeetingMicActive && micTesting) {
            micTesting = false
            micStatusMessage = AppStrings.get(S.settings_mic_in_meeting_active)
        }
    }

    LaunchedEffect(isMeetingAudioActive) {
        if (isMeetingAudioActive && speakerTesting) {
            speakerTestToken++
            speakerPlayer.stop()
            speakerTesting = false
            speakerStatusError = false
            speakerStatusMessage = AppStrings.get(S.settings_speaker_stopped_in_meeting)
        }
    }

    DisposableEffect(speakerPlayer, settings.audioRoute) {
        speakerStatusMessage = null
        speakerStatusError = false
        onDispose {
            speakerTestToken++
            speakerPlayer.stop()
            speakerTesting = false
        }
    }

    DisposableEffect(audioManager) {
        val cb = object : AudioDeviceCallback() {
            override fun onAudioDevicesAdded(addedDevices: Array<out AudioDeviceInfo>) {
                if (addedDevices.any { it.isSink }) speakerCheckVersion++
            }

            override fun onAudioDevicesRemoved(removedDevices: Array<out AudioDeviceInfo>) {
                if (removedDevices.any { it.isSink }) speakerCheckVersion++
            }
        }
        val registered = audioManager != null && runCatching {
            audioManager.registerAudioDeviceCallback(cb, mainHandler)
            true
        }.getOrDefault(false)
        onDispose {
            if (registered) {
                runCatching { audioManager?.unregisterAudioDeviceCallback(cb) }
            }
        }
    }

    val speakerCheckStatus = remember(deviceChecks, settings.audioRoute, settings.preferFrontCamera, speakerCheckVersion) {
        runCatching {
            deviceChecks?.snapshot(settings.preferFrontCamera, settings.audioRoute)?.speaker
        }.getOrNull() ?: PrejoinDeviceChecks.Status.Unchecked
    }

    DisposableEffect(micTesting, hasMicPermission, isMeetingMicActive, settings.audioRoute) {
        var monitor: MicrophoneLevelMonitor? = null
        var alive = true
        if (micTesting && hasMicPermission && !isMeetingMicActive) {
            micStatusMessage = null
            monitor = MicrophoneLevelMonitor.start(
                onLevel = { level ->
                    mainHandler.post {
                        if (alive) {
                            micLevel = level
                            micHasSamples = true
                        }
                    }
                },
                onError = { err ->
                    mainHandler.post {
                        if (alive) {
                            deviceChecks?.recordMicrophone(null, settings.audioRoute)
                            micStatusMessage = err
                            micTesting = false
                        }
                    }
                },
                onCaptureRoute = { endpoint ->
                    mainHandler.post {
                        if (alive) deviceChecks?.recordMicrophone(endpoint, settings.audioRoute)
                    }
                }
            )
        }
        onDispose {
            alive = false
            monitor?.close()
            micLevel = 0f
            micHasSamples = false
        }
    }

    val rootListState = rememberLazyListState()
    val subListState = rememberLazyListState()

    val openProfileSheet: () -> Unit = {
        profileNick = userProfile.nickname.ifBlank { userName }
        profileSig = userProfile.signature
        profileEmail = userProfile.email
        profilePhone = userProfile.phone
        activePicker = SettingsPickerSheet.ProfileEdit
    }

    val navigateFromSearch: (SettingsSearchEntry) -> Unit = { entry ->
        if (entry.opensProfileSheet) {
            currentPage = SettingsPage.Root
            openProfileSheet()
        } else {
            currentPage = entry.page
            entry.avSubTab?.let { avSubTab = it }
            entry.shareSecuritySubTab?.let { shareSecuritySubTab = it }
            entry.aiSubTab?.let { aiSubTab = it }
            entry.aboutSubTab?.let { aboutSubTab = it }
            if (entry.page == SettingsPage.Root) {
                searchQuery = ""
            }
            highlightedItemId = entry.id
            highlightNonce++
        }
    }

    val visibleSubKeys = remember(currentPage, avSubTab, shareSecuritySubTab, aiSubTab, aboutSubTab) {
        subPageScrollKeys(currentPage, avSubTab, shareSecuritySubTab, aiSubTab, aboutSubTab)
    }

    LaunchedEffect(currentPage, avSubTab, shareSecuritySubTab, aiSubTab, aboutSubTab) {
        if (highlightedItemId == null && currentPage != SettingsPage.Root) {
            subListState.scrollToItem(0)
        }
    }

    LaunchedEffect(highlightedItemId, highlightNonce, currentPage, visibleSubKeys) {
        val targetId = highlightedItemId ?: return@LaunchedEffect
        if (currentPage == SettingsPage.Root) {
            if (targetId == "logout") {
                runCatching { rootListState.animateScrollToItem(4) }
            }
        } else {
            val targetKey = scrollKeyForEntry(targetId)
            val idx = visibleSubKeys.indexOf(targetKey)
            if (idx >= 0) {
                runCatching { subListState.animateScrollToItem(idx) }
            }
        }
        delay(1800L)
        if (highlightedItemId == targetId) {
            highlightedItemId = null
        }
    }

    val startFetchModels: () -> Unit = {
        val ep = settings.aiAssistantEndpoint.trim()
        if (ep.isEmpty()) {
            modelFetchError = AppStrings.get(S.settings_ai_endpoint_required)
        } else {
            val resolved = runCatching { AiModelCatalogClient.resolveModelsUrl(ep) }
            if (resolved.isFailure) {
                modelFetchError = resolved.exceptionOrNull()?.message?.takeIf { it.isNotBlank() }
                    ?: AppStrings.get(S.settings_ai_invalid_url_for_models)
            } else {
                fetchEpoch++
                val reqEpoch = fetchEpoch
                activeFetchCancel?.invoke()
                activeFetchCancel = null
                fetchingModels = true
                modelFetchError = null
                val cancelFn = AiModelCatalogClient.fetchModels(
                    endpoint = ep,
                    apiKey = aiAssistantApiKey.trim(),
                    onComplete = { result ->
                        postToMain {
                            if (reqEpoch != fetchEpoch) return@postToMain
                            fetchingModels = false
                            activeFetchCancel = null
                            result.onSuccess { catalog ->
                                fetchedModels = catalog.models
                                filteredNonChatCount = catalog.filteredNonChatCount
                                hasFetchedModels = true
                                modelFetchError = null
                                if (catalog.models.isNotEmpty()) {
                                    modelFilterQuery = ""
                                    activePicker = SettingsPickerSheet.AiModel
                                }
                            }.onFailure { err ->
                                modelFetchError = err.message?.takeIf { it.isNotBlank() }
                                    ?: AppStrings.get(S.settings_ai_fetch_failed)
                            }
                        }
                    }
                )
                if (reqEpoch == fetchEpoch && fetchingModels) {
                    activeFetchCancel = cancelFn
                }
            }
        }
    }

    val effectiveName = userName.ifBlank { tr(S.settings_account_signed_out) }
    val effectiveSubtitle = userSubtitle.ifBlank { tr(S.settings_tap_edit_profile) }
    val effectiveInitials = userInitials.ifBlank {
        effectiveName.firstOrNull()?.uppercaseChar()?.toString() ?: "C"
    }

    Column(
        modifier = modifier
            .fillMaxSize()
            .background(p.bg)
    ) {
        if (currentPage == SettingsPage.Root) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surface.copy(alpha = 0.92f))
                    .statusBarsPadding()
                    .padding(horizontal = 16.dp, vertical = 10.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text(tr(SettingsPage.Root.titleRef), color = p.text, fontSize = 19.sp, fontWeight = FontWeight.Bold)
                StatusBadgePill(
                    text = if (kernelDiag.loaded) {
                        tr(S.settings_kernel_abi_badge, kernelDiag.abiTag)
                    } else {
                        tr(S.settings_kernel_preview_badge)
                    },
                    tone = BadgeTone.Accent
                )
            }

            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surface.copy(alpha = 0.72f))
                    .padding(horizontal = 16.dp, vertical = 8.dp)
            ) {
                OutlinedTextField(
                    value = searchQuery,
                    onValueChange = { searchQuery = it },
                    modifier = Modifier
                        .fillMaxWidth()
                        .testTag(CohavoraTestTags.SETTINGS_SEARCH_INPUT),
                    placeholder = {
                        Text(
                            tr(S.settings_search_placeholder),
                            fontSize = 12.5.sp,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis
                        )
                    },
                    leadingIcon = {
                        Icon(
                            imageVector = Icons.Rounded.Search,
                            contentDescription = null,
                            tint = p.textSub,
                            modifier = Modifier.size(19.dp)
                        )
                    },
                    trailingIcon = {
                        if (searchQuery.isNotEmpty()) {
                            IconButton(onClick = { searchQuery = "" }) {
                                Icon(
                                    imageVector = Icons.Rounded.Close,
                                    contentDescription = tr(S.settings_clear_search_cd),
                                    tint = p.textSub,
                                    modifier = Modifier.size(18.dp)
                                )
                            }
                        }
                    },
                    singleLine = true,
                    shape = RoundedCornerShape(24.dp),
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedBorderColor = p.accent,
                        unfocusedBorderColor = p.border,
                        focusedContainerColor = p.surface,
                        unfocusedContainerColor = p.surface
                    )
                )
            }

            val trimmedQuery = searchQuery.trim()
            if (trimmedQuery.isNotEmpty()) {
                val searchResults = remember(trimmedQuery, currentLanguage) { SettingsSearchIndex.search(trimmedQuery) }
                val hotKeywords = remember(currentLanguage) { SettingsSearchIndex.hotKeywords }
                LazyColumn(
                    modifier = Modifier
                        .fillMaxWidth()
                        .weight(1f),
                    contentPadding = PaddingValues(
                        start = 16.dp,
                        end = 16.dp,
                        top = 10.dp,
                        bottom = bottomBarPadding.calculateBottomPadding() + 14.dp
                    ),
                    verticalArrangement = Arrangement.spacedBy(10.dp)
                ) {
                    if (searchResults.isEmpty()) {
                        item(key = "search-empty") {
                            CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(16.dp)) {
                                Text(
                                    text = tr(S.settings_search_empty_title, trimmedQuery),
                                    color = p.text,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 14.sp
                                )
                                Spacer(Modifier.height(4.dp))
                                Text(
                                    text = tr(S.settings_search_empty_hint),
                                    color = p.textSub,
                                    fontSize = 12.sp
                                )
                                Spacer(Modifier.height(10.dp))
                                FlowRow(
                                    horizontalArrangement = Arrangement.spacedBy(8.dp),
                                    verticalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    hotKeywords.forEach { keyword ->
                                        Box(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(999.dp))
                                                .background(p.accentSoft)
                                                .clickable { searchQuery = keyword }
                                                .padding(horizontal = 12.dp, vertical = 6.dp)
                                        ) {
                                            Text(
                                                text = keyword,
                                                color = p.accent,
                                                fontSize = 12.sp,
                                                fontWeight = FontWeight.SemiBold
                                            )
                                        }
                                    }
                                }
                            }
                        }
                    } else {
                        item(key = "search-count") {
                            Text(
                                text = tr(S.settings_search_results_count, searchResults.size),
                                color = p.textMuted,
                                fontSize = 11.5.sp,
                                fontWeight = FontWeight.Bold,
                                modifier = Modifier.padding(start = 4.dp)
                            )
                        }
                        items(searchResults, key = { it.id }) { entry ->
                            // Read LocalAppLanguage inside item scope so categoryPath updates immediately.
                            LocalAppLanguage.current
                            CohavoraCard(
                                cornerRadius = 16.dp,
                                onClick = { navigateFromSearch(entry) },
                                contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(
                                            text = entry.title,
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 14.sp
                                        )
                                        Spacer(Modifier.height(2.dp))
                                        Text(
                                            text = entry.subtitle,
                                            color = p.textSub,
                                            fontSize = 11.5.sp,
                                            maxLines = 2,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        Spacer(Modifier.height(4.dp))
                                        Text(
                                            text = entry.categoryPath,
                                            color = p.accent,
                                            fontSize = 11.sp,
                                            fontWeight = FontWeight.SemiBold
                                        )
                                    }
                                    Spacer(Modifier.width(8.dp))
                                    Icon(
                                        imageVector = Icons.Rounded.ChevronRight,
                                        contentDescription = null,
                                        tint = p.textMuted,
                                        modifier = Modifier.size(18.dp)
                                    )
                                }
                            }
                        }
                    }
                }
            } else {
                LazyColumn(
                    state = rootListState,
                    modifier = Modifier
                        .fillMaxWidth()
                        .weight(1f),
                    contentPadding = PaddingValues(
                        start = 16.dp,
                        end = 16.dp,
                        top = 10.dp,
                        bottom = bottomBarPadding.calculateBottomPadding() + 14.dp
                    ),
                    verticalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    item(key = "profile-card") {
                        val (badgeLabel, badgeTone) = when (streamState) {
                            EventStreamConnectionState.Connected -> tr(S.settings_stream_connected, syncSeq) to BadgeTone.Success
                            EventStreamConnectionState.Reconnecting -> tr(S.settings_stream_reconnecting) to BadgeTone.Warning
                            EventStreamConnectionState.Connecting -> tr(S.settings_stream_connecting) to BadgeTone.Accent
                            EventStreamConnectionState.Disconnected -> tr(S.settings_stream_disconnected) to BadgeTone.Danger
                        }
                        CohavoraCard(
                            cornerRadius = 18.dp,
                            onClick = openProfileSheet,
                            contentPadding = PaddingValues(14.dp)
                        ) {
                            Row(
                                modifier = Modifier.fillMaxWidth(),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Row(
                                    modifier = Modifier.weight(1f),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(11.dp)
                                ) {
                                    AvatarCircle(effectiveInitials, p.accent, size = 44.dp, status = PresenceStatus.Online)
                                    Column {
                                        Text(
                                            text = effectiveName,
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 15.sp,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        Text(
                                            text = effectiveSubtitle,
                                            color = p.textSub,
                                            fontSize = 11.5.sp,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        if (userProfile.signature.isNotBlank()) {
                                            Text(
                                                text = userProfile.signature,
                                                color = p.textMuted,
                                                fontSize = 11.sp,
                                                maxLines = 1,
                                                overflow = TextOverflow.Ellipsis
                                            )
                                        }
                                    }
                                }
                                Spacer(Modifier.width(8.dp))
                                Column(horizontalAlignment = Alignment.End, verticalArrangement = Arrangement.spacedBy(4.dp)) {
                                    StatusBadgePill(badgeLabel, badgeTone)
                                    Text(tr(S.settings_edit_profile_link), color = p.accent, fontSize = 11.sp, fontWeight = FontWeight.SemiBold)
                                }
                            }
                            profileToast?.let { msg ->
                                Spacer(Modifier.height(8.dp))
                                Text(msg, color = p.accent, fontSize = 11.5.sp)
                            }
                        }
                    }

                    item(key = "group-meeting-prefs") {
                        SectionLabel(tr(S.settings_section_meeting_prefs))
                        CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                            val appearanceLabel = appearanceDisplayName(settings.appearanceMode)
                            val generalSummary = if (settings.autoMicOnJoin) {
                                tr(S.settings_general_summary_with_automic, appearanceLabel)
                            } else {
                                appearanceLabel
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Tune,
                                title = tr(SettingsPage.General.titleRef),
                                summary = generalSummary,
                                onClick = { currentPage = SettingsPage.General }
                            )
                            HorizontalDivider(color = p.border, modifier = Modifier.padding(start = 54.dp))
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Videocam,
                                title = tr(SettingsPage.AudioVideo.titleRef),
                                summary = "${audioRouteLabel(settings.audioRoute)} · ${shortCodecSummary(settings.codecPreference)}",
                                onClick = { currentPage = SettingsPage.AudioVideo }
                            )
                            HorizontalDivider(color = p.border, modifier = Modifier.padding(start = 54.dp))
                            val securitySummary = when {
                                e2eeSessionActive -> tr(S.settings_security_summary_e2ee_active)
                                settings.e2eeDefault -> tr(S.settings_security_summary_e2ee_default)
                                settings.sharePrivacyShield -> tr(S.settings_security_summary_privacy_on)
                                else -> tr(S.settings_security_summary_standard)
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Security,
                                title = tr(SettingsPage.ShareSecurity.titleRef),
                                summary = securitySummary,
                                onClick = { currentPage = SettingsPage.ShareSecurity }
                            )
                        }
                    }

                    item(key = "group-ai-collab") {
                        SectionLabel(tr(S.settings_section_ai_collab))
                        CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                            val aiSummary = when {
                                settings.aiAssistantModel.isNotBlank() -> settings.aiAssistantModel
                                settings.aiAssistantEndpoint.isNotBlank() -> tr(S.settings_ai_summary_select_model)
                                settings.copilotAutoCaptions -> tr(S.settings_ai_summary_captions_on)
                                else -> tr(S.settings_ai_summary_unconfigured)
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.SmartToy,
                                title = tr(SettingsPage.AiAssistant.titleRef),
                                summary = aiSummary,
                                onClick = { currentPage = SettingsPage.AiAssistant }
                            )
                        }
                    }

                    item(key = "group-system-support") {
                        SectionLabel(tr(S.settings_section_system_support))
                        CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                            val aboutSummary = when (appUpdate?.stage) {
                                AppUpdateStage.Available -> tr(S.settings_update_summary_available, appUpdate.version.orEmpty())
                                AppUpdateStage.Ready -> tr(S.settings_update_summary_ready)
                                AppUpdateStage.Downloading -> tr(S.settings_update_summary_downloading)
                                else -> "v$appVersionName"
                            }
                            SettingsDirectoryRow(
                                icon = Icons.Rounded.Info,
                                title = tr(SettingsPage.About.titleRef),
                                summary = aboutSummary,
                                onClick = { currentPage = SettingsPage.About }
                            )
                        }
                    }

                    item(key = "logout") {
                        HighlightContainer(
                            highlighted = highlightedItemId == "logout",
                            cornerRadius = 14.dp
                        ) {
                            CohavoraOutlineButton(
                                text = tr(S.settings_logout_btn),
                                onClick = onLogout,
                                modifier = Modifier.fillMaxWidth()
                            )
                        }
                    }
                }
            }
        } else {
            // Secondary subpage top bar: Back + title
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.surface.copy(alpha = 0.92f))
                    .statusBarsPadding()
                    .padding(horizontal = 10.dp, vertical = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    modifier = Modifier.weight(1f),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Row(
                        modifier = Modifier
                            .clip(RoundedCornerShape(999.dp))
                            .testTag(CohavoraTestTags.SETTINGS_BACK_BTN)
                            .clickable { currentPage = SettingsPage.Root }
                            .padding(horizontal = 8.dp, vertical = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(4.dp)
                    ) {
                        Icon(
                            imageVector = Icons.AutoMirrored.Rounded.ArrowBack,
                            contentDescription = tr(S.settings_back),
                            tint = p.accent,
                            modifier = Modifier.size(19.dp)
                        )
                        Text(tr(S.settings_back), color = p.accent, fontSize = 13.5.sp, fontWeight = FontWeight.SemiBold)
                    }
                    Text(
                        text = tr(currentPage.titleRef),
                        color = p.text,
                        fontSize = 17.sp,
                        fontWeight = FontWeight.Bold,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                when (currentPage) {
                    SettingsPage.AiAssistant -> {
                        val ready = settings.aiAssistantEndpoint.isNotBlank() &&
                            settings.aiAssistantModel.isNotBlank() &&
                            aiAssistantApiKey.isNotBlank()
                        StatusBadgePill(
                            text = if (ready) tr(S.settings_ai_status_ready) else tr(S.settings_ai_status_pending),
                            tone = if (ready) BadgeTone.Success else BadgeTone.Accent
                        )
                    }
                    SettingsPage.About -> StatusBadgePill(
                        text = "v$appVersionName",
                        tone = BadgeTone.Accent
                    )
                    else -> Unit
                }
            }

            when (currentPage) {
                SettingsPage.AudioVideo -> SubTabCapsuleRow(
                    tabs = AvSubTab.entries,
                    selected = avSubTab,
                    labelOf = { tr(it.labelRef) },
                    onSelect = { avSubTab = it }
                )
                SettingsPage.ShareSecurity -> SubTabCapsuleRow(
                    tabs = ShareSecuritySubTab.entries,
                    selected = shareSecuritySubTab,
                    labelOf = { tr(it.labelRef) },
                    onSelect = { shareSecuritySubTab = it }
                )
                SettingsPage.AiAssistant -> SubTabCapsuleRow(
                    tabs = AiSubTab.entries,
                    selected = aiSubTab,
                    labelOf = { tr(it.labelRef) },
                    onSelect = { aiSubTab = it }
                )
                SettingsPage.About -> SubTabCapsuleRow(
                    tabs = AboutSubTab.entries,
                    selected = aboutSubTab,
                    labelOf = { tr(it.labelRef) },
                    onSelect = { aboutSubTab = it }
                )
                else -> Unit
            }

            LazyColumn(
                state = subListState,
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f)
                    .imePadding()
                    .navigationBarsPadding(),
                contentPadding = PaddingValues(start = 16.dp, end = 16.dp, top = 12.dp, bottom = 22.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                when (currentPage) {
                    SettingsPage.General -> {
                        item(key = "appearance_mode") {
                            SectionLabel(tr(S.settings_appearance_section))
                            HighlightCard(
                                highlighted = highlightedItemId == "appearance_mode",
                                cornerRadius = 18.dp,
                                contentPadding = PaddingValues(horizontal = 12.dp, vertical = 12.dp)
                            ) {
                                Row(
                                    modifier = Modifier.fillMaxWidth(),
                                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                                ) {
                                    AppearanceChoiceCard(
                                        mode = AppearanceMode.Obsidian,
                                        primaryDot = Color(0xFF58B4FF),
                                        bgDot = Color(0xFF0D1117),
                                        selected = settings.appearanceMode == AppearanceMode.Obsidian,
                                        onClick = { onSelectAppearance(AppearanceMode.Obsidian) },
                                        modifier = Modifier.weight(1f)
                                    )
                                    AppearanceChoiceCard(
                                        mode = AppearanceMode.Teal,
                                        primaryDot = Color(0xFF0D7A67),
                                        bgDot = Color(0xFFEFF6F3),
                                        selected = settings.appearanceMode == AppearanceMode.Teal,
                                        onClick = { onSelectAppearance(AppearanceMode.Teal) },
                                        modifier = Modifier.weight(1f)
                                    )
                                    AppearanceChoiceCard(
                                        mode = AppearanceMode.BusinessLight,
                                        primaryDot = Color(0xFF0969DA),
                                        bgDot = Color(0xFFF5F7FA),
                                        selected = settings.appearanceMode == AppearanceMode.BusinessLight,
                                        onClick = { onSelectAppearance(AppearanceMode.BusinessLight) },
                                        modifier = Modifier.weight(1f)
                                    )
                                }
                            }
                        }

                        item(key = "app_language") {
                            SectionLabel(tr(S.settings_language_section))
                            val currentLabel = tr(settings.appLanguage.displayNameRef)
                            val languageSubtitle = if (settings.appLanguage == AppLanguage.System) {
                                systemSubtitle
                            } else {
                                tr(S.settings_language_current, currentLabel)
                            }
                            HighlightCard(
                                highlighted = highlightedItemId == "app_language",
                                cornerRadius = 18.dp,
                                contentPadding = PaddingValues(0.dp)
                            ) {
                                Row(
                                    modifier = Modifier
                                        .fillMaxWidth()
                                        .testTag(CohavoraTestTags.SETTINGS_LANGUAGE_CARD)
                                        .clickable { activePicker = SettingsPickerSheet.Language }
                                        .padding(horizontal = 14.dp, vertical = 12.dp),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.SpaceBetween
                                ) {
                                    Column(modifier = Modifier.weight(1f)) {
                                        Text(tr(S.settings_language_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                        Text(
                                            text = languageSubtitle,
                                            color = p.textSub,
                                            fontSize = 11.5.sp
                                        )
                                    }
                                    Spacer(Modifier.width(8.dp))
                                    DropdownPillButton(currentLabel) {
                                        activePicker = SettingsPickerSheet.Language
                                    }
                                }
                            }
                        }

                        item(key = "general_join_prefs") {
                            SectionLabel(tr(S.settings_general_join_section))
                            CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                HighlightRow(highlighted = highlightedItemId == "auto_mic") {
                                    CohavoraSwitchRow(
                                        tr(S.settings_auto_mic_title),
                                        tr(S.settings_auto_mic_sub),
                                        settings.autoMicOnJoin,
                                        { v -> onUpdateSettings { it.copy(autoMicOnJoin = v) } }
                                    )
                                }
                                HorizontalDivider(color = p.border)
                                HighlightRow(highlighted = highlightedItemId == "auto_cam") {
                                    CohavoraSwitchRow(
                                        tr(S.settings_auto_cam_title),
                                        tr(S.settings_auto_cam_sub),
                                        settings.autoCamOnJoin,
                                        { v -> onUpdateSettings { it.copy(autoCamOnJoin = v) } }
                                    )
                                }
                                HorizontalDivider(color = p.border)
                                HighlightRow(highlighted = highlightedItemId == "keep_screen_on") {
                                    CohavoraSwitchRow(
                                        tr(S.settings_keep_screen_on_title),
                                        tr(S.settings_keep_screen_on_sub),
                                        settings.keepScreenOn,
                                        { v -> onUpdateSettings { it.copy(keepScreenOn = v) } }
                                    )
                                }
                            }
                        }
                    }

                    SettingsPage.AudioVideo -> when (avSubTab) {
                        AvSubTab.Audio -> {
                            item(key = "audio_route") {
                                SectionLabel(tr(S.settings_audio_route_section))
                                val routeDisplay = audioRouteLabel(settings.audioRoute)
                                HighlightCard(
                                    highlighted = highlightedItemId == "audio_route",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(0.dp)
                                ) {
                                    Row(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .clickable { activePicker = SettingsPickerSheet.AudioRoute }
                                            .padding(horizontal = 14.dp, vertical = 12.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(tr(S.settings_audio_route_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                            Text(
                                                tr(S.settings_audio_route_current, routeDisplay),
                                                color = p.textSub,
                                                fontSize = 11.5.sp
                                            )
                                        }
                                        Spacer(Modifier.width(8.dp))
                                        DropdownPillButton(routeDisplay) {
                                            activePicker = SettingsPickerSheet.AudioRoute
                                        }
                                    }
                                }
                            }

                            item(key = "mic_test") {
                                SectionLabel(tr(S.settings_mic_test_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "mic_test",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Text(
                                            tr(S.settings_mic_test_title),
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 13.5.sp
                                        )
                                        Text(
                                            when {
                                                micHasSamples -> "${(micLevel * 100f).roundToInt()}%"
                                                micTesting -> tr(S.settings_mic_waiting_samples)
                                                else -> tr(S.settings_mic_untested)
                                            },
                                            color = if (micTesting) p.accent2 else p.textMuted,
                                            fontSize = 12.sp,
                                            fontFamily = FontFamily.Monospace
                                        )
                                    }
                                    Spacer(Modifier.height(8.dp))
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        LinearProgressIndicator(
                                            progress = { micLevel },
                                            modifier = Modifier
                                                .weight(1f)
                                                .height(8.dp)
                                                .clip(RoundedCornerShape(999.dp)),
                                            color = p.accent2,
                                            trackColor = p.surfaceAlt
                                        )
                                        Box(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(999.dp))
                                                .background(p.accent)
                                                .clickable {
                                                    micStatusMessage = null
                                                    if (isMeetingMicActive) {
                                                        micStatusMessage = AppStrings.get(S.settings_mic_in_meeting_active)
                                                    } else if (micTesting) {
                                                        micTesting = false
                                                    } else if (hasMicPermission) {
                                                        micTesting = true
                                                    } else {
                                                        micPermLauncher.launch(Manifest.permission.RECORD_AUDIO)
                                                    }
                                                }
                                                .padding(horizontal = 12.dp, vertical = 6.dp)
                                        ) {
                                            Text(
                                                if (micTesting) tr(S.settings_mic_stop_btn) else tr(S.settings_mic_start_btn),
                                                color = p.onAccent,
                                                fontSize = 11.5.sp,
                                                fontWeight = FontWeight.Bold
                                            )
                                        }
                                    }
                                    micStatusMessage?.let { msg ->
                                        Spacer(Modifier.height(6.dp))
                                        Text(msg, color = p.warning, fontSize = 11.5.sp)
                                    }
                                }
                            }

                            item(key = "speaker_test") {
                                SectionLabel(tr(S.settings_speaker_test_section))
                                val routeDisplay = audioRouteLabel(settings.audioRoute)
                                HighlightCard(
                                    highlighted = highlightedItemId == "speaker_test",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                                ) {
                                    val (speakerBadgeLabel, speakerBadgeTone) = when (speakerCheckStatus) {
                                        PrejoinDeviceChecks.Status.Verified -> tr(S.settings_status_verified) to BadgeTone.Success
                                        PrejoinDeviceChecks.Status.Stale -> tr(S.settings_status_stale) to BadgeTone.Warning
                                        PrejoinDeviceChecks.Status.Unavailable -> tr(S.settings_status_unavailable) to BadgeTone.Warning
                                        PrejoinDeviceChecks.Status.Failed -> tr(S.settings_status_failed) to BadgeTone.Danger
                                        PrejoinDeviceChecks.Status.Unchecked -> tr(S.settings_status_unchecked) to BadgeTone.Accent
                                    }
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Text(
                                            tr(S.settings_speaker_test_title),
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 13.5.sp
                                        )
                                        StatusBadgePill(speakerBadgeLabel, speakerBadgeTone)
                                    }
                                    Spacer(Modifier.height(8.dp))
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        Text(
                                            text = when {
                                                speakerTesting -> tr(S.settings_speaker_playing_desc, routeDisplay)
                                                isMeetingAudioActive -> tr(S.settings_speaker_in_meeting_desc)
                                                else -> tr(S.settings_speaker_idle_desc, routeDisplay)
                                            },
                                            color = if (speakerTesting) p.accent2 else p.textSub,
                                            fontSize = 11.5.sp,
                                            modifier = Modifier.weight(1f)
                                        )
                                        Box(
                                            modifier = Modifier
                                                .clip(RoundedCornerShape(999.dp))
                                                .background(if (isMeetingAudioActive) p.surfaceAlt else p.accent)
                                                .clickable {
                                                    if (isMeetingAudioActive) {
                                                        speakerStatusError = false
                                                        speakerStatusMessage = AppStrings.get(S.settings_speaker_in_meeting_toast)
                                                    } else if (speakerTesting) {
                                                        speakerTestToken++
                                                        speakerPlayer.stop()
                                                        speakerTesting = false
                                                        speakerStatusError = false
                                                        speakerStatusMessage = AppStrings.get(S.settings_speaker_stopped_toast)
                                                    } else {
                                                        val route = settings.audioRoute
                                                        val routeText = audioRouteText(route)
                                                        val token = ++speakerTestToken
                                                        speakerStatusError = false
                                                        speakerStatusMessage = AppStrings.get(S.settings_speaker_playing_toast, routeText)
                                                        speakerTesting = true
                                                        val started = speakerPlayer.start(
                                                            route = route,
                                                            onCompleted = { endpointId ->
                                                                postToMain {
                                                                    if (token == speakerTestToken) {
                                                                        deviceChecks?.recordSpeaker(endpointId, route)
                                                                        speakerTesting = false
                                                                        speakerStatusError = false
                                                                        speakerStatusMessage = AppStrings.get(
                                                                            S.settings_speaker_done_toast,
                                                                            audioRouteText(route)
                                                                        )
                                                                        speakerCheckVersion++
                                                                    }
                                                                }
                                                            },
                                                            onError = { err ->
                                                                postToMain {
                                                                    if (token == speakerTestToken) {
                                                                        deviceChecks?.recordSpeaker(null, route)
                                                                        speakerTesting = false
                                                                        speakerStatusError = true
                                                                        speakerStatusMessage = err
                                                                        speakerCheckVersion++
                                                                    }
                                                                }
                                                            }
                                                        )
                                                        if (!started && token == speakerTestToken) {
                                                            speakerTesting = false
                                                        }
                                                    }
                                                }
                                                .padding(horizontal = 12.dp, vertical = 6.dp)
                                        ) {
                                            Text(
                                                if (speakerTesting) tr(S.settings_speaker_stop_btn) else tr(S.settings_speaker_start_btn),
                                                color = if (isMeetingAudioActive) p.textMuted else p.onAccent,
                                                fontSize = 11.5.sp,
                                                fontWeight = FontWeight.Bold
                                            )
                                        }
                                    }
                                    if (speakerTesting) {
                                        Spacer(Modifier.height(8.dp))
                                        LinearProgressIndicator(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .height(4.dp)
                                                .clip(RoundedCornerShape(999.dp)),
                                            color = p.accent2,
                                            trackColor = p.surfaceAlt
                                        )
                                    }
                                    speakerStatusMessage?.let { msg ->
                                        Spacer(Modifier.height(6.dp))
                                        Text(
                                            msg,
                                            color = if (speakerStatusError) p.warning else p.textSub,
                                            fontSize = 11.5.sp
                                        )
                                    }
                                }
                            }
                        }

                        AvSubTab.Video -> {
                            item(key = "camera_card") {
                                SectionLabel(tr(S.settings_camera_section))
                                val lensLabel = if (previewFrontCamera) {
                                    tr(S.settings_camera_front)
                                } else {
                                    tr(S.settings_camera_rear)
                                }
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(top = 12.dp)) {
                                    Box(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .padding(horizontal = 13.dp)
                                            .height(156.dp)
                                            .clip(RoundedCornerShape(14.dp))
                                            .background(Brush.linearGradient(listOf(Color(0xFF1B2838), Color(0xFF243B55))))
                                    ) {
                                        if (camPreviewEnabled && hasCamPermission && !isMeetingCameraActive) {
                                            SettingsCameraPreviewView(
                                                mirror = settings.camMirror,
                                                frontCamera = previewFrontCamera,
                                                onCapturedDevice = { id, front -> deviceChecks?.recordCamera(id, front) },
                                                modifier = Modifier.fillMaxSize()
                                            ) { active, resLabel, err ->
                                                camPreviewRes = if (active) resLabel else null
                                                if (err != null) {
                                                    deviceChecks?.recordCamera(null, previewFrontCamera)
                                                    camPreviewStatus = err
                                                    if (!active) camPreviewEnabled = false
                                                }
                                            }
                                        } else {
                                            Box(
                                                modifier = Modifier
                                                    .align(Alignment.Center)
                                                    .graphicsLayer { scaleX = if (previewFrontCamera && settings.camMirror) -1f else 1f }
                                            ) {
                                                AvatarCircle(effectiveInitials, p.accent, size = 50.dp)
                                            }
                                        }
                                        Text(
                                            text = if (camPreviewEnabled && hasCamPermission && !isMeetingCameraActive) {
                                                tr(
                                                    S.settings_camera_preview_overlay_active,
                                                    lensLabel,
                                                    camPreviewRes ?: tr(S.settings_camera_waiting_first_frame_short)
                                                )
                                            } else {
                                                tr(
                                                    S.settings_camera_preview_overlay_idle,
                                                    lensLabel,
                                                    settings.videoSpecLabel
                                                )
                                            },
                                            color = Color(0xFFE2E8F0),
                                            fontSize = 11.sp,
                                            modifier = Modifier
                                                .align(Alignment.BottomStart)
                                                .clip(RoundedCornerShape(topEnd = 10.dp))
                                                .background(Color(0x88000000))
                                                .padding(horizontal = 10.dp, vertical = 6.dp)
                                        )
                                        Box(modifier = Modifier.align(Alignment.TopEnd).padding(8.dp)) {
                                            val badgeText = when {
                                                !previewFrontCamera -> tr(S.settings_camera_rear)
                                                settings.camMirror -> tr(S.settings_camera_badge_front_mirrored)
                                                else -> tr(S.settings_camera_badge_front_normal)
                                            }
                                            StatusBadgePill(badgeText, BadgeTone.Accent)
                                        }
                                    }
                                    HighlightRow(highlighted = highlightedItemId == "camera_preview") {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 10.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(tr(S.settings_camera_preview_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                                Text(
                                                    camPreviewStatus ?: if (isMeetingCameraActive) {
                                                        tr(S.settings_camera_busy_in_meeting)
                                                    } else if (camPreviewEnabled && camPreviewRes != null) {
                                                        tr(S.settings_camera_first_frame_ready, lensLabel)
                                                    } else if (camPreviewEnabled) {
                                                        tr(S.settings_camera_waiting_first_frame)
                                                    } else {
                                                        tr(S.settings_camera_idle_hint)
                                                    },
                                                    color = if (camPreviewStatus != null) p.warning else p.textSub,
                                                    fontSize = 11.5.sp
                                                )
                                            }
                                            Spacer(Modifier.width(8.dp))
                                            SmallPillButton(
                                                if (camPreviewEnabled) tr(S.settings_camera_stop_btn)
                                                else tr(S.settings_camera_start_btn)
                                            ) {
                                                camPreviewStatus = null
                                                camPreviewRes = null
                                                if (isMeetingCameraActive) {
                                                    camPreviewStatus = AppStrings.get(S.settings_camera_in_meeting_active)
                                                } else if (camPreviewEnabled) {
                                                    camPreviewEnabled = false
                                                } else if (hasCamPermission) {
                                                    camPreviewEnabled = true
                                                } else {
                                                    camPermLauncher.launch(Manifest.permission.CAMERA)
                                                }
                                            }
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "camera_lens") {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 10.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(tr(S.settings_camera_lens_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                                Text(tr(S.settings_camera_lens_sub), color = p.textSub, fontSize = 11.5.sp)
                                            }
                                            Spacer(Modifier.width(8.dp))
                                            Row(
                                                modifier = Modifier
                                                    .clip(RoundedCornerShape(999.dp))
                                                    .background(p.surfaceAlt)
                                                    .border(1.dp, p.border, RoundedCornerShape(999.dp))
                                                    .padding(3.dp),
                                                horizontalArrangement = Arrangement.spacedBy(3.dp)
                                            ) {
                                                listOf(
                                                    true to tr(S.settings_camera_front),
                                                    false to tr(S.settings_camera_rear)
                                                ).forEach { (isFront, label) ->
                                                    val selected = previewFrontCamera == isFront
                                                    Box(
                                                        modifier = Modifier
                                                            .clip(RoundedCornerShape(999.dp))
                                                            .background(if (selected) p.accent else Color.Transparent)
                                                            .clickable {
                                                                if (previewFrontCamera != isFront) {
                                                                    onUpdateSettings { it.copy(preferFrontCamera = isFront) }
                                                                    camPreviewStatus = null
                                                                    camPreviewRes = null
                                                                }
                                                            }
                                                            .padding(horizontal = 12.dp, vertical = 5.dp)
                                                    ) {
                                                        Text(
                                                            text = label,
                                                            color = if (selected) p.onAccent else p.textSub,
                                                            fontSize = 11.5.sp,
                                                            fontWeight = FontWeight.Bold
                                                        )
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "cam_mirror") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_cam_mirror_title),
                                            tr(S.settings_cam_mirror_sub),
                                            settings.camMirror,
                                            { v -> onUpdateSettings { it.copy(camMirror = v) } }
                                        )
                                    }
                                }
                            }

                            item(key = "video_codec") {
                                SectionLabel(tr(S.settings_video_codec_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "video_codec",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(0.dp)
                                ) {
                                    Row(
                                        modifier = Modifier
                                            .fillMaxWidth()
                                            .clickable { activePicker = SettingsPickerSheet.Codec }
                                            .padding(horizontal = 14.dp, vertical = 12.dp),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(tr(S.settings_video_codec_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                            Text(videoCodecLabel(settings.codecPreference), color = p.textSub, fontSize = 11.5.sp)
                                        }
                                        Spacer(Modifier.width(8.dp))
                                        DropdownPillButton(tr(S.settings_select_btn)) { activePicker = SettingsPickerSheet.Codec }
                                    }
                                }
                            }
                        }
                    }

                    SettingsPage.ShareSecurity -> when (shareSecuritySubTab) {
                        ShareSecuritySubTab.Share -> {
                            item(key = "share_privacy_card") {
                                SectionLabel(tr(S.settings_share_privacy_section))
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "share_privacy_shield") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_privacy_shield_title),
                                            tr(S.settings_share_privacy_shield_sub),
                                            settings.sharePrivacyShield,
                                            { v -> onUpdateSettings { it.copy(sharePrivacyShield = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_system_audio") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_system_audio_title),
                                            tr(S.settings_share_system_audio_sub),
                                            settings.shareSystemAudioDefault,
                                            { v -> onUpdateSettings { it.copy(shareSystemAudioDefault = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_call_protection") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_call_protection_title),
                                            tr(S.settings_share_call_protection_sub),
                                            settings.shareCallProtection,
                                            { v -> onUpdateSettings { it.copy(shareCallProtection = v) } }
                                        )
                                    }
                                }
                            }

                            item(key = "share_overlay_card") {
                                SectionLabel(tr(S.settings_share_overlay_section))
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "share_floating_bar") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_floating_bar_title),
                                            tr(S.settings_share_floating_bar_sub),
                                            settings.shareFloatingBar,
                                            { v -> onUpdateSettings { it.copy(shareFloatingBar = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "share_pre_sheet") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_share_pre_sheet_title),
                                            tr(S.settings_share_pre_sheet_sub),
                                            !settings.skipSharePreSheet,
                                            { show -> onUpdateSettings { it.copy(skipSharePreSheet = !show) } }
                                        )
                                    }
                                }
                            }
                        }

                        ShareSecuritySubTab.E2ee -> {
                            item(key = "e2ee_config_card") {
                                SectionLabel(tr(S.settings_e2ee_section))
                                val (fpText, fpBadge, fpTone) = when {
                                    e2eeSessionActive && !activeMeetingCode.isNullOrBlank() ->
                                        Triple(tr(S.settings_e2ee_fp_active), tr(S.settings_e2ee_badge_enabled), BadgeTone.Success)
                                    kernelDiag.e2eeAvailable ->
                                        Triple(tr(S.settings_e2ee_fp_ready), tr(S.settings_e2ee_badge_ready), BadgeTone.Success)
                                    else ->
                                        Triple(tr(S.settings_e2ee_fp_unavailable), tr(S.settings_status_unavailable), BadgeTone.Warning)
                                }
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "e2ee_default") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_e2ee_default_title),
                                            tr(S.settings_e2ee_default_sub),
                                            settings.e2eeDefault,
                                            { v -> onUpdateSettings { it.copy(e2eeDefault = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "e2ee_key") {
                                        var keyInput by remember { mutableStateOf("") }
                                        Column(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 12.dp),
                                            verticalArrangement = Arrangement.spacedBy(8.dp)
                                        ) {
                                            OutlinedTextField(
                                                value = keyInput,
                                                onValueChange = { keyInput = it.take(4096) },
                                                modifier = Modifier.fillMaxWidth(),
                                                label = { Text(tr(S.settings_e2ee_key_label)) },
                                                singleLine = true,
                                                visualTransformation = PasswordVisualTransformation(),
                                                shape = RoundedCornerShape(14.dp)
                                            )
                                            Row(
                                                modifier = Modifier.fillMaxWidth(),
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.SpaceBetween
                                            ) {
                                                Text(
                                                    text = e2eeKeyToast ?: tr(S.settings_e2ee_key_memory_hint),
                                                    color = if (e2eeKeyError) p.danger else if (e2eeKeyToast != null) p.success else p.textSub,
                                                    fontSize = 11.5.sp,
                                                    modifier = Modifier.weight(1f)
                                                )
                                                Spacer(Modifier.width(8.dp))
                                                SmallPillButton(tr(S.settings_e2ee_apply_key_btn)) {
                                                    if (onSetMeetingKey(keyInput)) {
                                                        keyInput = ""
                                                        e2eeKeyError = false
                                                        e2eeKeyToast = AppStrings.get(S.settings_e2ee_key_set_ok)
                                                    } else {
                                                        e2eeKeyError = true
                                                        e2eeKeyToast = AppStrings.get(S.settings_e2ee_key_invalid)
                                                    }
                                                }
                                            }
                                        }
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "e2ee_status") {
                                        Row(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .padding(horizontal = 14.dp, vertical = 12.dp),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Column(modifier = Modifier.weight(1f)) {
                                                Text(tr(S.settings_e2ee_status_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                                Text(
                                                    fpText,
                                                    color = p.textSub,
                                                    fontSize = 11.5.sp,
                                                    fontFamily = if (e2eeSessionActive) FontFamily.Monospace else FontFamily.Default
                                                )
                                            }
                                            Spacer(Modifier.width(8.dp))
                                            StatusBadgePill(fpBadge, fpTone, Icons.Rounded.Shield)
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SettingsPage.AiAssistant -> when (aiSubTab) {
                        AiSubTab.Config -> {
                            item(key = "ai_connection_card") {
                                // Automatically cancel any in-flight /models request when leaving the assistant config tab or page
                                DisposableEffect(Unit) {
                                    onDispose {
                                        cancelInFlightModelFetch()
                                    }
                                }
                                SectionLabel(tr(S.settings_ai_connection_section))
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(14.dp)) {
                                    val endpointTrimmed = settings.aiAssistantEndpoint.trim()
                                    val resolvedModelsResult = remember(endpointTrimmed) {
                                        if (endpointTrimmed.isEmpty()) null
                                        else runCatching { AiModelCatalogClient.resolveModelsUrl(endpointTrimmed) }
                                    }

                                    HighlightRow(
                                        highlighted = highlightedItemId == "ai_endpoint",
                                        cornerRadius = 14.dp
                                    ) {
                                        OutlinedTextField(
                                            value = settings.aiAssistantEndpoint,
                                            onValueChange = { raw ->
                                                val clean = raw.take(2048)
                                                if (clean != settings.aiAssistantEndpoint) {
                                                    lastCachedEndpoint = clean
                                                    cancelInFlightModelFetch()
                                                    fetchedModels = emptyList()
                                                    filteredNonChatCount = 0
                                                    hasFetchedModels = false
                                                    modelFetchError = null
                                                    if (activePicker == SettingsPickerSheet.AiModel) {
                                                        activePicker = null
                                                    }
                                                    onUpdateSettings { it.copy(aiAssistantEndpoint = clean) }
                                                }
                                            },
                                            modifier = Modifier.fillMaxWidth(),
                                            label = { Text(tr(S.settings_ai_endpoint_label)) },
                                            placeholder = { Text("https://api.openai.com/v1/chat/completions", fontSize = 12.sp) },
                                            singleLine = true,
                                            shape = RoundedCornerShape(14.dp)
                                        )
                                    }

                                    Spacer(Modifier.height(10.dp))

                                    HighlightRow(
                                        highlighted = highlightedItemId == "ai_api_key",
                                        cornerRadius = 14.dp
                                    ) {
                                        OutlinedTextField(
                                            value = aiAssistantApiKey,
                                            onValueChange = { onUpdateAiAssistantApiKey(it.take(4096)) },
                                            modifier = Modifier.fillMaxWidth(),
                                            label = { Text(tr(S.settings_ai_api_key_label)) },
                                            placeholder = { Text("sk-...", fontSize = 12.sp) },
                                            singleLine = true,
                                            visualTransformation = if (showAiApiKey) {
                                                VisualTransformation.None
                                            } else {
                                                PasswordVisualTransformation()
                                            },
                                            trailingIcon = {
                                                IconButton(onClick = { showAiApiKey = !showAiApiKey }) {
                                                    Icon(
                                                        imageVector = if (showAiApiKey) Icons.Rounded.VisibilityOff else Icons.Rounded.Visibility,
                                                        contentDescription = tr(S.settings_ai_toggle_key_cd),
                                                        tint = p.textSub
                                                    )
                                                }
                                            },
                                            shape = RoundedCornerShape(14.dp)
                                        )
                                    }

                                    Spacer(Modifier.height(10.dp))

                                    HighlightRow(
                                        highlighted = highlightedItemId == "ai_model",
                                        cornerRadius = 14.dp
                                    ) {
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.spacedBy(6.dp)
                                        ) {
                                            OutlinedTextField(
                                                value = settings.aiAssistantModel,
                                                onValueChange = { raw ->
                                                    val clean = raw.take(160)
                                                    onUpdateSettings { it.copy(aiAssistantModel = clean) }
                                                },
                                                modifier = Modifier.weight(1f),
                                                label = { Text(tr(S.settings_ai_model_label)) },
                                                placeholder = { Text(tr(S.settings_ai_model_placeholder), fontSize = 11.5.sp) },
                                                singleLine = true,
                                                shape = RoundedCornerShape(14.dp)
                                            )
                                            Row(
                                                modifier = Modifier.padding(top = 6.dp),
                                                verticalAlignment = Alignment.CenterVertically,
                                                horizontalArrangement = Arrangement.spacedBy(6.dp)
                                            ) {
                                                Box(
                                                    modifier = Modifier
                                                        .clip(RoundedCornerShape(999.dp))
                                                        .testTag(CohavoraTestTags.SETTINGS_AI_FETCH_MODELS_BTN)
                                                        .background(if (fetchingModels) p.surfaceAlt else p.accent)
                                                        .clickable(enabled = !fetchingModels, onClick = startFetchModels)
                                                        .padding(horizontal = 12.dp, vertical = 10.dp)
                                                ) {
                                                    Text(
                                                        text = if (fetchingModels) tr(S.settings_ai_fetching_btn) else tr(S.settings_ai_fetch_btn),
                                                        color = if (fetchingModels) p.textMuted else p.onAccent,
                                                        fontSize = 12.sp,
                                                        fontWeight = FontWeight.Bold,
                                                        maxLines = 1
                                                    )
                                                }
                                                if (fetchedModels.isNotEmpty()) {
                                                    Box(
                                                        modifier = Modifier
                                                            .clip(RoundedCornerShape(999.dp))
                                                            .background(p.accentSoft)
                                                            .border(1.dp, p.accent, RoundedCornerShape(999.dp))
                                                            .clickable {
                                                                modelFilterQuery = ""
                                                                activePicker = SettingsPickerSheet.AiModel
                                                            }
                                                            .padding(horizontal = 10.dp, vertical = 10.dp)
                                                    ) {
                                                        Text(
                                                            text = tr(S.settings_ai_select_count_btn, fetchedModels.size),
                                                            color = p.accent,
                                                            fontSize = 12.sp,
                                                            fontWeight = FontWeight.Bold,
                                                            maxLines = 1
                                                        )
                                                    }
                                                }
                                            }
                                        }
                                    }

                                    Spacer(Modifier.height(8.dp))

                                    when {
                                        endpointTrimmed.isEmpty() -> {
                                            Text(
                                                text = tr(S.settings_ai_endpoint_empty_hint),
                                                color = p.textSub,
                                                fontSize = 11.5.sp,
                                                lineHeight = 16.sp
                                            )
                                        }
                                        resolvedModelsResult?.isFailure == true -> {
                                            val errMsg = resolvedModelsResult.exceptionOrNull()?.message
                                                ?.takeIf { it.isNotBlank() }
                                                ?: tr(S.settings_ai_invalid_url_hint)
                                            Text(
                                                text = errMsg,
                                                color = p.danger,
                                                fontSize = 11.5.sp,
                                                lineHeight = 16.sp
                                            )
                                        }
                                        resolvedModelsResult?.isSuccess == true -> {
                                            val modelsUrl = resolvedModelsResult.getOrNull().orEmpty()
                                            Text(
                                                text = tr(S.settings_ai_models_endpoint_preview, modelsUrl),
                                                color = p.textMuted,
                                                fontSize = 11.sp,
                                                fontFamily = FontFamily.Monospace,
                                                maxLines = 2,
                                                overflow = TextOverflow.Ellipsis
                                            )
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
                                            trackColor = p.surfaceAlt
                                        )
                                        Spacer(Modifier.height(4.dp))
                                        Text(tr(S.settings_ai_fetching_progress), color = p.accent, fontSize = 11.5.sp)
                                    } else if (!modelFetchError.isNullOrBlank()) {
                                        Spacer(Modifier.height(6.dp))
                                        Text(
                                            text = modelFetchError.orEmpty(),
                                            color = p.danger,
                                            fontSize = 11.5.sp,
                                            lineHeight = 16.sp
                                        )
                                    } else if (hasFetchedModels) {
                                        Spacer(Modifier.height(6.dp))
                                        val fetchSummary = when {
                                            fetchedModels.isEmpty() -> tr(S.settings_ai_fetch_empty_chat)
                                            filteredNonChatCount > 0 -> tr(
                                                S.settings_ai_fetch_filtered_summary,
                                                fetchedModels.size,
                                                filteredNonChatCount
                                            )
                                            else -> tr(S.settings_ai_fetch_summary, fetchedModels.size)
                                        }
                                        Text(
                                            text = fetchSummary,
                                            color = if (fetchedModels.isEmpty()) p.warning else p.success,
                                            fontSize = 11.5.sp
                                        )
                                    }
                                }
                            }

                            item(key = "ai_permissions_card") {
                                SectionLabel(tr(S.settings_ai_permissions_section))
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "ai_allow_actions") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_ai_allow_actions_title),
                                            tr(S.settings_ai_allow_actions_sub),
                                            settings.aiAssistantAllowActions,
                                            { v -> onUpdateSettings { it.copy(aiAssistantAllowActions = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "ai_allow_directory") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_ai_allow_directory_title),
                                            tr(S.settings_ai_allow_directory_sub),
                                            settings.aiAssistantAllowDirectory,
                                            { v -> onUpdateSettings { it.copy(aiAssistantAllowDirectory = v) } }
                                        )
                                    }
                                }
                            }
                        }

                        AiSubTab.Copilot -> {
                            item(key = "copilot_card") {
                                SectionLabel(tr(S.settings_copilot_section))
                                CohavoraCard(cornerRadius = 18.dp, contentPadding = PaddingValues(0.dp)) {
                                    HighlightRow(highlighted = highlightedItemId == "copilot_captions") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_copilot_captions_title),
                                            tr(S.settings_copilot_captions_sub),
                                            settings.copilotAutoCaptions,
                                            { v -> onUpdateSettings { it.copy(copilotAutoCaptions = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "copilot_translate") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_copilot_translate_title),
                                            tr(S.settings_copilot_translate_sub),
                                            settings.copilotTranslate,
                                            { v -> onUpdateSettings { it.copy(copilotTranslate = v) } }
                                        )
                                    }
                                    HorizontalDivider(color = p.border)
                                    HighlightRow(highlighted = highlightedItemId == "copilot_minutes") {
                                        CohavoraSwitchRow(
                                            tr(S.settings_copilot_minutes_title),
                                            tr(S.settings_copilot_minutes_sub),
                                            settings.copilotAutoMinutes,
                                            { v -> onUpdateSettings { it.copy(copilotAutoMinutes = v) } }
                                        )
                                    }
                                }
                            }
                        }
                    }

                    SettingsPage.About -> when (aboutSubTab) {
                        AboutSubTab.Update -> {
                            item(key = "app_update") {
                                SectionLabel(tr(S.settings_update_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "app_update",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(14.dp)
                                ) {
                                    Text(
                                        text = tr(S.settings_about_app_version, appVersionName),
                                        color = p.text,
                                        fontWeight = FontWeight.Bold,
                                        fontSize = 14.5.sp
                                    )
                                    Spacer(Modifier.height(3.dp))
                                    Text(
                                        text = "${Build.MANUFACTURER} ${Build.MODEL} · Android ${Build.VERSION.RELEASE}",
                                        color = p.textMuted,
                                        fontSize = 11.5.sp
                                    )
                                    Spacer(Modifier.height(10.dp))
                                    HorizontalDivider(color = p.border)
                                    Spacer(Modifier.height(10.dp))
                                    if (appUpdate != null) {
                                        val status = when (appUpdate.stage) {
                                            AppUpdateStage.Idle -> tr(S.settings_update_stage_idle, appVersionName)
                                            AppUpdateStage.Checking -> tr(S.settings_update_stage_checking)
                                            AppUpdateStage.UpToDate -> tr(S.settings_update_stage_uptodate)
                                            AppUpdateStage.Available -> if (appUpdate.forceUpdate) {
                                                tr(S.settings_update_stage_available_force, appUpdate.version.orEmpty())
                                            } else {
                                                tr(S.settings_update_stage_available, appUpdate.version.orEmpty())
                                            }
                                            AppUpdateStage.Downloading -> appUpdate.progress?.let {
                                                tr(S.settings_update_stage_downloading_pct, it)
                                            } ?: tr(S.settings_update_stage_downloading)
                                            AppUpdateStage.Ready -> tr(S.settings_update_stage_ready)
                                            AppUpdateStage.Verifying -> tr(S.settings_update_stage_verifying)
                                            AppUpdateStage.InstallerOpened -> tr(S.settings_update_stage_installer_opened)
                                            AppUpdateStage.Failed -> tr(S.settings_update_stage_failed)
                                        }
                                        Text(status, color = p.text, fontWeight = FontWeight.SemiBold, fontSize = 13.sp)
                                        if (appUpdate.stage == AppUpdateStage.Available && appUpdate.notes.isNotBlank()) {
                                            Spacer(Modifier.height(4.dp))
                                            Text(appUpdate.notes, color = p.textSub, fontSize = 12.sp)
                                        }
                                        appUpdate.message?.let {
                                            Spacer(Modifier.height(4.dp))
                                            Text(it, color = p.textSub, fontSize = 12.sp)
                                        }
                                        Spacer(Modifier.height(10.dp))
                                        when (appUpdate.stage) {
                                            AppUpdateStage.Checking, AppUpdateStage.Downloading ->
                                                SmallPillButton(tr(S.settings_cancel), onCancelUpdate)
                                            AppUpdateStage.Available -> Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                                SmallPillButton(tr(S.settings_update_download_btn), onDownloadUpdate)
                                                SmallPillButton(tr(S.settings_update_recheck_btn), onCheckUpdate)
                                            }
                                            AppUpdateStage.Ready, AppUpdateStage.InstallerOpened ->
                                                Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                                    SmallPillButton(tr(S.settings_update_install_btn), onInstallUpdate)
                                                    SmallPillButton(tr(S.settings_update_recheck_btn), onCheckUpdate)
                                                }
                                            AppUpdateStage.Verifying -> Unit
                                            else -> SmallPillButton(tr(S.settings_update_check_btn), onCheckUpdate)
                                        }
                                    } else {
                                        Text(
                                            text = tr(S.settings_update_service_disabled, appVersionName),
                                            color = p.textSub,
                                            fontSize = 12.5.sp
                                        )
                                    }
                                }
                            }
                        }

                        AboutSubTab.Diagnostics -> {
                            item(key = "kernel_diag") {
                                SectionLabel(tr(S.settings_diag_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "kernel_diag",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(14.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(
                                                "Cohavora Kernel · ${if (kernelDiag.loaded) kernelDiag.abiTag else tr(S.settings_diag_preview)}",
                                                color = p.text,
                                                fontWeight = FontWeight.Bold,
                                                fontSize = 13.5.sp
                                            )
                                            Spacer(Modifier.height(3.dp))
                                            Text(
                                                "${Build.MANUFACTURER} ${Build.MODEL} · Android ${Build.VERSION.RELEASE}",
                                                color = p.textMuted,
                                                fontSize = 11.sp
                                            )
                                            Spacer(Modifier.height(2.dp))
                                            Text(
                                                "${kernelDiag.summary} · $hwAvcName · GLES2=${if (rendererReady) "Ready" else "Off"}",
                                                color = p.textSub,
                                                fontSize = 11.5.sp
                                            )
                                        }
                                        Spacer(Modifier.width(8.dp))
                                        SmallPillButton(tr(S.settings_diag_rerun_btn)) {
                                            val nextDiag = KernelInfoProvider.probe()
                                            val nextAvc = SurfaceVideoCodecEncoder.probeHardwareAvcName()
                                            val nextGl = NativeSurfaceRendererBridge.isAvailable
                                            kernelDiag = nextDiag
                                            hwAvcName = nextAvc
                                            rendererReady = nextGl
                                            val msg = AppStrings.get(
                                                S.settings_diag_reprobe_done,
                                                nextDiag.abiTag,
                                                nextAvc,
                                                if (nextGl) "Ready" else "Off"
                                            )
                                            diagToast = msg
                                            Log.i("CohavoraE2E", "[SettingsDiag] version=$appVersionName $msg")
                                        }
                                    }
                                    diagToast?.let { msg ->
                                        Spacer(Modifier.height(8.dp))
                                        Text(msg, color = p.accent, fontSize = 12.sp)
                                    }
                                }
                            }

                            item(key = "export_diag") {
                                SectionLabel(tr(S.settings_diag_export_section))
                                HighlightCard(
                                    highlighted = highlightedItemId == "export_diag",
                                    cornerRadius = 18.dp,
                                    contentPadding = PaddingValues(14.dp)
                                ) {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                                    ) {
                                        SmallPillButton(tr(S.settings_diag_export_btn)) {
                                            diagToast = onExportDiagnostics() ?: AppStrings.get(S.settings_diag_export_failed)
                                        }
                                        SmallPillButton(tr(S.settings_diag_copy_btn)) {
                                            diagToast = onCopyDiagnosticSummary() ?: AppStrings.get(S.settings_diag_copy_failed)
                                        }
                                        SmallPillButton(
                                            if (showDiagTimeline) tr(S.settings_diag_hide_logs, recentDiagnosticEvents.size)
                                            else tr(S.settings_diag_show_events, recentDiagnosticEvents.size)
                                        ) {
                                            showDiagTimeline = !showDiagTimeline
                                        }
                                    }
                                    if (showDiagTimeline) {
                                        Spacer(Modifier.height(10.dp))
                                        Column(
                                            modifier = Modifier
                                                .fillMaxWidth()
                                                .clip(RoundedCornerShape(12.dp))
                                                .background(p.surfaceAlt)
                                                .padding(10.dp),
                                            verticalArrangement = Arrangement.spacedBy(4.dp)
                                        ) {
                                            if (recentDiagnosticEvents.isEmpty()) {
                                                Text(tr(S.settings_diag_no_events), color = p.textMuted, fontSize = 11.sp)
                                            } else {
                                                recentDiagnosticEvents.take(10).forEach { line ->
                                                    Text(
                                                        text = line,
                                                        color = p.textSub,
                                                        fontSize = 10.5.sp,
                                                        fontFamily = FontFamily.Monospace,
                                                        maxLines = 2,
                                                        overflow = TextOverflow.Ellipsis
                                                    )
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }

                    SettingsPage.Root -> Unit
                }
            }
        }
    }

    activePicker?.let { picker ->
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = { activePicker = null },
            sheetState = sheetState,
            windowInsets = WindowInsets.statusBars,
            containerColor = p.surface,
            contentColor = p.text
        ) {
            val baseColMod = Modifier
                .fillMaxWidth()
                .cohavoraSemanticsRoot()
                .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                .let { mod ->
                    if (picker == SettingsPickerSheet.AiModel) mod else mod.verticalScroll(rememberScrollState())
                }
                .padding(horizontal = 18.dp)
                .padding(bottom = 18.dp)

            Column(
                modifier = baseColMod,
                verticalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                when (picker) {
                    SettingsPickerSheet.Language -> {
                        Text(tr(S.settings_picker_language_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        val languageOptions = listOf(
                            Triple(AppLanguage.System, CohavoraTestTags.SETTINGS_LANGUAGE_SYSTEM, systemSubtitle),
                            Triple(AppLanguage.Chinese, CohavoraTestTags.SETTINGS_LANGUAGE_ZH, tr(S.settings_language_zh_sub)),
                            Triple(AppLanguage.English, CohavoraTestTags.SETTINGS_LANGUAGE_EN, tr(S.settings_language_en_sub))
                        )
                        languageOptions.forEach { (lang, tag, subtitle) ->
                            val selected = settings.appLanguage == lang
                            PickerOptionCard(
                                title = tr(lang.displayNameRef),
                                subtitle = subtitle,
                                selected = selected,
                                modifier = Modifier
                                    .testTag(tag)
                                    .semantics { this.selected = selected },
                                onClick = {
                                    onSelectLanguage(lang)
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.Codec -> {
                        Text(tr(S.settings_picker_codec_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        VideoCodecPreference.entries.forEach { pref ->
                            val selected = settings.codecPreference == pref
                            val desc = when (pref) {
                                VideoCodecPreference.H264Hardware -> tr(S.settings_codec_h264_desc)
                                VideoCodecPreference.HevcPowerSave -> tr(S.settings_codec_hevc_desc)
                                VideoCodecPreference.Av1Fallback -> tr(S.settings_codec_av1_desc)
                            }
                            PickerOptionCard(
                                title = videoCodecLabel(pref),
                                subtitle = desc,
                                selected = selected,
                                onClick = {
                                    onSelectCodec(pref)
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.AudioRoute -> {
                        Text(tr(S.settings_picker_audio_route_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        AudioRoute.entries.forEach { route ->
                            val selected = settings.audioRoute == route
                            val desc = when (route) {
                                AudioRoute.Speaker -> tr(S.settings_audio_route_speaker_desc)
                                AudioRoute.BluetoothSco -> tr(S.settings_audio_route_bt_desc)
                                AudioRoute.Earpiece -> tr(S.settings_audio_route_earpiece_desc)
                                AudioRoute.SystemDefault -> tr(S.settings_audio_route_system_desc)
                            }
                            PickerOptionCard(
                                title = audioRouteLabel(route),
                                subtitle = desc,
                                selected = selected,
                                onClick = {
                                    onSelectAudioRoute(route)
                                    activePicker = null
                                }
                            )
                        }
                    }

                    SettingsPickerSheet.ProfileEdit -> {
                        Text(tr(S.settings_profile_edit_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                        OutlinedTextField(
                            value = profileNick,
                            onValueChange = { profileNick = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_nickname_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profileSig,
                            onValueChange = { profileSig = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_signature_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profileEmail,
                            onValueChange = { profileEmail = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_email_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        OutlinedTextField(
                            value = profilePhone,
                            onValueChange = { profilePhone = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_profile_phone_label)) },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        CohavoraPrimaryButton(
                            text = tr(S.settings_profile_save_btn),
                            icon = Icons.Rounded.Check,
                            onClick = {
                                if (profileNick.trim().isEmpty()) {
                                    profileToast = AppStrings.get(S.settings_profile_nickname_empty)
                                } else {
                                    activePicker = null
                                    onUpdateProfile(profileNick, profileSig, profileEmail, profilePhone)
                                    profileToast = AppStrings.get(S.settings_profile_submitted)
                                }
                            },
                            modifier = Modifier.fillMaxWidth()
                        )
                    }

                    SettingsPickerSheet.AiModel -> {
                        val needle = modelFilterQuery.trim().lowercase()
                        val filteredModels = remember(fetchedModels, needle) {
                            if (needle.isEmpty()) fetchedModels
                            else fetchedModels.filter { it.lowercase().contains(needle) }
                        }
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Text(tr(S.settings_picker_ai_model_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                            StatusBadgePill(
                                text = "${filteredModels.size} / ${fetchedModels.size}",
                                tone = BadgeTone.Accent
                            )
                        }
                        if (filteredNonChatCount > 0) {
                            Text(
                                text = tr(S.settings_ai_picker_filtered_note, filteredNonChatCount),
                                color = p.textSub,
                                fontSize = 11.5.sp
                            )
                        }
                        OutlinedTextField(
                            value = modelFilterQuery,
                            onValueChange = { modelFilterQuery = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.settings_ai_picker_filter_label)) },
                            placeholder = { Text(tr(S.settings_ai_picker_filter_placeholder), fontSize = 12.sp) },
                            leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null, modifier = Modifier.size(18.dp)) },
                            trailingIcon = {
                                if (modelFilterQuery.isNotEmpty()) {
                                    IconButton(onClick = { modelFilterQuery = "" }) {
                                        Icon(
                                            Icons.Rounded.Close,
                                            contentDescription = tr(S.settings_ai_picker_clear_filter_cd),
                                            modifier = Modifier.size(18.dp)
                                        )
                                    }
                                }
                            },
                            singleLine = true,
                            shape = RoundedCornerShape(14.dp)
                        )
                        if (filteredModels.isEmpty()) {
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .padding(vertical = 18.dp),
                                contentAlignment = Alignment.Center
                            ) {
                                Text(
                                    text = if (needle.isEmpty()) tr(S.settings_ai_picker_empty)
                                    else tr(S.settings_ai_picker_no_match, modelFilterQuery),
                                    color = p.textMuted,
                                    fontSize = 12.5.sp
                                )
                            }
                        } else {
                            LazyColumn(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .heightIn(min = 120.dp, max = 380.dp),
                                verticalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                items(filteredModels, key = { it }) { modelId ->
                                    val selected = settings.aiAssistantModel == modelId
                                    CohavoraCard(
                                        modifier = Modifier.fillMaxWidth(),
                                        containerColor = if (selected) p.accentSoft else p.surfaceAlt,
                                        borderColor = if (selected) p.accent else p.border,
                                        cornerRadius = 14.dp,
                                        onClick = {
                                            onUpdateSettings { it.copy(aiAssistantModel = modelId) }
                                            activePicker = null
                                        },
                                        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
                                    ) {
                                        Row(
                                            modifier = Modifier.fillMaxWidth(),
                                            verticalAlignment = Alignment.CenterVertically,
                                            horizontalArrangement = Arrangement.SpaceBetween
                                        ) {
                                            Text(
                                                text = modelId,
                                                color = if (selected) p.accent else p.text,
                                                fontWeight = FontWeight.Bold,
                                                fontSize = 13.5.sp,
                                                fontFamily = FontFamily.Monospace,
                                                modifier = Modifier.weight(1f),
                                                maxLines = 2,
                                                overflow = TextOverflow.Ellipsis
                                            )
                                            if (selected) {
                                                Spacer(Modifier.width(8.dp))
                                                Icon(
                                                    imageVector = Icons.Rounded.Check,
                                                    contentDescription = tr(S.settings_selected_cd),
                                                    tint = p.accent,
                                                    modifier = Modifier.size(18.dp)
                                                )
                                            }
                                        }
                                    }
                                }
                            }
                        }
                        TextButton(
                            onClick = { activePicker = null },
                            modifier = Modifier.align(Alignment.End)
                        ) {
                            Text(tr(S.settings_close), color = p.textSub)
                        }
                    }
                }
            }
        }
    }
}

private fun scrollKeyForEntry(entryId: String): String = when (entryId) {
    "appearance_mode" -> "appearance_mode"
    "app_language" -> "app_language"
    "auto_mic", "auto_cam", "keep_screen_on" -> "general_join_prefs"
    "audio_route" -> "audio_route"
    "mic_test" -> "mic_test"
    "speaker_test" -> "speaker_test"
    "camera_preview", "camera_lens", "cam_mirror" -> "camera_card"
    "video_codec" -> "video_codec"
    "share_privacy_shield", "share_system_audio", "share_call_protection" -> "share_privacy_card"
    "share_floating_bar", "share_pre_sheet" -> "share_overlay_card"
    "e2ee_default", "e2ee_key", "e2ee_status" -> "e2ee_config_card"
    "ai_endpoint", "ai_api_key", "ai_model" -> "ai_connection_card"
    "ai_allow_actions", "ai_allow_directory" -> "ai_permissions_card"
    "copilot_captions", "copilot_translate", "copilot_minutes" -> "copilot_card"
    "app_update" -> "app_update"
    "kernel_diag" -> "kernel_diag"
    "export_diag" -> "export_diag"
    else -> entryId
}

private fun subPageScrollKeys(
    page: SettingsPage,
    avSubTab: AvSubTab,
    shareSecuritySubTab: ShareSecuritySubTab,
    aiSubTab: AiSubTab,
    aboutSubTab: AboutSubTab
): List<String> = when (page) {
    SettingsPage.Root -> emptyList()
    SettingsPage.General -> listOf("appearance_mode", "app_language", "general_join_prefs")
    SettingsPage.AudioVideo -> when (avSubTab) {
        AvSubTab.Audio -> listOf("audio_route", "mic_test", "speaker_test")
        AvSubTab.Video -> listOf("camera_card", "video_codec")
    }
    SettingsPage.ShareSecurity -> when (shareSecuritySubTab) {
        ShareSecuritySubTab.Share -> listOf("share_privacy_card", "share_overlay_card")
        ShareSecuritySubTab.E2ee -> listOf("e2ee_config_card")
    }
    SettingsPage.AiAssistant -> when (aiSubTab) {
        AiSubTab.Config -> listOf("ai_connection_card", "ai_permissions_card")
        AiSubTab.Copilot -> listOf("copilot_card")
    }
    SettingsPage.About -> when (aboutSubTab) {
        AboutSubTab.Update -> listOf("app_update")
        AboutSubTab.Diagnostics -> listOf("kernel_diag", "export_diag")
    }
}

private fun shortCodecSummary(pref: VideoCodecPreference): String = when (pref) {
    VideoCodecPreference.H264Hardware -> "H.264"
    VideoCodecPreference.HevcPowerSave -> "HEVC"
    VideoCodecPreference.Av1Fallback -> "AV1"
}

@Composable
private fun <T> SubTabCapsuleRow(
    tabs: List<T>,
    selected: T,
    labelOf: @Composable (T) -> String,
    onSelect: (T) -> Unit
) {
    val p = CohavoraThemeTokens.palette
    LazyRow(
        modifier = Modifier
            .fillMaxWidth()
            .background(p.surface.copy(alpha = 0.72f))
            .padding(horizontal = 16.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.spacedBy(8.dp)
    ) {
        items(tabs) { tab ->
            val active = tab == selected
            Surface(
                modifier = Modifier
                    .clip(RoundedCornerShape(999.dp))
                    .clickable { onSelect(tab) },
                shape = RoundedCornerShape(999.dp),
                color = if (active) p.accent else p.surface,
                border = BorderStroke(1.dp, if (active) p.accent else p.border)
            ) {
                Text(
                    text = labelOf(tab),
                    color = if (active) p.onAccent else p.textSub,
                    fontSize = 12.5.sp,
                    fontWeight = FontWeight.SemiBold,
                    modifier = Modifier.padding(horizontal = 14.dp, vertical = 7.dp)
                )
            }
        }
    }
}

@Composable
private fun SettingsDirectoryRow(
    icon: ImageVector,
    title: String,
    summary: String,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .fillMaxWidth()
            .clickable(onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 13.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Row(
            modifier = Modifier.weight(1f),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(11.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(30.dp)
                    .clip(RoundedCornerShape(9.dp))
                    .background(p.accentSoft),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = icon,
                    contentDescription = null,
                    tint = p.accent,
                    modifier = Modifier.size(17.dp)
                )
            }
            Text(
                text = title,
                color = p.text,
                fontWeight = FontWeight.SemiBold,
                fontSize = 14.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis
            )
        }
        Spacer(Modifier.width(8.dp))
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(4.dp)
        ) {
            Text(
                text = summary,
                color = p.textSub,
                fontSize = 12.sp,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.widthIn(max = 156.dp)
            )
            Icon(
                imageVector = Icons.Rounded.ChevronRight,
                contentDescription = null,
                tint = p.textMuted,
                modifier = Modifier.size(18.dp)
            )
        }
    }
}

@Composable
private fun HighlightCard(
    highlighted: Boolean,
    modifier: Modifier = Modifier,
    cornerRadius: Dp = 18.dp,
    contentPadding: PaddingValues = PaddingValues(14.dp),
    content: @Composable androidx.compose.foundation.layout.ColumnScope.() -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val borderColor by animateColorAsState(
        targetValue = if (highlighted) p.accent else p.border,
        animationSpec = tween(250),
        label = "highlightCardBorder"
    )
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft.copy(alpha = 0.35f) else p.surface,
        animationSpec = tween(250),
        label = "highlightCardBg"
    )
    CohavoraCard(
        modifier = modifier,
        containerColor = bgColor,
        borderColor = borderColor,
        cornerRadius = cornerRadius,
        contentPadding = contentPadding,
        content = content
    )
}

@Composable
private fun HighlightContainer(
    highlighted: Boolean,
    cornerRadius: Dp = 14.dp,
    content: @Composable () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val borderColor by animateColorAsState(
        targetValue = if (highlighted) p.accent else Color.Transparent,
        animationSpec = tween(250),
        label = "highlightContainerBorder"
    )
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft else Color.Transparent,
        animationSpec = tween(250),
        label = "highlightContainerBg"
    )
    val shape = RoundedCornerShape(cornerRadius)
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(bgColor, shape)
            .border(1.5.dp, borderColor, shape)
    ) {
        content()
    }
}

@Composable
private fun HighlightRow(
    highlighted: Boolean,
    cornerRadius: Dp = 0.dp,
    content: @Composable () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val bgColor by animateColorAsState(
        targetValue = if (highlighted) p.accentSoft else Color.Transparent,
        animationSpec = tween(250),
        label = "highlightRowBg"
    )
    val shape = RoundedCornerShape(cornerRadius)
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .background(bgColor, shape)
    ) {
        content()
    }
}

@Composable
private fun DropdownPillButton(text: String, onClick: () -> Unit) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(p.accentSoft)
            .clickable(onClick = onClick)
            .padding(start = 12.dp, end = 8.dp, top = 6.dp, bottom = 6.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(2.dp)
    ) {
        Text(text, color = p.accent, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
        Icon(Icons.Rounded.ExpandMore, contentDescription = null, tint = p.accent, modifier = Modifier.size(15.dp))
    }
}

@Composable
private fun PickerOptionCard(
    title: String,
    subtitle: String,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    CohavoraCard(
        modifier = modifier.fillMaxWidth(),
        containerColor = if (selected) p.accentSoft else p.surfaceAlt,
        borderColor = if (selected) p.accent else p.border,
        cornerRadius = 14.dp,
        onClick = onClick,
        contentPadding = PaddingValues(horizontal = 14.dp, vertical = 12.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Column(modifier = Modifier.weight(1f)) {
                Text(
                    text = title,
                    color = if (selected) p.accent else p.text,
                    fontWeight = FontWeight.Bold,
                    fontSize = 13.5.sp
                )
                Spacer(Modifier.height(2.dp))
                Text(
                    text = subtitle,
                    color = p.textSub,
                    fontSize = 11.5.sp
                )
            }
            if (selected) {
                Spacer(Modifier.width(10.dp))
                Icon(
                    imageVector = Icons.Rounded.Check,
                    contentDescription = tr(S.settings_selected_cd),
                    tint = p.accent,
                    modifier = Modifier.size(18.dp)
                )
            }
        }
    }
}

@Composable
private fun SectionLabel(text: String) {
    val p = CohavoraThemeTokens.palette
    Text(
        text = text,
        color = p.textMuted,
        fontSize = 11.5.sp,
        fontWeight = FontWeight.Bold,
        modifier = Modifier.padding(start = 4.dp, bottom = 6.dp)
    )
}

@Composable
private fun SmallPillButton(text: String, onClick: () -> Unit) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = Modifier
            .clip(RoundedCornerShape(999.dp))
            .background(p.accentSoft)
            .clickable(onClick = onClick)
            .padding(horizontal = 12.dp, vertical = 6.dp)
    ) {
        Text(text, color = p.accent, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
    }
}

@Composable
private fun AppearanceChoiceCard(
    mode: AppearanceMode,
    primaryDot: Color,
    bgDot: Color,
    selected: Boolean,
    onClick: () -> Unit,
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val shape = RoundedCornerShape(14.dp)
    Column(
        modifier = modifier
            .clip(shape)
            .background(if (selected) p.accentSoft else p.surfaceAlt)
            .border(1.5.dp, if (selected) p.accent else p.border, shape)
            .clickable(onClick = onClick)
            .padding(vertical = 10.dp, horizontal = 6.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(5.dp)
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(5.dp)) {
            Box(
                modifier = Modifier
                    .size(13.dp)
                    .clip(CircleShape)
                    .background(primaryDot)
                    .border(1.dp, Color.Gray.copy(alpha = 0.35f), CircleShape)
            )
            Box(
                modifier = Modifier
                    .size(13.dp)
                    .clip(CircleShape)
                    .background(bgDot)
                    .border(1.dp, Color.Gray.copy(alpha = 0.35f), CircleShape)
            )
        }
        Text(
            text = appearanceDisplayName(mode),
            color = if (selected) p.accent else p.text,
            fontSize = 11.5.sp,
            fontWeight = FontWeight.Bold,
            maxLines = 1
        )
    }
}

@Composable
private fun appearanceDisplayName(mode: AppearanceMode): String = when (mode) {
    AppearanceMode.Obsidian -> tr(S.settings_appearance_obsidian)
    AppearanceMode.Teal -> tr(S.settings_appearance_teal)
    AppearanceMode.BusinessLight -> tr(S.settings_appearance_business_light)
}

@Composable
private fun audioRouteLabel(route: AudioRoute): String = when (route) {
    AudioRoute.SystemDefault -> tr(S.settings_audio_route_system)
    AudioRoute.Speaker -> tr(S.settings_audio_route_speaker)
    AudioRoute.BluetoothSco -> tr(S.settings_audio_route_bluetooth)
    AudioRoute.Earpiece -> tr(S.settings_audio_route_earpiece)
}

private fun audioRouteText(route: AudioRoute): String = AppStrings.get(
    when (route) {
        AudioRoute.SystemDefault -> S.settings_audio_route_system
        AudioRoute.Speaker -> S.settings_audio_route_speaker
        AudioRoute.BluetoothSco -> S.settings_audio_route_bluetooth
        AudioRoute.Earpiece -> S.settings_audio_route_earpiece
    }
)

@Composable
private fun videoCodecLabel(pref: VideoCodecPreference): String = when (pref) {
    VideoCodecPreference.H264Hardware -> tr(S.settings_codec_h264)
    VideoCodecPreference.HevcPowerSave -> tr(S.settings_codec_hevc)
    VideoCodecPreference.Av1Fallback -> tr(S.settings_codec_av1)
}
