// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

'use strict';
window.createStudio=function({state,el,record,keys,at,currentLayer,checkpoint,changed,drawTracks,seek,
  selectLayers,picked,edit,sample,frameData,fields,renderInspector,renderBezierOverlay,refreshThumbs,
  ensureCustomModeForLayerEdits,renderMockupOverlay,clamp,snap,time,stop}){
  const limits = window.CohavoraClientTheme.limits;
  const $=id=>document.getElementById(id);
  const note=s=>$('studio-note').textContent=s;
  const button=(parent,text,click)=>{
    const b=document.createElement('button');
    b.textContent=text;b.onclick=click;parent.append(b);return b;
  };
  const toggle=(id,fn)=>{
    const b=$(id);
    b.onclick=()=>{
      const on=b.getAttribute('aria-pressed')!=='true';
      b.setAttribute('aria-pressed',on);fn(on);
    };
  };
  for(const id of ['scene','behavior','curve']){
    const b=$(id+'-tool'),panel=$(id+'-panel');
    b.onclick=()=>{
      panel.hidden=!panel.hidden;
      b.setAttribute('aria-expanded',!panel.hidden);
      sync();
    };
  }
  const selected=new Set();
  let clipboard=[],expanded=false;
  const props=[...fields,'bezierPoints'];
  const labels=['不透明度','缩放','水平位置','垂直位置','角度','大小','发光','路径'];
  function prune(){
    const l=currentLayer();
    for(const k of selected)if(!l||!keys(l).includes(k))selected.delete(k);
    $('key-count').textContent=selected.size+' 帧';
    $('paste-keys').disabled=!clipboard.length||!l||l.locked;
    $('copy-keys').disabled=!selected.size;
    $('del-keys').disabled=!selected.size||l?.locked;
  }
  function mark(b,k){
    b.setAttribute('aria-pressed',selected.has(k));
  }
  function pick(l,k,e,dest){
    if(!selected.has(k)&&!e.ctrlKey&&!e.metaKey&&!e.shiftKey)selected.clear();
    if(e.shiftKey&&selected.size){
      const start=[...selected][0].at;
      for(const item of keys(l))if((item.at-start)*(item.at-k.at)<=0)selected.add(item);
    }else if((e.ctrlKey||e.metaKey)&&selected.has(k))selected.delete(k);
    else selected.add(k);
    if(dest===k.at||l.locked||!selected.has(k))return;
    const group=keys(l).filter(x=>selected.has(x));
    const delta=clamp(dest-k.at,-group[0].at,1000-group.at(-1).at);
    if(group.some(x=>keys(l).some(y=>!selected.has(y)&&y.at===x.at)))return note('目标位置已有关键帧');
    checkpoint(null, 'moveKey');
    group.forEach(x=>x.at+=delta);keys(l).sort((a,b)=>a.at-b.at);
  }
  $('all-keys').onclick=()=>{
    const l=currentLayer();if(!l)return;
    const all=selected.size===keys(l).length;
    selected.clear();if(!all)keys(l).forEach(k=>selected.add(k));drawTracks();
  };
  $('copy-keys').onclick=()=>{
    clipboard=structuredClone([...selected].sort((a,b)=>a.at-b.at));prune();
    note('将播放头移至空白位置后粘贴');
  };
  $('paste-keys').onclick=()=>{
    const l=currentLayer();if(!l||l.locked||!clipboard.length)return;
    const list=keys(l),copies=structuredClone(clipboard);
    if(list.length+copies.length>limits.maxKeyframesPerLayer)return note('每层最多 '+limits.maxKeyframesPerLayer+' 帧');
    const delta=time()-copies[0].at;
    for(const k of copies){
      k.at+=delta;
      if(k.at>1000||list.some(x=>x.at===k.at))return note('目标超出时长或已有关键帧');
    }
    checkpoint(null, 'copyKey');selected.clear();copies.forEach(k=>selected.add(k));
    list.push(...copies);list.sort((a,b)=>a.at-b.at);seek(time());drawTracks();
  };
  $('del-keys').onclick=()=>{
    const l=currentLayer();if(!l||l.locked)return;
    checkpoint(null, 'removeKey');record(l).keys=keys(l).filter(k=>!selected.has(k));seek(time());drawTracks();
  };
  toggle('channels',on=>{expanded=on;drawTracks();note('双击轨道添加属性帧，点击菱形定位，− 移除当前属性帧')});
  function channels(host,l){
    if(!expanded)return;
    props.forEach((p,i)=>{
      const row=document.createElement('div'),lane=document.createElement('div');
      row.className='time-row subtrack';lane.className='lane';
      function toggleKey(){
        if(l.locked)return;
        const k=at(l),list=keys(l);
        if(!k&&list.length>=limits.maxKeyframesPerLayer)return note('每层最多 '+limits.maxKeyframesPerLayer+' 帧');
        checkpoint(null, 'key');ensureCustomModeForLayerEdits();
        if(!k)list.push({...frameData(l),props:[p]});
        else{
          k.props??=[...props];
          if(k.props.includes(p))k.props=k.props.filter(x=>x!==p);
          else {k[p]=sample(l)[p];k.props.push(p)}
          if(!k.props.length)list.splice(list.indexOf(k),1);
        }
        list.sort((a,b)=>a.at-b.at);seek(time());drawTracks();
      }
      const has=k=>k&&(!k.props||k.props.includes(p));
      const name=button(row,labels[i],toggleKey);
      name.disabled=l.locked;name.dataset.prop=p;
      lane.ondblclick=e=>{
        if(e.target!==lane)return;
        const r=lane.getBoundingClientRect();
        seek((e.clientX-r.left)*1000/r.width);if(!has(at(l)))toggleKey();
      };
      for(const k of keys(l).filter(has)){
        const b=button(lane,'',()=>seek(k.at));
        b.title=labels[i]+' '+k.at/10+'%';b.className='diamond';b.style.left=k.at/10+'%';
      }
      row.append(lane);host.append(row);
    });
  }

  const graph=$('graph'),preset=$('preset-ease');
  const curves=[[.25,.1,.25,1],[.42,0,1,1],[0,0,.58,1],[.42,0,.58,1],[.1,.85,.2,1]];
  function interpolate(c,x){
    const cubic=(u,a,b)=>3*u*(1-u)*((1-u)*a+u*b)+u*u*u;
    if(x<=0||x>=1)return x;
    let lo=0,hi=1;
    for(let i=0;i<14;i++){
      const u=(lo+hi)/2;
      if(cubic(u,c[0],c[2])<x)lo=u;else hi=u;
    }
    return cubic((lo+hi)/2,c[1],c[3]);
  }
  let curve=curves[0],dragPoint=null;
  function setCurve(c,source){
    const l=currentLayer();if(!l||l.locked||!at(l))return;
    checkpoint(source, 'curve');stop();
    const targets=selected.has(at(l))?selected:[at(l)];
    for(const k of targets)k.curve=c.slice();
    sync();changed();
  }
  preset.onchange=()=>setCurve(curves[preset.selectedIndex]);
  const coords=['X1','Y1','X2','Y2'].map((label,i)=>{
    const input=document.createElement('input');
    input.type='number';input.min=0;input.max=1;input.step=.01;input.setAttribute('aria-label',label);
    input.onchange=()=>{const c=curve.slice();c[i]=clamp(+input.value,0,1);setCurve(c)};
    $('coords').append(label,input);return input;
  });
  graph.innerHTML='<path/><path/><circle r="5"/><circle r="5"/>';
  const [tans,line,...points]=graph.children;
  points.forEach((pt,i)=>pt.onpointerdown=e=>{
    dragPoint=i;graph.setPointerCapture(e.pointerId);
  });
  graph.onlostpointercapture=()=>{dragPoint=null};
  graph.onpointermove=e=>{
    if(dragPoint===null)return;
    const p=new DOMPoint(e.clientX,e.clientY).matrixTransform(graph.getScreenCTM().inverse());
    const c=curve.slice();
    c[dragPoint*2]=clamp(Math.round(p.x)/100,0,1);
    c[dragPoint*2+1]=clamp(1-Math.round(p.y)/100,0,1);
    setCurve(c,graph);
  };
  function showCurve(k,locked){
    if($('curve-panel').hidden)return;
    curve=k?.curve||(k?.ease==='smooth'?[1/3,0,2/3,1]:[.25,.25,.75,.75]);
    preset.disabled=!k||locked;
    preset.selectedIndex=Math.max(0,curves.findIndex(c=>c.every((x,i)=>x===curve[i])));
    coords.forEach((v,i)=>{v.disabled=preset.disabled;if(document.activeElement!==v)v.value=+curve[i].toFixed(3)});
    const xy=points.map((pt,i)=>{
      const x=curve[i*2]*100,y=100-curve[i*2+1]*100;
      pt.setAttribute('cx',x);pt.setAttribute('cy',y);return x+' '+y;
    });
    tans.setAttribute('d','M0 100L'+xy[0]+'M100 0L'+xy[1]);
    line.setAttribute('d',k?.ease==='hold'&&!k.curve?'M0 100H100V0':'M0 100C'+xy.join(' ')+' 100 0');
  }

  const world=$('canvas-world'),box=$('gizmo');
  let transforming=false,drag=null,signature='';
  const visible=l=>l.visible!==false;
  const anchor=document.createElement('div');
  anchor.className='bounds';box.append(anchor);
  const guides=['x','y'].map(axis=>{
    const g=document.createElement('i');g.className='align-'+axis;box.append(g);return g;
  });
  let resumeTimeline=false;
  function scene(mode){
    if(mode!=='none'){
      if(!$('timeline').hidden){$('timeline-toggle').click();resumeTimeline=true}
      if(!$('behavior-panel').hidden)$('behavior-tool').click();
      note('');
    }
    el.overlaySelect.value=mode;
    el.overlaySelect.dispatchEvent(new Event('change',{bubbles:true}));
  }
  toggle('transform-tool',on=>{
    transforming=on;
    if(on){scene('none');ensureCustomModeForLayerEdits()}
    note(on?'点图层标签选择 · Ctrl 多选 · 拖框移动 · Alt 取消吸附':'');
    sync();
  });
  function paint(){
    box.hidden=!transforming||state.overlay!=='none';
    if(box.hidden)return;
    const l=currentLayer(),v=sample(l);
    const layers=state.theme.layers.filter(visible);
    const sig=JSON.stringify(layers.map(x=>[state.theme.layers.indexOf(x),x.title,x.type,picked.has(x)]));
    if(sig!==signature){
      signature=sig;
      box.querySelectorAll('.pin').forEach(b=>b.remove());
      layers.forEach((x,i)=>{
        const pin=button(box,x.title||x.type,e=>{
          const layer=state.theme.layers.filter(visible)[i];
          const set=new Set(e.ctrlKey||e.metaKey?picked:[]);
          if(set.has(layer)&&set.size>1)set.delete(layer);else set.add(layer);
          selectLayers([...set],set.has(layer)?layer:[...set][0]);
        });
        pin.className='pin';pin.setAttribute('aria-pressed',picked.has(x));
      });
    }
    const stack=new Map();
    box.querySelectorAll('.pin').forEach((pin,i)=>{
      const s=sample(layers[i]),id=Math.round(s.offsetX*10)+','+Math.round(s.offsetY*10);
      const n=stack.get(id)||0;stack.set(id,n+1);
      pin.style.left=clamp(s.offsetX*100,10,90)+'%';
      pin.style.top='clamp(14px,calc('+clamp(s.offsetY*100,0,100)+'% + '+(n*24+18)+'px),calc(100% - 14px))';
    });
    anchor.hidden=!v||!visible(l)||!!l.locked;
    if(anchor.hidden)return;
    anchor.style.left=v.offsetX*100+'%';anchor.style.top=v.offsetY*100+'%';
    anchor.style.width=clamp(32*v.scale,4,320)+'%';
    anchor.style.height=clamp(32*v.scale,4,320)+'%';
    anchor.style.transform='translate(-50%,-50%) rotate('+(l.type==='gradient'?v.angle:0)+'deg)';
    anchor.querySelector('.rotate').hidden=l.type!=='gradient';
  }
  function align(value,axis,e){
    const g=guides[axis];g.hidden=true;
    if(e.altKey||!$('snap-guides').checked)return value;
    const prop=axis?'offsetY':'offsetX',span=axis?drag.rect.height:drag.rect.width;
    const others=state.theme.layers.filter(l=>visible(l)&&!drag.items.has(l)).map(l=>sample(l)[prop]);
    const targets=[...others];
    for(let i=0;i<others.length;i++)for(let j=i+1;j<others.length;j++){
      const a=others[i],b=others[j];if(a===b)continue;
      targets.push((a+b)/2,2*a-b,2*b-a);
    }
    const nearest=targets.sort((a,b)=>Math.abs(a-value)-Math.abs(b-value))[0];
    if(Math.abs(nearest-value)*span<=7){
      g.hidden=false;g.style[axis?'top':'left']=nearest*100+'%';
      note((others.includes(nearest)?'中心对齐 ':'中心等距 ')+(axis?'Y':'X')+' · '+(nearest*100).toFixed(1)+'%');
      return nearest;
    }
    return snap(value*100,!!axis)/100;
  }
  function start(e,mode){
    if(e.button!==0||drag)return;
    const l=currentLayer();if(!l||l.locked)return;
    e.stopPropagation();e.preventDefault();stop();checkpoint(null, 'transform');
    const items=new Map();
    for(const x of new Set([...picked,l]))if(visible(x)&&!x.locked)items.set(x,{...sample(x)});
    const rect=world.getBoundingClientRect(),v=items.get(l);
    drag={mode,items,rect,v,x:e.clientX,y:e.clientY,cx:rect.left+rect.width*v.offsetX,cy:rect.top+rect.height*v.offsetY};
    box.setPointerCapture(e.pointerId);
  }
  anchor.onpointerdown=e=>start(e,'move');
  for(const [i,pos] of [[0,0],[50,0],[100,0],[100,50],[100,100],[50,100],[0,100],[0,50],[50,-15]].entries()){
    const mode=i===8?'rotate':'scale',h=document.createElement('span');
    h.className=mode;h.style.left=pos[0]+'%';h.style.top=pos[1]+'%';
    h.title=i===8?'渐变角度':'等比缩放';h.onpointerdown=e=>start(e,mode);anchor.append(h);
  }
  box.onpointermove=e=>{
    if(!drag)return;
    const {mode,items,rect,v,x,y,cx,cy}=drag;
    const val=(a,b)=>Math.hypot(a-cx,b-cy);
    const angle=(a,b)=>Math.atan2(b-cy,a-cx);
    const ratio=val(e.clientX,e.clientY)/Math.max(1,val(x,y));
    const dx=mode==='move'?align(v.offsetX+(e.clientX-x)/rect.width,0,e)-v.offsetX:0;
    const dy=mode==='move'?align(v.offsetY+(e.clientY-y)/rect.height,1,e)-v.offsetY:0;
    for(const [l,s] of items){
      const set=(name,n)=>{edit(l,name)[name]=n};
      if(mode==='rotate'){
        if(l.type==='gradient')set('angle',Math.round((s.angle+(angle(e.clientX,e.clientY)-angle(x,y))*180/Math.PI)%360));
      }else{
        if(mode==='scale')set('scale',clamp(s.scale*ratio,.05,10));
        if(l.type==='path'||(l.type==='particles'&&l.motion==='alongPath')){
          set('bezierPoints',s.bezierPoints.map((n,i)=>{
            const base=(i%2?v.offsetY:v.offsetX)*100;
            return clamp(mode==='scale'?base+(n-base)*ratio:n+100*(i%2?dy:dx),-50,150);
          }));
        }
        for(const p of ['offsetX','offsetY']){
          const n=mode==='scale'?v[p]+(s[p]-v[p])*ratio:s[p]+(p==='offsetX'?dx:dy);
          set(p,clamp(n,-2,2));
        }
      }
    }
    paint();renderInspector();renderBezierOverlay();
  };
  box.onlostpointercapture=()=>{
    drag=null;guides.forEach(g=>g.hidden=true);refreshThumbs();changed();note('');
  };
  guides.forEach(g=>g.hidden=true);

  const controls=['trigger','action','power','reach'];
  const defaults={trigger:'',action:'away',power:55,reach:65};
  for(const id of controls)$(id).oninput=()=>{
    const l=currentLayer();if(!l||l.locked)return;
    checkpoint($(id), 'behavior');ensureCustomModeForLayerEdits();
    record(l).behavior=$('trigger').value?Object.fromEntries(controls.map(n=>[n,$(n).value])):null;
    sync();
  };
  let pointer={x:.5,y:.5,last:-Infinity,click:-Infinity,trial:-Infinity,inside:false};
  function point(e){
    const r=world.getBoundingClientRect();
    pointer.x=(e.clientX-r.left)/r.width;pointer.y=(e.clientY-r.top)/r.height;
    pointer.last=performance.now();pointer.inside=true;
  }
  world.addEventListener('pointermove',point);
  world.addEventListener('pointerleave',()=>pointer.inside=false);
  world.addEventListener('pointerdown',e=>{point(e);pointer.click=performance.now()});
  $('try-act').onclick=()=>{pointer.trial=performance.now()};
  function react(l,s,now){
    const b=record(l).behavior;if(!b)return s;
    const trial=now-pointer.trial<1200&&l===currentLayer();
    const x=trial ? .15 : pointer.x-s.offsetX,y=trial ? .08 : pointer.y-s.offsetY;
    const weight=trial?Math.sin(Math.PI*(now-pointer.trial)/1200):
      b.trigger==='idle'?clamp((now-pointer.last-2000)/500,0,1):
      b.trigger==='click'?Math.max(0,1-(now-pointer.click)/850)**2:
      pointer.inside?Math.max(0,1-Math.hypot(x,y)*100/b.reach):0;
    const f=weight*b.power/100;if(!f)return s;
    if(b.action==='dim')return {...s,opacity:s.opacity*(1-f)};
    if(b.action==='zoom')return {...s,scale:s.scale*(1+f)};
    if(b.action==='light'){
      const brighten=color=>'#'+[1,3,5].map(i=>{
        const n=parseInt(color.slice(i,i+2),16);
        return Math.round(n+(255-n)*f).toString(16).padStart(2,'0');
      }).join('');
      return {...s,glow:s.glow+f,colorStart:brighten(s.colorStart),colorEnd:brighten(s.colorEnd)};
    }
    const d=f*(b.action==='pull'?1:-1);
    if(s.type==='path'||(s.type==='particles'&&s.motion==='alongPath'))
      return {...s,bezierPoints:s.bezierPoints.map((v,i)=>v+(i%2?y:x)*d*100)};
    return {...s,offsetX:s.offsetX+x*d,offsetY:s.offsetY+y*d};
  }
  for(const option of el.overlaySelect.options){
    const b=button($('scene-panel'),option.textContent,()=>{state.mock.copilotOpen=false;scene(option.value)});
    b.dataset.scene=option.value;
  }
  button($('scene-panel'),'Copilot',()=>{
    document.querySelector('[data-device-btn="desktop"]').click();
    state.mock.copilotOpen=true;scene('home');
  });
  button($('scene-panel'),'控件',()=>scene('controls'));
  el.overlaySelect.add(new Option('控件','controls'));
  function sync(){
    if(resumeTimeline&&state.overlay==='none'){
      resumeTimeline=false;
      if($('timeline').hidden)$('timeline-toggle').click();
    }
    const l=currentLayer(),k=l&&at(l);
    if(!$('behavior-panel').hidden){
      const b=l&&record(l).behavior;
      for(const id of controls){
        $(id).value=(b||defaults)[id];
        $(id).disabled=!l||l.locked||(!b&&id!=='trigger');
      }
      $('try-act').disabled=!b;
    }
    if(!$('scene-panel').hidden)for(const b of $('scene-panel').querySelectorAll('[data-scene]')){
      const o=Array.from(el.overlaySelect.options).find(o=>o.value===b.dataset.scene);
      b.textContent=o.textContent;b.setAttribute('aria-pressed',state.overlay===o.value);
    }
    if(expanded)for(const b of $('tracks').querySelectorAll('[data-prop]')){
      b.textContent=(k&&(!k.props||k.props.includes(b.dataset.prop))?'− ':'+ ')+labels[props.indexOf(b.dataset.prop)];
    }
    showCurve(k,!l||l.locked);
  }
  function isAnimating(now){
    if(drag)return true;
    for(const l of state.theme.layers){
      if(!visible(l))continue;
      const b=record(l).behavior;
      if(!b)continue;
      if(now-pointer.trial<1250&&l===currentLayer())return true;
      if(b.trigger==='click'&&now-pointer.click<900)return true;
      if(b.trigger==='idle'&&pointer.last>-Infinity&&now-pointer.last<2600)return true;
    }
    return false;
  }
  return {expanded:()=>expanded,isAnimating,sync,paint,react,channels,mark,pick,prune,interpolate};
};
