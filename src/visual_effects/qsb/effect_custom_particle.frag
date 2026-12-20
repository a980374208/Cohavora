#version 440
// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

layout(location = 0) in vec2 vCorner;
layout(location = 1) in float vSeed;
layout(location = 2) in float vAlpha;
layout(location = 3) in float vWake;
layout(location = 4) in float vGlow;

layout(std140, binding = 0) uniform Ubo {
    mat4 uClipCorr;
    vec4 uLocalSize;
    vec4 uOrigin;
    vec4 uViewport;
    vec4 uCornerClip;
    vec4 uTime;
    vec4 uParamsA;
    vec4 uParamsB;
    vec4 uReact;
    vec4 uBezier01;
    vec4 uBezier23;
    vec4 uColorStart;
    vec4 uColorEnd;
    vec4 uTrail[24];
};

layout(location = 0) out vec4 result;

float cornerCov(vec2 edge, float r) {
    if (r <= 0. || edge.x >= r || edge.y >= r) return 1.;
    return 1. - smoothstep(r - .5, r + .5, length(vec2(r) - edge));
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
        if (coverage <= 0.) discard;
    }
    float shape = uColorEnd.w;
    vec2 q = vCorner;
    float d = length(q);
    float glow = vGlow;
    vec3 baseCol = mix(uColorStart.rgb, uColorEnd.rgb, vSeed);
    vec3 glowCol = baseCol;
    float mask = 0.;
    if (shape < .5) {
        float halo = exp(-d * d * 4.2) * (.38 + .42 * glow) * (1. - smoothstep(.72, 1., d));
        float core = 1. - smoothstep(.08, .28, d);
        float pin = 1. - smoothstep(0., .12, d);
        mask = clamp(halo + core * .90 + pin * .85, 0., 1.);
        glowCol = mix(baseCol, vec3(1.), clamp(pin * .92 + core * .28 + vWake * .40, 0., 1.));
    } else if (shape < 1.5) {
        float halo = exp(-d * d * 4.5) * (.32 + .38 * glow) * (1. - smoothstep(.75, 1., d));
        float rays = max(0., 1. - min(abs(q.x), abs(q.y)) * 14.) * (1. - smoothstep(0., .96, d));
        float diag = max(0., 1. - min(abs(q.x + q.y), abs(q.x - q.y)) * 20.) * (1. - smoothstep(0., .52, d));
        float pin = 1. - smoothstep(0., .13, d);
        mask = clamp(halo + rays * .92 + diag * .45 + pin * .90, 0., 1.);
        glowCol = mix(baseCol, vec3(1.), clamp(pin * .95 + rays * .32 + vWake * .40, 0., 1.));
    } else if (shape < 2.5) {
        float a = (abs(q.x) + abs(q.y) > .001) ? atan(q.y, q.x) : 0.;
        float sector = abs(mod(abs(a) + .5235988, 1.0471976) - .5235988);
        float rd = d * cos(sector);
        float sd = d * sin(sector);
        float stem = (1. - smoothstep(.035, .075, sd)) * (1. - smoothstep(.76, .94, rd));
        float br1 = (1. - smoothstep(.028, .062, abs(rd - .44 - sd * .58))) * smoothstep(0., .03, sd) * (1. - smoothstep(.22, .34, sd));
        float br2 = (1. - smoothstep(.024, .055, abs(rd - .62 - sd * .58))) * smoothstep(0., .025, sd) * (1. - smoothstep(.12, .22, sd));
        float center = 1. - smoothstep(.08, .22, d);
        float frost = exp(-d * d * 6.) * (.30 + .25 * glow) * (1. - smoothstep(.72, 1., d));
        mask = clamp(stem * .95 + br1 * .80 + br2 * .65 + center * .75 + frost, 0., 1.);
        glowCol = mix(baseCol, vec3(1.), clamp(center * .65 + stem * .28 + vWake * .35, 0., 1.));
    } else {
        float tAlong = smoothstep(-1., .78, q.x);
        float tailFade = pow(max(tAlong, .0001), 1.75) * (1. - smoothstep(.78, .92, q.x));
        float tailCore = exp(-abs(q.y) * (8.5 + (1. - tAlong) * 10.));
        float tailAura = .36 * exp(-abs(q.y) * 3.6);
        float hd = length(vec2((q.x - .78) * 6.2, q.y * 1.15));
        float headCore = 1. - smoothstep(0., .30, hd);
        float headAura = exp(-hd * hd * 2.8) * (.55 + .35 * glow);
        mask = clamp((tailCore + tailAura) * tailFade * .88 + headCore + headAura * .72, 0., 1.);
        vec3 tailCol = mix(baseCol, vec3(1.), clamp(tAlong * .28 + glow * .15, 0., .6));
        glowCol = mix(tailCol, vec3(1.), clamp(headCore * .92 + headAura * .35 + vWake * .40, 0., 1.));
    }
    if (mask <= .002) discard;
    float outA = clamp(mask * vAlpha * uColorStart.a * (.78 + glow * .32), 0., 1.) * coverage;
    result = vec4(glowCol * outA, outA);
}
