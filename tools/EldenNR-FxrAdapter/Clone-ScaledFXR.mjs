import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const [configPath,reportPath]=process.argv.slice(2);
assert(configPath&&reportPath,'Usage: node Clone-ScaledFXR.mjs config.json report.json');
const c=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
assert(Object.keys(c).every(k=>['source','output','expectedSourceSha256','sourceId','targetId','scale','nodePaths','quantizeScaledFloat32'].includes(k)),'Unknown field');
assert(path.resolve(c.source)!==path.resolve(c.output),'In-place editing forbidden');
assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');
assert(!(await fs.stat(reportPath).catch(()=>null)),'Report exists');
assert(Number.isInteger(c.targetId)&&c.targetId>=0&&c.targetId!==c.sourceId,'New nonnegative runtime ID required');
assert(c.quantizeScaledFloat32===undefined||typeof c.quantizeScaledFloat32==='boolean','quantizeScaledFloat32 must be boolean');
assert(Number.isFinite(c.scale)&&c.scale>0&&(c.quantizeScaledFloat32===true||Number.isInteger(Math.log2(c.scale))),'Power-of-two scale or explicit float32 size quantization required');
assert.equal(path.basename(c.output),`f${String(c.targetId).padStart(9,'0')}.fxr`,'Runtime ID and filename differ');
const bytes=await fs.readFile(c.source);assert.equal(hash(bytes),c.expectedSourceSha256,'Stale input');
const fxr=await FXR.read(c.source);assert.equal(fxr.id,c.sourceId,'Source runtime ID differs');
const paths=c.nodePaths??[[]];
assert(Array.isArray(paths)&&paths.length>0,'Explicit nonempty node paths required');
for(const p of paths)assert(Array.isArray(p)&&p.every(i=>Number.isInteger(i)&&i>=0),'Invalid node path');
for(let i=0;i<paths.length;i++)for(let j=0;j<i;j++)assert(!paths[i].slice(0,paths[j].length).every((v,k)=>v===paths[j][k])&&!paths[j].slice(0,paths[i].length).every((v,k)=>v===paths[i][k]),'Duplicate or overlapping node paths');
const resolve=(root,p)=>{let n=root;for(const i of p){assert(n.nodes&&i<n.nodes.length,'Missing exact node');n=n.nodes[i];}return n;};
const selected=paths.map(p=>resolve(fxr.root,p));
const before=fxr.toJSON();fxr.id=c.targetId;for(const n of selected)n.scale(c.scale);
await fs.mkdir(path.dirname(c.output),{recursive:true});
let quantizationChanges=[];let payload=fxr;
if(c.quantizeScaledFloat32===true){
 const desired=fxr.toJSON();
 function quantize(a,b,p=[]){
  if(typeof a==='number'&&typeof b==='number'){
   if(Object.is(a,b)||p.length===1&&p[0]==='id')return b;
   assert(Number.isFinite(a)&&Number.isFinite(b),'Scaled size is nonfinite');
   const q=Math.fround(b);assert(Number.isFinite(q),'Scaled size exceeds float32');
   quantizationChanges.push({path:p,before:a,scaled:b,after:q});return q;
  }
  assert(typeof a===typeof b&&Array.isArray(a)===Array.isArray(b),'Scaling changed the document shape');
  if(a&&typeof a==='object'){
   assert.deepEqual(Object.keys(b),Object.keys(a),'Scaling changed object keys');
   for(const k of Object.keys(a))b[k]=quantize(a[k],b[k],[...p,k]);
  }else assert.deepEqual(b,a,'Scaling changed a nonnumeric property');
  return b;
 }
 quantize(before,desired);payload=FXR.fromJSON(desired);
}
const checked=await writeNightreignFXR(payload,c.output);
assert.equal(checked.id,c.targetId);
if(c.quantizeScaledFloat32===true){
 const reverted=checked.toJSON();reverted.id=c.sourceId;
 for(const change of quantizationChanges){let at=reverted;for(const k of change.path.slice(0,-1))at=at[k];assert.equal(at[change.path.at(-1)],change.after);at[change.path.at(-1)]=change.before;}
 assert.deepEqual(reverted,before,'A property outside the declared size changes differs');
}else{
 for(const p of paths)resolve(checked.root,p).scale(1/c.scale);checked.id=c.sourceId;
 assert.deepEqual(checked.toJSON(),before,'Scaling inverse changed non-size semantics');
}

assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256,'Input mutated');
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',source:c.source,output:c.output,sourceId:c.sourceId,targetId:c.targetId,scale:c.scale,nodePaths:paths,inputSha256:c.expectedSourceSha256,outputSha256:hash(await fs.readFile(c.output)),quantizationChanges,verification:c.quantizeScaledFloat32===true?'typed NR write/reopen + exact float32 size delta with complete protected-property equality':'typed NR write/reopen + exact inverse scaling and complete source equality',gameplayVerified:false},null,2));
console.log(`SCALED_FXR_PASS ${c.sourceId}->${c.targetId} factor=${c.scale}`);
