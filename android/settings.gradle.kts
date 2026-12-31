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
    repositories {
        google()
        mavenCentral()
    }
}

rootProject.name = "CohavoraAndroid"

include(":app")
include(":core-kernel")
include(":core-model")
include(":core-designsystem")
include(":core-network")
include(":core-storage")
include(":core-media")
include(":feature-auth")
include(":feature-home")
include(":feature-meeting")
include(":feature-contacts")
include(":feature-whiteboard")
include(":feature-annotation")
include(":feature-settings")
include(":feature-channel")
include(":plugin-ai-litert")
include(":plugin-ai-qnn")
include(":plugin-asr")
