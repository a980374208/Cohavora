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
import android.provider.OpenableColumns
import android.util.Rational
import android.view.WindowManager
import android.webkit.MimeTypeMap
import android.widget.Toast
import androidx.core.content.FileProvider
import com.cohavora.core.model.ChatMessageUi
import com.cohavora.kernel.ChatAttachmentNative
import java.io.ByteArrayOutputStream
import java.io.File
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.contract.ActivityResultContracts
import androidx.activity.enableEdgeToEdge
import androidx.annotation.RequiresApi
import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.FastOutLinearInEasing
import androidx.compose.animation.core.FastOutSlowInEasing
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.scaleIn
import androidx.compose.animation.scaleOut
import androidx.compose.animation.slideInVertically
import androidx.compose.animation.slideOutVertically
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import androidx.navigation.compose.NavHost
import androidx.navigation.compose.composable
import androidx.navigation.compose.currentBackStackEntryAsState
import androidx.navigation.compose.rememberNavController
import com.cohavora.core.designsystem.CohavoraTheme
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.FloatingGlassNavBar
import com.cohavora.core.designsystem.LocalAppLanguage
import com.cohavora.core.designsystem.MainNavTab
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.paletteFor
import com.cohavora.core.designsystem.tr
import com.cohavora.core.kernel.KernelInfoProvider
import com.cohavora.core.media.AndroidDiagnosticsExporter
import com.cohavora.core.media.AnnotationSyncBus
import com.cohavora.core.media.DiagnosticEventRingBuffer
import com.cohavora.core.media.MeetingRoomEngine
import com.cohavora.core.media.SurfaceVideoCodecEncoder
import com.cohavora.core.model.AppLanguage
import com.cohavora.core.model.AppLocale
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.CallMediaType
import com.cohavora.core.model.MeetingPipPolicy
import com.cohavora.core.model.VideoFrameSize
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
import com.cohavora.feature.settings.AiSubTab
import com.cohavora.feature.settings.SettingsNavRequest
import com.cohavora.feature.settings.SettingsPage
import com.cohavora.feature.settings.SettingsScreen
import com.cohavora.feature.share.ShareScreen
import com.cohavora.feature.whiteboard.WhiteboardScreen
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

private object Routes {
    const val Login = "login"
    const val Home = "home"
    const val Contacts = "contacts"
    const val Meeting = "meeting"
    const val Share = "share"
    const val Whiteboard = "whiteboard"
    const val Annotation = "annotation"
    const val Settings = "settings"
}

class MainActivity : ComponentActivity() {
    private val inPipModeState = mutableStateOf(false)
    private val pipLeaveTriggerState = mutableStateOf(0)
    private val openMeetingTriggerState = mutableStateOf(0)
    private val systemLocaleState = mutableStateOf(AppLocale.currentSystemLocale())
    private val pipEligibleState = AtomicBoolean(false)
    private val pipMicEnabledState = AtomicBoolean(false)
    private val pipShareSizeState = AtomicReference<VideoFrameSize?>(null)
    private var meetingEngineRef: MeetingRoomEngine? = null
    private var sessionControllerRef: AppSessionController? = null
    private var orientationController: MeetingOrientationController? = null
    private var automationWsHost: AutomationWsHost? = null

    private val pipActionReceiver = object : BroadcastReceiver() {
        override fun onReceive(context: Context?, intent: Intent?) {
            when (intent?.action) {
                ACTION_PIP_TOGGLE_MIC -> {
                    val engine = meetingEngineRef ?: return
                    val currentMic = engine.uiState.value.micEnabled
                    engine.setMicrophone(!currentMic)
                }
                ACTION_PIP_LEAVE -> {
                    sessionControllerRef?.leaveActiveMeeting()
                    pipLeaveTriggerState.value += 1
                }
            }
        }
    }

    @SuppressLint("UnspecifiedRegisterReceiverFlag")
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        val app = application as CohavoraApplication
        val settingsStore = app.settingsStore
        val meetingEngine = app.meetingEngine
        val sessionController = app.sessionController
        meetingEngineRef = meetingEngine
        meetingEngine.setRemoteControlWindowFocused(hasWindowFocus())
        sessionControllerRef = sessionController
        maybeStartAutomationWs(intent)
        val orientationCtrl = MeetingOrientationController(this)
        orientationController = orientationCtrl
        inPipModeState.value = Build.VERSION.SDK_INT >= Build.VERSION_CODES.N && isInPictureInPictureMode
        if (intent?.action == ScreenShareForegroundService.ACTION_OPEN_MEETING) {
            openMeetingTriggerState.value += 1
        }

        val filter = IntentFilter().apply {
            addAction(ACTION_PIP_TOGGLE_MIC)
            addAction(ACTION_PIP_LEAVE)
        }
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU) {
            registerReceiver(pipActionReceiver, filter, Context.RECEIVER_NOT_EXPORTED)
        } else {
            registerReceiver(pipActionReceiver, filter)
        }

        setContent {
            val settings by settingsStore.state.collectAsState()
            val palette = paletteFor(settings.appearanceMode)
            val systemLocale = systemLocaleState.value
            val effectiveLanguage = AppLocale.resolveEffectiveLanguage(settings.appLanguage, systemLocale)
            val effectiveLocale = AppLocale.localeFor(settings.appLanguage, systemLocale)
            AppLocale.setSelectedLanguage(settings.appLanguage)
            val localizedContext = remember(effectiveLocale) {
                AppLocale.localizedContext(this@MainActivity, effectiveLocale)
            }

            LaunchedEffect(palette.isDark) {
                val style = if (palette.isDark) {
                    SystemBarStyle.dark(Color.TRANSPARENT)
                } else {
                    SystemBarStyle.light(Color.TRANSPARENT, Color.TRANSPARENT)
                }
                enableEdgeToEdge(statusBarStyle = style, navigationBarStyle = style)
            }

            CompositionLocalProvider(
                LocalContext provides localizedContext,
                LocalConfiguration provides localizedContext.resources.configuration,
                LocalAppLanguage provides effectiveLanguage
            ) {
                CohavoraTheme(appearanceMode = settings.appearanceMode) {
                    CohavoraNavRoot(
                        settingsStore = settingsStore,
                        meetingEngine = meetingEngine,
                        sessionController = sessionController,
                        orientationController = orientationCtrl,
                        isInPipMode = inPipModeState.value,
                        pipLeaveTrigger = pipLeaveTriggerState.value,
                        openMeetingTrigger = openMeetingTriggerState.value,
                        onSyncPipPolicy = { eligible, micOn, shareSize -> syncPipParams(eligible, micOn, shareSize) },
                        onEnterPip = { enterMeetingPip() },
                        onSelectLanguage = { lang ->
                            settingsStore.setAppLanguage(lang)
                            AppLocale.setSelectedLanguage(lang)
                            AppLocale.syncPlatformPerAppLocale(this@MainActivity, lang)
                            app.markSyncedPlatformLanguage(lang)
                        }
                    )
                }
            }
        }
    }

    override fun onNewIntent(intent: Intent) {
        super.onNewIntent(intent)
        setIntent(intent)
        maybeStartAutomationWs(intent)
        if (intent.action == ScreenShareForegroundService.ACTION_OPEN_MEETING) {
            openMeetingTriggerState.value += 1
        }
    }

    private fun maybeStartAutomationWs(intent: Intent?) {
        if (!AutomationWsHost.isOptInBuild() || intent == null) {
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
        intent.removeExtra(AutomationWsHost.EXTRA_PORT)
        intent.removeExtra(AutomationWsHost.EXTRA_SECRET)
        intent.removeExtra(AutomationWsHost.EXTRA_READY_FILE)
        if (!hasPort || port !in 0..65535 || secret.isEmpty()) {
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
        automationWsHost?.stop()
        automationWsHost = null
        orientationController?.release()
        orientationController = null
        runCatching { unregisterReceiver(pipActionReceiver) }
        super.onDestroy()
    }

    private fun canUseSystemPip(): Boolean =
        Build.VERSION.SDK_INT >= Build.VERSION_CODES.O &&
            packageManager.hasSystemFeature(PackageManager.FEATURE_PICTURE_IN_PICTURE)

    private fun syncPipParams(eligible: Boolean, micEnabled: Boolean, shareSize: VideoFrameSize?) {
        pipEligibleState.set(eligible)
        pipMicEnabledState.set(micEnabled)
        pipShareSizeState.set(shareSize)
        if (!canUseSystemPip()) return
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            runCatching {
                setPictureInPictureParams(
                    Api26PipHelper.buildParams(
                        context = this,
                        micEnabled = micEnabled,
                        autoEnter = eligible,
                        shareSize = shareSize
                    )
                )
            }
        }
    }

    private fun enterMeetingPip(): Boolean {
        if (!canUseSystemPip()) return false
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            return runCatching {
                enterPictureInPictureMode(
                    Api26PipHelper.buildParams(
                        context = this,
                        micEnabled = pipMicEnabledState.get(),
                        autoEnter = pipEligibleState.get(),
                        shareSize = pipShareSizeState.get()
                    )
                )
            }.getOrDefault(false)
        }
        return false
    }

    @RequiresApi(Build.VERSION_CODES.O)
    private object Api26PipHelper {
        fun buildParams(
            context: Context,
            micEnabled: Boolean,
            autoEnter: Boolean,
            shareSize: VideoFrameSize?
        ): PictureInPictureParams {
            val piFlags = PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE
            val micIntent = PendingIntent.getBroadcast(
                context,
                3101,
                Intent(ACTION_PIP_TOGGLE_MIC).setPackage(context.packageName),
                piFlags
            )
            val leaveIntent = PendingIntent.getBroadcast(
                context,
                3102,
                Intent(ACTION_PIP_LEAVE).setPackage(context.packageName),
                piFlags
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
            val (wRatio, hRatio) = MeetingPipPolicy.aspectRatioForPip(
                sourceWidth = shareSize?.width ?: 0,
                sourceHeight = shareSize?.height ?: 0,
                fallbackLandscape = true
            )
            val builder = PictureInPictureParams.Builder()
                .setAspectRatio(Rational(wRatio, hRatio))
                .setActions(
                    listOf(
                        RemoteAction(micIcon, micTitle, micTitle, micIntent),
                        RemoteAction(
                            leaveIcon,
                            AppStrings.get(S.app_pip_leave),
                            AppStrings.get(S.app_pip_leave_desc),
                            leaveIntent
                        )
                    )
                )
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.S) {
                builder.setAutoEnterEnabled(autoEnter)
                builder.setSeamlessResizeEnabled(true)
            }
            return builder.build()
        }
    }

    private companion object {
        const val ACTION_PIP_TOGGLE_MIC = "com.cohavora.android.action.PIP_TOGGLE_MIC"
        const val ACTION_PIP_LEAVE = "com.cohavora.android.action.PIP_LEAVE"
    }
}

@Composable
private fun CohavoraNavRoot(
    settingsStore: AppSettingsStore,
    meetingEngine: MeetingRoomEngine,
    sessionController: AppSessionController,
    orientationController: MeetingOrientationController,
    isInPipMode: Boolean,
    pipLeaveTrigger: Int,
    openMeetingTrigger: Int,
    onSyncPipPolicy: (eligible: Boolean, micEnabled: Boolean, shareSize: VideoFrameSize?) -> Unit,
    onEnterPip: () -> Unit,
    onSelectLanguage: (AppLanguage) -> Unit = {}
) {
    val context = LocalContext.current
    val app = context.applicationContext as CohavoraApplication
    val navController = rememberNavController()
    val settings by settingsStore.state.collectAsState()
    val appInForeground by app.appInForeground.collectAsState()
    val shareFloatingDockState by app.shareFloatingDockState.collectAsState()
    val sessionState by sessionController.uiState.collectAsState()
    val aiAssistantApiKey by sessionController.aiAssistantApiKey.collectAsState()
    val roomState by meetingEngine.uiState.collectAsState()
    val shareState by meetingEngine.screenShareState.collectAsState()
    val wbState by meetingEngine.whiteboardState.collectAsState()
    val overlayRunning by AnnotationSyncBus.overlayRunning.collectAsState()
    val backStack by navController.currentBackStackEntryAsState()
    val currentRoute = backStack?.destination?.route ?: Routes.Login
    var settingsNavRequest by remember { mutableStateOf<SettingsNavRequest?>(null) }
    var settingsInSubPage by remember { mutableStateOf(false) }
    var projectionDialogPending by remember { mutableStateOf(false) }
    val pendingStartupPerms by meetingEngine.pendingStartupPermissions.collectAsState()
    var startupPermissionDialogPending by remember { mutableStateOf(false) }
    var inFlightStartupPermEpoch by remember { mutableLongStateOf(0L) }
    var handledStartupPermEpoch by remember { mutableLongStateOf(0L) }
    val startupPermLauncher = rememberLauncherForActivityResult(
        ActivityResultContracts.RequestMultiplePermissions()
    ) { results ->
        startupPermissionDialogPending = false
        val epoch = inFlightStartupPermEpoch
        inFlightStartupPermEpoch = 0L
        if (epoch > 0L) {
            val micGranted = context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED ||
                (results[Manifest.permission.RECORD_AUDIO] == true)
            val camGranted = context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED ||
                (results[Manifest.permission.CAMERA] == true)
            meetingEngine.resolveStartupPermissions(epoch, micGranted, camGranted)
        }
    }
    LaunchedEffect(pendingStartupPerms) {
        val req = pendingStartupPerms
        if (req == null) {
            if (inFlightStartupPermEpoch == 0L) {
                startupPermissionDialogPending = false
            }
            return@LaunchedEffect
        }
        if (req.sessionGeneration == handledStartupPermEpoch) return@LaunchedEffect
        handledStartupPermEpoch = req.sessionGeneration
        val toRequest = buildList {
            if (req.requestMic &&
                context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) != PackageManager.PERMISSION_GRANTED
            ) {
                add(Manifest.permission.RECORD_AUDIO)
            }
            if (req.requestCamera &&
                context.checkSelfPermission(Manifest.permission.CAMERA) != PackageManager.PERMISSION_GRANTED
            ) {
                add(Manifest.permission.CAMERA)
            }
        }
        if (toRequest.isEmpty()) {
            startupPermissionDialogPending = false
            inFlightStartupPermEpoch = 0L
            meetingEngine.resolveStartupPermissions(
                sessionGeneration = req.sessionGeneration,
                micGranted = context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED,
                camGranted = context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED
            )
        } else {
            inFlightStartupPermEpoch = req.sessionGeneration
            startupPermissionDialogPending = true
            runCatching {
                startupPermLauncher.launch(toRequest.toTypedArray())
            }.onFailure {
                startupPermissionDialogPending = false
                inFlightStartupPermEpoch = 0L
                meetingEngine.resolveStartupPermissions(
                    sessionGeneration = req.sessionGeneration,
                    micGranted = context.checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED,
                    camGranted = context.checkSelfPermission(Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED
                )
            }
        }
    }
    var sawActiveShare by remember { mutableStateOf(false) }
    val overlayPermissionGranted = remember(appInForeground, currentRoute) {
        OverlayAnnotationContract.canDrawOverlays(context)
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
        hasActiveMeeting = roomState.hasActiveMeeting,
        isAlreadyInPip = isInPipMode,
        systemDialogPending = projectionDialogPending || startupPermissionDialogPending,
        isLocalScreenSharing = shareState.active
    )
    LaunchedEffect(pipEligible, roomState.micEnabled, roomState.activeScreenShareSize, effectiveLanguage, settings.appLanguage) {
        onSyncPipPolicy(pipEligible, roomState.micEnabled, roomState.activeScreenShareSize)
    }
    LaunchedEffect(currentRoute, isInPipMode) {
        if (currentRoute != Routes.Settings) {
            settingsInSubPage = false
        }
        val isLand = context.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
        orientationController.setActive(
            active = currentRoute == Routes.Meeting,
            currentlyLandscape = isLand,
            inPipMode = isInPipMode
        )
        sessionController.updateMeetingVideoRouteVisible(
            isInPipMode || currentRoute == Routes.Meeting || currentRoute == Routes.Share
        )
    }
    val appVersionName = remember(context) {
        runCatching {
            context.packageManager.getPackageInfo(context.packageName, 0).versionName
        }.getOrNull().orEmpty().ifBlank { "1.0.0" }
    }
    val exportScope = rememberCoroutineScope()
    val updater = remember(context, meetingEngine, exportScope) {
        AndroidUpdateController(context.applicationContext, exportScope) {
            !meetingEngine.uiState.value.hasActiveMeeting
        }
    }
    val updateUi by updater.ui.collectAsState()
    DisposableEffect(updater) { onDispose { updater.cancel() } }
    val saveDiagnostics = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("application/json")) { uri ->
        if (uri != null) {
            val savedSettings = settings
            val savedRoom = meetingEngine.uiState.value
            val savedLiveTicker = meetingEngine.liveTicker.value
            val savedRendererMetrics = meetingEngine.rendererMetrics.value
            val savedShare = shareState
            exportScope.launch {
                val saved = withContext(Dispatchers.IO) {
                    runCatching {
                        val kernel = KernelInfoProvider.probe()
                        val enc = SurfaceVideoCodecEncoder.probeHardwareAvcName()
                        val report = AndroidDiagnosticsExporter.buildRedactedJsonReport(
                            appVersion = appVersionName,
                            abiInfo = kernel.abiTag,
                            kernelLoaded = kernel.loaded,
                            e2eeAvailable = kernel.e2eeAvailable,
                            encoderPreference = "${kernel.encoderPreference} ($enc)",
                            settings = savedSettings,
                            roomState = savedRoom,
                            shareState = savedShare,
                            liveTicker = savedLiveTicker,
                            rendererMetrics = savedRendererMetrics
                        )
                        val stream = checkNotNull(context.contentResolver.openOutputStream(uri))
                        stream.bufferedWriter(Charsets.UTF_8).use { it.write(report.text) }
                        runCatching { AndroidDiagnosticsExporter.exportToCache(context, report) }
                    }.isSuccess
                }
                if (saved) DiagnosticEventRingBuffer.record("Diag", "INFO", "exported redacted report")
                val message = AppStrings.get(if (saved) S.app_diag_saved else S.app_diag_save_failed)
                Toast.makeText(context, message, Toast.LENGTH_SHORT).show()
            }
        }
    }
    val exportDiagnosticsCallback: () -> String? = {
        runCatching {
            saveDiagnostics.launch("cohavora-diagnostics.json")
            AppStrings.get(S.app_diag_picker_opened)
        }.getOrDefault(AppStrings.get(S.app_export_picker_failed))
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
                runCatching {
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
            runCatching {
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
                runCatching {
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
    var pendingSaveAttachment by remember { mutableStateOf<ChatMessageUi?>(null) }
    val saveAttachmentLauncher = rememberLauncherForActivityResult(ActivityResultContracts.CreateDocument("*/*")) { uri ->
        val item = pendingSaveAttachment
        pendingSaveAttachment = null
        if (uri == null || item == null || item.localFilePath.isBlank()) return@rememberLauncherForActivityResult
        exportScope.launch {
            val saved = withContext(Dispatchers.IO) {
                runCatching {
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
    val pickAttachmentLauncher = rememberLauncherForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri == null) return@rememberLauncherForActivityResult
        exportScope.launch {
            val loaded = withContext(Dispatchers.IO) {
                runCatching {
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
            loaded.onSuccess { (mediaType, name, bytes) ->
                meetingEngine.sendChatAttachment(mediaType, name, bytes)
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
    val openAttachmentCallback: (ChatMessageUi) -> Unit = { item ->
        if (item.localFilePath.isBlank()) {
            Toast.makeText(context, AppStrings.get(S.app_attachment_not_ready), Toast.LENGTH_SHORT).show()
        } else {
            runCatching {
                val file = File(item.localFilePath)
                if (!file.exists()) {
                    Toast.makeText(context, AppStrings.get(S.app_attachment_cache_cleared), Toast.LENGTH_SHORT).show()
                } else {
                    val uri = FileProvider.getUriForFile(context, "${context.packageName}.fileprovider", file)
                    val ext = item.fileName.substringAfterLast('.', "").lowercase()
                    val mime = MimeTypeMap.getSingleton().getMimeTypeFromExtension(ext)
                        ?: if (item.kind == com.cohavora.core.model.ChatMessageKind.Image) "image/*" else "*/*"
                    val intent = Intent(Intent.ACTION_VIEW).apply {
                        setDataAndType(uri, mime)
                        addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
                    }
                    context.startActivity(intent)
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

    LaunchedEffect(roomState.isRealMeetingActive, roomState.meetingTitle, roomState.micEnabled, roomState.camEnabled, appInForeground, effectiveLanguage) {
        MeetingForegroundService.sync(
            context = context,
            active = roomState.isRealMeetingActive,
            title = roomState.meetingTitle
        )
    }

    LaunchedEffect(roomState.isRealMeetingActive, overlayRunning) {
        if (!roomState.isRealMeetingActive && overlayRunning) {
            OverlayAnnotationService.stop(context)
        }
    }

    LaunchedEffect(Unit) {
        meetingEngine.updateCodecPreference(settingsStore.state.value.codecPreference)
    }

    LaunchedEffect(settings.copilotAutoMinutes) {
        meetingEngine.updateCopilotAutoMinutes(settings.copilotAutoMinutes)
    }

    LaunchedEffect(settings.shareCallProtection) {
        meetingEngine.updateShareCallProtection(settings.shareCallProtection)
    }

    LaunchedEffect(shareState.active) {
        if (shareState.active) {
            sawActiveShare = true
        } else if (sawActiveShare) {
            sawActiveShare = false
            ScreenShareForegroundService.stop(context)
        }
    }

    val captureInProgress = shareState.active || shareState.starting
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

    LaunchedEffect(pipLeaveTrigger) {
        if (pipLeaveTrigger > 0 && navController.currentDestination?.route == Routes.Meeting) {
            navigateHomeOnce()
        }
    }

    LaunchedEffect(openMeetingTrigger) {
        if (openMeetingTrigger > 0 && roomState.hasActiveMeeting && navController.currentDestination?.route != Routes.Meeting) {
            navigateMeetingOnce()
        }
    }

    LaunchedEffect(sessionState.isAuthenticated) {
        val activeRoute = navController.currentDestination?.route
        if (sessionState.isAuthenticated && activeRoute == Routes.Login) {
            navigateHomeOnce()
        } else if (!sessionState.isAuthenticated && activeRoute != null && activeRoute != Routes.Login) {
            navigateLoginOnce()
        }
    }

    val currentMainTab = when (currentRoute) {
        Routes.Home -> MainNavTab.Home
        Routes.Contacts -> MainNavTab.Contacts
        Routes.Settings -> MainNavTab.Settings
        else -> null
    }

    val navBarInset = PaddingValues(bottom = 86.dp)
    val currentUser = sessionState.currentUser
    val displayName = currentUser?.displayName ?: sessionState.savedMeta.displayName
    val initials = currentUser?.initials
        ?: (displayName.firstOrNull()?.uppercaseChar()?.toString() ?: "C")
    val userRoleOrAccount = currentUser?.account?.ifBlank { currentUser.userId } ?: sessionState.savedMeta.accountEmail
    val userMeetingCode = currentUser?.userId?.ifBlank { "-" } ?: "-"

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
        )
    }
    val checkUpdatesForAssistant: ((com.cohavora.core.model.AssistantAppUpdateSnapshot) -> Unit) -> (() -> Unit)? = { finish ->
        updater.checkForAssistant(appVersionName, onComplete = finish)
    }

    Box(
        modifier = Modifier
            .fillMaxSize()
            .cohavoraSemanticsRoot()
            .background(CohavoraThemeTokens.palette.bg)
    ) {
        NavHost(
            navController = navController,
            startDestination = initialDestination,
            modifier = Modifier.fillMaxSize(),
            enterTransition = { fadeIn(tween(180, easing = FastOutSlowInEasing)) },
            exitTransition = { fadeOut(tween(130, easing = FastOutLinearInEasing)) },
            popEnterTransition = { fadeIn(tween(180, easing = FastOutSlowInEasing)) },
            popExitTransition = { fadeOut(tween(140, easing = FastOutLinearInEasing)) }
        ) {
            composable(
                route = Routes.Login,
                enterTransition = { fadeIn(tween(200, easing = FastOutSlowInEasing)) },
                exitTransition = {
                    fadeOut(tween(140, easing = FastOutLinearInEasing)) +
                        scaleOut(targetScale = 0.97f, animationSpec = tween(160, easing = FastOutSlowInEasing))
                }
            ) {
                LoginScreen(
                    savedMeta = sessionState.savedMeta,
                    hasSavedToken = sessionState.hasSavedToken,
                    authBusy = sessionState.authBusy,
                    isAuthenticated = sessionState.isAuthenticated,
                    authError = sessionState.authError,
                    kickedNotice = sessionState.kickedNotice,
                    onLogin = sessionController::login,
                    onRegister = sessionController::registerUser,
                    onResumeSavedSession = sessionController::resumeSavedSession
                )
            }

            composable(
                route = Routes.Home,
                enterTransition = {
                    if (initialState.destination.route == Routes.Login) {
                        fadeIn(tween(220, delayMillis = 50, easing = FastOutSlowInEasing)) +
                            scaleIn(initialScale = 0.985f, animationSpec = tween(240, delayMillis = 40, easing = FastOutSlowInEasing))
                    } else {
                        fadeIn(tween(160, easing = FastOutSlowInEasing))
                    }
                }
            ) {
                HomeScreen(
                    userName = displayName,
                    userRole = userRoleOrAccount,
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
                    meetings = sessionState.meetings,
                    contacts = sessionState.contacts,
                    meetingsLoading = sessionState.meetingsLoading,
                    actionBusy = sessionState.actionBusy,
                    statusMessage = sessionState.statusMessage,
                    onRefreshMeetings = sessionController::refreshMeetings,
                    onCreateImmediateMeeting = sessionController::createImmediateMeeting,
                    onJoinMeeting = sessionController::joinMeeting,
                    onBookMeeting = sessionController::bookMeeting,
                    onInspectMeeting = sessionController::refreshMeetingDetail,
                    onUpdateMeeting = sessionController::updateScheduledMeeting,
                    onCancelMeeting = sessionController::cancelScheduledMeeting,
                    onUpdateProfile = sessionController::updateMyProfile,
                    onOpenShare = { navController.navigate(Routes.Share) },
                    onClearStatusMessage = sessionController::clearStatusMessage,
                    assistantState = if (roomState.hasActiveMeeting) {
                        com.cohavora.core.model.MeetingAssistantUi()
                    } else {
                        roomState.assistant
                    },
                    aiAssistantEndpoint = settings.aiAssistantEndpoint,
                    aiAssistantModel = settings.aiAssistantModel,
                    aiAssistantApiKey = aiAssistantApiKey,
                    aiAssistantAllowActions = settings.aiAssistantAllowActions,
                    aiAssistantAllowDirectory = settings.aiAssistantAllowDirectory,
                    onOpenAiAssistantSettings = {
                        settingsNavRequest = SettingsNavRequest(
                            page = SettingsPage.AiAssistant,
                            aiSubTab = AiSubTab.Config,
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
                        val contextData = buildAssistantContext(allowDirectory)
                        meetingEngine.askLobbyAssistant(
                            endpoint = endpoint,
                            model = model,
                            key = key,
                            prompt = question,
                            allowActions = allowActions,
                            context = contextData,
                            onCheckUpdates = checkUpdatesForAssistant,
                        ) {
                            val st = sessionController.uiState.value
                            val user = st.currentUser
                            st.isAuthenticated && user != null &&
                                user.userId == accountId && user.serverBaseUrl == serverUrl
                        }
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
                    bottomBarPadding = navBarInset
                )
            }

            composable(Routes.Contacts) {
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
                MeetingScreen(
                    roomState = roomState,
                    liveTickerFlow = meetingEngine.liveTicker,
                    rendererMetricsFlow = meetingEngine.rendererMetrics,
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
                    onSendChatMessage = meetingEngine::sendChatMessage,
                    onPickChatAttachment = {
                        runCatching { pickAttachmentLauncher.launch(arrayOf("*/*")) }
                            .onFailure {
                                Toast.makeText(
                                    context,
                                    AppStrings.get(S.app_attachment_picker_failed),
                                    Toast.LENGTH_SHORT
                                ).show()
                            }
                    },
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
                    onGenerateAiMinutes = meetingEngine::generateAiMeetingMinutes,
                    onStartDeviceCaptions = meetingEngine::startDeviceCaptions,
                    onStartRoomCaptionAgent = sessionController::startRoomCaptionAgent,
                    onStopMeetingSpeech = meetingEngine::stopMeetingSpeech,
                    aiAssistantEndpoint = settings.aiAssistantEndpoint,
                    aiAssistantModel = settings.aiAssistantModel,
                    aiAssistantApiKey = aiAssistantApiKey,
                    aiAssistantAllowActions = settings.aiAssistantAllowActions,
                    aiAssistantAllowDirectory = settings.aiAssistantAllowDirectory,
                    onAskMeetingAssistant = { id, endpoint, model, key, question, allowActions, allowDirectory ->
                        val accountState = sessionController.uiState.value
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
                        ) {
                            val currentUser = sessionController.uiState.value.currentUser
                            currentUser?.userId == accountId && currentUser?.serverBaseUrl == serverUrl
                        }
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
                    onOpenShare = { navController.navigate(Routes.Share) },
                    onOpenWhiteboard = { navController.navigate(Routes.Whiteboard) },
                    onOpenAnnotation = { navController.navigate(Routes.Annotation) },
                    onOpenSettings = { navController.navigate(Routes.Settings) },
                    shareState = shareState,
                    shareSystemAudioDefault = settings.shareSystemAudioDefault,
                    sharePrivacyShield = settings.sharePrivacyShield,
                    shareCallProtection = settings.shareCallProtection,
                    shareFloatingBar = settings.shareFloatingBar,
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
                    onUpdateSkipSharePreSheet = settingsStore::setSkipSharePreSheet,
                    onRequestOverlayPermission = {
                        runCatching {
                            context.startActivity(OverlayAnnotationContract.createOverlayPermissionIntent(context))
                        }
                    },
                    onToggleCrossAppAnnotation = {
                        if (overlayRunning) {
                            OverlayAnnotationService.stop(context)
                        } else if (OverlayAnnotationContract.canDrawOverlays(context)) {
                            OverlayAnnotationService.start(context)
                        } else {
                            runCatching {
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
                    onViewportIntentChanged = sessionController::updateMeetingViewportIntent
                )
            }

            composable(Routes.Share) {
                ShareScreen(
                    roomState = roomState,
                    liveTickerFlow = meetingEngine.liveTicker,
                    shareState = shareState,
                    overlayRunning = overlayRunning,
                    initialPrivacyShield = settings.sharePrivacyShield,
                    initialQualityMode = settings.shareQualityMode,
                    initialSystemAudio = settings.shareSystemAudioDefault,
                    onToggleMic = meetingEngine::setMicrophone,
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
                    onTogglePauseShare = {
                        meetingEngine.setScreenSharePaused(!shareState.paused)
                    },
                    onToggleShareAudio = meetingEngine::setScreenShareAudioEnabled,
                    onStopScreenShare = {
                        meetingEngine.stopScreenShare()
                        ScreenShareForegroundService.stop(context)
                    },
                    onUpdateShareQuality = meetingEngine::setScreenShareQuality,
                    onPrivacyShieldChanged = settingsStore::setSharePrivacyShield,
                    onQualityModeChanged = settingsStore::setShareQualityMode,
                    onToggleCrossAppOverlay = {
                        if (overlayRunning) {
                            OverlayAnnotationService.stop(context)
                        } else if (OverlayAnnotationContract.canDrawOverlays(context)) {
                            OverlayAnnotationService.start(context)
                        } else {
                            runCatching {
                                context.startActivity(OverlayAnnotationContract.createOverlayPermissionIntent(context))
                            }
                        }
                    },
                    onAttachSurface = meetingEngine::attachVideoSurface,
                    onResizeSurface = meetingEngine::resizeVideoSurface,
                    onDetachSurface = meetingEngine::detachVideoSurface,
                    onRequestRemoteControl = meetingEngine::requestRemoteControl,
                    onStopRemoteControl = meetingEngine::stopRemoteControl,
                    onRemoteControlTap = meetingEngine::sendRemoteControlTap,
                    onRemoteControlRightClick = meetingEngine::sendRemoteControlRightClick,
                    onRemoteControlScroll = meetingEngine::sendRemoteControlScroll,
                    onBackToMeeting = { navController.popBackStack() },
                    onOpenAnnotation = { navController.navigate(Routes.Annotation) },
                    onOpenWhiteboard = { navController.navigate(Routes.Whiteboard) }
                )
            }

            composable(Routes.Whiteboard) {
                WhiteboardScreen(
                    wbState = wbState,
                    onOpenWhiteboardSession = meetingEngine::openWhiteboardSession,
                    onSubmitStroke = meetingEngine::submitWhiteboardStroke,
                    onUndo = meetingEngine::undoWhiteboard,
                    onRedo = meetingEngine::redoWhiteboard,
                    onEraseObject = meetingEngine::eraseWhiteboardObject,
                    onClearPage = meetingEngine::clearWhiteboardPage,
                    onAddPage = meetingEngine::addWhiteboardPage,
                    onSelectPage = meetingEngine::selectWhiteboardPage,
                    onSetLocked = meetingEngine::setWhiteboardLocked,
                    onCloseWhiteboardSession = meetingEngine::closeWhiteboardSession,
                    onExportWhiteboardFile = { file ->
                        launchFileExport(file, "image/png", AppStrings.get(S.app_export_whiteboard_label))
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
                    onLogout = sessionController::logout,
                    aiAssistantApiKey = aiAssistantApiKey,
                    onUpdateAiAssistantApiKey = sessionController::setAiAssistantApiKey,
                    navRequest = settingsNavRequest,
                    onConsumeNavRequest = { settingsNavRequest = null },
                    onSubPageActiveChanged = { settingsInSubPage = it },
                    bottomBarPadding = if (settingsInSubPage) PaddingValues(0.dp) else navBarInset
                )
            }
        }

        var lastMainTab by remember { mutableStateOf(MainNavTab.Home) }
        if (currentMainTab != null) {
            lastMainTab = currentMainTab
        }

        AnimatedVisibility(
            visible = currentMainTab != null && !(currentRoute == Routes.Settings && settingsInSubPage),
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
                showMeetingTab = roomState.hasActiveMeeting,
                onSelectTab = { tab ->
                    when (tab) {
                        MainNavTab.Meeting -> {
                            if (roomState.hasActiveMeeting) navigateMeetingOnce()
                        }
                        else -> navController.navigate(tab.route) {
                            popUpTo(Routes.Home) { saveState = true }
                            launchSingleTop = true
                            restoreState = true
                        }
                    }
                }
            )
        }

        CallOverlay(
            incomingCall = sessionState.incomingCall,
            outgoingCall = sessionState.outgoingCall,
            onAcceptIncoming = sessionController::acceptIncomingCall,
            onRejectIncoming = sessionController::rejectIncomingCall,
            onCancelOutgoing = sessionController::cancelOutgoingCall
        )

        sessionState.meetingEndedNotice?.let { notice ->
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

private tailrec fun Context.findActivity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext.findActivity()
    else -> null
}
