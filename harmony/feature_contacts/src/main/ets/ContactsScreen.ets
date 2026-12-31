// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppearanceMode,
  AppStrings,
  CallType,
  CohavoraLazyDataSource,
  ContactDirectorySnapshot,
  ContactGroupedLazyModel,
  ContactPresenceSnapshot,
  ContactUser,
  FriendRequestItem,
  FriendRequestStatus,
  GroupInfo,
  GroupedContactRow,
  GroupedContactRowKind,
  OrgMember,
  OrgTreeLazyModel,
  UserPresenceStatus,
  VisibleOrgNode,
  VisibleOrgNodeKind,
  buildRepeatVirtualScrollOptions,
  contactDisplayName,
  groupedContactRowKey,
  orgNodeKey
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  EffectBackground, EffectInput, EffectScene, EffectState,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraCard,
  CohavoraOutlineButton,
  CohavoraPalette,
  CohavoraPrimaryButton,
  StatusBadgePill,
  StatusBadgeTone,
  cardAltGlass,
  cardGlass,
  controlPillGlass,
  effectiveGlassBorder,
  inputGlass,
  isSimpleEffectMode,
  paletteForMode,
  topBarGradientColors
} from 'core_designsystem';
import {
  ContactGroupDelegate,
  ContactItemDelegate,
  FriendRequestDelegate,
  StarredContactDelegate
} from './ContactItemDelegate';
import { ContactsStrings } from './ContactsStrings';
import {
  ContactsActiveSheet,
  ContactsCallbacks,
  ContactsCountSyncListener,
  ContactsTab,
  contactUserKey,
  contactUserSameContent,
  createDefaultContactsCallbacks,
  createEmptyContactDirectory,
  friendRequestKey,
  friendRequestSameContent,
  groupInfoKey,
  groupInfoSameContent,
  orgMemberToContactUser,
  resolvePresenceStatus
} from './ContactsTypes';
import { OrgTreeNodeDelegate } from './OrgTreeNodeDelegate';

@Component
struct ContactsTabPill {
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;

  @Prop active: boolean = false;
  @Prop label: string = '';
  onTap: () => void = () => {};

  build() {
    Column() {
      Text(this.label)
        .fontSize(12.5)
        .fontWeight(this.active ? FontWeight.Bold : FontWeight.Medium)
        .fontColor(this.active ? paletteForMode(this.themeMode).accent : paletteForMode(this.themeMode).textSub)
    }
    .width('100%')
    .height(34)
    .justifyContent(FlexAlign.Center)
    .borderRadius(10)
    .backgroundColor(
      this.active ? cardGlass(paletteForMode(this.themeMode), this.effectMode) : 'transparent'
    )
    .onClick(() => {
      this.onTap();
    })
  }
}

@ComponentV2
struct FriendRequestsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param requests: Array<FriendRequestItem> = [];
  @Event onRespond: (requestId: string, accept: boolean) => void = (_id: string, _accept: boolean) => {};

  build() {
    List({ space: 4 }) {
      Repeat<FriendRequestItem>(this.requests)
        .each((ri: RepeatItem<FriendRequestItem>) => {
          ListItem() {
            FriendRequestDelegate({
              themeMode: this.themeMode,
              appLangCode: this.appLangCode,
              request: ri.item,
              onRespond: (requestId: string, accept: boolean) => {
                this.onRespond(requestId, accept);
              }
            })
          }
        })
        .key((req: FriendRequestItem) => `${friendRequestKey(req)}_${req.handleResult}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.requests.length, true))
    }
    .width('100%')
    .constraintSize({ maxHeight: 240 })
    .cachedCount(3)
  }
}

@ComponentV2
struct StarredContactsRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param starred: Array<ContactUser> = [];
  @Param presence: ContactPresenceSnapshot = new ContactPresenceSnapshot();
  @Event onSelect: (user: ContactUser) => void = (_u: ContactUser) => {};

  build() {
    List({ space: 12 }) {
      Repeat<ContactUser>(this.starred)
        .each((ri: RepeatItem<ContactUser>) => {
          ListItem() {
            StarredContactDelegate({
              themeMode: this.themeMode,
              contact: ri.item,
              presenceStatus: resolvePresenceStatus(this.presence, ri.item.userId),
              onSelect: (user: ContactUser) => {
                this.onSelect(user);
              }
            })
          }
        })
        .key((user: ContactUser) => `${contactUserKey(user)}_${resolvePresenceStatus(this.presence, user.userId)}`)
        .virtualScroll(buildRepeatVirtualScrollOptions(this.starred.length, true))
    }
    .listDirection(Axis.Horizontal)
    .height(80)
    .width('100%')
    .scrollBar(BarState.Off)
    .cachedCount(3)
  }
}

@ComponentV2
struct OrgTreeRepeatListV2 {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param effectMode: string = 'nebula';
  @Param panelOpacityDelta: number = 0;
  @Param appLangCode: string = AppStrings.currentLanguageCode();
  @Param nodes: Array<VisibleOrgNode> = [];
  @Param presence: ContactPresenceSnapshot = new ContactPresenceSnapshot();
  @Param selectedUserId: string = '';
  @Event onToggleFolder: (deptId: string) => void = (_deptId: string) => {};
  @Event onLoadMore: (deptId: string) => void = (_deptId: string) => {};
  @Event onSelectMember: (member: OrgMember) => void = (_member: OrgMember) => {};
  @Event onVisibleMemberIdsChanged: (ids: Array<string>) => void = (_ids: Array<string>) => {};

  private visibleFirstIndex: number = 0;
  private visibleLastIndex: number = 14;

  aboutToAppear(): void {
    this.emitVisibleMembers(this.visibleFirstIndex, this.visibleLastIndex);
  }

  @Monitor('nodes')
  onNodesPropChanged(): void {
    this.emitVisibleMembers(this.visibleFirstIndex, this.visibleLastIndex);
  }

  private emitVisibleMembers(first: number, last: number): void {
    if (this.nodes.length === 0) {
      this.onVisibleMemberIdsChanged([]);
      return;
    }
    const clampedStart: number = Math.max(0, first);
    const clampedEnd: number = Math.min(this.nodes.length - 1, Math.max(clampedStart, last));
    const seen: Set<string> = new Set<string>();
    const ids: Array<string> = [];
    for (let i: number = clampedStart; i <= clampedEnd; i++) {
      const node: VisibleOrgNode = this.nodes[i];
      if (node.kind === VisibleOrgNodeKind.MEMBER && node.member !== null) {
        const uid: string = node.member.userId;
        if (uid.length > 0 && !seen.has(uid)) {
          seen.add(uid);
          ids.push(uid);
        }
      }
    }
    this.onVisibleMemberIdsChanged(ids);
  }

  @Builder
  private renderOrgNodeItem(node: VisibleOrgNode) {
    OrgTreeNodeDelegate({
      themeMode: this.themeMode,
      effectMode: this.effectMode,
      panelOpacityDelta: this.panelOpacityDelta,
      appLangCode: this.appLangCode,
      node: node,
      presenceStatus: node.member !== null
        ? resolvePresenceStatus(this.presence, node.member.userId)
        : UserPresenceStatus.UNKNOWN,
      isSelected: node.member !== null && this.selectedUserId === node.member.userId,
      onToggleFolder: (deptId: string) => {
        this.onToggleFolder(deptId);
      },
      onLoadMore: (deptId: string) => {
        this.onLoadMore(deptId);
      },
      onSelectMember: (member: OrgMember) => {
        this.onSelectMember(member);
      }
    })
  }

  build() {
    List({ space: 10 }) {
      Repeat<VisibleOrgNode>(this.nodes)
        .each((ri: RepeatItem<VisibleOrgNode>) => {
          ListItem() {
            this.renderOrgNodeItem(ri.item)
          }
        })
        .key((node: VisibleOrgNode) =>
          `${orgNodeKey(node)}_${node.expanded}_${node.memberCount}_${node.member !== null ? resolvePresenceStatus(this.presence, node.member.userId) : ''}_${node.member !== null && this.selectedUserId === node.member.userId}`)
        .templateId((node: VisibleOrgNode) => node.kind)
        .template(VisibleOrgNodeKind.DEPARTMENT, (ri: RepeatItem<VisibleOrgNode>) => {
          ListItem() {
            this.renderOrgNodeItem(ri.item)
          }
        })
        .template(VisibleOrgNodeKind.MEMBER, (ri: RepeatItem<VisibleOrgNode>) => {
          ListItem() {
            this.renderOrgNodeItem(ri.item)
          }
        })
        .template(VisibleOrgNodeKind.LOAD_MORE, (ri: RepeatItem<VisibleOrgNode>) => {
          ListItem() {
            this.renderOrgNodeItem(ri.item)
          }
        })
        .template(VisibleOrgNodeKind.LOADING, (ri: RepeatItem<VisibleOrgNode>) => {
          ListItem() {
            this.renderOrgNodeItem(ri.item)
          }
        })
        .template(VisibleOrgNodeKind.RESTRICTED, (ri: RepeatItem<VisibleOrgNode>) => {
          ListItem() {
            this.renderOrgNodeItem(ri.item)
          }
        })
        .virtualScroll(buildRepeatVirtualScrollOptions(this.nodes.length, true))
    }
    .width('100%')
    .height('100%')
    .scrollBar(BarState.Off)
    .edgeEffect(EdgeEffect.Spring)
    .nestedScroll({
      scrollForward: NestedScrollMode.PARENT_FIRST,
      scrollBackward: NestedScrollMode.SELF_FIRST
    })
    .cachedCount(5)
    .onScrollIndex((first: number, last: number) => {
      this.visibleFirstIndex = first;
      this.visibleLastIndex = last;
      this.emitVisibleMembers(first, last);
    })
  }
}

@Component({ freezeWhenInactive: true })
export struct ContactsScreen {
  private effectInput: EffectInput = new EffectInput();
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) expandedWindow: boolean = false;

  @Prop isTabActive: boolean = true;
  @Prop @Watch('onDirectoryPropChanged') directory: ContactDirectorySnapshot = createEmptyContactDirectory();
  @Prop presence: ContactPresenceSnapshot = new ContactPresenceSnapshot();
  orgTreeModel: OrgTreeLazyModel = new OrgTreeLazyModel();
  contactsDataSource: CohavoraLazyDataSource<ContactUser> = new CohavoraLazyDataSource<ContactUser>();
  friendRequestsDataSource: CohavoraLazyDataSource<FriendRequestItem> =
    new CohavoraLazyDataSource<FriendRequestItem>();
  starredDataSource: CohavoraLazyDataSource<ContactUser> = new CohavoraLazyDataSource<ContactUser>();
  @Prop @Watch('onSearchQueryPropChanged') searchQuery: string = '';
  @Prop busy: boolean = false;
  @Prop bottomNavInsetVp: number = 0;
  callbacks: ContactsCallbacks = createDefaultContactsCallbacks();

  private groupsDataSource: CohavoraLazyDataSource<GroupInfo> = new CohavoraLazyDataSource<GroupInfo>();
  private groupedModel: ContactGroupedLazyModel = new ContactGroupedLazyModel();
  private remoteSearchDataSource: CohavoraLazyDataSource<ContactUser> =
    new CohavoraLazyDataSource<ContactUser>();
  private contactsListener: ContactsCountSyncListener | null = null;
  private requestsListener: ContactsCountSyncListener | null = null;
  private starredListener: ContactsCountSyncListener | null = null;
  private orgListener: ContactsCountSyncListener | null = null;
  private groupsListener: ContactsCountSyncListener | null = null;
  private groupedListener: ContactsCountSyncListener | null = null;
  private remoteSearchListener: ContactsCountSyncListener | null = null;
  private remoteSearchTimerId: number = -1;
  private lastContactsScrollStart: number = 0;
  private lastContactsScrollEnd: number = 14;

  @State activeTab: ContactsTab = ContactsTab.CONTACTS;
  @State searchDraft: string = '';
  @State showFriendRequests: boolean = false;
  @State isWideLayout: boolean = false;

  @State contactsCount: number = 0;
  @State requestsCount: number = 0;
  @State pendingRequestsCount: number = 0;
  @State starredCount: number = 0;
  @State groupsCount: number = 0;
  @State groupedRowsCount: number = 0;
  @State remoteSearchCount: number = 0;
  @State remoteSearching: boolean = false;
  @State orgNodesCount: number = 0;
  @State orgNodesSnapshot: Array<VisibleOrgNode> = [];
  @State friendRequestsSnapshot: Array<FriendRequestItem> = [];
  @State starredSnapshot: Array<ContactUser> = [];
  @State starredIds: Array<string> = [];

  @State selectedContact: ContactUser | null = null;
  @State remarkDraft: string = '';
  @State greetingDraft: string = '';
  @State private sendingFriendRequest: boolean = false;
  @State detailConfirmRemove: boolean = false;

  @State sheetVisible: boolean = false;
  @State activeSheet: ContactsActiveSheet = ContactsActiveSheet.NONE;
  @State addTargetDraft: string = '';
  @State addRemarkDraft: string = '';
  @State addErrorText: string = '';
  @State newGroupNameDraft: string = '';

  aboutToAppear(): void {
    this.searchDraft = this.searchQuery;

    this.contactsListener = new ContactsCountSyncListener(() => {
      this.contactsCount = this.contactsDataSource.totalCount();
      if (this.activeTab === ContactsTab.CONTACTS) {
        this.emitVisibleContactsForRange(this.lastContactsScrollStart, this.lastContactsScrollEnd);
      }
    });
    this.requestsListener = new ContactsCountSyncListener(() => {
      this.refreshRequestCounts();
    });
    this.starredListener = new ContactsCountSyncListener(() => {
      this.refreshStarredCache();
      if (this.activeTab === ContactsTab.CONTACTS) {
        this.emitVisibleContactsForRange(this.lastContactsScrollStart, this.lastContactsScrollEnd);
      }
    });
    this.orgListener = new ContactsCountSyncListener(() => {
      const nextNodes: Array<VisibleOrgNode> = this.orgTreeModel.dataSource.getAllSnapshot();
      this.orgNodesSnapshot = nextNodes;
      this.orgNodesCount = nextNodes.length;
      if (this.activeTab === ContactsTab.ORG_TREE) {
        this.emitInitialOrgTreeVisibleIds();
      }
    });
    this.groupsListener = new ContactsCountSyncListener(() => {
      this.groupsCount = this.groupsDataSource.totalCount();
    });
    this.groupedListener = new ContactsCountSyncListener(() => {
      this.groupedRowsCount = this.groupedModel.dataSource.totalCount();
      if (this.activeTab === ContactsTab.CONTACTS) {
        this.emitVisibleContactsForRange(this.lastContactsScrollStart, this.lastContactsScrollEnd);
      }
    });
    this.remoteSearchListener = new ContactsCountSyncListener(() => {
      this.remoteSearchCount = this.remoteSearchDataSource.totalCount();
      if (this.activeTab === ContactsTab.CONTACTS) {
        this.emitVisibleContactsForRange(this.lastContactsScrollStart, this.lastContactsScrollEnd);
      }
    });

    this.contactsDataSource.registerDataChangeListener(this.contactsListener);
    this.friendRequestsDataSource.registerDataChangeListener(this.requestsListener);
    this.starredDataSource.registerDataChangeListener(this.starredListener);
    this.orgTreeModel.dataSource.registerDataChangeListener(this.orgListener);
    this.groupsDataSource.registerDataChangeListener(this.groupsListener);
    this.groupedModel.dataSource.registerDataChangeListener(this.groupedListener);
    this.remoteSearchDataSource.registerDataChangeListener(this.remoteSearchListener);

    this.syncDirectoryFallbacks();
    this.contactsCount = this.contactsDataSource.totalCount();
    this.orgNodesSnapshot = this.orgTreeModel.dataSource.getAllSnapshot();
    this.orgNodesCount = this.orgNodesSnapshot.length;
    this.groupsCount = this.groupsDataSource.totalCount();
    this.groupedRowsCount = this.groupedModel.dataSource.totalCount();
    this.refreshRequestCounts();
    this.refreshStarredCache();
  }

  aboutToDisappear(): void {
    this.callbacks.onVisibleContactsChanged?.([]);
    if (this.remoteSearchTimerId >= 0) {
      clearTimeout(this.remoteSearchTimerId);
      this.remoteSearchTimerId = -1;
    }
    if (this.contactsListener !== null) {
      this.contactsDataSource.unregisterDataChangeListener(this.contactsListener);
      this.contactsListener = null;
    }
    if (this.requestsListener !== null) {
      this.friendRequestsDataSource.unregisterDataChangeListener(this.requestsListener);
      this.requestsListener = null;
    }
    if (this.starredListener !== null) {
      this.starredDataSource.unregisterDataChangeListener(this.starredListener);
      this.starredListener = null;
    }
    if (this.orgListener !== null) {
      this.orgTreeModel.dataSource.unregisterDataChangeListener(this.orgListener);
      this.orgListener = null;
    }
    if (this.groupsListener !== null) {
      this.groupsDataSource.unregisterDataChangeListener(this.groupsListener);
      this.groupsListener = null;
    }
    if (this.groupedListener !== null) {
      this.groupedModel.dataSource.unregisterDataChangeListener(this.groupedListener);
      this.groupedListener = null;
    }
    if (this.remoteSearchListener !== null) {
      this.remoteSearchDataSource.unregisterDataChangeListener(this.remoteSearchListener);
      this.remoteSearchListener = null;
    }
  }

  onSearchQueryPropChanged(): void {
    if (this.searchQuery !== this.searchDraft) {
      this.searchDraft = this.searchQuery;
      this.orgTreeModel.setSearchFilter(this.searchQuery);
      this.groupedModel.setSearchQuery(this.searchQuery);
    }
  }

  onDirectoryPropChanged(): void {
    this.syncDirectoryFallbacks();
    this.refreshSelectedContactSnapshot();
  }

  private refreshSelectedContactSnapshot(): void {
    if (this.selectedContact === null) {
      return;
    }
    const targetId: string = this.selectedContact.userId;
    if (targetId.length === 0) {
      return;
    }
    let fresh: ContactUser | null = null;
    for (let i: number = 0; i < this.directory.friends.length; i++) {
      if (this.directory.friends[i].userId === targetId) {
        fresh = this.directory.friends[i];
        break;
      }
    }
    if (fresh === null) {
      const allContacts: Array<ContactUser> = this.contactsDataSource.getAllSnapshot();
      for (let i: number = 0; i < allContacts.length; i++) {
        if (allContacts[i].userId === targetId) {
          fresh = allContacts[i];
          break;
        }
      }
    }
    if (fresh !== null) {
      const prevRemark: string = this.selectedContact.remark;
      this.selectedContact = fresh;
      if (this.remarkDraft === prevRemark) {
        this.remarkDraft = fresh.remark;
      }
    }
  }

  private scheduleRemoteSearch(query: string): void {
    if (this.remoteSearchTimerId >= 0) {
      clearTimeout(this.remoteSearchTimerId);
      this.remoteSearchTimerId = -1;
    }
    const clean: string = query.trim();
    if (clean.length < 2 || this.callbacks.onRemoteDirectorySearch === undefined) {
      this.remoteSearching = false;
      this.remoteSearchDataSource.updateItems([], contactUserKey, contactUserSameContent);
      return;
    }
    this.remoteSearching = true;
    const fn = this.callbacks.onRemoteDirectorySearch;
    this.remoteSearchTimerId = setTimeout(() => {
      this.remoteSearchTimerId = -1;
      fn(clean).then((results: Array<ContactUser>) => {
        if (this.searchDraft.trim() === clean) {
          this.remoteSearching = false;
          this.remoteSearchDataSource.updateItems(results, contactUserKey, contactUserSameContent);
        }
      }).catch(() => {
        this.remoteSearching = false;
      });
    }, 320);
  }

  private syncDirectoryFallbacks(): void {
    if (this.contactsDataSource.totalCount() === 0 && this.directory.friends.length > 0) {
      this.contactsDataSource.updateItems(
        this.directory.friends,
        contactUserKey,
        contactUserSameContent
      );
    }
    if (this.friendRequestsDataSource.totalCount() === 0 && this.directory.friendRequests.length > 0) {
      this.friendRequestsDataSource.updateItems(
        this.directory.friendRequests,
        friendRequestKey,
        friendRequestSameContent
      );
    }
    this.groupsDataSource.updateItems(
      this.directory.groups,
      groupInfoKey,
      groupInfoSameContent
    );
    this.groupedModel.setData(
      this.directory.groups,
      this.directory.friends,
      this.searchDraft,
      this.t('ungrouped_group')
    );
  }

  private shouldRenderGroupedContacts(): boolean {
    return this.searchDraft.trim().length === 0 && this.groupsCount > 0 && this.groupedRowsCount > 0;
  }

  private refreshRequestCounts(): void {
    const allReqs: Array<FriendRequestItem> = this.friendRequestsDataSource.getAllSnapshot();
    this.friendRequestsSnapshot = allReqs;
    this.requestsCount = allReqs.length;
    let pending: number = 0;
    for (let i: number = 0; i < allReqs.length; i++) {
      if (allReqs[i].handleResult === FriendRequestStatus.PENDING) {
        pending += 1;
      }
    }
    this.pendingRequestsCount = pending;
  }

  private refreshStarredCache(): void {
    const starredList: Array<ContactUser> = this.starredDataSource.getAllSnapshot();
    this.starredSnapshot = starredList;
    this.starredCount = starredList.length;
    const ids: Array<string> = [];
    for (let i: number = 0; i < starredList.length; i++) {
      ids.push(starredList[i].userId);
    }
    this.starredIds = ids;
  }

  private isUserStarred(userId: string): boolean {
    return this.starredIds.indexOf(userId) >= 0;
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private t(key: string): string {
    return ContactsStrings.tr(key, this.appLangCode);
  }

  private effectiveBottomInsetVp(): number {
    return Math.max(this.bottomNavInsetVp, this.bottomAvoidInsetVp, 84);
  }

  private collectVisibleContactsRange(start: number, end: number): Array<string> {
    const seen: Set<string> = new Set<string>();
    const ids: Array<string> = [];
    const appendId = (uid: string): void => {
      if (uid.length > 0 && !seen.has(uid)) {
        seen.add(uid);
        ids.push(uid);
      }
    };

    // Cursor mirrors the exact ListItems rendered in renderDirectoryPane() for ContactsTab.CONTACTS.
    let cursor: number = 1; // Search TextInput item
    if (this.searchDraft.trim().length >= 2 && (this.remoteSearching || this.remoteSearchCount > 0)) {
      cursor += 1; // Remote search header
      if (this.remoteSearchCount > 0) {
        const remoteStart: number = cursor;
        const remoteEnd: number = cursor + this.remoteSearchCount - 1;
        if (end >= remoteStart && start <= remoteEnd) {
          const rFrom: number = Math.max(0, start - remoteStart);
          const rTo: number = Math.min(this.remoteSearchCount - 1, end - remoteStart);
          for (let i: number = rFrom; i <= rTo; i++) {
            appendId(this.remoteSearchDataSource.getData(i).userId);
          }
        }
        cursor += this.remoteSearchCount;
      }
    }

    cursor += 1; // Friend requests card
    if (this.starredCount > 0) {
      if (cursor >= start && cursor <= end) {
        for (let i: number = 0; i < this.starredSnapshot.length; i++) {
          appendId(this.starredSnapshot[i].userId);
        }
      }
      cursor += 1; // Starred contacts row
    }

    cursor += 1; // Contacts / Org Tree tabs bar
    cursor += 1; // Section header
    if (this.shouldRenderGroupedContacts()) {
      const groupedStart: number = cursor;
      const groupedEnd: number = cursor + this.groupedRowsCount - 1;
      if (end >= groupedStart && start <= groupedEnd) {
        const gFrom: number = Math.max(0, start - groupedStart);
        const gTo: number = Math.min(this.groupedRowsCount - 1, end - groupedStart);
        for (let i: number = gFrom; i <= gTo; i++) {
          const gRow: GroupedContactRow = this.groupedModel.dataSource.getData(i);
          if (gRow.kind === GroupedContactRowKind.CONTACT && gRow.contact !== null) {
            appendId(gRow.contact.userId);
          }
        }
      }
    } else if (this.contactsCount === 0) {
      cursor += 1; // Empty contacts placeholder
    } else {
      const contactsStart: number = cursor;
      const contactsEnd: number = cursor + this.contactsCount - 1;
      if (end >= contactsStart && start <= contactsEnd) {
        const cFrom: number = Math.max(0, start - contactsStart);
        const cTo: number = Math.min(this.contactsCount - 1, end - contactsStart);
        for (let i: number = cFrom; i <= cTo; i++) {
          appendId(this.contactsDataSource.getData(i).userId);
        }
      }
    }
    return ids;
  }

  private emitVisibleContactsForRange(start: number, end: number): void {
    if (this.activeTab !== ContactsTab.CONTACTS || this.callbacks.onVisibleContactsChanged === undefined) {
      return;
    }
    const ids: Array<string> = this.collectVisibleContactsRange(start, end);
    this.callbacks.onVisibleContactsChanged(ids);
  }

  private emitInitialOrgTreeVisibleIds(): void {
    if (this.activeTab !== ContactsTab.ORG_TREE || this.callbacks.onVisibleContactsChanged === undefined) {
      return;
    }
    const seen: Set<string> = new Set<string>();
    const ids: Array<string> = [];
    const maxScan: number = Math.min(this.orgNodesSnapshot.length, 15);
    for (let i: number = 0; i < maxScan; i++) {
      const node: VisibleOrgNode = this.orgNodesSnapshot[i];
      if (node.kind === VisibleOrgNodeKind.MEMBER && node.member !== null) {
        const uid: string = node.member.userId;
        if (uid.length > 0 && !seen.has(uid)) {
          seen.add(uid);
          ids.push(uid);
        }
      }
    }
    this.callbacks.onVisibleContactsChanged(ids);
  }

  private selectContactForDetail(contact: ContactUser): void {
    this.selectedContact = contact;
    this.remarkDraft = contact.remark;
    this.greetingDraft = this.t('detail_default_greeting');
    this.detailConfirmRemove = false;
    if (!this.isWideLayout) {
      this.activeSheet = ContactsActiveSheet.DETAIL;
      this.sheetVisible = true;
    }
  }

  private toggleSelectedContactGroup(groupId: string): void {
    if (this.selectedContact === null) {
      return;
    }
    const current: Array<string> = this.selectedContact.groupIds ? this.selectedContact.groupIds.slice() : [];
    const idx: number = current.indexOf(groupId);
    if (idx >= 0) {
      current.splice(idx, 1);
    } else {
      current.push(groupId);
    }
    this.selectedContact = {
      userId: this.selectedContact.userId,
      account: this.selectedContact.account,
      nickname: this.selectedContact.nickname,
      remark: this.selectedContact.remark,
      faceUrl: this.selectedContact.faceUrl,
      phoneNumber: this.selectedContact.phoneNumber,
      email: this.selectedContact.email,
      departmentId: this.selectedContact.departmentId,
      departmentName: this.selectedContact.departmentName,
      position: this.selectedContact.position,
      isFriend: this.selectedContact.isFriend,
      signature: this.selectedContact.signature,
      personalMeetingId: this.selectedContact.personalMeetingId,
      groupIds: current,
      isBlocked: this.selectedContact.isBlocked
    };
    this.callbacks.onUpdateContactGroups?.(this.selectedContact.userId, current);
  }

  private openManageGroupsSheet(): void {
    this.newGroupNameDraft = '';
    this.activeSheet = ContactsActiveSheet.MANAGE_GROUPS;
    this.sheetVisible = true;
  }

  private openAddContactSheet(): void {
    this.addTargetDraft = '';
    this.addRemarkDraft = this.t('detail_default_greeting');
    this.addErrorText = '';
    this.activeSheet = ContactsActiveSheet.ADD_CONTACT;
    this.sheetVisible = true;
  }

  private async submitFriendRequest(target: string, greeting: string): Promise<void> {
    if (this.sendingFriendRequest) return;
    const sheet = this.activeSheet;
    const contact = this.selectedContact;
    const original = this.greetingDraft;
    this.sendingFriendRequest = true;
    try {
      if (!await this.callbacks.onSendFriendRequest(target, greeting) || sheet !== this.activeSheet) return;
      if (sheet === ContactsActiveSheet.ADD_CONTACT) {
        if (target !== this.addTargetDraft.trim() || greeting !== this.addRemarkDraft.trim()) return;
      } else if (this.selectedContact !== contact || this.greetingDraft !== original) return;
      this.closeSheet();
    } finally {
      this.sendingFriendRequest = false;
    }
  }

  private closeSheet(): void {
    this.sheetVisible = false;
    this.activeSheet = ContactsActiveSheet.NONE;
  }

  @Builder
  private renderTopBar() {
    Row({ space: 8 }) {
      Text(this.t('title'))
        .fontSize(18)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
        .layoutWeight(1)

      if (this.busy) {
        LoadingProgress()
          .width(18)
          .height(18)
          .color(this.palette().accent)
          .accessibilityLevel('no')
      }

      Button(this.t('groups_manage_btn'))
        .height(32)
        .padding({ left: 10, right: 10 })
        .borderRadius(999)
        .fontSize(12)
        .fontWeight(FontWeight.Medium)
        .fontColor(this.palette().accent)
        .backgroundColor(controlPillGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
        .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
        .onClick(() => {
          this.openManageGroupsSheet();
        })

      Button() {
        SymbolGlyph($r('sys.symbol.arrow_clockwise'))
          .fontSize(17)
          .fontColor([this.palette().text])
          .accessibilityLevel('no')
      }
      .width(36)
      .height(36)
      .borderRadius(18)
      .backgroundColor(controlPillGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
      .accessibilityText(this.t('refresh_btn'))
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.94 })
      .onClick(() => {
        this.callbacks.onRefresh();
      })

      Button() {
        SymbolGlyph($r('sys.symbol.person_badge_plus'))
          .fontSize(17)
          .fontColor([this.palette().text])
          .accessibilityLevel('no')
      }
      .id('cohavora_contacts_add_btn')
      .width(36)
      .height(36)
      .borderRadius(18)
      .backgroundColor(controlPillGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
      .accessibilityText(this.t('add_btn'))
      .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.94 })
      .onClick(() => {
        this.openAddContactSheet();
      })
    }
    .width('100%')
    .padding({
      left: 16,
      right: 16,
      top: Math.max(12, this.topAvoidInsetVp + 8),
      bottom: 10
    })
    .linearGradient({
      angle: 180,
      colors: topBarGradientColors(this.palette(), this.effectMode, this.panelOpacityDelta)
    })
    .border({
      width: { bottom: isSimpleEffectMode(this.effectMode) ? 1 : 0 },
      color: this.palette().border
    })
  }

  @Builder
  private renderProfileDetailBody() {
    if (this.selectedContact !== null) {
      Column({ space: 12 }) {
        Row({ space: 12 }) {
          AvatarCircle({
            displayName: contactDisplayName(this.selectedContact),
            imageUrl: this.selectedContact.faceUrl,
            sizeVp: 52,
            highlighted:
              resolvePresenceStatus(this.presence, this.selectedContact.userId) === UserPresenceStatus.ONLINE ||
              resolvePresenceStatus(this.presence, this.selectedContact.userId) === UserPresenceStatus.IN_MEETING
          })
          Column({ space: 3 }) {
            Text(contactDisplayName(this.selectedContact))
              .fontSize(17)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
            Text(
              `${this.selectedContact.departmentName.length > 0 ? this.selectedContact.departmentName : this.t('default_dept')} · ${this.selectedContact.position.length > 0 ? this.selectedContact.position : this.t('default_title')}`
            )
              .fontSize(12.5)
              .fontColor(this.palette().textSub)
            StatusBadgePill({
              text: ContactsStrings.presenceLabel(
                resolvePresenceStatus(this.presence, this.selectedContact.userId),
                this.appLangCode
              ),
              tone:
                resolvePresenceStatus(this.presence, this.selectedContact.userId) === UserPresenceStatus.ONLINE
                  ? StatusBadgeTone.SUCCESS
                  : StatusBadgeTone.ACCENT
            })
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)

          if (this.selectedContact.isFriend) {
            Button(this.isUserStarred(this.selectedContact.userId) ? this.t('detail_unstar') : this.t('detail_star'))
              .height(32)
              .borderRadius(999)
              .fontSize(11.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.isUserStarred(this.selectedContact.userId) ? this.palette().warning : this.palette().accent)
              .backgroundColor(this.palette().surfaceAlt)
              .onClick(() => {
                if (this.selectedContact !== null) {
                  this.callbacks.onToggleStarred(
                    this.selectedContact.userId,
                    !this.isUserStarred(this.selectedContact.userId)
                  );
                }
              })
          }
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        CohavoraCard({ cardPadding: 14, cardRadius: 16 }) {
          Column({ space: 8 }) {
            Row() {
              Text(this.t('detail_user_id')).fontSize(12).fontColor(this.palette().textSub)
              Text(
                this.selectedContact.account !== undefined && this.selectedContact.account.trim().length > 0
                  ? this.selectedContact.account
                  : '--'
              )
                .fontSize(12.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().text)
            }
            .width('100%')
            .justifyContent(FlexAlign.SpaceBetween)

            if (this.selectedContact.departmentName.length > 0) {
              Row() {
                Text(this.t('detail_department')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.selectedContact.departmentName).fontSize(12.5).fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.selectedContact.position.length > 0) {
              Row() {
                Text(this.t('detail_position')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.selectedContact.position).fontSize(12.5).fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.selectedContact.email.length > 0) {
              Row() {
                Text(this.t('detail_email')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.selectedContact.email).fontSize(12.5).fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.selectedContact.phoneNumber.length > 0) {
              Row() {
                Text(this.t('detail_phone')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.selectedContact.phoneNumber).fontSize(12.5).fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.selectedContact.personalMeetingId && this.selectedContact.personalMeetingId.length > 0) {
              Row() {
                Text(this.t('detail_personal_meeting_id')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.selectedContact.personalMeetingId).fontSize(12.5).fontWeight(FontWeight.Medium).fontColor(this.palette().text)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }

            if (this.selectedContact.signature && this.selectedContact.signature.length > 0) {
              Row() {
                Text(this.t('detail_signature')).fontSize(12).fontColor(this.palette().textSub)
                Text(this.selectedContact.signature).fontSize(12.5).fontColor(this.palette().text).layoutWeight(1).textAlign(TextAlign.End)
              }
              .width('100%')
              .justifyContent(FlexAlign.SpaceBetween)
            }
          }
        }

        if (this.selectedContact.isFriend && this.groupsCount > 0) {
          CohavoraCard({ cardPadding: 12, cardRadius: 14 }) {
            Column({ space: 6 }) {
              Text(this.t('detail_groups_label'))
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().textSub)
              List({ space: 6 }) {
                LazyForEach(
                  this.groupsDataSource,
                  (grp: GroupInfo) => {
                    ListItem() {
                      Text(grp.groupName)
                        .fontSize(11.5)
                        .fontWeight(FontWeight.Medium)
                        .fontColor(
                          (this.selectedContact?.groupIds ?? []).indexOf(grp.groupId) >= 0
                            ? this.palette().onAccent
                            : this.palette().textSub
                        )
                        .padding({ left: 10, right: 10, top: 6, bottom: 6 })
                        .borderRadius(999)
                        .backgroundColor(
                          (this.selectedContact?.groupIds ?? []).indexOf(grp.groupId) >= 0
                            ? this.palette().accent
                            : this.palette().surfaceAlt
                        )
                        .onClick(() => {
                          this.toggleSelectedContactGroup(grp.groupId);
                        })
                    }
                  },
                  (grp: GroupInfo) => groupInfoKey(grp)
                )
              }
              .listDirection(Axis.Horizontal)
              .height(34)
              .width('100%')
              .scrollBar(BarState.Off)
              .cachedCount(4)
            }
            .width('100%')
            .alignItems(HorizontalAlign.Start)
          }
        }

        if (this.selectedContact.isFriend) {
          CohavoraCard({ cardPadding: 12, cardRadius: 14 }) {
            Column({ space: 8 }) {
              Text(this.t('detail_remark_label'))
                .fontSize(12)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().textSub)
              Row({ space: 8 }) {
                TextInput({ text: this.remarkDraft, placeholder: this.t('detail_remark_placeholder') })
                  .layoutWeight(1)
                  .height(40)
                  .borderRadius(12)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.remarkDraft = val;
                  })
                Button(this.t('detail_save_remark'))
                  .height(40)
                  .borderRadius(12)
                  .fontSize(12)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().onAccent)
                  .backgroundColor(this.palette().accent)
                  .onClick(() => {
                    if (this.selectedContact !== null) {
                      this.callbacks.onUpdateRemark(this.selectedContact.userId, this.remarkDraft.trim());
                    }
                  })
              }
              .width('100%')
            }
            .alignItems(HorizontalAlign.Start)
          }
        } else {
          Column({ space: 6 }) {
            Text(this.t('detail_greeting_label'))
              .fontSize(12)
              .fontColor(this.palette().textSub)
            TextInput({ text: this.greetingDraft, placeholder: this.t('detail_default_greeting') })
              .width('100%')
              .height(42)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.greetingDraft = val;
              })
            CohavoraOutlineButton({
              label: this.t('detail_add_friend'),
              enabledState: !this.sendingFriendRequest,
              onAction: () => {
                if (this.selectedContact !== null) {
                  this.submitFriendRequest(
                    this.selectedContact.userId,
                    this.greetingDraft.trim().length > 0 ? this.greetingDraft.trim() : this.t('detail_default_greeting')
                  );
                }
              }
            })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)
        }

        Row({ space: 10 }) {
          Column() {
            CohavoraOutlineButton({
              label: this.t('detail_voice_call'),
              onAction: () => {
                const target: ContactUser | null = this.selectedContact;
                this.closeSheet();
                if (target !== null) {
                  this.callbacks.onStartCall(target.userId, contactDisplayName(target), CallType.AUDIO);
                }
              }
            })
          }
          .layoutWeight(1)

          Column() {
            CohavoraPrimaryButton({
              label: this.t('detail_video_call'),
              onAction: () => {
                const target: ContactUser | null = this.selectedContact;
                this.closeSheet();
                if (target !== null) {
                  this.callbacks.onStartCall(target.userId, contactDisplayName(target), CallType.VIDEO);
                }
              }
            })
          }
          .layoutWeight(1)
        }
        .width('100%')

        CohavoraOutlineButton({
          label: this.t('detail_invite_meeting'),
          onAction: () => {
            const target: ContactUser | null = this.selectedContact;
            this.closeSheet();
            if (target !== null) {
              this.callbacks.onInviteToMeeting(target.userId);
            }
          }
        })

        if (this.selectedContact.isFriend && this.callbacks.onRemoveContact !== undefined) {
          if (this.detailConfirmRemove) {
            CohavoraPrimaryButton({
              label: this.t('detail_remove_confirm'),
              danger: true,
              onAction: () => {
                const uid: string = this.selectedContact !== null ? this.selectedContact.userId : '';
                this.detailConfirmRemove = false;
                this.selectedContact = null;
                this.closeSheet();
                if (uid.length > 0 && this.callbacks.onRemoveContact !== undefined) {
                  this.callbacks.onRemoveContact(uid);
                }
              }
            })
          } else {
            CohavoraOutlineButton({
              label: this.t('detail_remove_btn'),
              danger: true,
              onAction: () => {
                this.detailConfirmRemove = true;
              }
            })
          }
        }
      }
      .width('100%')
    }
  }

  @Builder
  private renderSheetContent() {
    Scroll() {
      Column({ space: 12 }) {
        if (this.activeSheet === ContactsActiveSheet.DETAIL && this.selectedContact !== null) {
          this.renderProfileDetailBody()
        } else if (this.activeSheet === ContactsActiveSheet.ADD_CONTACT) {
          Text(this.t('add_sheet_title'))
            .fontSize(17)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          Column({ space: 4 }) {
            Text(this.t('add_target_label')).fontSize(12).fontColor(this.palette().textSub)
            TextInput({ text: this.addTargetDraft, placeholder: this.t('add_target_placeholder') })
              .id('cohavora_contacts_add_target_input')
              .width('100%')
              .height(44)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.addTargetDraft = val;
                this.addErrorText = '';
              })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)

          Column({ space: 4 }) {
            Text(this.t('detail_greeting_label')).fontSize(12).fontColor(this.palette().textSub)
            TextInput({ text: this.addRemarkDraft, placeholder: this.t('detail_default_greeting') })
              .width('100%')
              .height(44)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.addRemarkDraft = val;
              })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)

          if (this.addErrorText.length > 0) {
            Text(this.addErrorText)
              .fontSize(12)
              .fontColor(this.palette().danger)
              .width('100%')
          }

          CohavoraPrimaryButton({
            label: this.t('add_submit_btn'),
            enabledState: !this.sendingFriendRequest,
            onAction: () => {
              const target: string = this.addTargetDraft.trim();
              if (target.length === 0) {
                this.addErrorText = this.t('add_err_empty');
                return;
              }
              this.submitFriendRequest(target, this.addRemarkDraft.trim());
            }
          })
        } else if (this.activeSheet === ContactsActiveSheet.MANAGE_GROUPS) {
          Text(this.t('groups_manage_btn'))
            .fontSize(17)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .width('100%')

          Row({ space: 8 }) {
            TextInput({ text: this.newGroupNameDraft, placeholder: this.t('groups_create_placeholder') })
              .layoutWeight(1)
              .height(42)
              .borderRadius(12)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.newGroupNameDraft = val;
              })
            Button(this.t('groups_create_btn'))
              .height(42)
              .borderRadius(12)
              .fontSize(12)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().onAccent)
              .backgroundColor(this.palette().accent)
              .onClick(() => {
                const name: string = this.newGroupNameDraft.trim();
                if (name.length > 0 && this.callbacks.onManageGroup !== undefined) {
                  this.newGroupNameDraft = '';
                  this.callbacks.onManageGroup('create', '', name);
                }
              })
          }
          .width('100%')

          List({ space: 6 }) {
            LazyForEach(
              this.groupsDataSource,
              (grp: GroupInfo) => {
                ListItem() {
                  Row({ space: 8 }) {
                    Text(grp.groupName)
                      .fontSize(13.5)
                      .fontWeight(FontWeight.Medium)
                      .fontColor(this.palette().text)
                      .layoutWeight(1)
                    Text(ContactsStrings.fmt('group_members', this.appLangCode, grp.memberCount))
                      .fontSize(11)
                      .fontColor(this.palette().textMuted)
                    Button(this.t('groups_delete_btn'))
                      .height(28)
                      .borderRadius(999)
                      .fontSize(11)
                      .fontColor(this.palette().danger)
                      .backgroundColor(this.palette().dangerSoft)
                      .onClick(() => {
                        this.callbacks.onManageGroup?.('delete', grp.groupId, '');
                      })
                  }
                  .width('100%')
                  .padding({ left: 10, right: 10, top: 8, bottom: 8 })
                  .borderRadius(12)
                  .backgroundColor(this.palette().surfaceAlt)
                }
              },
              (grp: GroupInfo) => groupInfoKey(grp)
            )
          }
          .width('100%')
          .constraintSize({ maxHeight: 260 })
          .cachedCount(4)
        }
      }
      .width('100%')
      .padding({ left: 18, right: 18, top: 8, bottom: 24 })
    }
    .width('100%')
    .scrollBar(BarState.Off)
  }

  @Builder
  private renderDirectoryPane() {
    List({ space: 10 }) {
      ListItem() {
        Stack({ alignContent: Alignment.End }) {
          Stack({ alignContent: Alignment.Start }) {
            TextInput({ text: this.searchDraft, placeholder: this.t('search_placeholder') })
              .id('cohavora_contacts_search_input')
              .width('100%')
              .height(44)
              .padding({ left: 38, right: this.searchDraft.length > 0 ? 36 : 14 })
              .borderRadius(14)
              .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
              .fontColor(this.palette().text)
              .placeholderColor(this.palette().textMuted)
              .border({ width: 1, color: this.palette().border })
              .onChange((val: string) => {
                this.searchDraft = val;
                this.orgTreeModel.setSearchFilter(val);
                this.groupedModel.setSearchQuery(val);
                this.callbacks.onSearchChange(val);
                this.scheduleRemoteSearch(val);
              })
            SymbolGlyph($r('sys.symbol.magnifyingglass'))
              .fontSize(16)
              .fontColor([this.palette().textSub])
              .margin({ left: 13 })
              .accessibilityLevel('no')
              .hitTestBehavior(HitTestMode.None)
          }
          .width('100%')

          if (this.searchDraft.length > 0) {
            Button() {
              SymbolGlyph($r('sys.symbol.xmark_circle_fill'))
                .fontSize(16)
                .fontColor([this.palette().textMuted])
                .accessibilityLevel('no')
            }
            .width(30)
            .height(30)
            .margin({ right: 6 })
            .borderRadius(15)
            .backgroundColor(Color.Transparent)
            .accessibilityText(AppStrings.get('a11y_btn_clear'))
            .onClick(() => {
              this.searchDraft = '';
              this.orgTreeModel.setSearchFilter('');
              this.groupedModel.setSearchQuery('');
              this.callbacks.onSearchChange('');
              this.scheduleRemoteSearch('');
            })
          }
        }
        .width('100%')
      }

      if (this.searchDraft.trim().length >= 2 && (this.remoteSearching || this.remoteSearchCount > 0)) {
        ListItem() {
          Row({ space: 6 }) {
            Text(
              this.remoteSearching
                ? this.t('directory_searching')
                : ContactsStrings.fmt('directory_remote_header', this.appLangCode, this.remoteSearchCount)
            )
              .fontSize(12.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().accent)
          }
          .width('100%')
        }

        if (this.remoteSearchCount > 0) {
          LazyForEach(
            this.remoteSearchDataSource,
            (remoteUser: ContactUser) => {
              ListItem() {
                ContactItemDelegate({
                  contact: remoteUser,
                  presenceStatus: resolvePresenceStatus(this.presence, remoteUser.userId),
                  isSelected: this.selectedContact !== null && this.selectedContact.userId === remoteUser.userId,
                  isStarred: false,
                  onSelect: (chosen: ContactUser) => {
                    this.selectContactForDetail(chosen);
                  },
                  onQuickAudioCall: (chosen: ContactUser) => {
                    this.callbacks.onStartCall(chosen.userId, contactDisplayName(chosen), CallType.AUDIO);
                  },
                  onQuickVideoCall: (chosen: ContactUser) => {
                    this.callbacks.onStartCall(chosen.userId, contactDisplayName(chosen), CallType.VIDEO);
                  }
                })
                .reuseId('contacts_remote_row')
              }
            },
            (remoteUser: ContactUser) => `remote:${remoteUser.userId}`
          )
        }
      }

      ListItem() {
        CohavoraCard({ cardPadding: 12, cardRadius: 16 }) {
          Column({ space: 8 }) {
            Row({ space: 10 }) {
              Stack({ alignContent: Alignment.Center }) {
                SymbolGlyph($r('sys.symbol.person_2_fill'))
                  .fontSize(18)
                  .fontColor([this.palette().accent])
                  .accessibilityLevel('no')
              }
              .width(34)
              .height(34)
              .borderRadius(10)
              .backgroundColor(this.palette().accentSoft)

              Column({ space: 2 }) {
                Text(this.t('requests_title'))
                  .fontSize(13.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                Text(
                  this.pendingRequestsCount > 0
                    ? ContactsStrings.fmt('requests_pending', this.appLangCode, this.pendingRequestsCount)
                    : this.t('requests_all_done')
                )
                  .fontSize(11.5)
                  .fontColor(this.palette().textSub)
              }
              .layoutWeight(1)
              .alignItems(HorizontalAlign.Start)

              Row({ space: 6 }) {
                if (this.pendingRequestsCount > 0) {
                  StatusBadgePill({
                    text: this.pendingRequestsCount.toString(),
                    tone: StatusBadgeTone.DANGER
                  })
                }
                SymbolGlyph(this.showFriendRequests ? $r('sys.symbol.chevron_up') : $r('sys.symbol.chevron_down'))
                  .fontSize(15)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .alignItems(VerticalAlign.Center)
            }
            .width('100%')
            .alignItems(VerticalAlign.Center)
            .onClick(() => {
              this.showFriendRequests = !this.showFriendRequests;
            })

            if (this.showFriendRequests && this.requestsCount > 0) {
              Divider().color(this.palette().border)
              FriendRequestsRepeatListV2({
                themeMode: this.themeMode,
                appLangCode: this.appLangCode,
                requests: this.friendRequestsSnapshot,
                onRespond: (requestId: string, accept: boolean) => {
                  this.callbacks.onRespondFriendRequest(requestId, accept);
                }
              })
            }
          }
        }
      }

      if (this.starredCount > 0) {
        ListItem() {
          Column({ space: 6 }) {
            Text(this.t('starred_section'))
              .fontSize(12)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().textSub)
            StarredContactsRepeatListV2({
              themeMode: this.themeMode,
              starred: this.starredSnapshot,
              presence: this.presence,
              onSelect: (user: ContactUser) => {
                this.selectContactForDetail(user);
              }
            })
          }
          .width('100%')
          .alignItems(HorizontalAlign.Start)
        }
      }

      ListItem() {
        Row({ space: 4 }) {
          ContactsTabPill({
            active: this.activeTab === ContactsTab.CONTACTS,
            label: this.t('tab_contacts'),
            onTap: () => {
              this.activeTab = ContactsTab.CONTACTS;
              this.emitVisibleContactsForRange(this.lastContactsScrollStart, this.lastContactsScrollEnd);
            }
          })
          .layoutWeight(1)

          ContactsTabPill({
            active: this.activeTab === ContactsTab.ORG_TREE,
            label: this.t('tab_org_tree'),
            onTap: () => {
              this.activeTab = ContactsTab.ORG_TREE;
              this.emitInitialOrgTreeVisibleIds();
            }
          })
          .layoutWeight(1)
        }
        .width('100%')
        .padding(4)
        .borderRadius(14)
        .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      }

      if (this.activeTab === ContactsTab.CONTACTS) {
        ListItem() {
          Row() {
            Text(
              this.shouldRenderGroupedContacts()
                ? ContactsStrings.fmt('groups_header', this.appLangCode, this.groupsCount)
                : ContactsStrings.fmt('contacts_header', this.appLangCode, this.contactsCount)
            )
              .fontSize(13)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .layoutWeight(1)
          }
          .width('100%')
        }

        if (this.shouldRenderGroupedContacts()) {
          LazyForEach(
            this.groupedModel.dataSource,
            (gRow: GroupedContactRow) => {
              ListItem() {
                if (gRow.kind === GroupedContactRowKind.GROUP_HEADER) {
                  Row({ space: 8 }) {
                    Text(gRow.expanded ? '▾' : '▸')
                      .fontSize(12)
                      .fontColor(this.palette().accent)
                    Text(gRow.groupName)
                      .fontSize(13)
                      .fontWeight(FontWeight.Bold)
                      .fontColor(this.palette().text)
                      .layoutWeight(1)
                    Text(gRow.memberCount.toString())
                      .fontSize(11)
                      .fontColor(this.palette().textMuted)
                  }
                  .width('100%')
                  .padding({ left: 10, right: 10, top: 8, bottom: 8 })
                  .borderRadius(12)
                  .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
                  .onClick(() => {
                    this.groupedModel.toggleGroup(gRow.groupId);
                  })
                } else if (gRow.contact !== null) {
                  ContactItemDelegate({
                    contact: gRow.contact,
                    presenceStatus: resolvePresenceStatus(this.presence, gRow.contact.userId),
                    isSelected: this.selectedContact !== null && this.selectedContact.userId === gRow.contact.userId,
                    isStarred: this.isUserStarred(gRow.contact.userId),
                    onSelect: (chosen: ContactUser) => {
                      this.selectContactForDetail(chosen);
                    },
                    onQuickAudioCall: (chosen: ContactUser) => {
                      this.callbacks.onStartCall(chosen.userId, contactDisplayName(chosen), CallType.AUDIO);
                    },
                    onQuickVideoCall: (chosen: ContactUser) => {
                      this.callbacks.onStartCall(chosen.userId, contactDisplayName(chosen), CallType.VIDEO);
                    }
                  })
                  .reuseId('contacts_grouped_member')
                }
              }
            },
            (gRow: GroupedContactRow) => groupedContactRowKey(gRow)
          )
        } else {
          if (this.contactsCount === 0) {
            ListItem() {
              CohavoraCard({ cardPadding: 14, cardRadius: 14 }) {
                Text(this.t('empty_contacts'))
                  .fontSize(12.5)
                  .fontColor(this.palette().textSub)
                  .width('100%')
              }
            }
          }

          LazyForEach(
            this.contactsDataSource,
            (user: ContactUser) => {
              ListItem() {
                ContactItemDelegate({
                  contact: user,
                  presenceStatus: resolvePresenceStatus(this.presence, user.userId),
                  isSelected: this.selectedContact !== null && this.selectedContact.userId === user.userId,
                  isStarred: this.isUserStarred(user.userId),
                  onSelect: (chosen: ContactUser) => {
                    this.selectContactForDetail(chosen);
                  },
                  onQuickAudioCall: (chosen: ContactUser) => {
                    this.callbacks.onStartCall(chosen.userId, contactDisplayName(chosen), CallType.AUDIO);
                  },
                  onQuickVideoCall: (chosen: ContactUser) => {
                    this.callbacks.onStartCall(chosen.userId, contactDisplayName(chosen), CallType.VIDEO);
                  }
                })
                .reuseId('contacts_item_row')
              }
            },
            (user: ContactUser) => contactUserKey(user)
          )
        }
      } else {
        ListItem() {
          Row({ space: 8 }) {
            Button(this.t('org_expand_all'))
              .height(30)
              .borderRadius(999)
              .fontSize(11.5)
              .fontColor(this.palette().accent)
              .backgroundColor(this.palette().accentSoft)
              .onClick(() => {
                this.orgTreeModel.expandAll();
              })
            Button(this.t('org_collapse_all'))
              .height(30)
              .borderRadius(999)
              .fontSize(11.5)
              .fontColor(this.palette().textSub)
              .backgroundColor(this.palette().surfaceAlt)
              .onClick(() => {
                this.orgTreeModel.collapseAll();
              })
          }
          .width('100%')
        }

        if (this.orgNodesCount === 0) {
          ListItem() {
            CohavoraCard({ cardPadding: 14, cardRadius: 14 }) {
              Text(this.t('empty_org'))
                .fontSize(12.5)
                .fontColor(this.palette().textSub)
                .width('100%')
            }
          }
        }

        if (this.orgNodesCount > 0) {
          ListItem() {
            OrgTreeRepeatListV2({
              themeMode: this.themeMode,
              effectMode: this.effectMode,
              panelOpacityDelta: this.panelOpacityDelta,
              appLangCode: this.appLangCode,
              nodes: this.orgNodesSnapshot,
              presence: this.presence,
              selectedUserId: this.selectedContact !== null ? this.selectedContact.userId : '',
              onToggleFolder: (deptId: string) => {
                this.callbacks.onToggleOrgFolder(deptId);
              },
              onLoadMore: (deptId: string) => {
                this.callbacks.onLoadDeptMembers?.(deptId, true);
              },
              onSelectMember: (member: OrgMember) => {
                const mapped: ContactUser = orgMemberToContactUser(
                  member,
                  this.contactsDataSource.getAllSnapshot()
                );
                this.selectContactForDetail(mapped);
              },
              onVisibleMemberIdsChanged: (ids: Array<string>) => {
                if (this.activeTab === ContactsTab.ORG_TREE) {
                  this.callbacks.onVisibleContactsChanged?.(ids);
                }
              }
            })
          }
          .width('100%')
          .height('100%')
        }
      }
    }
    .width('100%')
    .layoutWeight(1)
    .padding({ left: 16, right: 16, top: 10 })
    .contentEndOffset(this.effectiveBottomInsetVp())
    .scrollBar(BarState.Off)
    .edgeEffect(EdgeEffect.Spring)
    .cachedCount(5)
    .onScrollIndex((start: number, end: number) => {
      if (this.activeTab !== ContactsTab.CONTACTS) {
        return;
      }
      this.lastContactsScrollStart = start;
      this.lastContactsScrollEnd = end;
      this.emitVisibleContactsForRange(start, end);
    })
  }

  build() {
    Stack({ alignContent: Alignment.Top }) {
      EffectBackground({
        scene: EffectScene.FULL_WINDOW,
        input: this.effectInput,
        phase: (this.isTabActive && !this.sheetVisible) ? EffectState.IDLE : EffectState.SUSPENDED
      })
      Column() {
        this.renderTopBar()

        if (this.isWideLayout) {
          Row() {
            Column() {
              this.renderDirectoryPane()
            }
            .width('44%')
            .height('100%')

            Column()
              .width(1)
              .height('100%')
              .backgroundColor(this.palette().border)

            if (this.selectedContact !== null) {
              Scroll() {
                Column() {
                  this.renderProfileDetailBody()
                }
                .width('100%')
                .padding({ left: 20, right: 20, top: 16, bottom: this.effectiveBottomInsetVp() })
              }
              .layoutWeight(1)
              .height('100%')
              .scrollBar(BarState.Off)
            } else {
              Column() {
                Column() {
                  CohavoraCard({ cardPadding: 24, cardRadius: 20 }) {
                    Column({ space: 10 }) {
                      Stack({ alignContent: Alignment.Center }) {
                        Circle({ width: 56, height: 56 })
                          .fill(this.palette().accentSoft)
                        Text('☺')
                          .fontSize(24)
                          .fontColor(this.palette().accent)
                      }
                      Text(this.t('title'))
                        .fontSize(15)
                        .fontWeight(FontWeight.Bold)
                        .fontColor(this.palette().text)
                      Text(this.t('detail_empty_hint'))
                        .fontSize(12.5)
                        .lineHeight(18)
                        .fontColor(this.palette().textSub)
                        .textAlign(TextAlign.Center)
                    }
                    .width('100%')
                    .alignItems(HorizontalAlign.Center)
                  }
                }
                .width('100%')
                .constraintSize({ maxWidth: 340 })
              }
              .layoutWeight(1)
              .height('100%')
              .padding({ left: 24, right: 24, bottom: this.effectiveBottomInsetVp() })
              .justifyContent(FlexAlign.Center)
              .alignItems(HorizontalAlign.Center)
            }
          }
          .width('100%')
          .layoutWeight(1)
        } else {
          this.renderDirectoryPane()
        }
      }
      .width('100%')
      .height('100%')
    }
    .id('cohavora_contacts_screen')
    .width('100%')
    .height('100%')
    .backgroundColor(this.palette().bg)
    .onTouch((event: TouchEvent) => this.effectInput.handle(event))
    .onSizeChange((_oldSize: SizeOptions, newSize: SizeOptions) => {
      const widthVp: number = Number(newSize.width);
      if (widthVp > 0) {
        this.isWideLayout = this.expandedWindow || widthVp >= 600;
      }
    })
    .bindSheet($$this.sheetVisible, this.renderSheetContent(), {
      height: SheetSize.FIT_CONTENT,
      dragBar: true,
      showClose: true,
      backgroundColor: this.palette().surface,
      onDisappear: () => {
        this.sheetVisible = false;
        this.activeSheet = ContactsActiveSheet.NONE;
      }
    })
  }
}
