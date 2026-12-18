import fs from 'node:fs';
import path from 'node:path';
import {fileURLToPath} from 'node:url';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
import {FXR,Game} from '../../../tools/CCCode-FXR/dist/fxr.js';
import {serializeNightreignFXR} from '../../../tools/EldenNR-FxrAdapter/index.mjs';
const w=fileURLToPath(new URL('./',import.meta.url)),r=w,dir=path.join(r,'fxr-final');
fs.mkdirSync(dir,{recursive:true});
const load=p=>JSON.parse(fs.readFileSync(p,'utf8').replace(/^\uFEFF/,''));
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const json=b=>FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength),Game.Nightreign).toJSON();
const inv=load(path.join(w,'inventory/members-c0000.json'));
const req={start:42664000,end:42664001};
const edits=[],preview={};
for(const [i,id] of [645110,645111].entries()){
 const target=req.start+i;assert(target<=req.end);
 const name='f'+String(id).padStart(9,'0')+'.fxr', out='f'+String(target).padStart(9,'0')+'.fxr';
 const orig=fs.readFileSync(path.join(w,'original',name));
 assert.equal(hash(orig),inv.Members.find(m=>m.Name===name).Sha256.toLowerCase());
 const data=json(orig),want=structuredClone(data);assert.equal(data.id,id);want.id=target;
 const delta=[];
 function dim(x,k,p){
  const val=x[k];
  if(typeof val==='number'){
   if(!val)return;
   const gain=(k==='rgbMultiplier'||p.includes('rgbMultiplier')) ? 0.50 : 0.60;
   x[k]=Math.fround(val*gain);delta.push({p:[...p,k],gain,before:val,after:x[k]});
  }else if(val.function==='Linear'){
   val.keyframes.forEach((v,j)=>dim(v,'value',[...p,k,'keyframes',j]));
  }else if(val.function==='ComponentHermite'){
   val.components.forEach((vs,h)=>vs.forEach((v,j)=>dim(v,'value',[...p,k,'components',h,j])));
  }else throw Error(JSON.stringify(val));
 }
 function walk(a,p){
  if(!a || typeof a!=='object')return;
  // Preserve scene colour on refraction and radial blur. A neutral, non-bloom
  // overlay is also part of the backdrop, not a luminous bolt.
  if(a.type===607||a.type===608||(a.type===604&&a.blendMode===6&&!a.bloom))return;
  for(const k of ['rgbMultiplier','diffuseMultiplier','specularMultiplier'])if(Object.hasOwn(a,k))dim(a,k,p);
  for(const [k,v] of Object.entries(a))walk(v,[...p,Array.isArray(a)?Number(k):k]);
 }
 walk(want,[]);
 assert(delta.length);
 const bytes=serializeNightreignFXR(FXR.fromJSON(structuredClone(want)));
 const file=path.join(dir,out);
 if(!fs.existsSync(file))fs.writeFileSync(file,bytes,{flag:'wx'});
 const read=json(fs.readFileSync(file));assert.deepEqual(read,want);
 const origCheck=structuredClone(read);origCheck.id=id;
 for (const e of delta){const parent=e.p.slice(0,-1).reduce((v,k)=>v[k],origCheck);parent[e.p.at(-1)]=e.before;}
 assert.deepEqual(origCheck,data);
 preview[id]=data;preview[target]=read;
 const sourceRes=fs.readFileSync(path.join(r,'original',name.replace('.fxr','.ffxreslist')));
 assert.equal(hash(sourceRes),inv.Members.find(m=>m.Name===name.replace('.fxr','.ffxreslist')).Sha256.toLowerCase());
 const resfile=path.join(dir,out.replace('.fxr','.ffxreslist'));
 if(!fs.existsSync(resfile))fs.writeFileSync(resfile,sourceRes,{flag:'wx'});
 assert.deepEqual(sourceRes,fs.readFileSync(resfile));
 edits.push({id,target,sourceSha256:hash(orig),targetSha256:hash(bytes),resourceSha256:hash(sourceRes),delta,otherFieldsIdentical:true});
 console.log('PASS',id,target,orig.length,bytes.length,delta.length);
}
fs.writeFileSync(path.join(r,'fxr-delta.json'),JSON.stringify(edits,null,2));
