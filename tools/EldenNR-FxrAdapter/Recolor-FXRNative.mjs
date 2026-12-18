import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {FXR, ActionData} from '@cccode/fxr';

// Private tinted copy of an existing FXR that keeps the original storage.
// The tool works on the typed JSON of each action: it first probes which color
// floats own a physical storage word (constant One/Zero encodings have none),
// then places the target hue on one writable color property per action (the
// primary, or a secondary multiplier when the primary has no storage), turns
// the other writable multipliers neutral, and rewrites only those words plus
// the header ID. No whole-effect serialization, resampling or property-type
// conversion occurs. This proves the edit scope, not in-game appearance.

const KEYS = ['source','output','report','expectedSourceSha256','sourceId','targetId','palette','secondary','maxProbes'];
const hash = b => crypto.createHash('sha256').update(b).digest('hex');
const read = b => FXR.read(b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength));
const f32 = x => Math.fround(x);
const SENTINEL = f32(4321.125);
const key = p => JSON.stringify(p);

function diff(a, b, p = [], out = []) {
  if (a && b && typeof a === 'object' && typeof b === 'object') {
    assert.deepEqual(Object.keys(a), Object.keys(b), `Typed topology changed at ${p.join('.')}`);
    for (const k of Object.keys(a)) diff(a[k], b[k], [...p, Array.isArray(a) ? Number(k) : k], out);
  } else if (!Object.is(a, b)) out.push({path: p, before: a, after: b});
  return out;
}
const getAt = (o, p) => p.reduce((x, k) => x[k], o);
const setAt = (o, p, v) => { const last = p.at(-1); getAt(o, p.slice(0, -1))[last] = v; };
const blendOf = a => typeof a.blendMode === 'number' ? a.blendMode : (a.blendMode && typeof a.blendMode.value === 'number' ? a.blendMode.value : null);

// Library BlendMode: 1 Source, 2 Normal and 6 Normal-like use the normal
// palette; 3 Multiply and 5 Subtract are left untouched (a tint inverts there);
// 0/4/7 additive-like and blendless lights use the additive/light palette.
function paletteFor(action, pal) {
  if (action.type === 609 || action.type === 610) return pal.light ?? pal.additive;
  const blend = blendOf(action);
  if (blend === 3 || blend === 5) return null;
  return blend === 1 || blend === 2 || blend === 6 ? pal.normal : pal.additive;
}

// A cell is one stored RGB color: three channel path lists (one path per
// stored float that carries that channel) and its original RGB value.
function cellsOf(prop, base) {
  const isVec4 = v => Array.isArray(v) && v.length === 4 && v.every(x => typeof x === 'number');
  if (isVec4(prop)) return {cells: [{rgb: prop.slice(0, 3), channels: [0, 1, 2].map(i => [[...base, i]])}]};
  if (prop && isVec4(prop.value)) return {cells: [{rgb: prop.value.slice(0, 3), channels: [0, 1, 2].map(i => [[...base, 'value', i]])}]};
  if (prop && Array.isArray(prop.keyframes)) {
    if (!prop.keyframes.every(k => isVec4(k.value))) return {kept: 'keyframe-shape'};
    if (prop.keyframes.some(k => Object.keys(k).some(x => !['position','value'].includes(x)))) return {kept: 'vector-tangents'};
    return {cells: prop.keyframes.map((k, i) => ({rgb: k.value.slice(0, 3), channels: [0, 1, 2].map(c => [[...base, 'keyframes', i, 'value', c]])}))};
  }
  if (prop && Array.isArray(prop.components) && prop.components.length === 4) {
    const rgb = prop.components.slice(0, 3);
    if (!rgb.every(ch => ch.length > 0 && ch.every(k => Object.is(k.value, ch[0].value)))) return {kept: 'animated-components'};
    return {cells: [{rgb: rgb.map(ch => ch[0].value), channels: rgb.map((ch, c) => ch.map((_, j) => [...base, 'components', c, j, 'value']))}]};
  }
  if (typeof prop === 'number') return {cells: []};
  return {kept: 'unknown-shape'};
}

function* actionsOf(node, p = []) {
  if (!node || typeof node !== 'object') return;
  if (typeof node.type === 'number' && ActionData[node.type]?.props) yield {action: node, path: p};
  for (const [k, v] of Object.entries(node)) if (v && typeof v === 'object') yield* actionsOf(v, [...p, Array.isArray(node) ? Number(k) : k]);
}

export async function recolorNative(cfg) {
  for (const k of Object.keys(cfg)) assert(KEYS.includes(k), `Unknown field ${k}`);
  for (const k of ['source','output','report','expectedSourceSha256']) assert(typeof cfg[k] === 'string' && cfg[k], `${k} required`);
  assert(Number.isInteger(cfg.sourceId) && Number.isInteger(cfg.targetId) && cfg.targetId > 0 && cfg.targetId < 0x7fffffff && cfg.targetId !== cfg.sourceId, 'Distinct runtime IDs required');
  assert.equal(path.basename(cfg.output), `f${String(cfg.targetId).padStart(9,'0')}.fxr`, 'Runtime ID and filename differ');
  assert.notEqual(path.resolve(cfg.source), path.resolve(cfg.output), 'In-place edits forbidden');
  const pal = cfg.palette;
  for (const k of ['additive','normal']) assert(Array.isArray(pal?.[k]) && pal[k].length === 3 && pal[k].every(x => Number.isFinite(x) && x >= 0), `palette.${k} rgb required`);
  if (pal.light !== undefined) assert(Array.isArray(pal.light) && pal.light.length === 3 && pal.light.every(x => Number.isFinite(x) && x >= 0));
  // optional bloom hue: bloomColor of a recolored action takes this hue at its original peak instead of the
  // secondary rule (luma turned a tinted bloom gray); absent = old behavior
  if (pal.bloom !== undefined) assert(Array.isArray(pal.bloom) && pal.bloom.length === 3 && pal.bloom.every(x => Number.isFinite(x) && x >= 0), 'palette.bloom rgb');
  const secondary = cfg.secondary ?? 'luma';
  assert(['luma','keep'].includes(secondary), 'secondary must be luma or keep');
  const maxProbes = cfg.maxProbes ?? 20000;
  assert(!(await fs.stat(cfg.output).catch(() => null)), 'Output exists');
  assert(!(await fs.stat(cfg.report).catch(() => null)), 'Report exists');

  const source = await fs.readFile(cfg.source);
  assert.equal(hash(source), cfg.expectedSourceSha256.toLowerCase(), 'Stale input');
  assert.equal(source.readUInt32LE(0), 0x00525846, 'Expected little-endian FXR');
  assert.equal(source.readInt32LE(12), cfg.sourceId, 'Header contract differs');
  const before = read(source).toJSON();
  assert.equal(before.id, cfg.sourceId, 'Source runtime ID differs');

  // 1. Enumerate color properties of every action.
  const actions = [], kept = [];
  for (const {action, path: ap} of actionsOf(before.root, ['root'])) {
    const t = paletteFor(action, pal), props = [];
    for (const [prop, def] of Object.entries(ActionData[action.type].props)) {
      if (!def || typeof def !== 'object' || !def.color || !(prop in action)) continue;
      const c = cellsOf(action[prop], [...ap, prop]);
      if (c.kept) { kept.push({action: ap.join('.'), prop, reason: c.kept}); continue; }
      if (c.cells.length) props.push({prop, primary: def.color === 1, cells: c.cells});
    }
    if (props.length && t) actions.push({path: ap, type: action.type, palette: t, props});
  }

  // 2. Probe which color floats own a storage word.
  const words = new Set();
  for (const a of actions) for (const p of a.props) for (const c of p.cells) for (const ch of c.channels) for (const q of ch) {
    const b = Buffer.alloc(4); b.writeFloatLE(getAt(before, q)); words.add(b.toString('hex'));
  }
  const slotOf = new Map(), pathsOfSlot = new Map(); let probes = 0, rejected = 0;
  for (let off = 16; off + 4 <= source.length; off += 4) {
    if (!words.has(source.subarray(off, off + 4).toString('hex'))) continue;
    assert(++probes <= maxProbes, 'Too many candidate slots');
    const probe = Buffer.from(source); probe.writeFloatLE(SENTINEL, off);
    let ds; try { ds = diff(before, read(probe).toJSON()); } catch { rejected++; continue; }
    if (!ds.length || ds.some(d => !Object.is(d.after, SENTINEL))) continue;
    for (const d of ds) { const k = key(d.path); assert(!slotOf.has(k), 'Ambiguous physical owner'); slotOf.set(k, off); }
    pathsOfSlot.set(off, ds.map(d => key(d.path)));
  }
  const writable = cell => cell.channels.every(ch => ch.every(q => slotOf.has(key(q))));

  // 3. Per action: choose the hue carrier, then neutralize other multipliers.
  const mapPrimary = (rgb, t) => { const peak = Math.max(...rgb); return t.map(x => f32(x * peak)); };
  const mapLuma = rgb => { const l = f32(0.3 * rgb[0] + 0.59 * rgb[1] + 0.11 * rgb[2]); return [l, l, l]; };
  const plan = (a, excluded) => {
    const out = new Map();
    const bloomless = a.props.filter(p => p.prop !== 'bloomColor');
    const ordered = [...bloomless.filter(p => p.primary), ...bloomless.filter(p => !p.primary)];
    const carrier = excluded ? null : ordered.find(p => p.cells.every(writable));
    if (!carrier) return {carrier: null, values: out};
    for (const p of a.props) for (const c of p.cells) {
      const target = p === carrier ? mapPrimary(c.rgb, a.palette)
        : p.prop === 'bloomColor' && pal.bloom ? mapPrimary(c.rgb, pal.bloom)
        : (secondary === 'luma' ? mapLuma(c.rgb) : c.rgb);
      c.channels.forEach((ch, i) => { for (const q of ch) if (!Object.is(target[i], getAt(before, q)) && slotOf.has(key(q))) out.set(key(q), target[i]); });
    }
    return {carrier: carrier.prop, values: out};
  };
  const excluded = new Set(); let plans;
  for (let round = 0; round < 64; round++) {
    plans = actions.map((a, i) => ({a, i, ...plan(a, excluded.has(i))}));
    const bySlot = new Map();
    for (const pl of plans) for (const [k, v] of pl.values) {
      const off = slotOf.get(k);
      if (!bySlot.has(off)) bySlot.set(off, []);
      bySlot.get(off).push({i: pl.i, v});
    }
    // A shared word must receive one value from every path it feeds.
    let conflict = false;
    for (const [off, list] of bySlot) {
      const expected = pathsOfSlot.get(off).length;
      const values = new Set(list.map(x => x.v));
      if (values.size > 1 || list.length !== expected) {
        const owners = new Set(list.map(x => x.i));
        const sharers = plans.filter(pl => pl.a.props.some(p => p.cells.some(c => c.channels.some(ch => ch.some(q => slotOf.get(key(q)) === off)))));
        for (const pl of sharers) owners.add(pl.i);
        for (const i of owners) if (!excluded.has(i)) { excluded.add(i); conflict = true; }
      }
    }
    if (!conflict) break;
    assert(round < 63, 'Shared color storage did not converge');
  }

  const desired = structuredClone(before);
  const edits = new Map();
  for (const pl of plans) for (const [k, v] of pl.values) { setAt(desired, JSON.parse(k), v); edits.set(slotOf.get(k), v); }
  assert(edits.size > 0, 'No effective color edit');
  const output = Buffer.from(source), native = [];
  for (const [off, v] of [...edits].sort((x, y) => x[0] - y[0])) {
    const b = Buffer.alloc(4); b.writeFloatLE(v);
    native.push({offset: off, before: source.subarray(off, off + 4).toString('hex'), after: b.toString('hex'), paths: pathsOfSlot.get(off)});
    b.copy(output, off);
  }
  output.writeInt32LE(cfg.targetId, 12); desired.id = cfg.targetId;
  assert.deepEqual(read(output).toJSON(), desired, 'Output changes undeclared typed semantics');
  const inverse = Buffer.from(output);
  for (const e of native) Buffer.from(e.before, 'hex').copy(inverse, e.offset);
  inverse.writeInt32LE(cfg.sourceId, 12);
  assert.deepEqual(inverse, source, 'Byte inverse mismatch');
  let changedBytes = 0; for (let i = 0; i < source.length; i++) if (source[i] !== output[i]) changedBytes++;

  await fs.mkdir(path.dirname(cfg.output), {recursive: true});
  await fs.writeFile(cfg.output, output, {flag: 'wx'});
  const fresh = await fs.readFile(cfg.output);
  assert.deepEqual(fresh, output, 'Disk byte readback differs');
  assert.deepEqual(read(fresh).toJSON(), desired, 'Disk typed readback differs');
  assert.equal(hash(await fs.readFile(cfg.source)), cfg.expectedSourceSha256.toLowerCase(), 'Input changed');

  const carriers = {};
  for (const pl of plans) { const k = pl.carrier ? (pl.a.props.find(p => p.prop === pl.carrier).primary ? 'primary' : 'secondary') : (excluded.has(pl.i) ? 'sharedStorageUntouched' : 'noWritableCarrier'); carriers[k] = (carriers[k] ?? 0) + 1; }
  const report = {status: 'PASS', mode: 'native-storage-recolor', source: cfg.source, output: cfg.output, sourceSha256: hash(source), outputSha256: hash(output), sourceId: cfg.sourceId, targetId: cfg.targetId, palette: pal, secondary, colorActions: actions.length, carriers, keptProperties: kept, nativeSlots: native.length, probes, rejected, changedBytes, bytes: output.length, nativeStoragePreserved: true, inverseBinaryExact: true, nonColorSemanticsExact: true, gameplayVerified: false};
  await fs.mkdir(path.dirname(cfg.report), {recursive: true});
  await fs.writeFile(cfg.report, JSON.stringify({...report, nativeEdits: native}, null, 2), {flag: 'wx'});
  console.log(`NATIVE_RECOLOR_PASS ${cfg.sourceId}->${cfg.targetId} slots=${native.length} actions=${actions.length} carriers=${JSON.stringify(carriers)} kept=${kept.length}`);
  return report;
}

if (import.meta.url === pathToFileURL(process.argv[1] ?? '').href) {
  const [configPath] = process.argv.slice(2);
  assert(configPath, 'Usage: node Recolor-FXRNative.mjs config.json');
  const cfg = JSON.parse((await fs.readFile(configPath, 'utf8')).replace(/^﻿/, ''));
  await recolorNative(cfg);
}

// Shared typed color planning; native-storage behavior is unchanged.
export {paletteFor, cellsOf, actionsOf};
