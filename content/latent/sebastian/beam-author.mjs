import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from '../../../tools/EldenNR-FxrAdapter/index.mjs';

const work='beam';
const sha=x=>crypto.createHash('sha256').update(fs.readFileSync(x)).digest('hex');
const read=p=>JSON.parse(fs.readFileSync(p,'utf8').replace(/^\uFEFF/,''));
const file=(id,ext='fxr')=>'f'+String(id).padStart(9,'0')+'.'+ext;
const map={v3:{fx:{},route:{}},v4:{fx:{},route:{centre:89121526}}};
const before=read('fxr/effects.json').half;
const report=[];
fs.mkdirSync(work+'/fxr',{recursive:true});
for(const id of [89121520,89121521,89121522,89121523,89121524,89121525]){
 const src='fxr/'+file(id),orig=await FXR.read(src);
 assert.deepEqual(JSON.parse(JSON.stringify(orig.toJSON())),before[id]);
 map.v3.fx[id]=orig.toJSON();
 if(id!==89121521)map.v4.fx[id]=orig.toJSON();
}
const main=map.v3.fx[89121521];
assert.equal(main.root.nodes.length,2);
assert.deepEqual(main.root.nodes[0].nodes.map(n=>n.configs[0].appearance.type),[608,609,605,603,604]);
assert.equal(main.root.nodes[0].nodes[2].configs[0].appearance.model,83060);
assert.deepEqual(main.root.nodes[1].nodes.map(n=>n.configs[0].appearance.type),[604,604]);
for(const n of main.root.nodes[1].nodes){
 const c=n.configs[0];assert(c.nodeAttributes.duration<0&&c.emitter.type===300&&c.emitter.totalEmissions===-1&&c.emitter.interval<.034);
}
const list=fs.readFileSync('fxr/'+file(89121521,'ffxreslist'),'ascii');
for(const id of [89121521,89121526]){
 const desired=structuredClone(main);
 desired.id=id;
 if(id===89121521)desired.root.nodes=desired.root.nodes.slice(1);
 const dest=work+'/fxr/'+file(id);
 await writeNightreignFXR(FXR.fromJSON(desired),dest);
 const fx=await FXR.read(dest),back=fx.toJSON(),bytes=fs.readFileSync(dest);
 assert.deepEqual(back,desired);assert.equal(bytes.readUInt32LE(4),0x50001);assert.equal(bytes.readInt32LE(12),id);
 if(id===89121526)assert.deepEqual({...back,id:89121521},main);
 else assert.deepEqual(back.root.nodes,[main.root.nodes[1]]);
 const res=fx.getResources(),refs=fx.getReferences();
 assert.equal(refs.sfx.length,0);
 const names=res.textures.map(t=>'s'+String(t.resource).padStart(5,'0')+'_'+t.type+'.tif').concat(res.models.map(m=>'s'+m+'.SIB'));
 const target=work+'/fxr/'+file(id,'ffxreslist');
 if(id===89121526)fs.copyFileSync('fxr/'+file(89121521,'ffxreslist'),target);
 else{
  const selected=list.split(/\r?\n/).filter(k=>names.includes(k));
  assert.deepEqual([...selected].sort(),names.slice().sort());assert.equal(res.models.length,0);
  fs.writeFileSync(target,selected.join('\r\n')+'\r\n','ascii');
 }
 for(const name of names)assert(fs.readFileSync(target,'ascii').split(/\r?\n/).includes(name));
 map.v4.fx[id]=back;
 report.push({id,source:main.id,sha256:sha(dest),listSha256:sha(target),resources:res,sourceBranches:id===89121521?[1]:[0,1],readback:'PASS'});
 console.log(id,names);
}
fs.writeFileSync(work+'/fxr/readback.json',JSON.stringify(report,null,2));
fs.writeFileSync(work+'/fxr/effects.json',JSON.stringify(map));

