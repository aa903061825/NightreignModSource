import fs from 'node:fs/promises';import path from 'node:path';import assert from 'node:assert/strict';import {FXR} from '@cccode/fxr';
import {serializeNightreignFXR,writeNightreignFXR} from '../index.mjs';
const[requestPath,reportPath]=process.argv.slice(2);assert(requestPath&&reportPath);
const cfg=JSON.parse(await fs.readFile(requestPath,'utf8')),results=[];
for(const file of cfg.sources){const fx=await FXR.read(file),before=fx.toJSON(),bytes=serializeNightreignFXR(fx),parsed=await FXR.read(bytes.buffer.slice(bytes.byteOffset,bytes.byteOffset+bytes.byteLength));
 assert.deepEqual(fx.toJSON(),before);assert.deepEqual(parsed.toJSON(),before);assert.deepEqual(serializeNightreignFXR(parsed),bytes);
 const dest=path.join(cfg.outputRoot,`${fx.id}.fxr`);await fs.mkdir(cfg.outputRoot,{recursive:true});await writeNightreignFXR(fx,dest);assert.deepEqual((await FXR.read(dest)).toJSON(),before);
 results.push({source:file,prewarm:[...fx.root.walkActions(true)].filter(a=>a.type===10500).map(a=>a.initialSimulationTime),status:'PASS'});
}
const fx=await FXR.read(cfg.sources[0]),warm=[...fx.root.walkActions(true)].find(a=>a.type===10500);assert(warm);
for(const bad of [0.015,-1,NaN]){warm.initialSimulationTime=bad;assert.throws(()=>serializeNightreignFXR(fx));assert(Object.is(warm.initialSimulationTime,bad));results.push({rejected:String(bad),status:'PASS'});}
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',results,callerPreserved:true,completeTypedRoundtrip:true,gameplayVerified:false},null,2));console.log('FXR_PREWARM_PASS tests='+results.length);
