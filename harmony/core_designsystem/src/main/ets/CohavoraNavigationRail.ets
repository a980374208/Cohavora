// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode, AppStrings } from 'core_model';
import {
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraPalette,
  paletteForMode
} from './CohavoraTheme';
import { CohavoraTestTags } from './CohavoraTestTags';

@Component
struct RailTabButton {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;

  @Prop tabId: string = '';
  @Prop label: string = '';
  @Prop iconSymbol: string = '●';
  @Prop active: boolean = false;
  @Prop badgeCount: number = 0;
  @Prop activeDot: boolean = false;
  @Prop tag: string = '';
  @Prop accessibilityLabel: string = '';
  onTap: () => void = () => {};

  private resolvedAccessibilityText(): string {
    if (this.accessibilityLabel.length > 0) {
      return this.accessibilityLabel;
    }
    if (this.label.length > 0) {
      return this.label;
    }
    return AppStrings.get('a11y_nav_rail_tab');
  }

  build() {
    Column({ space: 4 }) {
      Stack({ alignContent: Alignment.TopEnd }) {
        Stack({ alignContent: Alignment.Center }) {
          Text(this.iconSymbol)
            .fontSize(17)
            .fontWeight(FontWeight.Bold)
            .fontColor(
              this.active
                ? paletteForMode(this.themeMode).onAccent
                : paletteForMode(this.themeMode).textSub
            )
            .accessibilityLevel('no')
        }
        .width(48)
        .height(34)
        .borderRadius(14)
        .backgroundColor(this.active ? paletteForMode(this.themeMode).accent : Color.Transparent)
        .animation({ duration: 180, curve: Curve.FastOutSlowIn })

        if (this.badgeCount > 0) {
          Text(this.badgeCount > 99 ? '99+' : this.badgeCount.toString())
            .fontSize(9)
            .fontWeight(FontWeight.Bold)
            .fontColor('#FFFFFFFF')
            .padding({ left: 4, right: 4, top: 1, bottom: 1 })
            .borderRadius(999)
            .backgroundColor(paletteForMode(this.themeMode).danger)
            .offset({ x: 4, y: -2 })
        } else if (this.activeDot) {
          Circle({ width: 8, height: 8 })
            .fill(paletteForMode(this.themeMode).success)
            .stroke(paletteForMode(this.themeMode).surface)
            .strokeWidth(1.5)
            .offset({ x: 3, y: -2 })
            .accessibilityLevel('no')
        }
      }

      Text(this.label)
        .fontSize(11)
        .fontWeight(this.active ? FontWeight.Bold : FontWeight.Medium)
        .fontColor(
          this.active
            ? paletteForMode(this.themeMode).accent
            : paletteForMode(this.themeMode).textSub
        )
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
    }
    .id(this.tag)
    .width('100%')
    .padding({ top: 6, bottom: 6 })
    .alignItems(HorizontalAlign.Center)
    .accessibilityText(this.resolvedAccessibilityText())
    .clickEffect({ level: ClickEffectLevel.LIGHT, scale: 0.96 })
    .onClick(() => {
      this.onTap();
    })
  }
}

/**
 * Tablet / 2in1 left vertical NavigationRail (`>= 600vp`), hiding the Meeting tab when
 * not currently in an active meeting so no empty placeholder tab is exposed.
 */
@Component
export struct CohavoraNavigationRail {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageProp(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageProp(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;

  @Prop activeTabId: string = 'home';
  @Prop inMeeting: boolean = false;
  @Prop homeLabel: string = 'Home';
  @Prop contactsLabel: string = 'Contacts';
  @Prop meetingLabel: string = 'Meetings';
  @Prop settingsLabel: string = 'Settings';
  @Prop homeAccessibilityLabel: string = '';
  @Prop contactsAccessibilityLabel: string = '';
  @Prop meetingAccessibilityLabel: string = '';
  @Prop settingsAccessibilityLabel: string = '';
  @Prop contactsBadgeCount: number = 0;
  onSelectTab: (tabId: string) => void = (_tabId: string) => {};

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  build() {
    Scroll() {
      Column({ space: 6 }) {
        RailTabButton({
          tabId: 'home',
          label: this.homeLabel,
          iconSymbol: '⌂',
          active: this.activeTabId === 'home',
          badgeCount: 0,
          tag: CohavoraTestTags.NAV_TAB_HOME,
          accessibilityLabel: this.homeAccessibilityLabel.length > 0
            ? this.homeAccessibilityLabel
            : AppStrings.get('a11y_nav_home'),
          onTap: () => {
            this.onSelectTab('home');
          }
        })

        RailTabButton({
          tabId: 'contacts',
          label: this.contactsLabel,
          iconSymbol: '☺',
          active: this.activeTabId === 'contacts',
          badgeCount: this.contactsBadgeCount,
          tag: CohavoraTestTags.NAV_TAB_CONTACTS,
          accessibilityLabel: this.contactsAccessibilityLabel.length > 0
            ? this.contactsAccessibilityLabel
            : AppStrings.get('a11y_nav_contacts'),
          onTap: () => {
            this.onSelectTab('contacts');
          }
        })

        if (this.inMeeting) {
          RailTabButton({
            tabId: 'meeting',
            label: this.meetingLabel,
            iconSymbol: '▶',
            active: this.activeTabId === 'meeting',
            badgeCount: 0,
            activeDot: true,
            tag: CohavoraTestTags.NAV_TAB_MEETING,
            accessibilityLabel: this.meetingAccessibilityLabel.length > 0
              ? this.meetingAccessibilityLabel
              : AppStrings.get('a11y_nav_meetings'),
            onTap: () => {
              this.onSelectTab('meeting');
            }
          })
        }

        RailTabButton({
          tabId: 'settings',
          label: this.settingsLabel,
          iconSymbol: '⚙',
          active: this.activeTabId === 'settings',
          badgeCount: 0,
          tag: CohavoraTestTags.NAV_TAB_SETTINGS,
          accessibilityLabel: this.settingsAccessibilityLabel.length > 0
            ? this.settingsAccessibilityLabel
            : AppStrings.get('a11y_nav_settings'),
          onTap: () => {
            this.onSelectTab('settings');
          }
        })
      }
      .width('100%')
      .padding({
        left: 6,
        right: 6,
        top: Math.max(16, this.topAvoidInsetVp + 8),
        bottom: Math.max(16, this.bottomAvoidInsetVp + 8)
      })
    }
    .id(CohavoraTestTags.NAV_BAR)
    .width(80)
    .height('100%')
    .scrollBar(BarState.Off)
    .edgeEffect(EdgeEffect.Spring)
    .align(Alignment.Top)
    .backgroundColor(this.palette().glassBg)
    .backgroundBlurStyle(BlurStyle.COMPONENT_THICK)
    .border({
      width: { right: 1 },
      color: this.palette().glassBorder
    })
  }
}
