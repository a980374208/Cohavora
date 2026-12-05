// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.host

import android.Manifest
import android.content.pm.PackageManager
import android.os.Bundle
import androidx.activity.ComponentActivity
import androidx.activity.SystemBarStyle
import androidx.activity.compose.BackHandler
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContracts
import androidx.compose.foundation.Image
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.aspectRatio
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.Card
import androidx.compose.material3.CardDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.MaterialTheme
import androidx.compose.material3.OutlinedButton
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.Scaffold
import androidx.compose.material3.Text
import androidx.compose.material3.darkColorScheme
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.produceState
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.asImageBitmap
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.repeatOnLifecycle
import androidx.lifecycle.ViewModelProvider
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.collect

private val colors = darkColorScheme(
    primary = Color(0xFFB8ECC4), onPrimary = Color(0xFF10291B),
    background = Color(0xFF14201B), onBackground = Color(0xFFFFFEF7),
    surface = Color(0xFF202F27), onSurface = Color(0xFFFFFEF7),
    surfaceVariant = Color(0xFF293B32), onSurfaceVariant = Color(0xFFABC1B2),
    error = Color(0xFFFFB8AD), onError = Color(0xFF59231B),
)

class MainActivity : ComponentActivity() {
    private lateinit var room: RoomViewModel

    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        room = ViewModelProvider(this)[RoomViewModel::class.java]
        enableEdgeToEdge(SystemBarStyle.dark(android.graphics.Color.TRANSPARENT),
            SystemBarStyle.dark(android.graphics.Color.TRANSPARENT))
        setContent {
            MaterialTheme(colorScheme = colors) {
                val state by room.state.observe(lifecycle)
                val preview by room.preview.observe(lifecycle)
                val permission = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { granted ->
                    if (granted) room.setMicrophone(true) else room.permissionDenied()
                }
                BackHandler(state.phase != Phase.Idle) { room.leave() }
                SessionScreen(state, preview, room::join, {
                    if (state.microphoneOn) room.setMicrophone(false)
                    else if (checkSelfPermission(Manifest.permission.RECORD_AUDIO) == PackageManager.PERMISSION_GRANTED) room.setMicrophone(true)
                    else permission.launch(Manifest.permission.RECORD_AUDIO)
                }, room::leave)
            }
        }
    }

    override fun onStart() {
        super.onStart()
        room.setForeground(true)
    }

    override fun onStop() {
        room.setForeground(false)
        super.onStop()
    }
}

@Composable
private fun <T> StateFlow<T>.observe(lifecycle: Lifecycle) = produceState(value, this, lifecycle) {
    lifecycle.repeatOnLifecycle(Lifecycle.State.STARTED) { collect { value = it } }
}

@Composable
private fun SessionScreen(
    state: RoomUiState,
    preview: VideoPreview?,
    onJoin: (String, String) -> Unit,
    onMicrophone: () -> Unit,
    onLeave: () -> Unit,
) {
    var endpoint by rememberSaveable { mutableStateOf("") }
    Scaffold(containerColor = MaterialTheme.colorScheme.background) { insets ->
        Box(Modifier.fillMaxSize().padding(insets).imePadding(), contentAlignment = Alignment.TopCenter) {
            val content = Modifier.widthIn(max = 590.dp).fillMaxSize().padding(horizontal = 20.dp)
            if (state.phase == Phase.Idle) JoinScreen(endpoint, { endpoint = it }, state.message, onJoin, content)
            else MeetingScreen(state, preview, onMicrophone, onLeave, content)
        }
    }
}

@Composable
private fun JoinScreen(endpoint: String, onEndpointChange: (String) -> Unit, message: String?,
                       onJoin: (String, String) -> Unit, modifier: Modifier) {
    var token by remember { mutableStateOf("") }
    Column(modifier.verticalScroll(rememberScrollState()).padding(top = 30.dp, bottom = 24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp)) {
        Text("Cohavora", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold,
            color = MaterialTheme.colorScheme.primary)
        Card(colors = CardDefaults.cardColors(containerColor = Color(0xFF244637)),
            shape = RoundedCornerShape(22.dp), modifier = Modifier.fillMaxWidth()) {
            Column(Modifier.padding(22.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                Text("加入会议", style = MaterialTheme.typography.headlineMedium, fontWeight = FontWeight.Bold)
                Text("使用服务器地址和房间令牌加入会话", style = MaterialTheme.typography.bodyMedium,
                    color = MaterialTheme.colorScheme.onSurfaceVariant)
            }
        }
        OutlinedTextField(endpoint, onEndpointChange, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text("服务器地址") }, placeholder = { Text("wss://meeting.example.org") },
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Uri))
        OutlinedTextField(token, { token = it }, Modifier.fillMaxWidth(), singleLine = true,
            label = { Text("房间令牌") }, visualTransformation = PasswordVisualTransformation(),
            keyboardOptions = KeyboardOptions(keyboardType = KeyboardType.Password))
        if (message != null) Text(message, color = MaterialTheme.colorScheme.error, style = MaterialTheme.typography.bodyMedium)
        Button(onClick = { onJoin(endpoint, token); token = "" },
            enabled = endpoint.isNotBlank() && token.isNotBlank(), modifier = Modifier.fillMaxWidth().height(50.dp),
            shape = RoundedCornerShape(12.dp)) { Text("进房") }
    }
}

@Composable
private fun MeetingScreen(
    state: RoomUiState,
    preview: VideoPreview?,
    onMicrophone: () -> Unit,
    onLeave: () -> Unit,
    modifier: Modifier,
) {
    val status = when (state.phase) {
        Phase.Joining -> "正在进房"
        Phase.Connected -> "已连接"
        Phase.Reconnecting -> "正在重连"
        Phase.Leaving -> "正在退房"
        Phase.Idle -> "已退房"
    }
    Column(modifier.padding(top = 16.dp, bottom = 12.dp)) {
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween,
            verticalAlignment = Alignment.CenterVertically) {
            Text("会议", style = MaterialTheme.typography.headlineSmall, fontWeight = FontWeight.SemiBold)
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(7.dp)) {
                if (state.phase == Phase.Connected) Box(Modifier.size(7.dp).clip(CircleShape).background(colors.primary))
                else CircularProgressIndicator(Modifier.size(15.dp), strokeWidth = 2.dp)
                Text(status, color = colors.primary, style = MaterialTheme.typography.bodyMedium)
            }
        }
        LazyColumn(Modifier.weight(1f).padding(top = 14.dp, bottom = 6.dp),
            verticalArrangement = Arrangement.spacedBy(10.dp)) {
            item { PreviewTile(preview, state.members) }
            item {
                Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween,
                    verticalAlignment = Alignment.CenterVertically) {
                    Text("参会者", style = MaterialTheme.typography.titleMedium, fontWeight = FontWeight.SemiBold)
                    Text("${state.members.size} 人", style = MaterialTheme.typography.bodySmall, color = colors.onSurfaceVariant)
                }
            }
            items(state.members, key = { it.identity }) { MemberRow(it, state.microphoneOn) }
            if (state.members.isEmpty()) item { Text("等待成员信息", color = colors.onSurfaceVariant) }
            if (state.message != null) item { Text(state.message, color = colors.error) }
        }
        Row(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            OutlinedButton(onClick = onMicrophone,
                enabled = state.phase == Phase.Connected && !state.microphoneBusy,
                shape = RoundedCornerShape(12.dp), modifier = Modifier.weight(1f).heightIn(min = 49.dp)) {
                Text(when { state.microphoneBusy -> "正在切换"; state.microphoneOn -> "静音"; else -> "解除静音" })
            }
            Button(onClick = onLeave, enabled = state.phase != Phase.Leaving,
                colors = ButtonDefaults.buttonColors(containerColor = colors.error, contentColor = colors.onError),
                shape = RoundedCornerShape(12.dp), modifier = Modifier.weight(1f).heightIn(min = 49.dp)) { Text("退房") }
        }
    }
}

@Composable
private fun PreviewTile(preview: VideoPreview?, members: List<Member>) {
    Box(Modifier.fillMaxWidth().aspectRatio(16f / 9).clip(RoundedCornerShape(18.dp)).background(colors.surfaceVariant),
        contentAlignment = Alignment.Center) {
        if (preview == null) {
            Text("等待远端视频", color = colors.onSurfaceVariant, style = MaterialTheme.typography.bodyMedium)
        } else {
            val name = members.firstOrNull { it.identity == preview.participant }?.name ?: preview.participant
            Image(preview.bitmap.asImageBitmap(), contentDescription = "${name}的视频",
                contentScale = ContentScale.Fit, modifier = Modifier.fillMaxSize())
            Text(name, color = Color.White, style = MaterialTheme.typography.labelLarge,
                modifier = Modifier.align(Alignment.BottomStart).padding(8.dp).clip(RoundedCornerShape(7.dp))
                    .background(Color.Black.copy(alpha = .7f)).padding(horizontal = 8.dp, vertical = 4.dp))
        }
    }
}

@Composable
private fun MemberRow(member: Member, microphoneOn: Boolean) {
    Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(13.dp)).background(colors.surface)
        .padding(horizontal = 12.dp, vertical = 10.dp), verticalAlignment = Alignment.CenterVertically) {
        Box(Modifier.size(34.dp).clip(CircleShape).background(colors.surfaceVariant), contentAlignment = Alignment.Center) {
            Text(member.name.firstOrNull()?.uppercase().orEmpty(), color = colors.primary)
        }
        Column(Modifier.weight(1f).padding(start = 10.dp)) {
            Text(member.name, style = MaterialTheme.typography.bodyMedium, fontWeight = FontWeight.Medium)
            if (member.isLocal) Text("你 · ${if (microphoneOn) "麦克风开启" else "已静音"}",
                color = colors.onSurfaceVariant, style = MaterialTheme.typography.bodySmall)
        }
        Spacer(Modifier.size(3.dp))
    }
}
