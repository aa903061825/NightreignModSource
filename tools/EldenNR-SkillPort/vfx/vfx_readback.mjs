/** Stage 7f: Packed readback reconstruction + RichModel contract + Zero-BlendMode=1 gate + negative tests. */
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';
import assert from 'node:assert/strict';
import { FXR, Game } from '@cccode/fxr';
import './preview/rich_contract.js';
if (['--help','-h'].includes(process.argv[2])) {
  console.log('Usage: node vfx_readback.mjs --work WORK/vfx');
  process.exit(0);
}

function getArg(flag, fallback = null) {
  const idx = process.argv.indexOf(flag);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  const pref = process.argv.find(a => a.startsWith(flag + '='));
  return pref ? pref.slice(flag.length + 1) : fallback;
}

const W = path.resolve(getArg('--work') || '.');
const readJson = p => JSON.parse(fs.readFileSync(p, 'utf8').replace(/^\uFEFF/, ''));

const plan = readJson(path.join(W, 'pack/plan.json'));
const src = readJson(path.join(W, 'preview/spec/v1/spec.json'));
const assets = readJson(path.join(W, 'pack/unpacked/assets.json'));
const decoded = readJson(path.join(W, 'analysis/decoded-textures.json'));

const out = structuredClone(src);
out.textures = {};
for (const [k, t] of Object.entries(decoded)) {
  out.textures[k] = {
    w: t.w, h: t.h, normal: t.normal,
    levelPack: t.levelPack || zlib.gzipSync(Buffer.from(JSON.stringify(t.levels))).toString('base64'),
  };
}

out.meshes = {};
const modelRows = [];
for (const g of out.groups.filter(x => x.native.type === 'model')) {
  const mid = plan.models[g.modelKey || g.key];
  const flver = assets.models[`s${mid}.flver`];
  assert(flver, 'Missing unpacked FLVER s' + mid);
  const matLeaf = flver.material.replace(/\.matxml$/i, '.matbin');
  const mat = assets.materials[matLeaf];
  assert(mat, 'Missing unpacked MATBIN ' + matLeaf);
  const isMagic = mat.shader.includes('Magic_Dagger');
  const isSoftNL = mat.shader.includes('Soft_NoLight');
  const isNL = !isSoftNL && mat.shader.includes('NoLight');
  assert(isMagic || isSoftNL || isNL, 'Expected S[Magic_Dagger] or S[A]_Soft_NoLight/NoLight, got ' + mat.shader);
  g.program = isMagic ? 'magic_dagger' : (isSoftNL ? 'soft_nolight' : 'nolight');

  const ix = flver.index.slice();
  for (let i = 0; i < ix.length; i += 3) [ix[i + 1], ix[i + 2]] = [ix[i + 2], ix[i + 1]];
  g.mesh = 'rb_s' + mid;
  out.meshes[g.mesh] = {
    position: flver.position, normal: flver.normal, tangent: flver.tangent,
    uv: flver.uv, color: flver.color, index: ix,
    vertices: flver.position.length / 3, triangles: ix.length / 3,
  };
  assert([2, 4].includes(mat.params.g_BlendMode), 'Unexpected g_BlendMode ' + mat.params.g_BlendMode);
  g.blend = mat.params.g_BlendMode === 4 ? 'add' : 'alpha';
  g.cullBack = Boolean(flver.cullBackfaces);

  g.textures = {};
  for (const sam of mat.samplers) {
    const slot = 'tex' + /Texture2D_(\d)/.exec(sam.type)[1];
    const tid = Number(/s(\d+)_/.exec(sam.path)[1]);
    const tkey = Object.entries(plan.textures).find(([_, v]) => v === tid)?.[0];
    assert(tkey, 'Unmapped texture ID ' + tid);
    g.textures[slot] = tkey;
    const flvTex = flver.tiling.find(t => t.type === sam.type);
    assert.deepEqual(flvTex.scale, [1, 1]);
  }
  const pfx = isMagic ? 'S_Magic_Dagger__snp_0_' : (isSoftNL ? 'S_A__Soft_NoLight_snp_0_' : 'S_A__NoLight_snp_0_');
  g.statics = {};
  for (const [k, v] of Object.entries(mat.params)) {
    if (k.startsWith(pfx)) {
      g.statics[k.slice(pfx.length)] = Array.isArray(v) && k.includes('_color_') ? v.slice(0, 4) : v;
    }
  }
  if (Array.isArray(mat.params.g_DiffuseMapColor)) {
    const dm = mat.params.g_DiffuseMapColor;
    g.diffuseMapColor = [dm[0], dm[1], dm[2], 1.0];
  }
  const uv1 = Array.isArray(mat.params['group_1_CommonUV-UVParam']) ? mat.params['group_1_CommonUV-UVParam'] : [1, 1];
  const uv10 = Array.isArray(mat.params['group_10_CommonUV-UVParam']) ? mat.params['group_10_CommonUV-UVParam'] : [1, 1];
  g.uvTile = isMagic
    ? [[1, 1, 0, 0], [uv1[0], uv1[1], 0, 0], [uv1[0], uv1[1], 0, 0], [uv10[0], uv10[1], 0, 0]]
    : [[1, 1, 0, 0]];
  const ar = Array.isArray(mat.params.g_AlphaRef) ? mat.params.g_AlphaRef : [0, 0];
  g.alphaRef = [ar[0] / 255, ar[1] / 255];
  modelRows.push({ key: g.key, model: mid, program: g.program, shader: mat.shader, blend: g.blend, cullBack: g.cullBack, uv1, uv10, alphaRef: ar, vertices: flver.position.length / 3, triangles: ix.length / 3 });
}

function compareFxr(a, b, key = '', state = { maxErr: 0, nums: 0, diffs: [] }) {
  if (typeof a === 'number' && typeof b === 'number') {
    state.maxErr = Math.max(state.maxErr, Math.abs(a - b));
    state.nums++;
    return state;
  }
  if (a && b && typeof a === 'object' && typeof b === 'object') {
    assert.equal(Array.isArray(a), Array.isArray(b), key);
    assert.deepEqual(Object.keys(a).sort(), Object.keys(b).sort(), 'keys ' + key);
    for (const k of Object.keys(a)) compareFxr(a[k], b[k], key + '/' + k, state);
    return state;
  }
  if (a !== b) state.diffs.push({ key, a, b });
  return state;
}

out.nativeFxrs = {};
const fxrReports = [];
let globalMaxErr = 0;
let totalNums = 0;
let sampleRichApp = null;

function findFirstRichApp(node) {
  if (sampleRichApp) return;
  for (const c of node.configs || []) {
    if (c.appearance && c.appearance.type === 10015) { sampleRichApp = c.appearance; return; }
  }
  for (const ch of node.nodes || []) findFirstRichApp(ch);
}

for (const probe of plan.probes) {
  const leaf = `f${String(probe.id).padStart(9, '0')}.fxr`;
  const rb = FXR.read(fs.readFileSync(path.join(W, 'pack/unpacked', leaf)), Game.Nightreign).toJSON();
  assert.equal(rb.id, probe.id);
  assert.equal(rb.root.unk10500.initialSimulationTime, 0);
  const rich = ABI_RICH_CONTRACT.tree(rb);
  findFirstRichApp(rb.root);

  let bbCount = 0;
  function checkBillboards(node) {
    for (const c of node.configs || []) {
      const a = c.appearance;
      if (a && (a.type === 603 || a.type === 'BillboardEx' || a.blendMode !== undefined)) {
        if (a.blendMode === 1) throw new Error(`Forbidden BillboardEx blendMode=1 (Source) in FXR ${probe.id}!`);
        if (a.type === 603 || a.blendMode !== undefined) bbCount++;
      }
    }
    for (const ch of node.nodes || []) checkBillboards(ch);
  }
  checkBillboards(rb.root);
  if (src.nativeFxrs[String(probe.id)]) {
    const st = compareFxr(src.nativeFxrs[String(probe.id)], rb);
    assert(st.maxErr < 0.001, `FXR drift on ${probe.id}: ${st.maxErr}`);
    assert.equal(st.diffs.length, 0, JSON.stringify(st.diffs.slice(0, 3)));
    globalMaxErr = Math.max(globalMaxErr, st.maxErr);
    totalNums += st.nums;
    out.nativeFxrs[String(probe.id)] = rb;
  }
  fxrReports.push({ id: probe.id, label: probe.label, richModels: rich.length, billboardsChecked: bbCount, peakColor: Math.max(0, ...rich.map(r => r.peak)) });
}

if (sampleRichApp) {
  const badRot = structuredClone(sampleRichApp); badRot.rotationX = -90;
  assert.throws(() => ABI_RICH_CONTRACT.appearance(badRot), /must be literal zero/);
  const badCol = structuredClone(sampleRichApp); badCol.color3 = [1, 2.001, 1, 1];
  assert.throws(() => ABI_RICH_CONTRACT.appearance(badCol), /exceeds 2/);
}

fs.mkdirSync(path.join(W, 'preview/spec/readback'), { recursive: true });
fs.writeFileSync(path.join(W, 'preview/spec/readback/spec.json'), JSON.stringify(out));
fs.writeFileSync(path.join(W, 'analysis/readback-reconstruction.json'), JSON.stringify({
  status: 'PASS',
  models: modelRows,
  fxrs: fxrReports,
  textureCount: Object.keys(decoded).length,
  numericPropertiesCompared: totalNums,
  maxFxrNumericError: globalMaxErr,
  negativeContractChecks: sampleRichApp ? { ownRotationMinus90: 'REJECTED', colorSlot2_001: 'REJECTED' } : 'SKIPPED_NO_MODELS',
}, null, 2));
console.log(`READBACK_PASS: ${modelRows.length} models, ${fxrReports.length} FXRs, ${Object.keys(decoded).length} BC7 textures, maxFxrErr=${globalMaxErr.toExponential(3)}`);
