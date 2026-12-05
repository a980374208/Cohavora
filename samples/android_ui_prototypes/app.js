// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

(function (root) {
  'use strict';

  var NS = root.CohavoraProto = root.CohavoraProto || {};
  var Data = NS.Data;
  var Screens = NS.Screens;
  var Icons = NS.Icons;

  var STORAGE_KEY = 'cohavora_android_proto_v1';

  var workbench = {
    mode: 'compare',          // compare | gallery | interactive
    activeScreen: 'meeting',  // On first open, compare gallery, speaker, and PiP layouts
    activeScheme: Data.SCHEMES[0].id,
    orientation: 'portrait',  // portrait | landscape
    zoom: 'auto'              // auto | 0.85 | 1
  };

  var instanceStates = {};
  var focusedInstance = null;
  var canvasStores = {};
  var toastTimers = {};
  var micTimer = null;
  var lastRenderedScreen = null;
  var lastRenderedMode = null;

  function loadSavedPrefs() {
    try {
      var raw = root.localStorage && root.localStorage.getItem(STORAGE_KEY);
      if (!raw) return;
      var parsed = JSON.parse(raw);
      if (parsed && parsed.mode) workbench.mode = parsed.mode;
      if (parsed && parsed.activeScreen) workbench.activeScreen = parsed.activeScreen;
      if (parsed && parsed.activeScheme) workbench.activeScheme = parsed.activeScheme;
      if (parsed && parsed.orientation) workbench.orientation = parsed.orientation;
      if (parsed && parsed.zoom) workbench.zoom = parsed.zoom;
    } catch (e) {
      // Ignore storage exceptions under file:// or private browsing mode
    }
  }

  function savePrefs() {
    try {
      if (root.localStorage) {
        root.localStorage.setItem(STORAGE_KEY, JSON.stringify(workbench));
      }
    } catch (e) {
      // Ignore unavailable storage
    }
  }

  function getInstState(instanceId, schemeId) {
    if (!instanceStates[instanceId]) {
      instanceStates[instanceId] = Screens.defaultInstanceState(schemeId);
    }
    return instanceStates[instanceId];
  }

  function schemeFromInstanceId(instanceId) {
    if (instanceId.indexOf('scheme-b') >= 0) return 'scheme-b';
    if (instanceId.indexOf('scheme-c') >= 0) return 'scheme-c';
    return 'scheme-a';
  }

  function showToast(instanceId, text) {
    var schemeId = schemeFromInstanceId(instanceId);
    var st = getInstState(instanceId, schemeId);
    st.toast = text;
    if (toastTimers[instanceId]) clearTimeout(toastTimers[instanceId]);
    toastTimers[instanceId] = setTimeout(function () {
      st.toast = '';
      var toast = document.querySelector('[data-phone-instance="' + instanceId + '"] .phone-toast');
      if (toast) toast.remove();
    }, 1800);
  }

  function computeScale() {
    var isLand = workbench.orientation === 'landscape';
    if (workbench.zoom !== 'auto') {
      return parseFloat(workbench.zoom) || 1;
    }
    var vw = root.innerWidth || 1280;
    var vh = root.innerHeight || 800;
    if (vw <= 720) {
      var chromeWidth = workbench.mode === 'interactive' ? 24 : 52;
      return Math.min(1, (vw - chromeWidth) / (isLand ? 740 : 390));
    }
    if (workbench.mode === 'compare') {
      if (isLand) {
        var columns = vw <= 1120 ? 2 : 3;
        return Math.min(0.95, ((Math.min(vw, 1680) - 40 - (columns - 1) * 20) / columns - 34) / 740);
      }
      var perCol = (Math.min(vw, 1680) - 182) / 3;
      var s = perCol / 390;
      var byH = (vh - 258) / 844;
      return Math.min(0.96, s, Math.max(0.60, byH));
    }
    if (workbench.mode === 'gallery') {
      return isLand ? 0.62 : 0.72;
    }
    // interactive
    if (isLand) {
      return Math.max(0.68, Math.min(1.0, (vw - 420) / 740));
    }
    return Math.max(0.72, Math.min(0.96, (vh - 175) / 844));
  }

  function wrapPhone(phoneHtml, scale) {
    var isLand = workbench.orientation === 'landscape';
    var rawW = isLand ? 740 : 390;
    var rawH = isLand ? 360 : 844;
    var outW = Math.round(rawW * scale);
    var outH = Math.round(rawH * scale);
    return (
      '<div class="device-viewport"><div class="phone-zoom-outer" style="width:' + outW + 'px;height:' + outH + 'px;">' +
        '<div class="phone-zoom-inner" style="width:' + rawW + 'px;height:' + rawH + 'px;transform:scale(' + scale.toFixed(4) + ');">' +
          phoneHtml +
        '</div>' +
      '</div></div>'
    );
  }

  function renderTopBarState() {
    var logo = document.getElementById('wb-logo');
    if (logo && !logo.innerHTML) logo.innerHTML = Icons.icon('cohavora', 22);

    var iconHolders = document.querySelectorAll('.wb-btn-ico[data-ico]');
    for (var i = 0; i < iconHolders.length; i++) {
      if (!iconHolders[i].innerHTML) {
        iconHolders[i].innerHTML = Icons.icon(iconHolders[i].getAttribute('data-ico'), 14);
      }
    }

    var modeBtns = document.querySelectorAll('[data-wb-action="set-mode"]');
    for (var m = 0; m < modeBtns.length; m++) {
      modeBtns[m].classList.toggle('is-active', modeBtns[m].getAttribute('data-mode') === workbench.mode);
      modeBtns[m].setAttribute('aria-pressed', modeBtns[m].classList.contains('is-active'));
    }

    var oriBtns = document.querySelectorAll('[data-wb-action="set-orientation"]');
    for (var o = 0; o < oriBtns.length; o++) {
      oriBtns[o].classList.toggle('is-active', oriBtns[o].getAttribute('data-orientation') === workbench.orientation);
      oriBtns[o].setAttribute('aria-pressed', oriBtns[o].classList.contains('is-active'));
    }

    var zoomBtns = document.querySelectorAll('[data-wb-action="set-zoom"]');
    for (var z = 0; z < zoomBtns.length; z++) {
      zoomBtns[z].classList.toggle('is-active', zoomBtns[z].getAttribute('data-zoom') === workbench.zoom);
      zoomBtns[z].setAttribute('aria-pressed', zoomBtns[z].classList.contains('is-active'));
    }
  }

  function renderSecondaryNav() {
    var tabsEl = document.getElementById('screen-tabs');
    var swEl = document.getElementById('scheme-switcher');
    var html = '';
    for (var i = 0; i < Data.SCREENS.length; i++) {
      var scr = Data.SCREENS[i];
      var active = (workbench.mode !== 'gallery' && scr.id === workbench.activeScreen) ? ' is-active' : '';
      html +=
        '<button type="button" class="screen-tab' + active + '" aria-pressed="' + Boolean(active) + '" data-wb-action="set-screen" data-screen="' + scr.id + '">' +
          '<span>' + scr.label + '</span>' +
        '</button>';
    }
    tabsEl.innerHTML = html;

    if (workbench.mode === 'compare') {
      swEl.innerHTML = '';
    } else {
      var swHtml = '';
      for (var s = 0; s < Data.SCHEMES.length; s++) {
        var sc = Data.SCHEMES[s];
        var isAct = sc.id === workbench.activeScheme ? ' is-active' : '';
        swHtml +=
          '<button type="button" class="scheme-pill' + isAct + '" data-wb-action="set-scheme" data-scheme="' + sc.id + '">' +
            '<span class="scheme-dot" style="background:' + sc.palette[0] + ';"></span>' +
            '<span>' + sc.shortName + '</span>' +
          '</button>';
      }
      swEl.innerHTML = swHtml;
    }
  }

  function guideBulletsForScreen(screenId) {
    var map = {
      login: ['点击「账号登录 / 注册账号 / 访客入会」切换三段表单', '点击「恢复」或「登录 Cohavora」直接跳入主界面', '点击密码框小眼睛切换明文，展开「高级服务器设置」'],
      home: ['点击「加入会议」或「预约会议」弹出移动端 Bottom Sheet', '点击个人会议号 PMI 药丸复制会议号', '点击日程「立即入会」直接进入会中演示，或用底栏跳转其他页面'],
      meeting: ['点击右上角「视图切换」按钮在 4 宫格 / 演讲者聚焦 / 沉浸态间切换', '点击底部「静音 / 视频 / 字幕」实时改变状态，点击「参会人 / 聊天 / AI 纪要 / 更多」打开弹窗', '聊天弹窗支持输入文本后发送真实新增消息，建议切换顶部「横屏」查看宽屏效果'],
      contacts: ['在搜索框输入「周明 / 内核 / 设计」即时过滤联系人树', '点击「新联系人请求」展开并点击「同意」消减红点计数', '切换「联系人分组 / 企业组织架构」，点击任意成员弹出名片并切换星标'],
      share: ['使用顶部双态胶囊在「观看他人共享」与「本机共享控制台」之间一键切换', '观看模式下可切换缩放倍率（100% / 125% / 150%）、收起演讲者窗或直接跳转批注页', '本机控制台可切换「共享系统音频」「防通知隐私盾」与共享源'],
      whiteboard: ['直接在画布上用鼠标/触控拖拽绘制（支持画笔、荧光笔、直线、矩形、椭圆、箭头、文字、橡皮、激光笔）', '点击右上角页码切换 3 页预设画板，支持「撤销 / 重做 / 清空 / 锁定权限」', '方案 C 独有顶部「黑板 / 白纸」一键切换，方案 B 复刻桌面左侧竖轨'],
      annotation: ['切到「穿透操作」后可点原稿翻页，每页单独保留笔迹', '在共享原稿上圈画，退出批注后仍可看到标记', '方案 C 可将工具收起到右下角'],
      settings: ['青岚按分组浏览，商务版从分类目录进入详情，暗夜版可直接调整入会设备', '在音频设置中测试模拟电平，或切换扬声器、听筒和蓝牙耳机', '在常规设置中预览三套配色']
    };
    return map[screenId] || [];
  }

  function renderStage() {
    var stage = document.getElementById('stage');
    var scrollMap = {};
    if (lastRenderedScreen !== workbench.activeScreen || lastRenderedMode !== workbench.mode) {
      Object.keys(instanceStates).forEach(function (key) { instanceStates[key].sheet = null; });
    }
    var preserveScroll = (lastRenderedScreen === workbench.activeScreen && lastRenderedMode === workbench.mode);
    if (preserveScroll && stage) {
      var prevBodies = stage.querySelectorAll('.phone-frame[data-phone-instance]');
      for (var pb = 0; pb < prevBodies.length; pb++) {
        var bEl = prevBodies[pb].querySelector('.app-body');
        if (bEl && bEl.scrollTop) {
          scrollMap[prevBodies[pb].getAttribute('data-phone-instance')] = bEl.scrollTop;
        }
      }
    }
    var isLand = workbench.orientation === 'landscape';
    var scale = computeScale();
    var scrMeta = Data.getScreen(workbench.activeScreen);

    var banner =
      '<div class="stage-banner">' +
        '<div class="stage-banner-left">' +
          '<h1>' + (workbench.mode === 'gallery' ? '八屏总览' : scrMeta.label) + '</h1>' +
          '<span class="stage-desc">' + (workbench.mode === 'gallery'
            ? Data.getScheme(workbench.activeScheme).shortName : scrMeta.desc) + '</span>' +
        '</div>' +
        (scrMeta.landscapeRecommended && !isLand && workbench.mode !== 'gallery'
          ? '<button type="button" class="stage-hint" data-wb-action="set-orientation" data-orientation="landscape">推荐切换横屏对比此界面</button>'
          : '<span class="stage-size">' + (isLand ? '740 × 360' : '390 × 844') + ' · ' + Math.round(scale * 100) + '%</span>') +
      '</div>';

    var content = '';
    if (workbench.mode === 'compare') {
      content = '<div class="compare-grid' + (isLand ? ' is-landscape' : '') + '">';
      for (var i = 0; i < Data.SCHEMES.length; i++) {
        var sc = Data.SCHEMES[i];
        var instId = 'cmp-' + sc.id;
        var st = getInstState(instId, sc.id);
        var phoneHtml = Screens.renderPhone(sc.id, workbench.activeScreen, st, instId, isLand);
        var dots = '';
        for (var p = 0; p < sc.palette.length; p++) {
          dots += '<span style="background:' + sc.palette[p] + ';"></span>';
        }
        var bullets = '';
        for (var b = 0; b < sc.bullets.length; b++) {
          bullets += '<li>' + sc.bullets[b] + '</li>';
        }
        content +=
          '<section class="scheme-column" data-scheme="' + sc.id + '">' +
            '<div class="scheme-col-head">' +
              '<div>' +
                '<div class="scheme-col-title">' +
                  '<span class="scheme-code-badge" style="background:' + sc.palette[0] + ';color:#fff;">' + sc.code + '</span>' +
                  '<span>' + sc.name + '</span>' +
                '</div>' +
                '<div class="scheme-col-sub">' + scrMeta.layouts[sc.code] + '</div>' +
              '</div>' +
              '<div style="display:flex;flex-direction:column;align-items:flex-end;gap:6px;">' +
                '<div class="palette-dots">' + dots + '</div>' +
                '<button type="button" class="scheme-focus-btn" data-wb-action="focus-scheme" data-scheme="' + sc.id + '">单独查看 ↗</button>' +
              '</div>' +
            '</div>' +
            wrapPhone(phoneHtml, scale) +
            '<details class="scheme-notes"><summary>布局说明</summary>' +
              '<ul>' + bullets + '</ul>' +
              '<div class="scheme-compose-tip">Compose 落地：' + sc.composeNote + '</div>' +
            '</details>' +
          '</section>';
      }
      content += '</div>';
    } else if (workbench.mode === 'gallery') {
      var gScheme = Data.getScheme(workbench.activeScheme);
      content = '<div class="gallery-grid' + (isLand ? ' is-landscape' : '') + '">';
      for (var s = 0; s < Data.SCREENS.length; s++) {
        var scr = Data.SCREENS[s];
        var gInstId = 'gal-' + gScheme.id + '-' + scr.id;
        var gst = getInstState(gInstId, gScheme.id);
        var gPhone = Screens.renderPhone(gScheme.id, scr.id, gst, gInstId, isLand);
        content +=
          '<div class="gallery-item">' +
            '<div class="gallery-item-head">' +
              '<span class="gallery-item-title">' + (s + 1) + '. ' + scr.label + '</span>' +
              '<button type="button" class="scheme-focus-btn" data-wb-action="open-single" data-screen="' + scr.id + '">交互体验</button>' +
            '</div>' +
            '<div class="gallery-item-desc">' + scr.desc + '</div>' +
            wrapPhone(gPhone, scale) +
          '</div>';
      }
      content += '</div>';
    } else {
      var curScheme = Data.getScheme(workbench.activeScheme);
      var sInstId = focusedInstance || 'single-' + curScheme.id;
      var sst = getInstState(sInstId, curScheme.id);
      var sPhone = Screens.renderPhone(curScheme.id, workbench.activeScreen, sst, sInstId, isLand);
      var guides = guideBulletsForScreen(workbench.activeScreen);
      var gList = '';
      for (var gi = 0; gi < guides.length; gi++) {
        gList += '<li>' + guides[gi] + '</li>';
      }
      content =
        '<div class="interactive-layout">' +
          wrapPhone(sPhone, scale) +
          '<aside class="guide-panel">' +
            '<div class="flex-between">' +
              '<h3>交互指南 · ' + scrMeta.label + '</h3>' +
              '<span class="pill-badge accent">' + curScheme.shortName + '</span>' +
            '</div>' +
            '<ul class="guide-list">' + gList + '</ul>' +
            '<div class="guide-actions">' +
              '<button type="button" class="guide-btn is-primary" data-wb-action="reset-instance" data-instance="' + sInstId + '">重置本机状态</button>' +
              '<button type="button" class="guide-btn" data-wb-action="set-orientation" data-orientation="' + (isLand ? 'portrait' : 'landscape') + '">切到' + (isLand ? '竖屏' : '横屏') + '</button>' +
              '<button type="button" class="guide-btn" data-wb-action="set-mode" data-mode="compare">回到三方案对比</button>' +
            '</div>' +
            '<div class="fs-12" style="color:var(--wb-text-sub);border-top:1px solid var(--wb-border);padding-top:10px;">' +
              '<strong>Compose 实现说明：</strong><br>' + curScheme.composeNote +
            '</div>' +
          '</aside>' +
        '</div>';
    }

    stage.innerHTML = banner + content;
    stage.querySelectorAll('[data-draft]').forEach(function (input) {
      var instance = input.closest('[data-phone-instance]').dataset.phoneInstance;
      var saved = instanceStates[instance].formDrafts[input.dataset.draft];
      if (saved !== undefined) input.value = saved;
    });
    lastRenderedScreen = workbench.activeScreen;
    lastRenderedMode = workbench.mode;
    if (preserveScroll) {
      for (var instKey in scrollMap) {
        if (Object.prototype.hasOwnProperty.call(scrollMap, instKey)) {
          var targetFrame = stage.querySelector('.phone-frame[data-phone-instance="' + instKey + '"] .app-body');
          if (targetFrame) targetFrame.scrollTop = scrollMap[instKey];
        }
      }
    }
    initAllCanvases();
  }

  /* ========================================================================
     Normalized Vector Canvas Drawing Engine (Whiteboard + Annotation)
     ======================================================================== */
  function buildPresetStrokes(kind, page) {
    if (kind === 'annotation') {
      return [{ type: 'ellipse', color: '#E11D48', width: 2.5, anchor: '[data-anno-target]' }];
    }
    if (page === 0) {
      return [
        { type: 'text', color: '#0969DA', width: 3, x1: 0.08, y1: 0.12, text: '移动会议 · 协作流程' },
        { type: 'rect', color: '#0D7A67', width: 3, x1: 0.08, y1: 0.20, x2: 0.40, y2: 0.40 },
        { type: 'text', color: '#0D7A67', width: 2, x1: 0.12, y1: 0.31, text: '加入会议' },
        { type: 'arrow', color: '#0969DA', width: 3, x1: 0.41, y1: 0.30, x2: 0.56, y2: 0.30 },
        { type: 'rect', color: '#0969DA', width: 3, x1: 0.58, y1: 0.20, x2: 0.90, y2: 0.40 },
        { type: 'text', color: '#0969DA', width: 2, x1: 0.62, y1: 0.31, text: '共享屏幕' },
        { type: 'ellipse', color: '#D97706', width: 3, x1: 0.18, y1: 0.50, x2: 0.82, y2: 0.70 },
        { type: 'text', color: '#D97706', width: 2, x1: 0.34, y1: 0.61, text: '一起圈画讨论' }
      ];
    }
    if (page === 1) {
      return [
        { type: 'text', color: '#7C3AED', width: 3, x1: 0.10, y1: 0.14, text: '页面 #2 · 横屏会中布局草图' },
        { type: 'rect', color: '#1F2329', width: 3, x1: 0.10, y1: 0.22, x2: 0.68, y2: 0.72 },
        { type: 'rect', color: '#0969DA', width: 2.5, x1: 0.72, y1: 0.22, x2: 0.90, y2: 0.37 },
        { type: 'rect', color: '#0969DA', width: 2.5, x1: 0.72, y1: 0.40, x2: 0.90, y2: 0.55 },
        { type: 'rect', color: '#0969DA', width: 2.5, x1: 0.72, y1: 0.58, x2: 0.90, y2: 0.72 }
      ];
    }
    return [];
  }

  function getCanvasStore(key, kind, page) {
    if (!canvasStores[key]) {
      canvasStores[key] = {
        strokes: buildPresetStrokes(kind, page),
        redo: [],
        laser: null
      };
    }
    return canvasStores[key];
  }

  function resolveInkColor(rawColor, isChalk) {
    if (isChalk) {
      if (rawColor === '#1F2329') return '#F8FAFC';
      if (rawColor === '#0969DA') return '#72BDFF';
      if (rawColor === '#0D7A67') return '#55D1BD';
    }
    return rawColor;
  }

  function drawStroke(ctx, stItem, w, h, isChalk) {
    ctx.save();
    var col = resolveInkColor(stItem.color || '#0969DA', isChalk);
    ctx.strokeStyle = col;
    ctx.fillStyle = col;
    ctx.lineCap = 'round';
    ctx.lineJoin = 'round';
    ctx.lineWidth = stItem.width || 3;

    if (stItem.type === 'highlighter') {
      ctx.globalAlpha = 0.32;
      ctx.lineWidth = 14;
    }

    if (stItem.type === 'pen' || stItem.type === 'highlighter' || stItem.type === 'laser') {
      var pts = stItem.points || [];
      if (pts.length > 0) {
        if (stItem.type === 'laser') {
          ctx.strokeStyle = '#EF4444';
          ctx.shadowColor = '#EF4444';
          ctx.shadowBlur = 8;
        }
        ctx.beginPath();
        ctx.moveTo(pts[0].x * w, pts[0].y * h);
        for (var i = 1; i < pts.length; i++) {
          ctx.lineTo(pts[i].x * w, pts[i].y * h);
        }
        ctx.stroke();
        if (stItem.type === 'laser') {
          var last = pts[pts.length - 1];
          ctx.beginPath();
          ctx.fillStyle = '#EF4444';
          ctx.arc(last.x * w, last.y * h, 5, 0, Math.PI * 2);
          ctx.fill();
        }
      }
    } else if (stItem.type === 'line') {
      ctx.beginPath();
      ctx.moveTo(stItem.x1 * w, stItem.y1 * h);
      ctx.lineTo(stItem.x2 * w, stItem.y2 * h);
      ctx.stroke();
    } else if (stItem.type === 'rect') {
      var rx = Math.min(stItem.x1, stItem.x2) * w;
      var ry = Math.min(stItem.y1, stItem.y2) * h;
      var rw = Math.abs(stItem.x2 - stItem.x1) * w;
      var rh = Math.abs(stItem.y2 - stItem.y1) * h;
      ctx.strokeRect(rx, ry, rw, rh);
    } else if (stItem.type === 'ellipse') {
      var cx = ((stItem.x1 + stItem.x2) / 2) * w;
      var cy = ((stItem.y1 + stItem.y2) / 2) * h;
      var radX = Math.max(2, (Math.abs(stItem.x2 - stItem.x1) / 2) * w);
      var radY = Math.max(2, (Math.abs(stItem.y2 - stItem.y1) / 2) * h);
      ctx.beginPath();
      ctx.ellipse(cx, cy, radX, radY, 0, 0, Math.PI * 2);
      ctx.stroke();
    } else if (stItem.type === 'arrow') {
      var x1 = stItem.x1 * w;
      var y1 = stItem.y1 * h;
      var x2 = stItem.x2 * w;
      var y2 = stItem.y2 * h;
      var angle = Math.atan2(y2 - y1, x2 - x1);
      var head = 11;
      ctx.beginPath();
      ctx.moveTo(x1, y1);
      ctx.lineTo(x2, y2);
      ctx.lineTo(x2 - head * Math.cos(angle - Math.PI / 6), y2 - head * Math.sin(angle - Math.PI / 6));
      ctx.moveTo(x2, y2);
      ctx.lineTo(x2 - head * Math.cos(angle + Math.PI / 6), y2 - head * Math.sin(angle + Math.PI / 6));
      ctx.stroke();
    } else if (stItem.type === 'text') {
      ctx.font = 'bold 13px "Microsoft YaHei", sans-serif';
      ctx.fillText(stItem.text || '标注文本', stItem.x1 * w, stItem.y1 * h);
    }
    ctx.restore();
  }

  function redrawCanvas(canvas, draftStroke) {
    var kind = canvas.getAttribute('data-canvas-kind');
    var instId = canvas.getAttribute('data-instance');
    var page = parseInt(canvas.getAttribute('data-page') || '0', 10);
    var isChalk = canvas.getAttribute('data-chalk') === '1';
    var key = instId + '::' + kind + '::' + page;
    var store = getCanvasStore(key, kind, page);

    var dpr = root.devicePixelRatio || 1;
    var w = canvas.clientWidth || 340;
    var h = canvas.clientHeight || 400;
    if (canvas.width !== Math.round(w * dpr) || canvas.height !== Math.round(h * dpr)) {
      canvas.width = Math.round(w * dpr);
      canvas.height = Math.round(h * dpr);
    }

    var ctx = canvas.getContext('2d');
    ctx.setTransform(dpr, 0, 0, dpr, 0, 0);
    ctx.clearRect(0, 0, w, h);

    for (var i = 0; i < store.strokes.length; i++) {
      var stroke = store.strokes[i];
      if (stroke.anchor) {
        var target = canvas.parentElement.querySelector(stroke.anchor);
        if (!target) continue;
        var box = target.getBoundingClientRect();
        var bounds = canvas.getBoundingClientRect();
        stroke.x1 = (box.left - bounds.left) / bounds.width - 0.016;
        stroke.x2 = (box.right - bounds.left) / bounds.width + 0.016;
        stroke.y1 = (box.top - bounds.top) / bounds.height - 3 / h;
        stroke.y2 = (box.bottom - bounds.top) / bounds.height + 3 / h;
      }
      drawStroke(ctx, stroke, w, h, isChalk);
    }
    if (draftStroke) drawStroke(ctx, draftStroke, w, h, isChalk);
    if (store.laser) drawStroke(ctx, store.laser, w, h, isChalk);
  }

  function hitStroke(s, nx, ny) {
    var tol = 0.045;
    if (s.points && s.points.length) {
      for (var i = 0; i < s.points.length; i++) {
        if (Math.hypot(s.points[i].x - nx, s.points[i].y - ny) < tol) return true;
      }
      return false;
    }
    if (s.type === 'text') {
      return Math.abs(nx - s.x1) < 0.2 && Math.abs(ny - s.y1) < 0.06;
    }
    var minX = Math.min(s.x1, s.x2) - tol;
    var maxX = Math.max(s.x1, s.x2) + tol;
    var minY = Math.min(s.y1, s.y2) - tol;
    var maxY = Math.max(s.y1, s.y2) + tol;
    return nx >= minX && nx <= maxX && ny >= minY && ny <= maxY;
  }

  function bindCanvasEvents(canvas) {
    if (canvas.__bound) return;
    canvas.__bound = true;

    var activeDraft = null;
    var kind = canvas.getAttribute('data-canvas-kind');
    var instId = canvas.getAttribute('data-instance');
    var page = parseInt(canvas.getAttribute('data-page') || '0', 10);
    var key = instId + '::' + kind + '::' + page;
    var schemeId = schemeFromInstanceId(instId);
    var st = getInstState(instId, schemeId);

    if (canvas.classList.contains('is-passthrough')) return;

    function normPoint(e) {
      var rect = canvas.getBoundingClientRect();
      return {
        x: Math.max(0, Math.min(1, (e.clientX - rect.left) / (rect.width || 1))),
        y: Math.max(0, Math.min(1, (e.clientY - rect.top) / (rect.height || 1)))
      };
    }

    canvas.addEventListener('pointerdown', function (e) {
      if (kind === 'whiteboard' && st.wbLocked) {
        showToast(instId, '白板已锁定，仅主持人可绘制');
        renderStage();
        return;
      }
      var tool = kind === 'whiteboard' ? st.wbTool : st.annoTool;
      var color = kind === 'whiteboard' ? st.wbColor : st.annoColor;
      if (tool === 'pan') {
        showToast(instId, '提示：真机支持双指缩放和平移画布');
        renderStage();
        return;
      }
      var pt = normPoint(e);
      var store = getCanvasStore(key, kind, page);

      if (tool === 'eraser') {
        for (var i = store.strokes.length - 1; i >= 0; i--) {
          if (hitStroke(store.strokes[i], pt.x, pt.y)) {
            store.redo.push(store.strokes.splice(i, 1)[0]);
            redrawCanvas(canvas, null);
            break;
          }
        }
        return;
      }

      if (tool === 'text') {
        store.strokes.push({ type: 'text', color: color, width: 3, x1: pt.x, y1: pt.y, text: '新增批注要点' });
        store.redo = [];
        redrawCanvas(canvas, null);
        return;
      }

      canvas.setPointerCapture(e.pointerId);
      if (tool === 'pen' || tool === 'highlighter' || tool === 'laser') {
        activeDraft = { type: tool, color: color, width: st.wbWidth || 3, points: [pt] };
      } else {
        activeDraft = { type: tool, color: color, width: st.wbWidth || 3, x1: pt.x, y1: pt.y, x2: pt.x, y2: pt.y };
      }
      redrawCanvas(canvas, activeDraft);
    });

    canvas.addEventListener('pointermove', function (e) {
      if (!activeDraft) return;
      var pt = normPoint(e);
      if (activeDraft.points) {
        activeDraft.points.push(pt);
      } else {
        activeDraft.x2 = pt.x;
        activeDraft.y2 = pt.y;
      }
      redrawCanvas(canvas, activeDraft);
    });

    function finishStroke() {
      if (!activeDraft) return;
      var store = getCanvasStore(key, kind, page);
      if (activeDraft.type === 'laser') {
        store.laser = activeDraft;
        activeDraft = null;
        redrawCanvas(canvas, null);
        setTimeout(function () {
          store.laser = null;
          redrawCanvas(canvas, null);
        }, 700);
        return;
      }
      store.strokes.push(activeDraft);
      store.redo = [];
      activeDraft = null;
      redrawCanvas(canvas, null);
    }

    canvas.addEventListener('pointerup', finishStroke);
    canvas.addEventListener('pointercancel', finishStroke);
  }

  function initAllCanvases() {
    var canvases = document.querySelectorAll('canvas.proto-canvas');
    for (var i = 0; i < canvases.length; i++) {
      redrawCanvas(canvases[i], null);
      bindCanvasEvents(canvases[i]);
    }
  }

  function activeCanvasStore(instId) {
    var canvas = document.querySelector('canvas.proto-canvas[data-instance="' + instId + '"]');
    if (!canvas) return null;
    var kind = canvas.getAttribute('data-canvas-kind');
    var page = parseInt(canvas.getAttribute('data-page') || '0', 10);
    var key = instId + '::' + kind + '::' + page;
    return { canvas: canvas, store: getCanvasStore(key, kind, page) };
  }

  /* ========================================================================
     Event Delegation and Interaction Handling
     ======================================================================== */
  function renderMatrixModal() {
    var body = document.getElementById('matrix-body');
    var rows = '';
    for (var i = 0; i < Data.SCREENS.length; i++) {
      var screen = Data.SCREENS[i];
      rows +=
        '<tr>' +
          '<td>' + screen.label + '</td>' +
          '<td>' + screen.layouts.A + '</td>' +
          '<td>' + screen.layouts.B + '</td>' +
          '<td>' + screen.layouts.C + '</td>' +
        '</tr>';
    }
    body.innerHTML =
      '<table class="matrix-table">' +
        '<thead><tr><th>界面</th><th>A · 青岚原生</th><th>B · 极简商务</th><th>C · 沉浸暗夜</th></tr></thead>' +
        '<tbody>' + rows + '</tbody>' +
      '</table>';
  }

  function syncMicTimer() {
    var anyTesting = false;
    for (var k in instanceStates) {
      if (Object.prototype.hasOwnProperty.call(instanceStates, k) && instanceStates[k].micTesting) {
        anyTesting = true;
        break;
      }
    }
    if (anyTesting && !micTimer) {
      micTimer = setInterval(function () {
        for (var key in instanceStates) {
          if (Object.prototype.hasOwnProperty.call(instanceStates, key) && instanceStates[key].micTesting) {
            var lv = 22 + Math.floor(Math.random() * 68);
            instanceStates[key].micLevel = lv;
            var phone = document.querySelector('.phone-frame[data-phone-instance="' + key + '"]');
            if (phone) {
              var fill = phone.querySelector('.mic-meter-fill');
              if (fill) fill.style.width = lv + '%';
            }
          }
        }
      }, 240);
    } else if (!anyTesting && micTimer) {
      clearInterval(micTimer);
      micTimer = null;
    }
  }

  function handleWorkbenchAction(el) {
    var act = el.getAttribute('data-wb-action');
    if (act === 'set-mode') {
      if (workbench.mode === 'compare') focusedInstance = 'cmp-' + workbench.activeScheme;
      workbench.mode = el.getAttribute('data-mode');
    } else if (act === 'set-orientation') {
      workbench.orientation = el.getAttribute('data-orientation');
    } else if (act === 'set-zoom') {
      workbench.zoom = el.getAttribute('data-zoom');
    } else if (act === 'set-screen') {
      workbench.activeScreen = el.getAttribute('data-screen');
      if (workbench.mode === 'gallery') workbench.mode = 'interactive';
    } else if (act === 'set-scheme') {
      workbench.activeScheme = el.getAttribute('data-scheme');
      focusedInstance = null;
    } else if (act === 'focus-scheme') {
      workbench.activeScheme = el.getAttribute('data-scheme');
      focusedInstance = 'cmp-' + workbench.activeScheme;
      workbench.mode = 'interactive';
    } else if (act === 'open-single') {
      workbench.activeScreen = el.getAttribute('data-screen');
      focusedInstance = 'gal-' + workbench.activeScheme + '-' + workbench.activeScreen;
      workbench.mode = 'interactive';
    } else if (act === 'reset-instance') {
      var id = el.getAttribute('data-instance');
      delete instanceStates[id];
      for (var ck in canvasStores) {
        if (ck.indexOf(id + '::') === 0) delete canvasStores[ck];
      }
    } else if (act === 'open-matrix') {
      renderMatrixModal();
      document.getElementById('matrix-modal').hidden = false;
      return;
    } else if (act === 'close-matrix') {
      document.getElementById('matrix-modal').hidden = true;
      return;
    }
    savePrefs();
    renderAll();
  }

  function handlePhoneAction(el, targetEl) {
    var act = el.getAttribute('data-action');
    var instId = el.getAttribute('data-instance');
    var schemeId = schemeFromInstanceId(instId);
    var st = getInstState(instId, schemeId);
    var toastMsg = el.getAttribute('data-toast');
    var phone = el.closest('[data-phone-instance]');

    if (act === 'close-sheet-backdrop') {
      if (targetEl !== el) return;
      st.sheet = null;
    } else if (act === 'close-sheet') {
      st.sheet = null;
    } else if (act === 'open-sheet') {
      st.sheet = el.getAttribute('data-sheet');
    } else if (act === 'meeting-detail') {
      st.selectedMeetingId = el.dataset.meeting;
      st.sheet = 'meetingDetail';
    } else if (act === 'save-schedule') {
      var fields = Array.from(phone.querySelectorAll('.bottom-sheet [data-draft]'));
      var missing = fields.find(function (input) { return !input.value.trim(); });
      if (missing) {
        missing.setCustomValidity('请补全预约信息');
        missing.reportValidity();
        return;
      }
      st.meetings.push({
        id: 'local-' + st.meetings.length, title: fields[0].value.trim(),
        time: fields[1].value.trim() + ' · ' + fields[2].value.trim(),
        host: Data.USER.name, code: Data.USER.pmi, status: 'scheduled',
        statusText: '已预约', e2ee: st.e2eeDefault
      });
      fields.forEach(function (field) { delete st.formDrafts[field.dataset.draft]; });
      st.sheet = null;
      toastMsg = '预约已添加到本机演示日程';
    } else if (act === 'register-demo') {
      var account = phone.querySelector('[data-draft="registerAccount"]');
      var nickname = phone.querySelector('[data-draft="nickname"]');
      var password = phone.querySelector('[data-draft="registerPassword"]');
      var confirmation = phone.querySelector('[data-draft="confirmPassword"]');
      account.setCustomValidity(account.value.trim() ? '' : '请输入账号');
      nickname.setCustomValidity(nickname.value.trim() ? '' : '请输入昵称');
      password.setCustomValidity(password.value.length >= 8 ? '' : '密码至少需要 8 位');
      confirmation.setCustomValidity(password.value === confirmation.value ? '' : '两次输入的密码需要一致');
      if (![account, nickname, password, confirmation].every(function (input) { return input.reportValidity(); })) return;
      delete st.formDrafts.registerPassword;
      delete st.formDrafts.confirmPassword;
      workbench.activeScreen = 'home';
      if (workbench.mode === 'gallery') {
        workbench.activeScheme = schemeId;
        focusedInstance = instId;
        workbench.mode = 'interactive';
      }
      savePrefs();
      toastMsg = '已进入演示账号';
    } else if (act === 'toast-only') {
      // Toast only
    } else if (act === 'nav-screen') {
      var targetScreen = el.getAttribute('data-target');
      if (targetScreen === 'meeting') {
        var codeInput = phone.querySelector('[data-draft="joinRoom"], [data-draft="guestRoom"]');
        if (codeInput) {
          var digits = codeInput.value.replace(/\s/g, '');
          if (!/^\d{9}$/.test(digits)) {
            codeInput.setCustomValidity('请输入 9 位数字会议号');
            codeInput.reportValidity();
            return;
          }
          var nicknameInput = phone.querySelector('[data-draft="guestName"]');
          if (nicknameInput && !nicknameInput.value.trim()) {
            nicknameInput.setCustomValidity('请输入参会昵称');
            nicknameInput.reportValidity();
            return;
          }
          st.guestName = nicknameInput ? nicknameInput.value.trim() : '';
          st.roomNumber = digits.match(/.{3}/g).join(' ');
          st.camOn = st.autoCamOnJoin;
          st.micMuted = !st.autoMicOnJoin;
        } else if (el.dataset.meeting) {
          var selectedMeeting = st.meetings.find(function (meeting) { return meeting.id === el.dataset.meeting; });
          if (selectedMeeting) st.roomNumber = selectedMeeting.code;
        }
        st.inMeeting = true;
      }
      if (el.hasAttribute('data-leave-meeting')) {
        st.inMeeting = false;
        st.guestName = '';
      }
      st.sheet = null;
      workbench.activeScreen = targetScreen;
      if (workbench.mode === 'gallery') {
        workbench.activeScheme = schemeId;
        focusedInstance = instId;
        workbench.mode = 'interactive';
      }
      savePrefs();
    } else if (act === 'set-login-tab') {
      st.loginTab = el.getAttribute('data-tab');
    } else if (act === 'toggle-field') {
      var field = el.getAttribute('data-field');
      st[field] = !st[field];
    } else if (act === 'cycle-meeting-layout') {
      var seq = ['grid', 'speaker', 'immersive'];
      st.meetingLayout = seq[(seq.indexOf(st.meetingLayout) + 1) % seq.length];
    } else if (act === 'set-contact-tab') {
      st.contactTab = el.getAttribute('data-tab');
    } else if (act === 'toggle-group') {
      var grp = el.getAttribute('data-group');
      st.expandedGroups[grp] = !st.expandedGroups[grp];
    } else if (act === 'accept-request') {
      st.acceptedRequests[el.getAttribute('data-req')] = true;
      toastMsg = '已同意联系人请求';
    } else if (act === 'open-contact') {
      st.selectedContactId = el.getAttribute('data-contact');
      st.sheet = 'contactDetail';
    } else if (act === 'toggle-star') {
      var cid = el.getAttribute('data-contact');
      st.starredIds[cid] = !st.starredIds[cid];
    } else if (act === 'set-share-mode') {
      st.shareMode = el.getAttribute('data-mode');
    } else if (act === 'turn-slide') {
      st.slidePage = 1 - st.slidePage;
    } else if (act === 'cycle-share-zoom') {
      var zSeq = ['100%', '125%', '150%'];
      st.shareZoom = zSeq[(zSeq.indexOf(st.shareZoom) + 1) % zSeq.length];
    } else if (act === 'set-host-source') {
      st.hostSource = el.getAttribute('data-source');
    } else if (act === 'toggle-hd-mode') {
      st.shareHdMode = st.shareHdMode === 'smooth' ? 'clarity' : 'smooth';
    } else if (act === 'set-wb-tool') {
      st.wbTool = el.getAttribute('data-tool');
    } else if (act === 'set-wb-color') {
      st.wbColor = el.getAttribute('data-color');
    } else if (act === 'wb-page-delta') {
      var delta = parseInt(el.getAttribute('data-delta'), 10);
      st.wbPage = (st.wbPage + delta + 3) % 3;
    } else if (act === 'set-anno-pass') {
      st.annoPassthrough = el.getAttribute('data-pass') === '1';
    } else if (act === 'set-anno-tool') {
      st.annoTool = el.getAttribute('data-tool');
    } else if (act === 'set-anno-color') {
      st.annoColor = el.getAttribute('data-color');
    } else if (act === 'canvas-undo') {
      var uInfo = activeCanvasStore(instId);
      if (uInfo && uInfo.store.strokes.length) {
        uInfo.store.redo.push(uInfo.store.strokes.pop());
        redrawCanvas(uInfo.canvas, null);
      }
      return;
    } else if (act === 'canvas-redo') {
      var rInfo = activeCanvasStore(instId);
      if (rInfo && rInfo.store.redo.length) {
        rInfo.store.strokes.push(rInfo.store.redo.pop());
        redrawCanvas(rInfo.canvas, null);
      }
      return;
    } else if (act === 'canvas-clear') {
      var cInfo = activeCanvasStore(instId);
      if (cInfo) {
        cInfo.store.strokes = [];
        cInfo.store.redo = [];
        redrawCanvas(cInfo.canvas, null);
      }
      toastMsg = '已清空当前画布';
    } else if (act === 'set-settings-tab') {
      phone.querySelector('.app-body').scrollTop = 0;
      st.settingsTab = el.getAttribute('data-tab');
    } else if (act === 'set-settings-theme') {
      var chosen = el.getAttribute('data-theme');
      var themeNames = { 'scheme-a': '青岚 Teal', 'scheme-b': '商务亮色', 'scheme-c': '沉浸暗夜' };
      st.settingsThemeChoice = chosen;
      toastMsg = '已切换为「' + (themeNames[chosen] || chosen) + '」外观';
    } else if (act === 'cycle-codec') {
      var codecs = ['MediaCodec H.264 硬件优先', 'HEVC (H.265) 节能优先', 'AV1 / 软件自愈回退'];
      st.codecPref = codecs[(codecs.indexOf(st.codecPref) + 1) % codecs.length];
    } else if (act === 'cycle-audio-route') {
      var routes = ['扬声器', '蓝牙耳机优先', '听筒'];
      st.audioRoute = routes[(routes.indexOf(st.audioRoute) + 1) % routes.length];
    } else if (act === 'toggle-mic-test') {
      st.micTesting = !st.micTesting;
      syncMicTimer();
    } else if (act === 'send-chat') {
      var txt = (st.chatInput || '').trim();
      if (txt) {
        st.chats.push({ id: 'c-' + Date.now(), sender: st.guestName || Data.USER.name, time: '16:08', text: txt, self: true });
        st.chatInput = '';
      }
    }

    if (toastMsg) showToast(instId, toastMsg);
    renderAll();
  }

  function renderAll() {
    renderTopBarState();
    renderSecondaryNav();
    renderStage();
  }

  function init() {
    loadSavedPrefs();
    renderAll();

    document.addEventListener('click', function (e) {
      var wbBtn = e.target.closest('[data-wb-action]');
      if (wbBtn) {
        handleWorkbenchAction(wbBtn);
        return;
      }
      var actBtn = e.target.closest('[data-action]');
      if (actBtn) {
        handlePhoneAction(actBtn, e.target);
      }
    });

    document.addEventListener('input', function (e) {
      if (e.target.hasAttribute('data-draft')) {
        var owner = e.target.closest('[data-phone-instance]').dataset.phoneInstance;
        instanceStates[owner].formDrafts[e.target.dataset.draft] = e.target.value;
        e.target.setCustomValidity('');
        return;
      }
      var inputKind = e.target.getAttribute('data-input');
      if (!inputKind) return;
      var instId = e.target.getAttribute('data-instance');
      var st = getInstState(instId, schemeFromInstanceId(instId));
      if (inputKind === 'chat-draft') {
        st.chatInput = e.target.value;
      } else if (inputKind === 'contact-query') {
        var pos = e.target.selectionStart;
        st.contactQuery = e.target.value;
        renderStage();
        var nextInput = document.querySelector('input[data-input="contact-query"][data-instance="' + instId + '"]');
        if (nextInput) {
          nextInput.focus();
          try { nextInput.setSelectionRange(pos, pos); } catch (err) {}
        }
      }
    });

    document.addEventListener('keydown', function (e) {
      if (e.target && (e.target.tagName === 'INPUT' || e.target.tagName === 'TEXTAREA')) {
        if (e.key === 'Enter' && e.target.getAttribute('data-input') === 'chat-draft') {
          var instId = e.target.getAttribute('data-instance');
          var st = getInstState(instId, schemeFromInstanceId(instId));
          var txt = (st.chatInput || '').trim();
          if (txt) {
            st.chats.push({ id: 'c-' + Date.now(), sender: st.guestName || Data.USER.name, time: '16:08', text: txt, self: true });
            st.chatInput = '';
            renderStage();
          }
        }
        return;
      }
      if (e.key >= '1' && e.key <= '8') {
        var scr = Data.SCREENS[parseInt(e.key, 10) - 1];
        if (scr) {
          workbench.activeScreen = scr.id;
          if (workbench.mode === 'gallery') workbench.mode = 'interactive';
          savePrefs();
          renderAll();
        }
      } else if (e.key === 'l' || e.key === 'L') {
        workbench.orientation = workbench.orientation === 'portrait' ? 'landscape' : 'portrait';
        savePrefs();
        renderAll();
      } else if (e.key === 'Escape') {
        document.getElementById('matrix-modal').hidden = true;
        var changed = false;
        for (var k in instanceStates) {
          if (Object.prototype.hasOwnProperty.call(instanceStates, k) && instanceStates[k].sheet) {
            instanceStates[k].sheet = null;
            changed = true;
          }
        }
        if (changed) renderStage();
      }
    });

    root.addEventListener('resize', function () {
      if (workbench.zoom === 'auto') renderStage();
    });

    document.addEventListener('wheel', function (e) {
      var hScroll = e.target && e.target.closest('.screen-tabs, .pills-scroll, .dock-row, .star-strip, .wb-tools-scroll, .settings-chips');
      if (hScroll && hScroll.scrollWidth > hScroll.clientWidth && Math.abs(e.deltaY) > Math.abs(e.deltaX)) {
        hScroll.scrollLeft += e.deltaY;
        e.preventDefault();
      }
    }, { passive: false });
  }

  NS.App = {
    init: init,
    renderAll: renderAll
  };

  if (document.readyState === 'loading') {
    document.addEventListener('DOMContentLoaded', init);
  } else {
    init();
  }
})(window);
