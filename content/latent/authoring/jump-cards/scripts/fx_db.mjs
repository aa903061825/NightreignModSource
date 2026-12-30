
//   出 data/fx-db.json：params.py 按里面的名字填子弹和外观行，ids.py 按 ids 把编号算进容器
import fs from 'node:fs';import {read} from './fxr_life.mjs'
const D='inputs/dane/',O='data/fx-db.json'
const SLOTS=[[8974186,'palm','palm','丹恩 手上的发劲光'],[8974187,'blast','blast','丹恩 气浪 4 米'],[8974188,'foot','foot','丹恩 脚上的发劲光'],
 [8974189,'field','field7','神鸟 场地 7 米'],[8974190,'field_big','field10','神鸟 场地 10 米']]
const BLAST=451101   // 发劲蓄满那一下的声音，原版写在动作里（a188_040000 2.3 秒）；cs_main 常驻
const audio=j=>{const L=[];const go=x=>{for(const c of x.configs||[])if(c.nodeAudio?.sound>0)L.push(c.nodeAudio);(x.nodes||[]).forEach(go)};go(j.root);return L}
export const db=()=>{const M=JSON.parse(fs.readFileSync(D+'manifest.json','utf8')),out={ids:[]}
 const r=SLOTS.map(([id,key,file,name])=>{const m=M[file],j=read(D+m.file).toJSON(),a=audio(j)
  if(JSON.stringify(a.map(x=>x.sound))!==JSON.stringify(m.sounds))throw Error('sounds of '+file)
  if(key==='blast'){const n=j.root.nodes.find(x=>x.type===2200);if(a.length||n.configs[0].nodeAudio)throw Error('blast already has a sound');n.configs[0].nodeAudio={type:75,sound:BLAST,unk_ds3_f1_1:1,unk_ds3_f1_2:true}}
  out[key]=id;out.ids.push(id);return [id,name,j,[],[...m.textures.map(t=>t+'.tif')]]})
 fs.writeFileSync(O,JSON.stringify(out,null,1)+'\n');return r}
