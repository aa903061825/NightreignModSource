// Air drawn into the beast's mouth while it charges the launch: the ribbons of the airflow behind the ally (scripts/trail.mjs, texture 26041) sent inwards. The Z axis points out of the mouth.
//   strands  start on a cone in front of the jaws and curl into them; one set from the first moment, more of them as the charge fills (1.2 s)
//   ring     two threads round the muzzle, closing in as it fills
// usage: node scripts/gather.mjs FXR_ID  -> impl/fxr/f<id>.fxr + .json, preview/data/gather.json
import fs from 'node:fs'
import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js'
process.chdir('.')
const D=JSON.parse(fs.readFileSync('inputs/f041003022.json','utf8')),ID=+process.argv[2]
const ab=b=>b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength),read=b=>FXR.read(ab(b),Game.Nightreign),TOP=D.root.nodes[0],RIB=TOP.nodes[0].nodes[0].nodes[0],INF=-0.03333333507180214,FULL=1.2
const keys=(...k)=>({function:'Linear',loop:false,keyframes:k.map(([position,value])=>({position,value}))})
const plain=(offset=[0,0,0],rotation=[0,0,0])=>{const n=structuredClone(TOP);n.nodes=[];n.configs[0].nodeTransform={type:35,offset,rotation};return n}
const spin=(n,z)=>{n.configs[0].nodeMovement={type:34,angularSpeedX:0,angularSpeedMultiplierX:1,angularSpeedY:0,angularSpeedMultiplierY:1,angularSpeedZ:z,angularSpeedMultiplierZ:1,unk_ds3_f1_0:0};return n}
function ribbon({width,seg,alpha}){const n=structuredClone(RIB);n.nodes=[];const c=n.configs[0];c.nodeAttributes.duration=INF;c.particleAttributes.duration=INF;c.nodeMovement=null;const a=c.appearance;a.width=width;a.segmentDuration=seg;a.concurrentSegments=Math.ceil(seg/.033)+2;a.fadeOutTime=seg*.6;a.color1=keys([0,[1,1,1,0]],[.12,[1,1,1,1]]);a.speedU=-.4;a.alphaMultiplier=alpha;return n}
// one strand: born R metres out along the arm, slow at first, in the mouth after LIFE seconds; again every EVERY seconds
const LIFE=.7
function strand({R,every,delay,width,alpha}){const n=ribbon({width,seg:.42,alpha}),c=n.configs[0],v=R/LIFE;c.nodeTransform.offset=[0,0,R];c.nodeTransform.rotation=[0,180,0];c.nodeAttributes.delay=delay
 c.emitter={type:300,interval:every,perEmission:1,totalEmissions:-1,maxConcurrent:-1,unk_ds3_f1_1:1};c.emitterShape={type:400,direction:0};c.particleAttributes={type:129,duration:LIFE,attachment:1}
 c.particleModifier.speed=v*.4;c.particleMovement={type:55,gravity:0,acceleration:1.2*v/LIFE,accelerationMultiplier:1,unk_ds3_f1_0:0,unk_ds3_f1_1:0};c.appearance.color1=keys([0,[1,1,1,0]],[LIFE*.22,[1,1,1,1]],[LIFE,[1,1,1,1]]);return n}
// at: degrees round the muzzle, open: degrees off its axis, R: metres
const ARMS=[{at:20,open:62,R:1.35,delay:0},{at:200,open:50,R:1.5,delay:.18},{at:110,open:70,R:1.25,delay:.36},{at:290,open:40,R:1.55,delay:.5},{at:65,open:35,R:1.45,delay:.66},{at:245,open:72,R:1.2,delay:.8},{at:155,open:56,R:1.4,delay:.92},{at:335,open:60,R:1.35,delay:1.04},{at:130,open:28,R:1.6,delay:.58},{at:310,open:78,R:1.15,delay:.74}]
const cone=spin(plain(),210);ARMS.forEach((a,i)=>{const hub=plain([0,0,0],[0,0,a.at]),arm=plain([0,0,0],[a.open,0,0]);arm.nodes=[strand({...a,every:.4+.04*(i%3),width:[.17,.13,.1][i%3],alpha:[.9,1,.8][i%3]})];hub.nodes=[arm];cone.nodes.push(hub)})
const ring=spin(plain([0,0,.2]),480);for(const [at,w] of [[0,.12],[180,.09]]){const hub=plain([0,0,0],[0,0,at]),n=ribbon({width:w,seg:.4,alpha:.95}),c=n.configs[0],from=.35;c.nodeAttributes.delay=from;c.nodeTransform.offset=[.95,0,0]
 c.nodeMovement={type:15,translation:keys([0,[0,0,0]],[FULL-from,[-.4,0,0]]),unkAlignWithMotion:0};hub.nodes=[n];ring.nodes.push(hub)}
const top=plain();top.nodes=[cone,ring];const f=structuredClone(D);f.id=ID;f.root.nodes=[top]
const bin=Buffer.from(FXR.fromJSON(f).toArrayBuffer(Game.Nightreign)),name=`impl/fxr/f${String(ID).padStart(9,'0')}`;fs.writeFileSync(name+'.fxr',bin)
const back=read(bin).toJSON();fs.writeFileSync(name+'.json',JSON.stringify(back,null,1));fs.writeFileSync('preview/data/gather.json',JSON.stringify(back))
const near=(a,b,p='')=>typeof a==='number'&&typeof b==='number'?Math.abs(a-b)<=1e-5*Math.max(1,Math.abs(a)):a&&b&&typeof a==='object'?Object.keys({...a,...b}).every(k=>near(a[k],b[k],p+'.'+k)):a===b||(console.log('differs',p,JSON.stringify(a),JSON.stringify(b)),false)
const tex=new Set();(function walk(n){for(const c of n.configs||[]){const a=c.appearance;if(a)for(const k of ['texture','normalMap'])if(a[k]>0)tex.add(a[k])}(n.nodes||[]).forEach(walk)})(back.root)
console.log(name,bin.length,'bytes; reads back the same:',near(f,back),'textures',[...tex].join())
