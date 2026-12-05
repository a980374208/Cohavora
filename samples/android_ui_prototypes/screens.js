// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

(function (root) {
  'use strict';

  var NS = root.CohavoraProto = root.CohavoraProto || {};

  function esc(val) {
    if (val === null || val === undefined) return '';
    return String(val)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }

  function ico(name, size) {
    return NS.Icons.icon(name, size);
  }

  function defaultInstanceState(schemeId) {
    return {
      loginTab: schemeId === 'scheme-c' ? 'guest' : 'login',
      showPwd: false,
      rememberPwd: true,
      autoLogin: true,
      showAdvanced: false,
      formDrafts: {},
      meetings: NS.Data.MEETINGS.slice(),
      selectedMeetingId: null,
      roomNumber: NS.Data.MEETINGS[0].code,
      guestName: '',
      // meeting
      inMeeting: false,
      meetingLayout: schemeId === 'scheme-b' ? 'speaker' : (schemeId === 'scheme-c' ? 'immersive' : 'grid'),
      micMuted: false,
      camOn: true,
      speakerOn: true,
      captionsOn: true,
      handRaised: false,
      recordingOn: false,
      chatInput: '',
      chats: NS.Data.CHAT_MESSAGES.slice(),
      // contacts
      contactTab: 'groups',    // groups | org
      contactQuery: '',
      showRequests: false,
      acceptedRequests: {},
      expandedGroups: { star: true, core: true, collab: false, d1: true, d2: true, d3: false, d4: false },
      starredIds: { u1: true, u2: true, u4: true },
      selectedContactId: 'u1',
      // share
      shareMode: 'viewing',    // viewing | hosting
      shareZoom: '100%',
      slidePage: 0,
      sharePipExpanded: true,
      hostSource: 'screen',    // screen | doc | whiteboard
      shareSysAudio: true,
      sharePrivacyShield: true,
      shareHdMode: 'smooth',   // smooth | clarity
      hostPaused: false,
      // whiteboard & annotation
      wbPage: 0,
      wbLocked: false,
      wbTool: 'pen',
      wbColor: '#0969DA',
      wbWidth: 3,
      wbChalkboard: schemeId === 'scheme-c',
      annoPassthrough: false,
      annoTool: 'pen',
      annoColor: '#E11D48',
      annoCollapsed: false,
      // settings
      settingsTab: 'all',
      settingsThemeChoice: schemeId,
      autoMicOnJoin: false,
      autoCamOnJoin: true,
      keepScreenOn: true,
      camMirror: true,
      camSpec: '1080p 30fps',
      codecPref: 'MediaCodec H.264 硬件优先',
      audioRoute: '扬声器',
      aiNoiseLevel: '强力降噪',
      micTesting: false,
      micLevel: 32,
      e2eeDefault: false,
      privacyShield: true,
      copilotAutoCaptions: true,
      copilotTranslate: false,
      copilotAutoMinutes: true,
      // overlay
      sheet: null,
      toast: ''
    };
  }

  function renderStatusBar(activeThemeId, schemeId, screenId, isLandscape) {
    var darkStatus = (activeThemeId === 'scheme-c') ||
      (screenId === 'meeting') ||
      (screenId === 'share') ||
      (schemeId === 'scheme-a' && screenId === 'login');
    var style = darkStatus
      ? '--statusbar-bg:transparent;--statusbar-fg:#f8fafc;'
      : '--statusbar-bg:transparent;--statusbar-fg:var(--text);';
    if (screenId === 'meeting' || screenId === 'share') {
      style = '--statusbar-bg:var(--stage-bg);--statusbar-fg:#f8fafc;';
    } else if (schemeId === 'scheme-a' && screenId === 'login') {
      style = '--statusbar-bg:var(--accent);--statusbar-fg:var(--on-accent);';
    }
    return (
      '<div class="android-statusbar" style="' + style + '">' +
        '<span>16:08</span>' +
        '<span class="sb-icons">' +
          '<span>5G</span>' +
          ico('signal', 12) +
          ico('wifi', 12) +
          '<span>86%</span>' +
          ico('battery', 14) +
        '</span>' +
      '</div>'
    );
  }

  function renderBottomNav(schemeId, activeTab, instanceId, inMeeting) {
    var items = [
      { id: 'home', label: '会议', ico: 'meeting' },
      { id: 'contacts', label: '通讯录', ico: 'contacts' },
      { id: 'meeting', label: '会中', ico: 'cam' },
      { id: 'settings', label: '设置', ico: 'settings' }
    ];
    var cls = 'app-bottom-nav' + (schemeId === 'scheme-c' ? ' nav-floating-c' : '');
    var html = '<nav class="' + cls + '" aria-label="主导航">';
    for (var i = 0; i < items.length; i++) {
      var it = items[i];
      if (it.id === 'meeting' && !inMeeting) continue;
      var active = it.id === activeTab ? ' is-active' : '';
      html +=
        '<button type="button" class="nav-item' + active + '" data-action="nav-screen" data-target="' + it.id + '" data-instance="' + instanceId + '">' +
          '<span class="nav-ico-wrap">' + ico(it.ico, 18) + '</span>' +
          '<span>' + it.label + '</span>' +
        '</button>';
    }
    html += '</nav>';
    return html;
  }

  function renderNavPill(activeThemeId, screenId) {
    var dark = (activeThemeId === 'scheme-c') || screenId === 'meeting' || screenId === 'share';
    var bg = dark ? 'background:var(--stage-bg);--pill-color:rgba(255,255,255,0.34);' : '';
    if (screenId === 'home' || screenId === 'contacts' || screenId === 'settings') {
      bg = 'background:var(--nav-bg);';
    }
    return '<div class="android-nav-pill" style="' + bg + '"><span></span></div>';
  }

  /* ========================================================================
     1. Login Screen (login)
     ======================================================================== */
  function renderLogin(schemeId, st, instanceId) {
    var user = NS.Data.USER;
    var heroHtml = '';
    if (schemeId === 'scheme-a') {
      heroHtml =
        '<div class="login-hero-a">' +
          '<div class="login-brand-row">' +
            '<div class="flex-row">' +
              '<span class="login-logo-box">' + ico('cohavora', 26) + '</span>' +
              '<div>' +
                '<div class="fw-700" style="font-size:18px;">Cohavora</div>' +
              '</div>' +
            '</div>' +
          '</div>' +
        '</div>';
    } else if (schemeId === 'scheme-b') {
      heroHtml =
        '<div style="padding:18px 18px 8px;">' +
          '<div class="login-brand-row">' +
            '<div class="flex-row">' +
              '<span class="login-logo-box" style="border:1px solid var(--border);box-shadow:none;">' + ico('cohavora', 26) + '</span>' +
              '<div>' +
                '<div class="fw-700" style="font-size:18px;">Cohavora</div>' +
              '</div>' +
            '</div>' +
          '</div>' +
        '</div>';
    } else {
      heroHtml =
        '<div class="login-hero-c">' +
          '<div class="login-brand-row">' +
            '<div class="flex-row">' +
              '<span class="login-logo-box" style="background:rgba(255,255,255,0.1);border:1px solid rgba(255,255,255,0.2);">' + ico('cohavora', 26) + '</span>' +
              '<div>' +
                '<div class="fw-700" style="font-size:19px;">Cohavora</div>' +
              '</div>' +
            '</div>' +
          '</div>' +
        '</div>';
    }

    var tabs = [
      { id: 'login', label: '账号登录' },
      { id: 'register', label: '注册账号' },
      { id: 'guest', label: '访客入会' }
    ];
    var segHtml = '<div class="login-seg">';
    for (var i = 0; i < tabs.length; i++) {
      var active = st.loginTab === tabs[i].id ? ' is-active' : '';
      segHtml += '<button type="button" class="login-seg-btn' + active + '" data-action="set-login-tab" data-tab="' + tabs[i].id + '" data-instance="' + instanceId + '">' + tabs[i].label + '</button>';
    }
    segHtml += '</div>';

    var formHtml = '';
    if (st.loginTab === 'login') {
      var savedSession =
        '<div class="saved-session-card">' +
          '<div class="flex-row" style="min-width:0;">' +
            '<span class="avatar-circle" style="width:36px;height:36px;background:#0d7a67;font-size:14px;">' + esc(user.initials) + '</span>' +
            '<div style="min-width:0;">' +
              '<div class="fs-12 fw-700 truncate">一键恢复会话 · ' + esc(user.name) + '</div>' +
              '<div class="fs-11 text-sub truncate">' + esc(user.email) + '</div>' +
            '</div>' +
          '</div>' +
          '<button type="button" class="join-mini-btn" data-action="nav-screen" data-target="home" data-toast="会话已恢复" data-instance="' + instanceId + '">恢复</button>' +
        '</div>';
      formHtml =
        '<div style="display:flex;flex-direction:column;gap:8px;">' +
          '<div class="m-input-wrap">' +
            '<span class="text-muted">' + ico('contacts', 16) + '</span>' +
            '<input class="m-input" type="text" aria-label="账号邮箱或工号" value="' + esc(user.email) + '" data-draft="account" placeholder="邮箱 / 工号">' +
          '</div>' +
          '<div class="m-input-wrap">' +
            '<span class="text-muted">' + ico('lock', 16) + '</span>' +
            '<input class="m-input" aria-label="登录密码" type="' + (st.showPwd ? 'text' : 'password') + '" value="demo-only" data-draft="password" placeholder="输入登录密码">' +
            '<button type="button" style="border:none;background:transparent;padding:4px;" data-action="toggle-field" aria-label="显示或隐藏密码" data-field="showPwd" data-instance="' + instanceId + '">' + ico(st.showPwd ? 'eyeOff' : 'eye', 16) + '</button>' +
          '</div>' +
        '</div>' +
        '<div class="flex-between fs-12 text-sub">' +
          '<button type="button" class="flex-row" style="border:none;background:transparent;padding:0;" data-action="toggle-field" data-field="rememberPwd" data-instance="' + instanceId + '">' +
            '<span style="width:16px;height:16px;border-radius:4px;border:1.5px solid var(--accent);display:inline-flex;align-items:center;justify-content:center;background:' + (st.rememberPwd ? 'var(--accent)' : 'transparent') + ';color:#fff;">' + (st.rememberPwd ? ico('check', 11) : '') + '</span>' +
            '<span>记住密码</span>' +
          '</button>' +
          '<button type="button" class="flex-row" style="border:none;background:transparent;padding:0;" data-action="toggle-field" data-field="autoLogin" data-instance="' + instanceId + '">' +
            '<span style="width:16px;height:16px;border-radius:4px;border:1.5px solid var(--accent);display:inline-flex;align-items:center;justify-content:center;background:' + (st.autoLogin ? 'var(--accent)' : 'transparent') + ';color:#fff;">' + (st.autoLogin ? ico('check', 11) : '') + '</span>' +
            '<span>自动登录</span>' +
          '</button>' +
        '</div>' +
        '<button type="button" class="m-btn-primary" data-action="nav-screen" data-target="home" data-toast="登录成功，正在进入主界面" data-instance="' + instanceId + '">登录 Cohavora</button>';
      formHtml = schemeId === 'scheme-b' ? formHtml + savedSession : savedSession + formHtml;
    } else if (st.loginTab === 'register') {
      formHtml =
        '<div style="display:flex;flex-direction:column;gap:8px;">' +
          '<div class="m-input-wrap"><input class="m-input" type="text" data-draft="registerAccount" placeholder="设置账号邮箱 / 手机号"></div>' +
          '<div class="m-input-wrap"><input class="m-input" type="text" data-draft="nickname" placeholder="显示昵称（如：林晨）"></div>' +
          '<div class="m-input-wrap"><input class="m-input" type="password" data-draft="registerPassword" placeholder="设置密码（不少于 8 位）"></div>' +
          '<div class="m-input-wrap"><input class="m-input" type="password" data-draft="confirmPassword" placeholder="确认密码"></div>' +
        '</div>' +
        '<button type="button" class="m-btn-primary" data-action="register-demo" data-instance="' + instanceId + '">注册并登录</button>';
    } else {
      formHtml =
        '<label class="login-field">会议号<span class="m-input-wrap"><input class="m-input room-code" inputmode="numeric" type="text" value="842 910 365" data-draft="guestRoom" placeholder="9 位会议号"></span></label>' +
        '<label class="login-field">参会昵称<span class="m-input-wrap"><input class="m-input" type="text" value="访客小林" data-draft="guestName" placeholder="参会人看到的名字"></span></label>' +
        '<button type="button" class="m-btn-primary" data-action="nav-screen" data-target="meeting" data-toast="以访客身份加入会议" data-instance="' + instanceId + '">立即访客入会</button>';
    }

    var advHtml =
      '<div>' +
        '<button type="button" class="adv-toggle" data-action="toggle-field" data-field="showAdvanced" data-instance="' + instanceId + '">' +
          ico('server', 14) +
          '<span>高级服务器设置</span>' +
          ico(st.showAdvanced ? 'chevronUp' : 'chevronDown', 14) +
        '</button>' +
        (st.showAdvanced
          ? '<div class="m-card" style="padding:10px;margin-top:6px;display:flex;flex-direction:column;gap:7px;">' +
              '<div class="fs-11 text-sub">业务服务器 (Signaling / REST)</div>' +
              '<div class="m-input-wrap" style="height:36px;"><input class="m-input fs-12" type="text" data-draft="server" value="' + esc(user.serverUrl) + '"></div>' +
              '<div class="fs-11 text-sub">注册与鉴权服务</div>' +
              '<div class="m-input-wrap" style="height:36px;"><input class="m-input fs-12" type="text" data-draft="registrationServer" value="' + esc(user.regUrl) + '"></div>' +
            '</div>'
          : '') +
      '</div>';

    var bioHtml = schemeId === 'scheme-c' && st.loginTab === 'login'
      ? '<button type="button" class="m-btn-outline" data-action="nav-screen" data-target="home" data-toast="生物识别认证通过" data-instance="' + instanceId + '">' + ico('fingerprint', 16) + '<span>指纹 / 面容一键登录</span></button>'
      : '';

    var bodyCardCls = schemeId === 'scheme-b' ? 'm-card' : (schemeId === 'scheme-c' ? 'm-card' : '');
    var cardStyle = bodyCardCls ? 'padding:14px;display:flex;flex-direction:column;gap:12px;' : 'display:flex;flex-direction:column;gap:12px;';

    return (
      '<div class="app-body">' +
        heroHtml +
        '<div class="pad-page">' +
          '<h2 class="login-heading">' + (st.loginTab === 'guest' ? '加入一场会议' : st.loginTab === 'register' ? '创建账号' : '登录工作空间') + '</h2>' +
          '<div class="' + bodyCardCls + '" style="' + cardStyle + '">' +
            segHtml +
            formHtml +
            bioHtml +
            advHtml +
          '</div>' +
          '<button type="button" class="m-btn-outline" data-action="nav-screen" data-target="home" data-instance="' + instanceId + '">离线演示</button>' +
        '</div>' +
      '</div>'
    );
  }

  /* ========================================================================
     2. Home Screen (home)
     ======================================================================== */
  function renderHome(schemeId, st, instanceId) {
    var user = NS.Data.USER;
    var header =
      '<div class="app-topbar">' +
        '<div class="flex-row" style="min-width:0;">' +
          '<span class="avatar-circle" style="width:36px;height:36px;background:var(--accent);font-size:14px;">' +
            esc(user.initials) + '<span class="status-dot online"></span>' +
          '</span>' +
          '<div style="min-width:0;">' +
            '<div class="fw-700 fs-13 truncate">' + esc(user.name) + ' · ' + esc(user.role) + '</div>' +
            '<button type="button" class="pmi-chip" data-action="toast-only" data-toast="已复制个人会议号 ' + esc(user.pmi) + '" data-instance="' + instanceId + '">' +
              '<span>PMI ' + esc(user.pmi) + '</span>' + ico('copy', 11) +
            '</button>' +
          '</div>' +
        '</div>' +
        '<div class="flex-row">' +
          '<button type="button" class="icon-btn-sm" title="AI Copilot" data-action="open-sheet" data-sheet="copilot" data-instance="' + instanceId + '">' + ico('copilot', 16) + '</button>' +
          '<button type="button" class="icon-btn-sm" title="通知" data-action="toast-only" data-toast="暂无未读系统通知" data-instance="' + instanceId + '">' + ico('bell', 16) + '</button>' +
        '</div>' +
      '</div>';

    var actionsHtml = '';
    if (schemeId === 'scheme-a') {
      actionsHtml =
        '<div class="actions-m3">' +
          '<button type="button" class="action-card-m3 tone-primary" data-action="nav-screen" data-target="meeting" data-toast="正在创建快速会议…" data-instance="' + instanceId + '">' +
            '<span class="action-ico-m3">' + ico('cam', 20) + '</span>' +
            '<div><div class="fw-700 fs-13">快速会议</div><div class="fs-11" style="opacity:0.86;">一键开启即时房间</div></div>' +
          '</button>' +
          '<button type="button" class="action-card-m3 tone-tonal" data-action="open-sheet" data-sheet="join" data-instance="' + instanceId + '">' +
            '<span class="action-ico-m3">' + ico('plus', 20) + '</span>' +
            '<div><div class="fw-700 fs-13">加入会议</div><div class="fs-11" style="opacity:0.78;">输入 9 位会议号</div></div>' +
          '</button>' +
          '<button type="button" class="action-card-m3 tone-soft" data-action="open-sheet" data-sheet="schedule" data-instance="' + instanceId + '">' +
            '<span class="action-ico-m3">' + ico('calendar', 20) + '</span>' +
            '<div><div class="fw-700 fs-13">预约会议</div><div class="fs-11 text-sub">日程同步与加密</div></div>' +
          '</button>' +
          '<button type="button" class="action-card-m3 tone-soft" data-action="nav-screen" data-target="share" data-instance="' + instanceId + '">' +
            '<span class="action-ico-m3">' + ico('shareScreen', 20) + '</span>' +
            '<div><div class="fw-700 fs-13">无线投屏</div><div class="fs-11 text-sub">画面与系统音频</div></div>' +
          '</button>' +
        '</div>';
    } else if (schemeId === 'scheme-b') {
      actionsHtml =
        '<div class="m-card">' +
          '<div class="actions-biz">' +
            '<button type="button" class="action-biz-item" data-action="open-sheet" data-sheet="join" data-instance="' + instanceId + '">' +
              '<span class="action-biz-sq" style="background:#0969DA;">' + ico('plus', 22) + '</span><span>加入会议</span>' +
            '</button>' +
            '<button type="button" class="action-biz-item" data-action="nav-screen" data-target="meeting" data-instance="' + instanceId + '">' +
              '<span class="action-biz-sq" style="background:#0EA5E9;">' + ico('cam', 22) + '</span><span>快速会议</span>' +
            '</button>' +
            '<button type="button" class="action-biz-item" data-action="open-sheet" data-sheet="schedule" data-instance="' + instanceId + '">' +
              '<span class="action-biz-sq" style="background:#2563EB;">' + ico('calendar', 22) + '</span><span>预约会议</span>' +
            '</button>' +
            '<button type="button" class="action-biz-item" data-action="nav-screen" data-target="share" data-instance="' + instanceId + '">' +
              '<span class="action-biz-sq" style="background:#0D7A67;">' + ico('shareScreen', 22) + '</span><span>共享屏幕</span>' +
            '</button>' +
          '</div>' +
          '<div class="flex-between" style="padding:9px 12px;border-top:1px solid var(--border);background:var(--surface-alt);border-radius:0 0 12px 12px;">' +
            '<span class="fs-12 text-sub">我的个人会议室 · <strong style="color:var(--text);">' + esc(user.pmi) + '</strong></span>' +
            '<button type="button" class="join-mini-btn is-ghost" data-action="nav-screen" data-target="meeting" data-instance="' + instanceId + '">立即开启</button>' +
          '</div>' +
        '</div>';
    } else {
      actionsHtml =
        '<div class="hero-night">' +
          '<div class="flex-between">' +
            '<div>' +
              '<div class="fs-11 fw-700" style="color:var(--accent);">我的个人会议室</div>' +
              '<div class="fw-700" style="font-size:23px;margin-top:2px;">' + esc(user.pmi) + '</div>' +
            '</div>' +
            '<span class="pill-badge success">' + ico('lock', 11) + ' E2EE 就绪</span>' +
          '</div>' +
          '<div class="hero-night-btns">' +
            '<button type="button" class="m-btn-primary" style="height:40px;font-size:13px;" data-action="nav-screen" data-target="meeting" data-instance="' + instanceId + '">' + ico('cam', 16) + '<span>快速会议</span></button>' +
            '<button type="button" class="m-btn-outline" style="height:40px;background:var(--surface);" data-action="open-sheet" data-sheet="join" data-instance="' + instanceId + '">' + ico('plus', 16) + '<span>输入会议号</span></button>' +
          '</div>' +
        '</div>' +
        '<div class="pills-scroll">' +
          '<button type="button" class="action-pill-c" style="flex:1;justify-content:center;" data-action="open-sheet" data-sheet="schedule" data-instance="' + instanceId + '">' + ico('calendar', 14) + '<span>预约会议</span></button>' +
          '<button type="button" class="action-pill-c" style="flex:1;justify-content:center;" data-action="nav-screen" data-target="share" data-instance="' + instanceId + '">' + ico('shareScreen', 14) + '<span>无线共享</span></button>' +
          '<button type="button" class="action-pill-c" style="flex:1;justify-content:center;" data-action="open-sheet" data-sheet="copilot" data-instance="' + instanceId + '">' + ico('copilot', 14) + '<span>AI 纪要</span></button>' +
        '</div>';
    }

    var listHtml = '<div class="flex-between"><span class="fw-700" style="font-size:16px">近期会议 · ' + st.meetings.length + '</span><button type="button" class="fs-12" style="border:none;background:transparent;color:var(--accent);font-weight:600;" data-action="open-sheet" data-sheet="schedule" data-instance="' + instanceId + '">新建预约</button></div>';
    for (var i = 0; i < st.meetings.length; i++) {
      var m = st.meetings[i];
      var statusCls = m.status === 'live' ? 'success' : (m.status === 'upcoming' ? 'accent' : 'warning');
      listHtml +=
        '<div class="m-card meeting-item-card">' +
          '<div style="min-width:0;flex:1;">' +
            '<div class="flex-row" style="gap:6px;margin-bottom:4px;">' +
              '<span class="pill-badge ' + statusCls + '">' + esc(m.statusText) + '</span>' +
              (m.e2ee ? '<span class="pill-badge accent">' + ico('lock', 10) + ' E2EE</span>' : '') +
            '</div>' +
            '<div class="fw-700 fs-13 truncate">' + esc(m.title) + '</div>' +
            '<div class="fs-11 text-sub" style="margin-top:3px;">' + esc(m.time) + ' · 主持：' + esc(m.host) + ' · ' + esc(m.code) + '</div>' +
          '</div>' +
          '<button type="button" class="join-mini-btn' + (m.status === 'live' ? '' : ' is-ghost') + '" data-action="' + (m.status === 'live' ? 'nav-screen' : 'meeting-detail') + '" data-target="meeting" data-meeting="' + esc(m.id) + '" data-instance="' + instanceId + '">' +
            (m.status === 'live' ? '立即入会' : '详情') +
          '</button>' +
        '</div>';
    }

    return (
      header +
      '<div class="app-body"><div class="pad-page">' +
        (schemeId === 'scheme-b' ? listHtml + actionsHtml : actionsHtml + listHtml) +
      '</div></div>' +
      renderBottomNav(schemeId, 'home', instanceId, st.inMeeting)
    );
  }

  /* ========================================================================
     3. In-Meeting Screen (meeting)
     ======================================================================== */
  function meetingParticipant(person, st) {
    if (person.id !== 'p1') return person;
    return Object.assign({}, person, {
      name: st.guestName ? st.guestName + ' (我)' : person.name,
      short: st.guestName ? Array.from(st.guestName)[0] : person.short,
      role: st.guestName ? '访客' : person.role,
      muted: st.micMuted, camOn: st.camOn, hand: st.handRaised,
      speaking: person.speaking && !st.micMuted
    });
  }

  function renderVideoTile(p, extraCls) {
    var picture = p.camOn
      ? '<img class="camera-still" src="assets/' + esc(p.id) + '.webp" alt="' + esc(p.name) + '的模拟摄像头画面">'
      : '<div class="tile-avatar-ring" style="background:' + p.color + ';">' + esc(p.short) + '</div>';
    return (
      '<div class="video-tile ' + (p.speaking ? 'is-speaking ' : '') + (extraCls || '') + '">' +
        picture +
        '<div class="tile-nametag">' +
          (p.speaking ? '<span class="voice-wave"><i></i><i></i><i></i></span>' : ico(p.muted ? 'micOff' : 'mic', 11)) +
          '<span>' + esc(p.name) + '</span>' +
          (p.hand ? '<span style="color:#fbbf24;">✋</span>' : '') +
        '</div>' +
      '</div>'
    );
  }

  function renderMeeting(schemeId, st, instanceId) {
    var ps = NS.Data.PARTICIPANTS.map(function (p) { return meetingParticipant(p, st); });
    var topbarCls = 'meeting-topbar' + (schemeId === 'scheme-c' ? ' island-c' : '');
    var topbar =
      '<div class="' + topbarCls + '">' +
        '<div style="min-width:0;">' +
          '<div class="flex-row" style="gap:5px;">' +
            '<span style="color:#4ade80;">' + ico('shield', 13) + '</span>' +
            '<span class="fw-700 fs-12 truncate">' + esc(NS.Data.MEETINGS[0].title) + '</span>' +
          '</div>' +
          '<div class="fs-11" style="opacity:0.75;">' + esc(st.roomNumber) + ' · 28 ms · 14:26</div>' +
        '</div>' +
        '<div class="flex-row" style="gap:5px;">' +
          '<button type="button" class="icon-btn-sm" style="width:28px;height:28px;background:rgba(255,255,255,0.1);border-color:transparent;color:#fff;" title="切换视图" data-action="cycle-meeting-layout" data-instance="' + instanceId + '">' +
            ico(st.meetingLayout === 'grid' ? 'speakerLayout' : 'grid', 14) +
          '</button>' +
          '<button type="button" class="icon-btn-sm" style="width:28px;height:28px;background:rgba(255,255,255,0.1);border-color:transparent;color:#fff;" title="扬声器" data-action="toggle-field" data-field="speakerOn" data-toast="切换音频输出路由" data-instance="' + instanceId + '">' +
            ico('speaker', 14) +
          '</button>' +
          '<button type="button" class="leave-pill-btn" data-action="nav-screen" data-target="home" data-leave-meeting data-toast="已离开会议" data-instance="' + instanceId + '">离开</button>' +
        '</div>' +
      '</div>';

    var stageHtml = '';
    if (st.meetingLayout === 'grid') {
      stageHtml =
        '<div class="video-grid-2x2">' +
          renderVideoTile(ps[0]) +
          renderVideoTile(ps[1]) +
          renderVideoTile(ps[2]) +
          renderVideoTile(ps[3]) +
        '</div>';
    } else if (st.meetingLayout === 'speaker') {
      stageHtml =
        '<div class="speaker-stage">' +
          '<div class="speaker-main">' + renderVideoTile(ps[1]) + '</div>' +
          '<div class="speaker-strip">' +
            renderVideoTile(ps[0]) +
            renderVideoTile(ps[2]) +
            renderVideoTile(ps[4]) +
          '</div>' +
        '</div>';
    } else {
      stageHtml =
        '<div style="flex:1;min-height:0;position:relative;display:flex;">' +
          renderVideoTile(ps[1], 'is-fullbleed') +
          '<div class="pip-self">' + renderVideoTile(ps[0]) + '</div>' +
        '</div>';
    }

    var captionHtml = st.captionsOn
      ? '<div class="caption-bar"><span style="color:#2dd4bf;font-weight:700;">周明　</span>我们一起看一下这版移动端设计。</div>'
      : '';

    var dockHtml = '';
    var unread = 3;
    if (schemeId === 'scheme-a') {
      dockHtml =
        '<div class="meeting-dock-a">' +
          '<div class="dock-row">' +
            '<button type="button" class="dock-btn ' + (st.micMuted ? 'is-danger' : '') + '" data-action="toggle-field" data-field="micMuted" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico(st.micMuted ? 'micOff' : 'mic', 17) + '</span><span>' + (st.micMuted ? '解除静音' : '静音') + '</span></button>' +
            '<button type="button" class="dock-btn ' + (!st.camOn ? 'is-danger' : '') + '" data-action="toggle-field" data-field="camOn" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico(st.camOn ? 'cam' : 'camOff', 17) + '</span><span>' + (st.camOn ? '关视频' : '开视频') + '</span></button>' +
            '<button type="button" class="dock-btn is-active" data-action="nav-screen" data-target="share" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('shareScreen', 17) + '</span><span>共享</span></button>' +
            '<button type="button" class="dock-btn" data-action="open-sheet" data-sheet="participants" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('participants', 17) + '</span><span class="dock-badge is-neutral">6</span><span>参会人</span></button>' +
            '<button type="button" class="dock-btn" data-action="open-sheet" data-sheet="more" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('more', 17) + '</span><span>更多</span></button>' +
          '</div>' +
          '<div class="dock-row" style="border-top:1px solid rgba(255,255,255,0.08);padding-top:6px;">' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;" data-action="open-sheet" data-sheet="chat" data-instance="' + instanceId + '">' + ico('chat', 14) + '<span>聊天 (' + unread + ')</span></button>' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;" data-action="nav-screen" data-target="whiteboard" data-instance="' + instanceId + '">' + ico('whiteboard', 14) + '<span>白板</span></button>' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;" data-action="open-sheet" data-sheet="copilot" data-instance="' + instanceId + '">' + ico('copilot', 14) + '<span>AI 纪要</span></button>' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;" data-action="toggle-field" data-field="captionsOn" data-instance="' + instanceId + '">' + ico('captions', 14) + '<span>' + (st.captionsOn ? '隐藏字幕' : '字幕') + '</span></button>' +
          '</div>' +
        '</div>';
    } else if (schemeId === 'scheme-b') {
      dockHtml =
        '<div class="meeting-dock-b">' +
          '<div class="dock-row">' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;font-size:10.5px;" data-action="nav-screen" data-target="whiteboard" data-instance="' + instanceId + '">' + ico('whiteboard', 13) + '<span>白板</span></button>' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;font-size:10.5px;" data-action="open-sheet" data-sheet="copilot" data-instance="' + instanceId + '">' + ico('copilot', 13) + '<span>AI 助手</span></button>' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;font-size:10.5px;" data-action="toggle-field" data-field="captionsOn" data-instance="' + instanceId + '">' + ico('captions', 13) + '<span>字幕</span></button>' +
            '<button type="button" class="dock-btn" style="flex-direction:row;gap:4px;font-size:10.5px;" data-action="open-sheet" data-sheet="chat" data-instance="' + instanceId + '">' + ico('chat', 13) + '<span>聊天 3</span></button>' +
          '</div>' +
          '<div class="dock-row">' +
            '<button type="button" class="dock-btn ' + (st.micMuted ? 'is-danger' : '') + '" data-action="toggle-field" data-field="micMuted" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico(st.micMuted ? 'micOff' : 'mic', 17) + '</span><span>静音</span></button>' +
            '<button type="button" class="dock-btn ' + (!st.camOn ? 'is-danger' : '') + '" data-action="toggle-field" data-field="camOn" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico(st.camOn ? 'cam' : 'camOff', 17) + '</span><span>视频</span></button>' +
            '<button type="button" class="dock-btn is-active" data-action="nav-screen" data-target="share" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('shareScreen', 17) + '</span><span>共享屏幕</span></button>' +
            '<button type="button" class="dock-btn" data-action="open-sheet" data-sheet="participants" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('participants', 17) + '</span><span class="dock-badge is-neutral">6</span><span>参会人</span></button>' +
            '<button type="button" class="dock-btn" data-action="open-sheet" data-sheet="more" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('more', 17) + '</span><span>更多</span></button>' +
          '</div>' +
        '</div>';
    } else {
      dockHtml =
        '<div class="meeting-dock-c">' +
          '<button type="button" class="dock-btn ' + (st.micMuted ? 'is-danger' : '') + '" data-action="toggle-field" data-field="micMuted" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico(st.micMuted ? 'micOff' : 'mic', 17) + '</span><span>音频</span></button>' +
          '<button type="button" class="dock-btn ' + (!st.camOn ? 'is-danger' : '') + '" data-action="toggle-field" data-field="camOn" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico(st.camOn ? 'cam' : 'camOff', 17) + '</span><span>画面</span></button>' +
          '<button type="button" class="dock-btn is-active" data-action="nav-screen" data-target="share" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('shareScreen', 17) + '</span><span>共享</span></button>' +
          '<button type="button" class="dock-btn" data-action="nav-screen" data-target="whiteboard" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('whiteboard', 17) + '</span><span>白板</span></button>' +
          '<button type="button" class="dock-btn" data-action="open-sheet" data-sheet="chat" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('chat', 17) + '</span><span class="dock-badge">3</span><span>聊天</span></button>' +
          '<button type="button" class="dock-btn" data-action="open-sheet" data-sheet="more" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('more', 17) + '</span><span>更多</span></button>' +
        '</div>';
    }

    return '<div class="meeting-shell">' + topbar + '<div class="meeting-stage">' + stageHtml + '</div>' + captionHtml + dockHtml + '</div>';
  }

  /* ========================================================================
     4. Contacts Screen (contacts)
     ======================================================================== */
  function renderContactRow(u, instanceId, isBiz) {
    return (
      '<div class="contact-row" data-action="open-contact" data-contact="' + u.id + '" data-instance="' + instanceId + '">' +
        '<div class="flex-row" style="min-width:0;flex:1;">' +
          '<span class="avatar-circle" style="width:36px;height:36px;background:' + u.color + ';font-size:13px;">' +
            esc(u.short) + '<span class="status-dot ' + u.status + '"></span>' +
          '</span>' +
          '<div style="min-width:0;">' +
            '<div class="flex-row" style="gap:5px;">' +
              '<span class="fw-700 fs-13 truncate">' + esc(u.name) + '</span>' +
              '<span class="fs-11 text-muted truncate">' + esc(u.title) + '</span>' +
            '</div>' +
            '<div class="fs-11 text-sub truncate">' + esc(u.dept) + ' · ' + esc(u.statusText) + '</div>' +
          '</div>' +
        '</div>' +
        (isBiz
          ? '<div class="flex-row" style="gap:4px;">' +
              '<button type="button" class="icon-btn-sm" style="width:30px;height:30px;" data-action="toast-only" data-toast="语音呼叫 ' + esc(u.name) + '" data-instance="' + instanceId + '">' + ico('phone', 14) + '</button>' +
              '<button type="button" class="icon-btn-sm" style="width:30px;height:30px;" data-action="toast-only" data-toast="视频呼叫 ' + esc(u.name) + '" data-instance="' + instanceId + '">' + ico('cam', 14) + '</button>' +
            '</div>'
          : '<span class="text-muted">' + ico('chevronRight', 16) + '</span>') +
      '</div>'
    );
  }

  function renderContacts(schemeId, st, instanceId) {
    var reqs = NS.Data.CONTACT_REQUESTS;
    var pendingCount = 0;
    for (var r = 0; r < reqs.length; r++) {
      if (!st.acceptedRequests[reqs[r].id]) pendingCount++;
    }
    var q = (st.contactQuery || '').trim().toLowerCase();
    var allUsers = NS.Data.CONTACTS_LIST;
    function matchQuery(u) {
      if (!q) return true;
      return u.name.toLowerCase().indexOf(q) >= 0 || u.dept.toLowerCase().indexOf(q) >= 0 || u.title.toLowerCase().indexOf(q) >= 0;
    }

    var topbar =
      '<div class="app-topbar">' +
        '<div class="fw-700" style="font-size:17px;">通讯录</div>' +
        '<button type="button" class="icon-btn-sm" data-action="toast-only" data-toast="可通过账号搜索添加联系人或新建分组" data-instance="' + instanceId + '">' + ico('plus', 17) + '</button>' +
      '</div>';

    var searchHtml =
      '<div class="m-input-wrap" style="height:38px;">' +
        '<span class="text-muted">' + ico('search', 15) + '</span>' +
        '<input class="m-input fs-12" type="text" data-input="contact-query" data-instance="' + instanceId + '" value="' + esc(st.contactQuery) + '" placeholder="搜索姓名、部门或职位（实时过滤）">' +
      '</div>';

    var reqHtml =
      '<div class="req-banner" data-action="toggle-field" data-field="showRequests" data-instance="' + instanceId + '">' +
        '<div class="flex-row">' +
          '<span class="avatar-circle" style="width:32px;height:32px;background:var(--accent-soft);color:var(--accent);">' + ico('contacts', 16) + '</span>' +
          '<div>' +
            '<div class="fw-700 fs-13">新联系人请求</div>' +
            '<div class="fs-11 text-sub">' + (pendingCount > 0 ? ('有 ' + pendingCount + ' 条待处理申请') : '全部请求已处理') + '</div>' +
          '</div>' +
        '</div>' +
        '<div class="flex-row">' +
          (pendingCount > 0 ? '<span class="pill-badge danger">' + pendingCount + '</span>' : '') +
          ico(st.showRequests ? 'chevronUp' : 'chevronDown', 16) +
        '</div>' +
      '</div>';

    if (st.showRequests) {
      reqHtml += '<div class="m-card" style="padding:4px 0;">';
      for (var i = 0; i < reqs.length; i++) {
        var req = reqs[i];
        var done = !!st.acceptedRequests[req.id];
        reqHtml +=
          '<div class="contact-row">' +
            '<div class="flex-row" style="min-width:0;flex:1;">' +
              '<span class="avatar-circle" style="width:32px;height:32px;background:' + req.color + ';font-size:12px;">' + esc(req.short) + '</span>' +
              '<div style="min-width:0;">' +
                '<div class="fw-700 fs-12">' + esc(req.name) + '</div>' +
                '<div class="fs-11 text-sub truncate">' + esc(req.note) + '</div>' +
              '</div>' +
            '</div>' +
            (done
              ? '<span class="pill-badge success">已添加</span>'
              : '<button type="button" class="join-mini-btn" data-action="accept-request" data-req="' + req.id + '" data-instance="' + instanceId + '">同意</button>') +
          '</div>';
      }
      reqHtml += '</div>';
    }

    var starBarHtml = '';
    if (schemeId === 'scheme-c') {
      starBarHtml = '<div class="star-strip">';
      for (var s = 0; s < allUsers.length; s++) {
        if (st.starredIds[allUsers[s].id]) {
          starBarHtml +=
            '<button type="button" class="star-chip" data-action="open-contact" data-contact="' + allUsers[s].id + '" data-instance="' + instanceId + '">' +
              '<span class="avatar-circle" style="width:42px;height:42px;background:' + allUsers[s].color + ';">' + esc(allUsers[s].short) + '<span class="status-dot ' + allUsers[s].status + '"></span></span>' +
              '<span>' + esc(allUsers[s].name) + '</span>' +
            '</button>';
        }
      }
      starBarHtml += '</div>';
    }

    var segHtml =
      '<div class="login-seg">' +
        '<button type="button" class="login-seg-btn ' + (st.contactTab === 'groups' ? 'is-active' : '') + '" data-action="set-contact-tab" data-tab="groups" data-instance="' + instanceId + '">联系人分组</button>' +
        '<button type="button" class="login-seg-btn ' + (st.contactTab === 'org' ? 'is-active' : '') + '" data-action="set-contact-tab" data-tab="org" data-instance="' + instanceId + '">企业组织架构</button>' +
      '</div>';

    var listHtml = '';
    if (st.contactTab === 'groups') {
      var groups = NS.Data.CONTACT_GROUPS;
      for (var g = 0; g < groups.length; g++) {
        var grp = groups[g];
        var members = [];
        for (var uIdx = 0; uIdx < allUsers.length; uIdx++) {
          var usr = allUsers[uIdx];
          var inGroup = grp.id === 'star' ? !!st.starredIds[usr.id] : grp.filter(usr);
          if (inGroup && matchQuery(usr)) members.push(usr);
        }
        var open = q ? true : !!st.expandedGroups[grp.id];
        listHtml +=
          '<div class="m-card" style="overflow:hidden;">' +
            '<button type="button" class="tree-group-header" data-action="toggle-group" data-group="' + grp.id + '" data-instance="' + instanceId + '">' +
              '<span>' + esc(grp.label) + ' <span class="text-muted fs-11">(' + members.length + ')</span></span>' +
              ico(open ? 'chevronUp' : 'chevronDown', 15) +
            '</button>' +
            (open ? members.map(function (m) { return renderContactRow(m, instanceId, schemeId === 'scheme-b'); }).join('') : '') +
          '</div>';
      }
    } else {
      var depts = NS.Data.ORG_DEPTS;
      for (var d = 0; d < depts.length; d++) {
        var dept = depts[d];
        var deptMembers = [];
        for (var k = 0; k < allUsers.length; k++) {
          if (dept.members.indexOf(allUsers[k].id) >= 0 && matchQuery(allUsers[k])) {
            deptMembers.push(allUsers[k]);
          }
        }
        var dOpen = q ? true : !!st.expandedGroups[dept.id];
        listHtml +=
          '<div class="m-card" style="overflow:hidden;">' +
            '<button type="button" class="tree-group-header" data-action="toggle-group" data-group="' + dept.id + '" data-instance="' + instanceId + '">' +
              '<div style="text-align:left;">' +
                '<div>' + esc(dept.name) + ' <span class="text-muted fs-11">(' + deptMembers.length + ')</span></div>' +
                (schemeId === 'scheme-b' ? '<div class="fs-11 text-muted">' + esc(dept.path) + '</div>' : '') +
              '</div>' +
              ico(dOpen ? 'chevronUp' : 'chevronDown', 15) +
            '</button>' +
            (dOpen ? deptMembers.map(function (m) { return renderContactRow(m, instanceId, schemeId === 'scheme-b'); }).join('') : '') +
          '</div>';
      }
    }

    return (
      topbar +
      '<div class="app-body"><div class="pad-page">' + searchHtml + reqHtml + starBarHtml + segHtml + listHtml + '</div></div>' +
      renderBottomNav(schemeId, 'contacts', instanceId, st.inMeeting)
    );
  }

  /* ========================================================================
     5. Share Screen (share)
     ======================================================================== */
  function renderReviewSlide(st, instanceId, editing) {
    var layouts = st.slidePage === 0;
    var items = layouts
      ? [['grid', '小组讨论', '并排看四位成员'], ['speakerLayout', '主讲演示', '主讲人与缩略条'], ['cam', '沉浸观看', '大画面与自拍窗']]
      : [['shareScreen', '共享原稿', '展示同一份材料'], ['annotate', '圈画讨论', '在原稿上标记'], ['whiteboard', '自由白板', '展开新的想法']];
    var passive = !editing || st.annoPassthrough;
    var scale = editing ? 1 : parseInt(st.shareZoom, 10) / 100;
    return '<article class="review-slide" style="transform:scale(' + scale + ')">' +
      '<header><span>移动端设计评审</span><span>' + (st.slidePage + 1) + ' / 2</span></header>' +
      '<h2>' + (layouts ? '三种参会视角' : '从演示到协作') + '</h2>' +
      '<div class="review-columns">' + items.map(function (item, index) {
        return '<div>' + ico(item[0], 18) + '<strong><span' + (index === 1 ? ' data-anno-target' : '') + '>' +
          item[1] + '</span></strong><small>' + item[2] + '</small></div>';
      }).join('') + '</div>' +
      '<button type="button" class="review-page-btn" data-action="turn-slide" data-instance="' + instanceId + '">' +
        (layouts ? '下一页' : '上一页') + '</button>' +
      '<canvas class="proto-canvas review-ink' + (passive ? ' is-passthrough' : '') +
        '" data-canvas-kind="annotation" data-page="' + st.slidePage + '" data-instance="' + instanceId + '"></canvas></article>';
  }

  function renderShare(schemeId, st, instanceId) {
    var modeBar =
      '<div style="padding:6px 14px;background:var(--stage-bg);border-bottom:1px solid rgba(255,255,255,0.08);display:flex;align-items:center;justify-content:space-between;gap:8px;">' +
        '<div class="share-mode-switch" style="flex:1;background:rgba(255,255,255,0.1);">' +
          '<button type="button" class="share-mode-btn ' + (st.shareMode === 'viewing' ? 'is-active' : '') + '" style="color:#e2e8f0;" data-action="set-share-mode" data-mode="viewing" data-instance="' + instanceId + '">观看他人共享</button>' +
          '<button type="button" class="share-mode-btn ' + (st.shareMode === 'hosting' ? 'is-active' : '') + '" style="color:#e2e8f0;" data-action="set-share-mode" data-mode="hosting" data-instance="' + instanceId + '">本机共享控制台</button>' +
        '</div>' +
        '<button type="button" class="leave-pill-btn" style="background:rgba(255,255,255,0.14);" data-action="nav-screen" data-target="meeting" data-instance="' + instanceId + '">回会中</button>' +
      '</div>';

    if (st.shareMode === 'viewing') {
      var statusPill =
        '<div style="padding:6px 12px;background:rgba(15,23,42,0.86);color:#f8fafc;display:flex;align-items:center;justify-content:space-between;font-size:11.5px;">' +
          '<span class="flex-row" style="gap:6px;"><span style="color:#4ade80;">' + ico('lock', 12) + '</span><span>周明正在共享 · 1080p30 H.264</span></span>' +
          '<button type="button" class="pill-badge accent" style="border:none;" data-action="cycle-share-zoom" data-instance="' + instanceId + '">缩放 ' + esc(st.shareZoom) + '</button>' +
        '</div>';

      var slide =
        '<div class="share-viewport">' +
          renderReviewSlide(st, instanceId, false) +
          (st.sharePipExpanded
            ? '<div class="pip-self" style="width:86px;height:112px;top:10px;right:10px;">' +
                renderVideoTile(NS.Data.PARTICIPANTS[1]) +
              '</div>'
            : '') +
        '</div>';

      var barCls = schemeId === 'scheme-a' ? 'meeting-dock-a' : (schemeId === 'scheme-c' ? 'meeting-dock-c' : 'meeting-dock-b');
      var ctrlBar =
        '<div class="' + barCls + '">' +
          '<div class="dock-row">' +
            '<button type="button" class="dock-btn ' + (st.micMuted ? 'is-danger' : '') + '" data-action="toggle-field" data-field="micMuted" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico(st.micMuted ? 'micOff' : 'mic', 16) + '</span><span>静音</span></button>' +
            '<button type="button" class="dock-btn is-active" data-action="nav-screen" data-target="annotation" data-toast="已打开共享屏幕批注" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('annotate', 16) + '</span><span>批注</span></button>' +
            '<button type="button" class="dock-btn" data-action="toggle-field" data-field="sharePipExpanded" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('cam', 16) + '</span><span>' + (st.sharePipExpanded ? '收起小窗' : '演讲者窗') + '</span></button>' +
            '<button type="button" class="dock-btn" data-action="toast-only" data-toast="已向周明发送请求远程控制" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('pointer', 16) + '</span><span>请求控制</span></button>' +
            '<button type="button" class="dock-btn" data-action="open-sheet" data-sheet="chat" data-instance="' + instanceId + '"><span class="dock-btn-circle">' + ico('chat', 16) + '</span><span>聊天</span></button>' +
          '</div>' +
        '</div>';

      return '<div class="meeting-shell">' + modeBar + statusPill + slide + ctrlBar + '</div>';
    }

    // Local share control panel
    var sources = [
      { id: 'screen', title: '共享整个手机屏幕', sub: '基于 MediaProjection 采集全屏画面', ico: 'shareScreen' },
      { id: 'doc', title: '共享照片或 PDF 文档', sub: '本地文件隔离投屏，保护系统隐私', ico: 'image' },
      { id: 'whiteboard', title: '发起多人协作白板', sub: '与参会者共同绘制 16:9 矢量画布', ico: 'whiteboard' }
    ];
    var srcHtml = '';
    for (var i = 0; i < sources.length; i++) {
      var s = sources[i];
      var active = st.hostSource === s.id;
      srcHtml +=
        '<button type="button" class="m-card" style="padding:11px 12px;text-align:left;display:flex;align-items:center;justify-content:space-between;border-color:' + (active ? 'var(--accent)' : 'var(--border)') + ';background:' + (active ? 'var(--accent-soft)' : 'var(--surface)') + ';" data-action="set-host-source" data-source="' + s.id + '" data-instance="' + instanceId + '">' +
          '<div class="flex-row">' +
            '<span class="avatar-circle" style="width:36px;height:36px;background:var(--accent);color:var(--on-accent);">' + ico(s.ico, 17) + '</span>' +
            '<div><div class="fw-700 fs-13">' + esc(s.title) + '</div><div class="fs-11 text-sub">' + esc(s.sub) + '</div></div>' +
          '</div>' +
          (active ? '<span style="color:var(--accent);">' + ico('check', 18) + '</span>' : '') +
        '</button>';
    }

    var hostBody =
      '<div class="app-body"><div class="pad-page">' +
        '<div class="fw-700 fs-13">选择共享方式</div>' +
        srcHtml +
        '<div class="m-card" style="overflow:hidden;">' +
          '<div class="settings-row">' +
            '<div><div class="fw-700 fs-13">同时共享设备系统音频</div><div class="fs-11 text-sub">Android 10+ AudioPlaybackCapture</div></div>' +
            '<button type="button" class="m-switch ' + (st.shareSysAudio ? 'is-on' : '') + '" data-action="toggle-field" data-field="shareSysAudio" data-instance="' + instanceId + '"></button>' +
          '</div>' +
          '<div class="settings-row">' +
            '<div><div class="fw-700 fs-13">防通知弹窗隐私盾</div><div class="fs-11 text-sub">自动隐藏敏感消息横幅与系统提示</div></div>' +
            '<button type="button" class="m-switch ' + (st.sharePrivacyShield ? 'is-on' : '') + '" data-action="toggle-field" data-field="sharePrivacyShield" data-instance="' + instanceId + '"></button>' +
          '</div>' +
          '<div class="settings-row">' +
            '<div><div class="fw-700 fs-13">画面质量策略</div><div class="fs-11 text-sub">' + (st.shareHdMode === 'smooth' ? '流畅优先 · 1080p 30fps' : '文字清晰优先 · 1080p 15fps') + '</div></div>' +
            '<button type="button" class="join-mini-btn is-ghost" data-action="toggle-hd-mode" data-instance="' + instanceId + '">切换</button>' +
          '</div>' +
        '</div>' +
        '<div class="m-card" style="padding:12px;background:var(--stage-bg);color:#f8fafc;">' +
          '<div class="flex-between" style="margin-bottom:8px;">' +
            '<span class="fs-11" style="color:#4ade80;">● 共享中悬浮控制条预览</span>' +
            '<span class="fs-11" style="opacity:0.7;">03:18</span>' +
          '</div>' +
          '<div class="flex-between">' +
            '<button type="button" class="join-mini-btn is-ghost" style="background:rgba(255,255,255,0.12);color:#fff;" data-action="toggle-field" data-field="hostPaused" data-instance="' + instanceId + '">' + (st.hostPaused ? '恢复共享' : '暂停共享') + '</button>' +
            '<button type="button" class="join-mini-btn" data-action="nav-screen" data-target="annotation" data-instance="' + instanceId + '">开启批注</button>' +
            '<button type="button" class="leave-pill-btn" data-action="nav-screen" data-target="meeting" data-toast="已停止屏幕共享" data-instance="' + instanceId + '">停止共享</button>' +
          '</div>' +
        '</div>' +
      '</div></div>';

    return '<div style="flex:1;min-height:0;display:flex;flex-direction:column;">' + modeBar + hostBody + '</div>';
  }

  /* ========================================================================
     6. Whiteboard Screen (whiteboard)
     ======================================================================== */
  function renderWhiteboard(schemeId, st, instanceId) {
    var topbar =
      '<div class="app-topbar" style="padding:6px 12px;">' +
        '<div class="flex-row" style="gap:6px;">' +
          '<button type="button" class="icon-btn-sm" style="width:30px;height:30px;" data-action="nav-screen" data-target="meeting" data-instance="' + instanceId + '">' + ico('back', 16) + '</button>' +
          '<div>' +
            '<div class="fw-700 fs-12">协作白板</div>' +
            '<div class="fs-11 text-sub">' + (st.wbLocked ? '已锁定 · 仅主持人可写' : '3 人协作中 · 实时同步') + '</div>' +
          '</div>' +
        '</div>' +
        '<div class="flex-row" style="gap:4px;">' +
          '<button type="button" class="icon-btn-sm" style="width:28px;height:28px;" title="撤销" data-action="canvas-undo" data-instance="' + instanceId + '">' + ico('undo', 14) + '</button>' +
          '<button type="button" class="icon-btn-sm" style="width:28px;height:28px;" title="重做" data-action="canvas-redo" data-instance="' + instanceId + '">' + ico('redo', 14) + '</button>' +
          '<button type="button" class="icon-btn-sm" style="width:28px;height:28px;" title="协作锁定" data-action="toggle-field" data-field="wbLocked" data-instance="' + instanceId + '">' + ico(st.wbLocked ? 'lock' : 'unlock', 14) + '</button>' +
          '<button type="button" class="join-mini-btn is-ghost" style="padding:4px 8px;font-size:11px;" data-action="toast-only" data-toast="已导出白板第 ' + (st.wbPage + 1) + ' 页 PNG" data-instance="' + instanceId + '">导出</button>' +
        '</div>' +
      '</div>';

    var tools = NS.Data.WB_TOOLS;
    var colors = NS.Data.INK_COLORS;
    var isChalk = schemeId === 'scheme-c' && st.wbChalkboard;

    var toolsButtons = '';
    for (var i = 0; i < tools.length; i++) {
      var t = tools[i];
      toolsButtons += '<button type="button" class="wb-tool-btn ' + (st.wbTool === t.id ? 'is-active' : '') + '" title="' + esc(t.label) + '" data-action="set-wb-tool" data-tool="' + t.id + '" data-instance="' + instanceId + '">' + ico(t.icon, 16) + '</button>';
    }

    var swatches = '';
    for (var c = 0; c < colors.length; c++) {
      var col = colors[c];
      swatches += '<button type="button" class="color-swatch ' + (st.wbColor === col.id ? 'is-active' : '') + '" style="background:' + col.id + ';" title="' + esc(col.name) + '" data-action="set-wb-color" data-color="' + col.id + '" data-instance="' + instanceId + '"></button>';
    }

    var pagePill =
      '<div style="position:absolute;top:10px;right:10px;z-index:12;display:flex;align-items:center;gap:4px;padding:4px 8px;border-radius:999px;background:rgba(15,23,42,0.78);color:#fff;font-size:11px;">' +
        '<button type="button" style="border:none;background:transparent;color:#fff;padding:0 3px;" data-action="wb-page-delta" data-delta="-1" data-instance="' + instanceId + '">' + ico('chevronLeft', 12) + '</button>' +
        '<span>' + (st.wbPage + 1) + ' / 3</span>' +
        '<button type="button" style="border:none;background:transparent;color:#fff;padding:0 3px;" data-action="wb-page-delta" data-delta="1" data-instance="' + instanceId + '">' + ico('chevronRight', 12) + '</button>' +
        (schemeId === 'scheme-c'
          ? '<button type="button" style="border:none;background:rgba(255,255,255,0.18);color:#fff;border-radius:999px;padding:1px 6px;margin-left:4px;font-size:10px;" data-action="toggle-field" data-field="wbChalkboard" data-instance="' + instanceId + '">' + (isChalk ? '白纸' : '黑板') + '</button>'
          : '') +
      '</div>';

    var canvasArea =
      '<div class="wb-canvas-wrap ' + (isChalk ? 'is-chalkboard' : '') + '">' +
        pagePill +
        '<canvas class="proto-canvas" data-canvas-kind="whiteboard" data-instance="' + instanceId + '" data-page="' + st.wbPage + '" data-chalk="' + (isChalk ? '1' : '0') + '"></canvas>' +
      '</div>';

    var mainArea = '';
    if (schemeId === 'scheme-b') {
      // Scheme B: Desktop-consistent left vertical tool rail + compact bottom color bar
      mainArea =
        '<div class="wb-main-area">' +
          '<div class="wb-rail-b">' + toolsButtons + '</div>' +
          canvasArea +
        '</div>' +
        '<div style="flex-shrink:0;padding:7px 12px;background:var(--surface);border-top:1px solid var(--border);display:flex;align-items:center;justify-content:space-between;">' +
          '<div class="flex-row" style="gap:6px;">' + swatches + '</div>' +
          '<div class="flex-row" style="gap:6px;">' +
            '<button type="button" class="join-mini-btn is-ghost" style="padding:4px 9px;font-size:11px;" data-action="canvas-clear" data-instance="' + instanceId + '">清空画布</button>' +
          '</div>' +
        '</div>';
    } else {
      // Scheme A / C: Full-screen canvas + bottom floating pill toolbar
      mainArea =
        '<div class="wb-main-area">' +
          canvasArea +
          '<div class="wb-floating-bar">' +
            '<div class="wb-tools-scroll">' + toolsButtons + '</div>' +
            '<div class="wb-colors-row">' +
              '<div class="flex-row" style="gap:6px;">' + swatches + '</div>' +
              '<div class="flex-row" style="gap:6px;">' +
                '<button type="button" class="wb-tool-btn" style="width:26px;height:26px;" title="清空" data-action="canvas-clear" data-instance="' + instanceId + '">' + ico('trash', 14) + '</button>' +
                '<button type="button" class="wb-tool-btn" style="width:26px;height:26px;" title="导入底图" data-action="toast-only" data-toast="支持导入 PNG / JPG 作为白板底图" data-instance="' + instanceId + '">' + ico('image', 14) + '</button>' +
              '</div>' +
            '</div>' +
          '</div>' +
        '</div>';
    }

    return '<div class="wb-workspace">' + topbar + mainArea + '</div>';
  }

  /* ========================================================================
     7. Annotation Screen (annotation)
     ======================================================================== */
  function renderAnnotation(schemeId, st, instanceId) {
    var topbar =
      '<div class="app-topbar" style="padding:6px 12px;background:#111827;color:#f8fafc;border-bottom-color:rgba(255,255,255,0.1);">' +
        '<div class="flex-row" style="gap:6px;">' +
          '<span class="pill-badge danger">' + ico('annotate', 11) + (st.annoPassthrough ? ' 操作原稿' : ' 正在批注') + '</span>' +
          '<div class="share-mode-switch" style="background:rgba(255,255,255,0.14);width:146px;">' +
            '<button type="button" class="share-mode-btn ' + (!st.annoPassthrough ? 'is-active' : '') + '" style="height:24px;font-size:10.5px;color:#fff;" data-action="set-anno-pass" data-pass="0" data-instance="' + instanceId + '">批注模式</button>' +
            '<button type="button" class="share-mode-btn ' + (st.annoPassthrough ? 'is-active' : '') + '" style="height:24px;font-size:10.5px;color:#fff;" data-action="set-anno-pass" data-pass="1" data-instance="' + instanceId + '">穿透操作</button>' +
          '</div>' +
        '</div>' +
        '<div class="flex-row" style="gap:4px;">' +
          '<button type="button" class="icon-btn-sm" style="width:28px;height:28px;background:rgba(255,255,255,0.12);border-color:transparent;color:#fff;" data-action="canvas-undo" data-instance="' + instanceId + '">' + ico('undo', 14) + '</button>' +
          '<button type="button" class="leave-pill-btn" style="padding:4px 10px;" data-action="nav-screen" data-target="share" data-instance="' + instanceId + '">退出</button>' +
        '</div>' +
      '</div>';

    var tools = NS.Data.ANNO_TOOLS;
    var colors = NS.Data.INK_COLORS;
    var toolsHtml = '';
    for (var i = 0; i < tools.length; i++) {
      var t = tools[i];
      toolsHtml += '<button type="button" class="wb-tool-btn ' + (st.annoTool === t.id ? 'is-active' : '') + '" title="' + esc(t.label) + '" data-action="set-anno-tool" data-tool="' + t.id + '" data-instance="' + instanceId + '">' + ico(t.icon, 16) + '</button>';
    }
    var swatches = '';
    for (var c = 0; c < colors.length; c++) {
      swatches += '<button type="button" class="color-swatch ' + (st.annoColor === colors[c].id ? 'is-active' : '') + '" style="background:' + colors[c].id + ';" data-action="set-anno-color" data-color="' + colors[c].id + '" data-instance="' + instanceId + '"></button>';
    }

    var toolbarHtml = '';
    if (schemeId === 'scheme-c' && st.annoCollapsed) {
      toolbarHtml =
        '<button type="button" class="anno-fab-c" title="展开批注工具" data-action="toggle-field" data-field="annoCollapsed" data-instance="' + instanceId + '">' + ico('annotate', 22) + '</button>';
    } else if (schemeId === 'scheme-b') {
      toolbarHtml =
        '<div style="flex-shrink:0;background:var(--surface);border-top:1px solid var(--border);padding:6px 10px;display:flex;flex-direction:column;gap:5px;z-index:15;">' +
          '<div class="wb-tools-scroll">' + toolsHtml + '</div>' +
          '<div class="wb-colors-row">' +
            '<div class="flex-row" style="gap:6px;">' + swatches + '</div>' +
            '<div class="flex-row" style="gap:6px;">' +
              '<button type="button" class="join-mini-btn is-ghost" style="padding:3px 8px;font-size:11px;" data-action="canvas-clear" data-instance="' + instanceId + '">清空</button>' +
              '<button type="button" class="join-mini-btn is-ghost" style="padding:3px 8px;font-size:11px;" data-action="toast-only" data-toast="已导出带批注的共享截图" data-instance="' + instanceId + '">截图</button>' +
            '</div>' +
          '</div>' +
        '</div>';
    } else {
      toolbarHtml =
        '<div class="wb-floating-bar">' +
          '<div class="wb-tools-scroll">' + toolsHtml + '</div>' +
          '<div class="wb-colors-row">' +
            '<div class="flex-row" style="gap:6px;">' + swatches + '</div>' +
            '<div class="flex-row" style="gap:5px;">' +
              '<button type="button" class="wb-tool-btn" style="width:26px;height:26px;" data-action="canvas-clear" data-instance="' + instanceId + '">' + ico('trash', 14) + '</button>' +
              (schemeId === 'scheme-c'
                ? '<button type="button" class="wb-tool-btn" style="width:26px;height:26px;" title="收起为悬浮球" data-action="toggle-field" data-field="annoCollapsed" data-instance="' + instanceId + '">' + ico('collapse', 14) + '</button>'
                : '') +
            '</div>' +
          '</div>' +
        '</div>';
    }

    return (
      '<div class="wb-workspace">' +
        topbar +
        '<div class="wb-main-area">' +
          '<div class="share-viewport' + (schemeId === 'scheme-b' || st.annoCollapsed ? '' : ' with-ink-tools') + '">' +
            renderReviewSlide(st, instanceId, true) +
          '</div>' +
          (schemeId !== 'scheme-b' ? toolbarHtml : '') +
        '</div>' +
        (schemeId === 'scheme-b' ? toolbarHtml : '') +
      '</div>'
    );
  }

  /* ========================================================================
     8. Settings Screen (settings)
     ======================================================================== */
  function renderSwitchRow(title, sub, field, val, instanceId) {
    return (
      '<div class="settings-row">' +
        '<div style="min-width:0;flex:1;">' +
          '<div class="fw-700 fs-13">' + esc(title) + '</div>' +
          (sub ? '<div class="fs-11 text-sub">' + esc(sub) + '</div>' : '') +
        '</div>' +
        '<button type="button" role="switch" aria-checked="' + val + '" aria-label="' + esc(title) + '" class="m-switch ' + (val ? 'is-on' : '') + '" data-action="toggle-field" data-field="' + field + '" data-instance="' + instanceId + '"></button>' +
      '</div>'
    );
  }

  function renderSettings(schemeId, st, instanceId) {
    var user = NS.Data.USER;
    var tabs = NS.Data.SETTINGS_TABS;
    var directory = schemeId === 'scheme-b';
    var overview = st.settingsTab === 'all';
    var show = function (sec) { return st.settingsTab === sec || (overview && !directory); };
    var tabHtml = '';
    if (!directory || overview) {
      tabHtml = '<div class="' + (directory ? 'm-card settings-directory' : 'settings-chips') + '">';
      tabs.forEach(function (tab) {
        if (directory && tab.id === 'all') return;
        var active = st.settingsTab === tab.id;
        var label = directory
          ? ico(tab.icon, 20) + '<span><strong>' + tab.label + '</strong><small>' + tab.detail + '</small></span>' + ico('chevronRight', 15)
          : tab.label;
        tabHtml += '<button type="button" class="' + (directory ? 'settings-link' : 'settings-chip') +
          (active ? ' is-active' : '') + '" data-action="set-settings-tab" data-tab="' + tab.id +
          '" data-instance="' + instanceId + '">' + label + '</button>';
      });
      tabHtml += '</div>';
    }

    var devices = '';
    if (schemeId === 'scheme-c' && show('general')) {
      devices = '<section aria-label="入会设备"><h3 class="settings-devices-title">入会设备</h3><div class="settings-devices">' +
        [['autoMicOnJoin', 'mic', '麦克风'], ['autoCamOnJoin', 'cam', '摄像头']].map(function (device) {
          var enabled = st[device[0]];
          return '<button type="button" class="device-choice" aria-pressed="' + enabled +
            '" data-action="toggle-field" data-field="' + device[0] + '" data-instance="' + instanceId + '">' +
            ico(device[1], 20) + '<strong>' + device[2] + '</strong><small>入会时' + (enabled ? '开启' : '关闭') + '</small></button>';
        }).join('') + '</div></section>';
    }

    var accountCard =
      '<div class="m-card" style="padding:12px 13px;display:flex;align-items:center;justify-content:space-between;">' +
        '<div class="flex-row">' +
          '<span class="avatar-circle" style="width:42px;height:42px;background:var(--accent);font-size:16px;">' + esc(user.initials) + '<span class="status-dot online"></span></span>' +
          '<div>' +
            '<div class="fw-700 fs-13">' + esc(user.name) + ' · ' + esc(user.dept) + '</div>' +
            '<div class="fs-11 text-sub">' + esc(user.email) + '</div>' +
          '</div>' +
        '</div>' +
        '<span class="pill-badge accent">演示模式</span>' +
      '</div>';

    var secHtml = '';
    if (show('general')) {
      var themeCards =
        '<div class="theme-preview-grid">' +
          '<button type="button" class="theme-mini-card ' + (st.settingsThemeChoice === 'scheme-a' ? 'is-active' : '') + '" data-action="set-settings-theme" data-theme="scheme-a" data-instance="' + instanceId + '">' +
            '<span class="theme-swatch-row"><i style="background:#0D7A67;"></i><i style="background:#EFF6F3;"></i></span>' +
            '<span>青岚 Teal</span>' +
          '</button>' +
          '<button type="button" class="theme-mini-card ' + (st.settingsThemeChoice === 'scheme-b' ? 'is-active' : '') + '" data-action="set-settings-theme" data-theme="scheme-b" data-instance="' + instanceId + '">' +
            '<span class="theme-swatch-row"><i style="background:#0969DA;"></i><i style="background:#F5F7FA;"></i></span>' +
            '<span>商务亮色</span>' +
          '</button>' +
          '<button type="button" class="theme-mini-card ' + (st.settingsThemeChoice === 'scheme-c' ? 'is-active' : '') + '" data-action="set-settings-theme" data-theme="scheme-c" data-instance="' + instanceId + '">' +
            '<span class="theme-swatch-row"><i style="background:#58B4FF;"></i><i style="background:#0D1117;"></i></span>' +
            '<span>沉浸暗夜</span>' +
          '</button>' +
        '</div>';
      secHtml +=
        '<div class="settings-group-title">常规与外观</div>' +
        '<div class="m-card settings-group">' +
          themeCards +
          (devices ? '' :
            renderSwitchRow('入会时默认开启麦克风', '', 'autoMicOnJoin', st.autoMicOnJoin, instanceId) +
            renderSwitchRow('入会时默认开启摄像头', '', 'autoCamOnJoin', st.autoCamOnJoin, instanceId)) +
          renderSwitchRow('会中保持屏幕常亮', '防止长时间观看共享自动息屏', 'keepScreenOn', st.keepScreenOn, instanceId) +
        '</div>';
    }

    if (show('video')) {
      secHtml +=
        '<div class="settings-group-title">视频与编码 (MediaCodec)</div>' +
        '<div class="m-card settings-group" style="padding-top:10px;">' +
          '<div class="cam-preview-box">' +
            '<span class="avatar-circle" style="width:50px;height:50px;background:var(--accent);font-size:18px;' + (st.camMirror ? 'transform:scaleX(-1);' : '') + '">' + esc(user.initials) + '</span>' +
            '<span style="position:absolute;left:10px;bottom:8px;font-size:11px;opacity:0.85;">前置摄像头预览 · ' + esc(st.camSpec) + '</span>' +
            '<span style="position:absolute;right:10px;top:8px;" class="pill-badge accent">' + (st.camMirror ? '已镜像' : '正常') + '</span>' +
          '</div>' +
          renderSwitchRow('本地预览画面镜像翻转', '仅影响本地自拍，不影响远端观看', 'camMirror', st.camMirror, instanceId) +
          '<div class="settings-row">' +
            '<div><div class="fw-700 fs-13">硬件编码偏好</div><div class="fs-11 text-sub">' + esc(st.codecPref) + '</div></div>' +
            '<button type="button" class="join-mini-btn is-ghost" data-action="cycle-codec" data-instance="' + instanceId + '">切换</button>' +
          '</div>' +
        '</div>';
    }

    if (show('audio')) {
      secHtml +=
        '<div class="settings-group-title">音频路由与设备自检</div>' +
        '<div class="m-card settings-group">' +
          '<div class="settings-row">' +
            '<div><div class="fw-700 fs-13">默认音频路由</div><div class="fs-11 text-sub">支持蓝牙 SCO / 扬声器 / 听筒</div></div>' +
            '<button type="button" class="join-mini-btn is-ghost" data-action="cycle-audio-route" data-instance="' + instanceId + '">' + esc(st.audioRoute) + '</button>' +
          '</div>' +
          '<div class="settings-row">' +
            '<div style="flex:1;min-width:0;">' +
              '<div class="fw-700 fs-13" style="margin-bottom:6px;">麦克风输入电平测试</div>' +
              '<div class="flex-row">' +
                '<div class="mic-meter-track"><div class="mic-meter-fill" style="width:' + (st.micTesting ? st.micLevel : 14) + '%;"></div></div>' +
                '<button type="button" class="join-mini-btn" style="padding:4px 10px;font-size:11px;" data-action="toggle-mic-test" data-instance="' + instanceId + '">' + (st.micTesting ? '停止测试' : '测试麦克风') + '</button>' +
              '</div>' +
            '</div>' +
          '</div>' +
        '</div>';
    }

    if (show('security')) {
      secHtml +=
        '<div class="settings-group-title">安全与端到端加密 (E2EE)</div>' +
        '<div class="m-card settings-group">' +
          renderSwitchRow('默认开启会议端到端加密', '基于 Rust FFI FrameCryptor 密钥协商', 'e2eeDefault', st.e2eeDefault, instanceId) +
          renderSwitchRow('屏幕共享隐私保护盾', '共享屏幕时自动屏蔽私聊与通知横幅', 'privacyShield', st.privacyShield, instanceId) +
          '<div class="settings-row">' +
            '<div><div class="fw-700 fs-13">会话安全指纹</div><div class="fs-11 text-sub" style="font-family:var(--font-mono);">8F4A · 21C9 · D03E · 99B1</div></div>' +
            '<span class="pill-badge success">' + ico('shield', 11) + ' 已验证</span>' +
          '</div>' +
        '</div>';
    }

    if (show('copilot')) {
      secHtml +=
        '<div class="settings-group-title">AI Copilot 智能协作</div>' +
        '<div class="m-card settings-group">' +
          renderSwitchRow('自动开启实时语音字幕', '本地/云端混合流式 ASR 转写', 'copilotAutoCaptions', st.copilotAutoCaptions, instanceId) +
          renderSwitchRow('双语实时翻译字幕', '中英互译同屏对照', 'copilotTranslate', st.copilotTranslate, instanceId) +
          renderSwitchRow('会后自动提炼纪要与待办', '支持一键导出 Markdown 会议摘要', 'copilotAutoMinutes', st.copilotAutoMinutes, instanceId) +
        '</div>';
    }

    if (show('about')) {
      secHtml +=
        '<div class="settings-group-title">网络诊断与关于</div>' +
        '<div class="m-card settings-group">' +
          '<div class="settings-row">' +
            '<div><div class="fw-700 fs-13">Cohavora Kernel v1.0 · Android</div><div class="fs-11 text-sub">RTT 24ms · 丢包 0.0% · JNI Bridge Ready</div></div>' +
            '<button type="button" class="join-mini-btn is-ghost" data-action="toast-only" data-toast="当前已是最新版本 v1.0.0" data-instance="' + instanceId + '">检查更新</button>' +
          '</div>' +
        '</div>';
    }

    return (
      '<div class="app-topbar">' +
        (directory && !overview
          ? '<button type="button" class="settings-back" data-action="set-settings-tab" data-tab="all" data-instance="' + instanceId + '">' + ico('back', 16) + '设置</button>'
          : '<div class="fw-700" style="font-size:17px;">设置与偏好</div>') +
      '</div>' +
      '<div class="app-body"><div class="pad-page">' + (directory && !overview ? '' : accountCard) + devices + tabHtml + secHtml + '</div></div>' +
      renderBottomNav(schemeId, 'settings', instanceId, st.inMeeting)
    );
  }

  /* ========================================================================
     Bottom Sheets (High-Frequency Secondary Interaction Modals)
     ======================================================================== */
  function renderSheet(schemeId, st, instanceId) {
    if (!st.sheet) return '';
    var title = '';
    var body = '';

    if (st.sheet === 'join') {
      title = '加入会议';
      body =
        '<div class="m-input-wrap"><input class="m-input" type="text" value="842 910 365" data-draft="joinRoom" placeholder="输入 9 位会议号"></div>' +
        '<div class="m-input-wrap"><input class="m-input" type="password" data-draft="roomPassword" placeholder="会议密码（如无则留空）"></div>' +
        '<div class="m-card" style="overflow:hidden;">' +
          renderSwitchRow('入会时开启麦克风', '', 'autoMicOnJoin', st.autoMicOnJoin, instanceId) +
          renderSwitchRow('入会时开启摄像头', '', 'autoCamOnJoin', st.autoCamOnJoin, instanceId) +
          renderSwitchRow('端到端加密 (E2EE)', '', 'e2eeDefault', st.e2eeDefault, instanceId) +
        '</div>' +
        '<button type="button" class="m-btn-primary" data-action="nav-screen" data-target="meeting" data-toast="正在进入会议…" data-instance="' + instanceId + '">立即加入会议</button>';
    } else if (st.sheet === 'meetingDetail') {
      var meeting = st.meetings.find(function (m) { return m.id === st.selectedMeetingId; });
      if (!meeting) return '';
      title = meeting.title;
      body = '<dl class="meeting-facts">' +
        '<dt>时间</dt><dd>' + esc(meeting.time) + '</dd>' +
        '<dt>主持人</dt><dd>' + esc(meeting.host) + '</dd>' +
        '<dt>会议号</dt><dd>' + esc(meeting.code) + '</dd>' +
        '<dt>状态</dt><dd>' + esc(meeting.statusText) + '</dd></dl>';
    } else if (st.sheet === 'schedule') {
      title = '预约会议';
      body =
        '<div class="m-input-wrap"><input class="m-input" type="text" value="Android UI 定稿评审会" data-draft="scheduleTitle" placeholder="会议主题"></div>' +
        '<div class="flex-row">' +
          '<div class="m-input-wrap" style="flex:1;"><input class="m-input fs-12" type="text" data-draft="scheduleTime" value="今天 17:00"></div>' +
          '<div class="m-input-wrap" style="width:110px;"><input class="m-input fs-12" type="text" data-draft="scheduleDuration" value="45 分钟"></div>' +
        '</div>' +
        '<div class="m-card" style="overflow:hidden;">' +
          renderSwitchRow('启用端到端加密', '仅受邀成员可解密音视频与白板', 'e2eeDefault', st.e2eeDefault, instanceId) +
        '</div>' +
        '<button type="button" class="m-btn-primary" data-action="save-schedule" data-instance="' + instanceId + '">完成预约</button>';
    } else if (st.sheet === 'participants') {
      title = '参会人管理 (6)';
      var rows = '';
      for (var i = 0; i < NS.Data.PARTICIPANTS.length; i++) {
        var p = meetingParticipant(NS.Data.PARTICIPANTS[i], st);
        rows +=
          '<div class="flex-between" style="padding:7px 0;border-bottom:1px solid var(--border);">' +
            '<div class="flex-row">' +
              '<span class="avatar-circle" style="width:32px;height:32px;background:' + p.color + ';font-size:12px;">' + esc(p.short) + '</span>' +
              '<div><div class="fw-700 fs-12">' + esc(p.name) + '</div><div class="fs-11 text-sub">' + esc(p.role) + ' · ' + esc(p.device) + '</div></div>' +
            '</div>' +
            '<div class="flex-row" style="gap:6px;">' +
              (p.hand ? '<span class="pill-badge warning">举手</span>' : '') +
              '<span style="color:' + (p.muted ? 'var(--danger)' : 'var(--success)') + ';">' + ico(p.muted ? 'micOff' : 'mic', 15) + '</span>' +
              '<span style="color:' + (p.camOn ? 'var(--accent)' : 'var(--text-muted)') + ';">' + ico(p.camOn ? 'cam' : 'camOff', 15) + '</span>' +
            '</div>' +
          '</div>';
      }
      body =
        rows +
        '<div class="flex-row" style="margin-top:4px;">' +
          '<button type="button" class="m-btn-outline" style="flex:1;" data-action="toast-only" data-toast="已执行全体静音" data-instance="' + instanceId + '">全体静音</button>' +
          '<button type="button" class="m-btn-primary" style="flex:1;" data-action="toast-only" data-toast="已复制会议邀请链接" data-instance="' + instanceId + '">邀请成员</button>' +
        '</div>';
    } else if (st.sheet === 'chat') {
      title = '会中聊天 (' + st.chats.length + ')';
      var msgs = '';
      for (var c = 0; c < st.chats.length; c++) {
        var msg = st.chats[c];
        msgs +=
          '<div style="display:flex;flex-direction:column;align-items:' + (msg.self ? 'flex-end' : 'flex-start') + ';gap:2px;">' +
            '<span class="fs-11 text-muted">' + esc(msg.sender) + ' · ' + esc(msg.time) + '</span>' +
            '<div style="max-width:84%;padding:8px 11px;border-radius:12px;font-size:12px;line-height:1.45;background:' + (msg.self ? 'var(--accent)' : 'var(--surface-alt)') + ';color:' + (msg.self ? 'var(--on-accent)' : 'var(--text)') + ';">' + esc(msg.text) + '</div>' +
          '</div>';
      }
      body =
        '<div style="display:flex;flex-direction:column;gap:8px;max-height:220px;overflow-y:auto;">' + msgs + '</div>' +
        '<div class="flex-row" style="margin-top:4px;">' +
          '<div class="m-input-wrap" style="flex:1;height:38px;"><input class="m-input fs-12" type="text" data-input="chat-draft" data-instance="' + instanceId + '" value="' + esc(st.chatInput) + '" placeholder="发送消息给所有人…"></div>' +
          '<button type="button" class="join-mini-btn" style="height:38px;" data-action="send-chat" data-instance="' + instanceId + '">' + ico('send', 15) + '</button>' +
        '</div>';
    } else if (st.sheet === 'copilot') {
      title = 'AI Copilot 实时会议纪要';
      var hi = '';
      for (var h = 0; h < NS.Data.COPILOT_SUMMARY.highlights.length; h++) {
        hi += '<li style="margin-bottom:5px;">' + esc(NS.Data.COPILOT_SUMMARY.highlights[h]) + '</li>';
      }
      var td = '';
      for (var t = 0; t < NS.Data.COPILOT_SUMMARY.todos.length; t++) {
        var todo = NS.Data.COPILOT_SUMMARY.todos[t];
        td += '<div class="flex-between fs-12" style="padding:6px 8px;border-radius:8px;background:var(--surface-alt);"><span><strong>' + esc(todo.owner) + '：</strong>' + esc(todo.task) + '</span></div>';
      }
      body =
        '<div class="m-card" style="padding:10px 12px;background:var(--accent-soft);">' +
          '<div class="fw-700 fs-12" style="color:var(--accent);margin-bottom:5px;">' + ico('copilot', 13) + ' 核心结论提炼</div>' +
          '<ul style="margin:0;padding-left:16px;font-size:12px;line-height:1.5;">' + hi + '</ul>' +
        '</div>' +
        '<div class="fw-700 fs-12">自动识别待办 (' + NS.Data.COPILOT_SUMMARY.todos.length + ')</div>' +
        td +
        '<button type="button" class="m-btn-primary" style="height:38px;" data-action="toast-only" data-toast="已复制 Markdown 纪要到剪贴板" data-instance="' + instanceId + '">复制会议纪要</button>';
    } else if (st.sheet === 'more') {
      title = '更多会中操作';
      var gridBtns = [
        { act: 'toggle-field', field: 'handRaised', ico: 'hand', label: st.handRaised ? '放下举手' : '举手发言' },
        { act: 'toggle-field', field: 'captionsOn', ico: 'captions', label: st.captionsOn ? '关闭字幕' : '实时字幕' },
        { act: 'nav-screen', target: 'whiteboard', ico: 'whiteboard', label: '协作白板' },
        { act: 'nav-screen', target: 'annotation', ico: 'annotate', label: '屏幕批注' },
        { act: 'toggle-field', field: 'recordingOn', ico: 'record', label: st.recordingOn ? '停止录制' : '本地录制' },
        { act: 'nav-screen', target: 'settings', ico: 'settings', label: '会中设置' }
      ];
      var gHtml = '<div style="display:grid;grid-template-columns:repeat(3,1fr);gap:10px;">';
      for (var gb = 0; gb < gridBtns.length; gb++) {
        var b = gridBtns[gb];
        gHtml +=
          '<button type="button" class="m-card" style="padding:12px 6px;display:flex;flex-direction:column;align-items:center;gap:6px;font-size:11.5px;font-weight:600;" data-action="' + b.act + '"' + (b.field ? ' data-field="' + b.field + '"' : '') + (b.target ? ' data-target="' + b.target + '"' : '') + ' data-instance="' + instanceId + '">' +
            ico(b.ico, 20) + '<span>' + esc(b.label) + '</span>' +
          '</button>';
      }
      gHtml += '</div>';
      body = gHtml + '<div class="fs-11 text-sub" style="text-align:center;">端到端加密已激活 · 指纹 8F4A-21C9</div>';
    } else if (st.sheet === 'contactDetail') {
      var target = null;
      for (var cu = 0; cu < NS.Data.CONTACTS_LIST.length; cu++) {
        if (NS.Data.CONTACTS_LIST[cu].id === st.selectedContactId) { target = NS.Data.CONTACTS_LIST[cu]; break; }
      }
      if (target) {
        var isStar = !!st.starredIds[target.id];
        title = '联系人名片';
        body =
          '<div class="flex-row" style="gap:12px;">' +
            '<span class="avatar-circle" style="width:52px;height:52px;background:' + target.color + ';font-size:19px;">' + esc(target.short) + '<span class="status-dot ' + target.status + '"></span></span>' +
            '<div style="flex:1;min-width:0;">' +
              '<div class="fw-700" style="font-size:16px;">' + esc(target.name) + '</div>' +
              '<div class="fs-12 text-sub">' + esc(target.dept) + ' · ' + esc(target.title) + '</div>' +
              '<div class="fs-11 text-muted" style="margin-top:2px;">状态：' + esc(target.statusText) + '</div>' +
            '</div>' +
            '<button type="button" class="icon-btn-sm" data-action="toggle-star" data-contact="' + target.id + '" data-instance="' + instanceId + '">' + ico(isStar ? 'starFill' : 'star', 17) + '</button>' +
          '</div>' +
          '<div class="m-card" style="padding:10px 12px;font-size:12px;display:flex;flex-direction:column;gap:5px;">' +
            '<div class="flex-between"><span class="text-sub">个人会议号</span><span class="fw-700" style="font-family:var(--font-mono);">' + esc(target.pmi) + '</span></div>' +
            '<div class="flex-between"><span class="text-sub">企业邮箱</span><span>' + esc(target.email) + '</span></div>' +
          '</div>' +
          '<div style="display:grid;grid-template-columns:1fr 1fr;gap:8px;">' +
            '<button type="button" class="m-btn-outline" data-action="nav-screen" data-target="meeting" data-toast="正在语音呼叫 ' + esc(target.name) + '" data-instance="' + instanceId + '">' + ico('phone', 15) + '<span>语音呼叫</span></button>' +
            '<button type="button" class="m-btn-primary" style="height:40px;" data-action="nav-screen" data-target="meeting" data-toast="正在视频呼叫 ' + esc(target.name) + '" data-instance="' + instanceId + '">' + ico('cam', 15) + '<span>视频呼叫</span></button>' +
          '</div>';
      }
    }

    return (
      '<div class="sheet-backdrop" data-action="close-sheet-backdrop" data-instance="' + instanceId + '">' +
        '<div class="bottom-sheet" data-stop-backdrop="1">' +
          '<div class="sheet-handle"></div>' +
          '<div class="sheet-head">' +
            '<span class="fw-700 fs-13">' + esc(title) + '</span>' +
            '<button type="button" class="icon-btn-sm" style="width:28px;height:28px;" data-action="close-sheet" data-instance="' + instanceId + '">' + ico('close', 14) + '</button>' +
          '</div>' +
          '<div class="sheet-body">' + body + '</div>' +
        '</div>' +
      '</div>'
    );
  }

  function renderPhone(schemeId, screenId, instState, instanceId, isLandscape) {
    var st = instState || defaultInstanceState(schemeId);
    var activeThemeId = (st && st.settingsThemeChoice) || schemeId;
    var activeThemeScheme = NS.Data.getScheme(activeThemeId);
    var content = '';
    if (screenId === 'login') content = renderLogin(schemeId, st, instanceId);
    else if (screenId === 'home') content = renderHome(schemeId, st, instanceId);
    else if (screenId === 'meeting') content = renderMeeting(schemeId, st, instanceId);
    else if (screenId === 'contacts') content = renderContacts(schemeId, st, instanceId);
    else if (screenId === 'share') content = renderShare(schemeId, st, instanceId);
    else if (screenId === 'whiteboard') content = renderWhiteboard(schemeId, st, instanceId);
    else if (screenId === 'annotation') content = renderAnnotation(schemeId, st, instanceId);
    else if (screenId === 'settings') content = renderSettings(schemeId, st, instanceId);

    var toastHtml = st.toast ? '<div class="phone-toast">' + esc(st.toast) + '</div>' : '';

    return (
      '<div class="phone-frame ' + activeThemeScheme.themeClass + ' layout-' + esc(schemeId) + (isLandscape ? ' landscape' : '') + '" data-phone-instance="' + esc(instanceId) + '">' +
        '<div class="phone-punch"></div>' +
        '<div class="phone-screen">' +
          renderStatusBar(activeThemeId, schemeId, screenId, isLandscape) +
          content +
          renderNavPill(activeThemeId, screenId) +
          renderSheet(schemeId, st, instanceId) +
          toastHtml +
        '</div>' +
      '</div>'
    );
  }

  NS.Screens = {
    defaultInstanceState: defaultInstanceState,
    renderPhone: renderPhone
  };
})(window);
