// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Theme Designer — Real-time WebGL 1/2 Rendering Engine + C++ Motion/Palette Parity.
// Runs standalone using generated_shaders.js + WebGL 1/2, with optional cohavora_effects.wasm bridge.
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
    root.CohavoraWebGLEngine = factory(root.CohavoraShaders || null);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (shadersModule) {
  'use strict';

  const SHADERS = (shadersModule && shadersModule.SHADERS) || { vertex: '', fragment: '' };
  const DEFAULT_SCENE_PROFILES = {
    FullWindow: {
      desktop: { particles: 6000, curves: 96, stars: 8, idleFps: 30, activeFps: 60, strength: 1.0 },
      mobile: { particles: 1100, curves: 48, stars: 5, idleFps: 0, activeFps: 12, strength: 0.85 },
    },
    FullSidebar: {
      desktop: { particles: 900, curves: 64, stars: 4, idleFps: 12, activeFps: 30, strength: 0.74 },
      mobile: { particles: 120, curves: 8, stars: 3, idleFps: 0, activeFps: 10, strength: 0.62 },
    },
    RoomPerimeter: {
      desktop: { particles: 720, curves: 64, stars: 4, idleFps: 10, activeFps: 24, strength: 0.82 },
      mobile: { particles: 96, curves: 8, stars: 2, idleFps: 0, activeFps: 10, strength: 0.66 },
    },
  };

  const RAW_SCHEMA = shadersModule && shadersModule.SCHEMA;
  const NORMALIZED_MODES = Object.assign(
    {},
    (RAW_SCHEMA && RAW_SCHEMA.enums && RAW_SCHEMA.enums.Mode) || {
      Simple: 0, Nebula: 1, Tide: 3, Aurora: 4, Orbit: 5, Bokeh: 6, Contours: 7, Custom: 8,
    }
  );
  // Mode 2 (Moonlight) is retired/reserved; historical references fall back to Nebula (1).
  delete NORMALIZED_MODES.Moonlight;

  const SCHEMA = {
    limits: Object.assign(
      {
        maxLayers: 8,
        maxParticlesDesktop: 4000,
        maxParticlesMobile: 600,
        maxImagePixels: 8000000,
        maxTrailPoints: 24,
        meshSegments: 64,
        meshMaxCurves: 96,
        meshMaxParticles: 6000,
      },
      (RAW_SCHEMA && RAW_SCHEMA.limits) || {},
      {
        // Guarantee Track A mesh capacities even when generated_shaders.js predates sync.
        meshMaxCurves: Math.max(96, (RAW_SCHEMA && RAW_SCHEMA.limits && RAW_SCHEMA.limits.meshMaxCurves) || 0),
        meshMaxParticles: Math.max(6000, (RAW_SCHEMA && RAW_SCHEMA.limits && RAW_SCHEMA.limits.meshMaxParticles) || 0),
      }
    ),
    mesh: Object.assign(
      {
        kAlpha1: 0.7548776662466927,
        kAlpha2: 0.5698402909980532,
      },
      (RAW_SCHEMA && RAW_SCHEMA.mesh) || {}
    ),
    enums: Object.assign(
      {
        Scene: { Login: 0, Home: 1, Hero: 2, Assistant: 3, Minutes: 4, Panel: 5, FullWindow: 6, FullSidebar: 7, RoomPerimeter: 8 },
        BlendMode: { Normal: 0, Additive: 1, Screen: 2, Multiply: 3 },
        ParticleMotion: { Float: 0, Meteor: 1, Snow: 2, Galaxy: 3, AlongPath: 4 },
        ParticleShape: { Dot: 0, Star: 1, Snowflake: 2, Streak: 3 },
        PointerReaction: { None: 0, Repel: 1, Attract: 2, Follow: 3 },
      },
      (RAW_SCHEMA && RAW_SCHEMA.enums) || {},
      { Mode: NORMALIZED_MODES }
    ),
    sceneProfiles: (RAW_SCHEMA && RAW_SCHEMA.limits && RAW_SCHEMA.limits.meshMaxCurves >= 96 && RAW_SCHEMA.sceneProfiles)
      ? Object.assign({}, DEFAULT_SCENE_PROFILES, RAW_SCHEMA.sceneProfiles)
      : Object.assign({}, (RAW_SCHEMA && RAW_SCHEMA.sceneProfiles) || {}, DEFAULT_SCENE_PROFILES),
  };

  const SCENE_ID_TO_NAME = {
    0: 'Login',
    1: 'Home',
    2: 'Hero',
    3: 'Assistant',
    4: 'Minutes',
    5: 'Panel',
    6: 'FullWindow',
    7: 'FullSidebar',
    8: 'RoomPerimeter',
  };

  // NOTE: Shader tone classification (Track A shaders.h):
  //   isDark = base.a > 0.5;
  //   isGreen = !isDark && accent.g > accent.b;
  // Verified below:
  //   light: surface #f5f7fa (dark=0.0), accent #0969da (b=218 > g=105) -> light/blue
  //   teal:  surface #eaf4f0 (dark=0.0), accent #087f65 (g=127 > b=101) -> green/teal
  //   dark:  surface #171a20 (dark=1.0 > 0.5)                           -> dark

  const TONE_PALETTES = {
    light: {
      surface: '#f5f7fa',
      surfaceCard: '#ffffff',
      surfaceAlt: '#f0f2f5',
      text: '#1f2329',
      textSecondary: '#4e5969',
      textMuted: '#667080',
      border: '#dfe3e8',
      accent: '#0969da',
      accentSoft: '#eaf3ff',
    },
    dark: {
      surface: '#171a20',
      surfaceCard: '#242831',
      surfaceAlt: '#2b303a',
      text: '#f3f4f6',
      textSecondary: '#bcc4d1',
      textMuted: '#939dab',
      border: '#454f60',
      accent: '#65b5ff',
      accentSoft: '#213f5e',
    },
    teal: {
      surface: '#eaf4f0',
      surfaceCard: '#fbfffd',
      surfaceAlt: '#dfede7',
      text: '#183c32',
      textSecondary: '#42685b',
      textMuted: '#586f65',
      border: '#bbd2c7',
      accent: '#087f65',
      accentSoft: '#d9f1e7',
    },
  };

  function clamp(v, lo, hi) {
    return v < lo ? lo : v > hi ? hi : v;
  }

  function hexToRgbNorm(hex, fallback = [0.05, 0.1, 0.18]) {
    if (typeof hex !== 'string') return fallback.slice();
    let s = hex.trim();
    if (s.startsWith('#')) s = s.slice(1);
    if (s.length === 8) s = s.slice(2);
    if (s.length !== 6 || !/^[0-9a-fA-F]{6}$/.test(s)) return fallback.slice();
    return [
      parseInt(s.slice(0, 2), 16) / 255,
      parseInt(s.slice(2, 4), 16) / 255,
      parseInt(s.slice(4, 6), 16) / 255,
    ];
  }

  function baseParticleBudgetForMode(modeIdx, sceneId, mobile, prof) {
    const p = prof || (DEFAULT_SCENE_PROFILES[SCENE_ID_TO_NAME[sceneId] || 'FullWindow'] || DEFAULT_SCENE_PROFILES.FullWindow)[mobile ? 'mobile' : 'desktop'];
    if (modeIdx === 1) return Math.min(p.particles, mobile ? 780 : 1650);
    if (modeIdx === 3) return Math.min(p.particles, mobile ? 1100 : 6000);
    if (modeIdx === 4) return Math.min(p.particles, 440);
    if (modeIdx === 6) return Math.min(p.particles, 45);
    if (modeIdx === 7) return 0;
    let origParticles = p.particles;
    if (sceneId === 6) origParticles = mobile ? 420 : 1800;
    else if (sceneId === 7 && !mobile) origParticles = 720;
    else if (sceneId === 8 && !mobile) origParticles = 520;
    return Math.min(origParticles, 1800);
  }

  function computeLayerParticleCount(modeIdx, sceneId, mobile, prof, qualityScale, layerScale, requestedCount, remainingBudget) {
    if (remainingBudget <= 0 || qualityScale <= 0 || requestedCount === 0) return 0;
    const baseBudget = baseParticleBudgetForMode(modeIdx, sceneId, mobile, prof);
    const capped = requestedCount >= 0 ? Math.min(baseBudget, requestedCount) : baseBudget;
    const effScale = clamp(layerScale, 0.1, 2.0) * Math.max(0, qualityScale);
    const maxMeshP = SCHEMA.limits.meshMaxParticles || 6000;
    const scaled = clamp(Math.floor(capped * effScale), 0, maxMeshP);
    return clamp(scaled, 0, remainingBudget);
  }

  function resolvePalette(surfaceHex, accentHex) {
    const surface = hexToRgbNorm(surfaceHex, [0.09, 0.10, 0.125]);
    const accent = hexToRgbNorm(accentHex, [0.40, 0.71, 1.0]);
    const luma = 0.2126 * surface[0] + 0.7152 * surface[1] + 0.0722 * surface[2];
    const lit = (v) => 0.63 + 0.37 * v;
    return {
      surface,
      accent,
      light: [lit(accent[0]), lit(accent[1]), lit(accent[2])],
      dark: clamp((0.65 - luma) * 2.0, 0.0, 1.0),
    };
  }

  class MotionTracker {
    constructor() {
      this.kMaxTrailPoints = SCHEMA.limits.maxTrailPoints || 24;
      this.trail = [];
      for (let i = 0; i < this.kMaxTrailPoints; ++i) {
        this.trail.push({ x: 0.5, y: 0.5, age: 10.0, strength: 0.0 });
      }
      this.x = 0.5;
      this.y = 0.5;
      this.influence = 0.0;
      this.elapsed = 0.0;
      this.targetX = 0.5;
      this.targetY = 0.5;
      this.lastEmitX = -1.0;
      this.lastEmitY = -1.0;
      this.emitCooldown = 0.0;
      this.trailHead = 0;
      this.active = false;
    }

    point(nx, ny, active) {
      this.active = !!active;
      if (!this.active) {
        this.lastEmitX = -1.0;
        this.lastEmitY = -1.0;
        return;
      }
      this.targetX = clamp(nx, 0.0, 1.0);
      this.targetY = clamp(ny, 0.0, 1.0);
      if (this.influence === 0.0) {
        this.x = this.targetX;
        this.y = this.targetY;
        this.influence = 0.01;
      }
      const dx = this.targetX - this.lastEmitX;
      const dy = this.targetY - this.lastEmitY;
      const firstEmit = this.lastEmitX < 0.0 || this.lastEmitY < 0.0;
      const moved = dx * dx + dy * dy >= 0.008 * 0.008;
      if (firstEmit || moved || this.emitCooldown <= 0.0) {
        this.trail[this.trailHead] = { x: this.targetX, y: this.targetY, age: 0.0, strength: 1.0 };
        this.trailHead = (this.trailHead + 1) % this.kMaxTrailPoints;
        this.lastEmitX = this.targetX;
        this.lastEmitY = this.targetY;
        this.emitCooldown = 0.032;
      }
    }

    advance(seconds, reboundMs = 750) {
      const dt = Math.max(0.0, seconds);
      this.elapsed = Math.min(3600.0, this.elapsed + dt);
      const f = 1.0 - Math.exp(-dt * 14.0);
      this.x += (this.targetX - this.x) * f;
      this.y += (this.targetY - this.y) * f;
      this.influence += ((this.active ? 1.0 : 0.0) - this.influence) * (1.0 - Math.exp(-dt * 11.0));
      if (!this.active && this.influence < 0.003) this.influence = 0.0;
      this.emitCooldown = Math.max(0.0, this.emitCooldown - dt);

      const reboundScale = 750.0 / clamp(reboundMs || 750, 50, 5000);
      const trailDecay = Math.exp(-dt * 4.6 * reboundScale);
      for (let i = 0; i < this.trail.length; ++i) {
        const tp = this.trail[i];
        tp.age = Math.min(3600.0, tp.age + dt);
        if (tp.strength > 0.0) {
          tp.strength *= trailDecay;
          if (tp.strength < 0.005) tp.strength = 0.0;
        }
      }
    }

    writeTrailUniformArray(outFloat32) {
      for (let i = 0; i < this.kMaxTrailPoints; ++i) {
        const tp = this.trail[i];
        outFloat32[i * 4 + 0] = tp.x;
        outFloat32[i * 4 + 1] = tp.y;
        outFloat32[i * 4 + 2] = tp.age;
        outFloat32[i * 4 + 3] = tp.strength;
      }
      return outFloat32;
    }
  }

  function buildCppMesh() {
    const segments = SCHEMA.limits.meshSegments || 64;
    const maxCurves = SCHEMA.limits.meshMaxCurves || 96;
    const maxParticles = SCHEMA.limits.meshMaxParticles || 6000;
    const corners = [[-1, -1], [1, -1], [1, 1], [1, 1], [-1, 1], [-1, -1]];
    const totalQuads = 1 + maxCurves * segments + maxParticles + 8;
    const data = new Float32Array(totalQuads * 6 * 6);
    let ptr = 0;

    function pushQuad(kind, x, y, seed) {
      for (let c = 0; c < 6; ++c) {
        data[ptr++] = kind;
        data[ptr++] = x;
        data[ptr++] = y;
        data[ptr++] = seed;
        data[ptr++] = corners[c][0];
        data[ptr++] = corners[c][1];
      }
    }

    pushQuad(0, 0, 0, 0);
    const curvesOffset = ptr / 6;

    // 96 curves aligned with Track A: linear yNorm = j / (maxCurves - 1), seed = j
    for (let j = 0; j < maxCurves; ++j) {
      const yNorm = maxCurves > 1 ? j / (maxCurves - 1) : 0;
      for (let k = 0; k < segments; ++k) {
        for (let c = 0; c < 6; ++c) {
          const u = corners[c][0];
          const v = corners[c][1];
          data[ptr++] = 1;
          data[ptr++] = (k + 0.5 * (u + 1)) / segments;
          data[ptr++] = yNorm;
          data[ptr++] = j;
          data[ptr++] = u;
          data[ptr++] = v;
        }
      }
    }
    const particlesOffset = ptr / 6;

    let seed = 33 >>> 0;
    function nextRand() {
      seed = (Math.imul(seed, 1664525) + 1013904223) >>> 0;
      return (seed >>> 8) / 16777216.0;
    }

    // 2D R2 low-discrepancy sequence keeps any particle budget prefix evenly distributed.
    const kAlpha1 = SCHEMA.mesh.kAlpha1 || 0.7548776662466927;
    const kAlpha2 = SCHEMA.mesh.kAlpha2 || 0.5698402909980532;
    for (let i = 0; i < maxParticles; ++i) {
      const idx = i + 1;
      let fx = 0.5 + idx * kAlpha1;
      fx -= Math.floor(fx);
      let fy = 0.5 + idx * kAlpha2;
      fy -= Math.floor(fy);
      pushQuad(2, fx, fy, nextRand());
    }
    const starsOffset = ptr / 6;

    // 8 star quads (kind = 3, [x, y, seed]) aligned with src/visual_effects/effect.cpp Mesh::Mesh().
    // Note: seed is the star scale/brightness factor consumed by vertex/fragment shader.
    const starCoords = [
      [0.052, 0.235, 1.02],
      [0.113, 0.390, 0.88],
      [0.073, 0.690, 0.94],
      [0.909, 0.270, 1.08],
      [0.963, 0.470, 0.90],
      [0.883, 0.650, 1.04],
      [0.653, 0.091, 0.92],
      [0.317, 0.090, 0.84],
    ];
    for (let i = 0; i < starCoords.length; ++i) {
      pushQuad(3, starCoords[i][0], starCoords[i][1], starCoords[i][2]);
    }

    return {
      vertices: data,
      curvesOffset,
      particlesOffset,
      starsOffset,
      totalVertices: ptr / 6,
      segments,
      maxCurves,
      maxParticles,
    };
  }

  // --- Composable Layer Shaders (WebGL ES 1.00 compatible) ---

  const LAYER_QUAD_VS = `
#ifdef GL_ES
precision highp float;
#endif
attribute vec4 data;
attribute vec2 corner;
varying vec2 vUv;
void main() {
  vUv = 0.5 + 0.5 * corner;
  gl_Position = vec4(corner.x, -corner.y, 0.0, 1.0);
}
`;

  const LAYER_QUAD_FS = `
#ifdef GL_ES
precision highp float;
#endif
varying vec2 vUv;
uniform int uLayerKind; // 0=solid, 1=gradient, 2=image, 3=ribbon, 4=path
uniform vec2 uResolution;
uniform float uTime;
uniform vec4 uColorStart; // rgb + opacity
uniform vec4 uColorEnd;   // rgb + angleRad
uniform vec4 uStops[6]; // rgb + normalized location, excluding endpoints
uniform int uStopCount;
uniform vec4 uTransform;  // scale, offsetX, offsetY, blurAmount
uniform vec4 uLayerFx;    // speed, size, glow, spread
uniform vec4 uLayerMeta;  // density, texAspect, reaction, radius
uniform vec4 uTrail[24];
uniform vec2 uBezier[4];
uniform sampler2D uImageTex;

vec2 evalBezier(float t) {
  float u = 1.0 - t;
  return u*u*u*uBezier[0] + 3.0*u*u*t*uBezier[1] + 3.0*u*t*t*uBezier[2] + t*t*t*uBezier[3];
}

void main() {
  vec2 p = vUv;
  if (uLayerKind == 0) {
    gl_FragColor = vec4(uColorStart.rgb, 1.0);
    return;
  }

  if (uLayerKind == 1) {
    float ca = cos(uColorEnd.w);
    float sa = sin(uColorEnd.w);
    vec2 centered = (p - vec2(uTransform.y, uTransform.z)) / max(uTransform.x, 0.05);
    float g = clamp(0.5 + centered.x * ca + centered.y * sa, 0.0, 1.0);
    vec3 col = uColorStart.rgb;
    float leftAt = 0.0;
    for (int i = 0; i < 6; ++i) {
      if (i < uStopCount) {
        vec4 stop = uStops[i];
        col = mix(col, stop.rgb, clamp((g-leftAt)/max(stop.a-leftAt,0.001),0.0,1.0));
        leftAt = stop.a;
      }
    }
    col = mix(col, uColorEnd.rgb, clamp((g-leftAt)/max(1.0-leftAt,0.001),0.0,1.0));
    float a = clamp(uColorStart.a, 0.0, 1.0);
    gl_FragColor = vec4(col * a, a);
    return;
  }

  if (uLayerKind == 2) {
    float canvasAspect = max(uResolution.x, 1.0) / max(uResolution.y, 1.0);
    float texAspect = max(uLayerMeta.y, 0.01);
    vec2 uv = (p - vec2(uTransform.y, uTransform.z)) / max(uTransform.x, 0.05) + 0.5;
    if (canvasAspect > texAspect) {
      float s = texAspect / canvasAspect;
      uv.y = (uv.y - 0.5) * s + 0.5;
    } else {
      float s = canvasAspect / texAspect;
      uv.x = (uv.x - 0.5) * s + 0.5;
    }
    uv = clamp(uv, 0.0, 1.0);
    float blurPx = uTransform.w;
    vec4 texCol = texture2D(uImageTex, uv);
    if (blurPx > 0.25) {
      vec2 stepUv = (blurPx * 0.45) / max(uResolution, vec2(1.0));
      vec4 acc = texCol * 0.20;
      acc += texture2D(uImageTex, clamp(uv + vec2(stepUv.x, 0.0), 0.0, 1.0)) * 0.12;
      acc += texture2D(uImageTex, clamp(uv - vec2(stepUv.x, 0.0), 0.0, 1.0)) * 0.12;
      acc += texture2D(uImageTex, clamp(uv + vec2(0.0, stepUv.y), 0.0, 1.0)) * 0.12;
      acc += texture2D(uImageTex, clamp(uv - vec2(0.0, stepUv.y), 0.0, 1.0)) * 0.12;
      acc += texture2D(uImageTex, clamp(uv + stepUv, 0.0, 1.0)) * 0.08;
      acc += texture2D(uImageTex, clamp(uv - stepUv, 0.0, 1.0)) * 0.08;
      acc += texture2D(uImageTex, clamp(uv + vec2(stepUv.x, -stepUv.y), 0.0, 1.0)) * 0.08;
      acc += texture2D(uImageTex, clamp(uv + vec2(-stepUv.x, stepUv.y), 0.0, 1.0)) * 0.08;
      texCol = acc;
    }
    float a = clamp(texCol.a * uColorStart.a, 0.0, 1.0);
    gl_FragColor = vec4(texCol.rgb * a, a);
    return;
  }

  if (uLayerKind == 3) {
    // Ribbon layer: multi-band flowing silk wave reactive to uTrail[24]
    float t = uTime * max(uLayerFx.x, 0.05) * 0.7;
    float wake = 0.0;
    float pushY = 0.0;
    if (uLayerMeta.z > 0.5) {
      float attract = (uLayerMeta.z > 1.5 && uLayerMeta.z < 2.5) ? -1.0 : 1.0;
      float reach = max(uLayerMeta.w, 24.0);
      float wSumPush = 0.0;
      float wSum = 0.0;
      float maxW = 0.0;
      for (int i = 0; i < 24; ++i) {
        vec4 tp = uTrail[i];
        if (tp.w > 0.002) {
          vec2 d = (p - tp.xy) * uResolution;
          float dist = length(d);
          if (dist < reach) {
            float f = (1.0 - smoothstep(0.0, reach, dist)) * tp.w;
            float dy = d.y / max(dist, 1.0);
            float wt = f * f + 0.0001;
            wSumPush += dy * wt;
            wSum += wt;
            maxW = max(maxW, f);
          }
        }
      }
      if (wSum > 0.0) {
        wake = maxW;
        pushY = (wSumPush / wSum) * maxW * 0.065 * attract;
      }
    }
    float bands = 3.0 + clamp(uLayerMeta.x, 0.25, 4.0) * 2.0;
    float alphaAcc = 0.0;
    vec3 colAcc = vec3(0.0);
    for (int b = 0; b < 5; ++b) {
      float fb = float(b);
      if (fb >= bands) break;
      float phase = fb * 1.15;
      float spread = max(uLayerFx.w, 0.05) * 0.24;
      float waveY = uTransform.z + (fb - 2.0) * spread * 0.45
        + 0.09 * sin(p.x * (4.2 + fb * 0.7) / max(uTransform.x, 0.2) + t + phase)
        + 0.04 * cos(p.x * 8.1 - t * 0.7 + phase) + pushY;
      float distY = abs(p.y - waveY);
      float thickness = (0.012 + 0.004 * uLayerFx.y) * (1.0 + wake * 0.6);
      float bandAlpha = exp(- (distY * distY) / max(thickness * thickness, 0.00002));
      vec3 c = mix(uColorStart.rgb, uColorEnd.rgb, clamp(fb / max(bands - 1.0, 1.0) * 0.7 + p.x * 0.3, 0.0, 1.0));
      colAcc += c * bandAlpha;
      alphaAcc += bandAlpha * 0.45;
    }
    float glow = 1.0 + uLayerFx.z * 0.6 + wake * 0.7;
    vec3 finalCol = clamp(colAcc * glow / max(alphaAcc, 0.001), 0.0, 1.0);
    float outA = clamp(alphaAcc, 0.0, 1.0) * clamp(uColorStart.a, 0.0, 1.0);
    gl_FragColor = vec4(finalCol * outA, outA);
    return;
  }

  // uLayerKind == 4: Bezier Path layer
  float minDist = 1e6;
  float bestT = 0.0;
  vec2 prevPt = evalBezier(0.0);
  for (int i = 1; i <= 32; ++i) {
    float ft = float(i) / 32.0;
    vec2 curPt = evalBezier(ft);
    vec2 pa = p - prevPt;
    vec2 ba = curPt - prevPt;
    float h = clamp(dot(pa, ba) / max(dot(ba, ba), 1e-6), 0.0, 1.0);
    float d = length((pa - ba * h) * uResolution);
    if (d < minDist) {
      minDist = d;
      bestT = mix(float(i - 1) / 32.0, ft, h);
    }
    prevPt = curPt;
  }
  float wakePath = 0.0;
  if (uLayerMeta.z > 0.5) {
    float reach = max(uLayerMeta.w, 24.0);
    for (int i = 0; i < 24; ++i) {
      vec4 tp = uTrail[i];
      if (tp.w > 0.002) {
        float dist = length((p - tp.xy) * uResolution);
        if (dist < reach) wakePath = max(wakePath, (1.0 - smoothstep(0.0, reach, dist)) * tp.w);
      }
    }
  }
  float widthPx = max(1.5, uLayerFx.y * 1.8) * (1.0 + wakePath * 0.5);
  float core = 1.0 - smoothstep(widthPx * 0.4, widthPx * 1.6, minDist);
  float halo = exp(-minDist / max(widthPx * (1.8 + uLayerFx.z * 2.4), 1.0)) * (0.45 + 0.35 * uLayerFx.z);
  float pulsePos = fract(uTime * max(uLayerFx.x, 0.05) * 0.25);
  float pulse = exp(-pow(min(abs(bestT - pulsePos), 1.0 - abs(bestT - pulsePos)) * 6.5, 2.0));
  vec3 pathCol = mix(uColorStart.rgb, uColorEnd.rgb, bestT);
  pathCol = mix(pathCol, vec3(1.0), clamp(pulse * 0.65 + wakePath * 0.35, 0.0, 1.0));
  float outA = clamp((core + halo * (0.65 + pulse * 0.5)) * uColorStart.a, 0.0, 1.0);
  gl_FragColor = vec4(pathCol * outA, outA);
}
`;

  const PARTICLE_LAYER_VS = `
#ifdef GL_ES
precision highp float;
#endif
attribute vec4 data;   // kind=2, fx, fy, seed
attribute vec2 corner; // (-1..1, -1..1)
uniform vec2 uResolution;
uniform float uTime;
uniform vec4 uPointer;   // x, y, influence, time
uniform vec4 uParamsA;   // speed, size, glow, spread
uniform vec4 uParamsB;   // density, scale, offsetX, offsetY
uniform vec4 uModes;     // motion(0..4), shape(0..3), reaction(0..3), reachScale
uniform vec4 uReact;     // radius, strength, 0, 0
uniform vec4 uTrail[24];
uniform vec2 uBezier[4];
varying vec2 vCorner;
varying float vSeed;
varying float vAlpha;
varying float vWake;
varying float vHeading;

vec2 evalBezier(float t) {
  float u = 1.0 - t;
  return u*u*u*uBezier[0] + 3.0*u*u*t*uBezier[1] + 3.0*u*t*t*uBezier[2] + t*t*t*uBezier[3];
}

vec2 evalBezierTangent(float t) {
  float u = 1.0 - t;
  vec2 d = 3.0*u*u*(uBezier[1]-uBezier[0]) + 6.0*u*t*(uBezier[2]-uBezier[1]) + 3.0*t*t*(uBezier[3]-uBezier[2]);
  float l = length(d);
  return l > 1e-5 ? d / l : vec2(1.0, 0.0);
}

void main() {
  float s = data.w;
  float s1 = fract(data.z * 7.13 + s * 3.71);
  float spd = max(uParamsA.x, 0.02);
  float t = uTime * spd;
  float spread = max(uParamsA.w, 0.02);
  float glow = clamp(uParamsA.z, 0.0, 2.0);
  float sc = max(uParamsB.y, 0.05);
  vec2 center = uParamsB.zw;
  vec2 res = max(uResolution, vec2(1.0));
  float motion = uModes.x;
  vec2 pos = data.yz;
  vec2 pathVel = vec2(0.55 * res.x, 1.40 * res.y);
  float heading = 0.0;
  float alpha = 0.35 + 0.65 * s;

  if (motion < 0.5) {
    // Float
    pos = vec2(
      fract(data.y + 0.018 * t * (0.3 + s) + 0.02 * sin(t * 0.7 + s * 19.0)),
      fract(data.z + 0.024 * cos(t * 0.55 + data.y * 13.0) - 0.008 * t * (0.4 + s))
    );
    pos = center + (pos - 0.5) * sc;
    alpha *= 0.8 + 0.2 * sin(t * 1.4 + s * 25.0);
  } else if (motion < 1.5) {
    // Meteor (diagonal streak top-right -> bottom-left with per-particle parallax)
    float effW = min(res.x, res.y * 2.4);
    float xSpan = 0.55 * effW / max(res.x, 1.0);
    bool narrowBand = res.y < 140.0;
    float v = fract(data.z + t * (0.12 + 0.14 * s));
    float laneX = data.y - xSpan * v + (s1 - 0.5) * spread * 0.18;
    float y = narrowBand ? (v * 1.16 - 0.08) : (v * 1.4 - 0.2);
    pos = vec2(fract(laneX + 2.0), y);
    pos = center + (pos - 0.5) * sc;
    heading = atan(1.40 * res.y, -0.55 * effW);
    alpha *= (0.45 + 0.55 * s) * sin(clamp(v, 0.0, 1.0) * 3.14159);
    if (narrowBand) alpha = min(1.0, alpha * 1.45);
  } else if (motion < 2.5) {
    // Snow (drifting crystals with gentle rotation)
    float fall = fract(data.z + t * (0.045 + 0.065 * s));
    float sway = sin(t * (1.2 + s) + data.y * 17.0) * (0.018 + 0.025 * spread);
    pos = vec2(fract(data.y + sway), fall);
    pos = center + (pos - 0.5) * sc;
    heading = t * (0.35 + 0.45 * s) + data.y * 6.28318;
  } else if (motion < 3.5) {
    // Galaxy (spiral arms)
    float arm = floor(fract(s * 11.3) * 3.0);
    float rad = (0.04 + 0.44 * pow(max(data.z, 0.0001), 0.75)) * (0.65 + spread * 0.8) * sc;
    float spin = t * (0.28 / (0.18 + rad));
    float ang = arm * 2.094395 + rad * (4.2 + uParamsB.x) + (data.y - 0.5) * (0.45 + spread) - spin;
    vec2 ep = vec2(cos(ang) * rad, sin(ang) * rad * 0.64);
    pos = center + ep;
    heading = ang + 1.570796;
  } else {
    // AlongPath (cubic Bezier path follower)
    float bt = fract(data.y + t * (0.06 + 0.12 * s));
    vec2 pt = evalBezier(bt);
    vec2 tang = evalBezierTangent(bt);
    vec2 norm = vec2(-tang.y, tang.x);
    float jitter = (data.z - 0.5) * spread * 0.28 * (0.4 + 0.6 * sin(t + s * 15.0));
    pos = pt + norm * jitter;
    pathVel = tang * res;
    heading = atan(pathVel.y, pathVel.x);
  }

  // Interactive 24-slot pointer trail reaction (envelope-max blend matching cohavora-room.html)
  float wake = 0.0;
  float reaction = uModes.z;
  if (reaction > 0.5) {
    float reachScale = max(uModes.w, 0.25);
    float reach = max(uReact.x * reachScale, 12.0);
    float str = max(uReact.y, 0.0);
    vec2 wSumDisp = vec2(0.0);
    float wSum = 0.0;
    float maxW = 0.0;
    vec2 latestPt = vec2(0.5);
    float latestAge = 9999.0;
    float latestW = 0.0;
    for (int i = 0; i < 24; ++i) {
      vec4 tp = uTrail[i];
      if (tp.w > 0.002) {
        if (tp.z < latestAge) {
          latestAge = tp.z;
          latestPt = tp.xy;
          latestW = tp.w;
        }
        vec2 deltaPx = (pos - tp.xy) * res;
        float dist = length(deltaPx);
        if (dist < reach) {
          float q = dist / reach;
          float omq = 1.0 - q;
          float e = tp.w * omq;
          vec2 dir = dist > 0.5 ? deltaPx / dist : vec2(cos(s * 6.28318), sin(s * 6.28318));
          vec2 dispI = vec2(0.0);
          if (reaction < 1.5) {
            dispI = dir * (reach * 0.56 * str * omq);
          } else if (reaction < 2.5) {
            dispI = -deltaPx * (min(1.45 * str, 1.35) * omq);
          } else {
            dispI = -deltaPx * (min(str, 1.0) * omq);
          }
          float wt = e * e + 0.0001;
          wSumDisp += dispI * wt;
          wSum += wt;
          maxW = max(maxW, e);
        }
      }
    }
    vec2 disp = vec2(0.0);
    if (wSum > 0.0) {
      disp = (wSumDisp / wSum) * maxW;
      wake = maxW;
    }
    if (reaction > 2.5 && latestW > 0.002) {
      disp += (latestPt - 0.5) * res * (str * (0.32 + s1 * 0.48) * latestW);
      wake = max(wake, latestW * 0.5);
    }
    pos += disp / res;
  }

  float shape = uModes.y;
  float baseRadius = max(uParamsA.y, 0.5) * (0.45 + 1.15 * s * s);
  if (shape > 2.5) {
    // Streak: orthonormal basis in isotropic pixel space; q.x=+0.78 head, q.x=-1.0 tail
    vec2 velPx;
    if (motion > 0.5 && motion < 1.5) {
      float effW = min(res.x, res.y * 2.4);
      velPx = vec2(-0.55 * effW, 1.40 * res.y);
    } else if (motion >= 3.5) {
      velPx = dot(pathVel, pathVel) > 1e-4 ? pathVel : vec2(1.0, 0.0);
    } else {
      velPx = vec2(0.55 * res.x, 1.40 * res.y);
    }
    vec2 dir = normalize(velPx);
    vec2 perp = vec2(-dir.y, dir.x);
    bool narrowBand = res.y < 140.0;
    float halfLen = narrowBand ? clamp(baseRadius * (6.5 + 5.5 * s1), 16.0, res.y * 0.45) : baseRadius * (7.0 + 6.0 * s1);
    float halfW = narrowBand ? max(2.4, baseRadius * 1.8) : max(2.2, baseRadius * 1.65);
    vec2 pxOff = dir * (corner.x * halfLen) + perp * (corner.y * halfW);
    pos += pxOff / res;
  } else {
    float r;
    if (shape < 0.5) {
      r = baseRadius * (1.8 + glow * 1.4);
    } else if (shape < 1.5) {
      r = baseRadius * (2.2 + glow * 1.5);
    } else {
      r = baseRadius * (1.9 + glow * 0.6);
    }
    r *= (1.0 + 0.28 * wake);
    vec2 scCorner = corner * r;
    if (shape > 1.5) {
      float cH = cos(heading), sH = sin(heading);
      scCorner = vec2(scCorner.x * cH - scCorner.y * sH, scCorner.x * sH + scCorner.y * cH);
    }
    pos += scCorner / res;
  }

  vCorner = corner;
  vSeed = s;
  vAlpha = alpha * (1.0 + 0.75 * wake);
  vWake = wake;
  vHeading = heading;
  gl_Position = vec4(pos.x * 2.0 - 1.0, 1.0 - pos.y * 2.0, 0.0, 1.0);
}
`;

  const PARTICLE_LAYER_FS = `
#ifdef GL_ES
precision highp float;
#endif
varying vec2 vCorner;
varying float vSeed;
varying float vAlpha;
varying float vWake;
varying float vHeading;
uniform vec4 uColorStart; // rgb + opacity
uniform vec4 uColorEnd;   // rgb + shape(0..3)
uniform float uGlow;

void main() {
  float shape = uColorEnd.w;
  float glow = clamp(uGlow, 0.0, 2.0);
  vec2 q = vCorner;
  float d = length(q);
  float mask = 0.0;
  vec3 baseCol = mix(uColorStart.rgb, uColorEnd.rgb, vSeed);
  vec3 col = baseCol;

  if (shape < 0.5) {
    // 0: Dot (soft firefly radial glow + bright core + pinpoint highlight)
    float halo = exp(-d * d * 4.2) * (0.38 + 0.42 * glow) * (1.0 - smoothstep(0.72, 1.0, d));
    float core = 1.0 - smoothstep(0.08, 0.28, d);
    float tip = 1.0 - smoothstep(0.0, 0.12, d);
    mask = clamp(halo + core * 0.85 + tip * 0.55, 0.0, 1.0);
    col = mix(baseCol, vec3(1.0), clamp(core * 0.45 + tip * 0.55 + vWake * 0.35, 0.0, 1.0));
  } else if (shape < 1.5) {
    // 1: Star (sharp 4-point sparkle + soft halo + white pinpoint center)
    float halo = exp(-d * d * 5.2) * (0.35 + 0.35 * glow) * (1.0 - smoothstep(0.72, 1.0, d));
    float raysX = exp(-abs(q.y) * 18.0) * (1.0 - smoothstep(0.0, 0.96, abs(q.x)));
    float raysY = exp(-abs(q.x) * 18.0) * (1.0 - smoothstep(0.0, 0.96, abs(q.y)));
    float rays = max(raysX, raysY) * (1.0 - smoothstep(0.0, 0.98, d));
    float diag = exp(-min(abs(q.x + q.y), abs(q.x - q.y)) * 22.0) * (1.0 - smoothstep(0.0, 0.52, d)) * 0.42;
    float core = 1.0 - smoothstep(0.05, 0.22, d);
    float tip = 1.0 - smoothstep(0.0, 0.10, d);
    mask = clamp(halo + rays * 0.92 + diag + core * 0.65 + tip * 0.45, 0.0, 1.0);
    col = mix(baseCol, vec3(1.0), clamp(rays * 0.35 + core * 0.55 + tip * 0.50 + vWake * 0.35, 0.0, 1.0));
  } else if (shape < 2.5) {
    // 2: Snowflake (6-fold ice crystal stems + side barbs + frost core glow)
    float a = (d > 1e-4) ? atan(q.y, q.x) : 0.0;
    float branch = pow(max(abs(cos(a * 3.0)), 0.0001), 10.0);
    float arms = branch * (1.0 - smoothstep(0.76, 0.96, d));
    float segAngle = mod(a + 0.5235988, 1.0471976) - 0.5235988;
    vec2 lp = vec2(cos(segAngle), abs(sin(segAngle))) * d;
    float stem = (1.0 - smoothstep(0.025, 0.07, lp.y)) * (1.0 - smoothstep(0.72, 0.92, lp.x));
    float dBarb1 = abs((lp.x - 0.34) - lp.y) * 0.7071;
    float barb1 = (1.0 - smoothstep(0.02, 0.055, dBarb1)) * smoothstep(0.32, 0.36, lp.x) * (1.0 - smoothstep(0.18, 0.27, lp.y));
    float dBarb2 = abs((lp.x - 0.54) - lp.y) * 0.7071;
    float barb2 = (1.0 - smoothstep(0.02, 0.05, dBarb2)) * smoothstep(0.52, 0.56, lp.x) * (1.0 - smoothstep(0.14, 0.21, lp.y));
    float centerGlow = exp(-d * d * 7.5) * (0.45 + 0.3 * glow);
    float centerCore = 1.0 - smoothstep(0.08, 0.22, d);
    mask = clamp(max(max(stem, max(barb1, barb2) * 0.85), arms * 0.55) + centerGlow * 0.55 + centerCore * 0.65, 0.0, 1.0);
    col = mix(baseCol, vec3(1.0), clamp(centerCore * 0.8 + stem * 0.35 + vWake * 0.3, 0.0, 1.0));
  } else {
    // 3: Streak (slender meteor needle: tail at q.x=-1.0, white-hot head at q.x=+0.78)
    float tAlong = smoothstep(-1.0, 0.78, q.x);
    float tailFade = pow(max(tAlong, 0.0001), 1.75) * (1.0 - smoothstep(0.78, 0.92, q.x));
    float tailCore = exp(-abs(q.y) * (8.5 + (1.0 - tAlong) * 10.0));
    float tailAura = 0.36 * exp(-abs(q.y) * 3.6);
    float hd = length(vec2((q.x - 0.78) * 6.2, q.y * 1.15));
    float headCore = 1.0 - smoothstep(0.0, 0.30, hd);
    float headAura = exp(-hd * hd * 2.8) * (0.55 + 0.35 * glow);
    mask = clamp((tailCore + tailAura) * tailFade * 0.88 + headCore + headAura * 0.72, 0.0, 1.0);
    vec3 tailCol = mix(baseCol, vec3(0.92, 0.97, 1.0), clamp(tAlong * 0.45 + tailCore * 0.25, 0.0, 0.7));
    col = mix(tailCol, vec3(1.0), clamp(headCore + headAura * 0.35 + vWake * 0.3, 0.0, 1.0));
  }

  if (mask <= 0.002) discard;
  float outAlpha = clamp(mask * vAlpha * uColorStart.a * (0.72 + glow * 0.28), 0.0, 1.0);
  gl_FragColor = vec4(col * outAlpha, outAlpha);
}
`;

  function compileShader(gl, type, source) {
    const sh = gl.createShader(type);
    gl.shaderSource(sh, source);
    gl.compileShader(sh);
    if (!gl.getShaderParameter(sh, gl.COMPILE_STATUS)) {
      const log = gl.getShaderInfoLog(sh) || 'Shader compile error';
      gl.deleteShader(sh);
      throw new Error(log);
    }
    return sh;
  }

  function linkProgram(gl, vsSrc, fsSrc) {
    const vs = compileShader(gl, gl.VERTEX_SHADER, vsSrc);
    const fs = compileShader(gl, gl.FRAGMENT_SHADER, fsSrc);
    const prog = gl.createProgram();
    gl.attachShader(prog, vs);
    gl.attachShader(prog, fs);
    gl.bindAttribLocation(prog, 0, 'data');
    gl.bindAttribLocation(prog, 1, 'corner');
    gl.linkProgram(prog);
    gl.deleteShader(vs);
    gl.deleteShader(fs);
    if (!gl.getProgramParameter(prog, gl.LINK_STATUS)) {
      const log = gl.getProgramInfoLog(prog) || 'Program link error';
      gl.deleteProgram(prog);
      throw new Error(log);
    }
    return prog;
  }

  class WebGLThemeRenderer {
    constructor(canvas) {
      this.canvas = canvas;
      this.gl = null;
      this.glVersion = 'none';
      this.coreProg = null;
      this.quadProg = null;
      this.particleProg = null;
      this.vbo = null;
      this.mesh = null;
      this.wallpaperTex = null;
      this.wallpaperW = 0;
      this.wallpaperH = 0;
      this.motion = new MotionTracker();
      this.trailBuffer = new Float32Array(24 * 4);
      this.wasmModule = null;
      this.wasmStatus = 'standalone';

      // Runtime state
      this.mode = 1; // Nebula default
      this.scene = 6; // FullWindow
      this.tone = 'dark';
      this.mobile = false;
      this.globalIntensity = 1.0;
      this.trailReachScale = 1.0;
      this.themeSpec = null;
      this.startTimeMs = performance.now();
      this.fpsCounter = { frames: 0, lastTs: performance.now(), value: 60 };
      this.drawnParticlesThisFrame = 0;
    }

    init() {
      const opts = { alpha: true, antialias: true, depth: false, stencil: false, premultipliedAlpha: true };
      let gl = this.canvas.getContext('webgl2', opts);
      if (gl) {
        this.glVersion = 'WebGL2';
      } else {
        gl = this.canvas.getContext('webgl', opts) || this.canvas.getContext('experimental-webgl', opts);
        this.glVersion = gl ? 'WebGL1' : 'none';
      }
      if (!gl) {
        throw new Error('WebGL 1/2 context unavailable in this browser.');
      }
      this.gl = gl;

      this.coreProg = linkProgram(gl, SHADERS.vertex, SHADERS.fragment);
      this.quadProg = linkProgram(gl, LAYER_QUAD_VS, LAYER_QUAD_FS);
      this.particleProg = linkProgram(gl, PARTICLE_LAYER_VS, PARTICLE_LAYER_FS);

      this.mesh = buildCppMesh();
      this.vbo = gl.createBuffer();
      gl.bindBuffer(gl.ARRAY_BUFFER, this.vbo);
      gl.bufferData(gl.ARRAY_BUFFER, this.mesh.vertices, gl.STATIC_DRAW);
      gl.bindBuffer(gl.ARRAY_BUFFER, null);

      this.coreLocs = this._queryCoreLocations(gl, this.coreProg);
      this.quadLocs = this._queryQuadLocations(gl, this.quadProg);
      this.partLocs = this._queryParticleLocations(gl, this.particleProg);
      return true;
    }

    _queryCoreLocations(gl, p) {
      const trail = [];
      for (let i = 0; i < 24; ++i) trail.push(gl.getUniformLocation(p, `uTrail[${i}]`));
      return {
        base: gl.getUniformLocation(p, 'base'),
        accent: gl.getUniformLocation(p, 'accent'),
        lightColor: gl.getUniformLocation(p, 'lightColor'),
        pointer: gl.getUniformLocation(p, 'pointer'),
        sizeInfo: gl.getUniformLocation(p, 'sizeInfo'),
        action: gl.getUniformLocation(p, 'action'),
        uCornerClip: gl.getUniformLocation(p, 'uCornerClip'),
        uViewport: gl.getUniformLocation(p, 'uViewport'),
        uOrigin: gl.getUniformLocation(p, 'uOrigin'),
        uStyle: gl.getUniformLocation(p, 'uStyle'),
        uCustomBg: gl.getUniformLocation(p, 'uCustomBg'),
        uCustomGradA: gl.getUniformLocation(p, 'uCustomGradA'),
        uCustomGradB: gl.getUniformLocation(p, 'uCustomGradB'),
        uCustomFx: gl.getUniformLocation(p, 'uCustomFx'),
        uCustomFxColor: gl.getUniformLocation(p, 'uCustomFxColor'),
        uBgTex: gl.getUniformLocation(p, 'uBgTex'),
        trail,
      };
    }

    _queryQuadLocations(gl, p) {
      const trail = [];
      const bezier = [];
      for (let i = 0; i < 24; ++i) trail.push(gl.getUniformLocation(p, `uTrail[${i}]`));
      for (let i = 0; i < 4; ++i) bezier.push(gl.getUniformLocation(p, `uBezier[${i}]`));
      return {
        uLayerKind: gl.getUniformLocation(p, 'uLayerKind'),
        stopCount: gl.getUniformLocation(p, 'uStopCount'),
        stops: gl.getUniformLocation(p, 'uStops[0]'),
        uResolution: gl.getUniformLocation(p, 'uResolution'),
        uTime: gl.getUniformLocation(p, 'uTime'),
        uColorStart: gl.getUniformLocation(p, 'uColorStart'),
        uColorEnd: gl.getUniformLocation(p, 'uColorEnd'),
        uTransform: gl.getUniformLocation(p, 'uTransform'),
        uLayerFx: gl.getUniformLocation(p, 'uLayerFx'),
        uLayerMeta: gl.getUniformLocation(p, 'uLayerMeta'),
        uImageTex: gl.getUniformLocation(p, 'uImageTex'),
        trail,
        bezier,
      };
    }

    _queryParticleLocations(gl, p) {
      const trail = [];
      const bezier = [];
      for (let i = 0; i < 24; ++i) trail.push(gl.getUniformLocation(p, `uTrail[${i}]`));
      for (let i = 0; i < 4; ++i) bezier.push(gl.getUniformLocation(p, `uBezier[${i}]`));
      return {
        uResolution: gl.getUniformLocation(p, 'uResolution'),
        uTime: gl.getUniformLocation(p, 'uTime'),
        uPointer: gl.getUniformLocation(p, 'uPointer'),
        uParamsA: gl.getUniformLocation(p, 'uParamsA'),
        uParamsB: gl.getUniformLocation(p, 'uParamsB'),
        uModes: gl.getUniformLocation(p, 'uModes'),
        uReact: gl.getUniformLocation(p, 'uReact'),
        uColorStart: gl.getUniformLocation(p, 'uColorStart'),
        uColorEnd: gl.getUniformLocation(p, 'uColorEnd'),
        uGlow: gl.getUniformLocation(p, 'uGlow'),
        trail,
        bezier,
      };
    }

    async tryInitWasm() {
      if (typeof globalThis.CohavoraEffectsModule === 'function') {
        try {
          this.wasmModule = await globalThis.CohavoraEffectsModule();
          this.wasmStatus = 'wasm-ready';
          return true;
        } catch (_) {
          this.wasmStatus = 'standalone';
        }
      }
      return false;
    }

    setWallpaperFromSource(imageSource) {
      const gl = this.gl;
      if (!gl || !imageSource) return;
      const srcW = imageSource.naturalWidth || imageSource.videoWidth || imageSource.width || 0;
      const srcH = imageSource.naturalHeight || imageSource.videoHeight || imageSource.height || 0;
      if (!srcW || !srcH) return;

      // Enforce max 2560x1440 / 8MP decoded pixel budget for texture upload
      const maxPixels = SCHEMA.limits.maxImagePixels || 8000000;
      let scale = 1.0;
      if (srcW > 2560) scale = Math.min(scale, 2560 / srcW);
      if (srcH > 1440) scale = Math.min(scale, 1440 / srcH);
      if (srcW * scale * srcH * scale > maxPixels) {
        scale *= Math.sqrt(maxPixels / (srcW * scale * srcH * scale));
      }
      const w = Math.max(1, Math.floor(srcW * scale));
      const h = Math.max(1, Math.floor(srcH * scale));

      const tmpCanvas = document.createElement('canvas');
      tmpCanvas.width = w;
      tmpCanvas.height = h;
      const ctx = tmpCanvas.getContext('2d');
      ctx.drawImage(imageSource, 0, 0, w, h);

      if (!this.wallpaperTex) {
        this.wallpaperTex = gl.createTexture();
      }
      gl.bindTexture(gl.TEXTURE_2D, this.wallpaperTex);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MIN_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_MAG_FILTER, gl.LINEAR);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_S, gl.CLAMP_TO_EDGE);
      gl.texParameteri(gl.TEXTURE_2D, gl.TEXTURE_WRAP_T, gl.CLAMP_TO_EDGE);
      gl.texImage2D(gl.TEXTURE_2D, 0, gl.RGBA, gl.RGBA, gl.UNSIGNED_BYTE, tmpCanvas);
      gl.bindTexture(gl.TEXTURE_2D, null);

      this.wallpaperW = w;
      this.wallpaperH = h;
      // Release temporary CPU canvas immediately after GL upload
      tmpCanvas.width = 0;
      tmpCanvas.height = 0;
    }

    clearWallpaper() {
      if (this.gl && this.wallpaperTex) {
        this.gl.deleteTexture(this.wallpaperTex);
        this.wallpaperTex = null;
      }
      this.wallpaperW = 0;
      this.wallpaperH = 0;
    }

    _applyBlend(gl, blendName) {
      gl.enable(gl.BLEND);
      if (blendName === 'additive') {
        gl.blendFuncSeparate(gl.ONE, gl.ONE, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
      } else if (blendName === 'screen') {
        gl.blendFuncSeparate(gl.ONE, gl.ONE_MINUS_SRC_COLOR, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
      } else if (blendName === 'multiply') {
        gl.blendFuncSeparate(gl.DST_COLOR, gl.ONE_MINUS_SRC_ALPHA, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
      } else {
        gl.blendFuncSeparate(gl.ONE, gl.ONE_MINUS_SRC_ALPHA, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
      }
    }

    _bindMeshAttribs(gl) {
      gl.bindBuffer(gl.ARRAY_BUFFER, this.vbo);
      gl.enableVertexAttribArray(0);
      gl.enableVertexAttribArray(1);
      gl.vertexAttribPointer(0, 4, gl.FLOAT, false, 24, 0);
      gl.vertexAttribPointer(1, 2, gl.FLOAT, false, 24, 16);
    }

    _uploadTrail(gl, locs) {
      this.motion.writeTrailUniformArray(this.trailBuffer);
      if (locs.trail[0]) {
        gl.uniform4fv(locs.trail[0], this.trailBuffer);
      } else {
        for (let i = 0; i < 24; ++i) {
          if (locs.trail[i]) {
            gl.uniform4f(
              locs.trail[i],
              this.trailBuffer[i * 4],
              this.trailBuffer[i * 4 + 1],
              this.trailBuffer[i * 4 + 2],
              this.trailBuffer[i * 4 + 3]
            );
          }
        }
      }
    }

    _uploadBezier(gl, locs, bezierPoints) {
      const bp = bezierPoints && bezierPoints.length === 8 ? bezierPoints : [5, 78, 28, 6, 68, 94, 95, 19];
      for (let i = 0; i < 4; ++i) {
        if (locs.bezier[i]) {
          gl.uniform2f(locs.bezier[i], bp[i * 2] / 100.0, bp[i * 2 + 1] / 100.0);
        }
      }
    }

    _getSceneProfile(sceneId, mobile) {
      const name = SCENE_ID_TO_NAME[sceneId] || 'FullWindow';
      const entry = SCHEMA.sceneProfiles[name] || SCHEMA.sceneProfiles.FullWindow || DEFAULT_SCENE_PROFILES.FullWindow;
      const tier = mobile ? entry.mobile : entry.desktop;
      return tier || (mobile ? DEFAULT_SCENE_PROFILES.FullWindow.mobile : DEFAULT_SCENE_PROFILES.FullWindow.desktop);
    }

    _drawCoreShaderMode(gl, modeIdx, logicalW, logicalH, dpr, timeSec, palette, options = {}) {
      // Mode 2 (Moonlight) is retired/reserved; fall back safely to Nebula (1).
      if (modeIdx === 2) modeIdx = 1;
      const r = this.coreLocs;
      const prof = this._getSceneProfile(this.scene, this.mobile);
      const effStrength = options.strength !== undefined ? options.strength : prof.strength * this.globalIntensity;
      const scale = options.scale !== undefined ? options.scale : 1.0;

      gl.useProgram(this.coreProg);
      this._bindMeshAttribs(gl);

      if (r.base) gl.uniform4f(r.base, palette.surface[0], palette.surface[1], palette.surface[2], palette.dark);
      if (r.accent) gl.uniform4f(r.accent, palette.accent[0], palette.accent[1], palette.accent[2], effStrength);
      if (r.lightColor) gl.uniform3f(r.lightColor, palette.light[0], palette.light[1], palette.light[2]);
      if (r.pointer) gl.uniform4f(r.pointer, this.motion.x, this.motion.y, this.motion.influence, timeSec);
      if (r.sizeInfo) gl.uniform4f(r.sizeInfo, logicalW, logicalH, this.mobile ? 1.0 : 0.0, this.scene);
      if (r.uViewport) gl.uniform2f(r.uViewport, Math.round(logicalW * dpr), Math.round(logicalH * dpr));
      if (r.uCornerClip) gl.uniform4f(r.uCornerClip, 0, 0, 0, 0);
      if (r.uOrigin) gl.uniform4f(r.uOrigin, 0, 0, logicalW, logicalH);
      const useTex = modeIdx === 8 && this.wallpaperTex !== null && options.useTex !== false;
      const overlayBg = Boolean(options.overlayBackground) && modeIdx < 8;
      if (r.uStyle) gl.uniform4f(r.uStyle, modeIdx, this.globalIntensity, this.trailReachScale, (overlayBg || useTex) ? 1.0 : 0.0);
      if (r.action) gl.uniform2f(r.action, 0.0, 0.0);

      const bgCol = options.bgColor || palette.surface;
      const gradA = options.gradStart || palette.surface;
      const gradB = options.gradEnd || palette.accent;
      const texAspect = this.wallpaperH > 0 ? this.wallpaperW / this.wallpaperH : 1.0;
      const gradOpacity = overlayBg
        ? (options.gradOpacity !== undefined ? options.gradOpacity : 1.0)
        : (options.gradOpacity || 0.0);
      if (r.uCustomBg) gl.uniform4f(r.uCustomBg, bgCol[0], bgCol[1], bgCol[2], texAspect);
      if (r.uCustomGradA) gl.uniform4f(r.uCustomGradA, gradA[0], gradA[1], gradA[2], gradOpacity);
      if (r.uCustomGradB) gl.uniform4f(r.uCustomGradB, gradB[0], gradB[1], gradB[2], options.gradAngleRad || 2.268928);
      if (r.uCustomFx) gl.uniform4f(r.uCustomFx, options.speed || 1.0, options.sizeScale || 1.0, options.glow || 0.65, options.reaction !== undefined ? options.reaction : 1.0);
      const fxCol = options.fxColor || palette.accent;
      if (r.uCustomFxColor) gl.uniform4f(r.uCustomFxColor, fxCol[0], fxCol[1], fxCol[2], options.imageOpacity !== undefined ? options.imageOpacity : 1.0);

      this._uploadTrail(gl, r);

      if (useTex && this.wallpaperTex) {
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.wallpaperTex);
        if (r.uBgTex) gl.uniform1i(r.uBgTex, 0);
      }

      if (overlayBg) {
        this._applyBlend(gl, options.blend || 'normal');
        gl.drawArrays(gl.TRIANGLES, 0, 6);
        gl.disable(gl.BLEND);
      } else if (!options.skipBackground) {
        gl.disable(gl.BLEND);
        gl.drawArrays(gl.TRIANGLES, 0, 6);
      }

      let drawnParticleCount = 0;
      if (modeIdx !== 0 && scale > 0) {
        const maxCurves = this.mesh.maxCurves || 96;
        const maxPart = this.mesh.maxParticles || 6000;
        const exactOverride = options.exactParticleCount !== undefined ? options.exactParticleCount : -1;
        const capP = (n) => (exactOverride >= 0 ? clamp(exactOverride, 0, maxPart) : (options.particleCount !== undefined ? clamp(options.particleCount, 0, n) : n));
        let targetCurves = prof.curves;
        let targetParticles = prof.particles;
        let targetStars = prof.stars;
        let curveLimit = maxCurves;
        let blendKind = 'premultiplied';

        if (modeIdx === 1) {
          // Nebula: up to 96 curves (desktop) / 48 (mobile) / 64 (RoomPerimeter)
          targetCurves = Math.min(prof.curves, this.scene === 8 ? 64 : (this.mobile ? 48 : 96));
          targetParticles = capP(Math.min(prof.particles, this.mobile ? 780 : 1650));
          targetStars = Math.min(prof.stars, 8);
          blendKind = 'normal';
        } else if (modeIdx === 3) {
          // Tide: full particle budget, Additive on dark tone, premultiplied on light/teal
          targetCurves = 0;
          targetParticles = capP(Math.min(prof.particles, this.mobile ? 1100 : 6000));
          targetStars = 5;
          blendKind = palette.dark > 0.5 ? 'additive-one' : 'premultiplied';
        } else if (modeIdx === 4) {
          // Aurora: ambient veil particles only
          targetCurves = 0;
          targetParticles = capP(Math.min(prof.particles, 440));
          targetStars = 0;
          blendKind = 'premultiplied';
        } else if (modeIdx === 5) {
          // Orbit: preserve original 28/32 curves and particle logic unchanged
          const orbitProf = this.mobile
            ? { particles: 420, curves: 10, stars: 3 }
            : { particles: 3600, curves: 28, stars: 6 };
          const orbitMaxP = this.mobile ? SCHEMA.limits.maxParticlesMobile : SCHEMA.limits.maxParticlesDesktop;
          targetCurves = orbitProf.curves;
          curveLimit = 32;
          targetParticles = exactOverride >= 0 ? clamp(exactOverride, 0, maxPart) : (options.particleCount !== undefined ? clamp(options.particleCount, 0, orbitMaxP) : orbitProf.particles);
          targetStars = orbitProf.stars;
          blendKind = 'premultiplied';
        } else if (modeIdx === 6) {
          // Bokeh: 45 soft discs, Screen on dark tone, premultiplied on light/teal
          targetCurves = 0;
          targetParticles = capP(45);
          targetStars = 0;
          blendKind = palette.dark > 0.5 ? 'screen' : 'premultiplied';
        } else if (modeIdx === 7) {
          // Contours: 65 topographic curves only
          targetCurves = 65;
          targetParticles = 0;
          targetStars = 0;
          blendKind = 'premultiplied';
        } else {
          targetParticles = capP(prof.particles);
        }

        const drawCurves = clamp(Math.floor(targetCurves * scale), 0, curveLimit) * this.mesh.segments * 6;
        drawnParticleCount = exactOverride >= 0 ? clamp(exactOverride, 0, maxPart) : clamp(Math.floor(targetParticles * scale), 0, maxPart);
        const drawParticles = drawnParticleCount * 6;
        const drawStars = clamp(targetStars, 0, 8) * 6;

        this.drawnParticlesThisFrame += drawnParticleCount;

        if (options.blend) {
          this._applyBlend(gl, options.blend);
        } else {
          gl.enable(gl.BLEND);
          if (blendKind === 'additive-one') {
            gl.blendFuncSeparate(gl.ONE, gl.ONE, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
          } else if (blendKind === 'screen') {
            gl.blendFuncSeparate(gl.ONE, gl.ONE_MINUS_SRC_COLOR, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
          } else if (blendKind === 'normal') {
            gl.blendFuncSeparate(gl.SRC_ALPHA, gl.ONE_MINUS_SRC_ALPHA, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
          } else {
            gl.blendFuncSeparate(gl.ONE, gl.ONE_MINUS_SRC_ALPHA, gl.ONE, gl.ONE_MINUS_SRC_ALPHA);
          }
        }

        if (drawCurves > 0) gl.drawArrays(gl.TRIANGLES, this.mesh.curvesOffset, drawCurves);
        if (drawParticles > 0) gl.drawArrays(gl.TRIANGLES, this.mesh.particlesOffset, drawParticles);
        if (drawStars > 0) gl.drawArrays(gl.TRIANGLES, this.mesh.starsOffset, drawStars);
        gl.disable(gl.BLEND);
      }

      if (useTex) gl.bindTexture(gl.TEXTURE_2D, null);
      return drawnParticleCount;
    }

    _drawQuadLayer(gl, kind, layer, logicalW, logicalH, timeSec) {
      const q = this.quadLocs;
      const cStart = hexToRgbNorm(layer.colorStart, [0.03, 0.09, 0.18]);
      const cEnd = hexToRgbNorm(layer.colorEnd, [0.16, 0.20, 0.39]);
      const opacity = clamp(layer.opacity !== undefined ? layer.opacity : 1.0, 0, 1);

      gl.useProgram(this.quadProg);
      this._bindMeshAttribs(gl);
      this._applyBlend(gl, layer.blend || 'normal');

      if (kind === 1) {
        let stops = layer.gradientUniforms;
        if (!stops && Array.isArray(layer.gradientStops) && layer.gradientStops.length > 0) {
          const clamped = layer.gradientStops.slice(0, 6);
          stops = new Float32Array(clamped.flatMap((s) => {
            const rgb = hexToRgbNorm(s.color, [0.28, 0.79, 0.75]);
            return [rgb[0], rgb[1], rgb[2], clamp((Number(s.pos) || 0) / 100, 0, 1)];
          }));
        }
        gl.uniform1i(q.stopCount, stops ? stops.length / 4 : 0);
        if (stops?.length) gl.uniform4fv(q.stops, stops);
      }
      if (q.uLayerKind) gl.uniform1i(q.uLayerKind, kind);
      if (q.uResolution) gl.uniform2f(q.uResolution, logicalW, logicalH);
      if (q.uTime) gl.uniform1f(q.uTime, timeSec);
      if (q.uColorStart) gl.uniform4f(q.uColorStart, cStart[0], cStart[1], cStart[2], opacity);
      if (q.uColorEnd) gl.uniform4f(q.uColorEnd, cEnd[0], cEnd[1], cEnd[2], (layer.angle ?? 130) * Math.PI / 180);
      if (q.uTransform) gl.uniform4f(q.uTransform, layer.scale || 1.0, layer.offsetX !== undefined ? layer.offsetX : 0.5, layer.offsetY !== undefined ? layer.offsetY : 0.5, layer.blurAmount || 0.0);
      if (q.uLayerFx) gl.uniform4f(q.uLayerFx, layer.speed || 1.0, layer.size || 3.0, layer.glow !== undefined ? layer.glow : 0.65, layer.spread !== undefined ? layer.spread : 0.25);

      const reactIdx = SCHEMA.enums.PointerReaction[
        layer.reaction === 'none' ? 'None'
          : layer.reaction === 'attract' ? 'Attract'
          : layer.reaction === 'follow' ? 'Follow'
          : 'Repel'
      ] || 0;
      const texAspect = this.wallpaperH > 0 ? this.wallpaperW / this.wallpaperH : 1.0;
      if (q.uLayerMeta) gl.uniform4f(q.uLayerMeta, layer.density || 1.0, texAspect, reactIdx, layer.radius || 156);

      this._uploadTrail(gl, q);
      this._uploadBezier(gl, q, layer.bezierPoints);

      if (kind === 2 && this.wallpaperTex) {
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.wallpaperTex);
        if (q.uImageTex) gl.uniform1i(q.uImageTex, 0);
      }

      gl.drawArrays(gl.TRIANGLES, 0, 6);
      if (kind === 2) gl.bindTexture(gl.TEXTURE_2D, null);
      gl.disable(gl.BLEND);
    }

    _drawParticlesLayer(gl, layer, logicalW, logicalH, timeSec, remainingBudget) {
      const p = this.partLocs;
      const maxForDevice = this.mobile ? SCHEMA.limits.maxParticlesMobile : SCHEMA.limits.maxParticlesDesktop;
      const count = clamp(Math.floor(layer.count || 0), 0, Math.min(remainingBudget, maxForDevice));
      if (count <= 0) return 0;

      const cStart = hexToRgbNorm(layer.colorStart, [0.34, 0.71, 0.91]);
      const cEnd = hexToRgbNorm(layer.colorEnd, [0.85, 0.94, 1.0]);
      const opacity = clamp(layer.opacity !== undefined ? layer.opacity : 1.0, 0, 1);

      const motionMap = { float: 0, meteor: 1, snow: 2, galaxy: 3, alongPath: 4 };
      const shapeMap = { dot: 0, star: 1, snowflake: 2, streak: 3 };
      const reactMap = { none: 0, repel: 1, attract: 2, follow: 3 };
      const motionId = motionMap[layer.motion] !== undefined ? motionMap[layer.motion] : 0;
      const shapeId = shapeMap[layer.shape] !== undefined ? shapeMap[layer.shape] : 0;
      const reactId = reactMap[layer.reaction] !== undefined ? reactMap[layer.reaction] : 1;

      gl.useProgram(this.particleProg);
      this._bindMeshAttribs(gl);
      this._applyBlend(gl, layer.blend || 'normal');

      if (p.uResolution) gl.uniform2f(p.uResolution, logicalW, logicalH);
      if (p.uTime) gl.uniform1f(p.uTime, timeSec);
      if (p.uPointer) gl.uniform4f(p.uPointer, this.motion.x, this.motion.y, this.motion.influence, timeSec);
      if (p.uParamsA) gl.uniform4f(p.uParamsA, layer.speed !== undefined ? layer.speed : 1.0, layer.size || 3.0, layer.glow !== undefined ? layer.glow : 0.65, layer.spread !== undefined ? layer.spread : 0.25);
      if (p.uParamsB) gl.uniform4f(p.uParamsB, layer.density || 1.0, layer.scale || 1.0, layer.offsetX !== undefined ? layer.offsetX : 0.5, layer.offsetY !== undefined ? layer.offsetY : 0.5);
      if (p.uModes) gl.uniform4f(p.uModes, motionId, shapeId, reactId, this.trailReachScale);
      if (p.uReact) gl.uniform4f(p.uReact, layer.radius !== undefined ? layer.radius : 156, layer.strength !== undefined ? layer.strength : 0.8, 0, 0);
      if (p.uColorStart) gl.uniform4f(p.uColorStart, cStart[0], cStart[1], cStart[2], opacity);
      if (p.uColorEnd) gl.uniform4f(p.uColorEnd, cEnd[0], cEnd[1], cEnd[2], shapeId);
      if (p.uGlow) gl.uniform1f(p.uGlow, layer.glow !== undefined ? layer.glow : 0.65);

      this._uploadTrail(gl, p);
      this._uploadBezier(gl, p, layer.bezierPoints);

      gl.drawArrays(gl.TRIANGLES, this.mesh.particlesOffset, count * 6);
      gl.disable(gl.BLEND);
      this.drawnParticlesThisFrame += count;
      return count;
    }

    renderFrame(nowMs, selectedLayerReboundMs = 750, preview = null) {
      const gl = this.gl;
      if (!gl || !this.coreProg || !this.quadLocs || !this.partLocs) return;

      const dpr = Math.max(1.0, Math.min(window.devicePixelRatio || 1.0, 2.5));
      const rect = this.canvas; // CSS zoom must not multiply the framebuffer allocation.
      const logicalW = Math.max(16, Math.round(rect.clientWidth || 960));
      const logicalH = Math.max(16, Math.round(rect.clientHeight || 600));
      const fbW = Math.round(logicalW * dpr);
      const fbH = Math.round(logicalH * dpr);
      if (this.canvas.width !== fbW || this.canvas.height !== fbH) {
        this.canvas.width = fbW;
        this.canvas.height = fbH;
      }

      const dt = Math.min(0.1, Math.max(0.001, (nowMs - (this._lastFrameMs || nowMs)) / 1000.0));
      this._lastFrameMs = nowMs;
      this.motion.advance(dt, selectedLayerReboundMs);
      const timeSec = preview?.timeSec ?? (nowMs - this.startTimeMs) / 1000.0;

      // Track FPS
      this.fpsCounter.frames++;
      if (nowMs - this.fpsCounter.lastTs >= 500) {
        this.fpsCounter.value = Math.round((this.fpsCounter.frames * 1000) / (nowMs - this.fpsCounter.lastTs));
        this.fpsCounter.frames = 0;
        this.fpsCounter.lastTs = nowMs;
      }

      const current = preview?.animated || preview?.solo || this.themeSpec;
      const mode = preview?.solo ? 8 : this.mode;
      if (preview?.before) {
        const split = Math.round(fbW * preview.split);
        const { spec, mode: oldMode, intensity, tone, reach } = preview.before;
        const { globalIntensity, tone: currentTone, trailReachScale } = this;
        try {
          this.globalIntensity = intensity;
          this.tone = tone;
          this.trailReachScale = reach;
          this._drawScene(logicalW, logicalH, dpr, timeSec, spec, oldMode, [0, split]);
        } finally {
          this.globalIntensity = globalIntensity;
          this.tone = currentTone;
          this.trailReachScale = trailReachScale;
        }
        this._drawScene(logicalW, logicalH, dpr, timeSec, current, mode, [split, fbW - split]);
      } else {
        this._drawScene(logicalW, logicalH, dpr, timeSec, current, mode);
      }
    }

    // Reuse the live context before its full redraw. Copy only a small isolated layer.
    drawThumbnail(target, layer) {
      const gl = this.gl;
      if (!gl || !this.coreProg || !this.quadLocs || !this.partLocs || gl.isContextLost()) return;
      const w = Math.min(target.width, gl.drawingBufferWidth);
      const h = Math.min(target.height, gl.drawingBufferHeight);
      if (!w || !h) return;
      const spec = { background: this.themeSpec.background, layers: [{ ...layer, visible: true }] };
      this._drawScene(w, h, 1, 2, spec, 8, [0, w]);
      target.getContext('2d').drawImage(this.canvas, 0, gl.drawingBufferHeight - h, w, h,
        0, 0, target.width, target.height);
    }

    _drawScene(logicalW, logicalH, dpr, timeSec, spec, mode, clip = null) {
      const gl = this.gl;
      const fbW = Math.round(logicalW * dpr);
      const fbH = Math.round(logicalH * dpr);
      gl.viewport(0, 0, fbW, fbH);
      gl.disable(gl.DEPTH_TEST);
      gl.disable(gl.CULL_FACE);
      if (clip) {
        gl.enable(gl.SCISSOR_TEST);
        gl.scissor(clip[0], 0, clip[1], fbH);
      } else {
        gl.disable(gl.SCISSOR_TEST);
      }
      this.drawnParticlesThisFrame = 0;

      const tonePal = TONE_PALETTES[this.tone] || TONE_PALETTES.dark;
      const basePalette = resolvePalette(tonePal.surface, tonePal.accent);

      const activeMode = mode === 2 ? 1 : mode;
      if (activeMode !== 8 || !spec) {
        this._drawCoreShaderMode(gl, activeMode, logicalW, logicalH, dpr, timeSec, basePalette);
      } else {
        // Mode 8 (Custom): solid background + compose up to 8 layers bottom-to-top
        const bgRgb = hexToRgbNorm(spec.background || tonePal.surface);
        gl.clearColor(bgRgb[0], bgRgb[1], bgRgb[2], 1.0);
        gl.clear(gl.COLOR_BUFFER_BIT);

        const layers = (spec.layers || []).slice(0, SCHEMA.limits.maxLayers || 8);
        let remainingParticles = this.mobile
          ? (SCHEMA.limits.maxParticlesMobile || 600)
          : (SCHEMA.limits.maxParticlesDesktop || 4000);

        // Mode 2 (Moonlight) is retired/reserved; historical 'moonlight' layer falls back to nebula (1).
        const coreTypeToMode = {
          nebula: 1,
          moonlight: 1,
          tide: 3,
          aurora: 4,
          orbit: 5,
          bokeh: 6,
          contours: 7,
        };

        for (let i = 0; i < layers.length; ++i) {
          const layer = layers[i];
          if (!layer || layer.visible === false) continue;

          if (layer.type === 'gradient') {
            this._drawQuadLayer(gl, 1, layer, logicalW, logicalH, timeSec);
          } else if (layer.type === 'image') {
            if (this.wallpaperTex) {
              this._drawQuadLayer(gl, 2, layer, logicalW, logicalH, timeSec);
            }
          } else if (layer.type === 'ribbon') {
            this._drawQuadLayer(gl, 3, layer, logicalW, logicalH, timeSec);
          } else if (layer.type === 'path') {
            this._drawQuadLayer(gl, 4, layer, logicalW, logicalH, timeSec);
          } else if (layer.type === 'particles') {
            const used = this._drawParticlesLayer(gl, layer, logicalW, logicalH, timeSec, remainingParticles);
            remainingParticles = Math.max(0, remainingParticles - used);
          } else if (coreTypeToMode[layer.type] !== undefined) {
            const subMode = coreTypeToMode[layer.type];
            const subPal = resolvePalette(spec.background || tonePal.surface, layer.colorStart || tonePal.accent);
            const subProf = this._getSceneProfile(this.scene, this.mobile);
            const subScale = clamp(layer.scale || 1.0, 0.1, 2.0);
            const reqCount = layer.count !== undefined ? layer.count : 550;
            const exactParticles = computeLayerParticleCount(subMode, this.scene, this.mobile, subProf, 1.0, subScale, reqCount, remainingParticles);
            const reactMap = { none: 0, repel: 1, attract: 2, follow: 3 };
            // Procedural passes have no layer origin uniform. Offset their viewport
            // in framebuffer pixels and restore it before the next pass.
            const dx = Math.round(((layer.offsetX ?? .5) - .5) * fbW);
            const dy = Math.round((.5 - (layer.offsetY ?? .5)) * fbH);
            if (dx || dy) gl.viewport(dx, dy, fbW, fbH);
            const drawn = this._drawCoreShaderMode(gl, subMode, logicalW, logicalH, dpr, timeSec * Math.max(layer.speed || 1, 0.05), subPal, {
              overlayBackground: true,
              gradStart: hexToRgbNorm(layer.colorStart, [0.20, 0.96, 0.78]),
              gradEnd: hexToRgbNorm(layer.colorEnd, [0.78, 0.54, 1.0]),
              gradOpacity: 1.0,
              strength: clamp((layer.opacity !== undefined ? layer.opacity : 1.0) * this.globalIntensity, 0, 2),
              scale: subScale,
              exactParticleCount: exactParticles,
              blend: layer.blend || (subMode >= 3 ? 'screen' : 'normal'),
              speed: layer.speed || 1.0,
              glow: layer.glow || 0.65,
              reaction: reactMap[layer.reaction] !== undefined ? reactMap[layer.reaction] : 1,
            });
            if (dx || dy) gl.viewport(0, 0, fbW, fbH);
            remainingParticles = Math.max(0, remainingParticles - (drawn || 0));
          }
        }
      }

      gl.disableVertexAttribArray(0);
      gl.disableVertexAttribArray(1);
      gl.bindBuffer(gl.ARRAY_BUFFER, null);
      gl.useProgram(null);
    }

    getDiagnostics() {
      return {
        glVersion: this.glVersion,
        wasmStatus: this.wasmStatus,
        fps: this.fpsCounter.value,
        drawnParticles: this.drawnParticlesThisFrame,
        wallpaperPixels: this.wallpaperW * this.wallpaperH,
        wallpaperSize: `${this.wallpaperW}x${this.wallpaperH}`,
      };
    }

    dispose() {
      const gl = this.gl;
      if (!gl) return;
      this.clearWallpaper();
      if (this.vbo) { gl.deleteBuffer(this.vbo); this.vbo = null; }
      if (this.coreProg) { gl.deleteProgram(this.coreProg); this.coreProg = null; }
      if (this.quadProg) { gl.deleteProgram(this.quadProg); this.quadProg = null; }
      if (this.particleProg) { gl.deleteProgram(this.particleProg); this.particleProg = null; }
      this.gl = null;
    }
  }

  function evaluateLayerAtTime(layer, timeSec, durationSec = 8, loop = true) {
    const base = {
      opacity: layer && layer.opacity !== undefined ? layer.opacity : 1.0,
      scale: layer && layer.scale !== undefined ? layer.scale : 1.0,
      offsetX: layer && layer.offsetX !== undefined ? layer.offsetX : 0.5,
      offsetY: layer && layer.offsetY !== undefined ? layer.offsetY : 0.5,
      angle: layer && layer.angle !== undefined ? layer.angle : 130.0,
      size: layer && layer.size !== undefined ? layer.size : 3.0,
      glow: layer && layer.glow !== undefined ? layer.glow : 0.65,
      bezierPoints: (layer && Array.isArray(layer.bezierPoints) && layer.bezierPoints.length === 8)
        ? layer.bezierPoints.slice()
        : [5, 78, 28, 6, 68, 94, 95, 19],
    };
    const kfs = layer && Array.isArray(layer.keyframes) ? layer.keyframes : [];
    if (kfs.length === 0) return base;

    const dur = clamp(Number.isFinite(durationSec) ? durationSec : 8, 1, 60);
    const safeTime = Number.isFinite(timeSec) ? timeSec : 0;
    const phase = loop ? (Math.max(0, safeTime) % dur) : clamp(safeTime, 0, dur);
    const tickF = (phase / dur) * 1000;

    let rightIdx = kfs.length;
    for (let i = 0; i < kfs.length; ++i) {
      if (kfs[i].at >= tickF) {
        rightIdx = i;
        break;
      }
    }
    const a = rightIdx >= kfs.length ? kfs[kfs.length - 1] : (rightIdx === 0 ? kfs[0] : kfs[rightIdx - 1]);
    const b = rightIdx >= kfs.length ? kfs[kfs.length - 1] : (rightIdx === 0 ? kfs[0] : kfs[rightIdx]);
    let f = (a === b || tickF >= b.at) ? 1 : clamp((tickF - a.at) / (b.at - a.at), 0, 1);
    if (a.ease === 'smooth') f = f * f * (3 - 2 * f);
    else if (a.ease === 'hold' && f < 1) f = 0;

    const lerp = (va, vb, fb) => {
      const na = va !== undefined ? va : fb;
      const nb = vb !== undefined ? vb : fb;
      return na + (nb - na) * f;
    };
    const out = {
      opacity: lerp(a.opacity, b.opacity, base.opacity),
      scale: lerp(a.scale, b.scale, base.scale),
      offsetX: lerp(a.offsetX, b.offsetX, base.offsetX),
      offsetY: lerp(a.offsetY, b.offsetY, base.offsetY),
      angle: lerp(a.angle, b.angle, base.angle),
      size: lerp(a.size, b.size, base.size),
      glow: lerp(a.glow, b.glow, base.glow),
      bezierPoints: base.bezierPoints.slice(),
    };
    const ba = Array.isArray(a.bezierPoints) && a.bezierPoints.length === 8 ? a.bezierPoints : base.bezierPoints;
    const bb = Array.isArray(b.bezierPoints) && b.bezierPoints.length === 8 ? b.bezierPoints : base.bezierPoints;
    for (let i = 0; i < 8; ++i) out.bezierPoints[i] = ba[i] + (bb[i] - ba[i]) * f;
    return out;
  }

  return Object.freeze({
    SHADERS,
    SCHEMA,
    TONE_PALETTES,
    resolvePalette,
    baseParticleBudgetForMode,
    computeLayerParticleCount,
    evaluateLayerAtTime,
    MotionTracker,
    buildCppMesh,
    WebGLThemeRenderer,
  });
});
