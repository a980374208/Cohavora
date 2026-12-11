// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  OrgDepartment,
  OrgMember,
  OrgTreeModel,
  VisibleOrgNode,
  VisibleOrgNodeKind,
  createEmptyOrgTree
} from '../OrgTreeModel';
import { CohavoraLazyDataSource } from './CohavoraLazyDataSource';

export function orgNodeKey(node: VisibleOrgNode): string {
  return node.nodeKey;
}

export function orgNodeSameContent(a: VisibleOrgNode, b: VisibleOrgNode): boolean {
  if (
    a.nodeKey !== b.nodeKey ||
    a.kind !== b.kind ||
    a.depth !== b.depth ||
    a.expanded !== b.expanded ||
    a.hasChildren !== b.hasChildren ||
    a.departmentId !== b.departmentId ||
    a.departmentName !== b.departmentName ||
    a.memberCount !== b.memberCount
  ) {
    return false;
  }
  const am: OrgMember | null = a.member;
  const bm: OrgMember | null = b.member;
  if (am === null && bm === null) {
    return true;
  }
  if (am === null || bm === null) {
    return false;
  }
  return (
    am.userId === bm.userId &&
    am.nickname === bm.nickname &&
    am.faceUrl === bm.faceUrl &&
    am.position === bm.position &&
    am.departmentName === bm.departmentName
  );
}

/**
 * MVD tree projection model flattening hierarchical OrgTreeModel into incremental
 * VisibleOrgNode rows backed by CohavoraLazyDataSource.
 */
export class OrgTreeLazyModel {
  public readonly dataSource: CohavoraLazyDataSource<VisibleOrgNode> =
    new CohavoraLazyDataSource<VisibleOrgNode>();

  private tree: OrgTreeModel = createEmptyOrgTree();
  private expandedDeptIds: Set<string> = new Set<string>();
  private loadingDeptIds: Set<string> = new Set<string>();
  private restrictedDeptIds: Set<string> = new Set<string>();
  private hasMoreDeptIds: Set<string> = new Set<string>();
  private searchQuery: string = '';

  public setTree(nextTree: OrgTreeModel, autoExpandRoot: boolean = true): void {
    this.tree = nextTree;
    if (autoExpandRoot && nextTree.departments.length > 0 && this.expandedDeptIds.size === 0) {
      this.expandedDeptIds.add(nextTree.departments[0].departmentId);
    }
    this.rebuildDiff();
  }

  public getTree(): OrgTreeModel {
    return this.tree;
  }

  public getDepartmentLoadedCount(departmentId: string): number {
    const dept: OrgDepartment | null = this.findDepartmentById(this.tree.departments, departmentId);
    return dept !== null ? dept.members.length : 0;
  }

  public setDepartmentLoading(departmentId: string, loading: boolean): void {
    if (loading) {
      this.loadingDeptIds.add(departmentId);
    } else {
      this.loadingDeptIds.delete(departmentId);
    }
    this.rebuildDiff();
  }

  public setDepartmentRestricted(departmentId: string): void {
    this.loadingDeptIds.delete(departmentId);
    this.restrictedDeptIds.add(departmentId);
    this.hasMoreDeptIds.delete(departmentId);
    this.expandedDeptIds.add(departmentId);
    this.rebuildDiff();
  }

  public mergeDepartmentMembers(
    departmentId: string,
    members: Array<OrgMember>,
    append: boolean,
    hasMore: boolean
  ): void {
    this.loadingDeptIds.delete(departmentId);
    this.restrictedDeptIds.delete(departmentId);
    const dept: OrgDepartment | null = this.findDepartmentById(this.tree.departments, departmentId);
    if (dept !== null) {
      if (!append) {
        dept.members = members.slice();
      } else {
        const seen: Set<string> = new Set<string>();
        for (let i: number = 0; i < dept.members.length; i++) {
          seen.add(dept.members[i].userId);
        }
        for (let i: number = 0; i < members.length; i++) {
          if (!seen.has(members[i].userId)) {
            dept.members.push(members[i]);
            seen.add(members[i].userId);
          }
        }
      }
      if (hasMore) {
        this.hasMoreDeptIds.add(departmentId);
      } else {
        this.hasMoreDeptIds.delete(departmentId);
      }
      this.expandedDeptIds.add(departmentId);
    }
    this.rebuildDiff();
  }

  public isExpanded(departmentId: string): boolean {
    return this.expandedDeptIds.has(departmentId);
  }

  public getRestrictedDepartmentIds(): Array<string> {
    const out: Array<string> = [];
    this.restrictedDeptIds.forEach((id: string) => {
      out.push(id);
    });
    return out;
  }

  public setSearchFilter(query: string): void {
    const trimmed: string = query.trim().toLowerCase();
    if (trimmed === this.searchQuery) {
      return;
    }
    this.searchQuery = trimmed;
    this.rebuildDiff();
  }

  public toggleDepartment(departmentId: string): void {
    if (this.searchQuery.length > 0) {
      return;
    }
    const targetRow: number = this.findDepartmentRowIndex(departmentId);
    if (targetRow < 0) {
      return;
    }
    const dept: OrgDepartment | null = this.findDepartmentById(this.tree.departments, departmentId);
    if (dept === null) {
      return;
    }

    const currentNode: VisibleOrgNode = this.dataSource.getData(targetRow);
    const wasExpanded: boolean = this.expandedDeptIds.has(departmentId);

    if (wasExpanded) {
      this.expandedDeptIds.delete(departmentId);
      const updatedHeader: VisibleOrgNode = this.buildDepartmentNode(dept, currentNode.depth, false);
      this.dataSource.setItemAt(targetRow, updatedHeader, updatedHeader.nodeKey);

      const snapshot: Array<VisibleOrgNode> = this.dataSource.getAllSnapshot();
      let removeCount: number = 0;
      for (let i: number = targetRow + 1; i < snapshot.length; i++) {
        if (snapshot[i].depth <= currentNode.depth) {
          break;
        }
        removeCount += 1;
      }
      if (removeCount > 0) {
        this.dataSource.removeRange(targetRow + 1, removeCount);
      }
      return;
    }

    this.expandedDeptIds.add(departmentId);
    const updatedHeader: VisibleOrgNode = this.buildDepartmentNode(dept, currentNode.depth, true);
    this.dataSource.setItemAt(targetRow, updatedHeader, updatedHeader.nodeKey);

    const descendants: Array<VisibleOrgNode> = [];
    this.appendDepartmentChildren(dept, currentNode.depth + 1, descendants);
    if (descendants.length > 0) {
      this.dataSource.insertRange(targetRow + 1, descendants, orgNodeKey);
    }
  }

  public expandAll(): void {
    this.collectAllDepartmentIds(this.tree.departments, this.expandedDeptIds);
    this.rebuildDiff();
  }

  public collapseAll(): void {
    this.expandedDeptIds.clear();
    this.rebuildDiff();
  }

  private rebuildDiff(): void {
    const projected: Array<VisibleOrgNode> = [];
    if (this.searchQuery.length > 0) {
      this.collectFilteredMembers(this.tree.departments, projected);
    } else {
      for (let i: number = 0; i < this.tree.departments.length; i++) {
        this.appendDepartmentSubtree(this.tree.departments[i], 0, projected);
      }
    }
    this.dataSource.updateItems(projected, orgNodeKey, orgNodeSameContent);
  }

  private appendDepartmentSubtree(
    dept: OrgDepartment,
    depth: number,
    out: Array<VisibleOrgNode>
  ): void {
    const expanded: boolean = this.expandedDeptIds.has(dept.departmentId);
    out.push(this.buildDepartmentNode(dept, depth, expanded));
    if (expanded) {
      this.appendDepartmentChildren(dept, depth + 1, out);
    }
  }

  private appendDepartmentChildren(
    dept: OrgDepartment,
    childDepth: number,
    out: Array<VisibleOrgNode>
  ): void {
    for (let i: number = 0; i < dept.childDepartments.length; i++) {
      this.appendDepartmentSubtree(dept.childDepartments[i], childDepth, out);
    }
    if (this.restrictedDeptIds.has(dept.departmentId)) {
      out.push({
        nodeKey: `restricted:${dept.departmentId}`,
        kind: VisibleOrgNodeKind.RESTRICTED,
        depth: childDepth,
        expanded: false,
        hasChildren: false,
        departmentId: dept.departmentId,
        departmentName: dept.name,
        memberCount: 0,
        member: null
      });
      return;
    }
    for (let i: number = 0; i < dept.members.length; i++) {
      out.push(this.buildMemberNode(dept.members[i], dept.departmentId, childDepth));
    }
    if (this.loadingDeptIds.has(dept.departmentId)) {
      out.push({
        nodeKey: `loading:${dept.departmentId}`,
        kind: VisibleOrgNodeKind.LOADING,
        depth: childDepth,
        expanded: false,
        hasChildren: false,
        departmentId: dept.departmentId,
        departmentName: dept.name,
        memberCount: 0,
        member: null
      });
    } else if (this.hasMoreDeptIds.has(dept.departmentId)) {
      out.push({
        nodeKey: `loadmore:${dept.departmentId}`,
        kind: VisibleOrgNodeKind.LOAD_MORE,
        depth: childDepth,
        expanded: false,
        hasChildren: false,
        departmentId: dept.departmentId,
        departmentName: dept.name,
        memberCount: dept.members.length,
        member: null
      });
    }
  }

  private collectFilteredMembers(
    departments: Array<OrgDepartment>,
    out: Array<VisibleOrgNode>
  ): void {
    const seenKeys: Set<string> = new Set<string>();
    for (let i: number = 0; i < departments.length; i++) {
      const dept: OrgDepartment = departments[i];
      for (let j: number = 0; j < dept.members.length; j++) {
        const m: OrgMember = dept.members[j];
        const haystack: string = `${m.nickname} ${m.account ?? ''} ${m.email} ${m.departmentName} ${m.position}`.toLowerCase();
        if (haystack.includes(this.searchQuery)) {
          const node: VisibleOrgNode = this.buildMemberNode(m, dept.departmentId, 0);
          if (!seenKeys.has(node.nodeKey)) {
            seenKeys.add(node.nodeKey);
            out.push(node);
          }
        }
      }
      if (dept.childDepartments.length > 0) {
        this.collectFilteredMembers(dept.childDepartments, out);
      }
    }
  }

  private buildDepartmentNode(
    dept: OrgDepartment,
    depth: number,
    expanded: boolean
  ): VisibleOrgNode {
    return {
      nodeKey: `dept:${dept.departmentId}`,
      kind: VisibleOrgNodeKind.DEPARTMENT,
      depth: depth,
      expanded: expanded,
      hasChildren: dept.childDepartments.length > 0 || dept.members.length > 0 || dept.memberCount > 0,
      departmentId: dept.departmentId,
      departmentName: dept.name,
      memberCount: dept.memberCount,
      member: null
    };
  }

  private buildMemberNode(
    member: OrgMember,
    departmentId: string,
    depth: number
  ): VisibleOrgNode {
    return {
      nodeKey: `member:${departmentId}:${member.userId}`,
      kind: VisibleOrgNodeKind.MEMBER,
      depth: depth,
      expanded: false,
      hasChildren: false,
      departmentId: departmentId,
      departmentName: member.departmentName,
      memberCount: 0,
      member: member
    };
  }

  private findDepartmentRowIndex(departmentId: string): number {
    const count: number = this.dataSource.totalCount();
    const targetKey: string = `dept:${departmentId}`;
    for (let i: number = 0; i < count; i++) {
      if (this.dataSource.getData(i).nodeKey === targetKey) {
        return i;
      }
    }
    return -1;
  }

  private findDepartmentById(
    departments: Array<OrgDepartment>,
    departmentId: string
  ): OrgDepartment | null {
    for (let i: number = 0; i < departments.length; i++) {
      const dept: OrgDepartment = departments[i];
      if (dept.departmentId === departmentId) {
        return dept;
      }
      const nested: OrgDepartment | null = this.findDepartmentById(
        dept.childDepartments,
        departmentId
      );
      if (nested !== null) {
        return nested;
      }
    }
    return null;
  }

  private collectAllDepartmentIds(
    departments: Array<OrgDepartment>,
    target: Set<string>
  ): void {
    for (let i: number = 0; i < departments.length; i++) {
      const dept: OrgDepartment = departments[i];
      target.add(dept.departmentId);
      if (dept.childDepartments.length > 0) {
        this.collectAllDepartmentIds(dept.childDepartments, target);
      }
    }
  }
}
