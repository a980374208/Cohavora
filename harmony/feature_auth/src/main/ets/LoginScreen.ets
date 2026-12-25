// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

import { EXPECTED_KERNEL_ABI_TAG } from 'core_kernel';
import {
  APP_LANGUAGE_STORAGE_KEY,
  AppearanceMode,
  AppStrings,
  createDefaultUserSettings
} from 'core_model';
import {
  AvatarCircle,
  COHAVORA_BOTTOM_INSET_VP_KEY,
  COHAVORA_EFFECT_KEY,
  COHAVORA_PANEL_OPACITY_DELTA_KEY,
  COHAVORA_THEME_MODE_KEY,
  COHAVORA_TOP_INSET_VP_KEY,
  CohavoraCard,
  CohavoraLogoMark,
  EffectBackground,
  EffectInput,
  EffectScene,
  CohavoraOutlineButton,
  CohavoraPalette,
  CohavoraPrimaryButton,
  CohavoraSwitchRow,
  CohavoraTestTags,
  StatusBadgePill,
  StatusBadgeTone,
  cardAltGlass,
  cardGlass,
  controlPillGlass,
  effectiveGlassBorder,
  inputGlass,
  isSimpleEffectMode,
  paletteForMode
} from 'core_designsystem';
import { AuthStrings } from './AuthStrings';
import { AuthMode, LoginCallbacks, createDefaultLoginCallbacks } from './AuthTypes';

@Component
export struct LoginScreen {
  private effectInput: EffectInput = new EffectInput();
  @StorageLink(COHAVORA_EFFECT_KEY) effectMode: string = 'nebula';
  @StorageProp(COHAVORA_PANEL_OPACITY_DELTA_KEY) panelOpacityDelta: number = 0;
  @StorageLink(COHAVORA_THEME_MODE_KEY) themeMode: AppearanceMode = AppearanceMode.TEAL;
  @StorageLink(APP_LANGUAGE_STORAGE_KEY) appLangCode: string = AppStrings.currentLanguageCode();
  @StorageLink(COHAVORA_TOP_INSET_VP_KEY) topAvoidInsetVp: number = 0;
  @StorageLink(COHAVORA_BOTTOM_INSET_VP_KEY) bottomAvoidInsetVp: number = 0;

  @Prop @Watch('onSavedAccountChanged') savedAccount: string = '';
  @Prop hasSavedToken: boolean = false;
  @Prop biometricAvailable: boolean = false;
  @Prop biometricProtected: boolean = false;
  @Prop @Watch('onAutoPromptFlagChanged') shouldAutoPromptBiometric: boolean = false;
  @Prop shouldHideUnprotectedResume: boolean = false;
  @Prop showBiometricCardOnly: boolean = false;
  @Prop @Watch('onServerUrlChanged') serverUrl: string = '';
  @Prop @Watch('onRegUrlChanged') regUrl: string = '';
  @Prop @Watch('onAllowHttpChanged') allowHttp: boolean = false;
  @Prop busy: boolean = false;
  @Prop @Watch('onExternalErrorChanged') errorText: string = '';
  @Prop infoText: string = '';
  @Prop @Watch('onLoginPrefsPropChanged') rememberAccount: boolean = true;
  @Prop @Watch('onLoginPrefsPropChanged') autoLogin: boolean = true;
  @Prop showGuestTab: boolean = false;
  callbacks: LoginCallbacks = createDefaultLoginCallbacks();
  onClearSavedCredentials?: () => void;
  onBiometricAutoPromptConsumed?: () => void;

  @State authMode: AuthMode = AuthMode.Account;
  @State accountDraft: string = '';
  @State passwordDraft: string = '';
  @State rememberDraft: boolean = true;
  @State autoLoginDraft: boolean = true;
  @State regAccountDraft: string = '';
  @State regNicknameDraft: string = '';
  @State regPasswordDraft: string = '';
  @State guestNicknameDraft: string = '';

  @State showAdvanced: boolean = false;
  @State serverUrlDraft: string = createDefaultUserSettings().serverUrl;
  @State regUrlDraft: string = '';
  @State allowHttpDraft: boolean = false;

  @State localErrorText: string = '';
  @State biometricPending: boolean = false;

  private accountEdited: boolean = false;
  private serverUrlEdited: boolean = false;
  private regUrlEdited: boolean = false;
  private allowHttpEdited: boolean = false;
  private autoPromptDispatched: boolean = false;
  private autoPromptTimerId: number = -1;

  aboutToAppear(): void {
    this.accountDraft = this.savedAccount;
    const defaultServer: string = createDefaultUserSettings().serverUrl;
    this.serverUrlDraft = this.serverUrl.trim().length > 0 ? this.serverUrl : defaultServer;
    this.regUrlDraft = this.regUrl;
    this.allowHttpDraft = this.allowHttp;
    this.rememberDraft = this.rememberAccount;
    this.autoLoginDraft = this.autoLogin;
    this.maybeTriggerAutoBiometricPrompt();
  }

  aboutToDisappear(): void {
    if (this.autoPromptTimerId >= 0) {
      clearTimeout(this.autoPromptTimerId);
      this.autoPromptTimerId = -1;
    }
  }

  onAutoPromptFlagChanged(): void {
    this.maybeTriggerAutoBiometricPrompt();
  }

  private maybeTriggerAutoBiometricPrompt(): void {
    if (
      this.shouldAutoPromptBiometric &&
      !this.autoPromptDispatched &&
      this.authMode === AuthMode.Account &&
      !this.busy &&
      !this.biometricPending &&
      this.hasSavedToken &&
      this.biometricProtected &&
      this.biometricAvailable
    ) {
      this.autoPromptDispatched = true;
      this.onBiometricAutoPromptConsumed?.();
      if (this.autoPromptTimerId >= 0) {
        clearTimeout(this.autoPromptTimerId);
      }
      this.autoPromptTimerId = setTimeout(() => {
        this.autoPromptTimerId = -1;
        this.triggerBiometricSignIn();
      }, 120);
    }
  }

  onLoginPrefsPropChanged(): void {
    this.rememberDraft = this.rememberAccount;
    this.autoLoginDraft = this.autoLogin;
  }

  onSavedAccountChanged(): void {
    if (!this.accountEdited && this.savedAccount.length > 0) {
      this.accountDraft = this.savedAccount;
    }
  }

  onServerUrlChanged(): void {
    if (!this.serverUrlEdited && this.serverUrl.trim().length > 0) {
      this.serverUrlDraft = this.serverUrl;
    }
  }

  onRegUrlChanged(): void {
    if (!this.regUrlEdited) {
      this.regUrlDraft = this.regUrl;
    }
  }

  onAllowHttpChanged(): void {
    if (!this.allowHttpEdited) {
      this.allowHttpDraft = this.allowHttp;
    }
  }

  onExternalErrorChanged(): void {
    if (this.errorText.trim().length > 0) {
      this.localErrorText = '';
    }
  }

  private palette(): CohavoraPalette {
    return paletteForMode(this.themeMode);
  }

  private t(key: string): string {
    return AuthStrings.tr(key, this.appLangCode);
  }

  private effectiveError(): string {
    if (this.localErrorText.trim().length > 0) {
      return this.localErrorText;
    }
    return this.errorText.trim();
  }

  private submitCurrentMode(): void {
    if (this.busy) {
      return;
    }
    this.localErrorText = '';
    if (this.authMode === AuthMode.Account) {
      const account: string = this.accountDraft.trim();
      if (account.length === 0) {
        this.localErrorText = this.t('err_account_empty');
        return;
      }
      if (this.passwordDraft.length === 0) {
        this.localErrorText = this.t('err_password_empty');
        return;
      }
      this.callbacks.onLogin(
        account,
        this.passwordDraft,
        this.serverUrlDraft.trim(),
        this.regUrlDraft.trim(),
        this.allowHttpDraft
      );
      return;
    }

    if (this.authMode === AuthMode.Register) {
      const account: string = this.regAccountDraft.trim();
      const nickname: string = this.regNicknameDraft.trim();
      if (account.length === 0) {
        this.localErrorText = this.t('err_account_empty');
        return;
      }
      if (nickname.length === 0) {
        this.localErrorText = this.t('err_reg_nickname_empty');
        return;
      }
      if (this.regPasswordDraft.length < 6) {
        this.localErrorText = this.t('err_reg_password_short');
        return;
      }
      this.callbacks.onRegister(
        account,
        nickname,
        this.regPasswordDraft,
        this.serverUrlDraft.trim(),
        this.regUrlDraft.trim(),
        this.allowHttpDraft
      );
      return;
    }

    const guestName: string = this.guestNicknameDraft.trim();
    if (guestName.length === 0) {
      this.localErrorText = this.t('err_guest_nickname_empty');
      return;
    }
    this.callbacks.onGuestLogin(
      guestName,
      this.serverUrlDraft.trim(),
      this.allowHttpDraft
    );
  }

  private triggerBiometricSignIn(): void {
    if (this.busy || this.biometricPending) {
      return;
    }
    this.localErrorText = '';
    this.callbacks.onBiometricLogin();
  }

  @Builder
  private renderSegmentTab(mode: AuthMode, label: string, tag: string) {
    Column() {
      Text(label)
        .fontSize(13)
        .fontWeight(this.authMode === mode ? FontWeight.Bold : FontWeight.Medium)
        .fontColor(this.authMode === mode ? this.palette().accent : this.palette().textSub)
        .maxLines(1)
        .textOverflow({ overflow: TextOverflow.Ellipsis })
    }
    .id(tag)
    .layoutWeight(1)
    .height(36)
    .justifyContent(FlexAlign.Center)
    .borderRadius(10)
    .backgroundColor(this.authMode === mode ? cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta) : 'transparent')
    .onClick(() => {
      if (!this.busy) {
        this.localErrorText = '';
        this.authMode = mode;
      }
    })
  }

  @Builder
  private renderHeroHeader() {
    Row({ space: 13 }) {
      Stack({ alignContent: Alignment.Center }) {
        Column()
          .width(48)
          .height(48)
          .borderRadius(15)
          .backgroundColor(
            this.palette().isDark ? '#E617272E' : cardGlass(this.palette(), this.effectMode, this.panelOpacityDelta)
          )
          .border({
            width: 1,
            color: this.palette().isDark
              ? '#4756EFE0'
              : effectiveGlassBorder(this.palette(), this.effectMode)
          })
        CohavoraLogoMark({ sizeVp: 34 })
          .accessibilityLevel('no')
      }
      Column({ space: 3 }) {
        Text('Cohavora')
          .fontSize(24)
          .fontWeight(FontWeight.Bold)
          .fontColor(this.palette().text)
        Text(this.t('brand_tagline'))
          .fontSize(12)
          .fontColor(this.palette().textSub)
      }
      .layoutWeight(1)
      .alignItems(HorizontalAlign.Start)
    }
    .width('100%')
    .constraintSize({ maxWidth: 520 })
    .alignItems(VerticalAlign.Center)
    .padding({ left: 22, right: 24, top: 6, bottom: 16 })
    .margin({ top: this.topAvoidInsetVp })
  }

  @Builder
  private renderAccountForm() {
    Column({ space: 12 }) {
      if (this.hasSavedToken && !this.biometricProtected && !this.shouldHideUnprotectedResume) {
        Row({ space: 10 }) {
          Row({ space: 10 }) {
            AvatarCircle({
              displayName: this.savedAccount.length > 0 ? this.savedAccount : 'C',
              sizeVp: 38,
              highlighted: true
            })
            Column({ space: 2 }) {
              Text(this.t('resume_title'))
                .fontSize(13)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .maxLines(1)
              Text(this.savedAccount)
                .fontSize(11.5)
                .fontColor(this.palette().textSub)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)
          }
          .layoutWeight(1)

          Button(this.t('resume_btn'))
            .id(CohavoraTestTags.LOGIN_RESUME_BTN)
            .height(34)
            .borderRadius(999)
            .fontSize(12)
            .fontWeight(FontWeight.Bold)
            .fontColor(this.palette().onAccent)
            .backgroundColor(this.palette().accent)
            .enabled(!this.busy)
            .onClick(() => {
              if (!this.busy) {
                this.callbacks.onResumeSession();
              }
            })
        }
        .width('100%')
        .padding(12)
        .borderRadius(14)
        .backgroundColor(this.palette().accentSoft)
        .alignItems(VerticalAlign.Center)
      }

      if (this.hasSavedToken && this.biometricProtected && (this.biometricAvailable || this.showBiometricCardOnly)) {
        Column({ space: 10 }) {
          Row({ space: 10 }) {
            AvatarCircle({
              displayName: this.savedAccount.length > 0 ? this.savedAccount : 'C',
              sizeVp: 40,
              highlighted: true
            })
            Column({ space: 3 }) {
              Text(this.savedAccount.length > 0 ? this.savedAccount : this.t('biometric_card_title'))
                .fontSize(14)
                .fontWeight(FontWeight.Bold)
                .fontColor(this.palette().text)
                .maxLines(1)
                .textOverflow({ overflow: TextOverflow.Ellipsis })
              StatusBadgePill({
                text: this.t('biometric_card_badge'),
                tone: StatusBadgeTone.SUCCESS,
                showSymbol: true,
                symbolRes: $r('sys.symbol.lock_shield_fill')
              })
            }
            .layoutWeight(1)
            .alignItems(HorizontalAlign.Start)
          }
          .width('100%')

          CohavoraPrimaryButton({
            label: this.t('biometric_btn'),
            loading: this.busy || this.biometricPending,
            enabledState: !this.busy && !this.biometricPending,
            btnTag: 'cohavora_login_biometric_btn',
            onAction: () => {
              this.triggerBiometricSignIn();
            }
          })

          Button(this.t('biometric_switch_clear_btn'))
            .id('cohavora_login_clear_biometric_btn')
            .width('100%')
            .height(34)
            .fontSize(12)
            .fontWeight(FontWeight.Medium)
            .fontColor(this.palette().textSub)
            .backgroundColor('transparent')
            .enabled(!this.busy && !this.biometricPending)
            .onClick(() => {
              this.localErrorText = '';
              this.onClearSavedCredentials?.();
            })
        }
        .id('cohavora_login_biometric_card')
        .width('100%')
        .padding(12)
        .borderRadius(14)
        .backgroundColor(this.palette().accentSoft)
        .border({ width: 1, color: this.palette().accent })
      }

      Column({ space: 6 }) {
        Text(this.t('account_label'))
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().textSub)
        Stack({ alignContent: Alignment.Start }) {
          TextInput({ text: this.accountDraft, placeholder: this.t('account_placeholder') })
            .id(CohavoraTestTags.LOGIN_ACCOUNT_INPUT)
            .width('100%')
            .height(46)
            .padding({ left: 40, right: 14 })
            .borderRadius(14)
            .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({ width: 1, color: this.palette().border })
            .fontColor(this.palette().text)
            .placeholderColor(this.palette().textMuted)
            .enabled(!this.busy)
            .onChange((val: string) => {
              this.accountEdited = true;
              this.accountDraft = val;
              this.localErrorText = '';
            })
          SymbolGlyph($r('sys.symbol.person_fill'))
            .fontSize(17)
            .fontColor([this.palette().textSub])
            .margin({ left: 14 })
            .accessibilityLevel('no')
            .hitTestBehavior(HitTestMode.None)
        }
        .width('100%')
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column({ space: 6 }) {
        Text(this.t('password_label'))
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().textSub)
        Stack({ alignContent: Alignment.Start }) {
          TextInput({ text: this.passwordDraft, placeholder: this.t('password_placeholder') })
            .id(CohavoraTestTags.LOGIN_PASSWORD_INPUT)
            .width('100%')
            .height(46)
            .padding({ left: 40, right: 14 })
            .borderRadius(14)
            .type(InputType.Password)
            .showPasswordIcon(true)
            .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({ width: 1, color: this.palette().border })
            .fontColor(this.palette().text)
            .placeholderColor(this.palette().textMuted)
            .enabled(!this.busy)
            .onChange((val: string) => {
              this.passwordDraft = val;
              this.localErrorText = '';
            })
            .onSubmit(() => {
              this.submitCurrentMode();
            })
          SymbolGlyph($r('sys.symbol.lock_fill'))
            .fontSize(17)
            .fontColor([this.palette().textSub])
            .margin({ left: 14 })
            .accessibilityLevel('no')
            .hitTestBehavior(HitTestMode.None)
        }
        .width('100%')
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Row({ space: 16 }) {
        Row({ space: 6 }) {
          Checkbox({ name: 'remember_account' })
            .select(this.rememberDraft)
            .selectedColor(this.palette().accent)
            .onChange((checked: boolean) => {
              this.rememberDraft = checked;
              if (!checked) {
                this.autoLoginDraft = false;
              }
              this.callbacks.onLoginPrefsChange?.(this.rememberDraft, this.autoLoginDraft);
            })
          Text(this.t('remember_account'))
            .fontSize(12)
            .fontColor(this.palette().textSub)
        }
        .onClick(() => {
          this.rememberDraft = !this.rememberDraft;
          if (!this.rememberDraft) {
            this.autoLoginDraft = false;
          }
          this.callbacks.onLoginPrefsChange?.(this.rememberDraft, this.autoLoginDraft);
        })

        Row({ space: 6 }) {
          Checkbox({ name: 'auto_login' })
            .select(this.autoLoginDraft)
            .selectedColor(this.palette().accent)
            .onChange((checked: boolean) => {
              this.autoLoginDraft = checked;
              if (checked) {
                this.rememberDraft = true;
              }
              this.callbacks.onLoginPrefsChange?.(this.rememberDraft, this.autoLoginDraft);
            })
          Text(this.t('auto_login'))
            .fontSize(12)
            .fontColor(this.palette().textSub)
        }
        .onClick(() => {
          this.autoLoginDraft = !this.autoLoginDraft;
          if (this.autoLoginDraft) {
            this.rememberDraft = true;
          }
          this.callbacks.onLoginPrefsChange?.(this.rememberDraft, this.autoLoginDraft);
        })
      }
      .width('100%')
      .alignItems(VerticalAlign.Center)

      CohavoraPrimaryButton({
        label: this.busy ? this.t('logging_in_btn') : this.t('login_btn'),
        loading: this.busy,
        enabledState: !this.busy,
        btnTag: CohavoraTestTags.LOGIN_SUBMIT_BTN,
        onAction: () => {
          this.submitCurrentMode();
        }
      })
    }
    .width('100%')
  }

  @Builder
  private renderRegisterForm() {
    Column({ space: 10 }) {
      Column({ space: 6 }) {
        Text(this.t('reg_account_label'))
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().textSub)
        Stack({ alignContent: Alignment.Start }) {
          TextInput({ text: this.regAccountDraft, placeholder: this.t('reg_account_placeholder') })
            .id('cohavora_login_reg_account_input')
            .width('100%')
            .height(46)
            .padding({ left: 40, right: 14 })
            .borderRadius(14)
            .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({ width: 1, color: this.palette().border })
            .fontColor(this.palette().text)
            .placeholderColor(this.palette().textMuted)
            .enabled(!this.busy)
            .onChange((val: string) => {
              this.regAccountDraft = val;
              this.localErrorText = '';
            })
          SymbolGlyph($r('sys.symbol.person_fill'))
            .fontSize(17)
            .fontColor([this.palette().textSub])
            .margin({ left: 14 })
            .accessibilityLevel('no')
            .hitTestBehavior(HitTestMode.None)
        }
        .width('100%')
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column({ space: 6 }) {
        Text(this.t('reg_nickname_label'))
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().textSub)
        Stack({ alignContent: Alignment.Start }) {
          TextInput({ text: this.regNicknameDraft, placeholder: this.t('reg_nickname_placeholder') })
            .id('cohavora_login_reg_nickname_input')
            .width('100%')
            .height(46)
            .padding({ left: 40, right: 14 })
            .borderRadius(14)
            .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({ width: 1, color: this.palette().border })
            .fontColor(this.palette().text)
            .placeholderColor(this.palette().textMuted)
            .enabled(!this.busy)
            .onChange((val: string) => {
              this.regNicknameDraft = val;
              this.localErrorText = '';
            })
          SymbolGlyph($r('sys.symbol.person_fill'))
            .fontSize(17)
            .fontColor([this.palette().textSub])
            .margin({ left: 14 })
            .accessibilityLevel('no')
            .hitTestBehavior(HitTestMode.None)
        }
        .width('100%')
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Column({ space: 6 }) {
        Text(this.t('reg_password_label'))
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().textSub)
        Stack({ alignContent: Alignment.Start }) {
          TextInput({ text: this.regPasswordDraft, placeholder: this.t('reg_password_placeholder') })
            .id('cohavora_login_reg_password_input')
            .width('100%')
            .height(46)
            .padding({ left: 40, right: 14 })
            .borderRadius(14)
            .type(InputType.Password)
            .showPasswordIcon(true)
            .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
            .border({ width: 1, color: this.palette().border })
            .fontColor(this.palette().text)
            .placeholderColor(this.palette().textMuted)
            .enabled(!this.busy)
            .onChange((val: string) => {
              this.regPasswordDraft = val;
              this.localErrorText = '';
            })
            .onSubmit(() => {
              this.submitCurrentMode();
            })
          SymbolGlyph($r('sys.symbol.lock_fill'))
            .fontSize(17)
            .fontColor([this.palette().textSub])
            .margin({ left: 14 })
            .accessibilityLevel('no')
            .hitTestBehavior(HitTestMode.None)
        }
        .width('100%')
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      CohavoraPrimaryButton({
        label: this.busy ? this.t('registering_btn') : this.t('register_btn'),
        loading: this.busy,
        enabledState: !this.busy,
        btnTag: CohavoraTestTags.LOGIN_SUBMIT_BTN,
        onAction: () => {
          this.submitCurrentMode();
        }
      })
    }
    .width('100%')
  }

  @Builder
  private renderGuestForm() {
    Column({ space: 12 }) {
      Column({ space: 6 }) {
        Text(this.t('guest_nickname_label'))
          .fontSize(12)
          .fontWeight(FontWeight.Medium)
          .fontColor(this.palette().textSub)
        TextInput({ text: this.guestNicknameDraft, placeholder: this.t('guest_nickname_placeholder') })
          .id('cohavora_login_guest_nickname_input')
          .width('100%')
          .height(46)
          .borderRadius(14)
          .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
          .border({ width: 1, color: this.palette().border })
          .fontColor(this.palette().text)
          .placeholderColor(this.palette().textMuted)
          .enabled(!this.busy)
          .onChange((val: string) => {
            this.guestNicknameDraft = val;
            this.localErrorText = '';
          })
          .onSubmit(() => {
            this.submitCurrentMode();
          })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Start)

      Text(this.t('guest_hint'))
        .fontSize(12)
        .fontColor(this.palette().textSub)
        .lineHeight(18)
        .width('100%')

      CohavoraPrimaryButton({
        label: this.t('guest_submit_btn'),
        loading: this.busy,
        enabledState: !this.busy,
        btnTag: CohavoraTestTags.LOGIN_SUBMIT_BTN,
        onAction: () => {
          this.submitCurrentMode();
        }
      })
    }
    .width('100%')
  }

  build() {
    Stack({ alignContent: Alignment.Top }) {
      EffectBackground({ scene: EffectScene.FULL_WINDOW, input: this.effectInput })
      Scroll() {
      Column({ space: 0 }) {
        this.renderHeroHeader()

        Column({ space: 12 }) {
          if (this.infoText.trim().length > 0) {
            Column() {
              Text(this.infoText)
                .fontSize(12.5)
                .fontWeight(FontWeight.Medium)
                .fontColor(this.palette().warning)
                .width('100%')
            }
            .width('100%')
            .padding(12)
            .borderRadius(14)
            .backgroundColor(this.palette().warningSoft)
            .border({ width: 1, color: this.palette().warning })
          }

          CohavoraCard({ cardPadding: 16, cardRadius: 22 }) {
            Column({ space: 14 }) {
              Row({ space: 4 }) {
                this.renderSegmentTab(AuthMode.Account, this.t('tab_account'), CohavoraTestTags.LOGIN_TAB_ACCOUNT)
                this.renderSegmentTab(AuthMode.Register, this.t('tab_register'), CohavoraTestTags.LOGIN_TAB_REGISTER)
                if (this.showGuestTab) {
                  this.renderSegmentTab(AuthMode.Guest, this.t('tab_guest'), 'cohavora_login_tab_guest')
                }
              }
              .width('100%')
              .padding(4)
              .borderRadius(14)
              .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))

              if (this.authMode === AuthMode.Account || (!this.showGuestTab && this.authMode === AuthMode.Guest)) {
                this.renderAccountForm()
              } else if (this.authMode === AuthMode.Register) {
                this.renderRegisterForm()
              } else {
                this.renderGuestForm()
              }

              if (this.effectiveError().length > 0) {
                Column() {
                  Text(this.effectiveError())
                    .fontSize(12)
                    .fontWeight(FontWeight.Medium)
                    .fontColor(this.palette().danger)
                    .width('100%')
                }
                .id(CohavoraTestTags.LOGIN_ERROR_BANNER)
                .width('100%')
                .padding(10)
                .borderRadius(12)
                .backgroundColor(this.palette().dangerSoft)
                .border({ width: 1, color: this.palette().danger })
              }

              Row({ space: 6 }) {
                SymbolGlyph($r('sys.symbol.externaldrive'))
                  .fontSize(15)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
                Text(this.t('advanced_toggle'))
                  .fontSize(12.5)
                  .fontWeight(FontWeight.Medium)
                  .fontColor(this.palette().textSub)
                SymbolGlyph(this.showAdvanced ? $r('sys.symbol.chevron_up') : $r('sys.symbol.chevron_down'))
                  .fontSize(14)
                  .fontColor([this.palette().textSub])
                  .accessibilityLevel('no')
              }
              .id(CohavoraTestTags.LOGIN_ADVANCED_TOGGLE)
              .width('100%')
              .justifyContent(FlexAlign.Start)
              .alignItems(VerticalAlign.Center)
              .padding({ top: 4, bottom: 4 })
              .onClick(() => {
                this.getUIContext().animateTo({ duration: 180, curve: Curve.EaseOut }, () => {
                  this.showAdvanced = !this.showAdvanced;
                });
              })

              if (this.showAdvanced) {
                Column({ space: 10 }) {
                  Column({ space: 4 }) {
                    Text(this.t('server_url_label'))
                      .fontSize(11.5)
                      .fontColor(this.palette().textSub)
                    TextInput({ text: this.serverUrlDraft, placeholder: 'https://meet.cohavora.io' })
                      .id(CohavoraTestTags.LOGIN_SERVER_URL_INPUT)
                      .width('100%')
                      .height(42)
                      .borderRadius(12)
                      .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
                      .border({ width: 1, color: this.palette().border })
                      .fontColor(this.palette().text)
                      .onChange((val: string) => {
                        this.serverUrlEdited = true;
                        this.serverUrlDraft = val;
                      })
                  }
                  .width('100%')
                  .alignItems(HorizontalAlign.Start)

                  Column({ space: 4 }) {
                    Text(this.t('reg_url_label'))
                      .fontSize(11.5)
                      .fontColor(this.palette().textSub)
                    TextInput({ text: this.regUrlDraft, placeholder: 'https://auth.cohavora.io' })
                      .id(CohavoraTestTags.LOGIN_REG_URL_INPUT)
                      .width('100%')
                      .height(42)
                      .borderRadius(12)
                      .backgroundColor(inputGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
                      .border({ width: 1, color: this.palette().border })
                      .fontColor(this.palette().text)
                      .onChange((val: string) => {
                        this.regUrlEdited = true;
                        this.regUrlDraft = val;
                      })
                  }
                  .width('100%')
                  .alignItems(HorizontalAlign.Start)

                  Column() {
                    CohavoraSwitchRow({
                      title: this.t('allow_http_title'),
                      subtitle: this.t('allow_http_subtitle'),
                      isOn: this.allowHttpDraft,
                      switchTag: CohavoraTestTags.LOGIN_ALLOW_HTTP_SWITCH,
                      onToggle: (nextValue: boolean) => {
                        this.allowHttpEdited = true;
                        this.allowHttpDraft = nextValue;
                      }
                    })
                  }
                  .width('100%')
                  .padding({ left: 12, right: 12, top: 4, bottom: 4 })
                  .borderRadius(12)
                  .backgroundColor(cardAltGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
                }
                .width('100%')
              }
            }
          }

          Row({ space: 8 }) {
            StatusBadgePill({
              text: 'E2EE',
              tone: StatusBadgeTone.SUCCESS,
              showSymbol: true,
              symbolRes: $r('sys.symbol.lock_fill')
            })
            Text(this.t('footer_security'))
              .layoutWeight(1)
              .fontSize(11)
              .fontColor(this.palette().textSub)
            Text(`Cohavora Kernel ${EXPECTED_KERNEL_ABI_TAG}`)
              .fontSize(11)
              .fontColor(this.palette().textSub)
          }
          .width('100%')
          .justifyContent(FlexAlign.SpaceBetween)
          .alignItems(VerticalAlign.Center)
          .padding({ left: 10, right: 10, top: 6, bottom: 6 })
          .borderRadius(999)
          .backgroundColor(controlPillGlass(this.palette(), this.effectMode, this.panelOpacityDelta))
          .border({
            width: isSimpleEffectMode(this.effectMode) ? 0 : 1,
            color: this.palette().glassBorder
          })
        }
        .width('100%')
        .constraintSize({ maxWidth: 520 })
        .padding({
          left: 16,
          right: 16,
          top: 8,
          bottom: Math.max(24, this.bottomAvoidInsetVp + 16)
        })
      }
      .width('100%')
      .alignItems(HorizontalAlign.Center)
    }
    .width('100%')
    .height('100%')
    .backgroundColor('#00000000')
    .scrollBar(BarState.Off)
    .edgeEffect(EdgeEffect.Spring)
    }
    .id(CohavoraTestTags.LOGIN_SCREEN)
    .width('100%')
    .height('100%')
    .backgroundColor(this.palette().bg)
    .onTouch((event: TouchEvent) => this.effectInput.handle(event))
  }
}
