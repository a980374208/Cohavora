// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.kernel.CohavoraLog
import com.cohavora.kernel.runCatchingLogged
import java.util.concurrent.CountDownLatch
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicReference

/** Settings borrows a source from the room runtime, which can outlive a meeting. */
internal class SettingsPreviewSources(
    private val submit: (onDiscard: () -> Unit, action: () -> Unit) -> Boolean,
    private val closed: () -> Boolean,
    private val create: (width: Int, height: Int) -> Long,
    private val attach: (Long) -> Boolean,
    private val detach: (Long) -> Boolean,
    private val destroy: (Long) -> Unit,
    private val timeoutMillis: Long = 5_000L,
) {
    // Only the room owner touches native resources. A session can retire effects
    // before the preview releases its source, including across a runtime rebind.
    private val needsDetach = mutableMapOf<Long, Boolean>()

    fun acquire(width: Int, height: Int): Long {
        if (closed()) return 0L
        val ready = CountDownLatch(1)
        // null = waiting, zero = caller left, otherwise a source offered by the owner.
        val offer = AtomicReference<Long?>(null)
        val submitted = submit(ready::countDown) {
            try {
                runCatchingLogged(TAG, "acquire_settings_preview_source") {
                    if (closed() || offer.get() != null) return@runCatchingLogged
                    val source = create(width.coerceAtLeast(160), height.coerceAtLeast(120))
                    if (source != 0L) offerOnOwner(source, offer)
                }
            } finally {
                ready.countDown()
            }
        }
        if (!submitted) return 0L
        val completed = try {
            ready.await(timeoutMillis, TimeUnit.MILLISECONDS)
        } catch (_: InterruptedException) {
            Thread.currentThread().interrupt()
            false
        }
        val source = offer.getAndSet(0L) ?: return 0L
        if (completed && !closed()) return source
        // The owner won the race with timeout/interruption just before signalling.
        release(source)
        return 0L
    }

    private fun offerOnOwner(source: Long, offer: AtomicReference<Long?>) {
        var offered = false
        needsDetach[source] = false
        try {
            if (closed() || offer.get() != null) return
            needsDetach[source] = true // attach can throw after partially binding.
            if (!attach(source)) {
                CohavoraLog.i(TAG, "Room", "settings preview attachVideoSource returned false")
            }
            offered = !closed() && offer.compareAndSet(null, source)
        } finally {
            if (!offered) retireOnOwner(source)
        }
    }

    fun release(source: Long) {
        if (source != 0L) submit({}) { retireOnOwner(source) }
    }

    fun effectsRetiredOnOwner() {
        needsDetach.entries.forEach { it.setValue(false) }
    }

    fun closeOnOwner() {
        needsDetach.keys.toList().forEach(::retireOnOwner)
    }

    private fun retireOnOwner(source: Long) {
        val bound = needsDetach.remove(source) ?: return
        try {
            if (bound) runCatchingLogged(TAG, "detach_settings_preview_source") { detach(source) }
        } finally {
            runCatchingLogged(TAG, "destroy_settings_preview_source") { destroy(source) }
        }
    }

    private companion object {
        const val TAG = "CohavoraE2E"
    }
}
