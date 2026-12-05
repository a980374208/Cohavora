// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

package com.cohavora.core.model

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test

class OrgTreeBuilderTest {

    private fun contact(id: String, name: String, dept: String = "研发", title: String = "工程师") = ContactUi(
        userId = id,
        name = name,
        shortName = name.first().toString(),
        department = dept,
        title = title,
        status = PresenceStatus.Online,
        statusDetail = "在线",
        groupId = "core",
        starred = false,
        personalMeetingCode = id,
        email = "$id@cohavora.io",
        avatarColorHex = 0xFF0969DA
    )

    @Test
    fun buildsNestedTreeRespectingSortOrderSubDeptsBeforeMembersAndKeyFormat() {
        val depts = listOf(
            OrgDepartmentUi("d-sub-b", "B 组", "总/B", memberIds = listOf("u2"), parentId = "d-root", sortOrder = 2),
            OrgDepartmentUi("d-root", "总公司", "总", memberIds = listOf("u1"), parentId = "", descendantMemberCount = 3, sortOrder = 0),
            OrgDepartmentUi("d-sub-a", "A 组", "总/A", memberIds = emptyList(), parentId = "d-root", sortOrder = 1),
            OrgDepartmentUi("d-leaf", "A1 小组", "总/A/A1", memberIds = listOf("u3"), parentId = "d-sub-a", sortOrder = 1)
        )
        val contacts = listOf(contact("u1", "王一"), contact("u2", "李二"), contact("u3", "张三"))

        assertEquals(listOf("d-root"), OrgTreeBuilder.rootDepartmentIds(depts))

        val collapsed = AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            OrgTreeBuilder.buildVisibleRows(
                departments = depts,
                expandedDeptIds = emptySet(),
                deptMembers = emptyMap(),
                allContactsFallback = contacts,
                loadingDeptIds = emptySet(),
                restrictedDeptIds = emptySet(),
                query = ""
            )
        }
        assertEquals(1, collapsed.size)
        val rootRow = collapsed[0] as OrgTreeRow.Department
        assertEquals(0, rootRow.depth)
        assertEquals("3 人", rootRow.memberCountLabel)
        assertFalse(rootRow.key.contains('|'))

        val collapsedEn = AppLocale.withLanguageForTest(AppLanguage.English) {
            OrgTreeBuilder.buildVisibleRows(
                departments = depts,
                expandedDeptIds = emptySet(),
                deptMembers = emptyMap(),
                allContactsFallback = contacts,
                loadingDeptIds = emptySet(),
                restrictedDeptIds = emptySet(),
                query = ""
            )
        }
        assertEquals("3 members", (collapsedEn[0] as OrgTreeRow.Department).memberCountLabel)

        val expanded = OrgTreeBuilder.buildVisibleRows(
            departments = depts,
            expandedDeptIds = setOf("d-root", "d-sub-a"),
            deptMembers = mapOf("d-root" to listOf(contacts[0]), "d-sub-a" to emptyList()),
            allContactsFallback = contacts,
            loadingDeptIds = emptySet(),
            restrictedDeptIds = emptySet(),
            query = ""
        )
        // Expected order: d-root -> d-sub-a -> d-leaf -> d-sub-b -> u1 (direct member of d-root after sub-depts)
        assertEquals(
            listOf("dept-d-root", "dept-d-sub-a", "dept-d-leaf", "dept-d-sub-b", "d-d-root|u1"),
            expanded.map { it.key }
        )
        assertEquals(0, expanded[0].depth)
        assertEquals(1, expanded[1].depth)
        assertEquals(2, expanded[2].depth)
        assertEquals(1, expanded[3].depth)
        assertEquals(1, expanded[4].depth)
        assertTrue((expanded[1] as OrgTreeRow.Department).ancestorHasNextSibling == listOf(false))
        assertTrue((expanded[2] as OrgTreeRow.Department).isLastSibling)
        assertFalse((expanded[3] as OrgTreeRow.Department).isLastSibling)
        assertTrue((expanded[4] as OrgTreeRow.Member).isLastSibling)
    }

    @Test
    fun breaksCyclesAndOrphanParentsSafely() {
        val depts = listOf(
            OrgDepartmentUi("d-self", "自环部门", "自环", parentId = "d-self", sortOrder = 2),
            OrgDepartmentUi("d-a", "互环 A", "A", parentId = "d-b", sortOrder = 1),
            OrgDepartmentUi("d-b", "互环 B", "B", parentId = "d-a", sortOrder = 3),
            OrgDepartmentUi("d-orphan", "悬空父节点", "孤儿", parentId = "missing-id", sortOrder = 4)
        )

        val roots = OrgTreeBuilder.rootDepartmentIds(depts)
        assertTrue(roots.contains("d-self"))
        assertTrue(roots.contains("d-orphan"))
        assertTrue(roots.contains("d-a") || roots.contains("d-b"))

        val rows = OrgTreeBuilder.buildVisibleRows(
            departments = depts,
            expandedDeptIds = setOf("d-self", "d-a", "d-b"),
            deptMembers = emptyMap(),
            allContactsFallback = emptyList(),
            loadingDeptIds = emptySet(),
            restrictedDeptIds = emptySet(),
            query = ""
        )
        assertEquals(4, rows.count { it is OrgTreeRow.Department })
    }

    @Test
    fun emitsLoadingRestrictedEmptyNoticesAndFiltersQueryBranches() {
        val depts = listOf(
            OrgDepartmentUi("d0", "研发中心", "研发中心", parentId = "", sortOrder = 0),
            OrgDepartmentUi("d1", "客户端组", "研发中心/客户端组", parentId = "d0", sortOrder = 1),
            OrgDepartmentUi("d2", "财务部", "研发中心/财务部", parentId = "d0", sortOrder = 2),
            OrgDepartmentUi("d3", "空闲组", "研发中心/空闲组", parentId = "d0", sortOrder = 3)
        )
        val rowsZh = AppLocale.withLanguageForTest(AppLanguage.Chinese) {
            OrgTreeBuilder.buildVisibleRows(
                departments = depts,
                expandedDeptIds = setOf("d0", "d1", "d2", "d3"),
                deptMembers = mapOf(
                    "d1" to listOf(contact("u1", "林晨", "客户端组")),
                    "d2" to emptyList(),
                    "d3" to emptyList()
                ),
                allContactsFallback = emptyList(),
                loadingDeptIds = setOf("d1"),
                restrictedDeptIds = setOf("d2"),
                query = ""
            )
        }
        val notices = rowsZh.filterIsInstance<OrgTreeRow.Notice>()
        assertEquals(listOf("loading", "restricted", "empty"), notices.map { it.kind })
        assertEquals(listOf("正在加载成员…", "仅同部门成员可见", "该部门暂无直属成员"), notices.map { it.text })
        assertEquals("受限", rowsZh.filterIsInstance<OrgTreeRow.Department>().first { it.dept.deptId == "d2" }.memberCountLabel)
        assertTrue(notices.none { it.key.contains('|') })

        val rowsEn = AppLocale.withLanguageForTest(AppLanguage.English) {
            OrgTreeBuilder.buildVisibleRows(
                departments = depts,
                expandedDeptIds = setOf("d0", "d1", "d2", "d3"),
                deptMembers = mapOf(
                    "d1" to listOf(contact("u1", "林晨", "客户端组")),
                    "d2" to emptyList(),
                    "d3" to emptyList()
                ),
                allContactsFallback = emptyList(),
                loadingDeptIds = setOf("d1"),
                restrictedDeptIds = setOf("d2"),
                query = ""
            )
        }
        val noticesEn = rowsEn.filterIsInstance<OrgTreeRow.Notice>()
        assertEquals(
            listOf(
                "Loading members…",
                "Only members of your department are visible",
                "No direct members in this department"
            ),
            noticesEn.map { it.text }
        )
        val deptRowsEn = rowsEn.filterIsInstance<OrgTreeRow.Department>().associateBy { it.dept.deptId }
        assertEquals("3 sub-depts", deptRowsEn["d0"]?.memberCountLabel)
        assertEquals("1 member", deptRowsEn["d1"]?.memberCountLabel)
        assertEquals("Restricted", deptRowsEn["d2"]?.memberCountLabel)

        val filtered = OrgTreeBuilder.buildVisibleRows(
            departments = depts,
            expandedDeptIds = emptySet(),
            deptMembers = mapOf("d1" to listOf(contact("u1", "林晨", "客户端组"))),
            allContactsFallback = emptyList(),
            loadingDeptIds = emptySet(),
            restrictedDeptIds = emptySet(),
            query = "林晨"
        )
        assertEquals(listOf("dept-d0", "dept-d1", "d-d1|u1"), filtered.map { it.key })
    }

    @Test
    fun meetingHelpersAndSettingsDefaultsMatchExpectations() {
        assertEquals("842910365", normalizeMeetingId(" 842-910 365 "))
        assertFalse(AppSettingsState().e2eeDefault)

        val idle = MeetingRoomUiState()
        assertFalse(idle.hasActiveMeeting)

        val live = MeetingRoomUiState(
            meetingId = "842910365",
            connectionState = RoomConnectionBannerState.Connected
        )
        assertTrue(live.hasActiveMeeting)
    }
}
