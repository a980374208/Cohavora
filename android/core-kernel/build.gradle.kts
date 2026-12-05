// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import java.util.Properties

plugins {
    id("com.android.library")
    id("org.jetbrains.kotlin.android")
}

val kernelLibrary = providers.gradleProperty("cohavoraJni")
    .orElse(layout.projectDirectory.file("../../out/build/kernel-android-arm64/libcohavora_kernel_jni.so").asFile.absolutePath)
val kernelOutput = layout.buildDirectory.dir("kernelJni")
val stageKernel by tasks.registering(Sync::class) {
    val input = file(kernelLibrary.get())
    from(input) { rename { "libcohavora_kernel_jni.so" } }
    into(kernelOutput.map { it.dir("arm64-v8a") })
    doFirst { require(input.isFile) { "Build cohavora_kernel_jni or pass -PcohavoraJni=<path>." } }
}

android {
    namespace = "com.cohavora.core.kernel"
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

    sourceSets.getByName("main").jniLibs.srcDir(kernelOutput)
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions.jvmTarget = "17"
}

tasks.matching { it.name == "preBuild" }.configureEach {
    dependsOn(stageKernel)
}
