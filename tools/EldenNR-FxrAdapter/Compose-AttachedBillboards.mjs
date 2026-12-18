import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';

// Compose explicit, attached, single-particle billboard donors. Existing FXR
// nodes, resources, states and audio are not rewritten by the composition.
// Rendering/lifecycle choices are supplied in a hash-locked caller plan.
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const at=(o,p)=>p.reduce((v,k)=>{assert(v!==null&&typeof v==='object'&&Object.hasOwn(v,k),'Absent exact property');return v[k];},o);
const put=(o,p,v)=>{assert(p.length,'Empty edit path');at(o,p.slice(0,-1))[p.at(-1)]=structuredClone(v);};
const nodeAt=(root,p)=>{assert(Array.isArray(p)&&p.every(x=>Number.isInteger(x)&&x>=0),'Invalid node path');let n=root;for(const i of p){assert(n.nodes&&i<n.nodes.length,'Absent selected node');n=n.nodes[i];}return n;};
const prefix=(a,b)=>a.length<=b.length&&a.every((x,i)=>x===b[i]);
const permitted=new Set([
 'configs.0.emitter.totalEmissions','configs.0.emitter.maxConcurrent',
 'configs.0.particleAttributes.duration',
 'configs.0.appearance.width','configs.0.appearance.height',
 'configs.0.appearance.color1','configs.0.appearance.rgbMultiplier',
 'configs.0.appearance.alphaMultiplier','configs.0.appearance.angularSpeedX',
 'configs.0.appearance.minFadeDistance','configs.0.appearance.minDistance'
]);
const modelPermitted=new Set([...permitted,
 'configs.0.nodeAttributes.unk_ds3_f1_1','configs.0.nodeTransform.offset','configs.0.nodeTransform.rotation',
 'configs.0.emitter.interval','configs.0.particleAttributes.attachment','configs.0.particleMovement',
 'configs.0.particleModifier.speed','configs.0.particleModifier.scaleX','configs.0.particleModifier.scaleY','configs.0.particleModifier.scaleZ',
 'configs.0.appearance.sizeX','configs.0.appearance.sizeY','configs.0.appearance.sizeZ',
 'configs.0.appearance.rotationX','configs.0.appearance.rotationY','configs.0.appearance.rotationZ',
 'configs.0.appearance.color2','configs.0.appearance.color3'
]);
// Schema 3 keeps the textured impact shape with bounded, renewing hand particles.
const finiteBillboardPermitted=new Set([...modelPermitted,'configs.0.particleModifier.color']);
function patch(o,edits,allowed){
 assert(Array.isArray(edits),'Explicit edits required');
 for(let i=0;i<edits.length;i++){
  const e=edits[i];assert.deepEqual(Object.keys(e).sort(),['after','before','path']);
  assert(Array.isArray(e.path)&&allowed.has(e.path.join('.')),'Edit is not an allowed appearance/lifecycle field');
  for(let k=0;k<i;k++)assert(!prefix(e.path,edits[k].path)&&!prefix(edits[k].path,e.path),'Overlapping edit');
  assert.deepEqual(at(o,e.path),e.before,'Stale exact property preimage');put(o,e.path,e.after);
 }
}
export async function composeAttachedBillboards(c){
 const allowed=['schemaVersion','source','donor','output','report','sourceId','donorId','sourceSha256','donorSha256','parentPath','expectedChildCount','rootEdits','insertions'];
 for(const k of Object.keys(c))assert(allowed.includes(k),`Unknown field ${k}`);
 assert([1,2,3].includes(c.schemaVersion),'Unsupported composition version');const modelMode=c.schemaVersion===2,finiteBillboardMode=c.schemaVersion===3,finiteMode=modelMode||finiteBillboardMode;assert(Number.isInteger(c.sourceId)&&Number.isInteger(c.donorId));
 for(const p of [c.source,c.donor])assert(path.resolve(p)!==path.resolve(c.output),'In-place output forbidden');
 assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');assert(!(await fs.stat(c.report).catch(()=>null)),'Report exists');
 assert.equal(path.basename(c.output),`f${String(c.sourceId).padStart(9,'0')}.fxr`,'Output identity differs');
 const sourceBytes=await fs.readFile(c.source),donorBytes=await fs.readFile(c.donor);
 assert.equal(hash(sourceBytes),c.sourceSha256,'Stale source');assert.equal(hash(donorBytes),c.donorSha256,'Stale donor');
 const source=(await FXR.read(c.source)).toJSON(),donor=(await FXR.read(c.donor)).toJSON();
 assert.equal(source.id,c.sourceId);assert.equal(donor.id,c.donorId);
 assert.deepEqual(source.states,donor.states,'Donor lifecycle states differ');
 const desired=structuredClone(source),parent=nodeAt(desired.root,c.parentPath);
 assert.equal(parent.nodes?.length??0,c.expectedChildCount,'Parent children changed');
 assert(Array.isArray(c.insertions)&&c.insertions.length>0&&c.insertions.length<=4,'One to four billboards required');
 patch(desired.root,c.rootEdits,new Set(['unk10500.initialSimulationTime','unk10500.rateOfTime']));
 assert.equal(desired.root.unk10500.initialSimulationTime,0,'Growing attachments must not be prewarmed');
 assert(desired.root.unk10500.rateOfTime>0&&desired.root.unk10500.rateOfTime<=2,'Invalid time rate');
 const donorNodes=[];
 for(const ins of c.insertions){
  assert.deepEqual(Object.keys(ins).sort(),['edits','nodePath']);
  assert(!donorNodes.some(d=>prefix(d.path,ins.nodePath)||prefix(ins.nodePath,d.path)),'Overlapping donor');
  const original=nodeAt(donor.root,ins.nodePath),n=structuredClone(original);
  assert.equal(n.type,2200);assert.deepEqual(n.stateConfigMap,[0]);assert.equal(n.configs.length,1);
  assert.equal(n.nodes?.length??0,0,'Billboard donor contains children');
  const cfg=n.configs[0];assert.equal(cfg.appearance?.type,modelMode?605:604,'Wrong appearance donor type');if(modelMode)assert(Number.isInteger(cfg.appearance.model)&&cfg.appearance.model>0,'Explicit model required');
  assert(!cfg.nodeAudio&&!cfg.emissionAudio,'Audio donor forbidden');assert.equal(cfg.nodeAttributes.attachment,1);
  if(!modelMode)assert.equal(cfg.particleAttributes.attachment,1);assert.equal(cfg.emitter.type,300);assert.equal(cfg.emitter.perEmission,1);
  patch(n,ins.edits,finiteBillboardMode?finiteBillboardPermitted:modelMode?modelPermitted:permitted);
  if(finiteMode)assert(Number.isInteger(cfg.emitter.maxConcurrent)&&cfg.emitter.maxConcurrent>=1&&cfg.emitter.maxConcurrent<=4,'Model concurrency must be bounded');else assert.equal(cfg.emitter.maxConcurrent,1);
  if(finiteMode){
   assert.equal(cfg.emitter.totalEmissions,-1);assert(cfg.emitter.interval>0&&cfg.emitter.interval<=0.15);
   assert(cfg.particleAttributes.duration>0&&cfg.particleAttributes.duration<=0.15,'Model particles must expire promptly');
   assert(cfg.nodeAttributes.duration<0);assert.equal(cfg.particleAttributes.attachment,1);
   assert.equal(cfg.particleModifier.speed,0);assert.equal(cfg.particleMovement?.type,55);
   assert.equal(cfg.particleMovement.gravity,0);assert.equal(cfg.particleMovement.acceleration,0);
  }else{assert.equal(cfg.emitter.totalEmissions,1);assert(cfg.particleAttributes.duration<0&&cfg.nodeAttributes.duration<0,'Attachment must live until source termination');}
  parent.nodes.push(n);donorNodes.push({path:ins.nodePath,original,edits:ins.edits});
 }
 const typed=FXR.fromJSON(desired);assert.deepEqual(typed.toJSON(),desired,'Typed composition differs from exact plan');
 await fs.mkdir(path.dirname(c.output),{recursive:true});await fs.mkdir(path.dirname(c.report),{recursive:true});
 await writeNightreignFXR(typed,c.output);
 const fresh=(await FXR.read(c.output)).toJSON();assert.deepEqual(fresh,desired,'Fresh composition differs');
 const inverse=structuredClone(fresh),ip=nodeAt(inverse.root,c.parentPath);
 for(let i=donorNodes.length-1;i>=0;i--){const actual=ip.nodes.pop();for(const e of donorNodes[i].edits)put(actual,e.path,e.before);assert.deepEqual(actual,donorNodes[i].original,'Donor scope not reversible');}
 for(const e of c.rootEdits)put(inverse.root,e.path,e.before);
 assert.deepEqual(inverse,source,'Existing source nodes changed');
 assert.equal(hash(await fs.readFile(c.source)),c.sourceSha256);assert.equal(hash(await fs.readFile(c.donor)),c.donorSha256);
 const report={schema:finiteBillboardMode?'EldenNR.AttachedFiniteBillboardComposition.v3':modelMode?'EldenNR.AttachedModelComposition.v2':'EldenNR.AttachedBillboardComposition.v1',status:'PASS',source:c.source,sourceSha256:c.sourceSha256,donor:c.donor,donorSha256:c.donorSha256,output:c.output,outputSha256:hash(await fs.readFile(c.output)),sourceId:c.sourceId,donorId:c.donorId,parentPath:c.parentPath,insertions:c.insertions,rootEdits:c.rootEdits,sourceStateMachineUnchanged:true,existingNodesInverseEqual:true,donorResourceIdentitiesUnchanged:true,typedReadbackEqual:true,sourceUnchanged:true,gameplayVerified:false};
 await fs.writeFile(c.report,JSON.stringify(report,null,2),{flag:'wx'});return report;
}
if(process.argv[1]&&import.meta.url===pathToFileURL(path.resolve(process.argv[1])).href){assert(process.argv[2],'Usage: Compose-AttachedBillboards.mjs config.json');const r=await composeAttachedBillboards(JSON.parse((await fs.readFile(process.argv[2],'utf8')).replace(/^\uFEFF/,'')));console.log(`ATTACHED_BILLBOARD_COMPOSITION_PASS id=${r.sourceId}`);}
