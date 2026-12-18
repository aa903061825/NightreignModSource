import fs from 'node:fs/promises';
import assert from 'node:assert/strict';
import {createHash} from 'node:crypto';
import {FXR,Game} from '@cccode/fxr';

// Replay the component's recorded ER-format visual-only glyph scaling. Input
// remains an immutable accepted binder member; only the supplied output writes.
const [input,output,factorText,sourceHash,acceptedHash]=process.argv.slice(2);
assert.ok(input&&output&&factorText&&sourceHash&&acceptedHash,'input output factor sourceSha256 acceptedSha256 required');
assert.notEqual(input,output,'Source cannot be overwritten');
const sha=b=>createHash('sha256').update(b).digest('hex');
const before=await fs.readFile(input);
assert.equal(sha(before),sourceHash,'Source identity mismatch');
const factor=Number(factorText);
assert.ok(Number.isFinite(factor)&&factor>0,'Invalid scale factor');
const fxr=await FXR.read(input),refs=JSON.stringify(fxr.getReferences());
fxr.root.scale(factor);
const bytes=Buffer.from(fxr.toArrayBuffer(Game.EldenRing));
assert.equal(sha(bytes),acceptedHash,'Recorded scaled member identity mismatch');
await fs.writeFile(output,bytes);
const check=await FXR.read(output);
assert.equal(sha(Buffer.from(check.toArrayBuffer(Game.EldenRing))),acceptedHash,'Serialized readback mismatch');
assert.equal(JSON.stringify(check.getReferences()),refs,'Scaling changed FXR references');
console.log(JSON.stringify({status:'PASS',sourceSha256:sourceHash,acceptedSha256:acceptedHash,factor,readback:'EXACT_RECORDED_IDENTITY_AND_REFERENCE_SET'}));
