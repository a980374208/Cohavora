// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

plugins {
    alias(libs.plugins.android.library)
    alias(libs.plugins.kotlin.android)
}

val minimalLocales = providers.gradleProperty("cohavoraMinimalLocales")
    .map { raw ->
        when (raw.trim().lowercase()) {
            "true", "1" -> true
            "false", "0" -> false
            else -> throw org.gradle.api.GradleException(
                "Invalid -PcohavoraMinimalLocales='$raw' (expected true/false or 1/0)"
            )
        }
    }
    .getOrElse(true)

android {
    namespace = "com.cohavora.core.model"
    compileSdk = 35

    defaultConfig {
        minSdk = 24
        buildConfigField("boolean", "MINIMAL_LOCALES", minimalLocales.toString())
    }

    buildFeatures {
        buildConfig = true
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions.jvmTarget = "17"
}

dependencies {
    implementation(project(":core-kernel"))
}
