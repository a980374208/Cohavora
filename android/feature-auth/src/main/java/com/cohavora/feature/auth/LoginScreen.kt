// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.auth

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.imePadding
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
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalFocusManager
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraLogoMark
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraSwitchRow
import com.cohavora.core.designsystem.CohavoraTestTags
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.tr
import com.cohavora.core.storage.SavedSessionMetadata

@Composable
fun LoginScreen(
    savedMeta: SavedSessionMetadata = SavedSessionMetadata(
        accountEmail = "",
        displayName = "",
        userId = "",
        serverUrl = "https://meet.cohavora.io",
        registrationUrl = "https://auth.cohavora.io",
        rememberAccount = true,
        autoLogin = true,
        allowInsecureHttp = false
    ),
    hasSavedToken: Boolean = false,
    authBusy: Boolean = false,
    isAuthenticated: Boolean = false,
    authError: String? = null,
    kickedNotice: String? = null,
    onLogin: (account: String, password: String, serverUrl: String, regUrl: String, allowInsecureHttp: Boolean, remember: Boolean, autoLogin: Boolean) -> Unit = { _, _, _, _, _, _, _ -> },
    onRegister: (account: String, password: String, nickname: String, serverUrl: String, regUrl: String, allowInsecureHttp: Boolean) -> Unit = { _, _, _, _, _, _ -> },
    onResumeSavedSession: () -> Unit = {},
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val focusManager = LocalFocusManager.current
    val keyboardController = LocalSoftwareKeyboardController.current
    val dismissKeyboard: () -> Unit = {
        focusManager.clearFocus(force = true)
        keyboardController?.hide()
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

    var showAdvanced by rememberSaveable { mutableStateOf(false) }
    var serverUrl by rememberSaveable(savedMeta.serverUrl) { mutableStateOf(savedMeta.serverUrl) }
    var regServerUrl by rememberSaveable(savedMeta.registrationUrl) { mutableStateOf(savedMeta.registrationUrl) }
    var allowInsecureHttp by rememberSaveable(savedMeta.allowInsecureHttp) { mutableStateOf(savedMeta.allowInsecureHttp) }

    val heroBrush = if (p.isDark) {
        Brush.radialGradient(listOf(Color(0x382DD4BF), Color(0x1A58B4FF), p.bg))
    } else {
        Brush.verticalGradient(listOf(p.accentSoft, p.bg))
    }

    Column(
        modifier = modifier
            .fillMaxSize()
            .testTag(CohavoraTestTags.LOGIN_SCREEN)
            .background(p.bg)
            .verticalScroll(rememberScrollState())
            .imePadding()
            .navigationBarsPadding()
    ) {
        // Variant C top nebula-glow branding header
        Box(
            modifier = Modifier
                .fillMaxWidth()
                .background(heroBrush)
                .statusBarsPadding()
                .padding(horizontal = 20.dp, vertical = 18.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp)
                ) {
                    Box(
                        modifier = Modifier
                            .size(44.dp)
                            .clip(RoundedCornerShape(14.dp))
                            .background(if (p.isDark) Color(0x1AFFFFFF) else Color.White),
                        contentAlignment = Alignment.Center
                    ) {
                        CohavoraLogoMark(size = 28.dp)
                    }
                    Column {
                        Text("Cohavora", color = p.text, fontWeight = FontWeight.Bold, fontSize = 20.sp)
                        Text(tr(S.auth_brand_tagline), color = p.textSub, fontSize = 11.5.sp)
                    }
                }
                StatusBadgePill(text = "E2EE", tone = BadgeTone.Success, icon = Icons.Rounded.Lock)
            }
        }

        Column(
            modifier = Modifier.padding(horizontal = 16.dp, vertical = 8.dp),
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
                val activeTab = if (selectedTab == 1) 1 else 0
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(p.surfaceAlt)
                        .padding(4.dp),
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    listOf(
                        tr(S.auth_tab_account_login),
                        tr(S.auth_tab_register)
                    ).forEachIndexed { idx, label ->
                        val active = activeTab == idx
                        val tabTag = if (idx == 0) {
                            CohavoraTestTags.LOGIN_TAB_ACCOUNT
                        } else {
                            CohavoraTestTags.LOGIN_TAB_REGISTER
                        }
                        Box(
                            modifier = Modifier
                                .weight(1f)
                                .height(36.dp)
                                .clip(RoundedCornerShape(10.dp))
                                .testTag(tabTag)
                                .semantics { selected = active }
                                .background(if (active) p.surface else Color.Transparent)
                                .clickable(enabled = !lockedBusy) { selectedTab = idx },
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
                        if (stableHasSavedToken) {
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
                                unfocusedBorderColor = p.border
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
                                unfocusedBorderColor = p.border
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
                                    onLogin(account, password, serverUrl, regServerUrl, allowInsecureHttp, rememberPwd, autoLogin)
                                },
                                modifier = Modifier
                                    .fillMaxWidth()
                                    .testTag(CohavoraTestTags.LOGIN_SUBMIT_BTN)
                            )
                        }

                        if (stableHasSavedToken) {
                            Spacer(Modifier.height(8.dp))
                            CohavoraOutlineButton(
                                text = tr(S.auth_biometric_login_btn),
                                icon = Icons.Rounded.Fingerprint,
                                onClick = {
                                    if (!lockedBusy) {
                                        dismissKeyboard()
                                        onResumeSavedSession()
                                    }
                                },
                                modifier = Modifier.fillMaxWidth()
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
                            shape = RoundedCornerShape(14.dp)
                        )
                        Spacer(Modifier.height(8.dp))
                        OutlinedTextField(
                            value = regNickname,
                            onValueChange = { regNickname = it },
                            modifier = Modifier.fillMaxWidth(),
                            label = { Text(tr(S.auth_reg_nickname_label)) },
                            singleLine = true,
                            enabled = !lockedBusy,
                            shape = RoundedCornerShape(14.dp)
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
                            shape = RoundedCornerShape(14.dp)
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
                }

                if (!authError.isNullOrBlank()) {
                    Spacer(Modifier.height(10.dp))
                    CohavoraCard(
                        modifier = Modifier.testTag(CohavoraTestTags.LOGIN_ERROR_BANNER),
                        containerColor = p.dangerSoft,
                        borderColor = p.danger,
                        cornerRadius = 12.dp,
                        contentPadding = PaddingValues(10.dp)
                    ) {
                        Text(authError, color = p.danger, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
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
                        shape = RoundedCornerShape(12.dp)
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
                        shape = RoundedCornerShape(12.dp)
                    )
                    Spacer(Modifier.height(6.dp))
                    CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 12.dp, contentPadding = PaddingValues(0.dp)) {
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

            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .padding(horizontal = 4.dp, vertical = 4.dp),
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Text("AndroidKeyStore · TLS 1.3", color = p.textMuted, fontSize = 11.sp)
                Text("Cohavora Kernel v1-rc", color = p.textMuted, fontSize = 11.sp)
            }
        }
    }
}
