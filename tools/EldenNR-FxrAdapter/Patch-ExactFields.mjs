import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';
const [configPath,reportPath]=process.argv.slice(2);
assert(configPath&&reportPath,'Usage: node Patch-ExactFields.mjs config.json report.json');
const cfg=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
assert(Object.keys(cfg).every(k=>['source','output','expectedSourceSha256','edits'].includes(k)),'Unknown configuration field');
assert(path.resolve(cfg.source)!==path.resolve(cfg.output),'In-place edit forbidden');
for(const p of [cfg.output,reportPath])assert(!(await fs.stat(p).catch(()=>null)),'Output already exists: '+p);
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const raw=await fs.readFile(cfg.source);assert.equal(hash(raw),cfg.expectedSourceSha256.toLowerCase(),'Stale source');
const before=(await FXR.read(cfg.source)).toJSON();const desired=structuredClone(before);const seen=new Set();
assert(Array.isArray(cfg.edits)&&cfg.edits.length>0,'No exact edits');
function at(o,p){for(const k of p){assert(o!==null&&typeof o==='object'&&Object.hasOwn(o,k),'Missing property '+JSON.stringify(p));o=o[k];}return o;}
for(const e of cfg.edits){
 assert(Object.keys(e).every(k=>['path','expected','value'].includes(k))&&Array.isArray(e.path)&&e.path.length>0,'Invalid edit');
 const key=JSON.stringify(e.path);assert(!seen.has(key),'Duplicate selector');seen.add(key);
 for(const k of e.path)assert(k!=='__proto__'&&k!=='prototype'&&k!=='constructor','Unsafe selector');
 assert.deepEqual(at(desired,e.path),e.expected,'Stale selected value '+key);
 const parent=at(desired,e.path.slice(0,-1));parent[e.path.at(-1)]=structuredClone(e.value);
}
await fs.mkdir(path.dirname(cfg.output),{recursive:true});
await writeNightreignFXR(FXR.fromJSON(desired),cfg.output);
const actual=(await FXR.read(cfg.output)).toJSON();assert.deepEqual(actual,desired,'Exact typed write/readback differs');
for(const e of [...cfg.edits].reverse())at(actual,e.path.slice(0,-1))[e.path.at(-1)]=e.expected;
assert.deepEqual(actual,before,'Unselected FXR semantics changed');
assert.equal(hash(await fs.readFile(cfg.source)),cfg.expectedSourceSha256.toLowerCase(),'Source changed');
const result={schema:'EldenNR.FxrExactFields.v1',status:'PASS',source:cfg.source,sourceSha256:hash(raw),output:cfg.output,outputSha256:hash(await fs.readFile(cfg.output)),edits:cfg.edits,allUnselectedSemanticsPreserved:true,freshReadback:true,gameplayVerified:false};
await fs.mkdir(path.dirname(reportPath),{recursive:true});await fs.writeFile(reportPath,JSON.stringify(result,null,2));console.log('FXR_EXACT_FIELDS_PASS edits='+cfg.edits.length);
