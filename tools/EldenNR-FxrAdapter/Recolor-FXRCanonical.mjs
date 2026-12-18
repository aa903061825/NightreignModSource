import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {FXR,ActionData} from '@cccode/fxr';
import {paletteFor,cellsOf,actionsOf} from './Recolor-FXRNative.mjs';
import {serializeNightreignFXR,writeNightreignFXR} from './index.mjs';
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const get=(o,p)=>p.reduce((x,k)=>x[k],o);
const set=(o,p,v)=>{get(o,p.slice(0,-1))[p.at(-1)]=v;};
/** Fast typed recolor only for a proven byte-canonical NR input.
 * Arbitrary original/native storage still uses Recolor-FXRNative. A complete
 * roundtrip byte identity gate here prevents silently discarding opaque data.
 */
export async function recolorCanonical(c){
 const keys=['source','output','report','expectedSourceSha256','sourceId','targetId','palette','secondary'];
 for(const k of Object.keys(c))assert(keys.includes(k),`Unknown field ${k}`);
 for(const k of ['source','output','report','expectedSourceSha256'])assert(typeof c[k]==='string'&&c[k],`${k} required`);
 assert(Number.isInteger(c.sourceId)&&Number.isInteger(c.targetId)&&c.targetId>0&&c.targetId<0x7fffffff&&c.sourceId!==c.targetId,'Distinct valid IDs required');
 assert.equal(path.basename(c.output),`f${String(c.targetId).padStart(9,'0')}.fxr`,'Output ID/filename differ');
 assert.notEqual(path.resolve(c.source),path.resolve(c.output),'In-place edits forbidden');
 assert(!(await fs.stat(c.output).catch(()=>null)),'Output exists');assert(!(await fs.stat(c.report).catch(()=>null)),'Report exists');
 for(const k of ['additive','normal'])assert(Array.isArray(c.palette?.[k])&&c.palette[k].length===3&&c.palette[k].every(x=>Number.isFinite(x)&&x>=0),`palette.${k} rgb required`);
 if(c.palette.light!==undefined)assert(c.palette.light.length===3&&c.palette.light.every(x=>Number.isFinite(x)&&x>=0));
 const secondary=c.secondary??'luma';assert(['luma','keep'].includes(secondary));
 const bytes=await fs.readFile(c.source);assert.equal(hash(bytes),c.expectedSourceSha256.toLowerCase(),'Stale input');
 const fx=await FXR.read(c.source);assert.equal(fx.id,c.sourceId,'Source ID differs');
 assert.deepEqual(serializeNightreignFXR(fx),bytes,'Input is not byte-canonical NR; use native-storage recolor');
 const before=fx.toJSON(),after=structuredClone(before),edits=[],kept=[],carriers=[];
 for(const {action,path:ap} of actionsOf(before.root,['root'])){
  const palette=paletteFor(action,c.palette);if(!palette)continue;
  const props=[];
  for(const [name,def] of Object.entries(ActionData[action.type].props)){
   if(!def||typeof def!=='object'||!def.color||!(name in action))continue;
   const cells=cellsOf(action[name],[...ap,name]);
   if(cells.kept){kept.push({action:ap,property:name,reason:cells.kept});continue;}
   if(cells.cells.length)props.push({name,primary:def.color===1,cells:cells.cells});
  }
  const p=props.filter(x=>x.name!=='bloomColor');const carrier=[...p.filter(x=>x.primary),...p.filter(x=>!x.primary)][0];if(!carrier)continue;
  carriers.push({action:ap,property:carrier.name});
  for(const prop of props)for(const cell of prop.cells){
   const peak=Math.max(...cell.rgb),luma=Math.fround(.3*cell.rgb[0]+.59*cell.rgb[1]+.11*cell.rgb[2]);
   const rgb=prop===carrier?palette.map(v=>Math.fround(v*peak)):secondary==='luma'?[luma,luma,luma]:cell.rgb;
   cell.channels.forEach((paths,ch)=>paths.forEach(q=>{const old=get(before,q),v=rgb[ch];assert(Number.isFinite(v));if(!Object.is(old,v)){set(after,q,v);edits.push({path:q,before:old,after:v});}}));
  }
 }
 assert(edits.length>0,'No effective color edit');after.id=c.targetId;
 await fs.mkdir(path.dirname(c.output),{recursive:true});const read=await writeNightreignFXR(FXR.fromJSON(after),c.output);assert.deepEqual(read.toJSON(),after,'Reopened semantics differ');
 const inverse=read.toJSON();inverse.id=c.sourceId;for(const e of edits)set(inverse,e.path,e.before);assert.deepEqual(inverse,before,'Non-color semantics changed');
 assert.deepEqual(serializeNightreignFXR(FXR.fromJSON(inverse)),bytes,'Inverse does not restore exact source bytes');
 assert.equal(hash(await fs.readFile(c.source)),c.expectedSourceSha256.toLowerCase(),'Input changed');
 const report={status:'PASS',mode:'byte-canonical-NR-typed-recolor',source:c.source,output:c.output,sourceId:c.sourceId,targetId:c.targetId,sourceSha256:hash(bytes),outputSha256:hash(await fs.readFile(c.output)),canonicalInputByteExact:true,inverseBinaryExact:true,nonColorSemanticsExact:true,editedColorCells:edits.length,carriers,keptProperties:kept,colorEdits:edits,palette:c.palette,gameplayVerified:false};
 await fs.mkdir(path.dirname(c.report),{recursive:true});await fs.writeFile(c.report,JSON.stringify(report,null,2),{flag:'wx'});
 console.log(`CANONICAL_RECOLOR_PASS ${c.sourceId}->${c.targetId} colors=${edits.length}`);return report;
}
if(import.meta.url===pathToFileURL(process.argv[1]??'').href){const p=process.argv[2];assert(p,'Usage: node Recolor-FXRCanonical.mjs config.json');await recolorCanonical(JSON.parse((await fs.readFile(p,'utf8')).replace(/^\uFEFF/,'')));}
