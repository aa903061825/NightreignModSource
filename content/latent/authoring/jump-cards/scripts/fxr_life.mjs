// Lifetimes and state conditions of FXR files: node fxr_life.mjs a.fxr ...
import fs from 'node:fs';import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js'
export const ab=b=>b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength)
export const read=f=>FXR.read(ab(fs.readFileSync(f)),Game.Nightreign)
// largest value a property can take (keyframes, random modifiers)
export const top=p=>{if(p==null)return 0;if(typeof p==='number')return p;const m=(p.modifiers||[]).reduce((s,q)=>s+Math.max(0,Number(q.max??0),Number(q.maxA??0)),0);if(p.keyframes)return Math.max(...p.keyframes.map(k=>Number(k.value)))+m;return Number(p.value??0)+m}
export function leaves(node,t0=0,path='',out=[]){const c=node.configs?.[0]??{},a=c.nodeAttributes??{},d=top(a.delay),dur=a.duration==null?-1:top(a.duration),p=c.particleAttributes?top(c.particleAttributes.duration):null,em=c.emitter?.type
 const inf=dur<0;const own=(inf?0:dur)+(p>0?p:0)
 out.push({path:path||'root',type:c.type,app:c.appearance?.type,em,delay:+(t0+d).toFixed(3),dur:+dur.toFixed(3),life:p==null?null:+p.toFixed(3),end:+(t0+d+own).toFixed(3),inf,sound:c.nodeAudio?.sound??null})
 ;(node.nodes||[]).forEach((n,i)=>leaves(n,t0+d,path+'/'+i,out));return out}
if(process.argv[1].endsWith('fxr_life.mjs'))for(const f of process.argv.slice(2)){const x=read(f),j=x.toJSON(),L=leaves(j.root);console.log(f.split(/[\\/]/).pop(),'id',j.id,'states',JSON.stringify(j.states),'preroll',j.root?.unk10500?.initialSimulationTime,'max end',Math.max(...L.map(l=>l.end)));for(const l of L)if(l.app)console.log('  ',l.path,'app',l.app,'em',l.em,'delay',l.delay,'node',l.dur,'life',l.life,'end',l.end,l.em===399&&l.dur>=0&&l.dur<l.life?'ONE-TIME SHORT NODE':'',l.sound??'')}
