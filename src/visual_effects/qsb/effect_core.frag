#version 440
// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

layout(location = 0) in vec4 coord;
layout(location = 1) in vec2 local;
layout(location = 2) in vec4 vPhase;
layout(location = 3) in vec4 vCursor;
layout(location = 4) in float vTint;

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

layout(binding = 1) uniform sampler2D uBgTex;

layout(location = 0) out vec4 result;

float cornerCov(vec2 edge, float r) {
    if (r <= 0. || edge.x >= r || edge.y >= r) return 1.;
    return 1. - smoothstep(r - .5, r + .5, length(vec2(r) - edge));
}

vec3 skyPartner(vec3 acc) {
    return clamp(vec3(acc.r * .58 + .16, min(1., acc.g * 1.12 + .26), min(1., acc.b * .86 + .26)), 0., 1.);
}

vec3 warmPartner(float dark) {
    return dark > .5 ? vec3(.98, .80, .56) : vec3(.84, .54, .26);
}

vec3 violetPartner(float dark) {
    return dark > .5 ? vec3(.68, .65, 1.) : vec3(.48, .41, .84);
}

float tideArcFs(float x, bool isShort) {
    if (isShort) {
        return .58 + .28 * (sin(6. * x) * vPhase.y + cos(6. * x) * vPhase.x);
    }
    return .76 - .54 * x + .128 * (sin(6.4 * x + .4) * vPhase.y + cos(6.4 * x + .4) * vPhase.x)
        + .026 * (sin(11. * x) * vPhase.w + cos(11. * x) * vPhase.z);
}

vec3 sparkGrad(vec3 col, float d) {
    if (d < .09) return mix(vec3(1.), col, d / .09);
    return col;
}

float sparkAlpha(float d) {
    if (d < .09) return 1.;
    if (d < .22) return mix(1., .533, (d - .09) / .13);
    if (d < .50) return mix(.533, .157, (d - .22) / .28);
    if (d < 1.) return mix(.157, 0., (d - .50) / .50);
    return 0.;
}

vec4 emitLayer(vec3 col, float alpha, float cov, float mode, float flareBoost) {
    float a = clamp(alpha, 0., 1.) * cov;
    if (mode < 2.5 && uStyle.w < .5) {
        return vec4(col, a);
    }
    vec3 extra = mix(col, vec3(1.), .68) * flareBoost * cov;
    return vec4(min(col * a + extra, vec3(1.)), a);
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
    vec2 p = coord.xy;
    float k = coord.z;
    float mode = uStyle.x;
    bool isDark = base.a > .5;
    bool isGreen = !isDark && accent.g > accent.b;
    vec3 skyCol = skyPartner(accent.rgb);
    vec3 nebB = isDark ? vec3(.424, .902, .976)
        : (isGreen ? vec3(.118, .749, .741) : vec3(.251, .741, .914));
    if (mode < .5) {
        result = vec4(base.rgb * coverage, coverage);
        return;
    }
    float fade = 1. - smoothstep(.63, 1., p.y);
    float mask = sizeInfo.w < .5 && sizeInfo.z < .5 ?
        smoothstep(.09, .32, length((p - vec2(.5, .52)) * vec2(1., .36))) :
        .22 + .78 * smoothstep(.29, .63, p.x) * (1. - smoothstep(.80, 1., p.x));
    if (sizeInfo.w > 2.5 && sizeInfo.w < 4.5) {
        float endX = sizeInfo.w < 3.5 ? .67 : .82;
        mask = (.12 + .88 * smoothstep(.18, .43, p.x)) * (1. - smoothstep(endX - .19, endX, p.x));
    }
    bool masthead = sizeInfo.w == 0. && sizeInfo.z > 0.;
    if (masthead) {
        mask = smoothstep(.38, .77, p.x);
        fade = 1. - smoothstep(.78, 1., p.y);
    }
    bool home = sizeInfo.w == 1.;
    bool fullWin = sizeInfo.w > 5.5 && sizeInfo.w < 6.5;
    bool sidebar = sizeInfo.w > 6.5 && sizeInfo.w < 7.5;
    bool perim = sizeInfo.w > 7.5;
    bool fullCanvas = home || fullWin || sidebar || perim;
    if (fullCanvas) {
        fade = 1.;
        mask = sidebar ? .76 : perim ? .96 : 1.;
    }
    float strength = mask * fade * accent.a;
    vec2 totalWh = (uOrigin.z > .5 && uOrigin.w > .5) ? uOrigin.zw : max(sizeInfo.xy, vec2(1.));
    if (k < .5) {
        bool overlayMode = (mode < 7.5 && uStyle.w > .5);
        bool customTint = overlayMode && uCustomGradA.a > .5;
        vec3 fxPremul = vec3(0.);
        float fxA = 0.;
        if (mode < 2.5) {
            float level = (isDark ? 1.18 : 1.) * strength;
            vec2 pOff = (vCursor.xy - .5) * vCursor.z * vec2(24., 20.) / totalWh;
            vec3 nA = customTint ? uCustomGradA.rgb : accent.rgb;
            vec3 nB = customTint ? uCustomGradB.rgb : nebB;
            vec3 bg = base.rgb;
            if (fullCanvas) {
                float g0 = max(0., 1. - length((p - (vec2(.07, .23) + pOff)) / vec2(.54, .56)));
                float g1 = max(0., 1. - length((p - (vec2(.94, .46) + pOff)) / vec2(.48, .53)));
                float g2 = max(0., 1. - length((p - vec2(.70, .07)) / vec2(.36, .40)));
                float g3 = max(0., 1. - length((p - vec2(.10, .82)) / vec2(.27, .36)));
                if (overlayMode) {
                    float a0 = clamp(.21 * g0 * level, 0., 1.);
                    float a1 = clamp(.22 * g1 * level, 0., 1.);
                    float a2 = clamp(.13 * g2 * level, 0., 1.);
                    float a3 = clamp(.10 * g3 * level, 0., 1.);
                    fxPremul += nA * a0 + nB * a1 + nA * a2 + nB * a3;
                    fxA = 1. - (1. - fxA) * (1. - a0) * (1. - a1) * (1. - a2) * (1. - a3);
                } else {
                    bg = mix(bg, accent.rgb, clamp(.21 * g0 * level, 0., 1.));
                    bg = mix(bg, nebB, clamp(.22 * g1 * level, 0., 1.));
                    bg = mix(bg, accent.rgb, clamp(.13 * g2 * level, 0., 1.));
                    bg = mix(bg, nebB, clamp(.10 * g3 * level, 0., 1.));
                }
            } else {
                float g0 = max(0., 1. - length((p - (vec2(.66, 0.) + pOff)) / vec2(.45, 1.05)));
                float g1 = max(0., 1. - length((p - (vec2(.89, .35) + pOff)) / vec2(.34, .70)));
                if (overlayMode) {
                    float a0 = clamp(.27 * g0 * level, 0., 1.);
                    float a1 = clamp(.14 * g1 * level, 0., 1.);
                    fxPremul += nB * a0 + nA * a1;
                    fxA = 1. - (1. - fxA) * (1. - a0) * (1. - a1);
                } else {
                    bg = mix(bg, nebB, clamp(.27 * g0 * level, 0., 1.));
                    bg = mix(bg, accent.rgb, clamp(.14 * g1 * level, 0., 1.));
                }
            }
            if (vCursor.z > .01) {
                vec2 cRad = max(vec2(165., 145.) / totalWh, vec2(.01));
                float cg = max(0., 1. - length((p - vCursor.xy) / cRad));
                float ac = clamp(.18 * cg * vCursor.z * level, 0., 1.);
                if (overlayMode) {
                    fxPremul += nB * ac;
                    fxA = 1. - (1. - fxA) * (1. - ac);
                } else {
                    bg = mix(bg, nebB, ac);
                }
            }
            if (overlayMode) {
                result = vec4(min(fxPremul, vec3(1.)) * coverage, clamp(fxA, 0., 1.) * coverage);
                return;
            }
            result = vec4(bg * coverage, coverage);
            return;
        }
        vec3 bg = base.rgb;
        float bgScale = accent.a * (.74 + .26 * base.a) * mask;
        vec3 vCol = violetPartner(base.a);
        vec3 wCol = warmPartner(base.a);
        if (mode < 3.5) {
            if (!overlayMode) {
                bg = isDark ? vec3(.0157, .0667, .1255)
                    : (isGreen ? vec3(.9294, .9765, .9569) : vec3(.9373, .9647, 1.));
            }
            bool isShort = sizeInfo.y < 130.;
            float mistStrength = accent.a * mask;
            for (int i = 0; i < 14; ++i) {
                float u = float(i) / 13.;
                float ay = tideArcFs(u, isShort);
                float d = length((p - vec2(u, ay)) / vec2(.23, .32));
                float fall = max(0., 1. - d);
                vec3 mc;
                if (customTint) {
                    mc = mix(uCustomGradA.rgb, uCustomGradB.rgb, u);
                } else if (isDark) {
                    mc = i < 6 ? vec3(.0706, .3255, .5333)
                        : (i < 10 ? vec3(.2588, .2510, .5098) : vec3(.0941, .4314, .5686));
                } else if (isGreen) {
                    mc = i < 6 ? vec3(.0314, .4980, .3961)
                        : (i < 10 ? vec3(.3059, .5020, .7843) : vec3(.1176, .7490, .7412));
                } else {
                    mc = i < 6 ? vec3(.0353, .4118, .8549)
                        : (i < 10 ? vec3(.4353, .4510, .9098) : vec3(.2510, .7412, .9137));
                }
                float ma = clamp((isDark ? .24 : .063) * fall * mistStrength, 0., 1.);
                if (overlayMode) {
                    if (isDark) {
                        fxPremul = min(fxPremul + mc * ma, vec3(1.));
                    } else {
                        fxPremul = mc * ma + fxPremul * (1. - ma);
                    }
                    fxA = 1. - (1. - fxA) * (1. - ma);
                } else if (isDark) {
                    bg = min(bg + mc * ma, vec3(1.));
                } else {
                    bg = mix(bg, mc, ma);
                }
            }
        } else if (mode < 4.5) {
            vec3 aCol = isDark ? vec3(.2000, .9608, .7804)
                : (isGreen ? vec3(0., .5765, .4588) : vec3(.0980, .4902, .8667));
            vec3 bCol = isDark ? vec3(.2196, .5490, 1.)
                : (isGreen ? vec3(.2627, .6706, .7294) : vec3(.5294, .4118, .8588));
            vec3 cCol = isDark ? vec3(.7843, .5412, 1.)
                : (isGreen ? vec3(.8549, .6000, .2078) : vec3(.9333, .5686, .3765));
            if (customTint) {
                aCol = uCustomGradA.rgb;
                cCol = uCustomGradB.rgb;
                bCol = mix(mix(aCol, cCol, .45), vec3(.22, .55, 1.), .35);
            }
            if (!overlayMode) {
                bg = isDark ? vec3(.0235, .0980, .2039)
                    : (isGreen ? vec3(.9294, .9765, .9373) : vec3(.9451, .9686, 1.));
            }
            float q = isDark ? 1. : .64;
            float aspect = max(totalWh.x / max(totalWh.y, 1.), .2);
            float f0 = max(0., 1. - length((p - vec2(.18, .33)) / vec2(.58, .58 * aspect)));
            float f1 = max(0., 1. - length((p - vec2(.84, .70)) / vec2(.54, .54 * aspect)));
            float mS = accent.a * mask;
            float f0A = clamp(f0 * .19 * q * mS, 0., 1.);
            float f1A = clamp(f1 * .16 * q * mS, 0., 1.);
            if (overlayMode) {
                fxPremul = bCol * f0A + fxPremul * (1. - f0A);
                fxA = 1. - (1. - fxA) * (1. - f0A);
                fxPremul = aCol * f1A + fxPremul * (1. - f1A);
                fxA = 1. - (1. - fxA) * (1. - f1A);
            } else {
                bg = mix(bg, bCol, f0A);
                bg = mix(bg, aCol, f1A);
            }
            float sp21 = vPhase.x, cp21 = vPhase.y, sp13 = vPhase.z, cp13 = vPhase.w;
            float s08 = sp21 * cp13 - cp21 * sp13;
            float c08 = cp21 * cp13 + sp21 * sp13;
            float s16 = 2. * s08 * c08;
            float c16 = c08 * c08 - s08 * s08;
            float s32 = 2. * s16 * c16;
            float c32 = c16 * c16 - s16 * s16;
            float s34 = sp21 * cp13 + cp21 * sp13;
            float c34 = cp21 * cp13 - sp21 * sp13;
            float s42 = 2. * sp21 * cp21;
            float c42 = cp21 * cp21 - sp21 * sp21;
            float s55 = s42 * cp13 + c42 * sp13;
            float c55 = c42 * cp13 - s42 * sp13;
            float dx = (vCursor.x - .5) * vCursor.z;
            float dy = (vCursor.y - .5) * vCursor.z;
            float u = p.x * (totalWh.x < totalWh.y ? .52 : 1.);
            float bottomFade = totalWh.x < totalWh.y ? (1. - smoothstep(.68, .92, p.y)) : 1.;
            float sin6 = sin(6. * u + dx) * cp21 + cos(6. * u + dx) * sp21;
            float sin16 = sin(16. * u) * c16 + cos(16. * u) * s16;
            float cos11 = cos(11. * u) * c34 - sin(11. * u) * s34;
            float rH = max((totalWh.x < totalWh.y ? .26 : .34) + .10 * cos11, .05);
            float s121 = sin(p.x * 121.) * c55 + cos(p.x * 121.) * s55;
            for (int j = 0; j < 2; ++j) {
                float fj = float(j);
                vec3 curCol = j == 0 ? aCol : cCol;
                float cos10 = cos(10. * u + fj) * cp13 - sin(10. * u + fj) * sp13;
                float vY = (totalWh.x < totalWh.y ? .40 : .46) + (totalWh.x < totalWh.y ? .11 : .18) * sin6 + .10 * cos10 + fj * (totalWh.x < totalWh.y ? .11 : .15) + .03 * sin16 + dy * .2;
                float hNorm = (p.y - (vY - rH)) / (rH * 1.28);
                if (hNorm > 0. && hNorm < 1.) {
                    vec3 gCol;
                    float gA;
                    if (hNorm < .61) {
                        float f = hNorm / .61;
                        gCol = mix(curCol, bCol, f);
                        gA = mix(0., .333, f);
                    } else if (hNorm < .94) {
                        float f = (hNorm - .61) / .33;
                        gCol = mix(bCol, curCol, f);
                        gA = mix(.333, 1., f);
                    } else {
                        gCol = curCol;
                        gA = max(0., 1. - (hNorm - .94) / .06);
                    }
                    float rayFreq = totalWh.x < totalWh.y ? 48. : 31.;
                    float sin31 = sin(p.x * rayFreq + fj) * c32 + cos(p.x * rayFreq + fj) * s32;
                    float nTex = .06 * (.5 + .5 * sin(p.x * 97.3 + fj * 2.1));
                    float stripe = q * (.26 + .18 * sin31 + .14 * s121 * s121 + nTex) * bottomFade;
                    float curA = clamp(gA * stripe * mS, 0., 1.);
                    if (overlayMode) {
                        if (isDark) {
                            fxPremul = min(fxPremul + gCol * curA, vec3(1.));
                        } else {
                            fxPremul = gCol * curA + fxPremul * (1. - curA);
                        }
                        fxA = 1. - (1. - fxA) * (1. - curA);
                    } else if (isDark) {
                        bg = min(bg + gCol * curA, vec3(1.));
                    } else {
                        bg = mix(bg, gCol, curA);
                    }
                }
            }
        } else if (mode < 5.5) {
            vec2 oc = sidebar ? vec2(.50, .48) : vec2(.55, .52);
            vec2 dp = p - oc;
            vec2 rot = vec2(dp.x * .946 + dp.y * .324, -dp.x * .324 + dp.y * .946);
            float d = length(rot * vec2(1., 2.1));
            float ring = .5 + .5 * cos(d * 26. - vPhase.z * 1.6);
            float fall = exp(-d * d * 2.0);
            float fog0 = max(0., 1. - length((p - vec2(.20, .30)) / vec2(.55, .55)));
            float fogA = clamp(fog0 * fog0 * .14 * bgScale, 0., 1.);
            float ringA = clamp(fall * (.16 + .12 * ring) * bgScale, 0., 1.);
            vec3 orbCol = customTint ? mix(uCustomGradA.rgb, uCustomGradB.rgb, .28)
                : mix(accent.rgb, wCol, .28);
            if (overlayMode) {
                fxPremul = vCol * fogA + fxPremul * (1. - fogA);
                fxA = 1. - (1. - fxA) * (1. - fogA);
                fxPremul = orbCol * ringA + fxPremul * (1. - ringA);
                fxA = 1. - (1. - fxA) * (1. - ringA);
            } else {
                bg = mix(bg, vCol, fogA);
                bg = mix(bg, orbCol, ringA);
            }
        } else if (mode < 6.5) {
            vec3 aCol = isDark ? vec3(1., .5804, .4863)
                : (isGreen ? vec3(.8510, .5059, .3529) : vec3(.9020, .4941, .4000));
            vec3 bCol = isDark ? vec3(.5961, .5059, 1.)
                : (isGreen ? vec3(.2039, .5961, .5412) : vec3(.4824, .4235, .8784));
            if (customTint) {
                aCol = uCustomGradA.rgb;
                bCol = uCustomGradB.rgb;
            }
            if (!overlayMode) {
                bg = isDark ? vec3(.1255, .0863, .2000)
                    : (isGreen ? vec3(.9333, .9765, .9608) : vec3(.9608, .9569, 1.));
            }
            float q = isDark ? 1. : .64;
            float aspect = max(totalWh.x / max(totalWh.y, 1.), .2);
            float f0 = max(0., 1. - length((p - vec2(.18, .33)) / vec2(.58, .58 * aspect)));
            float f1 = max(0., 1. - length((p - vec2(.84, .70)) / vec2(.54, .54 * aspect)));
            float mS = accent.a * mask;
            float f0A = clamp(f0 * .19 * q * mS, 0., 1.);
            float f1A = clamp(f1 * .16 * q * mS, 0., 1.);
            if (overlayMode) {
                fxPremul = bCol * f0A + fxPremul * (1. - f0A);
                fxA = 1. - (1. - fxA) * (1. - f0A);
                fxPremul = aCol * f1A + fxPremul * (1. - f1A);
                fxA = 1. - (1. - fxA) * (1. - f1A);
            } else {
                bg = mix(bg, bCol, f0A);
                bg = mix(bg, aCol, f1A);
            }
        } else if (mode < 7.5) {
            vec3 aCol = isDark ? vec3(.1569, .8235, .7412)
                : (isGreen ? vec3(.0471, .5412, .4510) : vec3(.0784, .4902, .5882));
            vec3 bCol = isDark ? vec3(.5176, .8039, .8510)
                : (isGreen ? vec3(.2980, .6471, .7216) : vec3(.3608, .5569, .7686));
            if (customTint) {
                aCol = uCustomGradA.rgb;
                bCol = uCustomGradB.rgb;
            }
            if (!overlayMode) {
                bg = isDark ? vec3(.0235, .1451, .1804)
                    : (isGreen ? vec3(.9176, .9647, .9490) : vec3(.9373, .9686, .9804));
            }
            float q = isDark ? 1. : .64;
            float aspect = max(totalWh.x / max(totalWh.y, 1.), .2);
            float f0 = max(0., 1. - length((p - vec2(.18, .33)) / vec2(.58, .58 * aspect)));
            float f1 = max(0., 1. - length((p - vec2(.84, .70)) / vec2(.54, .54 * aspect)));
            float mS = accent.a * mask;
            float f0A = clamp(f0 * .19 * q * mS, 0., 1.);
            float f1A = clamp(f1 * .16 * q * mS, 0., 1.);
            if (overlayMode) {
                fxPremul = bCol * f0A + fxPremul * (1. - f0A);
                fxA = 1. - (1. - fxA) * (1. - f0A);
                fxPremul = aCol * f1A + fxPremul * (1. - f1A);
                fxA = 1. - (1. - fxA) * (1. - f1A);
            } else {
                bg = mix(bg, bCol, f0A);
                bg = mix(bg, aCol, f1A);
            }
        } else {
            bg = uCustomBg.rgb;
            if (uCustomGradA.a > .001) {
                float ca = cos(uCustomGradB.w), sa = sin(uCustomGradB.w);
                float g = clamp(.5 + (p.x - .5) * ca + (p.y - .5) * sa, 0., 1.);
                vec3 gradCol = mix(uCustomGradA.rgb, uCustomGradB.rgb, g);
                bg = mix(bg, gradCol, uCustomGradA.a);
            }
            if (uStyle.w > .5) {
                float canvasAspect = max(uOrigin.z, 1.) / max(uOrigin.w, 1.);
                float texAspect = max(uCustomBg.w, .01);
                vec2 uv = p;
                if (canvasAspect > texAspect) {
                    float s = texAspect / canvasAspect;
                    uv.y = (p.y - .5) * s + .5;
                } else {
                    float s = canvasAspect / texAspect;
                    uv.x = (p.x - .5) * s + .5;
                }
                vec4 texel = texture(uBgTex, clamp(uv, 0., 1.));
                bg = mix(bg, texel.rgb, texel.a * uCustomFxColor.a);
            }
        }
        if (overlayMode) {
            result = vec4(min(fxPremul, vec3(1.)) * coverage, clamp(fxA, 0., 1.) * coverage);
            return;
        }
        result = vec4(bg * coverage, coverage);
        return;
    }
    vec3 color = mode > 7.5 ? uCustomFxColor.rgb : accent.rgb;
    vec3 vCol = violetPartner(base.a);
    vec3 wCol = warmPartner(base.a);
    float alpha = coord.w * (mode > 2.5 ? accent.a * mask : strength);
    float flareBoost = 0.;
    if (k < 1.5) {
        if (mode < 2.5) {
            float hw = vPhase.x;
            float pad = hw + .75;
            float distPx = abs(local.y) * pad;
            float lineCov = 1. - smoothstep(max(0., hw - .45), hw + .55, distPx);
            alpha *= (isDark ? 1.18 : 1.) * lineCov;
            if (vTint > .5) {
                if (p.x < .32) color = mix(accent.rgb, nebB, clamp(p.x / .32, 0., 1.));
                else if (p.x < .62) color = mix(nebB, accent.rgb, (p.x - .32) / .30);
                else color = mix(accent.rgb, nebB, clamp((p.x - .62) / .38, 0., 1.));
            } else {
                if (p.x < .28) { color = accent.rgb; alpha = 0.; }
                else if (p.x < .56) { color = nebB; alpha *= smoothstep(.28, .56, p.x); }
                else if (p.x < .80) { color = mix(nebB, accent.rgb, (p.x - .56) / .24); }
                else { color = accent.rgb; alpha *= 1. - smoothstep(.80, 1., p.x); }
            }
        } else if (mode < 3.5) {
            alpha = 0.;
        } else if (mode < 4.5) {
            alpha = 0.;
        } else if (mode < 5.5) {
            alpha *= pow(max(0., 1. - abs(local.y)), .72);
            color = vTint > .85 ? wCol : mix(accent.rgb, skyCol, .35);
        } else if (mode < 6.5) {
            alpha = 0.;
        } else if (mode < 7.5) {
            vec3 aCol = isDark ? vec3(.1569, .8235, .7412)
                : (isGreen ? vec3(.0471, .5412, .4510) : vec3(.0784, .4902, .5882));
            vec3 bCol = isDark ? vec3(.5176, .8039, .8510)
                : (isGreen ? vec3(.2980, .6471, .7216) : vec3(.3608, .5569, .7686));
            vec3 cCol = isDark ? vec3(.9686, .7922, .5176)
                : (isGreen ? vec3(.7882, .5490, .1804) : vec3(.7882, .5255, .1961));
            float q = isDark ? 1. : .64;
            float hw = vPhase.x;
            float pad = hw + .75;
            float distPx = abs(local.y) * pad;
            float lineCov = 1. - smoothstep(max(0., hw - .40), hw + .55, distPx);
            bool major = mod(floor(vTint + .5), 11.) < .5;
            color = major ? cCol : (vTint < 32.5 ? aCol : bCol);
            alpha *= q * lineCov;
        } else {
            alpha *= pow(max(0., 1. - abs(local.y)), .72);
        }
    } else if (k < 2.5) {
        float d = length(local);
        if (mode < 2.5) {
            float edge = clamp(vPhase.x, .15, .95);
            alpha *= (isDark ? 1.18 : 1.) * (1. - smoothstep(max(0., edge - .45), min(1., edge + .45), d));
            color = (isDark && vTint < .45) ? vec3(.878, .980, 1.)
                : (vTint < .5 ? accent.rgb : nebB);
        } else if (mode < 3.5) {
            vec3 c0 = isDark ? vec3(.5686, .8353, 1.)
                : (isGreen ? vec3(.0314, .4980, .3961) : vec3(.0353, .4118, .8549));
            vec3 c1 = isDark ? vec3(.6902, .5647, 1.)
                : (isGreen ? vec3(.2235, .5333, .7765) : vec3(.3647, .3882, .8627));
            vec3 c2 = isDark ? vec3(1., .8353, .6196)
                : (isGreen ? vec3(.5882, .6784, .7098) : vec3(.6235, .6000, .7686));
            vec3 c3 = isDark ? vec3(.8706, 1., 1.)
                : (isGreen ? vec3(.0980, .5137, .3804) : vec3(.0353, .5569, .7961));
            vec3 pCol = vTint < .078 ? c2 : (vTint < .28 ? c1 : (vTint < .76 ? c0 : c3));
            alpha *= (isDark ? .93 : .73);
            if (!isDark) {
                float trFade = smoothstep(.56, .62, p.x) * (1. - smoothstep(.32, .38, p.y));
                alpha *= mix(1., .78, trFade);
            }
            if (vPhase.x > .5) {
                color = sparkGrad(pCol, d);
                alpha *= sparkAlpha(d) * ((!isDark && vTint < .078) ? .62 : 1.);
            } else {
                float edge = clamp(vPhase.z, .15, .95);
                color = pCol;
                alpha *= 1. - smoothstep(max(0., edge - .45), min(1., edge + .45), d);
            }
        } else if (mode < 4.5) {
            vec3 aCol = isDark ? vec3(1.)
                : (isGreen ? vec3(0., .5765, .4588) : vec3(.0980, .4902, .8667));
            float box = max(abs(local.x), abs(local.y));
            alpha *= 1. - smoothstep(.55, 1., box);
            color = aCol;
        } else if (mode < 5.5) {
            alpha *= 1. - smoothstep(.16, 1., d);
            color = vTint < .33 ? wCol : mix(accent.rgb, skyCol, .5);
        } else if (mode < 6.5) {
            vec3 aCol = isDark ? vec3(1., .5804, .4863)
                : (isGreen ? vec3(.8510, .5059, .3529) : vec3(.9020, .4941, .4000));
            vec3 bCol = isDark ? vec3(.5961, .5059, 1.)
                : (isGreen ? vec3(.2039, .5961, .5412) : vec3(.4824, .4235, .8784));
            vec3 cCol = isDark ? vec3(.3373, .8314, .9608)
                : (isGreen ? vec3(.2667, .5647, .8471) : vec3(.2196, .5961, .9020));
            color = vTint < .5 ? aCol : (vTint < 1.5 ? bCol : cCol);
            float q = isDark ? 1. : .64;
            float dOut = d;
            float dOrb = dOut * 2.4;
            float fogA = max(0., 1. - dOut) * .26 * q * accent.a * mask;
            float orbA = 0.;
            if (dOrb < .85) orbA = mix(.133, .400, dOrb / .85);
            else if (dOrb < .96) orbA = mix(.400, .733, (dOrb - .85) / .11);
            else if (dOrb < 1.) orbA = mix(.733, 0., (dOrb - .96) / .04);
            orbA *= alpha * q;
            alpha = clamp(orbA + fogA * (1. - orbA), 0., 1.);
        } else if (mode < 7.5) {
            alpha = 0.;
        } else {
            alpha *= 1. - smoothstep(.16, 1., d);
            color = mix(uCustomFxColor.rgb, vec3(1.), uCustomFx.z * .25);
        }
    } else {
        float d = length(local);
        if (mode < 2.5) {
            vec2 q = local * 1.6;
            float dq = length(q);
            float outerG = clamp(max(0., 1. - dq / 1.6) * .34, 0., 1.);
            float innerG = clamp(max(0., 1. - dq / .56) * .61, 0., 1.);
            float eX = abs(q.x) / .80 + abs(q.y) / .068;
            float eY = abs(q.y) + abs(q.x) / (.80 * .068);
            float starMask = clamp(max(1. - smoothstep(.92, 1.06, eX),
                                       1. - smoothstep(.92, 1.06, eY)), 0., 1.);
            float pin = 1. - smoothstep(.07, .115, dq);
            vec3 pm = accent.rgb * outerG;
            float pa = outerG;
            pm = nebB * innerG + pm * (1. - innerG);
            pa = innerG + pa * (1. - innerG);
            float sa = starMask * .84;
            vec3 sCol = isDark ? vec3(.929, 1., 1.) : accent.rgb;
            pm = sCol * sa + pm * (1. - sa);
            pa = sa + pa * (1. - sa);
            pm = vec3(1.) * pin + pm * (1. - pin);
            pa = pin + pa * (1. - pin);
            color = pa > .0001 ? (pm / pa) : vec3(1.);
            alpha = clamp(pa * alpha * (isDark ? 1.18 : 1.), 0., 1.);
        } else if (mode < 3.5) {
            vec3 c0 = isDark ? vec3(.5686, .8353, 1.)
                : (isGreen ? vec3(.0314, .4980, .3961) : vec3(.0353, .4118, .8549));
            vec3 c1 = isDark ? vec3(.6902, .5647, 1.)
                : (isGreen ? vec3(.2235, .5333, .7765) : vec3(.3647, .3882, .8627));
            vec3 c2 = isDark ? vec3(1., .8353, .6196)
                : (isGreen ? vec3(.5882, .6784, .7098) : vec3(.6235, .6000, .7686));
            vec3 sCol = vTint < .5 ? c0 : (vTint < 1.5 ? c1 : c2);
            vec2 q = local * 1.8;
            float dq = length(q);
            float mistA = max(0., 1. - length(q / vec2(1.8, 1.25))) * (isDark ? .31 : .16);
            float spA = sparkAlpha(dq);
            vec3 spCol = sparkGrad(sCol, dq);
            float eH = abs(q.y) / .028 + abs(q.x) / .64;
            float eV = abs(q.x) / .028 + abs(q.y) / .96;
            float rayA = clamp(max(1. - smoothstep(.85, 1.05, eH),
                                   1. - smoothstep(.85, 1.05, eV)), 0., 1.) * .867;
            float sGain = isDark ? .98 : .84;
            float sa = clamp(spA * sGain, 0., 1.);
            float ra = clamp(rayA * sGain, 0., 1.);
            vec3 pm = sCol * mistA;
            float pa = mistA;
            pm = spCol * sa + pm * (1. - sa);
            pa = sa + pa * (1. - sa);
            pm = vec3(1.) * ra + pm * (1. - ra);
            pa = ra + pa * (1. - ra);
            color = pa > .0001 ? (pm / pa) : vec3(1.);
            float c2Fade = (!isDark && vTint >= 1.5) ? .62 : 1.;
            alpha = clamp(pa * accent.a * mask * c2Fade, 0., 1.);
        } else if (mode > 3.5 && mode < 4.5) {
            alpha = 0.;
        } else if (mode > 5.5 && mode < 7.5) {
            alpha = 0.;
        } else {
            float ray = max(0., 1. - min(abs(local.x), abs(local.y)) * 26.) * (1. - smoothstep(0., .55, d));
            float core = max(0., 1. - d);
            float halo = core * core * .58;
            float pin = 1. - smoothstep(.05, .14, d);
            vec3 starCol = mix(accent.rgb, skyCol, .5);
            alpha *= clamp(halo + ray * .95 + pin, 0., 1.);
            color = mix(starCol, vec3(1.), clamp(pin + ray * (.55 + .35 * base.a), 0., 1.));
        }
    }
    result = emitLayer(color, alpha, coverage, mode, flareBoost);
}
