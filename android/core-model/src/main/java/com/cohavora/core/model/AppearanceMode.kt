// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * Four client appearance modes supporting instant hot switching. Follow system is enabled by default.
 */
enum class AppearanceMode(val key: String) {
    System("system"),
    Obsidian("obsidian"),
    Teal("teal"),
    BusinessLight("business_light");

    val displayNameRef: AppStringRef
        get() = when (this) {
            System -> S.model_appearance_system
            Obsidian -> S.model_appearance_obsidian
            Teal -> S.model_appearance_teal
            BusinessLight -> S.model_appearance_business_light
        }

    val displayName: String
        get() = AppStrings.get(displayNameRef)

    companion object {
        fun fromKey(key: String?): AppearanceMode = when (key?.trim()?.lowercase()) {
            "system", "auto" -> System
            "obsidian", "dark" -> Obsidian
            "teal" -> Teal
            "business_light", "light" -> BusinessLight
            else -> System
        }
    }
}

enum class VisualEffectMode(val key: String, val code: Int) {
    Simple("off", 0),
    Nebula("nebula", 1),
    // code 2 (legacy "moonlight") is reserved and falls back to Nebula
    Tide("tide", 3),
    Aurora("aurora", 4),
    Orbit("orbit", 5),
    Bokeh("bokeh", 6),
    Contours("contours", 7),
    Custom("custom", 8);

    companion object {
        fun fromKey(key: String?): VisualEffectMode {
            val normalized = key?.trim()?.lowercase()
            if (normalized == "moonlight") return Nebula
            if (normalized == "simple") return Simple
            return entries.firstOrNull { it.key == normalized } ?: Simple
        }

        fun fromStorageKey(key: String?): VisualEffectMode = fromKey(key)

        fun fromCode(code: Int): VisualEffectMode = when (code) {
            2 -> Nebula
            else -> entries.firstOrNull { it.code == code } ?: Simple
        }
    }
}
