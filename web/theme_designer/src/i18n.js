// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Theme Designer — Localization (i18n) UMD Module.
// Default preference is 'auto' (matches system language; unmatched locales fall back to 'en').
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory();
  } else {
    root.CohavoraThemeDesignerI18n = factory();
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function () {
  'use strict';

  const SUPPORTED_LOCALES = Object.freeze(['en', 'zh-CN']);
  const DEFAULT_FALLBACK = 'en';
  const STORAGE_KEY = 'cohavora_theme_designer_lang';

  const DICTIONARIES = {
    en: {
      // App & Topbar
      'app.title': 'Cohavora Theme Designer — WebGL Shader & Bake-on-Export Studio',
      'topbar.brand': 'Cohavora Theme Designer',
      'topbar.toggleLeftAria': 'Toggle left sidebar',
      'topbar.toggleRightAria': 'Toggle right inspector',
      'badge.initial': 'WebGL',
      'badge.standalone': '{glVersion}',
      'badge.wasmReady': '{glVersion} · WASM',
      'badge.webglUnavailable': 'WebGL Unavailable',
      'topbar.mode': 'Mode',
      'topbar.modeTitle': 'Built-in shader mode (0, 1, 3..8; 2 reserved)',
      'topbar.modeAria': 'Visual Effect Mode',
      'mode.0': '0 · Simple',
      'mode.1': '1 · Nebula',
      'mode.3': '3 · Tide',
      'mode.4': '4 · Aurora',
      'mode.5': '5 · Orbit',
      'mode.6': '6 · Bokeh',
      'mode.7': '7 · Contours',
      'mode.8': '8 · Custom (Layers)',
      'tone.groupAria': 'UI Surface Tone',
      'tone.light': 'Light',
      'tone.dark': 'Dark',
      'tone.teal': 'Teal',
      'topbar.overlay': 'Preview',
      'topbar.overlayTitle': 'Preview UI overlay mockup',
      'topbar.overlayAria': 'UI Mockup Overlay',
      'overlay.none': 'Pure Canvas',
      'overlay.login': 'Login',
      'overlay.home': 'Home',
      'overlay.contacts': 'Contacts',
      'overlay.settings': 'Settings',
      'overlay.meeting': 'Meeting',
      'device.groupAria': 'Device Preview Budget',
      'device.desktop': 'Desktop',
      'device.mobile': 'Mobile',
      'action.import': 'Import',
      'action.shareCode': 'Share Code',
      'action.exportZip': 'Export .cohatheme',
      'lang.aria': 'Language',
      'lang.title': 'Interface language',
      'lang.auto': 'Auto (System)',
      'lang.zhCN': '简体中文',
      'lang.en': 'English',

      // Left Sidebar — Theme Package
      'sidebar.leftAria': 'Layers and Theme Settings',
      'theme.heading': 'Theme Package',
      'theme.reset': 'Reset',
      'theme.name': 'Name',
      'theme.id': 'ID',
      'theme.author': 'Author',
      'theme.tonePolicy': 'Tone Policy',
      'theme.bg': 'Background',
      'theme.bgPickerAria': 'Background color picker',
      'theme.bgHexAria': 'Background hex',
      'theme.glassOverrides': 'Glass Overrides (Optional)',
      'tonePolicy.auto': 'Auto',
      'tonePolicy.forceLight': 'Force Light',
      'tonePolicy.forceDark': 'Force Dark',
      'tonePolicy.forceTeal': 'Force Teal',
      'glass.header': 'Header',
      'glass.sidebar': 'Sidebar',
      'glass.card': 'Card',
      'glass.bubble': 'Bubble',
      'glass.input': 'Input',
      'glass.popup': 'Popup',
      'glass.auto': 'auto',
      'glass.overrideTitle': 'Override {key}',

      // Left Sidebar — Wallpaper & Bake
      'wallpaper.heading': 'Wallpaper & Bake',
      'wallpaper.clear': 'Clear',
      'wallpaper.dropBefore': 'Drop wallpaper or ',
      'wallpaper.dropBrowse': 'browse',
      'wallpaper.dropAfter': ' (PNG/JPG/WebP)',
      'wallpaper.preBlur': 'Pre-Blur',
      'wallpaper.brightness': 'Brightness',
      'wallpaper.luma': 'Luma:',
      'wallpaper.var': 'Var:',
      'wallpaper.minScrim': 'Min Scrim:',

      // Left Sidebar — Scene Presets
      'scenePresets.heading': 'Scene Presets',
      'scenePreset.auroraNight': 'Aurora Night',
      'scenePreset.fireflyNight': 'Firefly Night',
      'scenePreset.goldenTide': 'Golden Tide',
      'scenePreset.dreamGlow': 'Dream Glow',
      'scenePreset.lightAurora': 'Light Aurora',

      // Left Sidebar — Effect Templates
      'templates.heading': 'Effect Templates',
      'template.fireflies': 'Fireflies',
      'template.meteor': 'Meteor',
      'template.snow': 'Snow',
      'template.galaxy': 'Galaxy',

      // Left Sidebar — Layers
      'layers.heading': 'Layers',
      'layers.addAria': 'New layer type',
      'layers.addBtn': '+ Add',
      'layers.importBtn': 'Import .cohalayer.json',
      'layers.exportBtn': 'Export Layer',
      'layers.listAria': 'Composable Theme Layers',
      'layers.defaultName': '{type} Layer',
      'layers.copySuffix': ' Copy',
      'layers.undo': 'Undo',
      'anim.timeline': "Timeline",
      'anim.play': "Play",
      'anim.pause': "Pause",
      'anim.duration': "Duration",
      'anim.loop': "Loop",
      'anim.add': "＋ Key",
      'anim.remove': "Delete key",
      'anim.ease': "Interpolation",
      'anim.linear': "Linear",
      'anim.smooth': "Smooth",
      'anim.hold': "Hold",
      'anim.seek': "Playhead",
      'anim.hint': "Add a key, then scrub and edit opacity, scale, offsets, angle, glow, size or path. Drag diamonds to retime.",
      'anim.guides': "Guides",
      'anim.snap': "Snap",
      'anim.bypass': "Hold Alt to bypass snapping",
      'anim.stops': "Gradient stops",
      'anim.color': "Stop color",
      'anim.at': "Position",
      'anim.insert': "Add stop",
      'anim.drop': "Remove stop",
      'anim.stopHint': "Double-click the ramp to insert a stop. Drag to move. Up to 8 stops.",
      'anim.warn': "The client format saves current keyframed values and the two gradient endpoints only. Keep the local draft to edit the full animation. Continue?",
      'edit.all': "All",
      'edit.group': "Group",
      'edit.release': "Ungroup",
      'edit.hide': "Hide",
      'edit.show': "Show",
      'edit.solo': "Solo",
      'edit.exitSolo': "Exit solo",
      'edit.name': "Group",
      'edit.selected': "{count} selected · Ctrl / Shift to extend",
      'edit.out': "Zoom out",
      'edit.in': "Zoom in",
      'edit.fit': "Reset zoom and pan",
      'edit.pan': "Pan",
      'edit.panHint': "Drag to pan, or hold Space. Wheel to zoom.",
      'edit.pin': "Set before",
      'edit.pinHint': "Capture current background for comparison",
      'edit.saved': "Before state saved",
      'edit.compare': "Compare",
      'edit.before': "Before",
      'edit.after': "After",
      'studio.full': "Full screen",
      'studio.exit': "Exit full screen",
      'studio.basic': "Layer settings",
      'studio.visual': "Color & transform",
      'studio.local': "Local draft",
      'studio.clear': "Clear",
      'studio.saved': "Saved locally",
      'studio.restored': "Draft restored",
      'studio.saving': "Saving…",
      'studio.failed': "Storage unavailable",
      'studio.confirm': "Clear the local draft? The current canvas stays open. The next edit will save a new draft.",
      'studio.cleared': "Draft cleared",
      'studio.drag': "Drag to reorder",
      'studio.invalid': "Draft not restored",
      'layers.redo': 'Redo',
      'layers.particleSuffix': '{count} pts',
      'layers.moveUp': 'Move Up',
      'layers.moveDown': 'Move Down',
      'layers.duplicate': 'Duplicate Layer',
      'layers.toggleLock': 'Toggle Lock',
      'layers.toggleVisible': 'Toggle Visibility',
      'layers.delete': 'Delete Layer',
      'layerType.gradient': 'Gradient',
      'layerType.image': 'Image',
      'layerType.nebula': 'Nebula',
      'layerType.tide': 'Tide',
      'layerType.aurora': 'Aurora',
      'layerType.orbit': 'Orbit',
      'layerType.bokeh': 'Bokeh',
      'layerType.contours': 'Contours',
      'layerType.particles': 'Particles',
      'layerType.ribbon': 'Ribbon',
      'layerType.path': 'Path (Bezier)',

      // Left Sidebar — GPU Budget
      'budget.aria': 'Real-time GPU Budget Meter',
      'budget.heading': 'GPU Budget',
      'budget.fps': '{fps} FPS',
      'budget.layers': 'Layers',
      'budget.desktopParticles': 'Desktop Particles',
      'budget.mobileParticles': 'Mobile Particles',
      'budget.decodedPixels': 'Decoded Pixels',

      // Center Stage & HUD
      'stage.aria': 'Live WebGL Preview Stage',
      'stage.canvasAria': 'Cohavora WebGL Theme Canvas',
      'hud.intensity': 'Intensity',
      'hud.reach': 'Trail Reach',
      'hud.pathHandles': 'Path Handles',
      'hud.cursorHint': 'Move cursor on stage to test trail response',

      // Right Sidebar — Inspector
      'inspector.aria': 'Layer Inspector',
      'inspector.heading': 'Layer Inspector',
      'inspector.headingIndex': 'Inspector · #{index}',
      'inspector.lock': 'Lock',
      'inspector.unlock': 'Unlock',
      'inspector.empty': 'Select or add a layer to inspect its parameters.',
      'inspector.lockedBanner': 'Layer is locked. Unlock to edit properties.',
      'inspector.title': 'Title',
      'inspector.titlePlaceholder': 'Layer name',
      'inspector.type': 'Type',
      'inspector.blend': 'Blend Mode',
      'inspector.visible': 'Visible',
      'inspector.colorStart': 'Color Start',
      'inspector.colorEnd': 'Color End',
      'inspector.opacity': 'Opacity',
      'inspector.speed': 'Speed',
      'inspector.angle': 'Angle',
      'inspector.scale': 'Scale',
      'inspector.offsetX': 'Offset X',
      'inspector.offsetY': 'Offset Y',
      'inspector.blur': 'Layer Blur',
      'inspector.sectionParticles': 'Particles & Motion',
      'inspector.shape': 'Shape',
      'inspector.motion': 'Motion',
      'inspector.count': 'Count',
      'inspector.size': 'Size',
      'inspector.glow': 'Glow',
      'inspector.spread': 'Spread',
      'inspector.density': 'Density',
      'inspector.sectionTrail': 'Pointer Trail Reaction',
      'inspector.reaction': 'Reaction',
      'inspector.rebound': 'Rebound (ms)',
      'inspector.radius': 'Radius',
      'inspector.strength': 'Strength',
      'inspector.bezierHeading': 'Bezier Path (0..100%)',
      'inspector.bezierReset': 'Reset',
      'inspector.bezierHint': 'Enable "Path Handles" below or select a Path / Along-Path layer to drag P0–P3 on canvas.',
      'inspector.assetPath': 'Asset Path:',

      // Inspector Enums
      'blend.normal': 'Normal',
      'blend.additive': 'Additive',
      'blend.screen': 'Screen',
      'blend.multiply': 'Multiply',
      'shape.dot': 'Dot',
      'shape.star': 'Star',
      'shape.snowflake': 'Snowflake',
      'shape.streak': 'Streak',
      'motion.float': 'Float',
      'motion.meteor': 'Meteor',
      'motion.snow': 'Snow',
      'motion.galaxy': 'Galaxy',
      'motion.alongPath': 'Along Path',
      'reaction.none': 'None',
      'reaction.repel': 'Repel',
      'reaction.attract': 'Attract',
      'reaction.follow': 'Follow',

      // Default Theme Layer Names
      'defaultTheme.gradTitle': 'Deep Sky Gradient',
      'defaultTheme.auroraTitle': 'Polar Curtain',
      'defaultTheme.particlesTitle': 'Starlight Motes',
      'defaultTheme.wallpaperTitle': 'Wallpaper',
      'defaultTheme.importedName': 'Imported Theme',

      // Mockups (5 overlays + mobile frame)
      'mock.mobile.statusTime': '9:41',
      'mock.mobile.tabHome': 'Home',
      'mock.mobile.tabContacts': 'Contacts',
      'mock.mobile.tabSettings': 'Settings',
      'mock.mobile.space': 'Cohavora Space',
      'mock.mobile.tagline': 'HD secure collaboration anywhere',
      'mock.mobile.e2eeReady': 'E2EE Ready',
      'mock.mobile.quickMeeting': 'Quick Meet',
      'mock.mobile.enterCode': 'Enter Code',
      'mock.mobile.wirelessShare': 'Cast',
      'mock.mobile.aiTitle': 'AI Meeting Assistant',
      'mock.mobile.aiDesc': 'Schedules, devices, preferences & quick join',

      'mock.bar.date': 'Dec 19 · Sat',
      'mock.bar.navMeetings': 'Meetings',
      'mock.bar.navContacts': 'Contacts',
      'mock.bar.copilot': 'Copilot',
      'mock.bar.settingsAria': 'Open settings',
      'mock.bar.user': 't6',
      'mock.live.text': "In Meeting · t6's Quick Meeting",
      'mock.live.back': 'Back to Meeting',

      'mock.copilot.header': 'Chat',
      'mock.copilot.newChat': 'AI Assistant · New Chat',
      'mock.copilot.greeting': 'Ask AI Assistant, summarize key points, or draft a meeting agenda.',
      'mock.copilot.placeholder': 'Ask Copilot (/ commands, # context)',
      'mock.copilot.model': 'OpenAI · GPT-5.4',
      'mock.copilot.status': 'Interactive | Manual Approval',
      'mock.copilot.closeAria': 'Close Copilot',

      'mock.login.subtitle': 'Open-source Audio & Video Meeting',
      'mock.login.closeAria': 'Back to home',
      'mock.login.tabAccount': 'Sign In',
      'mock.login.tabRegister': 'Create Account',
      'mock.login.tabGuest': 'Guest Access',
      'mock.login.accountLabel': 'Account / Phone',
      'mock.login.accountPlaceholder': 'Enter phone or account',
      'mock.login.nicknameLabel': 'Display Name',
      'mock.login.nicknamePlaceholder': 'Enter nickname',
      'mock.login.passwordLabel': 'Password',
      'mock.login.setPasswordLabel': 'Set Password',
      'mock.login.confirmPasswordLabel': 'Confirm Password',
      'mock.login.confirmPasswordPlaceholder': 'Enter password again',
      'mock.login.showPw': 'Show',
      'mock.login.hidePw': 'Hide',
      'mock.login.remember': 'Remember me',
      'mock.login.autoLogin': 'Auto sign-in',
      'mock.login.signIn': 'Sign In',
      'mock.login.registerBtn': 'Create Account',
      'mock.login.guestNote': 'Enter a display name to join meetings or test local audio/video without an account.',
      'mock.login.guestLabel': 'Guest Display Name',
      'mock.login.guestPlaceholder': 'e.g. Alice',
      'mock.login.guestBtn': 'Continue as Guest',
      'mock.login.previewHint': 'Layout preview · Click button to simulate entering Home',
      'mock.login.serverSettings': 'Server Settings',
      'mock.login.httpsBadge': 'HTTPS Encrypted',
      'mock.login.serverLine1': 'Meeting API: https://api.example.com',
      'mock.login.serverLine2': 'Auth Service: Default endpoint',

      'mock.home.startInstant': 'Start Instant',
      'mock.home.joinPlaceholder': 'Enter 9-digit meeting ID or click Join...',
      'mock.home.joinBtn': 'Join',
      'mock.home.scheduleBtn': 'Schedule',
      'mock.home.shareScreenBtn': 'Share Screen',
      'mock.home.allMeetings': 'All Meetings',
      'mock.home.upcomingTitle': 'Upcoming Meetings',
      'mock.home.refresh': 'Refresh',
      'mock.home.dateHeading': 'Saturday, December 19, 2026',
      'mock.home.itemTitle': "t6's Quick Meeting",
      'mock.home.itemMeta': 't6 · ID 000000839',
      'mock.home.presetLabel': 'Join Preset',
      'mock.home.micOn': 'Mic: On',
      'mock.home.micOff': 'Mic: Off',
      'mock.home.camOn': 'Cam: On',
      'mock.home.camOff': 'Cam: Off',
      'mock.home.encryptDemand': 'E2EE: On Demand',
      'mock.home.encryptOn': 'E2EE: Enabled',
      'mock.home.moreSettings': 'More Settings',

      'mock.contacts.searchPlaceholder': 'Search',
      'mock.contacts.newRequests': 'New Requests',
      'mock.contacts.tabContacts': 'Contacts',
      'mock.contacts.tabOrg': 'Directory',
      'mock.contacts.starred': 'Starred',
      'mock.contacts.myContacts': 'My Contacts',
      'mock.contacts.blocked': 'Blocked',
      'mock.contacts.person1': 'Lin Xiao',
      'mock.contacts.person1Status': 'Online',
      'mock.contacts.person2': 'Gu Yan',
      'mock.contacts.person2Status': 'In Meeting',
      'mock.contacts.person3': 'Zhou Ning',
      'mock.contacts.person3Status': 'Available',
      'mock.contacts.orgDesign': 'Design Team',
      'mock.contacts.orgEng': 'Engineering Team',
      'mock.contacts.orgOps': 'Operations Team',
      'mock.contacts.emptyHint': 'Select a contact or colleague to view card, start a 1v1 call, or schedule a meeting.',

      'mock.settings.title': 'Settings',
      'mock.settings.searchPlaceholder': 'Search settings...',
      'mock.settings.groupPrefs': 'Preferences',
      'mock.settings.navGeneral': 'General',
      'mock.settings.navVideo': 'Video',
      'mock.settings.navAudio': 'Audio',
      'mock.settings.groupAdv': 'Advanced & Integrations',
      'mock.settings.navSecurity': 'Security',
      'mock.settings.navAi': 'AI Assistant',
      'mock.settings.navAbout': 'About',
      'mock.settings.cardAppearance': 'Appearance & Language',
      'mock.settings.themeLabel': 'Aurora',
      'mock.settings.toneSystem': 'System',
      'mock.settings.toneLight': 'Light',
      'mock.settings.toneDark': 'Dark',
      'mock.settings.toneTeal': 'Teal',
      'mock.settings.langLabel': 'Language',
      'mock.settings.langFollow': 'Follow System',
      'mock.settings.cardJoinPrefs': 'Join Defaults',
      'mock.settings.prefCam': 'Turn on camera when joining',
      'mock.settings.prefMic': 'Turn on microphone when joining',
      'mock.settings.prefAudio': 'Use computer audio when joining',

      'mock.meeting.id': '000000839',
      'mock.meeting.timer': '00:03',
      'mock.meeting.agentOffline': 'Agent Offline',
      'mock.meeting.layoutRight': 'Side Layout',
      'mock.meeting.layoutGrid': '4-Grid',
      'mock.meeting.console': 'Console',
      'mock.meeting.warnNoE2ee': 'End-to-end encryption is not enabled.',
      'mock.meeting.dx11Badge': 'DX11 Isolated',
      'mock.meeting.me': 't6 (You)',
      'mock.meeting.sideParticipants': 'Participants',
      'mock.meeting.sideChat': 'Chat',
      'mock.meeting.sideAi': 'AI Assistant',
      'mock.meeting.chatWelcome': 'Welcome to the meeting.',
      'mock.meeting.danmakuPlaceholder': 'Send danmaku...',
      'mock.meeting.askCopilot': 'Ask Copilot',
      'mock.meeting.sendMsg': 'Send message',
      'mock.meeting.aiShort': 'AI',
      'mock.meeting.leaveAria': 'Leave meeting',

      // Modals
      'modal.defaultTitle': 'Export / Import Theme',
      'modal.closeAria': 'Close dialog',
      'modal.exportTitle': 'Export .cohatheme Package',
      'modal.archiveSize': 'Archive Size:',
      'modal.archiveSizeValue': '{kb} KB (limit 20 MB)',
      'modal.bakeStatus': 'Bake Status:',
      'modal.bakeProcedural': 'Pure procedural theme (no wallpaper asset).',
      'modal.bakeDetail': 'Baked desktop {dw}×{dh} ({dkb} KB), mobile {mw}×{mh} ({mkb} KB), poster {pw}×{ph} ({pkb} KB).',
      'modal.validator': 'Validator:',
      'modal.validatorStandalone': 'Standalone JS validation',
      'modal.validatorWasmZipPass': 'WASM C++ cohavora_fx_validate_zip PASS',
      'modal.validatorWasmSharePass': 'WASM C++ cohavora_fx_validate_share_code PASS',
      'modal.downloadBtn': 'Download .cohatheme',
      'modal.closeBtn': 'Close',
      'modal.shareTitle': 'Share Procedural Theme (cohatheme1:)',
      'modal.shareLen': 'Share Code Length:',
      'modal.shareLenValue': '{len} / {max} chars',
      'modal.shareNote': 'Note: Share codes are pure procedural configs (images/luminance omitted per C++ spec).',
      'modal.copyBtn': 'Copy cohatheme1:',
      'modal.importTitle': 'Import .cohatheme / cohatheme1: / theme.json',
      'modal.importPlaceholder': 'Paste a cohatheme1:... share code or theme.json text here, or choose a .cohatheme file above...',
      'modal.importTextBtn': 'Import Text',
      'modal.cancelBtn': 'Cancel',

      // Toasts & Runtime Errors
      'toast.webglInitFail': 'WebGL failed to initialize.',
      'toast.maxLayers': 'Maximum {max} layers reached.',
      'toast.maxDuplicate': 'Cannot duplicate: max {max} layers reached.',
      'toast.wallpaperLayerFull': 'Wallpaper loaded, but layer list is at {max}/{max} max.',
      'toast.wallpaperLoaded': 'Wallpaper loaded into GPU texture.',
      'toast.wallpaperDecodeFail': 'Failed to decode wallpaper image.',
      'toast.bakingAssets': 'Baking wallpaper assets (desktop/mobile/poster WebP)...',
      'toast.exportFail': 'Export failed: {code} — {message}',
      'toast.wasmFail': 'WASM validation failed: {message}',
      'toast.downloaded': 'Downloaded {filename}',
      'toast.exportErr': 'Export error: {message}',
      'toast.shareFail': 'Share code failed: {code} — {message}',
      'toast.wasmShareFail': 'WASM share code check failed: {message}',
      'toast.copiedShare': 'Copied cohatheme1: share code to clipboard.',
      'toast.copiedShareShort': 'Copied share code.',
      'toast.importZipFail': 'Import ZIP failed: {code} — {message}',
      'toast.importedZip': 'Imported .cohatheme: {name}',
      'toast.invalidJson': 'Invalid JSON syntax.',
      'toast.importFail': 'Import failed: {code} — {message}',
      'toast.importedTheme': 'Imported theme: {name}',
      'toast.resetTheme': 'Reset to Aurora Custom default theme.',
      'toast.addedTemplate': 'Added template: {title}',
      'toast.appliedPreset': 'Applied preset: {title}',
      'toast.invalidLayerJson': 'Invalid .cohalayer.json: {message}',
      'toast.importedLayer': 'Imported layer template: {title}',
      'toast.selectLayerExport': 'Select a layer to export.',
      'toast.layerExportErr': 'Layer export error: {message}',
      'toast.exportedLayer': 'Exported {filename}',
    },

    'zh-CN': {
      // App & Topbar
      'app.title': 'Cohavora 主题设计器 — WebGL 着色器与导出烘焙工坊',
      'topbar.brand': 'Cohavora 主题设计器',
      'topbar.toggleLeftAria': '展开或收起左侧栏',
      'topbar.toggleRightAria': '展开或收起右侧检查器',
      'badge.initial': 'WebGL · 独立模式',
      'badge.standalone': '{glVersion} · 独立模式',
      'badge.wasmReady': '{glVersion} · WASM C++',
      'badge.webglUnavailable': 'WebGL 不可用',
      'topbar.mode': '模式',
      'topbar.modeTitle': '内置着色器模式（0, 1, 3..8；2 已保留）',
      'topbar.modeAria': '视觉效果模式',
      'mode.0': '0 · 简约',
      'mode.1': '1 · 环绕星云',
      'mode.3': '3 · 星潮',
      'mode.4': '4 · 极光帷幕',
      'mode.5': '5 · 星环',
      'mode.6': '6 · 琉璃光斑',
      'mode.7': '7 · 山海等高线',
      'mode.8': '8 · 自定义（图层）',
      'tone.groupAria': '界面表面色调',
      'tone.light': '浅色',
      'tone.dark': '深色',
      'tone.teal': '青绿',
      'topbar.overlay': '预览',
      'topbar.overlayTitle': '预览模拟界面叠加层',
      'topbar.overlayAria': '模拟界面叠加层',
      'overlay.none': '纯画布',
      'overlay.login': '登录页',
      'overlay.home': '会议首页',
      'overlay.contacts': '通讯录',
      'overlay.settings': '设置页',
      'overlay.meeting': '会中界面',
      'device.groupAria': '设备预览预算',
      'device.desktop': '桌面端',
      'device.mobile': '移动端',
      'action.import': '导入',
      'action.shareCode': '分享码',
      'action.exportZip': '导出 .cohatheme',
      'lang.aria': '界面语言',
      'lang.title': '界面语言',
      'lang.auto': '跟随系统',
      'lang.zhCN': '简体中文',
      'lang.en': 'English',

      // Left Sidebar — Theme Package
      'sidebar.leftAria': '图层与主题设置',
      'theme.heading': '主题包信息',
      'theme.reset': '重置',
      'theme.name': '名称',
      'theme.id': 'ID',
      'theme.author': '作者',
      'theme.tonePolicy': '色调策略',
      'theme.bg': '背景色',
      'theme.bgPickerAria': '背景颜色选择器',
      'theme.bgHexAria': '背景色十六进制值',
      'theme.glassOverrides': '玻璃不透明度覆写（可选）',
      'tonePolicy.auto': '自动',
      'tonePolicy.forceLight': '强制浅色',
      'tonePolicy.forceDark': '强制深色',
      'tonePolicy.forceTeal': '强制青绿',
      'glass.header': '顶栏',
      'glass.sidebar': '侧栏',
      'glass.card': '卡片',
      'glass.bubble': '气泡',
      'glass.input': '输入框',
      'glass.popup': '弹层',
      'glass.auto': '自动',
      'glass.overrideTitle': '覆写 {key}',

      // Left Sidebar — Wallpaper & Bake
      'wallpaper.heading': '壁纸与烘焙',
      'wallpaper.clear': '清除',
      'wallpaper.dropBefore': '拖入壁纸或',
      'wallpaper.dropBrowse': '浏览文件',
      'wallpaper.dropAfter': '（PNG/JPG/WebP）',
      'wallpaper.preBlur': '预模糊',
      'wallpaper.brightness': '亮度',
      'wallpaper.luma': '亮度:',
      'wallpaper.var': '方差:',
      'wallpaper.minScrim': '最小遮罩:',

      // Left Sidebar — Scene Presets
      'scenePresets.heading': '组合作品预设',
      'scenePreset.auroraNight': '极夜星河',
      'scenePreset.fireflyNight': '流萤夜曲',
      'scenePreset.goldenTide': '金色潮汐',
      'scenePreset.dreamGlow': '微光梦境',
      'scenePreset.lightAurora': '浅蓝极光',

      // Left Sidebar — Effect Templates
      'templates.heading': '效果预设模板',
      'template.fireflies': '萤火虫',
      'template.meteor': '流星雨',
      'template.snow': '雪花',
      'template.galaxy': '银河',

      // Left Sidebar — Layers
      'layers.heading': '图层',
      'layers.addAria': '新增图层类型',
      'layers.addBtn': '+ 添加',
      'layers.importBtn': '导入 .cohalayer.json',
      'layers.exportBtn': '导出图层',
      'layers.listAria': '可组合主题图层',
      'layers.defaultName': '{type}图层',
      'layers.copySuffix': ' 副本',
      'layers.undo': '撤销',
      'anim.timeline': "时间轴",
      'anim.play': "播放",
      'anim.pause': "暂停",
      'anim.duration': "时长",
      'anim.loop': "循环",
      'anim.add': "＋ 关键帧",
      'anim.remove': "删帧",
      'anim.ease': "插值方式",
      'anim.linear': "线性",
      'anim.smooth': "缓入缓出",
      'anim.hold': "保持",
      'anim.seek': "播放头",
      'anim.hint': "先添加关键帧，再移动播放头，调整不透明度、缩放、偏移、角度、辉光、尺寸或路径可自动补帧。拖动菱形调整时间。",
      'anim.guides': "辅助线",
      'anim.snap': "吸附",
      'anim.bypass': "按住 Alt 临时关闭吸附",
      'anim.stops': "渐变色标",
      'anim.color': "色标颜色",
      'anim.at': "位置",
      'anim.insert': "添加色标",
      'anim.drop': "删除色标",
      'anim.stopHint': "双击色带添加色标，拖动调整位置，最多 8 个。",
      'anim.warn': "客户端格式只保留播放头处的关键帧参数和渐变的首尾两色。请保留本地草稿以继续编辑完整效果。继续导出？",
      'edit.all': "全选",
      'edit.group': "编组",
      'edit.release': "解组",
      'edit.hide': "隐藏",
      'edit.show': "显示",
      'edit.solo': "独显",
      'edit.exitSolo': "退出独显",
      'edit.name': "组",
      'edit.selected': "已选 {count} 层 · Ctrl 加选 / Shift 连选",
      'edit.out': "缩小",
      'edit.in': "放大",
      'edit.fit': "重置缩放与平移",
      'edit.pan': "平移",
      'edit.panHint': "拖动画布或按住空格拖动，滚轮缩放",
      'edit.pin': "设为原稿",
      'edit.pinHint': "以当前背景作为对比基准",
      'edit.saved': "已记录当前背景",
      'edit.compare': "对比",
      'edit.before': "调整前",
      'edit.after': "调整后",
      'studio.full': "全屏编辑",
      'studio.exit': "退出全屏",
      'studio.basic': "图层设置",
      'studio.visual': "颜色与变换",
      'studio.local': "本地草稿",
      'studio.clear': "清除",
      'studio.saved': "已保存到本机",
      'studio.restored': "已恢复草稿",
      'studio.saving': "正在保存…",
      'studio.failed': "本地保存不可用",
      'studio.confirm': "清除本地草稿？当前画布会保留，下次编辑时将重新保存。",
      'studio.cleared': "草稿已清除",
      'studio.drag': "拖动排序",
      'studio.invalid': "草稿未能恢复",
      'layers.redo': '重做',
      'layers.particleSuffix': '{count}粒',
      'layers.moveUp': '上移',
      'layers.moveDown': '下移',
      'layers.duplicate': '复制图层',
      'layers.toggleLock': '锁定/解锁',
      'layers.toggleVisible': '显示/隐藏',
      'layers.delete': '删除图层',
      'layerType.gradient': '渐变',
      'layerType.image': '图片',
      'layerType.nebula': '环绕星云',
      'layerType.tide': '星潮',
      'layerType.aurora': '极光帷幕',
      'layerType.orbit': '星环',
      'layerType.bokeh': '琉璃光斑',
      'layerType.contours': '山海等高线',
      'layerType.particles': '粒子',
      'layerType.ribbon': '丝带',
      'layerType.path': '路径（贝塞尔）',

      // Left Sidebar — GPU Budget
      'budget.aria': '实时 GPU 预算监控',
      'budget.heading': 'GPU 预算',
      'budget.fps': '{fps} FPS',
      'budget.layers': '图层数',
      'budget.desktopParticles': '桌面端粒子',
      'budget.mobileParticles': '移动端粒子',
      'budget.decodedPixels': '解码像素',

      // Center Stage & HUD
      'stage.aria': '实时 WebGL 预览画布',
      'stage.canvasAria': 'Cohavora WebGL 主题画布',
      'hud.intensity': '强度',
      'hud.reach': '轨迹范围',
      'hud.pathHandles': '路径控制点',
      'hud.cursorHint': '移动鼠标体验轨迹避让响应',

      // Right Sidebar — Inspector
      'inspector.aria': '图层属性检查器',
      'inspector.heading': '图层检查器',
      'inspector.headingIndex': '检查器 · #{index}',
      'inspector.lock': '锁定',
      'inspector.unlock': '解锁',
      'inspector.empty': '请选择或添加一个图层以编辑属性。',
      'inspector.lockedBanner': '当前图层已锁定，解锁后可编辑属性。',
      'inspector.title': '名称',
      'inspector.titlePlaceholder': '图层名称',
      'inspector.type': '类型',
      'inspector.blend': '混合模式',
      'inspector.visible': '可见',
      'inspector.colorStart': '起始颜色',
      'inspector.colorEnd': '结束颜色',
      'inspector.opacity': '不透明度',
      'inspector.speed': '速度',
      'inspector.angle': '角度',
      'inspector.scale': '缩放',
      'inspector.offsetX': 'X 偏移',
      'inspector.offsetY': 'Y 偏移',
      'inspector.blur': '图层模糊',
      'inspector.sectionParticles': '粒子与运动',
      'inspector.shape': '形状',
      'inspector.motion': '运动',
      'inspector.count': '数量',
      'inspector.size': '大小',
      'inspector.glow': '辉光',
      'inspector.spread': '扩散',
      'inspector.density': '密度',
      'inspector.sectionTrail': '鼠标轨迹响应',
      'inspector.reaction': '响应模式',
      'inspector.rebound': '回弹 (ms)',
      'inspector.radius': '半径',
      'inspector.strength': '力度',
      'inspector.bezierHeading': '贝塞尔路径（0..100%）',
      'inspector.bezierReset': '重置',
      'inspector.bezierHint': '勾选底部“路径控制点”或选中路径/沿路径粒子图层后，可在画布上直接拖动 P0–P3。',
      'inspector.assetPath': '资源路径：',

      // Inspector Enums
      'blend.normal': '正常',
      'blend.additive': '叠加发光',
      'blend.screen': '滤色',
      'blend.multiply': '正片叠底',
      'shape.dot': '圆点',
      'shape.star': '星芒',
      'shape.snowflake': '雪花',
      'shape.streak': '流光',
      'motion.float': '漂浮',
      'motion.meteor': '流星',
      'motion.snow': '降雪',
      'motion.galaxy': '星系',
      'motion.alongPath': '沿路径',
      'reaction.none': '无',
      'reaction.repel': '排斥',
      'reaction.attract': '吸引',
      'reaction.follow': '跟随',

      // Default Theme Layer Names
      'defaultTheme.gradTitle': '深空渐变',
      'defaultTheme.auroraTitle': '极光帷幕',
      'defaultTheme.particlesTitle': '星尘微粒',
      'defaultTheme.wallpaperTitle': '壁纸背景',
      'defaultTheme.importedName': '导入主题',

      // Mockups (5 overlays + mobile frame)
      'mock.mobile.statusTime': '9:41',
      'mock.mobile.tabHome': '首页',
      'mock.mobile.tabContacts': '通讯录',
      'mock.mobile.tabSettings': '设置',
      'mock.mobile.space': 'Cohavora 协作空间',
      'mock.mobile.tagline': '随时随地开启高清安全协作',
      'mock.mobile.e2eeReady': 'E2EE 就绪',
      'mock.mobile.quickMeeting': '快速会议',
      'mock.mobile.enterCode': '输入会议号',
      'mock.mobile.wirelessShare': '无线共享',
      'mock.mobile.aiTitle': 'AI 会议助手',
      'mock.mobile.aiDesc': '查日程、查设备、调偏好或一键入会',

      'mock.bar.date': '12月19日 · 周六',
      'mock.bar.navMeetings': '会议',
      'mock.bar.navContacts': '通讯录',
      'mock.bar.copilot': 'Copilot',
      'mock.bar.settingsAria': '打开设置',
      'mock.bar.user': 't6',
      'mock.live.text': 'In Meeting · t6 的快速会议',
      'mock.live.back': '回到会议',

      'mock.copilot.header': '聊天',
      'mock.copilot.newChat': 'AI 助手 · 新对话',
      'mock.copilot.greeting': '可以向 AI 助手提问、整理会议要点或起草会议议程。',
      'mock.copilot.placeholder': '向 Copilot 提问（支持 / 指令、# 上下文）',
      'mock.copilot.model': 'OpenAI · GPT-5.4',
      'mock.copilot.status': '交互模式 | 手动授权',
      'mock.copilot.closeAria': '关闭助手',

      'mock.login.subtitle': '开源音视频会议客户端',
      'mock.login.closeAria': '返回会议首页',
      'mock.login.tabAccount': '账号登录',
      'mock.login.tabRegister': '创建账号',
      'mock.login.tabGuest': '访客访问',
      'mock.login.accountLabel': '账号 / 手机号',
      'mock.login.accountPlaceholder': '请输入手机号或账号',
      'mock.login.nicknameLabel': '显示昵称',
      'mock.login.nicknamePlaceholder': '请输入昵称',
      'mock.login.passwordLabel': '登录密码',
      'mock.login.setPasswordLabel': '设置密码',
      'mock.login.confirmPasswordLabel': '确认密码',
      'mock.login.confirmPasswordPlaceholder': '再次输入密码',
      'mock.login.showPw': '显示',
      'mock.login.hidePw': '隐藏',
      'mock.login.remember': '记住登录',
      'mock.login.autoLogin': '自动登录',
      'mock.login.signIn': '登录',
      'mock.login.registerBtn': '注册',
      'mock.login.guestNote': '输入显示名称，无需创建账号即可加入会议或测试本地音视频功能。',
      'mock.login.guestLabel': '访客显示名称',
      'mock.login.guestPlaceholder': '例如 Alice',
      'mock.login.guestBtn': '以访客身份继续',
      'mock.login.previewHint': '仅预览布局 · 点击按钮模拟进入首页',
      'mock.login.serverSettings': '服务器设置',
      'mock.login.httpsBadge': 'HTTPS 加密',
      'mock.login.serverLine1': '会议服务：https://api.example.com',
      'mock.login.serverLine2': '注册服务：使用默认地址',

      'mock.home.startInstant': '发起即时会议',
      'mock.home.joinPlaceholder': '输入 9 位会议号加入，或直接点击加入…',
      'mock.home.joinBtn': '加入',
      'mock.home.scheduleBtn': '预定会议',
      'mock.home.shareScreenBtn': '共享屏幕',
      'mock.home.allMeetings': '全部会议',
      'mock.home.upcomingTitle': '即将开始的会议',
      'mock.home.refresh': '刷新',
      'mock.home.dateHeading': '2026年12月19日 星期六',
      'mock.home.itemTitle': 't6 的快速会议',
      'mock.home.itemMeta': 't6 · 会议号 000000839',
      'mock.home.presetLabel': '入会预设',
      'mock.home.micOn': '麦克风：开',
      'mock.home.micOff': '麦克风：关',
      'mock.home.camOn': '摄像头：开',
      'mock.home.camOff': '摄像头：关',
      'mock.home.encryptDemand': '加密：按需',
      'mock.home.encryptOn': '加密：已开启',
      'mock.home.moreSettings': '更多设置',

      'mock.contacts.searchPlaceholder': '搜索',
      'mock.contacts.newRequests': '新申请',
      'mock.contacts.tabContacts': '通讯录',
      'mock.contacts.tabOrg': '组织架构',
      'mock.contacts.starred': '常用星标',
      'mock.contacts.myContacts': '我的联系人',
      'mock.contacts.blocked': '已屏蔽',
      'mock.contacts.person1': '林晓',
      'mock.contacts.person1Status': '在线',
      'mock.contacts.person2': '顾言',
      'mock.contacts.person2Status': '会议中',
      'mock.contacts.person3': '周宁',
      'mock.contacts.person3Status': '空闲',
      'mock.contacts.orgDesign': '设计组',
      'mock.contacts.orgEng': '研发组',
      'mock.contacts.orgOps': '运营组',
      'mock.contacts.emptyHint': '选择联系人或组织同事查看名片、发起一键音视频通话或预约会议。',

      'mock.settings.title': '设置',
      'mock.settings.searchPlaceholder': '搜索设置项...',
      'mock.settings.groupPrefs': '偏好设置',
      'mock.settings.navGeneral': '常规设置',
      'mock.settings.navVideo': '视频',
      'mock.settings.navAudio': '音频',
      'mock.settings.groupAdv': '高级与集成',
      'mock.settings.navSecurity': '安全',
      'mock.settings.navAi': 'AI 助手',
      'mock.settings.navAbout': '关于我们',
      'mock.settings.cardAppearance': '外观与语言',
      'mock.settings.themeLabel': '星云',
      'mock.settings.toneSystem': '系统',
      'mock.settings.toneLight': '浅色',
      'mock.settings.toneDark': '深色',
      'mock.settings.toneTeal': '青绿',
      'mock.settings.langLabel': '语言',
      'mock.settings.langFollow': '跟随系统',
      'mock.settings.cardJoinPrefs': '入会默认偏好',
      'mock.settings.prefCam': '入会时默认开启摄像头',
      'mock.settings.prefMic': '入会时默认开启麦克风',
      'mock.settings.prefAudio': '入会时使用电脑音频',

      'mock.meeting.id': '000000839',
      'mock.meeting.timer': '00:03',
      'mock.meeting.agentOffline': 'Agent 离线',
      'mock.meeting.layoutRight': '右侧布局',
      'mock.meeting.layoutGrid': '四宫格',
      'mock.meeting.console': '控制台',
      'mock.meeting.warnNoE2ee': '未启用端到端加密。',
      'mock.meeting.dx11Badge': 'DX11 Isolated',
      'mock.meeting.me': 't6（我）',
      'mock.meeting.sideParticipants': '参会者',
      'mock.meeting.sideChat': '聊天',
      'mock.meeting.sideAi': 'AI 助手',
      'mock.meeting.chatWelcome': '欢迎加入会议',
      'mock.meeting.danmakuPlaceholder': '发送弹幕',
      'mock.meeting.askCopilot': '向 Copilot 提问',
      'mock.meeting.sendMsg': '发送消息',
      'mock.meeting.aiShort': 'AI',
      'mock.meeting.leaveAria': '离开会议',

      // Modals
      'modal.defaultTitle': '导出 / 导入主题',
      'modal.closeAria': '关闭弹窗',
      'modal.exportTitle': '导出 .cohatheme 主题包',
      'modal.archiveSize': '归档体积：',
      'modal.archiveSizeValue': '{kb} KB（上限 20 MB）',
      'modal.bakeStatus': '烘焙状态：',
      'modal.bakeProcedural': '纯程序化主题（无壁纸资源）。',
      'modal.bakeDetail': '已烘焙桌面端 {dw}×{dh}（{dkb} KB）、移动端 {mw}×{mh}（{mkb} KB）、缩略图 {pw}×{ph}（{pkb} KB）。',
      'modal.validator': '校验器：',
      'modal.validatorStandalone': '独立 JS 校验',
      'modal.validatorWasmZipPass': 'WASM C++ cohavora_fx_validate_zip 通过',
      'modal.validatorWasmSharePass': 'WASM C++ cohavora_fx_validate_share_code 通过',
      'modal.downloadBtn': '下载 .cohatheme',
      'modal.closeBtn': '关闭',
      'modal.shareTitle': '分享程序化主题（cohatheme1:）',
      'modal.shareLen': '分享码长度：',
      'modal.shareLenValue': '{len} / {max} 字符',
      'modal.shareNote': '说明：分享码仅包含程序化配置（按 C++ 规范省略图片与亮度统计）。',
      'modal.copyBtn': '复制 cohatheme1:',
      'modal.importTitle': '导入 .cohatheme / cohatheme1: / theme.json',
      'modal.importPlaceholder': '在此粘贴 cohatheme1:... 分享码或 theme.json 内容，或在上方选择 .cohatheme 文件…',
      'modal.importTextBtn': '导入文本',
      'modal.cancelBtn': '取消',

      // Toasts & Runtime Errors
      'toast.webglInitFail': 'WebGL 初始化失败。',
      'toast.maxLayers': '已达到图层上限（{max}）。',
      'toast.maxDuplicate': '无法复制：已达到图层上限（{max}）。',
      'toast.wallpaperLayerFull': '壁纸已加载，但图层数已达 {max}/{max} 上限。',
      'toast.wallpaperLoaded': '壁纸已上传至 GPU 纹理。',
      'toast.wallpaperDecodeFail': '壁纸图片解码失败。',
      'toast.bakingAssets': '正在烘焙壁纸资源（桌面/移动/缩略图 WebP）…',
      'toast.exportFail': '导出失败：{code} — {message}',
      'toast.wasmFail': 'WASM 校验失败：{message}',
      'toast.downloaded': '已下载 {filename}',
      'toast.exportErr': '导出异常：{message}',
      'toast.shareFail': '分享码生成失败：{code} — {message}',
      'toast.wasmShareFail': 'WASM 分享码校验失败：{message}',
      'toast.copiedShare': '已复制 cohatheme1: 分享码到剪贴板。',
      'toast.copiedShareShort': '已复制分享码。',
      'toast.importZipFail': '导入 ZIP 失败：{code} — {message}',
      'toast.importedZip': '已导入 .cohatheme：{name}',
      'toast.invalidJson': 'JSON 语法无效。',
      'toast.importFail': '导入失败：{code} — {message}',
      'toast.importedTheme': '已导入主题：{name}',
      'toast.resetTheme': '已重置为默认主题。',
      'toast.addedTemplate': '已添加预设模板：{title}',
      'toast.appliedPreset': '已套用组合预设：{title}',
      'toast.invalidLayerJson': '.cohalayer.json 无效：{message}',
      'toast.importedLayer': '已导入图层模板：{title}',
      'toast.selectLayerExport': '请先选择要导出的图层。',
      'toast.layerExportErr': '图层导出失败：{message}',
      'toast.exportedLayer': '已导出 {filename}',
    },
  };

  const listeners = new Set();

  function getBrowserLanguages() {
    if (typeof navigator === 'undefined' || !navigator) return [];
    if (Array.isArray(navigator.languages) && navigator.languages.length > 0) {
      return navigator.languages;
    }
    return navigator.language ? [navigator.language] : [];
  }

  function resolveLocale(pref, navLanguages) {
    if (pref === 'zh-CN' || pref === 'en') return pref;
    const list = Array.isArray(navLanguages)
      ? navLanguages
      : (typeof navLanguages === 'string' ? [navLanguages] : getBrowserLanguages());
    for (let i = 0; i < list.length; ++i) {
      const raw = list[i];
      if (typeof raw !== 'string') continue;
      const tag = raw.trim().toLowerCase();
      if (!tag) continue;
      if (tag.startsWith('zh')) return 'zh-CN';
      if (tag.startsWith('en')) return 'en';
    }
    return DEFAULT_FALLBACK;
  }

  function normalizePreference(pref) {
    if (pref === 'zh-CN' || pref === 'en' || pref === 'auto') return pref;
    return 'auto';
  }

  function getPreference() {
    try {
      if (typeof localStorage !== 'undefined' && localStorage) {
        return normalizePreference(localStorage.getItem(STORAGE_KEY));
      }
    } catch (_) {
      // Ignore storage access errors (e.g., restricted file:// contexts).
    }
    return 'auto';
  }

  let currentPref = getPreference();
  let currentLocale = resolveLocale(currentPref);

  function getLocale() {
    return currentLocale;
  }

  function formatVars(template, vars) {
    if (!vars || typeof template !== 'string') return template;
    return template.replace(/\{([a-zA-Z0-9_]+)\}/g, function (_, k) {
      return Object.prototype.hasOwnProperty.call(vars, k) && vars[k] !== undefined && vars[k] !== null
        ? String(vars[k])
        : `{${k}}`;
    });
  }

  function t(key, vars, locale) {
    const loc = locale && DICTIONARIES[locale] ? locale : currentLocale;
    const dict = DICTIONARIES[loc] || DICTIONARIES[DEFAULT_FALLBACK];
    let str = Object.prototype.hasOwnProperty.call(dict, key) ? dict[key] : undefined;
    if (str === undefined) {
      const fb = DICTIONARIES[DEFAULT_FALLBACK];
      str = Object.prototype.hasOwnProperty.call(fb, key) ? fb[key] : key;
    }
    return formatVars(str, vars);
  }

  function applyDocument(rootNode, locale) {
    const loc = locale && DICTIONARIES[locale] ? locale : currentLocale;
    const doc = rootNode || (typeof document !== 'undefined' ? document : null);
    if (!doc || typeof doc.querySelectorAll !== 'function') return loc;

    if (typeof document !== 'undefined' && doc === document) {
      if (document.documentElement) document.documentElement.lang = loc;
      document.title = t('app.title', undefined, loc);
    }

    doc.querySelectorAll('[data-i18n]').forEach(function (node) {
      const key = node.getAttribute('data-i18n');
      if (key) node.textContent = t(key, undefined, loc);
    });
    doc.querySelectorAll('[data-i18n-title]').forEach(function (node) {
      const key = node.getAttribute('data-i18n-title');
      if (key) node.setAttribute('title', t(key, undefined, loc));
    });
    doc.querySelectorAll('[data-i18n-placeholder]').forEach(function (node) {
      const key = node.getAttribute('data-i18n-placeholder');
      if (key) node.setAttribute('placeholder', t(key, undefined, loc));
    });
    doc.querySelectorAll('[data-i18n-aria]').forEach(function (node) {
      const key = node.getAttribute('data-i18n-aria');
      if (key) node.setAttribute('aria-label', t(key, undefined, loc));
    });

    return loc;
  }

  function setPreference(pref, options) {
    currentPref = normalizePreference(pref);
    currentLocale = resolveLocale(currentPref);
    try {
      if (typeof localStorage !== 'undefined' && localStorage) {
        localStorage.setItem(STORAGE_KEY, currentPref);
      }
    } catch (_) {
      // Ignore storage access errors.
    }
    const skipApply = options && options.apply === false;
    if (!skipApply && typeof document !== 'undefined') {
      applyDocument(document, currentLocale);
    }
    listeners.forEach(function (fn) {
      try {
        fn(currentLocale, currentPref);
      } catch (_) {
        // Keep other listeners running.
      }
    });
    return currentLocale;
  }

  function onChange(fn) {
    if (typeof fn !== 'function') return function () {};
    listeners.add(fn);
    return function () {
      listeners.delete(fn);
    };
  }

  return Object.freeze({
    SUPPORTED_LOCALES,
    DEFAULT_FALLBACK,
    STORAGE_KEY,
    DICTIONARIES,
    resolveLocale,
    getPreference,
    setPreference,
    getLocale,
    t,
    applyDocument,
    onChange,
  });
});
