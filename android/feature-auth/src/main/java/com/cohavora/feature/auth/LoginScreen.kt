// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.auth

import android.app.Activity
import android.os.CancellationSignal
import android.view.ViewTreeObserver
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.add
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.Dns
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Fingerprint
import androidx.compose.material.icons.rounded.Lock
import androidx.compose.material.icons.rounded.Person
import androidx.compose.material.icons.rounded.VerifiedUser
import androidx.compose.material.icons.rounded.Visibility
import androidx.compose.material.icons.rounded.VisibilityOff
import androidx.compose.material3.Checkbox
import androidx.compose.material3.CheckboxDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.model.AppStrings
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraLogoMark
import com.cohavora.core.designsystem.EffectBox
import com.cohavora.core.designsystem.EffectScene
import com.cohavora.core.designsystem.LocalVisualEffectMode
import com.cohavora.core.designsystem.cardAltGlass
import com.cohavora.core.designsystem.cardGlass
import com.cohavora.core.designsystem.controlPillGlass
import com.cohavora.core.designsystem.inputGlass
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.core.storage.SavedSessionMetadata

@Composable
fun LoginScreen(
    savedMeta: SavedSessionMetadata = SavedSessionMetadata(
        accountEmail = "",
        displayName = "",
        userId = "",
        serverUrl = "https://cohavora.com",
        registrationUrl = "https://cohavora.com",
        rememberAccount = true,
        autoLogin = true,
        allowInsecureHttp = false
    ),
    hasSavedToken: Boolean = false,
    biometricProtected: Boolean = false,
    biometricLoginLocked: Boolean = biometricProtected,
    shouldHideUnprotectedResume: Boolean = biometricProtected,
    shouldAutoPromptBiometric: Boolean = false,
    biometricPromptActive: Boolean = false,
    authBusy: Boolean = false,
    isAuthenticated: Boolean = false,
    authError: String? = null,
    kickedNotice: String? = null,
    onLogin: (account: String, password: String, serverUrl: String, regUrl: String, allowInsecureHttp: Boolean, remember: Boolean, autoLogin: Boolean) -> Unit = { _, _, _, _, _, _, _ -> },
    onRegister: (account: String, password: String, nickname: String, serverUrl: String, regUrl: String, allowInsecureHttp: Boolean) -> Unit = { _, _, _, _, _, _ -> },
    onGuestLogin: (nickname: String, serverUrl: String, allowInsecureHttp: Boolean) -> Unit = { _, _, _ -> },
    onResumeSavedSession: () -> Unit = {},
    onBiometricLoginVerified: () -> Unit = onResumeSavedSession,
    onBiometricDeviceAvailabilityChanged: (Boolean) -> Unit = {},
    onRequestBiometricUnlock: ((activity: Activity, automatic: Boolean) -> Unit)? = null,
    onClearBiometricCredentials: () -> Unit = {},
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val context = LocalContext.current
    val view = LocalView.current
    val focusManager = LocalFocusManager.current
    val keyboardController = LocalSoftwareKeyboardController.current
    val dismissKeyboard: () -> Unit = {
        focusManager.clearFocus(force = true)
        keyboardController?.hide()
    }

    var biometricAvailability by remember {
        mutableStateOf(AndroidBiometricAuth.checkAvailability(context))
    }
    var biometricPending by remember { mutableStateOf(false) }
    var localBiometricError by remember { mutableStateOf<String?>(null) }
    var activeBioCancel by remember { mutableStateOf<CancellationSignal?>(null) }
    var usePasswordInstead by rememberSaveable { mutableStateOf(false) }

    if (!biometricLoginLocked && usePasswordInstead) {
        usePasswordInstead = false
    }

    LaunchedEffect(Unit) {
        onBiometricDeviceAvailabilityChanged(biometricAvailability == BiometricAvailability.Ready)
    }

    DisposableEffect(view, context) {
        val listener = ViewTreeObserver.OnWindowFocusChangeListener { hasFocus ->
            if (hasFocus) {
                val updated = AndroidBiometricAuth.checkAvailability(context)
                biometricAvailability = updated
                onBiometricDeviceAvailabilityChanged(updated == BiometricAvailability.Ready)
            }
        }
        view.viewTreeObserver.addOnWindowFocusChangeListener(listener)
        onDispose {
            if (view.viewTreeObserver.isAlive) {
                view.viewTreeObserver.removeOnWindowFocusChangeListener(listener)
            }
        }
    }

    LaunchedEffect(
        shouldAutoPromptBiometric,
        biometricLoginLocked,
        isAuthenticated,
        usePasswordInstead,
        biometricPromptActive
    ) {
        if (!isAuthenticated &&
            biometricLoginLocked &&
            shouldAutoPromptBiometric &&
            !usePasswordInstead &&
            !biometricPromptActive &&
            !authBusy
        ) {
            val activity = context.findActivity()
            if (activity != null && onRequestBiometricUnlock != null) {
                onRequestBiometricUnlock(activity, true)
            }
        }
    }

    DisposableEffect(Unit) {
        onDispose {
            activeBioCancel?.cancel()
            activeBioCancel = null
        }
    }

    LaunchedEffect(authError) {
        if (!authError.isNullOrBlank()) {
            localBiometricError = null
        }
    }

    // Freeze form state after login triggers exit navigation to avoid button and saved-session banner flicker during fadeOut
    var lockedBusy by remember { mutableStateOf(authBusy) }
    var stableHasSavedToken by remember { mutableStateOf(hasSavedToken) }
    var stableSavedMeta by remember { mutableStateOf(savedMeta) }
    if (!isAuthenticated) {
        lockedBusy = authBusy
        if (!authBusy) {
            stableHasSavedToken = hasSavedToken
            stableSavedMeta = savedMeta
        }
    }

    var selectedTab by rememberSaveable { mutableIntStateOf(0) }
    var account by rememberSaveable(savedMeta.accountEmail) { mutableStateOf(savedMeta.accountEmail) }
    var password by rememberSaveable { mutableStateOf("") }
    var showPwd by rememberSaveable { mutableStateOf(false) }
    var rememberPwd by rememberSaveable(savedMeta.rememberAccount) { mutableStateOf(savedMeta.rememberAccount) }
    var autoLogin by rememberSaveable(savedMeta.autoLogin) { mutableStateOf(savedMeta.autoLogin) }

    var regAccount by rememberSaveable { mutableStateOf("") }
    var regNickname by rememberSaveable { mutableStateOf("") }
    var regPassword by rememberSaveable { mutableStateOf("") }
    var guestNickname by rememberSaveable { mutableStateOf("") }

    var showAdvanced by rememberSaveable { mutableStateOf(false) }
    var serverUrl by rememberSaveable(savedMeta.serverUrl) { mutableStateOf(savedMeta.serverUrl) }
    var regServerUrl by rememberSaveable(savedMeta.registrationUrl) { mutableStateOf(savedMeta.registrationUrl) }
    var allowInsecureHttp by rememberSaveable(savedMeta.allowInsecureHttp) { mutableStateOf(savedMeta.allowInsecureHttp) }

    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    EffectBox(
        scene = EffectScene.FullWindow,
        modifier = modifier
            .fillMaxSize()
            .testTag(CohavoraTestTags.LOGIN_SCREEN)
            .background(p.bg)
    ) {
        Column(
            modifier = Modifier
                .fillMaxSize()
                .statusBarsPadding()
                // Shrink the scroll viewport so focused fields stay above the IME.
                .windowInsetsPadding(WindowInsets.ime.add(WindowInsets(bottom = 12.dp)))
                .navigationBarsPadding()
                .verticalScroll(rememberScrollState()),
            horizontalAlignment = Alignment.CenterHorizontally
        ) {
            Row(
                modifier = Modifier
                    .widthIn(max = 520.dp)
                    .fillMaxWidth()
                    .padding(start = 22.dp, end = 78.dp, top = 34.dp, bottom = 22.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(13.dp)
            ) {
                Box(
                    modifier = Modifier
                        .size(48.dp)
                        .clip(RoundedCornerShape(15.dp))
                        .background(if (p.isDark) Color(0xFF17272E).copy(alpha = 0.90f) else p.cardGlass)
                        .border(
                            1.dp,
                            when {
                                p.isDark -> Color(0xFF56EFE0).copy(alpha = 0.28f)
                                isSimpleFx -> p.border
                                else -> p.glassBorder
                            },
                            RoundedCornerShape(15.dp)
                        ),
                    contentAlignment = Alignment.Center
                ) {
                    CohavoraLogoMark(size = 34.dp)
                }
                Column(verticalArrangement = Arrangement.spacedBy(3.dp)) {
                    Text("Cohavora", color = p.text, fontWeight = FontWeight.Bold, fontSize = 24.sp)
                    Text(tr(S.auth_brand_tagline), color = p.textSub, fontSize = 12.sp)
                }
            }

        Column(
            modifier = Modifier.align(Alignment.CenterHorizontally).widthIn(max = 520.dp)
                .padding(horizontal = 16.dp, vertical = 8.dp),
            verticalArrangement = Arrangement.spacedBy(12.dp)
        ) {
            if (!kickedNotice.isNullOrBlank()) {
                CohavoraCard(
                    containerColor = p.warningSoft,
                    borderColor = p.warning,
                    cornerRadius = 14.dp,
                    contentPadding = PaddingValues(12.dp)
                ) {
                    Text(kickedNotice, color = p.warning, fontSize = 12.5.sp, fontWeight = FontWeight.Bold)
                }
            }

            CohavoraCard(cornerRadius = 22.dp, contentPadding = PaddingValues(16.dp)) {
                val showLockedBiometricCard = biometricLoginLocked &&
                    stableHasSavedToken &&
                    biometricAvailability == BiometricAvailability.Ready &&
                    !usePasswordInstead
                if (showLockedBiometricCard) {
                    Column(
                        modifier = Modifier
                            .fillMaxWidth()
                            .testTag("cohavora_login_biometric_card"),
                        verticalArrangement = Arrangement.spacedBy(14.dp)
                    ) {
                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(14.dp))
                                .background(p.surfaceAlt)
                                .padding(12.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(12.dp)
                        ) {
                            AvatarCircle(
                                stableSavedMeta.displayName.firstOrNull()?.uppercaseChar()?.toString() ?: "C",
                                Color(0xFF0D7A67),
                                size = 44.dp
                            )
                            Column(modifier = Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(3.dp)) {
                                Text(
                                    text = stableSavedMeta.displayName.ifBlank { stableSavedMeta.accountEmail },
                                    color = p.text,
                                    fontWeight = FontWeight.Bold,
                                    fontSize = 15.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                                Text(
                                    text = stableSavedMeta.accountEmail,
                                    color = p.textSub,
                                    fontSize = 12.sp,
                                    maxLines = 1,
                                    overflow = TextOverflow.Ellipsis
                                )
                                StatusBadgePill(
                                    text = tr(S.auth_biometric_hardware_protected_badge),
                                    tone = BadgeTone.Success,
                                    icon = Icons.Rounded.VerifiedUser
                                )
                            }
                        }

                        if (lockedBusy || biometricPending || biometricPromptActive) {
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(44.dp),
                                contentAlignment = Alignment.Center
                            ) {
                                CircularProgressIndicator(
                                    color = p.accent,
                                    modifier = Modifier.size(28.dp),
                                    strokeWidth = 2.6.dp
                                )
                            }
                        } else {
                            CohavoraPrimaryButton(
                                text = tr(S.auth_biometric_login_btn),
                                icon = Icons.Rounded.Fingerprint,
                                onClick = {
                                    if (!lockedBusy && !biometricPending && !biometricPromptActive) {
                                        dismissKeyboard()
                                        localBiometricError = null
                                        val activity = context.findActivity()
                                        if (activity == null) {
                                            localBiometricError = AppStrings.get(S.auth_biometric_unavailable)
                                        } else if (onRequestBiometricUnlock != null) {
                                            onRequestBiometricUnlock(activity, false)
                                        } else {
                                            biometricPending = true
                                            val accountLabel = stableSavedMeta.accountEmail
                                                .ifBlank { stableSavedMeta.displayName }
                                            activeBioCancel?.cancel()
                                            activeBioCancel = AndroidBiometricAuth.authenticate(
                                                activity = activity,
                                                title = AppStrings.get(S.auth_biometric_prompt_title),
                                                subtitle = AppStrings.get(S.auth_biometric_prompt_subtitle, accountLabel),
                                                negativeButtonText = AppStrings.get(S.auth_biometric_prompt_cancel),
                                                notEnrolledMessage = AppStrings.get(S.auth_biometric_not_enrolled),
                                                unavailableMessage = AppStrings.get(S.auth_biometric_unavailable),
                                                fallbackErrorMessage = AppStrings.get(S.auth_biometric_failed),
                                                onSuccess = {
                                                    activeBioCancel = null
                                                    biometricPending = false
                                                    onBiometricLoginVerified()
                                                },
                                                onCanceled = {
                                                    activeBioCancel = null
                                                    biometricPending = false
                                                },
                                                onError = { msg ->
                                                    activeBioCancel = null
                                                    biometricPending = false
                                                    localBiometricError = msg
                                                }
                                            )
                                        }
                                    }
                                },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag("cohavora_login_biometric_btn")
                            )
                        }

                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            TextButton(
                                onClick = {
                                    localBiometricError = null
                                    usePasswordInstead = true
                                },
                                enabled = !lockedBusy && !biometricPending && !biometricPromptActive
                            ) {
                                Text(tr(S.auth_biometric_use_password), color = p.accent, fontSize = 12.5.sp)
                            }
                            TextButton(
                                onClick = {
                                    localBiometricError = null
                                    usePasswordInstead = false
                                    onClearBiometricCredentials()
                                },
                                enabled = !lockedBusy && !biometricPending && !biometricPromptActive
                            ) {
                                Text(tr(S.auth_biometric_switch_account_clear), color = p.textSub, fontSize = 12.5.sp)
                            }
                        }

                        val effectiveLockedError = localBiometricError?.takeIf { it.isNotBlank() } ?: authError
                        if (!effectiveLockedError.isNullOrBlank()) {
                            CohavoraCard(
                                modifier = Modifier.testTag(CohavoraTestTags.LOGIN_ERROR_BANNER),
                                containerColor = p.dangerSoft,
                                borderColor = p.danger,
                                cornerRadius = 12.dp,
                                contentPadding = PaddingValues(10.dp)
                            ) {
                                Text(effectiveLockedError, color = p.danger, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                            }
                        }
                    }
                } else {
                    if (biometricLoginLocked && stableHasSavedToken && usePasswordInstead) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            horizontalArrangement = Arrangement.Start
                        ) {
                            TextButton(
                                onClick = {
                                    localBiometricError = null
                                    usePasswordInstead = false
                                },
                                enabled = !lockedBusy
                            ) {
                                Text(tr(S.auth_biometric_back_to_unlock), color = p.accent, fontSize = 12.5.sp)
                            }
                        }
                    }
                val activeTab = selectedTab.coerceIn(0, 2)
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(p.cardAltGlass)
                        .padding(4.dp),
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    listOf(
                        tr(S.auth_tab_account_login),
                        tr(S.auth_tab_register),
                        tr(S.auth_tab_guest_login)
                    ).forEachIndexed { idx, label ->
                        val active = activeTab == idx
                        val tabTag = when (idx) {
                            0 -> CohavoraTestTags.LOGIN_TAB_ACCOUNT
                            1 -> CohavoraTestTags.LOGIN_TAB_REGISTER
                            else -> CohavoraTestTags.LOGIN_TAB_GUEST
                        }
                        Box(
                            modifier = Modifier
                                .weight(1f)
                                .height(36.dp)
                                .clip(RoundedCornerShape(10.dp))
                                .testTag(tabTag)
                                .semantics { selected = active }
                                .background(if (active) p.cardGlass else Color.Transparent)
                                .clickable(enabled = !lockedBusy && !biometricPending) {
                                    localBiometricError = null
                                    selectedTab = idx
                                },
                            contentAlignment = Alignment.Center
                        ) {
                            Text(
                                text = label,
                                color = if (active) p.accent else p.textSub,
                                fontSize = 13.sp,
                                fontWeight = FontWeight.Bold
                            )
                        }
                    }
                }

                Spacer(Modifier.height(14.dp))

                when (activeTab) {
                    0 -> {
                        if (stableHasSavedToken && !biometricProtected && !shouldHideUnprotectedResume) {
                            Row(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .clip(RoundedCornerShape(14.dp))
                                    .background(p.accentSoft)
                                    .padding(12.dp),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.SpaceBetween
                            ) {
                                Row(
                                    modifier = Modifier.weight(1f),
                                    verticalAlignment = Alignment.CenterVertically,
                                    horizontalArrangement = Arrangement.spacedBy(10.dp)
                                ) {
                                    AvatarCircle(
                                        stableSavedMeta.displayName.firstOrNull()?.uppercaseChar()?.toString() ?: "C",
                                        Color(0xFF0D7A67),
                                        size = 38.dp
                                    )
                                    Column {
                                        Text(
                                            tr(S.auth_resume_encrypted_session, stableSavedMeta.displayName),
                                            color = p.text,
                                            fontWeight = FontWeight.Bold,
                                            fontSize = 13.sp,
                                            maxLines = 1,
                                            overflow = TextOverflow.Ellipsis
                                        )
                                        Text(stableSavedMeta.accountEmail, color = p.textSub, fontSize = 11.5.sp, maxLines = 1)
                                    }
                                }
                                Spacer(Modifier.width(8.dp))
                                Box(
                                    modifier = Modifier
                                        .clip(RoundedCornerShape(999.dp))
                                        .testTag(CohavoraTestTags.LOGIN_RESUME_BTN)
                                        .background(p.accent)
                                        .clickable(enabled = !lockedBusy) {
                                            dismissKeyboard()
                                            onResumeSavedSession()
                                        }
                                        .padding(horizontal = 14.dp, vertical = 7.dp)
                                ) {
                                    Text(tr(S.auth_resume_btn), color = p.onAccent, fontSize = 12.sp, fontWeight = FontWeight.Bold)
                                }
                            }
                            Spacer(Modifier.height(12.dp))
                        }

                        OutlinedTextField(
                            value = account,
                            onValueChange = { account = it },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.LOGIN_ACCOUNT_INPUT),
                            label = { Text(tr(S.auth_account_label)) },
                            leadingIcon = { Icon(Icons.Rounded.Person, contentDescription = null) },
                            singleLine = true,
                            enabled = !lockedBusy,
                            shape = RoundedCornerShape(14.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.accent,
                                unfocusedBorderColor = p.border,
                                focusedContainerColor = p.inputGlass,
                                unfocusedContainerColor = p.inputGlass
                            )
                        )

                        Spacer(Modifier.height(10.dp))

                        OutlinedTextField(
                            value = password,
                            onValueChange = { password = it },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.LOGIN_PASSWORD_INPUT),
                            label = { Text(tr(S.auth_password_label)) },
                            leadingIcon = { Icon(Icons.Rounded.Lock, contentDescription = null) },
                            trailingIcon = {
                                IconButton(onClick = { showPwd = !showPwd }) {
                                    Icon(
                                        if (showPwd) Icons.Rounded.VisibilityOff else Icons.Rounded.Visibility,
                                        contentDescription = tr(S.auth_toggle_password_cd)
                                    )
                                }
                            },
                            visualTransformation = if (showPwd) VisualTransformation.None else PasswordVisualTransformation(),
                            singleLine = true,
                            enabled = !lockedBusy,
                            shape = RoundedCornerShape(14.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.accent,
                                unfocusedBorderColor = p.border,
                                focusedContainerColor = p.inputGlass,
                                unfocusedContainerColor = p.inputGlass
                            )
                        )

                        Row(
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(top = 6.dp),
                            horizontalArrangement = Arrangement.SpaceBetween,
                            verticalAlignment = Alignment.CenterVertically
                        ) {
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Checkbox(
                                    checked = rememberPwd,
                                    onCheckedChange = { rememberPwd = it },
                                    colors = CheckboxDefaults.colors(checkedColor = p.accent)
                                )
                                Text(tr(S.auth_remember_session), color = p.textSub, fontSize = 12.5.sp)
                            }
                            Row(verticalAlignment = Alignment.CenterVertically) {
                                Checkbox(
                                    checked = autoLogin,
                                    onCheckedChange = { autoLogin = it },
                                    colors = CheckboxDefaults.colors(checkedColor = p.accent)
                                )
                                Text(tr(S.auth_auto_resume_login), color = p.textSub, fontSize = 12.5.sp)
                            }
                        }

                        Spacer(Modifier.height(8.dp))

                        if (lockedBusy) {
                            Box(
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .height(44.dp),
                                contentAlignment = Alignment.Center
                            ) {
                                CircularProgressIndicator(color = p.accent, modifier = Modifier.size(28.dp), strokeWidth = 2.6.dp)
                            }
                        } else {
                            CohavoraPrimaryButton(
                                text = tr(S.auth_login_btn),
                                onClick = {
                                    dismissKeyboard()
                                    localBiometricError = null
                                    onLogin(account, password, serverUrl, regServerUrl, allowInsecureHttp, rememberPwd, autoLogin)
                                },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag(CohavoraTestTags.LOGIN_SUBMIT_BTN)
                            )
                        }
                    }

                    1 -> {
                        OutlinedTextField(
                            value = regAccount,
                            onValueChange = { regAccount = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.auth_reg_account_label)) },
                            singleLine = true,
                            enabled = !lockedBusy,
                            shape = RoundedCornerShape(14.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.accent,
                                unfocusedBorderColor = p.border,
                                focusedContainerColor = p.inputGlass,
                                unfocusedContainerColor = p.inputGlass
                            )
                        )
                        Spacer(Modifier.height(8.dp))
                        OutlinedTextField(
                            value = regNickname,
                            onValueChange = { regNickname = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.auth_reg_nickname_label)) },
                            singleLine = true,
                            enabled = !lockedBusy,
                            shape = RoundedCornerShape(14.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.accent,
                                unfocusedBorderColor = p.border,
                                focusedContainerColor = p.inputGlass,
                                unfocusedContainerColor = p.inputGlass
                            )
                        )
                        Spacer(Modifier.height(8.dp))
                        OutlinedTextField(
                            value = regPassword,
                            onValueChange = { regPassword = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.auth_reg_password_label)) },
                            visualTransformation = PasswordVisualTransformation(),
                            singleLine = true,
                            enabled = !lockedBusy,
                            shape = RoundedCornerShape(14.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.accent,
                                unfocusedBorderColor = p.border,
                                focusedContainerColor = p.inputGlass,
                                unfocusedContainerColor = p.inputGlass
                            )
                        )
                        Spacer(Modifier.height(12.dp))
                        CohavoraPrimaryButton(
                            text = if (lockedBusy) tr(S.auth_registering_btn) else tr(S.auth_register_btn),
                            onClick = {
                                if (!lockedBusy) {
                                    dismissKeyboard()
                                    onRegister(regAccount, regPassword, regNickname, serverUrl, regServerUrl, allowInsecureHttp)
                                }
                            },
                            modifier = Modifier.fillMaxWidth()
                        )
                    }
                    2 -> {
                        Text(
                            text = tr(S.auth_guest_hint),
                            color = p.textSub,
                            fontSize = 12.sp,
                            lineHeight = 17.sp,
                            modifier = Modifier.fillMaxWidth()
                        )
                        Spacer(Modifier.height(10.dp))
                        OutlinedTextField(
                            value = guestNickname,
                            onValueChange = { guestNickname = it.take(64) },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.LOGIN_GUEST_NICKNAME_INPUT),
                            label = { Text(tr(S.auth_guest_nickname_label)) },
                            placeholder = { Text(tr(S.auth_guest_nickname_placeholder)) },
                            singleLine = true,
                            enabled = !lockedBusy,
                            shape = RoundedCornerShape(14.dp),
                            colors = OutlinedTextFieldDefaults.colors(
                                focusedBorderColor = p.accent,
                                unfocusedBorderColor = p.border,
                                focusedContainerColor = p.inputGlass,
                                unfocusedContainerColor = p.inputGlass
                            )
                        )
                        Spacer(Modifier.height(12.dp))
                        CohavoraPrimaryButton(
                            text = if (lockedBusy) tr(S.auth_guest_signing_in_btn) else tr(S.auth_guest_submit_btn),
                            onClick = {
                                if (!lockedBusy) {
                                    dismissKeyboard()
                                    onGuestLogin(guestNickname, serverUrl, allowInsecureHttp)
                                }
                            },
                            modifier = Modifier
                                .fillMaxWidth()
                                .testTag(CohavoraTestTags.LOGIN_SUBMIT_BTN)
                        )
                    }
                }

                val effectiveError = localBiometricError?.takeIf { it.isNotBlank() } ?: authError
                if (!effectiveError.isNullOrBlank()) {
                    Spacer(Modifier.height(10.dp))
                    CohavoraCard(
                        modifier = Modifier.testTag(CohavoraTestTags.LOGIN_ERROR_BANNER),
                        containerColor = p.dangerSoft,
                        borderColor = p.danger,
                        cornerRadius = 12.dp,
                        contentPadding = PaddingValues(10.dp)
                    ) {
                        Text(effectiveError, color = p.danger, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                    }
                }

                Spacer(Modifier.height(10.dp))

                Row(
                    modifier = Modifier
                        .testTag(CohavoraTestTags.LOGIN_ADVANCED_TOGGLE)
                        .clickable { showAdvanced = !showAdvanced }
                        .padding(vertical = 4.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp)
                ) {
                    Icon(Icons.Rounded.Dns, contentDescription = null, tint = p.textSub, modifier = Modifier.size(16.dp))
                    Text(tr(S.auth_advanced_server_settings), color = p.textSub, fontSize = 12.5.sp, fontWeight = FontWeight.SemiBold)
                    Icon(
                        if (showAdvanced) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                        contentDescription = null,
                        tint = p.textSub,
                        modifier = Modifier.size(16.dp)
                    )
                }

                if (showAdvanced) {
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = serverUrl,
                        onValueChange = { serverUrl = it },
                        modifier = Modifier
                            .fillMaxWidth()
                            .testTag(CohavoraTestTags.LOGIN_SERVER_URL_INPUT),
                        label = { Text(tr(S.auth_server_url_label)) },
                        singleLine = true,
                        shape = RoundedCornerShape(12.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.border,
                            focusedContainerColor = p.inputGlass,
                            unfocusedContainerColor = p.inputGlass
                        )
                    )
                    Spacer(Modifier.height(8.dp))
                    OutlinedTextField(
                        value = regServerUrl,
                        onValueChange = { regServerUrl = it },
                        modifier = Modifier
                            .fillMaxWidth()
                            .testTag(CohavoraTestTags.LOGIN_REG_URL_INPUT),
                        label = { Text(tr(S.auth_reg_server_url_label)) },
                        singleLine = true,
                        shape = RoundedCornerShape(12.dp),
                        colors = OutlinedTextFieldDefaults.colors(
                            focusedBorderColor = p.accent,
                            unfocusedBorderColor = p.border,
                            focusedContainerColor = p.inputGlass,
                            unfocusedContainerColor = p.inputGlass
                        )
                    )
                    Spacer(Modifier.height(6.dp))
                    CohavoraCard(containerColor = p.cardAltGlass, cornerRadius = 12.dp, contentPadding = PaddingValues(0.dp)) {
                        CohavoraSwitchRow(
                            title = tr(S.auth_allow_http_title),
                            subtitle = tr(S.auth_allow_http_subtitle),
                            checked = allowInsecureHttp,
                            onCheckedChange = { allowInsecureHttp = it },
                            switchTag = CohavoraTestTags.LOGIN_ALLOW_HTTP_SWITCH
                        )
                    }
                }
                }
            }

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(999.dp))
                    .background(p.controlPillGlass)
                    .then(
                        if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, RoundedCornerShape(999.dp))
                        else Modifier
                    )
                    .padding(horizontal = 10.dp, vertical = 6.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                StatusBadgePill(text = "E2EE", tone = BadgeTone.Success, icon = Icons.Rounded.Lock)
                Text("AndroidKeyStore · TLS 1.3", Modifier.weight(1f), color = p.textSub, fontSize = 11.sp)
                Text("Cohavora Kernel v1", color = p.textSub, fontSize = 11.sp)
            }
        }
    }
    }
}
