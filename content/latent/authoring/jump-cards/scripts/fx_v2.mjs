
import fs from 'node:fs';import {read} from './fxr_life.mjs'
const S='inputs/storm/',J=f=>JSON.parse(fs.readFileSync(f,'utf8'))
const list=f=>{const m=J(S+f);return Array.isArray(m)?m:Object.values(m).find(v=>Array.isArray(v)&&v.length>5)},SM=[...list('manifest-r2.json'),...list('manifest-r3.json')],tif=f=>f.replace('.tpf','.tif')
const storm=(id,name,f)=>{const m=SM.find(x=>x.file===f);if(!m)throw Error(f);const r=m.resources;return [id,name,read(S+f).toJSON(),m.sources.map(s=>s.id),[...(r.textures||[]).map(t=>tif(t.file)),...(r.models||[]).map(t=>t.file.replace('.flver','.sib'))]]}
export const v2=()=>[
 storm(8974093,'02 起风','storm_a_init_r2.fxr'),storm(8974094,'02 旋风双环','storm_a_midst_r2.fxr'),storm(8974095,'02 收风','storm_a_finish_r2.fxr'),storm(8974096,'02 扛住一击','storm_b_hit_r2.fxr'),
 storm(8974097,'14 石屑锁身','garg_a_init_r3.fxr'),storm(8974098,'14 贴身石屑','garg_a_midst_r3.fxr'),storm(8974099,'14 石壳剥落','garg_a_finish_r3.fxr'),storm(8974100,'14 蹬碎脚下','garg_a_rebound_r3.fxr')]
