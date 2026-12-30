// 06／11 的成品：直接用 inputs/picks 的文件，资源表取自它们的原版来源（out/manifest.json 的 sources，加 data/fx-picks.json 的 extra）。
// data/fx-picks.json = {"full":"a|b|c","extra":{"8974086":[id,...]}}
import fs from 'node:fs';import {read} from './fxr_life.mjs'
const B='inputs/picks/';const NAME={8974086:'11 第一段 5 米',8974087:'11 第二段 8 米',8974088:'11 蓄满',8974089:'06 散开＋暗红',8974090:'06 上窜',8974091:'06 高处聚拢'}
export function picked(){const p=JSON.parse(fs.readFileSync('data/fx-picks.json','utf8')),man=JSON.parse(fs.readFileSync(B+'manifest.json','utf8')).files
 return Object.entries(NAME).map(([id,name])=>{id=+id;const f=id===8974088?`f008974088_${p.full}.fxr`:`f00${id}.fxr`,m=man.find(x=>x.file===f);if(!m||m.id!==id)throw Error('manifest '+f)
  return [id,name,read(B+f).toJSON(),[...new Set([...m.sources.map(s=>s.id),...(p.extra?.[id]??[])])]]})}
