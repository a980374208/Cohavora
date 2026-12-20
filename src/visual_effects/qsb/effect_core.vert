#version 440
// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

layout(location = 0) in vec4 data;
layout(location = 1) in vec2 corner;

layout(std140, binding = 0) uniform Ubo {
    mat4 uClipCorr;
    vec4 base;
    vec4 accent;
    vec4 lightColor;
    vec4 pointer;
    vec4 sizeInfo;
    vec4 action;
    vec4 uViewport;
    vec4 uCornerClip;
    vec4 uOrigin;
    vec4 uStyle;
    vec4 uCustomBg;
    vec4 uCustomGradA;
    vec4 uCustomGradB;
    vec4 uCustomFx;
    vec4 uCustomFxColor;
    vec4 uTrail[24];
};

layout(location = 0) out vec4 coord;
layout(location = 1) out vec2 local;
layout(location = 2) out vec4 vPhase;
layout(location = 3) out vec4 vCursor;
layout(location = 4) out float vTint;

float wave(float x, float n, float t) {
    if (sizeInfo.w == 0. && sizeInfo.z > 0.) {
        return .75 + .11 * cos(7.1 * x + t) + .09 * sin(10. * x + n + t * .6) + (n - .5) * .13;
    }
    if (sizeInfo.w == 2. && sizeInfo.z < .5) {
        return .34 + .14 * sin(6.5 * x + .9 * n + t) + .10 * cos(11. * x + n - t * .6) + (n - .5) * .22;
    }
    if (sizeInfo.w == 1. || sizeInfo.w > 5.5) {
        return .39 + .16 * sin(6.7 * x - 1.25 + t) + .071 * cos(11. * x + n * 2.2 + t * 1.35)
            + (n - .5) * (.14 + .12 * sin(12. * x + t));
    }
    return .37 + .12 * sin(9.3 * x + .83 * n + t) + .10 * cos(5. * x + 1.4 * n - t * .6) + (n - .5) * .29;
}

void applyTrailField(inout vec2 pos, vec2 totalWh, float k, float phaseSeed,
                     float reactionMode, float baseReach, float basePush,
                     out float wakeEnergy) {
    wakeEnergy = 0.;
    if (reactionMode < .5) return;
    vec2 wSumVec = vec2(0.);
    float wSum = 0.;
    float maxW = 0.;
    float reachScale = max(uStyle.z, .25);
    float attract = (reactionMode > 1.5 && reactionMode < 2.5) ? -1. : 1.;
    float follow = (reactionMode > 2.5) ? 1. : 0.;
    float reach = max(baseReach * reachScale, 1.);
    for (int i = 0; i < 24; ++i) {
        vec4 tp = uTrail[i];
        if (tp.w > .002) {
            vec2 deltaPx = (pos - tp.xy) * totalWh;
            float dist = length(deltaPx);
            if (dist < reach) {
                float q = dist / reach;
                float omq = 1. - q;
                float curve = omq * omq * (.98 + .65 * q);
                float e = tp.w * curve;
                vec2 dir = dist > .5 ? deltaPx / dist : vec2(cos(phaseSeed), sin(phaseSeed));
                vec2 tang = vec2(-dir.y, dir.x);
                float swirlSign = sin(phaseSeed + tp.z * 3.1);
                float swirlAmt = .18 * omq * swirlSign * (1. + follow * 1.5);
                vec2 dispI = (dir * attract + tang * swirlAmt) * basePush;
                float wt = e * e + .0001;
                wSumVec += dispI * wt;
                wSum += wt;
                maxW = max(maxW, e);
            }
        }
    }
    if (wSum > 0.) {
        vec2 totalDisp = (wSumVec / wSum) * maxW;
        pos += totalDisp / totalWh;
        wakeEnergy = maxW;
    }
}

void main() {
    float k = data.x;
    float tm = pointer.w;
    float t = tm * .58;
    vec2 wh = max(sizeInfo.xy, vec2(1.));
    vec2 totalWh = (uOrigin.z > .5 && uOrigin.w > .5) ? uOrigin.zw : wh;
    vec2 mouse = pointer.xy;
    vec2 offset = (mouse - .5) * vec2(24., 20.) * pointer.z * mix(1., .5, sizeInfo.z);
    vec2 pos = data.yz;
    float mode = uStyle.x;
    float tt = t * .35;
    vPhase = vec4(sin(t), cos(t), sin(tt * .42), cos(tt * .42));
    vCursor = vec4(mouse, pointer.z, action.x);
    vTint = data.w;
    local = corner;
    if (k < .5) {
        vec2 posLocal = .5 + .5 * corner;
        pos = (uOrigin.xy + posLocal * wh) / totalWh;
        if (mode > 2.5 && mode < 3.5) {
            if (wh.y < 130.) {
                vPhase = vec4(sin(tm * .13), cos(tm * .13), 0., 1.);
            } else {
                vPhase = vec4(sin(tm * .095), cos(tm * .095), sin(tm * .17), cos(tm * .17));
            }
        } else if (mode > 3.5 && mode < 4.5) {
            vPhase = vec4(sin(tm * .21), cos(tm * .21), sin(tm * .13), cos(tm * .13));
        }
        coord = vec4(pos, k, 1.);
        gl_Position = uClipCorr * vec4(posLocal.x * 2. - 1., 1. - posLocal.y * 2., 0., 1.);
        return;
    }
    bool home = sizeInfo.w == 1.;
    bool fullWin = sizeInfo.w > 5.5 && sizeInfo.w < 6.5;
    bool sidebar = sizeInfo.w > 6.5 && sizeInfo.w < 7.5;
    bool perim = sizeInfo.w > 7.5;
    bool fullCanvas = home || fullWin || sidebar || perim;
    float a = 1.;
    if (mode < 2.5) {
        float baseY = sizeInfo.z > .5 ? .31 : .39;
        if (k < 1.5) {
            float idx = floor(data.w + .5);
            float band = floor(idx / 32. + .0001);
            float j = idx - band * 32.;
            float s = j / 31. - .5;
            float v = s + .5;
            float xN = pos.x * 1.08 - .04;
            float u = xN - offset.x * .5 / totalWh.x;
            float yN = 0.;
            if (fullCanvas) {
                if (band < 1.5) {
                    yN = baseY + .16 * sin(6.7 * u - 1.25 + tm * .22 + band * .87)
                        + .071 * cos(11. * u + v * 2.2 + tm * .31)
                        + s * (.13 + .12 * sin(12. * u + tm * .28 + band)) + band * .092;
                } else {
                    yN = .045 + .045 * sin(7. * u + tm * .3) + v * .038;
                }
            } else {
                float cBase = (sizeInfo.w == 2. && sizeInfo.z < .5) ? .24 : .42;
                yN = cBase + .16 * sin(7.4 * u + v * 1.65 + tm * .25) + .09 * cos(u * 13. + tm * .22) + s * .31;
            }
            yN += offset.y * .54 / totalWh.y;
            vec2 dp = (vec2(xN, yN) - mouse) * totalWh;
            vec2 dpS = dp / 81.8535;
            float rip = pointer.z * exp(-dot(dpS, dpS)) * .37;
            yN += dp.y * rip / totalWh.y;
            float halfW = mod(j, 9.) < .5 ? .85 : .52;
            float pad = halfW + .75;
            pos = vec2(xN, yN + corner.y * pad / totalWh.y);
            a = (band < .5 ? .21 : .092) * (.52 + .48 * sin(v * 3.1415926));
            vPhase.x = halfW;
            vTint = fullCanvas ? 1. : 0.;
        } else if (k < 2.5) {
            float s = data.w;
            float r = fract(s * 19.37 + data.y * 7.13);
            float kBand = mod(floor(r * 100.), 2.);
            float x = data.y + (offset.x * (.5 + r) + 4. * cos(tm * .45 + s * 21.)) / totalWh.x;
            float yWave = fullCanvas
                ? (baseY + .16 * sin(6.7 * data.y - 1.25 + tm * .22 + kBand * .87)
                    + .071 * cos(11. * data.y + data.z * 2.2 + tm * .31)
                    + (data.z - .5) * (.13 + .12 * sin(12. * data.y + tm * .28 + kBand)) + kBand * .092)
                : (((sizeInfo.w == 2. && sizeInfo.z < .5) ? .24 : .42)
                    + .16 * sin(7.4 * data.y + data.z * 1.65 + tm * .25)
                    + .09 * cos(data.y * 13. + tm * .22) + (data.z - .5) * .31);
            float y = (s < .27 ? data.z : (yWave + (s - .6) * (fullCanvas ? .36 : .56)))
                + (offset.y * (.5 + r) + 3. * sin(tm * .65 + data.y * 16.)) / totalWh.y;
            float fade = fullCanvas
                ? (sizeInfo.z > .5 ? 1. : min(1., .07 + max(0., abs(data.y - .5) - .26) * 10. + y * .05))
                : clamp(min((data.y - .3) * 5., (.99 - data.y) * 8.), 0., 1.);
            if (pointer.z > .01) {
                vec2 d = (vec2(x, y) - mouse) * totalWh;
                float dist = length(d);
                float reach = 80. * max(uStyle.z, .25);
                float shift = max(0., 1. - dist / reach) * pointer.z * .44;
                x += d.x * shift / totalWh.x;
                y += d.y * shift / totalWh.y;
            }
            float rad = .35 + .97 * r * r * r;
            float qRad = max(rad, .55) + .45;
            pos = vec2(x, y) + corner * qRad / totalWh;
            a = fade * (.26 + .52 * r) * (.74 + .26 * sin(tm * .9 + r * 36.));
            vTint = s;
            vPhase.x = rad / qRad;
        } else {
            if (fullCanvas && sizeInfo.z > .5) {
                if (data.y < .062) pos = vec2(.055, .280);
                else if (data.y < .093) pos = vec2(.637, .115);
                else if (data.y < .500) pos = vec2(.904, .338);
                else if (data.y < .936) pos = vec2(.900, .790);
                else pos = vec2(.132, .870);
            } else if (!fullCanvas) {
                if (data.y < .062) pos = vec2(.47, .32);
                else if (data.y < .093) pos = vec2(.84, .36);
                else if (data.y < .500) pos = vec2(.72, .16);
            }
            float uS = pos.x;
            pos += offset * .84 / totalWh + vec2(3. * cos(tm * .26 + uS * 29.), 2. * sin(tm * .35 + uS * 31.)) / totalWh;
            float nearMouse = max(0., 1. - length((pos - mouse) * totalWh) / 120.) * pointer.z;
            float r = (fullCanvas ? 14. : 10.) * (.84 + .19 * sin(tm * 1.3 + uS * 23.) + .63 * nearMouse);
            pos += corner * (r * 1.6) / totalWh;
            a = 1.;
            vTint = uS;
        }
    } else if (mode < 3.5) {
        float wake = 0.;
        bool isShort = sizeInfo.y < 130.;
        bool isThin = sizeInfo.x < 410.;
        float baseReach = isShort ? 52. : (isThin ? 93. : 158.);
        if (k < 1.5) {
            pos = vec2(-2., -2.);
            a = 0.;
        } else if (k < 2.5) {
            float aSeed = data.y;
            float s = data.w;
            float r1 = data.z;
            float r2 = fract(s * 7.31 + aSeed * 3.17);
            float r3 = fract(aSeed * 13.73 + r1 * 5.29);
            float b = r1 + r2 + r3 - 1.5;
            float c = fract(r1 * 17.13 + s * 11.41);
            float e = fract(s * 29.71 + aSeed * 23.13);
            float z = fract(aSeed * 31.37 + r1 * 19.79 + s * 7.11);
            float kArc = fract(s * 97.3) < .25 ? 1. : 0.;
            bool isField = fract(aSeed * 101.7 + r1 * 53.3) < .166667;
            float u = fract(aSeed + tm * (kArc > .5 ? -.004 : .005) * (.4 + s) + 1.);
            float arcY = isShort
                ? (.58 + .28 * sin(u * 6. + tm * .13 + kArc * 1.3))
                : (.76 - .54 * u + .128 * sin(6.4 * u + .4 + tm * .095) + kArc * (.23 - .40 * u) + .026 * sin(11. * u + tm * .17));
            float y = isField ? e : (arcY + b * (isShort ? .32 : (.025 + .26 * c * c)) + .009 * sin(tm * .5 + z * 60.));
            pos = vec2(u, y);
            float pReach = baseReach * (.85 + .29 * z);
            float pPush = pReach * (.44 + .17 * z);
            applyTrailField(pos, totalWh, k, z * 9. + tm * .8, (uStyle.w > .5 ? uCustomFx.w : 1.), pReach, pPush, wake);
            bool bright = e > .978;
            float r = bright ? ((3. + 7. * z) * (isShort ? .65 : 1.) * (1. + .2 * wake)) : (.46 + 1.27 * z * z * z);
            float qRad = bright ? r : (max(r, .65) + .4);
            pos += corner * qRad / totalWh;
            a = (.39 + .61 * z) * (.78 + .22 * sin(tm * (1. + c) + s * 150.)) * (kArc > .5 ? .74 : 1.) * (isShort ? .72 : 1.) * (1. + .6 * wake);
            vTint = s;
            vPhase = vec4(bright ? 1. : 0., wake, r / qRad, 0.);
        } else {
            float uS = .084;
            float colId = 0.;
            float nMul = 1.;
            if (data.y < .062) { uS = .084; colId = 0.; nMul = 1.; }
            else if (data.y < .093) { uS = .788; colId = 2.; nMul = .57; }
            else if (data.y < .500) { uS = .903; colId = 0.; nMul = 1.35; }
            else if (data.y < .936) { uS = .145; colId = 2.; nMul = .48; }
            else { uS = .563; colId = 1.; nMul = .70; }
            float arcY = isShort
                ? (.58 + .28 * sin(uS * 6. + tm * .13))
                : (.76 - .54 * uS + .128 * sin(6.4 * uS + .4 + tm * .095) + .026 * sin(11. * uS + tm * .17));
            pos = vec2(uS, arcY);
            float sReach = baseReach * (.85 + .29 * .7);
            float sPush = sReach * (.44 + .17 * .7);
            applyTrailField(pos, totalWh, k, 6.3 + tm * .8, (uStyle.w > .5 ? uCustomFx.w : 1.), sReach, sPush, wake);
            float r = (isShort ? 13. : (isThin ? 22. : 38.)) * nMul * (.94 + .06 * sin(tm * 1.4 + uS * 33.)) * (1. + .2 * wake);
            pos += corner * (r * 1.8) / totalWh;
            a = 1. + .3 * wake;
            vTint = colId;
            vPhase.y = wake;
        }
    } else if (mode < 4.5) {
        if (k < 1.5 || k > 2.5) {
            pos = vec2(-2., -2.);
            a = 0.;
        } else {
            float qRad = .9;
            pos = data.yz + corner * qRad / totalWh;
            a = .5 * data.w;
            vTint = data.w;
        }
    } else if (mode < 5.5) {
        float wake = 0.;
        vec2 oc = sidebar ? vec2(.50, .48) : vec2(.55, .52);
        float cR = .946, sR = -.324;
        if (k < 1.5) {
            float orbitIdx = floor(data.w + .5);
            float orbitZ = mod(orbitIdx * 13., 32.) / 31.;
            float ring = floor(orbitZ * 31. + .5) / 31.;
            float ang = data.y * 6.28318;
            float rx = .14 + ring * .48;
            float ry = rx * .46;
            vec2 ep = vec2(cos(ang) * rx, sin(ang) * ry);
            vec2 rot = vec2(ep.x * cR - ep.y * sR, ep.x * sR + ep.y * cR);
            pos = oc + rot + offset * .22 / totalWh;
            applyTrailField(pos, totalWh, k, orbitZ * 6.283, (uStyle.w > .5 ? uCustomFx.w : 1.), 90., 16., wake);
            bool major = mod(floor(orbitZ * 31. + .5), 4.) < .5;
            pos += vec2(0., corner.y * (major ? 1.7 : 1.0)) / totalWh;
            a = (major ? .28 : .13) * (1. + .5 * wake);
            vTint = major ? .92 : ring;
        } else if (k < 2.5) {
            float s = data.w;
            vTint = s;
            float ring = .14 + .48 * data.z;
            float ang = data.y * 6.28318 + t * (.18 / (.22 + ring));
            vec2 ep = vec2(cos(ang) * ring, sin(ang) * ring * .46);
            vec2 rot = vec2(ep.x * cR - ep.y * sR, ep.x * sR + ep.y * cR);
            pos = oc + rot + offset * .3 / totalWh;
            applyTrailField(pos, totalWh, k, s * 6.283, (uStyle.w > .5 ? uCustomFx.w : 1.), 90., 32., wake);
            float r = .55 + 1.85 * s * s * s;
            pos += corner * r / totalWh;
            a = (.34 + .62 * s) * (1. + .7 * wake);
        } else {
            float ring = .18 + .36 * data.y;
            float ang = data.z * 6.28318 + t * (.12 + .06 * data.w);
            vec2 ep = vec2(cos(ang) * ring, sin(ang) * ring * .46);
            vec2 rot = vec2(ep.x * cR - ep.y * sR, ep.x * sR + ep.y * cR);
            pos = oc + rot + offset * .35 / totalWh;
            float r = 20. * data.w * (1. + .12 * sin(1.8 * t + data.y * 17.));
            pos += corner * r / totalWh;
            a = 1.05;
            vTint = data.y;
        }
    } else if (mode < 6.5) {
        if (k < 1.5 || k > 2.5) {
            pos = vec2(-2., -2.);
            a = 0.;
        } else {
            float r = data.w;
            float z = fract(data.y * 19.3 + data.z * 7.7);
            float colSel = mod(floor(data.z * 113. + data.y * 59.), 3.);
            float dx = (mouse.x - .5) * pointer.z;
            float dy = (mouse.y - .5) * pointer.z;
            float phase = data.y * 47. + data.z * 23.;
            pos = vec2(data.y + .06 * cos(tm * .18 + phase) + dx * .1,
                       data.z + .07 * sin(tm * .15 + phase) + dy * .1);
            float m = min(totalWh.x, totalWh.y);
            float rad = m * (.018 + .147 * r * r);
            pos += corner * (rad * 2.4) / totalWh;
            a = .2 + .45 * z;
            vTint = colSel;
        }
    } else if (mode < 7.5) {
        if (k < 1.5) {
            float idx = floor(data.w + .5);
            float v = idx / 64.;
            bool major = mod(idx, 11.) < .5;
            float dx = (mouse.x - .5) * pointer.z;
            float dy = (mouse.y - .5) * pointer.z;
            float xN = pos.x * 1.08 - .04;
            float u = xN + dx * .06;
            float yN = 1.36 * v - .15 + .15 * sin(u * 6. + v * 5. + tm * .12)
                + .074 * sin(13. * u - 4. * v + tm * .16) + .04 * sin(18. * u + 8. * v) + dy * .08;
            float halfW = major ? .80 : .425;
            float pad = halfW + .75;
            pos = vec2(xN, yN + corner.y * pad / totalWh.y);
            a = major ? .83 : .36;
            vPhase.x = halfW;
            vTint = idx;
        } else {
            pos = vec2(-2., -2.);
            a = 0.;
        }
    } else {
        float spd = max(uCustomFx.x, .05);
        float sz = max(uCustomFx.y, .25);
        float react = uCustomFx.w;
        float ct = t * spd;
        float wake = 0.;
        if (k < 1.5) {
            pos.x = pos.x * 1.06 - .03;
            pos.y = wave(pos.x, data.z, ct * .23);
            pos += offset * .3 / totalWh;
            applyTrailField(pos, totalWh, k, data.z * 6.283, react, 105., 20., wake);
            pos += vec2(0., corner.y * 1.35) / totalWh;
            a = (.09 + .14 * sin(data.z * 3.14159)) * (1. + .55 * wake);
            vTint = data.z;
        } else if (k < 2.5) {
            float s = data.w;
            vTint = s;
            pos = vec2(fract(data.y + ct * (.005 + .012 * s)),
                       fract(data.z + .02 * sin(ct * .6 + s * 19.)));
            pos += offset * (.3 + .4 * s) / totalWh;
            applyTrailField(pos, totalWh, k, s * 6.283, react, 110., 42., wake);
            float r = (.48 + 1.65 * s * s * s) * sz;
            pos += corner * r / totalWh;
            a = (.30 + .62 * s) * (.85 + .15 * sin(ct + s * 21.)) * (1. + .75 * wake);
        } else {
            pos += offset * .5 / totalWh;
            applyTrailField(pos, totalWh, k, data.y * 6.283, react, 115., 18., wake);
            float r = 22. * data.w * sz * (1. + .10 * sin(2. * ct + data.y * 19.));
            pos += corner * r / totalWh;
            a = .95 + wake * .6;
            vTint = data.y;
        }
    }
    vec2 posLocal = (pos * totalWh - uOrigin.xy) / wh;
    coord = vec4(pos, k, a);
    gl_Position = uClipCorr * vec4(posLocal.x * 2. - 1., 1. - posLocal.y * 2., 0., 1.);
}
