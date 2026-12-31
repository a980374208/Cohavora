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

val htpTiers = listOf("68", "69", "73", "75", "79")
val commonQnnExcludes = setOf(
    "**/libQnnGpu.so",
    "**/libQnnDsp.so",
    "**/libQnnDspV66Skel.so",
    "**/libQnnDspV66Stub.so"
)

android {
    namespace = "com.cohavora.android.plugin.ai.qnn"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.cohavora.android.plugin.ai.qnn"
        minSdk = 24
        targetSdk = 35
        versionCode = 3
        versionName = "1.1.0"
        ndk.abiFilters.add("arm64-v8a")
    }

    flavorDimensions += "htpArch"
    productFlavors {
        for (tier in htpTiers) {
            create("v$tier") {
                dimension = "htpArch"
                versionNameSuffix = "-v$tier"
            }
        }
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
            excludes += commonQnnExcludes
        }
    }
}

androidComponents {
    onVariants { variant ->
        val selectedTier = variant.productFlavors
            .firstOrNull { it.first == "htpArch" }
            ?.second
            ?.removePrefix("v")
            ?: return@onVariants
        val excluded = htpTiers.filter { it != selectedTier }.flatMap { other ->
            listOf(
                "**/libQnnHtpV${other}Skel.so",
                "**/libQnnHtpV${other}Stub.so"
            )
        }
        variant.packaging.jniLibs.excludes.addAll(excluded)
    }
}

dependencies {
    implementation("com.qualcomm.qti:qnn-runtime:2.34.0")
    implementation("com.qualcomm.qti:qnn-litert-delegate:2.34.0")
}
