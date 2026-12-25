// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import org.gradle.api.GradleException
import java.util.Properties

plugins {
    id("com.android.library")
    id("org.jetbrains.kotlin.android")
}

val explicitKernelLibrary = providers.gradleProperty("cohavoraJni").orNull
val debugKernelCandidate = layout.projectDirectory.file("../../out/build/kernel-android-arm64/libcohavora_kernel_jni.so").asFile
val releaseKernelCandidate = layout.projectDirectory.file("../../out/build/kernel-android-arm64-release/libcohavora_kernel_jni.so").asFile

fun resolveKernelLibrary(preferRelease: Boolean): File {
    explicitKernelLibrary?.takeIf { it.isNotBlank() }?.let { return file(it) }
    if (preferRelease) {
        // Release packaging must never silently fall back to debugKernelCandidate.
        return releaseKernelCandidate
    }
    return if (debugKernelCandidate.isFile) debugKernelCandidate else releaseKernelCandidate
}

val debugKernelOutput = layout.buildDirectory.dir("kernelJniDebug")
val releaseKernelOutput = layout.buildDirectory.dir("kernelJniRelease")

val verifyReleaseKernelLibrary by tasks.registering {
    group = "verification"
    description = "Fail-closed check ensuring release builds never package missing or debug native kernel binaries."
    doLast {
        val resolved = resolveKernelLibrary(preferRelease = true)
        if (!resolved.isFile) {
            val detail = if (explicitKernelLibrary.isNullOrBlank()) {
                "Missing release native kernel library at '${releaseKernelCandidate.absolutePath}' " +
                    "(fallback to debug '${debugKernelCandidate.absolutePath}' is forbidden for release builds). " +
                    "Build cohavora_kernel_jni (release) or pass -PcohavoraJni=<path>."
            } else {
                "Explicit -PcohavoraJni path '${resolved.absolutePath}' does not exist or is not a file."
            }
            throw GradleException(detail)
        }
    }
}

val stageDebugKernel by tasks.registering(Sync::class) {
    val input = resolveKernelLibrary(preferRelease = false)
    from(input) { rename { "libcohavora_kernel_jni.so" } }
    into(debugKernelOutput.map { it.dir("arm64-v8a") })
    doFirst {
        if (!input.isFile) {
            throw GradleException("Build cohavora_kernel_jni or pass -PcohavoraJni=<path>.")
        }
    }
}

val stageReleaseKernel by tasks.registering(Sync::class) {
    dependsOn(verifyReleaseKernelLibrary)
    val input = resolveKernelLibrary(preferRelease = true)
    from(input) { rename { "libcohavora_kernel_jni.so" } }
    into(releaseKernelOutput.map { it.dir("arm64-v8a") })
    doFirst {
        if (!input.isFile) {
            throw GradleException("Build cohavora_kernel_jni (release) or pass -PcohavoraJni=<path>.")
        }
    }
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

    sourceSets {
        getByName("debug").jniLibs.srcDir(debugKernelOutput)
        getByName("release").jniLibs.srcDir(releaseKernelOutput)
    }
    compileOptions {
        sourceCompatibility = JavaVersion.VERSION_17
        targetCompatibility = JavaVersion.VERSION_17
    }
    kotlinOptions.jvmTarget = "17"
}

tasks.matching { it.name == "preDebugBuild" }.configureEach {
    dependsOn(stageDebugKernel)
}
tasks.matching { it.name == "preReleaseBuild" }.configureEach {
    dependsOn(stageReleaseKernel)
}
