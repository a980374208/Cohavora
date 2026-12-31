// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.android

import android.content.Context
import com.cohavora.core.model.ApiError
import com.cohavora.core.model.ApiResult
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactPresenceSnapshot
import com.cohavora.core.model.ContactSnapshotData
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.EventStreamConnectionState
import com.cohavora.core.model.OrgTreeData
import com.cohavora.core.model.UserPresenceItem
import com.cohavora.core.network.OpenMeetingHttpClient
import com.cohavora.core.network.PresenceWatchCoordinatorBridge
import com.cohavora.core.network.UserEventStreamClient
import com.cohavora.core.storage.ContactSnapshotCache
import com.cohavora.kernel.PresenceWatchNative
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.async
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import org.json.JSONObject

/**
 * Domain coordinator for personal contacts, contact groups, contact requests,
 * organization tree paging, directory search, and presence watch batching.
 */
internal class ContactsOrgCoordinator(
    appContext: Context,
    private val sessionScopeProvider: () -> CoroutineScope,
    private val httpClient: OpenMeetingHttpClient,
    private val eventStream: UserEventStreamClient,
    private val uiStateProvider: () -> AppSessionUiState,
    private val updateUiState: ((AppSessionUiState) -> AppSessionUiState) -> Unit,
    private val formatApiError: (String, ApiError) -> String,
) {
    private val contactCache = ContactSnapshotCache(appContext)
    private val presenceCoordinator = PresenceWatchCoordinatorBridge()
    private val presenceSnapshot = ContactPresenceSnapshot()
    private var presenceFlushJob: Job? = null

    @Volatile
    var lastLoadedOrgTreeVersion: Long = 0L
        private set

    private var deptTreeGeneration = 0L
    private var directorySearchJob: Job? = null
    private var directorySearchGeneration = 0L

    private var lastDefaultCoreGroupName: String = AppStrings.get(S.app_group_core)
    private var lastDefaultCollabGroupName: String = AppStrings.get(S.app_group_collab)

    fun resetForAuthGeneration(authRev: Long) {
        presenceFlushJob?.cancel()
        presenceFlushJob = null
        directorySearchJob?.cancel()
        directorySearchJob = null
        presenceCoordinator.reset(authRev)
    }

    fun retireAccountWork() {
        ++deptTreeGeneration
        ++directorySearchGeneration
        presenceSnapshot.clear()
        presenceFlushJob?.cancel()
        presenceFlushJob = null
        directorySearchJob?.cancel()
        directorySearchJob = null
    }

    fun clearAccountCache(serverUrl: String, userId: String) {
        contactCache.clearAccount(serverUrl, userId)
    }

    fun loadCachedState(
        serverBaseUrl: String,
        userId: String,
    ): Triple<ContactSnapshotData?, OrgTreeData?, Long> {
        val snap = contactCache.loadSnapshot(serverBaseUrl, userId)
        val tree = contactCache.loadOrgTree(serverBaseUrl, userId)
        lastLoadedOrgTreeVersion = tree?.treeVersion ?: 0L
        val seq = contactCache.loadEventSeq(serverBaseUrl, userId)
        return Triple(snap, tree, seq)
    }

    fun saveEventSeq(serverBaseUrl: String, userId: String, seq: Long) {
        contactCache.saveEventSeq(serverBaseUrl, userId, seq)
    }

    fun resetEventSeq(serverBaseUrl: String, userId: String) {
        contactCache.resetEventSeq(serverBaseUrl, userId)
    }

    fun refreshLocalizedGroupDefaults(groups: List<ContactGroupUi>): List<ContactGroupUi> {
        val prevCore = lastDefaultCoreGroupName
        val prevCollab = lastDefaultCollabGroupName
        val nextCore = AppStrings.get(S.app_group_core)
        val nextCollab = AppStrings.get(S.app_group_collab)
        lastDefaultCoreGroupName = nextCore
        lastDefaultCollabGroupName = nextCollab
        return groups.map { grp ->
            when {
                grp.groupId == "core" && grp.name == prevCore -> grp.copy(name = nextCore)
                grp.groupId == "collab" && grp.name == prevCollab -> grp.copy(name = nextCollab)
                else -> grp
            }
        }
    }

    fun refreshContacts(includeRequests: Boolean = true) {
        val st = uiStateProvider()
        val user = st.currentUser ?: return
        val authRev = httpClient.currentAuthRevision()
        sessionScopeProvider().launch {
            val snapDeferred = async { httpClient.syncContactSnapshot() }
            val reqDeferred = if (includeRequests) async { httpClient.listContactRequests() } else null

            when (val snapRes = snapDeferred.await()) {
                is ApiResult.Success -> {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    val snap = snapRes.data
                    contactCache.saveSnapshot(user.serverBaseUrl, user.userId, snap)
                    val merged = applyPresence(snap.contacts)
                    updateUiState {
                        it.copy(
                            contacts = merged,
                            blockedContacts = snap.blockedContacts,
                            contactGroups = snap.groups,
                        )
                    }
                    val streamConnected = eventStream.state.value == EventStreamConnectionState.Connected
                    presenceCoordinator.setFixedIds(
                        authGen = authRev,
                        ids = merged.filter { it.starred }.take(500).map { c -> c.userId },
                        streamConnected = streamConnected,
                    )?.let { plan ->
                        eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
                    }
                }
                is ApiResult.Failure -> {
                    if (authRev != httpClient.currentAuthRevision()) return@launch
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_sync_contacts), snapRes.error),
                            statusIsError = true,
                        )
                    }
                }
            }

            reqDeferred?.let { deferred ->
                when (val reqRes = deferred.await()) {
                    is ApiResult.Success -> {
                        if (authRev != httpClient.currentAuthRevision()) return@launch
                        updateUiState { it.copy(contactRequests = reqRes.data) }
                    }
                    is ApiResult.Failure -> Unit
                }
            }
        }
    }

    fun refreshContactRequests() {
        val st = uiStateProvider()
        if (!st.isAuthenticated) return
        sessionScopeProvider().launch {
            when (val res = httpClient.listContactRequests()) {
                is ApiResult.Success -> updateUiState { it.copy(contactRequests = res.data) }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun refreshOrgTree(force: Boolean = false) {
        val st = uiStateProvider()
        val user = st.currentUser ?: return
        val version = if (force) 0L else lastLoadedOrgTreeVersion
        sessionScopeProvider().launch {
            when (val res = httpClient.getOrgTree(version)) {
                is ApiResult.Success -> {
                    val tree = res.data
                    if (!tree.notModified) {
                        ++deptTreeGeneration
                        lastLoadedOrgTreeVersion = tree.treeVersion
                        contactCache.saveOrgTree(user.serverBaseUrl, user.userId, tree)
                        updateUiState {
                            it.copy(
                                orgDepartments = tree.departments,
                                deptMembers = emptyMap(),
                                nextDeptOffsets = emptyMap(),
                                loadingDeptIds = emptySet(),
                                restrictedDeptIds = emptySet(),
                            )
                        }
                    } else if (force) {
                        ++deptTreeGeneration
                        updateUiState {
                            it.copy(
                                deptMembers = emptyMap(),
                                nextDeptOffsets = emptyMap(),
                                loadingDeptIds = emptySet(),
                                restrictedDeptIds = emptySet(),
                            )
                        }
                    }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun expandDepartment(deptId: String) {
        val st = uiStateProvider()
        if (deptId.isBlank()) return
        if (!st.isAuthenticated) return
        if (deptId in st.loadingDeptIds) return
        val offset = st.nextDeptOffsets[deptId] ?: if (deptId in st.deptMembers) return else 0L
        val generation = deptTreeGeneration
        val pageSize = 100L

        updateUiState { it.copy(loadingDeptIds = it.loadingDeptIds + deptId) }
        sessionScopeProvider().launch {
            val res = httpClient.getDeptMembersPage(deptId, offset, pageSize)
            if (generation != deptTreeGeneration) return@launch
            when (res) {
                is ApiResult.Success -> {
                    val page = res.data
                    val nextOffset = offset + page.receivedCount
                    val hasMore = !page.restricted && page.receivedCount > 0 &&
                        (if (page.total >= 0) nextOffset < page.total else page.receivedCount.toLong() == pageSize)
                    val members = applyPresence(page.members)
                    updateUiState { state ->
                        val nextRestricted = if (page.restricted) {
                            state.restrictedDeptIds + deptId
                        } else {
                            state.restrictedDeptIds - deptId
                        }
                        val merged = if (page.restricted) emptyList() else
                            (state.deptMembers[deptId].orEmpty() + members).distinctBy { it.userId }
                        state.copy(
                            deptMembers = state.deptMembers + (deptId to merged),
                            nextDeptOffsets = if (hasMore) state.nextDeptOffsets + (deptId to nextOffset)
                            else state.nextDeptOffsets - deptId,
                            loadingDeptIds = state.loadingDeptIds - deptId,
                            restrictedDeptIds = nextRestricted,
                        )
                    }
                }
                is ApiResult.Failure -> {
                    updateUiState { state ->
                        state.copy(loadingDeptIds = state.loadingDeptIds - deptId)
                    }
                }
            }
        }
    }

    fun watchVisibleContacts(ids: List<String>, source: Int = PresenceWatchNative.SOURCE_PAGE) {
        val st = uiStateProvider()
        if (!st.isAuthenticated) return
        val authRev = httpClient.currentAuthRevision()
        val delayMs = presenceCoordinator.setViewportIds(
            authGen = authRev,
            source = source,
            ids = ids,
            nowMs = System.currentTimeMillis(),
        )
        if (delayMs < 0L) return
        schedulePresenceFlush(authRev, delayMs)
    }

    private fun schedulePresenceFlush(authRev: Long, delayMs: Long) {
        presenceFlushJob?.cancel()
        presenceFlushJob = sessionScopeProvider().launch {
            if (delayMs > 0L) delay(delayMs)
            if (authRev != httpClient.currentAuthRevision()) return@launch
            val streamConnected = eventStream.state.value == EventStreamConnectionState.Connected
            presenceCoordinator.flushIfDue(
                authGen = authRev,
                nowMs = System.currentTimeMillis(),
                streamConnected = streamConnected,
            )?.let { plan ->
                eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
            }
        }
    }

    fun searchDirectory(keyword: String) {
        directorySearchJob?.cancel()
        updateUiState { it.copy(directoryResults = emptyList()) }
        val generation = ++directorySearchGeneration
        val q = keyword.trim()
        val st = uiStateProvider()
        if (q.isEmpty()) return
        if (!st.isAuthenticated) return
        val authRev = httpClient.currentAuthRevision()
        directorySearchJob = sessionScopeProvider().launch {
            delay(300L)
            when (val res = httpClient.searchDirectory(q)) {
                is ApiResult.Success -> {
                    if (generation != directorySearchGeneration || authRev != httpClient.currentAuthRevision()) return@launch
                    val merged = applyPresence(res.data)
                    updateUiState { it.copy(directoryResults = merged) }
                }
                is ApiResult.Failure -> Unit
            }
        }
    }

    fun handleContactRequest(requestId: String, accept: Boolean) {
        sessionScopeProvider().launch {
            when (val res = httpClient.handleContactRequest(requestId, accept)) {
                is ApiResult.Success -> {
                    updateUiState {
                        it.copy(
                            statusMessage = AppStrings.get(
                                if (accept) S.app_contact_req_accepted_status else S.app_contact_req_rejected_status
                            ),
                            statusIsError = false,
                        )
                    }
                    refreshContacts(includeRequests = true)
                }
                is ApiResult.Failure -> {
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_handle_contact_req), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun sendContactRequest(userId: String, greeting: String) {
        val target = userId.trim()
        if (target.isEmpty()) return
        val cleanGreeting = greeting.trim()
        sessionScopeProvider().launch {
            var resolvedUserId = target
            when (val searchRes = httpClient.searchDirectory(target)) {
                is ApiResult.Success -> {
                    val candidates = searchRes.data
                    val exactMatch = candidates.firstOrNull { c ->
                        c.userId.equals(target, ignoreCase = true) ||
                            c.account.equals(target, ignoreCase = true) ||
                            (c.email.isNotBlank() && c.email.equals(target, ignoreCase = true)) ||
                            (c.phone.isNotBlank() && c.phone == target)
                    }
                    val resolved = exactMatch ?: candidates.singleOrNull()
                    if (resolved != null && resolved.userId.isNotBlank()) {
                        resolvedUserId = resolved.userId
                    }
                }
                is ApiResult.Failure -> Unit
            }
            when (val res = httpClient.sendContactRequest(resolvedUserId, cleanGreeting)) {
                is ApiResult.Success -> {
                    updateUiState {
                        it.copy(statusMessage = AppStrings.get(S.app_contact_req_sent_status), statusIsError = false)
                    }
                    refreshContactRequests()
                }
                is ApiResult.Failure -> {
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_send_request), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun toggleFavorite(userId: String, favorite: Boolean) {
        updateUiState { state ->
            state.copy(
                contacts = state.contacts.map {
                    if (it.userId == userId) it.copy(starred = favorite) else it
                }
            )
        }
        sessionScopeProvider().launch {
            when (val res = httpClient.upsertContactFavorite(userId, favorite)) {
                is ApiResult.Failure -> {
                    updateUiState { state ->
                        state.copy(
                            contacts = state.contacts.map {
                                if (it.userId == userId) it.copy(starred = !favorite) else it
                            },
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_favorite), res.error),
                            statusIsError = true,
                        )
                    }
                }
                is ApiResult.Success -> Unit
            }
        }
    }

    fun setContactIntimate(targetUserId: String, intimate: Boolean) {
        val cleanId = targetUserId.trim()
        if (cleanId.isEmpty()) return
        updateUiState { state ->
            state.copy(
                contacts = state.contacts.map {
                    if (it.userId == cleanId) it.copy(isIntimate = intimate) else it
                }
            )
        }
        sessionScopeProvider().launch {
            when (val res = httpClient.upsertContactRelation(targetUserId = cleanId, isIntimate = intimate)) {
                is ApiResult.Success -> refreshContacts(includeRequests = false)
                is ApiResult.Failure -> {
                    updateUiState { state ->
                        state.copy(
                            contacts = state.contacts.map {
                                if (it.userId == cleanId) it.copy(isIntimate = !intimate) else it
                            },
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_contact), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun setContactBlocked(targetUserId: String, blocked: Boolean) {
        val cleanId = targetUserId.trim()
        if (cleanId.isEmpty()) return
        sessionScopeProvider().launch {
            when (val res = httpClient.upsertContactRelation(targetUserId = cleanId, isBlocked = blocked)) {
                is ApiResult.Success -> refreshContacts(includeRequests = false)
                is ApiResult.Failure -> {
                    updateUiState { state ->
                        state.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_contact), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun updateContactRelation(
        targetUserId: String,
        remark: String,
        groupIds: List<String>,
        favorite: Boolean,
    ) {
        val cleanId = targetUserId.trim()
        if (cleanId.isEmpty()) return
        val cleanRemark = remark.trim()
        val cleanGroups = groupIds.map { it.trim() }.filter { it.isNotEmpty() }.distinct()
        sessionScopeProvider().launch {
            when (
                val res = httpClient.upsertContactRelation(
                    targetUserId = cleanId,
                    remark = cleanRemark,
                    isFavorite = favorite,
                    groupIds = cleanGroups,
                )
            ) {
                is ApiResult.Success -> {
                    updateUiState {
                        it.copy(statusMessage = AppStrings.get(S.app_contact_info_updated_status), statusIsError = false)
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_update_contact), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun removeContact(targetUserId: String) {
        val cleanId = targetUserId.trim()
        if (cleanId.isEmpty()) return
        sessionScopeProvider().launch {
            when (val res = httpClient.removeContactRelation(cleanId)) {
                is ApiResult.Success -> {
                    updateUiState { state ->
                        state.copy(
                            contacts = state.contacts.filterNot { it.userId == cleanId },
                            statusMessage = AppStrings.get(S.app_contact_removed_status),
                            statusIsError = false,
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_remove_contact), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun createContactGroup(name: String) {
        val clean = name.trim()
        if (clean.isEmpty()) {
            updateUiState {
                it.copy(statusMessage = AppStrings.get(S.app_group_name_empty), statusIsError = true)
            }
            return
        }
        val st = uiStateProvider()
        sessionScopeProvider().launch {
            when (val res = httpClient.manageContactGroup(action = "create", name = clean, sortOrder = st.contactGroups.size + 1)) {
                is ApiResult.Success -> {
                    updateUiState { state ->
                        state.copy(
                            contactGroups = if (res.data.isNotEmpty()) res.data else state.contactGroups,
                            statusMessage = AppStrings.get(S.app_group_created_status, clean),
                            statusIsError = false,
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_create_group), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun renameContactGroup(groupId: String, newName: String) {
        val cleanId = groupId.trim()
        val clean = newName.trim()
        if (cleanId.isEmpty() || clean.isEmpty()) {
            updateUiState {
                it.copy(statusMessage = AppStrings.get(S.app_group_name_empty), statusIsError = true)
            }
            return
        }
        sessionScopeProvider().launch {
            when (val res = httpClient.manageContactGroup(action = "rename", groupId = cleanId, name = clean)) {
                is ApiResult.Success -> {
                    updateUiState { state ->
                        state.copy(
                            contactGroups = if (res.data.isNotEmpty()) res.data else state.contactGroups.map {
                                if (it.groupId == cleanId) it.copy(name = clean) else it
                            },
                            statusMessage = AppStrings.get(S.app_group_renamed_status, clean),
                            statusIsError = false,
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_rename_group), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun deleteContactGroup(groupId: String) {
        val cleanId = groupId.trim()
        if (cleanId.isEmpty()) return
        sessionScopeProvider().launch {
            when (val res = httpClient.manageContactGroup(action = "delete", groupId = cleanId)) {
                is ApiResult.Success -> {
                    updateUiState { state ->
                        state.copy(
                            contactGroups = if (res.data.isNotEmpty()) res.data else state.contactGroups.filterNot { it.groupId == cleanId },
                            statusMessage = AppStrings.get(S.app_group_deleted_status),
                            statusIsError = false,
                        )
                    }
                    refreshContacts(includeRequests = false)
                }
                is ApiResult.Failure -> {
                    updateUiState {
                        it.copy(
                            statusMessage = formatApiError(AppStrings.get(S.app_err_prefix_delete_group), res.error),
                            statusIsError = true,
                        )
                    }
                }
            }
        }
    }

    fun onStreamConnected(authRev: Long) {
        presenceCoordinator.onStreamConnected(authRev)?.let { plan ->
            eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
        }
    }

    fun onStreamDisconnected(authRev: Long) {
        presenceCoordinator.onStreamDisconnected(authRev)
    }

    fun onHelloWatchFixedIds(authRev: Long, contacts: List<ContactUi>) {
        val watchIds = contacts.filter { it.starred }.take(500).map { it.userId }
        presenceCoordinator.setFixedIds(authRev, watchIds, streamConnected = true)?.let { plan ->
            eventStream.sendPresenceWatch(fixedUserIds = plan.fixedIds, viewportUserIds = plan.viewportIds)
        }
    }

    fun onOrgTreeUpdated(treeVersion: Long) {
        if (treeVersion > lastLoadedOrgTreeVersion) {
            refreshOrgTree(force = true)
        }
    }

    fun onPresenceBatch(items: List<UserPresenceItem>) {
        var changed = false
        items.forEach { item -> if (presenceSnapshot.update(item)) changed = true }
        if (!changed) return
        updateUiState { state ->
            state.copy(
                contacts = applyPresence(state.contacts),
                directoryResults = applyPresence(state.directoryResults),
                deptMembers = state.deptMembers.mapValues { (_, list) -> applyPresence(list) },
            )
        }
    }

    fun applyPresence(items: List<ContactUi>): List<ContactUi> {
        if (items.isEmpty()) return items
        return items.map { contact ->
            val p = presenceSnapshot[contact.userId] ?: return@map contact
            contact.copy(
                status = p.status,
                statusDetail = p.status.label,
            )
        }
    }

    fun resolveDisplayName(userId: String, state: AppSessionUiState): String? {
        state.contacts.firstOrNull { it.userId == userId }?.name?.takeIf { it.isNotBlank() }?.let { return it }
        state.directoryResults.firstOrNull { it.userId == userId }?.name?.takeIf { it.isNotBlank() }?.let { return it }
        for (members in state.deptMembers.values) {
            members.firstOrNull { it.userId == userId }?.name?.takeIf { it.isNotBlank() }?.let { return it }
        }
        return null
    }

    suspend fun executeAssistantManageContactGroup(
        authRev: Long,
        args: JSONObject,
        isCurrent: () -> Boolean,
        complete: (Boolean, String) -> Unit,
    ) {
        val act = args.optString("action")
        val groupId = args.optString("group_id")
        val name = args.optString("name")
        val sortOrder = when (act) {
            "create" -> uiStateProvider().contactGroups.size + 1
            "reorder" -> args.optInt("sort_order", 0)
            else -> 0
        }
        val res = httpClient.manageContactGroup(action = act, groupId = groupId, name = name, sortOrder = sortOrder)
        if (authRev != httpClient.currentAuthRevision()) return
        when (res) {
            is ApiResult.Success -> {
                if (res.data.isNotEmpty()) {
                    updateUiState { it.copy(contactGroups = res.data) }
                }
                refreshContacts(includeRequests = false)
                if (isCurrent()) complete(true, AppStrings.get(S.app_assistant_group_action_done, act))
            }
            is ApiResult.Failure -> if (isCurrent()) {
                complete(false, formatApiError(AppStrings.get(S.app_err_prefix_group_action), res.error))
            }
        }
    }

    suspend fun executeAssistantUpdateContactRelation(
        authRev: Long,
        args: JSONObject,
        stringList: (String) -> List<String>?,
        isCurrent: () -> Boolean,
        complete: (Boolean, String) -> Unit,
    ) {
        val act = args.optString("action", "update")
        val targetId = args.optString("target_user_id")
        val displayName = args.optString("display_name").ifBlank { targetId }
        val res = if (act == "remove") {
            httpClient.removeContactRelation(targetId)
        } else {
            httpClient.upsertContactRelation(
                targetUserId = targetId,
                remark = if (args.has("remark")) args.optString("remark") else null,
                isFavorite = if (args.has("is_favorite")) args.optBoolean("is_favorite") else null,
                isBlocked = if (args.has("is_blocked")) args.optBoolean("is_blocked") else null,
                groupIds = stringList("group_ids"),
            )
        }
        if (authRev != httpClient.currentAuthRevision()) return
        when (res) {
            is ApiResult.Success -> {
                refreshContacts(includeRequests = false)
                if (isCurrent()) {
                    complete(
                        true,
                        AppStrings.get(
                            if (act == "remove") S.app_assistant_contact_removed else S.app_assistant_contact_updated,
                            displayName,
                        ),
                    )
                }
            }
            is ApiResult.Failure -> if (isCurrent()) {
                complete(false, formatApiError(AppStrings.get(S.app_err_prefix_update_contact), res.error))
            }
        }
    }

    suspend fun executeAssistantManageContactRequest(
        authRev: Long,
        args: JSONObject,
        isCurrent: () -> Boolean,
        complete: (Boolean, String) -> Unit,
    ) {
        when (val act = args.optString("action")) {
            "accept", "reject" -> {
                val reqId = args.optString("request_id")
                val peerName = args.optString("peer_name").ifBlank { reqId }
                val accept = act == "accept"
                val res = httpClient.handleContactRequest(reqId, accept)
                if (authRev != httpClient.currentAuthRevision()) return
                when (res) {
                    is ApiResult.Success -> {
                        refreshContacts(includeRequests = true)
                        if (isCurrent()) {
                            complete(
                                true,
                                AppStrings.get(
                                    if (accept) S.app_assistant_contact_req_accepted else S.app_assistant_contact_req_rejected,
                                    peerName,
                                ),
                            )
                        }
                    }
                    is ApiResult.Failure -> if (isCurrent()) {
                        complete(false, formatApiError(AppStrings.get(S.app_err_prefix_handle_contact_req), res.error))
                    }
                }
            }
            "send" -> {
                val greeting = args.optString("greeting")
                var targetId = args.optString("target_user_id").trim()
                var displayName = args.optString("display_name").ifBlank { targetId }
                if (targetId.isEmpty()) {
                    val keyword = args.optString("account_or_keyword").trim()
                    when (val lookup = httpClient.searchDirectory(keyword = keyword, limit = 20L)) {
                        is ApiResult.Failure -> {
                            if (isCurrent()) complete(false, formatApiError(AppStrings.get(S.app_err_prefix_search_contact), lookup.error))
                            return
                        }
                        is ApiResult.Success -> {
                            if (authRev != httpClient.currentAuthRevision()) return
                            val matches = lookup.data.filter { c ->
                                c.account.equals(keyword, ignoreCase = true) ||
                                    c.email.equals(keyword, ignoreCase = true) ||
                                    c.employeeNo.equals(keyword, ignoreCase = true)
                            }
                            if (matches.size != 1) {
                                if (isCurrent()) {
                                    complete(
                                        false,
                                        AppStrings.get(
                                            if (matches.isEmpty()) S.app_assistant_user_not_found else S.app_assistant_user_ambiguous
                                        ),
                                    )
                                }
                                return
                            }
                            val recipient = matches.first()
                            val state = uiStateProvider()
                            if (recipient.userId == state.currentUser?.userId) {
                                if (isCurrent()) complete(false, AppStrings.get(S.app_assistant_cannot_add_self))
                                return
                            }
                            if (state.contacts.any { it.userId == recipient.userId }) {
                                if (isCurrent()) complete(false, AppStrings.get(S.app_assistant_already_contact, recipient.name))
                                return
                            }
                            targetId = recipient.userId
                            displayName = recipient.name.ifBlank { recipient.userId }
                        }
                    }
                }
                val res = httpClient.sendContactRequest(targetId, greeting)
                if (authRev != httpClient.currentAuthRevision()) return
                when (res) {
                    is ApiResult.Success -> {
                        refreshContacts(includeRequests = true)
                        if (isCurrent()) complete(true, AppStrings.get(S.app_assistant_contact_req_sent, displayName))
                    }
                    is ApiResult.Failure -> if (isCurrent()) {
                        complete(false, formatApiError(AppStrings.get(S.app_err_prefix_send_contact_req), res.error))
                    }
                }
            }
            else -> complete(false, AppStrings.get(S.app_assistant_unsupported_contact_req_action))
        }
    }
}
