// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import java.util.Properties

plugins {
    alias(libs.plugins.android.library)
    alias(libs.plugins.kotlin.android)
}

android {
    namespace = "com.cohavora.core.media"
    compileSdk = 35

    providers.environmentVariable("ANDROID_NDK_HOME").orNull?.let { home ->
        ndkPath = home
        val metadata = Properties()
        file("$home/source.properties").inputStream().use(metadata::load)
        ndkVersion = metadata.getProperty("Pkg.Revision")
    }

    defaultConfig {
        minSdk = 24
        ndk.abiFilters.add("arm64-v8a")
        consumerProguardFiles("consumer-rules.pro")
    }
    providers.gradleProperty("cohavoraAsrAssets").orNull?.let { assets ->
        sourceSets.getByName("main").assets.srcDir(file(assets))
    }

    externalNativeBuild {
        ndkBuild {
            path = file("src/main/cpp/Android.mk")
        }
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
    api(project(":core-model"))
    api(project(":core-kernel"))
    implementation(project(":core-network"))
    implementation(platform(libs.androidx.compose.bom))
    implementation(libs.androidx.compose.ui)
    implementation(libs.kotlinx.coroutines.android)
    implementation(libs.okhttp)
    implementation("com.alphacephei:vosk-android:0.3.75@aar")
    implementation("net.java.dev.jna:jna:5.18.1@aar")
    implementation("com.google.ai.edge.litert:litert:1.0.1")
    implementation("com.google.ai.edge.litert:litert-gpu:1.0.1")
    implementation("com.google.ai.edge.litert:litert-gpu-api:1.0.1")
    implementation("com.qualcomm.qti:qnn-runtime:2.34.0")
    implementation("com.qualcomm.qti:qnn-litert-delegate:2.34.0")
}
