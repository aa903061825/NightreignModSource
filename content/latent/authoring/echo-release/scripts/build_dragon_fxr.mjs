// 42652132 (the dragon of 龙王岩剑) -> 41003401: golden model s93280, in step with the echo's clip from its start (invisible for the first second), gone with it.
import fs from 'node:fs';import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js';
const ID=41003401,read=p=>{const b=fs.readFileSync(p);return FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength),Game.Nightreign)},need=(c,m)=>{if(!c)throw Error(m)};
const j=read('tmp/fxr/f042652132.fxr').toJSON(),n=j.root.nodes[0],c=n.configs[0],a=c.appearance;need(j.id===42652132&&a.type===10015&&a.model===97401&&a.anibnd===97401&&j.states.length===1,'source');
// clip times: the echo shows at 1.10 (2.10 - 1.00), its last hit is over at 2.93, it starts to fade at 3.03 (the event stops: External 0) and is gone at 3.33
const [IN,FULL,OUT,GONE]=[1.10,1.45,2.90,3.30];
j.id=ID;j.states=['External(0) >= 1 then 1','StateTime > 0.3 then terminate'];n.stateConfigMap=[0,0];
a.model=a.anibnd=93280;a.color1.keyframes=[[0,0],[IN,0],[FULL,1],[OUT,1],[GONE,0]].map(([position,x])=>({position,value:[1,1,1,x]}));c.nodeAttributes.duration=c.particleAttributes.duration=3.4;
const f=`sfx/fxr/f0${ID}`;fs.writeFileSync(f+'.fxr',Buffer.from(FXR.fromJSON(j).toArrayBuffer(Game.Nightreign)));
const L=['s93280.sib','s93280_skeleton.hkt','s00003_m.tif',...[0,1,2,3].map(i=>`s9328${i}_n.tif`),...[0,1,2].map(i=>`s9328${i}_a.tif`)];
const src=fs.readFileSync('tmp/fxr/f042652132.ffxreslist').toString('latin1').split('\r\n');console.log('native list tail',src.slice(-6),'has anim',src.filter(x=>/97401/.test(x)));
if(!src.includes('s97401.sib'))throw Error('list');const anim=src.filter(x=>/^s97401/.test(x)&&!/\.tif$/.test(x)).map(x=>x.replace('s97401','s93280'));
const list=[...new Set([...anim,...L.filter(x=>x.endsWith('.tif')),'s00001_a.tif'])];fs.writeFileSync(f+'.ffxreslist',Buffer.from(list.join('\r\n')+(src.at(-1)===''?'\r\n':''),'latin1'));
const r=read(f+'.fxr').toJSON();console.log(r.id,JSON.stringify(r.states),JSON.stringify(r.root.nodes[0].stateConfigMap),r.root.nodes[0].configs[0].appearance.model,JSON.stringify(r.root.nodes[0].configs[0].appearance.color1.keyframes),list);
