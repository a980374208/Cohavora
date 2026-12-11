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
import com.cohavora.kernel.runCatchingLogged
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
        val key = deriveScope(serverUrl, userId)?.plus("_seq") ?: return 0L
        val value = runCatchingLogged(LOG_TAG, "loadEventSeq") { prefs.getLong(key, -1L) }.getOrDefault(-1L)
        return if (value < 0L) 0L else value
    }

    @Synchronized
    fun resetEventSeq(serverUrl: String, userId: String) {
        val key = deriveScope(serverUrl, userId)?.plus("_seq") ?: return
        prefs.edit().putLong(key, 0L).apply()
    }

    @Synchronized
    fun clearAccount(serverUrl: String, userId: String) {
        val scope = deriveScope(serverUrl, userId) ?: return
        val editor = prefs.edit()
        var changed = false
        for (suffix in listOf("_snap", "_org", "_seq")) {
            val scopedKey = scope + suffix
            if (prefs.contains(scopedKey)) {
                editor.remove(scopedKey)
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
                            .put("account", c.account)
                            .put("empNo", c.employeeNo)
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
                val id = c.getString("id")
                val hasAccountField = c.has("account")
                val cachedAccount = c.optString("account", "")
                val cachedEmpNo = c.optString("empNo", "")
                val rawPmi = c.optString("pmi")
                val rawEmail = c.optString("email")
                val sanitizedPmi = if (!hasAccountField && rawPmi == id) "" else rawPmi
                val sanitizedEmail = if (!hasAccountField && !rawEmail.contains("@")) "" else rawEmail
                contacts.add(
                    ContactUi(
                        userId = id,
                        name = c.optString("name"),
                        shortName = c.optString("short"),
                        department = c.optString("dept"),
                        title = c.optString("title"),
                        status = PresenceStatus.Offline,
                        statusDetail = PresenceStatus.Offline.label,
                        groupId = gid,
                        groupIds = if (gIds.isNotEmpty()) gIds else if (gid.isNotEmpty()) listOf(gid) else emptyList(),
                        starred = c.optBoolean("starred", false),
                        personalMeetingCode = sanitizedPmi,
                        email = sanitizedEmail,
                        avatarColorHex = c.optLong("color", 0xFF0969DA),
                        remark = c.optString("remark", ""),
                        signature = c.optString("sig", ""),
                        phone = c.optString("phone", ""),
                        account = cachedAccount,
                        employeeNo = cachedEmpNo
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
        val key = deriveScope(serverUrl, userId)?.plus(suffix) ?: return null
        val raw = runCatchingLogged(LOG_TAG, "loadJsonSnapshotRead") { prefs.getString(key, null) }
            .getOrNull() ?: return null
        return runCatchingLogged(LOG_TAG, "loadJsonSnapshotParse") { parse(JSONObject(raw)) }
            .getOrNull()
    }

    private companion object {
        const val LOG_TAG = "ContactSnapshotCache"
    }
}
