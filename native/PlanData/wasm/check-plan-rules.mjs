// The web editor's relic rules (frontend src/pages/plans/relicRules.ts) against the game's drop roll (Core RelicSystem.h Roll /
// PickPartner, re-done here from the wasm catalog): every relic the game can roll must be offered row by row, and every
// pool line must be reachable in its row. node wasm/check-plan-rules.mjs
import { readFileSync } from 'node:fs';
import { candidates } from './relicRules.mjs';

const stub = { fd_close: () => 0, fd_seek: () => 0, fd_write: () => 0 };
const { instance } = await WebAssembly.instantiate(readFileSync(process.argv[2] ?? new URL('./plan.wasm', import.meta.url)), { wasi_snapshot_preview1: stub });
const x = instance.exports; x._initialize();
const n = x.pw_relic_catalog();
const cat = JSON.parse(new TextDecoder().decode(new Uint8Array(x.memory.buffer, x.pw_out(), n)));

// line facts from the catalog: a line's own slot (0 特色 / 1 number) and whether it rolls (impl 1) come with its effects
const lines = cat.l.map((L, i) => {
  const es = cat.e.filter(e => e.l === i);
  return { ...L, i, slot: es[0]?.slot ?? -1, pool: es.some(e => e.pool), nvar: es.length };
});
const rng = k => Math.floor(Math.random() * k);   // (a plain LCG correlates the colour draw with the next pick)
const Pick = (slot, grade, colour, notLine, noBudget) => {
  const cand = lines.filter(L => L.pool && L.slot === slot && ((L.grades >> (grade - 1)) & 1) && (colour < 0 || L.col === colour)
    && L.i !== notLine && !(L.budget && noBudget));
  return cand.length ? cand[rng(cand.length)].i : -1;
};
const PickPartner = (grade, f, attack) => {
  const feat = rng(2) !== 0;
  const cand = lines.filter(L => L.pool && !L.budget && ((L.grades >> (grade - 1)) & 1) && L.i !== f && L.i !== attack
    && (feat ? L.slot === 0 && ((L.slots >> 1) & 1) : L.slot === 1));
  return cand.length ? cand[rng(cand.length)].i : Pick(1, grade, -1, attack, true);
};
const Roll = grade => {
  const colour = rng(4);
  let f = Pick(0, grade, colour, -1, false); if (f < 0) f = Pick(0, grade, -1, -1, false); if (f < 0) return null;
  const a0 = Pick(1, grade, -1, -1, false); if (a0 < 0) return null;
  let a = a0, b;
  if (lines[a].budget) b = PickPartner(grade, f, a);
  else { b = Pick(1, grade, -1, a, false); if (b >= 0 && lines[b].budget) { a = b; b = PickPartner(grade, f, a); } }
  if (b < 0) return null;
  const ids = [f, a, b];
  if (new Set(ids).size < 3) return null;   // Legal() rejects it, the game rolls again
  return { g: grade, l: ids.map(i => [i, rng(lines[i].nvar), 2]) };
};
const offered = (r, row) => candidates(cat, r, row).some(gr => gr.items.some(e => e.l === r.l[row][0] && e.var === r.l[row][1]));
let bad = 0, rolled = 0;
const seen = [new Set(), new Set(), new Set()];
for (let k = 0; k < 40000; k++) {
  const r = Roll(1 + rng(6));
  if (!r) continue;
  rolled++;
  for (let row = 0; row < 3; row++) {
    seen[row].add(r.l[row][0]);
    if (!offered(r, row)) { if (bad++ < 8) console.log('NOT OFFERED row', row, r.l.map(o => cat.e.find(e => e.l === o[0])?.t)); }
  }
}
// every line the editor offers on an empty relic should be one the game rolls in that row
const extra = [0, 1].map(row => {
  const offers = new Set();
  for (let g = 1; g <= 6; g++) for (const gr of candidates(cat, { g, l: [null, null, null] }, row)) for (const e of gr.items) offers.add(e.l);
  return [...offers].filter(i => !seen[row ? 1 : 0].has(i) && !(row && seen[2].has(i)));
});
console.log('rolled', rolled, 'not offered', bad, 'lines rolled per row', seen.map(s => s.size).join('/'), 'offered but never rolled', extra.map(a => a.length).join('/'));
for (const [row, a] of extra.entries()) if (a.length) console.log(' row', row, a.slice(0, 6).map(i => lines[i].fid));
// the pairs: 特色 in a number row only next to an attack
console.log(bad ? 'FAIL' : 'PASS');
if (bad) process.exitCode = 1;
