/** Author a bounded native NR effect from hash-pinned source particle samples.
 * Every emitted source particle has its own finite native branch, including
 * distance-emitted children. Native float32 conversion is independently bounded
 * before the existing deterministic FXR writer is used. This is static evidence,
 * not Unity CPU or in-game renderer equivalence.
 */
import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {
  FXR, Game, BasicNode, NodeAttributes, StaticNodeTransform, NodeTranslation,
  NodeSpin, ParticleAttributes, PointEmitterShape, PeriodicEmitter, RichModel,
  PointLight, LinearProperty, SteppedProperty, Keyframe, InitialDirection, FadeTermination,
} from '@cccode/fxr';
import {serializeNightreignFXR, writeNightreignFXR} from '../EldenNR-FxrAdapter/index.mjs';

if (['-h','--help'].includes(process.argv[2])) {
  console.log('Usage: node Build-FxrScene.mjs config.json report.json');
  process.exit(0);
}
const [configPath, reportPath] = process.argv.slice(2);
assert(configPath && reportPath, 'Usage: node Build-FxrScene.mjs config.json report.json');
const hash = b => crypto.createHash('sha256').update(b).digest('hex');
const read = async p => JSON.parse((await fs.readFile(p, 'utf8')).replace(/^\uFEFF/, ''));
const config = await read(configPath);
assert.equal(config.schema, 'UnityVfxPort.FxrSceneRecipe.v1');
assert(Object.keys(config).every(k => ['schema','scene','models','fxrId','output','eventStopSeconds','fadeSeconds','coordinateBasis','lightPolicy','visibleBirthPolicy','visibleWindowPolicy','initialRootTranslation','meshAffineSourcePsIds','nativeAgeTransport'].includes(k)), 'Unknown recipe fields');
assert(['SourceIdentity','UnityToNrActorY180'].includes(config.coordinateBasis??'SourceIdentity'), 'Unknown source coordinate basis');
assert(['RetainSource','OmitUnmappedSourceLayerLights'].includes(config.lightPolicy??'RetainSource'), 'Unknown source light policy');
assert(['OriginalSource','SelectedPreviewOmitDistanceGlow','SelectedPreviewOmitDistanceChildren'].includes(config.visibleBirthPolicy??'OriginalSource'), 'Unknown visible birth policy');
if(config.initialRootTranslation!==undefined)assert(Array.isArray(config.initialRootTranslation)&&config.initialRootTranslation.length===3&&config.initialRootTranslation.every(x=>Number.isFinite(x)&&Math.abs(x)<10),'Invalid initial root translation');
assert(['SourceAutoFade','SelectedPreviewHardEventWindow'].includes(config.visibleWindowPolicy??'SourceAutoFade'),'Unknown visible window policy');
const nativeAgeTransport=config.nativeAgeTransport??'TexScrollUV';
assert(['TexScrollUV','MatrixScaleRatio'].includes(nativeAgeTransport),'Unknown native material-age transport');
if(nativeAgeTransport==='MatrixScaleRatio')assert.equal(config.visibleWindowPolicy,'SelectedPreviewHardEventWindow','Matrix transport requires the explicit selected source visibility contract');
async function pinned(input) {
  assert.deepEqual(Object.keys(input).sort(), ['path','sha256']);
  const bytes = await fs.readFile(input.path);
  assert.equal(hash(bytes), input.sha256, 'Stale source pin: '+input.path);
  return JSON.parse(bytes.toString('utf8').replace(/^\uFEFF/, ''));
}
const scene = await pinned(config.scene), models = await pinned(config.models);
assert.equal(scene.schema, 'UnityVfxPort.ParticleScene.v1');
assert.equal(models.schema, 'UnityVfxPort.PerPsModelBindings.v1');
assert(scene.fixedRootDemo && scene.timeUnit === 'seconds');
assert(Number.isInteger(config.fxrId) && config.fxrId > 0 && config.fxrId <= 999999999);
assert.equal(path.basename(config.output), 'f'+String(config.fxrId).padStart(9,'0')+'.fxr');
const existingOutput=await fs.readFile(config.output).catch(error=>{
  if(error.code==='ENOENT')return null;throw error;
});
assert(!(await fs.stat(reportPath).catch(()=>null)), 'Report already exists');
assert(config.eventStopSeconds >= 0 && config.eventStopSeconds <= 4);
assert(config.fadeSeconds > 0 && config.fadeSeconds <= 2);
assert.equal(scene.cleanup.endFreeMode, 2, 'Only proven source AutoFade mode is supported');
assert.equal(scene.cleanup.fadeDuration, config.fadeSeconds);
const definitions = new Map(scene.definitions.map(d=>[String(d.id),d]));
const bindings = new Map(models.bindings.map(b=>[String(b.sourcePsId),b]));
assert.equal(definitions.size, scene.definitions.length, 'Duplicate source PS identities');
assert.equal(bindings.size, models.bindings.length, 'Duplicate PS/model bindings');
assert(models.bindings.every(b=>Number.isInteger(b.modelId)&&b.modelId>0&&Math.fround(b.modelId)===b.modelId),
  'RichModel resource identities must be exactly float32-representable');
const f32 = x => {
  assert(Number.isFinite(x), 'Non-finite source value');
  const v = Math.fround(x); assert(Number.isFinite(v)); return Object.is(v,-0)?0:v;
};
const radToDeg = 180/Math.PI;
const meshAffineIds=new Set(config.meshAffineSourcePsIds??[]);
assert(meshAffineIds.size===(config.meshAffineSourcePsIds?.length??0),'Duplicate selected affine PS identities');
function affineCarrier(p){return meshAffineIds.has(String(p.sourcePsId??p.emitterId));}
function affineBoundsScale(p){
  assert.equal(p.rendererMode,4,'Only actual selected Mesh can use an affine VS carrier');
  assert(p.cause==='PRODUCTION_VIEWER_INDEPENDENT_SCHEDULE','Actual selected source production input required');
  // A conservative uniform carrier bounds scale. The private VS removes
  // only this scale and multiplies the literal source linear matrix. The
  // matrix L1 norm bounds its spectral norm; ceil is exact in float32 here.
  const scale=Math.ceil(Math.max(1,...p.samples.map(s=>{
    const a=s.sourceCanonicalModelMatrixColumnMajor;assert(a?.length===16&&a.every(Number.isFinite));
    return [0,1,2,4,5,6,8,9,10].reduce((sum,k)=>sum+Math.abs(a[k]),0);
  })));
  assert(scale>0&&scale<1000&&Math.fround(scale)===scale);return scale;
}
function matrixClockBounds(p){
  if(p.rendererMode===4){
    assert(affineCarrier(p),'Every matrix-clock Mesh requires a source-affine consumer');
    return affineBoundsScale(p);
  }
  assert.equal(p.rendererMode,1,'Matrix clock supports actual Mesh/Stretch consumers only');
  assert(p.cause==='PRODUCTION_VIEWER_INDEPENDENT_SCHEDULE','Actual selected source production history required');
  const scale=Math.ceil(Math.max(1,...p.samples.map(s=>{
    assert(s.stretch&&Number.isFinite(s.stretch.width)&&Number.isFinite(s.stretch.signedLength),'Missing selected Stretch sizes');
    return Math.abs(s.stretch.width)+Math.abs(s.stretch.signedLength)+1;
  })));
  assert(scale>0&&scale<1000&&Math.fround(scale)===scale);return scale;
}
const fade = global => Math.max(0, Math.min(1, 1-(global-config.eventStopSeconds)/config.fadeSeconds));
function alpha(p){
  if(config.visibleWindowPolicy!=='SelectedPreviewHardEventWindow')return property(p.samples,s=>fade(p.birthTimeSeconds+s.ageSeconds));
  const until=config.eventStopSeconds-p.birthTimeSeconds;
  if(until>=p.lifetimeSeconds)return 1;
  assert(until>0,'Hard-window particle was not omitted');
  return new SteppedProperty(false,[new Keyframe(0,1),new Keyframe(f32(until),0)]);
}
function property(samples, select) {
  const entries = samples.map(s=>[f32(s.ageSeconds), select(s)]);
  assert(entries.length >= 2 && entries[0][0] === 0);
  for (let i=1;i<entries.length;i++) assert(entries[i][0]>entries[i-1][0], 'Unordered source sample times');
  const same = (a,b) => JSON.stringify(a)===JSON.stringify(b);
  if (entries.every(e=>same(e[1],entries[0][1]))) return entries[0][1];
  return new LinearProperty(false, entries.map(([t,v])=>new Keyframe(t,Array.isArray(v)?v.map(f32):f32(v))));
}
function quaternionYXZ(q) {
  const n=Math.hypot(...q); assert(n>1e-9);
  const [x,y,z,w]=q.map(v=>v/n);
  const m23=2*(y*z-x*w), m13=2*(x*z+y*w), m33=1-2*(x*x+y*y);
  const ax=Math.asin(Math.max(-1,Math.min(1,-m23)));
  if (Math.abs(m23)<.999999999) return [ax,Math.atan2(m13,m33),Math.atan2(2*(x*y+z*w),1-2*(x*x+z*z))];
  return [ax,Math.atan2(-2*(x*z-y*w),1-2*(y*y+z*z)),0];
}
function quaternionFromY(direction) {
  const n=Math.hypot(...direction); if(n<1e-9) return [0,0,0,1];
  const [x,y,z]=direction.map(v=>v/n);
  if(y<-0.999999999) return [1,0,0,0];
  const q=[z,0,-x,1+y],qn=Math.hypot(...q);return q.map(v=>v/qn);
}
function rotations(p) {
  if(affineCarrier(p))return p.samples.map(()=>[0,0,0]);
  const rows=p.samples.map(s=>quaternionYXZ(p.rendererMode===1?quaternionFromY(s.stretch.worldDirection):s.rotationQuaternion).map(v=>v*radToDeg));
  for (let i=1;i<rows.length;i++) for(let a=0;a<3;a++) {
    while(rows[i][a]-rows[i-1][a]>180) rows[i][a]-=360;
    while(rows[i][a]-rows[i-1][a]<-180) rows[i][a]+=360;
  }
  return rows;
}
function angularRate(samples, angles, axis) {
  const frames=[];
  for(let i=0;i<samples.length-1;i++) {
    const dt=samples[i+1].ageSeconds-samples[i].ageSeconds;
    frames.push(new Keyframe(f32(samples[i].ageSeconds),f32((angles[i+1][axis]-angles[i][axis])/dt)));
  }
  frames.push(new Keyframe(f32(samples.at(-1).ageSeconds),0));
  if(frames.every(f=>f.value===0)) return 0;
  return new SteppedProperty(false,frames);
}
function turnLayers(p, appearance) {
  const angles=rotations(p);let node=appearance;
  // World RY * RX * RZ is Unity's Z -> X -> Y application order.
  for(const axis of [2,0,1]) {
    const rotation=[0,0,0];rotation[axis]=f32(angles[0][axis]);
    const params={};params['angularSpeed'+'XYZ'[axis]]=angularRate(p.samples,angles,axis);
    node=new BasicNode([
      new NodeAttributes({duration:f32(p.lifetimeSeconds+1/30),attachment:1}),
      new ParticleAttributes({duration:f32(p.lifetimeSeconds),attachment:1}),
      new StaticNodeTransform({rotation}),new NodeSpin(params),
    ],[node]);
  }
  return node;
}
// This is a selected-preview adapter, not a correction to original Unity data.
// The selected Viewer schedules rateOverTime/bursts, but not these distance
// children. Keep their complete source IR and identify every omitted history.
const previewAbsentGlowIds=new Set(['3384289836298434867','4416504056644073779','5147610017044003123']);
const previewAbsentIds=new Set(config.visibleBirthPolicy==='SelectedPreviewOmitDistanceChildren' ?
  [...previewAbsentGlowIds,'-662901534003267277','4714425456513874227','6153133357063239987'] :
  config.visibleBirthPolicy==='SelectedPreviewOmitDistanceGlow' ? previewAbsentGlowIds : []);
for(const id of previewAbsentIds){
  const def=definitions.get(id),emission=def?.sourceSettings?.EmissionModule;
  assert(def && emission?.enabled && emission.rateOverTime.scalar===0 && emission.rateOverDistance.scalar>0 && emission.m_Bursts.length===0,
    'Selected preview birth contract changed for '+id);
}
const nodes=[], sourceCounts={}, particleMap=[], lightMap=[], omittedLights=[], omittedPreviewBirths=[], omittedWindowBirths=[], equivalentTimeKeys=[], nonRendering=[];
function nativeSamples(p){
  const rows=[];
  const values=s=>({position:s.position.map(f32),scale:s.scale.map(f32),rotation:rotations({...p,samples:[s]})[0].map(f32),
    stretch:p.rendererMode===1?[f32(s.stretch.width),f32(s.stretch.signedLength)]:null});
  for(const s of p.samples){
    if(rows.length&&f32(rows.at(-1).ageSeconds)===f32(s.ageSeconds)){
      assert.deepEqual(values(rows.at(-1)),values(s),'Distinct source values cannot share a native float32 time key');
      equivalentTimeKeys.push({uid:p.uid,beforeTime:rows.at(-1).ageSeconds,afterTime:s.ageSeconds,nativeTime:f32(s.ageSeconds),consumedValuesFloat32Exact:true});
      rows[rows.length-1]=s;
    }else rows.push(s);
  }
  return rows.length===p.samples.length?p:{...p,samples:rows};
}
for(const originalParticle of scene.particles) {
  const p=nativeSamples(originalParticle);
  const id=String(p.sourcePsId ?? p.emitterId), def=definitions.get(id);
  assert(def, 'Particle has no source PS definition');
  sourceCounts[id]=(sourceCounts[id]??0)+1;
  assert(p.birthTimeSeconds>=0 && p.lifetimeSeconds>0 && p.lifetimeSeconds<30);
  assert(Math.abs(p.samples.at(-1).ageSeconds-p.lifetimeSeconds)<1e-8);
  assert(p.samples.every(s=>Math.abs(s.normalizedAge-s.ageSeconds/p.lifetimeSeconds)<1e-6));
  if(previewAbsentIds.has(id)){
    assert.equal(p.rendererMode,previewAbsentGlowIds.has(id)?1:4,'Unexpected selected child renderer');
    omittedPreviewBirths.push({uid:p.uid,sourcePsId:id,birthSeconds:p.birthTimeSeconds,lifeSeconds:p.lifetimeSeconds,
      reason:'Selected target Viewer has no distance/SubModule birth consumer; this distance-only PS has zero rateOverTime and no bursts. Original source IR is retained.'});
    continue;
  }
  if(config.visibleWindowPolicy==='SelectedPreviewHardEventWindow'&&p.birthTimeSeconds>=config.eventStopSeconds){
    assert(p.visibleSourceWindow?.canEverBeVisible===false,'Missing production evidence for an invisible late birth');
    omittedWindowBirths.push({uid:p.uid,sourcePsId:id,birthSeconds:p.birthTimeSeconds,lifeSeconds:p.lifetimeSeconds,
      reason:'Actual selected preview eventVisible hard gate ends before this accepted production birth.'});
    continue;
  }
  const outerActions=[
    new NodeAttributes({duration:f32(p.lifetimeSeconds+1/30),delay:f32(p.birthTimeSeconds),attachment:p.sourceSimulationSpace===0?1:0}),
    new ParticleAttributes({duration:f32(p.lifetimeSeconds),attachment:1}),
    new NodeTranslation({translation:property(p.samples,s=>s.position),unkAlignWithMotion:0}),
  ];
  if(p.rendererMode===5 || p.render===false) {
    nonRendering.push({uid:p.uid,sourcePsId:id,role:'Source parent retains emitted-child trajectories in IR'});
    continue;
  }
  if(p.rendererMode===0) {
    const light=p.samples[0].pointLight;
    assert(light && light.source && light.enabled, 'Missing enabled source point light');
    if(config.lightPolicy==='OmitUnmappedSourceLayerLights') {
      assert.equal(light.source.m_CullingMask.m_Bits,128,'Only the explicit source layer7 light adaptation is allowed');
      omittedLights.push({uid:p.uid,sourcePsId:id,sourceLightId:light.sourceLightId,
        sourceLight:light.source,sourceSamples:p.samples.map(s=>({ageSeconds:s.ageSeconds,pointLight:s.pointLight})),
        reason:'Source Unity cullingMask128 has no proved NR world layer-filter mapping. Source light record is retained; no native Action609 is emitted. Source emissive particles/colors are unchanged.'});
      continue;
    }
    const appearance=new PointLight({
      diffuseColor:property(p.samples,s=>s.pointLight.color),
      diffuseMultiplier:property(p.samples,s=>s.pointLight.intensity*fade(p.birthTimeSeconds+s.ageSeconds)),
      radius:property(p.samples,s=>s.pointLight.range),
      shadows:light.source.m_Shadows.m_Type!==0,jitterAndFlicker:false,
    });
    nodes.push(new BasicNode([...outerActions,appearance]));
    lightMap.push({uid:p.uid,sourcePsId:id,sourceLightId:light.sourceLightId});
    continue;
  }
  assert([1,4].includes(p.rendererMode), 'Unsupported enabled renderer');
  const binding=bindings.get(id);assert(binding, 'Missing original geometry/material binding');
  const carrierScale=nativeAgeTransport==='MatrixScaleRatio'?matrixClockBounds(p):(affineCarrier(p)?affineBoundsScale(p):null);
  const size=axis=>{
    if(nativeAgeTransport==='MatrixScaleRatio')return axis===0?
      new LinearProperty(false,[new Keyframe(0,carrierScale),new Keyframe(f32(p.lifetimeSeconds),f32(2*carrierScale))]):carrierScale;
    return carrierScale??property(p.samples,s=>p.rendererMode===1 ? [s.stretch.width,s.stretch.signedLength,1][axis] : s.scale[axis]);
  };
  // offsetUV is Constant0. Native scrolling supplies age; animating that
  // constant-argument property would leave age at zero for the entire particle.
  const model=new RichModel({
    model:binding.modelId,sizeX:size(0),sizeY:size(1),sizeZ:size(2),
    orientation:2,rotationX:0,rotationY:0,rotationZ:0,
    angularSpeedX:0,angularSpeedY:0,angularSpeedZ:0,
    color1:[1,1,1,1],color2:[1,1,1,1],color3:[1,1,1,1],
    rgbMultiplier:1,alphaMultiplier:alpha(p),
    offsetUV:[f32(p.birthRandom),0],speedUV:[0,f32(1/p.lifetimeSeconds)],
    uniformScale:false,scaleVariationX:1,scaleVariationY:1,scaleVariationZ:1,
    // Native fields1+0x14 gates multiplication of the size-curve argument
    // by baseParticle+8. Direct ParticleAge transport skips that extra
    // multiplier; the original/default transport retains its native value.
    ...(nativeAgeTransport==='MatrixScaleRatio'?{unk_er_f1_5:0}:{}),
  });
  const leaf=new BasicNode([
    new NodeAttributes({duration:f32(p.lifetimeSeconds+1/30),attachment:1}),
    new ParticleAttributes({duration:f32(p.lifetimeSeconds),attachment:1}),
    new PeriodicEmitter({interval:32,perEmission:1,totalEmissions:-1,maxConcurrent:1}),
    new PointEmitterShape(InitialDirection.Emitter),model,
  ]);
  nodes.push(new BasicNode(outerActions,[turnLayers(p,leaf)]));
  particleMap.push({uid:p.uid,sourcePsId:id,modelId:binding.modelId,birthSeconds:p.birthTimeSeconds,lifeSeconds:p.lifetimeSeconds,rendererMode:p.rendererMode,
    nativeAgeInterface:{policy:nativeAgeTransport,offsetUV:[f32(p.birthRandom),0],speedUV:[0,f32(1/p.lifetimeSeconds)],
      ...(nativeAgeTransport==='MatrixScaleRatio'?{argument:'Raw native ParticleAge seconds, extra size argument multiplier disabled',sizeArgumentMultiplierFlag:0,sizeX:{kind:'Linear',start:carrierScale,end:2*carrierScale,duration:f32(p.lifetimeSeconds)},sizeY:carrierScale,sizeZ:carrierScale,consumer:'saturate(length(native b5 column X)/length(column Y)-1)',nativeAlphaAndRgbUnchanged:true}:{})},
    ...(carrierScale===null?{}:{nativeModelTransformPolicy:{kind:nativeAgeTransport==='MatrixScaleRatio'?'SelectedPreviewMatrixClockCarrier':'SelectedPreviewAffineRootCarrier',identityLocalRotation:affineCarrier(p),uniformConservativeBoundsScale:carrierScale,
      sourceLinearMatrix:'sourceCanonicalModelMatrixColumnMajor',sourceNormalMatrix:'waterNormalCanonicalRowMajor',
      nativeRootBasis:'Native b5 actual cast-root heading and one B; private VS removes the bounds carrier scale',
      ...(nativeAgeTransport==='MatrixScaleRatio'?{shapeConsumer:p.rendererMode===4?'Actual source affine Mesh matrix/normal':'Actual source camera-facing Stretch, native NodeSpin direction retained',matrixClock:'X/Y column length ratio minus one; RGB/alpha untouched'}:{}),geometryBytesUnchanged:true}})});
}
for(const id of meshAffineIds)assert(particleMap.some(p=>p.sourcePsId===id&&p.nativeModelTransformPolicy),'An authorized affine PS was not rendered');
assert.equal(Object.keys(sourceCounts).length,definitions.size, 'A source PS has no preserved particle history');
const consumedBindings=models.bindings.filter(b=>!previewAbsentIds.has(String(b.sourcePsId)));
assert.equal(new Set(particleMap.map(p=>p.modelId)).size,consumedBindings.length, 'Unconsumed source geometry context');
if(config.visibleBirthPolicy==='SelectedPreviewOmitDistanceGlow')assert.equal(omittedPreviewBirths.length,224,'Frozen selected-preview omission count changed');
if(config.visibleBirthPolicy==='SelectedPreviewOmitDistanceChildren')assert.equal(omittedPreviewBirths.length,272,'Complete selected-preview omission count changed');
const duration=f32(Math.max(scene.durationSeconds,config.eventStopSeconds+config.fadeSeconds)+2/30);
const basis=config.coordinateBasis??'SourceIdentity';
// One actor-root basis change applies to source geometry and source particle
// transforms together. Source-local geometry and child curves stay unchanged.
let outputNodes=basis==='UnityToNrActorY180' ? [new BasicNode([
  new NodeAttributes({duration,attachment:1}),
  new ParticleAttributes({duration,attachment:1}),
  new StaticNodeTransform({rotation:[0,180,0]}),
],nodes)] : nodes;
// Keep compensation outside the basis transform: T(spawn) + T(comp) + B*p.
// The caller pairs this explicit local translation with the TAE Follow=false
// contract. It does not invent a new native detached/attachment mode.
if(config.initialRootTranslation!==undefined)outputNodes=[new BasicNode([
  new NodeAttributes({duration,attachment:1}),
  new ParticleAttributes({duration,attachment:1}),
  new NodeTranslation({translation:config.initialRootTranslation.map(f32),unkAlignWithMotion:0}),
],outputNodes)];
const fxr=new FXR(config.fxrId,duration,outputNodes);
// A state reaching -1 does not force root700 to reap an unlimited default
// helper particle. Bound every config above, and the root disposal itself.
fxr.root.termination=new FadeTermination(f32(config.fadeSeconds));
const intended=fxr.toJSON(), bytes=serializeNightreignFXR(fxr);
const canonical=FXR.read(bytes.buffer.slice(bytes.byteOffset,bytes.byteOffset+bytes.byteLength),Game.Nightreign);
const numericChanges=[];
function bound(a,b,p='/') {
  if(typeof a==='number') {
    assert(typeof b==='number'&&Number.isFinite(b),'Changed numeric shape at '+p);
    if(/\/(?:model|anibnd|animation|sfx|id)$/.test(p))assert.equal(b,a,'Runtime identity changed at '+p);
    const delta=Math.abs(a-b), limit=2e-6*Math.max(1,Math.abs(a));
    assert(delta<=limit,'Excess native conversion drift at '+p+': '+delta);
    if(delta)numericChanges.push({path:p,before:a,after:b,delta});
  } else if(Array.isArray(a)) {
    assert(Array.isArray(b)&&a.length===b.length,'Changed array shape at '+p);
    a.forEach((x,i)=>bound(x,b[i],p+'/'+i));
  } else if(a&&typeof a==='object') {
    assert.deepEqual(Object.keys(a).sort(),Object.keys(b).sort(),'Changed object shape at '+p);
    for(const k of Object.keys(a))bound(a[k],b[k],p+'/'+k);
  } else assert.deepEqual(a,b,'Changed semantic value at '+p);
}
bound(intended,canonical.toJSON());
await fs.mkdir(path.dirname(config.output),{recursive:true});
let check;
if(existingOutput) {
  assert.deepEqual(existingOutput,serializeNightreignFXR(canonical),'Existing output differs from this complete source recipe');
  check=await FXR.read(config.output);
  assert.deepEqual(check.toJSON(),canonical.toJSON(),'Existing output typed semantics differ');
} else check=await writeNightreignFXR(canonical,config.output);
assert.equal(check.id,config.fxrId);
assert.deepEqual(check.getResources().models.slice().sort((a,b)=>a-b),
  consumedBindings.map(b=>b.modelId).sort((a,b)=>a-b), 'Native model resource identities differ');
const actions=[...check.root.walkActions(true)];
assert.equal(actions.filter(a=>a.type===10015).length,particleMap.length);
assert.equal(actions.filter(a=>a.type===609).length,lightMap.length);
assert(!actions.some(a=>[75,81,132].includes(a.type)), 'Unexpected external/audio/proxy consumer');
// BasicConfig's default399 is a real OneTimeEmitter. Its auxiliary particle
// lifetime must also be finite, even when the appearance is None.
const modelConfigs=[],allConfigs=[];
function collect(node) {
  for(const cfg of node.configs??[]) {
    allConfigs.push(cfg);
    if(cfg.appearance?.type===10015)modelConfigs.push(cfg);
  }
  for(const child of node.nodes??[])collect(child);
}
collect(check.toJSON().root);
assert.equal(modelConfigs.length,particleMap.length);
assert(modelConfigs.every(cfg=>typeof cfg.particleAttributes.duration==='number'&&cfg.particleAttributes.duration>0));
assert(modelConfigs.every(cfg=>cfg.emitter.totalEmissions===-1&&cfg.emitter.interval===32&&cfg.emitter.perEmission===1));
assert(allConfigs.every(cfg=>Number.isFinite(cfg.nodeAttributes?.duration)&&cfg.nodeAttributes.duration>0), 'Unbounded native node lifetime');
assert(allConfigs.every(cfg=>Number.isFinite(cfg.particleAttributes?.duration)&&cfg.particleAttributes.duration>0), 'Unbounded native helper particle lifetime');
assert.deepEqual(check.toJSON().root.termination,{type:701,duration:f32(config.fadeSeconds)});
await fs.writeFile(reportPath,JSON.stringify({
  schema:'UnityVfxPort.FxrSceneReadback.v1',status:'NATIVE_NIGHTREIGN_TYPED_READBACK_PASS',
  sourceScene:config.scene,sourceModelBindings:config.models,fxrId:check.id,output:config.output,outputSha256:hash(await fs.readFile(config.output)),reusedIdenticalOutput:!!existingOutput,
  sourceParticleSystems:definitions.size,sourceParticles:scene.particles.length,sourceCounts,
  nativeModelParticles:particleMap.length,nativePointLights:lightMap.length,omittedSourceLights:omittedLights,nonRendering,
  visibleBirthPolicy:config.visibleBirthPolicy??'OriginalSource',omittedPreviewBirths,
  visibleWindowPolicy:config.visibleWindowPolicy??'SourceAutoFade',omittedWindowBirths,nativeAgeTransport,
  equivalentNativeTimeKeys:equivalentTimeKeys,
  initialRootTranslation:config.initialRootTranslation??[0,0,0],
  coordinateBasis:{policy:basis,matrix:basis==='UnityToNrActorY180'?[[-1,0,0],[0,1,0],[0,0,-1]]:[[1,0,0],[0,1,0],[0,0,1]],
    application:'One Main FXR root only; source mesh vertices and particle-local curves are not transformed again.'},
  lightPolicy:config.lightPolicy??'RetainSource',
  nativeDurationSeconds:duration,sourceDurationSeconds:scene.durationSeconds,
  eventStopSeconds:config.eventStopSeconds,fadeSeconds:config.fadeSeconds,
  tailContract:config.visibleWindowPolicy==='SelectedPreviewHardEventWindow'?'Every emitted particle physical lifetime retained; selected preview hard visibility end replaces source AutoFade in native alpha transport only. State deadline/root701 remain the original bounded cleanup.':'Every source lifetime retained; sampled source AutoFade is unchanged. Explicit finite helper/model node and particle lifetimes plus root701 bound disposal after state termination.',
  lifecycle:{termination:check.toJSON().root.termination,states:check.toJSON().states,
    configurations:allConfigs.length,finiteNodeConfigurations:allConfigs.length,finiteParticleConfigurations:allConfigs.length,
    negativeNodeConfigurations:0,negativeParticleConfigurations:0,
    boundedCleanupSeconds:f32(duration+config.fadeSeconds),sourceSampledAutoFadeUnchanged:config.visibleWindowPolicy!=='SelectedPreviewHardEventWindow'},
  particles:particleMap,lights:lightMap,nativeResources:check.getResources(),nativeReferences:check.getReferences(),
  nativeFloatConversion:{tolerance:'2e-6 * max(1,abs(source))',changedValues:numericChanges.length,maxAbsoluteDelta:Math.max(0,...numericChanges.map(n=>n.delta)),details:numericChanges},
  limits:{sourceRandomSequence:scene.randomPolicy,sourceDynamics:scene.dynamicsPolicy,
    nativeAgeTransport:nativeAgeTransport==='MatrixScaleRatio'?'ParticleAge sizeX curve, constant equal sizeY/Z; native b5 column length ratio supplies material age independently of UV integration and RGB/alpha fades. Private source-aware VS restores actual source dimensions/matrices. Shared root scale cancels; an external nonuniform root remains a stated boundary.':'Legal native speedUV -> cbTexScroll final UV offset -> source pixel age; native CPU timing and rendered value await gameplay observation.',
    nodeSpin:'Each source sampled quaternion decomposed YXZ and separate native axis integrals; native integrator timing awaits gameplay observation.',
    nativeLightUnits:'Source intensity/range/color retained; cross-engine light units and culling-mask equivalence not established.',
    gameplayVerified:false},
},null,2));
console.log(JSON.stringify({status:'NATIVE_NIGHTREIGN_TYPED_READBACK_PASS',models:particleMap.length,lights:lightMap.length,sourceParticles:scene.particles.length,output:config.output}));
