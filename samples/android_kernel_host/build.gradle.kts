// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import java.util.Properties

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

project(":core-kernel").layout.buildDirectory.set(layout.buildDirectory.dir("shared-core-kernel"))

android {
    namespace = "com.cohavora.host"
    compileSdk = 35
    providers.environmentVariable("ANDROID_NDK_HOME").orNull?.let { home ->
        ndkPath = home
        val metadata = Properties()
        file("$home/source.properties").inputStream().use(metadata::load)
        ndkVersion = metadata.getProperty("Pkg.Revision")
    }

    defaultConfig {
        applicationId = "com.cohavora.host"
        minSdk = 24
        targetSdk = 35
        versionCode = 1
        versionName = "0.1.0"
        ndk.abiFilters.add("arm64-v8a")
    }

    buildFeatures.compose = true
    buildFeatures.buildConfig = true
    composeOptions.kotlinCompilerExtensionVersion = "1.5.11"
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions.jvmTarget = "17"
}

dependencies {
    implementation(project(":core-kernel"))
    implementation(platform("androidx.compose:compose-bom:2024.04.01"))
    implementation("androidx.activity:activity-compose:1.9.0")
    implementation("androidx.compose.material3:material3")
    implementation("androidx.lifecycle:lifecycle-viewmodel:2.7.0")
    implementation("androidx.lifecycle:lifecycle-runtime-ktx:2.7.0")
}
