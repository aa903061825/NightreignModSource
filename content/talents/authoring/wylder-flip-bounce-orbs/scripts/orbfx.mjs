// orbfx.mjs FILE...: clock (rateOfTime), and every curve that depends on time in the missile effect (read only)
import { FXR, Game } from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js'; import fs from 'node:fs'
for (const p of process.argv.slice(2)) {
  const b = fs.readFileSync(p), j = FXR.read(b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength), Game.Nightreign).toJSON(); console.log('==', p, b.length, 'states', JSON.stringify(j.states))
  for (const [k, v] of Object.entries(j.root)) if (k !== 'nodes') console.log('  root', k, JSON.stringify(v).slice(0, 420))
  const walk = (n, d) => { (n.configs || []).forEach((c, i) => { console.log('  '.repeat(d) + 'node', n.type, 'cfg', i, 'app', c.appearance?.type, 'emit', c.emitter?.type, 'dur', JSON.stringify(c.particleAttributes?.duration)?.slice(0, 80))
    for (const part of ['particleModifier', 'appearance', 'emitter', 'particleMovement', 'nodeMovement', 'nodeTransform']) for (const [k, v] of Object.entries(c[part] || {})) if (v && typeof v === 'object' && v.keyframes) console.log('  '.repeat(d) + '   ', part + '.' + k, v.function, v.loop ? 'loop' : '', v.keyframes.map(q => q.position.toFixed(2) + ':' + (Array.isArray(q.value) ? q.value.map(x => +x.toFixed(2)).join('/') : +q.value.toFixed(2))).join('  ').slice(0, 260)) }); (n.nodes || []).forEach(m => walk(m, d + 1)) }
  j.root.nodes.forEach(n => walk(n, 1))
}
