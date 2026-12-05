// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class OpenMeetingErrorFormatterTest {

    @Test
    fun formatsMeetingCompleteAndWrappedRecordNotFoundIntoFriendlyLocalizedMessages() {
        val error = ApiError(
            code = 200004,
            businessCode = 200004,
            layer = ApiFailureLayer.Business,
            message = "can not start meeting, check failed, roomID=000000009: not found room, roomID=000000009: 1004 RecordNotFoundError"
        )
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertEquals(
                "Failed to join meeting: This meeting has ended or is unavailable on the current server. Verify that mobile and desktop use the same server",
                OpenMeetingErrorFormatter.format("Failed to join meeting", error)
            )
        }
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertEquals(
                "加入会议失败：该会议已结束或在当前服务器不可用，请确认手机与电脑连接的是同一服务器",
                OpenMeetingErrorFormatter.format("加入会议失败", error)
            )
        }
    }

    @Test
    fun formatsRegisteredAlreadyErrorByCodeAndIdentifier() {
        val byPrimaryCode = ApiError(
            code = 100001,
            businessCode = 100001,
            layer = ApiFailureLayer.Business,
            message = "RegisteredAlreadyError"
        )
        val byAltCode = ApiError(
            code = 1102,
            businessCode = 1102,
            layer = ApiFailureLayer.Business,
            message = "userID repeated"
        )
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertEquals("Registration failed: This account is already registered", OpenMeetingErrorFormatter.format("Registration failed", byPrimaryCode))
            assertEquals("Registration failed: This account is already registered", OpenMeetingErrorFormatter.format("Registration failed", byAltCode))
        }
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertEquals("注册失败：该账号已被注册", OpenMeetingErrorFormatter.format("注册失败", byPrimaryCode))
            assertEquals("注册失败：该账号已被注册", OpenMeetingErrorFormatter.format("注册失败", byAltCode))
        }
    }

    @Test
    fun formatsCommonAuthMeetingAndRecordErrors() {
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertEquals(
                "No matching record or meeting was found on this server. Check the meeting ID and server URL",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1004, businessCode = 1004, message = "RecordNotFoundError"))
            )
            assertEquals(
                "Incorrect meeting password",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 200002, businessCode = 200002, message = "MeetingPasswordError"))
            )
            assertEquals(
                "Incorrect meeting password",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = -1, businessCode = 0, message = "MeetingPasswordError"))
            )
            assertEquals(
                "You do not have permission to access or manage this meeting",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 200003, businessCode = 200003, message = "MeetingAuthCheckError"))
            )
            assertEquals(
                "Incorrect account or password",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 100002, businessCode = 100002, message = "PasswordErr"))
            )
            assertEquals(
                "Account not found",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 100003, businessCode = 100003, message = "NotFoundAccountErr"))
            )
            assertEquals(
                "Your sign-in session has expired. Please sign in again",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1501, businessCode = 1501, message = "TokenExpiredError"))
            )
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertEquals(
                "当前服务器未找到对应记录或会议，请核对会议号与服务器地址",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1004, businessCode = 1004, message = "RecordNotFoundError"))
            )
            assertEquals(
                "会议密码错误",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 200002, businessCode = 200002, message = "MeetingPasswordError"))
            )
            assertEquals(
                "会议密码错误",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = -1, businessCode = 0, message = "MeetingPasswordError"))
            )
            assertEquals(
                "无权限访问或操作该会议",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 200003, businessCode = 200003, message = "MeetingAuthCheckError"))
            )
            assertEquals(
                "账号或密码错误",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 100002, businessCode = 100002, message = "PasswordErr"))
            )
            assertEquals(
                "账号不存在",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 100003, businessCode = 100003, message = "NotFoundAccountErr"))
            )
            assertEquals(
                "登录状态已过期，请重新登录",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1501, businessCode = 1501, message = "TokenExpiredError"))
            )
        }
    }

    @Test
    fun preservesPolicyLayerMessagesAndFallsBackCleanlyForUnknownErrors() {
        val policyErr = ApiError(
            code = OpenMeetingErrorCodes.INVALID_SERVICE_URL,
            layer = ApiFailureLayer.Policy,
            message = "Server URL must use HTTPS or a local address"
        )
        assertEquals("Server URL must use HTTPS or a local address", OpenMeetingErrorFormatter.localizeDetail(policyErr))

        val transportNetworkErr = ApiError(
            code = OpenMeetingErrorCodes.NETWORK_ERROR,
            layer = ApiFailureLayer.Network,
            message = "Connection timed out"
        )
        assertEquals("Connection timed out", OpenMeetingErrorFormatter.localizeDetail(transportNetworkErr))

        val unknownErr = ApiError(code = 987654, businessCode = 987654, layer = ApiFailureLayer.Business, message = "")
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertEquals("Action failed: Error code 987654", OpenMeetingErrorFormatter.format("Action failed", unknownErr))
        }
        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            val formattedUnknown = OpenMeetingErrorFormatter.format("操作失败", unknownErr)
            assertTrue(formattedUnknown == "操作失败：错误码 987654")
        }
    }

    @Test
    fun localizesArgsErrorWhenRawIsEmptyOrSymbolicButPreservesCustomMessage() {
        AppLocale.withLanguageForTest(AppLanguage.English) {
            assertEquals(
                "Invalid request parameters",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1001, businessCode = 1001, message = "ArgsError"))
            )
            assertEquals(
                "Invalid request parameters",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1001, businessCode = 1001, message = ""))
            )
            assertEquals(
                "controlled-denial",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1001, businessCode = 1001, message = "controlled-denial"))
            )
        }

        AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            assertEquals(
                "请求参数无效",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1001, businessCode = 1001, message = "ArgsError"))
            )
            assertEquals(
                "请求参数无效",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1001, businessCode = 1001, message = ""))
            )
            assertEquals(
                "controlled-denial",
                OpenMeetingErrorFormatter.localizeDetail(ApiError(code = 1001, businessCode = 1001, message = "controlled-denial"))
            )
        }
    }
}
