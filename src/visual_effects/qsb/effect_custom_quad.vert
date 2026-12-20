#version 440
// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

layout(location = 0) in vec4 data;
layout(location = 1) in vec2 corner;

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

layout(location = 0) out vec2 vUv;

void main() {
    vec2 wh = max(uLocalSize.xy, vec2(1.));
    vec2 totalWh = (uOrigin.z > .5 && uOrigin.w > .5) ? uOrigin.zw : wh;
    vec2 posLocal = .5 + .5 * corner;
    vUv = (uOrigin.xy + posLocal * wh) / totalWh;
    gl_Position = uClipCorr * vec4(posLocal.x * 2. - 1., 1. - posLocal.y * 2., 0., 1.);
}
