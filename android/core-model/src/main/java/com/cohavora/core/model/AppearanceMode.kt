// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/**
 * Three client appearance modes supporting instant hot switching. Plan C (Obsidian dark spatial fluid style) is enabled by default.
 */
enum class AppearanceMode(val key: String) {
    Obsidian("obsidian"),
    Teal("teal"),
    BusinessLight("business_light");

    val displayNameRef: AppStringRef
        get() = when (this) {
            Obsidian -> S.model_appearance_obsidian
            Teal -> S.model_appearance_teal
            BusinessLight -> S.model_appearance_business_light
        }

    val displayName: String
        get() = AppStrings.get(displayNameRef)

    companion object {
        fun fromKey(key: String?): AppearanceMode =
            entries.firstOrNull { it.key == key } ?: Obsidian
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
            return entries.firstOrNull { it.key == normalized } ?: Nebula
        }

        fun fromStorageKey(key: String?): VisualEffectMode = fromKey(key)

        fun fromCode(code: Int): VisualEffectMode =
            entries.firstOrNull { it.code == code } ?: Nebula
    }
}
