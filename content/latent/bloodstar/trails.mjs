import fs from 'node:fs'
import assert from 'node:assert/strict'
import {FXR,Game} from '@cccode/fxr'
import {serializeNightreignFXR as write} from '../../../tools/EldenNR-FxrAdapter/index.mjs'
import {deps} from './deps.mjs'
const load=p=>JSON.parse(fs.readFileSync(p,'utf8').replace(/^\uFEFF/,''))
const read=b=>FXR.read(Uint8Array.from(b).buffer,Game.Nightreign)
const base=read(fs.readFileSync('impl/payload/f009795142.fxr')).toJSON()
const parent=base.root.nodes[0]
const clone=structuredClone
const src=load('raw/303091.json').root.nodes[0].nodes[0]
const lin=(...pairs)=>({function:'Linear',loop:false,keyframes:pairs.map(([position,value])=>({position,value}))})
function ribbon(width,length,gain,offset=[0,0,0],tint=[1,.044,.037]){
 let leaf=clone(src),c=leaf.configs[0],a=c.appearance
 c.nodeAttributes.delay=0;c.nodeAttributes.depthBias=0;c.nodeTransform.offset=offset
 c.nodeAudio=c.emissionAudio=null
 Object.assign(a,{width,widthMultiplier:1,segmentDuration:length,segmentInterval:1/60,concurrentSegments:Math.ceil(length*60)+2,segmentSubdivision:2,fadeOutTime:.065,color1:[...tint,1],color2:[1,1,1,1],color3:[1,1,1,1],rgbMultiplier:gain,alphaMultiplier:1.1})
 return leaf
}
function stamp(texture,step,width,duration,gain,color,scattered=false){
 const leaf=clone(parent.nodes[0]),c=leaf.configs[0],a=c.appearance
 c.emitter={type:301,threshold:step,totalEmissions:-1,maxConcurrent:96,unk_ds3_p1_1:1,unk_ds3_f1_1:1,unk_sdt_f1_1:0}
 c.particleAttributes.attachment=0;c.particleAttributes.duration=duration
 c.particleModifier.scaleX=1;c.particleModifier.speed=0
 if(scattered){
  c.emitterShape={type:403,radius:.074,emitInside:true,direction:1}
  c.directionSpread.angle=50;c.particleModifier.speed=.3;c.particleMovement.gravity=.32
 }
 Object.assign(a,{texture,width:lin([0,width],[duration*.5,width*.67],[duration,width*.16]),alphaMultiplier:1, color1:lin([0,[...color,1]],[duration*.45,[1,.015,.024,.63]],[duration,[.68,.002,.01,0]]),color2:[1,1,1,1],color3:[1,1,1,1],rgbMultiplier:gain})
 return leaf
}
const designs={
 T1:[ribbon(.172,.21,6.8)],
}
let out={}
const names=new Set(load('resources/library.json').resources.textures.map(t=>t.name))
for(let [k,leaves] of Object.entries(designs)){
 let j=clone(base);j.root.nodes[0].nodes.push(...leaves)
 const b=Buffer.from(write(FXR.fromJSON(j))),f=read(b)
 assert.deepEqual(Buffer.from(write(f)),b)
 assert.deepEqual(f.toJSON().root.nodes[0].nodes.slice(0,2),parent.nodes)
 const res=deps(f).map(n=>n.replace('.tpf','.tif'))
 for(let n of res)assert(names.has(n.split('.')[0]),n)
 const dest='trails/'+k
 fs.mkdirSync(dest,{recursive:true})
 fs.writeFileSync(dest+'/f009795142.fxr',b)
 fs.writeFileSync(dest+'/f009795142.ffxreslist',res.join('\r\n')+'\r\n')
 out[k]=f.toJSON();console.log(k,b.length,res)
}


