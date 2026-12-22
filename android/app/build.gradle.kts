// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import java.io.IOException
import java.net.URI
import java.security.GeneralSecurityException
import java.security.KeyStore
import java.security.MessageDigest
import java.security.cert.X509Certificate
import java.util.HexFormat
import javax.naming.ldap.LdapName

plugins {
    alias(libs.plugins.android.application)
    alias(libs.plugins.kotlin.android)
}

fun releaseSetting(variable: String, property: String): String? =
    providers.environmentVariable(variable).orElse(providers.gradleProperty(property)).orNull

val releaseStorePath = releaseSetting("COHAVORA_KEYSTORE_PATH", "cohavoraKeystorePath")
val releaseStorePassword = releaseSetting("COHAVORA_KEYSTORE_PASSWORD", "cohavoraKeystorePassword")
val releaseKeyAlias = releaseSetting("COHAVORA_KEY_ALIAS", "cohavoraKeyAlias")
val releaseKeyPassword = releaseSetting("COHAVORA_KEY_PASSWORD", "cohavoraKeyPassword")
val releaseSigner = releaseSetting("COHAVORA_SIGNER_SHA256", "cohavoraSignerSha256")
val directUpdatePrimary = releaseSetting("COHAVORA_ANDROID_UPDATE_PRIMARY_URL", "cohavoraAndroidUpdatePrimaryUrl")
val directUpdateFallback = releaseSetting("COHAVORA_ANDROID_UPDATE_FALLBACK_URL", "cohavoraAndroidUpdateFallbackUrl")
val directUpdateKey = releaseSetting("COHAVORA_ANDROID_UPDATE_PUBLIC_KEY_HEX", "cohavoraAndroidUpdatePublicKeyHex")
val miPushAppId = releaseSetting("COHAVORA_MIPUSH_APP_ID", "cohavoraMiPushAppId")
val miPushAppKey = releaseSetting("COHAVORA_MIPUSH_APP_KEY", "cohavoraMiPushAppKey")
val fcmAppId = releaseSetting("COHAVORA_FCM_APP_ID", "cohavoraFcmAppId")
val fcmApiKey = releaseSetting("COHAVORA_FCM_API_KEY", "cohavoraFcmApiKey")
val fcmProjectId = releaseSetting("COHAVORA_FCM_PROJECT_ID", "cohavoraFcmProjectId")
val fcmSenderId = releaseSetting("COHAVORA_FCM_SENDER_ID", "cohavoraFcmSenderId")

val miPushLibsDir = file("libs")
val hasMiPushSdk = miPushLibsDir.isDirectory &&
    (miPushLibsDir.listFiles()?.any { f ->
        f.isFile && f.name.startsWith("MiPush_SDK_Client", ignoreCase = true) &&
            (f.name.endsWith(".aar", ignoreCase = true) || f.name.endsWith(".jar", ignoreCase = true))
    } == true)

fun buildStringLiteral(value: String?) =
    "\"" + value.orEmpty().replace("\\", "\\\\").replace("\"", "\\\"")
        .replace("\r", "\\r").replace("\n", "\\n").replace("\t", "\\t") + "\""

val bundlePackaging = providers.gradleProperty("cohavoraBundlePackaging")
    .map { it.equals("true", ignoreCase = true) || it == "1" }
    .getOrElse(false)

android {
    namespace = "com.cohavora.android"
    compileSdk = 35

    defaultConfig {
        applicationId = "com.cohavora.android"
        minSdk = 24
        targetSdk = 35
        versionCode = 1
        versionName = "1.0.0"
        manifestPlaceholders["cohavoraAppLabel"] = "Cohavora"
        manifestPlaceholders["cohavoraPluginSuffix"] = ""
        ndk.abiFilters.add("arm64-v8a")
        buildConfigField("String", "UPDATE_PRIMARY_URL", "\"\"")
        buildConfigField("String", "UPDATE_FALLBACK_URL", "\"\"")
        buildConfigField("String", "UPDATE_PUBLIC_KEY_HEX", "\"\"")
        buildConfigField("String", "MIPUSH_APP_ID", buildStringLiteral(miPushAppId))
        buildConfigField("String", "MIPUSH_APP_KEY", buildStringLiteral(miPushAppKey))
        buildConfigField("String", "FCM_APP_ID", buildStringLiteral(fcmAppId))
        buildConfigField("String", "FCM_API_KEY", buildStringLiteral(fcmApiKey))
        buildConfigField("String", "FCM_PROJECT_ID", buildStringLiteral(fcmProjectId))
        buildConfigField("String", "FCM_SENDER_ID", buildStringLiteral(fcmSenderId))
    }

    androidResources {
        localeFilters += listOf("en", "zh", "zh-rCN")
    }

    sourceSets {
        getByName("main") {
            if (hasMiPushSdk) {
                java.srcDir("src/mipushEnabled/java")
            } else {
                java.srcDir("src/mipushStub/java")
            }
        }
        getByName("debug") {
            java.srcDir("src/automationWsEnabled/java")
        }
        getByName("release") {
            java.srcDir("src/automationWsStub/java")
        }
        create("localRelease") {
            java.srcDir("src/automationWsEnabled/java")
        }
        create("directRelease") {
            java.srcDir("src/automationWsStub/java")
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
            isMinifyEnabled = true
            isShrinkResources = true
            proguardFiles(
                getDefaultProguardFile("proguard-android-optimize.txt"),
                "proguard-rules.pro"
            )
            signingConfig = signingConfigs.getByName("production")
        }
        create("localRelease") {
            initWith(getByName("release"))
            matchingFallbacks += listOf("release")
            applicationIdSuffix = ".local"
            versionNameSuffix = "-local"
            manifestPlaceholders["cohavoraAppLabel"] = "Cohavora Local"
            manifestPlaceholders["cohavoraPluginSuffix"] = ".local"
            signingConfig = signingConfigs.getByName("debug")
        }
        create("directRelease") {
            initWith(getByName("release"))
            matchingFallbacks += listOf("release")
            buildConfigField("String", "UPDATE_PRIMARY_URL", buildStringLiteral(directUpdatePrimary))
            buildConfigField("String", "UPDATE_FALLBACK_URL", buildStringLiteral(directUpdateFallback))
            buildConfigField("String", "UPDATE_PUBLIC_KEY_HEX", buildStringLiteral(directUpdateKey))
        }
    }

    buildFeatures.compose = true
    buildFeatures.buildConfig = true
    composeOptions.kotlinCompilerExtensionVersion = libs.versions.composeCompiler.get()

    packaging {
        jniLibs {
            useLegacyPackaging = !bundlePackaging
        }
        resources {
            excludes += setOf(
                "DebugProbesKt.bin",
                "/META-INF/{AL2.0,LGPL2.1}",
                "/META-INF/*.kotlin_module",
                "/META-INF/*.version",
                "kotlin/**/*.kotlin_builtins",
                "/*.properties",
                "/*.proto",
                "kotlin-tooling-metadata.json"
            )
        }
    }

    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions.jvmTarget = "17"
}

val verifyReleaseSigning by tasks.registering {
    group = "verification"
    description = "Verify the configured production keystore and distribution certificate."
    doLast {
        val storePath = releaseStorePath?.takeIf(String::isNotBlank)
        val alias = releaseKeyAlias?.takeIf(String::isNotBlank)
        val expected = releaseSigner?.replace(":", "")?.lowercase()
        if (storePath == null || releaseStorePassword.isNullOrEmpty() || alias == null ||
            releaseKeyPassword.isNullOrEmpty() || expected == null || !expected.matches(Regex("[0-9a-f]{64}"))) {
            throw GradleException("Release signing requires a keystore, passwords, key alias, and the channel certificate SHA-256. Use assembleLocalRelease for local testing.")
        }
        val password = releaseStorePassword.toCharArray()
        val keyPassword = releaseKeyPassword.toCharArray()
        val certificate = try {
            val store = KeyStore.getInstance(file(storePath), password)
            val cert = store.getCertificate(alias) as? X509Certificate
            if (cert == null || store.getKey(alias, keyPassword) !is java.security.PrivateKey) {
                throw GradleException("The release signing alias must have an X.509 certificate and private key.")
            }
            cert.checkValidity()
            cert
        } catch (_: GeneralSecurityException) {
            throw GradleException("Unable to validate the release signing key or certificate.")
        } catch (_: IOException) {
            throw GradleException("Unable to open the release keystore.")
        } finally {
            password.fill('\u0000')
            keyPassword.fill('\u0000')
        }
        val debugSubject = LdapName(certificate.subjectX500Principal.name).rdns.any {
            it.type.equals("CN", ignoreCase = true) &&
                it.value.toString().equals("Android Debug", ignoreCase = true)
        }
        if (alias.equals("androiddebugkey", ignoreCase = true) || debugSubject) {
            throw GradleException("The Android debug key is reserved for local builds.")
        }
        val actual = HexFormat.of().formatHex(MessageDigest.getInstance("SHA-256").digest(certificate.encoded))
        if (actual != expected) {
            throw GradleException("Release signing certificate SHA-256 does not match the configured channel.")
        }
    }
}

tasks.matching { it.name in setOf("preReleaseBuild", "validateSigningRelease", "signReleaseBundle") }
    .configureEach { dependsOn(verifyReleaseSigning) }

val verifyDirectUpdateConfig by tasks.registering {
    dependsOn(verifyReleaseSigning)
    doLast {
        fun validUrl(value: String): Boolean = runCatching {
            val url = URI(value)
            url.scheme.equals("https", ignoreCase = true) && !url.host.isNullOrBlank() &&
                url.rawUserInfo == null && url.rawFragment == null && (url.port == -1 || url.port == 443)
        }.getOrDefault(false)
        if (directUpdatePrimary.isNullOrEmpty() || !validUrl(directUpdatePrimary) ||
            (!directUpdateFallback.isNullOrEmpty() && !validUrl(directUpdateFallback)) ||
            directUpdateKey?.matches(Regex("[0-9a-fA-F]{64}")) != true) {
            throw GradleException("DirectRelease requires an HTTPS update manifest and a 32-byte Ed25519 public key.")
        }
    }
}
tasks.matching { it.name in setOf("preDirectReleaseBuild", "validateSigningDirectRelease", "signDirectReleaseBundle") }
    .configureEach { dependsOn(verifyDirectUpdateConfig) }

dependencies {
    implementation(project(":core-kernel"))
    implementation(project(":core-model"))
    implementation(project(":core-designsystem"))
    implementation(project(":core-network"))
    implementation(project(":core-storage"))
    implementation(project(":core-media"))

    implementation(project(":feature-auth"))
    implementation(project(":feature-home"))
    implementation(project(":feature-meeting"))
    implementation(project(":feature-contacts"))
    implementation(project(":feature-whiteboard"))
    implementation(project(":feature-annotation"))
    implementation(project(":feature-settings"))

    implementation(libs.androidx.activity.compose)
    implementation(libs.androidx.navigation.compose)
    implementation(libs.androidx.lifecycle.runtime.ktx)
    implementation(libs.androidx.lifecycle.viewmodel.compose)
    implementation(libs.kotlinx.coroutines.android)
    implementation(libs.okhttp)
    implementation(libs.firebase.messaging)
    if (hasMiPushSdk) {
        implementation(fileTree(mapOf("dir" to "libs", "include" to listOf("MiPush_SDK_Client*.aar", "MiPush_SDK_Client*.jar"))))
    }
}
