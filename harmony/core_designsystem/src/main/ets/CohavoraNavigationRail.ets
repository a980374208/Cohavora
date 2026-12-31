// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { AppearanceMode, AppStrings } from 'core_model';
import {
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraPalette,
  navGlassBg,
  paletteForMode
} from './CohavoraTheme';
import { CohavoraTestTags } from './CohavoraTestTags';

@Component
struct RailTabButton {
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;

  @Prop tabId: string = '';
  @Prop label: string = '';
  @Prop symbolRes: Resource = $r('sys.symbol.calendar');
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
          SymbolGlyph(this.symbolRes)
            .fontSize(19)
            .fontColor([
              this.active
                ? paletteForMode(this.themeMode).accent
                : paletteForMode(this.themeMode).textMuted
            ])
            .accessibilityLevel('no')
        }
        .width(48)
        .height(28)
        .borderRadius(999)
        .backgroundColor(this.active ? paletteForMode(this.themeMode).accentSoft : Color.Transparent)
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
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'off';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageProp(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageProp(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;

  @Prop activeTabId: string = 'home';
  @Prop inMeeting: boolean = false;
  @Prop showContactsTab: boolean = true;
  @Prop homeLabel: string = 'Home';
  @Prop contactsLabel: string = 'Contacts';
  @Prop meetingLabel: string = 'Meetings';
  @Prop settingsLabel: string = 'Settings';
  @Prop homeAccessibilityLabel: string = '';
  @Prop contactsAccessibilityLabel: string = '';
  @Prop meetingAccessibilityLabel: string = '';
  @Prop settingsAccessibilityLabel: string = '';
  @Prop contactsBadgeCount: number = 0;
  @Prop settingsPendingRestart: boolean = false;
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
          symbolRes: $r('sys.symbol.calendar'),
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

        if (this.showContactsTab) {
          RailTabButton({
            tabId: 'contacts',
            label: this.contactsLabel,
            symbolRes: $r('sys.symbol.person_2_fill'),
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
        }

        if (this.inMeeting) {
          RailTabButton({
            tabId: 'meeting',
            label: this.meetingLabel,
            symbolRes: $r('sys.symbol.video_fill'),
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
          symbolRes: $r('sys.symbol.gearshape_fill'),
          active: this.activeTabId === 'settings',
          badgeCount: 0,
          activeDot: this.settingsPendingRestart,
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
    .backgroundColor(navGlassBg(this.palette(), this.effectMode, this.panelOpacityDelta))
    .border({
      width: { right: 1 },
      color: this.palette().glassBorder
    })
  }
}
