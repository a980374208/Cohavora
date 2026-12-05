// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import android.content.Context
import android.net.ConnectivityManager
import android.net.LinkProperties
import android.net.Network
import android.net.RouteInfo
import com.cohavora.core.model.SystemNetworkHint
import com.cohavora.kernel.SessionLifecycleNative
import java.util.concurrent.RejectedExecutionException
import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.TimeUnit
import java.util.concurrent.atomic.AtomicBoolean

internal enum class NetworkPresence { Unknown, Missing, Present }

internal fun classifySystemNetworkHint(
    previous: NetworkPresence,
    current: NetworkPresence,
    differentPath: Boolean
): SystemNetworkHint = SystemNetworkHint.entries[
    SessionLifecycleNative.observeOsNetworkPath(previous.ordinal, current.ordinal, differentPath)
]

/** One observer per active meeting. Platform callbacks only enqueue an owner-side resample. */
internal class SystemNetworkMonitor(
    context: Context,
    private val owner: ScheduledExecutorService,
    private val onHint: (SystemNetworkHint) -> Unit
) : AutoCloseable {
    private class Path(val network: Network, val routes: Set<RouteInfo>?) {
        fun differsFrom(other: Path) =
            network != other.network || (routes != null && other.routes != null && routes != other.routes)
    }

    private val manager = context.getSystemService(ConnectivityManager::class.java)
    private val closed = AtomicBoolean(false)
    private val queued = AtomicBoolean(false)
    private var registered = false
    private var presence = NetworkPresence.Unknown
    private var path: Path? = null
    private val callback = object : ConnectivityManager.NetworkCallback() {
        override fun onAvailable(network: Network) = scheduleSample()
        override fun onLost(network: Network) = scheduleSample()
        override fun onLinkPropertiesChanged(network: Network, linkProperties: LinkProperties) = scheduleSample()
    }

    fun start(): Boolean {
        if (manager == null || closed.get()) return false
        registered = runCatching { manager.registerDefaultNetworkCallback(callback) }.isSuccess
        if (registered) scheduleSample()
        return registered
    }

    private fun scheduleSample() {
        if (closed.get() || !queued.compareAndSet(false, true)) return
        try {
            owner.schedule({
                queued.set(false)
                if (!closed.get()) sample()
            }, 350L, TimeUnit.MILLISECONDS)
        } catch (_: RejectedExecutionException) {
            queued.set(false)
        }
    }

    private fun sample() {
        val service = manager ?: return
        val next = try {
            service.activeNetwork?.let { network ->
                val routes = service.getLinkProperties(network)?.routes?.filter { it.isDefaultRoute }?.toSet()
                if (service.activeNetwork != network) {
                    scheduleSample()
                    return
                }
                Path(network, routes)
            }
        } catch (_: RuntimeException) {
            return // Failed OS observation has no bearing on the Room.
        }
        val current = if (next == null) NetworkPresence.Missing else NetworkPresence.Present
        val differentPath = next != null && path?.let { next.differsFrom(it) } == true
        val hint = classifySystemNetworkHint(presence, current, differentPath)
        presence = current
        // A temporarily unavailable route list must not erase a known baseline.
        val old = path
        if (next == null || next.routes != null || old == null || old.network != next.network) path = next
        if (hint != SystemNetworkHint.None) onHint(hint)
    }

    override fun close() {
        if (!closed.compareAndSet(false, true)) return
        if (registered) runCatching { manager?.unregisterNetworkCallback(callback) }
        registered = false
        path = null
    }
}
