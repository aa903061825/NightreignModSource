import fs from 'node:fs/promises';
import assert from 'node:assert/strict';
import {FXR, Game} from '@cccode/fxr';

/** Serialize typed FXR data for NR, retaining Unk10500 simulation prewarm time.
 * The installed library converts NR seconds to frames itself. Validate the
 * frame boundary without applying that conversion a second time. Parsed
 * target readback must still be performed on use.
 */
export function serializeNightreignFXR(effect) {
  for (const action of effect.root.walkActions(true)) {
    if (action.type !== 10500) continue;
    const seconds=action.initialSimulationTime, frames=Math.round(seconds*30);
    assert.ok(Number.isFinite(seconds)&&seconds>=0&&Math.abs(seconds*30-frames)<1e-4,'NR simulation time is not an exact frame count');
  }
  return Buffer.from(effect.toArrayBuffer(Game.Nightreign));
}

/** Write an isolated output and check complete typed semantics before commit. */
export async function writeNightreignFXR(effect, outputPath) {
  const expected=effect.toJSON(),bytes=serializeNightreignFXR(effect),temporary=outputPath+`.tmp-${process.pid}`;
  try {
    await fs.writeFile(temporary,bytes);const check=await FXR.read(temporary);
    assert.deepEqual(check.toJSON(),expected,'NR FXR typed readback differs');
    assert.deepEqual(serializeNightreignFXR(check),bytes,'NR FXR serialization is not deterministic');
    await fs.rename(temporary,outputPath);
    return check;
  } catch(error) {await fs.rm(temporary,{force:true});throw error;}
}
