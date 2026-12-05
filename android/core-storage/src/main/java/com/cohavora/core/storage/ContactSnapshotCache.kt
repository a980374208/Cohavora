// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.Context
import android.content.SharedPreferences
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactSnapshotData
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.OrgDepartmentUi
import com.cohavora.core.model.OrgTreeData
import com.cohavora.core.model.PresenceStatus
import java.security.MessageDigest
import org.json.JSONArray
import org.json.JSONObject

/**
 * Contact snapshot and event-stream cursor (since_seq) cache isolated by accountScope (serverBaseUrl + userId).
 * Lets the app render contacts and org tree immediately on relaunch and incrementally fetch missed offline events via since_seq.
 */
class ContactSnapshotCache internal constructor(
    private val prefs: SharedPreferences,
    private val deriveScope: (String, String) -> String? = ::accountScope
) {
    constructor(context: Context) : this(
        context.applicationContext.getSharedPreferences("cohavora_contact_cache", Context.MODE_PRIVATE)
    )

    @Synchronized
    fun saveEventSeq(serverUrl: String, userId: String, seq: Long) {
        if (seq <= 0L) return
        val key = deriveScope(serverUrl, userId)?.plus("_seq") ?: return
        val prev = loadEventSeq(serverUrl, userId)
        if (seq > prev) {
            prefs.edit().putLong(key, seq).apply()
        }
    }

    @Synchronized
    fun loadEventSeq(serverUrl: String, userId: String): Long {
        val keys = readKey(serverUrl, userId, "_seq") ?: return 0L
        val value = runCatching { prefs.getLong(keys.read, -1L) }.getOrDefault(-1L)
        if (value < 0L) return 0L
        if (keys.needsMigration) prefs.edit().putLong(keys.current, value).commit()
        return value
    }

    @Synchronized
    fun resetEventSeq(serverUrl: String, userId: String) {
        val key = deriveScope(serverUrl, userId)?.plus("_seq") ?: return
        prefs.edit().putLong(key, 0L).apply()
    }

    @Synchronized
    fun clearAccount(serverUrl: String, userId: String) {
        val scope = deriveScope(serverUrl, userId)
        val legacyDigest = MessageDigest.getInstance("SHA-256")
            .digest("${serverUrl.trimEnd('/')}|$userId".toByteArray())
            .take(8)
            .joinToString("") { "%02x".format(it) }
        val editor = prefs.edit()
        var changed = false
        for (suffix in listOf("_snap", "_org", "_seq")) {
            if (scope != null) {
                val scopedKey = scope + suffix
                if (prefs.contains(scopedKey)) {
                    editor.remove(scopedKey)
                    changed = true
                }
            }
            val legacyKey = legacyDigest + suffix
            if (prefs.contains(legacyKey)) {
                editor.remove(legacyKey)
                changed = true
            }
        }
        if (changed) editor.apply()
    }

    @Synchronized
    fun saveSnapshot(serverUrl: String, userId: String, snapshot: ContactSnapshotData) {
        val key = deriveScope(serverUrl, userId)?.plus("_snap") ?: return
        val root = JSONObject()
            .put("serverTimeMs", snapshot.serverTimeMs)
            .put("pendingCount", snapshot.pendingCount)
            .put("groups", JSONArray().apply {
                snapshot.groups.forEach { g ->
                    put(JSONObject().put("id", g.groupId).put("name", g.name).put("sort", g.sortOrder))
                }
            })
            .put("contacts", JSONArray().apply {
                snapshot.contacts.forEach { c ->
                    put(
                        JSONObject()
                            .put("id", c.userId)
                            .put("name", c.name)
                            .put("short", c.shortName)
                            .put("dept", c.department)
                            .put("title", c.title)
                            .put("group", c.groupId)
                            .put("groups", JSONArray(c.groupIds))
                            .put("starred", c.starred)
                            .put("pmi", c.personalMeetingCode)
                            .put("email", c.email)
                            .put("color", c.avatarColorHex)
                            .put("remark", c.remark)
                            .put("sig", c.signature)
                            .put("phone", c.phone)
                    )
                }
            })
        prefs.edit().putString(key, root.toString()).apply()
    }

    @Synchronized
    fun loadSnapshot(serverUrl: String, userId: String): ContactSnapshotData? {
        return loadJsonSnapshot(serverUrl, userId, "_snap") { root ->
            val groupsArr = root.getJSONArray("groups")
            val groups = ArrayList<ContactGroupUi>(groupsArr.length())
            for (i in 0 until groupsArr.length()) {
                val g = groupsArr.getJSONObject(i)
                groups.add(ContactGroupUi(g.getString("id"), g.optString("name"), g.optInt("sort", i)))
            }
            val contactsArr = root.getJSONArray("contacts")
            val contacts = ArrayList<ContactUi>(contactsArr.length())
            for (i in 0 until contactsArr.length()) {
                val c = contactsArr.getJSONObject(i)
                val gIdsArr = c.optJSONArray("groups")
                val gIds = mutableListOf<String>()
                if (gIdsArr != null) {
                    for (j in 0 until gIdsArr.length()) {
                        val s = gIdsArr.optString(j)
                        if (s.isNotEmpty()) gIds.add(s)
                    }
                }
                val gid = c.optString("group", "")
                contacts.add(
                    ContactUi(
                        userId = c.getString("id"),
                        name = c.optString("name"),
                        shortName = c.optString("short"),
                        department = c.optString("dept"),
                        title = c.optString("title"),
                        status = PresenceStatus.Offline,
                        statusDetail = PresenceStatus.Offline.label,
                        groupId = gid,
                        groupIds = if (gIds.isNotEmpty()) gIds else if (gid.isNotEmpty()) listOf(gid) else emptyList(),
                        starred = c.optBoolean("starred", false),
                        personalMeetingCode = c.optString("pmi"),
                        email = c.optString("email"),
                        avatarColorHex = c.optLong("color", 0xFF0969DA),
                        remark = c.optString("remark", ""),
                        signature = c.optString("sig", ""),
                        phone = c.optString("phone", "")
                    )
                )
            }
            ContactSnapshotData(
                serverTimeMs = root.optLong("serverTimeMs", 0L),
                pendingCount = root.optLong("pendingCount", 0L),
                contacts = contacts,
                groups = groups
            )
        }
    }

    @Synchronized
    fun saveOrgTree(serverUrl: String, userId: String, orgTree: OrgTreeData) {
        val key = deriveScope(serverUrl, userId)?.plus("_org") ?: return
        val root = JSONObject()
            .put("version", orgTree.treeVersion)
            .put("vis", orgTree.memberVisibility)
            .put("depts", JSONArray().apply {
                orgTree.departments.forEach { d ->
                    put(
                        JSONObject()
                            .put("id", d.deptId)
                            .put("pid", d.parentId)
                            .put("name", d.name)
                            .put("path", d.path)
                            .put("cnt", d.descendantMemberCount)
                            .put("sort", d.sortOrder)
                    )
                }
            })
        prefs.edit().putString(key, root.toString()).apply()
    }

    @Synchronized
    fun loadOrgTree(serverUrl: String, userId: String): OrgTreeData? {
        return loadJsonSnapshot(serverUrl, userId, "_org") { root ->
            val arr = root.getJSONArray("depts")
            val depts = ArrayList<OrgDepartmentUi>(arr.length())
            for (i in 0 until arr.length()) {
                val d = arr.getJSONObject(i)
                depts.add(
                    OrgDepartmentUi(
                        deptId = d.getString("id"),
                        parentId = d.optString("pid"),
                        name = d.optString("name"),
                        path = d.optString("path"),
                        descendantMemberCount = d.optLong("cnt", -1L),
                        sortOrder = d.optInt("sort", i)
                    )
                )
            }
            OrgTreeData(
                treeVersion = root.getLong("version"),
                notModified = false,
                memberVisibility = root.optString("vis"),
                departments = depts
            )
        }
    }

    private fun <T> loadJsonSnapshot(
        serverUrl: String,
        userId: String,
        suffix: String,
        parse: (JSONObject) -> T
    ): T? {
        val keys = readKey(serverUrl, userId, suffix) ?: return null
        val raw = runCatching { prefs.getString(keys.read, null) }.getOrNull() ?: return null
        val snapshot = runCatching { parse(JSONObject(raw)) }.getOrNull() ?: return null
        if (keys.needsMigration) prefs.edit().putString(keys.current, raw).commit()
        return snapshot
    }

    private data class CacheKeys(val current: String, val read: String) {
        val needsMigration: Boolean get() = current != read
    }

    private fun readKey(serverUrl: String, userId: String, suffix: String): CacheKeys? {
        val key = deriveScope(serverUrl, userId)?.plus(suffix) ?: return null
        if (prefs.contains(key)) return CacheKeys(key, key)
        // A zero cursor under the new key masks an old cursor after reset.
        val digest = MessageDigest.getInstance("SHA-256")
            .digest("${serverUrl.trimEnd('/')}|$userId".toByteArray())
        val legacyKey = digest.take(8).joinToString("") { "%02x".format(it) } + suffix
        return CacheKeys(key, legacyKey)
    }
}
