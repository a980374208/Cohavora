// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.Manifest
import com.cohavora.core.media.StartupPermissionRequest
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.asStateFlow
import java.util.UUID

/** Main-thread routing for RequestMultiplePermissions, whose result carries no room identity. */
internal class StartupPermissionRouter private constructor(initial: Slot) {
    constructor() : this(Slot())

    // Rotate the launcher registration only after its result. A pending room change
    // must neither replace the owner nor register a second permission dialog.
    data class Registration(val process: Long, val completed: Long)
    data class Slot(val completed: Long = 0L, val owner: Long = 0L) {
        val registration = Registration(processScope, completed)
    }

    private val current = MutableStateFlow(initial)
    val slot = current.asStateFlow()

    fun offer(
        registration: Registration,
        request: StartupPermissionRequest?,
        granted: (String) -> Boolean,
        launch: (Array<String>) -> Unit,
        resolve: (Long, Boolean, Boolean) -> Unit,
    ) {
        val previous = current.value
        if (request == null || previous.registration != registration || previous.owner != 0L ||
            request.sessionGeneration <= previous.completed
        ) return
        val missing = buildList {
            if (request.requestMic && !granted(Manifest.permission.RECORD_AUDIO)) add(Manifest.permission.RECORD_AUDIO)
            if (request.requestCamera && !granted(Manifest.permission.CAMERA)) add(Manifest.permission.CAMERA)
        }
        current.value = previous.copy(owner = request.sessionGeneration)
        if (missing.isEmpty()) {
            finish(registration, emptyMap(), granted, resolve)
            return
        }
        try {
            launch(missing.toTypedArray())
        } catch (_: Exception) {
            finish(registration, emptyMap(), granted, resolve)
        }
    }

    fun finish(
        registration: Registration,
        results: Map<String, Boolean>,
        granted: (String) -> Boolean,
        resolve: (Long, Boolean, Boolean) -> Unit,
    ) {
        val active = current.value
        if (active.registration != registration || active.owner == 0L) return
        current.value = Slot(completed = active.owner)
        fun allowed(permission: String) = granted(permission) || results[permission] == true
        resolve(active.owner, allowed(Manifest.permission.RECORD_AUDIO), allowed(Manifest.permission.CAMERA))
    }

    fun save(): LongArray = current.value.let { longArrayOf(processScope, it.completed, it.owner) }

    companion object {
        // The app owns a single engine. Its generation counter starts over on process death.
        private val processScope = UUID.randomUUID().mostSignificantBits

        fun restore(saved: LongArray): StartupPermissionRouter {
            if (saved.size != 3 || saved[0] != processScope || saved[1] < 0L ||
                (saved[2] != 0L && saved[2] <= saved[1])
            ) return StartupPermissionRouter()
            return StartupPermissionRouter(Slot(saved[1], saved[2]))
        }
    }
}
