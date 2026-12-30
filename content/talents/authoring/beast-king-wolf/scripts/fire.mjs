// The chosen look of fx5 (scripts/author.mjs there) under this task's own numbers -> assets/sfx, data/fire.json.   node scripts/fire.mjs gold
import fs from 'node:fs'; import { FXR, Game } from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js'; import { serializeNightreignFXR } from '../../../../../tools/EldenNR-FxrAdapter/index.mjs'
const W = '.', look = process.argv[2] ?? 'gold', mine = JSON.parse(fs.readFileSync(W + '/fx5/out/index.json', 'utf8')).filter(x => x.look === look); if (mine.map(x => x.slot).join() !== '50,51,52,54,55,56,57') throw 'effects ' + mine.map(x => x.slot)
const f9 = n => 'f' + String(n).padStart(9, '0'), read = p => { const b = fs.readFileSync(p); return FXR.read(b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength), Game.Nightreign) }, plain = x => { const j = x.toJSON(); delete j.id; return JSON.stringify(j) }
const out = { look, files: [] }
for (const { slot, id: a, src } of mine) {
  const b = 41003000 + slot, from = `${W}/fx5/out/${look}/${f9(a)}`, to = `${W}/assets/sfx/${f9(b)}`, x = read(from + '.fxr'), was = plain(x); if (x.id !== a) throw 'id ' + x.id; if (/"sfx":\d/.test(was)) throw 'calls another effect ' + b
  x.id = b; for (const e of ['.fxr', '.ffxreslist']) fs.rmSync(to + e, { force: true }); fs.writeFileSync(to + '.fxr', serializeNightreignFXR(x)); const y = read(to + '.fxr'); if (y.id !== b || plain(y) !== was) throw 'not the same effect ' + b
  const r = fs.readFileSync(from + '.ffxreslist'); if (/f\d{9}/.test(r.toString('latin1'))) throw 'a child effect in the list'; fs.writeFileSync(to + '.ffxreslist', r)
  out.files.push({ from: a, source: src, id: b, size: fs.statSync(to + '.fxr').size, textures: r.toString('latin1').split(/\r?\n/).filter(Boolean).map(l => l.split(/[\\/]/).pop()) })
}
fs.writeFileSync(W + '/data/fire.json', JSON.stringify(out, null, 1)); console.log('FIRE_PASS', look, out.files.map(f => `${f.id} ${f.size}`).join('  '))
