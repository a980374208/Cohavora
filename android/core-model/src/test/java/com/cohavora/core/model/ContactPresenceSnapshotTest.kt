// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ContactPresenceSnapshotTest {
    @Test
    fun keepsFreshestPresenceUntilTheAccountIsRetired() {
        val snapshot = ContactPresenceSnapshot()
        val online = UserPresenceItem("same-id", PresenceStatus.Online, updatedAtMs = 20)
        assertTrue(snapshot.update(online))
        assertFalse(snapshot.update(online.copy(updatedAtMs = 30)))
        assertFalse(snapshot.update(online.copy(status = PresenceStatus.Offline, updatedAtMs = 25)))
        assertEquals(PresenceStatus.Online, snapshot["same-id"]?.status)
        assertTrue(snapshot.update(online.copy(status = PresenceStatus.Away, updatedAtMs = 30)))
        snapshot.clear()
        assertNull(snapshot["same-id"])
        assertTrue(snapshot.update(online.copy(status = PresenceStatus.Offline, updatedAtMs = 1)))
        assertEquals(PresenceStatus.Offline, snapshot["same-id"]?.status)
    }
}
