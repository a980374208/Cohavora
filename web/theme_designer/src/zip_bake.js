// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Theme Designer — Bake-on-Export, .cohatheme ZIP & cohatheme1: Share Code codec.
// Dual-mode UMD module: runs offline in Browser (<script>) and in Node.js (require).
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    let shadersMod = null;
    try {
      shadersMod = require('./generated_shaders.js');
    } catch (_) {
      shadersMod = null;
    }
    module.exports = factory(shadersMod);
  } else {
    root.CohavoraZipBake = factory(root.CohavoraShaders || null);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (shadersModule) {
  'use strict';

  const SCHEMA = (shadersModule && shadersModule.SCHEMA) || {
    sharePrefix: 'cohatheme1:',
    limits: {
      maxArchiveBytes: 20 * 1024 * 1024,
      maxUnpackedBytes: 64 * 1024 * 1024,
      maxLayers: 8,
      maxParticlesDesktop: 4000,
      maxParticlesMobile: 600,
      maxImagePixels: 8000000,
      maxShareCodeChars: 16384,
      maxThemeJsonBytes: 2 * 1024 * 1024,
      maxShareJsonBytes: 512 * 1024,
      maxZipEntries: 256,
    },
    layerDefaults: {
      type: 'gradient',
      visible: true,
      locked: false,
      opacity: 1.0,
      blend: 'normal',
      speed: 1.0,
      colorStart: '#08172E',
      colorEnd: '#283363',
      angle: 130.0,
      scale: 1.0,
      offsetX: 0.5,
      offsetY: 0.5,
      blurAmount: 0.0,
      count: 550,
      size: 3.0,
      glow: 0.65,
      spread: 0.25,
      density: 1.0,
      motion: 'float',
      shape: 'dot',
      reaction: 'repel',
      radius: 156.0,
      strength: 0.8,
      reboundMs: 750,
      bezierPoints: [5.0, 78.0, 28.0, 6.0, 68.0, 94.0, 95.0, 19.0],
      title: '',
      assetPath: '',
    },
  };

  const LIMITS = Object.assign({
    maxGradientStops: 6,
    maxKeyframesPerLayer: 64,
    minDurationSec: 1,
    maxDurationSec: 60,
  }, SCHEMA.limits);
  const LAYER_DEFAULTS = SCHEMA.layerDefaults;
  const SHARE_PREFIX = SCHEMA.sharePrefix || 'cohatheme1:';
  const KEYFRAME_EASES = ['linear', 'smooth', 'hold'];
  const KEYFRAME_SCALARS = [
    ['opacity', 0, 1],
    ['scale', 0.05, 10],
    ['offsetX', -2, 2],
    ['offsetY', -2, 2],
    ['angle', -360, 360],
    ['size', 0.5, 64],
    ['glow', 0, 2],
  ];

  function parseKeyframeEase(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val <= 2) {
      return KEYFRAME_EASES[val];
    }
    if (typeof val !== 'string') return null;
    const s = val.trim().toLowerCase();
    return KEYFRAME_EASES.indexOf(s) !== -1 ? s : null;
  }

  function arraysNearlyEqual(a, b) {
    if (!Array.isArray(a) || !Array.isArray(b) || a.length !== b.length) return false;
    for (let i = 0; i < a.length; ++i) {
      if (Math.abs(a[i] - b[i]) > 1e-4) return false;
    }
    return true;
  }

  const LAYER_TYPES = [
    'gradient', 'image', 'nebula', 'tide', 'aurora', 'orbit',
    'bokeh', 'contours', 'particles', 'ribbon', 'path',
  ];
  // Legacy numeric enum IDs match C++ LayerType (Moonlight=8 reserved -> 'nebula').
  const LAYER_TYPE_BY_ENUM_ID = [
    'gradient', 'image', 'nebula', 'tide', 'aurora', 'orbit',
    'bokeh', 'contours', 'nebula', 'particles', 'ribbon', 'path',
  ];
  const BLEND_MODES = ['normal', 'additive', 'screen', 'multiply'];
  const PARTICLE_MOTIONS = ['float', 'meteor', 'snow', 'galaxy', 'alongPath'];
  const PARTICLE_SHAPES = ['dot', 'star', 'snowflake', 'streak'];
  const POINTER_REACTIONS = ['none', 'repel', 'attract', 'follow'];
  const TONE_POLICIES = ['auto', 'forceLight', 'forceDark', 'forceTeal'];

  const utf8Encoder = typeof TextEncoder !== 'undefined'
    ? new TextEncoder()
    : {
        encode(str) {
          if (typeof Buffer !== 'undefined') return new Uint8Array(Buffer.from(String(str), 'utf8'));
          const utf8 = unescape(encodeURIComponent(String(str)));
          const out = new Uint8Array(utf8.length);
          for (let i = 0; i < utf8.length; ++i) out[i] = utf8.charCodeAt(i);
          return out;
        },
      };

  const utf8Decoder = typeof TextDecoder !== 'undefined'
    ? new TextDecoder('utf-8', { fatal: false })
    : {
        decode(bytes) {
          if (typeof Buffer !== 'undefined') return Buffer.from(bytes).toString('utf8');
          let s = '';
          for (let i = 0; i < bytes.length; ++i) s += String.fromCharCode(bytes[i]);
          return decodeURIComponent(escape(s));
        },
      };

  function clamp(v, lo, hi) {
    return v < lo ? lo : v > hi ? hi : v;
  }

  function roundFloat(v, decimals = 6) {
    const p = Math.pow(10, decimals);
    return Math.round(v * p) / p;
  }

  function hasNullByte(s) {
    return typeof s === 'string' && s.indexOf('\0') !== -1;
  }

  function containsInlineDataUri(s) {
    if (typeof s !== 'string') return false;
    return /^\s*data:/i.test(s) || /;base64,/i.test(s);
  }

  function isSafeZipEntryPath(path, allowDirTrailingSlash = false) {
    if (typeof path !== 'string' || path.length === 0 || path.length > 256) return false;
    if (path[0] === '/') return false;
    if (path.indexOf('\0') !== -1 || path.indexOf('\\') !== -1 || path.indexOf(':') !== -1) {
      return false;
    }
    let clean = path;
    if (allowDirTrailingSlash && clean.endsWith('/')) {
      clean = clean.slice(0, -1);
      if (clean.length === 0) return false;
    } else if (clean.endsWith('/')) {
      return false;
    }
    const segs = clean.split('/');
    for (let i = 0; i < segs.length; ++i) {
      if (segs[i].length === 0 || segs[i] === '.' || segs[i] === '..') return false;
    }
    return true;
  }

  function parseColorArgb(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val <= 0xffffffff) {
      return val <= 0xffffff ? ((0xff000000 | val) >>> 0) : (val >>> 0);
    }
    if (typeof val !== 'string') return null;
    let s = val.trim();
    if (s.startsWith('#')) s = s.slice(1);
    else if (s.startsWith('0x') || s.startsWith('0X')) s = s.slice(2);
    if (s.length !== 6 && s.length !== 8) return null;
    if (!/^[0-9a-fA-F]+$/.test(s)) return null;
    const parsed = parseInt(s, 16) >>> 0;
    return s.length === 6 ? ((0xff000000 | parsed) >>> 0) : parsed;
  }

  function formatHexColor(argb) {
    const u = (argb >>> 0);
    const hasAlpha = ((u >>> 24) & 0xff) !== 0xff;
    if (hasAlpha) {
      return '#' + u.toString(16).toUpperCase().padStart(8, '0');
    }
    return '#' + (u & 0xffffff).toString(16).toUpperCase().padStart(6, '0');
  }

  function normalizeColorString(val, fallbackHex) {
    const parsed = parseColorArgb(val);
    if (parsed === null) {
      if (fallbackHex !== undefined) return fallbackHex;
      return null;
    }
    return formatHexColor(parsed);
  }

  function parseTonePolicy(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val <= 3) {
      return TONE_POLICIES[val];
    }
    if (typeof val !== 'string') return null;
    const s = val.trim().toLowerCase();
    if (s === 'auto') return 'auto';
    if (s === 'forcelight' || s === 'light') return 'forceLight';
    if (s === 'forcedark' || s === 'dark') return 'forceDark';
    if (s === 'forceteal' || s === 'teal') return 'forceTeal';
    return null;
  }

  function parseLayerType(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val < LAYER_TYPE_BY_ENUM_ID.length) {
      return LAYER_TYPE_BY_ENUM_ID[val];
    }
    if (typeof val !== 'string') return null;
    const s = val.trim().toLowerCase();
    // Mode 2 (Moonlight) is retired/reserved; historical 'moonlight' imports safely map to 'nebula'.
    if (s === 'moonlight') return 'nebula';
    return LAYER_TYPES.indexOf(s) !== -1 ? s : null;
  }

  function parseBlendMode(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val < BLEND_MODES.length) {
      return BLEND_MODES[val];
    }
    if (typeof val !== 'string') return null;
    const s = val.trim().toLowerCase();
    return BLEND_MODES.indexOf(s) !== -1 ? s : null;
  }

  function parseParticleMotion(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val < PARTICLE_MOTIONS.length) {
      return PARTICLE_MOTIONS[val];
    }
    if (typeof val !== 'string') return null;
    const s = val.trim().toLowerCase();
    if (s === 'alongpath' || s === 'along_path') return 'alongPath';
    return PARTICLE_MOTIONS.indexOf(s) !== -1 ? s : null;
  }

  function parseParticleShape(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val < PARTICLE_SHAPES.length) {
      return PARTICLE_SHAPES[val];
    }
    if (typeof val !== 'string') return null;
    const s = val.trim().toLowerCase();
    return PARTICLE_SHAPES.indexOf(s) !== -1 ? s : null;
  }

  function parsePointerReaction(val) {
    if (typeof val === 'number' && Number.isInteger(val) && val >= 0 && val < POINTER_REACTIONS.length) {
      return POINTER_REACTIONS[val];
    }
    if (typeof val !== 'string') return null;
    const s = val.trim().toLowerCase();
    return POINTER_REACTIONS.indexOf(s) !== -1 ? s : null;
  }

  function createDefaultLayer(type = 'gradient', overrides = {}) {
    const t = parseLayerType(type) || 'gradient';
    const d = LAYER_DEFAULTS;
    const layer = {
      type: t,
      visible: d.visible,
      locked: d.locked,
      opacity: d.opacity,
      blend: d.blend,
      speed: d.speed,
      colorStart: d.colorStart,
      colorEnd: d.colorEnd,
      angle: d.angle,
      scale: d.scale,
      offsetX: d.offsetX,
      offsetY: d.offsetY,
      blurAmount: d.blurAmount,
      count: t === 'gradient' || t === 'image' || t === 'path' ? 0 : d.count,
      size: d.size,
      glow: d.glow,
      spread: d.spread,
      density: d.density,
      motion: d.motion,
      shape: d.shape,
      reaction: d.reaction,
      radius: d.radius,
      strength: d.strength,
      reboundMs: d.reboundMs,
      bezierPoints: d.bezierPoints.slice(),
      title: '',
      assetPath: '',
    };
    return Object.assign(layer, overrides || {});
  }

  function validateAndNormalizeLayer(raw) {
    if (!raw || typeof raw !== 'object' || Array.isArray(raw)) {
      return { ok: false, errorCode: 'INVALID_LAYER', safeMessage: 'Each layer must be an object.' };
    }
    const type = parseLayerType(raw.type);
    if (!type) {
      return { ok: false, errorCode: 'INVALID_LAYER_TYPE', safeMessage: 'Missing or invalid layer type.' };
    }

    const d = LAYER_DEFAULTS;
    if (raw.visible !== undefined && typeof raw.visible !== 'boolean') {
      return { ok: false, errorCode: 'INVALID_LAYER', safeMessage: 'visible must be boolean.' };
    }
    if (raw.locked !== undefined && typeof raw.locked !== 'boolean') {
      return { ok: false, errorCode: 'INVALID_LAYER', safeMessage: 'locked must be boolean.' };
    }

    const blend = raw.blend !== undefined ? parseBlendMode(raw.blend) : d.blend;
    if (!blend) return { ok: false, errorCode: 'INVALID_BLEND', safeMessage: 'Invalid layer blend mode.' };

    const motion = raw.motion !== undefined ? parseParticleMotion(raw.motion) : d.motion;
    if (!motion) return { ok: false, errorCode: 'INVALID_MOTION', safeMessage: 'Invalid particle motion.' };

    const shape = raw.shape !== undefined ? parseParticleShape(raw.shape) : d.shape;
    if (!shape) return { ok: false, errorCode: 'INVALID_SHAPE', safeMessage: 'Invalid particle shape.' };

    const reaction = raw.reaction !== undefined ? parsePointerReaction(raw.reaction) : d.reaction;
    if (!reaction) return { ok: false, errorCode: 'INVALID_REACTION', safeMessage: 'Invalid pointer reaction.' };

    const colorStart = raw.colorStart !== undefined ? normalizeColorString(raw.colorStart) : d.colorStart;
    if (!colorStart) return { ok: false, errorCode: 'INVALID_COLOR', safeMessage: 'Invalid colorStart hex color.' };

    const colorEnd = raw.colorEnd !== undefined ? normalizeColorString(raw.colorEnd) : d.colorEnd;
    if (!colorEnd) return { ok: false, errorCode: 'INVALID_COLOR', safeMessage: 'Invalid colorEnd hex color.' };

    function readNum(key, lo, hi, defVal) {
      if (raw[key] === undefined) return { ok: true, value: defVal };
      const v = raw[key];
      if (typeof v !== 'number' || !Number.isFinite(v)) return { ok: false };
      return { ok: true, value: roundFloat(clamp(v, lo, hi), 5) };
    }

    const numSpecs = [
      ['opacity', 0, 1, d.opacity],
      ['speed', 0, 5, d.speed],
      ['angle', -360, 360, d.angle],
      ['scale', 0.05, 10, d.scale],
      ['offsetX', -2, 2, d.offsetX],
      ['offsetY', -2, 2, d.offsetY],
      ['blurAmount', 0, 64, d.blurAmount],
      ['size', 0.5, 64, d.size],
      ['glow', 0, 2, d.glow],
      ['spread', 0, 2, d.spread],
      ['density', 0, 4, d.density],
      ['radius', 0, 1000, d.radius],
      ['strength', 0, 2, d.strength],
    ];
    const numOut = {};
    for (let i = 0; i < numSpecs.length; ++i) {
      const [key, lo, hi, defVal] = numSpecs[i];
      const r = readNum(key, lo, hi, defVal);
      if (!r.ok) {
        return { ok: false, errorCode: 'INVALID_NUMBER', safeMessage: `Invalid numeric layer parameter: ${key}` };
      }
      numOut[key] = r.value;
    }

    const nonParticle =
      type === 'gradient' ||
      type === 'image' ||
      type === 'ribbon' ||
      type === 'path' ||
      type === 'contours';
    let count = nonParticle ? 0 : d.count;
    if (raw.count !== undefined) {
      if (typeof raw.count !== 'number' || !Number.isInteger(raw.count)) {
        return { ok: false, errorCode: 'INVALID_COUNT', safeMessage: 'Invalid particle count.' };
      }
      count = clamp(raw.count, 0, LIMITS.maxParticlesDesktop);
    }

    let reboundMs = d.reboundMs;
    if (raw.reboundMs !== undefined) {
      if (typeof raw.reboundMs !== 'number' || !Number.isInteger(raw.reboundMs)) {
        return { ok: false, errorCode: 'INVALID_NUMBER', safeMessage: 'Invalid reboundMs.' };
      }
      reboundMs = clamp(raw.reboundMs, 50, 5000);
    }

    let bezierPoints = d.bezierPoints.slice();
    if (raw.bezierPoints !== undefined) {
      if (!Array.isArray(raw.bezierPoints) || raw.bezierPoints.length !== 8) {
        return { ok: false, errorCode: 'INVALID_BEZIER', safeMessage: 'bezierPoints must have 8 numbers.' };
      }
      bezierPoints = [];
      for (let i = 0; i < 8; ++i) {
        const pt = raw.bezierPoints[i];
        if (typeof pt !== 'number' || !Number.isFinite(pt)) {
          return { ok: false, errorCode: 'INVALID_BEZIER', safeMessage: 'Non-finite bezier point.' };
        }
        bezierPoints.push(roundFloat(clamp(pt, -50, 150), 4));
      }
    }

    let title = '';
    if (raw.title !== undefined) {
      if (typeof raw.title !== 'string' || raw.title.length > 128 || hasNullByte(raw.title)) {
        return { ok: false, errorCode: 'INVALID_LAYER', safeMessage: 'Invalid layer title.' };
      }
      title = raw.title;
    }

    let assetPath = '';
    if (raw.assetPath !== undefined) {
      if (typeof raw.assetPath !== 'string' || containsInlineDataUri(raw.assetPath)) {
        return { ok: false, errorCode: 'INVALID_ASSET_PATH', safeMessage: 'Invalid or inline assetPath.' };
      }
      if (raw.assetPath.length > 0 && !isSafeZipEntryPath(raw.assetPath, false)) {
        return { ok: false, errorCode: 'UNSAFE_ASSET_PATH', safeMessage: 'Unsafe layer assetPath rejected.' };
      }
      assetPath = raw.assetPath;
    }

    const maxStops = LIMITS.maxGradientStops || 6;
    let gradientStops = null;
    if (raw.gradientStops !== undefined) {
      if (!Array.isArray(raw.gradientStops) || raw.gradientStops.length > maxStops) {
        return {
          ok: false,
          errorCode: 'INVALID_GRADIENT_STOPS',
          safeMessage: `gradientStops must be an array of at most ${maxStops} stops.`,
        };
      }
      gradientStops = [];
      let prevPos = 0;
      for (let i = 0; i < raw.gradientStops.length; ++i) {
        const st = raw.gradientStops[i];
        if (!st || typeof st !== 'object' || Array.isArray(st)) {
          return { ok: false, errorCode: 'INVALID_GRADIENT_STOPS', safeMessage: 'Each gradient stop must be an object.' };
        }
        if (typeof st.pos !== 'number' || !Number.isFinite(st.pos) || st.pos <= 0 || st.pos >= 100 || st.pos <= prevPos) {
          return { ok: false, errorCode: 'INVALID_GRADIENT_STOPS', safeMessage: 'Gradient stop pos must be strictly ascending in (0, 100).' };
        }
        const col = normalizeColorString(st.color);
        if (!col) {
          return { ok: false, errorCode: 'INVALID_GRADIENT_STOPS', safeMessage: 'Invalid gradient stop color.' };
        }
        prevPos = st.pos;
        gradientStops.push({ pos: roundFloat(st.pos, 4), color: col });
      }
    }

    const maxKeyframes = LIMITS.maxKeyframesPerLayer || 64;
    let keyframes = null;
    if (raw.keyframes !== undefined) {
      if (!Array.isArray(raw.keyframes) || raw.keyframes.length > maxKeyframes) {
        return {
          ok: false,
          errorCode: 'INVALID_KEYFRAMES',
          safeMessage: `keyframes must be an array of at most ${maxKeyframes} items.`,
        };
      }
      const needsBezier = type === 'ribbon' || type === 'path' || type === 'particles';
      keyframes = [];
      let prevAt = -1;
      for (let i = 0; i < raw.keyframes.length; ++i) {
        const kj = raw.keyframes[i];
        if (!kj || typeof kj !== 'object' || Array.isArray(kj)) {
          return { ok: false, errorCode: 'INVALID_KEYFRAMES', safeMessage: 'Each keyframe must be an object.' };
        }
        if (!Number.isInteger(kj.at) || kj.at < 0 || kj.at > 1000 || kj.at <= prevAt) {
          return { ok: false, errorCode: 'INVALID_KEYFRAMES', safeMessage: 'Keyframe at must be strictly ascending integer in [0, 1000].' };
        }
        let ease = 'linear';
        if (kj.ease !== undefined) {
          const parsedEase = parseKeyframeEase(kj.ease);
          if (!parsedEase) {
            return { ok: false, errorCode: 'INVALID_KEYFRAMES', safeMessage: 'Invalid keyframe ease.' };
          }
          ease = parsedEase;
        }
        const normKf = { at: kj.at, ease };
        for (let si = 0; si < KEYFRAME_SCALARS.length; ++si) {
          const [key, lo, hi] = KEYFRAME_SCALARS[si];
          if (kj[key] === undefined) {
            normKf[key] = numOut[key];
          } else {
            if (typeof kj[key] !== 'number' || !Number.isFinite(kj[key])) {
              return { ok: false, errorCode: 'INVALID_KEYFRAMES', safeMessage: `Invalid numeric keyframe property: ${key}` };
            }
            normKf[key] = roundFloat(clamp(kj[key], lo, hi), 5);
          }
        }
        let kfBezier = bezierPoints.slice();
        if (kj.bezierPoints !== undefined) {
          if (!Array.isArray(kj.bezierPoints) || kj.bezierPoints.length !== 8) {
            return { ok: false, errorCode: 'INVALID_KEYFRAMES', safeMessage: 'Keyframe bezierPoints must have 8 numbers.' };
          }
          kfBezier = [];
          for (let bi = 0; bi < 8; ++bi) {
            const pt = kj.bezierPoints[bi];
            if (typeof pt !== 'number' || !Number.isFinite(pt)) {
              return { ok: false, errorCode: 'INVALID_KEYFRAMES', safeMessage: 'Non-finite keyframe bezier point.' };
            }
            kfBezier.push(roundFloat(clamp(pt, -50, 150), 4));
          }
        }
        if (needsBezier || !arraysNearlyEqual(kfBezier, bezierPoints)) {
          normKf.bezierPoints = kfBezier;
        }
        prevAt = kj.at;
        keyframes.push(normKf);
      }
    }

    const layer = {
      type,
      visible: raw.visible !== undefined ? raw.visible : d.visible,
      locked: raw.locked !== undefined ? raw.locked : d.locked,
      opacity: numOut.opacity,
      blend,
      speed: numOut.speed,
      colorStart,
      colorEnd,
      angle: numOut.angle,
      scale: numOut.scale,
      offsetX: numOut.offsetX,
      offsetY: numOut.offsetY,
      blurAmount: numOut.blurAmount,
      count,
      size: numOut.size,
      glow: numOut.glow,
      spread: numOut.spread,
      density: numOut.density,
      motion,
      shape,
      reaction,
      radius: numOut.radius,
      strength: numOut.strength,
      reboundMs,
      bezierPoints,
    };
    if (title) layer.title = title;
    if (assetPath) layer.assetPath = assetPath;
    if (gradientStops && gradientStops.length > 0) layer.gradientStops = gradientStops;
    if (keyframes && keyframes.length > 0) layer.keyframes = keyframes;

    return { ok: true, layer };
  }

  function validateAndNormalizeTheme(raw) {
    if (!raw || typeof raw !== 'object' || Array.isArray(raw)) {
      return { ok: false, errorCode: 'INVALID_JSON', safeMessage: 'Theme must be a JSON object.' };
    }
    if (!Number.isInteger(raw.version) || raw.version !== 1) {
      return { ok: false, errorCode: 'INVALID_VERSION', safeMessage: 'Unsupported or missing theme version (expected 1).' };
    }

    function readText(key) {
      if (raw[key] === undefined) return { ok: true, value: '' };
      const s = raw[key];
      if (typeof s !== 'string' || s.length > 128 || hasNullByte(s) || containsInlineDataUri(s)) {
        return { ok: false };
      }
      return { ok: true, value: s };
    }

    const idRes = readText('id');
    const nameRes = readText('name');
    const authorRes = readText('author');
    if (!idRes.ok || !nameRes.ok || !authorRes.ok) {
      return { ok: false, errorCode: 'INVALID_METADATA', safeMessage: 'Invalid id, name, or author field.' };
    }

    let tonePolicy = 'auto';
    if (raw.tonePolicy !== undefined) {
      const tp = parseTonePolicy(raw.tonePolicy);
      if (!tp) return { ok: false, errorCode: 'INVALID_TONE_POLICY', safeMessage: 'Invalid tonePolicy value.' };
      tonePolicy = tp;
    }

    let background = '#041120';
    if (raw.backgroundRgb !== undefined) {
      const c = normalizeColorString(raw.backgroundRgb);
      if (!c) return { ok: false, errorCode: 'INVALID_COLOR', safeMessage: 'Invalid backgroundRgb color.' };
      background = c;
    } else if (raw.background !== undefined) {
      if (raw.background && typeof raw.background === 'object' && !Array.isArray(raw.background)) {
        const src = raw.background.color !== undefined ? raw.background.color : raw.background.rgb;
        if (src !== undefined) {
          const c = normalizeColorString(src);
          if (!c) return { ok: false, errorCode: 'INVALID_COLOR', safeMessage: 'Invalid background color.' };
          background = c;
        }
      } else {
        const c = normalizeColorString(raw.background);
        if (!c) return { ok: false, errorCode: 'INVALID_COLOR', safeMessage: 'Invalid background color.' };
        background = c;
      }
    }

    const glass = {};
    if (raw.glass !== undefined) {
      if (!raw.glass || typeof raw.glass !== 'object' || Array.isArray(raw.glass)) {
        return { ok: false, errorCode: 'INVALID_GLASS', safeMessage: 'glass must be an object.' };
      }
      const glassKeys = [
        'headerOpacity', 'sidebarOpacity', 'cardOpacity',
        'bubbleOpacity', 'inputOpacity', 'popupOpacity',
      ];
      for (let i = 0; i < glassKeys.length; ++i) {
        const k = glassKeys[i];
        if (raw.glass[k] !== undefined) {
          const v = raw.glass[k];
          if (typeof v !== 'number' || !Number.isFinite(v)) {
            return { ok: false, errorCode: 'INVALID_GLASS', safeMessage: `Invalid glass.${k}` };
          }
          if (v >= 0) glass[k] = roundFloat(clamp(v, 0, 1), 4);
        }
      }
    }

    let luminance = null;
    if (raw.luminance !== undefined) {
      const lum = raw.luminance;
      if (!lum || typeof lum !== 'object' || Array.isArray(lum)) {
        return { ok: false, errorCode: 'INVALID_LUMINANCE', safeMessage: 'luminance must be an object.' };
      }
      luminance = { meanLuma: -1, variance: 0, recommendedMinScrim: 0 };
      if (lum.meanLuma !== undefined) {
        if (typeof lum.meanLuma !== 'number' || !Number.isFinite(lum.meanLuma)) {
          return { ok: false, errorCode: 'INVALID_LUMINANCE', safeMessage: 'Invalid meanLuma.' };
        }
        luminance.meanLuma = lum.meanLuma < 0 ? -1 : roundFloat(clamp(lum.meanLuma, 0, 1), 6);
      }
      if (lum.variance !== undefined) {
        if (typeof lum.variance !== 'number' || !Number.isFinite(lum.variance)) {
          return { ok: false, errorCode: 'INVALID_LUMINANCE', safeMessage: 'Invalid variance.' };
        }
        luminance.variance = roundFloat(clamp(lum.variance, 0, 1), 6);
      }
      if (lum.recommendedMinScrim !== undefined) {
        if (typeof lum.recommendedMinScrim !== 'number' || !Number.isFinite(lum.recommendedMinScrim)) {
          return { ok: false, errorCode: 'INVALID_LUMINANCE', safeMessage: 'Invalid recommendedMinScrim.' };
        }
        luminance.recommendedMinScrim = roundFloat(clamp(lum.recommendedMinScrim, 0, 1), 6);
      }
    }

    const layers = [];
    if (raw.layers !== undefined) {
      if (!Array.isArray(raw.layers)) {
        return { ok: false, errorCode: 'INVALID_LAYERS', safeMessage: 'layers must be an array.' };
      }
      if (raw.layers.length > LIMITS.maxLayers) {
        return {
          ok: false,
          errorCode: 'TOO_MANY_LAYERS',
          safeMessage: `Theme exceeds maximum of ${LIMITS.maxLayers} layers.`,
        };
      }
      for (let i = 0; i < raw.layers.length; ++i) {
        const res = validateAndNormalizeLayer(raw.layers[i]);
        if (!res.ok) return res;
        layers.push(res.layer);
      }
    }

    let timeline = null;
    if (raw.timeline !== undefined) {
      if (!raw.timeline || typeof raw.timeline !== 'object' || Array.isArray(raw.timeline)) {
        return { ok: false, errorCode: 'INVALID_TIMELINE', safeMessage: 'timeline must be an object.' };
      }
      const minDur = LIMITS.minDurationSec || 1;
      const maxDur = LIMITS.maxDurationSec || 60;
      let durationSec = 8;
      if (raw.timeline.durationSec !== undefined) {
        if (typeof raw.timeline.durationSec !== 'number' || !Number.isFinite(raw.timeline.durationSec)) {
          return { ok: false, errorCode: 'INVALID_TIMELINE', safeMessage: 'Invalid timeline.durationSec.' };
        }
        durationSec = roundFloat(clamp(raw.timeline.durationSec, minDur, maxDur), 4);
      }
      let loop = true;
      if (raw.timeline.loop !== undefined) {
        if (typeof raw.timeline.loop !== 'boolean') {
          return { ok: false, errorCode: 'INVALID_TIMELINE', safeMessage: 'timeline.loop must be boolean.' };
        }
        loop = raw.timeline.loop;
      }
      timeline = { durationSec, loop };
    }

    const hasAnyKeyframes = layers.some((l) => Array.isArray(l.keyframes) && l.keyframes.length > 0);
    if (!timeline && hasAnyKeyframes) {
      timeline = { durationSec: 8, loop: true };
    }

    const normalized = { version: 1 };
    if (idRes.value) normalized.id = idRes.value;
    if (nameRes.value) normalized.name = nameRes.value;
    if (authorRes.value) normalized.author = authorRes.value;
    normalized.tonePolicy = tonePolicy;
    normalized.background = background;
    if (timeline && (hasAnyKeyframes || timeline.durationSec !== 8 || !timeline.loop)) {
      normalized.timeline = timeline;
    }
    if (Object.keys(glass).length > 0) normalized.glass = glass;
    if (luminance && luminance.meanLuma >= 0) normalized.luminance = luminance;
    normalized.layers = layers;

    return { ok: true, theme: normalized };
  }

  function serializeThemeJson(rawTheme, options = {}) {
    const includeLuminance = options.includeLuminance !== false;
    const res = validateAndNormalizeTheme(rawTheme);
    if (!res.ok) return res;
    const out = Object.assign({}, res.theme);
    if (!includeLuminance) delete out.luminance;
    const json = JSON.stringify(out);
    if (utf8Encoder.encode(json).length > (options.maxBytes || LIMITS.maxThemeJsonBytes)) {
      return { ok: false, errorCode: 'JSON_TOO_LARGE', safeMessage: 'Serialized theme JSON exceeds limit.' };
    }
    return { ok: true, json, theme: out };
  }

  function serializeLayerTemplate(layer) {
    const res = validateAndNormalizeLayer(layer);
    if (!res.ok) return res;
    const template = Object.assign({ cohalayerVersion: 1 }, res.layer);
    return { ok: true, json: JSON.stringify(template, null, 2), layer: res.layer };
  }

  function parseLayerTemplate(jsonText) {
    let parsed;
    try {
      parsed = typeof jsonText === 'string' ? JSON.parse(jsonText) : jsonText;
    } catch (_) {
      return { ok: false, errorCode: 'INVALID_JSON', safeMessage: 'Malformed .cohalayer.json text.' };
    }
    return validateAndNormalizeLayer(parsed);
  }

  // --- Luminance & Bake-on-Export Image Processing ---

  function computeLuminanceStatsRgba(rgba, width, height) {
    if (!rgba || width <= 0 || height <= 0) {
      return { meanLuma: -1, variance: 0, recommendedMinScrim: 0 };
    }
    const totalPx = width * height;
    if (totalPx <= 0 || totalPx > LIMITS.maxImagePixels || rgba.length < totalPx * 4) {
      return { meanLuma: -1, variance: 0, recommendedMinScrim: 0 };
    }
    let sum = 0;
    let sumSq = 0;
    for (let i = 0; i < totalPx; ++i) {
      const off = i * 4;
      const luma = (0.2126 * rgba[off] + 0.7152 * rgba[off + 1] + 0.0722 * rgba[off + 2]) / 255.0;
      sum += luma;
      sumSq += luma * luma;
    }
    const mean = clamp(sum / totalPx, 0, 1);
    const variance = clamp(Math.max(0, (sumSq / totalPx) - mean * mean), 0, 1);
    const recommendedMinScrim = clamp(mean * 0.55 + Math.sqrt(variance) * 0.35, 0, 0.80);
    return {
      meanLuma: roundFloat(mean, 6),
      variance: roundFloat(variance, 6),
      recommendedMinScrim: roundFloat(recommendedMinScrim, 6),
    };
  }

  function boxBlurHorizontal(src, dst, w, h, radius) {
    const div = radius * 2 + 1;
    for (let y = 0; y < h; ++y) {
      const rowOff = y * w * 4;
      let sumR = 0, sumG = 0, sumB = 0, sumA = 0;
      for (let i = -radius; i <= radius; ++i) {
        const sx = clamp(i, 0, w - 1);
        const p = rowOff + sx * 4;
        sumR += src[p];
        sumG += src[p + 1];
        sumB += src[p + 2];
        sumA += src[p + 3];
      }
      for (let x = 0; x < w; ++x) {
        const o = rowOff + x * 4;
        dst[o] = (sumR / div) | 0;
        dst[o + 1] = (sumG / div) | 0;
        dst[o + 2] = (sumB / div) | 0;
        dst[o + 3] = (sumA / div) | 0;
        const addX = clamp(x + radius + 1, 0, w - 1);
        const remX = clamp(x - radius, 0, w - 1);
        const pa = rowOff + addX * 4;
        const pr = rowOff + remX * 4;
        sumR += src[pa] - src[pr];
        sumG += src[pa + 1] - src[pr + 1];
        sumB += src[pa + 2] - src[pr + 2];
        sumA += src[pa + 3] - src[pr + 3];
      }
    }
  }

  function boxBlurVertical(src, dst, w, h, radius) {
    const div = radius * 2 + 1;
    const stride = w * 4;
    for (let x = 0; x < w; ++x) {
      let sumR = 0, sumG = 0, sumB = 0, sumA = 0;
      for (let i = -radius; i <= radius; ++i) {
        const sy = clamp(i, 0, h - 1);
        const p = sy * stride + x * 4;
        sumR += src[p];
        sumG += src[p + 1];
        sumB += src[p + 2];
        sumA += src[p + 3];
      }
      for (let y = 0; y < h; ++y) {
        const o = y * stride + x * 4;
        dst[o] = (sumR / div) | 0;
        dst[o + 1] = (sumG / div) | 0;
        dst[o + 2] = (sumB / div) | 0;
        dst[o + 3] = (sumA / div) | 0;
        const addY = clamp(y + radius + 1, 0, h - 1);
        const remY = clamp(y - radius, 0, h - 1);
        const pa = addY * stride + x * 4;
        const pr = remY * stride + x * 4;
        sumR += src[pa] - src[pr];
        sumG += src[pa + 1] - src[pr + 1];
        sumB += src[pa + 2] - src[pr + 2];
        sumA += src[pa + 3] - src[pr + 3];
      }
    }
  }

  function blur3PassRgba(rgba, w, h, radiusPx) {
    if (!rgba || radiusPx <= 0 || w <= 1 || h <= 1) return rgba;
    const r = clamp(Math.round(radiusPx), 1, 32);
    let scratch = new Uint8Array(rgba.length);
    for (let pass = 0; pass < 3; ++pass) {
      boxBlurHorizontal(rgba, scratch, w, h, r);
      boxBlurVertical(scratch, rgba, w, h, r);
    }
    scratch = null;
    return rgba;
  }

  function applyBrightnessRgba(rgba, brightnessPercent) {
    const pct = clamp(Math.round(brightnessPercent), 20, 150);
    if (pct === 100) return rgba;
    const factor = pct / 100.0;
    for (let i = 0; i + 3 < rgba.length; i += 4) {
      rgba[i] = clamp(Math.round(rgba[i] * factor), 0, 255);
      rgba[i + 1] = clamp(Math.round(rgba[i + 1] * factor), 0, 255);
      rgba[i + 2] = clamp(Math.round(rgba[i + 2] * factor), 0, 255);
    }
    return rgba;
  }

  function boundedScaledSize(origW, origH, maxW, maxH, maxPixels = LIMITS.maxImagePixels) {
    if (origW <= 0 || origH <= 0) return { width: maxW, height: maxH };
    let scale = 1.0;
    if (origW > maxW) scale = Math.min(scale, maxW / origW);
    if (origH > maxH) scale = Math.min(scale, maxH / origH);
    const pixels = origW * scale * origH * scale;
    if (pixels > maxPixels) {
      scale *= Math.sqrt(maxPixels / pixels);
    }
    return {
      width: Math.max(1, Math.floor(origW * scale)),
      height: Math.max(1, Math.floor(origH * scale)),
    };
  }

  function isValidWebpHeader(bytes) {
    return bytes && bytes.length >= 16 &&
      bytes[0] === 0x52 && bytes[1] === 0x49 && bytes[2] === 0x46 && bytes[3] === 0x46 &&
      bytes[8] === 0x57 && bytes[9] === 0x45 && bytes[10] === 0x42 && bytes[11] === 0x50;
  }

  async function canvasToWebpBytes(canvas, quality) {
    let blob = null;
    if (typeof canvas.convertToBlob === 'function') {
      blob = await canvas.convertToBlob({ type: 'image/webp', quality });
    } else if (typeof canvas.toBlob === 'function') {
      blob = await new Promise((resolve) => canvas.toBlob(resolve, 'image/webp', quality));
    }
    if (!blob) throw new Error('Canvas failed to encode WebP blob.');
    const buf = new Uint8Array(await blob.arrayBuffer());
    if (!isValidWebpHeader(buf)) {
      throw new Error(`Browser produced non-WebP output (mime=${blob.type || 'unknown'}).`);
    }
    return buf;
  }

  async function bakeWallpaperAssets(imageSource, options = {}) {
    if (!imageSource || typeof document === 'undefined') {
      throw new Error('bakeWallpaperAssets requires a browser DOM environment and image source.');
    }
    const srcW = imageSource.naturalWidth || imageSource.videoWidth || imageSource.width;
    const srcH = imageSource.naturalHeight || imageSource.videoHeight || imageSource.height;
    if (!srcW || !srcH) throw new Error('Invalid wallpaper dimensions.');

    const blurRadiusPx = clamp(Math.round(options.blurRadiusPx || 0), 0, 32);
    const brightnessPercent = clamp(Math.round(options.brightnessPercent || 100), 20, 150);

    const deskSize = boundedScaledSize(srcW, srcH, 2560, 1440, LIMITS.maxImagePixels);
    const deskCanvas = document.createElement('canvas');
    deskCanvas.width = deskSize.width;
    deskCanvas.height = deskSize.height;
    const deskCtx = deskCanvas.getContext('2d', { willReadFrequently: true });
    deskCtx.imageSmoothingEnabled = true;
    deskCtx.imageSmoothingQuality = 'high';
    deskCtx.drawImage(imageSource, 0, 0, deskSize.width, deskSize.height);

    let imgData = deskCtx.getImageData(0, 0, deskSize.width, deskSize.height);
    if (brightnessPercent !== 100) {
      applyBrightnessRgba(imgData.data, brightnessPercent);
    }
    if (blurRadiusPx > 0) {
      blur3PassRgba(imgData.data, deskSize.width, deskSize.height, blurRadiusPx);
    }
    if (brightnessPercent !== 100 || blurRadiusPx > 0) {
      deskCtx.putImageData(imgData, 0, 0);
    }

    const luminance = computeLuminanceStatsRgba(imgData.data, deskSize.width, deskSize.height);
    imgData = null;

    const bgDesktopWebp = await canvasToWebpBytes(deskCanvas, 0.86);

    const mobSize = boundedScaledSize(deskSize.width, deskSize.height, 1080, 1920, 1080 * 1920);
    const mobCanvas = document.createElement('canvas');
    mobCanvas.width = mobSize.width;
    mobCanvas.height = mobSize.height;
    const mobCtx = mobCanvas.getContext('2d');
    mobCtx.imageSmoothingEnabled = true;
    mobCtx.imageSmoothingQuality = 'high';
    mobCtx.drawImage(deskCanvas, 0, 0, mobSize.width, mobSize.height);
    const bgMobileWebp = await canvasToWebpBytes(mobCanvas, 0.82);
    mobCanvas.width = 0;
    mobCanvas.height = 0;

    const posterSize = boundedScaledSize(deskSize.width, deskSize.height, 320, 180, 320 * 180);
    const posterCanvas = document.createElement('canvas');
    posterCanvas.width = posterSize.width;
    posterCanvas.height = posterSize.height;
    const posterCtx = posterCanvas.getContext('2d');
    posterCtx.imageSmoothingEnabled = true;
    posterCtx.imageSmoothingQuality = 'high';
    posterCtx.drawImage(deskCanvas, 0, 0, posterSize.width, posterSize.height);
    const posterWebp = await canvasToWebpBytes(posterCanvas, 0.80);
    posterCanvas.width = 0;
    posterCanvas.height = 0;

    deskCanvas.width = 0;
    deskCanvas.height = 0;

    return {
      desktopWidth: deskSize.width,
      desktopHeight: deskSize.height,
      mobileWidth: mobSize.width,
      mobileHeight: mobSize.height,
      posterWidth: posterSize.width,
      posterHeight: posterSize.height,
      luminance,
      bgDesktopWebp,
      bgMobileWebp,
      posterWebp,
    };
  }

  // --- IEEE 802.3 CRC-32 & Adler-32 ---

  const CRC32_TABLE = (function () {
    const tbl = new Uint32Array(256);
    for (let i = 0; i < 256; ++i) {
      let c = i;
      for (let b = 0; b < 8; ++b) {
        c = (c & 1) ? (0xedb88320 ^ (c >>> 1)) : (c >>> 1);
      }
      tbl[i] = c >>> 0;
    }
    return tbl;
  })();

  function crc32(bytes) {
    let crc = 0xffffffff;
    for (let i = 0; i < bytes.length; ++i) {
      crc = CRC32_TABLE[(crc ^ bytes[i]) & 0xff] ^ (crc >>> 8);
    }
    return (crc ^ 0xffffffff) >>> 0;
  }

  function adler32(bytes) {
    let s1 = 1;
    let s2 = 0;
    for (let i = 0; i < bytes.length; ++i) {
      s1 = (s1 + bytes[i]) % 65521;
      s2 = (s2 + s1) % 65521;
    }
    return ((s2 << 16) | s1) >>> 0;
  }

  // --- Synchronous Pure-JS RFC 1951 DEFLATE (LZ77 + Fixed Huffman) & RFC 1950 ZLIB ---

  const LEN_BASE = [
    3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
    35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258,
  ];
  const LEN_EXTRA = [
    0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
    3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0,
  ];
  const DIST_BASE = [
    1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
    257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577,
  ];
  const DIST_EXTRA = [
    0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
    7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13,
  ];
  const CL_ORDER = [16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15];

  function deflateRaw(input) {
    const src = input instanceof Uint8Array ? input : new Uint8Array(input);
    const out = [];
    let bitBuf = 0;
    let bitCnt = 0;

    function writeBits(val, n) {
      bitBuf |= (val & ((1 << n) - 1)) << bitCnt;
      bitCnt += n;
      while (bitCnt >= 8) {
        out.push(bitBuf & 0xff);
        bitBuf >>>= 8;
        bitCnt -= 8;
      }
    }

    function writeHuff(code, n) {
      let rev = 0;
      for (let i = 0; i < n; ++i) {
        if ((code >>> i) & 1) rev |= (1 << (n - 1 - i));
      }
      writeBits(rev, n);
    }

    function emitLit(b) {
      if (b <= 143) writeHuff(0x30 + b, 8);
      else writeHuff(0x190 + (b - 144), 9);
    }

    function emitMatch(length, dist) {
      let li = 28;
      for (let i = 0; i < LEN_BASE.length; ++i) {
        if (i + 1 === LEN_BASE.length || length < LEN_BASE[i + 1]) {
          li = i;
          break;
        }
      }
      const sym = 257 + li;
      if (sym <= 279) writeHuff(sym - 256, 7);
      else writeHuff(0xc0 + (sym - 280), 8);
      if (LEN_EXTRA[li] > 0) writeBits(length - LEN_BASE[li], LEN_EXTRA[li]);

      let di = 29;
      for (let i = 0; i < DIST_BASE.length; ++i) {
        if (i + 1 === DIST_BASE.length || dist < DIST_BASE[i + 1]) {
          di = i;
          break;
        }
      }
      writeHuff(di, 5);
      if (DIST_EXTRA[di] > 0) writeBits(dist - DIST_BASE[di], DIST_EXTRA[di]);
    }

    writeBits(1, 1); // BFINAL = 1
    writeBits(1, 2); // BTYPE = 01 (Fixed Huffman)

    const n = src.length;
    const head = new Int32Array(32768).fill(-1);
    const prev = new Int32Array(n).fill(-1);

    function hash3(pos) {
      return (((src[pos] << 10) ^ (src[pos + 1] << 5) ^ src[pos + 2]) & 0x7fff);
    }

    let pos = 0;
    while (pos < n) {
      let bestLen = 0;
      let bestDist = 0;
      if (pos + 2 < n) {
        const h = hash3(pos);
        let cand = head[h];
        prev[pos] = cand;
        head[h] = pos;
        let chain = 0;
        const maxBack = Math.max(0, pos - 32768);
        while (cand >= maxBack && chain < 32) {
          if (src[cand + bestLen] === src[pos + bestLen] && src[cand] === src[pos]) {
            let len = 0;
            const limit = Math.min(258, n - pos);
            while (len < limit && src[cand + len] === src[pos + len]) ++len;
            if (len >= 3 && len > bestLen) {
              bestLen = len;
              bestDist = pos - cand;
              if (bestLen === 258) break;
            }
          }
          cand = prev[cand];
          ++chain;
        }
      }

      if (bestLen >= 3) {
        emitMatch(bestLen, bestDist);
        const end = Math.min(pos + bestLen, n - 2);
        for (let k = pos + 1; k < end; ++k) {
          const hk = hash3(k);
          prev[k] = head[hk];
          head[hk] = k;
        }
        pos += bestLen;
      } else {
        emitLit(src[pos]);
        ++pos;
      }
    }

    writeHuff(0, 7); // End of block (256)
    if (bitCnt > 0) out.push(bitBuf & 0xff);
    return new Uint8Array(out);
  }

  function deflateZlib(input) {
    const src = input instanceof Uint8Array ? input : new Uint8Array(input);
    const raw = deflateRaw(src);
    const out = new Uint8Array(2 + raw.length + 4);
    out[0] = 0x78;
    out[1] = 0x9c;
    out.set(raw, 2);
    const adler = adler32(src);
    const tail = 2 + raw.length;
    out[tail] = (adler >>> 24) & 0xff;
    out[tail + 1] = (adler >>> 16) & 0xff;
    out[tail + 2] = (adler >>> 8) & 0xff;
    out[tail + 3] = adler & 0xff;
    return out;
  }

  function buildHuffDecoder(lengths) {
    const maxBits = 15;
    const blCount = new Int32Array(maxBits + 1);
    for (let i = 0; i < lengths.length; ++i) {
      if (lengths[i] > 0) blCount[lengths[i]]++;
    }
    const nextCode = new Int32Array(maxBits + 1);
    let code = 0;
    for (let bits = 1; bits <= maxBits; ++bits) {
      code = (code + blCount[bits - 1]) << 1;
      nextCode[bits] = code;
    }
    const map = new Map();
    for (let sym = 0; sym < lengths.length; ++sym) {
      const len = lengths[sym];
      if (len > 0) {
        const c = nextCode[len]++;
        map.set((len << 16) | c, sym);
      }
    }
    return { map, maxBits };
  }

  const FIXED_LIT_DECODER = (function () {
    const lengths = new Uint8Array(288);
    for (let i = 0; i <= 143; ++i) lengths[i] = 8;
    for (let i = 144; i <= 255; ++i) lengths[i] = 9;
    for (let i = 256; i <= 279; ++i) lengths[i] = 7;
    for (let i = 280; i <= 287; ++i) lengths[i] = 8;
    return buildHuffDecoder(lengths);
  })();

  const FIXED_DIST_DECODER = (function () {
    const lengths = new Uint8Array(32);
    lengths.fill(5);
    return buildHuffDecoder(lengths);
  })();

  function inflateRaw(input, maxOutBytes = LIMITS.maxUnpackedBytes) {
    const src = input instanceof Uint8Array ? input : new Uint8Array(input);
    let bytePos = 0;
    let bitBuf = 0;
    let bitCnt = 0;

    function needBits(n) {
      while (bitCnt < n) {
        if (bytePos >= src.length) throw new Error('DEFLATE_TRUNCATED');
        bitBuf |= src[bytePos++] << bitCnt;
        bitCnt += 8;
      }
    }

    function readBits(n) {
      if (n === 0) return 0;
      needBits(n);
      const val = bitBuf & ((1 << n) - 1);
      bitBuf >>>= n;
      bitCnt -= n;
      return val;
    }

    function decodeHuff(dec) {
      let code = 0;
      for (let len = 1; len <= dec.maxBits; ++len) {
        code = (code << 1) | readBits(1);
        const sym = dec.map.get((len << 16) | code);
        if (sym !== undefined) return sym;
      }
      throw new Error('DEFLATE_CORRUPT');
    }

    const out = [];
    let bfinal = 0;
    while (!bfinal) {
      bfinal = readBits(1);
      const btype = readBits(2);
      if (btype === 0) {
        bitBuf = 0;
        bitCnt = 0;
        if (bytePos + 4 > src.length) throw new Error('DEFLATE_TRUNCATED');
        const len = src[bytePos] | (src[bytePos + 1] << 8);
        const nlen = src[bytePos + 2] | (src[bytePos + 3] << 8);
        bytePos += 4;
        if ((len ^ 0xffff) !== nlen) throw new Error('DEFLATE_CORRUPT');
        if (bytePos + len > src.length) throw new Error('DEFLATE_TRUNCATED');
        if (out.length + len > maxOutBytes) throw new Error('ZIP_BOMB');
        for (let i = 0; i < len; ++i) out.push(src[bytePos++]);
        continue;
      }

      let litDec, distDec;
      if (btype === 1) {
        litDec = FIXED_LIT_DECODER;
        distDec = FIXED_DIST_DECODER;
      } else if (btype === 2) {
        const hlit = readBits(5) + 257;
        const hdist = readBits(5) + 1;
        const hclen = readBits(4) + 4;
        const clLens = new Uint8Array(19);
        for (let i = 0; i < hclen; ++i) clLens[CL_ORDER[i]] = readBits(3);
        const clDec = buildHuffDecoder(clLens);
        const total = hlit + hdist;
        const lens = new Uint8Array(total);
        let idx = 0;
        while (idx < total) {
          const sym = decodeHuff(clDec);
          if (sym < 16) {
            lens[idx++] = sym;
          } else {
            let rep = 0;
            let val = 0;
            if (sym === 16) {
              if (idx === 0) throw new Error('DEFLATE_CORRUPT');
              val = lens[idx - 1];
              rep = 3 + readBits(2);
            } else if (sym === 17) {
              rep = 3 + readBits(3);
            } else {
              rep = 11 + readBits(7);
            }
            if (idx + rep > total) throw new Error('DEFLATE_CORRUPT');
            for (let r = 0; r < rep; ++r) lens[idx++] = val;
          }
        }
        litDec = buildHuffDecoder(lens.subarray(0, hlit));
        distDec = buildHuffDecoder(lens.subarray(hlit));
      } else {
        throw new Error('DEFLATE_CORRUPT');
      }

      while (true) {
        const sym = decodeHuff(litDec);
        if (sym < 256) {
          if (out.length + 1 > maxOutBytes) throw new Error('ZIP_BOMB');
          out.push(sym);
        } else if (sym === 256) {
          break;
        } else {
          const li = sym - 257;
          if (li >= LEN_BASE.length) throw new Error('DEFLATE_CORRUPT');
          const length = LEN_BASE[li] + readBits(LEN_EXTRA[li]);
          const di = decodeHuff(distDec);
          if (di >= DIST_BASE.length) throw new Error('DEFLATE_CORRUPT');
          const dist = DIST_BASE[di] + readBits(DIST_EXTRA[di]);
          if (dist <= 0 || dist > out.length) throw new Error('DEFLATE_CORRUPT');
          if (out.length + length > maxOutBytes) throw new Error('ZIP_BOMB');
          for (let k = 0; k < length; ++k) {
            out.push(out[out.length - dist]);
          }
        }
      }
    }
    return new Uint8Array(out);
  }

  function inflateZlib(input, maxOutBytes = LIMITS.maxShareJsonBytes) {
    const src = input instanceof Uint8Array ? input : new Uint8Array(input);
    if (src.length < 6) throw new Error('ZLIB_TRUNCATED');
    const cmf = src[0];
    const flg = src[1];
    if ((cmf & 0x0f) !== 8 || ((cmf * 256 + flg) % 31) !== 0 || (flg & 0x20) !== 0) {
      throw new Error('ZLIB_CORRUPT');
    }
    const raw = src.subarray(2, src.length - 4);
    const out = inflateRaw(raw, maxOutBytes);
    const expectedAdler = (
      (src[src.length - 4] << 24) |
      (src[src.length - 3] << 16) |
      (src[src.length - 2] << 8) |
      src[src.length - 1]
    ) >>> 0;
    if (adler32(out) !== expectedAdler) throw new Error('ZLIB_CORRUPT');
    return out;
  }

  // --- Base64url Codec (matches theme_package.cpp) ---

  const B64_ALPHA = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';

  function base64UrlEncode(bytes) {
    const u8 = bytes instanceof Uint8Array ? bytes : new Uint8Array(bytes);
    let out = '';
    for (let i = 0; i < u8.length; i += 3) {
      const b0 = u8[i];
      const has1 = i + 1 < u8.length;
      const has2 = i + 2 < u8.length;
      const b1 = has1 ? u8[i + 1] : 0;
      const b2 = has2 ? u8[i + 2] : 0;
      const triple = (b0 << 16) | (b1 << 8) | b2;
      out += B64_ALPHA[(triple >>> 18) & 0x3f];
      out += B64_ALPHA[(triple >>> 12) & 0x3f];
      if (has1) out += B64_ALPHA[(triple >>> 6) & 0x3f];
      if (has2) out += B64_ALPHA[triple & 0x3f];
    }
    return out;
  }

  function base64UrlDecode(str) {
    if (typeof str !== 'string') return null;
    if (str.length === 0) return new Uint8Array(0);
    let clean = str;
    let pad = 0;
    while (clean.endsWith('=')) {
      pad++;
      clean = clean.slice(0, -1);
      if (pad > 2) return null;
    }
    if (pad > 0 && ((clean.length + pad) % 4) !== 0) return null;
    if ((clean.length % 4) === 1) return null;

    function val(ch) {
      const c = ch.charCodeAt(0);
      if (c >= 65 && c <= 90) return c - 65;
      if (c >= 97 && c <= 122) return c - 97 + 26;
      if (c >= 48 && c <= 57) return c - 48 + 52;
      if (c === 45) return 62;
      if (c === 95) return 63;
      return -1;
    }

    const out = [];
    for (let i = 0; i < clean.length; i += 4) {
      const rem = Math.min(4, clean.length - i);
      const v = [0, 0, 0, 0];
      for (let k = 0; k < rem; ++k) {
        v[k] = val(clean[i + k]);
        if (v[k] < 0) return null;
      }
      const triple = (v[0] << 18) | (v[1] << 12) | (v[2] << 6) | v[3];
      out.push((triple >>> 16) & 0xff);
      if (rem >= 3) out.push((triple >>> 8) & 0xff);
      if (rem === 4) out.push(triple & 0xff);
    }
    return new Uint8Array(out);
  }

  // --- cohatheme1: Share Code Encode / Decode ---

  function encodeShareCode(themeObj) {
    const ser = serializeThemeJson(themeObj, {
      includeLuminance: false,
      maxBytes: LIMITS.maxShareJsonBytes,
    });
    if (!ser.ok) return ser;
    const rawBytes = utf8Encoder.encode(ser.json);
    const compressed = deflateZlib(rawBytes);
    const code = SHARE_PREFIX + base64UrlEncode(compressed);
    if (code.length > LIMITS.maxShareCodeChars) {
      return {
        ok: false,
        errorCode: 'SHARE_CODE_TOO_LONG',
        safeMessage: `Share code length (${code.length}) exceeds ${LIMITS.maxShareCodeChars} char limit.`,
      };
    }
    return { ok: true, code, json: ser.json, compressedBytes: compressed.length };
  }

  function decodeShareCode(shareCode) {
    if (typeof shareCode !== 'string' || shareCode.length === 0) {
      return { ok: false, errorCode: 'EMPTY_SHARE_CODE', safeMessage: 'Share code is empty.' };
    }
    const trimmed = shareCode.trim();
    if (trimmed.length > LIMITS.maxShareCodeChars) {
      return { ok: false, errorCode: 'SHARE_CODE_TOO_LONG', safeMessage: 'Share code exceeds 16384 character limit.' };
    }
    if (!trimmed.startsWith(SHARE_PREFIX)) {
      return { ok: false, errorCode: 'INVALID_PREFIX', safeMessage: 'Share code must start with cohatheme1:.' };
    }
    const payload = trimmed.slice(SHARE_PREFIX.length);
    if (payload.length === 0) {
      return { ok: false, errorCode: 'EMPTY_PAYLOAD', safeMessage: 'Share code payload is empty.' };
    }
    const comp = base64UrlDecode(payload);
    if (!comp) {
      return { ok: false, errorCode: 'INVALID_BASE64URL', safeMessage: 'Share code contains invalid base64url.' };
    }
    let jsonBytes;
    try {
      jsonBytes = inflateZlib(comp, LIMITS.maxShareJsonBytes);
    } catch (err) {
      return { ok: false, errorCode: err.message || 'ZLIB_CORRUPT', safeMessage: 'Failed to decompress share code.' };
    }
    let parsed;
    try {
      parsed = JSON.parse(utf8Decoder.decode(jsonBytes));
    } catch (_) {
      return { ok: false, errorCode: 'INVALID_JSON', safeMessage: 'Malformed JSON in share code.' };
    }
    return validateAndNormalizeTheme(parsed);
  }

  // --- PKZIP (.cohatheme) Builder & Parser ---

  function pushLe16(arr, v) {
    arr.push(v & 0xff, (v >>> 8) & 0xff);
  }

  function pushLe32(arr, v) {
    arr.push(v & 0xff, (v >>> 8) & 0xff, (v >>> 16) & 0xff, (v >>> 24) & 0xff);
  }

  function readLe16(u8, off) {
    return u8[off] | (u8[off + 1] << 8);
  }

  function readLe32(u8, off) {
    return (u8[off] | (u8[off + 1] << 8) | (u8[off + 2] << 16) | (u8[off + 3] << 24)) >>> 0;
  }

  function buildCohathemeZip(themeObj, assets = {}) {
    const ser = serializeThemeJson(themeObj, {
      includeLuminance: true,
      maxBytes: LIMITS.maxThemeJsonBytes,
    });
    if (!ser.ok) return ser;

    const theme = ser.theme;
    const manifestObj = { version: 1 };
    if (theme.id) manifestObj.id = theme.id;
    if (theme.name) manifestObj.name = theme.name;
    if (theme.author) manifestObj.author = theme.author;
    const manifestBytes = utf8Encoder.encode(JSON.stringify(manifestObj));
    const themeBytes = utf8Encoder.encode(ser.json);

    const inputs = [
      { name: 'manifest.json', data: manifestBytes, deflateCompress: true },
      { name: 'theme.json', data: themeBytes, deflateCompress: true },
    ];

    const assetEntries = [
      ['assets/bg_desktop.webp', assets.bgDesktopWebp],
      ['assets/bg_mobile.webp', assets.bgMobileWebp],
      ['assets/poster.webp', assets.posterWebp],
    ];
    for (let i = 0; i < assetEntries.length; ++i) {
      const [entryPath, payload] = assetEntries[i];
      if (payload && payload.length > 0) {
        const u8 = payload instanceof Uint8Array ? payload : new Uint8Array(payload);
        if (!isValidWebpHeader(u8)) {
          return { ok: false, errorCode: 'INVALID_WEBP', safeMessage: `${entryPath} is not a valid WebP payload.` };
        }
        inputs.push({ name: entryPath, data: u8, deflateCompress: false });
      }
    }

    if (assets.extraAssets && typeof assets.extraAssets === 'object') {
      const keys = Object.keys(assets.extraAssets);
      for (let i = 0; i < keys.length; ++i) {
        const k = keys[i];
        if (!isSafeZipEntryPath(k, false)) {
          return { ok: false, errorCode: 'UNSAFE_PATH', safeMessage: `Unsafe extra asset path: ${k}` };
        }
        if (inputs.some((x) => x.name === k)) continue;
        const val = assets.extraAssets[k];
        if (val && val.length > 0) {
          inputs.push({
            name: k,
            data: val instanceof Uint8Array ? val : new Uint8Array(val),
            deflateCompress: false,
          });
        }
      }
    }

    // Verify every layer assetPath exists in the archive
    const namesSet = new Set(inputs.map((x) => x.name));
    for (let i = 0; i < theme.layers.length; ++i) {
      const ap = theme.layers[i].assetPath;
      if (ap && !namesSet.has(ap)) {
        return { ok: false, errorCode: 'MISSING_ASSET', safeMessage: `Layer assetPath missing from archive: ${ap}` };
      }
    }

    const out = [];
    const records = [];
    let totalUnpacked = 0;

    for (let i = 0; i < inputs.length; ++i) {
      const item = inputs[i];
      if (!isSafeZipEntryPath(item.name, false)) {
        return { ok: false, errorCode: 'UNSAFE_PATH', safeMessage: `Invalid archive path: ${item.name}` };
      }
      totalUnpacked += item.data.length;
      if (totalUnpacked > LIMITS.maxUnpackedBytes) {
        return { ok: false, errorCode: 'UNPACKED_TOO_LARGE', safeMessage: 'Theme unpacked payload exceeds 64MB limit.' };
      }

      const nameBytes = utf8Encoder.encode(item.name);
      const entryCrc = crc32(item.data);
      let method = 0;
      let payload = item.data;

      if (item.deflateCompress && item.data.length > 0) {
        const deflated = deflateRaw(item.data);
        if (deflated.length < item.data.length) {
          method = 8;
          payload = deflated;
        }
      }

      if (out.length + 30 + nameBytes.length + payload.length > LIMITS.maxArchiveBytes) {
        return { ok: false, errorCode: 'ARCHIVE_TOO_LARGE', safeMessage: 'Encoded theme exceeds 20MB limit.' };
      }

      const localOffset = out.length >>> 0;
      pushLe32(out, 0x04034b50);
      pushLe16(out, 20);
      pushLe16(out, 0);
      pushLe16(out, method);
      pushLe16(out, 0);
      pushLe16(out, 0);
      pushLe32(out, entryCrc);
      pushLe32(out, payload.length);
      pushLe32(out, item.data.length);
      pushLe16(out, nameBytes.length);
      pushLe16(out, 0);
      for (let j = 0; j < nameBytes.length; ++j) out.push(nameBytes[j]);
      for (let j = 0; j < payload.length; ++j) out.push(payload[j]);

      records.push({
        nameBytes,
        method,
        crc: entryCrc,
        compSize: payload.length >>> 0,
        uncompSize: item.data.length >>> 0,
        localOffset,
      });
    }

    const cdOffset = out.length >>> 0;
    for (let i = 0; i < records.length; ++i) {
      const r = records[i];
      pushLe32(out, 0x02014b50);
      pushLe16(out, 20);
      pushLe16(out, 20);
      pushLe16(out, 0);
      pushLe16(out, r.method);
      pushLe16(out, 0);
      pushLe16(out, 0);
      pushLe32(out, r.crc);
      pushLe32(out, r.compSize);
      pushLe32(out, r.uncompSize);
      pushLe16(out, r.nameBytes.length);
      pushLe16(out, 0);
      pushLe16(out, 0);
      pushLe16(out, 0);
      pushLe16(out, 0);
      pushLe32(out, 0);
      pushLe32(out, r.localOffset);
      for (let j = 0; j < r.nameBytes.length; ++j) out.push(r.nameBytes[j]);
    }
    const cdSize = (out.length - cdOffset) >>> 0;

    pushLe32(out, 0x06054b50);
    pushLe16(out, 0);
    pushLe16(out, 0);
    pushLe16(out, records.length);
    pushLe16(out, records.length);
    pushLe32(out, cdSize);
    pushLe32(out, cdOffset);
    pushLe16(out, 0);

    if (out.length > LIMITS.maxArchiveBytes) {
      return { ok: false, errorCode: 'ARCHIVE_TOO_LARGE', safeMessage: 'Encoded theme exceeds 20MB limit.' };
    }

    return { ok: true, zipBytes: new Uint8Array(out), themeJson: ser.json, theme };
  }

  function parseCohathemeZip(zipData) {
    const u8 = zipData instanceof Uint8Array ? zipData : new Uint8Array(zipData);
    if (u8.length < 22) return { ok: false, errorCode: 'INVALID_ZIP', safeMessage: 'Archive too small.' };
    if (u8.length > LIMITS.maxArchiveBytes) {
      return { ok: false, errorCode: 'ARCHIVE_TOO_LARGE', safeMessage: 'Archive exceeds 20MB limit.' };
    }
    if (readLe32(u8, 0) !== 0x04034b50) {
      return { ok: false, errorCode: 'INVALID_MAGIC', safeMessage: 'Invalid ZIP archive magic header.' };
    }

    const searchMax = Math.min(u8.length, 65536 + 22);
    const minOffset = u8.length - searchMax;
    let eocdOff = -1;
    for (let pos = u8.length - 22; pos >= minOffset; --pos) {
      if (readLe32(u8, pos) === 0x06054b50) {
        const commentLen = readLe16(u8, pos + 20);
        if (pos + 22 + commentLen === u8.length) {
          eocdOff = pos;
          break;
        }
      }
    }
    if (eocdOff < 0) return { ok: false, errorCode: 'INVALID_EOCD', safeMessage: 'Missing ZIP EOCD.' };

    const totalEntries = readLe16(u8, eocdOff + 10);
    const cdSize = readLe32(u8, eocdOff + 12);
    const cdOffset = readLe32(u8, eocdOff + 16);
    if (totalEntries === 0 || totalEntries > LIMITS.maxZipEntries || cdOffset + cdSize > eocdOff) {
      return { ok: false, errorCode: 'INVALID_ZIP_LAYOUT', safeMessage: 'Invalid ZIP layout.' };
    }

    const entries = new Map();
    let pos = cdOffset;
    const cdEnd = cdOffset + cdSize;
    let runningUnpacked = 0;

    for (let i = 0; i < totalEntries; ++i) {
      if (pos + 46 > cdEnd || readLe32(u8, pos) !== 0x02014b50) {
        return { ok: false, errorCode: 'INVALID_CD', safeMessage: 'Corrupt ZIP central directory.' };
      }
      const flags = readLe16(u8, pos + 8);
      const method = readLe16(u8, pos + 10);
      const expectedCrc = readLe32(u8, pos + 16);
      const compSize = readLe32(u8, pos + 20);
      const uncompSize = readLe32(u8, pos + 24);
      const nameLen = readLe16(u8, pos + 28);
      const extraLen = readLe16(u8, pos + 30);
      const commentLen = readLe16(u8, pos + 32);
      const localOff = readLe32(u8, pos + 42);
      const nextPos = pos + 46 + nameLen + extraLen + commentLen;
      if (nextPos > cdEnd || nameLen === 0) {
        return { ok: false, errorCode: 'INVALID_CD_ENTRY', safeMessage: 'Invalid ZIP entry bounds.' };
      }
      if ((flags & 1) !== 0) return { ok: false, errorCode: 'ENCRYPTED_ZIP', safeMessage: 'Encrypted ZIP unsupported.' };
      if (method !== 0 && method !== 8) {
        return { ok: false, errorCode: 'UNSUPPORTED_METHOD', safeMessage: 'Only stored/deflate supported.' };
      }

      const name = utf8Decoder.decode(u8.subarray(pos + 46, pos + 46 + nameLen));
      if (!isSafeZipEntryPath(name, true) || entries.has(name)) {
        return { ok: false, errorCode: 'UNSAFE_PATH', safeMessage: `Invalid/duplicate ZIP entry: ${name}` };
      }
      pos = nextPos;
      if (name.endsWith('/')) continue;

      if (localOff + 30 > cdOffset || readLe32(u8, localOff) !== 0x04034b50) {
        return { ok: false, errorCode: 'INVALID_LFH', safeMessage: 'Invalid local file header.' };
      }
      const lfhNameLen = readLe16(u8, localOff + 26);
      const lfhExtraLen = readLe16(u8, localOff + 28);
      const dataOff = localOff + 30 + lfhNameLen + lfhExtraLen;
      if (dataOff + compSize > cdOffset) {
        return { ok: false, errorCode: 'TRUNCATED_ENTRY', safeMessage: 'ZIP entry truncated.' };
      }

      runningUnpacked += uncompSize;
      if (runningUnpacked > LIMITS.maxUnpackedBytes) {
        return { ok: false, errorCode: 'UNPACKED_TOO_LARGE', safeMessage: 'Archive exceeds 64MB unpacked budget.' };
      }

      const payload = u8.subarray(dataOff, dataOff + compSize);
      let decoded;
      if (method === 0) {
        if (compSize !== uncompSize) {
          return { ok: false, errorCode: 'SIZE_MISMATCH', safeMessage: 'Stored entry size mismatch.' };
        }
        decoded = new Uint8Array(payload);
      } else {
        try {
          decoded = inflateRaw(payload, uncompSize);
        } catch (err) {
          return { ok: false, errorCode: err.message || 'DEFLATE_CORRUPT', safeMessage: 'Failed to inflate entry.' };
        }
        if (decoded.length !== uncompSize) {
          return { ok: false, errorCode: 'SIZE_MISMATCH', safeMessage: 'Inflated size mismatch.' };
        }
      }
      if (crc32(decoded) !== expectedCrc) {
        return { ok: false, errorCode: 'CRC_MISMATCH', safeMessage: `CRC32 mismatch for ${name}` };
      }
      entries.set(name, decoded);
    }

    if (!entries.has('theme.json')) {
      return { ok: false, errorCode: 'MISSING_THEME_JSON', safeMessage: 'Archive missing theme.json.' };
    }
    let parsedTheme;
    try {
      parsedTheme = JSON.parse(utf8Decoder.decode(entries.get('theme.json')));
    } catch (_) {
      return { ok: false, errorCode: 'INVALID_JSON', safeMessage: 'Invalid theme.json.' };
    }
    const themeRes = validateAndNormalizeTheme(parsedTheme);
    if (!themeRes.ok) return themeRes;

    for (let i = 0; i < themeRes.theme.layers.length; ++i) {
      const ap = themeRes.theme.layers[i].assetPath;
      if (ap && !entries.has(ap)) {
        return { ok: false, errorCode: 'MISSING_ASSET', safeMessage: `Missing layer assetPath: ${ap}` };
      }
    }

    return {
      ok: true,
      theme: themeRes.theme,
      assets: {
        bgDesktopWebp: entries.get('assets/bg_desktop.webp') || null,
        bgMobileWebp: entries.get('assets/bg_mobile.webp') || null,
        posterWebp: entries.get('assets/poster.webp') || null,
      },
      entries,
    };
  }

  return Object.freeze({
    LIMITS,
    LAYER_DEFAULTS,
    LAYER_TYPES,
    BLEND_MODES,
    PARTICLE_MOTIONS,
    PARTICLE_SHAPES,
    POINTER_REACTIONS,
    TONE_POLICIES,
    SHARE_PREFIX,
    isSafeZipEntryPath,
    parseColorArgb,
    formatHexColor,
    createDefaultLayer,
    validateAndNormalizeLayer,
    validateAndNormalizeTheme,
    serializeThemeJson,
    serializeLayerTemplate,
    parseLayerTemplate,
    computeLuminanceStatsRgba,
    blur3PassRgba,
    applyBrightnessRgba,
    boundedScaledSize,
    isValidWebpHeader,
    bakeWallpaperAssets,
    crc32,
    adler32,
    deflateRaw,
    inflateRaw,
    deflateZlib,
    inflateZlib,
    base64UrlEncode,
    base64UrlDecode,
    encodeShareCode,
    decodeShareCode,
    buildCohathemeZip,
    parseCohathemeZip,
  });
});
