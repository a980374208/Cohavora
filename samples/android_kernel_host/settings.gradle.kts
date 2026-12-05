// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

pluginManagement {
    repositories {
        google()
        mavenCentral()
        gradlePluginPortal()
    }
}

dependencyResolutionManagement {
    repositoriesMode.set(RepositoriesMode.FAIL_ON_PROJECT_REPOS)
    versionCatalogs {
        create("libs") { from(files("../../android/gradle/libs.versions.toml")) }
    }
    repositories {
        google()
        mavenCentral()
    }
}

rootProject.name = "CohavoraAndroidHost"
include(":core-kernel")
project(":core-kernel").projectDir = file("../../android/core-kernel")
