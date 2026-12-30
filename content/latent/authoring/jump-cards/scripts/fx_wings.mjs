
//   The originals never end by themselves and go out in one frame; here the wings fade as the jump comes down, and the light stops shedding near the top.
import fs from 'node:fs';import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js';import {ab} from './fxr_life.mjs'
const D=new URL('../inputs/wings/f',import.meta.url),nm=i=>String(i).padStart(9,'0')
const raw=i=>FXR.read(ab(fs.readFileSync(new URL(D.href+nm(i)+'.fxr'))),Game.EldenRing).toJSON(),res=i=>fs.readFileSync(new URL(D.href+nm(i)+'.ffxreslist'),'utf8').split(/\r?\n/).filter(Boolean)
export const T={wings:1.85,fade:[1.5,1.8],burst:.35,shed:.95,light:[1,1.4]}   // s: life and fade of the wings / the skill's opening burst (1.2) / its lasting glow (endless) / the light going out
const line=k=>({function:'Linear',loop:false,keyframes:k.map(([position,value])=>({position,value}))})
export const wings=(id=8974084)=>{
 const w=raw(1540940),l=raw(441060);let n=0,m=0,p=0
 const go=(x,f)=>{for(const c of x.configs||[])f(c);(x.nodes||[]).forEach(y=>go(y,f))}
 go(w.root,c=>{const a=c.appearance;if(a?.type!==10015)return;m++;c.particleAttributes.duration=T.wings;a.color1=line([[0,[1,1,1,0]],[.2,[1,1,1,1]],[T.fade[0],[1,1,1,1]],[T.fade[1],[1,1,1,0]]])})
 go(l.root,c=>{const a=c.appearance;if(!a)return
  if(a.type===609){p++;for(const k of ['diffuseMultiplier','specularMultiplier'])a[k]=line([[0,6.4],[.1,12.8],[T.light[0],12.8],[T.light[1],0]]);return}
  if(c.emitter?.type!==300)throw Error('emitter '+c.emitter?.type);n++;c.nodeAttributes.duration=c.nodeAttributes.duration<0?T.shed:T.burst})
 if(m!==1||p!==2||n!==16)throw Error(`wings ${m} lights ${p} emitters ${n}`)
 w.root.nodes.push(...l.root.nodes);w.id=id
 return [id,'10 熔炉百相之羽 展翼',w,[],[...new Set([...res(1540940),...res(441060)])]]}
