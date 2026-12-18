// mist.mjs <plan.json> — mist-only NR FXRs for the hefty status pots (hefty/mist.py writes the plan).
// NR gave its small fetid/frost/poison/rot pots a lingering cloud: the burst FXR gained ~6.7 s nodes (and a loop sound)
// that the ER burst lacks. Keep, from the NR burst: the long children (duration > 5 s) of each group node, and the audio
// nodes whose sound the ER / pre-cloud burst doesn't play. Everything else (the small burst itself) goes.
import fs from 'node:fs/promises';
import {FXR} from '../../../../tools/CCCode-FXR/dist/fxr.js';
import {writeNightreignFXR} from '../../../../tools/EldenNR-FxrAdapter/index.mjs';

const plan = JSON.parse(await fs.readFile(process.argv[2], 'utf8'));
const cfg = n => n.toJSON().configs?.[0] ?? {};
const out = [];
for (const x of plan) {
  const fx = await FXR.read(x.source), old = new Set((await FXR.read(x.old)).getResources().sounds);
  const kept = [];
  fx.root.nodes = fx.root.nodes.filter(n => {
    if (n.nodes?.length) {
      n.nodes = n.nodes.filter(k => cfg(k).nodeAttributes?.duration > 5);
      kept.push(...n.nodes.map(k => 'node ' + cfg(k).nodeAttributes.duration.toFixed(2)));
      return n.nodes.length > 0;
    }
    const s = cfg(n).nodeAudio?.sound;
    if (s && !old.has(s)) { kept.push('sound ' + s); return true; }
    return false;
  });
  fx.id = x.targetId;
  await writeNightreignFXR(fx, x.out);
  const back = await FXR.read(x.out);
  if (back.id !== x.targetId || !kept.some(k => k.startsWith('node'))) throw Error(`mist ${x.targetId}: readback / no cloud nodes`);
  out.push({...x, kept, resources: back.getResources(), references: back.getReferences()});
  console.log('MIST', x.targetId, 'from', x.sourceId, kept.join(', '));
}
await fs.writeFile(process.argv[2].replace('plan.json', 'built.json'), JSON.stringify(out, null, 1));
