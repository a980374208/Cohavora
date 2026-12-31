// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppStrings,
  AppearanceMode,
  CallType,
  DND_DURATION_15_MINUTES,
  DND_DURATION_1_HOUR_MINUTES,
  DND_DURATION_24_HOURS_MINUTES,
  DND_DURATION_8_HOURS_MINUTES,
  DND_DURATION_OFF_MINUTES,
  DND_DURATION_UNTIL_TURNED_OFF,
  GuildMember,
  GuildSnapshot,
  GuildTemplateItem,
  QosMetricsSnapshot,
  createEmptyQosSnapshot,
  resolveChannelMediaUrl
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_IS_EXPANDED_LAYOUT_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraCard,
  CohavoraOutlineButton,
  CohavoraPalette,
  CohavoraPrimaryButton,
  CohavoraSwitchRow,
  paletteForMode
} from 'core_designsystem';
import {
  QuickSwitcherLazyModel,
  RoleOptionsLazyModel,
  TemplateCardsLazyModel,
  TemplatePreviewLazyModel
} from '../ChannelLazyModels';
import { ChannelStrings } from '../ChannelStrings';
import {
  OOPZ_FLUORESCENT_GREEN,
  OOPZ_FLUORESCENT_GREEN_SOFT,
  OOPZ_LIVE_RED,
  QuickSwitcherRowItem,
  RoleOptionRowItem,
  TemplateCardRowItem,
  TemplatePreviewRowItem,
  quickSwitcherRowRenderKey,
  roleOptionRowRenderKey,
  templateCardRenderKey,
  templatePreviewRowRenderKey
} from '../ChannelTypes';
import {
  QuickSwitcherRowDelegate,
  RoleOptionRowDelegate,
  TemplateCardDelegate,
  TemplatePreviewRowDelegate
} from '../delegates/ChannelModalDelegates';

/**
 * 5-Tier Do Not Disturb (15m / 1h / 8h / 24h / Until manually turned off) + Server / Channel Actions Modal.
 */
@Component
export struct ChannelDndAndOptionsModal {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop targetTitle: string = '';
  @Prop currentlyMuted: boolean = false;
  @Prop isChannelTarget: boolean = false;
  @Prop channelFollowed: boolean = false;
  @Prop canEditChannel: boolean = false;
  @Prop selectedGuild: GuildSnapshot | null = null;
  @Prop localUserId: string = '';

  onSelectDndMinutes: (minutes: number) => void = (_m: number) => {};
  onToggleFollowChannel: () => void = () => {};
  onEditChannel: () => void = () => {};
  onDeleteChannel: () => void = () => {};
  onCopyGuildInvite: () => void = () => {};
  onToggleAllowDm: (allow: boolean) => void = (_a: boolean) => {};
  onToggleSuppressEveryone: (suppress: boolean) => void = (_s: boolean) => {};
  onLeaveGuild: () => void = () => {};
  onClose: () => void = () => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  @Builder
  private renderDndRow(labelKey: string, minutes: number, highlight: boolean = false) {
    Button(ChannelStrings.tr(labelKey, this.appLangCode))
      .width('100%')
      .height(38)
      .fontSize(13)
      .fontWeight(FontWeight.Medium)
      .fontColor(highlight ? OOPZ_FLUORESCENT_GREEN : this.palette().text)
      .backgroundColor(highlight ? OOPZ_FLUORESCENT_GREEN_SOFT : this.palette().surfaceAlt)
      .borderRadius(10)
      .onClick(() => {
        this.onSelectDndMinutes(minutes);
      })
  }

  build() {
    Column() {
      Column() {
        CohavoraCard({ cardPadding: 18, cardRadius: 20 }) {
          Column({ space: 8 }) {
            Row() {
              Text(ChannelStrings.fmt('ch_dnd_sheet_title', this.appLangCode, this.targetTitle))
                .fontSize(15.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)

              Button() {
                SymbolGlyph($r('sys.symbol.xmark'))
                  .fontSize(14)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .width(28)
              .height(28)
              .borderRadius(8)
              .backgroundColor(this.palette().surfaceAlt)
              .accessibilityText(AppStrings.get('action_close'))
              .onClick(() => {
                this.onClose();
              })
            }
            .width('100%')

            if (this.currentlyMuted) {
              this.renderDndRow('ch_dnd_turn_off', DND_DURATION_OFF_MINUTES, true)
            }
            this.renderDndRow('ch_dnd_15m', DND_DURATION_15_MINUTES)
            this.renderDndRow('ch_dnd_1h', DND_DURATION_1_HOUR_MINUTES)
            this.renderDndRow('ch_dnd_8h', DND_DURATION_8_HOURS_MINUTES)
            this.renderDndRow('ch_dnd_24h', DND_DURATION_24_HOURS_MINUTES)
            this.renderDndRow('ch_dnd_indefinite', DND_DURATION_UNTIL_TURNED_OFF)

            Divider().color(this.palette().border)

            if (this.isChannelTarget) {
              Button(
                ChannelStrings.tr(
                  this.channelFollowed ? 'ch_channel_follow_off' : 'ch_channel_follow_on',
                  this.appLangCode
                )
              )
                .width('100%')
                .height(36)
                .fontSize(13)
                .fontColor(this.palette().text)
                .backgroundColor(this.palette().surfaceAlt)
                .borderRadius(10)
                .onClick(() => {
                  this.onToggleFollowChannel();
                })

              if (this.canEditChannel) {
                Button(ChannelStrings.tr('ch_channel_edit_btn', this.appLangCode))
                  .width('100%')
                  .height(36)
                  .fontSize(13)
                  .fontColor(this.palette().text)
                  .backgroundColor(this.palette().surfaceAlt)
                  .borderRadius(10)
                  .onClick(() => {
                    this.onEditChannel();
                  })

                Button(ChannelStrings.tr('ch_channel_delete_btn', this.appLangCode))
                  .width('100%')
                  .height(36)
                  .fontSize(13)
                  .fontColor(this.palette().danger)
                  .backgroundColor(this.palette().dangerSoft)
                  .borderRadius(10)
                  .onClick(() => {
                    this.onDeleteChannel();
                  })
              }
            } else if (this.selectedGuild !== null) {
              Button(ChannelStrings.tr('ch_guild_create_invite_btn', this.appLangCode))
                .width('100%')
                .height(36)
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor('#FF052E16')
                .backgroundColor(OOPZ_FLUORESCENT_GREEN)
                .borderRadius(10)
                .onClick(() => {
                  this.onCopyGuildInvite();
                })

              CohavoraSwitchRow({
                title: ChannelStrings.tr('ch_guild_allow_dm_toggle', this.appLangCode),
                subtitle: '',
                isOn: this.selectedGuild.allowDirectMessages,
                onToggle: (v: boolean) => {
                  this.onToggleAllowDm(v);
                }
              })

              CohavoraSwitchRow({
                title: ChannelStrings.tr('ch_guild_suppress_everyone_toggle', this.appLangCode),
                subtitle: '',
                isOn: this.selectedGuild.suppressEveryone,
                onToggle: (v: boolean) => {
                  this.onToggleSuppressEveryone(v);
                }
              })

              if (this.selectedGuild.ownerUserId !== this.localUserId) {
                Button(ChannelStrings.tr('ch_guild_leave_btn', this.appLangCode))
                  .width('100%')
                  .height(36)
                  .fontSize(13)
                  .fontColor(this.palette().danger)
                  .backgroundColor(this.palette().dangerSoft)
                  .borderRadius(10)
                  .onClick(() => {
                    this.onLeaveGuild();
                  })
              }
            }
          }
          .width('100%')
        }
      }
      .width('92%')
      .constraintSize({ maxWidth: 420 })
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .backgroundColor('#88000000')
  }
}

/**
 * Member Context Menu:
 * - 0% to 200% per-user local audio volume slider + linear gain readout + local mute toggle
 * - Role management list (MVD LazyForEach)
 * - Kick from voice channel
 * - Quick DM & 1v1 Call actions
 */
@Component
export struct ChannelMemberContextModal {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop member: GuildMember | null = null;
  @Prop localUserId: string = '';
  @Prop volumePct: number = 100;
  @Prop linearGainText: string = '1.00';
  @Prop locallyMuted: boolean = false;
  @Prop canManageRoles: boolean = false;
  @Prop canKickVoice: boolean = false;

  roleOptionsModel: RoleOptionsLazyModel = new RoleOptionsLazyModel();

  onVolumeChange: (pct: number, persist: boolean) => void = (_p: number, _persist: boolean) => {};
  onToggleLocalMute: () => void = () => {};
  onToggleRole: (roleId: string, nextChecked: boolean) => void = (_r: string, _c: boolean) => {};
  onSaveRoles: () => void = () => {};
  onKickFromVoice: () => void = () => {};
  onSendDm: (userId: string) => void = (_u: string) => {};
  onStartDirectCall: (userId: string, name: string, callType: CallType) => void =
    (_u: string, _n: string, _t: CallType) => {};
  onClose: () => void = () => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    if (this.member !== null) {
      Column() {
        Column() {
          CohavoraCard({ cardPadding: 18, cardRadius: 20 }) {
            Column({ space: 10 }) {
              Row({ space: 10 }) {
                AvatarCircle({
                  displayName: this.member.nickname.trim().length > 0 ? this.member.nickname : this.member.userId,
                  imageUrl: resolveChannelMediaUrl(this.member.avatarUrl ?? ''),
                  sizeVp: 44,
                  highlighted: this.member.online
                })
                Column({ space: 2 }) {
                  Text(this.member.nickname.trim().length > 0 ? this.member.nickname : this.member.userId)
                    .fontSize(16)
                    .fontWeight(FontWeight.Bold)
                    .fontColor(this.palette().text)
                  Text(`ID: ${this.member.userId}`)
                    .fontSize(11)
                    .fontColor(this.palette().textMuted)
                }
                .layoutWeight(1)
                .alignItems(HorizontalAlign.Start)

                Button() {
                  SymbolGlyph($r('sys.symbol.xmark'))
                    .fontSize(14)
                    .fontColor([this.palette().textSub])
                    .accessibilityLevel('no')
                }
                .width(28)
                .height(28)
                .borderRadius(8)
                .backgroundColor(this.palette().surfaceAlt)
                .accessibilityText(AppStrings.get('action_close'))
                .onClick(() => {
                  this.onClose();
                })
              }
              .width('100%')

              if (this.member.userId !== this.localUserId) {
                Row({ space: 6 }) {
                  Button(ChannelStrings.tr('ch_friend_action_dm', this.appLangCode))
                    .height(30)
                    .fontSize(11.5)
                    .fontWeight(FontWeight.Bold)
                    .fontColor('#FF052E16')
                    .backgroundColor(OOPZ_FLUORESCENT_GREEN)
                    .borderRadius(999)
                    .layoutWeight(1)
                    .onClick(() => {
                      if (this.member !== null) {
                        const uid: string = this.member.userId;
                        this.onClose();
                        this.onSendDm(uid);
                      }
                    })

                  Button(ChannelStrings.tr('ch_friend_action_voice_call', this.appLangCode))
                    .height(30)
                    .fontSize(11.5)
                    .fontColor(this.palette().accent)
                    .backgroundColor(this.palette().accentSoft)
                    .borderRadius(999)
                    .layoutWeight(1)
                    .onClick(() => {
                      if (this.member !== null) {
                        const uid: string = this.member.userId;
                        const name: string = this.member.nickname;
                        this.onClose();
                        this.onStartDirectCall(uid, name, CallType.AUDIO);
                      }
                    })

                  Button(ChannelStrings.tr('ch_friend_action_video_call', this.appLangCode))
                    .height(30)
                    .fontSize(11.5)
                    .fontColor(this.palette().text)
                    .backgroundColor(this.palette().surfaceAlt)
                    .borderRadius(999)
                    .layoutWeight(1)
                    .onClick(() => {
                      if (this.member !== null) {
                        const uid: string = this.member.userId;
                        const name: string = this.member.nickname;
                        this.onClose();
                        this.onStartDirectCall(uid, name, CallType.VIDEO);
                      }
                    })
                }
                .width('100%')

                Divider().color(this.palette().border)

                // 0% - 200% Per-User Local Volume Slider
                Column({ space: 4 }) {
                  Row() {
                    Text(ChannelStrings.tr('ch_member_volume_label', this.appLangCode))
                      .fontSize(12.5)
                      .fontWeight(FontWeight.Bold)
                      .fontColor(this.palette().text)
                      .layoutWeight(1)

                    Text(
                      ChannelStrings.fmt(
                        'ch_member_volume_gain_fmt',
                        this.appLangCode,
                        this.volumePct,
                        this.linearGainText
                      )
                    )
                      .fontSize(11.5)
                      .fontWeight(FontWeight.Bold)
                      .fontColor(OOPZ_FLUORESCENT_GREEN)
                  }
                  .width('100%')

                  Row({ space: 8 }) {
                    Slider({
                      value: this.volumePct,
                      min: 0,
                      max: 200,
                      step: 1,
                      style: SliderStyle.OutSet
                    })
                      .layoutWeight(1)
                      .selectedColor(OOPZ_FLUORESCENT_GREEN)
                      .trackColor(this.palette().surfaceAlt)
                      .blockColor(OOPZ_FLUORESCENT_GREEN)
                      .accessibilityText(ChannelStrings.tr('ch_member_volume_label', this.appLangCode))
                      .onChange((val: number, mode: SliderChangeMode) => {
                        const shouldPersist: boolean =
                          mode === SliderChangeMode.End || mode === SliderChangeMode.Click;
                        this.onVolumeChange(val, shouldPersist);
                      })

                    Button(ChannelStrings.tr('ch_member_volume_reset', this.appLangCode))
                      .height(26)
                      .fontSize(10.5)
                      .fontColor(this.palette().textSub)
                      .backgroundColor(this.palette().surfaceAlt)
                      .borderRadius(8)
                      .padding({ left: 8, right: 8 })
                      .onClick(() => {
                        this.onVolumeChange(100, true);
                      })
                  }
                  .width('100%')

                  CohavoraSwitchRow({
                    title: ChannelStrings.tr('ch_member_local_mute_toggle', this.appLangCode),
                    subtitle: '',
                    isOn: this.locallyMuted,
                    onToggle: (_v: boolean) => {
                      this.onToggleLocalMute();
                    }
                  })
                }
                .width('100%')
              }

              if (this.canManageRoles) {
                Divider().color(this.palette().border)

                Text(ChannelStrings.tr('ch_member_roles_title', this.appLangCode))
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().text)
                  .width('100%')

                List({ space: 6 }) {
                  LazyForEach(
                    this.roleOptionsModel,
                    (rItem: RoleOptionRowItem) => {
                      ListItem() {
                        RoleOptionRowDelegate({
                          item: rItem,
                          onToggleRole: (rid: string, nextChecked: boolean) => {
                            this.onToggleRole(rid, nextChecked);
                          }
                        })
                      }
                    },
                    (rItem: RoleOptionRowItem) => roleOptionRowRenderKey(rItem)
                  )
                }
                .width('100%')
                .constraintSize({ maxHeight: 150 })
                .scrollBar(BarState.Off)

                CohavoraPrimaryButton({
                  label: ChannelStrings.tr('ch_member_roles_save', this.appLangCode),
                  onAction: () => {
                    this.onSaveRoles();
                  }
                })
              }

              if (this.canKickVoice) {
                Button(ChannelStrings.tr('ch_member_kick_voice', this.appLangCode))
                  .width('100%')
                  .height(36)
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor('#FFFFFFFF')
                  .backgroundColor(OOPZ_LIVE_RED)
                  .borderRadius(10)
                  .onClick(() => {
                    this.onKickFromVoice();
                  })
              }
            }
            .width('100%')
          }
        }
        .width('92%')
        .constraintSize({ maxWidth: 440 })
      }
      .width('100%')
      .height('100%')
      .justifyContent(FlexAlign.Center)
      .backgroundColor('#88000000')
    }
  }
}

/**
 * Dual-Column "Choose Server Template" Wizard Modal reading C++ NAPI guildBuildTemplatesCatalogJson
 * to preview all 6 built-in server templates' text channels, voice channels, and 3 management roles,
 * plus Invite Code / 8-digit Server ID joining.
 */
@Component
export struct ServerTemplateWizardModal {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(COHAVORA_IS_EXPANDED_LAYOUT_KEY) isExpandedLayout: boolean = false;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop activeTab: 'create' | 'join' = 'create';
  @Prop selectedTemplate: GuildTemplateItem | null = null;
  @Prop busy: boolean = false;
  @Prop errorText: string = '';

  templateCardsModel: TemplateCardsLazyModel = new TemplateCardsLazyModel();
  templatePreviewModel: TemplatePreviewLazyModel = new TemplatePreviewLazyModel();

  @State private serverNameDraft: string = '';
  @State private regionDraft: string = 'cn-east-lowlatency';
  @State private joinCodeDraft: string = '';

  onSwitchTab: (tab: 'create' | 'join') => void = (_t: 'create' | 'join') => {};
  onSelectTemplate: (key: string) => void = (_k: string) => {};
  onCreateGuild: (name: string, regionTag: string) => void = (_n: string, _r: string) => {};
  onJoinGuild: (codeOrId: string) => void = (_c: string) => {};
  onClose: () => void = () => {};

  aboutToAppear(): void {
    if (this.serverNameDraft.length === 0 && this.selectedTemplate !== null) {
      this.serverNameDraft = this.selectedTemplate.name;
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  @Builder
  private renderTemplateSelectorLeftCol() {
    Column({ space: 8 }) {
      Text(ChannelStrings.tr('ch_wizard_templates_header', this.appLangCode))
        .fontSize(12)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().textMuted)
        .width('100%')

      List({ space: 6 }) {
        LazyForEach(
          this.templateCardsModel,
          (tCard: TemplateCardRowItem) => {
            ListItem() {
              TemplateCardDelegate({
                item: tCard,
                onSelectTemplate: (key: string) => {
                  this.onSelectTemplate(key);
                }
              })
            }
          },
          (tCard: TemplateCardRowItem) => templateCardRenderKey(tCard)
        )
      }
      .width('100%')
      .constraintSize({ maxHeight: this.isExpandedLayout ? 310 : 185 })
      .scrollBar(BarState.Off)
    }
    .width('100%')
  }

  @Builder
  private renderTemplateBlueprintRightCol() {
    Column({ space: 8 }) {
      Text(ChannelStrings.tr('ch_wizard_server_name_label', this.appLangCode))
        .fontSize(12)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().textSub)
        .width('100%')

      TextInput({
        text: this.serverNameDraft,
        placeholder: ChannelStrings.tr('ch_wizard_server_name_placeholder', this.appLangCode)
      })
        .width('100%')
        .height(38)
        .fontSize(13.5)
        .borderRadius(10)
        .backgroundColor(this.palette().surfaceAlt)
        .fontColor(this.palette().text)
        .onChange((val: string) => {
          this.serverNameDraft = val;
        })

      Row({ space: 6 }) {
        Text(ChannelStrings.tr('ch_wizard_region_label', this.appLangCode))
          .fontSize(11.5)
          .fontColor(this.palette().textMuted)
        Button('CN-East')
          .height(24)
          .fontSize(10.5)
          .fontColor(this.regionDraft === 'cn-east-lowlatency' ? '#FF052E16' : this.palette().textSub)
          .backgroundColor(
            this.regionDraft === 'cn-east-lowlatency' ? OOPZ_FLUORESCENT_GREEN : this.palette().surfaceAlt
          )
          .borderRadius(6)
          .onClick(() => {
            this.regionDraft = 'cn-east-lowlatency';
          })
        Button('CN-North')
          .height(24)
          .fontSize(10.5)
          .fontColor(this.regionDraft === 'cn-north-bgp' ? '#FF052E16' : this.palette().textSub)
          .backgroundColor(
            this.regionDraft === 'cn-north-bgp' ? OOPZ_FLUORESCENT_GREEN : this.palette().surfaceAlt
          )
          .borderRadius(6)
          .onClick(() => {
            this.regionDraft = 'cn-north-bgp';
          })
        Button('Global')
          .height(24)
          .fontSize(10.5)
          .fontColor(this.regionDraft === 'global-anycast' ? '#FF052E16' : this.palette().textSub)
          .backgroundColor(
            this.regionDraft === 'global-anycast' ? OOPZ_FLUORESCENT_GREEN : this.palette().surfaceAlt
          )
          .borderRadius(6)
          .onClick(() => {
            this.regionDraft = 'global-anycast';
          })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      Text(ChannelStrings.tr('ch_wizard_preview_header', this.appLangCode))
        .fontSize(12)
        .fontWeight(FontWeight.Bold)
        .fontColor(OOPZ_FLUORESCENT_GREEN)
        .width('100%')

      List({ space: 5 }) {
        LazyForEach(
          this.templatePreviewModel,
          (pRow: TemplatePreviewRowItem) => {
            ListItem() {
              TemplatePreviewRowDelegate({ item: pRow })
            }
          },
          (pRow: TemplatePreviewRowItem) => templatePreviewRowRenderKey(pRow)
        )
      }
      .width('100%')
      .constraintSize({ maxHeight: this.isExpandedLayout ? 205 : 150 })
      .scrollBar(BarState.Off)

      CohavoraPrimaryButton({
        label: ChannelStrings.tr('ch_wizard_create_submit', this.appLangCode),
        loading: this.busy,
        enabledState: !this.busy && (this.serverNameDraft.trim().length > 0 || this.selectedTemplate !== null),
        onAction: () => {
          const finalName: string = this.serverNameDraft.trim().length > 0
            ? this.serverNameDraft.trim()
            : (this.selectedTemplate !== null ? this.selectedTemplate.name : 'Cohavora Server');
          this.onCreateGuild(finalName, this.regionDraft);
        }
      })
    }
    .width('100%')
  }

  build() {
    Column() {
      Column() {
        CohavoraCard({ cardPadding: 18, cardRadius: 22 }) {
          Column({ space: 12 }) {
            Row() {
              Text(ChannelStrings.tr('ch_wizard_title', this.appLangCode))
                .fontSize(17)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)

              Button() {
                SymbolGlyph($r('sys.symbol.xmark'))
                  .fontSize(15)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .width(30)
              .height(30)
              .borderRadius(8)
              .backgroundColor(this.palette().surfaceAlt)
              .accessibilityText(AppStrings.get('action_close'))
              .onClick(() => {
                this.onClose();
              })
            }
            .width('100%')

            // Mode Tabs: Create from Template vs Join by Invite / 8-digit Server ID
            Row({ space: 8 }) {
              Button(ChannelStrings.tr('ch_wizard_tab_create', this.appLangCode))
                .height(34)
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.activeTab === 'create' ? '#FF052E16' : this.palette().textSub)
                .backgroundColor(this.activeTab === 'create' ? OOPZ_FLUORESCENT_GREEN : this.palette().surfaceAlt)
                .borderRadius(10)
                .layoutWeight(1)
                .onClick(() => {
                  this.onSwitchTab('create');
                })

              Button(ChannelStrings.tr('ch_wizard_tab_join', this.appLangCode))
                .height(34)
                .fontSize(12.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.activeTab === 'join' ? '#FF052E16' : this.palette().textSub)
                .backgroundColor(this.activeTab === 'join' ? OOPZ_FLUORESCENT_GREEN : this.palette().surfaceAlt)
                .borderRadius(10)
                .layoutWeight(1)
                .onClick(() => {
                  this.onSwitchTab('join');
                })
            }
            .width('100%')

            if (this.errorText.length > 0) {
              Text(this.errorText)
                .fontSize(12)
                .fontColor(this.palette().danger)
                .width('100%')
            }

            if (this.activeTab === 'join') {
              Column({ space: 10 }) {
                Text(ChannelStrings.tr('ch_wizard_join_label', this.appLangCode))
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(this.palette().textSub)
                  .width('100%')

                TextInput({
                  text: this.joinCodeDraft,
                  placeholder: ChannelStrings.tr('ch_wizard_join_placeholder', this.appLangCode)
                })
                  .width('100%')
                  .height(42)
                  .fontSize(14)
                  .borderRadius(10)
                  .backgroundColor(this.palette().surfaceAlt)
                  .fontColor(this.palette().text)
                  .onChange((val: string) => {
                    this.joinCodeDraft = val;
                  })

                CohavoraPrimaryButton({
                  label: ChannelStrings.tr('ch_wizard_join_submit', this.appLangCode),
                  loading: this.busy,
                  enabledState: !this.busy && this.joinCodeDraft.trim().length > 0,
                  onAction: () => {
                    this.onJoinGuild(this.joinCodeDraft.trim());
                  }
                })
              }
              .width('100%')
            } else if (this.isExpandedLayout) {
              // Dual-Column Live Template Selector & Real-Time Blueprint Preview
              Row({ space: 14 }) {
                Column() {
                  this.renderTemplateSelectorLeftCol()
                }
                .width('44%')

                Column() {
                  this.renderTemplateBlueprintRightCol()
                }
                .layoutWeight(1)
              }
              .width('100%')
              .alignItems(VerticalAlign.Top)
            } else {
              Column({ space: 10 }) {
                this.renderTemplateSelectorLeftCol()
                this.renderTemplateBlueprintRightCol()
              }
              .width('100%')
            }
          }
          .width('100%')
        }
      }
      .width('94%')
      .constraintSize({ maxWidth: 760 })
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .backgroundColor('#88000000')
  }
}

@Component
export struct ChannelEditorModal {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop isEdit: boolean = false;
  @Prop channelKind: string = 'text';
  @Prop initialName: string = '';
  @Prop initialTopic: string = '';
  @Prop initialLimit: number = 0;
  @Prop initialBitrate: number = 64;
  @Prop initialExposeVoicePresence: boolean = false;
  @Prop busy: boolean = false;

  @State private nameDraft: string = '';
  @State private topicDraft: string = '';
  @State private limitDraft: number = 50;
  @State private bitrateDraft: number = 96;
  @State private exposeVoicePresenceDraft: boolean = false;

  onSave: (
    name: string,
    topic: string,
    userLimit: number,
    bitrateKbps: number,
    exposeVoicePresence?: boolean
  ) => void = (_n: string, _t: string, _l: number, _b: number, _e?: boolean) => {};
  onClose: () => void = () => {};

  aboutToAppear(): void {
    this.nameDraft = this.initialName;
    this.topicDraft = this.initialTopic;
    this.limitDraft = this.initialLimit;
    this.bitrateDraft = this.initialBitrate > 0 ? this.initialBitrate : 64;
    this.exposeVoicePresenceDraft = this.initialExposeVoicePresence;
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Column() {
      Column() {
        CohavoraCard({ cardPadding: 18, cardRadius: 20 }) {
          Column({ space: 10 }) {
            Text(
              ChannelStrings.tr(
                this.isEdit ? 'ch_editor_edit_title' : 'ch_editor_create_title',
                this.appLangCode
              )
            )
              .fontSize(16)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.palette().text)
              .width('100%')

            Text(
              ChannelStrings.tr(
                this.channelKind === 'voice' ? 'ch_editor_kind_voice' : 'ch_editor_kind_text',
                this.appLangCode
              )
            )
              .fontSize(12)
              .fontColor(OOPZ_FLUORESCENT_GREEN)
              .width('100%')

            TextInput({
              text: this.nameDraft,
              placeholder: ChannelStrings.tr('ch_editor_name_placeholder', this.appLangCode)
            })
              .width('100%')
              .height(38)
              .borderRadius(10)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.nameDraft = val;
              })

            TextInput({
              text: this.topicDraft,
              placeholder: ChannelStrings.tr('ch_editor_topic_placeholder', this.appLangCode)
            })
              .width('100%')
              .height(38)
              .borderRadius(10)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.topicDraft = val;
              })

            if (this.channelKind === 'voice') {
              Row() {
                Text(ChannelStrings.tr('ch_editor_limit_label', this.appLangCode))
                  .fontSize(12)
                  .fontColor(this.palette().textSub)
                  .layoutWeight(1)
                Text(`${this.limitDraft}`)
                  .fontSize(12)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(OOPZ_FLUORESCENT_GREEN)
              }
              .width('100%')

              Slider({
                value: this.limitDraft,
                min: 0,
                max: 99,
                step: 1
              })
                .width('100%')
                .selectedColor(OOPZ_FLUORESCENT_GREEN)
                .accessibilityText(ChannelStrings.tr('ch_editor_limit_label', this.appLangCode))
                .onChange((val: number) => {
                  this.limitDraft = Math.round(val);
                })

              Row() {
                Text(ChannelStrings.tr('ch_editor_bitrate_label', this.appLangCode))
                  .fontSize(12)
                  .fontColor(this.palette().textSub)
                  .layoutWeight(1)
                Text(`${this.bitrateDraft} kbps`)
                  .fontSize(12)
                  .fontWeight(FontWeight.Bold)
                  .fontColor(OOPZ_FLUORESCENT_GREEN)
              }
              .width('100%')

              Slider({
                value: this.bitrateDraft,
                min: 32,
                max: 128,
                step: 16
              })
                .width('100%')
                .selectedColor(OOPZ_FLUORESCENT_GREEN)
                .accessibilityText(ChannelStrings.tr('ch_editor_bitrate_label', this.appLangCode))
                .onChange((val: number) => {
                  this.bitrateDraft = Math.round(val);
                })

              CohavoraSwitchRow({
                title: ChannelStrings.exposeVoicePresenceTitle(this.appLangCode),
                subtitle: ChannelStrings.exposeVoicePresenceSubtitle(this.appLangCode),
                isOn: this.exposeVoicePresenceDraft,
                switchTag: 'ch_editor_expose_voice_presence_toggle',
                onToggle: (v: boolean) => {
                  this.exposeVoicePresenceDraft = v;
                }
              })
            }

            Row({ space: 10 }) {
              CohavoraOutlineButton({
                label: AppStrings.get('action_cancel'),
                onAction: () => {
                  this.onClose();
                }
              })
              .layoutWeight(1)

              CohavoraPrimaryButton({
                label: ChannelStrings.tr('ch_editor_save_btn', this.appLangCode),
                loading: this.busy,
                enabledState: !this.busy && this.nameDraft.trim().length > 0,
                onAction: () => {
                  this.onSave(
                    this.nameDraft.trim(),
                    this.topicDraft.trim(),
                    this.limitDraft,
                    this.bitrateDraft,
                    this.channelKind === 'voice' ? this.exposeVoicePresenceDraft : undefined
                  );
                }
              })
              .layoutWeight(1)
            }
            .width('100%')
          }
          .width('100%')
        }
      }
      .width('90%')
      .constraintSize({ maxWidth: 420 })
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .backgroundColor('#88000000')
  }
}

@Component
export struct QuickSwitcherModal {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  quickSwitcherModel: QuickSwitcherLazyModel = new QuickSwitcherLazyModel();
  @State private queryDraft: string = '';

  onQueryChange: (q: string) => void = (_q: string) => {};
  onChoose: (item: QuickSwitcherRowItem) => void = (_i: QuickSwitcherRowItem) => {};
  onClose: () => void = () => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Column() {
      Column() {
        CohavoraCard({ cardPadding: 16, cardRadius: 20 }) {
          Column({ space: 10 }) {
            Row() {
              Text(ChannelStrings.tr('ch_quick_switcher_title', this.appLangCode))
                .fontSize(15.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)

              Button() {
                SymbolGlyph($r('sys.symbol.xmark'))
                  .fontSize(14)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .width(28)
              .height(28)
              .borderRadius(8)
              .backgroundColor(this.palette().surfaceAlt)
              .accessibilityText(AppStrings.get('action_close'))
              .onClick(() => {
                this.onClose();
              })
            }
            .width('100%')

            TextInput({
              text: this.queryDraft,
              placeholder: ChannelStrings.tr('ch_quick_switcher_placeholder', this.appLangCode)
            })
              .width('100%')
              .height(38)
              .borderRadius(10)
              .backgroundColor(this.palette().surfaceAlt)
              .fontColor(this.palette().text)
              .onChange((val: string) => {
                this.queryDraft = val;
                this.onQueryChange(val);
              })

            List({ space: 6 }) {
              LazyForEach(
                this.quickSwitcherModel,
                (item: QuickSwitcherRowItem) => {
                  ListItem() {
                    QuickSwitcherRowDelegate({
                      item: item,
                      onChooseTarget: (chosen: QuickSwitcherRowItem) => {
                        this.onChoose(chosen);
                      }
                    })
                  }
                },
                (item: QuickSwitcherRowItem) => quickSwitcherRowRenderKey(item)
              )
            }
            .width('100%')
            .constraintSize({ maxHeight: 280 })
            .scrollBar(BarState.Off)
          }
          .width('100%')
        }
      }
      .width('92%')
      .constraintSize({ maxWidth: 460 })
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .backgroundColor('#88000000')
  }
}

@Component
export struct VoiceLinkTelemetryModal {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.OBSIDIAN;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop qos: QosMetricsSnapshot = createEmptyQosSnapshot();
  onClose: () => void = () => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  @Builder
  private renderMetricRow(labelKey: string, val: string) {
    Row() {
      Text(ChannelStrings.tr(labelKey, this.appLangCode))
        .fontSize(12.5)
        .fontColor(this.palette().textSub)
      Text(val)
        .fontSize(12.5)
        .fontWeight(FontWeight.Bold)
        .fontColor(this.palette().text)
    }
    .width('100%')
    .justifyContent(FlexAlign.SpaceBetween)
  }

  build() {
    Column() {
      Column() {
        CohavoraCard({ cardPadding: 18, cardRadius: 20 }) {
          Column({ space: 10 }) {
            Row() {
              Text(ChannelStrings.tr('ch_link_sheet_title', this.appLangCode))
                .fontSize(15.5)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .layoutWeight(1)

              Button() {
                SymbolGlyph($r('sys.symbol.xmark'))
                  .fontSize(14)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .width(28)
              .height(28)
              .borderRadius(8)
              .backgroundColor(this.palette().surfaceAlt)
              .accessibilityText(AppStrings.get('action_close'))
              .onClick(() => {
                this.onClose();
              })
            }
            .width('100%')

            this.renderMetricRow('ch_link_rtt', `${Math.round(this.qos.rttMs)} ms`)
            this.renderMetricRow('ch_link_jitter', `${Math.round(this.qos.jitterMs)} ms`)
            this.renderMetricRow('ch_link_loss', `${this.qos.packetLossPct.toFixed(1)} %`)
            this.renderMetricRow(
              'ch_link_bitrate',
              `${Math.round(this.qos.outboundBitrateKbps)} / ${Math.round(this.qos.inboundBitrateKbps)} kbps`
            )
            this.renderMetricRow(
              'ch_link_codec',
              `${(this.qos.audioCodec ?? '').length > 0 ? (this.qos.audioCodec ?? '') : 'Opus'} · ${(this.qos.transportProtocol ?? '').length > 0 ? (this.qos.transportProtocol ?? '') : 'UDP'}`
            )
          }
          .width('100%')
        }
      }
      .width('88%')
      .constraintSize({ maxWidth: 380 })
    }
    .width('100%')
    .height('100%')
    .justifyContent(FlexAlign.Center)
    .backgroundColor('#88000000')
  }
}
