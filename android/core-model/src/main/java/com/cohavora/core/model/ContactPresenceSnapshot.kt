// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

/** Account-owned view of the latest server observation for each contact. */
class ContactPresenceSnapshot {
    private val records = mutableMapOf<String, UserPresenceItem>()

    operator fun get(userId: String): UserPresenceItem? = records[userId]

    fun update(item: UserPresenceItem): Boolean {
        if (item.userId.isBlank()) return false
        val previous = records[item.userId]
        if (previous != null && item.updatedAtMs < previous.updatedAtMs) return false
        records[item.userId] = item
        return previous == null || previous.status != item.status || previous.meetingId != item.meetingId
    }

    fun clear() = records.clear()
}
