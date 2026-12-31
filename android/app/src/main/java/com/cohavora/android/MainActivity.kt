// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.Manifest
import android.annotation.SuppressLint
import android.app.Activity
import android.app.PendingIntent
import android.app.PictureInPictureParams
import android.app.RemoteAction
import android.content.ActivityNotFoundException
import android.content.BroadcastReceiver
import android.content.ClipData
import android.content.ClipboardManager
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.content.IntentFilter
import android.content.pm.PackageManager
import android.content.res.Configuration
import android.graphics.Color
import android.graphics.drawable.Icon as AndroidDrawableIcon
import android.os.Build
import android.os.Bundle
import android.os.SystemClock
import android.provider.OpenableColumns
import android.util.Rational
import android.view.ViewTreeObserver
import android.view.WindowManager
import android.webkit.MimeTypeMap
import android.widget.Toast
import androidx.core.content.FileProvider
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.kernel.AuthRequestPolicyNative
import com.cohavora.kernel.ChatAttachmentNative
import java.io.ByteArrayOutputStream
import java.io.File
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.activity.enableEdgeToEdge
import androidx.annotation.RequiresApi
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutLinearInEasing
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleOut
import androidx.compose.animation.slideInHorizontally
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutHorizontally
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.asPaddingValues
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Cameraswitch
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.State
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.saveable.Saver
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color as ComposeColor
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLifecycleOwner
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.repeatOnLifecycle
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import com.cohavora.core.designsystem.CohavoraNavigationRail
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraTheme
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.CustomThemeHost
import com.cohavora.core.designsystem.EffectBridge
import com.cohavora.core.designsystem.FloatingGlassNavBar
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.MainNavTab
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.paletteFor
import com.cohavora.core.designsystem.rememberIsExpandedLayout
import com.cohavora.core.designsystem.tr
import com.cohavora.core.kernel.KernelInfoProvider
import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import com.cohavora.core.media.AiImageAttachmentProcessor
import com.cohavora.core.media.AiModelCapabilitiesResolver
import com.cohavora.core.media.AiModelCatalogClient
import com.cohavora.core.media.AiStreamingTransport
import com.cohavora.core.media.AndroidDiagnosticsExporter
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.media.AssistantVoiceInputController
import com.cohavora.core.media.CrashEvidenceRecord
import com.cohavora.core.media.CrashEvidenceStore
import com.cohavora.core.media.DiagnosticEvent
import com.cohavora.core.media.DiagnosticEventRingBuffer
import com.cohavora.core.media.FaceReshapeConfigUi
import com.cohavora.core.media.FrameTraceSnapshotParser
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.media.NativeVideoSurfaceView
import com.cohavora.core.media.SettingsCameraPreviewView
import com.cohavora.core.media.SkinBeautyConfigUi
import com.cohavora.core.media.SurfaceVideoCodecEncoder
import com.cohavora.core.media.VideoEffectConfigUi
import com.cohavora.core.media.VoiceInputSupport
import com.cohavora.core.model.AiAgentProfile
import com.cohavora.core.model.AiSpeechSourceMode
import com.cohavora.core.model.AppSettingsState
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.CallSessionUi
import com.cohavora.core.model.CopilotConversationUiState
import com.cohavora.core.model.CopilotImageAttachment
import com.cohavora.core.model.CopilotProbeResultUi
import com.cohavora.core.model.FrameTraceModeUi
import com.cohavora.core.model.MeetingEndedNotice
import com.cohavora.core.model.MeetingLiveTickerUi
import com.cohavora.core.model.MeetingPipPolicy
import com.cohavora.core.model.MeetingRoomUiState
import com.cohavora.core.model.RoomSessionKey
import com.cohavora.core.model.ScreenShareSessionState
import com.cohavora.core.model.VideoFrameSize
import com.cohavora.core.model.VideoRendererMetrics
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.core.model.VoiceInputPhase
import com.cohavora.core.model.VoiceInputTarget
import com.cohavora.core.model.WorkspaceMode
import com.cohavora.feature.channel.ChannelWorkspaceScreen
import com.cohavora.feature.channel.ChannelWorkspaceUiState
import com.cohavora.feature.channel.GuildMainStageMode
import com.cohavora.kernel.GuildPolicyNative
import java.util.UUID
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicReference
import com.cohavora.core.storage.AppSettingsStore
import com.cohavora.feature.annotation.AnnotationScreen
import com.cohavora.feature.annotation.OverlayAnnotationContract
import com.cohavora.feature.annotation.OverlayAnnotationService
import com.cohavora.feature.auth.LoginScreen
import com.cohavora.feature.contacts.ContactsScreen
import com.cohavora.feature.home.HomeScreen
import com.cohavora.feature.meeting.MeetingScreen
import com.cohavora.feature.meeting.effects.VideoEffectsBottomSheet
import com.cohavora.feature.meeting.rememberMeetingVideoEffectsStrings
import com.cohavora.feature.settings.AiSubTab
import com.cohavora.feature.settings.SettingsNavRequest
import com.cohavora.feature.settings.SettingsPage
import com.cohavora.feature.settings.SettingsScreen
import com.cohavora.feature.whiteboard.WhiteboardScreen
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.ensureActive
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.distinctUntilChanged
import kotlinx.coroutines.flow.map
import kotlinx.coroutines.launch
import kotlinx.coroutines.suspendCancellableCoroutine
import kotlinx.coroutines.withContext
import kotlinx.coroutines.withTimeoutOrNull
import kotlin.coroutines.resume

private object Routes {
    const val Login = "login"
    const val Home = "home"
    const val Contacts = "contacts"
    const val Meeting = "meeting"
    const val Whiteboard = "whiteboard"
    const val Annotation = "annotation"
    const val Settings = "settings"
}

private const val LOG_TAG = "CohavoraMain"

private enum class SettingsReturnTarget {
    LobbyAssistant,
    MeetingAssistant,
}

private fun isMainTabRoute(route: String?): Boolean =
    route == Routes.Home || route == Routes.Contacts || route == Routes.Settings

internal fun ChannelWorkspaceUiState.visibleVoiceStageSession(expanded: Boolean): RoomSessionKey? {
    if (!isVoiceConnected || (!expanded && !compactShowStagePane)) return null
    val guild = activeGuild?.takeIf { it.guildId == connectedGuildId } ?: return null
    val stage = activeGuildStage(guild) as? GuildMainStageMode.VoiceStage ?: return null
    return voiceSessionKey?.takeIf { stage.channelId == connectedVoiceChannelId }
}

internal data class MeetingVideoRoute(val meetingVisible: Boolean, val channelStage: RoomSessionKey?)

internal fun meetingVideoRoute(
    route: String, inPip: Boolean, room: RoomSessionKey?, channelStage: RoomSessionKey?,
) = MeetingVideoRoute(
    meetingVisible = inPip || route == Routes.Meeting,
    channelStage = channelStage?.takeIf { route == Routes.Home && it === room },
)

private fun isSecondaryPushRoute(route: String?): Boolean =
    route == Routes.Meeting || route == Routes.Whiteboard || route == Routes.Annotation

@Composable
private fun <T> Flow<T>.collectWithLifecycle(initial: T): State<T> {
    val lifecycleOwner = LocalLifecycleOwner.current
    return produceState(initialValue = initial, key1 = this, key2 = lifecycleOwner.lifecycle) {
        lifecycleOwner.lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
            this@collectWithLifecycle.collect { value = it }
        }
    }
}

@Composable
private fun <T> StateFlow<T>.collectWithLifecycle(): State<T> =
    collectWithLifecycle(initial = this.value)

private data class NavRootSessionSlice(
    val isAuthenticated: Boolean,
    val isGuestSession: Boolean,
    val userId: String,
    val incomingCall: CallSessionUi?,
    val outgoingCall: CallSessionUi?,
    val meetingEndedNotice: MeetingEndedNotice?,
    val showBiometricEnrollDialog: Boolean = false,
    val pendingContactRequestCount: Int = 0
) {
    companion object {
        fun from(state: AppSessionUiState) = NavRootSessionSlice(
            isAuthenticated = state.isAuthenticated,
            isGuestSession = state.currentUser?.effectiveIsGuest == true,
            userId = state.currentUser?.userId.orEmpty(),
            incomingCall = state.incomingCall,
            outgoingCall = state.outgoingCall,
            meetingEndedNotice = state.meetingEndedNotice,
            showBiometricEnrollDialog = state.showBiometricEnrollDialog,
            pendingContactRequestCount = state.contactRequests.count { !it.accepted }
        )
    }
}

private data class NavRootRoomSlice(
    val sessionKey: RoomSessionKey?,
    val isRealMeetingActive: Boolean,
    val operationalReady: Boolean,
    val micEnabled: Boolean,
    val activeScreenShareSize: VideoFrameSize?
) {
    val hasActiveMeeting: Boolean
        get() = isRealMeetingActive

    companion object {
        fun from(state: MeetingRoomUiState) = NavRootRoomSlice(
            sessionKey = state.sessionKey,
            isRealMeetingActive = state.isRealMeetingActive,
            operationalReady = state.operationalReady,
            micEnabled = state.micEnabled,
            activeScreenShareSize = state.activeScreenShareSize
        )
    }
}

private data class NavRootShareSlice(
    val active: Boolean,
    val starting: Boolean
) {
    companion object {
        fun from(state: ScreenShareSessionState) = NavRootShareSlice(
            active = state.active,
            starting = state.starting
        )
    }
}

/** The data URI participates in PendingIntent identity, unlike extras. It contains no meeting ID. */
internal class PipActionSession(val key: RoomSessionKey) {
    private val instance = UUID.randomUUID()
    val requestCode = instance.hashCode()
    val data = "$SCHEME:$instance"

    fun resolve(actionData: String?, room: MeetingRoomUiState): RoomSessionKey? =
        key.takeIf { actionData == data && room.sessionKey === key && room.hasActiveMeeting }

    companion object {
        const val SCHEME = "cohavora-pip"
    }
}

/** OpenDocument has no request ID. Keep the slot reserved until its result is consumed. */
internal class ChatAttachmentPicker private constructor(private var awaitingResult: Boolean) {
    constructor() : this(false)

    companion object {
        // A recreated Activity drains the outstanding result. Neither the URI nor
        // the original room/recipient can be restored into a new UI instance.
        val saver = Saver<ChatAttachmentPicker, Boolean>(
            save = { it.awaitingResult },
            restore = { ChatAttachmentPicker(it) },
        )
    }

    class Request(val session: RoomSessionKey, val recipient: String) {
        fun current(room: MeetingRoomUiState, latest: RoomSessionKey?): Boolean =
            session === latest && session === room.sessionKey && room.hasActiveMeeting
    }

    private var pending: Request? = null

    fun begin(session: RoomSessionKey?, recipient: String, room: MeetingRoomUiState, latest: RoomSessionKey?): Request? {
        if (awaitingResult || session == null) return null
        val request = Request(session, recipient)
        if (!request.current(room, latest)) return null
        pending = request
        awaitingResult = true
        return request
    }

    fun retireStale(room: MeetingRoomUiState, latest: RoomSessionKey?) {
        if (pending?.current(room, latest) == false) pending = null
    }

    fun launchFailed(request: Request): Boolean {
        if (pending !== request) return false
        take()
        return true
    }

    fun take(): Request? {
        awaitingResult = false
        return pending.also { pending = null }
    }
}

class MainActivity : ComponentActivity() {
    private val inPipModeState = mutableStateOf(false)
    private var pipActionSession: PipActionSession? = null
    private var callMediaSession: android.media.session.MediaSession? = null
    @Volatile private var mediaSessionHasIncomingCall: Boolean = false
    @Volatile private var mediaSessionHasOutgoingCall: Boolean = false
    private var mediaSessionKey: RoomSessionKey? = null
    private val openMeetingTriggerState = mutableStateOf(0)
    private val systemLocaleState = mutableStateOf(AppLocale.currentSystemLocale())
    private val pipEligibleState = AtomicBoolean(false)
    private val pipMicEnabledState = AtomicBoolean(false)
    private val pipShareSizeState = AtomicReference<VideoFrameSize?>(null)
    private val pipSourceRectState = AtomicReference<android.graphics.Rect?>(null)
    private var meetingEngineRef: MeetingRoomEngine? = null
    private var sessionControllerRef: AppSessionController? = null
    private var orientationController: MeetingOrientationController? = null
    private var automationWsHost: AutomationWsHost? = null
    private var lockscreenCallWakeActive = false

    private val pipActionReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            val action = intent?.action ?: return
            if (action != ACTION_PIP_TOGGLE_MIC && action != ACTION_PIP_LEAVE) {
                return
            }
            if (!InternalIntentAuth.verifyAndConsume(intent)) {
                intent.action = null
                return
            }
            intent.action = null
            val room = meetingEngineRef?.uiState?.value ?: return
            val key = pipActionSession?.resolve(intent.dataString, room) ?: return
            when (action) {
                ACTION_PIP_TOGGLE_MIC -> sessionControllerRef?.toggleSystemMicrophone(key)
                ACTION_PIP_LEAVE -> sessionControllerRef?.leaveFromMediaSession(key)
            }
        }
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
            Api31SplashHelper.installExitAnimation(this)
        }
        super.onCreate(savedInstanceState)
        val app = application as CohavoraApplication
        val settingsStore = app.settingsStore
        val splashHoldDeadlineMs = SystemClock.uptimeMillis() + 350L
        val decorView = window.decorView
        decorView.viewTreeObserver.addOnPreDrawListener(
            object : ViewTreeObserver.OnPreDrawListener {
                override fun onPreDraw(): Boolean {
                    return if (app.isStartupReady || SystemClock.uptimeMillis() >= splashHoldDeadlineMs) {
                        decorView.viewTreeObserver.removeOnPreDrawListener(this)
                        true
                    } else {
                        decorView.postInvalidateOnAnimation()
                        false
                    }
                }
            }
        )

        val orientationCtrl = MeetingOrientationController(this)
        orientationController = orientationCtrl
        inPipModeState.value = Build.VERSION.SDK_INT >= Build.VERSION_CODES.N && isInPictureInPictureMode
        if (intent?.hasExtra(AutomationWsHost.EXTRA_PORT) == true) {
            if (AutomationWsHost.isOptInBuild()) {
                bindEngineAndSessionRefs(app)
            }
            maybeStartAutomationWs(intent, allowRestart = true)
        }
        handleIncomingActivityIntent(intent, app)

        val filter = IntentFilter().apply {
            addAction(ACTION_PIP_TOGGLE_MIC)
            addAction(ACTION_PIP_LEAVE)
            addDataScheme(PipActionSession.SCHEME)
        }
        androidx.core.content.ContextCompat.registerReceiver(
            this,
            pipActionReceiver,
            filter,
            androidx.core.content.ContextCompat.RECEIVER_NOT_EXPORTED
        )

        setContent {
            val settings by settingsStore.state.collectAsState()
            val startupReady by app.startupReady.collectAsState()
            LaunchedEffect(settings.visualEffectMode) {
                if (settings.visualEffectMode == VisualEffectMode.Custom) {
                    val seq = CustomThemeHost.currentRequestSeq()
                    val status = withContext(Dispatchers.IO) {
                        CustomThemeHost.restoreIfSavedDetailed(this@MainActivity)
                    }
                    if (status == com.cohavora.core.designsystem.CustomThemeRestoreStatus.EmptyOrInvalid &&
                        seq == CustomThemeHost.currentRequestSeq() &&
                        settingsStore.state.value.visualEffectMode == VisualEffectMode.Custom
                    ) {
                        settingsStore.setVisualEffectMode(VisualEffectMode.Simple)
                    }
                }
            }
            LaunchedEffect(settings.backgroundIdlePowerSave) {
                EffectBridge.setMobileIdlePowerSave(settings.backgroundIdlePowerSave)
            }
            val systemDark = isSystemInDarkTheme()
            val effectiveAppearance = CustomThemeHost.resolveEffectiveAppearance(
                settings.appearanceMode,
                settings.visualEffectMode,
                systemDark
            )
            val palette = paletteFor(effectiveAppearance, systemDark)
            val systemLocale = systemLocaleState.value
            val effectiveLanguage = AppLocale.resolveEffectiveLanguage(settings.appLanguage, systemLocale)
            val effectiveLocale = AppLocale.localeFor(settings.appLanguage, systemLocale)
            AppLocale.setSelectedLanguage(settings.appLanguage)
            val hostConfig = LocalConfiguration.current
            val localizedConfig = remember(effectiveLocale, hostConfig) {
                Configuration(hostConfig).apply {
                    setLocale(effectiveLocale)
                    if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.N) {
                        setLocales(android.os.LocaleList(effectiveLocale))
                    }
                    setLayoutDirection(effectiveLocale)
                }
            }
            val localizedContext = remember(effectiveLocale, hostConfig) {
                AppLocale.localizedContext(this@MainActivity, effectiveLocale)
            }

            LaunchedEffect(palette.isDark) {
                val style = if (palette.isDark) {
                    SystemBarStyle.dark(Color.TRANSPARENT)
                } else {
                    SystemBarStyle.light(Color.TRANSPARENT, Color.TRANSPARENT)
                }
                enableEdgeToEdge(statusBarStyle = style, navigationBarStyle = style)
                if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                    window.isStatusBarContrastEnforced = false
                }
            }

            CompositionLocalProvider(
                LocalContext provides localizedContext,
                LocalConfiguration provides localizedConfig,
                LocalAppLanguage provides effectiveLanguage
            ) {
                CohavoraTheme(
                    appearanceMode = effectiveAppearance,
                    visualEffectMode = settings.visualEffectMode,
                    panelOpacityDelta = settings.panelOpacityDelta
                ) {
                    if (startupReady) {
                        val (meetingEngine, sessionController) = remember(app) {
                            bindEngineAndSessionRefs(app)
                        }
                        CohavoraNavRoot(
                            settingsStore = settingsStore,
                            meetingEngine = meetingEngine,
                            sessionController = sessionController,
                            orientationController = orientationCtrl,
                            isInPipMode = inPipModeState.value,
                            openMeetingTrigger = openMeetingTriggerState.value,
                            onSyncPipPolicy = ::syncPipParams,
                            onEnterPip = { enterMeetingPip() },
                            onSyncLockscreenCallWake = { active -> setLockscreenCallWake(active) },
                            onSyncCallMediaSession = ::syncCallMediaSession,
                            onSelectLanguage = { lang ->
                                settingsStore.setAppLanguage(lang)
                                AppLocale.setSelectedLanguage(lang)
                                AppLocale.syncPlatformPerAppLocale(this@MainActivity, lang)
                                app.markSyncedPlatformLanguage(lang)
                            }
                        )
                    } else {
                        Box(
                            modifier = Modifier
                                .fillMaxSize()
                                .background(CohavoraThemeTokens.palette.bg)
                        )
                    }
                }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        val app = application as CohavoraApplication
        if (intent.hasExtra(AutomationWsHost.EXTRA_PORT)) {
            if (AutomationWsHost.isOptInBuild()) {
                bindEngineAndSessionRefs(app)
            }
            maybeStartAutomationWs(intent, allowRestart = false)
        }
        handleIncomingActivityIntent(intent, app)
    }

    private fun bindEngineAndSessionRefs(
        app: CohavoraApplication
    ): Pair<MeetingRoomEngine, AppSessionController> {
        val engine = meetingEngineRef ?: app.meetingEngine.also { eng ->
            meetingEngineRef = eng
            eng.setRemoteControlWindowFocused(hasWindowFocus())
            val inPip = inPipModeState.value
            if (isActivityStarted) {
                eng.onAppForegroundChanged(inForeground = !inPip, inPipMode = inPip)
            }
        }
        val controller = sessionControllerRef ?: app.sessionController.also { ctrl ->
            sessionControllerRef = ctrl
        }
        return engine to controller
    }

    private fun handleIncomingActivityIntent(intent: Intent?, app: CohavoraApplication) {
        when (intent?.action) {
            ScreenShareForegroundService.ACTION_OPEN_MEETING -> {
                val authorized = InternalIntentAuth.verifyAndConsume(intent)
                intent.action = null
                if (!authorized) return
                openMeetingTriggerState.value += 1
            }
            CallNotificationController.ACTION_OPEN_INCOMING_CALL -> {
                val authorized = InternalIntentAuth.verifyAndConsume(intent)
                intent.action = null
                if (!authorized) return
                setLockscreenCallWake(true)
                app.dismissIncomingCallNotification()
            }
            CallNotificationController.ACTION_CALL_ACCEPT -> {
                val authorized = InternalIntentAuth.verifyAndConsume(intent)
                intent.action = null
                if (!authorized) return
                setLockscreenCallWake(true)
                app.dismissIncomingCallNotification()
                val (_, controller) = bindEngineAndSessionRefs(app)
                controller.acceptIncomingCall()
            }
        }
    }

    private fun setLockscreenCallWake(active: Boolean) {
        if (lockscreenCallWakeActive == active) return
        lockscreenCallWakeActive = active
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O_MR1) {
            Api27LockscreenHelper.setShowAndTurnScreenOn(this, active)
        } else {
            @Suppress("DEPRECATION")
            val flags = WindowManager.LayoutParams.FLAG_SHOW_WHEN_LOCKED or
                WindowManager.LayoutParams.FLAG_TURN_SCREEN_ON
            if (active) {
                window.addFlags(flags)
            } else {
                window.clearFlags(flags)
            }
        }
    }

    private fun maybeStartAutomationWs(intent: Intent?, allowRestart: Boolean = true) {
        if (intent == null) {
            return
        }
        val hasPort = intent.hasExtra(AutomationWsHost.EXTRA_PORT)
        val port = if (hasPort) {
            intent.getIntExtra(AutomationWsHost.EXTRA_PORT, -1).takeIf { it in 0..65535 }
                ?: intent.getStringExtra(AutomationWsHost.EXTRA_PORT)?.toIntOrNull()
                ?: -1
        } else {
            -1
        }
        val secret = intent.getStringExtra(AutomationWsHost.EXTRA_SECRET).orEmpty()
        val readyFile = intent.getStringExtra(AutomationWsHost.EXTRA_READY_FILE)
        val hasSpoofableReferrerExtra =
            intent.hasExtra(Intent.EXTRA_REFERRER) || intent.hasExtra(Intent.EXTRA_REFERRER_NAME)
        intent.removeExtra(AutomationWsHost.EXTRA_PORT)
        intent.removeExtra(AutomationWsHost.EXTRA_SECRET)
        intent.removeExtra(AutomationWsHost.EXTRA_READY_FILE)
        if (!AutomationWsHost.isOptInBuild() || !hasPort || port !in 0..65535 || secret.isEmpty()) {
            return
        }
        if (!allowRestart && automationWsHost != null) {
            return
        }
        val sdkInt = Build.VERSION.SDK_INT
        val launchedUid = if (sdkInt >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) launchedFromUid else null
        val launchedPkg = if (sdkInt >= Build.VERSION_CODES.UPSIDE_DOWN_CAKE) launchedFromPackage else null
        val referrerHost = runCatching { referrer?.host }.getOrNull()
        val trustedCaller = AutomationWsHost.isTrustedAutomationCaller(
            sdkInt = sdkInt,
            myUid = android.os.Process.myUid(),
            myPackageName = packageName,
            launchedFromUid = launchedUid,
            launchedFromPackage = launchedPkg,
            callingPackage = callingPackage,
            referrerHost = referrerHost,
            hasSpoofableReferrerExtra = hasSpoofableReferrerExtra
        )
        if (!trustedCaller) {
            android.util.Log.w(
                LOG_TAG,
                "automation_ws_untrusted_caller sdk=$sdkInt launchedUid=$launchedUid launchedPkg=$launchedPkg callingPkg=$callingPackage referrer=$referrerHost spoofable=$hasSpoofableReferrerExtra"
            )
            return
        }
        automationWsHost?.stop()
        val host = AutomationWsHost(this, application as CohavoraApplication)
        if (host.start(port, secret, readyFile)) {
            automationWsHost = host
        }
    }

    private var isActivityStarted: Boolean = false

    override fun onWindowFocusChanged(hasFocus: Boolean) {
        super.onWindowFocusChanged(hasFocus)
        meetingEngineRef?.setRemoteControlWindowFocused(hasFocus)
    }

    override fun onStart() {
        super.onStart()
        isActivityStarted = true
        (application as CohavoraApplication).onActivityStarted(System.identityHashCode(this))
        val inPip = Build.VERSION.SDK_INT >= Build.VERSION_CODES.N && isInPictureInPictureMode
        inPipModeState.value = inPip
        meetingEngineRef?.onAppForegroundChanged(inForeground = !inPip, inPipMode = inPip)
    }

    override fun onStop() {
        super.onStop()
        sessionControllerRef?.takeIf { it.activeWorkspaceMode == WorkspaceMode.CHANNEL }
            ?.channelWorkspaceController?.setPttPressed(false)
        isActivityStarted = false
        (application as CohavoraApplication).onActivityStopped(System.identityHashCode(this))
        val inPip = Build.VERSION.SDK_INT >= Build.VERSION_CODES.N && isInPictureInPictureMode
        inPipModeState.value = inPip
        // Stopped Activity has no visible foreground or PiP surface even if isInPictureInPictureMode stays true.
        meetingEngineRef?.onAppForegroundChanged(inForeground = false, inPipMode = false)
    }

    override fun onUserLeaveHint() {
        super.onUserLeaveHint()
        if (Build.VERSION.SDK_INT in Build.VERSION_CODES.O..Build.VERSION_CODES.R && pipEligibleState.get()) {
            enterMeetingPip()
        }
    }

    private fun syncExternalPlatformLocale() {
        (application as CohavoraApplication).syncExternalPlatformLocale()
        systemLocaleState.value = AppLocale.currentSystemLocale()
    }

    override fun onResume() {
        super.onResume()
        syncExternalPlatformLocale()
    }

    override fun onConfigurationChanged(newConfig: Configuration) {
        super.onConfigurationChanged(newConfig)
        syncExternalPlatformLocale()
        orientationController?.onConfigurationChanged(
            isLandscape = newConfig.orientation == Configuration.ORIENTATION_LANDSCAPE,
            inPipMode = inPipModeState.value
        )
    }

    @RequiresApi(Build.VERSION_CODES.O)
    override fun onPictureInPictureModeChanged(
        isInPictureInPictureMode: Boolean,
        newConfig: Configuration
    ) {
        super.onPictureInPictureModeChanged(isInPictureInPictureMode, newConfig)
        inPipModeState.value = isInPictureInPictureMode
        if (isInPictureInPictureMode) {
            orientationController?.resetToAuto()
        }
        orientationController?.onConfigurationChanged(
            isLandscape = newConfig.orientation == Configuration.ORIENTATION_LANDSCAPE,
            inPipMode = isInPictureInPictureMode
        )
        meetingEngineRef?.onAppForegroundChanged(
            inForeground = isActivityStarted && !isInPictureInPictureMode,
            inPipMode = isActivityStarted && isInPictureInPictureMode
        )
    }

    override fun onDestroy() {
        releaseCallMediaSession()
        automationWsHost?.stop()
        automationWsHost = null
        orientationController?.release()
        orientationController = null
        runCatchingLogged(LOG_TAG, "unregister_pip_receiver") { unregisterReceiver(pipActionReceiver) }
        super.onDestroy()
    }

    private fun syncCallMediaSession(hasIncoming: Boolean, hasOutgoing: Boolean, key: RoomSessionKey?) {
        if (mediaSessionKey !== key) releaseCallMediaSession()
        mediaSessionKey = key
        mediaSessionHasIncomingCall = hasIncoming
        mediaSessionHasOutgoingCall = hasOutgoing
        if (!hasIncoming && !hasOutgoing && key == null) {
            releaseCallMediaSession()
            return
        }
        val session = callMediaSession ?: runCatchingLogged(LOG_TAG, "create_call_media_session") {
            android.media.session.MediaSession(this, "CohavoraCallSession").apply {
                setCallback(object : android.media.session.MediaSession.Callback() {
                    override fun onMediaButtonEvent(mediaButtonIntent: Intent): Boolean {
                        if (this@apply !== callMediaSession) return false
                        val keyEvent: android.view.KeyEvent? = if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
                            mediaButtonIntent.getParcelableExtra(Intent.EXTRA_KEY_EVENT, android.view.KeyEvent::class.java)
                        } else {
                            @Suppress("DEPRECATION")
                            mediaButtonIntent.getParcelableExtra(Intent.EXTRA_KEY_EVENT)
                        }
                        if (keyEvent == null || keyEvent.action != android.view.KeyEvent.ACTION_DOWN || keyEvent.repeatCount > 0) {
                            return super.onMediaButtonEvent(mediaButtonIntent)
                        }
                        return when (keyEvent.keyCode) {
                            android.view.KeyEvent.KEYCODE_HEADSETHOOK,
                            android.view.KeyEvent.KEYCODE_MEDIA_PLAY_PAUSE,
                            android.view.KeyEvent.KEYCODE_MEDIA_PLAY,
                            android.view.KeyEvent.KEYCODE_CALL -> {
                                when {
                                    mediaSessionHasIncomingCall -> {
                                        sessionControllerRef?.acceptIncomingCall()
                                        true
                                    }
                                    key != null -> {
                                        sessionControllerRef?.toggleSystemMicrophone(key)
                                        true
                                    }
                                    else -> super.onMediaButtonEvent(mediaButtonIntent)
                                }
                            }
                            android.view.KeyEvent.KEYCODE_ENDCALL,
                            android.view.KeyEvent.KEYCODE_MEDIA_STOP -> {
                                when {
                                    mediaSessionHasIncomingCall -> {
                                        sessionControllerRef?.rejectIncomingCall()
                                        true
                                    }
                                    mediaSessionHasOutgoingCall -> {
                                        sessionControllerRef?.cancelOutgoingCall()
                                        true
                                    }
                                    key != null -> {
                                        sessionControllerRef?.leaveFromMediaSession(key)
                                        true
                                    }
                                    else -> super.onMediaButtonEvent(mediaButtonIntent)
                                }
                            }
                            else -> super.onMediaButtonEvent(mediaButtonIntent)
                        }
                    }
                })
                setPlaybackState(
                    android.media.session.PlaybackState.Builder()
                        .setActions(
                            android.media.session.PlaybackState.ACTION_PLAY_PAUSE or
                                android.media.session.PlaybackState.ACTION_PLAY or
                                android.media.session.PlaybackState.ACTION_STOP
                        )
                        .setState(android.media.session.PlaybackState.STATE_PLAYING, 0L, 1f)
                        .build()
                )
            }
        }.getOrNull()?.also { callMediaSession = it } ?: return
        runCatchingLogged(LOG_TAG, "activate_call_media_session") {
            if (!session.isActive) {
                session.isActive = true
            }
        }
    }

    private fun releaseCallMediaSession() {
        val session = callMediaSession ?: return
        callMediaSession = null
        runCatchingLogged(LOG_TAG, "release_call_media_session") {
            session.isActive = false
            session.setCallback(null)
            session.release()
        }
    }

    private fun canUseSystemPip(): Boolean =
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
            packageManager.hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE)

    private fun syncPipParams(
        key: RoomSessionKey?,
        eligible: Boolean,
        micEnabled: Boolean,
        shareSize: VideoFrameSize?,
        sourceRect: android.graphics.Rect? = null
    ) {
        if (key !== pipActionSession?.key) pipActionSession = key?.let(::PipActionSession)
        pipEligibleState.set(eligible && key != null)
        pipMicEnabledState.set(micEnabled)
        pipShareSizeState.set(shareSize)
        if (sourceRect != null && !sourceRect.isEmpty) {
            pipSourceRectState.set(android.graphics.Rect(sourceRect))
        }
        if (!canUseSystemPip()) return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            runCatchingLogged(LOG_TAG, "set_pip_params") {
                setPictureInPictureParams(
                    Api26PipHelper.buildParams(
                        context = this,
                        session = pipActionSession,
                        micEnabled = micEnabled,
                        autoEnter = pipEligibleState.get(),
                        shareSize = shareSize,
                        sourceRect = pipSourceRectState.get()
                    )
                )
            }
        }
    }

    private fun enterMeetingPip(): Boolean {
        if (!canUseSystemPip()) return false
        val session = pipActionSession ?: return false
        val engine = meetingEngineRef ?: return false
        if (session.key !== engine.latestSessionKey || session.key !== engine.uiState.value.sessionKey) return false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            return runCatchingLogged(LOG_TAG, "enter_pip_mode") {
                enterPictureInPictureMode(
                    Api26PipHelper.buildParams(
                        context = this,
                        session = session,
                        micEnabled = pipMicEnabledState.get(),
                        autoEnter = pipEligibleState.get(),
                        shareSize = pipShareSizeState.get(),
                        sourceRect = pipSourceRectState.get()
                    )
                )
            }.getOrDefault(false)
        }
        return false
    }

    @RequiresApi(Build.VERSION_CODES.O)
    private object Api26PipHelper {
        private fun buildActions(
            context: Context,
            session: PipActionSession,
            micEnabled: Boolean,
        ): List<RemoteAction> {
            fun actionIntent(action: String) = PendingIntent.getBroadcast(
                context,
                session.requestCode,
                InternalIntentAuth.attach(
                    Intent(action).setPackage(context.packageName).setData(android.net.Uri.parse(session.data))
                ),
                PendingIntent.FLAG_IMMUTABLE
            )
            val micTitle = AppStrings.get(if (micEnabled) S.app_pip_mute else S.app_pip_unmute)
            val micIcon = AndroidDrawableIcon.createWithResource(
                context,
                if (micEnabled) android.R.drawable.ic_btn_speak_now else android.R.drawable.ic_lock_silent_mode
            )
            val leaveIcon = AndroidDrawableIcon.createWithResource(
                context,
                android.R.drawable.ic_menu_close_clear_cancel
            )
            return listOf(
                RemoteAction(micIcon, micTitle, micTitle, actionIntent(ACTION_PIP_TOGGLE_MIC)),
                RemoteAction(
                    leaveIcon,
                    AppStrings.get(S.app_pip_leave),
                    AppStrings.get(S.app_pip_leave_desc),
                    actionIntent(ACTION_PIP_LEAVE)
                )
            )
        }

        fun buildParams(
            context: Context,
            session: PipActionSession?,
            micEnabled: Boolean,
            autoEnter: Boolean,
            shareSize: VideoFrameSize?,
            sourceRect: android.graphics.Rect? = null
        ): PictureInPictureParams {
            val (wRatio, hRatio) = MeetingPipPolicy.aspectRatioForPip(
                sourceWidth = shareSize?.width ?: 0,
                sourceHeight = shareSize?.height ?: 0,
                fallbackLandscape = true
            )
            val builder = PictureInPictureParams.Builder()
                .setAspectRatio(Rational(wRatio, hRatio))
                .setActions(if (session == null) emptyList() else buildActions(context, session, micEnabled))
            if (sourceRect != null && !sourceRect.isEmpty) {
                builder.setSourceRectHint(sourceRect)
            }
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                builder.setAutoEnterEnabled(autoEnter)
                builder.setSeamlessResizeEnabled(true)
            }
            return builder.build()
        }
    }

    @RequiresApi(Build.VERSION_CODES.O_MR1)
    private object Api27LockscreenHelper {
        fun setShowAndTurnScreenOn(activity: Activity, active: Boolean) {
            activity.setShowWhenLocked(active)
            activity.setTurnScreenOn(active)
        }
    }

    @RequiresApi(Build.VERSION_CODES.S)
    private object Api31SplashHelper {
        fun installExitAnimation(activity: Activity) {
            activity.splashScreen.setOnExitAnimationListener { splashScreenView ->
                splashScreenView.animate()
                    .alpha(0f)
                    .scaleX(1.05f)
                    .scaleY(1.05f)
                    .setDuration(140L)
                    .withEndAction { splashScreenView.remove() }
                    .start()
            }
        }
    }

    private companion object {
        const val ACTION_PIP_TOGGLE_MIC = "com.cohavora.android.action.PIP_TOGGLE_MIC"
        const val ACTION_PIP_LEAVE = "com.cohavora.android.action.PIP_LEAVE"
    }
}

private val startupPermissionSaver = Saver<StartupPermissionRouter, LongArray>(
    save = { it.save() },
    restore = { StartupPermissionRouter.restore(it) },
)

@Composable
private fun rememberStartupPermissionDialogPending(meetingEngine: MeetingRoomEngine): Boolean {
    val context = LocalContext.current
    val lifecycle = LocalLifecycleOwner.current.lifecycle
    val router = rememberSaveable(saver = startupPermissionSaver) { StartupPermissionRouter() }
    val slot by router.slot.collectAsState()
    val registration = slot.registration
    fun granted(permission: String) = context.checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED

    val launcher = key(registration) {
        rememberLauncherForActivityResult(ActivityResultContracts.RequestMultiplePermissions()) { results ->
            router.finish(registration, results, ::granted, meetingEngine::resolveStartupPermissions)
        }
    }
    LaunchedEffect(meetingEngine, lifecycle, registration, context) {
        lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) {
            // A result rotates the registration and restarts collection, even if the flow
            // last changed while another room's system dialog was still open.
            val pending = meetingEngine.pendingStartupPermissions
            pending.collect {
                router.offer(
                    registration, pending.value, ::granted,
                    launch = { launcher.launch(it) },
                    resolve = meetingEngine::resolveStartupPermissions,
                )
            }
        }
    }
    return slot.owner != 0L
}

@Composable
private fun CohavoraNavRoot(
    settingsStore: AppSettingsStore,
    meetingEngine: MeetingRoomEngine,
    sessionController: AppSessionController,
    orientationController: MeetingOrientationController,
    isInPipMode: Boolean,
    openMeetingTrigger: Int,
    onSyncPipPolicy: (
        key: RoomSessionKey?,
        eligible: Boolean,
        micEnabled: Boolean,
        shareSize: VideoFrameSize?,
        sourceRect: android.graphics.Rect?
    ) -> Unit,
    onEnterPip: () -> Unit,
    onSyncLockscreenCallWake: (active: Boolean) -> Unit = {},
    onSyncCallMediaSession: (hasIncoming: Boolean, hasOutgoing: Boolean, key: RoomSessionKey?) -> Unit = { _, _, _ -> },
    onSelectLanguage: (AppLanguage) -> Unit = {}
) {
    val context = LocalContext.current
    val app = context.applicationContext as CohavoraApplication
    val navController = rememberNavController()
    val settings by settingsStore.state.collectWithLifecycle()
    val appInForeground by app.appInForeground.collectWithLifecycle()
    val rootSessionFlow = remember(sessionController) {
        sessionController.uiState.map(NavRootSessionSlice::from).distinctUntilChanged()
    }
    val rootSession by rootSessionFlow.collectWithLifecycle(
        initial = NavRootSessionSlice.from(sessionController.uiState.value)
    )
    val rootRoomFlow = remember(meetingEngine) {
        meetingEngine.uiState.map(NavRootRoomSlice::from).distinctUntilChanged()
    }
    val rootRoom by rootRoomFlow.collectWithLifecycle(
        initial = NavRootRoomSlice.from(meetingEngine.uiState.value)
    )
    val rootShareFlow = remember(meetingEngine) {
        meetingEngine.screenShareState.map(NavRootShareSlice::from).distinctUntilChanged()
    }
    val rootShare by rootShareFlow.collectWithLifecycle(
        initial = NavRootShareSlice.from(meetingEngine.screenShareState.value)
    )
    val overlayRunning by AnnotationSyncBus.overlayRunning.collectWithLifecycle()
    val backStack by navController.currentBackStackEntryAsState()
    val currentRoute = backStack?.destination?.route ?: Routes.Login
    var settingsNavRequest by remember { mutableStateOf<SettingsNavRequest?>(null) }
    var settingsInSubPage by remember { mutableStateOf(false) }
    var settingsReturnTarget by remember { mutableStateOf<SettingsReturnTarget?>(null) }
    var reopenLobbyAssistantNonce by remember { mutableLongStateOf(0L) }
    var reopenMeetingAssistantNonce by remember { mutableLongStateOf(0L) }
    var previousRouteForSettingsReturn by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(currentRoute) {
        if (previousRouteForSettingsReturn == Routes.Settings && currentRoute != Routes.Settings) {
            settingsReturnTarget = null
        }
        previousRouteForSettingsReturn = currentRoute
    }
    var projectionDialogPending by remember { mutableStateOf(false) }
    var requestedNotificationPermission by rememberSaveable { mutableStateOf(false) }
    val notificationPermissionLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { }
    LaunchedEffect(rootSession.isAuthenticated, currentRoute) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU &&
            rootSession.isAuthenticated &&
            currentRoute != Routes.Login &&
            !requestedNotificationPermission &&
            context.checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS) != PackageManager.PERMISSION_GRANTED
        ) {
            requestedNotificationPermission = true
            notificationPermissionLauncher.launch(Manifest.permission.POST_NOTIFICATIONS)
        }
    }
    val startupPermissionDialogPending = rememberStartupPermissionDialogPending(meetingEngine)
    var sawActiveShare by remember { mutableStateOf(false) }
    val overlayPermissionGranted = remember(appInForeground, currentRoute) {
        OverlayAnnotationContract.canDrawOverlays(context)
    }
    val dndPermissionGranted = remember(appInForeground, currentRoute) {
        ScreenShareDndController.isPolicyAccessGranted(context)
    }
    val requestDndPermission: () -> Unit = {
        runCatching {
            context.startActivity(ScreenShareDndController.createPolicyAccessIntent())
        }.onFailure {
            Toast.makeText(context, AppStrings.get(S.app_share_dnd_settings_failed), Toast.LENGTH_SHORT).show()
        }
    }
    val statusBarResPx = remember(context) {
        val resId = context.resources.getIdentifier("status_bar_height", "dimen", "android")
        if (resId > 0) runCatchingLogged(LOG_TAG, "read_status_bar_height") { context.resources.getDimensionPixelSize(resId) }.getOrDefault(0) else 0
    }
    val statusBarInsetPx = WindowInsets.statusBars.getTop(LocalDensity.current)
    val effectiveStatusBarHeightPx = if (statusBarInsetPx > 0) statusBarInsetPx else statusBarResPx
    LaunchedEffect(settings.shareStatusBarMask, effectiveStatusBarHeightPx) {
        meetingEngine.updateShareStatusBarMask(settings.shareStatusBarMask, effectiveStatusBarHeightPx)
    }
    val canSystemPip = remember(context) {
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
            context.packageManager.hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE)
    }
    val effectiveLanguage = LocalAppLanguage.current
    LaunchedEffect(effectiveLanguage) {
        meetingEngine.refreshLocaleLabels()
    }
    val pipEligible = MeetingPipPolicy.shouldAutoEnterPip(
        isOnMeetingRoute = currentRoute == Routes.Meeting,
        hasActiveMeeting = rootRoom.hasActiveMeeting,
        isAlreadyInPip = isInPipMode,
        systemDialogPending = projectionDialogPending || startupPermissionDialogPending,
        isLocalScreenSharing = rootShare.active
    )
    var pipStageRect by remember { mutableStateOf<android.graphics.Rect?>(null) }
    LaunchedEffect(
        pipEligible,
        rootRoom.sessionKey,
        rootRoom.hasActiveMeeting,
        rootRoom.micEnabled,
        rootRoom.activeScreenShareSize,
        pipStageRect,
        effectiveLanguage,
        settings.appLanguage
    ) {
        onSyncPipPolicy(
            rootRoom.sessionKey.takeIf { rootRoom.hasActiveMeeting },
            pipEligible, rootRoom.micEnabled, rootRoom.activeScreenShareSize, pipStageRect
        )
    }
    LaunchedEffect(rootSession.incomingCall != null, rootRoom.hasActiveMeeting) {
        if (rootSession.incomingCall != null) {
            onSyncLockscreenCallWake(true)
        } else if (!rootRoom.hasActiveMeeting) {
            onSyncLockscreenCallWake(false)
        }
    }
    LaunchedEffect(rootSession.incomingCall != null, rootSession.outgoingCall != null, rootRoom.hasActiveMeeting, rootRoom.sessionKey) {
        onSyncCallMediaSession(
            rootSession.incomingCall != null,
            rootSession.outgoingCall != null,
            rootRoom.sessionKey.takeIf { rootRoom.hasActiveMeeting }
        )
    }
    LaunchedEffect(currentRoute, isInPipMode) {
        if (currentRoute != Routes.Settings) {
            settingsInSubPage = false
        }
        val isLand = context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
        orientationController.setActive(
            active = currentRoute == Routes.Meeting || currentRoute == Routes.Whiteboard,
            currentlyLandscape = isLand,
            inPipMode = isInPipMode
        )
    }
    val appVersionName = remember(context) {
        runCatchingLogged(LOG_TAG, "read_package_version") {
            context.packageManager.getPackageInfo(context.packageName, 0).versionName
        }.getOrNull().orEmpty().ifBlank { "1.0.0" }
    }
    val exportScope = rememberCoroutineScope()
    val updater = remember(context, meetingEngine, exportScope) {
        AndroidUpdateController(context.applicationContext, exportScope) {
            !meetingEngine.uiState.value.hasActiveMeeting
        }
    }
    DisposableEffect(updater) { onDispose { updater.cancel() } }
    val voiceInputController = remember(context, meetingEngine) {
        AssistantVoiceInputController(context, meetingEngine)
    }
    DisposableEffect(voiceInputController) {
        onDispose { voiceInputController.release() }
    }
    val voiceInputState by voiceInputController.state.collectWithLifecycle()
    val aiAssistantApiKeyRoot by sessionController.aiAssistantApiKey.collectWithLifecycle()
    val aiVoiceApiKeyRoot by sessionController.aiVoiceApiKey.collectWithLifecycle()
    val pendingWirelessShareNonce by sessionController.pendingWirelessShareNonce.collectWithLifecycle()
    var autoLaunchShareProjectionNonce by remember { mutableStateOf(0L) }
    var pendingVoiceLaunch by remember { mutableStateOf<Pair<String, () -> Unit>?>(null) }
    val voicePermLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestPermission()
    ) { granted ->
        val pending = pendingVoiceLaunch
        pendingVoiceLaunch = null
        if (pending != null) {
            if (granted) {
                pending.second()
            } else {
                voiceInputController.reportPermissionDenied(pending.first)
            }
        }
    }
    var pendingAssistantImages by remember { mutableStateOf<List<CopilotImageAttachment>>(emptyList()) }
    var aiProbeResult by remember { mutableStateOf(CopilotProbeResultUi()) }
    val activeProbeCanceller = remember { AtomicReference<(() -> Unit)?>(null) }
    var aiVoiceProbeResult by remember { mutableStateOf(CopilotProbeResultUi()) }
    val activeVoiceProbeCanceller = remember { AtomicReference<(() -> Unit)?>(null) }
    DisposableEffect(Unit) {
        onDispose {
            activeProbeCanceller.getAndSet(null)?.invoke()
            activeVoiceProbeCanceller.getAndSet(null)?.invoke()
        }
    }
    val activeAiProfileRoot = settings.activeAiProfile()
    LaunchedEffect(
        rootSession.userId,
        settings.activeAiProfileId,
        activeAiProfileRoot.protocol,
        activeAiProfileRoot.endpoint,
        activeAiProfileRoot.model,
        activeAiProfileRoot.reasoningEffort,
        activeAiProfileRoot.customHeaders,
        activeAiProfileRoot.connectTimeoutMs,
        activeAiProfileRoot.idleTimeoutMs,
        aiAssistantApiKeyRoot,
    ) {
        activeProbeCanceller.getAndSet(null)?.invoke()
        aiProbeResult = CopilotProbeResultUi()
    }
    val activeSpeechRuntimeRoot = settings.resolveSpeechProfileForRuntime()
    LaunchedEffect(
        rootSession.userId,
        settings.aiSpeechSourceMode,
        settings.activeAiSpeechProfileId,
        settings.activeAiProfileId,
        activeSpeechRuntimeRoot.endpoint,
        activeSpeechRuntimeRoot.model,
        activeSpeechRuntimeRoot.language,
        activeSpeechRuntimeRoot.prompt,
        activeSpeechRuntimeRoot.customHeaders,
        activeSpeechRuntimeRoot.connectTimeoutMs,
        activeSpeechRuntimeRoot.idleTimeoutMs,
        aiAssistantApiKeyRoot,
        aiVoiceApiKeyRoot,
    ) {
        activeVoiceProbeCanceller.getAndSet(null)?.invoke()
        aiVoiceProbeResult = CopilotProbeResultUi()
    }
    LaunchedEffect(rootSession.userId) {
        pendingAssistantImages = emptyList()
    }
    LaunchedEffect(appInForeground, rootSession.isAuthenticated, rootSession.userId) {
        if (!appInForeground || !rootSession.isAuthenticated || rootSession.userId.isBlank()) {
            pendingVoiceLaunch = null
            voiceInputController.cancel()
        }
        if (!rootSession.isAuthenticated || rootSession.userId.isBlank()) {
            pendingAssistantImages = emptyList()
        }
    }
    val pickAssistantImagesLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.PickMultipleVisualMedia(AiImageAttachmentProcessor.MAX_IMAGES_PER_MESSAGE)
    ) { uris ->
        if (uris.isEmpty()) return@rememberLauncherForActivityResult
        exportScope.launch {
            val remaining = AiImageAttachmentProcessor.MAX_IMAGES_PER_MESSAGE - pendingAssistantImages.size
            if (remaining <= 0) {
                Toast.makeText(
                    context,
                    AppStrings.get(S.app_copilot_image_limit_reached, AiImageAttachmentProcessor.MAX_IMAGES_PER_MESSAGE),
                    Toast.LENGTH_SHORT
                ).show()
                return@launch
            }
            val chosen = uris.take(remaining)
            val loaded = mutableListOf<CopilotImageAttachment>()
            var firstError: String? = null
            withContext(Dispatchers.IO) {
                for (uri in chosen) {
                    AiImageAttachmentProcessor.loadFromUri(context, uri)
                        .onSuccess { loaded.add(it) }
                        .onFailure { err -> if (firstError == null) firstError = err.message }
                }
            }
            if (loaded.isNotEmpty()) {
                pendingAssistantImages = (pendingAssistantImages + loaded)
                    .take(AiImageAttachmentProcessor.MAX_IMAGES_PER_MESSAGE)
            }
            if (uris.size > remaining) {
                Toast.makeText(
                    context,
                    AppStrings.get(S.app_copilot_image_limit_reached, AiImageAttachmentProcessor.MAX_IMAGES_PER_MESSAGE),
                    Toast.LENGTH_SHORT
                ).show()
            } else if (loaded.isEmpty() && !firstError.isNullOrBlank()) {
                Toast.makeText(context, firstError, Toast.LENGTH_SHORT).show()
            }
        }
    }
    val onPickAssistantImages: () -> Unit = {
        if (pendingAssistantImages.size >= AiImageAttachmentProcessor.MAX_IMAGES_PER_MESSAGE) {
            Toast.makeText(
                context,
                AppStrings.get(S.app_copilot_image_limit_reached, AiImageAttachmentProcessor.MAX_IMAGES_PER_MESSAGE),
                Toast.LENGTH_SHORT
            ).show()
        } else {
            runCatching {
                pickAssistantImagesLauncher.launch(
                    PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly)
                )
            }.onFailure {
                Toast.makeText(context, AppStrings.get(S.app_export_picker_failed), Toast.LENGTH_SHORT).show()
            }
        }
    }
    val probeAiWithDraftCallback: (String?) -> Unit = { draftKeyOverride ->
        activeProbeCanceller.getAndSet(null)?.invoke()
        val curSettings = settingsStore.state.value
        val curProfile = curSettings.activeAiProfile()
        val curKey = draftKeyOverride?.trim()?.takeIf { it.isNotEmpty() }
            ?: sessionController.aiAssistantApiKey.value
        val expectedUserId = sessionController.uiState.value.currentUser?.userId
        val expectedProfileId = curProfile.id
        val expectedProtocol = curProfile.protocol
        val expectedEndpoint = curProfile.endpoint
        val expectedModel = curProfile.model
        aiProbeResult = CopilotProbeResultUi(probing = true)
        val cancelFn = AiStreamingTransport.probeConnection(curProfile, curKey) { res ->
            exportScope.launch {
                val curUserId = sessionController.uiState.value.currentUser?.userId
                val latestProfile = settingsStore.state.value.activeAiProfile()
                if (curUserId == expectedUserId &&
                    latestProfile.id == expectedProfileId &&
                    latestProfile.protocol == expectedProtocol &&
                    latestProfile.endpoint == expectedEndpoint &&
                    latestProfile.model == expectedModel
                ) {
                    aiProbeResult = res
                }
            }
        }
        activeProbeCanceller.set(cancelFn)
    }
    val probeAiConnectionCallback: () -> Unit = {
        probeAiWithDraftCallback(null)
    }
    val probeAiVoiceWithDraftCallback: (String?) -> Unit = { draftKeyOverride ->
        activeVoiceProbeCanceller.getAndSet(null)?.invoke()
        val curSettings = settingsStore.state.value
        val curSpeech = curSettings.resolveSpeechProfileForRuntime()
        val usingCustom = curSettings.aiSpeechSourceMode == AiSpeechSourceMode.CustomProfile
        val effectiveEp = curSpeech.endpoint.trim()
        val effectiveKey = if (usingCustom) {
            draftKeyOverride?.trim()?.takeIf { it.isNotEmpty() }
                ?: sessionController.aiVoiceApiKey.value.trim().ifEmpty {
                    if (AiModelCapabilitiesResolver.isSameSpeechOrigin(effectiveEp, curSettings.activeAiProfile().endpoint)) {
                        sessionController.aiAssistantApiKey.value.trim()
                    } else {
                        ""
                    }
                }
        } else {
            draftKeyOverride?.trim()?.takeIf { it.isNotEmpty() }
                ?: sessionController.aiAssistantApiKey.value.trim()
        }
        val customModel = curSpeech.model.trim()
        val langTag = effectiveLanguage.bcp47Tag
        val expectedUserId = sessionController.uiState.value.currentUser?.userId
        val expectedMode = curSettings.aiSpeechSourceMode
        val expectedEp = effectiveEp
        val expectedModel = curSpeech.model
        aiVoiceProbeResult = CopilotProbeResultUi(probing = true)
        val cancelFn = VoiceInputSupport.probeTranscriptionEndpoint(
            endpoint = effectiveEp,
            apiKey = effectiveKey,
            model = customModel,
            languageTag = langTag,
            usedCustomEndpoint = usingCustom && effectiveEp.isNotEmpty(),
            prompt = curSpeech.prompt,
            customHeaders = curSpeech.customHeaders,
            connectTimeoutMs = curSpeech.connectTimeoutMs,
            idleTimeoutMs = curSpeech.idleTimeoutMs,
        ) { res ->
            exportScope.launch {
                val curUserId = sessionController.uiState.value.currentUser?.userId
                val nowSettings = settingsStore.state.value
                val nowSpeech = nowSettings.resolveSpeechProfileForRuntime()
                if (curUserId == expectedUserId &&
                    nowSettings.aiSpeechSourceMode == expectedMode &&
                    nowSpeech.endpoint.trim() == expectedEp &&
                    nowSpeech.model == expectedModel
                ) {
                    aiVoiceProbeResult = res
                }
            }
        }
        activeVoiceProbeCanceller.set(cancelFn)
    }
    val probeAiVoiceConnectionCallback: () -> Unit = {
        probeAiVoiceWithDraftCallback(null)
    }
    val toggleAssistantVoiceInput: (
        target: String,
        endpointOverride: String?,
        keyOverride: String?,
        inMeeting: Boolean,
        meetingMicActive: Boolean,
        e2eeEnabled: Boolean,
    ) -> Unit = { target, endpointOverride, keyOverride, inMeeting, meetingMicActive, e2eeEnabled ->
        val currentVoice = voiceInputController.state.value
        if (currentVoice.target == target && currentVoice.phase == VoiceInputPhase.Listening) {
            voiceInputController.stop()
        } else if (currentVoice.phase != VoiceInputPhase.Transcribing) {
            val langTag = effectiveLanguage.bcp47Tag
            val curSettings = settingsStore.state.value
            val curProfile = curSettings.activeAiProfile()
            val curSpeech = curSettings.resolveSpeechProfileForRuntime()
            val usingCustomSpeech = curSettings.aiSpeechSourceMode == AiSpeechSourceMode.CustomProfile
            val curKey = keyOverride ?: sessionController.aiAssistantApiKey.value
            val curEndpoint = endpointOverride?.takeIf { it.isNotBlank() } ?: curSpeech.endpoint.ifBlank { curProfile.endpoint }
            val customEp = if (usingCustomSpeech) curSpeech.endpoint else ""
            val doStart = {
                voiceInputController.start(
                    target = target,
                    mode = curSettings.aiVoiceInputMode,
                    endpoint = curEndpoint,
                    customSpeechEndpoint = customEp,
                    apiKey = curKey,
                    customSpeechModel = curSpeech.model,
                    inMeeting = inMeeting,
                    meetingMicActive = meetingMicActive,
                    e2eeEnabled = e2eeEnabled,
                    languageTag = langTag,
                    vadAutoSegment = curSettings.aiVadAutoSegment,
                    customSpeechApiKey = if (usingCustomSpeech) sessionController.aiVoiceApiKey.value else "",
                    vadThresholdDb = curSettings.aiVadThresholdDb,
                    vadSilenceCommitMs = curSettings.aiVadSilenceCommitMs,
                    language = curSpeech.language,
                    prompt = curSpeech.prompt,
                    customHeaders = curSpeech.customHeaders,
                    connectTimeoutMs = curSpeech.connectTimeoutMs,
                    idleTimeoutMs = curSpeech.idleTimeoutMs,
                )
            }
            if (context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) {
                doStart()
            } else {
                pendingVoiceLaunch = target to doStart
                runCatching {
                    voicePermLauncher.launch(Manifest.permission.RECORD_AUDIO)
                }.onFailure {
                    pendingVoiceLaunch = null
                    voiceInputController.reportPermissionDenied(target)
                }
            }
        }
    }
    var pendingDiagnostics by remember { mutableStateOf<PendingDiagnosticsSnapshot?>(null) }
    var launchingDiagnosticsPicker by remember { mutableStateOf(false) }
    val captureDiagnosticsSnapshot: suspend () -> PendingDiagnosticsSnapshot = {
        val savedSettings = settings
        val savedRoom = meetingEngine.uiState.value
        val savedLiveTicker = meetingEngine.liveTicker.value
        val savedRendererMetrics = meetingEngine.rendererMetrics.value
        val savedShare = meetingEngine.screenShareState.value
        val savedCachedFrameTrace = meetingEngine.frameTraceSnapshot.value
        val savedEvents = DiagnosticEventRingBuffer.snapshot(80)
        val savedCrashEvidence = CrashEvidenceStore.snapshot()
        val generatedAtMs = System.currentTimeMillis()
        val liveFrameTraceJson = if (savedRoom.hasActiveMeeting && savedRoom.frameTraceActive) {
            withTimeoutOrNull(500L) {
                suspendCancellableCoroutine<String?> { cont ->
                    meetingEngine.getFrameTraceSnapshotJson { raw ->
                        if (cont.isActive) cont.resume(raw)
                    }
                }
            } ?: savedCachedFrameTrace?.takeIf { it.hasData }?.let {
                FrameTraceSnapshotParser.toSanitizedJson(it).toString()
            }
        } else if (savedRoom.hasActiveMeeting && savedCachedFrameTrace != null && savedCachedFrameTrace.hasData) {
            FrameTraceSnapshotParser.toSanitizedJson(savedCachedFrameTrace).toString()
        } else {
            null
        }
        PendingDiagnosticsSnapshot(
            settings = savedSettings,
            room = savedRoom,
            liveTicker = savedLiveTicker,
            rendererMetrics = savedRendererMetrics,
            share = savedShare,
            events = savedEvents,
            crashEvidence = savedCrashEvidence,
            generatedAtMs = generatedAtMs,
            frameTraceJson = liveFrameTraceJson
        )
    }
    val saveDiagnostics = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
        val preCaptured = pendingDiagnostics
        pendingDiagnostics = null
        if (uri != null) {
            exportScope.launch {
                val snap = preCaptured ?: captureDiagnosticsSnapshot()
                val saved = withContext(Dispatchers.IO) {
                    runCatchingLogged(LOG_TAG, "export_diagnostics_uri") {
                        val kernel = KernelInfoProvider.probe()
                        val enc = SurfaceVideoCodecEncoder.probeHardwareAvcName()
                        val report = AndroidDiagnosticsExporter.buildRedactedJsonReport(
                            appVersion = appVersionName,
                            abiInfo = kernel.abiTag,
                            kernelLoaded = kernel.loaded,
                            e2eeAvailable = kernel.e2eeAvailable,
                            encoderPreference = "${kernel.encoderPreference} ($enc)",
                            settings = snap.settings,
                            roomState = snap.room,
                            shareState = snap.share,
                            events = snap.events,
                            generatedAtMs = snap.generatedAtMs,
                            crashEvidence = snap.crashEvidence,
                            liveTicker = snap.liveTicker,
                            rendererMetrics = snap.rendererMetrics,
                            frameTraceSnapshotJson = snap.frameTraceJson
                        )
                        val stream = checkNotNull(context.contentResolver.openOutputStream(uri))
                        stream.bufferedWriter(Charsets.UTF_8).use { it.write(report.text) }
                        runCatchingLogged(LOG_TAG, "export_diagnostics_cache") { AndroidDiagnosticsExporter.exportToCache(context, report) }
                    }.isSuccess
                }
                if (saved) DiagnosticEventRingBuffer.record("Diag", "INFO", "exported redacted report")
                val message = AppStrings.get(if (saved) S.app_diag_saved else S.app_diag_save_failed)
                Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
            }
        }
    }
    val exportDiagnosticsCallback: () -> String? = {
        if (launchingDiagnosticsPicker) {
            AppStrings.get(S.app_diag_picker_opened)
        } else {
            launchingDiagnosticsPicker = true
            exportScope.launch {
                try {
                    pendingDiagnostics = captureDiagnosticsSnapshot()
                    saveDiagnostics.launch("cohavora-diagnostics.json")
                } catch (ce: CancellationException) {
                    pendingDiagnostics = null
                    throw ce
                } catch (t: Throwable) {
                    pendingDiagnostics = null
                    CohavoraLog.w(LOG_TAG, "launch_diagnostics_picker", t)
                    Toast.makeText(context, AppStrings.get(S.app_export_picker_failed), Toast.LENGTH_SHORT).show()
                } finally {
                    launchingDiagnosticsPicker = false
                }
            }
            AppStrings.get(S.app_diag_picker_opened)
        }
    }
    var pendingExport by remember { mutableStateOf<Pair<File, String>?>(null) }
    val exportDocumentLauncher = rememberLauncherForActivityResult(ActivityResultContracts.StartActivityForResult()) { res ->
        val item = pendingExport
        pendingExport = null
        val uri = if (res.resultCode == Activity.RESULT_OK) res.data?.data else null
        if (uri == null || item == null) return@rememberLauncherForActivityResult
        val (src, successLabel) = item
        exportScope.launch {
            val saved = withContext(Dispatchers.IO) {
                runCatchingLogged(LOG_TAG, "export_document_copy") {
                    if (!src.exists()) error("missing file")
                    val out = checkNotNull(context.contentResolver.openOutputStream(uri))
                    src.inputStream().use { input -> out.use { output -> input.copyTo(output) } }
                }.isSuccess
            }
            val msg = if (saved) {
                AppStrings.get(S.app_export_success_with_name, successLabel, src.name)
            } else {
                AppStrings.get(S.app_export_failed_with_name, src.name)
            }
            Toast.makeText(context, msg, Toast.LENGTH_SHORT).show()
        }
    }
    val launchFileExport: (File, String, String) -> String = { file, mimeType, successLabel ->
        if (!file.exists()) {
            AppStrings.get(S.app_export_file_missing)
        } else {
            runCatchingLogged(LOG_TAG, "launch_create_document_export") {
                pendingExport = file to successLabel
                val createIntent = Intent(Intent.ACTION_CREATE_DOCUMENT).apply {
                    addCategory(Intent.CATEGORY_OPENABLE)
                    type = mimeType
                    putExtra(Intent.EXTRA_TITLE, file.name)
                }
                exportDocumentLauncher.launch(createIntent)
                AppStrings.get(S.app_export_choose_location, file.name)
            }.getOrElse {
                pendingExport = null
                runCatchingLogged(LOG_TAG, "launch_share_sheet_export") {
                    val uri = FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", file)
                    val shareIntent = Intent(Intent.ACTION_SEND).apply {
                        type = mimeType
                        putExtra(Intent.EXTRA_STREAM, uri)
                        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                    }
                    context.startActivity(Intent.createChooser(shareIntent, file.name))
                    AppStrings.get(S.app_export_share_sheet_opened, file.name)
                }.getOrDefault(AppStrings.get(S.app_export_picker_failed))
            }
        }
    }
    val exportAssistantMarkdownCallback: () -> Unit = {
        val md = meetingEngine.exportCurrentAssistantSessionMarkdown()
        if (md.isBlank()) {
            Toast.makeText(context, AppStrings.get(S.app_copilot_export_empty), Toast.LENGTH_SHORT).show()
        } else {
            exportScope.launch {
                val file = withContext(Dispatchers.IO) {
                    runCatchingLogged(LOG_TAG, "write_assistant_markdown_export") {
                        val dir = File(context.cacheDir, "exports").apply { mkdirs() }
                        val target = File(dir, "cohavora-ai-session-${System.currentTimeMillis()}.md")
                        target.writeText(md, Charsets.UTF_8)
                        target
                    }.getOrNull()
                }
                if (file == null) {
                    Toast.makeText(context, AppStrings.get(S.app_copilot_export_failed), Toast.LENGTH_SHORT).show()
                } else {
                    val tip = launchFileExport(file, "text/markdown", AppStrings.get(S.app_copilot_export_label))
                    Toast.makeText(context, tip, Toast.LENGTH_SHORT).show()
                }
            }
        }
    }
    var pendingSaveAttachment by remember { mutableStateOf<ChatMessageUi?>(null) }
    val saveAttachmentLauncher = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("*/*")) { uri ->
        val item = pendingSaveAttachment
        pendingSaveAttachment = null
        if (uri == null || item == null || item.localFilePath.isBlank()) return@rememberLauncherForActivityResult
        exportScope.launch {
            val saved = withContext(Dispatchers.IO) {
                runCatchingLogged(LOG_TAG, "save_chat_attachment") {
                    val src = File(item.localFilePath)
                    if (!src.exists()) error("missing file")
                    val out = checkNotNull(context.contentResolver.openOutputStream(uri))
                    src.inputStream().use { input -> out.use { output -> input.copyTo(output) } }
                }.isSuccess
            }
            val msg = if (saved) {
                AppStrings.get(S.app_attachment_saved, item.fileName)
            } else {
                AppStrings.get(S.app_attachment_save_failed)
            }
            Toast.makeText(context, msg, Toast.LENGTH_SHORT).show()
        }
    }
    val attachmentReadScope = key(meetingEngine, rootRoom.sessionKey) { rememberCoroutineScope() }
    fun readChatAttachment(request: ChatAttachmentPicker.Request, uri: android.net.Uri) {
        if (!request.current(meetingEngine.uiState.value, meetingEngine.latestSessionKey)) return
        attachmentReadScope.launch {
            val loaded = withContext(Dispatchers.IO) {
                runCatchingLogged(LOG_TAG, "pick_chat_attachment") {
                    var displayName = "attachment.bin"
                    context.contentResolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
                        if (c.moveToFirst()) {
                            val idx = c.getColumnIndex(OpenableColumns.DISPLAY_NAME)
                            if (idx >= 0) {
                                val rawName = c.getString(idx).orEmpty().trim()
                                if (rawName.isNotEmpty()) displayName = rawName
                            }
                        }
                    }
                    val mime = context.contentResolver.getType(uri).orEmpty().lowercase()
                    val isImage = mime.startsWith("image/") ||
                        displayName.substringAfterLast('.', "").lowercase() in setOf("png", "jpg", "jpeg", "webp", "gif", "bmp")
                    val maxBytes = ChatAttachmentNative.MAX_FILE_BYTES.toInt()
                    val stream = checkNotNull(context.contentResolver.openInputStream(uri))
                    val buffer = ByteArrayOutputStream()
                    val chunk = ByteArray(16 * 1024)
                    var total = 0
                    stream.use { input ->
                        while (true) {
                            coroutineContext.ensureActive()
                            val n = input.read(chunk)
                            if (n <= 0) break
                            total += n
                            if (total > maxBytes) error("too_large")
                            buffer.write(chunk, 0, n)
                        }
                    }
                    val data = buffer.toByteArray()
                    if (data.isEmpty()) error("empty")
                    Triple(if (isImage) "image" else "file", displayName, data)
                }
            }
            if (!request.current(meetingEngine.uiState.value, meetingEngine.latestSessionKey)) return@launch
            loaded.onSuccess { (mediaType, name, bytes) ->
                meetingEngine.sendChatAttachmentForSession(request.session, mediaType, name, bytes, request.recipient)
            }.onFailure { err ->
                val text = AppStrings.get(
                    when (err.message) {
                        "too_large" -> S.app_attachment_too_large
                        "empty" -> S.app_attachment_empty
                        else -> S.app_attachment_read_failed
                    }
                )
                Toast.makeText(context, text, Toast.LENGTH_SHORT).show()
            }
        }
    }
    // Keep both contract and registration stable across room changes. Only the
    // target expires; the next room must wait for the old result or cancellation.
    val picker = rememberSaveable(saver = ChatAttachmentPicker.saver) { ChatAttachmentPicker() }
    val attachmentContract = remember { ActivityResultContracts.OpenDocument() }
    val pickAttachmentLauncher = rememberLauncherForActivityResult(attachmentContract) { uri ->
        val request = picker.take()
        if (uri != null && request != null) readChatAttachment(request, uri)
    }
    LaunchedEffect(meetingEngine, rootRoom.sessionKey, rootRoom.hasActiveMeeting) {
        picker.retireStale(meetingEngine.uiState.value, meetingEngine.latestSessionKey)
    }
    fun pickChatAttachment(session: RoomSessionKey?, recipient: String) {
        val request = picker.begin(session, recipient, meetingEngine.uiState.value, meetingEngine.latestSessionKey)
            ?: return
        runCatching { pickAttachmentLauncher.launch(arrayOf("*/*")) }.onFailure {
            if (picker.launchFailed(request)) {
                Toast.makeText(context, AppStrings.get(S.app_attachment_picker_failed), Toast.LENGTH_SHORT).show()
            }
        }
    }
    val blockedDirectOpenExts = remember {
        setOf(
            "apk", "aab", "dex", "jar", "sh", "bash", "so", "bin", "run", "hap",
            "exe", "msi", "msp", "bat", "cmd", "com", "scr", "ps1", "vbs",
            "js", "jse", "hta", "reg", "lnk", "url", "dll", "py", "rb", "pl",
            "dmg", "pkg", "iso", "img", "svg"
        )
    }
    val openAttachmentCallback: (ChatMessageUi) -> Unit = { item ->
        if (item.localFilePath.isBlank()) {
            Toast.makeText(context, AppStrings.get(S.app_attachment_not_ready), Toast.LENGTH_SHORT).show()
        } else {
            runCatching {
                val file = File(item.localFilePath)
                if (!file.exists()) {
                    Toast.makeText(context, AppStrings.get(S.app_attachment_cache_cleared), Toast.LENGTH_SHORT).show()
                } else {
                    fun normalizedExt(rawName: String): String {
                        val base = rawName.substringAfterLast('/').substringAfterLast('\\')
                            .substringBefore(':').trimEnd('.', ' ', '\t')
                        val dot = base.lastIndexOf('.')
                        return if (dot >= 0 && dot + 1 < base.length) base.substring(dot + 1).lowercase() else ""
                    }
                    val ext = normalizedExt(item.fileName)
                    val diskExt = normalizedExt(file.name)
                    if (ext in blockedDirectOpenExts || diskExt in blockedDirectOpenExts) {
                        Toast.makeText(context, AppStrings.get(S.app_attachment_open_failed), Toast.LENGTH_LONG).show()
                    } else {
                        val uri = FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", file)
                        val mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext)
                            ?: if (item.kind == com.cohavora.core.model.ChatMessageKind.Image) "image/*" else "*/*"
                        val intent = Intent(Intent.ACTION_VIEW).apply {
                            setDataAndType(uri, mime)
                            addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                        }
                        context.startActivity(intent)
                    }
                }
            }.onFailure { ex ->
                val tip = AppStrings.get(
                    if (ex is ActivityNotFoundException) S.app_attachment_no_viewer else S.app_attachment_open_failed
                )
                Toast.makeText(context, tip, Toast.LENGTH_SHORT).show()
            }
        }
    }
    val copyDiagnosticSummaryCallback: () -> String? = {
        runCatching {
            val kernel = KernelInfoProvider.probe()
            val currentRoom = meetingEngine.uiState.value
            val currentTicker = meetingEngine.liveTicker.value
            val currentRendererMetrics = meetingEngine.rendererMetrics.value
            val summary = AndroidDiagnosticsExporter.buildShareableSummary(
                appVersion = appVersionName,
                abiInfo = kernel.abiTag,
                kernelLoaded = kernel.loaded,
                roomState = currentRoom,
                qos = currentTicker.qosMetrics,
                rendererMetrics = currentRendererMetrics
            )
            val cb = context.getSystemService(ClipboardManager::class.java)
            cb?.setPrimaryClip(ClipData.newPlainText("Cohavora Diagnostics", summary))
            AppStrings.get(S.app_diag_summary_copied)
        }.getOrElse { ex ->
            AppStrings.get(S.app_diag_summary_copy_failed, ex.message ?: ex.javaClass.simpleName)
        }
    }

    LaunchedEffect(rootRoom.isRealMeetingActive, overlayRunning) {
        if (!rootRoom.isRealMeetingActive && overlayRunning) {
            OverlayAnnotationService.stop(context)
        }
    }

    LaunchedEffect(Unit) {
        meetingEngine.updateCodecPreference(settingsStore.state.value.codecPreference)
    }

    LaunchedEffect(settings.copilotAutoMinutes) {
        meetingEngine.updateCopilotAutoMinutes(settings.copilotAutoMinutes)
    }

    LaunchedEffect(settings.aiTranslationIncludeLocalMic) {
        meetingEngine.setTranslationIncludeLocalMic(settings.aiTranslationIncludeLocalMic)
    }

    LaunchedEffect(pendingWirelessShareNonce, rootRoom.hasActiveMeeting, rootRoom.operationalReady) {
        if (pendingWirelessShareNonce != 0L && rootRoom.hasActiveMeeting && rootRoom.operationalReady) {
            sessionController.consumePendingWirelessShare()
            val n = System.nanoTime()
            autoLaunchShareProjectionNonce = if (n == 0L) 1L else n
            if (navController.currentDestination?.route != Routes.Meeting &&
                !navController.popBackStack(Routes.Meeting, false)) {
                navController.navigate(Routes.Meeting) {
                    launchSingleTop = true
                }
            }
        } else if (pendingWirelessShareNonce == 0L && !rootRoom.hasActiveMeeting) {
            autoLaunchShareProjectionNonce = 0L
        }
    }

    LaunchedEffect(settings.shareCallProtection) {
        meetingEngine.updateShareCallProtection(settings.shareCallProtection)
    }

    LaunchedEffect(rootShare.active) {
        if (rootShare.active) {
            sawActiveShare = true
        } else if (sawActiveShare) {
            sawActiveShare = false
            ScreenShareForegroundService.stop(context)
        }
    }

    val captureInProgress = rootShare.active || rootShare.starting
    DisposableEffect(captureInProgress, settings.sharePrivacyShield) {
        val window = context.findActivity()?.window
        val secure = captureInProgress && settings.sharePrivacyShield
        if (secure) {
            window?.addFlags(WindowManager.LayoutParams.FLAG_SECURE)
        } else {
            window?.clearFlags(WindowManager.LayoutParams.FLAG_SECURE)
        }
        onDispose {
            window?.clearFlags(WindowManager.LayoutParams.FLAG_SECURE)
        }
    }

    DisposableEffect(currentRoute, settings.keepScreenOn) {
        val window = context.findActivity()?.window
        val keepAwake = currentRoute == Routes.Meeting && settings.keepScreenOn
        if (keepAwake) {
            window?.addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        } else {
            window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
        onDispose {
            window?.clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON)
        }
    }

    val navigateHomeOnce: () -> Unit = {
        orientationController.resetToAuto()
        if (navController.currentDestination?.route != Routes.Home) {
            if (!navController.popBackStack(Routes.Home, inclusive = false)) {
                navController.navigate(Routes.Home) {
                    popUpTo(navController.graph.id) { inclusive = true }
                    launchSingleTop = true
                }
            }
        }
    }

    val navigateMeetingOnce: () -> Unit = {
        if (navController.currentDestination?.route != Routes.Meeting) {
            navController.navigate(Routes.Meeting) {
                launchSingleTop = true
            }
        }
    }

    val navigateLoginOnce: () -> Unit = {
        if (navController.currentDestination?.route != Routes.Login) {
            navController.navigate(Routes.Login) {
                popUpTo(navController.graph.id) { inclusive = true }
                launchSingleTop = true
            }
        }
    }

    LaunchedEffect(sessionController) {
        sessionController.navEvents.collect { event ->
            when (event) {
                AppNavEvent.NavigateHome -> navigateHomeOnce()
                AppNavEvent.NavigateMeeting -> navigateMeetingOnce()
                AppNavEvent.NavigateLogin -> navigateLoginOnce()
            }
        }
    }

    LaunchedEffect(openMeetingTrigger) {
        if (openMeetingTrigger > 0 && rootRoom.hasActiveMeeting) {
            val isChannelVoiceOnly = sessionController.activeWorkspaceMode == WorkspaceMode.CHANNEL &&
                !sessionController.uiState.value.isActiveDirectCall &&
                sessionController.channelWorkspaceController.uiState.value.isVoiceConnected
            if (isChannelVoiceOnly) {
                navigateHomeOnce()
                sessionController.channelWorkspaceController.openConnectedVoiceStage()
            } else if (navController.currentDestination?.route != Routes.Meeting) {
                navigateMeetingOnce()
            }
        }
    }

    LaunchedEffect(rootSession.isAuthenticated) {
        val activeRoute = navController.currentDestination?.route
        if (rootSession.isAuthenticated && activeRoute == Routes.Login) {
            navigateHomeOnce()
        } else if (!rootSession.isAuthenticated && activeRoute != null && activeRoute != Routes.Login) {
            navigateLoginOnce()
        }
    }

    val activeWorkspaceMode = sessionController.activeWorkspaceMode
    val isChannelWorkspaceActive = activeWorkspaceMode == WorkspaceMode.CHANNEL && !rootSession.isGuestSession
    val needsWorkspaceModeRestart = remember(activeWorkspaceMode, settings.configuredWorkspaceMode) {
        GuildPolicyNative.needsWorkspaceModeRestart(
            activeWorkspaceMode.code,
            settings.configuredWorkspaceMode.code
        )
    }

    val currentMainTab = when (currentRoute) {
        Routes.Home -> MainNavTab.Home
        Routes.Contacts -> MainNavTab.Contacts
        Routes.Settings -> MainNavTab.Settings
        else -> null
    }

    val useNavRail = rememberIsExpandedLayout()
    val visibleChannelStage = if (isChannelWorkspaceActive && currentRoute == Routes.Home) {
        val workspace = sessionController.channelWorkspaceController.uiState
        val stageFlow = remember(workspace, useNavRail) {
            workspace.map { it.visibleVoiceStageSession(expanded = useNavRail) }.distinctUntilChanged()
        }
        val stage by stageFlow.collectWithLifecycle(workspace.value.visibleVoiceStageSession(expanded = useNavRail))
        stage
    } else null
    val videoRoute = meetingVideoRoute(currentRoute, isInPipMode, rootRoom.sessionKey, visibleChannelStage)
    LaunchedEffect(sessionController, videoRoute) {
        sessionController.updateMeetingVideoRouteVisible(videoRoute.meetingVisible, videoRoute.channelStage)
    }

    val navBarsBottom = WindowInsets.navigationBars.asPaddingValues().calculateBottomPadding()
    val navBarInset = if (useNavRail || isChannelWorkspaceActive) {
        PaddingValues(bottom = navBarsBottom)
    } else {
        PaddingValues(bottom = navBarsBottom + 78.dp)
    }

    var lastMainTab by remember { mutableStateOf(MainNavTab.Home) }
    if (currentMainTab != null) {
        lastMainTab = currentMainTab
    }

    val onSelectMainTab: (MainNavTab) -> Unit = { tab ->
        settingsReturnTarget = null
        when {
            tab == MainNavTab.Meeting -> {
                if (rootRoom.hasActiveMeeting) navigateMeetingOnce()
            }
            tab == MainNavTab.Contacts && rootSession.isGuestSession -> Unit
            else -> navController.navigate(tab.route) {
                popUpTo(Routes.Home) { saveState = true }
                launchSingleTop = true
                restoreState = true
            }
        }
    }

    val initialDestination = remember {
        if (sessionController.uiState.value.isAuthenticated) Routes.Home else Routes.Login
    }
    val buildAssistantContext: (Boolean) -> com.cohavora.core.model.MeetingAssistantReadContext = { allowDirectory ->
        val accountState = sessionController.uiState.value
        val accountId = accountState.currentUser?.userId
        val directoryEnabled = allowDirectory && accountId != null
        val currentSettings = settingsStore.state.value
        com.cohavora.core.model.MeetingAssistantReadContext(
            preferences = currentSettings,
            meetings = if (directoryEnabled) accountState.meetings else emptyList(),
            contacts = if (directoryEnabled) accountState.contacts else emptyList(),
            groups = if (directoryEnabled) accountState.contactGroups else emptyList(),
            accountDirectoryAllowed = directoryEnabled,
            accountUserId = accountId.orEmpty(),
            accountDisplayName = accountState.currentUser?.displayName.orEmpty(),
            contactRequests = if (directoryEnabled) accountState.contactRequests else emptyList(),
            orgDepartments = if (directoryEnabled) accountState.orgDepartments else emptyList(),
            deptMembers = if (directoryEnabled) accountState.deptMembers else emptyMap(),
            restrictedDeptIds = if (directoryEnabled) accountState.restrictedDeptIds else emptySet(),
            userProfile = if (directoryEnabled) accountState.userProfile else com.cohavora.core.model.UserProfileDetail(),
            mediaDevices = meetingEngine.snapshotMediaDevices(currentSettings),
            appUpdate = updater.snapshot(appVersionName),
            uiGroundingLabelsJson = AndroidUiGroundingLabels.buildJson(),
        )
    }
    val checkUpdatesForAssistant: ((com.cohavora.core.model.AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)? = { finish ->
        updater.checkForAssistant(appVersionName, onComplete = finish)
    }
    val snapshotAccountMatch: (String?, String?) -> (() -> Boolean) = { accountId, serverUrl ->
        {
            val st = sessionController.uiState.value
            val user = st.currentUser
            st.isAuthenticated && user != null &&
                user.userId == accountId && user.serverBaseUrl == serverUrl
        }
    }
    val buildAiProfileSummary: (AiAgentProfile) -> String = { profile ->
        listOf(
            profile.displayName.trim(),
            profile.model.trim(),
            profile.protocol.label.trim(),
        ).filter { it.isNotEmpty() }.joinToString(" · ")
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .cohavoraSemanticsRoot()
            .background(CohavoraThemeTokens.palette.bg)
    ) {
        Row(modifier = Modifier.fillMaxSize()) {
            AnimatedVisibility(
                visible = !isChannelWorkspaceActive && useNavRail && currentMainTab != null,
                enter = fadeIn(tween(180, easing = FastOutSlowInEasing)) +
                    slideInHorizontally(
                        initialOffsetX = { -it },
                        animationSpec = tween(200, easing = FastOutSlowInEasing)
                    ),
                exit = fadeOut(tween(120, easing = FastOutLinearInEasing)) +
                    slideOutHorizontally(
                        targetOffsetX = { -it },
                        animationSpec = tween(150, easing = FastOutLinearInEasing)
                    )
            ) {
                CohavoraNavigationRail(
                    currentTab = currentMainTab ?: lastMainTab,
                    showMeetingTab = rootRoom.hasActiveMeeting,
                    showContactsTab = !rootSession.isGuestSession,
                    contactsBadgeCount = rootSession.pendingContactRequestCount,
                    settingsRestartPending = needsWorkspaceModeRestart,
                    onSelectTab = onSelectMainTab
                )
            }

            Box(
                modifier = Modifier
                    .weight(1f)
                    .fillMaxHeight()
            ) {
                NavHost(
                    navController = navController,
                    startDestination = initialDestination,
                    modifier = Modifier.fillMaxSize(),
            enterTransition = {
                val from = initialState.destination.route
                val to = targetState.destination.route
                when {
                    isMainTabRoute(from) && isMainTabRoute(to) ->
                        fadeIn(tween(120, easing = FastOutSlowInEasing))
                    isSecondaryPushRoute(to) || (isSecondaryPushRoute(from) && to == Routes.Settings) ->
                        slideInHorizontally(
                            initialOffsetX = { it / 6 },
                            animationSpec = tween(220, easing = FastOutSlowInEasing)
                        ) + fadeIn(tween(180, easing = FastOutSlowInEasing))
                    else ->
                        fadeIn(tween(180, easing = FastOutSlowInEasing))
                }
            },
            exitTransition = {
                val from = initialState.destination.route
                val to = targetState.destination.route
                when {
                    isMainTabRoute(from) && isMainTabRoute(to) ->
                        fadeOut(tween(120, easing = FastOutLinearInEasing))
                    isSecondaryPushRoute(to) || (isSecondaryPushRoute(from) && to == Routes.Settings) ->
                        slideOutHorizontally(
                            targetOffsetX = { -it / 18 },
                            animationSpec = tween(200, easing = FastOutSlowInEasing)
                        ) + fadeOut(tween(150, easing = FastOutLinearInEasing))
                    else ->
                        fadeOut(tween(140, easing = FastOutLinearInEasing))
                }
            },
            popEnterTransition = {
                val from = initialState.destination.route
                val to = targetState.destination.route
                when {
                    isMainTabRoute(from) && isMainTabRoute(to) ->
                        fadeIn(tween(120, easing = FastOutSlowInEasing))
                    isSecondaryPushRoute(from) || (from == Routes.Settings && isSecondaryPushRoute(to)) ->
                        slideInHorizontally(
                            initialOffsetX = { -it / 18 },
                            animationSpec = tween(200, easing = FastOutSlowInEasing)
                        ) + fadeIn(tween(160, easing = FastOutSlowInEasing))
                    else ->
                        fadeIn(tween(160, easing = FastOutSlowInEasing))
                }
            },
            popExitTransition = {
                val from = initialState.destination.route
                val to = targetState.destination.route
                when {
                    isMainTabRoute(from) && isMainTabRoute(to) ->
                        fadeOut(tween(120, easing = FastOutLinearInEasing))
                    isSecondaryPushRoute(from) || (from == Routes.Settings && isSecondaryPushRoute(to)) ->
                        slideOutHorizontally(
                            targetOffsetX = { it / 6 },
                            animationSpec = tween(200, easing = FastOutSlowInEasing)
                        ) + fadeOut(tween(150, easing = FastOutLinearInEasing))
                    else ->
                        fadeOut(tween(140, easing = FastOutLinearInEasing))
                }
            }
        ) {
            composable(
                route = Routes.Login,
                enterTransition = { fadeIn(tween(200, easing = FastOutSlowInEasing)) },
                exitTransition = {
                    fadeOut(tween(140, easing = FastOutLinearInEasing)) +
                        scaleOut(targetScale = 0.97f, animationSpec = tween(160, easing = FastOutSlowInEasing))
                }
            ) {
                val sessionState by sessionController.uiState.collectWithLifecycle()
                LoginScreen(
                    savedMeta = sessionState.savedMeta,
                    hasSavedToken = sessionState.hasSavedToken,
                    biometricProtected = sessionState.biometricProtected,
                    biometricLoginLocked = sessionState.biometricLoginMode == AuthRequestPolicyNative.BIO_LOGIN_BIOMETRIC_LOCKED,
                    shouldHideUnprotectedResume = sessionState.shouldHideUnprotectedResume,
                    shouldAutoPromptBiometric = sessionState.shouldAutoPromptBiometric,
                    biometricPromptActive = sessionState.biometricPromptActive,
                    authBusy = sessionState.authBusy,
                    isAuthenticated = sessionState.isAuthenticated,
                    authError = sessionState.authError,
                    kickedNotice = sessionState.kickedNotice,
                    onLogin = sessionController::login,
                    onRegister = sessionController::registerUser,
                    onGuestLogin = sessionController::guestLogin,
                    onResumeSavedSession = sessionController::resumeSavedSession,
                    onBiometricLoginVerified = sessionController::resumeSavedSessionAfterBiometric,
                    onBiometricDeviceAvailabilityChanged = sessionController::onLoginScreenBiometricAvailabilityChanged,
                    onRequestBiometricUnlock = sessionController::requestBiometricUnlock,
                    onClearBiometricCredentials = sessionController::clearSavedBiometricCredentials
                )
            }

            composable(Routes.Home) {
                val sessionState by sessionController.uiState.collectWithLifecycle()
                val roomState by meetingEngine.uiState.collectWithLifecycle()
                val assistantUiState by sessionController.assistantState.collectWithLifecycle()
                val aiAssistantApiKey by sessionController.aiAssistantApiKey.collectWithLifecycle()
                val currentUser = sessionState.currentUser
                val displayName = currentUser?.displayName ?: sessionState.savedMeta.displayName
                val initials = currentUser?.initials
                    ?: (displayName.firstOrNull()?.uppercaseChar()?.toString() ?: "C")
                val resolvedAccount = sessionState.userProfile.account.trim()
                    .ifEmpty { currentUser?.account?.trim().orEmpty() }
                    .ifEmpty { sessionState.savedMeta.accountEmail.trim() }
                    .ifEmpty { currentUser?.userId?.trim().orEmpty() }
                val userRole = sessionState.userProfile.jobTitle.trim()
                val userMeetingCode = resolvedAccount.ifBlank { "-" }
                val activeAiProfile = settings.activeAiProfile()
                if (activeWorkspaceMode == WorkspaceMode.CHANNEL && currentUser?.effectiveIsGuest != true) {
                    val shareState by meetingEngine.screenShareState.collectWithLifecycle()
                    LaunchedEffect(currentUser?.userId, currentUser?.serverBaseUrl) {
                        if (currentUser != null) {
                            sessionController.channelWorkspaceController.bindAuthenticatedSession(currentUser)
                        }
                    }
                    ChannelWorkspaceScreen(
                        controller = sessionController.channelWorkspaceController,
                        roomState = roomState,
                        shareState = shareState,
                        settings = settings,
                        currentUserId = currentUser?.userId.orEmpty(),
                        currentUserName = displayName,
                        currentUserAccount = resolvedAccount,
                        currentUserInitials = initials,
                        needsWorkspaceModeRestart = needsWorkspaceModeRestart,
                        contacts = sessionState.contacts,
                        blockedContacts = sessionState.blockedContacts,
                        contactRequests = sessionState.contactRequests,
                        directoryResults = sessionState.directoryResults,
                        onOpenSettings = {
                            navController.navigate(Routes.Settings) {
                                popUpTo(Routes.Home) { saveState = true }
                                launchSingleTop = true
                                restoreState = true
                            }
                        },
                        onStartDirectCall = sessionController::startCall,
                        onSearchDirectory = sessionController::searchDirectory,
                        onSendFriendRequest = sessionController::sendContactRequest,
                        onHandleFriendRequest = sessionController::handleContactRequest,
                        onToggleContactIntimate = { c ->
                            sessionController.setContactIntimate(c.userId, !c.isIntimate)
                        },
                        onSetContactBlocked = sessionController::setContactBlocked,
                        onStartScreenShareWithProjection = { resultCode, data, shareSysAudio, quality ->
                            ScreenShareForegroundService.start(
                                context = context,
                                resultCode = resultCode,
                                data = data,
                                shareSystemAudio = shareSysAudio,
                                qualityMode = quality
                            )
                        },
                        onStopScreenShare = {
                            meetingEngine.stopScreenShare()
                            ScreenShareForegroundService.stop(context)
                        },
                        onAttachVideoSurface = meetingEngine::attachVideoSurface,
                        onResizeVideoSurface = meetingEngine::resizeVideoSurface,
                        onDetachVideoSurface = meetingEngine::detachVideoSurface
                    )
                } else {
                HomeScreen(
                    userName = displayName,
                    userRole = userRole,
                    userInitials = initials,
                    userMeetingCode = userMeetingCode,
                    currentUserId = currentUser?.userId.orEmpty(),
                    userProfile = sessionState.userProfile,
                    activeMeetingId = roomState.meetingId.takeIf { roomState.hasActiveMeeting },
                    activeMeetingCode = roomState.meetingCode.takeIf { roomState.hasActiveMeeting },
                    defaultMicOnJoin = settings.autoMicOnJoin,
                    defaultCamOnJoin = settings.autoCamOnJoin,
                    defaultE2eeEnabled = settings.e2eeDefault,
                    hasMeetingKey = sessionState.hasMeetingKey,
                    isGuestSession = currentUser?.effectiveIsGuest == true,
                    isLocalOnlyGuest = currentUser?.effectiveIsLocalOnlyGuest == true,
                    meetings = sessionState.meetings,
                    contacts = sessionState.contacts,
                    meetingsLoading = sessionState.meetingsLoading,
                    actionBusy = sessionState.actionBusy,
                    statusMessage = sessionState.statusMessage,
                    onRefreshMeetings = sessionController::refreshMeetings,
                    onCreateImmediateMeeting = sessionController::createImmediateMeeting,
                    onJoinMeeting = sessionController::joinMeeting,
                    onJoinDirectLiveKit = sessionController::joinDirectLiveKit,
                    onStartWirelessShareQuickMeeting = sessionController::startWirelessShareQuickMeeting,
                    onJoinMeetingAndWirelessShare = sessionController::joinMeetingAndWirelessShare,
                    onBookMeeting = sessionController::bookMeeting,
                    onInspectMeeting = sessionController::refreshMeetingDetail,
                    onUpdateMeeting = sessionController::updateScheduledMeeting,
                    onCancelMeeting = sessionController::cancelScheduledMeeting,
                    onUpdateProfile = sessionController::updateMyProfile,
                    onOpenShare = {
                        autoLaunchShareProjectionNonce = System.nanoTime().let { if (it == 0L) 1L else it }
                        if (navController.currentDestination?.route != Routes.Meeting &&
                            !navController.popBackStack(Routes.Meeting, false)) {
                            navController.navigate(Routes.Meeting) { launchSingleTop = true }
                        }
                    },
                    onClearStatusMessage = sessionController::clearStatusMessage,
                    assistantState = if (roomState.hasActiveMeeting) {
                        com.cohavora.core.model.MeetingAssistantUi()
                    } else {
                        assistantUiState
                    },
                    aiAssistantEndpoint = activeAiProfile.endpoint,
                    aiAssistantModel = activeAiProfile.model,
                    aiAssistantApiKey = aiAssistantApiKey,
                    aiAssistantAllowActions = settings.aiAssistantAllowActions,
                    aiAssistantAllowDirectory = settings.aiAssistantAllowDirectory,
                    aiAssistantConfigured = AiStreamingTransport.isValidProfileConfig(
                        profile = activeAiProfile,
                        apiKey = aiAssistantApiKey,
                    ),
                    voiceInputState = voiceInputState,
                    onToggleVoiceInput = {
                        toggleAssistantVoiceInput(
                            VoiceInputTarget.LOBBY,
                            null,
                            null,
                            false,
                            false,
                            false,
                        )
                    },
                    onCancelVoiceInput = voiceInputController::cancel,
                    onClearVoiceInputError = voiceInputController::clearError,
                    onOpenAiAssistantSettings = {
                        settingsReturnTarget = SettingsReturnTarget.LobbyAssistant
                        settingsNavRequest = SettingsNavRequest(
                            page = SettingsPage.AiAssistant,
                            aiSubTab = AiSubTab.Config,
                            returnToCallerOnBack = true,
                            nonce = System.nanoTime()
                        )
                        navController.navigate(Routes.Settings) {
                            popUpTo(Routes.Home) { saveState = true }
                            launchSingleTop = true
                            restoreState = true
                        }
                    },
                    onOpenAiVoiceSettings = {
                        settingsReturnTarget = SettingsReturnTarget.LobbyAssistant
                        settingsNavRequest = SettingsNavRequest(
                            page = SettingsPage.AiAssistant,
                            aiSubTab = AiSubTab.Speech,
                            returnToCallerOnBack = true,
                            highlightItemId = "ai_voice_input",
                            nonce = System.nanoTime()
                        )
                        navController.navigate(Routes.Settings) {
                            popUpTo(Routes.Home) { saveState = true }
                            launchSingleTop = true
                            restoreState = true
                        }
                    },
                    onAskLobbyAssistant = { endpoint, model, key, question, allowActions, allowDirectory ->
                        val accountState = sessionController.uiState.value
                        val accountId = accountState.currentUser?.userId
                        val serverUrl = accountState.currentUser?.serverBaseUrl
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        val contextData = buildAssistantContext(allowDirectory)
                        meetingEngine.askLobbyAssistant(
                            endpoint = endpoint,
                            model = model,
                            key = key,
                            prompt = question,
                            allowActions = allowActions,
                            context = contextData,
                            onCheckUpdates = checkUpdatesForAssistant,
                            profile = curProfile,
                            chatMode = curSettings.aiChatMode,
                            accountCurrent = snapshotAccountMatch(accountId, serverUrl),
                        )
                    },
                    onResolveLobbyAssistantAction = { id, approved ->
                        meetingEngine.resolveLobbyAssistantAction(id, approved) { command, epoch, complete ->
                            exportScope.launch {
                                if (!meetingEngine.isCurrentAssistantSession(epoch, inMeeting = false)) {
                                    complete(false, AppStrings.get(S.app_assistant_session_stale))
                                    return@launch
                                }
                                when (command.toolId) {
                                    "control_app_update" -> {
                                        val (ok, msg) = updater.performAssistantAction(command.args.optString("action"))
                                        complete(ok, msg)
                                    }
                                    else -> sessionController.executeAssistantCommand(command, epoch, complete, inMeeting = false)
                                }
                            }
                        }
                    },
                    onCancelLobbyAssistant = {
                        if (!roomState.hasActiveMeeting) {
                            meetingEngine.cancelMeetingAssistant()
                        }
                    },
                    assistantConversation = if (roomState.hasActiveMeeting) {
                        CopilotConversationUiState()
                    } else {
                        assistantUiState.conversation
                    },
                    assistantProfileSummary = buildAiProfileSummary(activeAiProfile),
                    pendingAssistantImages = pendingAssistantImages,
                    onPickAssistantImages = onPickAssistantImages,
                    onRemovePendingAssistantImage = { imgId ->
                        pendingAssistantImages = pendingAssistantImages.filterNot { it.id == imgId }
                    },
                    onChangeAssistantChatMode = sessionController::setAiChatMode,
                    onNewAssistantSession = { meetingEngine.createAssistantSession() },
                    onSelectAssistantSession = { sid -> meetingEngine.switchAssistantSession(sid) },
                    onRenameAssistantSession = { sid, title -> meetingEngine.renameAssistantSession(sid, title) },
                    onDeleteAssistantSession = { sid -> meetingEngine.deleteAssistantSession(sid) },
                    onClearAssistantSession = { meetingEngine.clearCurrentAssistantSession() },
                    onExportAssistantMarkdown = exportAssistantMarkdownCallback,
                    onRetryLastAssistantTurn = {
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        meetingEngine.retryLastAssistantTurn(
                            profile = curProfile,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = false,
                            context = buildAssistantContext(curSettings.aiAssistantAllowDirectory),
                            inMeeting = false,
                            onCheckUpdates = checkUpdatesForAssistant,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onRegenerateAssistantMessage = { msgId ->
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        meetingEngine.regenerateAssistantMessage(
                            messageId = msgId,
                            profile = curProfile,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = false,
                            context = buildAssistantContext(curSettings.aiAssistantAllowDirectory),
                            inMeeting = false,
                            onCheckUpdates = checkUpdatesForAssistant,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onEditAndResendAssistantMessage = { msgId, newText ->
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        meetingEngine.editAndResendAssistantMessage(
                            messageId = msgId,
                            newPrompt = newText,
                            profile = curProfile,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = false,
                            context = buildAssistantContext(curSettings.aiAssistantAllowDirectory),
                            inMeeting = false,
                            onCheckUpdates = checkUpdatesForAssistant,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onSendLobbyAssistantPrompt = { text, chips ->
                        val imgs = pendingAssistantImages
                        pendingAssistantImages = emptyList()
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        val contextData = buildAssistantContext(curSettings.aiAssistantAllowDirectory)
                        meetingEngine.askLobbyAssistant(
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            prompt = text,
                            allowActions = curSettings.aiAssistantAllowActions,
                            context = contextData,
                            onCheckUpdates = checkUpdatesForAssistant,
                            profile = curProfile,
                            images = imgs,
                            contextChips = chips,
                            chatMode = curSettings.aiChatMode,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onSendLobbyAssistantFollowup = { followup ->
                        // Dedicated follow-up path: never consumes pendingAssistantImages or composer draft.
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        val contextData = buildAssistantContext(curSettings.aiAssistantAllowDirectory)
                        meetingEngine.sendLobbyAssistantFollowup(
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            followup = followup,
                            allowActions = curSettings.aiAssistantAllowActions,
                            context = contextData,
                            onCheckUpdates = checkUpdatesForAssistant,
                            profile = curProfile,
                            chatMode = curSettings.aiChatMode,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    reopenAssistantNonce = reopenLobbyAssistantNonce,
                    onConsumeReopenAssistant = { reopenLobbyAssistantNonce = 0L },
                    activeSessions = sessionState.activeSessions,
                    activeSessionsLoading = sessionState.activeSessionsLoading,
                    revokingSessionId = sessionState.revokingSessionId,
                    onRefreshActiveSessions = sessionController::refreshActiveSessions,
                    onRevokeRemoteSession = sessionController::revokeRemoteSession,
                    bottomBarPadding = navBarInset
                )
                }
            }

            composable(Routes.Contacts) {
                val sessionState by sessionController.uiState.collectWithLifecycle()
                ContactsScreen(
                    onVisibleContacts = sessionController::watchVisibleContacts,
                    contacts = sessionState.contacts,
                    contactGroups = sessionState.contactGroups,
                    contactRequests = sessionState.contactRequests,
                    orgDepartments = sessionState.orgDepartments,
                    deptMembers = sessionState.deptMembers,
                    moreDeptIds = sessionState.nextDeptOffsets.keys,
                    loadingDeptIds = sessionState.loadingDeptIds,
                    restrictedDeptIds = sessionState.restrictedDeptIds,
                    directoryResults = sessionState.directoryResults,
                    statusMessage = sessionState.statusMessage,
                    onRefreshContacts = {
                        sessionController.refreshContacts(includeRequests = true)
                        sessionController.refreshOrgTree(force = true)
                    },
                    onSearchDirectory = sessionController::searchDirectory,
                    onExpandDepartment = sessionController::expandDepartment,
                    onHandleRequest = sessionController::handleContactRequest,
                    onSendContactRequest = sessionController::sendContactRequest,
                    onToggleFavorite = sessionController::toggleFavorite,
                    onUpdateContactRelation = sessionController::updateContactRelation,
                    onRemoveContact = sessionController::removeContact,
                    onCreateGroup = sessionController::createContactGroup,
                    onRenameGroup = sessionController::renameContactGroup,
                    onDeleteGroup = sessionController::deleteContactGroup,
                    onClearStatusMessage = sessionController::clearStatusMessage,
                    onStartVoiceCall = { userId -> sessionController.startCall(userId, CallMediaType.Audio) },
                    onStartVideoCall = { userId -> sessionController.startCall(userId, CallMediaType.Video) },
                    bottomBarPadding = navBarInset
                )
            }

            composable(Routes.Meeting) {
                val sessionState by sessionController.uiState.collectWithLifecycle()
                val roomState by meetingEngine.uiState.collectWithLifecycle()
                val chatSession = roomState.sessionKey
                val assistantUiState by sessionController.assistantState.collectWithLifecycle()
                val shareState by meetingEngine.screenShareState.collectWithLifecycle()
                val danmakuState by meetingEngine.danmakuState.collectWithLifecycle()
                val pollState by meetingEngine.pollState.collectWithLifecycle()
                val mediaEffectsState by meetingEngine.mediaEffectsState.collectWithLifecycle()
                val aiAssistantApiKey by sessionController.aiAssistantApiKey.collectWithLifecycle()
                val shareFloatingDockState by app.shareFloatingDockState.collectWithLifecycle()
                val viewportCommand by sessionController.viewportCommand.collectWithLifecycle()
                val exitMeetingRoute: () -> Unit = {
                    val target = if (sessionState.isAuthenticated) Routes.Home else Routes.Login
                    val popped = navController.popBackStack(target, inclusive = false)
                    if (!popped) {
                        navController.navigate(target) {
                            popUpTo(navController.graph.id) { inclusive = true }
                            launchSingleTop = true
                        }
                    }
                }
                val activeAiProfile = settings.activeAiProfile()
                val translationDefaults = sessionController.resolveTranslationDefaults(settings)
                val inviteLabel = AppStrings.get(S.app_invite_meeting_contacts)
                var showInviteContacts by remember(roomState.meetingId) { mutableStateOf(false) }
                val inRoom = roomState.participants.mapTo(HashSet()) { it.identity }
                val inviteContacts = sessionState.contacts.filter { !it.isBlocked && it.userId !in inRoom }
                if (showInviteContacts) {
                    AlertDialog(
                        onDismissRequest = { showInviteContacts = false },
                        title = { Text(inviteLabel) },
                        text = {
                            LazyColumn(Modifier.heightIn(max = 300.dp)) {
                                items(inviteContacts, key = { it.userId }) { contact ->
                                    TextButton(onClick = {
                                        showInviteContacts = false
                                        sessionController.inviteContactToMeeting(contact.userId, contact.name) { _, message ->
                                            Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
                                        }
                                    }) { Text(contact.name) }
                                }
                            }
                        },
                        confirmButton = {
                            TextButton(onClick = { showInviteContacts = false }) {
                                Text(AppStrings.get(S.app_biometric_prompt_cancel))
                            }
                        },
                    )
                }
                MeetingScreen(
                    roomState = roomState,
                    liveTickerFlow = meetingEngine.liveTicker,
                    rendererMetricsFlow = meetingEngine.rendererMetrics,
                    frameTraceSnapshotFlow = meetingEngine.frameTraceSnapshot,
                    onSetFrameTraceMode = { mode ->
                        meetingEngine.setFrameTraceConfig(
                            mode = mode.wireValue,
                            enablePacketTrailer = mode != FrameTraceModeUi.Off
                        )
                    },
                    onFrameTracePanelVisibleChanged = meetingEngine::setFrameTracePanelVisible,
                    onRefreshFrameTrace = meetingEngine::refreshFrameTraceSnapshot,
                    showNetworkHud = settings.showNetworkHud,
                    camMirror = settings.camMirror,
                    suppressPrivacyBanners = shareState.active && settings.sharePrivacyShield,
                    isInPipMode = isInPipMode,
                    canEnterPip = canSystemPip && roomState.hasActiveMeeting && !isInPipMode,
                    onEnterPip = onEnterPip,
                    onToggleMic = meetingEngine::setMicrophone,
                    onToggleSpeakerMuted = meetingEngine::setSpeakerMuted,
                    onToggleCam = meetingEngine::setCamera,
                    onSwitchCamera = meetingEngine::switchCamera,
                    onToggleHandRaised = meetingEngine::toggleHandRaised,
                    inviteContactsLabel = inviteLabel,
                    onInviteContacts = if (sessionState.isActiveDirectCall || inviteContacts.isEmpty()) null else { { showInviteContacts = true } },
                    onSendSipDtmf = { code, digit, targetIdentity, onResult ->
                        val cleanTarget = targetIdentity.trim()
                        if (cleanTarget.isEmpty()) {
                            onResult(false, AppStrings.get(com.cohavora.core.model.S.model_dtmf_target_required))
                        } else {
                            meetingEngine.sendSipDtmf(code, digit, listOf(cleanTarget), onResult)
                        }
                    },
                    onSendChatMessage = { txt -> meetingEngine.sendChatMessage(txt) },
                    onSendChatMessageTo = { txt, recipient -> meetingEngine.sendChatMessage(txt, recipient) },
                    onPickChatAttachment = { pickChatAttachment(chatSession, "") },
                    onPickChatAttachmentForRecipient = { recipient -> pickChatAttachment(chatSession, recipient) },
                    onRecallChatMessage = meetingEngine::recallChatMessage,
                    onCancelChatAttachment = meetingEngine::cancelChatAttachment,
                    onOpenChatAttachment = openAttachmentCallback,
                    onSaveChatAttachment = { msg ->
                        pendingSaveAttachment = msg
                        runCatching { saveAttachmentLauncher.launch(msg.fileName.ifBlank { "attachment.bin" }) }
                            .onFailure {
                                pendingSaveAttachment = null
                                Toast.makeText(
                                    context,
                                    AppStrings.get(S.app_attachment_saver_failed),
                                    Toast.LENGTH_SHORT
                                ).show()
                            }
                    },
                    onSetAllParticipantsMuted = meetingEngine::setAllParticipantsMuted,
                    onMuteParticipant = meetingEngine::muteParticipant,
                    onSpotlightParticipant = meetingEngine::spotlightParticipant,
                    onRemoveParticipant = sessionController::removeMeetingParticipant,
                    onSelectAudioRoute = meetingEngine::applyAudioRoute,
                    onAttachSurface = meetingEngine::attachVideoSurface,
                    onResizeSurface = meetingEngine::resizeVideoSurface,
                    onDetachSurface = meetingEngine::detachVideoSurface,
                    onClearBanner = meetingEngine::clearBanner,
                    onExportDiagnostics = exportDiagnosticsCallback,
                    copilotAutoCaptions = settings.copilotAutoCaptions,
                    copilotTranslate = settings.copilotTranslate,
                    copilotAutoMinutes = settings.copilotAutoMinutes,
                    onToggleLocalRecording = meetingEngine::toggleLocalRecording,
                    onExportLocalRecording = { path ->
                        val tip = launchFileExport(File(path), "audio/wav", AppStrings.get(S.app_export_recording_label))
                        Toast.makeText(context, tip, Toast.LENGTH_SHORT).show()
                    },
                    onGenerateAiMinutes = { mId, ep, mdl, k ->
                        meetingEngine.generateAiMeetingMinutes(
                            meetingId = mId,
                            endpoint = ep,
                            model = mdl,
                            key = k,
                            protocol = activeAiProfile.protocol,
                            customHeaders = activeAiProfile.customHeaders,
                            connectTimeoutMs = activeAiProfile.connectTimeoutMs,
                            idleTimeoutMs = activeAiProfile.idleTimeoutMs,
                        )
                    },
                    onStartDeviceCaptions = meetingEngine::startDeviceCaptions,
                    onStartRoomCaptionAgent = sessionController::startRoomCaptionAgent,
                    onStopMeetingSpeech = meetingEngine::stopMeetingSpeech,
                    captionDisplayMode = settings.aiCaptionDisplayMode,
                    onChangeCaptionDisplayMode = sessionController::setAiCaptionDisplayMode,
                    translationWorkingMode = settings.aiTranslationWorkingMode,
                    defaultTranslationEndpoint = translationDefaults.endpoint,
                    defaultTranslationModel = translationDefaults.model,
                    defaultTranslationApiKey = translationDefaults.apiKey,
                    defaultTranslationTargetLanguage = translationDefaults.targetLanguage,
                    defaultTranslationSystemPrompt = translationDefaults.systemPrompt,
                    defaultTranslationCustomHeaders = translationDefaults.customHeaders,
                    defaultTranslationConnectTimeoutMs = translationDefaults.connectTimeoutMs,
                    defaultTranslationIdleTimeoutMs = translationDefaults.idleTimeoutMs,
                    defaultTranslationProtocol = translationDefaults.protocol,
                    aiAssistantEndpoint = activeAiProfile.endpoint,
                    aiAssistantModel = activeAiProfile.model,
                    aiAssistantApiKey = aiAssistantApiKey,
                    aiAssistantAllowActions = settings.aiAssistantAllowActions,
                    aiAssistantAllowDirectory = settings.aiAssistantAllowDirectory,
                    aiAssistantConfigured = AiStreamingTransport.isValidProfileConfig(
                        profile = activeAiProfile,
                        apiKey = aiAssistantApiKey,
                    ),
                    aiAssistantProfileSummary = buildAiProfileSummary(activeAiProfile),
                    assistantConversation = assistantUiState.conversation,
                    pendingAssistantImages = pendingAssistantImages,
                    onPickAssistantImages = onPickAssistantImages,
                    onRemovePendingAssistantImage = { imgId ->
                        pendingAssistantImages = pendingAssistantImages.filterNot { it.id == imgId }
                    },
                    voiceInputState = voiceInputState,
                    onToggleAssistantVoiceInput = { ep, k ->
                        toggleAssistantVoiceInput(
                            VoiceInputTarget.MEETING,
                            ep.ifBlank { null },
                            k.ifBlank { null },
                            true,
                            roomState.micEnabled,
                            roomState.e2eeEnabled,
                        )
                    },
                    onCancelVoiceInput = voiceInputController::cancel,
                    onClearVoiceInputError = voiceInputController::clearError,
                    onAskMeetingAssistant = { id, endpoint, model, key, question, allowActions, allowDirectory ->
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        val accountId = accountState.currentUser?.userId
                        val serverUrl = accountState.currentUser?.serverBaseUrl
                        val contextData = buildAssistantContext(allowDirectory)
                        meetingEngine.askMeetingAssistant(
                            meetingId = id,
                            endpoint = endpoint,
                            model = model,
                            key = key,
                            prompt = question,
                            allowActions = allowActions,
                            host = accountState.isActiveMeetingHost,
                            context = contextData,
                            onCheckUpdates = checkUpdatesForAssistant,
                            profile = curProfile,
                            chatMode = curSettings.aiChatMode,
                            accountCurrent = snapshotAccountMatch(accountId, serverUrl),
                        )
                    },
                    onSendMeetingAssistantPrompt = { id, text, chips ->
                        val imgs = pendingAssistantImages
                        pendingAssistantImages = emptyList()
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        val contextData = buildAssistantContext(curSettings.aiAssistantAllowDirectory)
                        meetingEngine.askMeetingAssistant(
                            meetingId = id,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            prompt = text,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = accountState.isActiveMeetingHost,
                            context = contextData,
                            onCheckUpdates = checkUpdatesForAssistant,
                            profile = curProfile,
                            images = imgs,
                            contextChips = chips,
                            chatMode = curSettings.aiChatMode,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onSendMeetingAssistantFollowup = { id, followup ->
                        // Dedicated follow-up path: never consumes pendingAssistantImages or composer draft.
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        val contextData = buildAssistantContext(curSettings.aiAssistantAllowDirectory)
                        meetingEngine.sendMeetingAssistantFollowup(
                            meetingId = id,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            followup = followup,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = accountState.isActiveMeetingHost,
                            context = contextData,
                            onCheckUpdates = checkUpdatesForAssistant,
                            profile = curProfile,
                            chatMode = curSettings.aiChatMode,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onChangeAssistantChatMode = sessionController::setAiChatMode,
                    onToggleAssistantE2eeAuthorized = meetingEngine::setAssistantE2eeAuthorized,
                    onNewAssistantSession = { meetingEngine.createAssistantSession() },
                    onSelectAssistantSession = { sid -> meetingEngine.switchAssistantSession(sid) },
                    onRenameAssistantSession = { sid, title -> meetingEngine.renameAssistantSession(sid, title) },
                    onDeleteAssistantSession = { sid -> meetingEngine.deleteAssistantSession(sid) },
                    onClearAssistantSession = { meetingEngine.clearCurrentAssistantSession() },
                    onExportAssistantMarkdown = exportAssistantMarkdownCallback,
                    onRetryLastAssistantTurn = {
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        meetingEngine.retryLastAssistantTurn(
                            profile = curProfile,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = accountState.isActiveMeetingHost,
                            context = buildAssistantContext(curSettings.aiAssistantAllowDirectory),
                            inMeeting = true,
                            onCheckUpdates = checkUpdatesForAssistant,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onRegenerateAssistantMessage = { msgId ->
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        meetingEngine.regenerateAssistantMessage(
                            messageId = msgId,
                            profile = curProfile,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = accountState.isActiveMeetingHost,
                            context = buildAssistantContext(curSettings.aiAssistantAllowDirectory),
                            inMeeting = true,
                            onCheckUpdates = checkUpdatesForAssistant,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onEditAndResendAssistantMessage = { msgId, newText ->
                        val accountState = sessionController.uiState.value
                        val curSettings = settingsStore.state.value
                        val curProfile = curSettings.activeAiProfile()
                        meetingEngine.editAndResendAssistantMessage(
                            messageId = msgId,
                            newPrompt = newText,
                            profile = curProfile,
                            endpoint = curProfile.endpoint,
                            model = curProfile.model,
                            key = sessionController.aiAssistantApiKey.value,
                            allowActions = curSettings.aiAssistantAllowActions,
                            host = accountState.isActiveMeetingHost,
                            context = buildAssistantContext(curSettings.aiAssistantAllowDirectory),
                            inMeeting = true,
                            onCheckUpdates = checkUpdatesForAssistant,
                            accountCurrent = snapshotAccountMatch(
                                accountState.currentUser?.userId,
                                accountState.currentUser?.serverBaseUrl,
                            ),
                        )
                    },
                    onResolveAssistantAction = { id, approved ->
                        meetingEngine.resolveMeetingAssistantAction(id, approved,
                            sessionController.uiState.value.isActiveMeetingHost) { command, epoch, complete ->
                            exportScope.launch {
                                if (!meetingEngine.isCurrentAssistantSession(epoch, inMeeting = true)) {
                                    complete(false, AppStrings.get(S.app_assistant_session_stale))
                                    return@launch
                                }
                                when (command.toolId) {
                                    "activate_whiteboard" -> {
                                        navController.navigate(Routes.Whiteboard)
                                        complete(true, AppStrings.get(S.app_assistant_whiteboard_opened))
                                    }
                                    "control_app_update" -> {
                                        val (ok, msg) = updater.performAssistantAction(command.args.optString("action"))
                                        complete(ok, msg)
                                    }
                                    "leave_meeting" -> {
                                        val endForAll = command.args.optBoolean("end_for_all", false)
                                        if (endForAll) {
                                            if (!sessionController.uiState.value.isActiveMeetingHost) {
                                                complete(false, AppStrings.get(S.app_assistant_host_required_end_all))
                                            } else {
                                                complete(true, AppStrings.get(S.app_assistant_ending_all))
                                                sessionController.endActiveMeetingForAll(onFinished = exitMeetingRoute)
                                            }
                                        } else {
                                            complete(true, AppStrings.get(S.app_assistant_leaving_meeting))
                                            sessionController.leaveActiveMeeting()
                                            exitMeetingRoute()
                                        }
                                    }
                                    else -> sessionController.executeAssistantCommand(command, epoch, complete, inMeeting = true)
                                }
                            }
                        }
                    },
                    onCancelMeetingAssistant = meetingEngine::cancelMeetingAssistant,
                    onCancelAiMinutes = meetingEngine::cancelAiMeetingMinutes,
                    onExportMeetingMinutes = {
                        val file = meetingEngine.exportMeetingMinutesFile(fallbackSummary = null)
                        if (file == null) {
                            AppStrings.get(S.app_minutes_export_failed)
                        } else {
                            launchFileExport(file, "text/markdown", AppStrings.get(S.app_export_minutes_label))
                        }
                    },
                    canEndMeetingForAll = sessionState.isActiveMeetingHost,
                    endingMeetingBusy = sessionState.endingMeetingBusy,
                    onEndMeetingForAll = {
                        sessionController.endActiveMeetingForAll(onFinished = exitMeetingRoute)
                    },
                    onLeaveMeeting = {
                        sessionController.leaveActiveMeeting()
                        exitMeetingRoute()
                    },
                    autoLaunchShareProjectionNonce = autoLaunchShareProjectionNonce,
                    onConsumeAutoLaunchShare = { autoLaunchShareProjectionNonce = 0L },
                    canStartWirelessShare = sessionState.isActiveMeetingHost ||
                        sessionState.meetings.firstOrNull { it.id == roomState.meetingId }
                            ?.canParticipantsShareScreen != false,
                    onOpenWhiteboard = { navController.navigate(Routes.Whiteboard) },
                    onOpenSettings = { navController.navigate(Routes.Settings) },
                    onOpenAiAssistantSettings = {
                        settingsReturnTarget = SettingsReturnTarget.MeetingAssistant
                        settingsNavRequest = SettingsNavRequest(
                            page = SettingsPage.AiAssistant,
                            aiSubTab = AiSubTab.Config,
                            returnToCallerOnBack = true,
                            nonce = System.nanoTime()
                        )
                        navController.navigate(Routes.Settings) {
                            launchSingleTop = true
                        }
                    },
                    onOpenAiVoiceSettings = {
                        settingsReturnTarget = SettingsReturnTarget.MeetingAssistant
                        settingsNavRequest = SettingsNavRequest(
                            page = SettingsPage.AiAssistant,
                            aiSubTab = AiSubTab.Speech,
                            returnToCallerOnBack = true,
                            highlightItemId = "ai_voice_input",
                            nonce = System.nanoTime()
                        )
                        navController.navigate(Routes.Settings) {
                            launchSingleTop = true
                        }
                    },
                    reopenAssistantNonce = reopenMeetingAssistantNonce,
                    onConsumeReopenAssistant = { reopenMeetingAssistantNonce = 0L },
                    shareState = shareState,
                    shareSystemAudioDefault = settings.shareSystemAudioDefault,
                    sharePrivacyShield = settings.sharePrivacyShield,
                    shareCallProtection = settings.shareCallProtection,
                    shareFloatingBar = settings.shareFloatingBar,
                    shareDndProtection = settings.shareDndProtection,
                    dndPermissionGranted = dndPermissionGranted,
                    shareStatusBarMask = settings.shareStatusBarMask,
                    skipSharePreSheet = settings.skipSharePreSheet,
                    shareQualityMode = settings.shareQualityMode,
                    overlayPermissionGranted = overlayPermissionGranted,
                    annotationOverlayRunning = overlayRunning,
                    onProjectionDialogPendingChanged = { projectionDialogPending = it },
                    onStartScreenShare = { resultCode, data, shareSysAudio, quality ->
                        ScreenShareForegroundService.start(
                            context = context,
                            resultCode = resultCode,
                            data = data,
                            shareSystemAudio = shareSysAudio,
                            qualityMode = quality
                        )
                    },
                    onStopScreenShare = {
                        meetingEngine.stopScreenShare()
                        ScreenShareForegroundService.stop(context)
                    },
                    onToggleShareAudio = meetingEngine::setScreenShareAudioEnabled,
                    onTogglePauseShare = {
                        meetingEngine.setScreenSharePaused(!shareState.paused)
                    },
                    onUpdateShareQuality = { mode ->
                        settingsStore.setShareQualityMode(mode)
                        if (shareState.active) {
                            meetingEngine.setScreenShareQuality(mode)
                        }
                    },
                    onUpdateShareSystemAudioDefault = settingsStore::setShareSystemAudioDefault,
                    onUpdateSharePrivacyShield = settingsStore::setSharePrivacyShield,
                    onUpdateShareCallProtection = settingsStore::setShareCallProtection,
                    onUpdateShareFloatingBar = settingsStore::setShareFloatingBar,
                    onUpdateShareDndProtection = settingsStore::setShareDndProtection,
                    onRequestDndPermission = requestDndPermission,
                    onUpdateShareStatusBarMask = settingsStore::setShareStatusBarMask,
                    onUpdateSkipSharePreSheet = settingsStore::setSkipSharePreSheet,
                    onRequestOverlayPermission = {
                        runCatchingLogged(LOG_TAG, "request_overlay_permission") {
                            context.startActivity(OverlayAnnotationContract.createOverlayPermissionIntent(context))
                        }
                    },
                    onToggleCrossAppAnnotation = {
                        if (overlayRunning) {
                            OverlayAnnotationService.stop(context)
                        } else if (OverlayAnnotationContract.canDrawOverlays(context)) {
                            OverlayAnnotationService.start(context, drawImmediately = true)
                        } else {
                            runCatchingLogged(LOG_TAG, "request_overlay_permission_toggle") {
                                context.startActivity(OverlayAnnotationContract.createOverlayPermissionIntent(context))
                            }
                        }
                    },
                    shareFloatingDockState = shareFloatingDockState,
                    onUpdateShareFloatingDockState = app::updateShareFloatingDockState,
                    onToggleOrientation = {
                        val isLand = context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
                        orientationController.toggleManualOrientation(isLand)
                    },
                    onOrientationBackPressed = {
                        val isLand = context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
                        orientationController.handleBackPressed(isLand)
                    },
                    onShareViewingActiveChanged = { viewing ->
                        if (!viewing) {
                            orientationController.resetToAuto()
                        }
                    },
                    onRequestRemoteControl = meetingEngine::requestRemoteControl,
                    onStopRemoteControl = meetingEngine::stopRemoteControl,
                    onRemoteControlTap = meetingEngine::sendRemoteControlTap,
                    onRemoteControlRightClick = meetingEngine::sendRemoteControlRightClick,
                    onRemoteControlScroll = meetingEngine::sendRemoteControlScroll,
                    onRecoverEncryptionKey = sessionController::recoverInMeetingEncryptionKey,
                    viewportCommand = viewportCommand,
                    onViewportIntentChanged = sessionController::updateMeetingViewportIntent,
                    onVideoStageRectChanged = { rect ->
                        if (pipStageRect != rect) {
                            pipStageRect = rect
                        }
                    },
                    danmakuState = danmakuState,
                    onDanmakuViewportChanged = { w, h, tracks, topInsetPx ->
                        meetingEngine.danmakuPollController.updateViewport(w, h, tracks, topInsetPx)
                    },
                    onPruneExpiredDanmaku = { nowNanos ->
                        meetingEngine.danmakuPollController.pruneExpiredDanmaku(nowNanos)
                    },
                    onSendDanmaku = { text, style, colorIdx, sizeTier ->
                        meetingEngine.danmakuPollController.sendDanmakuAsync(text, style, colorIdx, sizeTier)
                    },
                    onToggleDanmakuLocalVisible = { visible ->
                        meetingEngine.danmakuPollController.setDanmakuLocalVisible(visible)
                    },
                    onSetDanmakuPolicy = { enabled, hostOnly ->
                        meetingEngine.danmakuPollController.setDanmakuPolicy(enabled, hostOnly)
                    },
                    pollState = pollState,
                    onCreatePoll = { input ->
                        meetingEngine.danmakuPollController.createPoll(input)
                    },
                    onCastPollVote = { pollId, indices ->
                        meetingEngine.danmakuPollController.castVote(pollId, indices)
                    },
                    onManagePoll = { pollId, action ->
                        meetingEngine.danmakuPollController.managePoll(pollId, action)
                    },
                    onRequestPollDetail = { pollId ->
                        meetingEngine.danmakuPollController.requestPollDetail(pollId)
                    },
                    onClearPollDetail = {
                        meetingEngine.danmakuPollController.clearActivePollDetail()
                    },
                    onExportPollSnapshot = { pollId, format ->
                        meetingEngine.danmakuPollController.exportSnapshot(pollId, format)
                    },
                    mediaEffectsState = mediaEffectsState,
                    onSelectBgPreset = { preset ->
                        meetingEngine.mediaEffectsController.selectVirtualBackgroundPreset(preset)
                    },
                    onAddCustomBgImage = { path ->
                        meetingEngine.mediaEffectsController.addCustomVirtualBackground(path)
                    },
                    onRemoveCustomBgImage = { presetId ->
                        meetingEngine.mediaEffectsController.removeCustomVirtualBackground(presetId)
                    },
                    onUpdateVideoEffectConfig = { cfg ->
                        meetingEngine.mediaEffectsController.setVideoEffectConfig(cfg)
                    },
                    onResetBeautyEffects = {
                        meetingEngine.mediaEffectsController.resetBeauty()
                    },
                    onResetReshapeEffects = {
                        meetingEngine.mediaEffectsController.resetReshape()
                    },
                    onResetAllVideoEffects = {
                        meetingEngine.mediaEffectsController.resetAllVideoEffects()
                    },
                    onToggleMediaPluginActive = { pluginId, active ->
                        meetingEngine.mediaEffectsController.setPluginActive(pluginId, active)
                    },
                    onRefreshMediaPluginCatalog = {
                        meetingEngine.mediaEffectsController.refreshCatalog()
                    },
                    onImportChvpack = { path ->
                        meetingEngine.mediaEffectsController.importChvpackAsync(path)
                    },
                    onLoadMediaPluginSchema = { pluginId ->
                        meetingEngine.mediaEffectsController.loadSchema(pluginId)
                    },
                    onApplyMediaPluginParams = { pluginId, paramsJson ->
                        meetingEngine.mediaEffectsController.updateExternalPluginParamsJson(pluginId, paramsJson)
                    },
                    onRefreshVideoDiagnostics = {
                        meetingEngine.mediaEffectsController.getVideoEffectDiagnosticsJson()
                    },
                    onRetryVisionPackDownload = {
                        meetingEngine.mediaEffectsController.triggerVisionPackDownload()
                    }
                )
            }

            composable(Routes.Whiteboard) {
                val wbState = meetingEngine.whiteboardState.collectWithLifecycle().value
                val editTarget = wbState.editTarget
                WhiteboardScreen(
                    wbState = wbState,
                    onOpenWhiteboardSession = meetingEngine::openWhiteboardSession,
                    isProjectionCurrent = { wbState.isSamePage(meetingEngine.whiteboardState.value) },
                    onSubmitStroke = { meetingEngine.submitWhiteboardStroke(it, editTarget) },
                    onUndo = meetingEngine::undoWhiteboard,
                    onRedo = meetingEngine::redoWhiteboard,
                    onEraseObject = { meetingEngine.eraseWhiteboardObject(it, editTarget) },
                    onClearPage = meetingEngine::clearWhiteboardPage,
                    onAddPage = meetingEngine::addWhiteboardPage,
                    onSelectPage = meetingEngine::selectWhiteboardPage,
                    onSetLocked = meetingEngine::setWhiteboardLocked,
                    onCloseWhiteboardSession = meetingEngine::closeWhiteboardSession,
                    onExportWhiteboardFile = { file ->
                        launchFileExport(file, "image/png", AppStrings.get(S.app_export_whiteboard_label))
                    },
                    onToggleOrientation = {
                        val isLand = context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
                        orientationController.toggleManualOrientation(isLand)
                    },
                    onRestorePortrait = {
                        val isLand = context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
                        if (isLand) {
                            orientationController.toggleManualOrientation(true)
                        } else {
                            orientationController.resetToAuto()
                        }
                    },
                    onBack = { navController.popBackStack() }
                )
            }

            composable(Routes.Annotation) {
                AnnotationScreen(
                    onExit = { navController.popBackStack() }
                )
            }

            composable(Routes.Settings) {
                val sessionState by sessionController.uiState.collectWithLifecycle()
                val roomState by meetingEngine.uiState.collectWithLifecycle()
                val mediaEffectsState by meetingEngine.mediaEffectsState.collectWithLifecycle()
                var showSettingsVideoEffects by remember { mutableStateOf(false) }
                val aiAssistantApiKey by sessionController.aiAssistantApiKey.collectWithLifecycle()
                val aiApiKeyPersisted by sessionController.aiApiKeyPersisted.collectWithLifecycle()
                val aiVoiceApiKey by sessionController.aiVoiceApiKey.collectWithLifecycle()
                val aiSpeechApiKeyPersisted by sessionController.aiSpeechApiKeyPersisted.collectWithLifecycle()
                val updateUi by updater.ui.collectWithLifecycle()
                val currentUser = sessionState.currentUser
                val displayName = currentUser?.displayName ?: sessionState.savedMeta.displayName
                val initials = currentUser?.initials
                    ?: (displayName.firstOrNull()?.uppercaseChar()?.toString() ?: "C")
                val userRoleOrAccount = sessionState.userProfile.account.trim()
                    .ifEmpty { currentUser?.account?.trim().orEmpty() }
                    .ifEmpty { sessionState.savedMeta.accountEmail.trim() }
                    .ifEmpty { currentUser?.userId?.trim().orEmpty() }
                SettingsScreen(
                    deviceChecks = sessionController.deviceChecks,
                    settings = settings,
                    userName = displayName,
                    userSubtitle = "${userRoleOrAccount} · ${currentUser?.serverBaseUrl.orEmpty()}",
                    userInitials = initials,
                    userProfile = sessionState.userProfile,
                    streamState = sessionState.streamState,
                    syncSeq = sessionState.syncSeq,
                    appVersionName = appVersionName,
                    appUpdate = updateUi.takeIf { updater.enabled },
                    onCheckUpdate = updater::check,
                    onDownloadUpdate = updater::download,
                    onInstallUpdate = updater::install,
                    onCancelUpdate = updater::cancel,
                    isMeetingCameraActive = roomState.isRealMeetingActive && roomState.camEnabled,
                    isMeetingMicActive = roomState.isRealMeetingActive && roomState.micEnabled,
                    e2eeSessionActive = roomState.isRealMeetingActive && roomState.e2eeEnabled,
                    activeMeetingCode = roomState.meetingCode.takeIf { roomState.isRealMeetingActive && it.isNotBlank() },
                    onSelectAppearance = settingsStore::setAppearanceMode,
                    onSelectVisualEffect = settingsStore::setVisualEffectMode,
                    onToggleBackgroundIdlePowerSave = settingsStore::setBackgroundIdlePowerSave,
                    onPreviewPanelOpacityDelta = settingsStore::previewPanelOpacityDelta,
                    onCommitPanelOpacityDelta = settingsStore::setPanelOpacityDelta,
                    onSelectLanguage = onSelectLanguage,
                    onSetMeetingKey = sessionController::setMeetingKey,
                    onUpdateSettings = settingsStore::update,
                    onSelectCodec = { pref ->
                        settingsStore.setCodecPreference(pref)
                        meetingEngine.updateCodecPreference(pref)
                    },
                    onSelectAudioRoute = { route ->
                        settingsStore.setAudioRoute(route)
                        meetingEngine.applyAudioRoute(route)
                    },
                    recentDiagnosticEvents = DiagnosticEventRingBuffer.formatLines(10),
                    onExportDiagnostics = exportDiagnosticsCallback,
                    onCopyDiagnosticSummary = copyDiagnosticSummaryCallback,
                    onUpdateProfile = sessionController::updateMyProfile,
                    canChangePassword = sessionState.isAuthenticated && sessionState.currentUser?.effectiveIsGuest != true,
                    onChangePassword = sessionController::updateMyPassword,
                    biometricProtected = sessionState.biometricProtected,
                    biometricDeviceReady = sessionState.biometricDeviceReady,
                    biometricStrongCrypto = sessionState.biometricStrongCrypto,
                    biometricCanEnable = sessionState.isAuthenticated &&
                        sessionState.currentUser?.effectiveIsGuest != true &&
                        sessionState.savedMeta.rememberAccount,
                    onToggleBiometric = { enable, onFinished ->
                        sessionController.setBiometricProtectionEnabled(
                            activity = context.findActivity(),
                            enable = enable,
                            onFinished = onFinished
                        )
                    },
                    logoutRequiresTwoOptionSheet = sessionState.biometricLogoutMode == AuthRequestPolicyNative.BIO_LOGOUT_TWO_OPTION_SHEET,
                    onLogoutChoice = sessionController::logoutWithChoice,
                    onLogout = sessionController::logout,
                    aiAssistantApiKey = aiAssistantApiKey,
                    onUpdateAiAssistantApiKey = sessionController::setAiAssistantApiKey,
                    aiProbeResult = aiProbeResult,
                    aiApiKeyPersisted = aiApiKeyPersisted,
                    onProbeAiConnection = probeAiConnectionCallback,
                    aiVoiceApiKey = aiVoiceApiKey,
                    onUpdateAiVoiceApiKey = sessionController::setAiVoiceApiKey,
                    aiVoiceProbeResult = aiVoiceProbeResult,
                    onProbeAiVoiceConnection = probeAiVoiceConnectionCallback,
                    onSelectAiProfile = sessionController::selectAiProfile,
                    onCreateAiProfile = sessionController::createAiProfile,
                    onDeleteAiProfile = sessionController::deleteAiProfile,
                    onChangeAiKeyStoragePolicy = sessionController::changeAiKeyStoragePolicy,
                    onUpdateActiveAiProfile = sessionController::updateActiveAiProfile,
                    aiHasSavedKey = aiApiKeyPersisted || aiAssistantApiKey.isNotBlank(),
                    onSaveAiApiKey = sessionController::setAiAssistantApiKey,
                    onClearAiApiKey = sessionController::clearAiAssistantApiKey,
                    onProbeAiConfig = probeAiWithDraftCallback,
                    onDuplicateAiProfile = { sourceId -> sessionController.duplicateAiProfile(sourceId) },
                    onClearSavedAiHistory = sessionController::clearSavedAiChatHistory,
                    onResetAiAdvancedDefaults = sessionController::resetActiveAiProfileAdvancedDefaults,
                    aiVoiceHasSavedKey = aiSpeechApiKeyPersisted || aiVoiceApiKey.isNotBlank(),
                    aiSpeechApiKeyPersisted = aiSpeechApiKeyPersisted,
                    onSetAiSpeechSourceMode = sessionController::setAiSpeechSourceMode,
                    onSelectAiSpeechProfile = sessionController::selectAiSpeechProfile,
                    onCreateAiSpeechProfile = sessionController::createAiSpeechProfile,
                    onDuplicateAiSpeechProfile = { sourceId -> sessionController.duplicateAiSpeechProfile(sourceId) },
                    onDeleteAiSpeechProfile = sessionController::deleteAiSpeechProfile,
                    onSaveAiSpeechProfile = sessionController::saveAiSpeechProfile,
                    onSaveAiSpeechKey = sessionController::setAiVoiceApiKey,
                    onClearAiSpeechKey = sessionController::clearAiVoiceApiKey,
                    onChangeAiSpeechKeyStoragePolicy = sessionController::changeAiSpeechKeyStoragePolicy,
                    onProbeAiSpeechConfig = probeAiVoiceWithDraftCallback,
                    onSetAiVadConfig = sessionController::setAiVadConfig,
                    onSetAiVoiceLanguageAndPrompt = sessionController::setAiVoiceLanguageAndPrompt,
                    onResetAiSpeechAdvancedDefaults = sessionController::resetSpeechAdvancedDefaults,
                    onSetAiChatMode = sessionController::setAiChatMode,
                    onSetAiCaptionDisplayMode = sessionController::setAiCaptionDisplayMode,
                    onSetAiTranslationConfig = sessionController::setAiTranslationConfig,
                    onResetAiTranslationAdvancedDefaults = sessionController::resetTranslationAdvancedDefaults,
                    mediaEffectsState = mediaEffectsState,
                    onSelectAudioDenoiseMode = { mode ->
                        meetingEngine.ensureMediaEffectsBound()
                        meetingEngine.mediaEffectsController.setAudioDenoiseMode(mode)
                    },
                    onToggleMediaPluginActive = { pluginId, active ->
                        meetingEngine.ensureMediaEffectsBound()
                        meetingEngine.mediaEffectsController.setPluginActive(pluginId, active)
                    },
                    onImportChvpack = { path ->
                        meetingEngine.ensureMediaEffectsBound()
                        meetingEngine.mediaEffectsController.importChvpackAsync(path)
                    },
                    onRefreshMediaPluginCatalog = {
                        meetingEngine.ensureMediaEffectsBound()
                        meetingEngine.mediaEffectsController.refreshCatalog()
                    },
                    onRefreshMediaAudioDiagnostics = {
                        meetingEngine.ensureMediaEffectsBound()
                        meetingEngine.mediaEffectsController.refreshAudioDiagnostics()
                    },
                    onOpenVideoEffectsSheet = {
                        meetingEngine.ensureMediaEffectsBound()
                        showSettingsVideoEffects = true
                    },
                    onEnsureMediaEffectsBound = meetingEngine::ensureMediaEffectsBound,
                    onAcquirePreviewVideoSource = meetingEngine::acquireSettingsPreviewVideoSource,
                    onReleasePreviewVideoSource = meetingEngine::releaseSettingsPreviewVideoSource,
                    suppressInlineCameraPreview = showSettingsVideoEffects,
                    activeWorkspaceMode = activeWorkspaceMode,
                    needsWorkspaceModeRestart = needsWorkspaceModeRestart,
                    onSelectWorkspaceMode = settingsStore::setConfiguredWorkspaceMode,
                    onRestartForWorkspaceMode = {
                        sessionController.restartApplicationForWorkspaceMode(
                            context.findActivity() ?: context
                        )
                    },
                    onReturnToWorkspaceRoot = if (isChannelWorkspaceActive) {
                        {
                            if (!navController.popBackStack(Routes.Home, inclusive = false)) {
                                navigateHomeOnce()
                            }
                        }
                    } else null,
                    navRequest = settingsNavRequest,
                    onConsumeNavRequest = { settingsNavRequest = null },
                    onSubPageActiveChanged = { settingsInSubPage = it },
                    dndPermissionGranted = dndPermissionGranted,
                    onRequestDndPermission = requestDndPermission,
                    onNavigateBackToCaller = {
                        val target = settingsReturnTarget
                        settingsReturnTarget = null
                        when (target) {
                            SettingsReturnTarget.LobbyAssistant -> {
                                reopenLobbyAssistantNonce = System.nanoTime()
                                if (!navController.popBackStack(Routes.Home, inclusive = false)) {
                                    navController.navigate(Routes.Home) {
                                        popUpTo(Routes.Home) { saveState = true }
                                        launchSingleTop = true
                                        restoreState = true
                                    }
                                }
                            }
                            SettingsReturnTarget.MeetingAssistant -> {
                                reopenMeetingAssistantNonce = System.nanoTime()
                                if (!navController.popBackStack(Routes.Meeting, inclusive = false) &&
                                    meetingEngine.uiState.value.hasActiveMeeting
                                ) {
                                    navigateMeetingOnce()
                                }
                            }
                            null -> Unit
                        }
                    },
                    bottomBarPadding = navBarInset
                )
                if (showSettingsVideoEffects) {
                    val effectsStrings = rememberMeetingVideoEffectsStrings()
                    val inMeetingCamActive = roomState.isRealMeetingActive && roomState.camEnabled
                    var hasSettingsCamPerm by remember {
                        mutableStateOf(
                            context.checkSelfPermission(Manifest.permission.CAMERA) ==
                                PackageManager.PERMISSION_GRANTED
                        )
                    }
                    val settingsCamPermLauncher = rememberLauncherForActivityResult(
                        ActivityResultContracts.RequestPermission()
                    ) { granted ->
                        hasSettingsCamPerm = granted
                    }
                    val latestSettingsEffectsCfg by rememberUpdatedState(mediaEffectsState.videoConfig)
                    var savedFullConfigForCompare by remember { mutableStateOf<VideoEffectConfigUi?>(null) }
                    var savedMeetingBeautyReshapeForCompare by remember {
                        mutableStateOf<Pair<SkinBeautyConfigUi, FaceReshapeConfigUi>?>(null)
                    }
                    VideoEffectsBottomSheet(
                        effectsState = mediaEffectsState,
                        onDismiss = { showSettingsVideoEffects = false },
                        onSelectBgPreset = { preset ->
                            meetingEngine.mediaEffectsController.selectVirtualBackgroundPreset(preset)
                        },
                        onAddCustomBgImage = { path ->
                            meetingEngine.mediaEffectsController.addCustomVirtualBackground(path)
                        },
                        onRemoveCustomBgImage = { presetId ->
                            meetingEngine.mediaEffectsController.removeCustomVirtualBackground(presetId)
                        },
                        onUpdateVideoConfig = { cfg ->
                            meetingEngine.mediaEffectsController.setVideoEffectConfig(cfg)
                        },
                        onResetBeauty = {
                            meetingEngine.mediaEffectsController.resetBeauty()
                        },
                        onResetReshape = {
                            meetingEngine.mediaEffectsController.resetReshape()
                        },
                        onResetAll = {
                            meetingEngine.mediaEffectsController.resetAllVideoEffects()
                        },
                        onTogglePluginActive = { pluginId, active ->
                            meetingEngine.mediaEffectsController.setPluginActive(pluginId, active)
                        },
                        onRefreshCatalog = {
                            meetingEngine.mediaEffectsController.refreshCatalog()
                        },
                        onImportChvpack = { path ->
                            meetingEngine.mediaEffectsController.importChvpackAsync(path)
                        },
                        onLoadPluginSchema = { pluginId ->
                            meetingEngine.mediaEffectsController.loadSchema(pluginId)
                        },
                        onApplyPluginParams = { pluginId, paramsJson ->
                            meetingEngine.mediaEffectsController.updateExternalPluginParamsJson(pluginId, paramsJson)
                        },
                        strings = effectsStrings,
                        initialTabIndex = 1,
                        isInMeeting = inMeetingCamActive,
                        onCompareOriginalChanged = { comparing ->
                            if (inMeetingCamActive) {
                                if (comparing) {
                                    if (savedMeetingBeautyReshapeForCompare == null) {
                                        val cur = latestSettingsEffectsCfg
                                        savedMeetingBeautyReshapeForCompare = cur.beauty to cur.reshape
                                        meetingEngine.mediaEffectsController.setVideoEffectConfig(
                                            cur.copy(
                                                beauty = cur.beauty.copy(enabled = false),
                                                reshape = cur.reshape.copy(enabled = false)
                                            )
                                        )
                                    }
                                } else {
                                    val saved = savedMeetingBeautyReshapeForCompare
                                    if (saved != null) {
                                        savedMeetingBeautyReshapeForCompare = null
                                        val cur = latestSettingsEffectsCfg
                                        meetingEngine.mediaEffectsController.setVideoEffectConfig(
                                            cur.copy(
                                                beauty = saved.first,
                                                reshape = saved.second
                                            )
                                        )
                                    }
                                }
                            } else {
                                if (comparing) {
                                    if (savedFullConfigForCompare == null) {
                                        savedFullConfigForCompare = latestSettingsEffectsCfg
                                        meetingEngine.mediaEffectsController.setVideoEffectConfig(VideoEffectConfigUi())
                                    }
                                } else {
                                    val saved = savedFullConfigForCompare
                                    if (saved != null) {
                                        savedFullConfigForCompare = null
                                        meetingEngine.mediaEffectsController.setVideoEffectConfig(saved)
                                    }
                                }
                            }
                        },
                        onRefreshVideoDiagnostics = {
                            meetingEngine.mediaEffectsController.getVideoEffectDiagnosticsJson()
                        },
                        onRetryVisionPackDownload = {
                            meetingEngine.mediaEffectsController.triggerVisionPackDownload()
                        },
                        previewContent = {
                            when {
                                inMeetingCamActive -> {
                                    NativeVideoSurfaceView(
                                        trackKey = MeetingRoomEngine.LOCAL_CAMERA_KEY,
                                        cameraPreviewGeometry = roomState.localCameraGeometry,
                                        mirrorHorizontal = settings.camMirror && roomState.frontCamera,
                                        onSurfaceAvailable = meetingEngine::attachVideoSurface,
                                        onSurfaceResized = meetingEngine::resizeVideoSurface,
                                        onSurfaceDestroyed = meetingEngine::detachVideoSurface,
                                        modifier = Modifier.fillMaxSize()
                                    )
                                    Box(
                                        modifier = Modifier
                                            .align(Alignment.TopEnd)
                                            .windowInsetsPadding(WindowInsets.statusBars)
                                            .padding(end = 12.dp, top = 8.dp)
                                    ) {
                                        IconButton(
                                            onClick = meetingEngine::switchCamera,
                                            modifier = Modifier
                                                .size(36.dp)
                                                .clip(CircleShape)
                                                .background(ComposeColor(0x990F172A))
                                        ) {
                                            Icon(
                                                imageVector = Icons.Rounded.Cameraswitch,
                                                contentDescription = tr(com.cohavora.feature.meeting.S.meeting_switch_camera_desc),
                                                tint = ComposeColor.White,
                                                modifier = Modifier.size(20.dp)
                                            )
                                        }
                                    }
                                }
                                hasSettingsCamPerm -> {
                                    SettingsCameraPreviewView(
                                        mirror = settings.camMirror,
                                        frontCamera = settings.preferFrontCamera,
                                        preset = settings.cameraVideoPreset,
                                        acquireVideoSource = meetingEngine::acquireSettingsPreviewVideoSource,
                                        releaseVideoSource = meetingEngine::releaseSettingsPreviewVideoSource,
                                        modifier = Modifier.fillMaxSize()
                                    )
                                    Box(
                                        modifier = Modifier
                                            .align(Alignment.TopEnd)
                                            .windowInsetsPadding(WindowInsets.statusBars)
                                            .padding(end = 12.dp, top = 8.dp)
                                    ) {
                                        IconButton(
                                            onClick = {
                                                settingsStore.update {
                                                    it.copy(preferFrontCamera = !it.preferFrontCamera)
                                                }
                                            },
                                            modifier = Modifier
                                                .size(36.dp)
                                                .clip(CircleShape)
                                                .background(ComposeColor(0x990F172A))
                                        ) {
                                            Icon(
                                                imageVector = Icons.Rounded.Cameraswitch,
                                                contentDescription = tr(com.cohavora.feature.meeting.S.meeting_switch_camera_desc),
                                                tint = ComposeColor.White,
                                                modifier = Modifier.size(20.dp)
                                            )
                                        }
                                    }
                                }
                                else -> {
                                    Column(
                                        modifier = Modifier
                                            .align(Alignment.Center)
                                            .padding(16.dp),
                                        horizontalAlignment = Alignment.CenterHorizontally,
                                        verticalArrangement = Arrangement.spacedBy(10.dp)
                                    ) {
                                        Text(
                                            text = effectsStrings.previewCameraOffHint ?: "Camera is off",
                                            color = ComposeColor(0xFFE2E8F0),
                                            fontSize = 13.5.sp,
                                            fontWeight = FontWeight.Medium
                                        )
                                        CohavoraPrimaryButton(
                                            text = effectsStrings.previewEnableCameraBtn ?: "Enable Camera Preview",
                                            height = 38.dp,
                                            onClick = {
                                                settingsCamPermLauncher.launch(Manifest.permission.CAMERA)
                                            }
                                        )
                                    }
                                }
                            }
                        }
                    )
                }
            }
        }
        }
        }

        AnimatedVisibility(
            visible = !isChannelWorkspaceActive && !useNavRail && currentMainTab != null && !(currentRoute == Routes.Settings && settingsInSubPage),
            enter = fadeIn(tween(200, delayMillis = 60, easing = FastOutSlowInEasing)) +
                slideInVertically(
                    initialOffsetY = { it / 2 },
                    animationSpec = tween(220, delayMillis = 60, easing = FastOutSlowInEasing)
                ),
            exit = fadeOut(tween(120, easing = FastOutLinearInEasing)) +
                slideOutVertically(
                    targetOffsetY = { it / 2 },
                    animationSpec = tween(140, easing = FastOutLinearInEasing)
                ),
            modifier = Modifier.align(Alignment.BottomCenter)
        ) {
            FloatingGlassNavBar(
                currentTab = currentMainTab ?: lastMainTab,
                showMeetingTab = rootRoom.hasActiveMeeting,
                showContactsTab = !rootSession.isGuestSession,
                contactsBadgeCount = rootSession.pendingContactRequestCount,
                settingsRestartPending = needsWorkspaceModeRestart,
                onSelectTab = onSelectMainTab
            )
        }

        CallOverlay(
            incomingCall = rootSession.incomingCall,
            outgoingCall = rootSession.outgoingCall,
            onAcceptIncoming = sessionController::acceptIncomingCall,
            onRejectIncoming = sessionController::rejectIncomingCall,
            onCancelOutgoing = sessionController::cancelOutgoingCall,
            inForeground = appInForeground,
            modifier = Modifier.align(Alignment.TopCenter)
        )

        if (rootSession.isAuthenticated && rootSession.showBiometricEnrollDialog) {
            AlertDialog(
                onDismissRequest = sessionController::dismissBiometricEnrollPrompt,
                title = {
                    Text(
                        text = tr(S.app_biometric_enroll_title),
                        fontWeight = FontWeight.Bold,
                        fontSize = 17.sp
                    )
                },
                text = {
                    Text(
                        text = tr(S.app_biometric_enroll_body),
                        fontSize = 14.sp
                    )
                },
                confirmButton = {
                    TextButton(
                        onClick = {
                            val act = context.findActivity()
                            if (act != null) {
                                sessionController.confirmBiometricEnrollPrompt(act)
                            } else {
                                sessionController.dismissBiometricEnrollPrompt()
                            }
                        }
                    ) {
                        Text(tr(S.app_biometric_enroll_confirm), fontWeight = FontWeight.Bold)
                    }
                },
                dismissButton = {
                    TextButton(onClick = sessionController::dismissBiometricEnrollPrompt) {
                        Text(tr(S.app_biometric_enroll_dismiss))
                    }
                }
            )
        }

        rootSession.meetingEndedNotice?.let { notice ->
            AlertDialog(
                onDismissRequest = sessionController::dismissMeetingEndedNotice,
                title = {
                    Text(
                        text = notice.title,
                        fontWeight = FontWeight.Bold,
                        fontSize = 17.sp
                    )
                },
                text = {
                    Text(
                        text = notice.message,
                        fontSize = 14.sp
                    )
                },
                confirmButton = {
                    TextButton(onClick = sessionController::dismissMeetingEndedNotice) {
                        Text(tr(S.app_ok))
                    }
                }
            )
        }
    }
}

private data class PendingDiagnosticsSnapshot(
    val settings: AppSettingsState,
    val room: MeetingRoomUiState,
    val liveTicker: MeetingLiveTickerUi?,
    val rendererMetrics: VideoRendererMetrics,
    val share: ScreenShareSessionState,
    val events: List<DiagnosticEvent>,
    val crashEvidence: List<CrashEvidenceRecord>,
    val generatedAtMs: Long,
    val frameTraceJson: String?,
)

private tailrec fun Context.findActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findActivity()
    else -> null
}
