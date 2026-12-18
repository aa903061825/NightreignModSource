import fs from'node:fs/promises';import path from'node:path';import crypto from'node:crypto';import assert from'node:assert/strict';
import{FXR,BasicNode,NodeAttributes,NodeTranslation,LinearProperty,Keyframe}from'@cccode/fxr';import{writeNightreignFXR}from'./index.mjs';
const [configPath,reportPath]=process.argv.slice(2);assert(configPath&&reportPath,'Usage: node Clone-InwardWhirlwind.mjs config.json report.json');
const c=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
assert(Object.keys(c).every(k=>['source','output','expectedSourceSha256','sourceId','targetId','scale','radius','period','count','maxDuration'].includes(k)),'Unknown config');
assert(c.count>=1&&c.count<=3&&Number.isInteger(c.count));assert(c.scale>0&&c.scale<=.25);assert(c.radius>0&&c.radius<=10);assert(c.period>=2);assert(c.maxDuration>0&&c.maxDuration<=12);
assert(path.resolve(c.source)!==path.resolve(c.output));assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');assert(!(await fs.stat(reportPath).catch(()=>null)),'Report exists');
const raw=await fs.readFile(c.source);assert.equal(hash(raw),c.expectedSourceSha256);const fx=await FXR.read(c.source);assert.equal(fx.id,c.sourceId);
const original=fx.toJSON();fx.root.scale(c.scale);const small=fx.toJSON();let audioRemoved=0,particleLivesCapped=0;
function clean(node){for(const cfg of node.configs??[]){for(const key of ['nodeAudio','emissionAudio']){if(cfg[key])audioRemoved++;cfg[key]=null;}
 if(cfg.nodeAttributes){cfg.nodeAttributes.duration=c.maxDuration;cfg.nodeAttributes.delay=0;}
 if(cfg.particleAttributes&&typeof cfg.particleAttributes.duration==='number'){cfg.particleAttributes.duration=Math.min(Math.max(cfg.particleAttributes.duration,.1),.65);particleLivesCapped++;}
 if(cfg.particleModifier?.type===131){cfg.particleModifier.color=[.82,.92,.85,.28];}
 }for(const child of node.nodes??[])clean(child);}
for(const node of small.root.nodes)clean(node);
const smallFx=FXR.fromJSON(small);const wrappers=[];const curves=[];
for(let i=0;i<c.count;i++){
 const frames=[];for(let k=0;k<=24;k++){const u=k/24;const angle=2*Math.PI*i/c.count+Math.PI*1.5*u;const r=c.radius*(1-u)+.4*u;frames.push(new Keyframe(c.period*u,[r*Math.cos(angle),0,r*Math.sin(angle)]));}
 const movement=new NodeTranslation({translation:new LinearProperty(true,frames),unkAlignWithMotion:0});
 const wrapper=new BasicNode([new NodeAttributes({duration:c.maxDuration,delay:0,attachment:1}),movement],smallFx.root.nodes.map(n=>n.clone()));
 wrappers.push(wrapper);curves.push(frames.map(k=>({time:k.position,position:k.value})));
}
smallFx.id=c.targetId;smallFx.root.nodes=wrappers;
const expected=smallFx.toJSON();assert.deepEqual(expected.states,original.states,'Source external cleanup contract changed');
await fs.mkdir(path.dirname(c.output),{recursive:true});const check=await writeNightreignFXR(smallFx,c.output);
assert.deepEqual(check.toJSON(),expected,'Typed output differs');assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256,'Source changed');
const actions=[...check.root.walkActions(true)];assert(!actions.some(a=>a.type===75),'Audio node survived visual-only clone');
for(const curve of curves){for(let i=1;i<curve.length;i++){assert(Math.hypot(curve[i].position[0],curve[i].position[2])<=Math.hypot(curve[i-1].position[0],curve[i-1].position[2])+1e-6,'Path moves outward');}}
await fs.writeFile(reportPath,JSON.stringify({status:'TYPED_INWARD_VISUAL_READBACK_PASS',source:c.source,output:c.output,sourceId:c.sourceId,targetId:c.targetId,inputSha256:c.expectedSourceSha256,outputSha256:hash(await fs.readFile(c.output)),scale:c.scale,count:c.count,actionCount:actions.length,maxDuration:c.maxDuration,externalCleanupPreserved:true,visualOnly:true,audioRemoved,particleLivesCapped,curves,gameplayVerified:false},null,2));
console.log(`Inward visual ${c.sourceId}->${c.targetId}; ${c.count} paths; ${actions.length} actions; typed readback PASS`);
