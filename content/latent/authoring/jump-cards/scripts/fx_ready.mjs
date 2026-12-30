
import fs from 'node:fs';import {read} from './fxr_life.mjs'
const D='inputs/ready/'
const SLOTS=[[8974181,89272701,'失乡 银星'],[8974184,89272715,'凌空 爪火'],[8974185,89272716,'凌空 铁火'],[8974191,89272717,'凌空 火星'],
 [8974192,89272721,'跃影 青焰'],[8974193,460861,'跃影 青痕'],[8974194,89272722,'跃影 重演'],[8974195,89272726,'踏碑 碎石'],[8974196,89272727,'踏碑 碑震']]
const LINGER=.3   // 青痕：原版拖 0.667 秒，斩完还横在面前；收到 0.3 秒
export const ready=()=>{const M=JSON.parse(fs.readFileSync(D+'manifest.json','utf8')).files,all=Array.isArray(M)?M:Object.values(M)
 return SLOTS.map(([id,from,name])=>{const m=all.find(x=>x.id===from);if(!m||m.children.length||m.sounds.length)throw Error('manifest '+from)
  const j=read(D+m.file).toJSON();if(from===460861){let n=0;const go=x=>{for(const c of x.configs||[])if(c.appearance?.type===10012){if(c.appearance.segmentDuration<=LINGER)throw Error('trail');c.appearance.segmentDuration=LINGER;n++}(x.nodes||[]).forEach(go)};go(j.root);if(n!==2)throw Error('trails '+n)}
  return [id,name,j,[],[...m.sourceResourceList]]})}
