// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  APP_LANGUAGE_STORAGE_KEY,
  AppearanceMode,
  AppStrings,
  ContactUser,
  FriendRequestItem,
  FriendRequestStatus,
  GroupInfo,
  UserPresenceStatus,
  contactDisplayName
} from 'core_model';
import {
  AvatarCircle,
  AvatarCircleV2,
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  CohavoraCard,
  CohavoraPalette,
  StatusBadgePill,
  StatusBadgePillV2,
  StatusBadgeTone,
  cardGlass,
  effectiveGlassBorder,
  paletteForMode
} from 'core_designsystem';
import { ContactsStrings } from './ContactsStrings';
import {
  createPlaceholderContact,
  createPlaceholderFriendRequest,
  createPlaceholderGroupInfo
} from './ContactsTypes';

function toneForPresence(status: UserPresenceStatus): StatusBadgeTone {
  switch (status) {
    case UserPresenceStatus.ONLINE:
      return StatusBadgeTone.SUCCESS;
    case UserPresenceStatus.IN_MEETING:
      return StatusBadgeTone.ACCENT;
    case UserPresenceStatus.BUSY:
      return StatusBadgeTone.WARNING;
    default:
      return StatusBadgeTone.NEUTRAL;
  }
}

@Reusable
@Component
export struct ContactItemDelegate {
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop contact: ContactUser = createPlaceholderContact();
  @Prop presenceStatus: UserPresenceStatus = UserPresenceStatus.UNKNOWN;
  @Prop isSelected: boolean = false;
  @Prop isStarred: boolean = false;
  onSelect: (contact: ContactUser) => void = (_c: ContactUser) => {};
  onQuickAudioCall: (contact: ContactUser) => void = (_c: ContactUser) => {};
  onQuickVideoCall: (contact: ContactUser) => void = (_c: ContactUser) => {};

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextContact: Object | undefined | null = params['contact'];
    this.contact = (nextContact !== undefined && nextContact !== null)
      ? nextContact as ContactUser
      : createPlaceholderContact();
    const nextStatus: Object | undefined | null = params['presenceStatus'];
    this.presenceStatus = typeof nextStatus === 'string'
      ? nextStatus as UserPresenceStatus
      : UserPresenceStatus.UNKNOWN;
    const nextSelected: Object | undefined | null = params['isSelected'];
    this.isSelected = typeof nextSelected === 'boolean' ? nextSelected : false;
    const nextStarred: Object | undefined | null = params['isStarred'];
    this.isStarred = typeof nextStarred === 'boolean' ? nextStarred : false;
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Column() {
      Row({ space: 10 }) {
        AvatarCircle({
          displayName: contactDisplayName(this.contact),
          imageUrl: this.contact.faceUrl,
          sizeVp: 40,
          highlighted:
            this.presenceStatus === UserPresenceStatus.ONLINE ||
            this.presenceStatus === UserPresenceStatus.IN_MEETING,
          presenceStatus: this.presenceStatus
        })

        Column({ space: 3 }) {
          Row({ space: 6 }) {
            Text(contactDisplayName(this.contact))
              .fontSize(14)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.isSelected ? this.palette().accent : this.palette().text)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
            if (this.isStarred) {
              Text('★')
                .fontSize(12)
                .fontColor(this.palette().warning)
            }
          }
          .width('100%')

          Text(
            `${this.contact.departmentName.length > 0 ? this.contact.departmentName : ContactsStrings.tr('default_dept', this.appLangCode)} · ${this.contact.position.length > 0 ? this.contact.position : ContactsStrings.tr('default_title', this.appLangCode)}`
          )
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)

        if (this.presenceStatus !== UserPresenceStatus.UNKNOWN) {
          StatusBadgePill({
            text: ContactsStrings.presenceLabel(this.presenceStatus, this.appLangCode),
            tone: toneForPresence(this.presenceStatus)
          })
        }

        Row({ space: 4 }) {
          Button(ContactsStrings.tr('detail_voice_call', this.appLangCode))
            .height(26)
            .fontSize(10.5)
            .fontColor(this.palette().accent)
            .backgroundColor(this.palette().accentSoft)
            .borderRadius(999)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.onQuickAudioCall(this.contact);
            })
          Button(ContactsStrings.tr('detail_video_call', this.appLangCode))
            .height(26)
            .fontSize(10.5)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .borderRadius(999)
            .padding({ left: 8, right: 8 })
            .onClick(() => {
              this.onQuickVideoCall(this.contact);
            })
        }
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
    .width('100%')
    .padding({ left: 12, right: 12, top: 10, bottom: 10 })
    .borderRadius(14)
    .backgroundColor(
      this.isSelected ? this.palette().accentSoft : cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta)
    )
    .border({
      width: 1,
      color: this.isSelected
        ? this.palette().accent
        : effectiveGlassBorder(this.palette(), this.effectMode)
    })
    .onClick(() => {
      this.onSelect(this.contact);
    })
  }
}

@ReusableV2
@ComponentV2
export struct StarredContactDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param contact: ContactUser = createPlaceholderContact();
  @Param presenceStatus: UserPresenceStatus = UserPresenceStatus.UNKNOWN;
  @Event onSelect: (contact: ContactUser) => void = (_c: ContactUser) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Column({ space: 6 }) {
      AvatarCircleV2({
        themeMode: this.themeMode,
        displayName: contactDisplayName(this.contact),
        imageUrl: this.contact.faceUrl,
        sizeVp: 46,
        highlighted:
          this.presenceStatus === UserPresenceStatus.ONLINE ||
          this.presenceStatus === UserPresenceStatus.IN_MEETING,
        presenceStatus: this.presenceStatus
      })
      Text(contactDisplayName(this.contact))
        .fontSize(11.5)
        .fontColor(this.palette().textSub)
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
        .constraintSize({ maxWidth: 64 })
    }
    .padding(4)
    .borderRadius(12)
    .alignItems(HorizontalAlign.Center)
    .onClick(() => {
      this.onSelect(this.contact);
    })
  }
}

@ReusableV2
@ComponentV2
export struct FriendRequestDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param appLangCode: string = AppStrings.currentLanguageCode();

  @Param request: FriendRequestItem = createPlaceholderFriendRequest();
  @Event onRespond: (requestId: string, accept: boolean) => void = (_id: string, _accept: boolean) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Row({ space: 10 }) {
      AvatarCircleV2({
        themeMode: this.themeMode,
        displayName: this.request.fromNickname.length > 0 ? this.request.fromNickname : this.request.fromUserId,
        imageUrl: this.request.fromFaceUrl,
        sizeVp: 34
      })

      Column({ space: 2 }) {
        Text(this.request.fromNickname.length > 0 ? this.request.fromNickname : this.request.fromUserId)
          .fontSize(13)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
          .maxLines(1)
        Text(this.request.reqMsg)
          .fontSize(11)
          .fontColor(this.palette().textSub)
          .maxLines(1)
          .textOverflow({ overflow: TextOverflow.Ellipsis })
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)

      if (this.request.handleResult === FriendRequestStatus.ACCEPTED) {
        StatusBadgePillV2({
          themeMode: this.themeMode,
          text: ContactsStrings.tr('req_accepted', this.appLangCode),
          tone: StatusBadgeTone.SUCCESS
        })
      } else if (this.request.handleResult === FriendRequestStatus.REJECTED) {
        StatusBadgePillV2({
          themeMode: this.themeMode,
          text: ContactsStrings.tr('req_rejected', this.appLangCode),
          tone: StatusBadgeTone.NEUTRAL
        })
      } else {
        Row({ space: 6 }) {
          Button(ContactsStrings.tr('req_reject', this.appLangCode))
            .height(28)
            .borderRadius(999)
            .fontSize(11)
            .fontColor(this.palette().textSub)
            .backgroundColor(this.palette().surfaceAlt)
            .onClick(() => {
              this.onRespond(this.request.requestId, false);
            })
          Button(ContactsStrings.tr('req_accept', this.appLangCode))
            .height(28)
            .borderRadius(999)
            .fontSize(11)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .onClick(() => {
              this.onRespond(this.request.requestId, true);
            })
        }
      }
    }
    .width('100%')
    .padding({ top: 8, bottom: 8 })
    .alignItems(VerticalAlign.Center)
  }
}

@Reusable
@Component
export struct ContactGroupDelegate {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();

  @Prop group: GroupInfo = createPlaceholderGroupInfo();

  aboutToReuse(params: Record<string, Object | undefined | null>): void {
    const nextGroup: Object | undefined | null = params['group'];
    if (nextGroup !== undefined && nextGroup !== null) {
      this.group = nextGroup as GroupInfo;
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    CohavoraCard({ cardPadding: 12 }) {
      Row({ space: 10 }) {
        AvatarCircle({
          displayName: this.group.groupName.length > 0 ? this.group.groupName : 'G',
          imageUrl: this.group.faceUrl,
          sizeVp: 36
        })
        Column({ space: 2 }) {
          Text(this.group.groupName)
            .fontSize(13.5)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().text)
            .maxLines(1)
          Text(ContactsStrings.fmt('group_members', this.appLangCode, this.group.memberCount))
            .fontSize(11.5)
            .fontColor(this.palette().textSub)
        }
        .layoutWeight(1)
        .alignItems(HorizontalAlign.Start)
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)
    }
  }
}
