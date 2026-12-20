#version 440
// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

layout(location = 0) in vec2 vUv;

layout(std140, binding = 0) uniform Ubo {
    mat4 uClipCorr;
    vec4 uLocalSize;
    vec4 uLayerKind;
    vec4 uOrigin;
    vec4 uViewport;
    vec4 uCornerClip;
    vec4 uTime;
    vec4 uColorStart;
    vec4 uColorEnd;
    vec4 uTransform;
    vec4 uLayerFx;
    vec4 uBezier01;
    vec4 uBezier23;
    vec4 uStops[6];
    vec4 uTrail[24];
};

layout(binding = 1) uniform sampler2D uBgTex;

layout(location = 0) out vec4 result;

float cornerCov(vec2 edge, float r) {
    if (r <= 0. || edge.x >= r || edge.y >= r) return 1.;
    return 1. - smoothstep(r - .5, r + .5, length(vec2(r) - edge));
}

vec2 evalBezier(float t) {
    float u = 1. - t;
    vec2 p0 = uBezier01.xy;
    vec2 p1 = uBezier01.zw;
    vec2 p2 = uBezier23.xy;
    vec2 p3 = uBezier23.zw;
    return u * u * u * p0 + 3. * u * u * t * p1 + 3. * u * t * t * p2 + t * t * t * p3;
}

void main() {
    float coverage = 1.;
    if (uCornerClip.x + uCornerClip.y + uCornerClip.z + uCornerClip.w > 0.) {
        vec2 fc = gl_FragCoord.xy;
        if (uViewport.z < .5) {
            fc.y = uViewport.y - fc.y;
        }
        coverage = min(
            min(cornerCov(vec2(fc.x, uViewport.y - fc.y), uCornerClip.x),
                cornerCov(vec2(uViewport.x - fc.x, uViewport.y - fc.y), uCornerClip.y)),
            min(cornerCov(vec2(uViewport.x - fc.x, fc.y), uCornerClip.z),
                cornerCov(vec2(fc.x, fc.y), uCornerClip.w)));
        if (coverage <= 0.) {
            result = vec4(0.);
            return;
        }
    }
    vec2 p = vUv;
    vec2 res = max(uOrigin.zw, vec2(1.));
    float kind = uLayerKind.x;
    if (kind < .5) {
        result = vec4(uColorStart.rgb * coverage, coverage);
        return;
    }
    if (kind < 1.5) {
        float ca = cos(uColorEnd.w);
        float sa = sin(uColorEnd.w);
        vec2 centered = (p - uTransform.yz) / max(uTransform.x, .05);
        float g = clamp(.5 + centered.x * ca + centered.y * sa, 0., 1.);
        vec3 col = uColorStart.rgb;
        float leftAt = 0.;
        float sc = uLayerKind.w;
        for (int i = 0; i < 6; ++i) {
            if (float(i) < sc - .5) {
                vec4 st = uStops[i];
                col = mix(col, st.rgb, clamp((g - leftAt) / max(st.a - leftAt, .001), 0., 1.));
                leftAt = st.a;
            }
        }
        col = mix(col, uColorEnd.rgb, clamp((g - leftAt) / max(1. - leftAt, .001), 0., 1.));
        float a = clamp(uColorStart.a, 0., 1.) * coverage;
        result = vec4(col * a, a);
        return;
    }
    if (kind < 2.5) {
        float canvasAspect = res.x / res.y;
        float texAspect = max(uLayerKind.z, .01);
        vec2 uv = (p - uTransform.yz) / max(uTransform.x, .05) + .5;
        if (canvasAspect > texAspect) {
            float s = texAspect / canvasAspect;
            uv.y = (uv.y - .5) * s + .5;
        } else {
            float s = canvasAspect / texAspect;
            uv.x = (uv.x - .5) * s + .5;
        }
        uv = clamp(uv, 0., 1.);
        float blurPx = uTransform.w;
        vec4 texCol = texture(uBgTex, uv);
        if (blurPx > .25) {
            vec2 stepUv = (blurPx * .45) / res;
            vec4 acc = texCol * .20;
            acc += texture(uBgTex, clamp(uv + vec2(stepUv.x, 0.), 0., 1.)) * .12;
            acc += texture(uBgTex, clamp(uv - vec2(stepUv.x, 0.), 0., 1.)) * .12;
            acc += texture(uBgTex, clamp(uv + vec2(0., stepUv.y), 0., 1.)) * .12;
            acc += texture(uBgTex, clamp(uv - vec2(0., stepUv.y), 0., 1.)) * .12;
            acc += texture(uBgTex, clamp(uv + stepUv, 0., 1.)) * .08;
            acc += texture(uBgTex, clamp(uv - stepUv, 0., 1.)) * .08;
            acc += texture(uBgTex, clamp(uv + vec2(stepUv.x, -stepUv.y), 0., 1.)) * .08;
            acc += texture(uBgTex, clamp(uv + vec2(-stepUv.x, stepUv.y), 0., 1.)) * .08;
            texCol = acc;
        }
        float a = clamp(texCol.a * uColorStart.a, 0., 1.) * coverage;
        result = vec4(texCol.rgb * a, a);
        return;
    }
    if (kind < 3.5) {
        float t = uTime.x * max(uTime.y, .05) * .7;
        float wake = 0.;
        float pushY = 0.;
        if (uLayerFx.z > .5) {
            float attract = (uLayerFx.z > 1.5 && uLayerFx.z < 2.5) ? -1. : 1.;
            float reach = max(uLayerFx.w, 24.);
            float wSumPush = 0.;
            float wSum = 0.;
            float maxW = 0.;
            for (int i = 0; i < 24; ++i) {
                vec4 tp = uTrail[i];
                if (tp.w > .002) {
                    vec2 d = (p - tp.xy) * res;
                    float dist = length(d);
                    if (dist < reach) {
                        float f = (1. - smoothstep(0., reach, dist)) * tp.w;
                        float dy = d.y / max(dist, 1.);
                        float wt = f * f + .0001;
                        wSumPush += dy * wt;
                        wSum += wt;
                        maxW = max(maxW, f);
                    }
                }
            }
            if (wSum > 0.) {
                wake = maxW;
                pushY = (wSumPush / wSum) * maxW * .065 * attract;
            }
        }
        float bands = 3. + clamp(uLayerFx.y, .25, 4.) * 2.;
        float alphaAcc = 0.;
        vec3 colAcc = vec3(0.);
        for (int b = 0; b < 5; ++b) {
            float fb = float(b);
            if (fb < bands) {
                float phase = fb * 1.15;
                float spread = max(uLayerFx.x, .05) * .24;
                float waveY = uTransform.z + (fb - 2.) * spread * .45
                    + .09 * sin(p.x * (4.2 + fb * .7) / max(uTransform.x, .2) + t + phase)
                    + .04 * cos(p.x * 8.1 - t * .7 + phase) + pushY;
                float distY = abs(p.y - waveY);
                float thickness = (.012 + .004 * uTime.z) * (1. + wake * .6);
                float bandAlpha = exp(-(distY * distY) / max(thickness * thickness, .00002));
                vec3 c = mix(uColorStart.rgb, uColorEnd.rgb, clamp(fb / max(bands - 1., 1.) * .7 + p.x * .3, 0., 1.));
                colAcc += c * bandAlpha;
                alphaAcc += bandAlpha * .45;
            }
        }
        float glow = 1. + uTime.w * .6 + wake * .7;
        vec3 finalCol = clamp(colAcc * glow / max(alphaAcc, .001), 0., 1.);
        float a = clamp(alphaAcc, 0., 1.) * clamp(uColorStart.a, 0., 1.) * coverage;
        result = vec4(finalCol * a, a);
        return;
    }
    float minDist = 9999.;
    float bestT = 0.;
    vec2 prevPt = evalBezier(0.);
    for (int i = 1; i <= 32; ++i) {
        float ft = float(i) / 32.;
        vec2 curPt = evalBezier(ft);
        vec2 pa = p - prevPt;
        vec2 ba = curPt - prevPt;
        float h = clamp(dot(pa, ba) / max(dot(ba, ba), .000001), 0., 1.);
        float d = length((pa - ba * h) * res);
        if (d < minDist) {
            minDist = d;
            bestT = mix(float(i - 1) / 32., ft, h);
        }
        prevPt = curPt;
    }
    float wakePath = 0.;
    if (uLayerFx.z > .5) {
        float reach = max(uLayerFx.w, 24.);
        for (int i = 0; i < 24; ++i) {
            vec4 tp = uTrail[i];
            if (tp.w > .002) {
                float dist = length((p - tp.xy) * res);
                if (dist < reach) {
                    wakePath = max(wakePath, (1. - smoothstep(0., reach, dist)) * tp.w);
                }
            }
        }
    }
    float widthPx = max(1.5, uTime.z * 1.8) * (1. + wakePath * .5);
    float core = 1. - smoothstep(widthPx * .4, widthPx * 1.6, minDist);
    float halo = exp(-minDist / max(widthPx * (1.8 + uTime.w * 2.4), 1.)) * (.45 + .35 * uTime.w);
    float pulsePos = fract(uTime.x * max(uTime.y, .05) * .25);
    float dp = min(abs(bestT - pulsePos), 1. - abs(bestT - pulsePos)) * 6.5;
    float pulse = exp(-dp * dp);
    vec3 pathCol = mix(uColorStart.rgb, uColorEnd.rgb, bestT);
    pathCol = mix(pathCol, vec3(1.), clamp(pulse * .65 + wakePath * .35, 0., 1.));
    float outA = clamp((core + halo * (.65 + pulse * .5)) * uColorStart.a, 0., 1.) * coverage;
    result = vec4(pathCol * outA, outA);
}
