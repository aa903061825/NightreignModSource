import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR, LinearProperty, NodeTranslation} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';

// A visual-only composite. It never creates Bullets, attacks or character effects.
// Geometry/timing below each wrapper is a uniformly scaled copy of the source.
const [configPath, reportPath] = process.argv.slice(2);
assert(configPath && reportPath, 'Usage: node Clone-InwardOrbitField.mjs config.json report.json');
const c=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
const allowed=['source','output','expectedSourceSha256','sourceId','targetId','scale','count','radius','innerRadius','period','turns','alpha'];
assert(Object.keys(c).every(k=>allowed.includes(k)),'Unknown config field');
assert(path.resolve(c.source)!==path.resolve(c.output),'In-place modification forbidden');
assert(!(await fs.stat(c.output).catch(()=>null)) && !(await fs.stat(reportPath).catch(()=>null)),'Output already exists');
assert(Number.isInteger(c.targetId)&&c.targetId>0&&c.targetId!==c.sourceId);
assert.equal(path.basename(c.output),`f${String(c.targetId).padStart(9,'0')}.fxr`);
assert(Number.isInteger(c.count)&&c.count>=1&&c.count<=4,'At most four visual branches');
assert(c.scale>0&&c.scale<=.25&&Number.isInteger(Math.log2(c.scale)),'Small exact power-of-two scale');
assert(c.radius>0&&c.radius<=12&&c.innerRadius>=0&&c.innerRadius<c.radius);
assert(c.period>=3&&c.period<=12&&c.turns>0&&c.turns<=1.5&&c.alpha>0&&c.alpha<=.5);
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const originalBytes=await fs.readFile(c.source);assert.equal(hash(originalBytes),c.expectedSourceSha256,'Stale source');
const fx=await FXR.read(c.source);assert.equal(fx.id,c.sourceId);
const original=fx.toJSON();fx.root.scale(c.scale);
const scaled=fx.toJSON();
// Borrow a real neutral parent config instead of inventing an unknown FXR layout.
const template=scaled.root.nodes.find(n=>n.type===2200&&n.nodes?.length>0&&n.configs?.length===1&&n.configs[0].appearance===null&&n.configs[0].nodeTransform?.type===35&&n.configs[0].particleModifier?.type===131);
assert(template,'No compatible source wrapper template');
const sourceBranches=structuredClone(scaled.root.nodes);let audioSlots=0;
function mute(n){for(const cfg of n.configs??[]){if(cfg.nodeAudio){cfg.nodeAudio=null;audioSlots++;}if(cfg.emissionAudio){cfg.emissionAudio=null;audioSlots++;}}for(const child of n.nodes??[])mute(child);}
for(const n of sourceBranches)mute(n);
const wrappers=[],curves=[];
for(let copy=0;copy<c.count;copy++){
 const wrapper=structuredClone(template),cfg=wrapper.configs[0],keys=[];
 wrapper.nodes=structuredClone(sourceBranches);
 for(let i=0;i<=24;i++){
  const t=i/24,r=c.radius+(c.innerRadius-c.radius)*t,angle=2*Math.PI*(copy/c.count+c.turns*t);
  keys.push({position:Math.fround(c.period*t),value:[Math.fround(r*Math.cos(angle)),0,Math.fround(r*Math.sin(angle))]});
 }
 cfg.nodeTransform.offset=[-0,0,0];
 cfg.nodeMovement=new NodeTranslation({translation:new LinearProperty(true,keys),unkAlignWithMotion:0}).toJSON();
 cfg.nodeTransform.rotation=[-0,0,0];
 cfg.nodeAttributes.duration=-.03333333507180214;cfg.nodeAttributes.delay=0;
 cfg.nodeAudio=null;cfg.emissionAudio=null;
 cfg.particleModifier.scaleX=1;cfg.particleModifier.scaleY=1;cfg.particleModifier.scaleZ=1;
 cfg.particleModifier.color=new LinearProperty(true,[{position:0,value:[1,1,1,0]},{position:.5,value:[1,1,1,Math.fround(c.alpha)]},{position:Math.fround(c.period-.5),value:[1,1,1,Math.fround(c.alpha)]},{position:c.period,value:[1,1,1,0]}]).toJSON();
 wrappers.push(wrapper);curves.push(keys);
}
const outputJSON=structuredClone(scaled);outputJSON.id=c.targetId;outputJSON.root.nodes=wrappers;
const result=FXR.fromJSON(outputJSON),expected=result.toJSON();
const actionCount=[...result.root.walkActions(true)].length;assert(actionCount<=1200,'Visual action budget exceeded');
await fs.mkdir(path.dirname(c.output),{recursive:true});
const reopened=await writeNightreignFXR(result,c.output);assert.deepEqual(reopened.toJSON(),expected,'Typed field readback differs');
for(let i=0;i<c.count;i++)assert.deepEqual(reopened.toJSON().root.nodes[i].nodes,sourceBranches,'Source visual branch lost');
// Verify the source shape, animation, resources and all unscaled data remained exact.
const inverse=FXR.fromJSON(scaled);inverse.root.scale(1/c.scale);assert.deepEqual(inverse.toJSON(),original,'Source scale inverse differs');
assert.deepEqual(reopened.toJSON().states,original.states,'Source external termination lost');
assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256,'Source mutated');
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',scope:'VISUAL_ONLY_TYPED_SOURCE_CLONE_NOT_GAMEPLAY',source:c.source,output:c.output,sourceSha256:c.expectedSourceSha256,outputSha256:hash(await fs.readFile(c.output)),sourceId:c.sourceId,targetId:c.targetId,branchCount:c.count,uniformSourceScale:c.scale,radius:c.radius,innerRadius:c.innerRadius,period:c.period,alpha:c.alpha,actionCount,mutedAudioSlotsPerSource:audioSlots,sourceBranchesPreserved:true,externalTerminationPreserved:true,curves,gameplayVerified:false},null,2));
console.log(`INWARD_FIELD_READBACK_PASS branches=${c.count} scale=${c.scale} actions=${actionCount}`);
