import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const [configFile,reportFile]=process.argv.slice(2);assert(configFile&&reportFile,'Usage: node Patch-SoundIds.mjs config.json report.json');
const cfg=JSON.parse((await fs.readFile(configFile,'utf8')).replace(/^\uFEFF/,''));
for(const k of Object.keys(cfg))assert(['source','output','expectedSourceSha256','mapping','expectedCounts'].includes(k),'Unknown config field '+k);
assert(path.resolve(cfg.source)!==path.resolve(cfg.output),'In-place editing is forbidden');
try{await fs.access(cfg.output);throw Error('Output already exists');}catch(e){if(e.code!=='ENOENT')throw e;}
const bytes=await fs.readFile(cfg.source);assert.equal(hash(bytes),cfg.expectedSourceSha256.toLowerCase(),'Stale source hash');
const effect=await FXR.read(cfg.source),before=effect.toJSON(),desired=structuredClone(before),changes=[];
const map=new Map(Object.entries(cfg.mapping).map(([a,b])=>[Number(a),Number(b)]));
assert(map.size>0&&new Set(map.values()).size===map.size,'Mapping must be nonempty and injective');
for(const [a,b] of map)assert(Number.isInteger(a)&&Number.isInteger(b)&&a>=0&&b>=0&&a!==b,'Invalid sound mapping');
function visit(v,p){if(!v||typeof v!=='object')return;for(const [k,x]of Object.entries(v)){
 if((k==='nodeAudio'||k==='emissionAudio')&&x&&typeof x==='object'&&map.has(x.sound)){
  assert(Number.isInteger(x.type),'Audio node lacks typed discriminator');
  changes.push({path:[...p,k,'sound'],before:x.sound,after:map.get(x.sound),type:x.type});x.sound=map.get(x.sound);
 }
 visit(x,[...p,k]);
}}
visit(desired,[]);assert(changes.length>0,'No selected sound consumers');
const counts={};for(const c of changes)counts[c.before]=(counts[c.before]||0)+1;
assert.deepEqual(counts,cfg.expectedCounts,'Consumer count differs from declared exact scope');
await fs.mkdir(path.dirname(cfg.output),{recursive:true});await writeNightreignFXR(FXR.fromJSON(desired),cfg.output);
const fresh=(await FXR.read(cfg.output)).toJSON();assert.deepEqual(fresh,desired);
for(const c of changes){let at=fresh;for(const k of c.path.slice(0,-1))at=at[k];assert.equal(at.sound,c.after);at.sound=c.before;}
assert.deepEqual(fresh,before,'Non-sound semantics changed');
const report={status:'PASS',source:cfg.source,sourceSha256:hash(bytes),output:cfg.output,outputSha256:hash(await fs.readFile(cfg.output)),changes,nonSoundSemanticsExact:true,freshReadback:true};
await fs.mkdir(path.dirname(reportFile),{recursive:true});await fs.writeFile(reportFile,JSON.stringify(report,null,2));console.log('FXR_SOUND_ONLY_PASS changes='+changes.length);
