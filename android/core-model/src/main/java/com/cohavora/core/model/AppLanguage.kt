// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * User-selected UI language preference, aligned with desktop `MeetingUI::AppTranslation::Language`.
 */
enum class AppLanguage(val id: String) {
    System("system"),
    Chinese("zh_CN"),
    English("en_US");

    val displayNameRef: AppStringRef
        get() = when (this) {
            System -> S.model_lang_follow_system
            Chinese -> S.model_lang_zh_cn
            English -> S.model_lang_en_us
        }

    val displayName: String
        get() = AppStrings.get(displayNameRef)

    companion object {
        fun fromId(id: String?): AppLanguage = when (id?.trim()) {
            Chinese.id -> Chinese
            English.id -> English
            else -> System
        }
    }
}

/**
 * Concrete UI language after resolving [AppLanguage.System] against the host locale.
 */
enum class ResolvedAppLanguage {
    English,
    Chinese
}
