import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';
// Geometry-only variant of the existing typed scale adapter. A full scale is
// used to discover typed spatial fields, never committed as simulation state.
// Only explicitly declared dimension paths survive into the output.
const [configPath,reportPath]=process.argv.slice(2);
assert(configPath&&reportPath,'Usage: Clone-GeometryOnlyFXR.mjs config.json report.json');
const c=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
assert(path.resolve(c.source)!==path.resolve(c.output));
assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');
assert(Number.isInteger(c.targetId)&&(c.targetId!==c.sourceId||c.allowSameId===true),'Same private ID needs explicit allowSameId and a separate output file');
assert(c.geometryPathPatterns===undefined||(Array.isArray(c.geometryPathPatterns)&&c.geometryPathPatterns.length>0&&c.geometryPathPatterns.every(s=>typeof s==='string'&&s.startsWith('^root\\.'))),'Geometry selection must use explicit anchored paths');
const selectors=c.geometryPathPatterns?.map(s=>new RegExp(s));
assert([0.5,1.5,2].includes(c.scale),'Supported geometry scale: 0.5, 1.5 or 2');
assert(path.basename(c.output)===`f${String(c.targetId).padStart(9,'0')}.fxr`);
const bytes=await fs.readFile(c.source);assert.equal(hash(bytes),c.expectedSourceSha256);
const fx=await FXR.read(c.source);assert.equal(fx.id,c.sourceId);const before=fx.toJSON();
fx.root.scale(c.scale);const simulated=fx.toJSON(),desired=structuredClone(before),changes=[],excluded=[];
function allowed(p){
 const s=p.join('.');
 if(selectors&&!selectors.some(r=>r.test(s)))return false;
 return /\.appearance\.(size|sizeX|sizeY|sizeZ|width|height|length|radius|thickness|scale)(\.|$)/.test(s)
  || /\.emitterShape\.(radius|innerRadius|outerRadius|width|height|length|offset|size)(\.|$)/.test(s)
  || /\.nodeTransform\.(offset|offsetVariance)(\.|$)/.test(s);
}
function set(j,p,value){let q=j;for(const k of p.slice(0,-1))q=q[k];q[p.at(-1)]=value;}
function compare(a,b,p=[]){
 if(a&&b&&typeof a==='object'&&typeof b==='object'){
  assert.deepEqual(Object.keys(a),Object.keys(b));for(const k of Object.keys(a))compare(a[k],b[k],[...p,k]);
 }else if(a!==b){
  const d={path:p,before:a,after:c.scale===1.5&&typeof b==='number'?Math.fround(b):b};
  if(allowed(p)){assert(typeof a==='number'&&typeof b==='number');changes.push(d);set(desired,p,d.after);}
  else excluded.push(d);
 }
}
compare(before,simulated);assert(changes.length>0,'No geometry fields selected');
desired.id=c.targetId;
let storageProof=null;
await fs.mkdir(path.dirname(c.output),{recursive:true});
if(c.preserveBinary===true){
 // The typed representation omits native header tables and storage metadata.
 // Resolve only declared geometric float scalars inside the native field pool
 // by differential typed readback. Never replace unknown metadata with a
 // serializer's reconstruction, and never identify a scalar by value alone.
 const fieldOffset=bytes.readInt32LE(96),fieldCount=bytes.readInt32LE(100);
 assert(bytes.readUInt32LE(0)===0x00525846&&bytes.readInt32LE(12)===c.sourceId);
 assert(fieldOffset>=144&&fieldOffset%4===0&&fieldCount>0&&fieldOffset+fieldCount*4<=bytes.length,'Invalid native field section');
 const wanted=new Map(changes.map(d=>[d.path.join('.'),d]));
 const pairs=new Map();for(const d of changes)pairs.set(d.before+':'+d.after,[d.before,d.after]);
 const matched=new Set(),edits=[];let probes=0,rejectedParses=0;
 function readBuffer(b){return FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength)).toJSON();}
 function difference(a,b,p=[],out=[]){
  if(a&&b&&typeof a==='object'&&typeof b==='object'){
   if(JSON.stringify(Object.keys(a))!==JSON.stringify(Object.keys(b)))throw Error('Shape changed');
   for(const k of Object.keys(a))difference(a[k],b[k],[...p,k],out);
  }else if(!Object.is(a,b))out.push({path:p,before:a,after:b});
  return out;
 }
 for(const [oldValue,newValue] of pairs.values()){
  const oldBits=Buffer.alloc(4);oldBits.writeFloatLE(oldValue);
  for(let offset=fieldOffset;offset<fieldOffset+4*fieldCount;offset+=4){
   if(bytes.readUInt32LE(offset)!==oldBits.readUInt32LE(0))continue;
   assert(++probes<=20000,'Native scalar resolution exceeded the explicit bound');
   const probe=Buffer.from(bytes);probe.writeFloatLE(newValue,offset);let delta;
   try{delta=difference(before,readBuffer(probe));}catch{rejectedParses++;continue;}
   if(!delta.length||!delta.every(d=>{const w=wanted.get(d.path.join('.'));return w&&Object.is(w.before,d.before)&&Object.is(w.after,d.after);}))continue;
   for(const d of delta){const key=d.path.join('.');assert(!matched.has(key),'Ambiguous native scalar resolution');matched.add(key);}
   edits.push({offset,before:oldValue,after:newValue,paths:delta.map(d=>d.path)});
  }
 }
 const literalEdits=[];
 if(matched.size!==wanted.size){
  // Scalar One properties have no float slot. Rebind only the selected
  // geometric property to an existing native scalar Constant field.
  // Property layouts and tags come from the same readProperty/writeProperty
  // implementation: 40-byte modifiable records; scalar One=0x10, Constant=0x20.
  const propOffset=bytes.readInt32LE(64),propCount=bytes.readInt32LE(68);
  assert(propOffset>=144&&propOffset+propCount*40<=bytes.length);
  const stateList=bytes.readInt32LE(16),stateOffset=bytes.readInt32LE(24);
  const memoryOffset=bytes.readBigInt64LE(stateList+8)-BigInt(stateOffset);
  for(const [oldValue,newValue] of pairs.values()){
   if(oldValue!==1||!changes.some(d=>d.before===oldValue&&d.after===newValue&&!matched.has(d.path.join('.'))))continue;
   let constantPointer=null;
   for(let i=0;i<propCount;i++){
    const p=propOffset+i*40;
    if(bytes.readUInt16LE(p)!==0x20||bytes.readInt32LE(p+8)!==1)continue;
    const ptr=bytes.readBigInt64LE(p+16),offset=Number(ptr-memoryOffset);
    if(offset>=fieldOffset&&offset+4<=fieldOffset+fieldCount*4&&bytes.readFloatLE(offset)===newValue&&!edits.some(d=>d.offset===offset)){constantPointer=ptr;break;}
   }
   assert(constantPointer!==null,'A compatible pre-existing native Constant field is required');
   for(let i=0;i<propCount;i++){
    const p=propOffset+i*40;
    if(bytes.readUInt16LE(p)!==0x10||bytes.readInt32LE(p+8)!==0||bytes.readInt32LE(p+32)!==0)continue;
    assert(bytes.readUInt8(p+2)===0&&bytes.readUInt8(p+3)===1&&bytes.readInt32LE(p+4)===0,'Not a native NR scalar property');
    const probe=Buffer.from(bytes);probe.writeUInt16LE(0x20,p);probe.writeInt32LE(1,p+8);probe.writeBigInt64LE(constantPointer,p+16);probes++;
    let delta;try{delta=difference(before,readBuffer(probe));}catch{rejectedParses++;continue;}
    if(!delta.length||!delta.every(d=>{const w=wanted.get(d.path.join('.'));return w&&!matched.has(d.path.join('.'))&&Object.is(w.before,d.before)&&Object.is(w.after,d.after);}))continue;
    for(const d of delta)matched.add(d.path.join('.'));
    literalEdits.push({offset:p,before:bytes.subarray(p,p+24).toString('hex'),after:probe.subarray(p,p+24).toString('hex'),constantPointer:constantPointer.toString(),paths:delta.map(d=>d.path)});
   }
  }
 }
 if(matched.size!==wanted.size)await fs.writeFile(reportPath+'.mapping-failed.json',JSON.stringify({fieldOffset,fieldCount,probes,unmapped:changes.filter(d=>!matched.has(d.path.join('.'))),edits,literalEdits},null,2));
 assert.equal(matched.size,wanted.size,'Some declared geometric values do not have a unique native scalar mapping');
 const output=Buffer.from(bytes);output.writeInt32LE(c.targetId,12);
 for(const d of edits)output.writeFloatLE(d.after,d.offset);
 for(const d of literalEdits)Buffer.from(d.after,'hex').copy(output,d.offset);
 assert.deepEqual(readBuffer(output),desired,'Native scalar result differs from declared typed geometry');
 const mutable=new Set([12,13,14,15]);for(const d of edits)for(let n=0;n<4;n++)mutable.add(d.offset+n);
 for(const d of literalEdits)for(const n of [0,1,8,9,10,11,16,17,18,19,20,21,22,23])mutable.add(d.offset+n);
 for(let i=0;i<bytes.length;i++)if(!mutable.has(i))assert.equal(output[i],bytes[i],'Unselected native byte changed');
 const reversed=Buffer.from(output);reversed.writeInt32LE(c.sourceId,12);for(const d of edits)reversed.writeFloatLE(d.before,d.offset);
 for(const d of literalEdits)Buffer.from(d.before,'hex').copy(reversed,d.offset);
 assert.deepEqual(reversed,bytes,'Binary inverse is not exactly the source');
 const temporary=c.output+'.tmp-'+process.pid;await fs.writeFile(temporary,output);assert.deepEqual(await fs.readFile(temporary),output);await fs.rename(temporary,c.output);
 storageProof={fieldOffset,fieldCount,probes,rejectedParses,edits,literalEdits,sourceBytes:bytes.length,outputBytes:output.length,unselectedBytesExact:true,inverseBinaryExact:true};
}else{await writeNightreignFXR(FXR.fromJSON(desired),c.output);}
const fresh=(await FXR.read(c.output)).toJSON();assert.deepEqual(fresh,desired);
for(const d of changes)set(fresh,d.path,d.before);fresh.id=c.sourceId;
assert.deepEqual(fresh,before,'Non-geometric fields changed');
assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256);
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',source:c.source,sourceId:c.sourceId,targetId:c.targetId,scale:c.scale,geometryPathPatterns:c.geometryPathPatterns??null,sourceSha256:hash(bytes),outputSha256:hash(await fs.readFile(c.output)),changes,excludedSimulationEdits:excluded,sourceNodeTopologyPreserved:true,motionAndTimingAudioColorsMaterialsUnchanged:true,storageProof,gameplayVerified:false},null,2));
console.log(`GEOMETRY_ONLY_FXR_PASS ${c.sourceId}->${c.targetId} dimensions=${changes.length} simulationFieldsPreserved=${excluded.length}`);
