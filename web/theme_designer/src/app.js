// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Theme Designer — Studio UI Controller
(function () {
  'use strict';

  const ZipBake = window.CohavoraZipBake;
  const Engine = window.CohavoraWebGLEngine;
  const I18n = window.CohavoraThemeDesignerI18n;
  if (!ZipBake || !Engine || !I18n) {
    console.error('CohavoraZipBake, CohavoraWebGLEngine, or CohavoraThemeDesignerI18n failed to load.');
    return;
  }

  const client = window.CohavoraClientTheme;
  const t = (key, vars) => I18n.t(key, vars);
  let requestRender = () => {};

  const GLASS_KEYS = [
    ['headerOpacity', 'glass.header'],
    ['sidebarOpacity', 'glass.sidebar'],
    ['cardOpacity', 'glass.card'],
    ['bubbleOpacity', 'glass.bubble'],
    ['inputOpacity', 'glass.input'],
    ['popupOpacity', 'glass.popup'],
  ];

  const LAYER_TEMPLATES = {
    fireflies: {
      titleKey: 'template.fireflies',
      type: 'particles',
      blend: 'additive',
      opacity: 0.92,
      speed: 0.55,
      colorStart: '#65FFBF',
      colorEnd: '#FFE27B',
      count: 220,
      size: 3.6,
      glow: 0.94,
      spread: 0.45,
      density: 1.15,
      motion: 'float',
      shape: 'dot',
      reaction: 'repel',
      radius: 170,
      strength: 1.0,
      reboundMs: 900,
    },
    meteor: {
      titleKey: 'template.meteor',
      type: 'particles',
      blend: 'screen',
      opacity: 0.95,
      speed: 0.95,
      colorStart: '#93EEFF',
      colorEnd: '#BAAAFF',
      count: 68,
      size: 2.8,
      glow: 0.88,
      spread: 0.55,
      density: 1.0,
      motion: 'meteor',
      shape: 'streak',
      reaction: 'attract',
      radius: 200,
      strength: 0.9,
      reboundMs: 650,
    },
    snow: {
      titleKey: 'template.snow',
      type: 'particles',
      blend: 'screen',
      opacity: 0.88,
      speed: 0.55,
      colorStart: '#B6E7FF',
      colorEnd: '#FFFFFF',
      count: 210,
      size: 5.2,
      glow: 0.38,
      spread: 0.4,
      density: 1.2,
      motion: 'snow',
      shape: 'snowflake',
      reaction: 'repel',
      radius: 150,
      strength: 0.85,
      reboundMs: 1100,
    },
    galaxy: {
      titleKey: 'template.galaxy',
      type: 'particles',
      blend: 'additive',
      opacity: 0.95,
      speed: 0.65,
      colorStart: '#80E1FF',
      colorEnd: '#E1A0FF',
      count: 600,
      size: 2.7,
      glow: 0.78,
      spread: 0.45,
      density: 1.4,
      motion: 'galaxy',
      shape: 'star',
      reaction: 'follow',
      radius: 200,
      strength: 1.0,
      reboundMs: 800,
    },
  };

  const SCENE_PRESETS = {
    auroraNight: {
      id: 'aurora-night',
      titleKey: 'scenePreset.auroraNight',
      tone: 'dark',
      background: '#041120',
      layers: () => [
        ZipBake.createDefaultLayer('gradient', {
          title: t('layerType.gradient'),
          colorStart: '#041120',
          colorEnd: '#0D2847',
          angle: 135,
          opacity: 0.95,
          count: 0,
        }),
        ZipBake.createDefaultLayer('aurora', {
          title: t('layerType.aurora'),
          blend: 'screen',
          colorStart: '#33F5C7',
          colorEnd: '#C88AFF',
          opacity: 0.94,
          speed: 1.0,
          count: 260,
          reaction: 'repel',
        }),
        ZipBake.createDefaultLayer('tide', {
          title: t('layerType.tide'),
          blend: 'additive',
          colorStart: '#73CFFF',
          colorEnd: '#A5ABFF',
          opacity: 0.65,
          speed: 0.95,
          count: 260,
          reaction: 'repel',
        }),
      ],
    },
    fireflyNight: {
      id: 'firefly-night',
      titleKey: 'scenePreset.fireflyNight',
      tone: 'dark',
      background: '#051022',
      layers: () => [
        ZipBake.createDefaultLayer('gradient', {
          title: t('layerType.gradient'),
          colorStart: '#03142B',
          colorEnd: '#291C51',
          angle: 135,
          opacity: 0.95,
          count: 0,
        }),
        ZipBake.createDefaultLayer('particles', Object.assign({}, LAYER_TEMPLATES.fireflies, {
          title: t('template.fireflies'),
        })),
        ZipBake.createDefaultLayer('particles', Object.assign({}, LAYER_TEMPLATES.meteor, {
          title: t('template.meteor'),
        })),
      ],
    },
    goldenTide: {
      id: 'golden-tide',
      titleKey: 'scenePreset.goldenTide',
      tone: 'dark',
      background: '#06252E',
      layers: () => [
        ZipBake.createDefaultLayer('gradient', {
          title: t('layerType.gradient'),
          colorStart: '#041D25',
          colorEnd: '#0E3C46',
          angle: 135,
          opacity: 0.95,
          count: 0,
        }),
        ZipBake.createDefaultLayer('contours', {
          title: t('layerType.contours'),
          blend: 'screen',
          colorStart: '#28D2BD',
          colorEnd: '#F7CA84',
          opacity: 0.85,
          speed: 0.9,
          count: 0,
        }),
        ZipBake.createDefaultLayer('orbit', {
          title: t('layerType.orbit'),
          blend: 'screen',
          colorStart: '#769FFF',
          colorEnd: '#F3B670',
          opacity: 0.72,
          speed: 0.95,
          count: 240,
          reaction: 'repel',
        }),
      ],
    },
    dreamGlow: {
      id: 'dream-glow',
      titleKey: 'scenePreset.dreamGlow',
      tone: 'dark',
      background: '#1B122B',
      layers: () => [
        ZipBake.createDefaultLayer('gradient', {
          title: t('layerType.gradient'),
          colorStart: '#190F29',
          colorEnd: '#341F4F',
          angle: 135,
          opacity: 0.95,
          count: 0,
        }),
        ZipBake.createDefaultLayer('bokeh', {
          title: t('layerType.bokeh'),
          blend: 'screen',
          colorStart: '#FF947C',
          colorEnd: '#9881FF',
          opacity: 0.82,
          speed: 0.85,
          count: 45,
        }),
        ZipBake.createDefaultLayer('nebula', {
          title: t('layerType.nebula'),
          blend: 'screen',
          colorStart: '#56D4F5',
          colorEnd: '#C88AFF',
          opacity: 0.7,
          speed: 0.9,
          count: 260,
          reaction: 'repel',
        }),
      ],
    },
    lightAurora: {
      id: 'light-aurora',
      titleKey: 'scenePreset.lightAurora',
      tone: 'light',
      background: '#F1F7FF',
      layers: () => [
        ZipBake.createDefaultLayer('gradient', {
          title: t('layerType.gradient'),
          colorStart: '#F3F8FF',
          colorEnd: '#E1EFFF',
          angle: 135,
          opacity: 0.95,
          count: 0,
        }),
        ZipBake.createDefaultLayer('aurora', {
          title: t('layerType.aurora'),
          blend: 'normal',
          colorStart: '#197DDD',
          colorEnd: '#8769DB',
          opacity: 0.88,
          speed: 0.9,
          count: 220,
          reaction: 'repel',
        }),
        ZipBake.createDefaultLayer('nebula', {
          title: t('layerType.nebula'),
          blend: 'normal',
          colorStart: '#197DDD',
          colorEnd: '#40BDF2',
          opacity: 0.55,
          speed: 0.85,
          count: 240,
          reaction: 'repel',
        }),
      ],
    },
  };

  function createDefaultThemeState() {
    return {
      version: 1,
      id: 'aurora-custom',
      name: 'Aurora Custom',
      author: 'Cohavora Studio',
      tonePolicy: 'auto',
      background: '#051326',
      glass: {},
      luminance: { meanLuma: -1, variance: 0, recommendedMinScrim: 0 },
      layers: [
        ZipBake.createDefaultLayer('gradient', {
          title: t('defaultTheme.gradTitle'),
          colorStart: '#041120',
          colorEnd: '#0B2548',
          angle: 135,
          opacity: 0.95,
          count: 0,
        }),
        ZipBake.createDefaultLayer('aurora', {
          title: t('defaultTheme.auroraTitle'),
          blend: 'screen',
          colorStart: '#33F5C7',
          colorEnd: '#C88AFF',
          opacity: 0.95,
          speed: 1.0,
          count: 280,
          reaction: 'repel',
        }),
        ZipBake.createDefaultLayer('particles', {
          title: t('defaultTheme.particlesTitle'),
          blend: 'additive',
          colorStart: '#65FFBF',
          colorEnd: '#FFE27B',
          opacity: 0.82,
          speed: 0.55,
          count: 180,
          size: 3.4,
          glow: 0.92,
          motion: 'float',
          shape: 'dot',
          reaction: 'follow',
          radius: 170,
          strength: 0.9,
        }),
      ],
    };
  }

  const state = {
    theme: createDefaultThemeState(),
    selectedLayerIdx: 0,
    tone: 'dark',
    overlay: 'home',
    mobile: false,
    leftCollapsed: false,
    rightCollapsed: false,
    activePreset: '',
    showBezierManual: false,
    wallpaperImage: null,
    wallpaperName: '',
    themeGeneration: 0,
    wallpaperLoadingCount: 0,
    bakeBlurPx: 0,
    bakeBrightnessPct: 100,
    renderer: null,
    engineState: 'standalone',
    rafId: 0,
    draggingPt: -1,
    mock: {
      copilotOpen: false,
      copilotDraft: '',
      loginTab: 0,
      loginShowPw: false,
      loginServerOpen: false,
      contactsTab: 0,
      meetingMulti: false,
      meetingEffects: true,
      meetingSide: '',
      micOn: false,
      camOn: false,
      e2eeOn: false,
    },
  };

  // --- DOM Lookups ---
  const el = {
    workspace: document.querySelector('.workspace'),
    btnToggleLeft: document.getElementById('btn-toggle-left'),
    btnToggleRight: document.getElementById('btn-toggle-right'),
    engineBadge: document.getElementById('engine-badge'),
    langSelect: document.getElementById('lang-select'),
    modeSelect: document.getElementById('mode-select'),
    overlaySelect: document.getElementById('overlay-select'),
    stageFrame: document.getElementById('stage-frame'),
    canvas: document.getElementById('fx-canvas'),
    bezierOverlay: document.getElementById('bezier-overlay'),
    bezierCurve: document.getElementById('bezier-curve'),
    bezierTan1: document.getElementById('bezier-tan-1'),
    bezierTan2: document.getElementById('bezier-tan-2'),
    mockupContainer: document.getElementById('mockup-container'),
    hudIntensity: document.getElementById('hud-intensity'),
    hudReach: document.getElementById('hud-reach'),
    hudShowBezier: document.getElementById('hud-show-bezier'),
    metaName: document.getElementById('meta-name'),
    metaId: document.getElementById('meta-id'),
    metaAuthor: document.getElementById('meta-author'),
    metaTonePolicy: document.getElementById('meta-tone-policy'),
    metaBgColor: document.getElementById('meta-bg-color'),
    metaBgHex: document.getElementById('meta-bg-hex'),
    glassGrid: document.getElementById('glass-overrides-grid'),
    dropzone: document.getElementById('wallpaper-dropzone'),
    dropLabel: document.getElementById('wallpaper-drop-label'),
    wallpaperInput: document.getElementById('wallpaper-file-input'),
    btnClearWallpaper: document.getElementById('btn-clear-wallpaper'),
    bakeBlur: document.getElementById('bake-blur'),
    valBakeBlur: document.getElementById('val-bake-blur'),
    bakeBright: document.getElementById('bake-bright'),
    valBakeBright: document.getElementById('val-bake-bright'),
    lumMean: document.getElementById('lum-mean'),
    lumVar: document.getElementById('lum-var'),
    lumScrim: document.getElementById('lum-scrim'),
    layerCountPill: document.getElementById('layer-count-pill'),
    addLayerType: document.getElementById('add-layer-type'),
    btnAddLayer: document.getElementById('btn-add-layer'),
    undoLayer: document.getElementById('undo-layer'),
    redoLayer: document.getElementById('redo-layer'),
    layerList: document.getElementById('layer-list'),
    btnImportLayer: document.getElementById('btn-import-layer'),
    btnExportLayer: document.getElementById('btn-export-layer'),
    layerFileInput: document.getElementById('layer-file-input'),
    budgetFps: document.getElementById('budget-fps'),
    budgetLayersVal: document.getElementById('budget-layers-val'),
    budgetLayersBar: document.getElementById('budget-layers-bar'),
    budgetDeskVal: document.getElementById('budget-desk-val'),
    budgetDeskBar: document.getElementById('budget-desk-bar'),
    budgetMobVal: document.getElementById('budget-mob-val'),
    budgetMobBar: document.getElementById('budget-mob-bar'),
    budgetPxVal: document.getElementById('budget-px-val'),
    budgetPxBar: document.getElementById('budget-px-bar'),
    inspectorTitle: document.getElementById('inspector-title'),
    inspectorEmpty: document.getElementById('inspector-empty'),
    inspectorBody: document.getElementById('inspector-body'),
    inspectorFieldset: document.getElementById('inspector-fieldset'),
    inspectorLockedBanner: document.getElementById('inspector-locked-banner'),
    btnToggleLockInspector: document.getElementById('btn-toggle-lock-inspector'),
    inpTitle: document.getElementById('inp-title'),
    inpType: document.getElementById('inp-type'),
    inpBlend: document.getElementById('inp-blend'),
    inpVisible: document.getElementById('inp-visible'),
    inpCStart: document.getElementById('inp-cstart'),
    inpCStartHex: document.getElementById('inp-cstart-hex'),
    inpCEnd: document.getElementById('inp-cend'),
    inpCEndHex: document.getElementById('inp-cend-hex'),
    inpOpacity: document.getElementById('inp-opacity'),
    valOpacity: document.getElementById('val-opacity'),
    inpSpeed: document.getElementById('inp-speed'),
    valSpeed: document.getElementById('val-speed'),
    inpAngle: document.getElementById('inp-angle'),
    valAngle: document.getElementById('val-angle'),
    inpScale: document.getElementById('inp-scale'),
    valScale: document.getElementById('val-scale'),
    inpOx: document.getElementById('inp-ox'),
    valOx: document.getElementById('val-ox'),
    inpOy: document.getElementById('inp-oy'),
    valOy: document.getElementById('val-oy'),
    inpBlur: document.getElementById('inp-blur'),
    valBlur: document.getElementById('val-blur'),
    inspectorParticlesGroup: document.getElementById('inspector-particles-group'),
    inspectorBezierGroup: document.getElementById('inspector-bezier-group'),
    inpShape: document.getElementById('inp-shape'),
    inpMotion: document.getElementById('inp-motion'),
    inpCount: document.getElementById('inp-count'),
    valCount: document.getElementById('val-count'),
    inpSize: document.getElementById('inp-size'),
    valSize: document.getElementById('val-size'),
    inpGlow: document.getElementById('inp-glow'),
    valGlow: document.getElementById('val-glow'),
    inpSpread: document.getElementById('inp-spread'),
    valSpread: document.getElementById('val-spread'),
    inpDensity: document.getElementById('inp-density'),
    valDensity: document.getElementById('val-density'),
    inpReaction: document.getElementById('inp-reaction'),
    inpRebound: document.getElementById('inp-rebound'),
    inpRadius: document.getElementById('inp-radius'),
    valRadius: document.getElementById('val-radius'),
    inpStrength: document.getElementById('inp-strength'),
    valStrength: document.getElementById('val-strength'),
    bezierInputs: document.getElementById('bezier-inputs'),
    btnResetBezier: document.getElementById('btn-reset-bezier'),
    assetPathRow: document.getElementById('asset-path-row'),
    inpAssetPath: document.getElementById('inp-asset-path'),
    modalBackdrop: document.getElementById('modal-backdrop'),
    modalTitle: document.getElementById('modal-title'),
    modalBody: document.getElementById('modal-body'),
    modalFooter: document.getElementById('modal-footer'),
    modalClose: document.getElementById('modal-close'),
    toast: document.getElementById('toast'),
  };

  let toastTimer = 0;
  function showToast(msg, durationMs = 2600) {
    el.toast.textContent = msg;
    el.toast.hidden = false;
    clearTimeout(toastTimer);
    toastTimer = setTimeout(() => {
      el.toast.hidden = true;
    }, durationMs);
  }

  function currentLayer() {
    if (state.selectedLayerIdx < 0 || state.selectedLayerIdx >= state.theme.layers.length) return null;
    return state.theme.layers[state.selectedLayerIdx];
  }

  function ensureCustomModeForLayerEdits() {
    if (Number(el.modeSelect.value) !== 8) {
      el.modeSelect.value = '8';
      state.renderer.mode = 8;
      updateCanvasLabel();
      if(state.overlay==='settings')renderMockupOverlay();
      else applyMockupGlassVars();
      renderBezierOverlay();
    }
  }

  function updateEngineBadge() {
    if (state.engineState === 'unavailable') {
      el.engineBadge.textContent = t('badge.webglUnavailable');
      el.engineBadge.classList.remove('wasm-ok');
      return;
    }
    const glVersion = (state.renderer && state.renderer.glVersion && state.renderer.glVersion !== 'none')
      ? state.renderer.glVersion
      : 'WebGL';
    if (state.engineState === 'wasm') {
      el.engineBadge.textContent = t('badge.wasmReady', { glVersion });
      el.engineBadge.classList.add('wasm-ok');
    } else {
      el.engineBadge.textContent = t('badge.standalone', { glVersion });
      el.engineBadge.classList.remove('wasm-ok');
    }
  }

  function updateWallpaperDropLabel() {
    if (state.wallpaperImage && state.wallpaperName) {
      el.dropLabel.textContent = `${state.wallpaperName} (${state.wallpaperImage.naturalWidth}×${state.wallpaperImage.naturalHeight})`;
      el.btnClearWallpaper.hidden = false;
      return;
    }
    el.dropLabel.textContent = '';
    const before = document.createElement('span');
    before.dataset.i18n = 'wallpaper.dropBefore';
    before.textContent = t('wallpaper.dropBefore');
    const browse = document.createElement('u');
    browse.dataset.i18n = 'wallpaper.dropBrowse';
    browse.textContent = t('wallpaper.dropBrowse');
    const after = document.createElement('span');
    after.dataset.i18n = 'wallpaper.dropAfter';
    after.textContent = t('wallpaper.dropAfter');
    el.dropLabel.append(before, browse, after);
    el.btnClearWallpaper.hidden = true;
  }

  function syncThemeToRenderer() {
    if (!state.renderer) return;
    // Mode 2 (Moonlight) is retired/reserved; coerce safely to Nebula (1).
    let modeVal = Number(el.modeSelect.value);
    if (modeVal === 2 || Number.isNaN(modeVal)) {
      modeVal = 1;
      el.modeSelect.value = '1';
    }
    state.renderer.themeSpec = state.theme;
    state.renderer.tone = effectiveTone();
    state.renderer.mobile = state.mobile;
    state.renderer.mode = modeVal;
    state.renderer.globalIntensity = Number(el.hudIntensity.value);
    state.renderer.trailReachScale = Number(el.hudReach.value);
    requestRender();
  }

  function totalAllocatedParticles() {
    return state.theme.layers.reduce((sum, l) => sum + (l.visible !== false ? (l.count || 0) : 0), 0);
  }

  function remainingParticleBudgetForIndex(idx) {
    let used = 0;
    for (let i = 0; i < state.theme.layers.length; ++i) {
      if (i === idx) continue;
      used += state.theme.layers[i].count || 0;
    }
    return Math.max(0, ZipBake.LIMITS.maxParticlesDesktop - used);
  }

  // --- Glass Overrides UI ---
  function buildGlassControls() {
    el.glassGrid.innerHTML = '';
    GLASS_KEYS.forEach(([key, labelKey]) => {
      const row = document.createElement('div');
      row.className = 'glass-row';
      const val = state.theme.glass && state.theme.glass[key] !== undefined ? state.theme.glass[key] : -1;
      const enabled = val >= 0;

      const lbl = document.createElement('span');
      lbl.textContent = t(labelKey);
      const chk = document.createElement('input');
      chk.type = 'checkbox';
      chk.checked = enabled;
      chk.title = t('glass.overrideTitle', { key: t(labelKey) });
      const rng = document.createElement('input');
      rng.type = 'range';
      rng.min = '0';
      rng.max = '1';
      rng.step = '0.02';
      rng.value = enabled ? String(val) : '0.72';
      rng.disabled = !enabled;
      const out = document.createElement('span');
      out.className = 'mono';
      out.textContent = enabled ? val.toFixed(2) : t('glass.auto');

      chk.addEventListener('change', () => {
        checkpoint(chk, 'glass');
        if (!state.theme.glass) state.theme.glass = {};
        if (chk.checked) {
          state.theme.glass[key] = Number(rng.value);
          rng.disabled = false;
          out.textContent = Number(rng.value).toFixed(2);
        } else {
          delete state.theme.glass[key];
          rng.disabled = true;
          out.textContent = t('glass.auto');
        }
        ensureCustomModeForLayerEdits();
        applyMockupGlassVars();
      });

      rng.addEventListener('input', () => {
        checkpoint(rng, 'glass');
        if (!state.theme.glass) state.theme.glass = {};
        const v = Number(rng.value);
        state.theme.glass[key] = v;
        out.textContent = v.toFixed(2);
        ensureCustomModeForLayerEdits();
        applyMockupGlassVars();
      });

      row.append(lbl, chk, rng, out);
      el.glassGrid.appendChild(row);
    });
  }

  function hexToRgbArray(hex, fallback = [5, 19, 38]) {
    if (typeof hex !== 'string') return fallback.slice();
    let s = hex.trim().replace('#', '');
    if (s.length === 8) s = s.slice(2);
    if (s.length !== 6 || !/^[0-9a-fA-F]{6}$/.test(s)) return fallback.slice();
    return [
      parseInt(s.slice(0, 2), 16),
      parseInt(s.slice(2, 4), 16),
      parseInt(s.slice(4, 6), 16),
    ];
  }

  function relativeLuminanceFromRgb(rgb) {
    const ch = (v) => {
      const c = v / 255;
      return c <= 0.03928 ? c / 12.92 : Math.pow((c + 0.055) / 1.055, 2.4);
    };
    return 0.2126 * ch(rgb[0]) + 0.7152 * ch(rgb[1]) + 0.0722 * ch(rgb[2]);
  }

  function setActiveTone(tone, skipRender) {
    state.tone = tone;
    document.documentElement.dataset.tone = tone;
    applyClientTokens();
    document.querySelectorAll('[data-tone-btn]').forEach((b) => {
      b.classList.toggle('active', b.dataset.toneBtn === tone);
    });
    if (!skipRender) renderAll();
  }

  function setActiveOverlay(overlay) {
    changed();
    if(overlay==='meeting')state.mock.inMeeting=true;
    state.overlay = overlay;
    if (el.overlaySelect) el.overlaySelect.value = overlay;
    renderMockupOverlay();
    renderBezierOverlay();
  }

  function updatePresetChipStates() {
    document.querySelectorAll('[data-preset]').forEach((btn) => {
      const on = btn.dataset.preset === state.activePreset;
      btn.classList.toggle('active', on);
      btn.setAttribute('aria-pressed', on ? 'true' : 'false');
    });
  }

  function updateExportButtonState() {
    const busy = state.wallpaperLoadingCount > 0;
    const btnZip = document.getElementById('btn-export-zip');
    const btnShare = document.getElementById('btn-share-code');
    if (btnZip) btnZip.disabled = busy;
    if (btnShare) btnShare.disabled = busy;
  }

  function applyScenePreset(presetKey) {
    const preset = SCENE_PRESETS[presetKey];
    if (!preset) return;
    state.themeGeneration += 1;
    checkpoint(null, 'preset', t(preset.titleKey));
    changed();
    state.activePreset = presetKey;
    wallpaperBlob = null;
    state.wallpaperImage = null;
    state.wallpaperName = '';
    if (state.renderer) state.renderer.clearWallpaper();
    state.theme.luminance = { meanLuma: -1, variance: 0, recommendedMinScrim: 0 };
    state.theme.id = preset.id;
    state.theme.name = t(preset.titleKey);
    state.theme.background = preset.background;
    state.theme.layers = preset.layers();
    motionEditor.restore();
    solo = false;
    state.selectedLayerIdx = state.theme.layers.length > 1 ? 1 : 0;
    el.modeSelect.value = '8';
    setActiveTone(preset.tone, true);
    updatePresetChipStates();
    renderAll();
    showToast(t('toast.appliedPreset', { title: t(preset.titleKey) }));
  }

  const panelOpacity = document.getElementById('preview-opacity');
  const clientBase = document.getElementById('client-base');
  function emptyClientScene() {
    return state.overlay !== 'none' && Number(el.modeSelect.value) === 8 && !state.theme.layers.length;
  }
  function useClientBase() {
    return (state.overlay==='meeting' && !state.mock.meetingEffects) || (emptyClientScene() && clientBase.checked);
  }
  clientBase.addEventListener('change', applyMockupGlassVars);

  function effectiveTone() {
    if (Number(el.modeSelect.value) !== 8 || useClientBase()) return state.tone;
    return themeTone(state.theme, state.tone);
  }

  function themeTone({tonePolicy, luminance, background}, tone) {
    const forced = {forceDark:'dark', forceLight:'light', forceTeal:'teal'}[tonePolicy];
    if (forced) return forced;
    const [r,g,b] = hexToRgbArray(background);
    const mean = luminance?.meanLuma >= 0 ? luminance.meanLuma : (.2126*r+.7152*g+.0722*b)/255;
    return mean < client.darkThreshold ? 'dark' : tone;
  }

  function applyMockupGlassVars() {
    const tone = effectiveTone();
    if (state.renderer) state.renderer.tone = tone;
    el.mockupContainer.dataset.tone = tone;
    applyClientTokens(el.mockupContainer.style, tone);
    const pal = Engine.TONE_PALETTES[effectiveTone()] || Engine.TONE_PALETTES.dark;
    const isDark = tone === 'dark';
    const mode = Number(el.modeSelect.value);
    const plain = mode === 0 || useClientBase();
    const custom = mode === 8 && !plain;
    const scene = state.overlay !== 'none';
    el.stageFrame.classList.toggle('client-window', scene);
    el.stageFrame.dataset.scene=state.overlay;
    document.getElementById('empty-base-option').hidden = !emptyClientScene();
    el.mockupContainer.classList.toggle('plain-client', plain);
    for (const [id, value] of [['preview-aurora',4],['preview-custom',8]]) {
      const btn=document.getElementById(id);
      btn.hidden=!scene;
      btn.setAttribute('aria-pressed',mode===value);
    }
    panelOpacity.parentElement.hidden=!scene;
    byId('preview-custom').title=t('preview.exportHint');
    for(const input of document.querySelectorAll('.panel-alpha input')){
      input.min=client.panel.min;
      input.max=client.panel.max;
      input.value=panelOpacity.value;
      input.style.setProperty('--fill', ((input.value-input.min)/(input.max-input.min)*100)+'%');
      input.nextElementSibling.textContent=input.value+'%';
      input.setAttribute('aria-valuetext',input.value+'%');
      input.disabled=plain;
    }

    // Mirror resolveGlassPalette in src/ui/style/design_tokens.cpp.
    const g = custom ? state.theme.glass || {} : {};
    const delta = (Number(panelOpacity.value)-client.panel.base)/100;
    const surface = hexToRgbArray(pal.surfaceCard);
    const luminance = custom && state.wallpaperImage ? state.theme.luminance : null;
    const bg = hexToRgbArray(custom ? state.theme.background : pal.surface);
    const mean = luminance?.meanLuma >= 0 ? luminance.meanLuma :
      custom ? (bg[0]*.2126+bg[1]*.7152+bg[2]*.0722)/255 : relativeLuminanceFromRgb(bg);
    const spread = Math.min(.5,luminance?.variance || 0);
    const text = relativeLuminanceFromRgb(hexToRgbArray(pal.text));
    const backdrop = hexToRgbArray(isDark ? pal.surface : pal.surfaceCard);
    const mix = (a,b,f)=>a.map((v,i)=>v*f+b[i]*(1-f));
    const worst = [mean-spread,mean+spread].map(v=>{
      const x=Math.max(0,Math.min(1,v));
      return Array(3).fill(255*(x<=.0031308?12.92*x:1.055*Math.pow(x,1/2.4)-.055));
    });
    let scrim=0;
    function alpha(role){
      if(plain)return 1;
      const {key, dark, light, min, max, scale} = client.glass[role];
      const base = g[key] >= 0 ? g[key] : isDark ? dark : light;
      const initial=Math.max(min,Math.min(max,base+delta*scale));
      if(role==='popup')return initial;
      let value=initial;
      function readable(shade){
        return worst.every(gray=>{
          const y=relativeLuminanceFromRgb(mix(surface,mix(backdrop,gray,shade),value));
          return (Math.max(y,text)+.05)/(Math.min(y,text)+.05)>=4.5;
        });
      }
      if(!readable(0)){
        while(value<max&&!readable(0))value=Math.min(max,value+.02);
        scrim=Math.max(scrim,(value-initial)*.5);
        while(scrim<.85&&!readable(scrim))scrim=Math.min(.85,scrim+.04);
      }
      return value;
    }
    const roles={
      sheet:alpha('card'), top:alpha('header'), side:alpha('sidebar'),
      bubble:alpha('bubble'), field:alpha('input'), popup:alpha('popup'),
      toolbar:alpha('toolbar'), banner:alpha('banner'),
    };
    const border=hexToRgbArray(pal.pressed);
    const style=el.mockupContainer.style;
    const set=(name,value)=>style.setProperty('--mk-'+name,value);
    for(const [role,a] of Object.entries(roles))set(role,`rgba(${surface},${a})`);
    set('edge',`rgba(${border},${plain ? 1 : client.borderAlpha[isDark?'dark':'light']})`);
    set('scrim',`rgba(${backdrop},${scrim})`);
    set('ink',pal.text);
    set('sub',pal.textSecondary);
    set('soft',pal.surfaceAlt);
    set('pressed',pal.pressed);
    set('tint',pal.accentSoft);
    set('accent',pal.accent);
    set('accent-ink',pal.onAccent);
    set('banner',`rgba(${hexToRgbArray(pal.surfaceAlt)},${roles.banner})`);
    const variant = isDark ? 'dark' : 'light';
    set('room-notice', 'rgba('+hexToRgbArray(pal.surfaceAlt)+','+(client.roomTint.notice[variant]/255)+')');
    set('room-header', 'rgba('+surface+','+(client.roomTint.header[variant]/255)+')');
    set('shadow','none');
    set('highlight','transparent');
    set('blur','none');
  }

  // --- Inline SVG Icons (matching cohavora-room.html crisp strokes) ---
  const MK_ICONS = {
    video: 'M3 5h12v14H3z M15 10l6-4v12l-6-4',
    cal: 'M3 5h18v16H3z M7 3v4m10-4v4M3 10h18',
    share: 'M3 4h18v14H3z M9 21h6 M12 15V7m-4 4 4-4 4 4',
    mic: 'M9 5a3 3 0 0 1 6 0v7a3 3 0 1 1-6 0z M5 11a7 7 0 1 0 14 0M12 18v4m-4 0h8',
    mute: 'M9 5a3 3 0 0 1 6 0v7a3 3 0 1 1-6 0z M5 11a7 7 0 1 0 14 0M12 18v4m-4 0h8 M3 3L21 21',
    camOff: 'M3 5h12v14H3z M15 10l6-4v12l-6-4 M3 3L21 21',
    lock: 'M5 10h14v11H5z M8 10V6a4 4 0 0 1 8 0v4M12 15v2',
    plus: 'M5 12h14M12 5v14',
    next: 'M9 5l7 7-7 7',
    ai: 'M11 2Q12 11 21 12Q12 13 11 22Q10 13 1 12Q10 11 11 2Z M19 2v5m-2.5-2.5h5',
    set: 'M12 4a8 8 0 1 0 .01 0M12 9a3 3 0 1 0 .01 0M12 1v3m0 16v3M1 12h3m16 0h3M4 4l2 2m12 12 2 2M4 20l2-2M18 6l2-2',
    people: 'M9 3a4 4 0 1 0 .01 0M2 21a7 7 0 0 1 14 0M16 4q7 4 0 7m1 3q5 1 5 7',
    refresh: 'M20 10a8 8 0 1 0-1 7M20 4v6h-6',
    split: 'M2 4h20v16H2zM12 4v16',
    home: 'M3 11l9-8 9 8v10h-7v-7h-4v7H3Z',
    msg: 'M4 4H20V17H10L5 21V17H4Z',
    out: 'M10 3H20V21H10 M2 12H15 M10 7L15 12L10 17',
    send: 'M2 10L22 2L14 22L11 13Z M11 13L22 2',
    search: 'M11 4a7 7 0 1 0 0 14 7 7 0 0 0 0-14z M16.5 16.5L21 21',
    speaker: 'M11 5L6 9H3v6h3l5 4z M15.5 8.5a5 5 0 0 1 0 7 M18.5 5.5a9 9 0 0 1 0 13',
    rec: 'M12 12m-8 0a8 8 0 1 0 16 0a8 8 0 1 0 -16 0 M12 12m-3 0a3 3 0 1 0 6 0a3 3 0 1 0 -6 0',
    shield: 'M12 2L4 5v6c0 5.5 3.4 10.4 8 11.9 4.6-1.5 8-6.4 8-11.9V5z',
    info: 'M12 3a9 9 0 1 0 .01 0 M12 11v5 M12 8h.01',
  };

  function mkSvg(name) {
    const d = MK_ICONS[name] || MK_ICONS.info;
    return `<svg viewBox="0 0 24 24" aria-hidden="true" fill="none" stroke="currentColor" stroke-width="1.75" stroke-linecap="round" stroke-linejoin="round"><path d="${d}"/></svg>`;
  }

  function escapeAttr(str) {
    return String(str || '')
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;');
  }

  function buildMockTopbar(activeTab) {
    return `
      <div class="mk-topbar">
        <div class="mk-brand">
          <span class="mk-logo-badge">${mkSvg('video')}</span>
          <span>Cohavora</span>
        </div>
        <span class="mk-date">${t('mock.bar.date')}</span>
        <span class="mk-fill"></span>
        <div class="mk-nav-seg" role="tablist">
          <button type="button" class="mk-nav-tab ${activeTab === 'home' ? 'active' : ''}" data-mk-nav="home">${t('mock.bar.navMeetings')}</button>
          <button type="button" class="mk-nav-tab ${activeTab === 'contacts' ? 'active' : ''}" data-mk-nav="contacts">${t('mock.bar.navContacts')}</button>
        </div>
        <span class="mk-fill"></span>
        <button type="button" class="mk-copilot-btn" data-mk-act="toggleCopilot" aria-expanded="${state.mock.copilotOpen}">${mkSvg('ai')} ${t('mock.bar.copilot')}</button>
        <button type="button" class="mk-icon-btn" data-mk-nav="settings" aria-label="${escapeAttr(t('mock.bar.settingsAria'))}" title="${escapeAttr(t('mock.bar.settingsAria'))}">${mkSvg('set')}</button>
        <span class="mk-user-pill"><span class="mk-user-avatar">T</span><span>${t('mock.bar.user')}</span></span>
        <div class="mk-win-ctrls" aria-hidden="true"><span>—</span><span>▢</span><span>×</span></div>
      </div>
    `;
  }

  function buildLiveBanner() {
    return `
      <div class="mk-live-bar">
        ${mkSvg('video')}
        <b>${t('mock.live.text')}</b>
        <button type="button" class="mk-live-back" data-mk-nav="meeting">${t('mock.live.back')}</button>
      </div>
    `;
  }

  function buildCopilotDrawer() {
    if (!state.mock.copilotOpen) return '';
    return `
      <aside class="mk-copilot-drawer" aria-label="${escapeAttr(t('mock.copilot.header'))}">
        <div class="mk-drawer-strip">
          <span>${t('mock.copilot.header')} ···</span>
          <span style="display:inline-flex;align-items:center;gap:4px;">
            <button type="button" class="mk-icon-btn" data-mk-act="noop" aria-label="+">+</button>
            <button type="button" class="mk-icon-btn" data-mk-nav="settings" aria-label="${escapeAttr(t('mock.bar.settingsAria'))}">${mkSvg('set')}</button>
            <button type="button" class="mk-icon-btn" data-mk-act="toggleCopilot" aria-label="${escapeAttr(t('mock.copilot.closeAria'))}">×</button>
          </span>
        </div>
        <div class="mk-drawer-strip" style="font-weight:500;font-size:11.5px;">
          <span>← ${t('mock.copilot.newChat')}</span>
          <span class="mk-muted">◫</span>
        </div>
        <div class="mk-drawer-body">
          <div class="mk-drawer-bubble">${t('mock.copilot.greeting')}</div>
        </div>
        <div class="mk-drawer-composer">
          <textarea data-mk-draft aria-label="${escapeAttr(t('mock.copilot.placeholder'))}" placeholder="${escapeAttr(t('mock.copilot.placeholder'))}">${escapeAttr(state.mock.copilotDraft)}</textarea>
          <div class="mk-composer-foot">
            <span>＋ ✧ <strong>${t('mock.copilot.model')}</strong></span>
            <span style="display:inline-flex;align-items:center;gap:6px;color:var(--mk-accent);">${mkSvg('mic')}${mkSvg('send')}</span>
          </div>
        </div>
        <div class="mk-drawer-status">☵ ${t('mock.copilot.status')}</div>
      </aside>
    `;
  }

  function buildMobileStatusBar() {
    return `
      <div class="mk-status-bar">
        <span>${t('mock.mobile.statusTime')}</span>
        <span class="mk-status-notch" aria-hidden="true"></span>
        <span class="mk-status-icons" aria-hidden="true">▂▅▇ · ▮</span>
      </div>
    `;
  }

  function buildMobileTabbar(active) {
    return `
      <footer class="mk-tabbar">
        <button type="button" class="${active === 'home' ? 'active' : ''}" data-mk-nav="home">${mkSvg('home')}<span>${t('mock.mobile.tabHome')}</span></button>
        <button type="button" class="${active === 'contacts' ? 'active' : ''}" data-mk-nav="contacts">${mkSvg('people')}<span>${t('mock.mobile.tabContacts')}</span></button>
        <button type="button" class="${active === 'settings' ? 'active' : ''}" data-mk-nav="settings">${mkSvg('set')}<span>${t('mock.mobile.tabSettings')}</span></button>
      </footer>
    `;
  }

  function buildLoginCard() {
    const tab = state.mock.loginTab;
    const showPw = state.mock.loginShowPw;
    const pwVal = tab === 0 ? '' : 'Demo-2026';
    const pwField = (lbl) => `
      <label class="mk-auth-field">${lbl}
        <div class="mk-pw-wrap">
          <input class="mk-auth-input" type="${showPw ? 'text' : 'password'}" readonly placeholder="${escapeAttr(t('mock.login.passwordHint'))}" value="${pwVal}">
          <button type="button" class="mk-pw-eye" data-mk-act="togglePw">${showPw ? t('mock.login.hidePw') : t('mock.login.showPw')}</button>
        </div>
      </label>
    `;
    let fieldsHtml = '';
    if (tab === 0) {
      fieldsHtml = `
        <label class="mk-auth-field">${t('mock.login.accountLabel')}
          <input class="mk-auth-input" type="text" readonly placeholder="${escapeAttr(t('mock.login.accountPlaceholder'))}">
        </label>
        ${pwField(t('mock.login.passwordLabel'))}
        <div class="mk-auth-checks">
          <label><input type="checkbox"> ${t('mock.login.remember')}</label>
          <label><input type="checkbox"> ${t('mock.login.autoLogin')}</label>
        </div>
      `;
    } else if (tab === 1) {
      fieldsHtml = `
        <div class="mk-auth-pair">
          <label class="mk-auth-field">${t('mock.login.accountLabel')}
            <input class="mk-auth-input" type="text" readonly placeholder="${escapeAttr(t('mock.login.accountPlaceholder'))}">
          </label>
          <label class="mk-auth-field">${t('mock.login.nicknameLabel')}
            <input class="mk-auth-input" type="text" readonly placeholder="${escapeAttr(t('mock.login.nicknamePlaceholder'))}">
          </label>
        </div>
        ${pwField(t('mock.login.setPasswordLabel'))}
        <label class="mk-auth-field">${t('mock.login.confirmPasswordLabel')}
          <input class="mk-auth-input" type="password" readonly placeholder="${escapeAttr(t('mock.login.confirmPasswordPlaceholder'))}">
        </label>
      `;
    } else {
      fieldsHtml = `
        <div class="mk-auth-guest-box">${t('mock.login.guestNote')}</div>
        <label class="mk-auth-field">${t('mock.login.guestLabel')}
          <input class="mk-auth-input" type="text" readonly placeholder="${escapeAttr(t('mock.login.guestPlaceholder'))}">
        </label>
      `;
    }
    const submitLabel = tab === 0 ? t('mock.login.signIn') : tab === 1 ? t('mock.login.registerBtn') : t('mock.login.guestBtn');
    const serverOpen = state.mock.loginServerOpen;
    return `
      <div class="mk-auth-center">
        <div class="mk-auth-card" data-login-tab="${tab}">
          <button type="button" class="mk-auth-close" data-mk-nav="home" aria-label="${escapeAttr(t('mock.login.closeAria'))}">×</button>
          <div class="mk-auth-inner">
            <div class="mk-auth-brand">
              <div class="mk-auth-logo"><svg viewBox="0 0 32 32" aria-hidden="true"><path fill="#107e78" d="M30 2H18Q8 2 4 10L10 14Q13 8 18 8H30ZM4 22Q8 30 18 30H30V24H18Q13 24 10 18ZM2 13L9 16 2 19Z"/></svg></div>
              <b>Cohavora</b>
              <small>${t('mock.login.subtitle')}</small>
            </div>
            <div class="mk-auth-tabs" role="tablist">
              <button type="button" data-mk-login-tab="0" aria-pressed="${tab === 0}">${t('mock.login.tabAccount')}</button>
              <button type="button" data-mk-login-tab="1" aria-pressed="${tab === 1}">${t('mock.login.tabRegister')}</button>
              <button type="button" data-mk-login-tab="2" aria-pressed="${tab === 2}">${t('mock.login.tabGuest')}</button>
            </div>
            <div class="mk-auth-fields">
              ${fieldsHtml}
              <button type="button" class="mk-auth-submit" data-mk-nav="home">${submitLabel}</button>
              <div class="mk-auth-hint">${t('mock.login.previewHint')}</div>
            </div>
          </div>
          <div class="mk-auth-foot">
            <div class="mk-auth-foot-row">
              <button type="button" data-mk-act="toggleServer" aria-expanded="${serverOpen}">${mkSvg('set')} ${t('mock.login.serverSettings')} ${serverOpen ? '⌃' : '⌄'}</button>
              <span class="mk-https-pill">${mkSvg('lock')} ${t('mock.login.httpsBadge')}</span>
            </div>
            ${serverOpen ? `<div class="mk-server-details">${t('mock.login.serverLine1')}<br>${t('mock.login.serverLine2')}</div>` : ''}
          </div>
        </div>
      </div>
    `;
  }

  function buildContactsListHtml() {
    const isOrg = state.mock.contactsTab === 1;
    const people = [
      { init: '林', name: t('mock.contacts.person1'), status: t('mock.contacts.person1Status'), bg: 'linear-gradient(135deg,#3382ef,#38bec5)', dot: '#22c55e' },
      { init: '顾', name: t('mock.contacts.person2'), status: t('mock.contacts.person2Status'), bg: 'linear-gradient(135deg,#7956d9,#c592ee)', dot: '#f59e0b' },
      { init: '周', name: t('mock.contacts.person3'), status: t('mock.contacts.person3Status'), bg: 'linear-gradient(135deg,#048f79,#7fca85)', dot: '#38bdf8' },
    ];
    const orgs = [
      { name: t('mock.contacts.orgDesign'), count: '4' },
      { name: t('mock.contacts.orgEng'), count: '12' },
      { name: t('mock.contacts.orgOps'), count: '5' },
    ];
    return `
      <aside class="mk-contacts-rail">
        <div class="mk-search-row">
          <div class="mk-search-box">${mkSvg('search')}<input type="text" readonly placeholder="${escapeAttr(t('mock.contacts.searchPlaceholder'))}"></div>
          <button type="button" class="mk-icon-btn" style="border:1px solid var(--mk-edge);background:var(--mk-field);" data-mk-act="noop">+</button>
        </div>
        <div class="mk-list-row"><b>${t('mock.contacts.newRequests')}</b><span class="mk-muted">›</span></div>
        <div class="mk-contacts-seg">
          <button type="button" data-mk-ctab="0" aria-pressed="${!isOrg}">${t('mock.contacts.tabContacts')}</button>
          <button type="button" data-mk-ctab="1" aria-pressed="${isOrg}">${t('mock.contacts.tabOrg')}</button>
        </div>
        ${isOrg ? orgs.map((o) => `
          <div class="mk-list-row"><span>${o.name}</span><span class="mk-count-pill">${o.count}</span></div>
        `).join('') : `
          <div class="mk-group-head"><span>› ${t('mock.contacts.starred')}</span><span>0/0</span></div>
          <div class="mk-group-head"><span>⌄ ${t('mock.contacts.myContacts')}</span><span>3/3</span></div>
          ${people.map((p) => `
            <div class="mk-person-item">
              <span class="mk-person-avatar" style="background:${p.bg}">${p.init}</span>
              <span class="mk-person-info"><b>${p.name}</b><small>${p.status}</small></span>
              <span class="mk-status-dot" style="background:${p.dot}"></span>
            </div>
          `).join('')}
          <div class="mk-group-head"><span>› ${t('mock.contacts.blocked')}</span><span>0</span></div>
        `}
      </aside>
    `;
  }

  const effectModes = Object.keys(Engine.MODE_NAMES).map(Number);
  function modeLabel(id) {
    const key = 'mode.' + id;
    return t(key) === key ? id + ' · ' + Engine.MODE_NAMES[id] : t(key);
  }
  function populateModes(){
    const selected = el.modeSelect.value || String(Engine.SCHEMA.enums.Mode.Aurora);
    el.modeSelect.replaceChildren(...effectModes.map(id=>new Option(modeLabel(id),String(id))));
    el.modeSelect.value = selected;
    for(const menu of [el.inpType,byId('add-layer-type')]){
      const current = menu.value;
      menu.replaceChildren(...ZipBake.LAYER_TYPES.map(type=>{
        const key = 'layerType.' + type;
        return new Option(t(key)===key ? type : t(key),type);
      }));
      menu.value = current || 'particles';
    }
  }
  const pendingModes=new Set();
  const initialTheme = JSON.stringify(state.theme);
  function showCustomTile() {
    return Number(el.modeSelect.value) === Engine.SCHEMA.enums.Mode.Custom ||
      JSON.stringify(state.theme) !== initialTheme;
  }
  function effectName(id){
    return id===8 ? (showCustomTile() && state.theme.name || t('preview.empty')) : modeLabel(id).replace(/^\d+\s*·\s*/,'');
  }
  function buildSettingsCardsHtml() {
    const mode=Number(el.modeSelect.value);
    const toneBtns = [
      ['system', t('mock.settings.toneSystem'), false],
      ['light', t('mock.settings.toneLight'), state.tone === 'light'],
      ['dark', t('mock.settings.toneDark'), state.tone === 'dark'],
      ['teal', t('mock.settings.toneTeal'), state.tone === 'teal'],
    ];
    return `
      <div class="mk-glass-card mk-settings-card">
        <div class="mk-settings-card-head">
          <b>${t('mock.settings.cardAppearance')}</b>
          <select class="mk-select-pill" data-effect-select aria-label="${t('mock.settings.cardAppearance')}">
            ${effectModes.map(id=>`<option value="${id}" ${id===mode?'selected':''}>${escapeAttr(id===8 ? t('preview.empty') : effectName(id))}</option>`).join('')}
          </select>
        </div>
        <div class="mk-tone-grid">
          ${toneBtns.map(([key, label, active]) => `
            <button type="button" class="mk-tone-opt ${active ? 'active' : ''}" data-mk-tone="${key}" aria-pressed="${active}">
              <span class="mk-tone-dot"></span>${label}
            </button>
          `).join('')}
        </div>
        <div class="mk-effects">
          ${effectModes.map(id=>`
            <button class="mk-effect" data-effect="${id}" aria-pressed="${id===mode}">
              <canvas width="224" height="88" aria-hidden="true"></canvas>
              ${id===mode?`<span>${t('preview.active')}</span>`:''}
              <b>${escapeAttr(effectName(id))}</b>
              <small>${id===8 && !showCustomTile() ? t('preview.emptyHint') : t('preview.'+id)==='preview.'+id ? Engine.MODE_NAMES[id] : t('preview.'+id)}</small>
            </button>`).join('')}
        </div>
        <div class="mk-file-actions">
          ${['btn-import','btn-share-code','wallpaper-file-input'].map((id,i)=>`<button data-forward="${id}">${t(['preview.package','preview.share','preview.wallpaper'][i])}</button>`).join('')}
        </div>
        <label class="panel-alpha"><span>${t('preview.alpha')}</span><input type="range" min="40" max="100" value="${panelOpacity.value}"><output>${panelOpacity.value}%</output></label>
        <label class="mk-check-row"><input type="checkbox" data-mk-pref="motion" ${state.mock.meetingEffects?'checked':''}> ${t('preview.motion')}</label>
        <label class="mk-language">
          <span>${t('mock.settings.langLabel')}</span>
          <select class="mk-select-pill" data-client-lang>
            ${Array.from(el.langSelect.options,o=>`<option value="${o.value}" ${o.selected?'selected':''}>${escapeAttr(o.textContent)}</option>`).join('')}
          </select>
        </label>
      </div>
      <div class="mk-glass-card mk-settings-card">
        <div class="mk-settings-card-head">
          <b>${t('mock.settings.cardJoinPrefs')}</b>
        </div>
        <label class="mk-check-row"><input type="checkbox" data-mk-pref="cam" ${state.mock.camOn ? 'checked' : ''}> ${t('mock.settings.prefCam')}</label>
        <label class="mk-check-row"><input type="checkbox" data-mk-pref="mic" ${state.mock.micOn ? 'checked' : ''}> ${t('mock.settings.prefMic')}</label>
        <label class="mk-check-row"><input type="checkbox" checked> ${t('mock.settings.prefAudio')}</label>
      </div>
    `;
  }

  function buildMeetingShellHtml(isMobile) {
    const multi = state.mock.meetingMulti;
    const side = state.mock.meetingSide;
    const members = [
      { label: t('mock.meeting.me'), initial: 'T', grad: '#f03858,#ff8428' },
      { label: 'Lin', initial: 'L', grad: '#3382ef,#38bec5' },
      { label: 'Jia', initial: 'J', grad: '#7956d9,#c592ee' },
      { label: 'An', initial: 'A', grad: '#048f79,#7fca85' },
    ];
    const shown = multi ? members : members.slice(0, 1);
    const sideTitle = side === 'participants'
      ? t('mock.meeting.sideParticipants')
      : side === 'chat'
        ? t('mock.meeting.sideChat')
        : t('mock.meeting.sideAi');

    return `
      <div class="mk-meet-shell">
        <div class="mk-meet-top-band">
          <div class="mk-meet-bar">
            <span class="mk-pill"><span class="mk-signal">▂▅▇</span> <b>${t('mock.meeting.id')}</b> ${isMobile ? '' : `· ${t('mock.meeting.timer')}`}</span>
            ${isMobile ? '' : `<span class="mk-pill">● ${t('mock.meeting.agentOffline')}</span>`}
            <span class="mk-fill"></span>
            <button type="button" class="mk-pill-btn active" data-mk-act="toggleGrid">${mkSvg('split')} ${multi ? t('mock.meeting.layoutGrid') : t('mock.meeting.layoutRight')}</button>
            ${isMobile ? '' : `<span class="mk-pill">${t('mock.meeting.console')}</span><div class="mk-win-ctrls" aria-hidden="true"><span>—</span><span>▢</span><span>×</span></div>`}
          </div>
          <div class="mk-warn-strip">${t('mock.meeting.warnNoE2ee')}</div>
        </div>
        <div class="mk-meet-stage">
          <div class="mk-meet-tiles ${multi ? 'multi' : ''}">
            ${shown.map((m) => `
              <div class="mk-tile">
                <div class="mk-tile-avatar" style="background:linear-gradient(140deg,${m.grad})">${m.initial}</div>
                <span class="mk-tile-name">${mkSvg('mute')} ${m.label}</span>
              </div>
            `).join('')}
            <span class="mk-dx11-badge">${t('mock.meeting.dx11Badge')}</span>
          </div>
          ${(!isMobile && side) ? `
            <aside class="mk-meet-aside">
              <div class="mk-drawer-strip">
                <span>${sideTitle}</span>
                <button type="button" class="mk-icon-btn" data-mk-side="">×</button>
              </div>
              <div class="mk-meet-aside-body">
                ${side === 'participants' ? shown.map((m) => `
                  <div class="mk-drawer-bubble" style="display:flex;align-items:center;justify-content:space-between;">
                    <span>${m.label}</span>
                    <span class="mk-muted" style="display:inline-flex;gap:6px;">${mkSvg('mute')}${mkSvg('camOff')}</span>
                  </div>
                `).join('') : `
                  <div class="mk-drawer-bubble">${side === 'chat' ? t('mock.meeting.chatWelcome') : t('mock.copilot.greeting')}</div>
                  <div class="mk-fill"></div>
                  <div class="mk-drawer-composer" style="margin:0;">
                    <textarea readonly placeholder="${escapeAttr(side === 'chat' ? t('mock.meeting.sendMsg') : t('mock.meeting.askCopilot'))}" style="min-height:28px;"></textarea>
                    <div class="mk-composer-foot"><span>＋</span><span style="color:var(--mk-accent);">${mkSvg('send')}</span></div>
                  </div>
                `}
              </div>
            </aside>
          ` : ''}
        </div>
        <div class="mk-meet-bottom-band">
          ${isMobile ? '' : `
            <div class="mk-cluster">
              <input class="mk-cluster-input" type="text" readonly placeholder="${escapeAttr(t('mock.meeting.danmakuPlaceholder'))}">
              <button type="button" class="mk-cluster-btn" data-mk-act="noop">${mkSvg('send')}</button>
            </div>
          `}
          <div class="mk-cluster">
            <button type="button" class="mk-cluster-btn ${state.mock.micOn ? '' : 'off'}" data-mk-act="toggleMic">${mkSvg(state.mock.micOn ? 'mic' : 'mute')} ${isMobile ? '' : '⌄'}</button>
            ${isMobile ? '' : `<button type="button" class="mk-cluster-btn" data-mk-act="noop">${mkSvg('speaker')}</button>`}
            <button type="button" class="mk-cluster-btn ${state.mock.camOn ? '' : 'off'}" data-mk-act="toggleCam">${mkSvg(state.mock.camOn ? 'video' : 'camOff')} ${isMobile ? '' : '⌄'}</button>
          </div>
          ${isMobile ? '' : `
            <div class="mk-cluster">
              <button type="button" class="mk-cluster-btn" data-mk-act="noop">${mkSvg('share')}</button>
              <button type="button" class="mk-cluster-btn" data-mk-act="noop">${mkSvg('rec')}</button>
              <button type="button" class="mk-cluster-btn" data-mk-act="noop">${mkSvg('people')}</button>
              <button type="button" class="mk-cluster-btn" data-mk-act="noop">···</button>
            </div>
          `}
          <div class="mk-cluster">
            <button type="button" class="mk-cluster-btn ${side === 'participants' ? 'active' : ''}" data-mk-side="participants">${mkSvg('people')} ${shown.length}</button>
            <button type="button" class="mk-cluster-btn ${side === 'chat' ? 'active' : ''}" data-mk-side="chat">${mkSvg('msg')} ${isMobile ? '' : t('mock.meeting.sideChat')}</button>
            <button type="button" class="mk-cluster-btn ${side === 'ai' ? 'active' : ''}" data-mk-side="ai">${mkSvg('ai')} ${t('mock.meeting.aiShort')}</button>
          </div>
          <button type="button" class="mk-leave-btn" data-mk-nav="home" aria-label="${escapeAttr(t('mock.meeting.leaveAria'))}" title="${escapeAttr(t('mock.meeting.leaveAria'))}">${mkSvg('out')}</button>
        </div>
      </div>
    `;
  }

  // --- 5 UI Mockup Overlays + Mobile Frame + Pure Background ---
  function controlGallery() {
    const label = key => escapeAttr(t('gallery.' + key));
    const choice = (type, id, text, checked = false) =>
      `<label class="sample-choice"><input type="${type}" id="sample-${id}" ${type==='radio'?'name="sample-output"':''} ${checked?'checked':''}>${label(text)}</label>`;
    return `<div class="mk-shell"><section class="control-sample" aria-label="${label('title')}">
      <header><strong>${label('title')}</strong><button type="button" class="mk-primary-btn" data-mk-nav="meeting">${label('enter')}</button></header>
      <div class="sample-grid">
        <div class="sample-fields">
          <label for="sample-name">${label('name')}</label>
          <div class="sample-line">
            <input id="sample-name" maxlength="64" aria-haspopup="menu" value="${label('example')}">
            <button type="button" id="sample-more" aria-controls="sample-menu" aria-expanded="false" aria-haspopup="menu" aria-label="${label('actions')}">•••</button>
          </div>
          <label>${label('device')}<select><option>${label('system')}</option><option>${label('headphones')}</option></select></label>
          <label for="sample-volume">${label('volume')} <output for="sample-volume"></output></label>
          <input id="sample-volume" type="range" min="0" max="100" value="60">
          ${choice('checkbox','mute','mute')}
          <fieldset><legend>${label('output')}</legend>${choice('radio','speaker','speaker')}${choice('radio','phones','headphones',true)}</fieldset>
        </div>
        <div class="sample-list"><strong>${label('meetings')}</strong>
          <div id="sample-scroll" tabindex="0" role="region" aria-label="${label('meetings')}">
            ${Array.from({length:16},(_,i)=>`<div>${String(8+Math.floor(i/2)).padStart(2,'0')}:${i%2?'30':'00'} · ${label('example')}</div>`).join('')}
          </div>
          <p>${label('hint')}</p>
          <button type="button" id="sample-clear">${label('reset')}</button>
        </div>
      </div>
      <div class="sample-status">
        <label>${label('preview.state')}<select id="sample-state">
          ${['normal','disabled','slider','checkbox','radio','input','scrollbar','menu','confirm'].map(key =>
            `<option value="${key}">${label('preview.'+key)}</option>`).join('')}
        </select></label>
        <div role="alert" id="sample-feedback"></div>
      </div>
      <div id="sample-menu" role="menu" aria-label="${label('actions')}" popover="auto">
        ${['copy','edit','clear'].map(action=>`<button type="button" role="menuitem" tabindex="-1" data-command="${action}">${label(action)}</button>`).join('')}
      </div>
      <dialog id="sample-confirm" aria-labelledby="sample-title" aria-describedby="sample-question">
        <form method="dialog">
          <header><strong id="sample-title">${label('titleConfirm')}</strong><button type="button" aria-label="${label('cancel')}">×</button></header>
          <p id="sample-question">${label('question')}</p>
          <footer><button value="ok" autofocus>${label('ok')}</button><button value="cancel">${label('cancel')}</button></footer>
        </form>
      </dialog>
    </section></div>`;
  }

  function bindControlGallery(root) {
    const get = key => root.querySelector('#sample-' + key);
    const volume = get('volume'), name = get('name'), menu = get('menu');
    const more = get('more'), dialog = get('confirm');
    volume.oninput = () => {
      volume.style.setProperty('--fill', volume.value + '%');
      root.querySelector('output').value = volume.value + '%';
    };
    volume.oninput();
    const items = Array.from(menu.querySelectorAll('button'));
    const preview = get('state'), feedback = get('feedback'), scroll = get('scroll');
    const targets = {slider:volume, checkbox:get('mute'), radio:get('speaker'), input:name,
      scrollbar:scroll, menu:more, confirm:get('clear')};
    preview.onchange = () => {
      const disabled = preview.value === 'disabled';
      for (const item of [volume, name, get('mute'), get('speaker'), get('phones'), items[1],
                          dialog.querySelector('[value=ok]')]) item.disabled = disabled;
      scroll.inert = disabled;
      scroll.setAttribute('aria-disabled', String(disabled));
      for (const target of Object.values(targets)) target.removeAttribute('aria-describedby');
      const target = targets[preview.value];
      if (target) target.setAttribute('aria-describedby', feedback.id);
      feedback.textContent = target ? t('gallery.preview.' + preview.value) : '';
      name.setAttribute('aria-invalid', String(target === name));
    };
    let owner;
    function openMenu(trigger, x, y) {
      owner = trigger;
      const rect = trigger.getBoundingClientRect();
      menu.showPopover();
      menu.style.left = Math.max(0, Math.min(x ?? rect.left, innerWidth-menu.offsetWidth)) + 'px';
      menu.style.top = Math.max(0, Math.min(y ?? rect.bottom, innerHeight-menu.offsetHeight)) + 'px';
      more.setAttribute('aria-expanded','true');
      items[0].focus();
    }
    menu.ontoggle = () => more.setAttribute('aria-expanded', String(menu.matches(':popover-open')));
    more.onclick = () => openMenu(more);
    name.oncontextmenu = e => {
      e.preventDefault();
      openMenu(name, e.clientX || undefined, e.clientY || undefined);
    };
    name.onkeydown = e => {
      if (e.key==='ContextMenu' || (e.shiftKey && e.key==='F10')) {
        e.preventDefault();
        openMenu(name);
      }
    };
    menu.onkeydown = e => {
      const i = items.indexOf(document.activeElement);
      const next = {ArrowDown:i+1, ArrowUp:i-1, Home:0, End:items.length-1}[e.key];
      if (next !== undefined) {
        e.preventDefault();
        let index = next;
        if (items[(index+items.length)%items.length].disabled) index += e.key==='ArrowUp' ? -1 : 1;
        items[(index+items.length)%items.length].focus();
      } else if (e.key==='Escape') {
        e.preventDefault();
        menu.hidePopover();
        owner.focus();
      }
    };
    function confirmClear() {
      dialog.returnValue = '';
      dialog.showModal();
    }
    get('clear').onclick = confirmClear;
    dialog.querySelector('header button').onclick = () => dialog.close('cancel');
    dialog.onclose = () => {
      if (dialog.returnValue==='ok') {
        name.value = '';
        name.focus();
      }
    };
    menu.onclick = async e => {
      const action = e.target.dataset.command;
      if (!action) return;
      menu.hidePopover();
      owner.focus();
      if (action==='clear') confirmClear();
      if (action==='edit') name.select();
      if (action==='copy') {
        try { await navigator.clipboard.writeText(name.value); }
        catch { name.select(); showToast(t('gallery.manual')); }
      }
    };
  }

  function renderMockupOverlay() {
    const mode = state.overlay;
    motionEditor.sync();
    pendingModes.clear();
    el.mockupContainer.innerHTML = '';
    applyMockupGlassVars();
    if (mode === 'none') return;
    const scrim = document.createElement('div');
    scrim.className = 'mk-scrim';
    el.mockupContainer.appendChild(scrim);

    const isMobile = state.mobile;
    let html = '';

    if (mode === 'controls') {
      html = controlGallery();
    } else if (isMobile) {
      if (mode === 'login') {
        html = `<div class="mk-shell mk-mobile">${buildMobileStatusBar()}${buildLoginCard()}</div>`;
      } else if (mode === 'meeting') {
        html = `<div class="mk-shell mk-mobile">${buildMobileStatusBar()}${buildMeetingShellHtml(true)}</div>`;
      } else if (mode === 'contacts') {
        html = `
          <div class="mk-shell mk-mobile">
            ${buildMobileStatusBar()}
            <div class="mk-mobile-bar">
              <div class="mk-brand"><span class="mk-logo-badge">${mkSvg('video')}</span><span>${t('mock.bar.navContacts')}</span></div>
              <span class="mk-user-pill"><span class="mk-user-avatar">T</span><span>${t('mock.bar.user')}</span></span>
            </div>
            ${buildContactsListHtml()}
            ${buildMobileTabbar('contacts')}
          </div>
        `;
      } else if (mode === 'settings') {
        html = `
          <div class="mk-shell mk-mobile">
            ${buildMobileStatusBar()}
            <div class="mk-mobile-bar">
              <div class="mk-brand"><span class="mk-logo-badge">${mkSvg('set')}</span><span>${t('mock.settings.title')}</span></div>
              <button type="button" class="mk-icon-btn" data-mk-nav="home">×</button>
            </div>
            <div class="mk-settings-scroll">${buildSettingsCardsHtml()}</div>
            ${buildMobileTabbar('settings')}
          </div>
        `;
      } else {
        // Mobile home
        html = `
          <div class="mk-shell mk-mobile">
            ${buildMobileStatusBar()}
            <div class="mk-mobile-bar">
              <div class="mk-brand"><span class="mk-logo-badge">${mkSvg('video')}</span><span>Cohavora</span></div>
              <span class="mk-user-pill"><span class="mk-user-avatar">T</span><span>${t('mock.bar.user')}</span></span>
            </div>
            ${state.mock.inMeeting ? buildLiveBanner() : ''}
            <div class="mk-mobile-body">
              <div class="mk-glass-card mk-mobile-hero">
                <div class="mk-mobile-hero-head">
                  <div><small>${t('mock.mobile.space')}</small><strong>${t('mock.mobile.tagline')}</strong></div>
                  <span class="mk-count-pill" style="color:var(--mk-accent);background:var(--mk-tint);">${mkSvg('lock')} ${t('mock.mobile.e2eeReady')}</span>
                </div>
                <div class="mk-mobile-btn-pair">
                  <button type="button" class="mk-primary-btn" style="height:36px;font-size:12px;" data-mk-nav="meeting">${mkSvg('video')} ${t('mock.mobile.quickMeeting')}</button>
                  <button type="button" class="mk-plain-btn" style="height:36px;" data-mk-nav="meeting">${mkSvg('plus')} ${t('mock.mobile.enterCode')}</button>
                </div>
                <div class="mk-mobile-btn-pair">
                  <button type="button" class="mk-plain-btn" style="height:34px;" data-mk-act="noop">${mkSvg('cal')} ${t('mock.home.scheduleBtn')}</button>
                  <button type="button" class="mk-plain-btn" style="height:34px;" data-mk-act="noop">${mkSvg('share')} ${t('mock.mobile.wirelessShare')}</button>
                </div>
              </div>
              <div class="mk-glass-card mk-mobile-ai-card">
                <span class="mk-mobile-ai-icon">${mkSvg('ai')}</span>
                <div class="mk-fill">
                  <b style="font-size:12.5px;">${t('mock.mobile.aiTitle')}</b>
                  <div class="mk-muted" style="font-size:11px;">${t('mock.mobile.aiDesc')}</div>
                </div>
                <span class="mk-muted">${mkSvg('next')}</span>
              </div>
              <div class="mk-glass-card mk-upcoming-card" style="min-height:170px;">
                <div class="mk-card-head">
                  <div class="mk-card-title-row"><b>${t('mock.home.upcomingTitle')}</b><span class="mk-count-pill">1</span></div>
                  <button type="button" class="mk-muted" style="font-size:11.5px;" data-mk-act="noop">${mkSvg('refresh')}</button>
                </div>
                <div class="mk-upcoming-body">
                  <div class="mk-date-heading">${t('mock.home.dateHeading')}</div>
                  <div class="mk-meeting-row">
                    <time>18:11</time>
                    <div class="mk-meeting-rule"></div>
                    <div class="mk-meeting-meta"><b>${t('mock.home.itemTitle')}</b><small>${t('mock.home.itemMeta')}</small></div>
                    <button type="button" class="mk-soft-pill-btn" data-mk-nav="meeting">${t('mock.home.joinBtn')}</button>
                  </div>
                </div>
              </div>
            </div>
            ${buildMobileTabbar('home')}
          </div>
        `;
      }
    } else if (mode === 'login') {
      html = `<div class="mk-shell">${buildLoginCard()}</div>`;
    } else if (mode === 'home') {
      html = `
        <div class="mk-shell">
          ${buildMockTopbar('home')}
          ${state.mock.inMeeting ? buildLiveBanner() : ''}
          <div class="mk-workspace">
            <div class="mk-home-main">
              <div class="mk-home-inner">
                <div class="mk-action-row">
                  <button type="button" class="mk-primary-btn" data-mk-nav="meeting">${mkSvg('video')} ${t('mock.home.startInstant')}</button>
                  <div class="mk-join-box">
                    <input type="text" readonly inputmode="numeric" maxlength="9" placeholder="${escapeAttr(t('mock.home.joinPlaceholder'))}">
                    <button type="button" class="mk-soft-pill-btn" data-mk-nav="meeting">${t('mock.home.joinBtn')}</button>
                  </div>
                </div>
                <div class="mk-sub-actions">
                  <button type="button" class="mk-plain-btn" data-mk-act="noop">${mkSvg('cal')} ${t('mock.home.scheduleBtn')}</button>
                  <button type="button" class="mk-plain-btn" data-mk-act="noop">${mkSvg('share')} ${t('mock.home.shareScreenBtn')}</button>
                  <span class="mk-fill"></span>
                  <button type="button" class="mk-text-link" data-mk-act="noop">${t('mock.home.allMeetings')} ${mkSvg('next')}</button>
                </div>
                <div class="mk-glass-card mk-upcoming-card">
                  <div class="mk-card-head">
                    <div class="mk-card-title-row"><b>${t('mock.home.upcomingTitle')}</b><span class="mk-count-pill">2</span></div>
                    <button type="button" class="mk-muted" style="font-size:11.5px;" data-mk-act="noop">${mkSvg('refresh')} ${t('mock.home.refresh')}</button>
                  </div>
                  <div class="mk-upcoming-body">
                    <div class="mk-date-heading">${t('mock.home.dateHeading')}</div>
                    ${['000000856','000000857'].map(id=>`
                      <button class="mk-meeting-row mk-live-item" data-mk-nav="meeting">
                        <time>13:03</time>
                        <span class="mk-meeting-meta">
                          <b>${t('mock.home.itemTitle')}</b>
                          <small>${t('mock.home.itemMeta').replace('000000839',id)}</small>
                        </span>
                        <span class="mk-live-tag">${t('preview.live')}</span>
                      </button>`).join('')}
                    <div class="mk-upcoming-air"></div>
                  </div>
                </div>
                <div class="mk-glass-card mk-dock-bar">
                  <span class="mk-muted">${t('mock.home.presetLabel')}</span>
                  <button type="button" class="mk-dock-chip ${state.mock.micOn ? 'on' : ''}" data-mk-act="toggleMic">${mkSvg(state.mock.micOn ? 'mic' : 'mute')} ${state.mock.micOn ? t('mock.home.micOn') : t('mock.home.micOff')}</button>
                  <button type="button" class="mk-dock-chip ${state.mock.camOn ? 'on' : ''}" data-mk-act="toggleCam">${mkSvg(state.mock.camOn ? 'video' : 'camOff')} ${state.mock.camOn ? t('mock.home.camOn') : t('mock.home.camOff')}</button>
                  <button type="button" class="mk-dock-chip ${state.mock.e2eeOn ? 'on' : ''}" data-mk-act="toggleE2ee">${mkSvg('lock')} ${state.mock.e2eeOn ? t('mock.home.encryptOn') : t('mock.home.encryptDemand')}</button>
                  <span class="mk-fill"></span>
                  <button type="button" class="mk-muted" style="font-size:11.5px;" data-mk-nav="settings">${t('mock.home.moreSettings')} ${mkSvg('next')}</button>
                </div>
              </div>
            </div>
            ${buildCopilotDrawer()}
          </div>
        </div>
      `;
    } else if (mode === 'contacts') {
      html = `
        <div class="mk-shell">
          ${buildMockTopbar('contacts')}
          ${state.mock.inMeeting ? buildLiveBanner() : ''}
          <div class="mk-workspace">
            ${buildContactsListHtml()}
            <div class="mk-contacts-canvas-area">
              <div class="mk-canvas-hint">${t('mock.contacts.emptyHint')}</div>
            </div>
            ${buildCopilotDrawer()}
          </div>
        </div>
      `;
    } else if (mode === 'settings') {
      html = `
        <div class="mk-shell">
          <div class="mk-settings-shell">
            <aside class="mk-settings-rail">
              <h3>${t('mock.settings.title')}</h3>
              <div class="mk-search-box">${mkSvg('search')}<input type="text" readonly placeholder="${escapeAttr(t('mock.settings.searchPlaceholder'))}"></div>
              <div class="mk-settings-group-lbl">${t('mock.settings.groupPrefs')}</div>
              <div class="mk-settings-nav-item active">${mkSvg('set')} ${t('mock.settings.navGeneral')}</div>
              <div class="mk-settings-nav-item">${mkSvg('video')} ${t('mock.settings.navVideo')}</div>
              <div class="mk-settings-nav-item">${mkSvg('mic')} ${t('mock.settings.navAudio')}</div>
              <div class="mk-settings-group-lbl">${t('mock.settings.groupAdv')}</div>
              <div class="mk-settings-nav-item">${mkSvg('shield')} ${t('mock.settings.navSecurity')}</div>
              <div class="mk-settings-nav-item">${mkSvg('ai')} ${t('mock.settings.navAi')}</div>
              <div class="mk-settings-nav-item">${mkSvg('info')} ${t('mock.settings.navAbout')}</div>
            </aside>
            <div class="mk-settings-pane">
              <div class="mk-settings-top">
                <span>${t('mock.settings.navGeneral')}</span>
                <button type="button" class="mk-icon-btn" data-mk-nav="home" aria-label="${escapeAttr(t('mock.login.closeAria'))}">×</button>
              </div>
              <div class="mk-settings-scroll">${buildSettingsCardsHtml()}</div>
            </div>
          </div>
        </div>
      `;
    } else if (mode === 'meeting') {
      html = `<div class="mk-shell">${buildMeetingShellHtml(false)}</div>`;
    }

    el.mockupContainer.insertAdjacentHTML('beforeend', html);
    if (mode==='controls') bindControlGallery(el.mockupContainer);
    if(mode==='settings'){
      el.mockupContainer.querySelectorAll('.mk-effect canvas').forEach(c=>pendingModes.add(c));
      applyMockupGlassVars();
    }
    const draftArea = el.mockupContainer.querySelector('[data-mk-draft]');
    if (draftArea) {
      draftArea.addEventListener('input', () => {
        state.mock.copilotDraft = draftArea.value;
      });
    }
  }

  // --- Layer List & Inspector Rendering ---
  // Immutable source blobs are shared between steps. Never retain decoded images or GPU resources.
  const undoLayers = [], redoLayers = [];
  let editSource = null, restoring = false;

  const historyPanel = document.getElementById('edit-history');
  const historySteps = document.getElementById('history-steps');
  const historyPosition = document.getElementById('history-position');
  const thumbnail = document.createElement('canvas');
  thumbnail.width = 144;
  thumbnail.height = 90;
  let currentStep = { action:'initial', date:Date.now() };
  let historyDirty = false, thumbnailTimer;

  function captureStep() {
    if (currentStep.image || !state.renderer) return;
    const ctx = thumbnail.getContext('2d');
    ctx.fillStyle = state.theme.background;
    ctx.fillRect(0, 0, thumbnail.width, thumbnail.height);
    const mode = Number(el.modeSelect.value);
    if (state.engineState !== 'unavailable') {
      state.renderer.drawThumbnail(thumbnail, null, mode, mode === 8 ? {
        background: state.theme.background, layers: state.theme.layers.map(l => motionEditor.sample(l))
      } : null);
      requestRender();
    }
    currentStep.image = thumbnail.toDataURL('image/webp', .8);
  }

  function renderHistory() {
    historyPosition.textContent = (undoLayers.length + 1) + ' / ' + (undoLayers.length + redoLayers.length + 1);
    if (!historyPanel.open) {
      historySteps.replaceChildren();
      return;
    }
    const focused = historySteps.contains(document.activeElement);
    const steps = [...undoLayers.map(s => s.step), currentStep, ...redoLayers.map(s => s.step).reverse()];
    const list = document.createDocumentFragment();
    for (let i = steps.length - 1; i >= 0; --i) {
      const step = steps[i], row = document.createElement('li');
      const button = document.createElement('button');
      button.type = 'button';
      button.dataset.index = i;
      button.tabIndex = step === currentStep ? 0 : -1;
      if (step === currentStep) button.setAttribute('aria-current','step');
      const image = document.createElement('img');
      image.alt = '';
      if (step.image) image.src = step.image;
      const info = document.createElement('span');
      const title = document.createElement('strong');
      title.textContent = t('history.' + step.action) + (step.detail ? ' · ' + step.detail : '');
      const time = document.createElement('time');
      const date = new Date(step.date);
      time.dateTime = date.toISOString();
      const status = i === undoLayers.length ? t('history.current') : i > undoLayers.length ? t('history.future') : '';
      const day = date.toDateString() === new Date().toDateString() ? '' : (date.getMonth()+1) + '/' + date.getDate() + ' ';
      time.textContent = [day + date.toTimeString().slice(0,8), status].filter(Boolean).join(' · ');
      button.title = title.textContent + ' · ' + date.toLocaleString(I18n.getLocale());
      info.append(title, time);
      button.append(image, info);
      row.append(button);
      list.append(row);
    }
    historySteps.replaceChildren(list);
    const active = historySteps.querySelector('[aria-current]');
    if (focused) active.focus({preventScroll:true});
    const y = active.getBoundingClientRect().top - historySteps.getBoundingClientRect().top;
    if (y < 0 || y + active.offsetHeight > historySteps.clientHeight) historySteps.scrollTop += y;
  }

  historyPanel.ontoggle = () => {
    if (historyPanel.open) captureStep();
    renderHistory();
  };
  historySteps.onkeydown = e => {
    if (e.altKey || e.ctrlKey || e.metaKey || e.shiftKey) return;
    const row = e.target.closest('li');
    if (!row) return;
    const next = {ArrowUp:row.previousElementSibling, ArrowDown:row.nextElementSibling,
      Home:historySteps.firstElementChild, End:historySteps.lastElementChild}[e.key];
    if (!next) return;
    e.preventDefault();
    next.querySelector('button').focus();
  };
  historySteps.onclick = e => {
    const button = e.target.closest('button[data-index]');
    if (button) jumpHistory(Number(button.dataset.index));
  };

  function syncHistoryButtons() {
    historySteps.setAttribute('aria-busy', String(restoring));
    renderHistory();
    el.undoLayer.disabled = restoring || !undoLayers.length;
    el.redoLayer.disabled = restoring || !redoLayers.length;
    el.undoLayer.title = t('layers.undo') + ' (Ctrl+Z) · ' + undoLayers.length;
    el.redoLayer.title = t('layers.redo') + ' (Ctrl+Shift+Z) · ' + redoLayers.length;
  }

  function documentSnapshot() {
    return { ...editorData(), step: currentStep, theme: JSON.stringify(state.theme), selected: state.selectedLayerIdx,
      mode: el.modeSelect.value, preset: state.activePreset, tone: state.tone, solo,
      blob: wallpaperBlob, name: state.wallpaperName, blur: state.bakeBlurPx,
      brightness: state.bakeBrightnessPct, intensity: Number(el.hudIntensity.value) };
  }

  function checkpoint(source = null, action = "edit", detail = "") {
    changed();
    refreshThumbs();
    historyDirty = true;
    clearTimeout(thumbnailTimer);
    thumbnailTimer = setTimeout(() => {
      captureStep();
      const img = historySteps.querySelector('[aria-current] img');
      if (img) img.src = currentStep.image;
    }, 180);
    if (source && source === editSource) {
      currentStep.image = '';
      return;
    }
    captureStep();
    editSource = source;
    redoLayers.length = 0;
    undoLayers.push(documentSnapshot());
    currentStep = {action, detail, date:Date.now()};
    const assets = new Set();
    let bytes = 0;
    for (let i = undoLayers.length - 1; i >= 0; i--) {
      const {blob} = undoLayers[i];
      if (blob && !assets.has(blob)) {
        assets.add(blob);
        bytes += blob.size;
      }
      if (undoLayers.length - i > 50 || (bytes > 32 * 1024 * 1024 && i < undoLayers.length - 1)) {
        undoLayers.splice(0, i + 1);
        break;
      }
    }
    syncHistoryButtons();
  }

  function stepHistory(redo) {
    return jumpHistory(undoLayers.length + (redo ? 1 : -1));
  }

  async function decodeWallpaper(blob) {
    if (!blob) return null;
    const url = URL.createObjectURL(blob);
    try {
      const image = new Image();
      image.src = url;
      await image.decode();
      return image;
    } finally { URL.revokeObjectURL(url); }
  }

  async function jumpHistory(index, saved = null) {
    if (restoring || index === undoLayers.length || state.draggingPt >= 0) return;
    const snapshot = saved || (index < undoLayers.length ? undoLayers[index] :
      redoLayers[undoLayers.length + redoLayers.length - index]);
    if (!snapshot) return;
    const revision = draftRevision, generation = state.themeGeneration;
    let image = state.wallpaperImage;
    if (snapshot.blob && snapshot.blob !== wallpaperBlob) {
      restoring = true;
      syncHistoryButtons();
      try {
        image = await decodeWallpaper(snapshot.blob);
      } catch {
        showToast(t('toast.wallpaperDecodeFail'));
        return;
      } finally {
        restoring = false;
        syncHistoryButtons();
      }
      if (generation !== state.themeGeneration || revision !== draftRevision) return;
    }
    // Move the cursor in one transaction, decoding only the destination wallpaper.
    if (saved) {
      checkpoint(null, 'restoreVersion', saved.label);
    } else {
      captureStep();
      const timeline = [...undoLayers, documentSnapshot(), ...redoLayers.slice().reverse()];
      undoLayers.splice(0, undoLayers.length, ...timeline.slice(0, index));
      redoLayers.splice(0, redoLayers.length, ...timeline.slice(index + 1).reverse());
      currentStep = snapshot.step;
    }
    historyDirty = true;
    state.themeGeneration++;
    state.theme = JSON.parse(snapshot.theme);
    state.selectedLayerIdx = snapshot.selected;
    solo = snapshot.solo;
    restoreEditor(saved ? structuredClone(snapshot) : snapshot);
    editSource = null;
    if (snapshot.blob !== wallpaperBlob) {
      wallpaperBlob = snapshot.blob;
      state.wallpaperName = snapshot.name;
      state.wallpaperImage = wallpaperBlob ? image : null;
      if (wallpaperBlob) state.renderer.setWallpaperFromSource(image);
      else state.renderer.clearWallpaper();
    }
    el.bakeBlur.value = state.bakeBlurPx = snapshot.blur;
    el.bakeBright.value = state.bakeBrightnessPct = snapshot.brightness;
    el.valBakeBlur.textContent = snapshot.blur + ' px';
    el.valBakeBright.textContent = snapshot.brightness + '%';
    if (snapshot.intensity != null) el.hudIntensity.value = snapshot.intensity;
    state.activePreset = snapshot.preset;
    el.modeSelect.value = snapshot.mode;
    setActiveTone(snapshot.tone, true);
    buildGlassControls();
    updatePresetChipStates();
    syncHistoryButtons();
    renderAll();
    refreshSolo();
    changed();
    return true;
  }

  function renderLayers() {
    applyMockupGlassVars();
    state.draggingPt = -1;
    renderLayerList();
    renderInspector();
    renderBezierOverlay();
    updateBudgetMeter();
  }

  function renderLayerList() {
    renderSelection();
    motionEditor.drawTracks();
    pendingThumbs.clear();
    const layers = state.theme.layers;
    el.layerCountPill.textContent = `${layers.length} / ${ZipBake.LIMITS.maxLayers}`;
    el.btnAddLayer.disabled = layers.length >= ZipBake.LIMITS.maxLayers;
    el.layerList.innerHTML = '';

    layers.forEach((layer, idx) => {
      const li = document.createElement('li');
      li.tabIndex = 0;
      li.className = 'layer-item' +
        (idx === state.selectedLayerIdx ? ' active' : '') +
        (layer.visible === false ? ' dimmed' : '');
      li.setAttribute('role', 'option');
      li.setAttribute('aria-selected', String(picked.has(layer)));
      li.classList.toggle('isolated', solo && !picked.has(layer));
      if (membership.has(layer)) li.dataset.group = membership.get(layer);

      const top = document.createElement('div');
      top.className = 'layer-item-top';

      const titleWrap = document.createElement('div');
      titleWrap.className = 'layer-item-title';
      const tag = document.createElement('span');
      if (membership.has(layer)) tag.dataset.group = membership.get(layer);
      tag.className = 'type-tag';
      tag.textContent = t(`layerType.${layer.type}`);
      const nameSpan = document.createElement('span');
      nameSpan.className = 'name-text';
      nameSpan.textContent = layer.title || `${t(`layerType.${layer.type}`)} #${idx + 1}`;
      titleWrap.append(tag, nameSpan);

      const countSpan = document.createElement('span');
      countSpan.className = 'mono';
      countSpan.style.fontSize = '11px';
      countSpan.textContent = layer.count > 0 ? t('layers.particleSuffix', { count: layer.count }) : '';
      const grip = document.createElement('span');
      grip.className = 'drag-grip' + (layer.locked ? ' locked' : '');
      grip.textContent = '⠿';
      grip.title = t('studio.drag');
      grip.setAttribute('aria-hidden', 'true');
      top.append(grip, layerThumb(layer), titleWrap, countSpan);

      const actions = document.createElement('div');
      actions.className = 'layer-item-actions';

      const leftBtns = document.createElement('div');
      leftBtns.className = 'layer-btns';

      function mkBtn(txt, title, active, handler) {
        const b = document.createElement('button');
        b.type = 'button';
        b.className = 'icon-btn' + (active ? ' on' : '');
        b.textContent = txt;
        b.title = title;
        b.setAttribute('aria-label', title);
        b.addEventListener('click', (e) => {
          e.stopPropagation();
          handler();
        });
        return b;
      }

      leftBtns.append(
        mkBtn('↑', t('layers.moveUp'), false, () => moveLayer(idx, -1)),
        mkBtn('↓', t('layers.moveDown'), false, () => moveLayer(idx, 1)),
        mkBtn('⧉', t('layers.duplicate'), false, () => duplicateLayer(idx)),
        mkBtn(layer.locked ? '🔒' : '🔓', t('layers.toggleLock'), layer.locked, () => toggleLayerLock(idx)),
        mkBtn(layer.visible !== false ? '👁' : '🚫', t('layers.toggleVisible'), layer.visible !== false, () => toggleLayerVisible(idx))
      );

      const delBtn = mkBtn('✕', t('layers.delete'), false, () => deleteLayer(idx));
      const [up, down, copy, , visibility] = leftBtns.children;
      up.disabled = !canMove(idx, idx - 1);
      down.disabled = !canMove(idx, idx + 1);
      copy.disabled = layers.length >= ZipBake.LIMITS.maxLayers;
      visibility.disabled = delBtn.disabled = !!layer.locked;
      actions.append(leftBtns, delBtn);

      li.append(top, actions);
      li.addEventListener('click', e => chooseLayer(idx,e));
      li.addEventListener('keydown', e => {
        if (e.target === li && (e.key === 'Enter' || e.key === ' ')) {
          e.preventDefault();
          chooseLayer(idx,e);
        }
      });
      el.layerList.appendChild(li);
    });
  }

  function renderInspector() {
    const layer = motionEditor.sample(currentLayer());
    motionEditor.rampView(currentLayer());
    updateCanvasLabel();
    el.btnExportLayer.disabled = !layer;
    if (!layer) {
      el.inspectorEmpty.hidden = false;
      el.inspectorBody.hidden = true;
      el.btnToggleLockInspector.disabled = true;
      el.inspectorTitle.textContent = t('inspector.heading');
      return;
    }

    el.inspectorEmpty.hidden = true;
    el.inspectorBody.hidden = false;
    el.btnToggleLockInspector.disabled = false;
    el.btnToggleLockInspector.textContent = layer.locked ? t('inspector.unlock') : t('inspector.lock');
    el.inspectorLockedBanner.hidden = !layer.locked;
    el.inspectorFieldset.disabled = !!layer.locked;
    el.inspectorTitle.textContent = t('inspector.headingIndex', { index: state.selectedLayerIdx + 1 });

    el.inpTitle.value = layer.title || '';
    el.inpType.value = layer.type;
    el.inpBlend.value = layer.blend || 'normal';
    el.inpVisible.checked = layer.visible !== false;

    const cs = (layer.colorStart || '#08172E').slice(0, 7);
    const ce = (layer.colorEnd || '#283363').slice(0, 7);
    el.inpCStart.value = /^#[0-9a-fA-F]{6}$/.test(cs) ? cs : '#08172E';
    el.inpCStartHex.value = layer.colorStart || '#08172E';
    el.inpCEnd.value = /^#[0-9a-fA-F]{6}$/.test(ce) ? ce : '#283363';
    el.inpCEndHex.value = layer.colorEnd || '#283363';

    el.inpOpacity.value = layer.opacity;
    el.valOpacity.textContent = Number(layer.opacity).toFixed(2);
    el.inpSpeed.value = layer.speed;
    el.valSpeed.textContent = Number(layer.speed).toFixed(2);
    el.inpAngle.value = layer.angle;
    el.valAngle.textContent = `${Math.round(layer.angle)}°`;
    el.inpScale.value = layer.scale;
    el.valScale.textContent = Number(layer.scale).toFixed(2);
    el.inpOx.value = layer.offsetX;
    el.valOx.textContent = Number(layer.offsetX).toFixed(2);
    el.inpOy.value = layer.offsetY;
    el.valOy.textContent = Number(layer.offsetY).toFixed(2);
    el.inpBlur.value = layer.blurAmount;
    el.valBlur.textContent = `${Number(layer.blurAmount).toFixed(1)} px`;

    el.inpShape.value = layer.shape || 'dot';
    el.inpMotion.value = layer.motion || 'float';
    const maxForLayer = Math.max(0, remainingParticleBudgetForIndex(state.selectedLayerIdx));
    el.inpCount.max = String(maxForLayer);
    el.inpCount.value = Math.min(layer.count || 0, maxForLayer);
    el.valCount.textContent = `${layer.count || 0}`;
    el.inpSize.value = layer.size;
    el.valSize.textContent = Number(layer.size).toFixed(1);
    el.inpGlow.value = layer.glow;
    el.valGlow.textContent = Number(layer.glow).toFixed(2);
    el.inpSpread.value = layer.spread;
    el.valSpread.textContent = Number(layer.spread).toFixed(2);
    el.inpDensity.value = layer.density;
    el.valDensity.textContent = Number(layer.density).toFixed(2);

    el.inpReaction.value = layer.reaction || 'repel';
    el.inpRebound.value = layer.reboundMs || 750;
    el.inpRadius.value = layer.radius;
    el.valRadius.textContent = `${Math.round(layer.radius)} px`;
    el.inpStrength.value = layer.strength;
    el.valStrength.textContent = Number(layer.strength).toFixed(2);

    const bp = layer.bezierPoints || ZipBake.LAYER_DEFAULTS.bezierPoints;
    el.bezierInputs.querySelectorAll('input[data-bp]').forEach((inp) => {
      const i = Number(inp.dataset.bp);
      inp.value = bp[i];
    });

    if (layer.type === 'image' && layer.assetPath) {
      el.assetPathRow.hidden = false;
      el.inpAssetPath.textContent = layer.assetPath;
    } else {
      el.assetPathRow.hidden = true;
    }

    updateInspectorSectionVisibility(layer);
  }

  function setInspectorGroupVisible(groupEl, visible) {
    if (!groupEl) return;
    groupEl.hidden = !visible;
    groupEl.style.display = visible ? 'flex' : '';
    if (visible) {
      groupEl.style.flexDirection = 'column';
      groupEl.style.gap = '8px';
    }
  }

  function updateInspectorSectionVisibility(layer) {
    if (!layer) return;
    const hideParticles = layer.type === 'gradient' || layer.type === 'image' || layer.type === 'contours';
    const showBezier = !!(
      layer.type === 'path'
      || layer.type === 'ribbon'
      || (layer.type === 'particles' && layer.motion === 'alongPath')
      || state.showBezierManual
    );
    setInspectorGroupVisible(el.inspectorParticlesGroup, !hideParticles);
    setInspectorGroupVisible(el.inspectorBezierGroup, showBezier);
  }

  function renderBezierOverlay() {
    const layer = motionEditor.sample(currentLayer());
    const relevant = layer && (layer.type === 'path' || (layer.type === 'particles' && layer.motion === 'alongPath'));
    const visible = !!layer && !!(state.showBezierManual || (Number(el.modeSelect.value) === 8 && state.overlay === 'none' && relevant));
    // SVG does not reflect the HTMLElement.hidden property.
    el.bezierOverlay.toggleAttribute('hidden', !visible);
    if (!visible) return;

    const bp = layer.bezierPoints || ZipBake.LAYER_DEFAULTS.bezierPoints;
    const [x0, y0, x1, y1, x2, y2, x3, y3] = bp;
    el.bezierCurve.setAttribute('d', `M ${x0} ${y0} C ${x1} ${y1}, ${x2} ${y2}, ${x3} ${y3}`);
    el.bezierTan1.setAttribute('x1', x0);
    el.bezierTan1.setAttribute('y1', y0);
    el.bezierTan1.setAttribute('x2', x1);
    el.bezierTan1.setAttribute('y2', y1);
    el.bezierTan2.setAttribute('x1', x3);
    el.bezierTan2.setAttribute('y1', y3);
    el.bezierTan2.setAttribute('x2', x2);
    el.bezierTan2.setAttribute('y2', y2);

    el.bezierOverlay.querySelectorAll('.bezier-handle').forEach((g) => {
      const pt = Number(g.dataset.pt);
      g.setAttribute('transform', `translate(${bp[pt * 2]}, ${bp[pt * 2 + 1]})`);
    });
  }

  function updateBudgetMeter() {
    const nLayers = state.theme.layers.length;
    const maxL = ZipBake.LIMITS.maxLayers;
    const totalP = totalAllocatedParticles();
    const maxDesk = ZipBake.LIMITS.maxParticlesDesktop;
    const maxMob = ZipBake.LIMITS.maxParticlesMobile;
    const diag = state.renderer ? state.renderer.getDiagnostics() : { fps: 60, wallpaperPixels: 0 };

    el.budgetFps.textContent = t('budget.fps', { fps: diag.fps || 0 });
    el.budgetLayersVal.textContent = `${nLayers} / ${maxL}`;
    setBar(el.budgetLayersBar, nLayers / maxL);

    el.budgetDeskVal.textContent = `${totalP} / ${maxDesk}`;
    setBar(el.budgetDeskBar, totalP / maxDesk);

    el.budgetMobVal.textContent = `${totalP} / ${maxMob}`;
    setBar(el.budgetMobBar, totalP / maxMob);

    const mp = diag.wallpaperPixels / 1000000.0;
    const maxMp = ZipBake.LIMITS.maxImagePixels / 1000000.0;
    el.budgetPxVal.textContent = `${mp.toFixed(2)} / ${maxMp.toFixed(2)} MP`;
    setBar(el.budgetPxBar, mp / maxMp);
  }

  function updateCanvasLabel() {
    const mode = el.modeSelect;
    const layer = currentLayer();
    document.getElementById('canvas-layer').textContent = mode.value === '8' && layer
      ? layer.title || t(`layerType.${layer.type}`)
      : mode.selectedOptions[0]?.textContent || '';
  }

  function setBar(barEl, ratio) {
    const pct = Math.min(100, Math.max(0, ratio * 100));
    barEl.style.width = `${pct.toFixed(1)}%`;
    barEl.classList.remove('warn', 'danger');
    if (ratio > 1.0) barEl.classList.add('danger');
    else if (ratio >= 0.8) barEl.classList.add('warn');
  }

  function renderMetadataInputs() {
    el.metaName.value = state.theme.name || '';
    el.metaId.value = state.theme.id || '';
    el.metaAuthor.value = state.theme.author || '';
    el.metaTonePolicy.value = state.theme.tonePolicy || 'auto';
    const bgHex = (state.theme.background || '#051326').slice(0, 7);
    el.metaBgColor.value = /^#[0-9a-fA-F]{6}$/.test(bgHex) ? bgHex : '#051326';
    el.metaBgHex.value = state.theme.background || '#051326';

    const lum = state.theme.luminance;
    if (lum && lum.meanLuma >= 0) {
      el.lumMean.textContent = lum.meanLuma.toFixed(3);
      el.lumVar.textContent = lum.variance.toFixed(3);
      el.lumScrim.textContent = lum.recommendedMinScrim.toFixed(3);
    } else {
      el.lumMean.textContent = '—';
      el.lumVar.textContent = '—';
      el.lumScrim.textContent = '—';
    }
  }

  function renderAll() {
    if (!baseline || baselineAsset !== wallpaperBlob) pinBackground();
    syncThemeToRenderer();
    renderMetadataInputs();
    updateWallpaperDropLabel();
    renderLayerList();
    renderInspector();
    renderBezierOverlay();
    renderMockupOverlay();
    updateBudgetMeter();
    updateEngineBadge();
    requestRender();
  }

  // --- Layer Operations ---
  function addLayer(type, overrides = {}) {
    if (state.theme.layers.length >= ZipBake.LIMITS.maxLayers) {
      showToast(t('toast.maxLayers', { max: ZipBake.LIMITS.maxLayers }));
      return false;
    }
    const remaining = remainingParticleBudgetForIndex(-1);
    const layer = ZipBake.createDefaultLayer(type, overrides);
    if (layer.count > remaining) layer.count = remaining;
    checkpoint(null, 'add', layer.title || t('layerType.' + layer.type));
    state.theme.layers.push(layer);
    state.selectedLayerIdx = state.theme.layers.length - 1;
    ensureCustomModeForLayerEdits();
    renderLayers();
    return true;
  }

  function moveLayer(idx, delta) {
    const next = idx + delta;
    const sorted = reordered(idx, next);
    if (!sorted) return;
    const arr = state.theme.layers;
    const selected = currentLayer();
    checkpoint(null, 'move');
    arr.splice(0, arr.length, ...sorted);
    state.selectedLayerIdx = arr.indexOf(selected);
    ensureCustomModeForLayerEdits();
    renderLayers();
  }

  function duplicateLayer(idx) {
    if (state.theme.layers.length >= ZipBake.LIMITS.maxLayers) {
      showToast(t('toast.maxDuplicate', { max: ZipBake.LIMITS.maxLayers }));
      return;
    }
    const src = state.theme.layers[idx];
    const copy = JSON.parse(JSON.stringify(src));
    motionEditor.duplicate(src,copy);
    copy.title = (copy.title || t(`layerType.${copy.type}`)) + t('layers.copySuffix');
    copy.locked = false;
    const rem = remainingParticleBudgetForIndex(-1);
    copy.count = Math.min(copy.count || 0, rem);
    checkpoint(null, 'copy', src.title);
    state.theme.layers.splice(idx + 1, 0, copy);
    state.selectedLayerIdx = idx + 1;
    ensureCustomModeForLayerEdits();
    renderLayers();
  }

  function toggleLayerLock(idx) {
    checkpoint(null, 'lock');
    state.theme.layers[idx].locked = !state.theme.layers[idx].locked;
    renderLayers();
  }

  function toggleLayerVisible(idx) {
    if (state.theme.layers[idx].locked) return;
    checkpoint(null, 'visibility');
    state.theme.layers[idx].visible = state.theme.layers[idx].visible === false;
    ensureCustomModeForLayerEdits();
    renderLayers();
  }

  function deleteLayer(idx) {
    if (state.theme.layers[idx].locked) return;
    checkpoint(null, 'delete');
    state.theme.layers.splice(idx, 1);
    if (idx === state.selectedLayerIdx && state.theme.layers.some(l => picked.has(l))) {
      state.selectedLayerIdx = state.theme.layers.findIndex(l => picked.has(l));
    } else if (idx < state.selectedLayerIdx) state.selectedLayerIdx--;
    ensureCustomModeForLayerEdits();
    if (state.selectedLayerIdx >= state.theme.layers.length) {
      state.selectedLayerIdx = state.theme.layers.length - 1;
    }
    renderLayers();
  }

  // --- Wallpaper Handling & Preview Luminance ---
  function updatePreviewLuminanceFromImage(img) {
    const tmpSize = ZipBake.boundedScaledSize(
      img.naturalWidth || img.width,
      img.naturalHeight || img.height,
      256,
      256,
      256 * 256
    );
    const c = document.createElement('canvas');
    c.width = tmpSize.width;
    c.height = tmpSize.height;
    const ctx = c.getContext('2d');
    ctx.drawImage(img, 0, 0, tmpSize.width, tmpSize.height);
    let data = ctx.getImageData(0, 0, tmpSize.width, tmpSize.height);
    if (state.bakeBrightnessPct !== 100) {
      ZipBake.applyBrightnessRgba(data.data, state.bakeBrightnessPct);
    }
    if (state.bakeBlurPx > 0) {
      ZipBake.blur3PassRgba(data.data, tmpSize.width, tmpSize.height, Math.min(8, Math.round(state.bakeBlurPx / 3)));
    }
    state.theme.luminance = ZipBake.computeLuminanceStatsRgba(data.data, tmpSize.width, tmpSize.height);
    data = null;
    c.width = 0;
    c.height = 0;
  }

  function loadWallpaperFile(file) {
    if (!file) return;
    draftRevision++;
    const gen = ++state.themeGeneration;
    state.wallpaperLoadingCount += 1;
    updateExportButtonState();
    const url = URL.createObjectURL(file);
    const img = new Image();
    img.onload = () => {
      URL.revokeObjectURL(url);
      state.wallpaperLoadingCount = Math.max(0, state.wallpaperLoadingCount - 1);
      updateExportButtonState();
      if (gen !== state.themeGeneration) return;
      checkpoint(null, 'wallpaper', file.name);
      wallpaperBlob = file;
      changed();
      state.wallpaperImage = img;
      state.wallpaperName = file.name || 'wallpaper';
      state.renderer.setWallpaperFromSource(img);
      updatePreviewLuminanceFromImage(img);

      // Ensure an image layer exists
      let imgLayerIdx = state.theme.layers.findIndex((l) => l.type === 'image');
      if (imgLayerIdx === -1) {
        if (state.theme.layers.length < ZipBake.LIMITS.maxLayers) {
          const insertIdx = state.theme.layers.length > 0 && state.theme.layers[0].type === 'gradient' ? 1 : 0;
          state.theme.layers.splice(
            insertIdx,
            0,
            ZipBake.createDefaultLayer('image', {
              title: t('defaultTheme.wallpaperTitle'),
              assetPath: 'assets/bg_desktop.webp',
              blurAmount: state.bakeBlurPx,
              opacity: 1.0,
              count: 0,
            })
          );
          imgLayerIdx = insertIdx;
        } else {
          showToast(t('toast.wallpaperLayerFull', { max: ZipBake.LIMITS.maxLayers }));
        }
      } else {
        state.theme.layers[imgLayerIdx].assetPath = 'assets/bg_desktop.webp';
        state.theme.layers[imgLayerIdx].blurAmount = state.bakeBlurPx;
      }
      if (imgLayerIdx >= 0) state.selectedLayerIdx = imgLayerIdx;

      ensureCustomModeForLayerEdits();
      renderAll();
      showToast(t('toast.wallpaperLoaded'));
    };
    img.onerror = () => {
      URL.revokeObjectURL(url);
      state.wallpaperLoadingCount = Math.max(0, state.wallpaperLoadingCount - 1);
      updateExportButtonState();
      if (gen !== state.themeGeneration) return;
      showToast(t('toast.wallpaperDecodeFail'));
    };
    img.src = url;
  }

  function clearWallpaper() {
    changed();
    state.themeGeneration += 1;
    wallpaperBlob = null;
    state.wallpaperImage = null;
    state.wallpaperName = '';
    if (state.renderer) state.renderer.clearWallpaper();
    state.theme.luminance = { meanLuma: -1, variance: 0, recommendedMinScrim: 0 };
    state.theme.layers.forEach((l) => {
      if (l.type === 'image') l.assetPath = '';
    });
    renderAll();
  }

  // --- WASM Validation Helper (if cohavora_effects.wasm is compiled) ---
  function validateWithWasmIfPresent(kind, payload) {
    const mod = state.renderer && state.renderer.wasmModule;
    if (!mod) return { checked: false, ok: true, message: t('modal.validatorStandalone') };

    const errCap = 256;
    const errPtr = mod._malloc(errCap);
    try {
      if (kind === 'shareCode') {
        const len = mod.lengthBytesUTF8(payload) + 1;
        const ptr = mod._malloc(len);
        mod.stringToUTF8(payload, ptr, len);
        const rc = mod._cohavora_fx_validate_share_code(ptr, errPtr, errCap);
        mod._free(ptr);
        const err = mod.UTF8ToString(errPtr);
        return { checked: true, ok: rc === 1, message: rc === 1 ? t('modal.validatorWasmSharePass') : err };
      }
      if (kind === 'zip') {
        const ptr = mod._malloc(payload.length);
        mod.HEAPU8.set(payload, ptr);
        const rc = mod._cohavora_fx_validate_zip(ptr, payload.length, errPtr, errCap);
        mod._free(ptr);
        const err = mod.UTF8ToString(errPtr);
        return { checked: true, ok: rc === 1, message: rc === 1 ? t('modal.validatorWasmZipPass') : err };
      }
    } finally {
      mod._free(errPtr);
    }
    return { checked: false, ok: true, message: '' };
  }

  // --- Modal Helpers ---
  function openModal(title, bodyEl, footerButtons) {
    el.modalTitle.textContent = title;
    el.modalBody.innerHTML = '';
    el.modalBody.appendChild(bodyEl);
    el.modalFooter.innerHTML = '';
    footerButtons.forEach((b) => el.modalFooter.appendChild(b));
    el.modalBackdrop.hidden = false;
  }

  function closeModal() {
    el.modalBackdrop.hidden = true;
  }

  function downloadBlob(bytes, filename, mime) {
    const blob = new Blob([bytes], { type: mime });
    const url = URL.createObjectURL(blob);
    const a = document.createElement('a');
    a.href = url;
    a.download = filename;
    document.body.appendChild(a);
    a.click();
    a.remove();
    setTimeout(() => URL.revokeObjectURL(url), 1000);
  }

  function createInfoRow(labelText, valueText) {
    const row = document.createElement('div');
    const strong = document.createElement('strong');
    strong.textContent = labelText + ' ';
    row.append(strong, document.createTextNode(valueText));
    return row;
  }

  function versionTheme(snapshot) {
    const theme = JSON.parse(snapshot.theme);
    motionEditor.attachMotion(theme.layers, snapshot);
    return theme;
  }

  async function buildThemePackage(snapshot = null) {
    const source = snapshot ? versionTheme(snapshot) : state.theme;
    const exportLayers = motionEditor.prepareExport(source.layers);
    if (!exportLayers) return;
    const themeCopy = structuredClone(source);
    themeCopy.layers = exportLayers;
    const tl = motionEditor.exportTimeline(source.layers, snapshot);
    if (tl) themeCopy.timeline = tl;
    else delete themeCopy.timeline;
    const blur = snapshot?.blur ?? state.bakeBlurPx;
    const brightness = snapshot?.brightness ?? state.bakeBrightnessPct;
    const image = snapshot ? await decodeWallpaper(snapshot.blob) : state.wallpaperImage;
    const assets = {};
    let bakeNote = t('modal.bakeProcedural');
    const hasImageLayer = Array.isArray(themeCopy.layers) && themeCopy.layers.some((l) => l && l.type === 'image');

    if (image && hasImageLayer) {
      showToast(t('toast.bakingAssets'), 4000);
      const baked = await ZipBake.bakeWallpaperAssets(image, {
        blurRadiusPx: blur,
        brightnessPercent: brightness,
      });
      assets.bgDesktopWebp = baked.bgDesktopWebp;
      assets.bgMobileWebp = baked.bgMobileWebp;
      assets.posterWebp = baked.posterWebp;
      themeCopy.luminance = baked.luminance;
      bakeNote = t('modal.bakeDetail', {
        dw: baked.desktopWidth,
        dh: baked.desktopHeight,
        dkb: (baked.bgDesktopWebp.length / 1024).toFixed(1),
        mw: baked.mobileWidth,
        mh: baked.mobileHeight,
        mkb: (baked.bgMobileWebp.length / 1024).toFixed(1),
        pw: baked.posterWidth,
        ph: baked.posterHeight,
        pkb: (baked.posterWebp.length / 1024).toFixed(1),
      });
    } else {
      // Ensure image layers don't dangle missing assetPath when no wallpaper is attached
      themeCopy.layers.forEach((l) => {
        if (l.type === 'image') l.assetPath = '';
      });
    }

    const built = ZipBake.buildCohathemeZip(themeCopy, assets);
    if (!built.ok) {
      throw new Error(t('toast.exportFail', { code: built.errorCode, message: built.safeMessage }));
    }

    const wasmRes = validateWithWasmIfPresent('zip', built.zipBytes);
    if (wasmRes.checked && !wasmRes.ok) {
      throw new Error(t('toast.wasmFail', { message: wasmRes.message }));
    }
    return {built, wasmRes, bakeNote};
  }

  async function handleExportZip() {
    if (state.wallpaperLoadingCount > 0) return;
    try {
      const result = await buildThemePackage();
      if (!result) return;
      const {built, wasmRes, bakeNote} = result;
      const wrap = document.createElement('div');
      wrap.style.display = 'flex';
      wrap.style.flexDirection = 'column';
      wrap.style.gap = '8px';
      const info = document.createElement('div');
      if (el.modeSelect.value !== '8') info.append(createInfoRow(t('preview.custom'), t('preview.exportHint')));
      info.append(
        createInfoRow(t('modal.archiveSize'), t('modal.archiveSizeValue', { kb: (built.zipBytes.length / 1024).toFixed(2) })),
        createInfoRow(t('modal.bakeStatus'), bakeNote),
        createInfoRow(t('modal.validator'), wasmRes.message)
      );
      const ta = document.createElement('textarea');
      ta.className = 'modal-textarea';
      ta.readOnly = true;
      ta.value = JSON.stringify(JSON.parse(built.themeJson), null, 2);
      wrap.append(info, ta);

      const btnDl = document.createElement('button');
      btnDl.type = 'button';
      btnDl.className = 'btn btn-primary';
      btnDl.textContent = t('modal.downloadBtn');
      btnDl.addEventListener('click', () => {
        const slug = (state.theme.id || 'custom-theme').replace(/[^a-zA-Z0-9_-]+/g, '-');
        downloadBlob(built.zipBytes, `${slug}.cohatheme`, 'application/zip');
        showToast(t('toast.downloaded', { filename: `${slug}.cohatheme` }));
      });

      const btnClose = document.createElement('button');
      btnClose.type = 'button';
      btnClose.className = 'btn btn-secondary';
      btnClose.textContent = t('modal.closeBtn');
      btnClose.addEventListener('click', closeModal);

      openModal(t('modal.exportTitle'), wrap, [btnClose, btnDl]);
    } catch (err) {
      showToast(t('toast.exportErr', { message: err.message || err }), 4500);
    }
  }

  function handleExportShareCode() {
    const exportLayers = motionEditor.prepareExport(state.theme.layers);
    if (!exportLayers) return;
    const themeCopy = structuredClone(state.theme);
    themeCopy.layers = exportLayers;
    const tl = motionEditor.exportTimeline(state.theme.layers);
    if (tl) themeCopy.timeline = tl;
    else delete themeCopy.timeline;
    themeCopy.layers.forEach((l) => {
      if (l.assetPath) l.assetPath = '';
    });
    const res = ZipBake.encodeShareCode(themeCopy);
    if (!res.ok) {
      showToast(t('toast.shareFail', { code: res.errorCode, message: res.safeMessage }), 4000);
      return;
    }
    const wasmRes = validateWithWasmIfPresent('shareCode', res.code);
    if (wasmRes.checked && !wasmRes.ok) {
      showToast(t('toast.wasmShareFail', { message: wasmRes.message }), 4000);
      return;
    }

    const wrap = document.createElement('div');
    wrap.style.display = 'flex';
    wrap.style.flexDirection = 'column';
    wrap.style.gap = '8px';
    const info = document.createElement('div');
    const note = document.createElement('div');
    note.className = 'mock-muted';
    note.textContent = t('modal.shareNote');
    if (el.modeSelect.value !== '8') info.append(createInfoRow(t('preview.custom'), t('preview.exportHint')));
    info.append(
      createInfoRow(t('modal.shareLen'), t('modal.shareLenValue', { len: res.code.length, max: ZipBake.LIMITS.maxShareCodeChars })),
      createInfoRow(t('modal.validator'), wasmRes.message),
      note
    );
    const ta = document.createElement('textarea');
    ta.className = 'modal-textarea';
    ta.readOnly = true;
    ta.value = res.code;
    wrap.append(info, ta);

    const btnCopy = document.createElement('button');
    btnCopy.type = 'button';
    btnCopy.className = 'btn btn-primary';
    btnCopy.textContent = t('modal.copyBtn');
    btnCopy.addEventListener('click', async () => {
      try {
        await navigator.clipboard.writeText(res.code);
        showToast(t('toast.copiedShare'));
      } catch (_) {
        ta.select();
        document.execCommand('copy');
        showToast(t('toast.copiedShareShort'));
      }
    });

    const btnClose = document.createElement('button');
    btnClose.type = 'button';
    btnClose.className = 'btn btn-secondary';
    btnClose.textContent = t('modal.closeBtn');
    btnClose.addEventListener('click', closeModal);

    openModal(t('modal.shareTitle'), wrap, [btnClose, btnCopy]);
  }

  function handleOpenImportModal() {
    const wrap = document.createElement('div');
    wrap.style.display = 'flex';
    wrap.style.flexDirection = 'column';
    wrap.style.gap = '10px';

    const fileInp = document.createElement('input');
    fileInp.type = 'file';
    fileInp.accept = '.cohatheme,.zip,.json';

    const ta = document.createElement('textarea');
    ta.className = 'modal-textarea';
    ta.placeholder = t('modal.importPlaceholder');

    fileInp.addEventListener('change', async () => {
      const f = fileInp.files && fileInp.files[0];
      if (!f) return;
      const buf = new Uint8Array(await f.arrayBuffer());
      if (f.name.endsWith('.json')) {
        ta.value = new TextDecoder().decode(buf);
        return;
      }
      const parsed = ZipBake.parseCohathemeZip(buf);
      if (!parsed.ok) {
        showToast(t('toast.importZipFail', { code: parsed.errorCode, message: parsed.safeMessage }), 4000);
        return;
      }
      applyImportedTheme(parsed.theme, parsed.assets);
      closeModal();
      showToast(t('toast.importedZip', { name: parsed.theme.name || parsed.theme.id || t('defaultTheme.importedName') }));
    });

    wrap.append(fileInp, ta);

    const btnApply = document.createElement('button');
    btnApply.type = 'button';
    btnApply.className = 'btn btn-primary';
    btnApply.textContent = t('modal.importTextBtn');
    btnApply.addEventListener('click', () => {
      const txt = ta.value.trim();
      if (!txt) return;
      let res;
      if (txt.startsWith('cohatheme1:')) {
        res = ZipBake.decodeShareCode(txt);
      } else {
        try {
          res = ZipBake.validateAndNormalizeTheme(JSON.parse(txt));
        } catch (_) {
          showToast(t('toast.invalidJson'));
          return;
        }
      }
      if (!res.ok) {
        showToast(t('toast.importFail', { code: res.errorCode, message: res.safeMessage }), 4000);
        return;
      }
      applyImportedTheme(res.theme, null);
      closeModal();
      showToast(t('toast.importedTheme', { name: res.theme.name || res.theme.id || t('defaultTheme.importedName') }));
    });

    const btnClose = document.createElement('button');
    btnClose.type = 'button';
    btnClose.className = 'btn btn-secondary';
    btnClose.textContent = t('modal.cancelBtn');
    btnClose.addEventListener('click', closeModal);

    openModal(t('modal.importTitle'), wrap, [btnClose, btnApply]);
  }

  function applyImportedTheme(themeObj, assets) {
    checkpoint(null, 'import', themeObj.name);
    const gen = ++state.themeGeneration;
    changed();
    solo = false;
    motionEditor.restore();
    state.theme = Object.assign({
      version: 1,
      id: 'imported-theme',
      name: t('defaultTheme.importedName'),
      author: '',
      tonePolicy: 'auto',
      background: '#051326',
      glass: {},
      luminance: { meanLuma: -1, variance: 0, recommendedMinScrim: 0 },
      layers: [],
    }, themeObj);
    if (!state.theme.luminance) {
      state.theme.luminance = { meanLuma: -1, variance: 0, recommendedMinScrim: 0 };
    }
    motionEditor.restoreFromTheme(state.theme);
    baseline = null;
    state.selectedLayerIdx = state.theme.layers.length > 0 ? 0 : -1;
    el.modeSelect.value = '8';
    buildGlassControls();

    // Always detach any previous wallpaper atomically before decoding a new asset.
    wallpaperBlob = null;
    state.wallpaperImage = null;
    state.wallpaperName = '';
    if (state.renderer) state.renderer.clearWallpaper();

    if (assets && assets.bgDesktopWebp) {
      state.wallpaperLoadingCount += 1;
      updateExportButtonState();
      const blob = new Blob([assets.bgDesktopWebp], { type: 'image/webp' });
      const url = URL.createObjectURL(blob);
      const img = new Image();
      img.onload = () => {
        URL.revokeObjectURL(url);
        state.wallpaperLoadingCount = Math.max(0, state.wallpaperLoadingCount - 1);
        updateExportButtonState();
        if (gen !== state.themeGeneration) return;
        wallpaperBlob = blob;
        changed();
        state.wallpaperImage = img;
        state.wallpaperName = 'assets/bg_desktop.webp';
        state.renderer.setWallpaperFromSource(img);
        renderAll();
      };
      img.onerror = () => {
        URL.revokeObjectURL(url);
        state.wallpaperLoadingCount = Math.max(0, state.wallpaperLoadingCount - 1);
        updateExportButtonState();
        if (gen !== state.themeGeneration) return;
        changed();
        wallpaperBlob = null;
        state.wallpaperImage = null;
        state.wallpaperName = '';
        if (state.renderer) state.renderer.clearWallpaper();
        state.theme.layers.forEach((l) => {
          if (l && l.type === 'image') l.assetPath = '';
        });
        renderAll();
      };
      img.src = url;
    } else {
      clearWallpaper();
    }
    renderAll();
  }

  // --- Event Binding ---
  function bindEvents() {
    el.langSelect.addEventListener('change', () => {
      I18n.setPreference(el.langSelect.value);
    });

    function chooseMode(value){
      el.modeSelect.value=String(value);
      el.modeSelect.dispatchEvent(new Event('change',{bubbles:true}));
    }
    byId('preview-aurora').onclick=()=>chooseMode(4);
    byId('preview-custom').onclick=()=>chooseMode(8);
    document.addEventListener('input',e=>{
      if(!e.target.matches('.panel-alpha input'))return;
      panelOpacity.value=e.target.value;
      applyMockupGlassVars();
      changed();
    });
    el.modeSelect.addEventListener('change', () => {
      if (solo) {
        solo = false;
        renderLayerList();
      }
      let modeVal = Number(el.modeSelect.value);
      if (modeVal === 2) {
        modeVal = 1;
        el.modeSelect.value = '1';
      }
      state.renderer.mode = modeVal;
      changed();
      updateCanvasLabel();
      if(state.overlay==='settings')renderMockupOverlay();
      else applyMockupGlassVars();
      renderBezierOverlay();
    });

    if (el.btnToggleLeft && el.workspace) {
      el.btnToggleLeft.addEventListener('click', () => {
        state.leftCollapsed = !state.leftCollapsed;
        el.workspace.classList.toggle('collapse-left', state.leftCollapsed);
        el.btnToggleLeft.setAttribute('aria-pressed', state.leftCollapsed ? 'false' : 'true');
      });
    }

    if (el.btnToggleRight && el.workspace) {
      el.btnToggleRight.addEventListener('click', () => {
        state.rightCollapsed = !state.rightCollapsed;
        el.workspace.classList.toggle('collapse-right', state.rightCollapsed);
        el.btnToggleRight.setAttribute('aria-pressed', state.rightCollapsed ? 'false' : 'true');
      });
    }

    document.querySelectorAll('[data-tone-btn]').forEach((btn) => {
      btn.addEventListener('click', () => {
        setActiveTone(btn.dataset.toneBtn);
      });
    });

    el.overlaySelect.addEventListener('change', () => {
      state.overlay = el.overlaySelect.value;
      renderMockupOverlay();
      renderBezierOverlay();
    });

    document.querySelectorAll('[data-device-btn]').forEach((btn) => {
      btn.addEventListener('click', () => {
        state.mobile = btn.dataset.deviceBtn === 'mobile';
        document.querySelectorAll('[data-device-btn]').forEach((b) => {
          b.classList.toggle('active', b === btn);
        });
        el.stageFrame.classList.toggle('mobile-preview', state.mobile);
        syncThemeToRenderer();
        renderMockupOverlay();
        updateBudgetMeter();
      });
    });

    // Interactive Mockup Overlay Delegation
    el.mockupContainer.addEventListener('click', (e) => {
      const forward=e.target.closest('[data-forward]');
      if(forward){byId(forward.dataset.forward).click();return}
      const card=e.target.closest('[data-effect]');
      if(card){
        const id=card.dataset.effect;
        chooseMode(id);
        el.mockupContainer.querySelector(`[data-effect="${id}"]`)?.focus();
        return;
      }
      const navTarget = e.target.closest('[data-mk-nav]');
      if (navTarget) {
        if(navTarget.classList.contains('mk-leave-btn'))state.mock.inMeeting=false;
        setActiveOverlay(navTarget.dataset.mkNav);
        return;
      }
      const loginTab = e.target.closest('[data-mk-login-tab]');
      if (loginTab) {
        state.mock.loginTab = Number(loginTab.dataset.mkLoginTab);
        state.mock.loginShowPw = false;
        renderMockupOverlay();
        return;
      }
      const cTab = e.target.closest('[data-mk-ctab]');
      if (cTab) {
        state.mock.contactsTab = Number(cTab.dataset.mkCtab);
        renderMockupOverlay();
        return;
      }
      const toneTarget = e.target.closest('[data-mk-tone]');
      if (toneTarget) {
        changed();
        const chosen = toneTarget.dataset.mkTone;
        if (chosen === 'system') {
          const prefersDark = window.matchMedia && window.matchMedia('(prefers-color-scheme: dark)').matches;
          setActiveTone(prefersDark ? 'dark' : 'light');
        } else {
          setActiveTone(chosen);
        }
        return;
      }
      const sideTarget = e.target.closest('[data-mk-side]');
      if (sideTarget) {
        const nextSide = sideTarget.dataset.mkSide;
        state.mock.meetingSide = (!nextSide || state.mock.meetingSide === nextSide) ? '' : nextSide;
        renderMockupOverlay();
        return;
      }
      const actTarget = e.target.closest('[data-mk-act]');
      if (actTarget) {
        const act = actTarget.dataset.mkAct;
        if (act === 'toggleCopilot') state.mock.copilotOpen = !state.mock.copilotOpen;
        else if (act === 'togglePw') state.mock.loginShowPw = !state.mock.loginShowPw;
        else if (act === 'toggleServer') state.mock.loginServerOpen = !state.mock.loginServerOpen;
        else if (act === 'toggleMic') state.mock.micOn = !state.mock.micOn;
        else if (act === 'toggleCam') state.mock.camOn = !state.mock.camOn;
        else if (act === 'toggleE2ee') state.mock.e2eeOn = !state.mock.e2eeOn;
        else if (act === 'toggleGrid') state.mock.meetingMulti = !state.mock.meetingMulti;
        else return;
        renderMockupOverlay();
      }
    });

    el.mockupContainer.addEventListener('change', (e) => {
      if(e.target.matches('[data-effect-select]')){
        chooseMode(e.target.value);
        el.mockupContainer.querySelector('[data-effect-select]')?.focus();
        return;
      }
      const pref = e.target && e.target.dataset && e.target.dataset.mkPref;
      if(e.target.matches('[data-client-lang]')){
        el.langSelect.value=e.target.value;
        el.langSelect.dispatchEvent(new Event('change'));
        el.mockupContainer.querySelector('[data-client-lang]')?.focus();
      }
      if(pref==='motion'){state.mock.meetingEffects=e.target.checked;changed()}
      if (pref === 'cam') state.mock.camOn = e.target.checked;
      else if (pref === 'mic') state.mock.micOn = e.target.checked;
    });

    el.hudIntensity.addEventListener('input', syncThemeToRenderer);
    el.hudReach.addEventListener('input', syncThemeToRenderer);
    el.hudShowBezier.addEventListener('change', () => {
      state.showBezierManual = el.hudShowBezier.checked;
      updateInspectorSectionVisibility(currentLayer());
      renderBezierOverlay();
    });

    // Metadata
    for (const [field, action] of [[el.metaName,'name'], [el.metaAuthor,'author'], [el.metaId,'id'],
                                   [el.metaBgColor,'background'], [el.bakeBlur,'blur'], [el.bakeBright,'brightness']]) {
      field.addEventListener('input', () => checkpoint(field, action));
    }
    document.addEventListener('change', () => { editSource = null; });
    document.addEventListener('focusout', () => { editSource = null; });
    el.metaName.addEventListener('input', () => { state.theme.name = el.metaName.value; });
    el.metaId.addEventListener('input', () => { state.theme.id = el.metaId.value; });
    el.metaAuthor.addEventListener('input', () => { state.theme.author = el.metaAuthor.value; });
    el.metaTonePolicy.addEventListener('change', () => {
      checkpoint(null, 'policy');
      state.theme.tonePolicy = el.metaTonePolicy.value;
      renderMockupOverlay();
    });
    el.metaBgColor.addEventListener('input', () => {
      state.theme.background = el.metaBgColor.value.toUpperCase();
      refreshSolo();
      el.metaBgHex.value = state.theme.background;
      ensureCustomModeForLayerEdits();
      applyMockupGlassVars();
    });
    el.metaBgHex.addEventListener('change', () => {
      refreshThumbs();
      const norm = ZipBake.parseColorArgb(el.metaBgHex.value);
      if (norm !== null) {
        checkpoint(null, 'background');
        state.theme.background = ZipBake.formatHexColor(norm);
        refreshSolo();
        el.metaBgColor.value = state.theme.background.slice(0, 7);
        el.metaBgHex.value = state.theme.background;
        ensureCustomModeForLayerEdits();
        applyMockupGlassVars();
      }
    });

    document.getElementById('btn-reset-theme').addEventListener('click', () => {
      checkpoint(null, 'reset');
      solo = false;
      state.theme = createDefaultThemeState();
      motionEditor.restore();
      state.activePreset = '';
      state.selectedLayerIdx = 0;
      clearWallpaper();
      buildGlassControls();
      el.modeSelect.value = '8';
      updatePresetChipStates();
      renderAll();
      showToast(t('toast.resetTheme'));
    });

    // Wallpaper dropzone & bake sliders
    el.dropzone.addEventListener('click', () => el.wallpaperInput.click());
    el.dropzone.addEventListener('keydown', (e) => {
      if (e.key === 'Enter' || e.key === ' ') {
        e.preventDefault();
        el.wallpaperInput.click();
      }
    });
    el.dropzone.addEventListener('dragover', (e) => {
      e.preventDefault();
      el.dropzone.classList.add('dragover');
    });
    el.dropzone.addEventListener('dragleave', () => el.dropzone.classList.remove('dragover'));
    el.dropzone.addEventListener('drop', (e) => {
      e.preventDefault();
      el.dropzone.classList.remove('dragover');
      const f = e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0];
      if (f) loadWallpaperFile(f);
    });
    el.wallpaperInput.addEventListener('change', () => {
      const f = el.wallpaperInput.files && el.wallpaperInput.files[0];
      if (f) loadWallpaperFile(f);
      el.wallpaperInput.value = '';
    });
    el.btnClearWallpaper.addEventListener('click', () => { checkpoint(null, 'remove'); clearWallpaper(); });

    el.bakeBlur.addEventListener('input', () => {
      state.bakeBlurPx = Number(el.bakeBlur.value);
      el.valBakeBlur.textContent = `${state.bakeBlurPx} px`;
      const images = state.theme.layers.filter((l) => l.type === 'image' && !l.locked);
      if (images.length) {
        images.forEach((l) => { l.blurAmount = state.bakeBlurPx; });
      }
      if (state.wallpaperImage) {
        updatePreviewLuminanceFromImage(state.wallpaperImage);
        renderMetadataInputs();
        applyMockupGlassVars();
      }
      renderInspector();
    });

    el.bakeBright.addEventListener('input', () => {
      state.bakeBrightnessPct = Number(el.bakeBright.value);
      el.valBakeBright.textContent = `${state.bakeBrightnessPct}%`;
      if (state.wallpaperImage) {
        updatePreviewLuminanceFromImage(state.wallpaperImage);
        renderMetadataInputs();
        applyMockupGlassVars();
      }
    });

    // Scene Presets, Templates & Layer CRUD
    document.querySelectorAll('[data-preset]').forEach((btn) => {
      btn.addEventListener('click', () => {
        applyScenePreset(btn.dataset.preset);
      });
    });

    document.querySelectorAll('[data-template]').forEach((btn) => {
      btn.addEventListener('click', () => {
        const tpl = LAYER_TEMPLATES[btn.dataset.template];
        if (!tpl) return;
        const localizedTitle = t(tpl.titleKey);
        const overrides = Object.assign({}, tpl, { title: localizedTitle });
        delete overrides.titleKey;
        if (addLayer('particles', overrides)) {
          showToast(t('toast.addedTemplate', { title: localizedTitle }));
        }
      });
    });

    el.btnAddLayer.addEventListener('click', () => {
      const type = el.addLayerType.value;
      const defaultCount = (type === 'gradient' || type === 'image' || type === 'path') ? 0 : 450;
      addLayer(type, { title: t('layers.defaultName', { type: t(`layerType.${type}`) }), count: defaultCount });
    });

    el.btnImportLayer.addEventListener('click', () => el.layerFileInput.click());
    el.layerFileInput.addEventListener('change', async () => {
      const f = el.layerFileInput.files && el.layerFileInput.files[0];
      el.layerFileInput.value = '';
      if (!f) return;
      const text = await f.text();
      const parsed = ZipBake.parseLayerTemplate(text);
      if (!parsed.ok) {
        showToast(t('toast.invalidLayerJson', { message: parsed.safeMessage }), 4000);
        return;
      }
      const importedLayerCopy = structuredClone(parsed.layer);
      const { gradientStops: _gs, keyframes: _kfs, ...cleanLayer } = parsed.layer;
      addLayer(cleanLayer.type, cleanLayer);
      const addedLayer = state.theme.layers[state.selectedLayerIdx];
      if (addedLayer) motionEditor.restoreLayerMotion(addedLayer, importedLayerCopy);
      showToast(t('toast.importedLayer', { title: cleanLayer.title || t(`layerType.${cleanLayer.type}`) }));
    });

    el.btnExportLayer.addEventListener('click', () => {
      const layer = currentLayer();
      if (!layer) {
        showToast(t('toast.selectLayerExport'));
        return;
      }
      const exportLayers = motionEditor.prepareExport([layer]);
      if (!exportLayers) return;
      const res = ZipBake.serializeLayerTemplate(exportLayers[0]);
      if (!res.ok) {
        showToast(t('toast.layerExportErr', { message: res.safeMessage }));
        return;
      }
      const slug = (layer.title || layer.type).toLowerCase().replace(/[^a-z0-9]+/g, '-');
      downloadBlob(new TextEncoder().encode(res.json), `${slug}.cohalayer.json`, 'application/json');
      showToast(t('toast.exportedLayer', { filename: `${slug}.cohalayer.json` }));
    });

    // Inspector bindings
    el.btnToggleLockInspector.addEventListener('click', () => {
      if (state.selectedLayerIdx >= 0) toggleLayerLock(state.selectedLayerIdx);
    });

    el.undoLayer.addEventListener('click', () => stepHistory(false));
    el.redoLayer.addEventListener('click', () => stepHistory(true));
    el.inspectorFieldset.addEventListener('change', () => { editSource = null; });
    el.inspectorFieldset.addEventListener('focusout', () => { editSource = null; });
    window.addEventListener('keydown', (e) => {
      if ((!e.ctrlKey && !e.metaKey) || e.altKey || e.isComposing || !el.modalBackdrop.hidden) return;
      if (e.target.closest('textarea, [contenteditable], input:not([type="range"])')) return;
      const key = e.key.toLowerCase();
      if (key !== 'z' && key !== 'y') return;
      e.preventDefault();
      stepHistory(key === 'y' || e.shiftKey);
    });

    function editLayer(fn, source = null, property = null) {
      const layer = currentLayer();
      if (!layer || layer.locked) return;
      const field = source?.closest('label, .color-row')?.querySelector('[data-i18n]');
      checkpoint(source, 'edit', field?.textContent || layer.title || t('layerType.' + layer.type));
      fn(motionEditor.edit(layer,property));
      if ([el.inpCStart,el.inpCEnd,el.inpCStartHex,el.inpCEndHex].includes(source)) motionEditor.rampView(layer);
      if (source === el.inpTitle || source === el.inpType) motionEditor.drawTracks();
      if (solo) refreshSolo();
      ensureCustomModeForLayerEdits();
      // Keep list buttons and the active input alive during continuous edits.
      const row = el.layerList.children[state.selectedLayerIdx];
      if (source === el.inpTitle || source === el.inpType) {
        updateCanvasLabel();
        row.querySelector('.type-tag').textContent = t(`layerType.${layer.type}`);
        row.querySelector('.name-text').textContent = layer.title || `${t(`layerType.${layer.type}`)} #${state.selectedLayerIdx + 1}`;
      }
      if (source === el.inpCount) {
        row.querySelector('.mono').textContent = layer.count > 0 ? t('layers.particleSuffix', { count: layer.count }) : '';
        updateBudgetMeter();
      }
      if (source === el.inpVisible) renderLayerList();
      if (source === el.inpType || source === el.inpMotion || source?.hasAttribute('data-bp') || !source) {
        renderBezierOverlay();
      }
    }

    el.inpTitle.addEventListener('input', () => editLayer((l) => { l.title = el.inpTitle.value; }, el.inpTitle));
    el.inpType.addEventListener('change', () => editLayer((l) => {
      l.type = el.inpType.value;
      renderInspector();
    }, el.inpType));
    el.inpBlend.addEventListener('change', () => editLayer((l) => { l.blend = el.inpBlend.value; }, el.inpBlend));
    el.inpVisible.addEventListener('change', () => editLayer((l) => { l.visible = el.inpVisible.checked; }, el.inpVisible));

    el.inpCStart.addEventListener('input', () => editLayer((l) => {
      l.colorStart = el.inpCStart.value.toUpperCase();
      el.inpCStartHex.value = l.colorStart;
    }, el.inpCStart));
    el.inpCStartHex.addEventListener('change', () => editLayer((l) => {
      const n = ZipBake.parseColorArgb(el.inpCStartHex.value);
      if (n !== null) {
        l.colorStart = ZipBake.formatHexColor(n);
        el.inpCStart.value = l.colorStart.slice(0, 7);
        el.inpCStartHex.value = l.colorStart;
      }
    }, el.inpCStartHex));
    el.inpCEnd.addEventListener('input', () => editLayer((l) => {
      l.colorEnd = el.inpCEnd.value.toUpperCase();
      el.inpCEndHex.value = l.colorEnd;
    }, el.inpCEnd));
    el.inpCEndHex.addEventListener('change', () => editLayer((l) => {
      const n = ZipBake.parseColorArgb(el.inpCEndHex.value);
      if (n !== null) {
        l.colorEnd = ZipBake.formatHexColor(n);
        el.inpCEnd.value = l.colorEnd.slice(0, 7);
        el.inpCEndHex.value = l.colorEnd;
      }
    }, el.inpCEndHex));

    function bindRange(inputEl, valEl, key, fmt) {
      inputEl.addEventListener('input', () => editLayer((l) => {
        let v = Number(inputEl.value);
        if ((key === 'offsetX' || key === 'offsetY') && inputEl.matches(':active')) {
          v = motionEditor.snap(v*100,key === 'offsetY')/100;
          inputEl.value = v;
        }
        l[key] = v;
        valEl.textContent = fmt(v);
      }, inputEl, key));
    }
    bindRange(el.inpOpacity, el.valOpacity, 'opacity', (v) => v.toFixed(2));
    bindRange(el.inpSpeed, el.valSpeed, 'speed', (v) => v.toFixed(2));
    bindRange(el.inpAngle, el.valAngle, 'angle', (v) => `${Math.round(v)}°`);
    bindRange(el.inpScale, el.valScale, 'scale', (v) => v.toFixed(2));
    bindRange(el.inpOx, el.valOx, 'offsetX', (v) => v.toFixed(2));
    bindRange(el.inpOy, el.valOy, 'offsetY', (v) => v.toFixed(2));
    bindRange(el.inpBlur, el.valBlur, 'blurAmount', (v) => `${v.toFixed(1)} px`);
    bindRange(el.inpSize, el.valSize, 'size', (v) => v.toFixed(1));
    bindRange(el.inpGlow, el.valGlow, 'glow', (v) => v.toFixed(2));
    bindRange(el.inpSpread, el.valSpread, 'spread', (v) => v.toFixed(2));
    bindRange(el.inpDensity, el.valDensity, 'density', (v) => v.toFixed(2));
    bindRange(el.inpRadius, el.valRadius, 'radius', (v) => `${Math.round(v)} px`);
    bindRange(el.inpStrength, el.valStrength, 'strength', (v) => v.toFixed(2));

    el.inpCount.addEventListener('input', () => editLayer((l) => {
      const rem = remainingParticleBudgetForIndex(state.selectedLayerIdx);
      const val = Math.min(Math.round(Number(el.inpCount.value)), rem);
      l.count = val;
      el.valCount.textContent = `${val}`;
    }, el.inpCount));
    el.inpShape.addEventListener('change', () => editLayer((l) => { l.shape = el.inpShape.value; }, el.inpShape));
    el.inpMotion.addEventListener('change', () => editLayer((l) => {
      l.motion = el.inpMotion.value;
      updateInspectorSectionVisibility(l);
    }, el.inpMotion));
    el.inpReaction.addEventListener('change', () => editLayer((l) => { l.reaction = el.inpReaction.value; }, el.inpReaction));
    el.inpRebound.addEventListener('change', () => editLayer((l) => {
      l.reboundMs = Math.max(50, Math.min(5000, Math.round(Number(el.inpRebound.value) || 750)));
      el.inpRebound.value = l.reboundMs;
    }, el.inpRebound));

    el.bezierInputs.querySelectorAll('input[data-bp]').forEach((inp) => {
      inp.addEventListener('input', () => editLayer((l) => {
        const i = Number(inp.dataset.bp);
        const v = Math.max(-50, Math.min(150, Number(inp.value) || 0));
        l.bezierPoints[i] = v;
      }, inp, "bezierPoints"));
    });

    el.btnResetBezier.addEventListener('click', () => editLayer((l) => {
      l.bezierPoints = ZipBake.LAYER_DEFAULTS.bezierPoints.slice();
      renderInspector();
    }, null, "bezierPoints"));

    // Interactive SVG Bezier Handles Drag
    el.bezierOverlay.querySelectorAll('.bezier-handle').forEach((g) => {
      g.addEventListener('pointerdown', (e) => {
        const layer = currentLayer();
        if (!layer || layer.locked) return;
        e.stopPropagation();
        e.preventDefault();
        if (state.draggingPt >= 0) return;
        state.draggingPt = Number(g.dataset.pt);
        state.dragPointerId = e.pointerId;
        editSource = null;
        if (g.setPointerCapture) g.setPointerCapture(e.pointerId);
      });
    });

    window.addEventListener('pointermove', (e) => {
      if (state.draggingPt < 0 || state.dragPointerId !== e.pointerId) return;
      const layer = currentLayer();
      if (!layer || layer.locked) {
        state.draggingPt = -1;
        return;
      }
      const rect = el.canvas.getBoundingClientRect();
      if (!rect.width || !rect.height) return;
      let xPct = Math.round(Math.max(-50, Math.min(150, ((e.clientX - rect.left) / rect.width) * 100)) * 10) / 10;
      let yPct = Math.round(Math.max(-50, Math.min(150, ((e.clientY - rect.top) / rect.height) * 100)) * 10) / 10;
      xPct = motionEditor.snap(xPct,false,e.altKey);
      yPct = motionEditor.snap(yPct,true,e.altKey);
      checkpoint(el.bezierOverlay, 'path');
      const target = motionEditor.edit(layer,'bezierPoints');
      target.bezierPoints[state.draggingPt * 2] = xPct;
      target.bezierPoints[state.draggingPt * 2 + 1] = yPct;
      ensureCustomModeForLayerEdits();
      renderBezierOverlay();
      const inpX = el.bezierInputs.querySelector(`input[data-bp="${state.draggingPt * 2}"]`);
      const inpY = el.bezierInputs.querySelector(`input[data-bp="${state.draggingPt * 2 + 1}"]`);
      if (inpX) inpX.value = xPct;
      if (inpY) inpY.value = yPct;
    });

    function finishDrag(e) {
      if (state.draggingPt < 0 || e.pointerId !== state.dragPointerId) return;
      state.draggingPt = -1;
      if (editSource) changed();
      editSource = null;
    }
    window.addEventListener('pointerup', finishDrag);
    window.addEventListener('pointercancel', finishDrag);
    el.bezierOverlay.addEventListener('lostpointercapture', finishDrag);

    // Canvas Cursor uTrail[24] (listen on stageFrame so trail stays alive over mockups too)
    function feedCanvasPointer(e, active) {
      if (!state.renderer || state.draggingPt >= 0) return;
      const rect = el.canvas.getBoundingClientRect();
      if (!rect.width || !rect.height) return;
      const nx = (e.clientX - rect.left) / rect.width;
      const ny = (e.clientY - rect.top) / rect.height;
      state.renderer.motion.point(nx, ny, active);
      requestRender();
    }
    el.stageFrame.addEventListener('pointermove', (e) => feedCanvasPointer(e, true));
    el.stageFrame.addEventListener('pointerdown', (e) => feedCanvasPointer(e, true));
    el.stageFrame.addEventListener('pointerleave', (e) => feedCanvasPointer(e, false));

    // Export / Share / Import
    document.getElementById('btn-export-zip').addEventListener('click', handleExportZip);
    document.getElementById('btn-share-code').addEventListener('click', handleExportShareCode);
    document.getElementById('btn-import').addEventListener('click', handleOpenImportModal);
    el.modalClose.addEventListener('click', closeModal);
    el.modalBackdrop.addEventListener('click', (e) => {
      if (e.target === el.modalBackdrop) closeModal();
    });
    window.addEventListener('keydown', (e) => {
      if (e.key === 'Escape' && !el.modalBackdrop.hidden) closeModal();
    });
  }

  async function tryProbeOptionalWasm() {
    if (window.location && window.location.protocol === 'file:') return;
    if (!window.location || !new URLSearchParams(window.location.search).has('wasm')) return;
    try {
      const resp = await fetch('./cohavora_effects.js', { method: 'HEAD' });
      if (!resp.ok) return;
      await new Promise((resolve, reject) => {
        const s = document.createElement('script');
        s.src = './cohavora_effects.js';
        s.onload = resolve;
        s.onerror = reject;
        document.head.appendChild(s);
      });
      if (state.renderer && await state.renderer.tryInitWasm()) {
        state.engineState = 'wasm';
        updateEngineBadge();
        requestRender();
      }
    } catch (_) {
      // Standalone mode without local cohavora_effects.wasm
    }
  }

  function startRenderLoop() {
    let lastBudgetTick = 0;
    let inFrame = false;
    let renderRequestedInFrame = false;

    function specHasProceduralTime(mode, spec) {
      if (mode === 0) return false;
      if (mode !== 8) return true;
      const layers = (spec && Array.isArray(spec.layers) ? spec.layers : []).slice(0, Engine.SCHEMA.limits.maxLayers);
      return layers.some((l) => (
        l && l.visible !== false && l.type !== 'gradient' && l.type !== 'image' &&
        !(l.type === 'particles' && (l.count || 0) <= 0)
      ));
    }

    function specUsesPointer(mode, spec) {
      if (mode === 0) return false;
      if (mode !== 8) return true;
      const layers = (spec && Array.isArray(spec.layers) ? spec.layers : []).slice(0, Engine.SCHEMA.limits.maxLayers);
      return layers.some((l) => (
        l && l.visible !== false && l.type !== 'gradient' && l.type !== 'image' &&
        !(l.type === 'particles' && (l.count || 0) <= 0) && l.reaction !== 'none'
      ));
    }

    function sceneNeedsContinuousClock() {
      if (!state.renderer) return false;
      // When the timeline is open or keyframes exist and playback is paused,
      // preview.timeSec is frozen at the playhead tick so shaders are time-invariant.
      if (preview.timeSec !== null && preview.timeSec !== undefined) return false;
      const effectiveMode = preview.clientBase ? 0 : preview.solo ? 8 : state.renderer.mode;
      const currentSpec = preview.animated || preview.solo || state.theme;
      if (specHasProceduralTime(effectiveMode, currentSpec)) return true;
      if (preview.before && specHasProceduralTime(preview.before.mode, preview.before.spec)) return true;
      return false;
    }

    function pointerMotionActive() {
      const m = state.renderer && state.renderer.motion;
      if (!m) return false;
      const effectiveMode = preview.clientBase ? 0 : preview.solo ? 8 : state.renderer.mode;
      const currentSpec = preview.animated || preview.solo || state.theme;
      const usesPointer = specUsesPointer(effectiveMode, currentSpec) ||
        (preview.before ? specUsesPointer(preview.before.mode, preview.before.spec) : false);
      if (!usesPointer) return false;
      if (m.trail.some((tp) => tp.strength > 0)) return true;
      const targetInfluence = m.active ? 1.0 : 0.0;
      if (Math.abs(targetInfluence - m.influence) > 0.003) return true;
      if (m.active && (Math.abs(m.targetX - m.x) > 0.0005 || Math.abs(m.targetY - m.y) > 0.0005)) return true;
      return false;
    }

    function frame(nowMs) {
      state.rafId = 0;
      inFrame = true;
      renderRequestedInFrame = false;
      try {
        const sel = currentLayer();
        const rebound = sel && sel.reboundMs ? sel.reboundMs : 750;
        drawPendingThumb();
        motionEditor.advance(nowMs, preview);
        preview.clientBase = useClientBase();
        preview.editingCanvas = state.overlay === 'none';
        preview.roomBands = state.overlay === 'meeting' && !state.mobile ? {
          top: el.mockupContainer.querySelector('.mk-meet-top-band')?.offsetHeight,
          bottom: el.mockupContainer.querySelector('.mk-meet-bottom-band')?.offsetHeight
        } : null;
        state.renderer.renderFrame(nowMs, rebound, preview);
        if (nowMs - lastBudgetTick >= 350) {
          updateBudgetMeter();
          lastBudgetTick = nowMs;
        }
      } finally {
        inFrame = false;
      }

      const keepRunning = Boolean(window.captureFrame) || (
        !document.hidden && (
          renderRequestedInFrame ||
          pendingModes.size > 0 ||
          pendingThumbs.size > 0 ||
          state.draggingPt >= 0 ||
          motionEditor.isInteracting(nowMs) ||
          pointerMotionActive() ||
          sceneNeedsContinuousClock()
        )
      );
      if (keepRunning) {
        state.rafId = requestAnimationFrame(frame);
      } else if (state.renderer) {
        state.renderer.fpsCounter.value = 0;
        state.renderer.fpsCounter.frames = 0;
        state.renderer._lastFrameMs = 0;
        updateBudgetMeter();
      }
    }

    requestRender = function () {
      if (inFrame) {
        renderRequestedInFrame = true;
        return;
      }
      if (state.rafId || (document.hidden && !window.captureFrame)) return;
      state.rafId = requestAnimationFrame(frame);
    };

    // Visual regression scripts toggle window.captureFrame = true directly.
    let captureFrameFlag = Boolean(window.captureFrame);
    try {
      Object.defineProperty(window, 'captureFrame', {
        configurable: true,
        enumerable: true,
        get() { return captureFrameFlag; },
        set(val) {
          captureFrameFlag = val;
          if (val) requestRender();
        },
      });
    } catch (_) {
      // Ignore if host locks window.captureFrame.
    }

    for (const ev of ['input', 'change', 'click', 'pointerdown', 'keydown']) {
      document.addEventListener(ev, requestRender, true);
    }
    document.addEventListener('wheel', requestRender, { capture: true, passive: true });
    window.addEventListener('pointermove', (e) => {
      if (state.draggingPt >= 0 || e.buttons !== 0) requestRender();
    }, { capture: true, passive: true });
    window.addEventListener('resize', requestRender);
    document.addEventListener('visibilitychange', () => {
      if (!document.hidden) requestRender();
    });

    requestRender();
  }

  // History and draft share a transaction. Snapshots reference the active wallpaper
  // by marker so that ordinary layer edits never copy its bytes into the journal.
  function historyRecord() {
    captureStep();
    const pack = entry => entry.blob && entry.blob === wallpaperBlob
      ? {...entry, blob:null, usesCurrent:true} : entry;
    return {version:1, past:undoLayers.map(pack), future:redoLayers.map(pack), current:currentStep};
  }

  function restoreHistory(record) {
    if (!record) return true; // Draft created before history was persisted.
    const validStep = step => typeof step?.action === 'string' && Number.isFinite(step.date) &&
      Number.isFinite(new Date(step.date).getTime()) &&
      (!step.image || (typeof step.image === 'string' && /^data:image\/(webp|png);base64,/.test(step.image)));
    if (record.version !== 1 || !validStep(record.current) || !Array.isArray(record.past) ||
        !Array.isArray(record.future) || record.past.length + record.future.length > 50) return false;
    const entries = [...record.past, ...record.future];
    try {
      for (const entry of entries) {
        if (!validStep(entry.step) || !['light','dark','teal'].includes(entry.tone) ||
            !Array.from(el.modeSelect.options).some(o => o.value === entry.mode) ||
            !ZipBake.validateAndNormalizeTheme(JSON.parse(entry.theme)).ok) return false;
        if (entry.usesCurrent) {
          if (!wallpaperBlob) return false;
          entry.blob = wallpaperBlob;
          delete entry.usesCurrent;
        }
        if (entry.blob && !(entry.blob instanceof Blob)) return false;
      }
    } catch { return false; }
    undoLayers.push(...record.past);
    redoLayers.push(...record.future);
    currentStep = record.current;
    return true;
  }

  let draftDB, draftTimer, draftRevision = 0, draftDirty = false;
  let wallpaperBlob = null, storedBlob = null;
  const draftLabel = document.getElementById('draft-status');
  const clearDraft = document.getElementById('draft-clear');

  function draftStatus(key) {
    draftLabel.dataset.i18n = 'studio.' + key;
    draftLabel.textContent = t(draftLabel.dataset.i18n);
    draftLabel.classList.toggle('warning', key === 'failed' || key === 'invalid');
  }

  function changed() {
    draftRevision++;
    draftDirty = true;
    requestRender();
    if (!draftDB) return;
    clearTimeout(draftTimer);
    draftTimer = setTimeout(saveDraft, 450);
  }

  function saveDraft() {
    if (!draftDB || !draftDirty || (state.draggingPt >= 0 && !document.hidden)) return;
    const revision = draftRevision;
    const blob = state.wallpaperImage ? wallpaperBlob : null;
    try {
      const history = historyDirty ? historyRecord() : null;
      const tx = draftDB.transaction('workspace', 'readwrite');
      const store = tx.objectStore('workspace');
      store.put({
        ...editorData(), version: 1, theme: state.theme, selected: state.selectedLayerIdx,
        meetingEffects:state.mock.meetingEffects, panelOpacity: Number(panelOpacity.value), mode: el.modeSelect.value, mobile: state.mobile, overlay: state.overlay, tone: state.tone,
        name: state.wallpaperName, blur: state.bakeBlurPx, brightness: state.bakeBrightnessPct,
        intensity: el.hudIntensity.value, reach: el.hudReach.value, handles: state.showBezierManual,
        folds: Array.from(document.querySelectorAll('.fold'), d => d.open),
      }, 'document');
      if (blob !== storedBlob) {
        if (blob) store.put(blob, 'image');
        else store.delete('image');
      }
      if (history) {
        store.put(history, 'history');
        historyDirty = false;
      }
      storedBlob = blob;
      draftDirty = false;
      draftStatus('saving');
      tx.oncomplete = () => {
        clearDraft.disabled = false;
        if (revision === draftRevision) draftStatus('saved');
      };
      tx.onabort = () => {
        storedBlob = undefined;
        historyDirty = draftDirty = true;
        draftStatus('failed');
      };
      // Start committing now, even if pagehide is the last task in this document.
      tx.commit?.();
    } catch { draftStatus('failed'); }
  }

  async function restoreDraft(doc, blob, history) {
    if (!doc || draftRevision) return;
    const checked = ZipBake.validateAndNormalizeTheme(doc.theme);
    if (doc.version !== 1 || !checked.ok || !['light','dark','teal'].includes(doc.tone) ||
        !Array.from(el.overlaySelect.options).some(o => o.value === doc.overlay) ||
        !Array.from(el.modeSelect.options).some(o => o.value === doc.mode)) {
      draftStatus('invalid');
      return;
    }
    let image = null;
    if (blob) {
      const url = URL.createObjectURL(blob);
      try {
        image = new Image();
        image.src = url;
        await image.decode();
      } finally { URL.revokeObjectURL(url); }
    }
    if (draftRevision) return;
    state.theme = checked.theme;
    state.theme.glass ??= {};
    state.theme.luminance ??= { meanLuma: -1, variance: 0, recommendedMinScrim: 0 };
    state.selectedLayerIdx = state.theme.layers[doc.selected] ? doc.selected : state.theme.layers.length - 1;
    restoreEditor(doc);
    state.wallpaperImage = image;
    wallpaperBlob = blob || null;
    state.wallpaperName = doc.name;
    if (image) state.renderer.setWallpaperFromSource(image);
    el.bakeBlur.value = doc.blur;
    el.bakeBright.value = doc.brightness;
    state.bakeBlurPx = Number(el.bakeBlur.value);
    state.bakeBrightnessPct = Number(el.bakeBright.value);
    el.valBakeBlur.textContent = state.bakeBlurPx + ' px';
    el.valBakeBright.textContent = state.bakeBrightnessPct + '%';
    el.hudIntensity.value = doc.intensity;
    el.hudReach.value = doc.reach;
    state.showBezierManual = el.hudShowBezier.checked = !!doc.handles;
    state.mock.meetingEffects=doc.meetingEffects!==false;
    panelOpacity.value = doc.panelOpacity ?? 90;
    el.modeSelect.value = doc.mode;
    state.overlay = el.overlaySelect.value = doc.overlay;
    state.mobile = !!doc.mobile;
    el.stageFrame.classList.toggle('mobile-preview', state.mobile);
    document.querySelectorAll('[data-device-btn]').forEach(b => {
      b.classList.toggle('active', (b.dataset.deviceBtn === 'mobile') === state.mobile);
    });
    document.querySelectorAll('.fold').forEach((d,i) => { d.open = doc.folds?.[i] !== false; });
    setActiveTone(doc.tone, true);
    buildGlassControls();
    renderAll();
    pinBackground();
    const valid = restoreHistory(history);
    if (!valid) historyDirty = true;
    syncHistoryButtons();
    draftStatus(valid ? 'restored' : 'invalid');
  }

  async function restoreVersionLayer(source, index) {
    const revision = draftRevision, generation = state.themeGeneration;
    const {existing, insert} = window.CohavoraVersionDiff.destination(source, index, documentSnapshot());
    const layers = state.theme.layers;
    const old = layers[existing];
    const layer = JSON.parse(source.theme).layers[index];
    if (!layer || !ZipBake.validateAndNormalizeLayer(layer).ok) throw new Error(t('diff.invalid'));
    if (old?.locked) throw new Error(t('diff.lockedTarget'));
    if (!old && layers.length >= ZipBake.LIMITS.maxLayers) {
      throw new Error(t('toast.maxLayers', {max:ZipBake.LIMITS.maxLayers}));
    }
    if (layer.count > remainingParticleBudgetForIndex(existing)) throw new Error(t('diff.budget'));

    // The client has one shared wallpaper and one animation clock per theme.
    const imageLayer = layer.type === 'image';
    let image = state.wallpaperImage;
    if (imageLayer) {
      const shared = layers.some(l => l !== old && l.type === 'image');
      const different = await window.CohavoraVersionDiff.assetKey(source.blob) !==
        await window.CohavoraVersionDiff.assetKey(wallpaperBlob);
      if (shared && (different || source.blur !== state.bakeBlurPx || source.brightness !== state.bakeBrightnessPct)) {
        throw new Error(t('diff.shared'));
      }
      if (different) image = await decodeWallpaper(source.blob);
    }
    if (revision !== draftRevision || generation !== state.themeGeneration || state.wallpaperLoadingCount) {
      throw new Error(t('diff.stale'));
    }
    // Copy just the selected layer's records; the live editor may mutate them afterwards.
    motionEditor.attachMotion([layer], {motion:[structuredClone(source.motion?.[index])]});
    const identity = source.layerIds?.[index];
    if (old) layerIds.set(layer, layerId(old));
    else if (typeof identity === 'string' && identity) layerIds.set(layer, identity);
    if (old && membership.has(old)) membership.set(layer, membership.get(old));
    checkpoint(null, 'restoreLayer', layer.title || t('layerType.' + layer.type));
    if (old) layers.splice(existing, 1);
    layers.splice(insert, 0, layer);
    if (imageLayer) {
      wallpaperBlob = source.blob || null;
      state.wallpaperImage = image;
      state.wallpaperName = source.name || '';
      el.bakeBlur.value = state.bakeBlurPx = source.blur;
      el.bakeBright.value = state.bakeBrightnessPct = source.brightness;
      el.valBakeBlur.textContent = source.blur + ' px';
      el.valBakeBright.textContent = source.brightness + '%';
      if (image) {
        state.renderer.setWallpaperFromSource(image);
        updatePreviewLuminanceFromImage(image);
      } else {
        state.renderer.clearWallpaper();
        state.theme.luminance = {meanLuma:-1, variance:0, recommendedMinScrim:0};
      }
    }
    ensureCustomModeForLayerEdits();
    selectLayers([layer]);
    if (imageLayer) renderAll();
    showToast(t('diff.restored'));
    return true;
  }

  function prepareParameters(source, index, selected, live, layers) {
    const diff = window.CohavoraVersionDiff;
    const plan = diff.parameterPlan(source, index, live);
    if (plan.error) throw new Error(t('diff.' + plan.error));
    const patch = diff.parameterPatch(plan, selected, live.motion[plan.index]);
    if (patch.error) throw new Error(t('diff.' + patch.error));
    const layer = layers[plan.index];
    const applyMotion = patch.changes.some(change => change.at !== null)
      ? motionEditor.prepareMotion(patch.motion) : () => {};
    if (!applyMotion || !ZipBake.validateAndNormalizeLayer({...layer, ...patch.fields}).ok) {
      throw new Error(t('diff.invalid'));
    }
    return {layer, apply() {
      Object.assign(layer, patch.fields);
      applyMotion(layer);
    }};
  }

  function previewParameters(source, index, selected, live) {
    const theme = versionTheme(live);
    prepareParameters(source, index, selected, live, theme.layers).apply();
    return theme;
  }

  function restoreParameters(source, index, selected, base) {
    if (base.step !== currentStep || base.revision !== draftRevision) throw new Error(t('diff.stale'));
    if (state.wallpaperLoadingCount || restoring || state.draggingPt >= 0) throw new Error(t('diff.stale'));
    const {layer, apply} = prepareParameters(source, index, selected, documentSnapshot(), state.theme.layers);
    const title = layer.title || t('layerType.' + layer.type);
    checkpoint(null, 'parameters', title + ' · ' + selected.size);
    apply();
    ensureCustomModeForLayerEdits();
    renderLayers();
    showToast(t('diff.applied', {count:selected.size}));
    return true;
  }

  const versions = window.createVersionPanel({
    restoreParameters, previewParameters,
    restoreLayer: restoreVersionLayer,
    t, themeTone, versionTheme, decodeWallpaper, showToast,
    storage: () => draftDB,
    ready: () => !state.wallpaperLoadingCount && !restoring && state.draggingPt < 0,
    sample: (layer,tick) => motionEditor.sample(layer,tick),
    history() {
      captureStep();
      return [...undoLayers, {...documentSnapshot(), current:true, revision:draftRevision}, ...redoLayers.slice().reverse()];
    },
    restore: item => item.id ? jumpHistory(-1,item) : jumpHistory(item.index),
    async exportPackage(item, label) {
      const result = await buildThemePackage(item);
      if (!result) return false;
      const slug = label.replace(/[^\p{L}\p{N}_-]+/gu, '-').slice(0,80) || 'theme';
      downloadBlob(result.built.zipBytes, slug + '.cohatheme', 'application/zip');
      return true;
    }
  });

  function initDraft() {
    const versionButton = document.getElementById('open-versions');
    versionButton.disabled = true;
    const storageFailed = () => { draftStatus('failed'); versionButton.disabled = false; };
    clearDraft.disabled = true;
    try {
      const open = indexedDB.open('cohavora-theme-studio', 1);
      open.onupgradeneeded = () => open.result.createObjectStore('workspace');
      open.onerror = storageFailed;
      open.onsuccess = () => {
        draftDB = open.result;
        const tx = draftDB.transaction('workspace');
        const store = tx.objectStore('workspace');
        const snapshots = store.getAll(IDBKeyRange.bound('snapshot:', 'snapshot:~'));
        const data = store.get('document'), image = store.get('image'), history = store.get('history');
        tx.onabort = storageFailed;
        tx.oncomplete = async () => {
          versions.load(snapshots.result);
          clearDraft.disabled = !data.result;
          storedBlob = image.result || null;
          try {
            if (draftRevision) saveDraft();
            else await restoreDraft(data.result, storedBlob, history.result);
          } catch { draftStatus('invalid'); }
          finally { versionButton.disabled = false; }
        };
      };
    } catch { storageFailed(); }
    clearDraft.onclick = () => {
      if (!draftDB || !confirm(t('studio.confirm'))) return;
      clearTimeout(draftTimer);
      draftRevision++;
      draftDirty = false;
      const tx = draftDB.transaction('workspace','readwrite');
      for (const key of ['document','history','image']) tx.objectStore('workspace').delete(key);
      clearTimeout(thumbnailTimer);
      undoLayers.length = redoLayers.length = 0;
      editSource = null;
      currentStep = {action:'initial', date:Date.now()};
      historyDirty = false;
      syncHistoryButtons();
      storedBlob = null;
      tx.oncomplete = () => { clearDraft.disabled = true; draftStatus('cleared'); };
      tx.onabort = () => draftStatus('failed');
    };
    document.addEventListener('input', e => {
      if (e.target.closest('.panel-left,.topbar,.stage-hud,.canvas-tools') && e.target !== el.langSelect) {
        changed();
        if (e.target === el.metaBgColor || e.target === el.hudIntensity) refreshThumbs();
      }
    });
    document.addEventListener('click', e => {
      if (e.target.closest('[data-tone-btn],[data-device-btn],.fold summary,.layer-item')) changed();
    });
    document.addEventListener('visibilitychange', () => { if (document.hidden) saveDraft(); });
    window.addEventListener('pagehide', saveDraft);
  }
  // Queue at most one thumbnail per frame. Reordering keeps the cached canvas.
  const thumbCache = new WeakMap();
  const pendingThumbs = new Set();
  let thumbTimer;
  function layerThumb(layer) {
    let item = thumbCache.get(layer);
    if (!item) {
      const canvas = document.createElement('canvas');
      canvas.width = 108;
      canvas.height = 72;
      canvas.className = 'layer-thumb';
      canvas.setAttribute('aria-hidden', 'true');
      item = { canvas };
      thumbCache.set(layer, item);
    }
    const key = JSON.stringify([motionEditor.sample(layer), state.tone, state.mobile, state.theme.background, el.hudIntensity.value]);
    if (item.key !== key || (layer.type === 'image' && item.image !== state.wallpaperImage)) {
      item.key = key;
      item.image = layer.type === 'image' ? state.wallpaperImage : null;
      pendingThumbs.add(layer);
    }
    return item.canvas;
  }

  function refreshThumbs() {
    clearTimeout(thumbTimer);
    thumbTimer = setTimeout(() => {
      state.theme.layers.forEach(layerThumb);
      const tile = el.mockupContainer.querySelector('[data-effect="8"] canvas');
      if (tile) pendingModes.add(tile);
      requestRender();
    }, 120);
  }

  // Match the symbolic gallery tiles used by ThemeGalleryDelegate.
  function drawGallerySymbol(canvas, mode) {
    const modes = Engine.SCHEMA.enums.Mode;
    if (mode !== modes.Orbit && mode !== modes.Simple && mode !== modes.Tide && mode !== modes.Custom) return false;
    const colors = Engine.TONE_PALETTES[effectiveTone()];
    const ctx = canvas.getContext('2d');
    ctx.save();
    ctx.setTransform(canvas.width / 112, 0, 0, canvas.height / 44, 0, 0);
    const gradient = ctx.createLinearGradient(0, 0, 112, 44);
    const orbit = mode === modes.Orbit;
    gradient.addColorStop(0, orbit ? '#303c60' : colors.surface);
    gradient.addColorStop(1, orbit ? '#607891' : colors.surfaceCard);
    ctx.fillStyle = gradient;
    ctx.fillRect(0, 0, 112, 44);
    ctx.fillStyle = colors.accent;
    if (orbit) {
      ctx.strokeStyle = colors.onAccent;
      ctx.globalAlpha = 125 / 255;
      ctx.lineWidth = 1.3;
      for (const [rx, ry] of [[26,12],[15,7]]) {
        ctx.beginPath();
        ctx.ellipse(56,22,rx,ry,0,0,2*Math.PI);
        ctx.stroke();
      }
      ctx.globalAlpha = 1;
      ctx.beginPath();
      ctx.arc(76,16,3.4,0,2*Math.PI);
      ctx.fill();
    } else if (mode === modes.Custom && showCustomTile() && !state.wallpaperImage) {
      const layer = state.theme.layers.find(l => l.colorStart || l.colorEnd);
      const poster = ctx.createLinearGradient(0,0,112,44);
      poster.addColorStop(0,state.theme.background);
      poster.addColorStop(1,layer?.colorStart || layer?.colorEnd || colors.accent);
      ctx.fillStyle = poster;
      ctx.fillRect(0,0,112,44);
    } else if (mode === modes.Tide) {
      const dark = effectiveTone() === 'dark';
      const palette = [colors.accent, dark ? '#b2a6ff' : '#8593ec', '#edab51', dark ? '#fff' : colors.accent];
      const arc = (u,k) => .76-.54*u+.11*Math.sin(6.4*u+.4)+k*(.20-.36*u);
      ctx.fillStyle = dark ? '#061220' : colors.surface;
      ctx.fillRect(0,0,112,44);
      for (let k=0; k<2; k++) {
        for (let i=0; i<6; i++) {
          const x = 112*i/5, y = 44*arc(i/5,k);
          const mist = ctx.createRadialGradient(x,y,0,x,y,16);
          mist.addColorStop(0, palette[k + Number(i>=3)]);
          mist.addColorStop(1, 'transparent');
          ctx.fillStyle = mist;
          ctx.globalAlpha = dark ? .19 : .10;
          ctx.fillRect(x-16,y-16,32,32);
        }
      }
      for (let i=0; i<56; i++) {
        const u = i*.61803398875%1, n = (i*.38196601125+.17)%1;
        const v = arc(u,Number(i%4===0))+(n-.5)*(i%6===0?.82:.34);
        ctx.fillStyle = palette[i%13===0 ? 2 : i%4];
        ctx.globalAlpha = (dark ? 140+i*23%105 : 105+i*19%110)/255;
        ctx.beginPath();
        ctx.arc(112*u,44*Math.max(.06,Math.min(.94,v)),i%9===0 ? 1.45 : i%3===0 ? 1.05 : .72,0,2*Math.PI);
        ctx.fill();
      }
    } else if (mode === modes.Simple) {
      ctx.globalAlpha = .18;
      ctx.beginPath();
      ctx.arc(97,14,14,0,2*Math.PI);
      ctx.fill();
    } else {
      ctx.fillStyle = colors.textMuted;
      ctx.fillRect(49,21,14,1.5);
      ctx.fillRect(55,15,1.5,14);
    }
    ctx.restore();
    return true;
  }

  function drawPendingThumb() {
    if(pendingModes.size){
      const canvas=pendingModes.values().next().value;
      pendingModes.delete(canvas);
      const mode=Number(canvas.parentElement.dataset.effect);
      if (!(mode === 8 && state.wallpaperImage) && drawGallerySymbol(canvas, mode)) return;
      state.renderer.drawThumbnail(canvas,null,mode,mode===8 ? {
        background:state.theme.background,layers:state.theme.layers.map(l=>motionEditor.sample(l))
      }:null);
      return;
    }
    const layer = pendingThumbs.values().next().value;
    if (!layer) return;
    pendingThumbs.delete(layer);
    if (state.theme.layers.includes(layer)) {
      state.renderer.drawThumbnail(thumbCache.get(layer).canvas, motionEditor.sample(layer));
    }
  }

  // Editor-only metadata. Never attach selections or group IDs to exported layers.
  const byId = id => document.getElementById(id);
  const picked = new Set();
  const membership = new WeakMap();
  let rangeAnchor = null;
  let solo = false;
  let baseline = null;
  let baselineAsset = null;
  let split = 50;
  const preview = { solo: null, before: null, split: 0.5 };

  const layerIds = new WeakMap();
  function layerId(layer) {
    if (!layerIds.has(layer)) layerIds.set(layer, crypto.randomUUID());
    return layerIds.get(layer);
  }

  function editorData() {
    return {
      ...motionEditor.snapshot(),
      layerIds: state.theme.layers.map(layerId),
      groups: state.theme.layers.map(l => membership.get(l) || 0),
      picked: state.theme.layers.map(l => picked.has(l)),
    };
  }

  function restoreEditor(data) {
    motionEditor.restore(data);
    picked.clear();
    rangeAnchor = currentLayer();
    state.theme.layers.forEach((l, i) => {
      const identity = data.layerIds?.[i];
      if (typeof identity === 'string' && identity && data.layerIds.indexOf(identity) === i) layerIds.set(l, identity);
      const id = data.groups?.[i];
      if (Number.isInteger(id) && id > 0 && id <= ZipBake.LIMITS.maxLayers) membership.set(l, id);
      if (data.picked?.[i]) picked.add(l);
    });
  }

  function selectLayers(items, active = items[0], extend = false) {
    picked.clear();
    items.forEach(l => picked.add(l));
    state.selectedLayerIdx = state.theme.layers.indexOf(active);
    if (!extend) rangeAnchor = active;
    editSource = null;
    changed();
    renderLayers();
  }

  function chooseLayer(idx, e) {
    const layers = state.theme.layers;
    const layer = layers[idx];
    if (e.shiftKey) {
      let origin = layers.indexOf(rangeAnchor);
      if (origin < 0) origin = Math.max(0,state.selectedLayerIdx);
      rangeAnchor = layers[origin];
      selectLayers(layers.slice(Math.min(idx,origin), Math.max(idx,origin)+1), layer, true);
    } else if (e.ctrlKey || e.metaKey || e.target.closest('.layer-thumb')) {
      if (picked.has(layer) && picked.size > 1) {
        const rest = [...picked].filter(l => l !== layer);
        selectLayers(rest, currentLayer() === layer ? rest[0] : currentLayer());
      } else {
        selectLayers([...picked,layer],layer);
      }
    } else selectLayers([layer]);
    el.layerList.children[idx]?.focus({preventScroll:true});
  }

  function refreshSolo() {
    preview.solo = solo ? state.theme.layers.filter(l => picked.has(l)) : null;
  }

  function renderSelection() {
    const layers = state.theme.layers;
    for (const l of picked) if (!layers.includes(l)) picked.delete(l);
    if (!picked.has(currentLayer())) {
      picked.clear();
      if (currentLayer()) picked.add(currentLayer());
      rangeAnchor = currentLayer();
    }
    if (!picked.size) solo = false;
    refreshSolo();
    const items = [...picked];
    const locked = items.some(l => l.locked);
    byId('selection-hint').textContent = t('edit.selected',{count:items.length});
    byId('select-all').disabled = !layers.length;
    byId('group-create').disabled = locked || items.length < 2;
    byId('group-release').disabled = locked || !items.some(l => membership.has(l));
    byId('multi-visible').disabled = locked || !items.length;
    byId('multi-visible').textContent = t(items.some(l => l.visible === false) ? 'edit.show' : 'edit.hide');
    byId('solo').disabled = !items.length;
    byId('solo').setAttribute('aria-pressed',String(solo));
    byId('solo').textContent = t(solo ? 'edit.exitSolo' : 'edit.solo');
    const list = byId('group-list');
    list.replaceChildren();
    const ids = new Set(layers.map(l => membership.get(l)).filter(Boolean));
    for (const id of ids) {
      const members = layers.filter(l => membership.get(l) === id);
      const btn = document.createElement('button');
      btn.className = 'btn btn-xs';
      btn.textContent = t('edit.name') + ' ' + id + ' · ' + members.length;
      btn.setAttribute('aria-pressed',String(members.length === picked.size && members.every(l => picked.has(l))));
      btn.onclick = () => selectLayers(members);
      list.append(btn);
    }
  }

  function bindSelection() {
    byId('select-all').onclick = () => selectLayers(state.theme.layers);
    byId('group-create').onclick = () => {
      const used = new Set(state.theme.layers.map(l => membership.get(l)));
      let id = 1;
      while (used.has(id)) id++;
      checkpoint(null, 'group');
      picked.forEach(l => membership.set(l,id));
      renderLayers();
    };
    byId('group-release').onclick = () => {
      checkpoint(null, 'ungroup');
      picked.forEach(l => membership.delete(l));
      renderLayers();
    };
    byId('multi-visible').onclick = () => {
      checkpoint(null, 'visibility');
      const show = [...picked].some(l => l.visible === false);
      picked.forEach(l => { l.visible = show; });
      ensureCustomModeForLayerEdits();
      renderLayers();
    };
    byId('solo').onclick = () => {
      solo = !solo;
      renderLayerList();
      renderBezierOverlay();
    };
  }

  function reordered(from, to) {
    const layers = state.theme.layers;
    if (from === to || !layers[from] || !layers[to]) return null;
    const batch = picked.has(layers[from]) ? picked : new Set([layers[from]]);
    if (batch.has(layers[to])) return null;
    const moving = layers.filter(l => batch.has(l));
    const rest = layers.filter(l => !batch.has(l));
    const dest = rest.indexOf(layers[to]) + (to > from ? 1 : 0);
    rest.splice(dest,0,...moving);
    if (layers.some((l,i) => l.locked && (batch.has(l) || rest[i] !== l))) return null;
    return rest;
  }
  function pinBackground(captureSolo = false) {
    const isolated = captureSolo && preview.solo;
    baseline = {
      spec: structuredClone({
        background: state.theme.background,
        layers: (isolated || state.theme.layers).map(l => ({
          ...motionEditor.sample(l), visible: isolated ? true : l.visible,
        })),
      }),
      mode: isolated ? 8 : useClientBase() ? 0 : Number(el.modeSelect.value), tone: state.tone,
      intensity: Number(el.hudIntensity.value), reach: Number(el.hudReach.value),
    };
    baselineAsset = wallpaperBlob;
    if (preview.before) preview.before = baseline;
  }

  function bindViewport() {
    const world = byId('canvas-world'), frame = el.stageFrame;
    const pan = byId('pan-tool'), divider = byId('divider');
    let zoom = 1, x = 0, y = 0, tool = false, space = false, drag = null;
    function transform() {
      const clamp = (value, size) => Math.max(-size,Math.min(size,value));
      x = clamp(x,frame.clientWidth * (zoom + .75) / 2);
      y = clamp(y,frame.clientHeight * (zoom + .75) / 2);
      world.style.transform = `translate(${x}px,${y}px) scale(${zoom})`;
      byId('zoom-reset').textContent = Math.round(zoom*100) + '%';
      byId('zoom-in').disabled = zoom >= 4;
      byId('zoom-out').disabled = zoom <= .25;
      const box = world.getBoundingClientRect();
      preview.split = Math.max(0,Math.min(1,(divider.getBoundingClientRect().left +
        divider.offsetWidth/2 - box.left) / (box.width || 1)));
    }
    function scale(factor, e) {
      const next = Math.min(4,Math.max(.25,zoom*factor));
      const rect = frame.getBoundingClientRect();
      const px = e ? e.clientX - rect.left - rect.width/2 : 0;
      const py = e ? e.clientY - rect.top - rect.height/2 : 0;
      x = px - (px-x)*next/zoom;
      y = py - (py-y)*next/zoom;
      zoom = next;
      transform();
    }
    function updateTool() {
      pan.setAttribute('aria-pressed',String(tool));
      frame.classList.toggle('panning',tool || space);
    }
    byId('zoom-in').onclick = () => scale(1.25);
    byId('zoom-out').onclick = () => scale(.8);
    byId('zoom-reset').onclick = () => { zoom = 1; x = y = 0; transform(); };
    pan.onclick = () => { tool = !tool; updateTool(); };
    frame.addEventListener('wheel', e => {
      if (e.ctrlKey || e.metaKey || !e.deltaY || state.draggingPt >= 0) return;
      if (!tool && !space && e.target.closest('.mockup-container') && !e.altKey) return;
      e.preventDefault();
      scale(e.deltaY < 0 ? 1.12 : 1/1.12,e);
    },{passive:false});
    window.addEventListener('keydown',e => {
      if (e.code !== 'Space' || !el.modalBackdrop.hidden || e.target.closest('input,textarea,select,button,summary,[role=option]')) return;
      e.preventDefault();
      space = true;
      updateTool();
    });
    window.addEventListener('keyup',e => {
      if (e.code === 'Space') { space = false; updateTool(); }
    });
    window.addEventListener('blur',()=>{ space = false; drag = null; updateTool(); });
    frame.addEventListener('pointerdown', e => {
      if (e.target === divider || drag || (!space && !tool && e.button !== 1)) return;
      e.preventDefault();
      e.stopPropagation();
      drag = { id:e.pointerId, startX:e.clientX-x, startY:e.clientY-y };
      frame.setPointerCapture(e.pointerId);
    },true);
    frame.addEventListener('pointermove', e => {
      if (drag?.id !== e.pointerId) return;
      e.stopImmediatePropagation();
      x = e.clientX-drag.startX;
      y = e.clientY-drag.startY;
      transform();
    },true);
    frame.addEventListener('lostpointercapture',e => {
      if (drag?.id === e.pointerId) drag = null;
    });
    function position(pct) {
      split = Math.max(2,Math.min(98,Math.round(pct)));
      divider.style.left = split + '%';
      divider.setAttribute('aria-valuenow',String(split));
      transform();
    }
    divider.onpointerdown = e => { divider.setPointerCapture(e.pointerId); e.stopPropagation(); };
    divider.onpointermove = e => {
      e.stopPropagation();
      if (!divider.hasPointerCapture(e.pointerId)) return;
      const r = frame.getBoundingClientRect();
      position((e.clientX-r.left)*100/r.width);
    };
    divider.onkeydown = e => {
      if (e.key === 'ArrowLeft' || e.key === 'ArrowRight') {
        e.preventDefault();
        position(split+(e.key === 'ArrowLeft'?-2:2));
      }
    };
    byId('baseline').onclick = () => { pinBackground(true); showToast(t('edit.saved')); };
    byId('compare').onclick = () => {
      preview.before = preview.before ? null : baseline;
      byId('compare').setAttribute('aria-pressed',String(!!preview.before));
      byId('wipe').hidden = !preview.before;
      position(split);
    };
    new ResizeObserver(transform).observe(frame);
    transform();
  }

  function canMove(from, to) {
    return !!reordered(from, to);
  }

  function bindSorting() {
    let drag = null;
    function finish(commit) {
      if (!drag) return;
      const {from, to, handle, pointer} = drag;
      drag = null;
      if (handle.hasPointerCapture(pointer)) handle.releasePointerCapture(pointer);
      el.layerList.querySelectorAll('.sorting,.insert-before,.insert-after').forEach(row =>
        row.classList.remove('sorting','insert-before','insert-after'));
      if (commit && canMove(from,to)) moveLayer(from, to - from);
    }
    el.layerList.addEventListener('pointerdown', e => {
      const handle = e.target.closest('.drag-grip');
      if (!handle || e.button !== 0 || drag) return;
      const row = handle.closest('li');
      const from = Array.from(el.layerList.children).indexOf(row);
      if (state.theme.layers[from].locked) return;
      e.preventDefault();
      handle.setPointerCapture(e.pointerId);
      drag = { from, to: from, handle, pointer: e.pointerId };
      row.classList.add('sorting');
    });
    el.layerList.addEventListener('pointermove', e => {
      if (!drag || e.pointerId !== drag.pointer) return;
      const rows = Array.from(el.layerList.children);
      const panel = el.layerList.closest('.panel');
      const bounds = panel.getBoundingClientRect();
      if (e.clientY < bounds.top + 34) panel.scrollTop -= 12;
      if (e.clientY > bounds.bottom - 34) panel.scrollTop += 12;
      const to = rows.findIndex(row => {
        const r = row.getBoundingClientRect();
        return e.clientY >= r.top - 3 && e.clientY <= r.bottom + 3 &&
          e.clientX >= bounds.left && e.clientX <= bounds.right;
      });
      rows.forEach(row => row.classList.remove('insert-before','insert-after'));
      drag.to = to;
      if (canMove(drag.from,to)) rows[to].classList.add(to < drag.from ? 'insert-before' : 'insert-after');
    });
    for (const type of ['pointerup','pointercancel','lostpointercapture']) {
      el.layerList.addEventListener(type, e => {
        if (drag?.pointer === e.pointerId) finish(type === 'pointerup');
      });
    }
    document.addEventListener('keydown', e => {
      if (e.key === 'Escape' && drag) { e.stopPropagation(); finish(false); }
    }, true);
    window.addEventListener('blur', () => finish(false));
  }

  function bindFocusMode() {
    const root = document.getElementById('app-shell');
    const preview = el.overlaySelect.closest('label');
    const anchor = document.createComment('preview control');
    preview.before(anchor);
    const toggle = document.getElementById('focus-toggle');
    const left = document.getElementById('focus-layers');
    const right = document.getElementById('focus-inspector');
    let previous = null;
    function panels(l,r) {
      state.leftCollapsed = l;
      state.rightCollapsed = r;
      el.workspace.classList.toggle('collapse-left', l);
      el.workspace.classList.toggle('collapse-right', r);
      for (const b of [left,el.btnToggleLeft]) b.setAttribute('aria-pressed',String(!l));
      for (const b of [right,el.btnToggleRight]) b.setAttribute('aria-pressed',String(!r));
    }
    function setFocus(active) {
      root.classList.toggle('focus-mode', active);
      toggle.setAttribute('aria-pressed',String(active));
      const label = toggle.lastElementChild;
      label.dataset.i18n = active ? 'studio.exit' : 'studio.full';
      label.textContent = t(label.dataset.i18n);
      if (active) {
        previous = [state.leftCollapsed,state.rightCollapsed];
        left.before(preview);
        panels(true,true);
      } else if (previous) {
        anchor.after(preview);
        panels(...previous);
        previous = null;
        toggle.focus();
      }
    }
    function exit() {
      if (document.fullscreenElement === document.documentElement) document.exitFullscreen().catch(() => setFocus(false));
      else setFocus(false);
    }
    toggle.onclick = () => {
      if (previous) return exit();
      setFocus(true);
      // Embedded browsers may only allow the in-page, distraction-free layout.
      if (document.fullscreenEnabled && document.documentElement.requestFullscreen) {
        document.documentElement.requestFullscreen().catch(() => {});
      }
    };
    left.onclick = () => panels(!state.leftCollapsed,state.rightCollapsed);
    right.onclick = () => panels(state.leftCollapsed,!state.rightCollapsed);
    document.addEventListener('fullscreenchange', () => {
      if (previous && !document.fullscreenElement) setFocus(false);
    });
    document.addEventListener('keydown', e => {
      if (previous && e.key === 'Escape' && el.modalBackdrop.hidden && !document.fullscreenElement) exit();
    });
  }

  const motionEditor = window.createMotionEditor({
    state, el, t, currentLayer, checkpoint, changed, renderInspector, renderBezierOverlay,
    selectLayers, ensureCustomModeForLayerEdits, refreshThumbs, picked, renderMockupOverlay,
  });

  function applyClientTokens(style = document.documentElement.style, keyTone = state.tone){
    const tone = client.colors[keyTone];
    const colors = {
      'bg-window':'Window','bg-surface':'Surface','bg-surface-alt':'SurfaceAlt','bg-hover':'Hover',
      text:'Text','text-secondary':'TextSecondary','text-muted':'TextMuted',border:'Border',
      accent:'Accent','accent-soft':'AccentSoft','on-accent':'OnAccent',success:'Success',
      warning:'Warning',danger:'Danger','mk-room-edge':'Stage','mk-room-tile':'Tile',
    };
    for (const [key,role] of Object.entries(colors)) style.setProperty('--'+key,tone[role]);
    for (const [key,toneColors] of Object.entries(client.colors)) {
      style.setProperty('--'+key+'-accent',toneColors.Accent);
    }
    for (const [variant,metrics] of Object.entries(client.metrics)){
      for (const [key,px] of Object.entries(metrics)) style.setProperty('--'+variant+'-'+key,px+'px');
    }
    for (const [role,[px,weight]] of Object.entries(client.fonts)){
      style.setProperty('--'+role+'-size',px+'px');
      style.setProperty('--'+role+'-weight',weight);
    }
  }

  function bootstrap() {
    applyClientTokens();
    byId('seconds').min=client.limits.minDurationSec;
    byId('seconds').max=client.limits.maxDurationSec;
    const size = document.getElementById('canvas-size');
    new ResizeObserver(([entry]) => {
      const { width, height } = entry.contentRect;
      size.textContent = Math.round(width) + ' × ' + Math.round(height);
      requestRender();
    }).observe(el.stageFrame);
    const pref = I18n.getPreference();
    I18n.applyDocument(document);
    populateModes();
    el.langSelect.value = pref;
    I18n.onChange(() => {
      syncHistoryButtons();
      populateModes();
      buildGlassControls();
      renderAll();
    });

    const renderer = new Engine.WebGLThemeRenderer(el.canvas);
    try {
      renderer.init();
      state.engineState = 'standalone';
    } catch (err) {
      state.engineState = 'unavailable';
      showToast(err.message || t('toast.webglInitFail'), 6000);
    }
    state.renderer = renderer;

    buildGlassControls();
    bindEvents();
    bindFocusMode();
    bindSorting();
    bindViewport();
    bindSelection();
    initDraft();
    renderAll();
    startRenderLoop();
    tryProbeOptionalWasm();
  }

  bootstrap();
})();
