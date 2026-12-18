import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {FXR, ActionData} from '@cccode/fxr';

// Narrow visibility edit, not a whole-FXR rewrite. Native storage is located by
// differential typed readback, as in Recolor-FXRNative. Only one main color
// multiplier per appearance/channel family is attenuated; particle modifiers,
// sizes, lifetimes, resources, seeds, topology and runtime IDs are unchanged.
const hash = b => crypto.createHash('sha256').update(b).digest('hex');
const read = b => FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength));
const at = (o,p) => p.reduce((a,k)=>a[k],o);
const set = (o,p,v) => {at(o,p.slice(0,-1))[p.at(-1)]=v;};
const key = JSON.stringify;
const sentinel = Math.fround(4321.125);
function differences(a,b,p=[],r=[]) {
  if(a && b && typeof a==='object' && typeof b==='object') {
    assert.deepEqual(Object.keys(a),Object.keys(b));
    for(const k of Object.keys(a)) differences(a[k],b[k],[...p,Array.isArray(a)?Number(k):k],r);
  } else if(!Object.is(a,b)) r.push({path:p,before:a,after:b});
  return r;
}
function* appearances(o,p=[]) {
  if(!o || typeof o!=='object')return;
  if(p.at(-1)==='appearance' && Number.isInteger(o.type) && ActionData[o.type]?.props) yield {a:o,p};
  for(const [k,v] of Object.entries(o)) if(v && typeof v==='object') yield* appearances(v,[...p,Array.isArray(o)?Number(k):k]);
}
function colorPaths(v,p,channels) {
  const vec = a => Array.isArray(a) && a.length===4 && a.every(Number.isFinite);
  if(vec(v)) return channels.map(c=>[...p,c]);
  if(!v || typeof v!=='object' || (v.modifiers?.length))return null;
  if(vec(v.value))return channels.map(c=>[...p,'value',c]);
  if(v.keyframes?.length && v.keyframes.every(k=>vec(k.value)&&Object.keys(k).every(n=>['position','value'].includes(n))))
    return v.keyframes.flatMap((k,i)=>channels.map(c=>[...p,'keyframes',i,'value',c]));
  // Independent component curves: scale values and their Hermite tangents only
  // when the schema shape is exact; preserve positions and all other channels.
  if(Array.isArray(v.components) && v.components.length===4 && channels.every(c=>Array.isArray(v.components[c])&&v.components[c].length && v.components[c].every(k=>Object.keys(k).every(n=>['position','value','inTangent','outTangent'].includes(n)) && typeof k.value==='number')))
    return channels.flatMap(c=>v.components[c].flatMap((k,i)=>['value','inTangent','outTangent'].filter(n=>typeof k[n]==='number').map(n=>[...p,'components',c,i,n])));
  return null;
}
export async function scaleVisibilityNative(cfg) {
  const allowed=['source','output','report','expectedSourceSha256','sourceId','opacityScale','intensityScale','maxProbes'];
  for(const k of Object.keys(cfg))assert(allowed.includes(k),`Unknown field ${k}`);
  for(const k of ['source','output','report','expectedSourceSha256'])assert(typeof cfg[k]==='string'&&cfg[k],`${k} required`);
  for(const k of ['opacityScale','intensityScale'])assert(Number.isFinite(cfg[k])&&cfg[k]>0&&cfg[k]<=1,`${k} must be (0,1]`);
  assert(Number.isInteger(cfg.sourceId)&&cfg.sourceId>0);
  assert.notEqual(path.resolve(cfg.source),path.resolve(cfg.output),'In-place edit forbidden');
  assert.equal(path.basename(cfg.output),`f${String(cfg.sourceId).padStart(9,'0')}.fxr`,'Output ID must remain unchanged');
  assert(!(await fs.stat(cfg.output).catch(()=>null)),'Output exists');
  assert(!(await fs.stat(cfg.report).catch(()=>null)),'Report exists');
  const source=await fs.readFile(cfg.source);
  assert.equal(hash(source),cfg.expectedSourceSha256.toLowerCase(),'Stale source');
  assert.equal(source.readUInt32LE(0),0x00525846,'Little-endian FXR required');
  assert.equal(source.readInt32LE(12),cfg.sourceId,'Header ID mismatch');
  const before=read(source).toJSON(); assert.equal(before.id,cfg.sourceId);
  const groups=[],kept=[];
  for(const {a,p} of appearances(before.root,['root'])) {
    const light=[609,610].includes(a.type);
    const blend=typeof a.blendMode==='number'?a.blendMode:a.blendMode?.value;
    if(!light && ![0,1,2,4,6,7].includes(blend)){kept.push({path:p,type:a.type,reason:'unsupported-or-multiply-subtract-blend'});continue;}
    const normal=!light&&[1,2,6].includes(blend);
    const channels=normal?[3]:[0,1,2],factor=normal?cfg.opacityScale:cfg.intensityScale;
    if(factor===1)continue;
    const props=[];
    for(const [n,d] of Object.entries(ActionData[a.type].props)) {
      if(!d||typeof d!=='object'||!d.color||!(n in a)||n==='bloomColor'||n.startsWith('layer'))continue;
      const paths=colorPaths(a[n],[...p,n],channels);
      if(paths?.length)props.push({name:n,primary:d.color===1,paths});
    }
    props.sort((a,b)=>Number(b.primary)-Number(a.primary));
    if(props.length)groups.push({path:p,type:a.type,blend:blend??null,channelFamily:normal?'opacity':'radiance',factor,props});
    else kept.push({path:p,type:a.type,reason:'no-supported-main-color'});
  }
  const candidateWords=new Set();
  for(const g of groups)for(const p of g.props)for(const q of p.paths){const v=at(before,q);if(v!==0){const b=Buffer.alloc(4);b.writeFloatLE(v);candidateWords.add(b.toString('hex'));}}
  const slotOf=new Map(),pathsOf=new Map();let probes=0,rejected=0;
  for(let off=16;off+4<=source.length;off+=4){
    if(!candidateWords.has(source.subarray(off,off+4).toString('hex')))continue;
    assert(++probes<=(cfg.maxProbes??30000),'Too many candidate words');
    const b=Buffer.from(source);b.writeFloatLE(sentinel,off);
    let ds;try{ds=differences(before,read(b).toJSON());}catch{rejected++;continue;}
    if(!ds.length||ds.some(d=>!Object.is(d.after,sentinel)))continue;
    for(const d of ds){const k=key(d.path);assert(!slotOf.has(k),'Ambiguous physical owner');slotOf.set(k,off);}
    pathsOf.set(off,ds.map(d=>key(d.path)));
  }
  const plan=new Map(),chosen=[];
  for(const g of groups){
    const carrier=g.props.find(p=>p.paths.some(q=>at(before,q)!==0)&&p.paths.every(q=>at(before,q)===0||slotOf.has(key(q))));
    if(!carrier){kept.push({path:g.path,type:g.type,reason:'no-isolatable-main-color-storage'});continue;}
    const paths=[];
    for(const q of carrier.paths){const v=at(before,q);if(v===0)continue;const value=Math.fround(v*g.factor);if(!Object.is(v,value)){plan.set(key(q),value);paths.push(key(q));}}
    chosen.push({...g,props:undefined,carrier:carrier.name,paths});
  }
  // Reject a complete selected appearance if one shared word would also change
  // an undeclared path. No best-effort partial color/channel mutation.
  let changed=true;
  while(changed){changed=false;for(const c of chosen){if(c.excluded)continue;const bad=c.paths.some(k=>{const off=slotOf.get(k),v=plan.get(k);return (pathsOf.get(off)||[]).some(q=>!plan.has(q)||!Object.is(plan.get(q),v));});if(bad){for(const k of c.paths)plan.delete(k);c.excluded=true;changed=true;kept.push({path:c.path,type:c.type,reason:'shared-storage-collateral'});}}}
  assert(plan.size>0,'No safe visibility edits');
  const desired=structuredClone(before),output=Buffer.from(source),native=new Map();
  for(const[k,v]of plan){set(desired,JSON.parse(k),v);const off=slotOf.get(k);output.writeFloatLE(v,off);native.set(off,{offset:off,before:source.subarray(off,off+4).toString('hex'),after:output.subarray(off,off+4).toString('hex'),paths:pathsOf.get(off)});}
  assert.deepEqual(read(output).toJSON(),desired,'Undeclared typed change');
  const inverse=Buffer.from(output);for(const e of native.values())Buffer.from(e.before,'hex').copy(inverse,e.offset);
  assert(inverse.equals(source),'Inverse did not restore original bytes');
  await fs.mkdir(path.dirname(cfg.output),{recursive:true});await fs.mkdir(path.dirname(cfg.report),{recursive:true});
  await fs.writeFile(cfg.output,output,{flag:'wx'});
  const disk=await fs.readFile(cfg.output);assert.equal(hash(disk),hash(output));assert.deepEqual(read(disk).toJSON(),desired);
  const report={schema:'EldenNR.NativeVisibilityScale.v1',status:'NATIVE_VISIBILITY_READBACK_PASS',source:cfg.source,output:cfg.output,sourceId:cfg.sourceId,sourceSha256:hash(source),outputSha256:hash(output),opacityScale:cfg.opacityScale,intensityScale:cfg.intensityScale,editedAppearances:chosen.filter(x=>!x.excluded).map(({paths,...x})=>x),kept,physicalWords:native.size,probes,rejectedProbes:rejected,edits:[...native.values()],unselectedBytesIdentical:true,inverseBytesEqual:true,typedReadbackEqual:true,diskReadbackEqual:true,gameplayVerified:false};
  await fs.writeFile(cfg.report,JSON.stringify(report,null,2),{flag:'wx'});
  console.log(`NATIVE_VISIBILITY_READBACK_PASS id=${cfg.sourceId} appearances=${report.editedAppearances.length} words=${native.size} kept=${kept.length}`);
  return report;
}
if(process.argv[1] && import.meta.url===pathToFileURL(path.resolve(process.argv[1])).href){assert(process.argv[2],'Usage: node Scale-VisibilityNative.mjs config.json');await scaleVisibilityNative(JSON.parse((await fs.readFile(process.argv[2],'utf8')).replace(/^\uFEFF/,'')));}
