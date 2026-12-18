import fs from 'node:fs'
import assert from 'node:assert/strict'
import {createHash} from 'node:crypto'
import {FXR,Game} from '@cccode/fxr'
import {serializeNightreignFXR as write} from '../../../tools/EldenNR-FxrAdapter/index.mjs'
const json=f=>JSON.parse(fs.readFileSync(f,'utf8').replace(/^\uFEFF/,''))
const read=b=>FXR.read(Uint8Array.from(b).buffer,Game.Nightreign)
const sha=b=>createHash('sha256').update(b).digest('hex')
const src=json('fxr/manifest.json'),plan={fxrs:{star60:9795140,hit60:9795141,A:9795142},slots:[98650,98651,98652]},result=[],live={fxrs:{},...plan.fxrs}
const available=new Set()
for(const bank of ['commoneffects','commoneffects_dlc01','c0000']){
 for(const m of json('raw/'+bank+'.json').Members)available.add(m.Name.toLowerCase())
}
fs.mkdirSync('impl/payload',{recursive:true})
for(const [key,id] of Object.entries(plan.fxrs)){
 const item=src[key], bytes=fs.readFileSync('fxr/'+item.file)
 assert.equal(sha(bytes),item.sha256)
 const old=read(bytes);assert.equal(old.id,item.id)
 const j=old.toJSON();j.id=id
 const payload=Buffer.from(write(FXR.fromJSON(j))),check=read(payload)
 assert.equal(check.id,id);assert.deepEqual(check.toJSON(),j)
 const restore=check.toJSON();restore.id=item.id
 assert.deepEqual(Buffer.from(write(FXR.fromJSON(restore))),bytes)
 live.fxrs[id]=check.toJSON()
 const stem='f'+String(id).padStart(9,'0'),slot=plan.slots[result.length/2]
 for(const n of item.names)assert(available.has(n.replace(/\.tif$/,'.tpf').toLowerCase()),'absent '+n)
 let res=Buffer.from(item.names.map(x=>x.replace(/\.flver$/i,'.sib')).join('\r\n')+'\r\n')
 for(const [ext,buf,member,dir]of [['fxr',payload,slot,'effect'],['ffxreslist',res,slot+400000,'ResourceList']]){
  let name=stem+'.'+ext
  assert(!available.has(name))
  fs.writeFileSync('impl/payload/'+name,buf)
  result.push({key,id,member,dir,name,sha256:sha(buf)})
 }
}
fs.writeFileSync('impl/members.json',JSON.stringify(result,null,2))
console.log('Reversible header-only FXR remap + native ResourceLists',result.map(v=>[v.id,v.member]))

