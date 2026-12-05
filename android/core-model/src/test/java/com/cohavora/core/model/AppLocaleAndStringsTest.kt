// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import java.util.Locale
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Test

class AppLocaleAndStringsTest {

    @After
    fun tearDown() {
        AppLocale.resetForTest()
    }

    @Test
    fun parsesLanguageIdsWithSystemFallback() {
        assertEquals(AppLanguage.System, AppLanguage.fromId(null))
        assertEquals(AppLanguage.System, AppLanguage.fromId(""))
        assertEquals(AppLanguage.System, AppLanguage.fromId("unknown"))
        assertEquals(AppLanguage.System, AppLanguage.fromId("system"))
        assertEquals(AppLanguage.Chinese, AppLanguage.fromId("zh_CN"))
        assertEquals(AppLanguage.English, AppLanguage.fromId("en_US"))
    }

    @Test
    fun resolvesEffectiveLanguageAcrossSystemAndExplicitPreferences() {
        assertEquals(
            ResolvedAppLanguage.English,
            AppLocale.resolveEffectiveLanguage(AppLanguage.System, Locale.US)
        )
        assertEquals(
            ResolvedAppLanguage.English,
            AppLocale.resolveEffectiveLanguage(AppLanguage.System, Locale.JAPAN)
        )
        assertEquals(
            ResolvedAppLanguage.English,
            AppLocale.resolveEffectiveLanguage(AppLanguage.System, Locale.FRANCE)
        )
        assertEquals(
            ResolvedAppLanguage.Chinese,
            AppLocale.resolveEffectiveLanguage(AppLanguage.System, Locale.SIMPLIFIED_CHINESE)
        )
        assertEquals(
            ResolvedAppLanguage.Chinese,
            AppLocale.resolveEffectiveLanguage(AppLanguage.System, Locale.TRADITIONAL_CHINESE)
        )
        assertEquals(
            ResolvedAppLanguage.Chinese,
            AppLocale.resolveEffectiveLanguage(AppLanguage.System, Locale.forLanguageTag("zh-HK"))
        )
        assertEquals(
            ResolvedAppLanguage.Chinese,
            AppLocale.resolveEffectiveLanguage(AppLanguage.Chinese, Locale.US)
        )
        assertEquals(
            ResolvedAppLanguage.English,
            AppLocale.resolveEffectiveLanguage(AppLanguage.English, Locale.SIMPLIFIED_CHINESE)
        )
    }

    @Test
    fun resolvesSeedStringsAndPositionalFormattingAcrossLocales() {
        AppLocale.withLanguageForTest(AppLanguage.English, Locale.SIMPLIFIED_CHINESE) {
            assertEquals("Follow system", AppLanguage.System.displayName)
            assertEquals("Simplified Chinese", AppLanguage.Chinese.displayName)
            assertEquals("English", AppLanguage.English.displayName)
            assertEquals("Login failed: Invalid password", AppStrings.get(S.model_error_format, "Login failed", "Invalid password"))
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese, Locale.US) {
            assertEquals("跟随系统", AppLanguage.System.displayName)
            assertEquals("简体中文", AppLanguage.Chinese.displayName)
            assertEquals("English", AppLanguage.English.displayName)
            assertEquals("登录失败：密码错误", AppStrings.get(S.model_error_format, "登录失败", "密码错误"))
        }

        AppLocale.withLanguageForTest(AppLanguage.System, Locale.TRADITIONAL_CHINESE) {
            assertEquals("跟随系统", AppStrings.get(S.model_lang_follow_system))
        }
        AppLocale.withLanguageForTest(AppLanguage.System, Locale.GERMANY) {
            assertEquals("Follow system", AppStrings.get(S.model_lang_follow_system))
        }
    }

    @Test
    fun resolvesAllModelEnumLabelsAndDefaultsInEnglishAndChinese() {
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertEquals("Obsidian Dark", AppearanceMode.Obsidian.displayName)
            assertEquals("Qinglan Teal", AppearanceMode.Teal.displayName)
            assertEquals("Business Light", AppearanceMode.BusinessLight.displayName)
            assertEquals("Follow system", AudioRoute.SystemDefault.label)
            assertEquals("MediaCodec H.264 (Hardware first)", VideoCodecPreference.H264Hardware.label)
            assertEquals("Smooth first · 1080p 30fps", ShareQualityMode.Smooth.label)
            assertEquals("In Meeting", PresenceStatus.InMeeting.label)
            assertEquals("Live Online", EventStreamConnectionState.Connected.label)
            assertEquals("Immersive PiP", MeetingLayoutMode.ImmersivePip.label)
            assertEquals("Weekly", MeetingRepeatOption.Weekly.label)
            assertEquals("Joining room…", RoomConnectionBannerState.Connecting.label)
            assertEquals("Excellent", NetworkQualityTier.Excellent.label)
            assertEquals("Remote controlling", RemoteControlPhase.Controlling.label)
            assertEquals("Highlighter", WhiteboardTool.Highlighter.label)
            assertEquals("Pan", WhiteboardTool.Pan.label)
            assertEquals("Laser", AnnotationTool.Laser.label)
            assertEquals("GLES2 Ready", VideoRendererMetrics().rendererModeLabel)
            assertEquals("Cohavora Meeting", MeetingRoomUiState().meetingTitle)
            assertEquals("Local Board", WhiteboardProjectionState().stateLabel)
            assertEquals("Not Sharing", ScreenShareSessionState().pipelineModeLabel)
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertEquals("沉浸暗夜", AppearanceMode.Obsidian.displayName)
            assertEquals("青岚 Teal", AppearanceMode.Teal.displayName)
            assertEquals("商务亮色", AppearanceMode.BusinessLight.displayName)
            assertEquals("跟随系统", AudioRoute.SystemDefault.label)
            assertEquals("MediaCodec H.264 硬件优先", VideoCodecPreference.H264Hardware.label)
            assertEquals("流畅优先 · 1080p 30fps", ShareQualityMode.Smooth.label)
            assertEquals("会议中", PresenceStatus.InMeeting.label)
            assertEquals("实时在线", EventStreamConnectionState.Connected.label)
            assertEquals("沉浸画中画", MeetingLayoutMode.ImmersivePip.label)
            assertEquals("每周", MeetingRepeatOption.Weekly.label)
            assertEquals("正在接入房间…", RoomConnectionBannerState.Connecting.label)
            assertEquals("极佳", NetworkQualityTier.Excellent.label)
            assertEquals("正在远端控制", RemoteControlPhase.Controlling.label)
            assertEquals("荧光", WhiteboardTool.Highlighter.label)
            assertEquals("平移", WhiteboardTool.Pan.label)
            assertEquals("激光", AnnotationTool.Laser.label)
            assertEquals("GLES2 就绪", VideoRendererMetrics().rendererModeLabel)
            assertEquals("Cohavora 会议", MeetingRoomUiState().meetingTitle)
            assertEquals("本地画板", WhiteboardProjectionState().stateLabel)
            assertEquals("未共享", ScreenShareSessionState().pipelineModeLabel)
        }
    }

    @Test
    fun unescapesAndroidXmlSyntaxFaithfully() {
        assertEquals("Can't connect\nRetry \"now\" \\ 100%", JvmTestStringCatalog.unescapeAndroidXmlString("Can\\'t connect\\nRetry \\\"now\\\" \\\\ 100%"))
        assertEquals("Quoted 'text'", JvmTestStringCatalog.unescapeAndroidXmlString("\"Quoted 'text'\""))
    }
}
