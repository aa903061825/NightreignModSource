
// Every duration, delay and curve position x K, every rate / K, gravity / K^2. node scripts/slow.mjs
import fs from 'node:fs'; import crypto from 'node:crypto'; import assert from 'node:assert/strict';
import { FXR, Game } from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js';
process.chdir('.');
const K = 5 / 3, KEY = 'v3', sha = b => crypto.createHash('sha256').update(b).digest('hex'), A = 'vfx-b/out/', B = 'vfx-slow/out/', read = async p => (await FXR.read(p, Game.Nightreign)).toJSON();
const mul = (v, f) => { if (typeof v === 'number') return v * f; assert(v && v.modifiers && typeof v.value === 'number' && v.modifiers.every(m => m.type === 'RandomRange'), JSON.stringify(v)); return { ...v, value: v.value * f, modifiers: v.modifiers.map(m => ({ ...m, min: m.min * f, max: m.max * f })) }; };
const curves = o => { if (Array.isArray(o)) return o.forEach(curves); if (!o || typeof o !== 'object') return; if (o.keyframes) { assert.equal(o.function, 'Linear'); assert(!o.loop && !o.modifiers?.length); o.keyframes.forEach(k => k.position *= K); return; } Object.values(o).forEach(curves); };
const RATES = ['angularSpeedX', 'angularSpeedY', 'angularSpeedZ', 'speedU', 'speedV'];
function slow(n) { for (const c of n.configs ?? []) {
    curves({ ...c }); const { nodeAttributes: na, particleAttributes: pa, particleModifier: pm, particleMovement: mv, appearance: a } = c;
    if (na) for (const k of ['duration', 'delay']) if (na[k] > 0) na[k] *= K; if (pa) pa.duration = mul(pa.duration, K); if (pm && pm.speed) pm.speed = mul(pm.speed, 1 / K);
    if (mv) { assert(!mv.acceleration && !mv.maxTurnAngle); mv.gravity = mul(mv.gravity, 1 / K / K); } assert(!c.nodeMovement && !c.nodeForceMovement && !c.particleForceMovement);
    if (a) for (const k of RATES) if (a[k]) a[k] = mul(a[k], 1 / K); }
  for (const x of n.nodes ?? []) slow(x); }
const m = JSON.parse(fs.readFileSync(A + 'manifest.json', 'utf8')), ver = m.versions.find(v => v.key === KEY), out = { ...m, slowed: K, versions: [ver], fxrs: [], assets: {} }, both = {};
for (const f of m.fxrs.filter(f => f.version === KEY)) {
  assert.equal(sha(fs.readFileSync(A + f.file)), f.sha256); const j = await read(A + f.file); both['old' + f.id] = structuredClone(j);
  j.states = j.states.map(s => { const x = s.match(/^StateTime >= ([\d.]+) then terminate$/); assert(x, s); return `StateTime >= ${+(x[1] * K).toFixed(4)} then terminate`; }); slow(j.root);
  const buf = Buffer.from(FXR.fromJSON(j).toArrayBuffer(Game.Nightreign)); fs.writeFileSync(B + f.file, buf); const back = await FXR.read(B + f.file, Game.Nightreign); assert(Buffer.from(back.toArrayBuffer(Game.Nightreign)).equals(buf) && buf[4] === 1); both[f.id] = back.toJSON();
  out.fxrs.push({ ...f, bytes: buf.length, sha256: sha(buf), lastParticleSec: +(f.lastParticleSec * K).toFixed(4), terminateSec: +(f.terminateSec * K).toFixed(4), nodePlusLifeSec: +(f.nodePlusLifeSec * K).toFixed(4) });
  for (const i of [...f.textures, ...f.models]) { const a = out.assets[i] = m.assets[i]; const b = fs.readFileSync(A + a.file); assert.equal(sha(b), a.sha256); fs.writeFileSync(B + a.file, b); } }
fs.writeFileSync(B + 'manifest.json', JSON.stringify(out, null, 1) + '\n'); fs.writeFileSync('vfx-slow/fxrs.json', JSON.stringify(both)); console.log('SLOW_PASS', out.fxrs.map(f => [f.id, f.lastParticleSec, f.terminateSec]), Object.keys(out.assets).length, 'assets');
