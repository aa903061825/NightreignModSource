import fs from 'node:fs';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {FXR,Game} from '@cccode/fxr';
import {serializeNightreignFXR as write} from '../../../tools/EldenNR-FxrAdapter/index.mjs';
import {deps} from './deps.mjs';
const src=i=>'raw/f'+String(i).padStart(9,'0')+'.fxr';
const read=b=>FXR.read(Uint8Array.from(b).buffer,b[4]?Game.Nightreign:Game.EldenRing);
const orig=i=>read(fs.readFileSync(src(i)));
const sha=b=>createHash('sha256').update(b).digest('hex');
let manifests={},all={};
fs.mkdirSync('fxr',{recursive:true});
const dir='fxr/', provisional=process.argv[2]?JSON.parse(fs.readFileSync(process.argv[2])):{};
function emit(key,id,j,donors,extra={}){
 j.id=provisional[key]??id;
 assert(![98969119,98969120].includes(j.id)&&!all[j.id])
 let f=FXR.fromJSON(j),b=write(f),r=read(b);assert.equal(r.id,j.id);assert.deepEqual(Buffer.from(write(r)),Buffer.from(b));
 let file='f'+String(j.id).padStart(9,'0')
 fs.writeFileSync(dir+file+'.fxr',b)
 let names=deps(r).map(n=>n.replace('.tpf','.tif'));
 if(key.startsWith('star'))names.push(...['s88307'].flatMap(n=>modelTex[n]||[]))
 if(key.startsWith('hit'))names.push(...modelTex.s84005)
 names=[...new Set(names)].sort();
 fs.writeFileSync(dir+file+'.ffxreslist',names.join('\r\n')+'\r\n');
 let js=all[r.id]=r.toJSON()
 let check=n=>{for(let c of n.configs||[]){let d=c.nodeAttributes?.duration,p=c.particleAttributes?.duration;
  if(c.appearance&&c.emitter?.type===399&&typeof d==='number'&&d>=0&&typeof p==='number'&& (p<0||d+1e-6<p))throw Error(key+' short one shot '+d+'/'+p)}
  for (let t of n.nodes||[])check(t)}
 check(js.root)
 manifests[key]={file:file+'.fxr',id:r.id,donors,sha256:sha(b),names,...extra}
 return js
}
let modelTex={s84005:['s84005_a.tif','s84005_n.tif','s00003_m.tif']};
if(fs.existsSync('resources/resources.json'))for(let m of JSON.parse(fs.readFileSync('resources/resources.json','utf8').replace(/^\uFEFF/,'' )).models){
 if(m.name==='s88307')modelTex[m.name]=m.materials.flatMap(a=>a.data.Samplers.map(s=>s.Path).filter(Boolean)).map(x=>x.split(/[\\/]/).at(-1));
}
function scaled(i,s){
 let f=orig(i),j=structuredClone(f.toJSON());f.root.scale(s);
 // CCCode's default also changes trail lifetime and distance emission density.
 function undo(a,b){for(let k in a){
  if(['segmentDuration','threshold','depthBias'].includes(k))b[k]=a[k];
  else if(a[k]&&typeof a[k]==='object')undo(a[k],b[k]);
 }}
 let x=f.toJSON();undo(j,x);return x;
}
let sizes={};
for(let [i,key] of [[98969119,'star'],[98969120,'hit']]){
 all[i]=orig(i).toJSON();sizes[key+'100']=i;
 for(let p of [60]){
  let x=scaled(i,p/100),k=key+p;
  let j=emit(k,8800000+p*10+(i-98969119),x,[i],{scale:p/100});
  sizes[k]=j.id;let fields=new Set();
  function diff(a,b,path=''){
   if(a&&typeof a==='object'){for(let t in a)diff(a[t],b[t],path+'.'+t);return}
   if(a!==b&&path!=='.id'){
    let field=path.split('.').filter(k=>k&&!/^\d+$/.test(k)&&!['modifiers','keyframes','value','min','max','components'].includes(k)).at(-1)
    fields.add(field)
    assert(!/color|duration|delay|time|interval|rotation|texture|multiplier|emissions|threshold|angle|rate|seed|\.states/i.test(path),path)
   }
  }
  diff(all[i],j);manifests[k].changed=[...fields];console.log(k,...fields)
 }
}
function tint(v,col){
 if(Array.isArray(v)){const lum=Math.max(...v.slice(0,3));return [...col.map(x=>x*lum),v[3]]}
 if(v.keyframes)for(let k of v.keyframes)k.value=tint(k.value,col);
 else if(v.value)v.value=tint(v.value,col);
 return v
}
function layer(i,scale,gain,opts={}){
 const x=scaled(i,scale),col=opts.col||[1,.032,.055];
 function edit(n){
  n.nodes=n.nodes?.filter(t=>t.type!==2001&&!t.configs?.some(c=>c.appearance?.type===609||c.appearance?.rgbMultiplier===0||opts.omit?.includes(c.appearance?.type)||(!c.appearance&&!t.nodes?.length)))
  for(let c of n.configs||[]){
   c.nodeAudio=null;c.emissionAudio=null;
   if(c.nodeAttributes)c.nodeAttributes.duration=-1/30;
   if(c.emitter?.type===300){c.emitter.totalEmissions=-1;if(opts.interval)c.emitter.interval=opts.interval}
   let a=c.appearance;if(!a)continue
   if(c.directionSpread?.angle===0)c.directionSpread.unk_er_f1_0=false;
   if(a.color1)a.color1=tint(a.color1,a.type===602||a.type===600?[1,.11,.075]:col)
   if(typeof a.rgbMultiplier==='number')a.rgbMultiplier=Math.min(18,a.rgbMultiplier*gain)
   if(a.type===10012){a.rgbMultiplier=opts.trail??1.5;a.segmentDuration=.085;a.fadeOutTime=.08}
   if(opts.attach&&c.particleAttributes)c.particleAttributes.attachment=3;
   if(i===524133){if(c.particleMovement)c.particleMovement.gravity=.32;c.particleModifier.speed=.16;c.directionSpread.angle=25;if(a.type===603)a.blendMode=2}
   if(i===303001&&a.type===602)c.particleMovement.gravity=-.15;
   if(opts.lift&&c.emitterShape)c.emitterShape.direction=1;
   if(opts.speed&&c.particleModifier)c.particleModifier.speed=opts.speed;
   if(opts.depth&&c.emitterShape?.type===404)c.emitterShape.sizeZ=opts.depth;
  }
  for(let t of n.nodes||[])edit(t)
 }
 edit(x.root);return x.root.nodes;
}
let choices={}
function choice(key,name,anchors,...specs){
 let j=orig(specs[0][0]).toJSON();j.root.nodes=specs.flatMap(a=>layer(...a))
 j.root.unk10500.initialSimulationTime=0;j.states=['External(0) >= 1 then terminate'];j.root.termination={type:700}
 let out=emit(key,8801000+key.charCodeAt(0)-64,j,specs.map(a=>a[0]),{name,anchors});
 choices[key]={id:out.id,name,anchors};
}
// Character dummies 1/2 and weapon-local 100/110/130. Each red layer is independent of the engine enchant shader.
choice('A','双掌流光',[1,2],[302213,1,.85])
fs.writeFileSync('fxr/manifest.json',JSON.stringify(manifests,null,2))



