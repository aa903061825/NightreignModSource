import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import {fileURLToPath} from 'node:url';
import { FXR, Game } from '../../../tools/CCCode-FXR/dist/fxr.js';
import { serializeNightreignFXR } from '../../../tools/EldenNR-FxrAdapter/index.mjs';

const TASK = fileURLToPath(new URL('../', import.meta.url));
const RAW = `${TASK}/vfx/raw`;
const PAYLOAD_SFX = `${TASK}/sfx/payload`;


fs.mkdirSync(PAYLOAD_SFX, { recursive: true });


const q = Math.fround;
const sha = b => crypto.createHash('sha256').update(b).digest('hex');
const loadJson = p => JSON.parse(fs.readFileSync(p, 'utf8').replace(/^\uFEFF/, ''));
const save = (p, v) => {
  fs.mkdirSync(path.dirname(p), { recursive: true });
  fs.writeFileSync(p, typeof v === 'string' ? v : JSON.stringify(v));
};


function readRawFxr(id) {
  const fn = `f${String(id).padStart(9, '0')}.fxr`;
  const b = fs.readFileSync(path.join(RAW, fn));
  const ab = b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength);
  let fxr;
  try { fxr = FXR.read(ab, Game.Nightreign); }
  catch { fxr = FXR.read(ab, Game.EldenRing); }
  for (const act of fxr.root.walkActions(true)) {
    if (act.type === 10500) act.initialSimulationTime = Math.round(act.initialSimulationTime * 30) / 30;
  }
  const nr = serializeNightreignFXR(fxr);
  return FXR.read(nr.buffer.slice(nr.byteOffset, nr.byteOffset + nr.byteLength), Game.Nightreign);
}

function readRawResList(id) {
  const p = path.join(RAW, `f${String(id).padStart(9, '0')}.ffxreslist`);
  return fs.readFileSync(p, 'utf8').split(/\r?\n/).map(s => s.trim()).filter(Boolean);
}

function quantizeFloat32Tree(obj) {
  if (typeof obj === 'number') return Number.isInteger(obj) ? obj : q(obj);
  if (Array.isArray(obj)) return obj.map(quantizeFloat32Tree);
  if (obj && typeof obj === 'object') {
    const out = {};
    for (const [k, v] of Object.entries(obj)) out[k] = quantizeFloat32Tree(v);
    return out;
  }
  return obj;
}

function scaleLightAndRgb(node, rgbScale = 1.0, alphaScale = 1.0, dropLights = false, dropDistortion = false, dropSounds = false) {
  const out = structuredClone(node);
  out.nodes = (out.nodes || []).filter(ch => {
    const c = ch.configs?.[0];
    if (!c) return true;
    const a = c.appearance;
    if (dropLights && a && a.type === 609) return false;
    if (dropDistortion && a && a.type === 608) return false;
    if (dropSounds && (!a) && c.sound) return false;
    return true;
  }).map(ch => scaleLightAndRgb(ch, rgbScale, alphaScale, dropLights, dropDistortion, dropSounds));
  for (const c of out.configs || []) {
    const a = c.appearance;
    if (!a) continue;
    if (typeof a.rgbMultiplier === 'number') a.rgbMultiplier = q(a.rgbMultiplier * rgbScale);
    if (typeof a.alphaMultiplier === 'number') a.alphaMultiplier = q(a.alphaMultiplier * alphaScale);
    if (a.type === 609 && typeof a.diffuseMultiplier === 'number') a.diffuseMultiplier = q(a.diffuseMultiplier * rgbScale);
  }
  return out;
}

function delayNode(node, sec) {
  if (!sec || sec <= 0) return node;
  const out = structuredClone(node);
  for (const c of out.configs || []) {
    if (c.nodeAttributes) {
      c.nodeAttributes.delay = q((c.nodeAttributes.delay || 0) + sec);
    }
  }
  return out;
}

function stripUnsupportedForViewer(node) {
  const c = structuredClone(node);
  c.nodes = (c.nodes || []).filter(ch => {
    if (ch.type === 2001) return false;
    const a = ch.configs?.[0]?.appearance;
    if (!a) return true;
    if (a.type === 609) return true;
    if (a.type === 10300 || a.type === 10012 || a.type === 10014 || a.type === 10015 || a.type === 605) return false;
    return true;
  }).map(stripUnsupportedForViewer);
  return c;
}

function writePrivateFxr(id, fxrObj, resList, previewOut, manifest) {
  fxrObj.id = id;
  const bin = serializeNightreignFXR(fxrObj);
  const fxrName = `f${String(id).padStart(9, '0')}.fxr`;
  const resName = `f${String(id).padStart(9, '0')}.ffxreslist`;
  fs.writeFileSync(path.join(PAYLOAD_SFX, fxrName), Buffer.from(bin));
  const sortedRes = [...new Set(resList)].sort();
  fs.writeFileSync(path.join(PAYLOAD_SFX, resName), sortedRes.join('\r\n') + (sortedRes.length ? '\r\n' : ''), 'utf8');
  // Strict readback check
  const rb = FXR.read(bin.buffer.slice(bin.byteOffset, bin.byteOffset + bin.byteLength), Game.Nightreign);
  if (rb.id !== id) throw new Error(`Readback ID mismatch for ${id}: got ${rb.id}`);
  const rbJson = rb.toJSON();
  previewOut[id] = { ...rbJson, root: stripUnsupportedForViewer(rbJson.root) };
  manifest.push({ id, fxr: fxrName, reslist: resName, bytes: bin.byteLength, sha256: sha(bin), resources: sortedRes.length });
  return rbJson;
}

const previewFxrs = {};
const manifest = [];

// 1. Store original references in previewFxrs for side-by-side comparison
const REF_IDS = [462061,462062,462112,462261,462310,462360,462410,462561,462610,462661,462662,462700,462701,450522,524083,525405];
for (const rid of REF_IDS) {
  const f = readRawFxr(rid);
  const j = f.toJSON();
  previewFxrs[rid] = { ...j, root: stripUnsupportedForViewer(j.root) };
}

// 2. Build 13 scaled 1.35x Magic Cocktail FXRs (7A: 【隐士】强化混合魔法)
const COCKTAIL_SCALE = 1.35;
const SCALED_MAP = [
  [9795110, 462061, 'Pure Fire - Whirlwind Impact 1.35x'],
  [9795111, 462062, 'Pure Fire - Whirlwind Tornado 1.35x'],
  [9795112, 462112, 'Pure Magic - Encircling Burst 1.35x'],
  [9795113, 462261, 'Magic/Fire - Wraith Flame Explosion 1.35x'],
  [9795114, 462310, 'Fire/Lightning - Flamebolt Blast 1.35x'],
  [9795115, 462360, 'Fire/Holy - Warm Torch Aura 1.35x'],
  [9795116, 462410, 'Magic/Lightning - Magic Blade Wave 1.35x'],
  [9795117, 462561, 'Magic/Fire/Lightning - Gravity Orb Blast 1.35x'],
  [9795118, 462610, 'Magic/Fire/Holy - Affinity Breath 1.35x'],
  [9795119, 462661, 'Fire/Lightning/Holy - Lightning Rod Field 1.35x'],
  [9795120, 462662, 'Fire/Lightning/Holy - Lightning Rod Strike 1.35x'],
  [9795121, 462701, 'Magic/Lightning/Holy - Cold Storm 1.35x'],
  [9795122, 462700, 'Magic/Lightning/Holy - Cold Storm Initial 1.35x'],
];

for (const [newId, srcId, label] of SCALED_MAP) {
  const f = readRawFxr(srcId);
  f.root.scale(COCKTAIL_SCALE);
  const j = quantizeFloat32Tree(f.toJSON());
  j.id = newId;
  const f2 = FXR.fromJSON(j);
  writePrivateFxr(newId, f2, readRawResList(srcId), previewFxrs, manifest);
  console.log(`Built ${newId} <- ${srcId} (1.35x): ${label}`);
}

// 3. Build 9795101 — 【隐士】元素超载: 0.25s 聚能引信光球 (crisp collapsing starlight charge orb)
{
  const fStar = readRawFxr(525405);
  fStar.root.scale(0.55);
  const jStar = quantizeFloat32Tree(fStar.toJSON());
  jStar.id = 9795101;
  jStar.states = ['StateTime >= 0.45 then terminate'];
  // Keep compact bright star core (first 5 visual nodes, softened slightly)
  const mainNode = jStar.root.nodes[0];
  mainNode.nodes = mainNode.nodes.slice(0, 6).map(ch => scaleLightAndRgb(ch, 0.85, 0.90, false, true, false));
  const fOut = FXR.fromJSON(jStar);
  writePrivateFxr(9795101, fOut, readRawResList(525405), previewFxrs, manifest);
  console.log('Built 9795101: Overload 0.25s Buildup Orb');
}

// 4. Build 9795100 — 【隐士】元素超载: 10m 四色元素星爆主特效 (Magic DarkMoon + Fire FellGod + Lightning Flamebolt + Holy EldenStars)
{
  // Base host: 450522 (Dark Moon sapphire starlight shockwave — crisp 10m Magic ring + primary light + sound)
  const fMagic = readRawFxr(450522);
  fMagic.root.scale(1.50);
  const jBase = quantizeFloat32Tree(fMagic.toJSON());
  jBase.id = 9795100;
  jBase.states = ['StateTime >= 2.2 then terminate'];
  jBase.root.nodes[0] = scaleLightAndRgb(jBase.root.nodes[0], 1.08, 0.95, false, false, false);

  // Fire layer: 524083 (Flame of the Fell God fiery ring + crimson embers, +0.05s stagger, toned down so core stays rich crimson/orange instead of white blowout)
  const fFire = readRawFxr(524083);
  fFire.root.scale(1.28);
  const jFire = quantizeFloat32Tree(fFire.toJSON());
  for (const idx of [0, 1]) {
    if (jFire.root.nodes[idx]) {
      const layer = delayNode(scaleLightAndRgb(jFire.root.nodes[idx], 0.48, 0.72, true, true, true), 0.05);
      jBase.root.nodes.push(layer);
    }
  }

  // Lightning layer: 462310 (Flamebolt golden lightning arcs & crackling flash, +0.10s stagger, drop duplicate lights/distortion)
  const fLight = readRawFxr(462310);
  fLight.root.scale(1.25);
  const jLight = quantizeFloat32Tree(fLight.toJSON());
  if (jLight.root.nodes[1]) {
    const layer = delayNode(scaleLightAndRgb(jLight.root.nodes[1], 0.62, 0.78, true, true, true), 0.10);
    jBase.root.nodes.push(layer);
  }

  // Holy layer: 525405 (Elden Stars golden starlight burst motes, +0.15s stagger, drop duplicate lights/distortion)
  const fHoly = readRawFxr(525405);
  fHoly.root.scale(1.45);
  const jHoly = quantizeFloat32Tree(fHoly.toJSON());
  if (jHoly.root.nodes[0]) {
    const layer = delayNode(scaleLightAndRgb(jHoly.root.nodes[0], 0.56, 0.78, true, true, true), 0.15);
    jBase.root.nodes.push(layer);
  }

  const combinedRes = [
    ...readRawResList(450522),
    ...readRawResList(524083),
    ...readRawResList(462310),
    ...readRawResList(525405),
  ];
  const fOut = FXR.fromJSON(jBase);
  writePrivateFxr(9795100, fOut, combinedRes, previewFxrs, manifest);
  console.log('Built 9795100: Overload 10m Four-Element Starburst');
}

// 5. Build 9795130 & 9795131 — 血星的盟誓: 追踪血星弹体与命中 (Stars of Ruin 523907/523908 crimson-tinted)
function tintCrimsonTree(obj) {
  if (Array.isArray(obj)) return obj.map(tintCrimsonTree);
  if (!obj || typeof obj !== 'object') return obj;
  const out = {};
  for (const [k, v] of Object.entries(obj)) out[k] = tintCrimsonTree(v);
  if (typeof out.r === 'number' && typeof out.g === 'number' && typeof out.b === 'number') {
    const lum = Math.max(out.r, out.g, out.b);
    out.r = q(Math.min(4.0, Math.max(out.r, lum * 1.15)));
    out.g = q(out.g * 0.14);
    out.b = q(out.b * 0.18);
  }
  return out;
}
for (const [newId, srcId, label] of [
  [9795130, 523907, 'Blood Star Homing Projectile (crimson Stars of Ruin)'],
  [9795131, 523908, 'Blood Star Hit Burst (crimson Stars of Ruin hit)'],
]) {
  const f = readRawFxr(srcId);
  f.root.scale(1.15);
  const j = tintCrimsonTree(quantizeFloat32Tree(f.toJSON()));
  j.id = newId;
  const f2 = FXR.fromJSON(j);
  writePrivateFxr(newId, f2, readRawResList(srcId), previewFxrs, manifest);
  console.log(`Built ${newId} <- ${srcId}: ${label}`);
}

save(`${PAYLOAD_SFX}/manifest.json`, { schemaVersion: 1, count: manifest.length, fxrs: manifest });
