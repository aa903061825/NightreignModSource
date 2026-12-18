// Generate direct textures, optionally typed models and evidence-bound model textures.
// Existing non-texture tokens and the default behavior are preserved.
// Caller supplies exact input identities; only separate output files are created.
import fs from 'node:fs/promises';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import path from 'node:path';
import {FXR} from '@cccode/fxr';
const sha=b=>createHash('sha256').update(b).digest('hex');
if (['--help','-h'].includes(process.argv[2])) {
  console.log('Usage: node fxr_texture_resource_list.mjs request.json report.json');
  process.exit(0);
}
const [requestPath,reportPath]=process.argv.slice(2);
const request=JSON.parse((await fs.readFile(requestPath,'utf8')).replace(/^\uFEFF/,''));
const results=[];
for(const item of request.items){
 const bytes=await fs.readFile(item.fxr);
 assert.equal(sha(bytes),item.fxrSha256,'FXR identity mismatch');
 const original=await fs.readFile(item.resourceList);
 assert.equal(sha(original),item.resourceListSha256,'Resource list identity mismatch');
 assert.notEqual(item.output,item.resourceList);
 const fxr=await FXR.read(item.fxr),resources=fxr.getResources();
 assert.ok(item.includeTypedModels===undefined||typeof item.includeTypedModels==='boolean','Invalid includeTypedModels');
 assert.ok(item.modelTextureEvidence===undefined||item.includeTypedModels===true,'Model texture evidence requires includeTypedModels');
 const typedModels=[...new Set(resources.models.map(model=>typeof model==='number'?model:model.resource))].sort((a,b)=>a-b);
 const modelToken=id=>`s${String(id).padStart(5,'0')}.sib`;
 const evidenceTextures=[],verifiedModels=[];
 let evidenceIdentity;
 if(item.includeTypedModels===true){
  assert.ok(typedModels.every(id=>Number.isSafeInteger(id)&&id>=0),'Invalid typed model resource');
  if(item.modelTextureEvidence!==undefined){
   const declaration=item.modelTextureEvidence;
   const evidenceBytes=await fs.readFile(declaration.path);
   assert.equal(sha(evidenceBytes),declaration.sha256,'Model texture evidence identity mismatch');
   const evidence=JSON.parse(evidenceBytes.toString('utf8').replace(/^\uFEFF/,''));
   assert.equal(evidence.schema,'EldenNR.FxrModelTextureEvidence.v1','Unsupported model texture evidence schema');
   assert.ok(Array.isArray(evidence.models),'Model texture evidence models required');
   const ids=evidence.models.map(model=>model.resourceId);
   assert.ok(ids.every(id=>Number.isSafeInteger(id)&&id>=0),'Invalid evidence model resource');
   assert.equal(new Set(ids).size,ids.length,'Duplicate evidence model resource');
   for(const id of typedModels){
    const model=evidence.models.find(record=>record.resourceId===id);
    assert.ok(model,`Missing texture evidence for model ${id}`);
    assert.equal(path.basename(model.path).toLowerCase(),`s${String(id).padStart(5,'0')}.flver`,'Model filename/resource mismatch');
    assert.notEqual(path.resolve(model.path),path.resolve(item.output),'Output aliases model evidence input');
    assert.equal(sha(await fs.readFile(model.path)),model.sha256,'Model FLVER identity mismatch');
    assert.ok(Array.isArray(model.textures),'Model texture tokens required');
    assert.ok(model.textures.every(token=>typeof token==='string'&&/^s\d+_[a-z\d]+\.tif$/.test(token)),'Invalid model texture token');
    evidenceTextures.push(...model.textures);
    verifiedModels.push({resourceId:id,path:model.path,sha256:model.sha256,textures:[...new Set(model.textures)].sort()});
   }
   assert.notEqual(path.resolve(declaration.path),path.resolve(item.output),'Output aliases texture evidence');
   evidenceIdentity={path:declaration.path,sha256:declaration.sha256};
  }
 }
 const old=original.toString('utf8').replace(/^\uFEFF/,'').split(/\r?\n/).filter(Boolean);
 const preserved=old.filter(x=>!/^s\d+_[a-z\d]+\.tif$/i.test(x.trim()));
 // Explicit model declarations may accompany textures. Bind each replacement
 // to both the source token and the final typed FXR resource; never infer IDs.
 const modelEdits=[];
 for(const mapping of item.modelMappings??[]){
  assert.ok(Number.isInteger(mapping.from)&&Number.isInteger(mapping.to)&&mapping.from>=0&&mapping.to>=0,'Invalid model mapping');
  const before=`s${String(mapping.from).padStart(5,'0')}.sib`,after=`s${String(mapping.to).padStart(5,'0')}.sib`;
  const matches=preserved.flatMap((token,index)=>token===before?[index]:[]);
  assert.equal(matches.length,1,'Model source token must be unique');
  assert.ok(resources.models.some(model=>(typeof model==='number'?model:model.resource)===mapping.to),'Private model is absent from final FXR');
  assert.ok(!preserved.includes(after),'Model destination token already exists');
  preserved[matches[0]]=after;
  modelEdits.push({before,after,index:matches[0]});
 }
 const textures=[...new Set(resources.textures.map(t=>`s${String(t.resource).padStart(5,'0')}_${t.type}.tif`))].sort();
 assert.ok(item.preserveSourceTextures===undefined||typeof item.preserveSourceTextures==='boolean','Invalid preserveSourceTextures');
 // Native material/proxy dependencies can be declared by the source list
 // without being direct FXR texture resources. Retain them when requested.
 const sourceTextures=old.filter(x=>/^s\d+_[a-z\d]+\.tif$/i.test(x.trim()));
 const declaredTextures=item.preserveSourceTextures===true
  ? [...sourceTextures,...textures.filter(token=>!sourceTextures.includes(token))] : textures;
 const additionalTextures=[...new Set(evidenceTextures)].filter(token=>!declaredTextures.includes(token)).sort();
 const finalTextures=[...declaredTextures,...additionalTextures];
 const addedModels=item.includeTypedModels===true?typedModels.map(modelToken).filter(token=>!preserved.includes(token)):[];
 const tokens=[...finalTextures,...preserved,...addedModels];
 const output=Buffer.from(tokens.join('\n')+'\n');
 try { await fs.writeFile(item.output,output,{flag:'wx'}); }
 catch(error){if(error.code!=='EEXIST')throw error;assert.deepEqual(await fs.readFile(item.output),output,'Existing output differs');}
 assert.deepEqual(await fs.readFile(item.output),output);
 assert.deepEqual(tokens.filter(x=>!finalTextures.includes(x)),[...preserved,...addedModels]);
 if(item.preserveSourceTextures===true)assert.deepEqual(declaredTextures.slice(0,sourceTextures.length),sourceTextures);
 assert.equal(sha(await fs.readFile(item.fxr)),item.fxrSha256);
 assert.equal(sha(await fs.readFile(item.resourceList)),item.resourceListSha256);
 for(const model of verifiedModels)assert.equal(sha(await fs.readFile(model.path)),model.sha256,'Model changed during generation');
 if(evidenceIdentity)assert.equal(sha(await fs.readFile(evidenceIdentity.path)),evidenceIdentity.sha256,'Evidence changed during generation');
 const restored=[...preserved];for(const edit of modelEdits)restored[edit.index]=edit.before;
 assert.deepEqual(restored,old.filter(x=>!/^s\d+_[a-z\d]+\.tif$/i.test(x.trim())),'Undeclared non-texture change');
 results.push({fxr:item.fxr,output:item.output,before:item.resourceListSha256,after:sha(output),textureCount:finalTextures.length,directFxrTextureCount:textures.length,sourceTexturesRetained:item.preserveSourceTextures===true?sourceTextures.length:0,preservedNonTextureTokens:preserved,modelEdits,addedModels,additionalTextures,modelTextureEvidence:evidenceIdentity,verifiedModels,changed:!original.equals(output)});
}
await fs.writeFile(reportPath,JSON.stringify({status:'PASS',results},null,2));
console.log(JSON.stringify({status:'PASS',files:results.length,changed:results.filter(x=>x.changed).length}));
