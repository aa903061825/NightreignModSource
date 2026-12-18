import fs from 'node:fs';
import path from 'node:path';
import assert from 'node:assert/strict';
import {FXR,Game} from '../../../tools/CCCode-FXR/dist/fxr.js';
import {writeNightreignFXR} from '../../../tools/EldenNR-FxrAdapter/index.mjs';
const dir=path.resolve('assets'),map=JSON.parse(fs.readFileSync('data/fxmap.json'));
for (const [orig,id] of Object.entries(map)){
 const f=path.join(dir,'f'+String(id).padStart(9,'0')+'.fxr');
 let fx=await FXR.read(f),j=fx.toJSON();assert.equal(j.id,id);
 if(orig==='524491'){
  let count=0;
  function walk(x){if(x.type===2001){assert.equal(x.sfx,524490);x.sfx=map[x.sfx];count++} for (const n of x.nodes||[])walk(n)}
  walk(j.root);assert.equal(count,1);
  const file=path.join(dir,'nested',path.basename(f));fs.mkdirSync(path.dirname(file),{recursive:true});
  const checked=await writeNightreignFXR(FXR.fromJSON(j),file);
  assert.deepEqual(checked.toJSON(),j);
 }
}
