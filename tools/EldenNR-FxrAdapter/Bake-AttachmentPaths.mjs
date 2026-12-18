import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {FXR,BasicNode,BasicConfig,NodeSpin} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';
const sha=b=>crypto.createHash('sha256').update(b).digest('hex');
const finite=x=>typeof x==='number'&&Number.isFinite(x);
const f=Math.fround;
// Static vec3 actions are stored in the library's signed-zero X convention.
// Numeric JSON comparison treats +0/-0 equally; all nonzero values stay exact.
function canonicalTransformZeros(v){if(!v||typeof v!=='object')return;if(v.type===35){for(const k of ['offset','rotation'])if(v[k]?.[0]===0)v[k][0]=-0;}for(const x of Object.values(v))canonicalTransformZeros(x);}
function numericJson(v){return JSON.parse(JSON.stringify(v));}
function lerpSample(rows,t,key){
 let i=rows.findIndex(r=>r.time>=t);if(i<0)i=rows.length-1;
 if(i===0||rows[i].time===t)return [...rows[i][key]];
 const a=rows[i-1],b=rows[i],u=(t-a.time)/(b.time-a.time);
 return a[key].map((v,j)=>f(v+(b[key][j]-v)*u));
}
function samples(rows,start,follow,rate){
 const result=[{time:0,position:lerpSample(rows,start,'position'),rotation:lerpSample(rows,start,'rotationYXZ')}];
 if(follow)for(const r of rows)if(r.time>start)result.push({time:f((r.time-start)*rate),position:r.position,rotation:r.rotationYXZ});
 return result;
}
function control(children,stateCount){return {...new BasicNode([new BasicConfig()],[]).toJSON(),stateConfigMap:Array(stateCount).fill(0),nodes:children};}
function translation(rows,children,stateCount){
 const n=control(children,stateCount);n.configs[0].nodeMovement={type:15,translation:rows.length===1?rows[0].position:{function:'Linear',loop:false,keyframes:rows.map(r=>({position:r.time,value:r.position}))},unkAlignWithMotion:0};return n;
}
// Piecewise angular speeds are the derivative of the sampled Euler trajectory.
// Nearly coincident linear keys preserve each constant interval; the independent
// integral proof below bounds the error at every original sample.
function speedCurve(rows,axis){
 const slopes=rows.slice(1).map((r,i)=>f((r.rotation[axis]-rows[i].rotation[axis])/(r.time-rows[i].time)));
 const keys=[{position:0,value:slopes[0]}];
 for(let i=1;i<slopes.length;i++){
  const t=rows[i].time,eps=Math.min(1e-6,(t-rows[i-1].time)/1024,(rows[i+1].time-t)/1024);
  keys.push({position:f(t-eps),value:slopes[i-1]},{position:t,value:slopes[i]});
 }
 keys.push({position:rows.at(-1).time,value:slopes.at(-1)});
 assert(keys.every((k,i)=>i===0||k.position>keys[i-1].position),'Nonmonotone speed keys');
 let maxError=0;
 for(let i=1;i<rows.length;i++){
  let angle=rows[0].rotation[axis];const end=rows[i].time;
  for(let k=1;k<keys.length&&keys[k-1].position<end;k++){
   const a=keys[k-1],b=keys[k],z=Math.min(end,b.position),u=(z-a.position)/(b.position-a.position);
   angle+=(a.value+(a.value+(b.value-a.value)*u))*.5*(z-a.position);
  }
  maxError=Math.max(maxError,Math.abs(angle-rows[i].rotation[axis]));
 }
 assert(maxError<.01,'Angular integral differs from source samples');
 return {curve:{function:'Linear',loop:false,keyframes:keys},maxError};
}
function rotations(rows,children,stateCount,separateInitial=false){
 let nodes=children;let error=0;
 for(const axis of [2,0,1]){
  // The typed vec3 serializer roundtrips a zero X component as signed -0.
  const n=control(nodes,stateCount),r=[-0,0,0];r[axis]=rows[0].rotation[axis];
  if(!separateInitial)n.configs[0].nodeTransform={type:35,offset:[-0,0,0],rotation:r};
  if(rows.length>1){const p=speedCurve(rows,axis);error=Math.max(error,p.maxError);n.configs[0].nodeMovement={...new NodeSpin().toJSON(),[['angularSpeedX','angularSpeedY','angularSpeedZ'][axis]]:p.curve};}
  if(separateInitial){const initial=control([n],stateCount);initial.configs[0].nodeTransform={type:35,offset:[-0,0,0],rotation:r};nodes=[initial];}
  else nodes=[n];
 }
 return {nodes,error};
}
export async function bakeAttachmentPaths(c){
 const allowed=['schema','source','sourceSha256','sourceId','targetId','paths','pathsSha256','startTime','dummyIds','follow','ignoreAngle','output','report'];
 for(const k of Object.keys(c))assert(allowed.includes(k),`Unknown field ${k}`);
 assert(['EldenNR.BakedAttachmentPaths.v1','EldenNR.BakedAttachmentPaths.v2'].includes(c.schema));assert(finite(c.startTime)&&c.startTime>=0);
 const separateInitial=c.schema==='EldenNR.BakedAttachmentPaths.v2';
 assert(typeof c.follow==='boolean'&&typeof c.ignoreAngle==='boolean');
 assert(Number.isInteger(c.sourceId)&&Number.isInteger(c.targetId)&&c.sourceId!==c.targetId);
 assert(Array.isArray(c.dummyIds)&&c.dummyIds.length>0&&new Set(c.dummyIds).size===c.dummyIds.length&&c.dummyIds.every(Number.isInteger));
 assert.equal(path.basename(c.output),`f${String(c.targetId).padStart(9,'0')}.fxr`);
 for(const p of [c.output,c.report])assert(!(await fs.stat(p).catch(()=>null)),'Output exists');
 const sourceBytes=await fs.readFile(c.source),pathBytes=await fs.readFile(c.paths);
 assert.equal(sha(sourceBytes),c.sourceSha256,'Stale source');assert.equal(sha(pathBytes),c.pathsSha256,'Stale sampled paths');
 const source=(await FXR.read(c.source)).toJSON(),p=JSON.parse(pathBytes.toString('utf8').replace(/^\uFEFF/,''));
 assert.equal(source.id,c.sourceId);assert(source.states.length>0&&source.states.length<=32,'Invalid state count');
 if(c.follow)assert.equal(source.root.unk10500.initialSimulationTime,0,'Prewarmed moving source needs a separate phase contract');
 const rate=source.root.unk10500.rateOfTime;assert(finite(rate)&&rate>0,'Invalid source clock');
 const selected=p.paths.filter(x=>c.dummyIds.includes(x.dummy));
 assert(c.dummyIds.every(id=>selected.some(x=>x.dummy===id)),'Missing source dummy');
 assert(selected.length>0&&selected.length<=256,'Attachment count outside supported range');
 const desired=structuredClone(source);desired.id=c.targetId;desired.root.nodes=[];const proof=[];
 for(const a of selected){
  assert(a.referenceMatrixMaxError<.002&&a.samples.length>=2,'Unverified bind/sample input');
  assert(a.samples.every((r,i)=>finite(r.time)&&(i===0||r.time>a.samples[i-1].time)&&r.position.length===3&&r.rotationYXZ.length===3&&[...r.position,...r.rotationYXZ].every(finite)),'Invalid sample trajectory');
  assert(c.startTime<=a.samples.at(-1).time,'Start outside clip');
  // Active-time curves run in FXR simulation seconds, including its authored rate.
  const rows=samples(a.samples,c.startTime,c.follow,rate),r=c.ignoreAngle?{nodes:structuredClone(source.root.nodes),error:0}:rotations(rows,structuredClone(source.root.nodes),source.states.length,separateInitial);
  desired.root.nodes.push(translation(rows,r.nodes,source.states.length));
  proof.push({dummy:a.dummy,dummyIndex:a.dummyIndex,boneName:a.boneName,referenceMatrixMaxError:a.referenceMatrixMaxError,sourceSampleCount:a.samples.length,retainedSamples:rows.length,maxAngularIntegralErrorDegrees:r.error,initialPosition:rows[0].position});
 }
 canonicalTransformZeros(desired);
 const typed=FXR.fromJSON(desired);assert.deepEqual(typed.toJSON(),desired,'Typed construction differs');
 await fs.mkdir(path.dirname(c.output),{recursive:true});await writeNightreignFXR(typed,c.output);
 const actual=(await FXR.read(c.output)).toJSON();assert.deepEqual(actual,desired);
 const inverse=structuredClone(actual);inverse.id=c.sourceId;
 for(const n of inverse.root.nodes){let leaf=n;if(!c.ignoreAngle)for(let k=0;k<(separateInitial?6:3);k++){assert.equal(leaf.nodes.length,1);leaf=leaf.nodes[0];}assert.deepEqual(numericJson(leaf.nodes),numericJson(source.root.nodes),'Original effect subtree changed');}
 inverse.root.nodes=source.root.nodes;assert.deepEqual(numericJson(inverse),numericJson(source),'Root/state/resources changed');
 assert.equal(sha(await fs.readFile(c.source)),c.sourceSha256);
 const report={schema:'EldenNR.BakedAttachmentPathsReport.v1',status:'PASS',source:c.source,sourceSha256:c.sourceSha256,paths:c.paths,pathsSha256:c.pathsSha256,sourceId:c.sourceId,targetId:c.targetId,startTime:c.startTime,follow:c.follow,ignoreAngle:c.ignoreAngle,simulationRate:rate,output:c.output,outputSha256:sha(await fs.readFile(c.output)),attachments:proof,originalSubtreesExact:true,rootStateAndClockExact:true,separateInitialRotation:separateInitial,gameplayVerified:false,limits:['Source bone trajectories and Euler speed integral checked; native spin/rotation evaluation, animation phase, IK and renderer orientation require gameplay confirmation.']};
 await fs.writeFile(c.report,JSON.stringify(report,null,2),{flag:'wx'});return report;
}
if(process.argv[1]&&import.meta.url===pathToFileURL(path.resolve(process.argv[1])).href){
 const c=JSON.parse((await fs.readFile(process.argv[2],'utf8')).replace(/^\uFEFF/,''));const r=await bakeAttachmentPaths(c);console.log(`BAKED_ATTACHMENT_PASS id=${r.targetId} attachments=${r.attachments.length}`);
}
