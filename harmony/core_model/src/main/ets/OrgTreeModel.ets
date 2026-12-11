// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

export interface OrgDepartment {
  departmentId: string;
  parentDepartmentId: string;
  name: string;
  order: number;
  memberCount: number;
  childDepartments: Array<OrgDepartment>;
  members: Array<OrgMember>;
}

export interface OrgMember {
  userId: string;
  account?: string;
  nickname: string;
  faceUrl: string;
  departmentId: string;
  departmentName: string;
  position: string;
  email: string;
  phoneNumber: string;
  order: number;
}

export interface OrgTreeModel {
  rootDepartmentId: string;
  organizationName: string;
  departments: Array<OrgDepartment>;
  totalMembers: number;
  syncedAtMs: number;
}

export enum VisibleOrgNodeKind {
  DEPARTMENT = 'department',
  MEMBER = 'member',
  LOADING = 'loading',
  LOAD_MORE = 'load_more',
  RESTRICTED = 'restricted'
}

export interface VisibleOrgNode {
  nodeKey: string;
  kind: VisibleOrgNodeKind;
  depth: number;
  expanded: boolean;
  hasChildren: boolean;
  departmentId: string;
  departmentName: string;
  memberCount: number;
  member: OrgMember | null;
}

export function createEmptyOrgTree(): OrgTreeModel {
  return {
    rootDepartmentId: '',
    organizationName: '',
    departments: [],
    totalMembers: 0,
    syncedAtMs: 0
  };
}
