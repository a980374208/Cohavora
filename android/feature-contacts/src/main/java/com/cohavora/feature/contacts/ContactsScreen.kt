// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.feature.contacts

import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.tween
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import com.cohavora.core.designsystem.EffectBox
import com.cohavora.core.designsystem.EffectScene
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.ime
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBars
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBars
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.union
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyRow
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material.icons.Icons
import androidx.compose.material.icons.rounded.AccountTree
import androidx.compose.material.icons.rounded.Add
import androidx.compose.material.icons.rounded.Call
import androidx.compose.material.icons.rounded.Check
import androidx.compose.material.icons.rounded.ChevronRight
import androidx.compose.material.icons.rounded.Contacts
import androidx.compose.material.icons.rounded.DeleteOutline
import androidx.compose.material.icons.rounded.Edit
import androidx.compose.material.icons.rounded.ExpandLess
import androidx.compose.material.icons.rounded.ExpandMore
import androidx.compose.material.icons.rounded.Folder
import androidx.compose.material.icons.rounded.FolderOpen
import androidx.compose.material.icons.rounded.PersonAdd
import androidx.compose.material.icons.rounded.Refresh
import androidx.compose.material.icons.rounded.Search
import androidx.compose.material.icons.rounded.Star
import androidx.compose.material.icons.rounded.StarOutline
import androidx.compose.material.icons.rounded.Videocam
import androidx.compose.material3.AlertDialog
import androidx.compose.material3.Button
import androidx.compose.material3.ButtonDefaults
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.HorizontalDivider
import androidx.compose.material3.Icon
import androidx.compose.material3.IconButton
import androidx.compose.material3.BottomSheetDefaults
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.OutlinedTextField
import androidx.compose.material3.OutlinedTextFieldDefaults
import androidx.compose.material3.Text
import androidx.compose.material3.TextButton
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshotFlow
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import com.cohavora.core.designsystem.AvatarCircle
import com.cohavora.core.designsystem.BadgeTone
import com.cohavora.core.designsystem.CohavoraCard
import com.cohavora.core.designsystem.CohavoraOutlineButton
import com.cohavora.core.designsystem.CohavoraPrimaryButton
import com.cohavora.core.designsystem.CohavoraThemeTokens
import com.cohavora.core.designsystem.LocalVisualEffectMode
import com.cohavora.core.designsystem.StatusBadgePill
import com.cohavora.core.designsystem.cardAltGlass
import com.cohavora.core.designsystem.cardGlass
import com.cohavora.core.designsystem.controlPillGlass
import com.cohavora.core.designsystem.headerGlass
import com.cohavora.core.designsystem.inputGlass
import com.cohavora.core.designsystem.cohavoraSemanticsRoot
import com.cohavora.core.designsystem.hasCompactImeViewport
import com.cohavora.core.designsystem.rememberIsExpandedLayout
import com.cohavora.core.designsystem.rememberReduceMotionEnabled
import com.cohavora.core.designsystem.tr
import com.cohavora.core.model.AppStrings
import com.cohavora.core.model.VisualEffectMode
import com.cohavora.core.model.ContactGroupUi
import com.cohavora.core.model.ContactRequestUi
import com.cohavora.core.model.ContactUi
import com.cohavora.core.model.OrgDepartmentUi
import com.cohavora.core.model.OrgTreeBuilder
import com.cohavora.core.model.OrgTreeRow
import kotlinx.coroutines.delay

@OptIn(ExperimentalMaterial3Api::class, ExperimentalLayoutApi::class, ExperimentalFoundationApi::class)
@Composable
fun ContactsScreen(
    contacts: List<ContactUi> = emptyList(),
    contactGroups: List<ContactGroupUi> = emptyList(),
    contactRequests: List<ContactRequestUi> = emptyList(),
    orgDepartments: List<OrgDepartmentUi> = emptyList(),
    deptMembers: Map<String, List<ContactUi>> = emptyMap(),
    moreDeptIds: Set<String> = emptySet(),
    loadingDeptIds: Set<String> = emptySet(),
    restrictedDeptIds: Set<String> = emptySet(),
    directoryResults: List<ContactUi> = emptyList(),
    statusMessage: String? = null,
    onVisibleContacts: (List<String>) -> Unit = {},
    onRefreshContacts: () -> Unit = {},
    onSearchDirectory: (String) -> Unit = {},
    onExpandDepartment: (String) -> Unit = {},
    onHandleRequest: (requestId: String, accept: Boolean) -> Unit = { _, _ -> },
    onSendContactRequest: (userId: String, greeting: String) -> Unit = { _, _ -> },
    onToggleFavorite: (userId: String, favorite: Boolean) -> Unit = { _, _ -> },
    onUpdateContactRelation: (userId: String, remark: String, groupIds: List<String>, favorite: Boolean) -> Unit = { _, _, _, _ -> },
    onRemoveContact: (userId: String) -> Unit = {},
    onCreateGroup: (name: String) -> Unit = {},
    onRenameGroup: (groupId: String, newName: String) -> Unit = { _, _ -> },
    onDeleteGroup: (groupId: String) -> Unit = {},
    onClearStatusMessage: () -> Unit = {},
    onStartVoiceCall: (userId: String) -> Unit = {},
    onStartVideoCall: (userId: String) -> Unit = {},
    bottomBarPadding: PaddingValues = PaddingValues(0.dp),
    modifier: Modifier = Modifier
) {
    val p = CohavoraThemeTokens.palette
    val isWide = rememberIsExpandedLayout()
    val compactIme = hasCompactImeViewport()

    var query by rememberSaveable { mutableStateOf("") }
    var activeTab by rememberSaveable { mutableIntStateOf(0) } // 0: Contact groups, 1: Enterprise org tree
    var showRequests by rememberSaveable { mutableStateOf(false) }
    val expandedGroups = remember { mutableStateMapOf("star" to true, "core" to true, "ungrouped" to true) }
    val expandedDeptIds = remember { mutableStateMapOf<String, Boolean>() }
    var autoExpandedSingleRoot by rememberSaveable { mutableStateOf(false) }
    var selectedContact by remember { mutableStateOf<ContactUi?>(null) }
    var showManageGroupsSheet by rememberSaveable { mutableStateOf(false) }
    var newGroupName by rememberSaveable { mutableStateOf("") }
    var renamingGroupId by rememberSaveable { mutableStateOf<String?>(null) }
    var renameGroupDraft by rememberSaveable { mutableStateOf("") }
    var deleteGroupConfirmId by rememberSaveable { mutableStateOf<String?>(null) }
    var editingRelation by rememberSaveable { mutableStateOf(false) }
    var remarkDraft by rememberSaveable { mutableStateOf("") }
    var selectedGroupIdsDraft by remember { mutableStateOf<List<String>>(emptyList()) }
    var deleteContactConfirm by rememberSaveable { mutableStateOf(false) }
    val defaultRequestGreeting = tr(S.contacts_default_request_greeting)
    var requestGreeting by rememberSaveable { mutableStateOf(defaultRequestGreeting) }
    var showAddContactDialog by rememberSaveable { mutableStateOf(false) }
    var addContactTarget by rememberSaveable { mutableStateOf("") }
    var addContactGreeting by rememberSaveable { mutableStateOf(defaultRequestGreeting) }
    var addContactError by rememberSaveable { mutableStateOf<String?>(null) }

    val rootDeptIds = remember(orgDepartments) { OrgTreeBuilder.rootDepartmentIds(orgDepartments) }
    LaunchedEffect(rootDeptIds) {
        if (!autoExpandedSingleRoot && rootDeptIds.size == 1) {
            val rootId = rootDeptIds.first()
            expandedDeptIds[rootId] = true
            autoExpandedSingleRoot = true
            if (!deptMembers.containsKey(rootId) && rootId !in loadingDeptIds) {
                onExpandDepartment(rootId)
            }
        }
    }

    val expandedOrgSet = expandedDeptIds.filterValues { it }.keys.toSet()
    val orgTreeRows = remember(
        orgDepartments,
        expandedOrgSet,
        deptMembers,
        contacts,
        moreDeptIds,
        loadingDeptIds,
        restrictedDeptIds,
        query
    ) {
        OrgTreeBuilder.buildVisibleRows(
            departments = orgDepartments,
            expandedDeptIds = expandedOrgSet,
            deptMembers = deptMembers,
            allContactsFallback = contacts,
            moreDeptIds = moreDeptIds,
            loadingDeptIds = loadingDeptIds,
            restrictedDeptIds = restrictedDeptIds,
            query = query
        )
    }

    LaunchedEffect(query) {
        val kw = query.trim()
        if (kw.isNotEmpty()) {
            delay(320L)
        }
        onSearchDirectory(kw)
    }

    val q = query.trim().lowercase()
    val filtered = remember(contacts, q) {
        if (q.isEmpty()) contacts
        else contacts.filter {
            it.name.lowercase().contains(q) ||
                it.department.lowercase().contains(q) ||
                it.title.lowercase().contains(q) ||
                it.account.lowercase().contains(q) ||
                it.email.lowercase().contains(q) ||
                it.employeeNo.lowercase().contains(q)
        }
    }
    val pendingReqCount = contactRequests.count { !it.accepted }
    val listState = rememberLazyListState()
    val latestSelected = selectedContact?.let { target ->
        contacts.firstOrNull { it.userId == target.userId } ?: target
    }
    val isSelectedContact = latestSelected != null && contacts.any { it.userId == latestSelected.userId }

    LaunchedEffect(selectedContact?.userId) {
        val target = latestSelected ?: return@LaunchedEffect
        editingRelation = false
        deleteContactConfirm = false
        remarkDraft = target.remark
        selectedGroupIdsDraft = target.groupIds.ifEmpty {
            if (target.groupId.isNotBlank()) listOf(target.groupId) else emptyList()
        }
        requestGreeting = AppStrings.get(S.contacts_default_request_greeting)
    }

    LaunchedEffect(listState) {
        snapshotFlow {
            listState.layoutInfo.visibleItemsInfo.mapNotNull {
                (it.key as? String)?.substringAfter('|', "")?.takeIf(String::isNotEmpty)
            }
        }.collect { onVisibleContacts(it) }
    }
    DisposableEffect(Unit) { onDispose { onVisibleContacts(emptyList()) } }

    val renderListPane: @Composable (selectedUserId: String?, paneModifier: Modifier) -> Unit = { selectedUserId, paneModifier ->
        LazyColumn(
            state = listState,
            modifier = paneModifier.imePadding(),
            contentPadding = PaddingValues(
                start = 16.dp,
                end = 16.dp,
                top = 10.dp,
                bottom = bottomBarPadding.calculateBottomPadding() + 14.dp
            ),
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            item {
                OutlinedTextField(
                    value = query,
                    onValueChange = { query = it },
                    modifier = Modifier.fillMaxWidth(),
                    placeholder = { Text(tr(S.contacts_search_placeholder), fontSize = 12.5.sp) },
                    leadingIcon = { Icon(Icons.Rounded.Search, contentDescription = null) },
                    singleLine = true,
                    shape = RoundedCornerShape(14.dp),
                    colors = OutlinedTextFieldDefaults.colors(
                        focusedBorderColor = p.accent,
                        unfocusedBorderColor = p.border,
                        focusedContainerColor = p.inputGlass,
                        unfocusedContainerColor = p.inputGlass
                    )
                )
            }

            item {
                CohavoraCard(
                    cornerRadius = 16.dp,
                    onClick = { showRequests = !showRequests },
                    contentPadding = PaddingValues(12.dp)
                ) {
                    Row(
                        modifier = Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.SpaceBetween
                    ) {
                        Row(
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(10.dp)
                        ) {
                            Box(
                                modifier = Modifier
                                    .size(34.dp)
                                    .clip(RoundedCornerShape(10.dp))
                                    .background(p.accentSoft),
                                contentAlignment = Alignment.Center
                            ) {
                                Icon(Icons.Rounded.Contacts, contentDescription = null, tint = p.accent, modifier = Modifier.size(18.dp))
                            }
                            Column {
                                Text(tr(S.contacts_new_requests_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                                Text(
                                    if (pendingReqCount > 0) tr(S.contacts_pending_requests_count, pendingReqCount) else tr(S.contacts_all_requests_handled),
                                    color = p.textSub,
                                    fontSize = 11.5.sp
                                )
                            }
                        }
                        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                            if (pendingReqCount > 0) {
                                StatusBadgePill("$pendingReqCount", BadgeTone.Danger)
                            }
                            Icon(
                                if (showRequests) Icons.Rounded.ExpandLess else Icons.Rounded.ExpandMore,
                                contentDescription = null,
                                tint = p.textSub
                            )
                        }
                    }
                }
            }

            if (showRequests && contactRequests.isNotEmpty()) {
                items(contactRequests, key = { "req|${it.requestId}" }) { req ->
                    CohavoraCard(
                        cornerRadius = 14.dp,
                        containerColor = p.surfaceAlt,
                        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
                    ) {
                        Row(
                            modifier = Modifier.fillMaxWidth(),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.SpaceBetween
                        ) {
                            Row(
                                modifier = Modifier.weight(1f),
                                verticalAlignment = Alignment.CenterVertically,
                                horizontalArrangement = Arrangement.spacedBy(8.dp)
                            ) {
                                AvatarCircle(req.shortName, Color(req.avatarColorHex), size = 32.dp)
                                Column {
                                    Text(req.name, color = p.text, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                                    Text(req.greeting, color = p.textSub, fontSize = 11.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                }
                            }
                            Spacer(Modifier.width(8.dp))
                            if (req.accepted) {
                                StatusBadgePill(tr(S.contacts_request_added_badge), BadgeTone.Success)
                            } else {
                                Row(horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                                    Box(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(999.dp))
                                            .background(p.surface)
                                            .clickable { onHandleRequest(req.requestId, false) }
                                            .padding(horizontal = 10.dp, vertical = 5.dp)
                                    ) {
                                        Text(tr(S.contacts_request_reject), color = p.textSub, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                                    }
                                    Box(
                                        modifier = Modifier
                                            .clip(RoundedCornerShape(999.dp))
                                            .background(p.accent)
                                            .clickable { onHandleRequest(req.requestId, true) }
                                            .padding(horizontal = 12.dp, vertical = 5.dp)
                                    ) {
                                        Text(tr(S.contacts_request_accept), color = p.onAccent, fontSize = 11.5.sp, fontWeight = FontWeight.Bold)
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Starred favorite contacts strip
            val stars = contacts.filter { it.starred }
            if (stars.isNotEmpty()) {
                item {
                    LazyRow(horizontalArrangement = Arrangement.spacedBy(14.dp)) {
                        items(stars, key = { "star|${it.userId}" }) { u ->
                            Column(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(12.dp))
                                    .clickable { selectedContact = u }
                                    .padding(4.dp),
                                horizontalAlignment = Alignment.CenterHorizontally
                            ) {
                                AvatarCircle(u.shortName, Color(u.avatarColorHex), size = 44.dp, status = u.status)
                                Spacer(Modifier.height(4.dp))
                                Text(u.name, color = p.textSub, fontSize = 11.5.sp)
                            }
                        }
                    }
                }
            }

            // Remote directory search results (shown when keyword is entered and backend returns matches)
            if (q.isNotEmpty() && directoryResults.isNotEmpty()) {
                item {
                    Text(tr(S.contacts_directory_matches_count, directoryResults.size), color = p.accent, fontWeight = FontWeight.Bold, fontSize = 12.5.sp)
                }
                items(directoryResults, key = { "dir|${it.userId}" }) { member ->
                    ContactMemberItem(
                        member = member,
                        selected = selectedUserId == member.userId,
                        onClick = { selectedContact = member }
                    )
                }
            }

            item {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .clip(RoundedCornerShape(14.dp))
                        .background(p.cardAltGlass)
                        .padding(4.dp),
                    horizontalArrangement = Arrangement.spacedBy(4.dp)
                ) {
                    listOf(tr(S.contacts_tab_groups), tr(S.contacts_tab_org_tree)).forEachIndexed { idx, label ->
                        val active = activeTab == idx
                        Box(
                            modifier = Modifier
                                .weight(1f)
                                .height(34.dp)
                                .clip(RoundedCornerShape(10.dp))
                                .background(if (active) p.cardGlass else Color.Transparent)
                                .clickable { activeTab = idx },
                            contentAlignment = Alignment.Center
                        ) {
                            Text(label, color = if (active) p.accent else p.textSub, fontSize = 12.5.sp, fontWeight = FontWeight.Bold)
                        }
                    }
                }
            }

            if (activeTab == 0) {
                val starMembers = filtered.filter { it.starred }
                val starExpanded = q.isNotEmpty() || (expandedGroups["star"] != false)
                item(key = "grp-star") {
                    ContactGroupHeaderCard(
                        title = tr(S.contacts_starred_group_count, starMembers.size),
                        expanded = starExpanded,
                        onToggle = { expandedGroups["star"] = !starExpanded }
                    )
                }
                if (starExpanded) {
                    items(starMembers, key = { "g-star|${it.userId}" }) { m ->
                        ContactMemberItem(
                            member = m,
                            selected = selectedUserId == m.userId,
                            onClick = { selectedContact = m }
                        )
                    }
                }

                contactGroups.forEach { grp ->
                    val members = filtered.filter { it.groupId == grp.groupId || grp.groupId in it.groupIds }
                    val expanded = q.isNotEmpty() || (expandedGroups[grp.groupId] != false)
                    item(key = "grp-${grp.groupId}") {
                        ContactGroupHeaderCard(
                            title = tr(S.contacts_group_name_count, grp.name, members.size),
                            expanded = expanded,
                            onToggle = { expandedGroups[grp.groupId] = !expanded }
                        )
                    }
                    if (expanded) {
                        items(members, key = { "g-${grp.groupId}|${it.userId}" }) { m ->
                            ContactMemberItem(
                                member = m,
                                selected = selectedUserId == m.userId,
                                onClick = { selectedContact = m }
                            )
                        }
                    }
                }

                val knownGroupIds = contactGroups.map { it.groupId }.toSet()
                val ungroupedMembers = filtered.filter { c ->
                    val assigned = c.groupIds.ifEmpty {
                        if (c.groupId.isNotBlank()) listOf(c.groupId) else emptyList()
                    }
                    assigned.none { it in knownGroupIds }
                }
                if (ungroupedMembers.isNotEmpty()) {
                    val ungroupedExpanded = q.isNotEmpty() || (expandedGroups["ungrouped"] != false)
                    item(key = "grp-ungrouped") {
                        ContactGroupHeaderCard(
                            title = tr(S.contacts_ungrouped_count, ungroupedMembers.size),
                            expanded = ungroupedExpanded,
                            onToggle = { expandedGroups["ungrouped"] = !ungroupedExpanded }
                        )
                    }
                    if (ungroupedExpanded) {
                        items(ungroupedMembers, key = { "g-ungrouped|${it.userId}" }) { m ->
                            ContactMemberItem(
                                member = m,
                                selected = selectedUserId == m.userId,
                                onClick = { selectedContact = m }
                            )
                        }
                    }
                }
            } else {
                if (orgTreeRows.isEmpty()) {
                    item(key = "org-empty") {
                        CohavoraCard(
                            modifier = Modifier.fillMaxWidth(),
                            cornerRadius = 14.dp,
                            contentPadding = PaddingValues(16.dp)
                        ) {
                            Text(
                                text = if (q.isNotEmpty()) tr(S.contacts_org_search_empty) else tr(S.contacts_org_empty),
                                color = p.textSub,
                                fontSize = 13.sp,
                                fontWeight = FontWeight.Medium
                            )
                        }
                    }
                } else {
                    items(orgTreeRows, key = { it.key }) { row ->
                        Box(modifier = Modifier.animateItemPlacement()) {
                            when (row) {
                                is OrgTreeRow.Department -> {
                                    OrgTreeDepartmentRow(
                                        row = row,
                                        onToggle = {
                                            val nextOpen = !(expandedDeptIds[row.dept.deptId] == true)
                                            expandedDeptIds[row.dept.deptId] = nextOpen
                                            if (nextOpen &&
                                                !deptMembers.containsKey(row.dept.deptId) &&
                                                row.dept.deptId !in loadingDeptIds
                                            ) {
                                                onExpandDepartment(row.dept.deptId)
                                            }
                                        }
                                    )
                                }
                                is OrgTreeRow.Member -> {
                                    OrgTreeMemberRow(
                                        row = row,
                                        selected = selectedUserId == row.member.userId,
                                        onClick = { selectedContact = row.member }
                                    )
                                }
                                is OrgTreeRow.Notice -> {
                                    if (row.kind == "more") {
                                        TextButton(onClick = { onExpandDepartment(row.deptId) }) { Text(row.text) }
                                    } else {
                                        OrgTreeNoticeRow(row = row)
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    val renderDetailContent: @Composable ColumnScope.(ContactUi, Boolean) -> Unit = { latest, isContact ->
        ContactDetailContent(
            latest = latest,
            isContact = isContact,
            contactGroups = contactGroups,
            editingRelation = editingRelation,
            onEditingRelationChange = { editingRelation = it },
            remarkDraft = remarkDraft,
            onRemarkDraftChange = { remarkDraft = it },
            selectedGroupIdsDraft = selectedGroupIdsDraft,
            onSelectedGroupIdsDraftChange = { selectedGroupIdsDraft = it },
            deleteContactConfirm = deleteContactConfirm,
            onDeleteContactConfirmChange = { deleteContactConfirm = it },
            requestGreeting = requestGreeting,
            onRequestGreetingChange = { requestGreeting = it },
            onToggleFavorite = onToggleFavorite,
            onUpdateContactRelation = onUpdateContactRelation,
            onSendContactRequest = onSendContactRequest,
            onStartVoiceCall = onStartVoiceCall,
            onStartVideoCall = onStartVideoCall,
            onRemoveContact = onRemoveContact,
            onDismissDetail = { selectedContact = null }
        )
    }

    val isSimpleFx = LocalVisualEffectMode.current == VisualEffectMode.Simple
    EffectBox(
        scene = EffectScene.FullWindow,
        modifier = modifier
            .fillMaxSize()
            .background(p.bg),
        renderBackground = !compactIme
    ) {
        Column(modifier = Modifier.fillMaxSize()) {
            if (compactIme) Spacer(Modifier.statusBarsPadding()) else {
                Row(
                    modifier = Modifier
                        .fillMaxWidth()
                        .then(
                            if (isSimpleFx) Modifier.background(p.surface)
                            else Modifier.background(
                                Brush.verticalGradient(
                                    listOf(
                                        p.headerGlass,
                                        p.headerGlass.copy(alpha = p.headerGlass.alpha * 0.5f),
                                        Color.Transparent
                                    )
                                )
                            )
                        )
                        .statusBarsPadding()
                        .padding(horizontal = 16.dp, vertical = 10.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.SpaceBetween
                ) {
                    Text(tr(S.contacts_title), color = p.text, fontSize = 18.sp, fontWeight = FontWeight.Bold)
                    Row(
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        val actionPillShape = RoundedCornerShape(999.dp)
                        Box(
                            modifier = Modifier
                                .clip(actionPillShape)
                                .background(p.controlPillGlass)
                                .then(if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, actionPillShape) else Modifier)
                                .clickable { showManageGroupsSheet = true }
                                .padding(horizontal = 10.dp, vertical = 6.dp)
                        ) {
                            Text(tr(S.contacts_manage_groups_btn), color = p.accent, fontSize = 12.5.sp, fontWeight = FontWeight.SemiBold)
                        }
                        Box(
                            modifier = Modifier
                                .size(36.dp)
                                .clip(actionPillShape)
                                .background(p.controlPillGlass)
                                .then(if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, actionPillShape) else Modifier)
                                .clickable(onClick = onRefreshContacts),
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(Icons.Rounded.Refresh, contentDescription = tr(S.contacts_refresh_cd), tint = p.text, modifier = Modifier.size(19.dp))
                        }
                        Box(
                            modifier = Modifier
                                .size(36.dp)
                                .clip(actionPillShape)
                                .background(p.controlPillGlass)
                                .then(if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, actionPillShape) else Modifier)
                                .clickable {
                                    addContactTarget = ""
                                    addContactGreeting = defaultRequestGreeting
                                    addContactError = null
                                    showAddContactDialog = true
                                },
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(Icons.Rounded.PersonAdd, contentDescription = tr(S.contacts_add_contact_cd), tint = p.text, modifier = Modifier.size(19.dp))
                        }
                        Box(
                            modifier = Modifier
                                .size(36.dp)
                                .clip(actionPillShape)
                                .background(p.controlPillGlass)
                                .then(if (!isSimpleFx) Modifier.border(1.dp, p.glassBorder, actionPillShape) else Modifier)
                                .clickable { showRequests = !showRequests },
                            contentAlignment = Alignment.Center
                        ) {
                            Icon(Icons.Rounded.Add, contentDescription = tr(S.contacts_requests_cd), tint = p.text, modifier = Modifier.size(19.dp))
                        }
                    }
                }
            }

        LaunchedEffect(statusMessage) {
            if (statusMessage != null) {
                delay(5_000L)
                onClearStatusMessage()
            }
        }

        if (!compactIme) statusMessage?.let { msg ->
            Box(
                modifier = Modifier
                    .fillMaxWidth()
                    .background(p.accentSoft)
                    .clickable(onClick = onClearStatusMessage)
                    .padding(horizontal = 16.dp, vertical = 6.dp)
            ) {
                Text(msg, color = p.accent, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
            }
        }

        if (isWide) {
            Row(
                modifier = Modifier
                    .fillMaxWidth()
                    .weight(1f)
            ) {
                renderListPane(
                    latestSelected?.userId,
                    Modifier
                        .weight(0.44f)
                        .fillMaxHeight()
                )
                Box(
                    modifier = Modifier
                        .width(1.dp)
                        .fillMaxHeight()
                        .background(p.border)
                )
                Box(
                    modifier = Modifier
                        .weight(0.56f)
                        .fillMaxHeight()
                ) {
                    if (latestSelected != null) {
                        Column(
                            modifier = Modifier
                                .fillMaxSize()
                                .imePadding()
                                .verticalScroll(rememberScrollState())
                                .padding(
                                    start = 20.dp,
                                    end = 20.dp,
                                    top = 16.dp,
                                    bottom = bottomBarPadding.calculateBottomPadding() + 18.dp
                                ),
                            verticalArrangement = Arrangement.spacedBy(12.dp)
                        ) {
                            renderDetailContent(latestSelected, isSelectedContact)
                        }
                    } else {
                        ContactDetailEmptyPlaceholder(modifier = Modifier.fillMaxSize())
                    }
                }
            }
        } else {
            renderListPane(
                null,
                Modifier
                    .fillMaxWidth()
                    .weight(1f)
            )
        }
    }
    }

    if (!isWide && latestSelected != null) {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = { selectedContact = null },
            sheetState = sheetState,
            windowInsets = WindowInsets.statusBars,
            dragHandle = if (hasCompactImeViewport()) null else { { BottomSheetDefaults.DragHandle() } },
            containerColor = p.surface,
            contentColor = p.text
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .cohavoraSemanticsRoot()
                    .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 18.dp)
                    .padding(bottom = 18.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                renderDetailContent(latestSelected, isSelectedContact)
            }
        }
    }

    if (showManageGroupsSheet) {
        val sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true)
        ModalBottomSheet(
            onDismissRequest = {
                showManageGroupsSheet = false
                renamingGroupId = null
                deleteGroupConfirmId = null
            },
            sheetState = sheetState,
            windowInsets = WindowInsets.statusBars,
            dragHandle = if (hasCompactImeViewport()) null else { { BottomSheetDefaults.DragHandle() } },
            containerColor = p.surface,
            contentColor = p.text
        ) {
            Column(
                modifier = Modifier
                    .fillMaxWidth()
                    .cohavoraSemanticsRoot()
                    .windowInsetsPadding(WindowInsets.navigationBars.union(WindowInsets.ime))
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = 18.dp)
                    .padding(bottom = 18.dp),
                verticalArrangement = Arrangement.spacedBy(12.dp)
            ) {
                Text(tr(S.contacts_manage_groups_title), color = p.text, fontWeight = FontWeight.Bold, fontSize = 16.sp)
                Row(
                    modifier = Modifier.fillMaxWidth(),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    OutlinedTextField(
                        value = newGroupName,
                        onValueChange = { newGroupName = it },
                        modifier = Modifier.weight(1f),
                        label = { Text(tr(S.contacts_new_group_name_label)) },
                        singleLine = true,
                        shape = RoundedCornerShape(12.dp)
                    )
                    CohavoraPrimaryButton(
                        text = tr(S.contacts_create_group_btn),
                        onClick = {
                            val name = newGroupName.trim()
                            if (name.isNotEmpty()) {
                                onCreateGroup(name)
                                newGroupName = ""
                            }
                        }
                    )
                }

                if (contactGroups.isEmpty()) {
                    Text(tr(S.contacts_no_custom_groups), color = p.textMuted, fontSize = 12.5.sp)
                } else {
                    LazyColumn(
                        modifier = Modifier
                            .fillMaxWidth()
                            .heightIn(max = 320.dp),
                        verticalArrangement = Arrangement.spacedBy(8.dp)
                    ) {
                        items(contactGroups, key = { it.groupId }) { grp ->
                            val memberCount = contacts.count { it.groupId == grp.groupId || grp.groupId in it.groupIds }
                            CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                                if (renamingGroupId == grp.groupId) {
                                    OutlinedTextField(
                                        value = renameGroupDraft,
                                        onValueChange = { renameGroupDraft = it },
                                        modifier = Modifier.fillMaxWidth(),
                                        label = { Text(tr(S.contacts_rename_group_label)) },
                                        singleLine = true,
                                        shape = RoundedCornerShape(12.dp)
                                    )
                                    Spacer(Modifier.height(8.dp))
                                    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                                        CohavoraOutlineButton(
                                            text = tr(S.contacts_cancel_btn),
                                            onClick = { renamingGroupId = null },
                                            modifier = Modifier.weight(1f)
                                        )
                                        CohavoraPrimaryButton(
                                            text = tr(S.contacts_save_name_btn),
                                            onClick = {
                                                val updated = renameGroupDraft.trim()
                                                if (updated.isNotEmpty()) {
                                                    onRenameGroup(grp.groupId, updated)
                                                    renamingGroupId = null
                                                }
                                            },
                                            modifier = Modifier.weight(1f)
                                        )
                                    }
                                } else {
                                    Row(
                                        modifier = Modifier.fillMaxWidth(),
                                        verticalAlignment = Alignment.CenterVertically,
                                        horizontalArrangement = Arrangement.SpaceBetween
                                    ) {
                                        Column(modifier = Modifier.weight(1f)) {
                                            Text(grp.name, color = p.text, fontWeight = FontWeight.Bold, fontSize = 14.sp)
                                            Text(tr(S.contacts_group_member_count, memberCount), color = p.textSub, fontSize = 11.5.sp)
                                        }
                                        Row(verticalAlignment = Alignment.CenterVertically) {
                                            TextButton(onClick = {
                                                deleteGroupConfirmId = null
                                                renamingGroupId = grp.groupId
                                                renameGroupDraft = grp.name
                                            }) { Text(tr(S.contacts_rename_btn), fontSize = 12.sp) }
                                            if (deleteGroupConfirmId == grp.groupId) {
                                                TextButton(onClick = {
                                                    deleteGroupConfirmId = null
                                                    onDeleteGroup(grp.groupId)
                                                }) { Text(tr(S.contacts_confirm_delete_btn), color = p.danger, fontSize = 12.sp, fontWeight = FontWeight.Bold) }
                                            } else {
                                                TextButton(onClick = { deleteGroupConfirmId = grp.groupId }) {
                                                    Text(tr(S.contacts_delete_btn), color = p.danger, fontSize = 12.sp)
                                                }
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    if (showAddContactDialog) {
        AlertDialog(
            onDismissRequest = {
                showAddContactDialog = false
                addContactError = null
            },
            containerColor = p.surface,
            titleContentColor = p.text,
            textContentColor = p.textSub,
            title = {
                Text(
                    text = tr(S.contacts_add_dialog_title),
                    fontWeight = FontWeight.Bold,
                    fontSize = 16.sp
                )
            },
            text = {
                Column(verticalArrangement = Arrangement.spacedBy(8.dp)) {
                    OutlinedTextField(
                        value = addContactTarget,
                        onValueChange = {
                            addContactTarget = it
                            addContactError = null
                        },
                        label = { Text(tr(S.contacts_add_target_label)) },
                        singleLine = true,
                        isError = addContactError != null,
                        modifier = Modifier.fillMaxWidth()
                    )
                    OutlinedTextField(
                        value = addContactGreeting,
                        onValueChange = { addContactGreeting = it },
                        label = { Text(tr(S.contacts_request_greeting_label)) },
                        singleLine = true,
                        modifier = Modifier.fillMaxWidth()
                    )
                    addContactError?.let { err ->
                        Text(err, color = p.danger, fontSize = 12.sp)
                    }
                }
            },
            confirmButton = {
                TextButton(
                    onClick = {
                        val trimmedTarget = addContactTarget.trim()
                        if (trimmedTarget.isEmpty()) {
                            addContactError = AppStrings.get(S.contacts_add_target_empty_err)
                        } else {
                            showAddContactDialog = false
                            addContactError = null
                            onSendContactRequest(trimmedTarget, addContactGreeting.trim())
                        }
                    }
                ) {
                    Text(tr(S.contacts_add_send_btn), color = p.accent, fontWeight = FontWeight.Bold)
                }
            },
            dismissButton = {
                TextButton(
                    onClick = {
                        showAddContactDialog = false
                        addContactError = null
                    }
                ) {
                    Text(tr(S.contacts_cancel_btn), color = p.textSub)
                }
            }
        )
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun ColumnScope.ContactDetailContent(
    latest: ContactUi,
    isContact: Boolean,
    contactGroups: List<ContactGroupUi>,
    editingRelation: Boolean,
    onEditingRelationChange: (Boolean) -> Unit,
    remarkDraft: String,
    onRemarkDraftChange: (String) -> Unit,
    selectedGroupIdsDraft: List<String>,
    onSelectedGroupIdsDraftChange: (List<String>) -> Unit,
    deleteContactConfirm: Boolean,
    onDeleteContactConfirmChange: (Boolean) -> Unit,
    requestGreeting: String,
    onRequestGreetingChange: (String) -> Unit,
    onToggleFavorite: (userId: String, favorite: Boolean) -> Unit,
    onUpdateContactRelation: (userId: String, remark: String, groupIds: List<String>, favorite: Boolean) -> Unit,
    onSendContactRequest: (userId: String, greeting: String) -> Unit,
    onStartVoiceCall: (userId: String) -> Unit,
    onStartVideoCall: (userId: String) -> Unit,
    onRemoveContact: (userId: String) -> Unit,
    onDismissDetail: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Row(
        modifier = Modifier.fillMaxWidth(),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.SpaceBetween
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            AvatarCircle(latest.shortName, Color(latest.avatarColorHex), size = 50.dp, status = latest.status)
            Column {
                Text(latest.name, color = p.text, fontWeight = FontWeight.Bold, fontSize = 17.sp)
                Text("${displayDepartment(latest.department)} · ${displayJobTitle(latest.title)}", color = p.textSub, fontSize = 12.5.sp)
                Text(tr(S.contacts_status_detail, tr(latest.status.labelRef)), color = p.textMuted, fontSize = 11.5.sp)
            }
        }
        if (isContact) {
            IconButton(onClick = { onToggleFavorite(latest.userId, !latest.starred) }) {
                Icon(
                    if (latest.starred) Icons.Rounded.Star else Icons.Rounded.StarOutline,
                    contentDescription = tr(S.contacts_star_cd),
                    tint = if (latest.starred) Color(0xFFFBBF24) else p.textSub
                )
            }
        }
    }

    CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
        val displayAccount = latest.account.trim()
            .ifEmpty { latest.personalMeetingCode.trim().takeIf { it.isNotEmpty() && it != latest.userId }.orEmpty() }
            .ifEmpty { "—" }
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(tr(S.contacts_detail_user_meeting_id), color = p.textSub, fontSize = 12.sp)
            Text(displayAccount, color = p.text, fontWeight = FontWeight.Bold, fontFamily = FontFamily.Monospace, fontSize = 12.sp)
        }
        Spacer(Modifier.height(6.dp))
        Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
            Text(tr(S.contacts_detail_email), color = p.textSub, fontSize = 12.sp)
            Text(latest.email.trim().ifEmpty { "—" }, color = p.text, fontSize = 12.sp)
        }
        if (latest.phone.isNotBlank()) {
            Spacer(Modifier.height(6.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text(tr(S.contacts_detail_phone), color = p.textSub, fontSize = 12.sp)
                Text(latest.phone, color = p.text, fontSize = 12.sp)
            }
        }
        if (latest.signature.isNotBlank()) {
            Spacer(Modifier.height(6.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text(tr(S.contacts_detail_signature), color = p.textSub, fontSize = 12.sp)
                Text(latest.signature, color = p.text, fontSize = 12.sp, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
        }
        if (isContact) {
            val memberGroupNames = contactGroups
                .filter { it.groupId == latest.groupId || it.groupId in latest.groupIds }
                .map { it.name }
            Spacer(Modifier.height(6.dp))
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.SpaceBetween) {
                Text(tr(S.contacts_detail_groups), color = p.textSub, fontSize = 12.sp)
                Text(
                    if (memberGroupNames.isEmpty()) tr(S.contacts_ungrouped_label) else memberGroupNames.joinToString(" / "),
                    color = p.text,
                    fontSize = 12.sp
                )
            }
        }
    }

    if (isContact) {
        if (editingRelation) {
            CohavoraCard(containerColor = p.surfaceAlt, cornerRadius = 14.dp, contentPadding = PaddingValues(12.dp)) {
                Text(tr(S.contacts_edit_relation_btn), color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                Spacer(Modifier.height(8.dp))
                OutlinedTextField(
                    value = remarkDraft,
                    onValueChange = onRemarkDraftChange,
                    modifier = Modifier.fillMaxWidth(),
                    label = { Text(tr(S.contacts_remark_label)) },
                    singleLine = true,
                    shape = RoundedCornerShape(12.dp)
                )
                Spacer(Modifier.height(8.dp))
                Text(tr(S.contacts_detail_groups), color = p.textSub, fontSize = 12.sp, fontWeight = FontWeight.SemiBold)
                Spacer(Modifier.height(6.dp))
                if (contactGroups.isEmpty()) {
                    Text(tr(S.contacts_no_custom_groups_hint), color = p.textMuted, fontSize = 11.5.sp)
                } else {
                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                        verticalArrangement = Arrangement.spacedBy(6.dp)
                    ) {
                        contactGroups.forEach { grp ->
                            val assigned = grp.groupId in selectedGroupIdsDraft
                            Box(
                                modifier = Modifier
                                    .clip(RoundedCornerShape(999.dp))
                                    .background(if (assigned) p.accent else p.surface)
                                    .border(1.dp, if (assigned) p.accent else p.border, RoundedCornerShape(999.dp))
                                    .clickable {
                                        onSelectedGroupIdsDraftChange(
                                            if (assigned) {
                                                selectedGroupIdsDraft - grp.groupId
                                            } else {
                                                (selectedGroupIdsDraft + grp.groupId).distinct()
                                            }
                                        )
                                    }
                                    .padding(horizontal = 12.dp, vertical = 6.dp)
                            ) {
                                Text(
                                    text = grp.name,
                                    color = if (assigned) p.onAccent else p.textSub,
                                    fontSize = 12.sp,
                                    fontWeight = FontWeight.SemiBold
                                )
                            }
                        }
                    }
                }
                Spacer(Modifier.height(10.dp))
                Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                    CohavoraOutlineButton(
                        text = tr(S.contacts_cancel_btn),
                        onClick = { onEditingRelationChange(false) },
                        modifier = Modifier.weight(1f)
                    )
                    CohavoraPrimaryButton(
                        text = tr(S.contacts_save_settings_btn),
                        icon = Icons.Rounded.Check,
                        onClick = {
                            onUpdateContactRelation(latest.userId, remarkDraft, selectedGroupIdsDraft, latest.starred)
                            onEditingRelationChange(false)
                        },
                        modifier = Modifier.weight(1f)
                    )
                }
            }
        } else {
            CohavoraOutlineButton(
                text = tr(S.contacts_edit_relation_btn),
                icon = Icons.Rounded.Edit,
                onClick = {
                    val knownIds = contactGroups.map { it.groupId }.toSet()
                    onRemarkDraftChange(latest.remark)
                    onSelectedGroupIdsDraftChange(
                        latest.groupIds
                            .ifEmpty { if (latest.groupId.isNotBlank()) listOf(latest.groupId) else emptyList() }
                            .filter { it in knownIds }
                    )
                    onEditingRelationChange(true)
                },
                modifier = Modifier.fillMaxWidth()
            )
        }
    } else {
        OutlinedTextField(
            value = requestGreeting,
            onValueChange = onRequestGreetingChange,
            modifier = Modifier.fillMaxWidth(),
            label = { Text(tr(S.contacts_request_greeting_label)) },
            singleLine = true,
            shape = RoundedCornerShape(12.dp)
        )
        CohavoraOutlineButton(
            text = tr(S.contacts_add_contact_btn),
            icon = Icons.Rounded.Add,
            onClick = {
                onSendContactRequest(latest.userId, requestGreeting.ifBlank { AppStrings.get(S.contacts_default_request_greeting) })
                onDismissDetail()
            },
            modifier = Modifier.fillMaxWidth()
        )
    }

    Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        CohavoraOutlineButton(
            text = tr(S.contacts_voice_call_btn),
            icon = Icons.Rounded.Call,
            onClick = {
                onDismissDetail()
                onStartVoiceCall(latest.userId)
            },
            modifier = Modifier.weight(1f)
        )
        CohavoraPrimaryButton(
            text = tr(S.contacts_video_call_btn),
            icon = Icons.Rounded.Videocam,
            onClick = {
                onDismissDetail()
                onStartVideoCall(latest.userId)
            },
            modifier = Modifier.weight(1f)
        )
    }

    if (isContact) {
        if (deleteContactConfirm) {
            Row(modifier = Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                CohavoraOutlineButton(
                    text = tr(S.contacts_cancel_remove_btn),
                    onClick = { onDeleteContactConfirmChange(false) },
                    modifier = Modifier.weight(1f)
                )
                Button(
                    onClick = {
                        onDeleteContactConfirmChange(false)
                        onDismissDetail()
                        onRemoveContact(latest.userId)
                    },
                    modifier = Modifier.weight(1f).height(44.dp),
                    shape = RoundedCornerShape(14.dp),
                    colors = ButtonDefaults.buttonColors(containerColor = p.danger, contentColor = Color.White)
                ) {
                    Text(tr(S.contacts_confirm_delete_btn), fontWeight = FontWeight.Bold)
                }
            }
        } else {
            CohavoraOutlineButton(
                text = tr(S.contacts_remove_contact_btn),
                icon = Icons.Rounded.DeleteOutline,
                onClick = { onDeleteContactConfirmChange(true) },
                modifier = Modifier.fillMaxWidth()
            )
        }
    }
}

@Composable
private fun ContactDetailEmptyPlaceholder(modifier: Modifier = Modifier) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = modifier.padding(24.dp),
        contentAlignment = Alignment.Center
    ) {
        Column(
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(10.dp)
        ) {
            Box(
                modifier = Modifier
                    .size(52.dp)
                    .clip(RoundedCornerShape(16.dp))
                    .background(p.surfaceAlt),
                contentAlignment = Alignment.Center
            ) {
                Icon(
                    imageVector = Icons.Rounded.Contacts,
                    contentDescription = null,
                    tint = p.textMuted,
                    modifier = Modifier.size(26.dp)
                )
            }
            Text(
                text = tr(S.contacts_select_placeholder),
                color = p.textSub,
                fontSize = 13.5.sp,
                fontWeight = FontWeight.Medium
            )
        }
    }
}

@Composable
private fun ContactGroupHeaderCard(
    title: String,
    expanded: Boolean,
    onToggle: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    val reduceMotion = rememberReduceMotionEnabled()
    val chevronRot by animateFloatAsState(
        targetValue = if (expanded) 180f else 0f,
        animationSpec = if (reduceMotion) snap() else tween(160),
        label = "groupChevronRot"
    )
    CohavoraCard(cornerRadius = 14.dp, onClick = onToggle, contentPadding = PaddingValues(horizontal = 13.dp, vertical = 10.dp)) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Text(title, color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
            Icon(
                Icons.Rounded.ExpandMore,
                contentDescription = null,
                tint = p.textSub,
                modifier = Modifier.graphicsLayer { rotationZ = chevronRot }
            )
        }
    }
}

@Composable
private fun ContactMemberItem(
    member: ContactUi,
    selected: Boolean = false,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    CohavoraCard(
        containerColor = if (selected) p.accentSoft else p.cardGlass,
        borderColor = if (selected) p.accent else p.glassBorder,
        cornerRadius = 14.dp,
        onClick = onClick,
        contentPadding = PaddingValues(horizontal = 12.dp, vertical = 9.dp)
    ) {
        Row(
            modifier = Modifier.fillMaxWidth(),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.SpaceBetween
        ) {
            Row(
                modifier = Modifier.weight(1f),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp)
            ) {
                AvatarCircle(member.shortName, Color(member.avatarColorHex), size = 36.dp, status = member.status)
                Column {
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        Text(member.name, color = p.text, fontWeight = FontWeight.Bold, fontSize = 13.5.sp)
                        Text(displayJobTitle(member.title), color = p.textMuted, fontSize = 11.sp, maxLines = 1)
                    }
                    Text("${displayDepartment(member.department)} · ${tr(member.status.labelRef)}", color = p.textSub, fontSize = 11.5.sp, maxLines = 1)
                }
            }
            Icon(Icons.Rounded.ChevronRight, contentDescription = null, tint = p.textMuted)
        }
    }
}

private val TREE_INDENT_STEP = 18.dp
private const val MAX_VISUAL_TREE_DEPTH = 5

private fun Modifier.treeIndentAndLines(
    depth: Int,
    ancestorHasNextSibling: List<Boolean>,
    isLastSibling: Boolean,
    lineColor: Color
): Modifier {
    val visualDepth = depth.coerceIn(0, MAX_VISUAL_TREE_DEPTH)
    if (visualDepth == 0) return this
    val startPad = TREE_INDENT_STEP * visualDepth
    return this
        .drawBehind {
            val stepPx = TREE_INDENT_STEP.toPx()
            val strokePx = 1.25.dp.toPx()
            val midY = size.height / 2f
            for (level in 0 until (visualDepth - 1)) {
                if (ancestorHasNextSibling.getOrNull(level) == true) {
                    val x = level * stepPx + stepPx / 2f
                    drawLine(
                        color = lineColor,
                        start = Offset(x, 0f),
                        end = Offset(x, size.height),
                        strokeWidth = strokePx
                    )
                }
            }
            val curX = (visualDepth - 1) * stepPx + stepPx / 2f
            val branchEndY = if (isLastSibling) midY else size.height
            drawLine(
                color = lineColor,
                start = Offset(curX, 0f),
                end = Offset(curX, branchEndY),
                strokeWidth = strokePx
            )
            drawLine(
                color = lineColor,
                start = Offset(curX, midY),
                end = Offset(visualDepth * stepPx - 3.dp.toPx(), midY),
                strokeWidth = strokePx
            )
        }
        .padding(start = startPad)
}

@Composable
private fun OrgTreeDepartmentRow(
    row: OrgTreeRow.Department,
    onToggle: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .treeIndentAndLines(
                depth = row.depth,
                ancestorHasNextSibling = row.ancestorHasNextSibling,
                isLastSibling = row.isLastSibling,
                lineColor = p.border
            )
    ) {
        CohavoraCard(
            modifier = Modifier.fillMaxWidth(),
            containerColor = if (row.depth == 0) p.cardAltGlass else p.cardGlass,
            cornerRadius = 14.dp,
            onClick = onToggle,
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 10.dp)
        ) {
            Row(
                modifier = Modifier.fillMaxWidth(),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.SpaceBetween
            ) {
                Row(
                    modifier = Modifier.weight(1f),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(8.dp)
                ) {
                    val reduceMotion = rememberReduceMotionEnabled()
                    val chevronDeg by animateFloatAsState(
                        targetValue = if (row.expanded) 90f else 0f,
                        animationSpec = if (reduceMotion) snap() else tween(160),
                        label = "deptChevronRot"
                    )
                    Icon(
                        imageVector = Icons.Rounded.ChevronRight,
                        contentDescription = if (row.expanded) tr(S.contacts_collapse_cd) else tr(S.contacts_expand_cd),
                        tint = p.textSub,
                        modifier = Modifier
                            .size(18.dp)
                            .graphicsLayer { rotationZ = chevronDeg }
                    )
                    Icon(
                        imageVector = when {
                            row.depth == 0 -> Icons.Rounded.AccountTree
                            row.expanded -> Icons.Rounded.FolderOpen
                            else -> Icons.Rounded.Folder
                        },
                        contentDescription = null,
                        tint = if (row.depth == 0 || row.expanded) p.accent else p.textSub,
                        modifier = Modifier.size(17.dp)
                    )
                    Text(
                        text = row.dept.name,
                        color = p.text,
                        fontWeight = if (row.depth == 0) FontWeight.Bold else FontWeight.SemiBold,
                        fontSize = if (row.depth == 0) 14.sp else 13.sp,
                        maxLines = 1,
                        overflow = TextOverflow.Ellipsis
                    )
                }
                Spacer(Modifier.width(8.dp))
                if (row.isLoading) {
                    CircularProgressIndicator(
                        color = p.accent,
                        modifier = Modifier.size(14.dp),
                        strokeWidth = 2.dp
                    )
                } else if (row.memberCountLabel.isNotEmpty()) {
                    Text(
                        text = row.memberCountLabel,
                        color = if (row.isRestricted) p.warning else p.textMuted,
                        fontSize = 11.5.sp,
                        fontWeight = FontWeight.Medium,
                        maxLines = 1
                    )
                }
            }
        }
    }
}

@Composable
private fun OrgTreeMemberRow(
    row: OrgTreeRow.Member,
    selected: Boolean = false,
    onClick: () -> Unit
) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .treeIndentAndLines(
                depth = row.depth,
                ancestorHasNextSibling = row.ancestorHasNextSibling,
                isLastSibling = row.isLastSibling,
                lineColor = p.border
            )
    ) {
        ContactMemberItem(
            member = row.member,
            selected = selected,
            onClick = onClick
        )
    }
}

@Composable
private fun OrgTreeNoticeRow(row: OrgTreeRow.Notice) {
    val p = CohavoraThemeTokens.palette
    Box(
        modifier = Modifier
            .fillMaxWidth()
            .treeIndentAndLines(
                depth = row.depth,
                ancestorHasNextSibling = row.ancestorHasNextSibling,
                isLastSibling = row.isLastSibling,
                lineColor = p.border
            )
    ) {
        CohavoraCard(
            modifier = Modifier.fillMaxWidth(),
            containerColor = p.cardAltGlass,
            cornerRadius = 12.dp,
            contentPadding = PaddingValues(horizontal = 12.dp, vertical = 9.dp)
        ) {
            Row(
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(8.dp)
            ) {
                if (row.isLoading) {
                    CircularProgressIndicator(
                        color = p.accent,
                        modifier = Modifier.size(13.dp),
                        strokeWidth = 2.dp
                    )
                }
                Text(
                    text = row.text,
                    color = if (row.kind == "restricted") p.warning else p.textMuted,
                    fontSize = 12.sp
                )
            }
        }
    }
}

@Composable
private fun displayDepartment(raw: String): String {
    val clean = raw.trim()
    return if (clean.isEmpty() || clean == "企业成员" || clean == "Organization Member") {
        tr(S.contacts_default_department)
    } else {
        clean
    }
}

@Composable
private fun displayJobTitle(raw: String): String {
    val clean = raw.trim()
    return if (clean.isEmpty() || clean == "成员" || clean == "Member") {
        tr(S.contacts_default_job_title)
    } else {
        clean
    }
}
