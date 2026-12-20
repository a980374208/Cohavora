// Copyright 2026 Cohavora Authors.
// SPDX-License-Identifier: Apache-2.0

'use strict';

// Identity lives in editor snapshots only. Never write editor IDs into a theme package.
window.CohavoraVersionDiff = (() => {
  const assets = new WeakMap();
  function assetKey(blob) {
    if (!blob) return Promise.resolve('');
    if (!assets.has(blob)) assets.set(blob, blob.arrayBuffer()
      .then(bytes => crypto.subtle.digest('SHA-256', bytes))
      .then(bytes => Array.from(new Uint8Array(bytes), b => b.toString(16).padStart(2,'0')).join('')));
    return assets.get(blob);
  }

  function layers(item) {
    return JSON.parse(item.theme).layers.map((layer, index) => {
      const motion = item.motion?.[index];
      const fields = window.CohavoraZipBake.createDefaultLayer(layer.type, layer);
      delete fields.gradientUniforms;
      fields.keyframes = motion?.keys ?? fields.keyframes ?? [];
      fields.gradientStops = motion?.stops ?? fields.gradientStops ?? [];
      fields.behavior = motion?.behavior ?? null;
      if (layer.type === 'image') {
        fields.blur = item.blur;
        fields.brightness = item.brightness;
      }
      return {fields, index, id:item.layerIds?.[index]};
    });
  }

  // Legacy versions have no IDs. Use a unique type/name pair, never the list position.
  function match(a, b) {
    const pairs = new Map();
    for (const left of a) {
      const exact = left.id && b.find(r => r.id === left.id);
      if (exact) pairs.set(left,exact);
    }
    const same = (l,r) => l.fields.type === r.fields.type && l.fields.title === r.fields.title;
    for (const left of a) {
      if (pairs.has(left)) continue;
      const candidates = b.filter(r => same(left,r));
      const right = candidates[0];
      if (candidates.length === 1 && (!left.id || !right.id) &&
          a.filter(l => same(l,right)).length === 1 && ![...pairs.values()].includes(right)) {
        pairs.set(left,right);
      }
    }
    return pairs;
  }

  function destination(source, index, live) {
    const a = layers(source), b = layers(live);
    const pairs = match(a,b);
    const existing = pairs.get(a[index])?.index ?? -1;
    const before = a.slice(0,index).reverse().find(l => pairs.has(l));
    const after = a.slice(index+1).find(l => pairs.has(l));
    const anchor = after ? pairs.get(after).index : before ? pairs.get(before).index + 1 : index;
    const insert = Math.max(0, anchor - Number(existing >= 0 && existing < anchor));
    const moved = existing >= 0 && existing !== index && [...pairs].some(([l,r]) => (l.index-index)*(r.index-existing) < 0);
    return {existing, insert: existing >= 0 && !moved ? existing : insert};
  }

  function compareFields(rows, a, b, path = []) {
    if (Object.is(a,b)) return;
    const field = path.at(-1);
    if (field === 'keyframes' || field === 'gradientStops') {
      const key = field === 'keyframes' ? 'at' : 'pos';
      const left = new Map((a || []).map(x => [x[key], x]));
      const right = new Map((b || []).map(x => [x[key], x]));
      for (const pos of [...new Set([...left.keys(), ...right.keys()])].sort((x,y) => x-y)) {
        const label = key === 'at' ? (pos / 10) + '%' : pos + '%';
        compareFields(rows, left.get(pos), right.get(pos), [...path, label]);
      }
    } else if ([a,b].some(v => v && typeof v === 'object' && !Array.isArray(v))) {
      for (const k of new Set([...Object.keys(a || {}), ...Object.keys(b || {})])) {
        compareFields(rows, a?.[k], b?.[k], [...path,k]);
      }
    } else if (JSON.stringify(a) !== JSON.stringify(b)) {
      rows.push({path, a, b});
    }
  }

  async function analyze(left,right) {
    const a = layers(left), b = layers(right);
    const pairs = match(a,b);
    const matched = new Set(pairs.values());
    const rows = [];
    const previous = JSON.parse(left.theme), next = JSON.parse(right.theme);
    for (const key of ['background','tonePolicy','glass']) compareFields(rows, previous[key], next[key], [key]);
    for (const key of ['duration','loop','mode','tone','intensity']) compareFields(rows,left[key],right[key],[key]);
    const entries = a.map(l => ({left:l, right:pairs.get(l)}));
    for (const r of b) if (!matched.has(r)) entries.push({right:r});
    for (const entry of entries) {
      const {left:l, right:r} = entry;
      const changes = entry.changes = [];
      if (!l || !r) {
        entry.kind = l ? 'removed' : 'added';
        continue;
      }
      compareFields(changes, l.fields, r.fields);
      if (l.index !== r.index && [...pairs].some(([x,y]) => (x.index-l.index)*(y.index-r.index) < 0)) {
        changes.unshift({path:['order'], a:l.index+1, b:r.index+1});
      }
      if (l.fields.type === 'image' && r.fields.type === 'image') {
        const [first, second] = await Promise.all([assetKey(left.blob), assetKey(right.blob)]);
        if (first !== second) {
          const describe = (item,key) => key ? [item.name,key.slice(0,8)].filter(Boolean).join(' · ') : undefined;
          changes.push({path:['wallpaper'], a:describe(left, first), b:describe(right, second)});
        }
      }
      entry.kind = changes.length ? 'modified' : 'same';
    }
    return {entries,rows};
  }

  // Compare against the live document even when A and B are both older versions.
  // Selection tokens are resolved again at commit; they never supply arbitrary property paths.
  function parameterPlan(source, index, live) {
    const a = layers(source), b = layers(live);
    const from = a[index], target = match(a,b).get(from);
    if (!from || !target || from.fields.type !== target.fields.type) return {error:'missingTarget'};
    if (target.fields.locked) return {error:'lockedTarget'};
    const options = [];
    function add(field, before, after, at = null) {
      if (JSON.stringify(before) !== JSON.stringify(after)) {
        options.push({field, before, after, at, token:field + ':' + (at ?? '')});
      }
    }
    for (const key of ['colorStart','colorEnd','opacity']) add(key,target.fields[key],from.fields[key]);
    for (const field of ['gradientStops','keyframes']) {
      if (field === 'gradientStops' && target.fields.type !== 'gradient') continue;
      const position = field === 'keyframes' ? 'at' : 'pos';
      const table = layer => new Map(layer.fields[field].map(item => [item[position],item]));
      const current = table(target), saved = table(from);
      for (const at of [...new Set([...current.keys(),...saved.keys()])].sort((x,y) => x-y)) {
        const before = current.get(at), after = saved.get(at);
        add(field,before,after,at);
        if (field === 'keyframes' && before && after &&
            (!before.props || before.props.includes('opacity')) && (!after.props || after.props.includes('opacity'))) {
          add('frameOpacity',before.opacity,after.opacity,at);
        }
      }
    }
    return {index:target.index, options};
  }

  function parameterPatch(plan, selected, motion) {
    const changes = plan.options.filter(option => selected.has(option.token));
    if (!changes.length || changes.length !== selected.size) return {error:'stale'};
    const fields = {};
    const next = structuredClone(motion);
    for (const {field,at,after} of changes) {
      if (at === null) {
        fields[field] = after;
      } else if (field === 'frameOpacity') {
        if (selected.has('keyframes:' + at)) continue;
        next.keys.find(key => key.at === at).opacity = after;
      } else {
        const isKey = field === 'keyframes';
        const list = isKey ? next.keys : next.stops;
        const pos = isKey ? 'at' : 'pos';
        const i = list.findIndex(item => item[pos] === at);
        if (i >= 0) list.splice(i,1);
        if (after) list.push(structuredClone(after));
        list.sort((x,y) => x[pos] - y[pos]);
      }
    }
    const limits = window.CohavoraClientTheme.limits;
    if (next.stops.length > limits.maxGradientStops || next.keys.length > limits.maxKeyframesPerLayer) {
      return {error:'capacity'};
    }
    return {fields, motion:next, changes};
  }

  return {analyze, destination, assetKey, parameterPlan, parameterPatch};
})();
