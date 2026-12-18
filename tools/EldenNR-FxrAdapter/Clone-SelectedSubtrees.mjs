import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';
// Keep exact source subtrees and their non-rendering ancestors. No geometry,
// timing, sound or resource IDs inside retained nodes are rewritten.
const [configPath,reportPath]=process.argv.slice(2);
assert(configPath&&reportPath,'Usage: Clone-SelectedSubtrees.mjs config.json report.json');
const c=JSON.parse((await fs.readFile(configPath,'utf8')).replace(/^\uFEFF/,''));
for(const k of Object.keys(c))assert(['source','output','sourceId','targetId','expectedSourceSha256','keepNodePaths'].includes(k),`Unknown field: ${k}`);
assert(path.resolve(c.source)!==path.resolve(c.output),'In-place writes forbidden');
assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');
assert(!(await fs.stat(reportPath).catch(()=>null)),'Report exists');
assert(Number.isInteger(c.targetId)&&c.targetId>0&&c.targetId!==c.sourceId,'Private runtime ID required');
assert.equal(path.basename(c.output),`f${String(c.targetId).padStart(9,'0')}.fxr`);
const paths=c.keepNodePaths;
assert(Array.isArray(paths)&&paths.length>0,'Nonempty exact paths required');
for(const p of paths)assert(Array.isArray(p)&&p.length>0&&p.every(n=>Number.isInteger(n)&&n>=0),'Invalid exact path');
const prefix=(a,b)=>a.length<=b.length&&a.every((n,i)=>n===b[i]);
for(let i=0;i<paths.length;i++)for(let j=0;j<i;j++)assert(!prefix(paths[i],paths[j])&&!prefix(paths[j],paths[i]),'Duplicate/overlapping path');
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const raw=await fs.readFile(c.source);assert.equal(hash(raw),c.expectedSourceSha256,'Stale source');
const fx=await FXR.read(c.source);assert.equal(fx.id,c.sourceId);
for(const p of paths){let n=fx.root;for(const i of p){assert(n.nodes&&i<n.nodes.length,'Missing exact subtree');n=n.nodes[i];}}
const before=fx.toJSON();
function prune(n,p,typed){
 if(paths.some(k=>prefix(k,p)))return;
 // Ancestor render/audio actions would defeat a geometry-only selection.
 for(const cfg of n.configs??[]){const j=typed?cfg.toJSON():cfg;assert(!j.appearance||j.appearance.type===0,'Rendering ancestor requires an explicit separate owner');assert(!j.nodeAudio&&!j.emissionAudio,'Audio ancestor is not allowed');}
 const kept=[];
 for(let i=0;i<(n.nodes??[]).length;i++){const q=[...p,i];if(paths.some(k=>prefix(q,k))){prune(n.nodes[i],q,typed);kept.push(n.nodes[i]);}}
 n.nodes=kept;
}
const expected=structuredClone(before);prune(expected.root,[],false);expected.id=c.targetId;
prune(fx.root,[],true);fx.id=c.targetId;assert.deepEqual(fx.toJSON(),expected,'Typed selection differs from exact source selection');
await fs.mkdir(path.dirname(c.output),{recursive:true});await writeNightreignFXR(fx,c.output);
const fresh=await FXR.read(c.output);assert.deepEqual(fresh.toJSON(),expected,'Selection write/readback differs');
assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256,'Source changed');
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',source:c.source,output:c.output,sourceId:c.sourceId,targetId:c.targetId,keepNodePaths:paths,sourceSha256:c.expectedSourceSha256,outputSha256:hash(await fs.readFile(c.output)),retainedSubtreesExact:true,nonRenderingAncestorsOnly:true,sourceUnchanged:true,gameplayVerified:false},null,2));
console.log('SELECTED_SUBTREES_PASS');
