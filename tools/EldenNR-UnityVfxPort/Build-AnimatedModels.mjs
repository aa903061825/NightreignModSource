/** Source-bound native animated SFX models for an isolated finite action. */
import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR,Game,BasicNode,NodeAttributes,ParticleAttributes,PeriodicEmitter,PointEmitterShape,RichModel,FadeTermination} from '@cccode/fxr';
import {serializeNightreignFXR,writeNightreignFXR} from '../EldenNR-FxrAdapter/index.mjs';
const [input,reportPath]=process.argv.slice(2);
assert(input&&reportPath,'Usage: node Build-AnimatedModels.mjs recipe.json report.json');
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const c=JSON.parse((await fs.readFile(input,'utf8')).replace(/^\uFEFF/,''));
assert.equal(c.schema,'UnityVfxPort.AnimatedModelRecipe.v1');
assert(Object.keys(c).every(k=>['schema','fxrId','output','sourceAction','durationSeconds','models','fadeSeconds'].includes(k)));
assert(Number.isInteger(c.fxrId)&&c.fxrId>0&&c.fxrId<=999999999);
assert(c.durationSeconds>0&&c.durationSeconds<=4);
const fadeSeconds=c.fadeSeconds??.5;
assert(Number.isFinite(fadeSeconds)&&fadeSeconds>0&&fadeSeconds<=2,'Finite root fade duration required');
assert.equal(path.basename(c.output),'f'+String(c.fxrId).padStart(9,'0')+'.fxr');
assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');
assert(!(await fs.stat(reportPath).catch(()=>null)),'Report exists');
assert(c.models.length===2,'This action has exactly two original source fan rigs');
assert.equal(new Set(c.models.map(m=>m.modelId)).size,2);
assert.equal(new Set(c.models.map(m=>m.anibndId)).size,2);
const pins=[];
for(const m of c.models) {
  assert(Number.isInteger(m.modelId)&&Math.fround(m.modelId)===m.modelId&&m.modelId>0);
  assert(Number.isInteger(m.anibndId)&&m.anibndId>0&&m.anibndId<2147483647);
  assert.equal(m.animationId,0);assert.equal(m.loopAnimation,false);
  assert.equal(path.basename(m.model.path),'s'+m.modelId+'.flver');
  assert.equal(path.basename(m.anibnd.path),'s'+m.anibndId+'.anibnd');
  for(const pin of [m.model,m.anibnd]) {
    const bytes=await fs.readFile(pin.path);assert.equal(hash(bytes),pin.sha256,'Stale model/animation pin');
    pins.push({path:pin.path,sha256:pin.sha256,bytes:bytes.length});
  }
}
const life=Math.fround(c.durationSeconds);
const nodes=c.models.map(m=>new BasicNode([
  new NodeAttributes({duration:Math.fround(c.durationSeconds+1/30),attachment:1}),
  new ParticleAttributes({duration:life,attachment:1}),
  new PeriodicEmitter({interval:32,perEmission:1,totalEmissions:-1,maxConcurrent:1}),
  new PointEmitterShape(),
  new RichModel({model:m.modelId,anibnd:m.anibndId,animation:0,loopAnimation:false,animationSpeed:1,
    sizeX:1,sizeY:1,sizeZ:1,rotationX:0,rotationY:0,rotationZ:0,
    orientation:2,color1:[1,1,1,1],color2:[1,1,1,1],color3:[1,1,1,1],
    rgbMultiplier:1,alphaMultiplier:1,offsetUV:[0,0],speedUV:[0,0],
    scaleVariationX:1,scaleVariationY:1,scaleVariationZ:1,uniformScale:false}),
]));
const fx=new FXR(c.fxrId,Math.fround(c.durationSeconds+2/30),nodes);
fx.root.termination=new FadeTermination(Math.fround(fadeSeconds));
// Retain the external disposal signal and independent finite timeout.
// TAE event end only supplies External0 under its actual consumer contract.
fx.states[0].conditions.push(new FXR(c.fxrId,true).states[0].conditions[0]);
const bytes=serializeNightreignFXR(fx);
const canonical=FXR.read(bytes.buffer.slice(bytes.byteOffset,bytes.byteOffset+bytes.byteLength),Game.Nightreign);
function equal(a,b,key='') {
  if(typeof a==='number') {
    assert(Number.isFinite(b));
    if(['model','anibnd','animation','id'].includes(key))assert.equal(a,b,'Resource identity drift');
    else assert(Math.abs(a-b)<=2e-6*Math.max(1,Math.abs(a)),'Native float conversion drift');
  } else if(Array.isArray(a)) {assert.equal(a.length,b.length);a.forEach((v,i)=>equal(v,b[i],key));}
  else if(a&&typeof a==='object') {assert.deepEqual(Object.keys(a).sort(),Object.keys(b).sort());for(const k of Object.keys(a))equal(a[k],b[k],k);}
  else assert.deepEqual(a,b);
}
equal(fx.toJSON(),canonical.toJSON());
await fs.mkdir(path.dirname(c.output),{recursive:true});
const check=await writeNightreignFXR(canonical,c.output),resources=check.getResources();
assert.deepEqual(resources.models.slice().sort((a,b)=>a-b),c.models.map(m=>m.modelId).sort((a,b)=>a-b));
assert.deepEqual(resources.anibnds.slice().sort((a,b)=>a-b),c.models.map(m=>m.anibndId).sort((a,b)=>a-b));
assert.equal(resources.sounds.length,0);assert.equal(check.getReferences().sfx.length,0);
assert.deepEqual(check.toJSON().root.termination,{type:701,duration:Math.fround(fadeSeconds)});
assert(check.toJSON().root.nodes.every(n=>n.configs.every(cfg=>
  Number.isFinite(cfg.nodeAttributes?.duration)&&cfg.nodeAttributes.duration>0
  &&Number.isFinite(cfg.particleAttributes?.duration)&&cfg.particleAttributes.duration>0)), 'Unbounded fan configuration');
await fs.writeFile(reportPath,JSON.stringify({schema:'UnityVfxPort.AnimatedModelReadback.v1',status:'NATIVE_ANIMATED_SOURCE_MODELS_READBACK_PASS',
  sourceAction:c.sourceAction,durationSeconds:c.durationSeconds,fxrId:check.id,output:c.output,outputSha256:hash(await fs.readFile(c.output)),
  resources,nativeReferences:check.getReferences(),inputPins:pins,models:c.models,
  transformContract:'Fan rigs bake the selected action and native body hand anchors; model/node scale and rotation stay identity; no extra source target translation.',
  cleanupContract:'Finite state timeout and root701 bound disposal of the non-looping snippet; External0 is retained for consumers that actually supply the signal.',
  lifecycle:{termination:check.toJSON().root.termination,states:check.toJSON().states,
    configurations:2,negativeNodeConfigurations:0,negativeParticleConfigurations:0,
    boundedCleanupSeconds:Math.fround(c.durationSeconds+2/30+fadeSeconds)},
  gameplayVerified:false},null,2));
console.log(JSON.stringify({status:'NATIVE_ANIMATED_SOURCE_MODELS_READBACK_PASS',fxrId:c.fxrId,models:2,output:c.output}));
