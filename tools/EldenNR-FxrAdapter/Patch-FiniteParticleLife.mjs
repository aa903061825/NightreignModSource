import fs from 'node:fs/promises';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const [configPath,reportPath]=process.argv.slice(2);
assert(configPath&&reportPath,'Usage: node Patch-FiniteParticleLife.mjs config.json report.json');
const c=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
assert(Object.keys(c).every(k=>['source','output','expectedSourceSha256','changes'].includes(k)),'Unknown configuration field');
assert(c.source!==c.output,'In-place edit forbidden');
assert(!(await fs.stat(c.output).catch(()=>null)),'Output already exists');
assert(!(await fs.stat(reportPath).catch(()=>null)),'Report already exists');
const bytes=await fs.readFile(c.source);assert.equal(hash(bytes),c.expectedSourceSha256,'Stale source');
const fxr=await FXR.read(c.source);const before=fxr.toJSON();const actions=[...fxr.root.walkActions(true)];
assert(Array.isArray(c.changes)&&c.changes.length>0,'Empty change set');
const seen=new Set();
for(const change of c.changes){
 assert(Object.keys(change).every(k=>['actionIndex','type','before','after'].includes(k)),'Unknown change field');
 assert(Number.isInteger(change.actionIndex)&&change.actionIndex>=0&&change.actionIndex<actions.length,'Invalid action index');
 assert(!seen.has(change.actionIndex),'Duplicate action');seen.add(change.actionIndex);
 const a=actions[change.actionIndex];assert([128,129].includes(change.type)&&a.type===change.type,'Only typed node/particle duration is supported');
 assert.equal(typeof a.duration?.toJSON?.(),'number','Expression duration is not a constant ValueProperty');
 assert.equal(a.duration.value,change.before,'Stale duration');
 assert(change.before<0&&Number.isFinite(change.after)&&change.after>0&&Math.fround(change.after)===change.after,'Expected indefinite source and exact positive float32 lifetime');
 a.duration.value=change.after;
}
const checked=await writeNightreignFXR(fxr,c.output);const roundtrip=[...checked.root.walkActions(true)];
for(const change of c.changes){assert.equal(roundtrip[change.actionIndex].duration.value,change.after);roundtrip[change.actionIndex].duration.value=change.before;}
assert.deepEqual(checked.toJSON(),before,'Non-duration FXR semantics changed');
assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256,'Input mutated');
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',source:c.source,output:c.output,inputSha256:c.expectedSourceSha256,outputSha256:hash(await fs.readFile(c.output)),changes:c.changes,verification:'FRESH_TYPED_READBACK_AND_INVERTED_COMPLETE_FXR_EQUALITY',gameplayVerified:false},null,2));
console.log(`FINITE_PARTICLE_LIFETIME_READBACK_PASS changes=${c.changes.length}`);
