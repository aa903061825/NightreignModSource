// The charge has reached what it takes to throw (LeastMs = .75 s into the charge): the airflow at the mouth (scripts/gather.mjs) with something added from that moment on. Seen from behind the head hides the mouth, so each look reaches past the head.
//   1 气浪  a ring of air and eight streaks burst from the muzzle, then a thin ring keeps turning round it
//   2 金光  a star flashes at the mouth and lights the head, and from then on golden strands go in with the white ones
//   3 漩涡  the air closes into a dense fast whirl round the head and stays so
// Layers from the game's own effects: star 645250 .2.1, glow 530365 .1.1.0, light 450441 .0.1, wind ribbon 41003022. usage: node scripts/cue.mjs  -> tmp/cue/f41003041-N.fxr + .json, preview/data/gather-N.json
import fs from 'node:fs'
import {FXR,Game} from '../../../../../tools/deps/CCCode-FXR/dist/fxr.js'
process.chdir('.')
const BASE=JSON.parse(fs.readFileSync('tmp/cue/f041003041-before.json','utf8')),LIB=JSON.parse(fs.readFileSync('inputs/fxrs.json','utf8')),D=JSON.parse(fs.readFileSync('inputs/f041003022.json','utf8'))
const at=(f,p)=>structuredClone(p.reduce((n,i)=>n.nodes[i],f.root)),TOP=at(D,[0]),RIB=at(D,[0,0,0,0]),INF=-0.03333333507180214,CUE=.75
const ab=b=>b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength)
const keys=(...k)=>({function:'Linear',loop:false,keyframes:k.map(([position,value])=>({position,value}))})
const plain=(offset=[0,0,0],rotation=[0,0,0],nodes=[])=>{const n=structuredClone(TOP);n.nodes=nodes;n.configs[0].nodeTransform={type:35,offset,rotation};return n}
const spin=(n,z)=>{n.configs[0].nodeMovement={type:34,angularSpeedX:0,angularSpeedMultiplierX:1,angularSpeedY:0,angularSpeedMultiplierY:1,angularSpeedZ:z,angularSpeedMultiplierZ:1,unk_ds3_f1_0:0};return n}
const move=(n,k)=>{n.configs[0].nodeMovement={type:15,translation:k,unkAlignWithMotion:0};return n}
// a wind ribbon that begins at the cue; life: seconds, or for as long as the effect is held
function ribbon({width,seg,alpha,life=INF,tint=[1,1,1],late=0}){const n=structuredClone(RIB);n.nodes=[];const c=n.configs[0];c.nodeAttributes.delay=CUE+late;c.nodeAttributes.duration=life;c.particleAttributes.duration=life;c.nodeMovement=null;c.nodeTransform.offset=[0,0,0];c.nodeTransform.rotation=[0,0,0]
 const a=c.appearance;a.width=width;a.segmentDuration=seg;a.concurrentSegments=Math.ceil(seg/.033)+2;a.fadeOutTime=seg*.6;a.color1=life>0?keys([0,[...tint,0]],[life*.15,[...tint,1]],[life*.6,[...tint,1]],[life,[...tint,0]]):keys([0,[...tint,0]],[.06,[...tint,1]]);a.speedU=-.4;a.alphaMultiplier=alpha;return n}
// a picture that faces the camera, once, at the cue. size, light: keys over its life
function flash(src,{texture,life,size,color,rgb,late=0}){const n=structuredClone(src);n.nodes=[];const c=n.configs[0],a=c.appearance;c.nodeAttributes.delay=CUE+late;c.nodeAttributes.duration=life;c.nodeAttributes.attachment=1;c.particleAttributes={type:129,duration:life,attachment:1};c.emitter={type:399};c.emitterShape={type:400,direction:0};c.directionSpread={type:500}
 c.particleModifier={type:131,speed:0,scaleX:1,scaleY:1,scaleZ:1,color:[1,1,1,1],uniformScale:true};a.texture=texture;a.width=size;a.height=size;a.uniformScale=true;a.color1=color;a.color2=[1,1,1,1];a.color3=[1,1,1,1];a.rgbMultiplier=rgb;a.alphaMultiplier=1;a.angularSpeedZ=0;a.rotationZ=0;a.orientation=1;a.blendMode=4;return n}
const STAR=at(LIB[645250],[2,1]),GLOW=at(LIB[530365],[1,1,0]),LAMP=at(LIB[450441],[0,1])
function lamp(color,life,power,radius){const n=structuredClone(LAMP);n.nodes=[];const c=n.configs[0],a=c.appearance;c.nodeAttributes.delay=CUE;c.nodeAttributes.duration=life;c.particleAttributes.duration=life;a.diffuseColor=a.specularColor=[...color,1];a.radius=radius;a.diffuseMultiplier=a.specularMultiplier=keys([0,power*.5],[.067,power],[life,0]);a.volumeDensity=0;return n}
const GOLD=[1,.6,.24],PALE=[1,.93,.72]
const CUES={
 1(){const out=[];                                                            // the ring that runs outwards, and the streaks with it
  out.push(flash(STAR,{texture:10041,life:.42,size:keys([0,.8],[.08,2.6],[.2,4.1],[.42,5]),color:keys([0,[.92,.96,1,1]],[.14,[.92,.96,1,.9]],[.42,[.92,.96,1,0]]),rgb:5}));
  out.push(flash(STAR,{texture:10041,life:.36,late:.07,size:keys([0,.6],[.08,1.9],[.2,2.9],[.36,3.5]),color:keys([0,[.92,.96,1,.7]],[.36,[.92,.96,1,0]]),rgb:3.5}));
  for(let i=0;i<8;i++){const a=i*45+(i%2?9:-7),far=[1.5,1.15][i%2];out.push(plain([0,0,.1],[0,0,a],[move(ribbon({width:[.15,.1][i%2],seg:.13,alpha:1,life:.34}),keys([0,[.45,0,0]],[.07,[.45+far*.55,0,0]],[.18,[.45+far*.9,0,0]],[.34,[.45+far,0,0]]))]))}
  for(const [a,w] of [[0,.2],[120,.15],[240,.17]])out.push(spin(plain([0,0,.1],[0,0,a],[(n=>{n.configs[0].nodeTransform.offset=[1.15,0,0];return n})(ribbon({width:w,seg:.3,alpha:1,late:.15}))]),430));return out},
 2(){const out=[lamp(GOLD,.5,9,7)];                                          // flash, glow, then gold in the stream
  out.push(flash(STAR,{texture:10030,life:.4,size:keys([0,3],[.067,8],[.4,4]),color:keys([0,[...PALE,1]],[.2,[...GOLD,1]],[.4,[...GOLD,0]]),rgb:1.6}));
  out.push(flash(GLOW,{texture:10020,life:.5,size:keys([0,2],[.067,4.6],[.5,2.6]),color:keys([0,[...PALE,1]],[.5,[...GOLD,0]]),rgb:1.1}));
  {const n=flash(GLOW,{texture:10020,life:INF,size:keys([0,2.4],[.3,4.4]),color:keys([0,[...GOLD,0]],[.25,[...GOLD,1]]),rgb:4});out.push(n)}   // stays lit until the ally is out
  const LIFE=.45;for(let i=0;i<8;i++){const R=1.7,open=[62,48,74,38][i%4],n=ribbon({width:[.24,.17][i%2],seg:.3,alpha:1,tint:GOLD,late:.05*i}),c=n.configs[0],v=R/LIFE;c.nodeTransform.offset=[0,0,R];c.nodeTransform.rotation=[0,180,0];c.emitter={type:300,interval:.3,perEmission:1,totalEmissions:-1,maxConcurrent:-1,unk_ds3_f1_1:1};c.emitterShape={type:400,direction:0};c.particleAttributes={type:129,duration:LIFE,attachment:1};c.particleModifier.speed=v*.4;c.particleMovement={type:55,gravity:0,acceleration:1.2*v/LIFE,accelerationMultiplier:1,unk_ds3_f1_0:0,unk_ds3_f1_1:0};c.appearance.color1=keys([0,[...GOLD,0]],[.08,[...GOLD,1]],[LIFE,[...GOLD,1]]);c.appearance.rgbMultiplier=1.3;out.push(spin(plain([0,0,0],[0,0,i*45],[plain([0,0,0],[open,0,0],[n])]),210))}return out},
 3(){const out=[];                                                            // from far out to close round the head in a fifth of a second, then round and round
  for(const [a,r,z,w,al] of [[0,1.2,.25,.26,1],[120,1.05,0,.2,1],[240,1.3,-.2,.24,1],[60,.95,.45,.15,1],[180,1.45,-.4,.18,1],[300,1.1,.1,.15,1]]){const n=move(ribbon({width:w,seg:.42,alpha:al}),keys([0,[r+.9,0,0]],[.2,[r,0,0]],[1.2,[r*.85,0,0]]));out.push(spin(plain([0,0,z],[0,0,a],[n]),430+14*(a/60)))}
  out.push(flash(STAR,{texture:10041,life:.3,size:keys([0,5.4],[.18,2.8],[.32,2.3]),color:keys([0,[.92,.96,1,.3]],[.14,[.92,.96,1,1]],[.32,[.92,.96,1,0]]),rgb:4.5}));return out}}
const near=(a,b,p='')=>typeof a==='number'&&typeof b==='number'?Math.abs(a-b)<=1e-5*Math.max(1,Math.abs(a)):a&&b&&typeof a==='object'?Object.keys({...a,...b}).every(k=>near(a[k],b[k],p+'.'+k)):a===b||(console.log('differs',p,JSON.stringify(a),JSON.stringify(b)),false)
for(const k of [1,2,3]){const f=structuredClone(BASE);f.root.nodes[0].nodes.push(...CUES[k]());const bin=Buffer.from(FXR.fromJSON(f).toArrayBuffer(Game.Nightreign));fs.writeFileSync(`tmp/cue/f041003041-${k}.fxr`,bin)
 const back=FXR.read(ab(bin),Game.Nightreign).toJSON();fs.writeFileSync(`tmp/cue/f041003041-${k}.json`,JSON.stringify(back,null,1));fs.writeFileSync(`preview/data/gather-${k}.json`,JSON.stringify(back))
 const tex=new Set();(function w(n){for(const c of n.configs||[])for(const q of ['texture','normalMap'])if(c.appearance?.[q]>0)tex.add(c.appearance[q]);(n.nodes||[]).forEach(w)})(back.root)
 console.log(k,bin.length,'bytes; reads back the same:',near(f,back),'textures',[...tex].join())}
