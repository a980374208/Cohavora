// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import {
  AppearanceMode,
  AppStrings,
  OrgMember,
  UserPresenceStatus,
  VisibleOrgNode,
  VisibleOrgNodeKind
} from 'core_model';
import {
  AvatarCircleV2,
  CohavoraPalette,
  StatusBadgePillV2,
  StatusBadgeTone,
  cardAltGlass,
  cardGlass,
  effectiveGlassBorder,
  paletteForMode
} from 'core_designsystem';
import { ContactsStrings } from './ContactsStrings';
import { createPlaceholderOrgNode } from './ContactsTypes';

@ReusableV2
@ComponentV2
export struct OrgTreeNodeDelegate {
  @Param themeMode: AppearanceMode = AppearanceMode.TEAL;
  @Param effectMode: string = 'nebula';
  @Param panelOpacityDelta: number = 0;
  @Param appLangCode: string = AppStrings.currentLanguageCode();

  @Param node: VisibleOrgNode = createPlaceholderOrgNode();
  @Param presenceStatus: UserPresenceStatus = UserPresenceStatus.UNKNOWN;
  @Param isSelected: boolean = false;
  @Event onToggleFolder: (deptId: string) => void = (_deptId: string) => {};
  @Event onSelectMember: (member: OrgMember) => void = (_member: OrgMember) => {};
  @Event onLoadMore: (deptId: string) => void = (_deptId: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private clampedDepth(): number {
    return Math.min(5, Math.max(0, this.node.depth));
  }

  @Builder
  private renderTreeRails(depth: number) {
    if (depth >= 1) {
      Row({ space: 14 }) {
        if (depth >= 1) {
          Column().width(1.5).height(34).backgroundColor(this.palette().border)
        }
        if (depth >= 2) {
          Column().width(1.5).height(34).backgroundColor(this.palette().border)
        }
        if (depth >= 3) {
          Column().width(1.5).height(34).backgroundColor(this.palette().border)
        }
        if (depth >= 4) {
          Column().width(1.5).height(34).backgroundColor(this.palette().border)
        }
        if (depth >= 5) {
          Column().width(1.5).height(34).backgroundColor(this.palette().border)
        }
      }
      .padding({ left: 6, right: 8 })
    }
  }

  private badgeTone(status: UserPresenceStatus): StatusBadgeTone {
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

  build() {
    Row({ space: 0 }) {
      this.renderTreeRails(this.clampedDepth())

      if (this.node.kind === VisibleOrgNodeKind.DEPARTMENT) {
        Row({ space: 8 }) {
          Text(this.node.hasChildren ? '▸' : '•')
            .fontSize(13)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.node.expanded ? this.palette().accent : this.palette().textSub)
            .width(16)
            .textAlign(TextAlign.Center)
            .rotate({ angle: this.node.hasChildren && this.node.expanded ? 90 : 0 })
            .animation({ duration: 160, curve: Curve.EaseOut })

          Column() {
            Text(this.node.depth === 0 ? '🏢' : (this.node.expanded ? '📂' : '📁'))
              .fontSize(13)
          }

          Text(this.node.departmentName)
            .fontSize(this.node.depth === 0 ? 14 : 13)
            .fontWeight(this.node.depth === 0 ? FontWeight.Bold : FontWeight.Medium)
            .fontColor(this.palette().text)
            .maxLines(1)
            .textOverflow({ overflow: TextOverflow.Ellipsis })
            .layoutWeight(1)

          Text(ContactsStrings.fmt('org_members_count', this.appLangCode, this.node.memberCount))
            .fontSize(11)
            .fontColor(this.palette().textMuted)
            .padding({ left: 8, right: 8, top: 2, bottom: 2 })
            .borderRadius(999)
            .backgroundColor(this.palette().surfaceAlt)
        }
        .layoutWeight(1)
        .padding({ left: 12, right: 12, top: 10, bottom: 10 })
        .borderRadius(14)
        .backgroundColor(
          this.node.depth === 0
            ? cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta)
            : cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta)
        )
        .border({ width: 1, color: effectiveGlassBorder(this.palette(), this.effectMode) })
        .onClick(() => {
          this.onToggleFolder(this.node.departmentId);
        })
      } else if (this.node.kind === VisibleOrgNodeKind.LOADING) {
        Row() {
          Text(ContactsStrings.tr('org_loading_members', this.appLangCode))
            .fontSize(12)
            .fontColor(this.palette().textMuted)
        }
        .layoutWeight(1)
        .padding({ left: 12, right: 12, top: 8, bottom: 8 })
      } else if (this.node.kind === VisibleOrgNodeKind.RESTRICTED) {
        Row() {
          Text(ContactsStrings.tr('org_restricted', this.appLangCode))
            .fontSize(12)
            .fontColor(this.palette().warning)
        }
        .layoutWeight(1)
        .padding({ left: 12, right: 12, top: 8, bottom: 8 })
        .borderRadius(12)
        .backgroundColor(this.palette().warningSoft)
      } else if (this.node.kind === VisibleOrgNodeKind.LOAD_MORE) {
        Row() {
          Text(ContactsStrings.tr('org_load_more', this.appLangCode))
            .fontSize(12.5)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().accent)
        }
        .layoutWeight(1)
        .justifyContent(FlexAlign.Center)
        .padding({ left: 12, right: 12, top: 9, bottom: 9 })
        .borderRadius(12)
        .backgroundColor(this.palette().accentSoft)
        .onClick(() => {
          this.onLoadMore(this.node.departmentId);
        })
      } else if (this.node.member !== null) {
        Row({ space: 10 }) {
          AvatarCircleV2({
            themeMode: this.themeMode,
            displayName: this.node.member.nickname.length > 0 ? this.node.member.nickname : this.node.member.userId,
            imageUrl: this.node.member.faceUrl,
            sizeVp: 36,
            highlighted:
              this.presenceStatus === UserPresenceStatus.ONLINE ||
              this.presenceStatus === UserPresenceStatus.IN_MEETING
          })
          Column({ space: 2 }) {
            Text(this.node.member.nickname.length > 0 ? this.node.member.nickname : this.node.member.userId)
              .fontSize(13.5)
              .fontWeight(FontWeight.Bold)
              .fontColor(this.isSelected ? this.palette().accent : this.palette().text)
              .maxLines(1)
            Text(
              `${this.node.member.departmentName.length > 0 ? this.node.member.departmentName : ContactsStrings.tr('default_dept', this.appLangCode)} · ${this.node.member.position.length > 0 ? this.node.member.position : ContactsStrings.tr('default_title', this.appLangCode)}`
            )
              .fontSize(11)
              .fontColor(this.palette().textSub)
              .maxLines(1)
              .textOverflow({ overflow: TextOverflow.Ellipsis })
          }
          .layoutWeight(1)
          .alignItems(HorizontalAlign.Start)

          if (this.presenceStatus !== UserPresenceStatus.UNKNOWN) {
            StatusBadgePillV2({
              themeMode: this.themeMode,
              text: ContactsStrings.presenceLabel(this.presenceStatus, this.appLangCode),
              tone: this.badgeTone(this.presenceStatus)
            })
          }
        }
        .layoutWeight(1)
        .padding({ left: 12, right: 12, top: 9, bottom: 9 })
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
          if (this.node.member !== null) {
            this.onSelectMember(this.node.member);
          }
        })
      }
    }
    .width('100%')
    .alignItems(VerticalAlign.Center)
  }
}
