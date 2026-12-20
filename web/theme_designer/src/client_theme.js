// Offline client snapshot. Refresh with scripts/sync_shaders.py.
(function (root, data) {
  if (typeof module === 'object' && module.exports) module.exports = data;
  else root.CohavoraClientTheme = data;
})(globalThis, {
  "colors": {
    "light": {
      "Window": "#f5f7fa",
      "Surface": "#ffffff",
      "SurfaceAlt": "#f0f2f5",
      "Hover": "#e8edf4",
      "Pressed": "#dce3ed",
      "Text": "#1f2329",
      "TextSecondary": "#4e5969",
      "TextMuted": "#667080",
      "Border": "#dfe3e8",
      "Accent": "#0969da",
      "AccentHover": "#0759b8",
      "AccentPressed": "#064b9d",
      "AccentSoft": "#eaf3ff",
      "OnAccent": "#ffffff",
      "Success": "#15803d",
      "Warning": "#b45309",
      "Danger": "#d9363e",
      "Stage": "#e9edf3",
      "Tile": "#f8fafc",
      "Letterbox": "#e9edf3"
    },
    "dark": {
      "Window": "#171a20",
      "Surface": "#242831",
      "SurfaceAlt": "#2b303a",
      "Hover": "#353c49",
      "Pressed": "#404959",
      "Text": "#f3f4f6",
      "TextSecondary": "#bcc4d1",
      "TextMuted": "#939dab",
      "Border": "#454f60",
      "Accent": "#65b5ff",
      "AccentHover": "#8ac8ff",
      "AccentPressed": "#3c9aee",
      "AccentSoft": "#213f5e",
      "OnAccent": "#102338",
      "Success": "#65d494",
      "Warning": "#f4c26a",
      "Danger": "#ff8b94",
      "Stage": "#121820",
      "Tile": "#242d39",
      "Letterbox": "#18212c"
    },
    "teal": {
      "Window": "#eaf4f0",
      "Surface": "#fbfffd",
      "SurfaceAlt": "#dfede7",
      "Hover": "#d0e5dc",
      "Pressed": "#c1dcd0",
      "Text": "#183c32",
      "TextSecondary": "#42685b",
      "TextMuted": "#586f65",
      "Border": "#bbd2c7",
      "Accent": "#087f65",
      "AccentHover": "#076e58",
      "AccentPressed": "#055b49",
      "AccentSoft": "#d9f1e7",
      "OnAccent": "#ffffff",
      "Success": "#157541",
      "Warning": "#a35d09",
      "Danger": "#c4374d",
      "Stage": "#d6e9e0",
      "Tile": "#f2faf6",
      "Letterbox": "#d6e9e0"
    }
  },
  "metrics": {
    "Compact": {
      "height": 28,
      "radius": 7,
      "iconSize": 14,
      "hPad": 8,
      "borderWidth": 1,
      "focusWidth": 2,
      "sliderTrackHeight": 4,
      "sliderHandleSize": 14,
      "scrollBarWidth": 8
    },
    "Normal": {
      "height": 36,
      "radius": 9,
      "iconSize": 16,
      "hPad": 12,
      "borderWidth": 1,
      "focusWidth": 2,
      "sliderTrackHeight": 4,
      "sliderHandleSize": 16,
      "scrollBarWidth": 10
    },
    "Large": {
      "height": 44,
      "radius": 11,
      "iconSize": 20,
      "hPad": 16,
      "borderWidth": 1,
      "focusWidth": 2,
      "sliderTrackHeight": 5,
      "sliderHandleSize": 18,
      "scrollBarWidth": 12
    }
  },
  "fonts": {
    "Caption": [
      12,
      400
    ],
    "Body": [
      13,
      400
    ],
    "BodyMedium": [
      13,
      600
    ],
    "Subtitle": [
      14,
      600
    ],
    "Title": [
      16,
      600
    ],
    "Headline": [
      20,
      700
    ]
  },
  "glass": {
    "header": {
      "key": "headerOpacity",
      "light": 0.42,
      "dark": 0.4,
      "min": 0.2,
      "max": 0.96,
      "scale": 1.0
    },
    "sidebar": {
      "key": "sidebarOpacity",
      "light": 0.58,
      "dark": 0.55,
      "min": 0.25,
      "max": 0.96,
      "scale": 1.0
    },
    "card": {
      "key": "cardOpacity",
      "light": 0.72,
      "dark": 0.7,
      "min": 0.3,
      "max": 0.96,
      "scale": 1.0
    },
    "toolbar": {
      "key": "cardOpacity",
      "light": 0.72,
      "dark": 0.7,
      "min": 0.3,
      "max": 0.96,
      "scale": 1.0
    },
    "banner": {
      "key": "headerOpacity",
      "light": 0.52,
      "dark": 0.48,
      "min": 0.25,
      "max": 0.96,
      "scale": 1.0
    },
    "input": {
      "key": "inputOpacity",
      "light": 0.88,
      "dark": 0.84,
      "min": 0.4,
      "max": 0.96,
      "scale": 1.0
    },
    "bubble": {
      "key": "bubbleOpacity",
      "light": 0.84,
      "dark": 0.8,
      "min": 0.35,
      "max": 0.96,
      "scale": 1.0
    },
    "popup": {
      "key": "popupOpacity",
      "light": 0.98,
      "dark": 0.98,
      "min": 0.88,
      "max": 0.99,
      "scale": 0.25
    }
  },
  "panel": {
    "base": 72,
    "min": 40,
    "max": 100
  },
  "borderAlpha": {
    "dark": 0.85,
    "light": 0.94
  },
  "stars": [
    [
      0.052,
      0.235,
      1.02
    ],
    [
      0.113,
      0.39,
      0.88
    ],
    [
      0.073,
      0.69,
      0.94
    ],
    [
      0.909,
      0.27,
      1.08
    ],
    [
      0.963,
      0.47,
      0.9
    ],
    [
      0.883,
      0.65,
      1.04
    ],
    [
      0.653,
      0.091,
      0.92
    ],
    [
      0.317,
      0.09,
      0.84
    ]
  ],
  "motion": {
    "moveThreshold": 0.008,
    "cooldown": 0.032,
    "pointerRate": 14.0,
    "influenceRate": 11.0,
    "decay": 4.6,
    "cutoff": 0.005
  },
  "shaders": {
    "customQuadVertex": "\n#ifdef GL_ES\nprecision highp float;\n#define SHARED mediump\n#else\n#define SHARED\n#endif\n#if __VERSION__ >= 130\n#define attribute in\n#define varying out\n#endif\nattribute vec4 data;\nattribute vec2 corner;\nuniform SHARED vec4 uLocalSize; // logicalW, logicalH, dpr, 0\nuniform SHARED vec4 uOrigin;    // offsetX, offsetY, totalW, totalH\nvarying SHARED vec2 vUv;\nvoid main(){\n    vec2 wh=max(uLocalSize.xy,vec2(1.));\n    vec2 totalWh=(uOrigin.z>.5 && uOrigin.w>.5) ? uOrigin.zw : wh;\n    vec2 posLocal=.5+.5*corner;\n    vUv=(uOrigin.xy+posLocal*wh)/totalWh;\n    gl_Position=vec4(posLocal.x*2.-1.,1.-posLocal.y*2.,0.,1.);\n}\n",
    "customQuadFragment": "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n#define SHARED mediump\n#else\n#define SHARED\n#endif\n#if __VERSION__ >= 130\n#define varying in\nout vec4 result;\n#define texture2D texture\n#else\n#define result gl_FragColor\n#endif\nvarying SHARED vec2 vUv;\nuniform vec4 uLayerKind;  // kind (0=solid,1=grad,2=image,3=ribbon,4=path), opacity, texAspect, stopCount\nuniform SHARED vec4 uOrigin;     // offsetX, offsetY, totalW, totalH\nuniform vec2 uViewport;   // fbW, fbH in physical px\nuniform vec4 uCornerClip; // tl, tr, br, bl in physical px\nuniform vec4 uTime;       // timeSec, speed, size, glow\nuniform vec4 uColorStart; // r, g, b, opacity\nuniform vec4 uColorEnd;   // r, g, b, angleRad\nuniform vec4 uStops[6];   // r, g, b, normalized pos (0..1), excluding endpoints\nuniform vec4 uTransform;  // scale, offsetX, offsetY, blurAmount\nuniform vec4 uLayerFx;    // spread, density, reaction, radius\nuniform vec4 uBezier01;   // p0.x, p0.y, p1.x, p1.y\nuniform vec4 uBezier23;   // p2.x, p2.y, p3.x, p3.y\nuniform vec4 uTrail[24];\nuniform sampler2D uBgTex;\nfloat cornerCov(vec2 edge,float r){\n    if(r<=0. || edge.x>=r || edge.y>=r)return 1.;\n    return 1.-smoothstep(r-.5,r+.5,length(vec2(r)-edge));\n}\nvec2 evalBezier(float t){\n    float u=1.-t;\n    vec2 p0=uBezier01.xy;\n    vec2 p1=uBezier01.zw;\n    vec2 p2=uBezier23.xy;\n    vec2 p3=uBezier23.zw;\n    return u*u*u*p0+3.*u*u*t*p1+3.*u*t*t*p2+t*t*t*p3;\n}\nvoid main(){\n    float coverage=1.;\n    if(uCornerClip.x+uCornerClip.y+uCornerClip.z+uCornerClip.w>0.){\n        vec2 fc=gl_FragCoord.xy;\n        coverage=min(\n            min(cornerCov(vec2(fc.x,uViewport.y-fc.y),uCornerClip.x),\n                cornerCov(vec2(uViewport.x-fc.x,uViewport.y-fc.y),uCornerClip.y)),\n            min(cornerCov(vec2(uViewport.x-fc.x,fc.y),uCornerClip.z),\n                cornerCov(vec2(fc.x,fc.y),uCornerClip.w)));\n        if(coverage<=0.){\n            result=vec4(0.);\n            return;\n        }\n    }\n    vec2 p=vUv;\n    vec2 res=max(uOrigin.zw,vec2(1.));\n    float kind=uLayerKind.x;\n    if(kind<.5){\n        result=vec4(uColorStart.rgb*coverage,coverage);\n        return;\n    }\n    if(kind<1.5){\n        float ca=cos(uColorEnd.w);\n        float sa=sin(uColorEnd.w);\n        vec2 centered=(p-uTransform.yz)/max(uTransform.x,.05);\n        float g=clamp(.5+centered.x*ca+centered.y*sa,0.,1.);\n        vec3 col=uColorStart.rgb;\n        float leftAt=0.;\n        float sc=uLayerKind.w;\n        for(int i=0;i<6;++i){\n            if(float(i)<sc-.5){\n                vec4 st=uStops[i];\n                col=mix(col,st.rgb,clamp((g-leftAt)/max(st.a-leftAt,.001),0.,1.));\n                leftAt=st.a;\n            }\n        }\n        col=mix(col,uColorEnd.rgb,clamp((g-leftAt)/max(1.-leftAt,.001),0.,1.));\n        float a=clamp(uColorStart.a,0.,1.)*coverage;\n        result=vec4(col*a,a);\n        return;\n    }\n    if(kind<2.5){\n        float canvasAspect=res.x/res.y;\n        float texAspect=max(uLayerKind.z,.01);\n        vec2 uv=(p-uTransform.yz)/max(uTransform.x,.05)+.5;\n        if(canvasAspect>texAspect){\n            float s=texAspect/canvasAspect;\n            uv.y=(uv.y-.5)*s+.5;\n        }else{\n            float s=canvasAspect/texAspect;\n            uv.x=(uv.x-.5)*s+.5;\n        }\n        uv=clamp(uv,0.,1.);\n        float blurPx=uTransform.w;\n        vec4 texCol=texture2D(uBgTex,uv);\n        if(blurPx>.25){\n            vec2 stepUv=(blurPx*.45)/res;\n            vec4 acc=texCol*.20;\n            acc+=texture2D(uBgTex,clamp(uv+vec2(stepUv.x,0.),0.,1.))*.12;\n            acc+=texture2D(uBgTex,clamp(uv-vec2(stepUv.x,0.),0.,1.))*.12;\n            acc+=texture2D(uBgTex,clamp(uv+vec2(0.,stepUv.y),0.,1.))*.12;\n            acc+=texture2D(uBgTex,clamp(uv-vec2(0.,stepUv.y),0.,1.))*.12;\n            acc+=texture2D(uBgTex,clamp(uv+stepUv,0.,1.))*.08;\n            acc+=texture2D(uBgTex,clamp(uv-stepUv,0.,1.))*.08;\n            acc+=texture2D(uBgTex,clamp(uv+vec2(stepUv.x,-stepUv.y),0.,1.))*.08;\n            acc+=texture2D(uBgTex,clamp(uv+vec2(-stepUv.x,stepUv.y),0.,1.))*.08;\n            texCol=acc;\n        }\n        float a=clamp(texCol.a*uColorStart.a,0.,1.)*coverage;\n        result=vec4(texCol.rgb*a,a);\n        return;\n    }\n    if(kind<3.5){\n        float t=uTime.x*max(uTime.y,.05)*.7;\n        float wake=0.;\n        float pushY=0.;\n        if(uLayerFx.z>.5){\n            float attract=(uLayerFx.z>1.5 && uLayerFx.z<2.5) ? -1. : 1.;\n            float reach=max(uLayerFx.w,24.);\n            float wSumPush=0.;\n            float wSum=0.;\n            float maxW=0.;\n            for(int i=0;i<24;++i){\n                vec4 tp=uTrail[i];\n                if(tp.w>.002){\n                    vec2 d=(p-tp.xy)*res;\n                    float dist=length(d);\n                    if(dist<reach){\n                        float f=(1.-smoothstep(0.,reach,dist))*tp.w;\n                        float dy=d.y/max(dist,1.);\n                        float wt=f*f+.0001;\n                        wSumPush+=dy*wt;\n                        wSum+=wt;\n                        maxW=max(maxW,f);\n                    }\n                }\n            }\n            if(wSum>0.){\n                wake=maxW;\n                pushY=(wSumPush/wSum)*maxW*.065*attract;\n            }\n        }\n        float bands=3.+clamp(uLayerFx.y,.25,4.)*2.;\n        float alphaAcc=0.;\n        vec3 colAcc=vec3(0.);\n        for(int b=0;b<5;++b){\n            float fb=float(b);\n            if(fb<bands){\n                float phase=fb*1.15;\n                float spread=max(uLayerFx.x,.05)*.24;\n                float waveY=uTransform.z+(fb-2.)*spread*.45\n                    +.09*sin(p.x*(4.2+fb*.7)/max(uTransform.x,.2)+t+phase)\n                    +.04*cos(p.x*8.1-t*.7+phase)+pushY;\n                float distY=abs(p.y-waveY);\n                float thickness=(.012+.004*uTime.z)*(1.+wake*.6);\n                float bandAlpha=exp(-(distY*distY)/max(thickness*thickness,.00002));\n                vec3 c=mix(uColorStart.rgb,uColorEnd.rgb,clamp(fb/max(bands-1.,1.)*.7+p.x*.3,0.,1.));\n                colAcc+=c*bandAlpha;\n                alphaAcc+=bandAlpha*.45;\n            }\n        }\n        float glow=1.+uTime.w*.6+wake*.7;\n        vec3 finalCol=clamp(colAcc*glow/max(alphaAcc,.001),0.,1.);\n        float a=clamp(alphaAcc,0.,1.)*clamp(uColorStart.a,0.,1.)*coverage;\n        result=vec4(finalCol*a,a);\n        return;\n    }\n    // kind == 4: Cubic Bezier Path layer\n    float minDist=9999.;\n    float bestT=0.;\n    vec2 prevPt=evalBezier(0.);\n    for(int i=1;i<=32;++i){\n        float ft=float(i)/32.;\n        vec2 curPt=evalBezier(ft);\n        vec2 pa=p-prevPt;\n        vec2 ba=curPt-prevPt;\n        float h=clamp(dot(pa,ba)/max(dot(ba,ba),.000001),0.,1.);\n        float d=length((pa-ba*h)*res);\n        if(d<minDist){\n            minDist=d;\n            bestT=mix(float(i-1)/32.,ft,h);\n        }\n        prevPt=curPt;\n    }\n    float wakePath=0.;\n    if(uLayerFx.z>.5){\n        float reach=max(uLayerFx.w,24.);\n        for(int i=0;i<24;++i){\n            vec4 tp=uTrail[i];\n            if(tp.w>.002){\n                float dist=length((p-tp.xy)*res);\n                if(dist<reach){\n                    wakePath=max(wakePath,(1.-smoothstep(0.,reach,dist))*tp.w);\n                }\n            }\n        }\n    }\n    float widthPx=max(1.5,uTime.z*1.8)*(1.+wakePath*.5);\n    float core=1.-smoothstep(widthPx*.4,widthPx*1.6,minDist);\n    float halo=exp(-minDist/max(widthPx*(1.8+uTime.w*2.4),1.))*(.45+.35*uTime.w);\n    float pulsePos=fract(uTime.x*max(uTime.y,.05)*.25);\n    float dp=min(abs(bestT-pulsePos),1.-abs(bestT-pulsePos))*6.5;\n    float pulse=exp(-dp*dp);\n    vec3 pathCol=mix(uColorStart.rgb,uColorEnd.rgb,bestT);\n    pathCol=mix(pathCol,vec3(1.),clamp(pulse*.65+wakePath*.35,0.,1.));\n    float outA=clamp((core+halo*(.65+pulse*.5))*uColorStart.a,0.,1.)*coverage;\n    result=vec4(pathCol*outA,outA);\n}\n",
    "customParticleVertex": "\n#ifdef GL_ES\nprecision highp float;\n#define SHARED mediump\n#else\n#define SHARED\n#endif\n#if __VERSION__ >= 130\n#define attribute in\n#define varying out\n#endif\nattribute vec4 data;\nattribute vec2 corner;\nuniform SHARED vec4 uLocalSize; // logicalW, logicalH, dpr, 0\nuniform SHARED vec4 uOrigin;    // offsetX, offsetY, totalW, totalH\nuniform vec4 uTime;             // timeSec, speed, size, glow\nuniform SHARED vec4 uParamsA;   // spread, density, scale, reachScale\nuniform SHARED vec4 uParamsB;   // offsetX, offsetY, motionId, shapeId\nuniform SHARED vec4 uReact;     // reactionId, radius, strength, pointerInfluence\nuniform SHARED vec4 uBezier01;  // p0.x, p0.y, p1.x, p1.y\nuniform SHARED vec4 uBezier23;  // p2.x, p2.y, p3.x, p3.y\nuniform SHARED vec4 uTrail[24];\nvarying SHARED vec2 vCorner;\nvarying SHARED float vSeed;\nvarying SHARED float vAlpha;\nvarying SHARED float vWake;\nvarying SHARED float vGlow;\nvec2 evalBezier(float t){\n    float u=1.-t;\n    vec2 p0=uBezier01.xy;\n    vec2 p1=uBezier01.zw;\n    vec2 p2=uBezier23.xy;\n    vec2 p3=uBezier23.zw;\n    return u*u*u*p0+3.*u*u*t*p1+3.*u*t*t*p2+t*t*t*p3;\n}\nvec2 evalBezierTangent(float t){\n    float u=1.-t;\n    vec2 p0=uBezier01.xy;\n    vec2 p1=uBezier01.zw;\n    vec2 p2=uBezier23.xy;\n    vec2 p3=uBezier23.zw;\n    vec2 d=3.*u*u*(p1-p0)+6.*u*t*(p2-p1)+3.*t*t*(p3-p2);\n    float l=length(d);\n    return l>.00001 ? d/l : vec2(1.,0.);\n}\nvoid main(){\n    vec2 wh=max(uLocalSize.xy,vec2(1.));\n    vec2 totalWh=(uOrigin.z>.5 && uOrigin.w>.5) ? uOrigin.zw : wh;\n    float s=data.w;\n    float s1=fract(s*7.31+data.y*3.17);\n    float spd=max(uTime.y,.02);\n    float t=uTime.x*spd;\n    float glow=uTime.w;\n    float spread=max(uParamsA.x,.02);\n    float density=uParamsA.y;\n    float sc=max(uParamsA.z,.05);\n    float reachScale=max(uParamsA.w,.25);\n    vec2 center=uParamsB.xy;\n    float motion=uParamsB.z;\n    float shape=uParamsB.w;\n    vec2 pos=data.yz;\n    vec2 velPx=vec2(.55*totalWh.x,1.40*totalWh.y);\n    float heading=0.;\n    float alpha=.35+.65*s;\n    if(motion<.5){\n        pos=vec2(\n            fract(data.y+.018*t*(.3+s)+.02*sin(t*.7+s*19.)),\n            fract(data.z+.024*cos(t*.55+data.y*13.)-.008*t*(.4+s)));\n        pos=center+(pos-.5)*sc;\n        alpha*=.8+.2*sin(t*1.4+s*25.);\n    }else if(motion<1.5){\n        // Match cohavora-room.html meteor trajectory: top-right -> bottom-left (-0.55, +1.40).\n        float effW=min(totalWh.x,totalWh.y*2.4);\n        float xSpan=.55*effW/max(totalWh.x,1.);\n        bool narrowBand=totalWh.y<140.;\n        float pRate=.28*(.45+.55*s1);\n        float v=fract(data.z+t*pRate);\n        float x=fract(data.y-v*xSpan+100.);\n        float y=narrowBand ? (v*1.16-.08) : (v*1.4-.2);\n        pos=center+(vec2(x,y)-.5)*sc;\n        velPx=vec2(-.55*effW,1.40*totalWh.y);\n        alpha*=(.45+.55*s)*smoothstep(0.,.06,v)*(1.-smoothstep(.90,1.,v));\n        if(narrowBand)alpha=min(1.,alpha*1.45);\n    }else if(motion<2.5){\n        float fall=fract(data.z+t*(.045+.065*s));\n        float sway=sin(t*(1.2+s)+data.y*17.)*(.018+.025*spread);\n        pos=vec2(fract(data.y+sway),fall);\n        pos=center+(pos-.5)*sc;\n        heading=t*(.35+.45*s)+s*6.28318;\n    }else if(motion<3.5){\n        float arm=floor(fract(s*11.3)*3.);\n        float rad=(.04+.44*pow(max(data.z,.0001),.75))*(.65+spread*.8)*sc;\n        float spin=t*(.28/(.18+rad));\n        float ang=arm*2.094395+rad*(4.2+density)+(data.y-.5)*(.45+spread)-spin;\n        pos=center+vec2(cos(ang)*rad,sin(ang)*rad*.64);\n        velPx=vec2(sin(ang),-cos(ang)*.64)*totalWh;\n        heading=ang+1.570796;\n    }else{\n        float bt=fract(data.y+t*(.06+.12*s));\n        vec2 pt=evalBezier(bt);\n        vec2 tang=evalBezierTangent(bt);\n        vec2 norm=vec2(-tang.y,tang.x);\n        float jitter=(data.z-.5)*spread*.28*(.4+.6*sin(t+s*15.));\n        pos=pt+norm*jitter;\n        velPx=tang*totalWh;\n        heading=atan(tang.y,tang.x);\n    }\n    float wake=0.;\n    float reaction=uReact.x;\n    if(reaction>.5){\n        float str=max(uReact.z,0.);\n        float reach=max(uReact.y*reachScale,12.);\n        vec2 wSumDisp=vec2(0.);\n        float wSum=0.;\n        float maxW=0.;\n        vec2 latestPt=vec2(.5);\n        float latestAge=9999.;\n        float latestW=0.;\n        for(int i=0;i<24;++i){\n            vec4 tp=uTrail[i];\n            if(tp.w>.002){\n                if(tp.z<latestAge){\n                    latestAge=tp.z;\n                    latestPt=tp.xy;\n                    latestW=tp.w;\n                }\n                vec2 deltaPx=(pos-tp.xy)*totalWh;\n                float dist=length(deltaPx);\n                if(dist<reach){\n                    float q=dist/reach;\n                    float omq=1.-q;\n                    float e=tp.w*omq;\n                    vec2 dir=dist>.5 ? deltaPx/dist : vec2(cos(s*6.28318),sin(s*6.28318));\n                    vec2 dispI=vec2(0.);\n                    if(reaction<1.5){\n                        dispI=dir*(reach*.56*str*omq);\n                    }else if(reaction<2.5){\n                        dispI=-deltaPx*(min(1.45*str,1.35)*omq);\n                    }else{\n                        dispI=-deltaPx*(min(str,1.)*omq);\n                    }\n                    float wt=e*e+.0001;\n                    wSumDisp+=dispI*wt;\n                    wSum+=wt;\n                    maxW=max(maxW,e);\n                }\n            }\n        }\n        vec2 disp=vec2(0.);\n        if(wSum>0.){\n            disp=(wSumDisp/wSum)*maxW;\n            wake=maxW;\n        }\n        if(reaction>2.5 && latestW>.002){\n            disp+=(latestPt-.5)*totalWh*(str*(.32+s1*.48)*latestW);\n            wake=max(wake,latestW*.5);\n        }\n        pos+=disp/totalWh;\n    }\n    float baseRadius=max(uTime.z,.5)*(.45+1.15*s*s);\n    if(shape>2.5){\n        float vLen=length(velPx);\n        vec2 dir=vLen>.0001 ? velPx/vLen : vec2(-.365,.931);\n        vec2 perp=vec2(-dir.y,dir.x);\n        bool narrowBand=totalWh.y<140.;\n        float halfLen=narrowBand ? clamp(baseRadius*(6.5+5.5*s1),16.,totalWh.y*.45) : baseRadius*(7.+6.*s1);\n        float halfW=narrowBand ? max(2.4,baseRadius*1.8) : max(2.2,baseRadius*1.65);\n        vec2 pxOff=dir*(corner.x*halfLen)+perp*(corner.y*halfW);\n        pos+=pxOff/totalWh;\n    }else{\n        float r=baseRadius;\n        if(shape<.5){\n            r=baseRadius*(1.8+glow*1.4);\n        }else if(shape<1.5){\n            r=baseRadius*(2.2+glow*1.5);\n        }else{\n            r=baseRadius*1.55;\n        }\n        r*=(1.+.28*wake);\n        vec2 scCorner=corner*r;\n        if(shape>1.5){\n            float cH=cos(heading),sH=sin(heading);\n            scCorner=vec2(scCorner.x*cH-scCorner.y*sH,scCorner.x*sH+scCorner.y*cH);\n        }\n        pos+=scCorner/totalWh;\n    }\n    vec2 posLocal=(pos*totalWh-uOrigin.xy)/wh;\n    vCorner=corner;\n    vSeed=s;\n    vAlpha=alpha*(1.+.75*wake);\n    vWake=wake;\n    vGlow=glow;\n    gl_Position=vec4(posLocal.x*2.-1.,1.-posLocal.y*2.,0.,1.);\n}\n",
    "customParticleFragment": "\n#ifdef GL_ES\n#ifdef GL_FRAGMENT_PRECISION_HIGH\nprecision highp float;\n#else\nprecision mediump float;\n#endif\n#define SHARED mediump\n#else\n#define SHARED\n#endif\n#if __VERSION__ >= 130\n#define varying in\nout vec4 result;\n#else\n#define result gl_FragColor\n#endif\nvarying SHARED vec2 vCorner;\nvarying SHARED float vSeed;\nvarying SHARED float vAlpha;\nvarying SHARED float vWake;\nvarying SHARED float vGlow;\nuniform vec2 uViewport;   // fbW, fbH in physical px\nuniform vec4 uCornerClip; // tl, tr, br, bl in physical px\nuniform vec4 uColorStart; // r, g, b, opacity\nuniform vec4 uColorEnd;   // r, g, b, shapeId\nfloat cornerCov(vec2 edge,float r){\n    if(r<=0. || edge.x>=r || edge.y>=r)return 1.;\n    return 1.-smoothstep(r-.5,r+.5,length(vec2(r)-edge));\n}\nvoid main(){\n    float coverage=1.;\n    if(uCornerClip.x+uCornerClip.y+uCornerClip.z+uCornerClip.w>0.){\n        vec2 fc=gl_FragCoord.xy;\n        coverage=min(\n            min(cornerCov(vec2(fc.x,uViewport.y-fc.y),uCornerClip.x),\n                cornerCov(vec2(uViewport.x-fc.x,uViewport.y-fc.y),uCornerClip.y)),\n            min(cornerCov(vec2(uViewport.x-fc.x,fc.y),uCornerClip.z),\n                cornerCov(vec2(fc.x,fc.y),uCornerClip.w)));\n        if(coverage<=0.)discard;\n    }\n    float shape=uColorEnd.w;\n    vec2 q=vCorner;\n    float d=length(q);\n    float glow=vGlow;\n    vec3 baseCol=mix(uColorStart.rgb,uColorEnd.rgb,vSeed);\n    vec3 glowCol=baseCol;\n    float mask=0.;\n    if(shape<.5){\n        float halo=exp(-d*d*4.2)*(.38+.42*glow)*(1.-smoothstep(.72,1.,d));\n        float core=1.-smoothstep(.08,.28,d);\n        float pin=1.-smoothstep(0.,.12,d);\n        mask=clamp(halo+core*.90+pin*.85,0.,1.);\n        glowCol=mix(baseCol,vec3(1.),clamp(pin*.92+core*.28+vWake*.40,0.,1.));\n    }else if(shape<1.5){\n        float halo=exp(-d*d*4.5)*(.32+.38*glow)*(1.-smoothstep(.75,1.,d));\n        float rays=max(0.,1.-min(abs(q.x),abs(q.y))*14.)*(1.-smoothstep(0.,.96,d));\n        float diag=max(0.,1.-min(abs(q.x+q.y),abs(q.x-q.y))*20.)*(1.-smoothstep(0.,.52,d));\n        float pin=1.-smoothstep(0.,.13,d);\n        mask=clamp(halo+rays*.92+diag*.45+pin*.90,0.,1.);\n        glowCol=mix(baseCol,vec3(1.),clamp(pin*.95+rays*.32+vWake*.40,0.,1.));\n    }else if(shape<2.5){\n        float a=(abs(q.x)+abs(q.y)>.001) ? atan(q.y,q.x) : 0.;\n        float sector=abs(mod(abs(a)+.5235988,1.0471976)-.5235988);\n        float rd=d*cos(sector);\n        float sd=d*sin(sector);\n        float stem=(1.-smoothstep(.035,.075,sd))*(1.-smoothstep(.76,.94,rd));\n        float br1=(1.-smoothstep(.028,.062,abs(rd-.44-sd*.58)))*smoothstep(0.,.03,sd)*(1.-smoothstep(.22,.34,sd));\n        float br2=(1.-smoothstep(.024,.055,abs(rd-.62-sd*.58)))*smoothstep(0.,.025,sd)*(1.-smoothstep(.12,.22,sd));\n        float center=1.-smoothstep(.08,.22,d);\n        float frost=exp(-d*d*6.)*(.30+.25*glow)*(1.-smoothstep(.72,1.,d));\n        mask=clamp(stem*.95+br1*.80+br2*.65+center*.75+frost,0.,1.);\n        glowCol=mix(baseCol,vec3(1.),clamp(center*.65+stem*.28+vWake*.35,0.,1.));\n    }else{\n        float tAlong=smoothstep(-1.,.78,q.x);\n        float tailFade=pow(max(tAlong,.0001),1.75)*(1.-smoothstep(.78,.92,q.x));\n        float tailCore=exp(-abs(q.y)*(8.5+(1.-tAlong)*10.));\n        float tailAura=.36*exp(-abs(q.y)*3.6);\n        float hd=length(vec2((q.x-.78)*6.2,q.y*1.15));\n        float headCore=1.-smoothstep(0.,.30,hd);\n        float headAura=exp(-hd*hd*2.8)*(.55+.35*glow);\n        mask=clamp((tailCore+tailAura)*tailFade*.88+headCore+headAura*.72,0.,1.);\n        vec3 tailCol=mix(baseCol,vec3(1.),clamp(tAlong*.28+glow*.15,0.,.6));\n        glowCol=mix(tailCol,vec3(1.),clamp(headCore*.92+headAura*.35+vWake*.40,0.,1.));\n    }\n    if(mask<=.002)discard;\n    float outA=clamp(mask*vAlpha*uColorStart.a*(.78+glow*.32),0.,1.)*coverage;\n    result=vec4(glowCol*outA,outA);\n}\n"
  },
  "darkThreshold": 0.28,
  "roomTint": {
    "notice": {
      "dark": 58,
      "light": 84
    },
    "header": {
      "dark": 64,
      "light": 88
    }
  },
  "limits": {
    "maxGradientStops": 6,
    "maxKeyframesPerLayer": 64,
    "minDurationSec": 1.0,
    "maxDurationSec": 60.0
  },
  "draw": {
    "modes": {
      "Nebula": {
        "particles": {
          "desktop": 1650,
          "mobile": 780,
          "bounded": true
        },
        "curves": {
          "desktop": 96,
          "mobile": 48,
          "room": 64,
          "bounded": true
        },
        "stars": {
          "desktop": 8,
          "mobile": 8,
          "bounded": true
        }
      },
      "Tide": {
        "particles": {
          "desktop": 6000,
          "mobile": 1100,
          "bounded": true
        },
        "curves": {
          "desktop": 0,
          "mobile": 0,
          "bounded": false
        },
        "stars": {
          "desktop": 5,
          "mobile": 5,
          "bounded": false
        }
      },
      "Aurora": {
        "particles": {
          "desktop": 440,
          "mobile": 440,
          "bounded": true
        },
        "curves": {
          "desktop": 0,
          "mobile": 0,
          "bounded": false
        },
        "stars": {
          "desktop": 0,
          "mobile": 0,
          "bounded": false
        }
      },
      "Bokeh": {
        "particles": {
          "desktop": 45,
          "mobile": 45,
          "bounded": true
        },
        "curves": {
          "desktop": 0,
          "mobile": 0,
          "bounded": false
        },
        "stars": {
          "desktop": 0,
          "mobile": 0,
          "bounded": false
        }
      },
      "Contours": {
        "particles": {
          "desktop": 0,
          "mobile": 0,
          "bounded": false
        },
        "curves": {
          "desktop": 65,
          "mobile": 65,
          "bounded": true
        },
        "stars": {
          "desktop": 0,
          "mobile": 0,
          "bounded": false
        }
      }
    },
    "overrides": {
      "FullWindow": {
        "curves": {
          "desktop": 32,
          "mobile": 12
        },
        "particles": {
          "desktop": 1800,
          "mobile": 420
        }
      },
      "FullSidebar": {
        "curves": {
          "desktop": 20
        },
        "particles": {
          "desktop": 720
        }
      },
      "RoomPerimeter": {
        "curves": {
          "desktop": 20
        },
        "particles": {
          "desktop": 520
        }
      }
    },
    "caps": {
      "curves": 32,
      "particles": 1800,
      "stars": 8
    }
  }
});
