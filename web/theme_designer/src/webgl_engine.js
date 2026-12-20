// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

// Cohavora Theme Designer — Real-time WebGL 1/2 Rendering Engine + C++ Motion/Palette Parity.
// Runs standalone using generated_shaders.js + WebGL 1/2, with optional cohavora_effects.wasm bridge.
(function (root, factory) {
  if (typeof module === 'object' && module.exports) {
    module.exports = factory(require('./generated_shaders.js'), require('./client_theme.js'));
  } else {
    root.CohavoraWebGLEngine = factory(root.CohavoraShaders, root.CohavoraClientTheme);
  }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (shaders, client) {
  'use strict';

  const {SHADERS, SCHEMA} = shaders;
  const invert = entries => Object.fromEntries(Object.entries(entries).map(([key,id]) => [id,key]));
  const SCENE_ID_TO_NAME = invert(SCHEMA.enums.Scene);
  const MODE_NAMES = invert(SCHEMA.enums.Mode);
  const coreTypeToMode = Object.fromEntries(Object.entries(SCHEMA.canonicalNames.layerType)
    .filter(([name]) => Object.hasOwn(SCHEMA.enums.Mode,name))
    .map(([name,type]) => [type,SCHEMA.enums.Mode[name]]));
  coreTypeToMode.moonlight = SCHEMA.enums.Mode.Nebula;
  const TONE_PALETTES = Object.fromEntries(Object.entries(client.colors).map(([tone,c]) => [tone,{
    surface:c.Window, surfaceCard:c.Surface, surfaceAlt:c.SurfaceAlt, text:c.Text,
    textSecondary:c.TextSecondary, textMuted:c.TextMuted, border:c.Border,
    accent:c.Accent, accentSoft:c.AccentSoft, onAccent:c.OnAccent, pressed:c.Pressed,
  }]));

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

  function drawBudget(field, modeIdx, sceneId, mobile, profile) {
    const scene = SCENE_ID_TO_NAME[sceneId] || 'FullWindow';
    const device = mobile ? 'mobile' : 'desktop';
    const p = profile || SCHEMA.sceneProfiles[scene][device];
    const rule = client.draw.modes[MODE_NAMES[modeIdx]]?.[field];
    if (rule) {
      const limit = scene === 'RoomPerimeter' && rule.room !== undefined ? rule.room : rule[device];
      return rule.bounded ? Math.min(p[field], limit) : limit;
    }
    const override = client.draw.overrides[scene]?.[field]?.[device];
    return Math.min(override ?? p[field], client.draw.caps[field]);
  }

  function baseParticleBudgetForMode(modeIdx, sceneId, mobile, prof) {
    return drawBudget('particles',modeIdx,sceneId,mobile,prof);
  }

  function computeLayerParticleCount(modeIdx, sceneId, mobile, prof, qualityScale, layerScale, requestedCount, remainingBudget) {
    if (remainingBudget <= 0 || qualityScale <= 0 || requestedCount === 0) return 0;
    const baseBudget = baseParticleBudgetForMode(modeIdx, sceneId, mobile, prof);
    const capped = requestedCount >= 0 ? Math.min(baseBudget, requestedCount) : baseBudget;
    const effScale = clamp(layerScale, 0.1, 2.0) * Math.max(0, qualityScale);
    const maxMeshP = SCHEMA.limits.meshMaxParticles;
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
      this.kMaxTrailPoints = SCHEMA.limits.maxTrailPoints;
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
      const moved = dx * dx + dy * dy >= client.motion.moveThreshold ** 2;
      if (firstEmit || moved || this.emitCooldown <= 0.0) {
        this.trail[this.trailHead] = { x: this.targetX, y: this.targetY, age: 0.0, strength: 1.0 };
        this.trailHead = (this.trailHead + 1) % this.kMaxTrailPoints;
        this.lastEmitX = this.targetX;
        this.lastEmitY = this.targetY;
        this.emitCooldown = client.motion.cooldown;
      }
    }

    advance(seconds, reboundMs = 750) {
      const dt = Math.max(0.0, seconds);
      this.elapsed = Math.min(3600.0, this.elapsed + dt);
      const f = 1.0 - Math.exp(-dt * client.motion.pointerRate);
      this.x += (this.targetX - this.x) * f;
      this.y += (this.targetY - this.y) * f;
      this.influence += ((this.active ? 1.0 : 0.0) - this.influence) * (1.0 - Math.exp(-dt * client.motion.influenceRate));
      if (!this.active && this.influence < 0.003) this.influence = 0.0;
      this.emitCooldown = Math.max(0.0, this.emitCooldown - dt);

      const reboundScale = SCHEMA.layerDefaults.reboundMs / clamp(reboundMs || SCHEMA.layerDefaults.reboundMs, 50, 5000);
      const trailDecay = Math.exp(-dt * client.motion.decay * reboundScale);
      for (let i = 0; i < this.trail.length; ++i) {
        const tp = this.trail[i];
        tp.age = Math.min(3600.0, tp.age + dt);
        if (tp.strength > 0.0) {
          tp.strength *= trailDecay;
          if (tp.strength < client.motion.cutoff) tp.strength = 0.0;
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
    const segments = SCHEMA.limits.meshSegments;
    const maxCurves = SCHEMA.limits.meshMaxCurves;
    const maxParticles = SCHEMA.limits.meshMaxParticles;
    const corners = [[-1, -1], [1, -1], [1, 1], [1, 1], [-1, 1], [-1, -1]];
    const totalQuads = 1 + maxCurves * segments + maxParticles + client.stars.length;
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
    const kAlpha1 = SCHEMA.mesh.kAlpha1;
    const kAlpha2 = SCHEMA.mesh.kAlpha2;
    for (let i = 0; i < maxParticles; ++i) {
      const idx = i + 1;
      let fx = 0.5 + idx * kAlpha1;
      fx -= Math.floor(fx);
      let fy = 0.5 + idx * kAlpha2;
      fy -= Math.floor(fy);
      pushQuad(2, fx, fy, nextRand());
    }
    const starsOffset = ptr / 6;

    for (const [x,y,seed] of client.stars) pushQuad(3,x,y,seed);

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

  // The native renderer and the WebGL preview share all six GLSL shader stages.
  function wireIds(family, enumeration) {
    return Object.fromEntries(Object.entries(SCHEMA.canonicalNames[family])
      .map(([name, wire]) => [wire, SCHEMA.enums[enumeration][name]]));
  }
  const reactMap = wireIds('reaction','PointerReaction');
  const shapeMap = wireIds('shape','ParticleShape');
  const motionMap = wireIds('motion','ParticleMotion');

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
      this.trailBuffer = new Float32Array(SCHEMA.limits.maxTrailPoints * 4);
      this.wasmModule = null;
      this.wasmStatus = 'standalone';

      // Runtime state
      this.mode = 1; // Nebula default
      this.scene = SCHEMA.enums.Scene.FullWindow;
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
      this.quadProg = linkProgram(gl, client.shaders.customQuadVertex, client.shaders.customQuadFragment);
      this.particleProg = linkProgram(gl, client.shaders.customParticleVertex, client.shaders.customParticleFragment);

      this.mesh = buildCppMesh();
      this.vbo = gl.createBuffer();
      gl.bindBuffer(gl.ARRAY_BUFFER, this.vbo);
      gl.bufferData(gl.ARRAY_BUFFER, this.mesh.vertices, gl.STATIC_DRAW);
      gl.bindBuffer(gl.ARRAY_BUFFER, null);

      this.coreLocs = this._queryCoreLocations(gl, this.coreProg);
      this.quadLocs = this._queryLayerLocations(gl, this.quadProg);
      this.partLocs = this._queryLayerLocations(gl, this.particleProg);
      return true;
    }

    _queryCoreLocations(gl, p) {
      const trail = [gl.getUniformLocation(p, 'uTrail[0]')];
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

    _queryLayerLocations(gl, program) {
      const locations = {};
      for(const name of ['uLocalSize','uOrigin','uViewport','uCornerClip','uTime','uLayerKind',
        'uColorStart','uColorEnd','uTransform','uLayerFx','uBezier01','uBezier23','uBgTex',
        'uParamsA','uParamsB','uReact']){
        locations[name] = gl.getUniformLocation(program,name);
      }
      locations.stops = gl.getUniformLocation(program,'uStops[0]');
      locations.trail = [gl.getUniformLocation(program,'uTrail[0]')];
      return locations;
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
      const maxPixels = SCHEMA.limits.maxImagePixels;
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

    _uploadTrail(gl, locs, strength = 1) {
      if (!locs.trail[0]) return;
      this.motion.writeTrailUniformArray(this.trailBuffer);
      if (strength !== 1) {
        for (let i=3; i<this.trailBuffer.length; i+=4) this.trailBuffer[i]*=strength;
      }
      gl.uniform4fv(locs.trail[0], this.trailBuffer);
    }

    _uploadLayer(gl, locs, layer, w, h, dpr, time, minSpeed) {
      gl.uniform4f(locs.uLocalSize, w, h, dpr, 0);
      gl.uniform4f(locs.uOrigin, 0, 0, w, h);
      gl.uniform2f(locs.uViewport, Math.round(w*dpr), Math.round(h*dpr));
      gl.uniform4f(locs.uCornerClip, 0, 0, 0, 0);
      gl.uniform4f(locs.uTime, time, clamp(layer.speed,minSpeed,5), Math.max(.5,layer.size), clamp(layer.glow,0,2));
      const bp = layer.bezierPoints || SCHEMA.layerDefaults.bezierPoints;
      gl.uniform4f(locs.uBezier01, bp[0]/100, bp[1]/100, bp[2]/100, bp[3]/100);
      gl.uniform4f(locs.uBezier23, bp[4]/100, bp[5]/100, bp[6]/100, bp[7]/100);
      this._uploadTrail(gl, locs);
    }

    _getSceneProfile(sceneId, mobile) {
      const name = SCENE_ID_TO_NAME[sceneId] || 'FullWindow';
      return SCHEMA.sceneProfiles[name][mobile ? 'mobile' : 'desktop'];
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
      if (r.pointer) gl.uniform4f(r.pointer, this.motion.x, this.motion.y, this.motion.influence * (options.reactStrength ?? 1), timeSec);
      if (r.sizeInfo) gl.uniform4f(r.sizeInfo, logicalW, logicalH, this.mobile ? 1.0 : 0.0, this.scene);
      if (r.uViewport) gl.uniform2f(r.uViewport, Math.round(logicalW * dpr), Math.round(logicalH * dpr));
      if (r.uCornerClip) gl.uniform4f(r.uCornerClip, 0, 0, 0, 0);
      if (r.uOrigin) gl.uniform4f(r.uOrigin, 0, 0, logicalW, logicalH);
      const useTex = modeIdx === 8 && this.wallpaperTex !== null && options.useTex !== false;
      const overlayBg = Boolean(options.overlayBackground) && modeIdx !== SCHEMA.enums.Mode.Custom;
      if (r.uStyle) gl.uniform4f(r.uStyle, modeIdx, this.globalIntensity, options.reach ?? this.trailReachScale, (overlayBg || useTex) ? 1.0 : 0.0);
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

      this._uploadTrail(gl, r, options.reactStrength);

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
        const maxCurves = this.mesh.maxCurves;
        const maxPart = this.mesh.maxParticles;
        const exactOverride = options.exactParticleCount !== undefined ? options.exactParticleCount : -1;
        const capP = (n) => (exactOverride >= 0 ? clamp(exactOverride, 0, maxPart) : (options.particleCount !== undefined ? clamp(options.particleCount, 0, n) : n));
        const targetCurves = drawBudget('curves', modeIdx, this.scene, this.mobile, prof);
        const targetParticles = capP(baseParticleBudgetForMode(modeIdx, this.scene, this.mobile, prof));
        const targetStars = drawBudget('stars', modeIdx, this.scene, this.mobile, prof);
        const dark = palette.dark > .5;
        const blendKind = modeIdx === SCHEMA.enums.Mode.Nebula ? 'normal'
          : dark && modeIdx === SCHEMA.enums.Mode.Tide ? 'additive-one'
          : dark && modeIdx === SCHEMA.enums.Mode.Bokeh ? 'screen' : 'premultiplied';

        const drawCurves = clamp(Math.floor(targetCurves * scale), 0, maxCurves) * this.mesh.segments * 6;
        drawnParticleCount = exactOverride >= 0 ? clamp(exactOverride, 0, maxPart) : clamp(Math.floor(targetParticles * scale), 0, maxPart);
        const drawParticles = drawnParticleCount * 6;
        const drawStars = clamp(targetStars, 0, client.stars.length) * 6;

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

    _drawQuadLayer(gl, kind, layer, logicalW, logicalH, dpr, timeSec) {
      const q = this.quadLocs;
      const cStart = hexToRgbNorm(layer.colorStart, [0.03, 0.09, 0.18]);
      const cEnd = hexToRgbNorm(layer.colorEnd, [0.16, 0.20, 0.39]);
      const opacity = clamp(layer.opacity !== undefined ? layer.opacity : 1.0, 0, 1);

      gl.useProgram(this.quadProg);
      this._bindMeshAttribs(gl);
      this._applyBlend(gl, layer.blend || 'normal');

      let stopCount = 0;
      if (kind === 1) {
        let stops = layer.gradientUniforms;
        if (!stops && Array.isArray(layer.gradientStops) && layer.gradientStops.length > 0) {
          const clamped = layer.gradientStops.slice(0, client.limits.maxGradientStops);
          stops = new Float32Array(clamped.flatMap((s) => {
            const rgb = hexToRgbNorm(s.color, [0.28, 0.79, 0.75]);
            return [rgb[0], rgb[1], rgb[2], clamp((Number(s.pos) || 0) / 100, 0, 1)];
          }));
        }
        stopCount = stops ? stops.length / 4 : 0;
        if (stops?.length) gl.uniform4fv(q.stops, stops);
      }
      this._uploadLayer(gl, q, layer, logicalW, logicalH, dpr, timeSec, .05);
      const aspect = this.wallpaperH > 0 ? this.wallpaperW / this.wallpaperH : 1;
      gl.uniform4f(q.uLayerKind, kind, opacity, aspect, stopCount);
      gl.uniform4f(q.uColorStart, ...cStart, opacity);
      gl.uniform4f(q.uColorEnd, ...cEnd, layer.angle * Math.PI / 180);
      gl.uniform4f(q.uTransform, Math.max(.05,layer.scale), layer.offsetX, layer.offsetY, Math.max(0,layer.blurAmount));
      gl.uniform4f(q.uLayerFx, Math.max(.02,layer.spread), Math.max(.1,layer.density), reactMap[layer.reaction], Math.max(12,layer.radius));

      if (kind === 2 && this.wallpaperTex) {
        gl.activeTexture(gl.TEXTURE0);
        gl.bindTexture(gl.TEXTURE_2D, this.wallpaperTex);
        if (q.uBgTex) gl.uniform1i(q.uBgTex, 0);
      }

      gl.drawArrays(gl.TRIANGLES, 0, 6);
      if (kind === 2) gl.bindTexture(gl.TEXTURE_2D, null);
      gl.disable(gl.BLEND);
    }

    _drawParticlesLayer(gl, layer, logicalW, logicalH, dpr, timeSec, remainingBudget) {
      const p = this.partLocs;
      const maxForDevice = this.mobile ? SCHEMA.limits.maxParticlesMobile : SCHEMA.limits.maxParticlesDesktop;
      const count = clamp(Math.floor(layer.count || 0), 0, Math.min(remainingBudget, maxForDevice));
      if (count <= 0) return 0;

      const cStart = hexToRgbNorm(layer.colorStart, [0.34, 0.71, 0.91]);
      const cEnd = hexToRgbNorm(layer.colorEnd, [0.85, 0.94, 1.0]);
      const opacity = clamp(layer.opacity !== undefined ? layer.opacity : 1.0, 0, 1);

      const motionId = motionMap[layer.motion] !== undefined ? motionMap[layer.motion] : 0;
      const shapeId = shapeMap[layer.shape] !== undefined ? shapeMap[layer.shape] : 0;
      const reactId = reactMap[layer.reaction] !== undefined ? reactMap[layer.reaction] : 1;

      gl.useProgram(this.particleProg);
      this._bindMeshAttribs(gl);
      this._applyBlend(gl, layer.blend || 'normal');

      this._uploadLayer(gl, p, layer, logicalW, logicalH, dpr, timeSec, .02);
      gl.uniform4f(p.uParamsA, Math.max(.02,layer.spread), Math.max(.1,layer.density), Math.max(.05,layer.scale), this.trailReachScale);
      gl.uniform4f(p.uParamsB, layer.offsetX, layer.offsetY, motionId, shapeId);
      gl.uniform4f(p.uReact, reactId, Math.max(12,layer.radius), Math.max(0,layer.strength), 1);
      gl.uniform4f(p.uColorStart, ...cStart, opacity);
      gl.uniform4f(p.uColorEnd, ...cEnd, shapeId);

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
      this.editingCanvas = preview?.editingCanvas;
      this.motion.advance(dt, this.editingCanvas ? selectedLayerReboundMs : SCHEMA.layerDefaults.reboundMs);
      const timeSec = preview?.timeSec ?? (nowMs - this.startTimeMs) / 1000.0;

      // Track FPS
      this.fpsCounter.frames++;
      if (nowMs - this.fpsCounter.lastTs >= 500) {
        this.fpsCounter.value = Math.round((this.fpsCounter.frames * 1000) / (nowMs - this.fpsCounter.lastTs));
        this.fpsCounter.frames = 0;
        this.fpsCounter.lastTs = nowMs;
      }

      const current = preview?.animated || preview?.solo || this.themeSpec;
      const mode = preview?.clientBase ? 0 : preview?.solo ? 8 : this.mode;
      const bands = preview?.roomBands;
      if (bands?.top && bands.bottom && logicalH >= bands.top + bands.bottom && !preview.before) {
        // Each RoomPerimeter host has its own local coordinates. Leave the video stage clear.
        gl.disable(gl.SCISSOR_TEST);
        gl.clearColor(0, 0, 0, 0);
        gl.clear(gl.COLOR_BUFFER_BIT);
        const previous = this.scene;
        this.scene = SCHEMA.enums.Scene.RoomPerimeter;
        try {
          this._drawScene(logicalW, bands.top, dpr, timeSec, current, mode, [0, fbW], fbH - Math.round(bands.top*dpr));
          this._drawScene(logicalW, bands.bottom, dpr, timeSec, current, mode, [0, fbW]);
        } finally {
          gl.disable(gl.SCISSOR_TEST);
          this.scene = previous;
        }
      } else if (preview?.before) {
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
    drawThumbnail(target, layer, mode = 8, sceneSpec = null) {
      const gl = this.gl;
      if (!gl || !this.coreProg || !this.quadLocs || !this.partLocs || gl.isContextLost()) return;
      const w = Math.min(target.width, gl.drawingBufferWidth);
      const h = Math.min(target.height, gl.drawingBufferHeight);
      if (!w || !h) return;
      const spec = sceneSpec || (layer ? { background: this.themeSpec.background, layers: [{ ...layer, visible: true }] } : null);
      this._drawScene(w, h, 1, 2, spec, mode, [0, w]);
      target.getContext('2d').drawImage(this.canvas, 0, gl.drawingBufferHeight - h, w, h,
        0, 0, target.width, target.height);
    }

    _drawScene(logicalW, logicalH, dpr, timeSec, spec, mode, clip = null, offsetY = 0) {
      const gl = this.gl;
      const fbW = Math.round(logicalW * dpr);
      const fbH = Math.round(logicalH * dpr);
      gl.viewport(0, offsetY, fbW, fbH);
      gl.disable(gl.DEPTH_TEST);
      gl.disable(gl.CULL_FACE);
      if (clip) {
        gl.enable(gl.SCISSOR_TEST);
        gl.scissor(clip[0], offsetY, clip[1], fbH);
      } else {
        gl.disable(gl.SCISSOR_TEST);
      }
      this.drawnParticlesThisFrame = 0;

      const tonePal = TONE_PALETTES[this.tone] || TONE_PALETTES.dark;
      const basePalette = resolvePalette(tonePal.surface, tonePal.accent);

      const activeMode = mode === 2 ? 1 : mode;
      if (activeMode === 0) {
        const rgb = hexToRgbNorm(tonePal.surface);
        gl.clearColor(rgb[0], rgb[1], rgb[2], 1);
        gl.clear(gl.COLOR_BUFFER_BIT);
      } else if (activeMode !== 8 || !spec) {
        this._drawCoreShaderMode(gl, activeMode, logicalW, logicalH, dpr, timeSec, basePalette);
      } else {
        // Mode 8 (Custom): solid background + compose up to 8 layers bottom-to-top
        const bgRgb = hexToRgbNorm(spec.background || tonePal.surface);
        gl.clearColor(bgRgb[0], bgRgb[1], bgRgb[2], 1.0);
        gl.clear(gl.COLOR_BUFFER_BIT);

        const layers = (spec.layers || []).slice(0, SCHEMA.limits.maxLayers);
        let remainingParticles = this.mobile
          ? (SCHEMA.limits.maxParticlesMobile)
          : (SCHEMA.limits.maxParticlesDesktop);

        for (let i = 0; i < layers.length; ++i) {
          const layer = layers[i];
          if (!layer || layer.visible === false) continue;

          if (layer.type === 'gradient') {
            this._drawQuadLayer(gl, 1, layer, logicalW, logicalH, dpr, timeSec);
          } else if (layer.type === 'image') {
            if (this.wallpaperTex) {
              this._drawQuadLayer(gl, 2, layer, logicalW, logicalH, dpr, timeSec);
            }
          } else if (layer.type === 'ribbon') {
            this._drawQuadLayer(gl, 3, layer, logicalW, logicalH, dpr, timeSec);
          } else if (layer.type === 'path') {
            this._drawQuadLayer(gl, 4, layer, logicalW, logicalH, dpr, timeSec);
          } else if (layer.type === 'particles') {
            const used = this._drawParticlesLayer(gl, layer, logicalW, logicalH, dpr, timeSec, remainingParticles);
            remainingParticles = Math.max(0, remainingParticles - used);
          } else if (coreTypeToMode[layer.type] !== undefined) {
            const subMode = coreTypeToMode[layer.type];
            const subPal = resolvePalette(spec.background || tonePal.surface, layer.colorStart || tonePal.accent);
            const subProf = this._getSceneProfile(this.scene, this.mobile);
            const subScale = clamp(layer.scale || 1.0, 0.1, 2.0);
            const reqCount = layer.count ?? SCHEMA.layerDefaults.count;
            const exactParticles = computeLayerParticleCount(subMode, this.scene, this.mobile, subProf, 1.0, subScale, reqCount, remainingParticles);

            // The desktop procedural pass has no per-layer origin. Only the
            // editing canvas shows the experimental translation handles.
            const dx = this.editingCanvas ? Math.round((layer.offsetX - .5) * fbW) : 0;
            const dy = this.editingCanvas ? Math.round((.5 - layer.offsetY) * fbH) : 0;
            if (dx || dy) gl.viewport(dx, dy, fbW, fbH);
            const drawn = this._drawCoreShaderMode(gl, subMode, logicalW, logicalH, dpr, timeSec * clamp(layer.speed,.05,5), subPal, {
              overlayBackground: true,
              reactStrength: layer.reaction === 'none' ? 0 : clamp(layer.strength,0,2),
              reach: this.trailReachScale * clamp(layer.radius / SCHEMA.layerDefaults.radius,.25,3),
              bgColor: subPal.surface, fxColor: subPal.accent,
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
            if (dx || dy) gl.viewport(0, offsetY, fbW, fbH);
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
    MODE_NAMES,
    resolvePalette,
    baseParticleBudgetForMode,
    computeLayerParticleCount,
    evaluateLayerAtTime,
    MotionTracker,
    buildCppMesh,
    WebGLThemeRenderer,
  });
});
