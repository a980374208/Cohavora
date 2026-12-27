// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

'use strict';

// The comparison window owns its renderers. No seek, restore or texture swap on the editor.
window.createVersionPanel = function ({t, history, storage, decodeWallpaper, versionTheme,
  themeTone, sample, restore, restoreLayer, restoreParameters, previewParameters, exportPackage, ready, showToast}) {
  const dialog = document.getElementById('versions');
  const opener = document.getElementById('open-versions');
  const count = document.getElementById('version-count');
  const status = document.getElementById('version-status');
  const time = document.getElementById('version-time');
  const text = (key, vars) => t('version.' + key, vars);
  const library = new Map();
  const steps = new Map();
  const panes = [];
  // One offscreen renderer shared across all expanded parameter pickers.
  const scratch = {canvas:document.createElement('canvas'), message:document.createElement('span'), request:0};
  let busy = false, frame = 0;
  const lookup = id => library.get(id) || steps.get(id);
  const date = ms => new Date(ms).toLocaleString(window.CohavoraThemeDesignerI18n?.getLocale());

  function load(entries) {
    for (const item of entries) {
      if (item?.version !== 1 || typeof item.id !== 'string' || !item.id.startsWith('snapshot:') ||
          typeof item.label !== 'string' || !Number.isFinite(item.created) ||
          (item.blob && !(item.blob instanceof Blob))) continue;
      try {
        if (window.CohavoraZipBake.validateAndNormalizeTheme(JSON.parse(item.theme)).ok) library.set(item.id, item);
      } catch { /* A malformed local entry must not block draft recovery. */ }
    }
    count.textContent = library.size;
  }

  // One key per snapshot: writing the draft never rewrites saved wallpaper blobs.
  async function persist(item, remove = false) {
    await new Promise((resolve, reject) => {
      const tx = storage().transaction('workspace', 'readwrite');
      const store = tx.objectStore('workspace');
      if (remove) store.delete(item.id);
      else store.put(item, item.id);
      tx.oncomplete = resolve;
      tx.onabort = () => reject(tx.error);
    });
    if (remove) library.delete(item.id);
    else library.set(item.id, item);
    count.textContent = library.size;
  }

  function labelFor(item) {
    if (item.id) return item.label;
    const {action, detail} = item.step;
    return t('history.' + action) + (detail ? ' · ' + detail : '');
  }

  function options(pane, selected) {
    const select = pane.select;
    select.replaceChildren();
    function group(key, rows) {
      if (!rows.length) return;
      const section = document.createElement('optgroup');
      section.label = text(key);
      for (const [id, item] of rows) {
        const prefix = item.pinned ? '★ ' : item.current ? text('current') + ' · ' : '';
        const option = new Option(prefix + labelFor(item) + ' · ' + date(item.created || item.step.date), id);
        section.append(option);
      }
      select.append(section);
    }
    const saved = [...library].sort((a,b) => b[1].created - a[1].created);
    group('pinned', saved.filter(([,s]) => s.pinned));
    group('saved', saved.filter(([,s]) => !s.pinned));
    group('history', [...steps].reverse());
    select.value = lookup(selected) ? selected : currentId();
    updatePane(pane);
  }

  function updatePane(pane) {
    const {select, name, actions, root} = pane;
    const item = lookup(select.value);
    const theme = JSON.parse(item.theme);
    if (item !== pane.item) name.value = item.label || '';
    name.placeholder = text('name');
    name.setAttribute('aria-label', pane.side + ' · ' + text('name'));
    actions.save.textContent = text(item.id ? 'rename' : 'create');
    actions.pin.textContent = text(item.pinned ? 'unpin' : 'pin');
    actions.pin.setAttribute('aria-pressed', String(!!item.pinned));
    actions.remove.hidden = !item.id;
    for (const key of ['restore','remove','export']) actions[key].textContent = text(key);
    for (const button of Object.values(actions)) {
      button.setAttribute('aria-label', pane.side + ' · ' + button.textContent);
    }
    actions.restore.disabled = !!item.current;
    root.querySelector('.version-meta').textContent = [
      theme.name, text('layers', {count:theme.layers.length}), item.duration + ' s',
      Number(item.mode) === 8 ? '' : t('preview.exportHint')
    ].filter(Boolean).join(' · ');
    pane.canvas.setAttribute('aria-label', pane.side + ' · ' + labelFor(item));
    if (pane.item !== item) showPreview(pane, item);
    refreshDiff();
  }

  function draw(pane) {
    if (!pane.theme || !pane.renderer) return;
    const {renderer, theme, item} = pane;
    if (renderer.gl.isContextLost()) throw new Error(text('missing'));
    renderer.mode = Number(item.mode);
    renderer.tone = renderer.mode === 8 ? themeTone(theme, item.tone) : item.tone;
    const seconds = Number(time.value);
    const ratio = seconds / (item.duration || 8);
    const tick = 1000 * (item.loop && ratio > 1 ? ratio % 1 : Math.min(1, ratio));
    renderer.themeSpec = {...theme, layers:theme.layers.map(layer => sample(layer, tick))};
    renderer.renderFrame(performance.now(), 750, {timeSec:seconds, editingCanvas:true});
  }

  function scheduleDraw() {
    document.getElementById('version-seconds').value = Number(time.value).toFixed(2) + ' s';
    if (!frame) frame = requestAnimationFrame(() => {
      frame = 0;
      if (!dialog.open) return;
      for (const pane of panes) {
        try {
          draw(pane);
        } catch {
          pane.theme = null;
          pane.failed = true;
          pane.canvas.style.visibility = 'hidden';
          pane.message.textContent = text('missing');
        }
      }
      compare.refresh(panes.every(p => p.theme) ? panes.map(p => p.canvas) : null, panes.some(p => p.failed));
      diffRows.querySelectorAll('details[open] .param-picker').forEach(box => box.drawMerge());
    });
  }

  async function showPreview(pane, item) {
    const request = ++pane.request;
    pane.item = item;
    pane.failed = false;
    pane.theme = null;
    pane.message.textContent = text('loading');
    pane.canvas.style.visibility = 'hidden';
    time.max = Math.max(...[...panes,scratch].map(p => p.item?.duration || 0), 1);
    scheduleDraw();
    try {
      const theme = versionTheme(item);
      const image = await decodeWallpaper(item.blob);
      if (!dialog.open || request !== pane.request) return;
      if (!pane.renderer) {
        pane.renderer = new window.CohavoraWebGLEngine.WebGLThemeRenderer(pane.canvas);
        pane.renderer.init();
      }
      const renderer = pane.renderer;
      renderer.clearWallpaper();
      if (image) renderer.setWallpaperFromSource(image);
      renderer.globalIntensity = item.intensity ?? 1;
      pane.theme = theme;
      if (pane !== scratch) pane.canvas.style.visibility = '';
      pane.message.textContent = '';
    } catch {
      if (request !== pane.request) return;
      pane.failed = true;
      pane.message.textContent = text('missing');
    }
    scheduleDraw();
  }

  function currentId() {
    return [...steps].find(([,s]) => s.current)[0];
  }

  const diffRows = document.getElementById('diff-rows');
  const counts = document.getElementById('diff-counts');
  let diffRequest = 0;

  function node(tag, content, style) {
    const element = document.createElement(tag);
    if (content != null) element.textContent = content;
    if (style) element.className = style;
    return element;
  }

  function fieldName(key) {
    for (const namespace of ['diff.', 'inspector.']) {
      const label = t(namespace + key);
      if (label !== namespace + key) return label;
    }
    return key;
  }

  function valueCell(field, value) {
    let label = value ?? '—';
    if (typeof value === 'boolean') label = t(value ? 'diff.on' : 'diff.off');
    if (field === 'pos' && typeof value === 'number') label = value + '%';
    if (field === 'opacity' && typeof value === 'number') label = Number((value * 100).toFixed(5)) + '%';
    if (Array.isArray(value)) label = value.join(', ');
    const cell = node('span',label);
    if (typeof value === 'string' && /^#[a-f0-9]{6}([a-f0-9]{2})?$/i.test(value)) {
      const chip = node('i');
      chip.style.backgroundColor = value;
      cell.prepend(chip);
    }
    return cell;
  }

  function fieldsView(changes) {
    const list = node('dl', null, 'diff-fields');
    for (const {path,a,b} of changes) {
      const field = path.at(-1);
      const values = node('dd');
      values.append(valueCell(field,a),node('span','→'),valueCell(field,b));
      list.append(node('dt',path.map(fieldName).join(' · ')),values);
    }
    return list;
  }

  // Inspect only the displayed, synchronized frames. WebGL buffers are transient,
  // so take both copies in the draw callback and reuse them for pointer events.
  function comparisonTools(labels) {
    const root = node('div',null,'pixel-tools');
    const title = key => t('diff.' + key);
    const toggle = node('button',title('inspect'),'btn btn-secondary btn-sm');
    toggle.type = 'button';
    toggle.setAttribute('aria-label',title('inspect'));
    const panel = node('div',null,'pixel-panel');
    panel.hidden = true;
    const bar = node('div',null,'pixel-bar');
    const grid = node('div',null,'pixel-grid');
    const status = node('span',null,'pixel-status');
    status.setAttribute('role','status');
    root.append(toggle,status,panel);
    panel.append(bar,grid);
    const pairs = labels.length === 3 ? [[1,2],[0,2],[0,1]] : [[0,1]];
    function choice(key, options) {
      const label = node('label',title(key));
      const select = node('select',null,'pixel-' + key);
      options.forEach(([value,caption]) => select.add(new Option(caption,value)));
      label.append(select);
      bar.append(label);
      return select;
    }
    const pair = choice('pair',pairs.map(([a,b],i) => [i,labels[a] + ' → ' + labels[b]]));
    if (pairs.length === 1) pair.parentElement.hidden = true;
    const gain = choice('gain',[1,2,4,8,16].map(n => [n,n + '×']));
    const zoom = choice('zoom',[2,4,8,16].map(n => [n,n + '×']));
    zoom.value = '4';
    const peak = node('span',null,'pixel-peak');
    bar.append(peak);

    function slider(key,max,value) {
      const input = node('input',null,'pixel-' + key);
      input.type = 'range';
      input.min = 0;
      input.max = max;
      input.value = value;
      input.setAttribute('aria-label',title(key));
      return input;
    }
    function figure(key) {
      const fig = node('figure');
      fig.append(node('figcaption',title(key)));
      grid.append(fig);
      return fig;
    }
    function surface(parent,key) {
      const canvas = node('canvas',null,'pixel-' + key);
      canvas.setAttribute('aria-label',title(key));
      parent.append(canvas);
      return canvas;
    }
    const splitFig = figure('split');
    const split = surface(splitFig,'splitView');
    const divider = slider('divider',100,50);
    const splitBar = node('div',null,'pixel-line');
    const left = node('span'), right = node('span');
    splitBar.append(left,divider,right);
    splitFig.append(splitBar);
    const heatFig = figure('heat');
    const map = node('div',null,'pixel-map');
    heatFig.append(map);
    const heat = surface(map,'heatView');
    const marker = node('i');
    map.append(marker);
    const legend = node('div',null,'pixel-line');
    legend.append(node('span','0'),node('i',null,'pixel-scale'),node('span',title('high')));
    heatFig.append(legend);
    const lensFig = figure('lens');
    const lensLabels = [node('span'),node('span')];
    const lenses = ['first','second'].map((key,i) => {
      const tile = node('div',null,'pixel-tile');
      lensFig.append(tile);
      const canvas = surface(tile,key);
      tile.append(lensLabels[i]);
      return canvas;
    });
    const coords = node('div',null,'pixel-coords');
    const x = slider('coordX',479,240), y = slider('coordY',299,150);
    const readout = node('span');
    for (const [axis,input] of [['X',x],['Y',y]]) {
      const label = node('label',axis);
      label.append(input);
      coords.append(label);
    }
    coords.append(readout);
    panel.append(coords);

    let frames, pixels, width, height;
    function drawSplit() {
      if (!frames) return;
      const ctx = split.getContext('2d');
      const cut = Math.round(width * divider.value / 100);
      ctx.clearRect(0,0,width,height);
      if (cut) ctx.drawImage(frames[0],0,0,cut,height,0,0,cut,height);
      if (cut < width) ctx.drawImage(frames[1],cut,0,width-cut,height,cut,0,width-cut,height);
      if (cut && cut < width) {
        ctx.fillStyle = '#0009';
        ctx.fillRect(cut-2,0,4,height);
        ctx.fillStyle = '#fff';
        ctx.fillRect(cut-1,0,2,height);
      }
      divider.setAttribute('aria-valuetext',divider.value + '%');
    }
    function delta(i) {
      const [a,b] = pixels;
      return Math.max(Math.abs(a[i]-b[i]),Math.abs(a[i+1]-b[i+1]),
        Math.abs(a[i+2]-b[i+2]),Math.abs(a[i+3]-b[i+3]));
    }
    function drawHeat() {
      if (!frames) return;
      const ctx = heat.getContext('2d');
      const image = ctx.createImageData(width,height);
      const palette = [[12,19,38],[36,113,240],[23,220,199],[255,220,79],[255,65,68]];
      const scale = Number(gain.value) * 4 / 255;
      const colors = new Uint8ClampedArray(256*4);
      for (let d=0;d<256;d++) {
        const v = Math.min(4,d*scale), k = Math.min(3,Math.floor(v));
        for (let c=0;c<3;c++) colors[4*d+c] = palette[k][c] + (palette[k+1][c]-palette[k][c])*(v-k);
        colors[4*d+3] = 255;
      }
      const lookup = new Uint32Array(colors.buffer);
      const output = new Uint32Array(image.data.buffer);
      let max = 0;
      for (let i=0; i<image.data.length; i+=4) {
        const d = delta(i);
        max = Math.max(max,d);
        output[i/4] = lookup[d];
      }
      ctx.putImageData(image,0,0);
      peak.textContent = title('peak') + ' ' + max + ' / 255';
    }
    function drawLens() {
      if (!frames) return;
      const px = +x.value, py = +y.value;
      marker.style.left = (px+.5)/width*100 + '%';
      marker.style.top = (py+.5)/height*100 + '%';
      const offset = (py*width+px)*4;
      const values = pixels.map((data,i) => {
        const canvas = lenses[i], ctx = canvas.getContext('2d');
        const cx = canvas.width/2, cy = canvas.height/2, z = +zoom.value;
        ctx.clearRect(0,0,canvas.width,canvas.height);
        ctx.imageSmoothingEnabled = false;
        ctx.drawImage(frames[i],cx-(px+.5)*z,cy-(py+.5)*z,width*z,height*z);
        ctx.strokeStyle = '#000';
        ctx.lineWidth = 3;
        ctx.strokeRect(cx-z/2,cy-z/2,z,z);
        ctx.strokeStyle = '#fff';
        ctx.lineWidth = 1;
        ctx.strokeRect(cx-z/2,cy-z/2,z,z);
        const rgba = data.subarray(offset,offset+(data[offset+3] === 255 ? 3 : 4));
        return '#' + Array.from(rgba,n => n.toString(16).padStart(2,'0')).join('').toUpperCase();
      });
      readout.textContent = '(' + px + ', ' + py + ')   ' + values.join(' → ') + '   Δ ' + delta(offset);
    }
    function point(event) {
      if (!frames) return;
      const rect = event.currentTarget.getBoundingClientRect();
      const u = Math.max(0,Math.min(1,(event.clientX-rect.left)/rect.width));
      x.value = Math.floor(u*width);
      y.value = Math.floor((event.clientY-rect.top)*height/rect.height);
      if (event.currentTarget === split && split.hasPointerCapture(event.pointerId)) {
        divider.value = Math.round(u*100);
        drawSplit();
      }
      drawLens();
    }
    for (const canvas of [split,heat]) {
      canvas.onpointerdown = event => { canvas.setPointerCapture(event.pointerId); point(event); };
      canvas.onpointermove = point;
    }
    divider.oninput = drawSplit;
    x.oninput = y.oninput = zoom.onchange = drawLens;
    gain.onchange = drawHeat;
    pair.onchange = scheduleDraw;
    function clear() {
      frames = pixels = null;
      panel.hidden = true;
      status.textContent = '';
      for (const canvas of [split,heat,...lenses]) canvas.width = 0;
    }
    function close() {
      toggle.setAttribute('aria-expanded','false');
      clear();
    }
    close();
    toggle.onclick = () => {
      if (toggle.getAttribute('aria-expanded') === 'true') return close();
      toggle.setAttribute('aria-expanded','true');
      scheduleDraw();
    };
    function refresh(sources,failed = false) {
      if (toggle.getAttribute('aria-expanded') !== 'true') return;
      if (!sources) {
        clear();
        status.textContent = text(failed ? 'missing' : 'loading');
        return;
      }
      try {
        const indices = pairs[pair.value];
        const [a,b] = indices.map(i => sources[i]);
        left.textContent = lensLabels[0].textContent = labels[indices[0]];
        right.textContent = lensLabels[1].textContent = labels[indices[1]];
        if (!frames || width !== a.width || height !== a.height) {
          const u = +x.value/(+x.max+1), v = +y.value/(+y.max+1);
          width = a.width;
          height = a.height;
          x.max = width-1;
          y.max = height-1;
          x.value = Math.floor(u*width);
          y.value = Math.floor(v*height);
          frames = [node('canvas'),node('canvas')];
          for (const c of [split,heat,...frames]) { c.width = width; c.height = height; }
          for (const c of lenses) { c.width = 240; c.height = 144; }
        }
        pixels = [a,b].map((source,i) => {
          const ctx = frames[i].getContext('2d',{willReadFrequently:true});
          ctx.globalCompositeOperation = 'copy';
          ctx.drawImage(source,0,0,width,height);
          return ctx.getImageData(0,0,width,height).data;
        });
        drawSplit();
        drawHeat();
        drawLens();
        status.textContent = '';
        panel.hidden = false;
      } catch {
        clear();
        status.textContent = text('missing');
      }
    }
    return {root,refresh,close};
  }

  function parameterPicker(entry, name) {
    const box = node('fieldset', null, 'param-picker');
    const legend = node('legend',t('diff.parameters') + ' · ' + name);
    const header = node('div',null,'param-header');
    const choices = node('div',null,'param-choices');
    const source = node('select');
    source.setAttribute('aria-label', t('diff.source'));
    const apply = node('button',null,'btn btn-primary btn-sm param-apply');
    apply.type = 'button';
    const sources = [entry.left,entry.right];
    for (const [i, layer] of sources.entries()) {
      if (layer && !panes[i].item.current) {
        source.add(new Option(t('diff.from',{side:panes[i].side}), String(i)));
      }
    }
    if (!source.options.length) return null;
    const selected = new Set();
    const summary = node('span',null,'param-summary');
    summary.setAttribute('role','status');
    const cancel = node('button',t('diff.cancelPreview'),'btn btn-secondary btn-sm');
    cancel.type = 'button';
    header.append(source, summary, cancel, apply);
    const preview = node('div', null, 'merge-preview');
    const cards = node('div', null, 'merge-cards');
    const canvases = ['original','live','result'].map(key => {
      const title = t('diff.' + key);
      const card = node('figure');
      const canvas = node('canvas');
      canvas.width = 480;
      canvas.height = 300;
      canvas.setAttribute('aria-label',title);
      card.append(node('figcaption',title),canvas);
      cards.append(card);
      return canvas;
    });
    const clock = node('label',null,'merge-time');
    const seek = node('input');
    seek.type = 'range';
    seek.min = time.min;
    seek.step = time.step;
    seek.setAttribute('aria-label',text('time') + ' · ' + name);
    seek.oninput = () => {
      time.value = seek.value;
      scheduleDraw();
    };
    const seconds = node('span');
    clock.append(node('span',text('time')),seek,seconds);
    const tools = comparisonTools(['original','live','result'].map(key => t('diff.' + key)));
    preview.append(cards,clock,tools.root);
    box.append(legend, header, preview, choices);

    const live = lookup(currentId());
    let merged;
    function copy(index, canvas) {
      const target = canvases[index];
      const ctx = target.getContext('2d');
      ctx.globalCompositeOperation = 'copy';
      ctx.drawImage(canvas,0,0,target.width,target.height);
    }
    box.drawMerge = () => {
      if (preview.hidden) return;
      seek.max = time.max;
      seek.value = time.value;
      seconds.textContent = Number(time.value).toFixed(2) + ' s';
      const original = panes[Number(source.value)];
      if (!original.theme || !scratch.theme) {
        apply.disabled = true;
        cards.style.visibility = 'hidden';
        tools.refresh(null, original.failed || scratch.failed);
        summary.textContent = text(original.failed || scratch.failed ? 'missing' : 'loading');
        return;
      }
      try {
        // Copy GL buffers within this frame, before the browser discards them.
        copy(0, original.canvas);
        scratch.canvas.style.width = original.canvas.clientWidth + 'px';
        scratch.canvas.style.height = original.canvas.clientHeight + 'px';
        draw(scratch);
        copy(1, scratch.canvas);
        if (merged) draw({...scratch, theme:merged, item:{...live,mode:8}});
        copy(2, merged ? scratch.canvas : canvases[1]);
        tools.refresh(canvases);
        cards.style.visibility = '';
        if (summary.textContent !== t('diff.direction')) summary.textContent = t('diff.direction');
        apply.disabled = !selected.size;
      } catch {
        cards.style.visibility = 'hidden';
        tools.refresh(null, true);
        summary.textContent = text('missing');
        apply.disabled = true;
      }
    };
    function update() {
      apply.disabled = true;
      cancel.disabled = !selected.size;
      apply.textContent = t('diff.apply',{count:selected.size});
      preview.hidden = cancel.hidden = apply.hidden;
      summary.textContent = '';
      if (apply.hidden) return;
      const side = Number(source.value);
      try {
        merged = selected.size ? previewParameters(panes[side].item, sources[side].index, selected, live) : null;
        if (scratch.item !== live) {
          scratch.canvas.setAttribute('aria-hidden','true');
          scratch.canvas.style.cssText = 'position:fixed;left:0;top:0;visibility:hidden;pointer-events:none';
          dialog.append(scratch.canvas);
          showPreview(scratch, live);
        }
        scheduleDraw();
      } catch (error) {
        preview.hidden = true;
        summary.textContent = error.message;
      }
    }
    function populate() {
      choices.replaceChildren();
      selected.clear();
      cards.style.visibility = 'hidden';
      const side = Number(source.value);
      const plan = window.CohavoraVersionDiff.parameterPlan(
        panes[side].item, sources[side].index, lookup(currentId()));
      if (plan.error || !plan.options.length) {
        choices.textContent = t('diff.' + (plan.error || 'noParameters'));
        apply.hidden = true;
        update();
        return;
      }
      apply.hidden = false;
      for (const option of plan.options) {
        const {field, at, token, before, after} = option;
        const label = node('label');
        const input = node('input');
        input.type = 'checkbox';
        input.value = token;
        const isFrame = field === 'keyframes';
        const isStop = field === 'gradientStops';
        const position = at === null ? '' : ' · ' + (isStop ? at : at / 10) + '%';
        const title = field === 'opacity' ? t('diff.baseOpacity') : fieldName(field);
        label.append(input, node('strong',title + position));
        if (isFrame) {
          const action = !after ? 'dropFrame' : !before ? 'insertFrame' : 'replaceFrame';
          const change = node('span',t('diff.' + action));
          change.className = 'param-frame';
          if (before && after) {
            const keys = new Set([...Object.keys(before), ...Object.keys(after)]);
            const props = [...keys].filter(k => JSON.stringify(before[k]) !== JSON.stringify(after[k]));
            change.textContent += ' · ' + props.map(fieldName).join(' · ');
          }
          label.append(change);
        } else {
          const value = v => isStop ? v?.color : v;
          const format = field === 'frameOpacity' ? 'opacity' : field;
          label.append(valueCell(format,value(before)), node('span','→'),
            after === undefined ? node('span',t('diff.dropStop')) : valueCell(format,value(after)));
        }
        input.onchange = () => {
          if (input.checked) selected.add(token);
          else selected.delete(token);
          if (input.checked && (isFrame || field === 'frameOpacity')) time.value = at * (live.duration || 8) / 1000;
          if (isFrame) {
            const part = choices.querySelector('input[value="frameOpacity:' + at + '"]');
            if (part) {
              part.disabled = input.checked;
              part.checked = false;
              selected.delete(part.value);
            }
          }
          update();
        };
        choices.append(label);
      }
      update();
    }
    source.onchange = populate;
    cancel.onclick = () => { populate(); source.focus(); };
    apply.onclick = () => {
      const side = Number(source.value);
      action(panes[side], 'parameters', sources[side].index, new Set(selected));
    };
    populate();
    return box;
  }

  function diffRow(entry) {
    const {left,right,kind,changes} = entry;
    const layer = right || left;
    const name = layer.fields.title || t('layerType.' + layer.fields.type);
    const row = node('div',null,'diff-row');
    row.dataset.kind = kind;
    const details = node('details');
    const heading = node('summary');
    const position = (left ? 'A' + (left.index + 1) : '—') + ' → ' + (right ? 'B' + (right.index + 1) : '—');
    heading.append(node('small',t('diff.' + kind)),node('strong',name),node('span',position));
    if (changes.length) heading.append(node('span',String(changes.length),'pill'));
    details.append(heading);
    details.ontoggle = () => {
      if (!details.open) return;
      if (details.querySelector('dl')) return scheduleDraw();
      const values = changes.length ? changes : ['type','colorStart','colorEnd','opacity','visible','count']
        .map(key => ({path:[key], a:left?.fields[key], b:right?.fields[key]}));
      details.append(fieldsView(values));
      const picker = parameterPicker(entry, name);
      if (picker) details.append(picker);
    };
    const actions = node('div',null,'diff-actions');
    for (const [side,source] of [[0,left],[1,right]]) {
      const pane = panes[side];
      if (!source || pane.item.current) continue;
      const label = t('diff.restore', {side:pane.side});
      const button = node('button',label,'btn btn-secondary btn-xs');
      button.type = 'button';
      button.dataset.side = pane.side;
      button.setAttribute('aria-label',label + ' · ' + name + ' · ' + position);
      button.onclick = () => action(pane, 'layer', source.index);
      actions.append(button);
    }
    row.append(details,actions);
    return row;
  }

  async function refreshDiff() {
    const request = ++diffRequest;
    diffRows.replaceChildren();
    if (!panes.every(p => p.item)) return;
    counts.textContent = text('loading');
    try {
      const {entries,rows} = await window.CohavoraVersionDiff.analyze(panes[0].item, panes[1].item);
      if (request !== diffRequest || !dialog.open) return;
      const total = kind => entries.filter(e => e.kind === kind).length;
      counts.textContent = ['added','removed','modified','same'].map(k => t('diff.' + k) + ' ' + total(k)).join('  ·  ');
      if (rows.length) {
        const global = node('details',null,'diff-global');
        global.append(node('summary',t('diff.global') + ' · ' + rows.length),fieldsView(rows));
        diffRows.append(global);
      }
      entries.sort((a,b) => Number(a.kind === 'same') - Number(b.kind === 'same'));
      diffRows.append(...entries.map(diffRow));
      if (!rows.length && !entries.length) counts.textContent = t('diff.same');
    } catch {
      if (request === diffRequest) counts.textContent = text('failed');
    }
  }

  async function action(pane, key, layerIndex, selected) {
    if (busy) return;
    const item = lookup(pane.select.value);
    const label = pane.name.value.trim();
    if (key === 'save' && !label) {
      status.textContent = text('empty');
      pane.name.focus();
      return;
    }
    if (key === 'remove' && !confirm(text('confirm', {name:item.label}))) return;
    const focus = document.activeElement;
    busy = true;
    diffRows.inert = true;
    dialog.setAttribute('aria-busy','true');
    dialog.querySelector('.version-columns').inert = true;
    document.getElementById('version-close').disabled = true;
    status.textContent = text('loading');
    try {
      if (key === 'parameters') {
        if (restoreParameters(item, layerIndex, selected, lookup(currentId()))) dialog.close();
      } else if (key === 'layer') {
        if (await restoreLayer(item, layerIndex)) dialog.close();
      } else if (key === 'export') {
        const success = await exportPackage(item, labelFor(item));
        status.textContent = text(success ? 'exported' : 'hint');
      } else if (key === 'restore') {
        if (await restore(item)) dialog.close();
        else status.textContent = text('failed');
      } else {
        const {current, index, ...data} = item;
        const entry = {...structuredClone(data), version:1, id:item.id || 'snapshot:' + crypto.randomUUID(),
          created:item.created || Date.now(), label:key === 'save' ? label : item.label || label || labelFor(item),
          pinned:key === 'pin' ? !item.pinned : !!item.pinned};
        await persist(entry, key === 'remove');
        if (dialog.open) {
          for (const p of panes) options(p, p === pane ? entry.id : p.select.value);
          status.textContent = text('done');
        }
      }
    } catch (err) {
      status.textContent = (key === 'layer' || key === 'parameters') ? err.message : text('failed') + ' ' + err.message;
      status.scrollIntoView({block:'nearest'});
    } finally {
      diffRows.inert = false;
      busy = false;
      dialog.removeAttribute('aria-busy');
      dialog.querySelector('.version-columns').inert = false;
      document.getElementById('version-close').disabled = false;
      if (dialog.open) {
        if (key === 'layer' || key === 'parameters') focus.focus();
        else (pane.actions[key].hidden ? pane.select : pane.actions[key]).focus();
      }
    }
  }

  for (const side of ['A','B']) {
    const root = document.getElementById('version-pane').content.firstElementChild.cloneNode(true);
    const pane = {root, side, select:root.querySelector('select'), name:root.querySelector('input'),
      message:root.querySelector('.version-picture span'), canvas:root.querySelector('canvas'), actions:{}, request:0};
    root.querySelector('b').textContent = side;
    pane.select.onchange = () => updatePane(pane);
    for (const button of root.querySelectorAll('[data-act]')) {
      pane.actions[button.dataset.act] = button;
      button.onclick = () => action(pane, button.dataset.act);
    }
    pane.name.onkeydown = e => {
      if (e.key === 'Enter' && !e.isComposing) action(pane, 'save');
    };
    dialog.querySelector('.version-columns').append(root);
    panes.push(pane);
  }

  const compare = comparisonTools(['A','B']);
  dialog.querySelector('.version-scrub').after(compare.root);
  const resize = new ResizeObserver(scheduleDraw);
  time.oninput = scheduleDraw;
  opener.onclick = () => {
    if (busy || !ready()) return showToast(text('loading'));
    history().forEach((item,index) => steps.set('step:' + index, {...item,index}));
    const current = currentId();
    const previous = 'step:' + (steps.get(current).index - 1);
    const alternate = steps.has(previous) ? previous : [...steps.keys()].find(id => id !== current);
    time.value = 0;
    status.textContent = text('hint');
    dialog.showModal();
    options(panes[0], alternate || library.keys().next().value || current);
    options(panes[1], current);
    panes.forEach(p => resize.observe(p.canvas));
  };
  document.getElementById('version-close').onclick = () => dialog.close();
  dialog.onkeydown = e => e.stopPropagation();
  dialog.oncancel = e => { if (busy) e.preventDefault(); };
  dialog.onclose = () => {
    resize.disconnect();
    compare.close();
    cancelAnimationFrame(frame);
    frame = 0;
    steps.clear();
    ++diffRequest;
    diffRows.replaceChildren();
    for (const pane of [...panes,scratch]) {
      pane.request++;
      const gl = pane.renderer?.gl;
      pane.renderer?.dispose();
      gl?.getExtension('WEBGL_lose_context')?.loseContext();
      // A deliberately lost canvas cannot host the next comparison.
      const next = pane.canvas.cloneNode(false);
      if (pane === scratch) pane.canvas.remove();
      else pane.canvas.replaceWith(next);
      pane.canvas = next;
      pane.theme = pane.renderer = pane.item = null;
    }
  };
  return {load};
};
