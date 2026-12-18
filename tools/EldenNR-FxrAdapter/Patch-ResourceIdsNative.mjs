import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR, ActionData} from '@cccode/fxr';

// Exact resource edits in an existing FXR's storage. Typed differential readback
// locates the original scalar slots; no whole-effect reserialization occurs.
// Optional NR header adaptation is limited to exact typed-equivalent layouts.
// This is not a general ER/NR format converter or proof of in-game rendering.
export async function patchNativeResourceIds(cfg, reportPath) {
  const hash = b => crypto.createHash('sha256').update(b).digest('hex');
  const read = b => FXR.read(b.buffer.slice(b.byteOffset, b.byteOffset + b.byteLength));
  for (const k of Object.keys(cfg)) assert(['source','output','expectedSourceSha256','mapping','expectedCounts','preserveNativeStorage','sourceId','targetId','convertNightreignHeader','sfxReferenceMappings','expectedSfxReferenceCounts'].includes(k), `Unknown field ${k}`);
  assert.equal(cfg.preserveNativeStorage, true);
  assert.notEqual(path.resolve(cfg.source), path.resolve(cfg.output), 'In-place edits forbidden');
  assert(!(await fs.stat(cfg.output).catch(() => null)), 'Output exists');
  assert(!(await fs.stat(reportPath).catch(() => null)), 'Report exists');
  const source = await fs.readFile(cfg.source);
  assert.equal(hash(source), String(cfg.expectedSourceSha256).toLowerCase(), 'Stale input');
  assert.equal(source.readUInt32LE(0), 0x00525846, 'Expected little-endian FXR');
  const fx = read(source), before = fx.toJSON();
  assert(cfg.convertNightreignHeader === undefined || typeof cfg.convertNightreignHeader === 'boolean', 'convertNightreignHeader must be boolean');
  const convertHeader = cfg.convertNightreignHeader === true;
  if (convertHeader) {
    assert.equal(source.readInt16LE(4), 0, 'NR header adaptation requires source flag 0');
    assert.equal(source.readUInt16LE(6), 5, 'NR header adaptation requires FXR version 5');
    const probe = Buffer.from(source); probe.writeInt16LE(1, 4);
    assert.deepEqual(read(probe).toJSON(), before, 'NR header adaptation changes source typed semantics; full format adaptation required');
  }
  const hasHeader = cfg.sourceId !== undefined || cfg.targetId !== undefined;
  if (hasHeader) {
    assert(Number.isInteger(cfg.sourceId) && Number.isInteger(cfg.targetId) && cfg.targetId > 0 && cfg.targetId < 0x7fffffff);
    assert.equal(fx.id, cfg.sourceId, 'Source runtime ID differs');
    assert.equal(source.readInt32LE(12), cfg.sourceId, 'Header contract differs');
    assert.equal(path.basename(cfg.output), `f${String(cfg.targetId).padStart(9,'0')}.fxr`);
  }
  assert(Array.isArray(cfg.mapping), 'Explicit mapping array required');
  const mapping = new Map(), destinations = new Set();
  for (const m of cfg.mapping) {
    assert(Object.keys(m).every(k => ['resourceType','from','to','textureType'].includes(k)));
    assert(Number.isInteger(m.resourceType) && m.resourceType >= 0 && m.resourceType <= 3);
    assert(Number.isInteger(m.from) && Number.isInteger(m.to) && m.from >= 0 && m.to > 0 && m.to < 0x7fffffff && m.from !== m.to);
    const tt = m.resourceType === 0 ? String(m.textureType ?? '') : '';
    assert(m.resourceType !== 0 || /^[a-z0-9]+$/i.test(tt), 'Texture subtype required');
    const key = `${m.resourceType}:${m.from}:${tt}`, dest = `${m.resourceType}:${m.to}:${tt}`;
    assert(!mapping.has(key) && !destinations.has(dest), 'Ambiguous resource mapping');
    mapping.set(key, m); destinations.add(dest);
  }
  const changes = [], counts = {}, actions = [...fx.root.walkActions(true)];
  for (let ai = 0; ai < actions.length; ai++) {
    const a = actions[ai], meta = ActionData[a.type];
    for (const [prop, def] of Object.entries(meta?.props ?? {})) {
      if (!def || typeof def !== 'object' || !Object.hasOwn(def, 'resource')) continue;
      const scalar = Number.isInteger(a[prop]) ? {value:a[prop], direct:true} : (a[prop] && Number.isInteger(a[prop].value) ? {value:a[prop].value, direct:false} : null);
      if (!scalar) continue;
      const rt = Number(def.resource), tt = rt === 0 ? String(def.textureType ?? '') : '', key = `${rt}:${scalar.value}:${tt}`, edit = mapping.get(key);
      if (!edit) continue;
      changes.push({actionIndex:ai, actionType:a.type, property:prop, resourceType:rt, textureType:tt || null, before:scalar.value, after:edit.to});
      counts[key] = (counts[key] ?? 0) + 1;
      if (scalar.direct) a[prop] = edit.to; else a[prop].value = edit.to;
    }
  }
  assert.deepEqual(counts, cfg.expectedCounts, 'Resource count contract differs');
  for (const k of mapping.keys()) assert(counts[k] > 0, `No consumer for ${k}`);
  // Proxy-node SFX references are dependencies, not texture/model resources.
  // Edit only the typed proxy owner and let the same differential byte proof
  // below reject a physical word shared with any unrelated scalar.
  const sfxChanges = [], sfxCounts = {}, sfxMap = new Map(), sfxDestinations = new Set();
  assert((cfg.sfxReferenceMappings === undefined) === (cfg.expectedSfxReferenceCounts === undefined), 'SFX mappings and counts must be supplied together');
  if (cfg.sfxReferenceMappings !== undefined) {
    assert(Array.isArray(cfg.sfxReferenceMappings), 'SFX mappings must be an array');
    for (const m of cfg.sfxReferenceMappings) {
      assert.deepEqual(Object.keys(m).sort(), ['from','to']);
      assert(Number.isInteger(m.from) && Number.isInteger(m.to) && m.from > 0 && m.to > 0 && m.to <= 999999999 && m.from !== m.to);
      assert(!sfxMap.has(m.from) && !sfxDestinations.has(m.to), 'Ambiguous SFX reference mapping');
      sfxMap.set(m.from,m.to); sfxDestinations.add(m.to);
    }
    let nodeIndex = 0;
    for (const node of fx.root.walk()) {
      // ProxyNode exposes sfx through its action132 owner. Generic nodes are
      // deliberately unsupported: no untyped fields are guessed here.
      if (node.constructor.name === 'ProxyNode' && sfxMap.has(node.sfx)) {
        const old = node.sfx, replacement = sfxMap.get(old);
        node.sfx = replacement; sfxCounts[old] = (sfxCounts[old] ?? 0) + 1;
        sfxChanges.push({nodeIndex,before:old,after:replacement});
      }
      nodeIndex++;
    }
    assert.deepEqual(sfxCounts,cfg.expectedSfxReferenceCounts,'SFX reference count contract differs');
    for(const id of sfxMap.keys()) assert(sfxCounts[id] > 0, `No typed proxy consumer for ${id}`);
  }
  const desiredResources = fx.toJSON();
  function diff(a, b, p = [], out = []) {
    if (a && b && typeof a === 'object' && typeof b === 'object') {
      assert.deepEqual(Object.keys(a), Object.keys(b), 'Typed topology changed');
      for (const k of Object.keys(a)) diff(a[k], b[k], [...p, k], out);
    } else if (!Object.is(a, b)) out.push({path:p, before:a, after:b});
    return out;
  }
  const wanted = new Map(diff(before, desiredResources).map(d => [JSON.stringify(d.path), d]));
  assert(wanted.size > 0 || convertHeader || (hasHeader && cfg.sourceId !== cfg.targetId), 'No effective edit');
  assert([...wanted.values()].every(d => Number.isInteger(d.before) && Number.isInteger(d.after)), 'Non-scalar resource representation');
  const alternatives = new Map();
  for (const d of wanted.values()) {
    for (const encoding of ['i32', 'f32']) {
      if (encoding === 'f32' && (Math.fround(d.before) !== d.before || Math.fround(d.after) !== d.after)) continue;
      const a = Buffer.alloc(4), b = Buffer.alloc(4);
      if (encoding === 'i32') {a.writeInt32LE(d.before); b.writeInt32LE(d.after);} else {a.writeFloatLE(d.before); b.writeFloatLE(d.after);}
      const key = a.toString('hex');
      if (!alternatives.has(key)) alternatives.set(key, new Map());
      alternatives.get(key).set(b.toString('hex'), {before:key, after:b.toString('hex'), encoding, afterValue:d.after});
    }
  }
  const edits = [], matched = new Set(); let probes = 0, rejected = 0;
  for (let off = 16; off + 4 <= source.length; off += 4) {
    const alts = alternatives.get(source.subarray(off, off+4).toString('hex'));
    if (!alts) continue;
    for (const alt of alts.values()) {
      assert(++probes <= 4000, 'Too many ambiguous scalar slots; explicit format adapter required');
      // A candidate word can also be a structural count (notably texture ID 1).
      // Probe with a small distinct value, never a multi-million private ID:
      // malformed candidates must not force enormous parser allocations.
      const probeValue = (alt.encoding === 'i32' ? source.readInt32LE(off) : source.readFloatLE(off)) === 2 ? 3 : 2;
      const probe = Buffer.from(source);
      if (alt.encoding === 'i32') probe.writeInt32LE(probeValue,off); else probe.writeFloatLE(probeValue,off);
      let ds;
      try {ds = diff(before, read(probe).toJSON());} catch {rejected++; continue;}
      if (!ds.length || !ds.every(d => {const w = wanted.get(JSON.stringify(d.path)); return w && Object.is(d.before,w.before) && Object.is(d.after,probeValue) && Object.is(w.after,alt.afterValue);})) continue;
      for (const d of ds) {const key = JSON.stringify(d.path); assert(!matched.has(key), 'Ambiguous physical resource owner'); matched.add(key);}
      edits.push({offset:off, ...alt, paths:ds.map(d=>d.path)});
    }
  }
  assert.equal(matched.size, wanted.size, 'Could not isolate every selected resource without affecting other fields');
  const output = Buffer.from(source), desired = structuredClone(desiredResources);
  for (const e of edits) Buffer.from(e.after,'hex').copy(output,e.offset);
  if (hasHeader) {output.writeInt32LE(cfg.targetId,12); desired.id = cfg.targetId;}
  if (convertHeader) output.writeInt16LE(1, 4);
  assert.deepEqual(read(output).toJSON(), desired, 'Output changes undeclared typed semantics');
  const inverse = Buffer.from(output);
  for (const e of edits) Buffer.from(e.before,'hex').copy(inverse,e.offset);
  if (hasHeader) inverse.writeInt32LE(cfg.sourceId,12);
  if (convertHeader) inverse.writeInt16LE(0, 4);
  assert.deepEqual(inverse, source, 'Byte inverse mismatch');
  await fs.mkdir(path.dirname(cfg.output), {recursive:true});
  await fs.writeFile(cfg.output, output, {flag:'wx'});
  assert.deepEqual(await fs.readFile(cfg.output), output, 'Disk byte readback differs');
  assert.deepEqual(read(await fs.readFile(cfg.output)).toJSON(), desired, 'Disk typed readback differs');
  assert.equal(hash(await fs.readFile(cfg.source)), cfg.expectedSourceSha256.toLowerCase(), 'Input changed');
  await fs.mkdir(path.dirname(reportPath), {recursive:true});
  await fs.writeFile(reportPath, JSON.stringify({status:'PASS', mode:'native-storage-resource-edit', source:cfg.source, output:cfg.output, sourceSha256:hash(source), outputSha256:hash(output), sourceId:before.id, targetId:desired.id, counts, changes, sfxCounts, sfxChanges, nativeEdits:edits, probes, rejected, bytes:output.length, nightreignHeaderAdapted:convertHeader, nativeStoragePreserved:true, inverseBinaryExact:true, nonResourceSemanticsExact:true, gameplayVerified:false},null,2), {flag:'wx'});
  console.log(`NATIVE_RESOURCE_PATCH_PASS fields=${changes.length} slots=${edits.length} bytes=${output.length}`);
}
