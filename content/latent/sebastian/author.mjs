import fs from 'node:fs';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from '../../../tools/EldenNR-FxrAdapter/index.mjs';
import assert from 'node:assert/strict';
import crypto from 'node:crypto';
const hash=p=>crypto.createHash('sha256').update(fs.readFileSync(p)).digest('hex');
const file=(n,dir,ext='fxr')=>dir+'/f'+String(n).padStart(9,'0')+'.'+ext;
const ids=[461320,461321,461322,461323,649600,649601];
const data={current:{},half:{},map:{}},evidence=[];
fs.mkdirSync('fxr',{recursive:true});
for(const [i,id] of ids.entries()){
 const to=89121520+i, src=file(id,'source'), dst=file(to,'fxr'), fx=await FXR.read(src), orig=fx.toJSON();
 assert.equal(orig.id,id);
 const obj=structuredClone(orig),edits=[];
 obj.id=to;
 function visit(o,p=[]){
  if(!o||typeof o!=='object')return;
  if(p.at(-1)==='appearance'){
   const fields=o.type===609?['diffuseMultiplier','specularMultiplier']:[2,6].includes(o.blendMode)?['alphaMultiplier']:[0,4,7].includes(o.blendMode)?['rgbMultiplier']:null;
   assert(fields,String(o.type));
   for(const key of fields){
    const before=structuredClone(o[key]);
    if(typeof before==='number')o[key]=Math.fround(before*.5);
    else {
     assert.equal(before.function,'Linear'); assert(!before.modifiers?.length);
     for(const k of o[key].keyframes)k.value=Math.fround(k.value*.5);
    }
    edits.push({path:p.join('.'),type:o.type,blend:o.blendMode,key,before,after:o[key]});
   }
  }
  for(const [k,v] of Object.entries(o))visit(v,[...p,k]);
 }
 visit(obj.root,['root']);
 await writeNightreignFXR(FXR.fromJSON(obj),dst);
 const back=await FXR.read(dst),raw=fs.readFileSync(dst);
 assert.deepEqual(back.toJSON(),obj);
 assert.equal(raw.readUInt32LE(4),0x50001); assert.equal(raw.readInt32LE(12),to);
 assert.deepEqual(back.getReferences(),fx.getReferences());assert.deepEqual(back.getResources(),fx.getResources());
 const list=file(to,'fxr','ffxreslist');
 fs.copyFileSync(file(id,'source','ffxreslist'),list);
 data.current[id]=orig;data.half[to]=back.toJSON();data.map[id]=to;
 evidence.push({id,to,status:'PASS',sourceSha:hash(src),sha:hash(dst),listSha:hash(list),resources:fx.getResources(),references:fx.getReferences(),edits});
 console.log(id,to,edits.length);
}
fs.writeFileSync('fxr/effects.json',JSON.stringify(data));
fs.writeFileSync('fxr/readback.json',JSON.stringify(evidence,null,2));

