import assert from 'node:assert/strict';
import { FXR } from '@cccode/fxr';
import { mkdtemp, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { serializeNightreignFXR, writeNightreignFXR } from '../index.mjs';

const folder = await mkdtemp(join(tmpdir(), 'fxr-roundtrip-'));
try {
  const source = new FXR(42);
  const check = await writeNightreignFXR(source, join(folder, 'test.fxr'));
  assert.deepEqual(serializeNightreignFXR(check), serializeNightreignFXR(source));
  console.log('FXR round trip passed');
} finally {
  await rm(folder, { recursive: true, force: true });
}
