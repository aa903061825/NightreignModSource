import fs from 'node:fs/promises';
import crypto from 'node:crypto';
import assert from 'node:assert/strict';
import {ActionData, FXR} from '@cccode/fxr';

const hash = bytes => crypto.createHash('sha256').update(bytes).digest('hex');
const scalar = value => {
  if (Number.isInteger(value)) return {value, storage: 'direct'};
  if (value && typeof value === 'object' && Number.isInteger(value.value)) return {value: value.value, storage: 'value-property'};
  return null;
};
const [configFile, reportFile] = process.argv.slice(2);
assert(configFile && reportFile, 'Usage: node Inspect-ResourceIds.mjs config.json report.json');
const cfg = JSON.parse((await fs.readFile(configFile, 'utf8')).replace(/^\uFEFF/, ''));
for (const key of Object.keys(cfg)) assert(['files', 'resources'].includes(key), `Unknown config field ${key}`);
assert(Array.isArray(cfg.files) && cfg.files.length > 0, 'files must be nonempty');
assert(Array.isArray(cfg.resources) && cfg.resources.length > 0, 'resources must be nonempty');
const wanted = new Map();
for (const item of cfg.resources) {
  const resourceType = Number(item.resourceType);
  const id = Number(item.id);
  const textureType = item.textureType == null ? null : String(item.textureType);
  assert(Number.isInteger(resourceType) && resourceType >= 0 && resourceType <= 3, 'Invalid resourceType');
  assert(Number.isInteger(id) && id >= 0, 'Invalid resource ID');
  if (resourceType === 0) assert(textureType && /^[a-z0-9]+$/i.test(textureType), 'Texture resources require textureType');
  else assert(textureType === null, 'Non-texture resources must not declare textureType');
  wanted.set(`${resourceType}:${id}:${textureType ?? ''}`, {resourceType, id, textureType});
}

const rows = [];
const failures = [];
for (const item of cfg.files) {
  assert(item && typeof item.path === 'string', 'Each file needs path');
  let bytes;
  let effect;
  try {
    bytes = await fs.readFile(item.path);
    effect = await FXR.read(item.path);
  } catch (error) {
    failures.push({identity: item.identity ?? null, path: item.path, error: String(error?.stack ?? error)});
    continue;
  }
  const actions = [...effect.root.walkActions(true)];
  const consumers = [];
  for (let actionIndex = 0; actionIndex < actions.length; actionIndex++) {
    const action = actions[actionIndex];
    const metadata = ActionData[action.type];
    if (!metadata) continue;
    for (const [property, definition] of Object.entries(metadata.props ?? {})) {
      if (!definition || typeof definition !== 'object' || !Object.prototype.hasOwnProperty.call(definition, 'resource')) continue;
      const resourceType = Number(definition.resource);
      const textureType = resourceType === 0 ? String(definition.textureType ?? '') : '';
      const resolved = scalar(action[property]);
      if (!resolved || !wanted.has(`${resourceType}:${resolved.value}:${textureType}`)) continue;
      consumers.push({
        actionIndex,
        actionType: action.type,
        property,
        storage: resolved.storage,
        resourceType,
        textureType: textureType || null,
        id: resolved.value,
      });
    }
  }
  if (consumers.length) rows.push({identity: item.identity ?? null, path: item.path, sha256: hash(bytes), actionCount: actions.length, consumers});
}
const report = {
  schema: 'EldenNR.FxrResourceConsumerInventory.v3',
  filesScanned: cfg.files.length,
  parsedFiles: cfg.files.length - failures.length,
  failedFiles: failures.length,
  matchedFiles: rows.length,
  failures,
  rows,
};
await fs.writeFile(reportFile, JSON.stringify(report, null, 2));
console.log(`FXR_RESOURCE_SCAN_PASS files=${cfg.files.length} parsed=${report.parsedFiles} failed=${report.failedFiles} matched=${rows.length}`);
