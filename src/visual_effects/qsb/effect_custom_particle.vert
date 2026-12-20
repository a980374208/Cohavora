#version 440
// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

layout(location = 0) in vec4 data;
layout(location = 1) in vec2 corner;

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

layout(location = 0) out vec2 vCorner;
layout(location = 1) out float vSeed;
layout(location = 2) out float vAlpha;
layout(location = 3) out float vWake;
layout(location = 4) out float vGlow;

vec2 evalBezier(float t) {
    float u = 1. - t;
    vec2 p0 = uBezier01.xy;
    vec2 p1 = uBezier01.zw;
    vec2 p2 = uBezier23.xy;
    vec2 p3 = uBezier23.zw;
    return u * u * u * p0 + 3. * u * u * t * p1 + 3. * u * t * t * p2 + t * t * t * p3;
}

vec2 evalBezierTangent(float t) {
    float u = 1. - t;
    vec2 p0 = uBezier01.xy;
    vec2 p1 = uBezier01.zw;
    vec2 p2 = uBezier23.xy;
    vec2 p3 = uBezier23.zw;
    vec2 d = 3. * u * u * (p1 - p0) + 6. * u * t * (p2 - p1) + 3. * t * t * (p3 - p2);
    float l = length(d);
    return l > .00001 ? d / l : vec2(1., 0.);
}

void main() {
    vec2 wh = max(uLocalSize.xy, vec2(1.));
    vec2 totalWh = (uOrigin.z > .5 && uOrigin.w > .5) ? uOrigin.zw : wh;
    float s = data.w;
    float s1 = fract(s * 7.31 + data.y * 3.17);
    float spd = max(uTime.y, .02);
    float t = uTime.x * spd;
    float glow = uTime.w;
    float spread = max(uParamsA.x, .02);
    float density = uParamsA.y;
    float sc = max(uParamsA.z, .05);
    float reachScale = max(uParamsA.w, .25);
    vec2 center = uParamsB.xy;
    float motion = uParamsB.z;
    float shape = uParamsB.w;
    vec2 pos = data.yz;
    vec2 velPx = vec2(.55 * totalWh.x, 1.40 * totalWh.y);
    float heading = 0.;
    float alpha = .35 + .65 * s;
    if (motion < .5) {
        pos = vec2(
            fract(data.y + .018 * t * (.3 + s) + .02 * sin(t * .7 + s * 19.)),
            fract(data.z + .024 * cos(t * .55 + data.y * 13.) - .008 * t * (.4 + s)));
        pos = center + (pos - .5) * sc;
        alpha *= .8 + .2 * sin(t * 1.4 + s * 25.);
    } else if (motion < 1.5) {
        float effW = min(totalWh.x, totalWh.y * 2.4);
        float xSpan = .55 * effW / max(totalWh.x, 1.);
        bool narrowBand = totalWh.y < 140.;
        float pRate = .28 * (.45 + .55 * s1);
        float v = fract(data.z + t * pRate);
        float x = fract(data.y - v * xSpan + 100.);
        float y = narrowBand ? (v * 1.16 - .08) : (v * 1.4 - .2);
        pos = center + (vec2(x, y) - .5) * sc;
        velPx = vec2(-.55 * effW, 1.40 * totalWh.y);
        alpha *= (.45 + .55 * s) * smoothstep(0., .06, v) * (1. - smoothstep(.90, 1., v));
        if (narrowBand) alpha = min(1., alpha * 1.45);
    } else if (motion < 2.5) {
        float fall = fract(data.z + t * (.045 + .065 * s));
        float sway = sin(t * (1.2 + s) + data.y * 17.) * (.018 + .025 * spread);
        pos = vec2(fract(data.y + sway), fall);
        pos = center + (pos - .5) * sc;
        heading = t * (.35 + .45 * s) + s * 6.28318;
    } else if (motion < 3.5) {
        float arm = floor(fract(s * 11.3) * 3.);
        float rad = (.04 + .44 * pow(max(data.z, .0001), .75)) * (.65 + spread * .8) * sc;
        float spin = t * (.28 / (.18 + rad));
        float ang = arm * 2.094395 + rad * (4.2 + density) + (data.y - .5) * (.45 + spread) - spin;
        pos = center + vec2(cos(ang) * rad, sin(ang) * rad * .64);
        velPx = vec2(sin(ang), -cos(ang) * .64) * totalWh;
        heading = ang + 1.570796;
    } else {
        float bt = fract(data.y + t * (.06 + .12 * s));
        vec2 pt = evalBezier(bt);
        vec2 tang = evalBezierTangent(bt);
        vec2 norm = vec2(-tang.y, tang.x);
        float jitter = (data.z - .5) * spread * .28 * (.4 + .6 * sin(t + s * 15.));
        pos = pt + norm * jitter;
        velPx = tang * totalWh;
        heading = atan(tang.y, tang.x);
    }
    float wake = 0.;
    float reaction = uReact.x;
    if (reaction > .5) {
        float str = max(uReact.z, 0.);
        float reach = max(uReact.y * reachScale, 12.);
        vec2 wSumDisp = vec2(0.);
        float wSum = 0.;
        float maxW = 0.;
        vec2 latestPt = vec2(.5);
        float latestAge = 9999.;
        float latestW = 0.;
        for (int i = 0; i < 24; ++i) {
            vec4 tp = uTrail[i];
            if (tp.w > .002) {
                if (tp.z < latestAge) {
                    latestAge = tp.z;
                    latestPt = tp.xy;
                    latestW = tp.w;
                }
                vec2 deltaPx = (pos - tp.xy) * totalWh;
                float dist = length(deltaPx);
                if (dist < reach) {
                    float q = dist / reach;
                    float omq = 1. - q;
                    float e = tp.w * omq;
                    vec2 dir = dist > .5 ? deltaPx / dist : vec2(cos(s * 6.28318), sin(s * 6.28318));
                    vec2 dispI = vec2(0.);
                    if (reaction < 1.5) {
                        dispI = dir * (reach * .56 * str * omq);
                    } else if (reaction < 2.5) {
                        dispI = -deltaPx * (min(1.45 * str, 1.35) * omq);
                    } else {
                        dispI = -deltaPx * (min(str, 1.) * omq);
                    }
                    float wt = e * e + .0001;
                    wSumDisp += dispI * wt;
                    wSum += wt;
                    maxW = max(maxW, e);
                }
            }
        }
        vec2 disp = vec2(0.);
        if (wSum > 0.) {
            disp = (wSumDisp / wSum) * maxW;
            wake = maxW;
        }
        if (reaction > 2.5 && latestW > .002) {
            disp += (latestPt - .5) * totalWh * (str * (.32 + s1 * .48) * latestW);
            wake = max(wake, latestW * .5);
        }
        pos += disp / totalWh;
    }
    float baseRadius = max(uTime.z, .5) * (.45 + 1.15 * s * s);
    if (shape > 2.5) {
        float vLen = length(velPx);
        vec2 dir = vLen > .0001 ? velPx / vLen : vec2(-.365, .931);
        vec2 perp = vec2(-dir.y, dir.x);
        bool narrowBand = totalWh.y < 140.;
        float halfLen = narrowBand ? clamp(baseRadius * (6.5 + 5.5 * s1), 16., totalWh.y * .45) : baseRadius * (7. + 6. * s1);
        float halfW = narrowBand ? max(2.4, baseRadius * 1.8) : max(2.2, baseRadius * 1.65);
        vec2 pxOff = dir * (corner.x * halfLen) + perp * (corner.y * halfW);
        pos += pxOff / totalWh;
    } else {
        float r = baseRadius;
        if (shape < .5) {
            r = baseRadius * (1.8 + glow * 1.4);
        } else if (shape < 1.5) {
            r = baseRadius * (2.2 + glow * 1.5);
        } else {
            r = baseRadius * 1.55;
        }
        r *= (1. + .28 * wake);
        vec2 scCorner = corner * r;
        if (shape > 1.5) {
            float cH = cos(heading), sH = sin(heading);
            scCorner = vec2(scCorner.x * cH - scCorner.y * sH, scCorner.x * sH + scCorner.y * cH);
        }
        pos += scCorner / totalWh;
    }
    vec2 posLocal = (pos * totalWh - uOrigin.xy) / wh;
    vCorner = corner;
    vSeed = s;
    vAlpha = alpha * (1. + .75 * wake);
    vWake = wake;
    vGlow = glow;
    gl_Position = uClipCorr * vec4(posLocal.x * 2. - 1., 1. - posLocal.y * 2., 0., 1.);
}
