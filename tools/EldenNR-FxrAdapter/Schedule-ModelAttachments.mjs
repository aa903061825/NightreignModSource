import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';

const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const [request]=process.argv.slice(2);
const c=JSON.parse((await fs.readFile(request,'utf8')).replace(/^\uFEFF/,''));
assert.equal(c.schema,'EldenNR.ModelAttachmentSchedule.v1');
const allowed=['schema','body','bodySha256','bodyId','nativeReference','nativeReferenceSha256','nativeReferenceId','nativeProxyId','attachments','output','report'];
for(const k of Object.keys(c))assert(allowed.includes(k),`Unknown field: ${k}`);
for(const p of [c.output,c.report])await assert.rejects(fs.access(p),e=>e.code==='ENOENT','Output exists');
assert.equal(path.basename(c.output),`f${String(c.bodyId).padStart(9,'0')}.fxr`);
const bodyBytes=await fs.readFile(c.body),nativeBytes=await fs.readFile(c.nativeReference);
assert.equal(hash(bodyBytes),c.bodySha256);assert.equal(hash(nativeBytes),c.nativeReferenceSha256);
const body=(await FXR.read(c.body)).toJSON(),native=(await FXR.read(c.nativeReference)).toJSON();
assert.equal(body.id,c.bodyId);assert.equal(native.id,c.nativeReferenceId);
assert.equal(body.states.length,1);assert.equal(body.root.unk10500.rateOfTime,1);assert.equal(body.root.unk10500.initialSimulationTime,0);
const matches=[];
function find(n){for(const child of n.nodes??[]){if(child.type===2001&&child.sfx===c.nativeProxyId)matches.push({shell:n,proxy:child});find(child);}}
find(native.root);assert.equal(matches.length,1,'Native proxy shell must resolve once');
const shell=matches[0].shell;
assert.equal(shell.type,2200);assert.equal(shell.configs.length,1);assert.equal(shell.nodes.length,1);
assert.equal(shell.configs[0].appearance,null);assert.equal(shell.configs[0].emitter.type,399);
assert(!shell.configs[0].nodeAudio&&!shell.configs[0].emissionAudio);
assert(Array.isArray(c.attachments)&&c.attachments.length>0);
assert.equal(new Set(c.attachments.map(a=>a.id)).size,c.attachments.length);
const intended=structuredClone(body),rows=[];
for(const a of c.attachments){
 assert(a.id!==c.bodyId&&Number.isInteger(a.id));assert(Number.isFinite(a.start)&&a.start>=0&&Number.isFinite(a.end)&&a.end>a.start);
 assert(typeof a.follow==='boolean');
 const bytes=await fs.readFile(a.path);assert.equal(hash(bytes),a.sha256,'Stale child FXR');
 const effect=(await FXR.read(a.path)).toJSON();assert.equal(effect.id,a.id);
 const n=structuredClone(shell),cfg=n.configs[0];
 n.stateConfigMap=[0];n.nodes[0].sfx=a.id;
 cfg.nodeAttributes.delay=Math.fround(a.start);cfg.nodeAttributes.duration=Math.fround(a.end-a.start);
 cfg.particleAttributes.duration=cfg.nodeAttributes.duration;
 cfg.nodeAttributes.attachment=a.follow?1:0;cfg.particleAttributes.attachment=a.follow?1:0;
 intended.root.nodes.push(n);
 rows.push({id:a.id,start:cfg.nodeAttributes.delay,end:Math.fround(a.end),duration:cfg.nodeAttributes.duration,follow:a.follow,childSha256:a.sha256});
}
const typed=FXR.fromJSON(intended);assert.deepEqual(typed.toJSON(),intended);
await fs.mkdir(path.dirname(c.output),{recursive:true});await writeNightreignFXR(typed,c.output);
const actual=(await FXR.read(c.output)).toJSON();assert.deepEqual(actual,intended,'Typed NR readback changed');
const inverse=structuredClone(actual);inverse.root.nodes.splice(body.root.nodes.length);
assert.deepEqual(inverse,body,'Model/root/state/clock semantics changed');
for(let i=0;i<c.attachments.length;i++){
 const n=structuredClone(actual.root.nodes[body.root.nodes.length+i]);n.stateConfigMap=shell.stateConfigMap;n.nodes[0].sfx=c.nativeProxyId;
 for(const key of ['delay','duration','attachment'])n.configs[0].nodeAttributes[key]=shell.configs[0].nodeAttributes[key];
 for(const key of ['duration','attachment'])n.configs[0].particleAttributes[key]=shell.configs[0].particleAttributes[key];
 assert.deepEqual(n,shell,'Undeclared native reference-shell change');
}
assert.equal(hash(await fs.readFile(c.body)),c.bodySha256);
const report={schema:'EldenNR.ModelAttachmentScheduleReport.v1',status:'PASS',bodyId:c.bodyId,output:c.output,outputSha256:hash(await fs.readFile(c.output)),sourceBodyExactAfterRemovingSchedule:true,nativeReferenceShellExactAfterReversingDeclaredFields:true,sharedFxrRoot:true,animationPhaseVerified:false,modelBoneBindingEstablished:false,attachments:rows,gameplayVerified:false,limits:['Same FXR root and authored node delays only; no live model bone matrix is referenced.','Referenced-effect activation, model renderer orientation, bone pose and animation phase require separate runtime evidence.']};
await fs.writeFile(c.report,JSON.stringify(report,null,2)+'\n',{flag:'wx'});
console.log(`MODEL_ATTACHMENT_SCHEDULE_PASS id=${c.bodyId} children=${rows.length}`);
