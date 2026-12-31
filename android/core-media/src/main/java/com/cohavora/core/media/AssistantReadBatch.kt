// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.media

import com.cohavora.kernel.runCatchingLogged
import org.json.JSONObject

/** One group of tool reads. Never run provider, scheduler or session code under this monitor. */
internal class AssistantReadBatch(
    val requests: List<Request>,
    private val schedule: ((Long, () -> Unit) -> Any?)?,
    private val unschedule: ((Any?) -> Unit)?,
) {
    class Request(val invocation: MeetingAssistantTools.Invocation, val fallback: JSONObject)
    data class Reply(val invocation: MeetingAssistantTools.Invocation, val payload: JSONObject)

    private class Slot {
        var payload: JSONObject? = null
        var cancel: (() -> Unit)? = null
    }

    private val slots = List(requests.size) { Slot() }
    private var remaining = requests.size
    private var closed = false
    private var launched = false
    private var timer: Any? = null
    private var deliver: ((List<Reply>) -> Unit)? = null

    fun launch(
        timeoutMs: Long,
        provider: (MeetingAssistantTools.Invocation, (JSONObject) -> Unit) -> (() -> Unit)?,
        onComplete: (List<Reply>) -> Unit,
    ) {
        synchronized(this) {
            if (closed) return
            check(deliver == null)
            deliver = onComplete
        }
        requests.forEachIndexed { index, request ->
            val slot = slots[index]
            if (synchronized(this) { closed }) return
            val handle = try {
                provider(request.invocation) { result -> complete(slot, result) }
            } catch (_: Exception) {
                complete(slot, failure("tool_read_failed"))
                null
            }
            // A provider can deliver inline, before returning its cancellation handle.
            // Claim that result now, even if the session processes it on another thread.
            if (handle == null) {
                complete(slot, request.fallback)
            } else {
                val retired = synchronized(this) {
                    if (!closed && slot.payload == null) slot.cancel = handle
                    closed && slot.payload == null
                }
                if (retired) cancelProvider(handle)
            }
        }
        val done = synchronized(this) {
            launched = true
            remaining == 0
        }
        if (done) {
            finish()
        } else if (schedule != null && !synchronized(this) { closed }) {
            val token = runCatchingLogged("AssistantReadBatch", "schedule_timeout") {
                schedule.invoke(timeoutMs) { finish(timedOut = true) }
            }.getOrNull()
            if (token == null) {
                finish(timedOut = true)
            } else {
                val obsolete = synchronized(this) {
                    if (!closed) timer = token
                    closed
                }
                if (obsolete) cancelTimer(token)
            }
        }
    }

    private fun complete(slot: Slot, result: JSONObject) {
        val done = synchronized(this) {
            if (closed || slot.payload != null) return
            slot.payload = result
            slot.cancel = null
            --remaining
            launched && remaining == 0
        }
        if (done) finish()
    }

    fun cancel() = finish(cancelled = true)

    private fun finish(cancelled: Boolean = false, timedOut: Boolean = false) {
        val callbacks: List<() -> Unit>
        val timeout: Any?
        val consumer: ((List<Reply>) -> Unit)?
        synchronized(this) {
            if (closed) return
            closed = true
            consumer = if (cancelled) null else deliver
            deliver = null
            timeout = timer
            timer = null
            callbacks = slots.mapNotNull { slot -> slot.cancel.also { slot.cancel = null } }
        }
        if (timeout != null && !timedOut) cancelTimer(timeout)
        callbacks.forEach(::cancelProvider)
        consumer?.invoke(requests.mapIndexed { index, request ->
            Reply(request.invocation, slots[index].payload ?: failure("tool_read_timeout"))
        })
    }

    private fun cancelTimer(token: Any) {
        runCatchingLogged("AssistantReadBatch", "cancel_timeout") { unschedule?.invoke(token) }
    }

    private fun cancelProvider(cancel: () -> Unit) {
        runCatchingLogged("AssistantReadBatch", "cancel_read") { cancel() }
    }

    private fun failure(reason: String) = JSONObject().put("ok", false).put("error", reason)
}
