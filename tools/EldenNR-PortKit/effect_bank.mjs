import fs from 'node:fs/promises';
import {FXR, ActionType} from '@cccode/fxr';
// tracersOut: endpoint words of each FXR's DynamicTracers (-2/-2 = base-to-tip trail; effect_bank.py blade-tip)
if (['--help','-h'].includes(process.argv[2])) {
  console.log('Usage: node effect_bank.mjs effects.json sounds.json [tracers.json]');
  process.exit(0);
}
const [input,output,tracersOut]=process.argv.slice(2);
const entries=JSON.parse((await fs.readFile(input,'utf8')).replace(/^\uFEFF/,'')).effects;
const sounds={};
const tracers={};
for(const [id,entry] of Object.entries(entries)){
 const effect=await FXR.read(entry.path);
 const seen=new Set(),ends=tracers[id]=[];
 (function walk(o){
  if(!o||typeof o!=='object'||seen.has(o))return;
  seen.add(o);
  if(o.type===ActionType.Tracer&&o.constructor?.name!=='Object'){const j=o.toJSON(),f=j.fields1??j.properties??j;ends.push(`${f.unk_ds3_f1_13}/${f.unk_ds3_f1_14}`);}
  for(const v of Object.values(o))if(v&&typeof v==='object')walk(v);
 })(effect.root);
 function visit(value){
  if(!value||typeof value!=='object')return;
  for(const [key,child]of Object.entries(value)){
   if((key==='nodeAudio'||key==='emissionAudio')&&child&&Number.isInteger(child.sound)&&child.sound>0){
    const owners=sounds[child.sound]??=[];
    if(!owners.includes(Number(id)))owners.push(Number(id));
   }
   visit(child);
  }
 }
 visit(effect.toJSON());
}
await fs.writeFile(output,JSON.stringify(sounds,null,2));
if(tracersOut)await fs.writeFile(tracersOut,JSON.stringify(tracers,null,2));
