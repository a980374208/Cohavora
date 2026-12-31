// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  CohavoraLazyDataSource,
  ContactDirectorySnapshot,
  ContactPresenceEntry,
  ContactPresenceSnapshot,
  ContactUser,
  FriendRequestItem,
  GroupInfo,
  OrgDepartment,
  OrgMember,
  OrgTreeLazyModel,
  OrgTreeModel,
  createEmptyOrgTree
} from 'core_model';
import { CohavoraLogger } from 'core_kernel';
import { AccountScope, ContactSnapshotCache, ScopedContactsCacheEntry } from 'core_storage';
import {
  DeptMembersPageResult,
  JsonFieldReader,
  OpenMeetingEndpoints,
  OpenMeetingHttpClient,
  OpenMeetingJsonParsers,
  UserEventStreamClient,
  UserStreamEvent
} from 'core_network';

const LOG_TAG: string = 'ContactsDirectoryCoord';

export interface ContactsDirectoryPatch {
  directory?: ContactDirectorySnapshot;
  presence?: ContactPresenceSnapshot;
  contactSearchQuery?: string;
  contactsBusy?: boolean;
}

export interface ContactsDirectoryHost {
  getSessionUserId(): string;
  getSessionNickname(): string;
  onContactNamesChanged(): void;
  getSessionToken(): string;
  getAuthRevision(): number;
  getDirectory(): ContactDirectorySnapshot;
  getPresence(): ContactPresenceSnapshot;
  getContactSearchQuery(): string;
  getActiveAccountScope(): AccountScope | null;
  getCachedContactsScope(serverBaseUrl: string, userId: string): AccountScope;
  patchContactsState(patch: ContactsDirectoryPatch): void;
}

export class ContactsDirectoryCoordinator {
  public readonly contactsDataSource: CohavoraLazyDataSource<ContactUser> =
    new CohavoraLazyDataSource<ContactUser>();
  public readonly friendRequestsDataSource: CohavoraLazyDataSource<FriendRequestItem> =
    new CohavoraLazyDataSource<FriendRequestItem>();
  public readonly starredDataSource: CohavoraLazyDataSource<ContactUser> =
    new CohavoraLazyDataSource<ContactUser>();
  public readonly orgTreeModel: OrgTreeLazyModel = new OrgTreeLazyModel();

  private readonly httpClient: OpenMeetingHttpClient;
  private readonly eventStream: UserEventStreamClient;
  private readonly contactsCache: ContactSnapshotCache;
  private readonly host: ContactsDirectoryHost;

  private readonly directorySearchNames: Map<string, string> = new Map<string, string>();
  private latestOrgTree: OrgTreeModel = createEmptyOrgTree();
  private starredIds: Set<string> = new Set<string>();
  private contactSearchTimerId: number = -1;
  private inFlightContactsRefresh: Promise<void> | null = null;
  private inFlightContactsRev: number = -1;

  constructor(
    httpClient: OpenMeetingHttpClient,
    eventStream: UserEventStreamClient,
    contactsCache: ContactSnapshotCache,
    host: ContactsDirectoryHost
  ) {
    this.httpClient = httpClient;
    this.eventStream = eventStream;
    this.contactsCache = contactsCache;
    this.host = host;
  }

  public clearTimers(): void {
    if (this.contactSearchTimerId >= 0) {
      clearTimeout(this.contactSearchTimerId);
      this.contactSearchTimerId = -1;
    }
  }

  public resetForLogout(): void {
    this.clearTimers();
    this.inFlightContactsRefresh = null;
    this.inFlightContactsRev = -1;
    this.contactsDataSource.updateItems([], (c: ContactUser) => c.userId, (a, b) => a.userId === b.userId);
    this.friendRequestsDataSource.updateItems(
      [],
      (r: FriendRequestItem) => r.requestId,
      (a, b) => a.requestId === b.requestId
    );
    this.starredDataSource.updateItems([], (c: ContactUser) => c.userId, (a, b) => a.userId === b.userId);
    this.directorySearchNames.clear();
    this.latestOrgTree = createEmptyOrgTree();
    this.orgTreeModel.setTree(this.latestOrgTree, false);
  }

  public async loadCachedContacts(serverBaseUrl: string, userId: string): Promise<ScopedContactsCacheEntry | null> {
    try {
      const scope: AccountScope = this.host.getCachedContactsScope(serverBaseUrl, userId);
      return await this.contactsCache.loadSnapshot(scope);
    } catch (err) {
      CohavoraLogger.warn(LOG_TAG, 'loadCachedContacts', err as Object);
      return null;
    }
  }

  public applyContactsAndTree(dir: ContactDirectorySnapshot, tree: OrgTreeModel): void {
    this.latestOrgTree = tree;
    const syncedStarred: Set<string> = new Set<string>();
    let hasExplicitFavoriteFlag: boolean = false;
    for (let i: number = 0; i < dir.friends.length; i++) {
      const f: ContactUser = dir.friends[i];
      if (f.isFavorite !== undefined) {
        hasExplicitFavoriteFlag = true;
      }
      if (f.isFavorite === true) {
        syncedStarred.add(f.userId);
      }
    }
    if (hasExplicitFavoriteFlag) {
      this.starredIds = syncedStarred;
    }
    this.host.patchContactsState({ directory: dir });
    this.applyFilteredContacts(this.host.getContactSearchQuery(), true);
    this.friendRequestsDataSource.updateItems(
      dir.friendRequests,
      (r: FriendRequestItem) => r.requestId,
      (a: FriendRequestItem, b: FriendRequestItem) =>
        a.requestId === b.requestId && a.handleResult === b.handleResult
    );
    this.orgTreeModel.setTree(tree, true);
    this.host.onContactNamesChanged();
  }

  public handleContactSearch(query: string): void {
    this.host.patchContactsState({ contactSearchQuery: query });
    if (this.contactSearchTimerId >= 0) {
      clearTimeout(this.contactSearchTimerId);
    }
    const rev: number = this.host.getAuthRevision();
    this.contactSearchTimerId = setTimeout(() => {
      this.contactSearchTimerId = -1;
      if (rev !== this.host.getAuthRevision()) {
        return;
      }
      this.orgTreeModel.setSearchFilter(query);
      this.applyFilteredContacts(query, false);
    }, 120);
  }

  public applyFilteredContacts(query: string, updateStarred: boolean = true): void {
    const q: string = query.trim().toLowerCase();
    const filtered: Array<ContactUser> = [];
    const starred: Array<ContactUser> = [];
    const friends: Array<ContactUser> = this.host.getDirectory().friends;
    for (let i: number = 0; i < friends.length; i++) {
      const f = friends[i];
      if (updateStarred && this.starredIds.has(f.userId)) {
        starred.push(f);
      }
      if (
        q.length === 0 ||
        f.nickname.toLowerCase().includes(q) ||
        f.remark.toLowerCase().includes(q) ||
        (f.account ?? '').toLowerCase().includes(q) ||
        f.email.toLowerCase().includes(q) ||
        f.departmentName.toLowerCase().includes(q)
      ) {
        filtered.push(f);
      }
    }
    this.contactsDataSource.updateItems(
      filtered,
      (u: ContactUser) => u.userId,
      (a: ContactUser, b: ContactUser) =>
        a.userId === b.userId && a.remark === b.remark && a.nickname === b.nickname
    );
    if (updateStarred) {
      this.starredDataSource.updateItems(
        starred,
        (u: ContactUser) => u.userId,
        (a: ContactUser, b: ContactUser) => a.userId === b.userId && a.remark === b.remark
      );
    }
  }

  public async refreshContactsAndOrg(rev: number): Promise<void> {
    if (this.host.getSessionToken().length === 0) {
      return;
    }
    if (this.inFlightContactsRefresh !== null && this.inFlightContactsRev === rev) {
      return this.inFlightContactsRefresh;
    }
    const runPromise: Promise<void> = (async () => {
      this.host.patchContactsState({ contactsBusy: true });
      try {
        const emptyReqBody: Record<string, Object> = {};
        const snapPromise = this.httpClient.postJson<ContactDirectorySnapshot>(
          OpenMeetingEndpoints.CONTACT_SYNC_SNAPSHOT,
          emptyReqBody,
          OpenMeetingJsonParsers.parseContactSnapshot
        );
        const treePromise = this.httpClient.postJson<OrgTreeModel>(
          OpenMeetingEndpoints.DIRECTORY_GET_ORG_TREE,
          emptyReqBody,
          OpenMeetingJsonParsers.parseOrgTree
        );
        const reqPromise = this.httpClient.postJson<Array<FriendRequestItem>>(
          OpenMeetingEndpoints.CONTACT_LIST_REQUESTS,
          emptyReqBody,
          OpenMeetingJsonParsers.parseFriendRequestList
        );
        const snapRes = await snapPromise;
        const treeRes = await treePromise;
        const reqRes = await reqPromise;
        if (rev !== this.host.getAuthRevision()) {
          return;
        }
        const nextDir: ContactDirectorySnapshot =
          snapRes.ok && snapRes.data !== null ? snapRes.data : this.host.getDirectory();
        if (reqRes.ok && reqRes.data !== null) {
          nextDir.friendRequests = reqRes.data;
        }
        const nextTree: OrgTreeModel =
          treeRes.ok && treeRes.data !== null ? treeRes.data : this.orgTreeModel.getTree();
        this.applyContactsAndTree(nextDir, nextTree);

        const watchIds: Array<string> = [];
        for (let i: number = 0; i < nextDir.friends.length; i++) {
          watchIds.push(nextDir.friends[i].userId);
        }
        this.watchVisibleContacts(watchIds.slice(0, 40), watchIds);

        try {
          const scope: AccountScope | null = this.host.getActiveAccountScope();
          if (scope !== null) {
            await this.contactsCache.saveSnapshot(scope, nextDir, nextTree);
          }
        } catch (cacheErr) {
          CohavoraLogger.warn(LOG_TAG, 'refreshContactsAndOrg.saveSnapshot', cacheErr as Object);
        }
      } finally {
        if (rev === this.host.getAuthRevision()) {
          this.host.patchContactsState({ contactsBusy: false });
        }
      }
    })();
    this.inFlightContactsRefresh = runPromise;
    this.inFlightContactsRev = rev;
    try {
      await runPromise;
    } finally {
      if (this.inFlightContactsRefresh === runPromise) {
        this.inFlightContactsRefresh = null;
        this.inFlightContactsRev = -1;
      }
    }
  }

  public toggleOrgFolder(deptId: string): void {
    this.orgTreeModel.toggleDepartment(deptId);
    if (this.orgTreeModel.isExpanded(deptId) && this.orgTreeModel.getDepartmentLoadedCount(deptId) === 0) {
      this.loadDeptMembersPage(deptId, false).catch((err: Object) => {
        CohavoraLogger.warn(LOG_TAG, 'toggleOrgFolder.loadDept', err);
      });
    }
  }

  public watchVisibleContacts(viewportIds: Array<string>, fixedIds: Array<string> = []): void {
    const mergedFixed: Array<string> = fixedIds.length > 0 ? fixedIds : viewportIds;
    this.eventStream.sendPresenceWatch(mergedFixed, viewportIds);
  }

  public handlePresenceBatch(evt: UserStreamEvent): void {
    if (evt.presenceItems.length === 0) {
      return;
    }
    const nextMap: Map<string, ContactPresenceEntry> = new Map<string, ContactPresenceEntry>();
    this.host.getPresence().entries.forEach((v: ContactPresenceEntry, k: string) => {
      nextMap.set(k, v);
    });
    for (let i: number = 0; i < evt.presenceItems.length; i++) {
      const entry = evt.presenceItems[i];
      nextMap.set(entry.userId, entry);
    }
    this.host.patchContactsState({
      presence: new ContactPresenceSnapshot(nextMap, Date.now())
    });
  }

  public async sendFriendRequest(targetAccountOrId: string, remark: string): Promise<boolean> {
    const revision = this.host.getAuthRevision();
    const sender = this.host.getSessionUserId();
    let resolvedUserId: string = targetAccountOrId.trim();
    if (!resolvedUserId || !sender) throw new Error('Missing contact request participant');
    if (resolvedUserId.length > 0) {
      const lookupBody: Record<string, Object> = {};
      lookupBody['keyword'] = resolvedUserId;
      lookupBody['scope'] = 'exact';
      lookupBody['offset'] = 0;
      lookupBody['limit'] = 1;
      const lookupRes = await this.httpClient.postJson<Array<ContactUser>>(
        OpenMeetingEndpoints.DIRECTORY_SEARCH,
        lookupBody,
        OpenMeetingJsonParsers.parseDirectoryUsers
      );
      if (
        lookupRes.ok &&
        lookupRes.data !== null &&
        lookupRes.data.length === 1 &&
        lookupRes.data[0].userId.trim().length > 0
      ) {
        resolvedUserId = lookupRes.data[0].userId.trim();
      }
    }
    if (revision !== this.host.getAuthRevision()) throw new Error('Contact request superseded');
    const body: Record<string, Object> = {};
    body['toUserID'] = resolvedUserId;
    if (remark.trim().length > 0) {
      body['greeting'] = remark.trim();
    }
    const result = await this.httpClient.postJson<Record<string, Object>>(
      OpenMeetingEndpoints.CONTACT_SEND_REQUEST,
      body,
      (data: Record<string, Object>): Record<string, Object> => data
    );
    const request = result.data !== null ? JsonFieldReader.obj(result.data, 'request') : null;
    if (revision !== this.host.getAuthRevision() || !result.ok || request === null ||
      typeof request['requestID'] !== 'string' || JsonFieldReader.str(request, 'requestID').trim().length === 0 ||
      request['fromUserID'] !== sender || request['toUserID'] !== resolvedUserId || request['status'] !== 0 ||
      typeof request['greeting'] !== 'string') {
      throw new Error('Contact request not acknowledged');
    }
    this.refreshContactsAndOrg(revision).catch((err: Object) => {
      CohavoraLogger.warn(LOG_TAG, 'sendFriendRequest.refresh', err);
    });
    // The server returns an existing pending request unchanged. New greetings are capped at 120 code points.
    return request['greeting'] === Array.from(remark.trim()).slice(0, 120).join('');
  }

  public async respondFriendRequest(requestId: string, accept: boolean): Promise<void> {
    const body: Record<string, Object> = {};
    body['requestID'] = requestId;
    body['accept'] = accept;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_HANDLE_REQUEST,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.host.getAuthRevision());
  }

  public async toggleStarredContact(userId: string, starred: boolean): Promise<void> {
    if (starred) {
      this.starredIds.add(userId);
    } else {
      this.starredIds.delete(userId);
    }
    this.applyFilteredContacts(this.host.getContactSearchQuery());
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['isFavorite'] = starred;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.host.getAuthRevision());
  }

  public async updateContactRemark(userId: string, remark: string): Promise<void> {
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['remark'] = remark;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.host.getAuthRevision());
  }

  public async removeContactRelation(userId: string): Promise<void> {
    if (userId.trim().length === 0) {
      return;
    }
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId.trim();
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_REMOVE_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.host.getAuthRevision());
  }

  public async manageContactGroup(
    action: string,
    groupId: string,
    name: string,
    sortOrder: number = 0
  ): Promise<void> {
    const body: Record<string, Object> = {};
    body['action'] = action;
    body['sortOrder'] = sortOrder;
    if (groupId.trim().length > 0) {
      body['groupID'] = groupId.trim();
    }
    if (name.trim().length > 0) {
      body['name'] = name.trim();
    }
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_MANAGE_GROUP,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.host.getAuthRevision());
  }

  public async updateContactBlocked(userId: string, blocked: boolean): Promise<void> {
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['isBlocked'] = blocked;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.host.getAuthRevision());
  }

  public async updateContactGroups(userId: string, groupIds: Array<string>): Promise<void> {
    const body: Record<string, Object> = {};
    body['targetUserID'] = userId;
    body['groupIDs'] = groupIds;
    body['hasGroupIDs'] = true;
    await this.httpClient.postJson<boolean>(
      OpenMeetingEndpoints.CONTACT_UPSERT_RELATION,
      body,
      (_r: Record<string, Object>) => true
    );
    await this.refreshContactsAndOrg(this.host.getAuthRevision());
  }

  public async loadDeptMembersPage(deptId: string, loadMore: boolean): Promise<void> {
    if (this.host.getSessionToken().length === 0 || deptId.length === 0) {
      return;
    }
    const revision: number = this.host.getAuthRevision();
    const offset: number = loadMore ? this.orgTreeModel.getDepartmentLoadedCount(deptId) : 0;
    const limit: number = 50;
    this.orgTreeModel.setDepartmentLoading(deptId, true);
    const body: Record<string, Object> = {};
    body['deptID'] = deptId;
    body['offset'] = offset;
    body['limit'] = limit;
    const res = await this.httpClient.postJson<DeptMembersPageResult>(
      OpenMeetingEndpoints.DIRECTORY_GET_DEPT_MEMBERS,
      body,
      (rec: Record<string, Object>) => OpenMeetingJsonParsers.parseDeptMembersPage(rec, deptId, '')
    );
    if (revision !== this.host.getAuthRevision()) return;
    if (!res.ok || res.data === null) {
      this.orgTreeModel.setDepartmentLoading(deptId, false);
      return;
    }
    if (res.data.restricted) {
      this.orgTreeModel.setDepartmentRestricted(deptId);
      return;
    }
    const orgMembers: Array<OrgMember> = [];
    for (let i: number = 0; i < res.data.members.length; i++) {
      const c: ContactUser = res.data.members[i];
      orgMembers.push({
        userId: c.userId,
        account: c.account,
        nickname: c.nickname,
        faceUrl: c.faceUrl,
        departmentId: deptId,
        departmentName: c.departmentName,
        position: c.position,
        email: c.email,
        phoneNumber: c.phoneNumber,
        order: offset + i
      });
    }
    const hasMore: boolean =
      (res.data.total > 0 && offset + res.data.receivedCount < res.data.total) ||
      (res.data.total < 0 && res.data.receivedCount >= limit);
    this.orgTreeModel.mergeDepartmentMembers(deptId, orgMembers, loadMore, hasMore);
    this.host.onContactNamesChanged();
  }

  public async searchRemoteDirectory(query: string): Promise<Array<ContactUser>> {
    if (this.host.getSessionToken().length === 0 || query.trim().length < 2) {
      return [];
    }
    const revision: number = this.host.getAuthRevision();
    const body: Record<string, Object> = {};
    body['keyword'] = query.trim();
    body['offset'] = 0;
    body['limit'] = 30;
    const res = await this.httpClient.postJson<Array<ContactUser>>(
      OpenMeetingEndpoints.DIRECTORY_SEARCH,
      body,
      OpenMeetingJsonParsers.parseDirectoryUsers
    );
    if (revision !== this.host.getAuthRevision() || !res.ok || res.data === null) return [];
    let changed: boolean = false;
    for (const user of res.data) {
      const nickname: string = user.nickname.trim();
      if (user.userId.length === 0 || nickname.length === 0 || nickname === user.userId ||
        this.directorySearchNames.get(user.userId) === nickname) continue;
      if (this.directorySearchNames.has(user.userId) || this.directorySearchNames.size < 512) {
        this.directorySearchNames.set(user.userId, nickname);
        changed = true;
      }
    }
    if (changed) this.host.onContactNamesChanged();
    return res.data;
  }

  public resolveDirectoryDisplayName(userId: string): string {
    if (userId.length === 0) {
      return '';
    }
    const friends: Array<ContactUser> = this.host.getDirectory().friends;
    for (let i: number = 0; i < friends.length; i++) {
      if (friends[i].userId === userId) {
        if (friends[i].remark.trim().length > 0) return friends[i].remark.trim();
        if (friends[i].nickname.trim().length > 0) return friends[i].nickname.trim();
      }
    }
    if (userId === this.host.getSessionUserId()) {
      const nickname: string = this.host.getSessionNickname().trim();
      if (nickname.length > 0) return nickname;
    }
    const orgName: string = this.findMemberNameInDepts(this.orgTreeModel.getTree().departments, userId);
    return orgName.length > 0 ? orgName : (this.directorySearchNames.get(userId) ?? '');
  }

  private findMemberNameInDepts(depts: Array<OrgDepartment>, userId: string): string {
    for (let i: number = 0; i < depts.length; i++) {
      const members: Array<OrgMember> = depts[i].members;
      for (let j: number = 0; j < members.length; j++) {
        if (members[j].userId === userId && members[j].nickname.trim().length > 0) {
          return members[j].nickname.trim();
        }
      }
      const nested: string = this.findMemberNameInDepts(depts[i].childDepartments, userId);
      if (nested.length > 0) {
        return nested;
      }
    }
    return '';
  }

  private findOrgMembersRecursive(depts: Array<OrgDepartment>, deptId: string): Array<OrgMember> {
    for (let i: number = 0; i < depts.length; i++) {
      if (depts[i].departmentId === deptId) {
        return depts[i].members;
      }
      const sub: Array<OrgMember> = this.findOrgMembersRecursive(depts[i].childDepartments, deptId);
      if (sub.length > 0) {
        return sub;
      }
    }
    return [];
  }

  public getRestrictedDeptIds(): Array<string> {
    return this.orgTreeModel.getRestrictedDepartmentIds();
  }

  public getContacts(): Array<ContactUser> {
    return this.host.getDirectory().friends;
  }

  public isStarredContact(userId: string): boolean {
    return this.starredIds.has(userId);
  }

  public getGroups(): Array<GroupInfo> {
    return this.host.getDirectory().groups;
  }

  public getDepartments(): Array<OrgDepartment> {
    return this.latestOrgTree.departments;
  }

  public getDeptMembers(deptId: string): Array<OrgMember> {
    return this.findOrgMembersRecursive(this.latestOrgTree.departments, deptId);
  }

  public getContactRequests(): Array<FriendRequestItem> {
    return this.host.getDirectory().friendRequests;
  }
}
