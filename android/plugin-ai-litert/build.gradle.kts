// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

plugins {
    alias(libs.plugins.android.application)
}

fun releaseSetting(variable: String, property: String): String? =
    providers.environmentVariable(variable).orElse(providers.gradleProperty(property)).orNull

val releaseStorePath = releaseSetting("COHAVORA_KEYSTORE_PATH", "cohavoraKeystorePath")
val releaseStorePassword = releaseSetting("COHAVORA_KEYSTORE_PASSWORD", "cohavoraKeystorePassword")
val releaseKeyAlias = releaseSetting("COHAVORA_KEY_ALIAS", "cohavoraKeyAlias")
val releaseKeyPassword = releaseSetting("COHAVORA_KEY_PASSWORD", "cohavoraKeyPassword")
val releaseSigner = releaseSetting("COHAVORA_SIGNER_SHA256", "cohavoraSignerSha256")
val verifyReleaseSigning = tasks.named("verifyReleaseSigning")

android {
    namespace = "com.cohavora.android.plugin.ai.litert"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.cohavora.android.plugin.ai.litert"
        minSdk = 24
        targetSdk = 35
        versionCode = 2
        versionName = "1.0.1"
        ndk.abiFilters.add("arm64-v8a")
    }

    signingConfigs {
        create("production") {
            storeFile = releaseStorePath?.takeIf { it.isNotBlank() }?.let { file(it) }
            storePassword = releaseStorePassword
            keyAlias = releaseKeyAlias
            keyPassword = releaseKeyPassword
        }
    }

    buildTypes {
        release {
            isMinifyEnabled = false
            signingConfig = signingConfigs.getByName("production")
        }
        create("localRelease") {
            initWith(getByName("release"))
            applicationIdSuffix = ".local"
            versionNameSuffix = "-local"
            signingConfig = signingConfigs.getByName("debug")
        }
    }

    packaging {
        jniLibs {
            useLegacyPackaging = true
        }
    }
}

dependencies {
    implementation("com.google.ai.edge.litert:litert:1.0.1")
    implementation("com.google.ai.edge.litert:litert-gpu:1.0.1")
    implementation("com.google.ai.edge.litert:litert-gpu-api:1.0.1")
}
