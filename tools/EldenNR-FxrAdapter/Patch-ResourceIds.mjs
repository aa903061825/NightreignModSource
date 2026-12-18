import fs from 'node:fs/promises';
import path from 'node:path';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {ActionData, FXR} from '@cccode/fxr';
import {writeNightreignFXR} from './index.mjs';

const hash = bytes => crypto.createHash('sha256').update(bytes).digest('hex');
const scalar = value => {
  if (Number.isInteger(value)) return {value, storage: 'direct'};
  if (value && typeof value === 'object' && Number.isInteger(value.value)) return {value: value.value, storage: 'value-property'};
  return null;
};
const setScalar = (action, property, storage, value) => {
  if (storage === 'direct') action[property] = value;
  else if (storage === 'value-property') action[property].value = value;
  else throw new Error(`Unsupported scalar storage ${storage}`);
};

const [configFile, reportFile] = process.argv.slice(2);
assert(configFile && reportFile, 'Usage: node Patch-ResourceIds.mjs config.json report.json');
const cfg = JSON.parse((await fs.readFile(configFile, 'utf8')).replace(/^\uFEFF/, ''));
if (cfg.preserveNativeStorage === true) {
  const {patchNativeResourceIds} = await import('./Patch-ResourceIdsNative.mjs');
  await patchNativeResourceIds(cfg, reportFile);
  process.exit(0);
}
for (const key of Object.keys(cfg)) {
  assert(['source', 'output', 'expectedSourceSha256', 'mapping', 'expectedCounts'].includes(key), `Unknown config field ${key}`);
}
assert(typeof cfg.source === 'string' && typeof cfg.output === 'string', 'source/output are required');
assert(path.resolve(cfg.source) !== path.resolve(cfg.output), 'In-place editing is forbidden');
try {
  await fs.access(cfg.output);
  throw new Error(`Output already exists: ${cfg.output}`);
} catch (error) {
  if (error.code !== 'ENOENT') throw error;
}

const sourceBytes = await fs.readFile(cfg.source);
assert.equal(hash(sourceBytes), String(cfg.expectedSourceSha256).toLowerCase(), 'Stale source hash');
assert(Array.isArray(cfg.mapping) && cfg.mapping.length > 0, 'mapping must be a nonempty array');
const mapping = new Map();
for (const edit of cfg.mapping) {
  assert(edit && typeof edit === 'object', 'Invalid mapping entry');
  for (const key of Object.keys(edit)) {
    assert(['resourceType', 'from', 'to', 'textureType'].includes(key), `Unknown mapping field ${key}`);
  }
  const resourceType = Number(edit.resourceType);
  const from = Number(edit.from);
  const to = Number(edit.to);
  const textureType = edit.textureType == null ? null : String(edit.textureType);
  assert(Number.isInteger(resourceType) && resourceType >= 0 && resourceType <= 3, 'Invalid resourceType');
  assert(Number.isInteger(from) && Number.isInteger(to) && from >= 0 && to >= 0 && from !== to, 'Invalid resource ID mapping');
  if (resourceType === 0) {
    assert(textureType && /^[a-z0-9]+$/i.test(textureType), 'Texture mappings require textureType');
  } else {
    assert(textureType === null, 'Non-texture mappings must not declare textureType');
  }
  const key = `${resourceType}:${from}:${textureType ?? ''}`;
  assert(!mapping.has(key), `Duplicate mapping ${key}`);
  mapping.set(key, {to, textureType});
}
assert.equal(
  new Set([...mapping.entries()].map(([key, value]) => `${key.split(':')[0]}:${value.to}:${value.textureType ?? ''}`)).size,
  mapping.size,
  'Mappings must be injective within each resource type/texture subtype',
);

const effect = await FXR.read(cfg.source);
const before = effect.toJSON();
const actions = [...effect.root.walkActions(true)];
const changes = [];
for (let actionIndex = 0; actionIndex < actions.length; actionIndex++) {
  const action = actions[actionIndex];
  const metadata = ActionData[action.type];
  if (!metadata) continue;
  for (const [property, definition] of Object.entries(metadata.props ?? {})) {
    if (!definition || typeof definition !== 'object' || !Object.prototype.hasOwnProperty.call(definition, 'resource')) continue;
    const resourceType = Number(definition.resource);
    const textureType = resourceType === 0 ? String(definition.textureType ?? '') : '';
    const resolved = scalar(action[property]);
    if (!resolved) continue;
    const key = `${resourceType}:${resolved.value}:${textureType}`;
    if (!mapping.has(key)) continue;
    const replacement = mapping.get(key).to;
    changes.push({
      actionIndex,
      actionType: action.type,
      property,
      storage: resolved.storage,
      resourceType,
      textureType: textureType || null,
      before: resolved.value,
      after: replacement,
    });
    setScalar(action, property, resolved.storage, replacement);
  }
}
assert(changes.length > 0, 'No selected resource consumers');
const counts = {};
for (const change of changes) {
  const key = `${change.resourceType}:${change.before}:${change.textureType ?? ''}`;
  counts[key] = (counts[key] ?? 0) + 1;
}
assert.deepEqual(counts, cfg.expectedCounts, 'Resource consumer count differs from declared exact scope');

await fs.mkdir(path.dirname(cfg.output), {recursive: true});
await writeNightreignFXR(effect, cfg.output);
const freshEffect = await FXR.read(cfg.output);
assert.deepEqual(freshEffect.toJSON(), effect.toJSON(), 'Fresh readback differs from intended typed semantics');
const freshActions = [...freshEffect.root.walkActions(true)];
assert.equal(freshActions.length, actions.length, 'Action count changed');
for (const change of changes) {
  const resolved = scalar(freshActions[change.actionIndex][change.property]);
  assert(resolved, 'Patched resource field became unreadable');
  assert.equal(resolved.value, change.after, 'Patched resource readback mismatch');
  setScalar(freshActions[change.actionIndex], change.property, resolved.storage, change.before);
}
assert.deepEqual(freshEffect.toJSON(), before, 'Non-resource semantics changed');

const outputBytes = await fs.readFile(cfg.output);
const report = {
  schema: 'EldenNR.FxrResourceIdPatch.v2',
  status: 'PASS',
  source: cfg.source,
  sourceSha256: hash(sourceBytes),
  output: cfg.output,
  outputSha256: hash(outputBytes),
  mapping: cfg.mapping,
  counts,
  changes,
  nonResourceSemanticsExact: true,
  freshReadback: true,
};
await fs.mkdir(path.dirname(reportFile), {recursive: true});
await fs.writeFile(reportFile, JSON.stringify(report, null, 2));
console.log(`FXR_RESOURCE_ONLY_PASS changes=${changes.length}`);
