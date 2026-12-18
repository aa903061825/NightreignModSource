import fs from 'node:fs/promises';
import path from 'node:path';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import {FXR,ActionData} from '@cccode/fxr';

// Preserve the original NR storage and every node/action. Hide only explicitly
// selected model dimensions using typed differential readback. No serialization,
// invalid resources, removed nodes or unproved offsets are used for the output.
export async function hideModelNative(c,reportFile){
 const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
 for(const k of Object.keys(c))assert(['source','output','expectedSourceSha256','sourceId','targetId','models','expectedCount','preserveNativeStorage'].includes(k),`Unknown field ${k}`);
 assert(c.preserveNativeStorage===true && path.resolve(c.source)!==path.resolve(c.output));
 assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');
 assert(Number.isInteger(c.sourceId)&&Number.isInteger(c.targetId)&&c.targetId>0&&c.sourceId!==c.targetId);
 assert.equal(path.basename(c.output),`f${String(c.targetId).padStart(9,'0')}.fxr`);
 assert(Array.isArray(c.models)&&c.models.length===c.expectedCount&&c.expectedCount>0);
 const source=await fs.readFile(c.source);assert.equal(hash(source),c.expectedSourceSha256);
 const read=b=>FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength));
 const fx=read(source),before=fx.toJSON(),actions=[...fx.root.walkActions(true)];assert.equal(fx.id,c.sourceId);
 const selected=new Set();
 for(const s of c.models){
  const a=actions[s.actionIndex];assert(a&&a.type===10015&&s.type===10015&&!selected.has(s.actionIndex));
  const model=Number.isInteger(a.model)?a.model:a.model?.value;
  assert.equal(model,s.model);assert.equal(ActionData[a.type].props.model.resource,1);selected.add(s.actionIndex);
 }
 const wanted=new Map(),desired=structuredClone(before);let modelCount=0;
 function walk(v,p=[]){
  if(!v||typeof v!=='object')return;
  if(v.type===10015){
   assert(p.at(-1)==='appearance');assert.equal(c.models.filter(s=>s.model===v.model).length,1);
   modelCount++;
   for(const key of ['sizeX','sizeY','sizeZ']){
    assert.equal(v[key],1,'Native hiding currently accepts exact constant One dimensions only');
    const q=[...p,key];wanted.set(q.join('.'),{path:q,before:1,after:0});
   }
   return;
  }
  for(const [k,x] of Object.entries(v))walk(x,[...p,Array.isArray(v)?Number(k):k]);
 }
 walk(before);assert.equal(modelCount,c.expectedCount);
 const set=(o,p,v)=>{for(const k of p.slice(0,-1))o=o[k];o[p.at(-1)]=v;};
 for(const d of wanted.values())set(desired,d.path,d.after);
 desired.id=c.targetId;
 function diff(a,b,p=[],out=[]){
  if(a&&b&&typeof a==='object'&&typeof b==='object'){
   assert.deepEqual(Object.keys(a),Object.keys(b),'Typed topology changed');
   for(const k of Object.keys(a))diff(a[k],b[k],[...p,Array.isArray(a)?Number(k):k],out);
  }else if(!Object.is(a,b))out.push({path:p,before:a,after:b});
  return out;
 }
 assert.equal(source.readUInt32LE(0),0x00525846);assert.equal(source.readInt32LE(12),c.sourceId);
 // Original NR header uses the same 40-byte modifiable-property records as the
 // installed reader. One=0x10, Zero=0x00, scalar=0, no data fields or modifiers.
 const start=source.readInt32LE(64),count=source.readInt32LE(68);
 assert(start>=144&&start%8===0&&count>0&&count<20000&&start+40*count<=source.length);
 const edits=[],matched=new Set();let probes=0,rejected=0;
 for(let off=start;off<start+40*count;off+=40){
  if(source.readUInt16LE(off)!==0x10 || source.readUInt16LE(off+2)!==0x100 || source.readInt32LE(off+8)!==0 || source.readInt32LE(off+32)!==0)continue;
  const typeB=source.readInt32LE(off+4);assert(typeB===0||typeB===4,'Unexpected scalar-One secondary tag');
  probes++;const b=Buffer.from(source);b.writeUInt16LE(0,off);b.writeInt32LE(0,off+4);let differences;
  try{differences=diff(before,read(b).toJSON());}catch{rejected++;continue;}
  if(!differences.length||!differences.every(d=>{const w=wanted.get(d.path.join('.'));return w&&d.before===1&&d.after===0;}))continue;
  for(const d of differences){const k=d.path.join('.');assert(!matched.has(k),'Ambiguous dimension owner');matched.add(k);}
  edits.push({offset:off,before:source.subarray(off,off+8).toString('hex'),after:b.subarray(off,off+8).toString('hex'),paths:differences.map(d=>d.path)});
 }
 assert.equal(matched.size,wanted.size,'Cannot isolate model dimensions without affecting other actions');
 const output=Buffer.from(source);output.writeInt32LE(c.targetId,12);
 for(const e of edits)Buffer.from(e.after,'hex').copy(output,e.offset);
 assert.deepEqual(read(output).toJSON(),desired,'Native output changed undeclared semantics');
 const restored=Buffer.from(output);restored.writeInt32LE(c.sourceId,12);
 for(const e of edits)Buffer.from(e.before,'hex').copy(restored,e.offset);
 assert.deepEqual(restored,source,'Native byte inverse failed');
 const allowed=new Set([12,13,14,15]);for(const e of edits)for(let i=0;i<8;i++)allowed.add(e.offset+i);
 let changedBytes=0;for(let i=0;i<source.length;i++){if(source[i]!==output[i]){assert(allowed.has(i));changedBytes++;}}
 await fs.mkdir(path.dirname(c.output),{recursive:true});await fs.writeFile(c.output,output,{flag:'wx'});
 const fresh=await fs.readFile(c.output);assert.deepEqual(fresh,output);assert.deepEqual(read(fresh).toJSON(),desired);
 assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256);
 const afterActions=[...read(fresh).root.walkActions(true)];assert.equal(afterActions.length,actions.length);
 for(let i=0;i<actions.length;i++){
  if(selected.has(i)){assert.equal(afterActions[i].type,10015);for(const k of ['sizeX','sizeY','sizeZ'])assert.equal(afterActions[i][k].value,0);}
  else assert.deepEqual(afterActions[i].toJSON(),actions[i].toJSON());
 }
 await fs.writeFile(reportFile,JSON.stringify({status:'PASS',mode:'native-model-hidden',source:c.source,output:c.output,sourceSha256:hash(source),outputSha256:hash(output),sourceId:c.sourceId,targetId:c.targetId,hiddenModels:c.models,dimensions:[...wanted.values()],nativeEdits:edits,probes,rejected,sourceBytes:source.length,outputBytes:output.length,changedBytes,actionCount:actions.length,unselectedActionsExact:true,nodeTopologyPreserved:true,nativeStoragePreserved:true,inverseBinaryExact:true,gameplayVerified:false},null,2));
 console.log(`NATIVE_MODEL_HIDDEN_PASS ${c.sourceId}->${c.targetId} dimensions=${wanted.size} changedBytes=${changedBytes} storageExact=true`);
}
