import fs from 'node:fs/promises';import path from 'node:path';import crypto from 'node:crypto';import assert from 'node:assert/strict';import {spawnSync} from 'node:child_process';import {fileURLToPath} from 'node:url';
const[configPath,reportPath]=process.argv.slice(2);assert(configPath&&reportPath);
const cfg=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
const request=JSON.parse((await fs.readFile(cfg.request,'utf8')).replace(/^\uFEFF/,''));
const positive=JSON.parse((await fs.readFile(cfg.positiveReport,'utf8')).replace(/^\uFEFF/,''));
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const source=await fs.readFile(request.source),output=await fs.readFile(positive.output),inverse=Buffer.from(output);
assert.equal(positive.status,'PASS');assert(positive.nativeStoragePreserved&&positive.inverseBinaryExact&&positive.unselectedSemanticsExact);
assert.equal(hash(source),request.expectedSourceSha256);assert.equal(hash(output),positive.outputSha256);
for(const slot of positive.nativeEdits)Buffer.from(slot.before,'hex').copy(inverse,slot.offset);
assert.deepEqual(inverse,source);
await fs.mkdir(cfg.outputRoot,{recursive:true});const results=[{case:'real-native-edit-and-binary-inverse',status:'PASS',slots:positive.nativeEdits.length}];
const tool=fileURLToPath(new URL('../Patch-ExactScalarsNative.mjs',import.meta.url));
for(const [name,edit,expected] of [
 ['stale-source',r=>r.expectedSourceSha256='0'.repeat(64),'Stale source'],
 ['wrong-native-storage',r=>r.edits.forEach(e=>e.storage='int32'),'No unique stored scalar'],
 ['duplicate-selector',r=>r.edits.push(structuredClone(r.edits[0])),'Duplicate path'],
 ['undeclared-configuration',r=>r.unknown=true,'Unknown field']]){
 const r=structuredClone(request);r.output=path.join(cfg.outputRoot,name+'.fxr');edit(r);
 const rp=path.join(cfg.outputRoot,name+'.report.json'),cp=path.join(cfg.outputRoot,name+'.request.json');await fs.writeFile(cp,JSON.stringify(r),{flag:'wx'});
 const result=spawnSync(process.execPath,[tool,cp,rp],{encoding:'utf8',timeout:10000,maxBuffer:200000});assert(!result.error,String(result.error));assert.notEqual(result.status,0);
 assert((result.stderr+result.stdout).includes(expected),name+': unexpected failure');assert(!(await fs.stat(r.output).catch(()=>null)));assert(!(await fs.stat(rp).catch(()=>null)));
 assert.equal(hash(await fs.readFile(request.source)),request.expectedSourceSha256);results.push({case:name,status:'PASS',noOutputCommitted:true});
}
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',results,sourceUnchanged:true,gameplayVerified:false},null,2),{flag:'wx'});console.log('NATIVE_SCALAR_TEST_PASS cases='+results.length);
