import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR, Action, ActionData} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';

// Exact typed appearance replacement. Retain the owning config, node, children,
// particle timing and all other actions. Empty appearances use native Action0.
const [configFile, reportFile]=process.argv.slice(2);
assert(configFile&&reportFile,'Usage: node Clone-WithoutModel.mjs config.json report.json');
const c=JSON.parse((await fs.readFile(configFile,'utf8')).replace(/^\uFEFF/,''));
if(c.preserveNativeStorage===true){
 const {hideModelNative}=await import('./Hide-ModelNative.mjs');
 await hideModelNative(c,reportFile);process.exit(0);
}
for(const k of Object.keys(c))assert(['source','output','expectedSourceSha256','sourceId','targetId','models','expectedCount'].includes(k),`Unknown field ${k}`);
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
assert(path.resolve(c.source)!==path.resolve(c.output),'In-place edits are forbidden');
assert(!(await fs.stat(c.output).catch(()=>null)),'Output already exists');
assert(Number.isInteger(c.sourceId)&&Number.isInteger(c.targetId)&&c.targetId>0&&c.sourceId!==c.targetId,'Private effect ID required');
assert.equal(path.basename(c.output),`f${String(c.targetId).padStart(9,'0')}.fxr`);
assert(Array.isArray(c.models)&&c.models.length===c.expectedCount&&c.expectedCount>0);
const bytes=await fs.readFile(c.source);assert.equal(hash(bytes),c.expectedSourceSha256,'Source hash mismatch');
const fx=await FXR.read(c.source);assert.equal(fx.id,c.sourceId);
const acts=[...fx.root.walkActions(true)],selected=new Map();
for(const s of c.models){
 assert(Number.isInteger(s.actionIndex)&&!selected.has(s.actionIndex));
 const a=acts[s.actionIndex],model=Number.isInteger(a?.model)?a.model:a?.model?.value;
 assert(a&&s.type===10015&&a.type===s.type&&model===s.model,'Model selector mismatch');
 assert.equal(ActionData[a.type].props.model.resource,1,'Not a model resource');selected.set(s.actionIndex,a);
}
const before=fx.toJSON(),edits=[];
function findJson(value,p=[]){
 if(!value||typeof value!=='object')return;
 if(!Array.isArray(value)&&value.type===10015){
  assert(p.at(-1)==='appearance','Model is not an appearance action');
  assert.equal(c.models.filter(x=>x.model===value.model).length,1,'Unselected or ambiguous model');
  edits.push({path:p,before:structuredClone(value),after:null});return;
 }
 for(const [k,v] of Object.entries(value))findJson(v,[...p,Array.isArray(value)?Number(k):k]);
}
findJson(before);assert.equal(edits.length,c.expectedCount);
const targets=new Set(selected.values()),visited=new WeakSet();let replacements=0;
function replaceTyped(object){
 if(!object||typeof object!=='object'||visited.has(object))return;visited.add(object);
 for(const [key,value] of Object.entries(object)){
  if(targets.has(value)){object[key]=new Action();replacements++;}
  else replaceTyped(value);
 }
}
replaceTyped(fx.root);assert.equal(replacements,c.expectedCount,'Typed appearance owner not found');
fx.id=c.targetId;const desired=fx.toJSON();
function set(object,p,v){let q=object;for(const k of p.slice(0,-1))q=q[k];q[p.at(-1)]=v;}
const inverse=structuredClone(desired);for(const e of edits)set(inverse,e.path,e.before);inverse.id=c.sourceId;
assert.deepEqual(inverse,before,'Unselected typed semantics changed');
const after=[...fx.root.walkActions(true)];assert.equal(after.length,acts.length);
for(let i=0;i<after.length;i++){
 if(selected.has(i))assert.equal(after[i].type,0);
 else assert.deepEqual(after[i].toJSON(),acts[i].toJSON(),`Unselected action ${i} changed`);
}
assert(!after.some(x=>x.type===10015),'Model remains');
await fs.mkdir(path.dirname(c.output),{recursive:true});await writeNightreignFXR(fx,c.output);
const fresh=await FXR.read(c.output);assert.deepEqual(fresh.toJSON(),desired);
const back=fresh.toJSON();for(const e of edits)set(back,e.path,e.before);back.id=c.sourceId;assert.deepEqual(back,before);
assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256);
await fs.writeFile(reportFile,JSON.stringify({status:'PASS',source:c.source,output:c.output,sourceSha256:hash(bytes),outputSha256:hash(await fs.readFile(c.output)),sourceId:c.sourceId,targetId:c.targetId,removedModels:c.models,edits,actionCount:acts.length,retainedActions:acts.length-edits.length,nodeTopologyPreserved:true,unselectedActionsExact:true,inverseTypedReadbackExact:true,originalSourceUnmodified:true,gameplayVerified:false},null,2));
console.log(`MODELLESS_FXR_PASS ${c.sourceId}->${c.targetId} modelActions=${edits.length} retainedActions=${acts.length-edits.length}`);
