// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

'use strict';
// Timeline and ramp data belong to the editor, never to the native theme schema.
window.createMotionEditor = function ({state, el, t, currentLayer, checkpoint, changed,
  renderInspector, renderBezierOverlay, selectLayers, ensureCustomModeForLayerEdits, refreshThumbs, picked, renderMockupOverlay}) {
  const limits = window.CohavoraClientTheme.limits;
  const $ = id => document.getElementById(id);
  const records = new WeakMap();
  const fields = ['opacity','scale','offsetX','offsetY','angle','size','glow'];
  const record = layer => {
    if (!records.has(layer)) records.set(layer,{keys:[],stops:[]});
    return records.get(layer);
  };
  let tick = 0, playing = false, last = 0, activeStop = 0, stopLayer;
  const seconds = () => Math.min(limits.maxDurationSec,Math.max(limits.minDurationSec,Number($('seconds').value)||8));
  const clamp = (n,min,max) => Math.max(min,Math.min(max,n));
  const keys = layer => record(layer).keys;
  const at = layer => keys(layer).find(k => k.at === tick);
  function sample(layer,time=tick) {
    if (!layer) return layer;
    const r = record(layer);
    if (!r.keys.length && !r.stops.length) return layer;
    const out = {...layer};
    if (r.stops.length && layer.type === 'gradient') {
      r.uniforms ??= new Float32Array(r.stops.flatMap(s =>
        [1,3,5].map(i=>parseInt(s.color.slice(i,i+2),16)/255).concat(s.pos/100)));
      out.gradientUniforms = r.uniforms;
    }
    if (!r.keys.length) return out;
    for(const prop of [...fields,'bezierPoints']){
      let a,b;
      for(const k of r.keys){
        if(k.props&&!k.props.includes(prop))continue;
        if(k.at<=time)a=k;
        if(k.at>=time){b=k;break}
      }
      if(!a&&!b)continue;
      a??=b;b??=a;
      let f=a===b?0:(time-a.at)/(b.at-a.at);
      if(a.curve)f=studio.interpolate(a.curve,f);
      else if(a.ease==='smooth')f=f*f*(3-2*f);
      else if(a.ease==='hold')f=0;
      out[prop]=prop==='bezierPoints'?a[prop].map((v,i)=>v+(b[prop][i]-v)*f):a[prop]+(b[prop]-a[prop])*f;
    }
    return out;
  }

  function frameData(layer) {
    const value = sample(layer);
    const k = {at:tick, ease:$('ease').value==='custom'?'linear':$('ease').value, bezierPoints:value.bezierPoints.slice()};
    for (const name of fields) k[name]=value[name];
    return k;
  }
  function writeKey(layer, key) {
    const list = keys(layer);
    list.push(key);
    list.sort((a,b)=>a.at-b.at);
    drawTracks();
  }
  function snapshot() {
    return {duration:seconds(), tick, loop:$('loop-track').checked, timeline:!$('timeline').hidden,
      guides:$('show-guides').checked, snap:$('snap-guides').checked,
      motion:state.theme.layers.map(l=>{
        const {keys,stops,behavior}=record(l);
        return structuredClone({keys,stops,behavior});
      })};
  }
  function restore(doc={}) {
    playing=false;
    tick=Number.isInteger(doc.tick)?clamp(doc.tick,0,1000):0;
    $('seconds').value=clamp(Number(doc.duration)||8,limits.minDurationSec,limits.maxDurationSec);
    $('loop-track').checked=doc.loop!==false;
    $('show-guides').checked=!!doc.guides;
    $('snap-guides').checked=!!doc.snap;
    $('guides').hidden=!doc.guides;
    $('timeline').hidden=!doc.timeline;
    $('timeline-toggle').setAttribute('aria-expanded',String(!!doc.timeline));
    attachMotion(state.theme.layers,doc);
  }
  // Version previews and exports attach data to detached layers, never to the live timeline.
  function attachMotion(layers,doc) {
    layers.forEach((l,i)=>{
      const data=doc.motion?.[i];
      if (!Array.isArray(data?.keys)||!Array.isArray(data.stops)) return;
      const r=record(l);
      r.behavior=data.behavior;
      r.keys=data.keys.filter((k,j,arr)=>Number.isInteger(k?.at)&&k.at>=0&&k.at<=1000&&
        (!j||k.at>arr[j-1]?.at)&&['hold','smooth','linear'].includes(k.ease)&&
        fields.every(name=>Number.isFinite(k[name]))&&Array.isArray(k.bezierPoints)&&
        k.bezierPoints.length===8&&k.bezierPoints.every(Number.isFinite)).slice(0,1001);
      r.stops=data.stops.filter((s,j,arr)=>Number.isInteger(s?.pos)&&s.pos>0&&s.pos<100&&
        (!j||s.pos>arr[j-1]?.pos)&&/^#[a-f0-9]{6}$/i.test(s.color)).slice(0,limits.maxGradientStops);
      r.uniforms=null;
    });
  }
  function prepareMotion(data) {
    // Reuse draft validation without touching the live record until the edit is accepted.
    const candidate = {};
    attachMotion([candidate], {motion:[data]});
    const parsed = record(candidate);
    if (parsed.keys.length !== data.keys.length || parsed.stops.length !== data.stops.length) return null;
    return layer => records.set(layer,parsed);
  }
  function duplicate(src,dst) {
    const {keys,stops,behavior}=record(src);
    records.set(dst,structuredClone({keys,stops,behavior}));
  }
  function updateTime() {
    studio.sync();
    const l=currentLayer();
    $('scrub').value=tick;
    $('time-output').textContent=(tick*seconds()/1000).toFixed(2)+'s';
    $('tracks').style.setProperty('--playhead',tick/10+'%');
    const key=l&&at(l);
    $('key-add').disabled=!l||l.locked||!!key||keys(l).length>=limits.maxKeyframesPerLayer;
    $('key-remove').disabled=!key||l.locked;
    $('ease').disabled=!l||l.locked;
    $('ease').querySelector('[value="custom"]').hidden=!key?.curve;
    if(key)$('ease').value=key.curve?'custom':key.ease;
    else if($('ease').value==='custom')$('ease').value='linear';
    $('play-track').textContent=t(playing?'anim.pause':'anim.play');
  }
  function seek(v) {
    playing=false;
    tick=clamp(Math.round(v),0,1000);
    updateTime();
    renderInspector();
    renderBezierOverlay();
    refreshThumbs();
    changed();
  }
  function drawTracks(){
    const host=$('tracks');
    const scroll=host.scrollTop;
    host.replaceChildren();
    studio.prune();
    if (!$('timeline').hidden) {
      state.theme.layers.forEach((l,i)=>{
        const row=document.createElement('div'),name=document.createElement('button'),lane=document.createElement('div');
        row.className='time-row'+(l===currentLayer()?' current':'');
        name.textContent=l.title||t('layerType.'+l.type);
        name.title=name.textContent;
        name.onclick=()=>selectLayers([l]);
        lane.className='lane';
        const position=e=>{
          const box=lane.getBoundingClientRect();
          return clamp(Math.round((e.clientX-box.left)*1000/box.width),0,1000);
        };
        lane.onclick=e=>{if(e.target===lane){const pos=position(e);selectLayers([l]);seek(pos)}};
        for (const key of keys(l)){
          const dot=document.createElement('button');
          dot.className='diamond';
          studio.mark(dot,key);
          dot.title=name.textContent+' · '+(key.at*seconds()/1000).toFixed(2)+'s';
          dot.style.left=key.at/10+'%';
          let dest=null;
          dot.onpointerdown=e=>{
            e.stopPropagation();
            if(e.button!==0)return;
            playing=false;
            dest=key.at;
            dot.setPointerCapture(e.pointerId);
          };
          dot.onpointermove=e=>{
            if(dest===null||l.locked)return;
            dest=position(e);
            dot.style.left=dest/10+'%';
          };
          dot.onpointercancel=()=>{dest=null;dot.style.left=key.at/10+'%';updateTime()};
          dot.onpointerup=e=>{
            if(dest===null)return;
            studio.pick(l,key,e,dest);
            dest=null;
            selectLayers([l]);
            seek(key.at);
          };
          dot.onclick=e=>{e.stopPropagation();if(!e.detail){studio.pick(l,key,e,key.at);selectLayers([l]);seek(key.at)}};
          lane.append(dot);
        }
        row.append(name,lane); host.append(row);
        if(l===currentLayer())studio.channels(host,l,row);
      });
    }
    host.scrollTop=scroll;
    updateTime();
  }
  $('timeline-toggle').onclick=()=>{
    $('timeline').hidden=!$('timeline').hidden;
    $('timeline-toggle').setAttribute('aria-expanded',String(!$('timeline').hidden));
    drawTracks();changed();
  };
  $('play-track').onclick=()=>{
    if(playing){seek(tick);return}
    if(tick>=1000)tick=0;
    playing=true;last=performance.now()-tick*seconds();updateTime();
  };
  $('seconds').onchange=()=>{$('seconds').value=seconds();drawTracks();seek(tick)};
  $('loop-track').onchange=changed;
  $('scrub').oninput=e=>seek(+e.target.value);
  $('key-add').onclick=()=>{
    const l=currentLayer();
    if(!l||l.locked||at(l))return;
    playing=false;checkpoint(null, 'key');ensureCustomModeForLayerEdits();
    writeKey(l,frameData(l));seek(tick);
  };
  $('key-remove').onclick=()=>{
    const l=currentLayer();
    if(!l||l.locked||!at(l))return;
    checkpoint(null, 'removeKey');
    const list=keys(l);
    list.splice(list.indexOf(at(l)),1);
    seek(tick);drawTracks();
  };
  $('ease').onchange=()=>{
    const l=currentLayer();
    if(l&&!l.locked&&at(l)){checkpoint(null, 'curve');delete at(l).curve;at(l).ease=$('ease').value;studio.sync()}
  };
  function edit(l,property){
    if(!keys(l).length||(!fields.includes(property)&&property!=='bezierPoints'))return l;
    playing=false;
    if(!at(l)){
      if(keys(l).length>=limits.maxKeyframesPerLayer){
        $('studio-note').textContent='每层最多 '+limits.maxKeyframesPerLayer+' 帧，请先删除一帧';
        requestAnimationFrame(renderInspector);
        return frameData(l);
      }
      const next=frameData(l);
      if(studio.expanded()||keys(l).some(k=>k.props))next.props=[property];
      writeKey(l,next);
    }
    const k=at(l);
    if(k.props&&!k.props.includes(property)){
      k[property]=sample(l)[property];
      k.props.push(property);drawTracks();
    }
    updateTime();
    return k;
  }
  function advance(now,preview){

    const animated=state.theme.layers.some(l=>keys(l).length);
    if(playing){
      const n=Math.round((now-last)/seconds());
      if(n>=1000&&!$('loop-track').checked)seek(1000);
      else {tick=clamp(n%1000,0,1000);updateTime();renderBezierOverlay()}
    }
    studio.paint();
    preview.timeSec=playing||animated||!$('timeline').hidden?seconds()*tick/1000:null;
    const source=preview.solo;
    if(source||animated||state.theme.layers.some(l=>record(l).stops.length||record(l).behavior)){
      const layers=state.theme.layers.filter(l=>!source||source.includes(l)).map(l=>{
        const out=studio.react(l,sample(l),now);
        return source?{...out,visible:true}:out;
      });
      preview.animated={background:state.theme.background,layers};
    }else preview.animated=null;
  }
  const ramp=$('ramp');
  function stops(l){
    return [{pos:0,color:l.colorStart.slice(0,7)},...record(l).stops,{pos:100,color:l.colorEnd.slice(0,7)}];
  }
  function rampView(l,build=true){
    const ok=l?.type==='gradient';
    $('gradient-box').hidden=!ok;
    if(!ok)return;
    if(stopLayer!==l){stopLayer=l;activeStop=0}
    const list=stops(l);
    activeStop=Math.min(activeStop,list.length-1);
    ramp.style.background='linear-gradient(90deg,'+list.map(s=>s.color+' '+s.pos+'%').join(',')+')';
    if(build)ramp.replaceChildren();
    list.forEach((s,i)=>{
      const b=build?document.createElement('button'):ramp.children[i];
      b.style.left=s.pos+'%';
      b.style.background=s.color;
      b.title=s.pos+'% · '+s.color;
      b.setAttribute('aria-pressed',String(i===activeStop));
      if(!build)return;
      b.type='button';
      b.onpointerdown=e=>{
        if(l.locked)return;
        activeStop=i;rampView(l,false);
        b.setPointerCapture(e.pointerId);
      };
      b.onpointermove=e=>{
        if(!b.hasPointerCapture(e.pointerId)||l.locked)return;
        moveStop(l,percent(e),b);
      };
      b.onclick=()=>{activeStop=i;rampView(l,false)};
      b.onkeydown=e=>{
        if(!['ArrowLeft','ArrowRight'].includes(e.key))return;
        e.preventDefault();activeStop=i;moveStop(l,s.pos+(e.key==='ArrowLeft'?-1:1),b);
      };
      ramp.append(b);
    });
    const fixed=activeStop===0||activeStop===list.length-1;
    $('stop-color').value=list[activeStop].color;
    $('stop-at').value=list[activeStop].pos;
    $('stop-at').disabled=$('stop-del').disabled=fixed;
    $('stop-add').disabled=list.length>=limits.maxGradientStops+2;
  }
  function percent(e){
    const rect=ramp.getBoundingClientRect();
    return Math.round((e.clientX-rect.left)*100/rect.width);
  }
  function paintRamp(l,build=false){
    record(l).uniforms=null;
    ensureCustomModeForLayerEdits();
    rampView(l,build);refreshThumbs();
  }
  function moveStop(l,value,source){
    const list=stops(l),i=activeStop;
    if(!i||i>=list.length-1||l.locked)return;
    const pos=clamp(Math.round(value),list[i-1].pos+1,list[i+1].pos-1);
    if(pos!==list[i].pos){checkpoint(source, 'stop');list[i].pos=pos}
    paintRamp(l);
  }
  function insert(pos){
    const l=currentLayer();
    if(!l||l.locked)return;
    const list=stops(l);
    if(list.length>=limits.maxGradientStops+2)return;
    if(pos===undefined){
      let width=0;
      list.slice(1).forEach((s,i)=>{
        if(s.pos-list[i].pos>width){width=s.pos-list[i].pos;pos=Math.round(s.pos-width/2)}
      });
    }
    if(pos<=0||pos>=100||list.some(s=>s.pos===pos))return;
    checkpoint(null, 'addStop');activeStop=list.findIndex(s=>s.pos>pos);
    record(l).stops.splice(activeStop-1,0,{pos,color:'#48c9be'});
    paintRamp(l,true);
  }
  ramp.ondblclick=e=>{if(e.target===ramp)insert(percent(e))};
  $('stop-add').onclick=()=>insert();
  $('stop-del').onclick=()=>{
    const l=currentLayer();
    checkpoint(null, 'removeStop');record(l).stops.splice(activeStop-1,1);activeStop--;paintRamp(l,true);
  };
  $('stop-at').onchange=e=>moveStop(currentLayer(),Number(e.target.value),null);
  $('stop-color').oninput=e=>{
    const l=currentLayer(),list=stops(l);
    checkpoint(e.target, 'stop');
    const color=e.target.value.toUpperCase();
    if(activeStop===0||activeStop===list.length-1){
      if(!activeStop)l.colorStart=color;
      else l.colorEnd=color;
      renderInspector();
    }else list[activeStop].color=color;
    paintRamp(l);
  };
  const axes=[0,100/3,50,200/3,100];
  const lines=[];
  for(const horizontal of [false,true]){
    for(const value of axes){
      const line=document.createElement('i');
      line.style[horizontal?'top':'left']=value+'%';
      line.className=horizontal?'horizontal':'vertical';
      $('guides').append(line);lines.push(line);
    }
  }
  $('show-guides').onchange=e=>{
    $('guides').hidden=!e.target.checked;
    if(e.target.checked===false)$('snap-guides').checked=false;
    changed();
  };
  $('snap-guides').onchange=e=>{
    if(e.target.checked){$('show-guides').checked=true;$('guides').hidden=false}
    changed();
  };
  let altHeld=false;
  window.addEventListener('keydown',e=>{altHeld=e.altKey});
  window.addEventListener('keyup',e=>{altHeld=e.altKey});
  window.addEventListener('blur',()=>{altHeld=false;clearSnap()});
  function snap(pct,horizontal,bypass=altHeld){
    const rect=el.canvas.getBoundingClientRect();
    const span=horizontal?rect.height:rect.width;
    const i=axes.findIndex(n=>Math.abs(n-pct)*span/100<=7);
    const on=!bypass&&$('snap-guides').checked;
    axes.forEach((n,j)=>lines[j+(horizontal?5:0)].classList.toggle('hit',on&&i===j));
    return on&&i!==-1?Math.round(axes[i]*10)/10:pct;
  }
  function clearSnap(){lines.forEach(l=>l.classList.remove('hit'))}
  window.addEventListener('pointerup',clearSnap);
  window.addEventListener('pointercancel',clearSnap);
  function bezierDiffers(a, b) {
    if (!Array.isArray(a) || !Array.isArray(b) || a.length !== 8 || b.length !== 8) return false;
    for (let i = 0; i < 8; ++i) {
      if (Math.abs(a[i] - b[i]) > 1e-4) return true;
    }
    return false;
  }
  function exportTimeline(list, source) {
    if (!Array.isArray(list) || !list.some(l => keys(l).length > 0)) return null;
    return { durationSec: source?.duration ?? seconds(), loop: source?.loop ?? $('loop-track').checked };
  }
  function restoreLayerMotion(layer, sourceLayer) {
    if (!layer || !sourceLayer) return;
    const r = record(layer);
    r.stops = Array.isArray(sourceLayer.gradientStops)
      ? sourceLayer.gradientStops
          .filter((s, j, arr) => Number.isFinite(s?.pos) && s.pos > 0 && s.pos < 100 &&
            (!j || s.pos > arr[j - 1]?.pos) && /^#[a-f0-9]{6}$/i.test(s.color))
          .slice(0,limits.maxGradientStops)
          .map(s => ({ pos: Math.round(s.pos), color: s.color.slice(0, 7).toUpperCase() }))
      : [];
    const baseBezier = Array.isArray(layer.bezierPoints) && layer.bezierPoints.length === 8
      ? layer.bezierPoints.slice()
      : [5, 78, 28, 6, 68, 94, 95, 19];
    r.keys = Array.isArray(sourceLayer.keyframes)
      ? sourceLayer.keyframes
          .filter((k, j, arr) => Number.isInteger(k?.at) && k.at >= 0 && k.at <= 1000 &&
            (!j || k.at > arr[j - 1]?.at) && ['hold', 'smooth', 'linear'].includes(k.ease))
          .slice(0,limits.maxKeyframesPerLayer)
          .map(k => {
            const out = {
              at: k.at,
              ease: k.ease,
              bezierPoints: Array.isArray(k.bezierPoints) && k.bezierPoints.length === 8 && k.bezierPoints.every(Number.isFinite)
                ? k.bezierPoints.slice()
                : baseBezier.slice(),
            };
            for (const name of fields) {
              out[name] = Number.isFinite(k[name]) ? k[name] : layer[name];
            }
            return out;
          })
      : [];
    r.uniforms = null;
    delete layer.gradientStops;
    delete layer.keyframes;
  }
  function restoreFromTheme(theme) {
    playing = false;
    tick = 0;
    if (theme?.timeline && typeof theme.timeline === 'object') {
      $('seconds').value = clamp(Number(theme.timeline.durationSec) || 8, limits.minDurationSec, limits.maxDurationSec);
      $('loop-track').checked = theme.timeline.loop !== false;
    } else {
      $('seconds').value = 8;
      $('loop-track').checked = true;
    }
    const list = Array.isArray(theme?.layers) ? theme.layers : [];
    let hasAnim = false;
    list.forEach(l => {
      restoreLayerMotion(l, l);
      if (keys(l).length > 0) hasAnim = true;
    });
    if (hasAnim) {
      $('timeline').hidden = false;
      $('timeline-toggle').setAttribute('aria-expanded', 'true');
    }
    drawTracks();
  }
  function prepareExport(list){
    if(list.some(l=>keys(l).length>limits.maxKeyframesPerLayer)){alert('每层最多导出 ' + limits.maxKeyframesPerLayer + ' 帧，请精简后重试');return null}
    const shifted=l=>['nebula','tide','aurora','orbit','bokeh','contours'].includes(l.type)&&
      [l,...keys(l)].some(x=>x.offsetX!==.5||x.offsetY!==.5);
    if(list.some(l=>shifted(l)||record(l).behavior||keys(l).some(k=>k.curve||k.props))&&
      !confirm('部分效果仅限 Web 预览，客户端的程序化特效位置可能不同。自定义交互与曲线保存在本地草稿。导出将移除交互、自定义曲线改用线性，并在各属性关键时间合并采样。继续？'))return null;
    return list.map(l=>{
      const r=record(l);
      const {gradientUniforms,...plain}=structuredClone(l);
      delete plain.gradientStops;
      delete plain.keyframes;
      if(r.stops.length>0&&l.type==='gradient'){
        plain.gradientStops=r.stops.slice(0,limits.maxGradientStops).map(s=>({pos:s.pos,color:s.color.slice(0,7).toUpperCase()}));
      }
      if(r.keys.length>0){
        const needsBezier=l.type==='ribbon'||l.type==='path'||l.type==='particles';
        plain.keyframes=r.keys.slice(0,limits.maxKeyframesPerLayer).map(k=>{
          const item={at:k.at,ease:k.curve?"linear":k.ease};
          k=sample(l,k.at);
          for(const name of fields)item[name]=k[name];
          if(needsBezier||bezierDiffers(k.bezierPoints,l.bezierPoints)){
            item.bezierPoints=k.bezierPoints.slice();
          }
          return item;
        });
      }
      return plain;
    });
  }
  const studio=window.createStudio({state,el,record,keys,at,currentLayer,checkpoint,changed,drawTracks,seek,
    selectLayers,picked,edit,sample,frameData,fields,renderInspector,renderBezierOverlay,refreshThumbs,
    ensureCustomModeForLayerEdits,renderMockupOverlay,clamp,snap,time:()=>tick,stop:()=>{playing=false}});
  return {sync:studio.sync,isPlaying:()=>playing,isInteracting:now=>playing||studio.isAnimating(now),restore,snapshot,duplicate,sample,edit,advance,drawTracks,rampView,snap,attachMotion,prepareMotion,prepareExport,exportTimeline,restoreFromTheme,restoreLayerMotion};
};
