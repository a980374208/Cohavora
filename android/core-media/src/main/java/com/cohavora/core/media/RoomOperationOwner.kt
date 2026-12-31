// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import java.util.concurrent.ScheduledExecutorService
import java.util.concurrent.ScheduledFuture
import java.util.concurrent.TimeUnit

/**
 * Used exclusively on the room strand, including timeouts. A callback must claim
 * its own ticket before touching resources, even within the same room generation.
 */
internal class RoomOperationOwner(
    private val scheduler: ScheduledExecutorService,
    private val generation: () -> Long,
    private val closed: () -> Boolean,
) {
    fun isCurrent(epoch: Long): Boolean = !closed() && generation() == epoch

    inner class Slot {
        private var current: Ticket? = null
        private var deadline: ScheduledFuture<*>? = null

        inner class Ticket(private val epoch: Long) {
            fun claim(): Boolean {
                if (current !== this || !isCurrent(epoch)) return false
                cancel()
                return true
            }
        }

        fun start(timeoutMillis: Long, onTimeout: () -> Unit): Ticket {
            cancel()
            val ticket = Ticket(generation())
            current = ticket
            deadline = scheduler.schedule({
                if (ticket.claim()) onTimeout()
            }, timeoutMillis, TimeUnit.MILLISECONDS)
            return ticket
        }

        fun cancel(): Boolean {
            if (current == null) return false
            current = null
            val timer = deadline
            deadline = null
            timer?.cancel(false)
            return true
        }
    }
}
