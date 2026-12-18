/** Stage 3c: Fully declarative node-tree FXR compiler for SkillPort VFX.
 *  Reads <WORK/vfx>/preview/spec/v1/spec.json (groups + fxrDefs) and <WORK/vfx>/pack/plan.json,
 *  builds all FXR + ffxreslist payloads, verifies ABI_RICH_CONTRACT + zero BillboardEx blendMode=1,
 *  and writes nativeFxrs + nativeBindings back into spec.json for simulation & readback. */
import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import {
  FXR, Game, BasicNode, NodeAttributes, ParticleAttributes,
  PeriodicEmitter, PointEmitterShape, DiskEmitterShape, SphereEmitterShape, BoxEmitterShape, CylinderEmitterShape, CircularSpread,
  StaticNodeTransform, NodeSpin, NodeTranslation, ParticleSpeed, ParticleAcceleration,
  BillboardEx, MultiTextureBillboardEx, Distortion, PointLight, FadeTermination,
  LinearProperty, SteppedProperty, ConstantProperty,
  RandomRangeModifier, RandomFractionModifier, Keyframe
} from '@cccode/fxr';
import './preview/rich_contract.js';
if (['--help','-h'].includes(process.argv[2])) {
  console.log('Usage: node vfx_build_fxr.mjs --work WORK/vfx');
  process.exit(0);
}

function getArg(flag, fallback = null) {
  const idx = process.argv.indexOf(flag);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  const pref = process.argv.find(a => a.startsWith(flag + '='));
  return pref ? pref.slice(flag.length + 1) : fallback;
}

const W = path.resolve(getArg('--work') || '.');
const TEMPLATES = path.resolve(getArg('--templates') || path.join(import.meta.dirname, 'templates'));
const readJson = p => JSON.parse(fs.readFileSync(p, 'utf8').replace(/^\uFEFF/, ''));
const specPath = path.join(W, 'preview/spec/v1/spec.json');
const spec = readJson(specPath);
const plan = readJson(path.join(W, 'pack/plan.json'));
const F = Math.fround;
const snap60 = d => F(Math.round((d || 0) * 60) / 60);

const lin = pts => {
  const arr = pts.length === 1 ? [pts[0], [pts[0][0] + 1.0, pts[0][1]]] : pts;
  return new LinearProperty(false, arr.map(([t, v]) => new Keyframe(F(t), Array.isArray(v) ? v.map(F) : F(v))));
};
const step = pts => {
  const base = pts[0][0] > 0 ? [[0, pts[0][1]], ...pts] : pts;
  const arr = base.length === 1 ? [base[0], [base[0][0] + 1.0, base[0][1]]] : base;
  return new SteppedProperty(false, arr.map(([t, v]) => new Keyframe(F(t), Array.isArray(v) ? v.map(F) : F(v))));
};
const curve = (fr, fn) => lin(fr.map(f => [f.t, fn(f)]));
const stepCurve = (fr, fn) => step(fr.map(f => [f.t, fn(f)]));
const na = (duration, delay = 0, attach = 1) => new NodeAttributes({ duration: F(duration), delay: F(delay), attachment: attach, unk_ds3_f1_1: 0 });
const pa = (duration, attach = 1) => new ParticleAttributes({ duration, attachment: attach });
const once = () => new PeriodicEmitter({ interval: 32, perEmission: 1, totalEmissions: -1, maxConcurrent: 1, unk_ds3_f1_1: 0 });
const rnd = (range, seed) => Math.abs(range[1] - range[0]) < 1e-9
  ? range[0]
  : new ConstantProperty(0, [new RandomRangeModifier(Math.min(...range), Math.max(...range), seed)]);
const encUtf16 = name => {
  let b = Buffer.from(name + '\0', 'utf16le');
  if (b.length % 4) b = Buffer.concat([b, Buffer.alloc(4 - b.length % 4)]);
  return Array.from({ length: b.length / 4 }, (_, i) => b.readInt32LE(i * 4));
};

function speedFromSamples(samples) {
  const pts = [];
  for (let i = 0; i < samples.length - 1; i++) {
    const dt = samples[i + 1][0] - samples[i][0];
    pts.push([samples[i][0], dt > 1e-6 ? (samples[i + 1][1] - samples[i][1]) / dt : 0]);
  }
  pts.push([samples.at(-1)[0], 0]);
  return step(pts);
}

function speedFromFrames(fr, axisIdx) {
  const pts = [];
  for (let i = 0; i < fr.length - 1; i++) {
    const dt = fr[i + 1].t - fr[i].t;
    pts.push([fr[i].t, dt > 1e-6 ? (fr[i + 1].rotation[axisIdx] - fr[i].rotation[axisIdx]) / dt : 0]);
  }
  pts.push([fr.at(-1).t, 0]);
  return step(pts);
}

// Extract vanilla 675886 RichModel 83280 prototype
let prototype = null;
const vanilla = FXR.read(fs.readFileSync(path.join(TEMPLATES, 'f000675886.fxr')), Game.Nightreign);
function findProto(n) {
  for (const c of n.configs || []) {
    if (!prototype && c.appearance?.model?.toJSON?.() === 83280) prototype = c.appearance;
  }
  for (const ch of n.nodes || []) findProto(ch);
}
findProto(vanilla.root);
assert(prototype, 'Vanilla f000675886.fxr RichModel 83280 prototype required');
const protoJson = prototype.toJSON();
const allowedOverrides = new Set([
  'model', 'sizeX', 'sizeY', 'sizeZ',
  'rotationX', 'rotationY', 'rotationZ',
  'angularSpeedX', 'angularSpeedY', 'angularSpeedZ',
  'angularSpeedMultiplierX', 'angularSpeedMultiplierY', 'angularSpeedMultiplierZ',
  'color3', 'rgbMultiplier', 'alphaMultiplier', 'offsetUV', 'speedUV', 'uniformScale', 'orientation'
]);
for (let i = 24; i <= 43; i++) allowedOverrides.add('unk_nr_p1_' + i);
for (let i = 0; i < 4; i++) allowedOverrides.add('unk_nr_s10_' + i);

const appearanceKeys = new WeakMap();
const byKey = Object.fromEntries(spec.groups.map(g => [g.key, g]));

function buildModelNode(g, opts = {}) {
  const fr = g.frames;
  const n = g.native;
  const mid = plan.models[g.modelKey || g.key];
  assert(mid !== undefined, 'Missing model ID in plan.models for ' + (g.modelKey || g.key));
  assert(n.staticOrientationBaked, 'Static orientation must be baked: ' + g.key);
  const prog = g.program || 'magic_dagger';
  assert(['magic_dagger', 'soft_nolight', 'nolight'].includes(prog), 'Unsupported RichModel program: ' + prog);

  const alphaMul = opts.alphaScale ?? 1.0;
  const rgbScale = opts.rgbScale ?? n.rgbScale ?? 1.0;
  const scaleMul = opts.scaleMul ?? 1.0;
  const scaleXMul = opts.scaleXMul ?? 1.0;
  const scaleYMul = opts.scaleYMul ?? 1.0;
  const scaleZMul = opts.scaleZMul ?? 1.0;
  const delay = snap60(opts.delay ?? g.emission?.delay ?? 0.0);

  const a = Object.assign(Object.create(Object.getPrototypeOf(prototype)), prototype);
  for (let i = 24; i <= 43; i++) a['unk_nr_p1_' + i] = 0;
  for (let i = 0; i < 4; i++) a['unk_nr_s10_' + i] = [];

  const uvProp = Array.isArray(g.uvStepKeys) && g.uvStepKeys.length >= 1
    ? step(g.uvStepKeys)
    : (g.uvMode === 'step' ? stepCurve(fr, f => f.uvOff || [0, 0]) : curve(fr, f => f.uvOff || [0, 0]));

  Object.assign(a, {
    model: mid,
    sizeX: curve(fr, f => f.scale[0] * scaleMul * scaleXMul),
    sizeY: curve(fr, f => f.scale[1] * scaleMul * scaleYMul),
    sizeZ: curve(fr, f => f.scale[2] * scaleMul * scaleZMul),
    rotationX: 0, rotationY: 0, rotationZ: 0,
    angularSpeedX: 0, angularSpeedY: 0, angularSpeedZ: 0,
    angularSpeedMultiplierX: 1, angularSpeedMultiplierY: 1, angularSpeedMultiplierZ: 1,
    color3: curve(fr, f => [Math.min(1.99, f.color[0]), Math.min(1.99, f.color[1]), Math.min(1.99, f.color[2]), Math.min(1.99, f.color[3] * alphaMul)]),
    offsetUV: uvProp,
    uniformScale: false,
  });
  if (n.orientation !== undefined) {
    assert([1, 4].includes(n.orientation), 'Unsupported converted camera alignment');
    a.orientation = n.orientation;
  }
  if (Math.abs(rgbScale - 1.0) > 1e-6) a.rgbMultiplier = F(rgbScale);
  if (n.alphaScale !== undefined && Math.abs(n.alphaScale - 1.0) > 1e-6) a.alphaMultiplier = F(n.alphaScale);
  if (Array.isArray(n.speedUV) && (Math.abs(n.speedUV[0]) > 1e-7 || Math.abs(n.speedUV[1]) > 1e-7)) {
    a.speedUV = n.speedUV.map(F);
  }

  if (prog === 'magic_dagger') {
    const scMap = {
      float_37: 'SC_Mask_Threshold',
      float_3: 'SC_Albedo02_Strength',
      float_4: 'SC_Albedo01_Strength',
      float_1: 'SC_Emissive',
    };
    let scSlot = 0;
    for (const [field, scName] of Object.entries(scMap)) {
      if (fr.some(f => f.sc && f.sc[field] !== undefined && Math.abs(f.sc[field] - g.statics[field]) > 1e-6)) {
        assert(scSlot < 4, 'Max 4 SC slots');
        a['unk_nr_s10_' + scSlot] = encUtf16(scName);
        a['unk_nr_p1_' + (24 + scSlot * 5)] = curve(fr, f => f.sc[field]);
        scSlot++;
      }
    }
  }

  const aJson = a.toJSON();
  for (const [k, v] of Object.entries(protoJson)) {
    if (!allowedOverrides.has(k)) {
      assert.deepEqual(aJson[k], v, `Unexpected prototype drift on ${g.key}.${k}`);
    }
  }
  ABI_RICH_CONTRACT.appearance(aJson, g.key);
  appearanceKeys.set(a, g.key);

  const attach = opts.attachment ?? n.attachment ?? 1;
  const leaf = new BasicNode([na(n.life + 0.05, 0, attach), pa(n.life, attach), once(), new PointEmitterShape(0), a]);
  const spinArgs = {};
  let hasSpin = false;
  for (const [optK, curveK, numK, argK] of [
    ['spinX', 'extraSpinCurveX', 'extraSpinX', 'angularSpeedX'],
    ['spinY', 'extraSpinCurveY', 'extraSpinY', 'angularSpeedY'],
    ['spinZ', 'extraSpinCurveZ', 'extraSpinZ', 'angularSpeedZ'],
  ]) {
    const sv = opts[optK] ?? n[curveK] ?? n[numK];
    if (Array.isArray(sv) && sv.length >= 2) {
      spinArgs[argK] = speedFromSamples(sv);
      hasSpin = true;
    } else if (typeof sv === 'number' && Math.abs(sv) > 1e-9) {
      spinArgs[argK] = F(sv);
      hasSpin = true;
    }
  }
  const spinCfg = hasSpin ? [new NodeSpin(spinArgs)] : [];

  const offset = opts.offset ?? n.offset ?? [0, 0, 0];
  const nodeRot = opts.rotation ?? n.rotation ?? [0, 0, 0];
  const nodeCfg = [na(n.life + 0.1, delay, attach), pa(n.life, attach)];
  if (offset.some(v => Math.abs(v) > 1e-6) || nodeRot.some(v => Math.abs(v) > 1e-6)) {
    nodeCfg.push(new StaticNodeTransform({ offset: offset.map(F), rotation: nodeRot.map(F) }));
  }
  const transPts = opts.translation ?? n.translation;
  if (Array.isArray(transPts) && transPts.length >= 2) {
    nodeCfg.push(new NodeTranslation({ translation: lin(transPts), unkAlignWithMotion: opts.alignWithMotion ?? 0 }));
  }
  nodeCfg.push(...spinCfg);
  return new BasicNode(nodeCfg, [leaf]);
}

function buildBillboardNode(g, opts = {}) {
  const n = g.native;
  const meanLife = (n.life[0] + n.life[1]) / 2;
  const maxLife = Math.max(...n.life);
  const meanSize = (n.size[0] + n.size[1]) / 2;
  const frac = Math.abs(n.size[1] - n.size[0]) / Math.max(1e-9, Math.abs(n.size[0] + n.size[1]));
  const seed = 2000 + g.index * 37 + (opts.seedOffset || 0);
  const fr = n.curves.map(f => ({ ...f, t: f.u * meanLife }));

  const szMul = opts.sizeScale ?? 1.0;
  const width = curve(fr, f => meanSize * szMul * f.size[0] * (n.parentScale?.[0] ?? 1));
  if (frac > 1e-6) width.withModifiers(new RandomFractionModifier(F(frac), seed));
  const height = curve(fr, f => meanSize * szMul * f.size[1] * (n.parentScale?.[1] ?? 1) * (n.stretch ? (n.length || 1) : 1) + (n.stretch ? (n.speed[0] + n.speed[1]) * 0.5 * (n.velocityScale || 0) : 0));
  if (frac > 1e-6) height.withModifiers(new RandomFractionModifier(F(frac), seed));

  const alphaMul = opts.alphaScale ?? 1.0;
  const color3 = curve(fr, f => {
    const c = f.color.map((v, i) => v * n.color[i] * (i === 3 ? alphaMul : 1.0));
    const sum = c[0] + c[1] + c[2];
    return c.map((v, i) => i < 3 ? Math.sqrt(Math.max(0, v * sum)) : v);
  });

  // Native Nightreign FXR BlendMode enum: 2=Normal (alpha), 4=Add (additive); NEVER 1=Source!
  const blendMode = g.blend === 'add' ? 4 : 2;
  const totalFrames = n.totalFrames || 1;
  let frameIndexProp;
  if (Array.isArray(n.frameKeys) && n.frameKeys.length >= 1) {
    frameIndexProp = step(n.frameKeys);
  } else {
    frameIndexProp = lin([[0, 0], [meanLife, Math.max(0, totalFrames - 0.001)]]);
  }
  const common = {
    blendMode,
    width, height, color3,
    rotationX: Array.isArray(n.rotationX) ? rnd(n.rotationX, seed + 4) : F(n.rotationX ?? 0),
    rotationY: Array.isArray(n.rotationY) ? rnd(n.rotationY, seed + 5) : F(n.rotationY ?? 0),
    rotationZ: rnd(n.rotation, seed + 1),
    angularSpeedX: speedFromFrames(fr, 0),
    angularSpeedY: speedFromFrames(fr, 1),
    angularSpeedZ: speedFromFrames(fr, 2),
    rgbMultiplier: F((n.colorScale ?? 1.0) * (opts.colorScaleMul ?? 1.0)),
    orientation: n.orientation ?? 1,
    alphaThreshold: F(n.alphaThreshold ?? 0),
    columns: n.columns || 1,
    totalFrames,
    interpolateFrames: false,
    uniformScale: false,
    scaleBeforeRotation: true,
    frameIndex: frameIndexProp,
    depthBlend: false,
    lighting: -1,
    bloom: g.blend === 'add',
  };
  const [su, sv, ou, ov, vu, vv] = n.maskUV || [1, 1, 0, 0, 0, 0];
  const a = g.textures.tex2 ? new MultiTextureBillboardEx({
    ...common, layer1: plan.textures[g.textures.tex1], layer2: plan.textures[g.textures.tex2], layer3: 0,
    unk_ds3_f2_10: 1, unk_ds3_f2_11: 0,
    layer2ScaleU: F(su), layer2ScaleV: F(sv), layer2OffsetU: F(ou), layer2OffsetV: F(ov),
    layer2SpeedU: F(vu), layer2SpeedV: F(vv),
  }) : new BillboardEx({ ...common, texture: plan.textures[g.textures.tex1] });
  appearanceKeys.set(a, g.key);

  const life = rnd(n.life, seed + 2);
  const attach = opts.attachment ?? n.attachment ?? 0;
  const e = g.emission;
  const perEmit = Math.max(1, e.perEmission || 1);
  const emitter = e.rate > 0
    ? new PeriodicEmitter({ interval: F(1 / e.rate), perEmission: step([[0, perEmit], [Math.max(0, e.duration - 1e-5), 0]]), totalEmissions: -1, maxConcurrent: e.cap, unk_ds3_f1_1: 0 })
    : new PeriodicEmitter({ interval: 32, perEmission: Math.max(1, e.bursts?.[0]?.count || 1), totalEmissions: -1, maxConcurrent: e.cap, unk_ds3_f1_1: 0 });

  let shape;
  if (n.shape === 'point') {
    shape = new PointEmitterShape(0);
  } else if (n.shape === 'disk') {
    shape = new DiskEmitterShape({ radius: F(n.radius ?? 0.5), emitInside: n.emitInside ?? true, direction: 0 });
  } else if (n.shape === 'cylinder') {
    shape = new CylinderEmitterShape({
      radius: F(n.radius),
      height: F(n.height ?? 0.15),
      direction: n.direction ?? 0,
      emitInside: n.emitInside ?? false,
      yAxis: true,
    });
  } else if (n.shape === 'box') {
    const bs = n.boxSize || [0.5, 0.2, 0.5];
    shape = new BoxEmitterShape({
      sizeX: F(bs[0]),
      sizeY: F(bs[1]),
      sizeZ: F(bs[2]),
      direction: 0,
      emitInside: n.emitInside ?? true,
    });
  } else {
    shape = new SphereEmitterShape({ radius: F(n.radius ?? 0.05), emitInside: n.emitInside ?? true });
  }

  const delay = snap60(opts.delay ?? e.delay ?? 0);
  const scaleOff = (n.scaleParentOffset && opts.scaleMul) ? opts.scaleMul : 1.0;
  const rawPos = opts.parentPosition ?? n.parentPosition ?? [0, 0, 0];
  const pPos = rawPos.map(v => v * scaleOff);
  const pRot = opts.parentRotation ?? n.parentRotation ?? [0, 0, 0];
  const cfg = [
    na(e.duration + maxLife + 0.25, delay, 1),
    pa(life, attach),
    new StaticNodeTransform({ offset: pPos.map(F), rotation: pRot.map(F) }),
    emitter,
    shape,
  ];
  const transPts = opts.translation ?? n.translation;
  if (Array.isArray(transPts) && transPts.length >= 2) {
    cfg.push(new NodeTranslation({ translation: lin(transPts), unkAlignWithMotion: 0 }));
  }
  if (n.spreadAngle) {
    cfg.push(new CircularSpread({ angle: F(n.spreadAngle), distribution: 0 }));
  }
  cfg.push(
    new ParticleSpeed({ speed: rnd(n.speed, seed + 3), gravity: F(n.gravity ?? 0) }),
    a,
  );
  return new BasicNode(cfg);
}

function buildDistortionNode(g, opts = {}) {
  const fr = g.frames, n = g.native;
  const delay = opts.delay !== undefined ? snap60(opts.delay) : snap60((g.emission?.delay || 0) + (opts.delayOffset || 0));
  const a = new Distortion({
    shape: 0, mode: 1,
    sizeX: curve(fr, f => f.scale[0]),
    sizeY: curve(fr, f => f.scale[2]),
    sizeZ: 1,
    color: curve(fr, f => [1, 1, 1, f.color[3]]), // STRICTLY WHITE CARRIER!
    intensity: F(n.intensity ?? 0.007),
    normalMap: plan.textures[g.textures.normal],
    mask: plan.textures[g.textures.mask],
    texture: 0,
    orientation: 1,
    normalMapOffsetV: -0.5,
    normalMapScaleU: 1,
    normalMapScaleV: 1,
    uniformScale: false,
  });
  appearanceKeys.set(a, g.key);
  const leaf = new BasicNode([na(n.life + 0.05, 0, 1), pa(n.life, 1), once(), new PointEmitterShape(0), a]);
  return new BasicNode([
    na(n.life + 0.1, delay, 1),
    new NodeTranslation({ translation: curve(fr, f => f.pos), unkAlignWithMotion: 0 }),
  ], [leaf]);
}

function buildLightNode(g, opts = {}) {
  const n = g.native;
  const delay = opts.delay !== undefined ? snap60(opts.delay) : snap60((g.emission?.delay || 0) + (opts.delayOffset || 0));
  const a = new PointLight({
    diffuseColor: n.color.map(F),
    radius: F(n.range),
    diffuseMultiplier: lin([[0, 0], [0.06, n.intensity], [n.life * 0.55, n.intensity * 0.65], [n.life, 0]]),
    specularMultiplier: lin([[0, 0], [0.06, n.intensity], [n.life * 0.55, n.intensity * 0.65], [n.life, 0]]),
    maxViewDistance: 100,
    volumeDensity: 0,
  });
  appearanceKeys.set(a, g.key);
  return new BasicNode([
    na(n.life + 0.1, delay, 1),
    pa(n.life, 1),
    once(),
    new PointEmitterShape(0),
    new StaticNodeTransform({ offset: n.position.map(F), rotation: [0, 0, 0] }),
    a,
  ]);
}

function buildSpinConfig(specNode) {
  const spinArgs = {};
  let any = false;
  for (const [prop, key] of [['spinX', 'angularSpeedX'], ['spinY', 'angularSpeedY'], ['spinZ', 'angularSpeedZ']]) {
    const v = specNode[prop];
    if (Array.isArray(v) && v.length >= 2) {
      spinArgs[key] = speedFromSamples(v);
      any = true;
    } else if (typeof v === 'number' && Math.abs(v) > 1e-9) {
      spinArgs[key] = F(v);
      any = true;
    }
  }
  return any ? new NodeSpin(spinArgs) : null;
}

function compileNode(nodeSpec) {
  const kind = nodeSpec.kind;
  if (kind === 'model') {
    const g = byKey[nodeSpec.group];
    assert(g, 'Unknown model group: ' + nodeSpec.group);
    return buildModelNode(g, nodeSpec);
  }
  if (kind === 'billboard') {
    const g = byKey[nodeSpec.group];
    assert(g, 'Unknown billboard group: ' + nodeSpec.group);
    const centers = nodeSpec.sectorCenters;
    if (!Array.isArray(centers) || centers.length <= 1) return buildBillboardNode(g, nodeSpec);
    const n = centers.length;
    const emission = g.emission;
    const share = (total, i) => Math.floor((i + 1) * total / n) - Math.floor(i * total / n);
    return new BasicNode([], centers.map((parentPosition, i) => {
      const perEmission = share(emission.perEmission, i);
      const cap = Math.max(perEmission, share(emission.cap, i));
      const bursts = emission.bursts?.map(b => ({ ...b, count: perEmission }));
      return buildBillboardNode(
        { ...g, emission: { ...emission, perEmission, cap, bursts } },
        { ...nodeSpec, parentPosition, seedOffset: (nodeSpec.seedOffset ?? 0) + i * 101 },
      );
    }));
  }
  if (kind === 'distortion') {
    const g = byKey[nodeSpec.group];
    assert(g, 'Unknown distortion group: ' + nodeSpec.group);
    return buildDistortionNode(g, nodeSpec);
  }
  if (kind === 'light') {
    const g = byKey[nodeSpec.group];
    assert(g, 'Unknown light group: ' + nodeSpec.group);
    return buildLightNode(g, nodeSpec);
  }
  if (kind === 'group') {
    const cfg = [na(nodeSpec.duration ?? 2.0, snap60(nodeSpec.delay || 0), nodeSpec.attachment ?? 1)];
    if (nodeSpec.offset !== undefined || nodeSpec.rotation !== undefined) {
      cfg.push(new StaticNodeTransform({
        offset: (nodeSpec.offset || [0, 0, 0]).map(F),
        rotation: (nodeSpec.rotation || [0, 0, 0]).map(F),
      }));
    }
    if (Array.isArray(nodeSpec.translation) && nodeSpec.translation.length >= 2) {
      cfg.push(new NodeTranslation({
        translation: lin(nodeSpec.translation),
        unkAlignWithMotion: nodeSpec.alignWithMotion ?? 0,
      }));
    }
    const sc = buildSpinConfig(nodeSpec);
    if (sc) cfg.push(sc);
    const children = (nodeSpec.children || []).map(compileNode);
    return new BasicNode(cfg, children);
  }
  throw Error('Unsupported FXR node kind: ' + kind);
}

function collectResources(nodes) {
  const res = new Set();
  function walk(n) {
    for (const c of n.configs || []) {
      const a = c.appearance;
      if (!a) continue;
      const gkey = appearanceKeys.get(a);
      const g = byKey[gkey];
      if (!g) continue;
      if (g.mesh) res.add(`s${plan.models[g.modelKey || g.key]}.flver`);
      for (const tkey of Object.values(g.textures || {})) {
        const suf = spec.textures[tkey].normal ? 'n' : 'a';
        res.add(`s${plan.textures[tkey]}_${suf}.tif`);
      }
    }
    for (const ch of n.nodes || []) walk(ch);
  }
  for (const n of nodes) walk(n);
  return [...res].sort();
}

function collectBindings(nodes) {
  const paths = [];
  function walk(n, p = []) {
    for (let ci = 0; ci < (n.configs || []).length; ci++) {
      const a = n.configs[ci].appearance;
      if (a && appearanceKeys.has(a)) {
        paths.push({ key: appearanceKeys.get(a), path: p, config: ci, type: a.type });
      }
    }
    for (let i = 0; i < (n.nodes || []).length; i++) walk(n.nodes[i], [...p, i]);
  }
  nodes.forEach((n, i) => walk(n, [i]));
  return paths;
}

fs.mkdirSync(path.join(W, 'payload'), { recursive: true });
fs.mkdirSync(path.join(W, 'analysis/fxr-readback'), { recursive: true });

assert(spec.fxrDefs && typeof spec.fxrDefs === 'object', 'spec.fxrDefs map is required by vfx_build_fxr.mjs');

const report = [];
const nativeFxrs = {};
const nativeBindings = {};

for (const probe of plan.probes) {
  const def = spec.fxrDefs[String(probe.id)] || spec.fxrDefs[probe.kind];
  assert(def, `Missing fxrDefs entry for probe id=${probe.id} kind=${probe.kind}`);
  const nodes = (def.nodes || []).map(compileNode);
  const bindings = collectBindings(nodes);
  const resources = collectResources(nodes);
  const fxr = new FXR(probe.id, def.dur, nodes);
  fxr.root.termination = new FadeTermination(def.terminationFade ?? 0.12);
  fxr.root.unk10500.initialSimulationTime = 0;

  const raw = Buffer.from(fxr.toArrayBuffer(Game.Nightreign));
  const rb = FXR.read(raw, Game.Nightreign).toJSON();
  const richChecks = ABI_RICH_CONTRACT.tree(rb);
  assert.equal(rb.id, probe.id);
  assert.equal(rb.root.unk10500.initialSimulationTime, 0);

  // Enforce ZERO BillboardEx blendMode === 1!
  let bbCount = 0;
  function checkBb(node) {
    for (const c of node.configs || []) {
      const a = c.appearance;
      if (a && (a.type === 603 || a.blendMode !== undefined)) {
        if (a.blendMode === 1) throw Error(`Forbidden BillboardEx blendMode=1 in FXR ${probe.id}`);
        bbCount++;
      }
    }
    for (const ch of node.nodes || []) checkBb(ch);
  }
  checkBb(rb.root);

  const name = `f${String(probe.id).padStart(9, '0')}`;
  fs.writeFileSync(path.join(W, 'payload', name + '.fxr'), raw);
  fs.writeFileSync(path.join(W, 'payload', name + '.ffxreslist'), resources.join('\r\n') + '\r\n');
  fs.writeFileSync(path.join(W, 'analysis/fxr-readback', name + '.json'), JSON.stringify(rb));

  if (def.includeInPreview !== false) {
    nativeFxrs[String(probe.id)] = rb;
    nativeBindings[String(probe.id)] = bindings;
  }
  report.push({
    id: probe.id, label: probe.label, kind: probe.kind,
    bytes: raw.length, appearances: bindings.length,
    richModelsChecked: richChecks.length, billboardsChecked: bbCount,
    maxColorPeak: Math.max(0, ...richChecks.map(r => r.peak)),
    resourcesCount: resources.length,
  });
}

spec.nativeFxrs = nativeFxrs;
spec.nativeBindings = nativeBindings;
fs.writeFileSync(specPath, JSON.stringify(spec));
fs.writeFileSync(path.join(W, 'analysis/fxr-build.json'), JSON.stringify({
  status: 'PASS',
  prototype: { source: 'templates/f000675886.fxr', model: 83280 },
  probes: report,
}, null, 2));

console.log('FXR_OK:');
for (const r of report) {
  console.log(`  f${String(r.id).padStart(9, '0')} (${String(r.kind).padEnd(18)}): ${String(r.bytes).padStart(6)} B, ${String(r.appearances).padStart(2)} apps, ${String(r.richModelsChecked).padStart(2)} RichModels (peak=${r.maxColorPeak.toFixed(3)}), ${String(r.billboardsChecked).padStart(2)} BBs, ${String(r.resourcesCount).padStart(2)} res`);
}

