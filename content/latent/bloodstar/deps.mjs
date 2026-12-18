import fs from 'node:fs';
import {FXR,Game,ActionData} from '@cccode/fxr';
export function deps(f){
 const set=new Set()
 for(let a of f.root.walkActions(true)){
  for(const [k,d] of Object.entries(ActionData[a.type]?.props??{})){
   if(!d||typeof d!=='object'||!('resource' in d))continue
   let v=typeof a[k]==='number'?a[k]:a[k]?.value;
   if(v>0){
    if(d.resource===0)set.add('s'+String(v).padStart(5,'0')+'_'+d.textureType+'.tpf')
    else if(d.resource===1)set.add('s'+String(v).padStart(5,'0')+'.flver')
   }
  }
 }
 return [...set].sort()
}
if(process.argv[1].endsWith('deps.mjs')){
 const all={};
 for(const id of process.argv.slice(2)){
  let f=FXR.fromJSON(JSON.parse(fs.readFileSync('raw/'+id+'.json')))
  all[id]=deps(f);console.log(id,all[id].join(' '))
 }
 fs.writeFileSync('raw/deps.json',JSON.stringify(all))
}
