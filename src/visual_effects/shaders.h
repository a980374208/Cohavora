// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

#pragma once
namespace Cohavora::Effects {
inline constexpr char vertexShader[]=R"glsl(
#ifdef GL_ES
precision highp float;
#define SHARED mediump
#else
#define SHARED
#endif
#if __VERSION__ >= 130
#define attribute in
#define varying out
#endif
attribute vec4 data;
attribute vec2 corner;
uniform vec4 pointer; // normalized position, influence, time
uniform SHARED vec4 sizeInfo; // logical dimensions, mobile, scene
uniform vec2 action; // processing, completion pulse
uniform SHARED vec4 uOrigin; // offsetX, offsetY, totalW, totalH (logical px)
uniform SHARED vec4 uStyle; // mode, globalIntensity, trailReachScale, hasBgTex
uniform SHARED vec4 uCustomFx; // speed, sizeScale, glow, reaction
uniform SHARED vec4 uTrail[24]; // x, y, age, strength
varying SHARED vec4 coord;
varying SHARED vec2 local;
varying SHARED vec4 vPhase;
varying SHARED vec4 vCursor;
varying SHARED float vTint;
float wave(float x,float n,float t){
    if(sizeInfo.w==0. && sizeInfo.z>0.){
        return .75+.11*cos(7.1*x+t)+.09*sin(10.*x+n+t*.6)+(n-.5)*.13;
    }
    if(sizeInfo.w==2. && sizeInfo.z<.5){
        return .34+.14*sin(6.5*x+.9*n+t)+.10*cos(11.*x+n-t*.6)+(n-.5)*.22;
    }
    if(sizeInfo.w==1. || sizeInfo.w>5.5){
        return .39+.16*sin(6.7*x-1.25+t)+.071*cos(11.*x+n*2.2+t*1.35)
            +(n-.5)*(.14+.12*sin(12.*x+t));
    }
    return .37+.12*sin(9.3*x+.83*n+t)+.10*cos(5.*x+1.4*n-t*.6)+(n-.5)*.29;
}
float tideArc(float x,float band,float tt){
    if(band<.5){
        return .75-.52*x+.125*sin(6.4*x+.4+tt*.42)+.026*sin(11.*x+tt*.72);
    }
    return .93-.86*x+.115*sin(6.4*x+.4+tt*.42)+.024*sin(11.*x+tt*.72);
}
void applyTrailField(inout vec2 pos,vec2 totalWh,float k,float phaseSeed,
                     float reactionMode,float baseReach,float basePush,
                     out float wakeEnergy){
    wakeEnergy=0.;
    if(reactionMode<.5)return;
    vec2 wSumVec=vec2(0.);
    float wSum=0.;
    float maxW=0.;
    float reachScale=max(uStyle.z,.25);
    float attract=(reactionMode>1.5 && reactionMode<2.5) ? -1. : 1.;
    float follow=(reactionMode>2.5) ? 1. : 0.;
    float reach=max(baseReach*reachScale,1.);
    for(int i=0;i<24;++i){
        vec4 tp=uTrail[i];
        if(tp.w>.002){
            vec2 deltaPx=(pos-tp.xy)*totalWh;
            float dist=length(deltaPx);
            if(dist<reach){
                float q=dist/reach;
                float omq=1.-q;
                float curve=omq*omq*(.98+.65*q);
                float e=tp.w*curve;
                vec2 dir=dist>.5 ? deltaPx/dist : vec2(cos(phaseSeed),sin(phaseSeed));
                vec2 tang=vec2(-dir.y,dir.x);
                float swirlSign=sin(phaseSeed+tp.z*3.1);
                float swirlAmt=.18*omq*swirlSign*(1.+follow*1.5);
                vec2 dispI=(dir*attract+tang*swirlAmt)*basePush;
                float wt=e*e+.0001;
                wSumVec+=dispI*wt;
                wSum+=wt;
                maxW=max(maxW,e);
            }
        }
    }
    if(wSum>0.){
        vec2 totalDisp=(wSumVec/wSum)*maxW;
        pos+=totalDisp/totalWh;
        wakeEnergy=maxW;
    }
}
void main(){
    float k=data.x;
    float tm=pointer.w;
    float t=tm*.58;
    vec2 wh=max(sizeInfo.xy,vec2(1.));
    vec2 totalWh=(uOrigin.z>.5 && uOrigin.w>.5) ? uOrigin.zw : wh;
    vec2 mouse=pointer.xy;
    vec2 offset=(mouse-.5)*vec2(24.,20.)*pointer.z*mix(1.,.5,sizeInfo.z);
    vec2 pos=data.yz;
    float mode=uStyle.x;
    float tt=t*.35;
    vPhase=vec4(sin(t),cos(t),sin(tt*.42),cos(tt*.42));
    vCursor=vec4(mouse,pointer.z,action.x);
    vTint=data.w;
    local=corner;
    if(k<.5){
        vec2 posLocal=.5+.5*corner;
        pos=(uOrigin.xy+posLocal*wh)/totalWh;
        if(mode>2.5 && mode<3.5){
            if(wh.y<130.){
                vPhase=vec4(sin(tm*.13),cos(tm*.13),0.,1.);
            }else{
                vPhase=vec4(sin(tm*.095),cos(tm*.095),sin(tm*.17),cos(tm*.17));
            }
        }else if(mode>3.5 && mode<4.5){
            vPhase=vec4(sin(tm*.21),cos(tm*.21),sin(tm*.13),cos(tm*.13));
        }
        coord=vec4(pos,k,1.);
        gl_Position=vec4(posLocal.x*2.-1.,1.-posLocal.y*2.,0.,1.);
        return;
    }
    bool home=sizeInfo.w==1.;
    bool masthead=sizeInfo.w==0. && sizeInfo.z>0.;
    bool fullWin=sizeInfo.w>5.5 && sizeInfo.w<6.5;
    bool sidebar=sizeInfo.w>6.5 && sizeInfo.w<7.5;
    bool perim=sizeInfo.w>7.5;
    bool fullCanvas=home || fullWin || sidebar || perim;
    float a=1.;
    if(mode<2.5){
        // Nebula (1; legacy 2 also falls back here): 3x32 ultra-thin silk ribbons, stardust & 4-point cross stars.
        float baseY=sizeInfo.z>.5 ? .31 : .39;
        if(k<1.5){
            float idx=floor(data.w+.5);
            float band=floor(idx/32.+.0001);
            float j=idx-band*32.;
            float s=j/31.-.5;
            float v=s+.5;
            float xN=pos.x*1.08-.04;
            float u=xN-offset.x*.5/totalWh.x;
            float yN=0.;
            if(fullCanvas){
                if(band<1.5){
                    yN=baseY+.16*sin(6.7*u-1.25+tm*.22+band*.87)
                        +.071*cos(11.*u+v*2.2+tm*.31)
                        +s*(.13+.12*sin(12.*u+tm*.28+band))+band*.092;
                }else{
                    yN=.045+.045*sin(7.*u+tm*.3)+v*.038;
                }
            }else{
                float cBase=(sizeInfo.w==2. && sizeInfo.z<.5) ? .24 : .42;
                yN=cBase+.16*sin(7.4*u+v*1.65+tm*.25)+.09*cos(u*13.+tm*.22)+s*.31;
            }
            yN+=offset.y*.54/totalWh.y;
            vec2 dp=(vec2(xN,yN)-mouse)*totalWh;
            vec2 dpS=dp/81.8535;
            float rip=pointer.z*exp(-dot(dpS,dpS))*.37;
            yN+=dp.y*rip/totalWh.y;
            float halfW=mod(j,9.)<.5 ? .85 : .52;
            float pad=halfW+.75;
            pos=vec2(xN,yN+corner.y*pad/totalWh.y);
            a=(band<.5 ? .21 : .092)*(.52+.48*sin(v*3.1415926));
            vPhase.x=halfW;
            vTint=fullCanvas ? 1. : 0.;
        }else if(k<2.5){
            float s=data.w;
            float r=fract(s*19.37+data.y*7.13);
            float kBand=mod(floor(r*100.),2.);
            float x=data.y+(offset.x*(.5+r)+4.*cos(tm*.45+s*21.))/totalWh.x;
            float yWave=fullCanvas
                ? (baseY+.16*sin(6.7*data.y-1.25+tm*.22+kBand*.87)
                    +.071*cos(11.*data.y+data.z*2.2+tm*.31)
                    +(data.z-.5)*(.13+.12*sin(12.*data.y+tm*.28+kBand))+kBand*.092)
                : (((sizeInfo.w==2. && sizeInfo.z<.5) ? .24 : .42)
                    +.16*sin(7.4*data.y+data.z*1.65+tm*.25)
                    +.09*cos(data.y*13.+tm*.22)+(data.z-.5)*.31);
            float y=(s<.27 ? data.z : (yWave+(s-.6)*(fullCanvas ? .36 : .56)))
                +(offset.y*(.5+r)+3.*sin(tm*.65+data.y*16.))/totalWh.y;
            float fade=fullCanvas
                ? (sizeInfo.z>.5 ? 1. : min(1.,.07+max(0.,abs(data.y-.5)-.26)*10.+y*.05))
                : clamp(min((data.y-.3)*5.,(.99-data.y)*8.),0.,1.);
            if(pointer.z>.01){
                vec2 d=(vec2(x,y)-mouse)*totalWh;
                float dist=length(d);
                float reach=80.*max(uStyle.z,.25);
                float shift=max(0.,1.-dist/reach)*pointer.z*.44;
                x+=d.x*shift/totalWh.x;
                y+=d.y*shift/totalWh.y;
            }
            float rad=.35+.97*r*r*r;
            float qRad=max(rad,.55)+.45;
            pos=vec2(x,y)+corner*qRad/totalWh;
            a=fade*(.26+.52*r)*(.74+.26*sin(tm*.9+r*36.));
            vTint=s;
            vPhase.x=rad/qRad;
        }else{
            if(fullCanvas && sizeInfo.z>.5){
                if(data.y<.062)pos=vec2(.055,.280);
                else if(data.y<.093)pos=vec2(.637,.115);
                else if(data.y<.500)pos=vec2(.904,.338);
                else if(data.y<.936)pos=vec2(.900,.790);
                else pos=vec2(.132,.870);
            }else if(!fullCanvas){
                if(data.y<.062)pos=vec2(.47,.32);
                else if(data.y<.093)pos=vec2(.84,.36);
                else if(data.y<.500)pos=vec2(.72,.16);
            }
            float uS=pos.x;
            pos+=offset*.84/totalWh+vec2(3.*cos(tm*.26+uS*29.),2.*sin(tm*.35+uS*31.))/totalWh;
            float nearMouse=max(0.,1.-length((pos-mouse)*totalWh)/120.)*pointer.z;
            float r=(fullCanvas ? 14. : 10.)*(.84+.19*sin(tm*1.3+uS*23.)+.63*nearMouse);
            pos+=corner*(r*1.6)/totalWh;
            a=1.;
            vTint=uS;
        }
    }else if(mode<3.5){
        // Tide (3): zero curves, high-density dual-arc stardust + 5 asymmetric cross flares + trail wake.
        float wake=0.;
        bool isShort=sizeInfo.y<130.;
        bool isThin=sizeInfo.x<410.;
        float baseReach=isShort ? 52. : (isThin ? 93. : 158.);
        if(k<1.5){
            pos=vec2(-2.,-2.);
            a=0.;
        }else if(k<2.5){
            float aSeed=data.y;
            float s=data.w;
            float r1=data.z;
            float r2=fract(s*7.31+aSeed*3.17);
            float r3=fract(aSeed*13.73+r1*5.29);
            float b=r1+r2+r3-1.5;
            float c=fract(r1*17.13+s*11.41);
            float e=fract(s*29.71+aSeed*23.13);
            float z=fract(aSeed*31.37+r1*19.79+s*7.11);
            float kArc=fract(s*97.3)<.25 ? 1. : 0.;
            bool isField=fract(aSeed*101.7+r1*53.3)<.166667;
            float u=fract(aSeed+tm*(kArc>.5 ? -.004 : .005)*(.4+s)+1.);
            float arcY=isShort
                ? (.58+.28*sin(u*6.+tm*.13+kArc*1.3))
                : (.76-.54*u+.128*sin(6.4*u+.4+tm*.095)+kArc*(.23-.40*u)+.026*sin(11.*u+tm*.17));
            float y=isField ? e : (arcY+b*(isShort ? .32 : (.025+.26*c*c))+.009*sin(tm*.5+z*60.));
            pos=vec2(u,y);
            float pReach=baseReach*(.85+.29*z);
            float pPush=pReach*(.44+.17*z);
            applyTrailField(pos,totalWh,k,z*9.+tm*.8,(uStyle.w>.5 ? uCustomFx.w : 1.),pReach,pPush,wake);
            bool bright=e>.978;
            float r=bright ? ((3.+7.*z)*(isShort ? .65 : 1.)*(1.+.2*wake)) : (.46+1.27*z*z*z);
            float qRad=bright ? r : (max(r,.65)+.4);
            pos+=corner*qRad/totalWh;
            a=(.39+.61*z)*(.78+.22*sin(tm*(1.+c)+s*150.))*(kArc>.5 ? .74 : 1.)*(isShort ? .72 : 1.)*(1.+.6*wake);
            vTint=s;
            vPhase=vec4(bright ? 1. : 0.,wake,r/qRad,0.);
        }else{
            float uS=.084;
            float colId=0.;
            float nMul=1.;
            if(data.y<.062){uS=.084;colId=0.;nMul=1.;}
            else if(data.y<.093){uS=.788;colId=2.;nMul=.57;}
            else if(data.y<.500){uS=.903;colId=0.;nMul=1.35;}
            else if(data.y<.936){uS=.145;colId=2.;nMul=.48;}
            else{uS=.563;colId=1.;nMul=.70;}
            float arcY=isShort
                ? (.58+.28*sin(uS*6.+tm*.13))
                : (.76-.54*uS+.128*sin(6.4*uS+.4+tm*.095)+.026*sin(11.*uS+tm*.17));
            pos=vec2(uS,arcY);
            float sReach=baseReach*(.85+.29*.7);
            float sPush=sReach*(.44+.17*.7);
            applyTrailField(pos,totalWh,k,6.3+tm*.8,(uStyle.w>.5 ? uCustomFx.w : 1.),sReach,sPush,wake);
            float r=(isShort ? 13. : (isThin ? 22. : 38.))*nMul*(.94+.06*sin(tm*1.4+uS*33.))*(1.+.2*wake);
            pos+=corner*(r*1.8)/totalWh;
            a=1.+.3*wake;
            vTint=colId;
            vPhase.y=wake;
        }
    }else if(mode<4.5){
        // Aurora (4): fragment-drawn twin light curtains + 440 static 1.4px pinhole stars.
)glsl"
R"glsl(        if(k<1.5 || k>2.5){
            pos=vec2(-2.,-2.);
            a=0.;
        }else{
            float qRad=.9;
            pos=data.yz+corner*qRad/totalWh;
            a=.5*data.w;
            vTint=data.w;
        }
    }else if(mode<5.5){
        // Orbit (5): tilted concentric orbital ellipses + glowing orbiting planets.
        float wake=0.;
        vec2 oc=sidebar ? vec2(.50,.48) : vec2(.55,.52);
        float cR=.946,sR=-.324;
        if(k<1.5){
            float orbitIdx=floor(data.w+.5);
            float orbitZ=mod(orbitIdx*13.,32.)/31.;
            float ring=floor(orbitZ*31.+.5)/31.;
            float ang=data.y*6.28318;
            float rx=.14+ring*.48;
            float ry=rx*.46;
            vec2 ep=vec2(cos(ang)*rx,sin(ang)*ry);
            vec2 rot=vec2(ep.x*cR-ep.y*sR,ep.x*sR+ep.y*cR);
            pos=oc+rot+offset*.22/totalWh;
            applyTrailField(pos,totalWh,k,orbitZ*6.283,(uStyle.w>.5 ? uCustomFx.w : 1.),90.,16.,wake);
            bool major=mod(floor(orbitZ*31.+.5),4.)<.5;
            pos+=vec2(0.,corner.y*(major ? 1.7 : 1.0))/totalWh;
            a=(major ? .28 : .13)*(1.+.5*wake);
            vTint=major ? .92 : ring;
        }else if(k<2.5){
            float s=data.w;
            vTint=s;
            float ring=.14+.48*data.z;
            float ang=data.y*6.28318+t*(.18/(.22+ring));
            vec2 ep=vec2(cos(ang)*ring,sin(ang)*ring*.46);
            vec2 rot=vec2(ep.x*cR-ep.y*sR,ep.x*sR+ep.y*cR);
            pos=oc+rot+offset*.3/totalWh;
            applyTrailField(pos,totalWh,k,s*6.283,(uStyle.w>.5 ? uCustomFx.w : 1.),90.,32.,wake);
            float r=.55+1.85*s*s*s;
            pos+=corner*r/totalWh;
            a=(.34+.62*s)*(1.+.7*wake);
        }else{
            float ring=.18+.36*data.y;
            float ang=data.z*6.28318+t*(.12+.06*data.w);
            vec2 ep=vec2(cos(ang)*ring,sin(ang)*ring*.46);
            vec2 rot=vec2(ep.x*cR-ep.y*sR,ep.x*sR+ep.y*cR);
            pos=oc+rot+offset*.35/totalWh;
            float r=20.*data.w*(1.+.12*sin(1.8*t+data.y*17.));
            pos+=corner*r/totalWh;
            a=1.05;
            vTint=data.y;
        }
    }else if(mode<6.5){
        // Bokeh (6): 45 large/medium/small optical glass bokeh orbs; zero curves, zero stars.
        if(k<1.5 || k>2.5){
            pos=vec2(-2.,-2.);
            a=0.;
        }else{
            float r=data.w;
            float z=fract(data.y*19.3+data.z*7.7);
            float colSel=mod(floor(data.z*113.+data.y*59.),3.);
            float dx=(mouse.x-.5)*pointer.z;
            float dy=(mouse.y-.5)*pointer.z;
            float phase=data.y*47.+data.z*23.;
            pos=vec2(data.y+.06*cos(tm*.18+phase)+dx*.1,
                     data.z+.07*sin(tm*.15+phase)+dy*.1);
            float m=min(totalWh.x,totalWh.y);
            float rad=m*(.018+.147*r*r);
            pos+=corner*(rad*2.4)/totalWh;
            a=.2+.45*z;
            vTint=colSel;
        }
    }else if(mode<7.5){
        // Contours (7): 65 silky topographic iso-lines; zero particles, zero stars.
        if(k<1.5){
            float idx=floor(data.w+.5);
            float v=idx/64.;
            bool major=mod(idx,11.)<.5;
            float dx=(mouse.x-.5)*pointer.z;
            float dy=(mouse.y-.5)*pointer.z;
            float xN=pos.x*1.08-.04;
            float u=xN+dx*.06;
            float yN=1.36*v-.15+.15*sin(u*6.+v*5.+tm*.12)
                +.074*sin(13.*u-4.*v+tm*.16)+.04*sin(18.*u+8.*v)+dy*.08;
            float halfW=major ? .80 : .425;
            float pad=halfW+.75;
            pos=vec2(xN,yN+corner.y*pad/totalWh.y);
            a=major ? .83 : .36;
            vPhase.x=halfW;
            vTint=idx;
        }else{
            pos=vec2(-2.,-2.);
            a=0.;
        }
    }else{
        // Custom (8): .cohatheme speed, particle size, glow & pointer reaction.
        float spd=max(uCustomFx.x,.05);
        float sz=max(uCustomFx.y,.25);
        float react=uCustomFx.w;
        float ct=t*spd;
        float wake=0.;
        if(k<1.5){
            pos.x=pos.x*1.06-.03;
            pos.y=wave(pos.x,data.z,ct*.23);
            pos+=offset*.3/totalWh;
            applyTrailField(pos,totalWh,k,data.z*6.283,react,105.,20.,wake);
            pos+=vec2(0.,corner.y*1.35)/totalWh;
            a=(.09+.14*sin(data.z*3.14159))*(1.+.55*wake);
            vTint=data.z;
        }else if(k<2.5){
            float s=data.w;
            vTint=s;
            pos=vec2(fract(data.y+ct*(.005+.012*s)),
                     fract(data.z+.02*sin(ct*.6+s*19.)));
            pos+=offset*(.3+.4*s)/totalWh;
            applyTrailField(pos,totalWh,k,s*6.283,react,110.,42.,wake);
            float r=(.48+1.65*s*s*s)*sz;
            pos+=corner*r/totalWh;
            a=(.30+.62*s)*(.85+.15*sin(ct+s*21.))*(1.+.75*wake);
        }else{
            pos+=offset*.5/totalWh;
            applyTrailField(pos,totalWh,k,data.y*6.283,react,115.,18.,wake);
            float r=22.*data.w*sz*(1.+.10*sin(2.*ct+data.y*19.));
            pos+=corner*r/totalWh;
            a=.95+wake*.6;
            vTint=data.y;
        }
    }
    vec2 posLocal=(pos*totalWh-uOrigin.xy)/wh;
    coord=vec4(pos,k,a);
    gl_Position=vec4(posLocal.x*2.-1.,1.-posLocal.y*2.,0.,1.);
}
)glsl";
inline constexpr char fragmentShader[]=R"glsl(
#ifdef GL_ES
precision mediump float;
#endif
#if __VERSION__ >= 130
#define varying in
out vec4 result;
#define texture2D texture
#else
#define result gl_FragColor
#endif
varying vec4 coord;
varying vec2 local;
varying vec4 vPhase;
varying vec4 vCursor;
varying float vTint;
uniform vec4 base;
uniform vec4 accent;
uniform vec3 lightColor;
uniform vec4 sizeInfo;
uniform vec4 uCornerClip; // tl, tr, br, bl in physical px
uniform vec2 uViewport;   // fbW, fbH in physical px
uniform vec4 uOrigin;     // offsetX, offsetY, totalW, totalH
uniform vec4 uStyle;      // mode, globalIntensity, trailReachScale, hasBgTex
uniform vec4 uCustomBg;   // bg.r, bg.g, bg.b, bgTexAspect
uniform vec4 uCustomGradA;// start.r, start.g, start.b, gradOpacity
uniform vec4 uCustomGradB;// end.r, end.g, end.b, gradAngleRad
uniform vec4 uCustomFx;   // speed, sizeScale, glow, reaction
uniform vec4 uCustomFxColor; // fx.r, fx.g, fx.b, imageOpacity
uniform sampler2D uBgTex;
float cornerCov(vec2 edge,float r){
    if(r<=0. || edge.x>=r || edge.y>=r)return 1.;
    return 1.-smoothstep(r-.5,r+.5,length(vec2(r)-edge));
}
vec3 skyPartner(vec3 acc){
    return clamp(vec3(acc.r*.58+.16,min(1.,acc.g*1.12+.26),min(1.,acc.b*.86+.26)),0.,1.);
}
vec3 warmPartner(float dark){
    return dark>.5 ? vec3(.98,.80,.56) : vec3(.84,.54,.26);
}
vec3 violetPartner(float dark){
    return dark>.5 ? vec3(.68,.65,1.) : vec3(.48,.41,.84);
}
float tideArcFs(float x,bool isShort){
    if(isShort){
        return .58+.28*(sin(6.*x)*vPhase.y+cos(6.*x)*vPhase.x);
    }
    return .76-.54*x+.128*(sin(6.4*x+.4)*vPhase.y+cos(6.4*x+.4)*vPhase.x)
        +.026*(sin(11.*x)*vPhase.w+cos(11.*x)*vPhase.z);
}
vec3 sparkGrad(vec3 col,float d){
    if(d<.09)return mix(vec3(1.),col,d/.09);
    return col;
}
float sparkAlpha(float d){
    if(d<.09)return 1.;
    if(d<.22)return mix(1.,.533,(d-.09)/.13);
    if(d<.50)return mix(.533,.157,(d-.22)/.28);
    if(d<1.)return mix(.157,0.,(d-.50)/.50);
    return 0.;
}
vec4 emitLayer(vec3 col,float alpha,float cov,float mode,float flareBoost){
    float a=clamp(alpha,0.,1.)*cov;
    if(mode<2.5 && uStyle.w<.5){
        return vec4(col,a);
    }
    vec3 extra=mix(col,vec3(1.),.68)*flareBoost*cov;
    return vec4(min(col*a+extra,vec3(1.)),a);
}
void main(){
    float coverage=1.;
    if(uCornerClip.x+uCornerClip.y+uCornerClip.z+uCornerClip.w>0.){
        vec2 fc=gl_FragCoord.xy;
        coverage=min(
            min(cornerCov(vec2(fc.x,uViewport.y-fc.y),uCornerClip.x),
                cornerCov(vec2(uViewport.x-fc.x,uViewport.y-fc.y),uCornerClip.y)),
            min(cornerCov(vec2(uViewport.x-fc.x,fc.y),uCornerClip.z),
                cornerCov(vec2(fc.x,fc.y),uCornerClip.w)));
        if(coverage<=0.){
            result=vec4(0.);
            return;
        }
    }
    vec2 p=coord.xy;
    float k=coord.z;
    float mode=uStyle.x;
    bool isDark=base.a>.5;
    bool isGreen=!isDark && accent.g>accent.b;
    vec3 skyCol=skyPartner(accent.rgb);
    vec3 nebB=isDark ? vec3(.424,.902,.976)
        : (isGreen ? vec3(.118,.749,.741) : vec3(.251,.741,.914));
    if(mode<.5){
        result=vec4(base.rgb*coverage,coverage);
        return;
    }
    float fade=1.-smoothstep(.63,1.,p.y);
    float mask=sizeInfo.w<.5 && sizeInfo.z<.5 ?
        smoothstep(.09,.32,length((p-vec2(.5,.52))*vec2(1.,.36))) :
        .22+.78*smoothstep(.29,.63,p.x)*(1.-smoothstep(.80,1.,p.x));
    if(sizeInfo.w>2.5 && sizeInfo.w<4.5){
        float endX=sizeInfo.w<3.5?.67:.82;
        mask=(.12+.88*smoothstep(.18,.43,p.x))*(1.-smoothstep(endX-.19,endX,p.x));
    }
    bool masthead=sizeInfo.w==0. && sizeInfo.z>0.;
    if(masthead){
        mask=smoothstep(.38,.77,p.x);
        fade=1.-smoothstep(.78,1.,p.y);
    }
    bool home=sizeInfo.w==1.;
    bool fullWin=sizeInfo.w>5.5 && sizeInfo.w<6.5;
    bool sidebar=sizeInfo.w>6.5 && sizeInfo.w<7.5;
    bool perim=sizeInfo.w>7.5;
    bool fullCanvas=home || fullWin || sidebar || perim;
    if(fullCanvas){
        fade=1.;
        mask=sidebar ? .76 : perim ? .96 : 1.;
    }
    float strength=mask*fade*accent.a;
    vec2 totalWh=(uOrigin.z>.5 && uOrigin.w>.5) ? uOrigin.zw : max(sizeInfo.xy,vec2(1.));
    if(k<.5){
        bool overlayMode=(mode<7.5 && uStyle.w>.5);
        bool customTint=overlayMode && uCustomGradA.a>.5;
        vec3 fxPremul=vec3(0.);
        float fxA=0.;
        if(mode<2.5){
            float level=(isDark ? 1.18 : 1.)*strength;
            vec2 pOff=(vCursor.xy-.5)*vCursor.z*vec2(24.,20.)/totalWh;
            vec3 nA=customTint ? uCustomGradA.rgb : accent.rgb;
            vec3 nB=customTint ? uCustomGradB.rgb : nebB;
            vec3 bg=base.rgb;
            if(fullCanvas){
                float g0=max(0.,1.-length((p-(vec2(.07,.23)+pOff))/vec2(.54,.56)));
                float g1=max(0.,1.-length((p-(vec2(.94,.46)+pOff))/vec2(.48,.53)));
                float g2=max(0.,1.-length((p-vec2(.70,.07))/vec2(.36,.40)));
                float g3=max(0.,1.-length((p-vec2(.10,.82))/vec2(.27,.36)));
                if(overlayMode){
                    float a0=clamp(.21*g0*level,0.,1.);
                    float a1=clamp(.22*g1*level,0.,1.);
                    float a2=clamp(.13*g2*level,0.,1.);
                    float a3=clamp(.10*g3*level,0.,1.);
                    fxPremul+=nA*a0+nB*a1+nA*a2+nB*a3;
                    fxA=1.-(1.-fxA)*(1.-a0)*(1.-a1)*(1.-a2)*(1.-a3);
                }else{
                    bg=mix(bg,accent.rgb,clamp(.21*g0*level,0.,1.));
                    bg=mix(bg,nebB,clamp(.22*g1*level,0.,1.));
                    bg=mix(bg,accent.rgb,clamp(.13*g2*level,0.,1.));
                    bg=mix(bg,nebB,clamp(.10*g3*level,0.,1.));
                }
            }else{
                float g0=max(0.,1.-length((p-(vec2(.66,0.)+pOff))/vec2(.45,1.05)));
                float g1=max(0.,1.-length((p-(vec2(.89,.35)+pOff))/vec2(.34,.70)));
                if(overlayMode){
                    float a0=clamp(.27*g0*level,0.,1.);
                    float a1=clamp(.14*g1*level,0.,1.);
                    fxPremul+=nB*a0+nA*a1;
                    fxA=1.-(1.-fxA)*(1.-a0)*(1.-a1);
                }else{
                    bg=mix(bg,nebB,clamp(.27*g0*level,0.,1.));
                    bg=mix(bg,accent.rgb,clamp(.14*g1*level,0.,1.));
                }
            }
            if(vCursor.z>.01){
                vec2 cRad=max(vec2(165.,145.)/totalWh,vec2(.01));
                float cg=max(0.,1.-length((p-vCursor.xy)/cRad));
                float ac=clamp(.18*cg*vCursor.z*level,0.,1.);
                if(overlayMode){
                    fxPremul+=nB*ac;
                    fxA=1.-(1.-fxA)*(1.-ac);
                }else{
                    bg=mix(bg,nebB,ac);
                }
            }
            if(overlayMode){
                result=vec4(min(fxPremul,vec3(1.))*coverage,clamp(fxA,0.,1.)*coverage);
                return;
            }
            result=vec4(bg*coverage,coverage);
            return;
        }
        vec3 bg=base.rgb;
        float bgScale=accent.a*(.74+.26*base.a)*mask;
        vec3 vCol=violetPartner(base.a);
        vec3 wCol=warmPartner(base.a);
        if(mode<3.5){
            // Tide (3): pure palette bg + 14 soft elliptical nebula mist blobs along primary arc(u,0).
            if(!overlayMode){
                bg=isDark ? vec3(.0157,.0667,.1255)
                    : (isGreen ? vec3(.9294,.9765,.9569) : vec3(.9373,.9647,1.));
            }
            bool isShort=sizeInfo.y<130.;
            float mistStrength=accent.a*mask;
            for(int i=0;i<14;++i){
                float u=float(i)/13.;
                float ay=tideArcFs(u,isShort);
                float d=length((p-vec2(u,ay))/vec2(.23,.32));
                float fall=max(0.,1.-d);
                vec3 mc;
                if(customTint){
                    mc=mix(uCustomGradA.rgb,uCustomGradB.rgb,u);
                }else if(isDark){
                    mc=i<6 ? vec3(.0706,.3255,.5333)
                        : (i<10 ? vec3(.2588,.2510,.5098) : vec3(.0941,.4314,.5686));
                }else if(isGreen){
                    mc=i<6 ? vec3(.0314,.4980,.3961)
                        : (i<10 ? vec3(.3059,.5020,.7843) : vec3(.1176,.7490,.7412));
                }else{
                    mc=i<6 ? vec3(.0353,.4118,.8549)
                        : (i<10 ? vec3(.4353,.4510,.9098) : vec3(.2510,.7412,.9137));
                }
                float ma=clamp((isDark ? .24 : .063)*fall*mistStrength,0.,1.);
                if(overlayMode){
                    if(isDark){
                        fxPremul=min(fxPremul+mc*ma,vec3(1.));
                    }else{
                        fxPremul=mc*ma+fxPremul*(1.-ma);
                    }
                    fxA=1.-(1.-fxA)*(1.-ma);
                }else if(isDark){
                    bg=min(bg+mc*ma,vec3(1.));
                }else{
                    bg=mix(bg,mc,ma);
                }
            }
        }else if(mode<4.5){
            // Aurora (4): exact palette + 2 soft fog glows + twin wavy vertical light curtains.
)glsl"
R"glsl(            vec3 aCol=isDark ? vec3(.2000,.9608,.7804)
                : (isGreen ? vec3(0.,.5765,.4588) : vec3(.0980,.4902,.8667));
            vec3 bCol=isDark ? vec3(.2196,.5490,1.)
                : (isGreen ? vec3(.2627,.6706,.7294) : vec3(.5294,.4118,.8588));
            vec3 cCol=isDark ? vec3(.7843,.5412,1.)
                : (isGreen ? vec3(.8549,.6000,.2078) : vec3(.9333,.5686,.3765));
            if(customTint){
                aCol=uCustomGradA.rgb;
                cCol=uCustomGradB.rgb;
                bCol=mix(mix(aCol,cCol,.45),vec3(.22,.55,1.),.35);
            }
            if(!overlayMode){
                bg=isDark ? vec3(.0235,.0980,.2039)
                    : (isGreen ? vec3(.9294,.9765,.9373) : vec3(.9451,.9686,1.));
            }
            float q=isDark ? 1. : .64;
            float aspect=max(totalWh.x/max(totalWh.y,1.),.2);
            float f0=max(0.,1.-length((p-vec2(.18,.33))/vec2(.58,.58*aspect)));
            float f1=max(0.,1.-length((p-vec2(.84,.70))/vec2(.54,.54*aspect)));
            float mS=accent.a*mask;
            float f0A=clamp(f0*.19*q*mS,0.,1.);
            float f1A=clamp(f1*.16*q*mS,0.,1.);
            if(overlayMode){
                fxPremul=bCol*f0A+fxPremul*(1.-f0A);
                fxA=1.-(1.-fxA)*(1.-f0A);
                fxPremul=aCol*f1A+fxPremul*(1.-f1A);
                fxA=1.-(1.-fxA)*(1.-f1A);
            }else{
                bg=mix(bg,bCol,f0A);
                bg=mix(bg,aCol,f1A);
            }
            float sp21=vPhase.x,cp21=vPhase.y,sp13=vPhase.z,cp13=vPhase.w;
            float s08=sp21*cp13-cp21*sp13;
            float c08=cp21*cp13+sp21*sp13;
            float s16=2.*s08*c08;
            float c16=c08*c08-s08*s08;
            float s32=2.*s16*c16;
            float c32=c16*c16-s16*s16;
            float s34=sp21*cp13+cp21*sp13;
            float c34=cp21*cp13-sp21*sp13;
            float s42=2.*sp21*cp21;
            float c42=cp21*cp21-sp21*sp21;
            float s55=s42*cp13+c42*sp13;
            float c55=c42*cp13-s42*sp13;
            float dx=(vCursor.x-.5)*vCursor.z;
            float dy=(vCursor.y-.5)*vCursor.z;
            float u=p.x*(totalWh.x<totalWh.y ? .52 : 1.);
            float bottomFade=totalWh.x<totalWh.y ? (1.-smoothstep(.68,.92,p.y)) : 1.;
            float sin6=sin(6.*u+dx)*cp21+cos(6.*u+dx)*sp21;
            float sin16=sin(16.*u)*c16+cos(16.*u)*s16;
            float cos11=cos(11.*u)*c34-sin(11.*u)*s34;
            float rH=max((totalWh.x<totalWh.y ? .26 : .34)+.10*cos11,.05);
            float s121=sin(p.x*121.)*c55+cos(p.x*121.)*s55;
            for(int j=0;j<2;++j){
                float fj=float(j);
                vec3 curCol=j==0 ? aCol : cCol;
                float cos10=cos(10.*u+fj)*cp13-sin(10.*u+fj)*sp13;
                float vY=(totalWh.x<totalWh.y ? .40 : .46)+(totalWh.x<totalWh.y ? .11 : .18)*sin6+.10*cos10+fj*(totalWh.x<totalWh.y ? .11 : .15)+.03*sin16+dy*.2;
                float hNorm=(p.y-(vY-rH))/(rH*1.28);
                if(hNorm>0. && hNorm<1.){
                    vec3 gCol;
                    float gA;
                    if(hNorm<.61){
                        float f=hNorm/.61;
                        gCol=mix(curCol,bCol,f);
                        gA=mix(0.,.333,f);
                    }else if(hNorm<.94){
                        float f=(hNorm-.61)/.33;
                        gCol=mix(bCol,curCol,f);
                        gA=mix(.333,1.,f);
                    }else{
                        gCol=curCol;
                        gA=max(0.,1.-(hNorm-.94)/.06);
                    }
                    float rayFreq=totalWh.x<totalWh.y ? 48. : 31.;
                    float sin31=sin(p.x*rayFreq+fj)*c32+cos(p.x*rayFreq+fj)*s32;
                    float nTex=.06*(.5+.5*sin(p.x*97.3+fj*2.1));
                    float stripe=q*(.26+.18*sin31+.14*s121*s121+nTex)*bottomFade;
                    float curA=clamp(gA*stripe*mS,0.,1.);
                    if(overlayMode){
                        if(isDark){
                            fxPremul=min(fxPremul+gCol*curA,vec3(1.));
                        }else{
                            fxPremul=gCol*curA+fxPremul*(1.-curA);
                        }
                        fxA=1.-(1.-fxA)*(1.-curA);
                    }else if(isDark){
                        bg=min(bg+gCol*curA,vec3(1.));
                    }else{
                        bg=mix(bg,gCol,curA);
                    }
                }
            }
        }else if(mode<5.5){
)glsl"
R"glsl(            // Orbit (5): tilted concentric orbital glow rings.
            vec2 oc=sidebar ? vec2(.50,.48) : vec2(.55,.52);
            vec2 dp=p-oc;
            vec2 rot=vec2(dp.x*.946+dp.y*.324,-dp.x*.324+dp.y*.946);
            float d=length(rot*vec2(1.,2.1));
            float ring=.5+.5*cos(d*26.-vPhase.z*1.6);
            float fall=exp(-d*d*2.0);
            float fog0=max(0.,1.-length((p-vec2(.20,.30))/vec2(.55,.55)));
            float fogA=clamp(fog0*fog0*.14*bgScale,0.,1.);
            float ringA=clamp(fall*(.16+.12*ring)*bgScale,0.,1.);
            vec3 orbCol=customTint ? mix(uCustomGradA.rgb,uCustomGradB.rgb,.28)
                : mix(accent.rgb,wCol,.28);
            if(overlayMode){
                fxPremul=vCol*fogA+fxPremul*(1.-fogA);
                fxA=1.-(1.-fxA)*(1.-fogA);
                fxPremul=orbCol*ringA+fxPremul*(1.-ringA);
                fxA=1.-(1.-fxA)*(1.-ringA);
            }else{
                bg=mix(bg,vCol,fogA);
                bg=mix(bg,orbCol,ringA);
            }
        }else if(mode<6.5){
            // Bokeh (6): exact palette + 2 soft fog glows.
            vec3 aCol=isDark ? vec3(1.,.5804,.4863)
                : (isGreen ? vec3(.8510,.5059,.3529) : vec3(.9020,.4941,.4000));
            vec3 bCol=isDark ? vec3(.5961,.5059,1.)
                : (isGreen ? vec3(.2039,.5961,.5412) : vec3(.4824,.4235,.8784));
            if(customTint){
                aCol=uCustomGradA.rgb;
                bCol=uCustomGradB.rgb;
            }
            if(!overlayMode){
                bg=isDark ? vec3(.1255,.0863,.2000)
                    : (isGreen ? vec3(.9333,.9765,.9608) : vec3(.9608,.9569,1.));
            }
            float q=isDark ? 1. : .64;
            float aspect=max(totalWh.x/max(totalWh.y,1.),.2);
            float f0=max(0.,1.-length((p-vec2(.18,.33))/vec2(.58,.58*aspect)));
            float f1=max(0.,1.-length((p-vec2(.84,.70))/vec2(.54,.54*aspect)));
            float mS=accent.a*mask;
            float f0A=clamp(f0*.19*q*mS,0.,1.);
            float f1A=clamp(f1*.16*q*mS,0.,1.);
            if(overlayMode){
                fxPremul=bCol*f0A+fxPremul*(1.-f0A);
                fxA=1.-(1.-fxA)*(1.-f0A);
                fxPremul=aCol*f1A+fxPremul*(1.-f1A);
                fxA=1.-(1.-fxA)*(1.-f1A);
            }else{
                bg=mix(bg,bCol,f0A);
                bg=mix(bg,aCol,f1A);
            }
        }else if(mode<7.5){
            // Contours (7): exact palette + 2 soft fog glows (coarse fragment grid removed).
            vec3 aCol=isDark ? vec3(.1569,.8235,.7412)
                : (isGreen ? vec3(.0471,.5412,.4510) : vec3(.0784,.4902,.5882));
            vec3 bCol=isDark ? vec3(.5176,.8039,.8510)
                : (isGreen ? vec3(.2980,.6471,.7216) : vec3(.3608,.5569,.7686));
            if(customTint){
                aCol=uCustomGradA.rgb;
                bCol=uCustomGradB.rgb;
            }
            if(!overlayMode){
                bg=isDark ? vec3(.0235,.1451,.1804)
                    : (isGreen ? vec3(.9176,.9647,.9490) : vec3(.9373,.9686,.9804));
            }
            float q=isDark ? 1. : .64;
            float aspect=max(totalWh.x/max(totalWh.y,1.),.2);
            float f0=max(0.,1.-length((p-vec2(.18,.33))/vec2(.58,.58*aspect)));
            float f1=max(0.,1.-length((p-vec2(.84,.70))/vec2(.54,.54*aspect)));
            float mS=accent.a*mask;
            float f0A=clamp(f0*.19*q*mS,0.,1.);
            float f1A=clamp(f1*.16*q*mS,0.,1.);
            if(overlayMode){
                fxPremul=bCol*f0A+fxPremul*(1.-f0A);
                fxA=1.-(1.-fxA)*(1.-f0A);
                fxPremul=aCol*f1A+fxPremul*(1.-f1A);
                fxA=1.-(1.-fxA)*(1.-f1A);
            }else{
                bg=mix(bg,bCol,f0A);
                bg=mix(bg,aCol,f1A);
            }
        }else{
            // Custom (8): .cohatheme gradient + optional WebP background texture.
            bg=uCustomBg.rgb;
            if(uCustomGradA.a>.001){
                float ca=cos(uCustomGradB.w),sa=sin(uCustomGradB.w);
                float g=clamp(.5+(p.x-.5)*ca+(p.y-.5)*sa,0.,1.);
                vec3 gradCol=mix(uCustomGradA.rgb,uCustomGradB.rgb,g);
                bg=mix(bg,gradCol,uCustomGradA.a);
            }
            if(uStyle.w>.5){
                float canvasAspect=max(uOrigin.z,1.)/max(uOrigin.w,1.);
                float texAspect=max(uCustomBg.w,.01);
                vec2 uv=p;
                if(canvasAspect>texAspect){
                    float s=texAspect/canvasAspect;
                    uv.y=(p.y-.5)*s+.5;
                }else{
                    float s=canvasAspect/texAspect;
                    uv.x=(p.x-.5)*s+.5;
                }
                vec4 texel=texture2D(uBgTex,clamp(uv,0.,1.));
                bg=mix(bg,texel.rgb,texel.a*uCustomFxColor.a);
            }
        }
        if(overlayMode){
            result=vec4(min(fxPremul,vec3(1.))*coverage,clamp(fxA,0.,1.)*coverage);
            return;
        }
        result=vec4(bg*coverage,coverage);
        return;
    }
    vec3 color=mode>7.5 ? uCustomFxColor.rgb : accent.rgb;
    vec3 vCol=violetPartner(base.a);
    vec3 wCol=warmPartner(base.a);
    float alpha=coord.w*(mode>2.5 ? accent.a*mask : strength);
    float flareBoost=0.;
    if(k<1.5){
        if(mode<2.5){
            float hw=vPhase.x;
            float pad=hw+.75;
            float distPx=abs(local.y)*pad;
            float lineCov=1.-smoothstep(max(0.,hw-.45),hw+.55,distPx);
            alpha*=(isDark ? 1.18 : 1.)*lineCov;
            if(vTint>.5){
                if(p.x<.32)color=mix(accent.rgb,nebB,clamp(p.x/.32,0.,1.));
                else if(p.x<.62)color=mix(nebB,accent.rgb,(p.x-.32)/.30);
                else color=mix(accent.rgb,nebB,clamp((p.x-.62)/.38,0.,1.));
            }else{
                if(p.x<.28){color=accent.rgb;alpha=0.;}
                else if(p.x<.56){color=nebB;alpha*=smoothstep(.28,.56,p.x);}
                else if(p.x<.80){color=mix(nebB,accent.rgb,(p.x-.56)/.24);}
                else{color=accent.rgb;alpha*=1.-smoothstep(.80,1.,p.x);}
            }
        }else if(mode<3.5){
            alpha=0.;
        }else if(mode<4.5){
            alpha=0.;
        }else if(mode<5.5){
            alpha*=pow(max(0.,1.-abs(local.y)),.72);
            color=vTint>.85 ? wCol : mix(accent.rgb,skyCol,.35);
        }else if(mode<6.5){
            alpha=0.;
        }else if(mode<7.5){
            vec3 aCol=isDark ? vec3(.1569,.8235,.7412)
                : (isGreen ? vec3(.0471,.5412,.4510) : vec3(.0784,.4902,.5882));
            vec3 bCol=isDark ? vec3(.5176,.8039,.8510)
                : (isGreen ? vec3(.2980,.6471,.7216) : vec3(.3608,.5569,.7686));
            vec3 cCol=isDark ? vec3(.9686,.7922,.5176)
                : (isGreen ? vec3(.7882,.5490,.1804) : vec3(.7882,.5255,.1961));
            float q=isDark ? 1. : .64;
            float hw=vPhase.x;
            float pad=hw+.75;
            float distPx=abs(local.y)*pad;
            float lineCov=1.-smoothstep(max(0.,hw-.40),hw+.55,distPx);
            bool major=mod(floor(vTint+.5),11.)<.5;
            color=major ? cCol : (vTint<32.5 ? aCol : bCol);
            alpha*=q*lineCov;
        }else{
            alpha*=pow(max(0.,1.-abs(local.y)),.72);
        }
    }else if(k<2.5){
        float d=length(local);
)glsl"
R"glsl(        if(mode<2.5){
            float edge=clamp(vPhase.x,.15,.95);
            alpha*=(isDark ? 1.18 : 1.)*(1.-smoothstep(max(0.,edge-.45),min(1.,edge+.45),d));
            color=(isDark && vTint<.45) ? vec3(.878,.980,1.)
                : (vTint<.5 ? accent.rgb : nebB);
        }else if(mode<3.5){
            vec3 c0=isDark ? vec3(.5686,.8353,1.)
                : (isGreen ? vec3(.0314,.4980,.3961) : vec3(.0353,.4118,.8549));
            vec3 c1=isDark ? vec3(.6902,.5647,1.)
                : (isGreen ? vec3(.2235,.5333,.7765) : vec3(.3647,.3882,.8627));
            vec3 c2=isDark ? vec3(1.,.8353,.6196)
                : (isGreen ? vec3(.5882,.6784,.7098) : vec3(.6235,.6000,.7686));
            vec3 c3=isDark ? vec3(.8706,1.,1.)
                : (isGreen ? vec3(.0980,.5137,.3804) : vec3(.0353,.5569,.7961));
            vec3 pCol=vTint<.078 ? c2 : (vTint<.28 ? c1 : (vTint<.76 ? c0 : c3));
            alpha*=(isDark ? .93 : .73);
            if(!isDark){
                float trFade=smoothstep(.56,.62,p.x)*(1.-smoothstep(.32,.38,p.y));
                alpha*=mix(1.,.78,trFade);
            }
            if(vPhase.x>.5){
                color=sparkGrad(pCol,d);
                alpha*=sparkAlpha(d)*((!isDark && vTint<.078) ? .62 : 1.);
            }else{
                float edge=clamp(vPhase.z,.15,.95);
                color=pCol;
                alpha*=1.-smoothstep(max(0.,edge-.45),min(1.,edge+.45),d);
            }
        }else if(mode<4.5){
            vec3 aCol=isDark ? vec3(1.)
                : (isGreen ? vec3(0.,.5765,.4588) : vec3(.0980,.4902,.8667));
            float box=max(abs(local.x),abs(local.y));
            alpha*=1.-smoothstep(.55,1.,box);
            color=aCol;
        }else if(mode<5.5){
            alpha*=1.-smoothstep(.16,1.,d);
            color=vTint<.33 ? wCol : mix(accent.rgb,skyCol,.5);
        }else if(mode<6.5){
            vec3 aCol=isDark ? vec3(1.,.5804,.4863)
                : (isGreen ? vec3(.8510,.5059,.3529) : vec3(.9020,.4941,.4000));
            vec3 bCol=isDark ? vec3(.5961,.5059,1.)
                : (isGreen ? vec3(.2039,.5961,.5412) : vec3(.4824,.4235,.8784));
            vec3 cCol=isDark ? vec3(.3373,.8314,.9608)
                : (isGreen ? vec3(.2667,.5647,.8471) : vec3(.2196,.5961,.9020));
            color=vTint<.5 ? aCol : (vTint<1.5 ? bCol : cCol);
            float q=isDark ? 1. : .64;
            float dOut=d;
            float dOrb=dOut*2.4;
            float fogA=max(0.,1.-dOut)*.26*q*accent.a*mask;
            float orbA=0.;
            if(dOrb<.85)orbA=mix(.133,.400,dOrb/.85);
            else if(dOrb<.96)orbA=mix(.400,.733,(dOrb-.85)/.11);
            else if(dOrb<1.)orbA=mix(.733,0.,(dOrb-.96)/.04);
            orbA*=alpha*q;
            alpha=clamp(orbA+fogA*(1.-orbA),0.,1.);
        }else if(mode<7.5){
            alpha=0.;
        }else{
            alpha*=1.-smoothstep(.16,1.,d);
            color=mix(uCustomFxColor.rgb,vec3(1.),uCustomFx.z*.25);
        }
    }else{
        float d=length(local);
        if(mode<2.5){
            vec2 q=local*1.6;
            float dq=length(q);
            float outerG=clamp(max(0.,1.-dq/1.6)*.34,0.,1.);
            float innerG=clamp(max(0.,1.-dq/.56)*.61,0.,1.);
            float eX=abs(q.x)/.80+abs(q.y)/.068;
            float eY=abs(q.y)+abs(q.x)/(.80*.068);
            float starMask=clamp(max(1.-smoothstep(.92,1.06,eX),
                                     1.-smoothstep(.92,1.06,eY)),0.,1.);
            float pin=1.-smoothstep(.07,.115,dq);
            vec3 pm=accent.rgb*outerG;
            float pa=outerG;
            pm=nebB*innerG+pm*(1.-innerG);
            pa=innerG+pa*(1.-innerG);
            float sa=starMask*.84;
            vec3 sCol=isDark ? vec3(.929,1.,1.) : accent.rgb;
            pm=sCol*sa+pm*(1.-sa);
            pa=sa+pa*(1.-sa);
            pm=vec3(1.)*pin+pm*(1.-pin);
            pa=pin+pa*(1.-pin);
            color=pa>.0001 ? (pm/pa) : vec3(1.);
            alpha=clamp(pa*alpha*(isDark ? 1.18 : 1.),0.,1.);
        }else if(mode<3.5){
            vec3 c0=isDark ? vec3(.5686,.8353,1.)
                : (isGreen ? vec3(.0314,.4980,.3961) : vec3(.0353,.4118,.8549));
            vec3 c1=isDark ? vec3(.6902,.5647,1.)
                : (isGreen ? vec3(.2235,.5333,.7765) : vec3(.3647,.3882,.8627));
            vec3 c2=isDark ? vec3(1.,.8353,.6196)
                : (isGreen ? vec3(.5882,.6784,.7098) : vec3(.6235,.6000,.7686));
            vec3 sCol=vTint<.5 ? c0 : (vTint<1.5 ? c1 : c2);
            vec2 q=local*1.8;
            float dq=length(q);
            float mistA=max(0.,1.-length(q/vec2(1.8,1.25)))*(isDark ? .31 : .16);
            float spA=sparkAlpha(dq);
            vec3 spCol=sparkGrad(sCol,dq);
            float eH=abs(q.y)/.028+abs(q.x)/.64;
            float eV=abs(q.x)/.028+abs(q.y)/.96;
            float rayA=clamp(max(1.-smoothstep(.85,1.05,eH),
                                 1.-smoothstep(.85,1.05,eV)),0.,1.)*.867;
            float sGain=isDark ? .98 : .84;
            float sa=clamp(spA*sGain,0.,1.);
            float ra=clamp(rayA*sGain,0.,1.);
            vec3 pm=sCol*mistA;
            float pa=mistA;
            pm=spCol*sa+pm*(1.-sa);
            pa=sa+pa*(1.-sa);
            pm=vec3(1.)*ra+pm*(1.-ra);
            pa=ra+pa*(1.-ra);
            color=pa>.0001 ? (pm/pa) : vec3(1.);
            float c2Fade=(!isDark && vTint>=1.5) ? .62 : 1.;
            alpha=clamp(pa*accent.a*mask*c2Fade,0.,1.);
        }else if(mode>3.5 && mode<4.5){
            alpha=0.;
        }else if(mode>5.5 && mode<7.5){
            alpha=0.;
        }else{
            float ray=max(0.,1.-min(abs(local.x),abs(local.y))*26.)*(1.-smoothstep(0.,.55,d));
            float core=max(0.,1.-d);
            float halo=core*core*.58;
            float pin=1.-smoothstep(.05,.14,d);
            vec3 starCol=mix(accent.rgb,skyCol,.5);
            alpha*=clamp(halo+ray*.95+pin,0.,1.);
            color=mix(starCol,vec3(1.),clamp(pin+ray*(.55+.35*base.a),0.,1.));
        }
    }
    result=emitLayer(color,alpha,coverage,mode,flareBoost);
}
)glsl";
inline constexpr char customQuadVertexShader[]=R"glsl(
#ifdef GL_ES
precision highp float;
#define SHARED mediump
#else
#define SHARED
#endif
#if __VERSION__ >= 130
#define attribute in
#define varying out
#endif
attribute vec4 data;
attribute vec2 corner;
uniform SHARED vec4 uLocalSize; // logicalW, logicalH, dpr, 0
uniform SHARED vec4 uOrigin;    // offsetX, offsetY, totalW, totalH
varying SHARED vec2 vUv;
void main(){
    vec2 wh=max(uLocalSize.xy,vec2(1.));
    vec2 totalWh=(uOrigin.z>.5 && uOrigin.w>.5) ? uOrigin.zw : wh;
    vec2 posLocal=.5+.5*corner;
    vUv=(uOrigin.xy+posLocal*wh)/totalWh;
    gl_Position=vec4(posLocal.x*2.-1.,1.-posLocal.y*2.,0.,1.);
}
)glsl";
inline constexpr char customQuadFragmentShader[]=R"glsl(
#ifdef GL_ES
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
#define SHARED mediump
#else
#define SHARED
#endif
#if __VERSION__ >= 130
#define varying in
out vec4 result;
#define texture2D texture
#else
#define result gl_FragColor
#endif
varying SHARED vec2 vUv;
uniform vec4 uLayerKind;  // kind (0=solid,1=grad,2=image,3=ribbon,4=path), opacity, texAspect, stopCount
uniform SHARED vec4 uOrigin;     // offsetX, offsetY, totalW, totalH
uniform vec2 uViewport;   // fbW, fbH in physical px
uniform vec4 uCornerClip; // tl, tr, br, bl in physical px
uniform vec4 uTime;       // timeSec, speed, size, glow
uniform vec4 uColorStart; // r, g, b, opacity
uniform vec4 uColorEnd;   // r, g, b, angleRad
uniform vec4 uStops[6];   // r, g, b, normalized pos (0..1), excluding endpoints
uniform vec4 uTransform;  // scale, offsetX, offsetY, blurAmount
uniform vec4 uLayerFx;    // spread, density, reaction, radius
uniform vec4 uBezier01;   // p0.x, p0.y, p1.x, p1.y
uniform vec4 uBezier23;   // p2.x, p2.y, p3.x, p3.y
uniform vec4 uTrail[24];
uniform sampler2D uBgTex;
float cornerCov(vec2 edge,float r){
    if(r<=0. || edge.x>=r || edge.y>=r)return 1.;
    return 1.-smoothstep(r-.5,r+.5,length(vec2(r)-edge));
}
vec2 evalBezier(float t){
    float u=1.-t;
    vec2 p0=uBezier01.xy;
    vec2 p1=uBezier01.zw;
    vec2 p2=uBezier23.xy;
    vec2 p3=uBezier23.zw;
    return u*u*u*p0+3.*u*u*t*p1+3.*u*t*t*p2+t*t*t*p3;
}
void main(){
    float coverage=1.;
    if(uCornerClip.x+uCornerClip.y+uCornerClip.z+uCornerClip.w>0.){
        vec2 fc=gl_FragCoord.xy;
        coverage=min(
            min(cornerCov(vec2(fc.x,uViewport.y-fc.y),uCornerClip.x),
                cornerCov(vec2(uViewport.x-fc.x,uViewport.y-fc.y),uCornerClip.y)),
            min(cornerCov(vec2(uViewport.x-fc.x,fc.y),uCornerClip.z),
                cornerCov(vec2(fc.x,fc.y),uCornerClip.w)));
        if(coverage<=0.){
            result=vec4(0.);
            return;
        }
    }
    vec2 p=vUv;
    vec2 res=max(uOrigin.zw,vec2(1.));
    float kind=uLayerKind.x;
    if(kind<.5){
        result=vec4(uColorStart.rgb*coverage,coverage);
        return;
    }
    if(kind<1.5){
        float ca=cos(uColorEnd.w);
        float sa=sin(uColorEnd.w);
        vec2 centered=(p-uTransform.yz)/max(uTransform.x,.05);
        float g=clamp(.5+centered.x*ca+centered.y*sa,0.,1.);
        vec3 col=uColorStart.rgb;
        float leftAt=0.;
        float sc=uLayerKind.w;
        for(int i=0;i<6;++i){
            if(float(i)<sc-.5){
                vec4 st=uStops[i];
                col=mix(col,st.rgb,clamp((g-leftAt)/max(st.a-leftAt,.001),0.,1.));
                leftAt=st.a;
            }
        }
        col=mix(col,uColorEnd.rgb,clamp((g-leftAt)/max(1.-leftAt,.001),0.,1.));
        float a=clamp(uColorStart.a,0.,1.)*coverage;
        result=vec4(col*a,a);
        return;
    }
    if(kind<2.5){
        float canvasAspect=res.x/res.y;
        float texAspect=max(uLayerKind.z,.01);
        vec2 uv=(p-uTransform.yz)/max(uTransform.x,.05)+.5;
        if(canvasAspect>texAspect){
            float s=texAspect/canvasAspect;
            uv.y=(uv.y-.5)*s+.5;
        }else{
            float s=canvasAspect/texAspect;
            uv.x=(uv.x-.5)*s+.5;
        }
        uv=clamp(uv,0.,1.);
        float blurPx=uTransform.w;
        vec4 texCol=texture2D(uBgTex,uv);
        if(blurPx>.25){
            vec2 stepUv=(blurPx*.45)/res;
            vec4 acc=texCol*.20;
            acc+=texture2D(uBgTex,clamp(uv+vec2(stepUv.x,0.),0.,1.))*.12;
            acc+=texture2D(uBgTex,clamp(uv-vec2(stepUv.x,0.),0.,1.))*.12;
            acc+=texture2D(uBgTex,clamp(uv+vec2(0.,stepUv.y),0.,1.))*.12;
            acc+=texture2D(uBgTex,clamp(uv-vec2(0.,stepUv.y),0.,1.))*.12;
            acc+=texture2D(uBgTex,clamp(uv+stepUv,0.,1.))*.08;
            acc+=texture2D(uBgTex,clamp(uv-stepUv,0.,1.))*.08;
            acc+=texture2D(uBgTex,clamp(uv+vec2(stepUv.x,-stepUv.y),0.,1.))*.08;
            acc+=texture2D(uBgTex,clamp(uv+vec2(-stepUv.x,stepUv.y),0.,1.))*.08;
            texCol=acc;
        }
        float a=clamp(texCol.a*uColorStart.a,0.,1.)*coverage;
        result=vec4(texCol.rgb*a,a);
        return;
    }
    if(kind<3.5){
        float t=uTime.x*max(uTime.y,.05)*.7;
        float wake=0.;
        float pushY=0.;
        if(uLayerFx.z>.5){
            float attract=(uLayerFx.z>1.5 && uLayerFx.z<2.5) ? -1. : 1.;
            float reach=max(uLayerFx.w,24.);
            float wSumPush=0.;
            float wSum=0.;
            float maxW=0.;
            for(int i=0;i<24;++i){
                vec4 tp=uTrail[i];
                if(tp.w>.002){
                    vec2 d=(p-tp.xy)*res;
                    float dist=length(d);
                    if(dist<reach){
                        float f=(1.-smoothstep(0.,reach,dist))*tp.w;
                        float dy=d.y/max(dist,1.);
                        float wt=f*f+.0001;
                        wSumPush+=dy*wt;
                        wSum+=wt;
                        maxW=max(maxW,f);
                    }
                }
            }
            if(wSum>0.){
                wake=maxW;
                pushY=(wSumPush/wSum)*maxW*.065*attract;
            }
        }
        float bands=3.+clamp(uLayerFx.y,.25,4.)*2.;
        float alphaAcc=0.;
        vec3 colAcc=vec3(0.);
        for(int b=0;b<5;++b){
            float fb=float(b);
            if(fb<bands){
                float phase=fb*1.15;
                float spread=max(uLayerFx.x,.05)*.24;
                float waveY=uTransform.z+(fb-2.)*spread*.45
                    +.09*sin(p.x*(4.2+fb*.7)/max(uTransform.x,.2)+t+phase)
                    +.04*cos(p.x*8.1-t*.7+phase)+pushY;
                float distY=abs(p.y-waveY);
                float thickness=(.012+.004*uTime.z)*(1.+wake*.6);
                float bandAlpha=exp(-(distY*distY)/max(thickness*thickness,.00002));
                vec3 c=mix(uColorStart.rgb,uColorEnd.rgb,clamp(fb/max(bands-1.,1.)*.7+p.x*.3,0.,1.));
                colAcc+=c*bandAlpha;
                alphaAcc+=bandAlpha*.45;
            }
        }
        float glow=1.+uTime.w*.6+wake*.7;
        vec3 finalCol=clamp(colAcc*glow/max(alphaAcc,.001),0.,1.);
        float a=clamp(alphaAcc,0.,1.)*clamp(uColorStart.a,0.,1.)*coverage;
        result=vec4(finalCol*a,a);
        return;
    }
    // kind == 4: Cubic Bezier Path layer
    float minDist=9999.;
    float bestT=0.;
    vec2 prevPt=evalBezier(0.);
    for(int i=1;i<=32;++i){
        float ft=float(i)/32.;
        vec2 curPt=evalBezier(ft);
        vec2 pa=p-prevPt;
        vec2 ba=curPt-prevPt;
        float h=clamp(dot(pa,ba)/max(dot(ba,ba),.000001),0.,1.);
        float d=length((pa-ba*h)*res);
        if(d<minDist){
            minDist=d;
            bestT=mix(float(i-1)/32.,ft,h);
        }
        prevPt=curPt;
    }
    float wakePath=0.;
    if(uLayerFx.z>.5){
        float reach=max(uLayerFx.w,24.);
        for(int i=0;i<24;++i){
            vec4 tp=uTrail[i];
            if(tp.w>.002){
                float dist=length((p-tp.xy)*res);
                if(dist<reach){
                    wakePath=max(wakePath,(1.-smoothstep(0.,reach,dist))*tp.w);
                }
            }
        }
    }
    float widthPx=max(1.5,uTime.z*1.8)*(1.+wakePath*.5);
    float core=1.-smoothstep(widthPx*.4,widthPx*1.6,minDist);
    float halo=exp(-minDist/max(widthPx*(1.8+uTime.w*2.4),1.))*(.45+.35*uTime.w);
    float pulsePos=fract(uTime.x*max(uTime.y,.05)*.25);
    float dp=min(abs(bestT-pulsePos),1.-abs(bestT-pulsePos))*6.5;
    float pulse=exp(-dp*dp);
    vec3 pathCol=mix(uColorStart.rgb,uColorEnd.rgb,bestT);
    pathCol=mix(pathCol,vec3(1.),clamp(pulse*.65+wakePath*.35,0.,1.));
    float outA=clamp((core+halo*(.65+pulse*.5))*uColorStart.a,0.,1.)*coverage;
    result=vec4(pathCol*outA,outA);
}
)glsl";
inline constexpr char customParticleVertexShader[]=R"glsl(
#ifdef GL_ES
precision highp float;
#define SHARED mediump
#else
#define SHARED
#endif
#if __VERSION__ >= 130
#define attribute in
#define varying out
#endif
attribute vec4 data;
attribute vec2 corner;
uniform SHARED vec4 uLocalSize; // logicalW, logicalH, dpr, 0
uniform SHARED vec4 uOrigin;    // offsetX, offsetY, totalW, totalH
uniform vec4 uTime;             // timeSec, speed, size, glow
uniform SHARED vec4 uParamsA;   // spread, density, scale, reachScale
uniform SHARED vec4 uParamsB;   // offsetX, offsetY, motionId, shapeId
uniform SHARED vec4 uReact;     // reactionId, radius, strength, pointerInfluence
uniform SHARED vec4 uBezier01;  // p0.x, p0.y, p1.x, p1.y
uniform SHARED vec4 uBezier23;  // p2.x, p2.y, p3.x, p3.y
uniform SHARED vec4 uTrail[24];
varying SHARED vec2 vCorner;
varying SHARED float vSeed;
varying SHARED float vAlpha;
varying SHARED float vWake;
varying SHARED float vGlow;
vec2 evalBezier(float t){
    float u=1.-t;
    vec2 p0=uBezier01.xy;
    vec2 p1=uBezier01.zw;
    vec2 p2=uBezier23.xy;
    vec2 p3=uBezier23.zw;
    return u*u*u*p0+3.*u*u*t*p1+3.*u*t*t*p2+t*t*t*p3;
}
vec2 evalBezierTangent(float t){
    float u=1.-t;
    vec2 p0=uBezier01.xy;
    vec2 p1=uBezier01.zw;
    vec2 p2=uBezier23.xy;
    vec2 p3=uBezier23.zw;
    vec2 d=3.*u*u*(p1-p0)+6.*u*t*(p2-p1)+3.*t*t*(p3-p2);
    float l=length(d);
    return l>.00001 ? d/l : vec2(1.,0.);
}
void main(){
    vec2 wh=max(uLocalSize.xy,vec2(1.));
    vec2 totalWh=(uOrigin.z>.5 && uOrigin.w>.5) ? uOrigin.zw : wh;
    float s=data.w;
    float s1=fract(s*7.31+data.y*3.17);
    float spd=max(uTime.y,.02);
    float t=uTime.x*spd;
    float glow=uTime.w;
    float spread=max(uParamsA.x,.02);
    float density=uParamsA.y;
    float sc=max(uParamsA.z,.05);
    float reachScale=max(uParamsA.w,.25);
    vec2 center=uParamsB.xy;
    float motion=uParamsB.z;
    float shape=uParamsB.w;
    vec2 pos=data.yz;
    vec2 velPx=vec2(.55*totalWh.x,1.40*totalWh.y);
    float heading=0.;
    float alpha=.35+.65*s;
    if(motion<.5){
        pos=vec2(
            fract(data.y+.018*t*(.3+s)+.02*sin(t*.7+s*19.)),
            fract(data.z+.024*cos(t*.55+data.y*13.)-.008*t*(.4+s)));
        pos=center+(pos-.5)*sc;
        alpha*=.8+.2*sin(t*1.4+s*25.);
    }else if(motion<1.5){
        // Match cohavora-room.html meteor trajectory: top-right -> bottom-left (-0.55, +1.40).
        float effW=min(totalWh.x,totalWh.y*2.4);
        float xSpan=.55*effW/max(totalWh.x,1.);
        bool narrowBand=totalWh.y<140.;
        float pRate=.28*(.45+.55*s1);
        float v=fract(data.z+t*pRate);
        float x=fract(data.y-v*xSpan+100.);
        float y=narrowBand ? (v*1.16-.08) : (v*1.4-.2);
        pos=center+(vec2(x,y)-.5)*sc;
        velPx=vec2(-.55*effW,1.40*totalWh.y);
        alpha*=(.45+.55*s)*smoothstep(0.,.06,v)*(1.-smoothstep(.90,1.,v));
        if(narrowBand)alpha=min(1.,alpha*1.45);
    }else if(motion<2.5){
        float fall=fract(data.z+t*(.045+.065*s));
        float sway=sin(t*(1.2+s)+data.y*17.)*(.018+.025*spread);
        pos=vec2(fract(data.y+sway),fall);
        pos=center+(pos-.5)*sc;
        heading=t*(.35+.45*s)+s*6.28318;
    }else if(motion<3.5){
        float arm=floor(fract(s*11.3)*3.);
        float rad=(.04+.44*pow(max(data.z,.0001),.75))*(.65+spread*.8)*sc;
        float spin=t*(.28/(.18+rad));
        float ang=arm*2.094395+rad*(4.2+density)+(data.y-.5)*(.45+spread)-spin;
        pos=center+vec2(cos(ang)*rad,sin(ang)*rad*.64);
        velPx=vec2(sin(ang),-cos(ang)*.64)*totalWh;
        heading=ang+1.570796;
    }else{
        float bt=fract(data.y+t*(.06+.12*s));
        vec2 pt=evalBezier(bt);
        vec2 tang=evalBezierTangent(bt);
        vec2 norm=vec2(-tang.y,tang.x);
        float jitter=(data.z-.5)*spread*.28*(.4+.6*sin(t+s*15.));
        pos=pt+norm*jitter;
        velPx=tang*totalWh;
        heading=atan(tang.y,tang.x);
    }
    float wake=0.;
    float reaction=uReact.x;
    if(reaction>.5){
        float str=max(uReact.z,0.);
        float reach=max(uReact.y*reachScale,12.);
        vec2 wSumDisp=vec2(0.);
        float wSum=0.;
        float maxW=0.;
        vec2 latestPt=vec2(.5);
        float latestAge=9999.;
        float latestW=0.;
        for(int i=0;i<24;++i){
            vec4 tp=uTrail[i];
            if(tp.w>.002){
                if(tp.z<latestAge){
                    latestAge=tp.z;
                    latestPt=tp.xy;
                    latestW=tp.w;
                }
                vec2 deltaPx=(pos-tp.xy)*totalWh;
                float dist=length(deltaPx);
                if(dist<reach){
                    float q=dist/reach;
                    float omq=1.-q;
                    float e=tp.w*omq;
                    vec2 dir=dist>.5 ? deltaPx/dist : vec2(cos(s*6.28318),sin(s*6.28318));
                    vec2 dispI=vec2(0.);
                    if(reaction<1.5){
                        dispI=dir*(reach*.56*str*omq);
                    }else if(reaction<2.5){
                        dispI=-deltaPx*(min(1.45*str,1.35)*omq);
                    }else{
                        dispI=-deltaPx*(min(str,1.)*omq);
                    }
                    float wt=e*e+.0001;
                    wSumDisp+=dispI*wt;
                    wSum+=wt;
                    maxW=max(maxW,e);
                }
            }
        }
        vec2 disp=vec2(0.);
        if(wSum>0.){
            disp=(wSumDisp/wSum)*maxW;
            wake=maxW;
        }
        if(reaction>2.5 && latestW>.002){
            disp+=(latestPt-.5)*totalWh*(str*(.32+s1*.48)*latestW);
            wake=max(wake,latestW*.5);
        }
        pos+=disp/totalWh;
    }
    float baseRadius=max(uTime.z,.5)*(.45+1.15*s*s);
    if(shape>2.5){
        float vLen=length(velPx);
        vec2 dir=vLen>.0001 ? velPx/vLen : vec2(-.365,.931);
        vec2 perp=vec2(-dir.y,dir.x);
        bool narrowBand=totalWh.y<140.;
        float halfLen=narrowBand ? clamp(baseRadius*(6.5+5.5*s1),16.,totalWh.y*.45) : baseRadius*(7.+6.*s1);
        float halfW=narrowBand ? max(2.4,baseRadius*1.8) : max(2.2,baseRadius*1.65);
        vec2 pxOff=dir*(corner.x*halfLen)+perp*(corner.y*halfW);
        pos+=pxOff/totalWh;
    }else{
        float r=baseRadius;
        if(shape<.5){
            r=baseRadius*(1.8+glow*1.4);
        }else if(shape<1.5){
            r=baseRadius*(2.2+glow*1.5);
        }else{
            r=baseRadius*1.55;
        }
        r*=(1.+.28*wake);
        vec2 scCorner=corner*r;
        if(shape>1.5){
            float cH=cos(heading),sH=sin(heading);
            scCorner=vec2(scCorner.x*cH-scCorner.y*sH,scCorner.x*sH+scCorner.y*cH);
        }
        pos+=scCorner/totalWh;
    }
    vec2 posLocal=(pos*totalWh-uOrigin.xy)/wh;
    vCorner=corner;
    vSeed=s;
    vAlpha=alpha*(1.+.75*wake);
    vWake=wake;
    vGlow=glow;
    gl_Position=vec4(posLocal.x*2.-1.,1.-posLocal.y*2.,0.,1.);
}
)glsl";
inline constexpr char customParticleFragmentShader[]=R"glsl(
#ifdef GL_ES
#ifdef GL_FRAGMENT_PRECISION_HIGH
precision highp float;
#else
precision mediump float;
#endif
#define SHARED mediump
#else
#define SHARED
#endif
#if __VERSION__ >= 130
#define varying in
out vec4 result;
#else
#define result gl_FragColor
#endif
varying SHARED vec2 vCorner;
varying SHARED float vSeed;
varying SHARED float vAlpha;
varying SHARED float vWake;
varying SHARED float vGlow;
uniform vec2 uViewport;   // fbW, fbH in physical px
uniform vec4 uCornerClip; // tl, tr, br, bl in physical px
uniform vec4 uColorStart; // r, g, b, opacity
uniform vec4 uColorEnd;   // r, g, b, shapeId
float cornerCov(vec2 edge,float r){
    if(r<=0. || edge.x>=r || edge.y>=r)return 1.;
    return 1.-smoothstep(r-.5,r+.5,length(vec2(r)-edge));
}
void main(){
    float coverage=1.;
    if(uCornerClip.x+uCornerClip.y+uCornerClip.z+uCornerClip.w>0.){
        vec2 fc=gl_FragCoord.xy;
        coverage=min(
            min(cornerCov(vec2(fc.x,uViewport.y-fc.y),uCornerClip.x),
                cornerCov(vec2(uViewport.x-fc.x,uViewport.y-fc.y),uCornerClip.y)),
            min(cornerCov(vec2(uViewport.x-fc.x,fc.y),uCornerClip.z),
                cornerCov(vec2(fc.x,fc.y),uCornerClip.w)));
        if(coverage<=0.)discard;
    }
    float shape=uColorEnd.w;
    vec2 q=vCorner;
    float d=length(q);
    float glow=vGlow;
    vec3 baseCol=mix(uColorStart.rgb,uColorEnd.rgb,vSeed);
    vec3 glowCol=baseCol;
    float mask=0.;
    if(shape<.5){
        float halo=exp(-d*d*4.2)*(.38+.42*glow)*(1.-smoothstep(.72,1.,d));
        float core=1.-smoothstep(.08,.28,d);
        float pin=1.-smoothstep(0.,.12,d);
        mask=clamp(halo+core*.90+pin*.85,0.,1.);
        glowCol=mix(baseCol,vec3(1.),clamp(pin*.92+core*.28+vWake*.40,0.,1.));
    }else if(shape<1.5){
        float halo=exp(-d*d*4.5)*(.32+.38*glow)*(1.-smoothstep(.75,1.,d));
        float rays=max(0.,1.-min(abs(q.x),abs(q.y))*14.)*(1.-smoothstep(0.,.96,d));
        float diag=max(0.,1.-min(abs(q.x+q.y),abs(q.x-q.y))*20.)*(1.-smoothstep(0.,.52,d));
        float pin=1.-smoothstep(0.,.13,d);
        mask=clamp(halo+rays*.92+diag*.45+pin*.90,0.,1.);
        glowCol=mix(baseCol,vec3(1.),clamp(pin*.95+rays*.32+vWake*.40,0.,1.));
    }else if(shape<2.5){
        float a=(abs(q.x)+abs(q.y)>.001) ? atan(q.y,q.x) : 0.;
        float sector=abs(mod(abs(a)+.5235988,1.0471976)-.5235988);
        float rd=d*cos(sector);
        float sd=d*sin(sector);
        float stem=(1.-smoothstep(.035,.075,sd))*(1.-smoothstep(.76,.94,rd));
        float br1=(1.-smoothstep(.028,.062,abs(rd-.44-sd*.58)))*smoothstep(0.,.03,sd)*(1.-smoothstep(.22,.34,sd));
        float br2=(1.-smoothstep(.024,.055,abs(rd-.62-sd*.58)))*smoothstep(0.,.025,sd)*(1.-smoothstep(.12,.22,sd));
        float center=1.-smoothstep(.08,.22,d);
        float frost=exp(-d*d*6.)*(.30+.25*glow)*(1.-smoothstep(.72,1.,d));
        mask=clamp(stem*.95+br1*.80+br2*.65+center*.75+frost,0.,1.);
        glowCol=mix(baseCol,vec3(1.),clamp(center*.65+stem*.28+vWake*.35,0.,1.));
    }else{
        float tAlong=smoothstep(-1.,.78,q.x);
        float tailFade=pow(max(tAlong,.0001),1.75)*(1.-smoothstep(.78,.92,q.x));
        float tailCore=exp(-abs(q.y)*(8.5+(1.-tAlong)*10.));
        float tailAura=.36*exp(-abs(q.y)*3.6);
        float hd=length(vec2((q.x-.78)*6.2,q.y*1.15));
        float headCore=1.-smoothstep(0.,.30,hd);
        float headAura=exp(-hd*hd*2.8)*(.55+.35*glow);
        mask=clamp((tailCore+tailAura)*tailFade*.88+headCore+headAura*.72,0.,1.);
        vec3 tailCol=mix(baseCol,vec3(1.),clamp(tAlong*.28+glow*.15,0.,.6));
        glowCol=mix(tailCol,vec3(1.),clamp(headCore*.92+headAura*.35+vWake*.40,0.,1.));
    }
    if(mask<=.002)discard;
    float outA=clamp(mask*vAlpha*uColorStart.a*(.78+glow*.32),0.,1.)*coverage;
    result=vec4(glowCol*outA,outA);
}
)glsl";
}
