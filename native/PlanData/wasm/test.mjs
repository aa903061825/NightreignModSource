// plan.wasm checks: the tree rules answer, a plan survives encode -> decode, a native 方案码 decodes.
// node wasm/test.mjs [plan.wasm]
import { readFileSync } from 'node:fs';
import { fileURLToPath } from 'node:url';
import { dirname, join } from 'node:path';
const here = dirname(fileURLToPath(import.meta.url));
const stub = { fd_close: () => 0, fd_seek: () => 0, fd_write: () => 0 };
const { instance } = await WebAssembly.instantiate(readFileSync(process.argv[2] ?? join(here, 'plan.wasm')), { wasi_snapshot_preview1: stub });
const x = instance.exports;
x._initialize();
const enc = new TextEncoder(), dec = new TextDecoder();
const out = n => dec.decode(new Uint8Array(x.memory.buffer, x.pw_out(), n));
const put = s => { const b = enc.encode(s); new Uint8Array(x.memory.buffer, x.pw_in(), b.length).set(b); return b.length; };
const json = n => JSON.parse(out(n));
let fail = 0;
const ok = (c, m) => { if (!c) { fail++; console.log('FAIL', m); } };

const heroes = json(x.pw_heroes());
ok(heroes.length === 10, 'ten heroes');
console.log('heroes', heroes.map(h => h.n).join(' '), 'level', x.pw_level(), 'tree', x.pw_tree_version());
const cat = json(x.pw_relic_catalog());
console.log('effects', cat.e.length, 'lines', cat.l.length, 'tunes', cat.tu.length, 'engines', cat.en.length);
ok(cat.e.length > 100 && cat.tu.length > 30 && cat.en.length === 7, 'catalog sizes');

// tree: hero 9, light nodes greedily through pw_add until nothing more fits
x.pw_hero(9); x.pw_tree_clear();
let st = json(x.pw_state());
console.log('hero', st.hn, 'nodes', st.nodes.length, 'arms', st.arms.map(a => a.n).join(','));
for (let pass = 0; pass < 6; pass++)
  for (const n of json(x.pw_state()).nodes) if (!n.o && !n.hide && n.why === 0) x.pw_add(n.id);
st = json(x.pw_state());
console.log('spent', st.pts, '/', st.lv, st.arms.map(a => `${a.n}:${a.p}`).join(' '));
ok(st.pts <= st.lv && st.pts > 20, 'spent within level');
// a choice: pick option 1 of the ult root
const ult = st.nodes.find(n => n.pk && n.a === 1);
ok(ult && ult.o.length > 1, 'form root has options');
const r = x.pw_choose(ult.id, 1);
st = json(x.pw_state());
console.log('form pick', r, st.arms[1].s, 'spent', st.pts); ok(r === 0 && st.arms[1].s === ult.o[1].n, 'form switched');

// relics + encode / decode
x.pw_plan_new();
const e0 = cat.e.find(e => e.pick && e.slot === 0), e1 = cat.e.find(e => e.pick && e.slot === 1 && e.g === 0);
x.pw_plan_relic(0, 1, 6, 0, e0.l, e0.var, 3, e1.l, e1.var, 2, -1, 0, 1);
const tune = cat.tu.findIndex(t => t.en === 2);
x.pw_plan_relic(6, 1, 0, 2, tune, 1, 3, -1, 0, 0, -1, 0, 0);
const view = json(x.pw_plan_relics_view());
console.log('view', view.slots[0]?.n, view.slots[0]?.l.map(l => l.t).join(' / '), '| core', view.core?.n, view.core?.l.map(l => l.t).join(' / '));
const before = JSON.stringify(json(x.pw_state()).nodes.map(n => [n.id, n.r ?? 0, (n.o ?? []).map(o => o.tk ?? 0)]));
const code = out(x.pw_encode(put('流血速攻'), 1));
console.log('code', code.length, code);
x.pw_hero(0); x.pw_tree_clear(); x.pw_hero(9); x.pw_tree_clear(); x.pw_plan_new();
const back = json(x.pw_decode(put('看看这个 ' + code + ' 好用')));
ok(back.ok === 1 && back.h === 9 && back.name === '流血速攻' && back.tree === 1, 'decode header');
ok(back.r[0] && back.r[0].g === 6 && back.r[0].l[0][0] === e0.l && back.r[0].l[0][2] === 3 && back.r[6].e === 2, 'decode relics');
const after = JSON.stringify(json(x.pw_state()).nodes.map(n => [n.id, n.r ?? 0, (n.o ?? []).map(o => o.tk ?? 0)]));
ok(before === after, 'tree survives');
// a native code (tests/plan_code_test.cpp's sample, made by the C++ encoder)
const native = json(x.pw_decode(put('EN11H77uZW3hUcPkq360I72pKFusaXI9YENEZ2sFfXAV6ByaOwR')));
console.log('native', native.ok, native.h, native.name, native.tree ?? 0);
ok(native.ok === 1, 'native code decodes');
const broken = json(x.pw_decode(put(code.slice(0, -3) + 'zzz')));
ok(broken.ok === 0, 'broken code refused');
console.log(fail ? `FAIL ${fail}` : 'PASS');
process.exit(fail ? 1 : 0);
