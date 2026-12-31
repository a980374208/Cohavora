// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { common } from '@kit.AbilityKit';
import { BusinessNativeBridge } from 'core_kernel';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  AuthSession,
  CallType,
  ContactDirectorySnapshot,
  ContactPresenceSnapshot,
  FriendRequestStatus,
  GuildSnapshot,
  UserPresenceStatus,
  UserProfile,
  UserSettings,
  createDefaultUserSettings,
  resolveChannelMediaUrl
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraPalette,
  DraggableFloatingContainer,
  EffectBackground,
  EffectInput,
  EffectScene,
  cardAltGlass,
  effectiveGlassBorder,
  inputGlass,
  navGlassBg,
  paletteForMode
} from 'core_designsystem';
import { ChannelDndBellGlyph, ChannelHangupGlyph, ChannelHeadsetGlyph, ChannelMicGlyph } from './ChannelGlyphs';
import { ChannelStrings } from './ChannelStrings';
import {
  ChannelHostBridgeCallbacks,
  ChannelTreeRowKind,
  FlattenedChannelTreeNode,
  FriendFilterKind,
  GuildRailItem,
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  QuickSwitcherRowItem,
  channelTreeNodeRenderKey,
  createDefaultChannelHostCallbacks,
  guildRailItemRenderKey
} from './ChannelTypes';
import {
  ChannelWorkspaceController,
  ChannelWorkspaceUiSnapshot,
  ReplyDraftTarget
} from './ChannelWorkspaceController';
import { ChannelTreeRowDelegate } from './delegates/ChannelTreeRowDelegate';
import { GuildRailItemDelegate } from './delegates/GuildRailItemDelegate';
import {
  ChannelDndAndOptionsModal,
  ChannelEditorModal,
  ChannelMemberContextModal,
  QuickSwitcherModal,
  ServerTemplateWizardModal,
  VoiceLinkTelemetryModal
} from './views/ChannelModals';
import { FriendsDmCenterView, FriendsDmSidebarView } from './views/FriendsDmPane';
import { TextChannelStageView } from './views/TextChannelStageView';
import { VoiceChannelStageView } from './views/VoiceChannelStageView';
import { VoiceConsolePod } from './views/VoiceConsolePod';

@Component
export struct ChannelRootScreen {
  private readonly effectInput: EffectInput = new EffectInput();

  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) isExpandedLayout: boolean = false;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) @Watch('onExternalPropsChanged') appLangCode: string =
    AppStrings.currentLanguageCode();

  workspaceController!: ChannelWorkspaceController;
  @Prop @Watch('onExternalPropsChanged') session: AuthSession | null = null;
  @Prop @Watch('onExternalPropsChanged') profile: UserProfile | null = null;
  @Prop @Watch('onExternalPropsChanged') directory: ContactDirectorySnapshot = {
    friends: [],
    friendRequests: [],
    groups: [],
    syncedAtMs: 0
  };
  @Prop @Watch('onExternalPropsChanged') presence: ContactPresenceSnapshot = new ContactPresenceSnapshot();
  @Prop @Watch('onSettingsChanged') settings: UserSettings = createDefaultUserSettings();
  @Prop settingsPendingRestart: boolean = false;
  hostCallbacks: ChannelHostBridgeCallbacks = createDefaultChannelHostCallbacks();

  @State private uiSnap: ChannelWorkspaceUiSnapshot | null = null;
  private snapListener: ((snap: ChannelWorkspaceUiSnapshot) => void) | null = null;

  aboutToAppear(): void {
    this.workspaceController.setHostBridge(
      this.hostCallbacks,
      (): common.UIAbilityContext | null => {
        try {
          return this.getUIContext().getHostContext() as common.UIAbilityContext;
        } catch (_err) {
          return null;
        }
      }
    );
    const listener = (snap: ChannelWorkspaceUiSnapshot): void => {
      this.uiSnap = snap;
    };
    this.snapListener = listener;
    this.workspaceController.attachRuntimeListeners();
    this.workspaceController.addListener(listener);
    this.workspaceController.syncExternalProps(
      this.session,
      this.profile,
      this.directory,
      this.presence,
      this.appLangCode
    );
  }

  aboutToDisappear(): void {
    if (this.snapListener !== null) {
      this.workspaceController.removeListener(this.snapListener);
      this.snapListener = null;
    }
    this.workspaceController.detachRuntimeListeners();
  }

  onExternalPropsChanged(): void {
    this.workspaceController.syncExternalProps(
      this.session,
      this.profile,
      this.directory,
      this.presence,
      this.appLangCode
    );
  }

  onSettingsChanged(): void {
    if (!this.settings.showChannelCameraButton && this.uiSnap !== null && this.uiSnap.cameraOnLocal) {
      this.workspaceController.disableVoiceCameraIfActive().catch(() => {});
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private selfDisplayName(): string {
    if (this.profile !== null && this.profile.nickname.trim().length > 0) {
      return this.profile.nickname;
    }
    if (this.session !== null && this.session.nickname.trim().length > 0) {
      return this.session.nickname;
    }
    return this.session !== null ? this.session.userId : 'Cohavora';
  }

  private selfUserId(): string {
    return this.session !== null ? this.session.userId : '';
  }

  private selfAvatarUrl(): string {
    const raw: string = this.profile !== null && this.profile.faceUrl.trim().length > 0
      ? this.profile.faceUrl
      : (this.session !== null ? this.session.faceUrl : '');
    const baseUrl: string | undefined =
      this.session !== null && this.session.serverBaseUrl.trim().length > 0
        ? this.session.serverBaseUrl
        : undefined;
    return resolveChannelMediaUrl(raw, baseUrl);
  }

  private pendingFriendRequestCount(): number {
    let count: number = 0;
    for (let i: number = 0; i < this.directory.friendRequests.length; i++) {
      if (this.directory.friendRequests[i].handleResult === FriendRequestStatus.PENDING) {
        count += 1;
      }
    }
    return count;
  }

  @Builder
  private renderLeftGuildRail() {
    Column() {
      // Scrollable Server Icons Rail (MVD LazyForEach)
      List({ space: 6 }) {
        LazyForEach(
          this.workspaceController.guildRailModel,
          (item: GuildRailItem) => {
            ListItem() {
              GuildRailItemDelegate({
                item: item,
                onSelectFriendsDm: () => {
                  this.workspaceController.selectFriendsDmPane();
                },
                onSelectGuild: (gid: string) => {
                  this.workspaceController.selectGuild(gid, true);
                },
                onLongPressGuild: (gid: string) => {
                  this.workspaceController.openGuildDndAndMenu(gid);
                },
                onAddOrJoinGuild: () => {
                  this.workspaceController.openTemplateWizard('create');
                }
              })
            }
          },
          (item: GuildRailItem) => guildRailItemRenderKey(item)
        )
      }
      .width(60)
      .layoutWeight(1)
      .padding({ top: Math.max(10, this.topAvoidInsetVp + 4), bottom: 8 })
      .scrollBar(BarState.Off)
      .edgeEffect(EdgeEffect.Spring)
      .cachedCount(8)

      // Bottom Fixed Self Avatar + Online Status Dot + Settings Gear Entry
      Column({ space: 8 }) {
        Stack({ alignContent: Alignment.TopEnd }) {
          Button() {
            SymbolGlyph($r('sys.symbol.gearshape_fill'))
              .fontSize(17)
              .fontColor([this.palette().textSub])
              .accessibilityLevel('no')
          }
          .width(38)
          .height(34)
          .borderRadius(10)
          .backgroundColor(this.palette().surfaceAlt)
          .accessibilityText(ChannelStrings.tr('ch_rail_open_settings', this.appLangCode))
          .onClick(() => {
            this.hostCallbacks.onOpenSettings();
          })

          if (this.settingsPendingRestart) {
            Circle({ width: 8, height: 8 })
              .fill('#FFF59E0B')
              .offset({ x: -2, y: 2 })
              .accessibilityLevel('no')
          }
        }

        Column() {
          AvatarCircle({
            displayName: this.selfDisplayName(),
            imageUrl: this.selfAvatarUrl(),
            sizeVp: 38,
            highlighted: true,
            presenceStatus: UserPresenceStatus.ONLINE
          })
        }
        .accessibilityText(ChannelStrings.tr('ch_rail_self_profile', this.appLangCode))
        .onClick(() => {
          this.hostCallbacks.onOpenSettings();
        })
      }
      .width(60)
      .padding({ top: 6, bottom: Math.max(12, this.bottomAvoidInsetVp + 6) })
      .alignItems(HorizontalAlign.Center)
      .border({ width: { top: 1 }, color: this.palette().border })
    }
    .width(60)
    .height('100%')
    .backgroundColor(navGlassBg(this.palette(), this.effectMode, this.panelOpacityDelta))
    .border({
      width: { right: 1 },
      color: effectiveGlassBorder(this.palette(), this.effectMode)
    })
  }

  @Builder
  private renderGuildTreeHeader() {
    if (this.uiSnap !== null && this.uiSnap.selectedGuild !== null) {
      Column({ space: 6 }) {
        Row({ space: 6 }) {
          Text(this.uiSnap.selectedGuild.name)
            .fontSize(15)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          if (BusinessNativeBridge.guildIsDndMutedAt(this.uiSnap.selectedGuild.muteUntilMs, Date.now())) {
            ChannelDndBellGlyph({ colorHex: '#FFF59E0B', sizeVp: 13 })
          }

          Button() {
            SymbolGlyph($r('sys.symbol.magnifyingglass'))
              .fontSize(14)
              .fontColor([this.palette().textSub])
              .accessibilityLevel('no')
          }
          .width(28)
          .height(28)
          .borderRadius(7)
          .backgroundColor(this.palette().surfaceAlt)
          .accessibilityText(ChannelStrings.tr('ch_rail_quick_switcher', this.appLangCode))
          .onClick(() => {
            this.workspaceController.openQuickSwitcher();
          })

          Button() {
            SymbolGlyph($r('sys.symbol.line_3_horizontal'))
              .fontSize(15)
              .fontColor([this.palette().text])
              .accessibilityLevel('no')
          }
          .width(28)
          .height(28)
          .borderRadius(7)
          .backgroundColor(this.palette().surfaceAlt)
          .accessibilityText(ChannelStrings.tr('ch_guild_menu_btn', this.appLangCode))
          .onClick(() => {
            if (this.uiSnap !== null && this.uiSnap.selectedGuild !== null) {
              this.workspaceController.openGuildDndAndMenu(this.uiSnap.selectedGuild.guildId);
            }
          })
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        // Clickable Server ID + Region Node Tag
        Row({ space: 6 }) {
          Text(`ID: ${this.uiSnap.selectedGuild.guildId}`)
            .fontSize(10.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().textSub)
            .padding({ left: 6, right: 6, top: 2, bottom: 2 })
            .borderRadius(6)
            .backgroundColor(this.palette().surfaceAlt)
            .accessibilityText(ChannelStrings.tr('ch_guild_copy_id_hint', this.appLangCode))
            .onClick(() => {
              if (this.uiSnap !== null && this.uiSnap.selectedGuild !== null) {
                const gid: string = this.uiSnap.selectedGuild.guildId;
                this.workspaceController.copyTextToClipboard(
                  gid,
                  ChannelStrings.fmt('ch_guild_id_copied', this.appLangCode, gid)
                );
              }
            })

          Text(
            this.uiSnap.selectedGuild.regionTag.trim().length > 0
              ? this.uiSnap.selectedGuild.regionTag
              : ChannelStrings.tr('ch_guild_node_default', this.appLangCode)
          )
            .fontSize(10)
            .fontWeight(FontWeight.Bold)
            .fontColor(OOPZ_FLUORESCENT_GREEN)
            .padding({ left: 6, right: 6, top: 2, bottom: 2 })
            .borderRadius(6)
            .backgroundColor(OOPZ_FLUORESCENT_GREEN_SOFT)
            .maxLines(1)
        }
        .width('100%')
        .alignItems(VerticalAlign.Center)

        // Channel quick filter input
        Row({ space: 6 }) {
          SymbolGlyph($r('sys.symbol.magnifyingglass'))
            .fontSize(12.5)
            .fontColor([this.palette().textMuted])
            .accessibilityLevel('no')
          TextInput({
            text: this.uiSnap.sidebarSearchQuery,
            placeholder: ChannelStrings.tr('ch_search_quick_placeholder', this.appLangCode)
          })
            .height(30)
            .fontSize(11.5)
            .fontColor(this.palette().text)
            .placeholderColor(this.palette().textMuted)
            .backgroundColor('transparent')
            .padding(0)
            .layoutWeight(1)
            .onChange((val: string) => {
              this.workspaceController.setSidebarSearchQuery(val);
            })
        }
        .width('100%')
        .padding({ left: 8, right: 8 })
        .borderRadius(8)
        .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      }
      .width('100%')
      .padding({
        left: 12,
        right: 10,
        top: Math.max(10, this.topAvoidInsetVp + 4),
        bottom: 8
      })
      .border({ width: { bottom: 1 }, color: this.palette().border })
    }
  }

  @Builder
  private renderLeftContextAndConsoleColumn() {
    if (this.uiSnap !== null) {
      Column() {
        if (this.uiSnap.friendsRailSelected || this.uiSnap.selectedGuild === null) {
          Column() {
            FriendsDmSidebarView({
              selfNickname: this.selfDisplayName(),
              selfUserId: this.selfUserId(),
              searchQuery: this.uiSnap.sidebarSearchQuery,
              activeFilter: this.uiSnap.friendFilter,
              pendingRequestCount: this.pendingFriendRequestCount(),
              showAddFriendBar: this.uiSnap.showAddFriendBar,
              dmThreadsModel: this.workspaceController.dmThreadsModel,
              onCopySelfTag: () => {
                const id: string = this.selfUserId();
                this.workspaceController.copyTextToClipboard(
                  id,
                  ChannelStrings.fmt('ch_guild_id_copied', this.appLangCode, id)
                );
              },
              onOpenQuickSwitcher: () => {
                this.workspaceController.openQuickSwitcher();
              },
              onSearchQueryChange: (q: string) => {
                this.workspaceController.setSidebarSearchQuery(q);
              },
              onSelectFilter: (f: FriendFilterKind) => {
                this.workspaceController.setFriendFilter(f);
              },
              onToggleAddFriend: () => {
                this.workspaceController.toggleAddFriendBar();
              },
              onSelectDmThread: (tid: string, pid: string) => {
                this.workspaceController.openDmByThread(tid, pid).catch(() => {});
              }
            })
          }
          .width('100%')
          .layoutWeight(1)
          .padding({ top: Math.max(4, this.topAvoidInsetVp) })
        } else {
          this.renderGuildTreeHeader()

          // Flattened Text + Voice Channel Tree (MVD LazyForEach)
          List({ space: 2 }) {
            LazyForEach(
              this.workspaceController.channelTreeModel,
              (node: FlattenedChannelTreeNode) => {
                ListItem() {
                  ChannelTreeRowDelegate({
                    node: node,
                    onToggleSectionHeader: (kind: ChannelTreeRowKind, sectionChannelId: string) => {
                      this.workspaceController.toggleTreeSectionHeader(kind, sectionChannelId);
                    },
                    onCreateChannelInKind: (kind: string) => {
                      this.workspaceController.openCreateChannelEditor(kind);
                    },
                    onSelectTextChannel: (cid: string) => {
                      this.workspaceController.selectTextChannel(cid);
                    },
                    onToggleVoiceCollapsed: (cid: string) => {
                      this.workspaceController.toggleVoiceChannelCollapsed(cid);
                    },
                    onJoinOrOpenVoiceStage: (cid: string) => {
                      if (this.uiSnap !== null && this.uiSnap.selectedGuild !== null) {
                        this.workspaceController.joinOrOpenVoiceStage(this.uiSnap.selectedGuild.guildId, cid).catch(() => {});
                      }
                    },
                    onOpenChannelMenu: (cid: string, isVoice: boolean) => {
                      this.workspaceController.openChannelOptionsMenu(cid, isVoice);
                    },
                    onOpenMemberMenu: (uid: string, vChId: string) => {
                      this.workspaceController.openMemberContextMenu(uid, vChId);
                    },
                    onWatchLiveMember: (uid: string, vChId: string) => {
                      if (this.uiSnap !== null && this.uiSnap.selectedGuild !== null) {
                        this.workspaceController.watchLiveMemberStream(
                          this.uiSnap.selectedGuild.guildId,
                          vChId,
                          uid
                        ).catch(() => {});
                      }
                    }
                  })
                }
              },
              (node: FlattenedChannelTreeNode) => channelTreeNodeRenderKey(node)
            )
          }
          .width('100%')
          .layoutWeight(1)
          .padding({ left: 8, right: 8, top: 6, bottom: 6 })
          .scrollBar(BarState.Off)
          .edgeEffect(EdgeEffect.Spring)
          .cachedCount(12)
        }

        // Bottom Floating Voice Console Capsule (visible ONLY while joined or connecting to voice)
        if (this.uiSnap.voiceConnected || this.uiSnap.voiceConnecting) {
          Column() {
            VoiceConsolePod({
              regionNodeLabel: this.uiSnap.selectedGuild !== null ? this.uiSnap.selectedGuild.regionTag : '',
              voiceConnected: this.uiSnap.voiceConnected,
              voiceConnecting: this.uiSnap.voiceConnecting,
              activeChannelName: this.uiSnap.activeVoiceChannelName,
              selfMuted: this.uiSnap.voiceAudioState.selfMuted,
              selfDeafened: this.uiSnap.voiceAudioState.selfDeafened,
              pushToTalkMode: this.uiSnap.pushToTalkMode,
              pttTransmitting: this.uiSnap.pttTransmitting,
              aiDenoiseActive: this.uiSnap.aiDenoiseActive,
              statusFloatVisible: this.uiSnap.statusFloatVisible,
              screenSharingLocal: this.uiSnap.screenSharingLocal,
              showCameraButton: this.settings.showChannelCameraButton,
              cameraOnLocal: this.uiSnap.cameraOnLocal,
              recordingActive: this.uiSnap.recordingActive,
              audioRouteLabel: this.uiSnap.activeAudioRouteLabel,
              qos: this.uiSnap.qosSnapshot,
              onToggleAiDenoise: () => {
                this.workspaceController.toggleAiDenoise();
              },
              onToggleStatusFloat: () => {
                this.workspaceController.toggleStatusFloat();
              },
              onOpenLinkDetails: () => {
                this.workspaceController.setLinkDetailsOpen(true);
              },
              onOpenVoiceStage: () => {
                this.workspaceController.openActiveVoiceStage();
              },
              onHangupVoice: () => {
                this.workspaceController.leaveActiveVoice(true).catch(() => {});
              },
              onToggleScreenShare: () => {
                this.workspaceController.toggleVoiceScreenShare().catch(() => {});
              },
              onToggleCamera: () => {
                this.workspaceController.toggleVoiceCamera().catch(() => {});
              },
              onToggleLocalRecord: () => {
                this.workspaceController.toggleVoiceLocalRecording();
              },
              onCycleAudioRoute: () => {
                this.workspaceController.cycleAudioRoute();
              },
              onToggleVoiceInputMode: () => {
                this.workspaceController.togglePushToTalkMode().catch(() => {});
              },
              onPttPressChanged: (transmitting: boolean) => {
                this.workspaceController.setPttTransmitting(transmitting).catch(() => {});
              },
              onToggleMicMute: () => {
                this.workspaceController.toggleSelfMicMute().catch(() => {});
              },
              onToggleDeafen: () => {
                this.workspaceController.toggleSelfDeafen().catch(() => {});
              }
            })
          }
          .width('100%')
          .padding({ bottom: Math.max(0, this.bottomAvoidInsetVp) })
        }
      }
      .width(this.isExpandedLayout ? 256 : '100%')
      .layoutWeight(this.isExpandedLayout ? 0 : 1)
      .height('100%')
      .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
      .border({
        width: { right: this.isExpandedLayout ? 1 : 0 },
        color: effectiveGlassBorder(this.palette(), this.effectMode)
      })
    }
  }

  @Builder
  private renderMainCenterStage() {
    if (this.uiSnap !== null) {
      Column() {
        if (this.uiSnap.friendsRailSelected || this.uiSnap.selectedGuild === null) {
          FriendsDmCenterView({
            isDmChatMode: this.uiSnap.centerPaneMode === 'dm_chat' && this.uiSnap.selectedDmThread !== null,
            activeFilter: this.uiSnap.friendFilter,
            showAddFriendBar: this.uiSnap.showAddFriendBar,
            selectedDmThread: this.uiSnap.selectedDmThread,
            voiceConnected: this.uiSnap.voiceConnected,
            settingsPendingRestart: this.settingsPendingRestart,
            friendsModel: this.workspaceController.friendsModel,
            dmMessagesModel: this.workspaceController.dmMessagesModel,
            onOpenCompactSidebar: () => {
              this.workspaceController.setCompactShowSidebar(true);
            },
            onOpenSettings: () => {
              this.hostCallbacks.onOpenSettings();
            },
            onRefreshFriends: () => {
              this.hostCallbacks.onRefreshContacts();
              this.workspaceController.bootstrapNetworkData().catch(() => {});
            },
            onSendFriendRequest: (target: string, greeting: string) =>
              this.hostCallbacks.onSendFriendRequest(target, greeting),
            onRespondFriendRequest: (reqId: string, accept: boolean) => {
              this.hostCallbacks.onRespondFriendRequest(reqId, accept);
            },
            onOpenDmWithFriend: (uid: string) => {
              this.workspaceController.openDmWithUser(uid).catch(() => {});
            },
            onPullFriendToVoice: (uid: string) => {
              this.workspaceController.pullFriendToActiveVoice(uid).catch(() => {});
            },
            onStartDirectCall: (uid: string, name: string, callType: CallType) => {
              this.hostCallbacks.onStartDirectCall(uid, name, callType);
            },
            onToggleIntimate: (uid: string, nextIntimate: boolean) => {
              this.hostCallbacks.onToggleIntimateContact(uid, nextIntimate).catch(() => {});
            },
            onToggleBlocked: (uid: string, nextBlocked: boolean) => {
              this.hostCallbacks.onToggleBlockedContact(uid, nextBlocked).catch(() => {});
            },
            onSendDmText: (content: string, asVoiceInvite: boolean) => {
              this.workspaceController.sendActiveDmMessage(content, asVoiceInvite).catch(() => {});
            },
            onJoinInviteVoice: (gid: string, cid: string) => {
              this.workspaceController.joinOrOpenVoiceStage(gid, cid).catch(() => {});
            }
          })
        } else if (this.uiSnap.centerPaneMode === 'voice_stage') {
          VoiceChannelStageView({
            guildName: this.uiSnap.activeVoiceGuildName,
            channelName: this.uiSnap.activeVoiceChannelName,
            roomHandle: this.uiSnap.voiceRoomHandle,
            mirrorLocalCamera: this.settings.mirrorLocalCamera,
            hasActiveVideoOrShare: this.uiSnap.hasActiveStageVideoOrShare,
            stageVideoParticipantId: this.uiSnap.stageVideoParticipantId,
            stageVideoTrackSid: this.uiSnap.stageVideoTrackSid,
            stageVideoIsScreenShare: this.uiSnap.stageVideoIsScreenShare,
            stageVideoIsLocalCamera: this.uiSnap.stageVideoIsLocalCamera,
            stageVideoTitle: this.uiSnap.stageVideoTitle,
            heroPrimary: this.uiSnap.stageHeroPrimary,
            heroSecondary: this.uiSnap.stageHeroSecondary,
            memberCount: this.uiSnap.stageMemberCount,
            lastTextChannelName: this.uiSnap.lastTextChannelName,
            sideChatVisible: this.uiSnap.voiceSideChatVisible,
            allMembersOpen: this.uiSnap.voiceAllMembersOpen,
            settingsPendingRestart: this.settingsPendingRestart,
            stageMembersModel: this.workspaceController.voiceStageMembersModel,
            drawerMembersModel: this.workspaceController.drawerMembersModel,
            voiceSideChatModel: this.workspaceController.voiceSideChatModel,
            onOpenCompactSidebar: () => {
              this.workspaceController.setCompactShowSidebar(true);
            },
            onOpenSettings: () => {
              this.hostCallbacks.onOpenSettings();
            },
            onBackToLastTextChannel: () => {
              this.workspaceController.returnFromVoiceStageToLastTextChannel();
            },
            onToggleAllMembersDrawer: (open: boolean) => {
              this.workspaceController.setVoiceAllMembersOpen(open);
            },
            onToggleSideChat: () => {
              this.workspaceController.toggleVoiceSideChat();
            },
            onPostInviteToTextChannel: () => {
              this.workspaceController.postVoiceInviteToTextChannel().catch(() => {});
            },
            onSelectFocusMember: (uid: string) => {
              this.workspaceController.selectStageFocusMember(uid);
            },
            onStopWatchingStream: () => {
              this.workspaceController.stopWatchingStageStream();
            },
            onOpenMemberMenu: (uid: string) => {
              if (this.uiSnap !== null) {
                this.workspaceController.openMemberContextMenu(uid, this.uiSnap.activeVoiceChannelId);
              }
            },
            onSendSideChatMessage: (content: string) => {
              this.workspaceController.sendVoiceSideChatMessage(content).catch(() => {});
            }
          })
        } else {
          TextChannelStageView({
            channel: this.uiSnap.selectedTextChannel,
            rosterVisible: this.uiSnap.rosterVisible,
            voiceConnected: this.uiSnap.voiceConnected,
            replyDraft: this.uiSnap.replyDraft,
            overlayMode: this.uiSnap.textOverlayMode,
            searchKeyword: this.uiSnap.textSearchKeyword,
            overlayLoading: this.uiSnap.textOverlayLoading,
            settingsPendingRestart: this.settingsPendingRestart,
            messagesModel: this.workspaceController.textMessagesModel,
            overlayMessagesModel: this.workspaceController.overlayMessagesModel,
            rosterModel: this.workspaceController.memberRosterModel,
            onOpenCompactSidebar: () => {
              this.workspaceController.setCompactShowSidebar(true);
            },
            onOpenSettings: () => {
              this.hostCallbacks.onOpenSettings();
            },
            onOpenSearch: () => {
              this.workspaceController.openChannelSearchOverlay();
            },
            onOpenPins: () => {
              this.workspaceController.openPinnedMessagesOverlay().catch(() => {});
            },
            onCloseOverlay: () => {
              this.workspaceController.closeTextOverlay();
            },
            onRunSearch: (keyword: string) => {
              this.workspaceController.runChannelMessageSearch(keyword).catch(() => {});
            },
            onCreateInvite: () => {
              if (this.uiSnap !== null && this.uiSnap.selectedGuild !== null) {
                const cid: string = this.uiSnap.selectedTextChannel !== null ? this.uiSnap.selectedTextChannel.channelId : '';
                this.workspaceController.createAndCopyServerInvite(this.uiSnap.selectedGuild.guildId, cid).catch(() => {});
              }
            },
            onToggleRoster: () => {
              this.workspaceController.toggleMemberRoster();
            },
            onSendMessage: (content: string) => {
              this.workspaceController.sendActiveTextChannelMessage(content).catch(() => {});
            },
            onPostVoiceInviteCard: () => {
              this.workspaceController.postVoiceInviteToTextChannel().catch(() => {});
            },
            onSetReplyDraft: (draft: ReplyDraftTarget | null) => {
              this.workspaceController.setReplyDraft(draft);
            },
            onToggleReaction: (mid: string, emoji: string, me: boolean) => {
              if (this.uiSnap !== null && this.uiSnap.selectedTextChannel !== null) {
                this.workspaceController.toggleMessageReaction(
                  this.uiSnap.selectedTextChannel.channelId,
                  mid,
                  emoji,
                  me
                ).catch(() => {});
              }
            },
            onTogglePin: (mid: string, nextPinned: boolean) => {
              if (this.uiSnap !== null && this.uiSnap.selectedTextChannel !== null) {
                this.workspaceController.toggleMessagePin(
                  this.uiSnap.selectedTextChannel.channelId,
                  mid,
                  nextPinned
                ).catch(() => {});
              }
            },
            onDeleteMessage: (mid: string) => {
              if (this.uiSnap !== null && this.uiSnap.selectedTextChannel !== null) {
                this.workspaceController.deleteChannelMessage(this.uiSnap.selectedTextChannel.channelId, mid).catch(() => {});
              }
            },
            onJoinInviteVoice: (gid: string, cid: string) => {
              this.workspaceController.joinOrOpenVoiceStage(gid, cid).catch(() => {});
            },
            onOpenMemberMenu: (uid: string, activeChId: string) => {
              this.workspaceController.openMemberContextMenu(uid, activeChId);
            }
          })
        }
      }
      .layoutWeight(1)
      .height('100%')
      .padding({
        top: Math.max(0, this.topAvoidInsetVp),
        bottom: Math.max(0, this.bottomAvoidInsetVp)
      })
    }
  }

  @Builder
  private renderFloatingVoiceStatusPillBody() {
    if (this.uiSnap !== null) {
      Row({ space: 8 }) {
        Row({ space: 5 }) {
          Circle({ width: 7, height: 7 })
            .fill(OOPZ_FLUORESCENT_GREEN)
            .accessibilityLevel('no')
          Text(this.uiSnap.activeVoiceChannelName)
            .fontSize(12)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .maxLines(1)
            .constraintSize({ maxWidth: 110 })
          if (this.uiSnap.qosSnapshot.rttMs > 0) {
            Text(`${Math.round(this.uiSnap.qosSnapshot.rttMs)}ms`)
              .fontSize(10.5)
              .fontColor(OOPZ_FLUORESCENT_GREEN)
          }
        }
        .accessibilityText(this.uiSnap.activeVoiceChannelName)
        .onClick(() => {
          this.workspaceController.openActiveVoiceStage();
        })

        Button() {
          ChannelMicGlyph({
            muted: this.uiSnap.voiceAudioState.selfMuted || this.uiSnap.voiceAudioState.selfDeafened,
            colorHex: '#FFFFFFFF',
            sizeVp: 14
          })
        }
        .width(28)
        .height(28)
        .borderRadius(999)
        .backgroundColor('#33FFFFFF')
        .accessibilityText(ChannelStrings.tr('ch_console_mic_mute', this.appLangCode))
        .onClick(() => {
          this.workspaceController.toggleSelfMicMute().catch(() => {});
        })

        Button() {
          ChannelHeadsetGlyph({
            deafened: this.uiSnap.voiceAudioState.selfDeafened,
            colorHex: '#FFFFFFFF',
            sizeVp: 14
          })
        }
        .width(28)
        .height(28)
        .borderRadius(999)
        .backgroundColor('#33FFFFFF')
        .accessibilityText(ChannelStrings.tr('ch_console_deafen_on', this.appLangCode))
        .onClick(() => {
          this.workspaceController.toggleSelfDeafen().catch(() => {});
        })

        Button() {
          ChannelHangupGlyph({ colorHex: '#FFFFFFFF', sizeVp: 13 })
        }
        .width(28)
        .height(28)
        .borderRadius(999)
        .backgroundColor(OOPZ_LIVE_RED)
        .accessibilityText(ChannelStrings.tr('ch_console_hangup', this.appLangCode))
        .onClick(() => {
          this.workspaceController.leaveActiveVoice(true).catch(() => {});
        })
      }
      .padding({ left: 12, right: 8, top: 6, bottom: 6 })
      .borderRadius(999)
      .backgroundColor('#E60F172A')
      .border({ width: 1, color: OOPZ_FLUORESCENT_GREEN })
    }
  }

  @Builder
  private renderFloatingVoiceStatusPill() {
    if (
      this.uiSnap !== null &&
      this.uiSnap.voiceConnected &&
      (this.uiSnap.statusFloatVisible || (!this.isExpandedLayout && !this.uiSnap.compactShowSidebar))
    ) {
      DraggableFloatingContainer({
        cardWidth: 236,
        cardHeight: 44,
        edgeMargin: 12,
        startRight: true,
        startBottom: true,
        content: () => {
          this.renderFloatingVoiceStatusPillBody();
        }
      })
    }
  }

  build() {
    Stack({ alignContent: Alignment.Center }) {
      EffectBackground({
        scene: EffectScene.FULL_WINDOW,
        input: this.effectInput
      })

      if (this.uiSnap !== null) {
        if (this.isExpandedLayout) {
          // Tablet / 2in1 3-Column Simultaneous Layout
          Row() {
            this.renderLeftGuildRail()
            this.renderLeftContextAndConsoleColumn()
            this.renderMainCenterStage()
          }
          .width('100%')
          .height('100%')
        } else {
          // Phone Compact Layout: Adaptive Rail+Context Sidebar vs Main Stage + Floating Voice Control Pod
          if (this.uiSnap.compactShowSidebar) {
            Row() {
              this.renderLeftGuildRail()
              this.renderLeftContextAndConsoleColumn()
            }
            .width('100%')
            .height('100%')
          } else {
            this.renderMainCenterStage()
          }
        }

        this.renderFloatingVoiceStatusPill()

        if (this.uiSnap.dndSheetOpen) {
          ChannelDndAndOptionsModal({
            targetTitle: this.uiSnap.dndTargetTitle,
            currentlyMuted: this.uiSnap.dndCurrentlyMuted,
            isChannelTarget: this.uiSnap.dndIsChannelTarget,
            channelFollowed: this.uiSnap.dndChannelFollowed,
            canEditChannel: this.uiSnap.dndCanEditChannel,
            selectedGuild: this.uiSnap.selectedGuild,
            localUserId: this.selfUserId(),
            onSelectDndMinutes: (mins: number) => {
              this.workspaceController.applyDndDuration(mins).catch(() => {});
            },
            onToggleFollowChannel: () => {
              this.workspaceController.toggleTargetChannelFollow().catch(() => {});
            },
            onEditChannel: () => {
              this.workspaceController.openEditTargetChannelEditor();
            },
            onDeleteChannel: () => {
              this.workspaceController.deleteTargetChannel().catch(() => {});
            },
            onCopyGuildInvite: () => {
              this.workspaceController.createAndCopyServerInvite(this.uiSnap!.dndTargetGuildId).catch(() => {});
              this.workspaceController.closeDndMenu();
            },
            onToggleAllowDm: (allow: boolean) => {
              this.workspaceController.toggleSelectedGuildPrivacyPref(allow, undefined).catch(() => {});
            },
            onToggleSuppressEveryone: (suppress: boolean) => {
              this.workspaceController.toggleSelectedGuildPrivacyPref(undefined, suppress).catch(() => {});
            },
            onLeaveGuild: () => {
              this.workspaceController.leaveTargetGuild(this.uiSnap!.dndTargetGuildId).catch(() => {});
            },
            onClose: () => {
              this.workspaceController.closeDndMenu();
            }
          })
        }

        if (this.uiSnap.memberMenuOpen && this.uiSnap.memberMenuTarget !== null) {
          ChannelMemberContextModal({
            member: this.uiSnap.memberMenuTarget,
            localUserId: this.selfUserId(),
            volumePct: this.uiSnap.memberMenuVolumePct,
            linearGainText: this.uiSnap.memberMenuLinearGainText,
            locallyMuted: this.uiSnap.memberMenuLocallyMuted,
            canManageRoles: this.uiSnap.memberMenuCanManageRoles,
            canKickVoice: this.uiSnap.memberMenuCanKickVoice,
            roleOptionsModel: this.workspaceController.roleOptionsModel,
            onVolumeChange: (pct: number, persist: boolean) => {
              this.workspaceController.setMemberLocalVolume(pct, persist);
            },
            onToggleLocalMute: () => {
              this.workspaceController.toggleMemberLocalMute();
            },
            onToggleRole: (rid: string, checked: boolean) => {
              this.workspaceController.toggleDraftMemberRole(rid, checked);
            },
            onSaveRoles: () => {
              this.workspaceController.saveMemberRoles().catch(() => {});
            },
            onKickFromVoice: () => {
              this.workspaceController.kickTargetMemberFromVoice().catch(() => {});
            },
            onSendDm: (uid: string) => {
              this.workspaceController.openDmWithUser(uid).catch(() => {});
            },
            onStartDirectCall: (uid: string, name: string, callType: CallType) => {
              this.hostCallbacks.onStartDirectCall(uid, name, callType);
            },
            onClose: () => {
              this.workspaceController.closeMemberContextMenu();
            }
          })
        }

        if (this.uiSnap.wizardOpen) {
          ServerTemplateWizardModal({
            activeTab: this.uiSnap.wizardTab,
            selectedTemplate: this.uiSnap.selectedTemplate,
            busy: this.uiSnap.wizardBusy,
            errorText: this.uiSnap.wizardError,
            templateCardsModel: this.workspaceController.templateCardsModel,
            templatePreviewModel: this.workspaceController.templatePreviewModel,
            onSwitchTab: (tab: 'create' | 'join') => {
              this.workspaceController.setWizardTab(tab);
            },
            onSelectTemplate: (key: string) => {
              this.workspaceController.selectTemplateInWizard(key);
            },
            onCreateGuild: (name: string, region: string) => {
              this.workspaceController.submitCreateGuildFromWizard(name, region).catch(() => {});
            },
            onJoinGuild: (codeOrId: string) => {
              this.workspaceController.submitJoinGuildByInviteFromWizard(codeOrId).catch(() => {});
            },
            onClose: () => {
              this.workspaceController.closeTemplateWizard();
            }
          })
        }

        if (this.uiSnap.channelEditorOpen) {
          ChannelEditorModal({
            isEdit: this.uiSnap.channelEditorIsEdit,
            channelKind: this.uiSnap.channelEditorKind,
            initialName: this.uiSnap.channelEditorInitialName,
            initialTopic: this.uiSnap.channelEditorInitialTopic,
            initialLimit: this.uiSnap.channelEditorInitialLimit,
            initialBitrate: this.uiSnap.channelEditorInitialBitrate,
            busy: this.uiSnap.channelEditorBusy,
            onSave: (name: string, topic: string, limit: number, bitrate: number) => {
              this.workspaceController.submitChannelEditor(name, topic, limit, bitrate).catch(() => {});
            },
            onClose: () => {
              this.workspaceController.closeChannelEditor();
            }
          })
        }

        if (this.uiSnap.quickSwitcherOpen) {
          QuickSwitcherModal({
            quickSwitcherModel: this.workspaceController.quickSwitcherModel,
            onQueryChange: (q: string) => {
              this.workspaceController.updateQuickSwitcherQuery(q);
            },
            onChoose: (item: QuickSwitcherRowItem) => {
              this.workspaceController.chooseQuickSwitcherItem(item);
            },
            onClose: () => {
              this.workspaceController.closeQuickSwitcher();
            }
          })
        }

        if (this.uiSnap.linkDetailsOpen) {
          VoiceLinkTelemetryModal({
            qos: this.uiSnap.qosSnapshot,
            onClose: () => {
              this.workspaceController.setLinkDetailsOpen(false);
            }
          })
        }
      }
    }
    .id('cohavora_channel_root_screen')
    .width('100%')
    .height('100%')
  }
}
