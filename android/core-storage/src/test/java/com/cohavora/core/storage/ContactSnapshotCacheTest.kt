// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class ContactSnapshotCacheTest {
    private val server = "https://one.example/api"
    private val user = "alice"
    private val legacy = "2befaf7a0062f229"
    private val current = "$server:$user"

    private fun cache(prefs: AppSettingsStoreTest.InMemorySharedPreferences) =
        ContactSnapshotCache(prefs) { serverUrl, userId -> "${serverUrl.trimEnd('/')}:$userId" }

    @Test
    fun migratesCompleteLegacyRecordsAndRereadsThemAfterRestart() {
        val prefs = AppSettingsStoreTest.InMemorySharedPreferences()
        prefs.edit()
            .putString("${legacy}_snap", """{"contacts":[{"id":"friend"}],"groups":[]}""")
            .putString("${legacy}_org", """{"version":17,"depts":[{"id":"dept"}]}""")
            .putLong("${legacy}_seq", 9_007_199_254_740_993L)
            .commit()
        val cache = cache(prefs)
        assertEquals("friend", cache.loadSnapshot("$server/", user)?.contacts?.single()?.userId)
        assertEquals(17L, cache.loadOrgTree(server, user)?.treeVersion)
        assertEquals(9_007_199_254_740_993L, cache.loadEventSeq(server, user))
        assertTrue(prefs.contains("${current}_snap"))
        assertTrue(prefs.contains("${current}_org"))
        assertTrue(prefs.contains("${current}_seq"))

        prefs.edit().remove("${legacy}_snap").remove("${legacy}_org").commit()
        val restarted = cache(prefs)
        assertEquals("friend", restarted.loadSnapshot(server, user)?.contacts?.single()?.userId)
        assertEquals("dept", restarted.loadOrgTree(server, user)?.departments?.single()?.deptId)
        assertNull(restarted.loadSnapshot(server, "bob"))
        assertNull(restarted.loadOrgTree("https://two.example/api", user))
        assertEquals(0L, restarted.loadEventSeq("https://two.example/api", user))
        assertEquals(0L, restarted.loadEventSeq(server, "bob"))
        restarted.resetEventSeq(server, user)
        assertEquals(0L, cache(prefs).loadEventSeq(server, user))
    }

    @Test
    fun failedMigrationCanRetryAndIncompleteSnapshotsDoNotBecomeCurrent() {
        val prefs = AppSettingsStoreTest.InMemorySharedPreferences()
        prefs.edit()
            .putString("${legacy}_snap", """{"contacts":[],"groups":[]}""")
            .putString("${legacy}_org", """{"version":17,"depts":[{"id":"dept"},null]}""")
            .commit()
        prefs.rejectNextWrite = true
        assertTrue(cache(prefs).loadSnapshot(server, user)!!.contacts.isEmpty())
        assertTrue(prefs.contains("${legacy}_snap"))
        assertFalse(prefs.contains("${current}_snap"))
        assertTrue(cache(prefs).loadSnapshot(server, user)!!.contacts.isEmpty())
        assertTrue(prefs.contains("${current}_snap"))
        assertNull(cache(prefs).loadOrgTree(server, user))
        assertFalse(prefs.contains("${current}_org"))

        prefs.edit().putString("${current}_snap", """{"contacts":[]}""").commit()
        assertNull(cache(prefs).loadSnapshot(server, user))
    }

    @Test
    fun clearAccountRemovesScopedAndLegacyKeysWithoutAffectingOtherUsers() {
        val prefs = AppSettingsStoreTest.InMemorySharedPreferences()
        prefs.edit()
            .putString("${legacy}_snap", """{"contacts":[{"id":"friend"}],"groups":[]}""")
            .putString("${legacy}_org", """{"version":2,"depts":[]}""")
            .putLong("${legacy}_seq", 42L)
            .commit()
        val cache = cache(prefs)
        // Trigger migration to scoped keys while retaining legacy values
        cache.saveSnapshot(
            server,
            "bob",
            com.cohavora.core.model.ContactSnapshotData(
                serverTimeMs = 1L,
                pendingCount = 0L,
                contacts = emptyList(),
                groups = emptyList()
            )
        )
        assertEquals("friend", cache.loadSnapshot(server, user)?.contacts?.single()?.userId)
        assertTrue(prefs.contains("${current}_snap"))
        assertTrue(prefs.contains("${legacy}_snap"))

        cache.clearAccount(server, user)
        assertFalse(prefs.contains("${current}_snap"))
        assertFalse(prefs.contains("${current}_org"))
        assertFalse(prefs.contains("${current}_seq"))
        assertFalse(prefs.contains("${legacy}_snap"))
        assertFalse(prefs.contains("${legacy}_org"))
        assertFalse(prefs.contains("${legacy}_seq"))
        assertNull(cache.loadSnapshot(server, user))
        assertEquals(0L, cache.loadEventSeq(server, user))
        // Bob's scoped snapshot must remain intact
        assertTrue(cache.loadSnapshot(server, "bob") != null)
    }
}
