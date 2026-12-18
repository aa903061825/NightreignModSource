// fxr.mjs <work> analyze|convert — node half of the fxr stage (python: fxr.py).
//   analyze: references/resources of every fxr/selected.json entry -> fxr/analysis.json
//   convert: NR-format copies under the private IDs of fxr/mapping.json -> fxr/converted.json
// ER-only words: when NR ships the same FXR (fxr/native/<id>.fxr), a field named unk_er_* that the native copy
// keeps at 0 while the source sets it is zeroed (melee-a 523367 unk_er_f1_24 10 -> 0).
// fxr/model-mapping.json (fxr.py): source models whose number NR uses for another model are referenced under their
// private number, in the FXR and in its ffxreslist (s<id>.sib lines); fxr/model-textures.json adds the textures of a
// model rebuilt as an NR S[AMSN] effect model in front of its .sib line.
import fs from 'node:fs/promises';
import crypto from 'node:crypto';
import {FXR, DataAction, ActionType} from '@cccode/fxr';
import {writeNightreignFXR} from '../../EldenNR-FxrAdapter/index.mjs';

if (['--help','-h'].includes(process.argv[2])) {
  console.log('Usage: node fxr.mjs WORK analyze|convert');
  process.exit(0);
}
const [work, mode] = process.argv.slice(2);
const F = work.replace(/\\/g, '/').replace(/\/$/, '') + '/fxr/';
const json = async p => JSON.parse(await fs.readFile(p, 'utf8'));
const write = (p, j) => fs.writeFile(p, JSON.stringify(j, null, 2));
const exists = p => fs.access(p).then(() => true, () => false);

function erOnlyDiffs(source, native, path = [], out = []) {
  if (source && typeof source === 'object') {
    for (const k of Object.keys(source)) erOnlyDiffs(source[k], native?.[k], [...path, k], out);
  } else if (String(path.at(-1)).startsWith('unk_er_') && source !== native && native === 0) {
    out.push({path, source, native});
  }
  return out;
}

// Endpoint words of every DynamicTracer: -1/-1 trails from the spawn point alone, -2/-2 stretches between the blade's
// base and tip dummies. An FXR whose trails are all -2/-2 draws nothing from a Type 118 with tip -1 (ERTE Friede
// 450060, the weapon's default trace 300->303; NR's own -2-only trails 9790027/9790030 always carry a tip).
function tracerEnds(fx) {
  const seen = new Set(), ends = [];
  const walk = o => {
    if (!o || typeof o !== 'object' || seen.has(o)) return;
    seen.add(o);
    if (o.type === ActionType.Tracer && o.constructor?.name !== 'Object') {
      const j = o.toJSON(), f = j.fields1 ?? j.properties ?? j;
      ends.push(`${f.unk_ds3_f1_13}/${f.unk_ds3_f1_14}`);
    }
    for (const v of Object.values(o)) if (v && typeof v === 'object') walk(v);
  };
  walk(fx.root);
  return ends;
}

if (mode === 'analyze') {
  const results = [];
  for (const x of await json(F + 'selected.json')) {
    const fx = await FXR.read(x.path);
    results.push({...x, references: fx.getReferences(), resources: fx.getResources(), tracerEnds: tracerEnds(fx)});
  }
  await write(F + 'analysis.json', results);
  console.log('FXR_ANALYZED', results.length);
} else if (mode === 'convert') {
  const xs = await json(F + 'selected.json');
  const mapping = await json(F + 'mapping.json');
  const prior = (await exists(F + 'converted.json')) ? await json(F + 'converted.json') : [];
  const models = (await exists(F + 'model-mapping.json')) ? await json(F + 'model-mapping.json') : {};
  const modelTextures = (await exists(F + 'model-textures.json')) ? await json(F + 'model-textures.json') : {};
  // ValueProperty models remapped; rebuilt models list their textures in the reslist
  // batch.json absentSounds: sounds no bank of the source or ER holds (ERTE 671012/671013) never played there; the
  // private copy drops them (sound 0 = the action's default, no sound) instead of pointing NR at a missing event
  const batch = await json(F + '../batch.json');
  const absent = new Set((batch.absentSounds ?? []).map(s => Number(s.id)));
  const modelKey = 'v3:' + JSON.stringify(models) + JSON.stringify(modelTextures) + (absent.size ? JSON.stringify([...absent]) : '');
  const result = [], errors = [], adaptations = [];
  await fs.mkdir(F + 'converted', {recursive: true});
  for (const x of xs) {
    try {
      const sourceSha256 = crypto.createHash('sha256').update(await fs.readFile(x.path)).digest('hex');
      const cached = prior.find(p => !p.scaledFrom && p.id === x.id && p.targetId === mapping[x.id] && p.sourceSha256 === sourceSha256 && (p.modelKey ?? '{}') === modelKey);
      if (cached && await exists(cached.converted)) { result.push(cached); continue; }
      const fx = await FXR.read(x.path);
      const nativePath = F + `native/f${String(x.id).padStart(9, '0')}.fxr`;
      if (await exists(nativePath)) {
        const diffs = erOnlyDiffs(fx.toJSON(), (await FXR.read(nativePath)).toJSON());
        for (const d of diffs) {
          let o = fx;
          for (const k of d.path.slice(0, -1)) o = o[k];
          o[d.path.at(-1)] = 0;
        }
        if (diffs.length) adaptations.push({id: x.id, reason: 'ER-only word; NR native copy stores 0', fields: diffs});
      }
      fx.id = mapping[x.id];
      const remap = o => {
        if (!o || typeof o !== 'object') return;
        if (o.type === 2001 && mapping[o.sfx]) o.sfx = mapping[o.sfx];
        for (const v of Object.values(o)) remap(v);
      };
      remap(fx);
      const movedModels = {};
      for (const action of fx.root.walkActions(true)) {
        if (!(action instanceof DataAction)) continue;
        for (const res of action.getResourceProperties()) {
          // RichModel.model is a constant ValueProperty (melee-b 402060-402062)
          const p = action[res.property];
          const v = typeof p === 'number' ? p : p?.constructor?.name === 'ValueProperty' ? p.valueAt(0) : null;
          if (res.type === 1 && models[v]) { action[res.property] = models[v]; movedModels[v] = models[v]; }
          if (res.type === 3 && absent.has(v)) { action[res.property] = 0; adaptations.push({id: x.id, reason: 'absentSounds', sound: v}); }
        }
      }
      const output = F + `converted/f${String(fx.id).padStart(9, '0')}.fxr`;
      await writeNightreignFXR(fx, output);
      const back = await FXR.read(output);
      if (back.id !== fx.id) throw Error('FXR ID readback');
      const res = output.replace('.fxr', '.ffxreslist');
      let reslist = await fs.readFile(x.resPath, 'latin1');
      for (const [from, to] of Object.entries(movedModels)) {
        const sib = `s${String(to).padStart(5, '0')}.sib`;
        reslist = reslist.replace(new RegExp(`\\bs${String(from).padStart(5, '0')}\\.sib\\b`, 'gi'), sib);
        // an S[AMSN] rebuild (fxr.py, sfx-model-convert.ps1) names its textures; NR reslists list them before the model
        const have = new Set(reslist.split(/\r?\n/).map(l => l.trim().toLowerCase()));
        const extra = (modelTextures[to]?.reslist ?? []).filter(t => !have.has(t.toLowerCase()));
        if (extra.length) reslist = reslist.replace(sib, extra.join('\r\n') + '\r\n' + sib);
      }
      await fs.writeFile(res, reslist, 'latin1');
      result.push({...x, sourceSha256, modelKey, movedModels, targetId: fx.id, converted: output, resConverted: res,
                   references: back.getReferences(), resources: back.getResources()});
    } catch (e) {
      errors.push({id: x.id, targetId: mapping[x.id], error: e.message.slice(0, 2000)});
      console.log('FXR_FAILED', x.id, e.message.slice(0, 250));
    }
  }
  // fxr/scaled.json (fxr.py): a scaled copy of a converted FXR under its own private ID (pathBullets trail.scaled), or a
  // base-to-tip copy (persistentBlades span)
  const scaled = (await exists(F + 'scaled.json')) ? await json(F + 'scaled.json') : [];
  for (const s of scaled) {
    try {
      const base = result.find(r => r.id === s.source && !r.scaledFrom);
      if (!base) throw Error('scaled source not converted');
      const read = await FXR.read(base.converted);
      const before = read.toJSON();
      read.id = s.targetId;
      if (s.scale !== 1) read.root.scale(s.scale);
      // span (persistentBlades): every trail drawn base-to-tip, as the event's base and tip dummies give it
      if (s.span) {
        const seen = new Set();
        const walk = o => {
          if (!o || typeof o !== 'object' || seen.has(o)) return;
          seen.add(o);
          if (o.type === ActionType.Tracer) { o.unk_ds3_f1_13 = -2; o.unk_ds3_f1_14 = -2; }
          for (const v of Object.values(o)) if (v && typeof v === 'object') walk(v);
        };
        walk(read.root);
      }
      // scaled sizes are stored as float32 (the NR write's typed readback compares them; 0.69 vs 0.6899999976, )
      const q = (a, b) => typeof b === 'number' ? (Object.is(a, b) ? b : Math.fround(b))
        : b && typeof b === 'object' ? (Object.keys(b).forEach(k => { b[k] = q(a?.[k], b[k]); }), b) : b;
      const fx = FXR.fromJSON(q(before, read.toJSON()));
      fx.id = s.targetId;
      const output = F + `converted/f${String(s.targetId).padStart(9, '0')}.fxr`;
      await writeNightreignFXR(fx, output);
      const back = await FXR.read(output);
      if (back.id !== s.targetId) throw Error('FXR ID readback');
      const res = output.replace('.fxr', '.ffxreslist');
      await fs.copyFile(base.resConverted, res);
      result.push({...base, scaledFrom: base.targetId, scale: s.scale, span: !!s.span, targetId: s.targetId, converted: output, resConverted: res,
                   references: back.getReferences(), resources: back.getResources()});
    } catch (e) {
      errors.push({id: s.source, targetId: s.targetId, error: e.message.slice(0, 2000)});
      console.log('FXR_SCALE_FAILED', s.source, e.message.slice(0, 250));
    }
  }
  await write(F + 'converted.json', result);
  await write(F + 'errors.json', errors);
  await write(F + 'adaptations.json', adaptations);
  console.log('FXR_CONVERT', result.length, 'FAIL', errors.length, 'ADAPTED', adaptations.map(a => a.id));
  if (errors.length) process.exitCode = 1;
} else {
  throw Error('mode: analyze|convert');
}
