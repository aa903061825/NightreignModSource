import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';

// Narrow repair for the existing translation -> Y -> X -> Z baked wrappers.
// Original effect nodes and resources stay exact; no new orientation is guessed.
const [request,reportPath]=process.argv.slice(2);
assert(request&&reportPath,'Usage: node Repair-BakedAttachmentSemantics.mjs request.json report.json');
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const cfg=JSON.parse((await fs.readFile(request,'utf8')).replace(/^\uFEFF/,''));
for(const key of Object.keys(cfg))assert(['source','sourceSha256','output','effectId','mode','sourceEventFlags','expectedAttachments','originalNodesSha256','naturalSource','naturalSourceSha256'].includes(key),`Unknown config field ${key}`);
assert(['ignore-helper-angle','freeze-spawn'].includes(cfg.mode),'Unsupported attachment repair');
assert(path.resolve(cfg.source)!==path.resolve(cfg.output),'In-place editing forbidden');
assert.equal(path.basename(cfg.output),`f${String(cfg.effectId).padStart(9,'0')}.fxr`,'Output filename differs from effect owner');
await assert.rejects(fs.access(cfg.output),e=>e.code==='ENOENT','Output already exists');
const bytes=await fs.readFile(cfg.source);assert.equal(hash(bytes),cfg.sourceSha256.toLowerCase(),'Stale source');
const fx=await FXR.read(cfg.source),before=fx.toJSON(),j=structuredClone(before),subtrees=[];
assert.equal(j.id,cfg.effectId,'Wrong effect owner');
assert.equal(j.root.nodes.length,cfg.expectedAttachments,'Attachment count changed');
const chains=j.root.nodes.map(n=>{
 assert.equal(n.configs.length,1);assert.equal(n.configs[0].nodeMovement.type,15);
 const all=[n];let parent=n;
 for(const axis of ['angularSpeedY','angularSpeedX','angularSpeedZ']){
  assert.equal(parent.nodes.length,1,'Rotation chain ambiguous');parent=parent.nodes[0];all.push(parent);
  assert.equal(parent.configs.length,1);assert.equal(parent.configs[0].nodeTransform.type,35);
  assert.equal(parent.configs[0].nodeMovement.type,34);assert(axis in parent.configs[0].nodeMovement,'Rotation axis differs');
 }
 for(const n of all){const c=n.configs[0];assert.equal(c.appearance,null,'Rendering wrapper forbidden');assert(!c.nodeAudio&&!c.emissionAudio,'Audio wrapper forbidden');assert.equal(c.nodeAttributes.attachment,1);assert.equal(c.particleAttributes.attachment,1);}
 subtrees.push(structuredClone(parent.nodes));return all;
});
assert.equal(hash(JSON.stringify(subtrees)),cfg.originalNodesSha256,'Original effect subtree changed');
let lifetime=null,natural=null;
if(cfg.mode==='ignore-helper-angle'){
 assert.equal(cfg.sourceEventFlags,65793,'Ignore-angle source flag proof required');
 for(const all of chains){
  const bridge=structuredClone(all[1]);bridge.nodes=all[3].nodes;
  const c=bridge.configs[0];c.nodeAttributes.attachment=3;c.particleAttributes.attachment=3;
  c.nodeTransform.offset=[-0,0,0];c.nodeTransform.rotation=[-0,0,0];
  c.nodeMovement={type:34,angularSpeedY:0};all[0].nodes=[bridge];
 }
}else{
 assert.equal(cfg.sourceEventFlags,0,'Non-following source flags required');
 const nativeBytes=await fs.readFile(cfg.naturalSource);assert.equal(hash(nativeBytes),cfg.naturalSourceSha256.toLowerCase(),'Stale natural source');
 natural=(await FXR.read(cfg.naturalSource)).toJSON();
 assert.deepEqual(natural.root.unk10500,j.root.unk10500,'Source simulation clock changed');
 // This lifetime calculation deliberately accepts only flat, finite source nodes.
 const maxDuration=x=>{
  if(typeof x==='number'){assert(x>=0);return x;}
  assert.equal(typeof x.value,'number');assert(x.value>=0);let max=x.value;
  for(const m of x.modifiers??[]){assert.equal(m.type,'RandomRange');assert.equal(typeof m.max,'number');max+=m.max;}return max;
 };
 const tails=[];
 for(const n of natural.root.nodes){assert.equal(n.nodes.length,0,'Nested natural lifetime requires a different proof');for(const c of n.configs){
  assert.equal(typeof c.nodeAttributes.delay,'number');assert(c.nodeAttributes.delay>=0);
  tails.push(c.nodeAttributes.delay+maxDuration(c.nodeAttributes.duration)+maxDuration(c.particleAttributes.duration));
 }}
 lifetime=Math.fround(Math.max(...tails));assert(lifetime>j.root.unk10500.initialSimulationTime);
 for(const all of chains){
  const translation=all[0].configs[0].nodeMovement.translation;
  assert.equal(translation.function,'Linear');assert.equal(translation.loop,false);assert(translation.keyframes.length>=2);
  const first=structuredClone(translation.keyframes[0].value);
  translation.keyframes=[{position:0,value:first},{position:lifetime,value:structuredClone(first)}];
  for(const n of all){n.configs[0].nodeAttributes.duration=lifetime;n.configs[0].particleAttributes.duration=lifetime;}
  for(const n of all.slice(1))for(const k of Object.keys(n.configs[0].nodeMovement).filter(k=>k.startsWith('angularSpeed')))n.configs[0].nodeMovement[k]=0;
 }
 j.states=natural.states.map(s=>Array.isArray(s)?[...s]:[s]);assert.equal(j.states.length,1);
 j.states[0].push(`StateTime >= ${lifetime} then terminate`);
}
const intended=FXR.fromJSON(j);await fs.mkdir(path.dirname(cfg.output),{recursive:true});await writeNightreignFXR(intended,cfg.output);
const fresh=(await FXR.read(cfg.output)).toJSON();assert.deepEqual(fresh,intended.toJSON(),'Fresh FXR readback changed');
const afterSubtrees=fresh.root.nodes.map(n=>cfg.mode==='ignore-helper-angle'?n.nodes[0].nodes:n.nodes[0].nodes[0].nodes[0].nodes);
assert.deepEqual(afterSubtrees,subtrees,'Original effect subtree changed');
assert.deepEqual(fresh.root.unk10500,before.root.unk10500,'Simulation clock changed');
const protectedBefore=structuredClone(before),protectedAfter=structuredClone(fresh);
delete protectedBefore.root.nodes;delete protectedAfter.root.nodes;
if(cfg.mode==='freeze-spawn'){delete protectedBefore.states;delete protectedAfter.states;}
assert.deepEqual(protectedAfter,protectedBefore,'Unowned root semantics changed');
if(cfg.mode==='ignore-helper-angle')for(let i=0;i<chains.length;i++){
 const a=structuredClone(before.root.nodes[i]),b=structuredClone(fresh.root.nodes[i]);delete a.nodes;delete b.nodes;assert.deepEqual(a,b,'Translation wrapper changed');
}
assert.equal(hash(await fs.readFile(cfg.source)),hash(bytes),'Input changed');
const report={status:'BAKED_ATTACHMENT_SEMANTICS_READBACK_PASS',effectId:cfg.effectId,mode:cfg.mode,source:cfg.source,sourceSha256:hash(bytes),output:cfg.output,outputSha256:hash(await fs.readFile(cfg.output)),originalEffectSubtreesExact:true,resourcesAndSimulationClockExact:true,translationCurveExact:cfg.mode==='ignore-helper-angle',worldOrientationWithoutHelperRotation:cfg.mode==='ignore-helper-angle',frozenAtSourceSpawn:cfg.mode==='freeze-spawn',sourceDerivedLifetime:lifetime,gameplayVerified:false};
await fs.writeFile(reportPath,JSON.stringify(report,null,2)+'\n');
console.log(`BAKED_ATTACHMENT_PASS id=${cfg.effectId} mode=${cfg.mode}`);
