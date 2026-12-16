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
uniform vec4 moon; // center, radius, quality
uniform vec2 action; // processing, completion pulse
varying SHARED vec4 coord;
varying SHARED vec2 local;
float wave(float x,float n,float t){
    if(sizeInfo.w==0. && sizeInfo.z>0.){
        return .75+.11*cos(7.1*x+t)+.09*sin(10.*x+n+t*.6)+(n-.5)*.13;
    }
    if(sizeInfo.w==2. && sizeInfo.z<.5){
        return .34+.14*sin(6.5*x+.9*n+t)+.10*cos(11.*x+n-t*.6)+(n-.5)*.22;
    }
    if(sizeInfo.w==1.){
        return .42+.17*sin(6.7*x-1.25+t)+.074*cos(11.*x+n*2.2+t*1.35)
            +(n-.5)*(.16+.12*sin(12.*x+t));
    }
    return .37+.12*sin(9.3*x+.83*n+t)+.10*cos(5.*x+1.4*n-t*.6)+(n-.5)*.29;
}
void main(){
    float k=data.x;
    float t=pointer.w*.58;
    vec2 wh=sizeInfo.xy;
    vec2 mouse=pointer.xy;
    vec2 offset=(mouse-.5)*vec2(16.,11.)*pointer.z*mix(1.,.5,sizeInfo.z);
    vec2 pos=data.yz;
    bool home=sizeInfo.w==1.;
    bool masthead=sizeInfo.w==0. && sizeInfo.z>0.;
    // Soften the central band analytically instead of sampling a blurred framebuffer.
    float middle=home ? 1.-smoothstep(.26,.43,abs(pos.x-.5)) : 0.;
    float a=1.;
    local=corner;
    if(moon.z>0.){
        local=corner*vec2(2.25,1.85);
        vec2 drift=vec2(0.,1.5*sin(t*.62))+offset*.16;
        pos=(moon.xy+drift+local*moon.z)/wh;
        k=4.;
        a=moon.w;
        // Pass bounded orbital phase even on mediump GLES.
        coord=vec4(cos(t*.21),sin(t*.21),k,a);
        gl_Position=vec4(pos.x*2.-1.,1.-pos.y*2.,0.,1.);
        return;
    }
    if(k<.5){
        pos=.5+.5*corner;
    }else if(k<1.5){
        pos.x=pos.x*1.06-.03;
        pos.y=wave(pos.x,data.z,t*.23);
        pos+=(offset*.45+vec2(0.,corner.y*(.85+middle*3.5)))/wh;
        a=(.06+.11*sin(data.z*3.14159))/(1.+middle*3.);
    }else if(k<2.5){
        float s=data.w;
        float r=.38+1.4*s*s*s;
        if(s>.22)pos.y=wave(pos.x,pos.y,t*.23)+.17*sin(s*183.);
        pos+=(offset*(.35+r*.42)+vec2(2.5*sin(t+data.z*7.),1.8*sin(t+pos.x*11.)))/wh;
        vec2 d=(pos-mouse)*wh;
        float dist=length(d);
        float reach=mix(50.,36.,sizeInfo.z);
        pos+=d/max(dist,3.)*max(0.,1.-dist/reach)*pointer.z*mix(6.,4.,sizeInfo.z)/wh;
        vec2 center=vec2(.70,.44);
        pos=mix(pos,center,action.x*.52*(.5+.5*sin(2.*t+s*6.28)));
        pos+=(pos-center)*action.y*.65;
        pos+=corner*r/wh;
        a=(.32+.63*s)*(.84+.16*sin(t+s*25.));
    }else{
        if(masthead){
            pos=pos.x<.5 ? vec2(.67,.32) : vec2(.93,.56);
        }
        if(home){
            pos.x=pos.x<.5 ? .024+.25*pos.x : .976-.25*(1.-pos.x);
            pos.y=pos.y*1.13-.04;
        }
        pos+=offset/wh;
        float nearMouse=max(0.,1.-length((pos-mouse)*wh)/98.)*pointer.z;
        float r=18.*data.w*(1.+.55*nearMouse+.08*sin(2.*t+data.y*30.)+.3*action.x+.6*action.y);
        if(masthead)r*=.58;
        pos+=corner*r/wh;
        a=1.+nearMouse*.7;
    }
    coord=vec4(pos,k,a);
    gl_Position=vec4(pos.x*2.-1.,1.-pos.y*2.,0.,1.);
}
)glsl";
inline constexpr char fragmentShader[]=R"glsl(
#ifdef GL_ES
precision mediump float;
#endif
#if __VERSION__ >= 130
#define varying in
out vec4 result;
#else
#define result gl_FragColor
#endif
varying vec4 coord;
varying vec2 local;
uniform vec4 base;
uniform vec4 accent;
uniform vec3 lightColor;
uniform vec3 topClip; // framebuffer width, height and top corner radius in pixels
uniform vec4 sizeInfo;
void main(){
    float coverage=1.;
    if(topClip.z>0.){
        vec2 edge=vec2(min(gl_FragCoord.x,topClip.x-gl_FragCoord.x),topClip.y-gl_FragCoord.y);
        vec2 delta=max(vec2(0.),vec2(topClip.z)-edge);
        coverage=1.-smoothstep(topClip.z-.5,topClip.z+.5,length(delta));
        if(coverage<=0.){
            result=vec4(0.);
            return;
        }
    }
    vec2 p=coord.xy;
    float k=coord.z;
    if(k>3.5){
        vec2 q=local;
        float d=length(q);
        float rim=1.-smoothstep(.96,1.02,d);
        float cut=smoothstep(.88,.95,length(q-vec2(.40,-.32)));
        float crescent=rim*cut;
        float halo=max(0.,1.-d*.55);
        float orbit=0.;
        if(coord.w>.4){
            vec2 v=mat2(.91,.415,-.415,.91)*q;
            vec2 r=vec2(1.72,.46);
            orbit=.34*(1.-smoothstep(.008,.049,abs(length(v/r)-1.)));
            orbit+=1.-smoothstep(.02,.102,length(v-r*p));
            if(coord.w>.8){
                vec2 outer=vec2(2.10,.68);
                orbit+=.23*(1.-smoothstep(.005,.034,abs(length(v/outer)-1.)));
                orbit+=1.-smoothstep(.014,.074,length(v+outer*p));
            }
        }
        vec2 star=abs(q-vec2(.38,-.31));
        float flare=1.-smoothstep(.13,.27,sqrt(star.x*star.y)*2.4+length(star));
        float grain=coord.w>.55 ? .045*sin(32.*q.x)*sin(27.*q.y) : 0.;
        vec3 ice=mix(accent.rgb,lightColor,.28+.68*base.a);
        vec3 lunar=mix(ice,vec3(1.),clamp(.28+.28*q.y+grain+.23*base.a,0.,1.));
        vec3 color=mix(accent.rgb,lunar,max(crescent,orbit));
        color=mix(color,mix(accent.rgb,vec3(1.),base.a),flare);
        result=vec4(color,clamp(halo*halo*.52+rim*.09+crescent*.94+
                                orbit*(1.-rim)+flare,0.,1.));
        return;
    }
    float fade=1.-smoothstep(.63,1.,p.y);
    float mask=sizeInfo.w<.5 && sizeInfo.z<.5 ?
        smoothstep(.09,.32,length((p-vec2(.5,.52))*vec2(1.,.36))) :
        .22+.78*smoothstep(.29,.63,p.x)*(1.-smoothstep(.80,1.,p.x));
    // Keep header actions legible on compact panels.
    if(sizeInfo.w>2.5 && sizeInfo.w<4.5){
        float endX=sizeInfo.w<3.5?.67:.82;
        mask=(.12+.88*smoothstep(.18,.43,p.x))*(1.-smoothstep(endX-.19,endX,p.x));
    }
    bool masthead=sizeInfo.w==0. && sizeInfo.z>0.;
    if(masthead){
        mask=smoothstep(.38,.77,p.x);
        fade=1.-smoothstep(.78,1.,p.y);
    }
    float strength=mask*fade*accent.a;
    bool home=sizeInfo.w==1.;
    if(home){
        float edge=smoothstep(.27,.44,abs(p.x-.5));
        strength=accent.a*(1.-smoothstep(.70,1.,p.y))*
            (k<1.5 ? .78+.22*edge : .09+.91*edge);
    }
    if(k<.5){
        if(sizeInfo.w==2. && sizeInfo.z<.5){
            vec2 q=(p-vec2(.64,.13))*vec2(1.5,1.1);
            float glow=max(0.,1.-dot(q,q));
            vec3 tint=mix(accent.rgb,accent.gbr,.14*p.x);
            result=vec4(mix(base.rgb,tint,fade*(.026+glow*glow*(.10+.09*base.a))),1.);
            return;
        }
        if(masthead){
            vec2 q=(p-vec2(.82,.46))*vec2(1.95,1.4);
            float mist=max(0.,1.-dot(q,q));
            float edge=smoothstep(0.,.33,p.y)*(1.-smoothstep(.58,1.,p.y));
            vec3 tint=mix(accent.rgb,accent.gbr,.16);
            result=vec4(mix(base.rgb,tint,edge*mist*mist*(.14+.08*base.a)),1.);
            return;
        }
        if(home){
            vec2 leftDelta=(p-vec2(.05,.18))*vec2(1.85,2.);
            vec2 rightDelta=(p-vec2(.97,.42))*vec2(2.1,1.75);
            float leftGlow=max(0.,1.-length(leftDelta));
            float rightGlow=max(0.,1.-length(rightDelta));
            vec3 sky=mix(accent.rgb,accent.gbr,.24);
            vec3 tinted=mix(base.rgb,accent.rgb,(.035+.18*leftGlow)*strength);
            result=vec4(mix(tinted,sky,.21*rightGlow*strength),1.);
            return;
        }
        result=vec4(mix(base.rgb,accent.rgb,strength*(1.-p.y)*(.13+.11*base.a)),coverage);
        return;
    }
    vec3 color=accent.rgb;
    float alpha=coord.w*strength;
    if(k<1.5){
        alpha*=1.-abs(local.y);
    }else if(k<2.5){
        alpha*=1.-smoothstep(.18,1.,length(local));
        color=mix(color,lightColor,base.a*.75);
    }else{
        float d=length(local);
        float ray=max(0.,1.-min(abs(local.x),abs(local.y))*26.)*(1.-smoothstep(.0,.42,d));
        alpha*=min(1.,.52*pow(max(0.,1.-d),3.)+ray);
        color=mix(color,vec3(1.),base.a*ray);
    }
    result=vec4(color,clamp(alpha,0.,1.)*coverage);
}
)glsl";
}
