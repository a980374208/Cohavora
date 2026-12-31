// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.storage

import android.content.ContentValues
import android.content.Context
import android.content.SharedPreferences
import android.database.sqlite.SQLiteDatabase
import android.database.sqlite.SQLiteOpenHelper
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactSnapshotData
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.OrgDepartmentUi
import com.cohavora.core.model.OrgTreeData
import com.cohavora.core.model.PresenceStatus
import com.cohavora.kernel.runCatchingLogged
import java.util.concurrent.ExecutorService
import java.util.concurrent.Executors
import org.json.JSONArray
import org.json.JSONObject

internal interface ContactSnapshotSqlBacking {
    fun get(key: String): String?
    fun put(key: String, payloadJson: String, updatedAtMs: Long): Boolean
    fun deleteByPrefix(scopePrefix: String)
}

private class ContactSnapshotDbHelper(context: Context) :
    SQLiteOpenHelper(context, DB_NAME, null, DB_VERSION),
    ContactSnapshotSqlBacking {

    override fun onCreate(db: SQLiteDatabase) {
        db.execSQL(
            """
            CREATE TABLE IF NOT EXISTS $TABLE_NAME (
                $COL_SCOPE_KEY TEXT PRIMARY KEY,
                $COL_PAYLOAD_JSON TEXT NOT NULL,
                $COL_UPDATED_AT_MS INTEGER NOT NULL
            )
            """.trimIndent()
        )
    }

    override fun onUpgrade(db: SQLiteDatabase, oldVersion: Int, newVersion: Int) {
        onCreate(db)
    }

    override fun get(key: String): String? = runCatching {
        val db = readableDatabase ?: return null
        db.query(
            TABLE_NAME,
            arrayOf(COL_PAYLOAD_JSON),
            "$COL_SCOPE_KEY = ?",
            arrayOf(key),
            null,
            null,
            null
        )?.use { cursor ->
            if (cursor.moveToFirst()) cursor.getString(0) else null
        }
    }.getOrNull()

    override fun put(key: String, payloadJson: String, updatedAtMs: Long): Boolean = runCatching {
        val db = writableDatabase ?: return false
        val values = ContentValues().apply {
            put(COL_SCOPE_KEY, key)
            put(COL_PAYLOAD_JSON, payloadJson)
            put(COL_UPDATED_AT_MS, updatedAtMs)
        }
        db.insertWithOnConflict(TABLE_NAME, null, values, SQLiteDatabase.CONFLICT_REPLACE) != -1L
    }.getOrDefault(false)

    override fun deleteByPrefix(scopePrefix: String) {
        runCatching {
            val db = writableDatabase ?: return
            db.delete(TABLE_NAME, "$COL_SCOPE_KEY LIKE ?", arrayOf("$scopePrefix%"))
        }
    }

    private companion object {
        const val DB_NAME = "cohavora_contacts_cache.db"
        const val DB_VERSION = 1
        const val TABLE_NAME = "contact_snapshots"
        const val COL_SCOPE_KEY = "scope_key"
        const val COL_PAYLOAD_JSON = "payload_json"
        const val COL_UPDATED_AT_MS = "updated_at_ms"
    }
}

/**
 * Contact snapshot and event-stream cursor (since_seq) cache isolated by accountScope (serverBaseUrl + userId).
 * Backed by SQLite (cohavora_contacts_cache.db) with an in-memory read cache, single-thread async writer,
 * and automatic one-time migration from legacy SharedPreferences JSON entries.
 */
class ContactSnapshotCache internal constructor(
    private val prefs: SharedPreferences,
    private val sqlBacking: ContactSnapshotSqlBacking?,
    private val deriveScope: (String, String) -> String? = ::accountScope
) {
    private val memoryCache = HashMap<String, String>()
    private val dbWriter: ExecutorService? = if (sqlBacking != null) {
        Executors.newSingleThreadExecutor { runnable ->
            Thread(runnable, "cohavora-contacts-sql").apply { isDaemon = true }
        }
    } else {
        null
    }

    internal constructor(
        prefs: SharedPreferences,
        deriveScope: (String, String) -> String? = ::accountScope
    ) : this(prefs = prefs, sqlBacking = null, deriveScope = deriveScope)

    constructor(context: Context) : this(
        prefs = context.applicationContext.getSharedPreferences("cohavora_contact_cache", Context.MODE_PRIVATE),
        sqlBacking = createSqlBacking(context.applicationContext)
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
        memoryCache.remove(scope + "_snap")
        memoryCache.remove(scope + "_org")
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
        val sql = sqlBacking
        val writer = dbWriter
        if (sql != null && writer != null) {
            runCatching {
                writer.execute { sql.deleteByPrefix("${scope}_") }
            }
        }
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
                            .put("intimate", c.isIntimate)
                            .put("blocked", c.isBlocked)
                    )
                }
            })
            .put("blockedContacts", JSONArray().apply {
                snapshot.blockedContacts.forEach { c ->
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
                            .put("intimate", c.isIntimate)
                            .put("blocked", true)
                    )
                }
            })
        persistJsonSnapshot(key, root.toString())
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
                        groupIds = parseGroupIds(c, gid),
                        starred = c.optBoolean("starred", false),
                        personalMeetingCode = sanitizedPmi,
                        email = sanitizedEmail,
                        avatarColorHex = c.optLong("color", 0xFF0969DA),
                        remark = c.optString("remark", ""),
                        signature = c.optString("sig", ""),
                        phone = c.optString("phone", ""),
                        account = cachedAccount,
                        employeeNo = cachedEmpNo,
                        isBlocked = c.optBoolean("blocked", false),
                        isIntimate = c.optBoolean("intimate", false)
                    )
                )
            }
            val blockedArr = root.optJSONArray("blockedContacts")
            val blockedContacts = ArrayList<ContactUi>(blockedArr?.length() ?: 0)
            if (blockedArr != null) {
                for (i in 0 until blockedArr.length()) {
                    val c = blockedArr.optJSONObject(i) ?: continue
                    val id = c.optString("id")
                    if (id.isEmpty()) continue
                    val gid = c.optString("group", "")
                    blockedContacts.add(
                        ContactUi(
                            userId = id,
                            name = c.optString("name"),
                            shortName = c.optString("short"),
                            department = c.optString("dept"),
                            title = c.optString("title"),
                            status = PresenceStatus.Offline,
                            statusDetail = PresenceStatus.Offline.label,
                            groupId = gid,
                            groupIds = parseGroupIds(c, gid),
                            starred = c.optBoolean("starred", false),
                            personalMeetingCode = c.optString("pmi"),
                            email = c.optString("email"),
                            avatarColorHex = c.optLong("color", 0xFF0969DA),
                            remark = c.optString("remark", ""),
                            signature = c.optString("sig", ""),
                            phone = c.optString("phone", ""),
                            account = c.optString("account", ""),
                            employeeNo = c.optString("empNo", ""),
                            isBlocked = true,
                            isIntimate = c.optBoolean("intimate", false)
                        )
                    )
                }
            }
            ContactSnapshotData(
                serverTimeMs = root.optLong("serverTimeMs", 0L),
                pendingCount = root.optLong("pendingCount", 0L),
                contacts = contacts,
                groups = groups,
                blockedContacts = blockedContacts
            )
        }
    }

    private fun parseGroupIds(c: JSONObject, fallbackGroupId: String): List<String> {
        val gIdsArr = c.optJSONArray("groups")
        val gIds = mutableListOf<String>()
        if (gIdsArr != null) {
            for (j in 0 until gIdsArr.length()) {
                val s = gIdsArr.optString(j)
                if (s.isNotEmpty()) gIds.add(s)
            }
        }
        return if (gIds.isNotEmpty()) {
            gIds
        } else if (fallbackGroupId.isNotEmpty()) {
            listOf(fallbackGroupId)
        } else {
            emptyList()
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
        persistJsonSnapshot(key, root.toString())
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

    private fun persistJsonSnapshot(key: String, payloadJson: String) {
        memoryCache[key] = payloadJson
        val sql = sqlBacking
        val writer = dbWriter
        if (sql == null || writer == null) {
            prefs.edit().putString(key, payloadJson).apply()
            return
        }
        val nowMs = System.currentTimeMillis()
        runCatching {
            writer.execute {
                val ok = sql.put(key, payloadJson, nowMs)
                if (ok) {
                    if (prefs.contains(key)) {
                        prefs.edit().remove(key).apply()
                    }
                } else {
                    prefs.edit().putString(key, payloadJson).apply()
                }
            }
        }.onFailure {
            prefs.edit().putString(key, payloadJson).apply()
        }
    }

    internal fun flushPendingWritesForTest() {
        val writer = dbWriter ?: return
        runCatching { writer.submit {}.get() }
    }

    private fun <T> loadJsonSnapshot(
        serverUrl: String,
        userId: String,
        suffix: String,
        parse: (JSONObject) -> T
    ): T? {
        val key = deriveScope(serverUrl, userId)?.plus(suffix) ?: return null
        val memHit = memoryCache[key]
        val raw = if (memHit != null) {
            memHit
        } else {
            val sql = sqlBacking
            val sqlHit = sql?.let {
                runCatchingLogged(LOG_TAG, "loadJsonSnapshotSql") { it.get(key) }.getOrNull()
            }
            if (sqlHit != null) {
                memoryCache[key] = sqlHit
                sqlHit
            } else {
                val legacy = runCatchingLogged(LOG_TAG, "loadJsonSnapshotRead") { prefs.getString(key, null) }
                    .getOrNull() ?: return null
                memoryCache[key] = legacy
                val writer = dbWriter
                if (sql != null && writer != null) {
                    val nowMs = System.currentTimeMillis()
                    runCatching {
                        writer.execute {
                            if (sql.put(key, legacy, nowMs) && prefs.contains(key)) {
                                prefs.edit().remove(key).apply()
                            }
                        }
                    }
                }
                legacy
            }
        }
        return runCatchingLogged(LOG_TAG, "loadJsonSnapshotParse") { parse(JSONObject(raw)) }
            .getOrNull()
    }

    private companion object {
        const val LOG_TAG = "ContactSnapshotCache"

        fun createSqlBacking(appContext: Context): ContactSnapshotSqlBacking? =
            kotlin.runCatching { ContactSnapshotDbHelper(appContext) }.getOrNull()
    }
}
