/** Opt-in readback of a private MatrixScaleRatio producer and its timing scope.
 * This verifies typed files and source ownership, not a live rendered frame.
 */
import fs from 'node:fs/promises';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {FXR,Game} from '@cccode/fxr';
import {serializeNightreignFXR} from '../EldenNR-FxrAdapter/index.mjs';

const [recipePath,reportPath]=process.argv.slice(2);
assert(recipePath&&reportPath,'Usage: node Verify-FxrMatrixClock.mjs recipe.json report.json');
const hash=b=>crypto.createHash('sha256').update(b).digest('hex');
const read=async p=>JSON.parse((await fs.readFile(p,'utf8')).replace(/^\uFEFF/,''));
const recipe=await read(recipePath);
assert.equal(recipe.schema,'UnityVfxPort.MatrixClockVerification.v1');
async function pin(p){const b=await fs.readFile(p.path);assert.equal(hash(b),p.sha256,'Changed pinned clock input: '+p.path);return b;}
const parse=b=>FXR.read(b.buffer.slice(b.byteOffset,b.byteOffset+b.byteLength),Game.Nightreign);
const baseline=await parse(await pin(recipe.baselineFxr));
const actualBytes=await pin(recipe.actualFxr);
const actual=await parse(actualBytes);
assert.deepEqual(serializeNightreignFXR(actual),actualBytes,'Actual clock FXR is not canonical');
const before=JSON.parse((await pin(recipe.baselineReadback)).toString('utf8'));
const authored=JSON.parse((await pin(recipe.clockReadback)).toString('utf8'));
assert.equal(authored.nativeAgeTransport,'MatrixScaleRatio');
assert.equal(authored.visibleWindowPolicy,'SelectedPreviewHardEventWindow');
assert.equal(before.visibleWindowPolicy,authored.visibleWindowPolicy);
for(const field of ['eventStopSeconds','fadeSeconds','nativeDurationSeconds','nativeResources','nativeReferences','initialRootTranslation','omittedWindowBirths','omittedPreviewBirths'])
  assert.deepEqual(authored[field],before[field],'Changed protected source timing/resource policy: '+field);
assert.deepEqual(actual.toJSON().states,baseline.toJSON().states);
assert.deepEqual(actual.toJSON().root.termination,baseline.toJSON().root.termination);
function models(node,parents=[],rows=[]){
  for(const cfg of node.configs??[]){
    if(cfg.appearance?.type!==10015)continue;
    const source=parents.flatMap(n=>n.configs??[]).filter(c=>c.nodeMovement?.translation!==undefined).at(-1);
    assert(source,'Missing source particle position/delay owner');
    const key=cfg.appearance.offsetUV[0],identity=JSON.stringify([cfg.appearance.model,key]);
    // Birth keys are private to their model/material codebook, not global.
    assert(!rows.some(r=>r.identity===identity),'Repeated model/particle clock identity');
    rows.push({key,identity,cfg,source});
  }
  for(const child of node.nodes??[])models(child,[...parents,node],rows);
  return rows;
}
const oldRows=models(baseline.toJSON().root),newRows=models(actual.toJSON().root);
assert.equal(newRows.length,authored.nativeModelParticles);
assert.equal(oldRows.length,newRows.length);
const sourceRows=new Map(authored.particles.map(p=>[JSON.stringify([p.modelId,p.nativeAgeInterface.offsetUV[0]]),p]));
const results=[];
for(const row of newRows){
  const previous=oldRows.find(p=>p.identity===row.identity);assert(previous,'New unrelated model/particle');
  const source=sourceRows.get(row.identity);assert(source,'Missing pinned authored particle');
  const n=structuredClone(row.cfg),o=structuredClone(previous.cfg),m=n.appearance;
  const bound=source.nativeAgeInterface.sizeY;
  assert(Number.isFinite(bound)&&bound>0&&Number.isInteger(bound));
  assert.deepEqual(m.sizeX,{function:'Linear',loop:false,keyframes:[{position:0,value:bound},{position:Math.fround(source.lifeSeconds),value:2*bound}]});
  assert.equal(m.sizeY,bound);assert.equal(m.sizeZ,bound);
  assert.equal(m.uniformScale,false);
  assert.equal(m.unk_er_f1_5,0,'Direct raw size-argument branch required');
  for(const a of ['X','Y','Z'])assert.equal(m['scaleVariation'+a],1);
  for(const field of ['sizeX','sizeY','sizeZ','unk_er_f1_5'])delete n.appearance[field],delete o.appearance[field];
  assert.deepEqual(n,o,'Non-size model, alpha, RGB, emitter or lifetime mutation');
  assert.deepEqual(row.source,previous.source,'Source position, birth or outer lifetime mutation');
  for(const t of [0,.05,.25,.5,.75,.95,1]){
    const x=Math.fround(bound+Math.fround(bound*t));
    const age=Math.fround(Math.fround(x/bound)-1);
    assert(Math.abs(age-t)<=3e-7,'Excess positive native-scale decoder drift');
  }
  results.push({uid:source.uid,key:row.key,bound,life:source.lifeSeconds,sourcePositionBirthEmitterLifeRgbAlphaExact:true});
}
const result={schema:recipe.schema,status:'MATRIX_CLOCK_TYPED_PRODUCER_AND_PROTECTED_TIMING_PASS',actualFxr:recipe.actualFxr,
  baselineFxr:recipe.baselineFxr,particles:results.length,models:results,emissionScheduleUnchanged:true,particleLifetimesUnchanged:true,
  visibilityAndNativeAlphaUnchanged:true,sourceTranslationsUnchanged:true,sourceGeometryIdsUnchanged:true,
  timeArgument:'Native ParticleAge seconds; same direct curve argument as existing model sizes',
  inverseScope:'Only RichModel.sizeX/sizeY/sizeZ and the explicit raw size-clock multiplier branch changed in the retained model/leaf; source-affine consumer replaces Mesh NodeSpin branches',
  runtimeVerified:false,boundary:'Requires source-aware VS and a nonzero orthogonal root with common scale; external nonuniform root/shear is outside this private contract.'};
await fs.writeFile(reportPath,JSON.stringify(result,null,2)+'\n');
console.log(JSON.stringify({status:result.status,particles:results.length}));
