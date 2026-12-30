// Airflow behind the launched ally: three thin wind strands and one soft wake on the axis (parts of the approved wind-strand effect 41003022: native 642160 / 642162 nodes, texture 26041) turning slowly about the flight axis (Z).
// usage: node scripts/trail.mjs FXR_ID  -> impl/fxr/f<id>.fxr + .json, preview/data/trail.json
import fs from 'node:fs'
import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js'
process.chdir('.')
const D=JSON.parse(fs.readFileSync('inputs/f041003022.json','utf8')),ID=+process.argv[2]
const ab=b=>b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength),read=b=>FXR.read(ab(b),Game.Nightreign)
const TOP=D.root.nodes[0],RIB=TOP.nodes[0].nodes[0].nodes[0]
const INF=-0.03333333507180214
const plain=(offset=[0,0,0])=>{const n=structuredClone(TOP);n.nodes=[];n.configs[0].nodeTransform={type:35,offset,rotation:[0,0,0]};return n}
function ribbon({width,seg,alpha}){const n=structuredClone(RIB);n.nodes=[];const c=n.configs[0];c.nodeAttributes.duration=INF;c.particleAttributes.duration=INF;c.nodeMovement=null
 const a=c.appearance;a.width=width;a.segmentDuration=seg;a.concurrentSegments=Math.ceil(seg/.033)+2;a.fadeOutTime=seg*.6;a.color1={function:'Linear',loop:false,keyframes:[{position:0,value:[1,1,1,0]},{position:.12,value:[1,1,1,1]}]};a.speedU=-.4;a.alphaMultiplier=alpha;return n}
// r: metres off the axis, at: degrees round it, back: metres behind the waist
const STRANDS=[{r:.34,at:90,back:-.35,width:.2,seg:.42,alpha:1},{r:.44,at:215,back:-.1,width:.15,seg:.36,alpha:1},{r:.38,at:330,back:-.55,width:.13,seg:.32,alpha:.9},{r:0,at:0,back:-.7,width:.62,seg:.3,alpha:.42}],SPIN=170
const spin=plain();spin.configs[0].nodeMovement={type:34,angularSpeedX:0,angularSpeedMultiplierX:1,angularSpeedY:0,angularSpeedMultiplierY:1,angularSpeedZ:SPIN,angularSpeedMultiplierZ:1,unk_ds3_f1_0:0}
for(const s of STRANDS){const t=s.at*Math.PI/180,arm=plain([s.r*Math.cos(t),s.r*Math.sin(t),s.back]);arm.nodes=[ribbon(s)];spin.nodes.push(arm)}
const top=plain();top.nodes=[spin];const f=structuredClone(D);f.id=ID;f.root.nodes=[top]
const bin=Buffer.from(FXR.fromJSON(f).toArrayBuffer(Game.Nightreign)),name=`impl/fxr/f${String(ID).padStart(9,'0')}`;fs.writeFileSync(name+'.fxr',bin)
const back=read(bin).toJSON();fs.writeFileSync(name+'.json',JSON.stringify(back,null,1));fs.writeFileSync('preview/data/trail.json',JSON.stringify(back))
const near=(a,b)=>typeof a==='number'&&typeof b==='number'?Math.abs(a-b)<=1e-5*Math.max(1,Math.abs(a)):a&&b&&typeof a==='object'?Object.keys({...a,...b}).every(k=>near(a[k],b[k])):a===b
const tex=new Set();(function walk(n){for(const c of n.configs||[]){const a=c.appearance;if(a)for(const k of ['texture','normalMap'])if(a[k]>0)tex.add(a[k])}(n.nodes||[]).forEach(walk)})(back.root)
console.log(name,bin.length,'bytes; reads back the same:',near(f,back),'textures',[...tex].join())
