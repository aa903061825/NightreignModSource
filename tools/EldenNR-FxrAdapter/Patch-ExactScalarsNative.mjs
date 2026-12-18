import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';

// Probe typed ownership, then edit original storage. Never reserialize an FXR.
const [configPath,reportPath]=process.argv.slice(2);
assert(configPath&&reportPath,'Usage: node Patch-ExactScalarsNative.mjs config.json report.json');
const cfg=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
assert(Object.keys(cfg).every(k=>['source','output','expectedSourceSha256','edits','maxProbes'].includes(k)),'Unknown field');
assert.notEqual(path.resolve(cfg.source),path.resolve(cfg.output),'In-place edit forbidden');
for(const p of [cfg.output,reportPath])assert(!(await fs.stat(p).catch(()=>null)),'Output exists');
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const read=b=>FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength)).toJSON();
const raw=await fs.readFile(cfg.source);assert.equal(hash(raw),cfg.expectedSourceSha256.toLowerCase(),'Stale source');
const before=read(raw),desired=structuredClone(before),seen=new Set();
function at(o,p){for(const k of p){assert(!['__proto__','prototype','constructor'].includes(k)&&o&&typeof o==='object'&&Object.hasOwn(o,k),'Missing/unsafe selector');o=o[k];}return o;}
function diff(a,b,p=[],out=[]){if(a&&b&&typeof a==='object'&&typeof b==='object'){assert.deepEqual(Object.keys(a),Object.keys(b));for(const k of Object.keys(a))diff(a[k],b[k],[...p,Array.isArray(a)?Number(k):k],out);}else if(!Object.is(a,b))out.push({path:p,before:a,after:b});return out;}
assert(Array.isArray(cfg.edits)&&cfg.edits.length,'No edits');
const edits=cfg.edits.map(e=>{
 assert(Object.keys(e).every(k=>['path','expected','value','storage'].includes(k))&&Array.isArray(e.path)&&e.path.length,'Invalid edit');
 assert(['float32','int32'].includes(e.storage),'Explicit storage required');
 assert(Number.isFinite(e.expected)&&Number.isFinite(e.value),'Scalar numbers required');
 if(e.storage==='int32')assert(Number.isInteger(e.value)&&e.value>=-2147483648&&e.value<=2147483647,'Invalid int32');
 const key=JSON.stringify(e.path);assert(!seen.has(key),'Duplicate path');seen.add(key);assert.equal(at(before,e.path),e.expected,'Stale selected value');
 const value=e.storage==='float32'?Math.fround(e.value):e.value;assert(Number.isFinite(value)&&value!==e.expected,'No-op/nonfinite edit');
 at(desired,e.path.slice(0,-1))[e.path.at(-1)]=value;return {...e,value,key};
});
let probes=0;const native=new Map();
for(const e of edits){
 const word=Buffer.alloc(4);word[e.storage==='float32'?'writeFloatLE':'writeInt32LE'](e.expected);
 // Small probes keep accidental count/length candidates bounded while the
 // typed differential still requires exactly one declared scalar owner.
 const sentinel=e.storage==='float32'?17.125:(e.expected===17?19:17);const matches=[];
 for(let off=16;off+4<=raw.length;off+=4){
  if(!word.equals(raw.subarray(off,off+4)))continue;
  assert(++probes<=(cfg.maxProbes??30000),'Probe budget exceeded');
  const b=Buffer.from(raw);b[e.storage==='float32'?'writeFloatLE':'writeInt32LE'](sentinel,off);
  let ds;try{ds=diff(before,read(b));}catch{continue;}
  if(ds.some(d=>JSON.stringify(d.path)===e.key&&d.after===sentinel)&&ds.every(d=>d.after===sentinel))matches.push({off,ds});
 }
 assert.equal(matches.length,1,'No unique stored scalar: '+e.key);
 const {off,ds}=matches[0];
 for(const d of ds)assert.equal(at(desired,d.path),e.value,'Undeclared/shared storage change: '+JSON.stringify(d.path));
 const target=Buffer.alloc(4);target[e.storage==='float32'?'writeFloatLE':'writeInt32LE'](e.value);
 if(native.has(off))assert.equal(native.get(off).after,target.toString('hex'),'Conflicting shared word');
 native.set(off,{offset:off,before:raw.subarray(off,off+4).toString('hex'),after:target.toString('hex'),paths:ds.map(d=>d.path)});
}
const output=Buffer.from(raw);for(const e of native.values())Buffer.from(e.after,'hex').copy(output,e.offset);
assert.deepEqual(read(output),desired,'Undeclared typed change');
const inverse=Buffer.from(output);for(const e of native.values())Buffer.from(e.before,'hex').copy(inverse,e.offset);assert.deepEqual(inverse,raw);
await fs.mkdir(path.dirname(cfg.output),{recursive:true});await fs.writeFile(cfg.output,output,{flag:'wx'});
assert.deepEqual(await fs.readFile(cfg.output),output);assert.deepEqual(read(await fs.readFile(cfg.output)),desired);assert.equal(hash(await fs.readFile(cfg.source)),hash(raw));
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',mode:'native-exact-scalars',source:cfg.source,sourceSha256:hash(raw),output:cfg.output,outputSha256:hash(output),edits,nativeEdits:[...native.values()],probes,nativeStoragePreserved:true,inverseBinaryExact:true,unselectedSemanticsExact:true,gameplayVerified:false},null,2),{flag:'wx'});
console.log('FXR_NATIVE_EXACT_PASS edits='+edits.length+' slots='+native.size);
