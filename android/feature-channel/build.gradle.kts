// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

plugins {
    alias(libs.plugins.android.library)
    alias(libs.plugins.kotlin.android)
}

android {
    namespace = "com.cohavora.feature.channel"
    compileSdk = 35

    defaultConfig {
        minSdk = 24
    }

    buildFeatures.compose = true
    composeOptions.kotlinCompilerExtensionVersion = libs.versions.composeCompiler.get()

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions.jvmTarget = "17"
}

dependencies {
    implementation(project(":core-kernel"))
    implementation(project(":core-model"))
    implementation(project(":core-designsystem"))
    implementation(project(":core-network"))
    implementation(project(":core-storage"))
    implementation(project(":core-media"))
    implementation(libs.androidx.activity.compose)
    implementation(libs.kotlinx.coroutines.android)
}
