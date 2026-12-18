/** Stage 4/7h: Bundle multi-skill dual-pane preview into a single double-clickable standalone HTML file (file://, zero network). */
import fs from 'node:fs';
import path from 'node:path';
import zlib from 'node:zlib';

function getArg(flag, fallback = null) {
  const idx = process.argv.indexOf(flag);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  const pref = process.argv.find(a => a.startsWith(flag + '='));
  return pref ? pref.slice(flag.length + 1) : fallback;
}

const W = path.resolve(getArg('--work') || '.');
const TASK = path.resolve(W, '..');
const WORK_PREVIEW = path.join(W, 'preview');
const SHARED_PREVIEW = path.join(import.meta.dirname, 'preview');
const cfg = JSON.parse(fs.readFileSync(path.join(W, 'vfx.json'), 'utf8').replace(/^\uFEFF/, ''));
const planArg = getArg('--plan', 'readback');
const outHtml = getArg('--out') || path.join(TASK, cfg.standaloneName || '技能特效预览.html');

function resolvePreviewFile(rel) {
  for (const root of [WORK_PREVIEW, SHARED_PREVIEW]) {
    const fp = path.join(root, rel);
    if (fs.existsSync(fp) && fs.statSync(fp).isFile()) return fp;
  }
  throw Error('Missing preview file: ' + rel);
}

const htmlSrc = fs.readFileSync(resolvePreviewFile('index.html'), 'utf8');
const previewCfgPath = path.join(WORK_PREVIEW, 'preview_config.json');
const previewCfgRaw = fs.readFileSync(previewCfgPath, 'utf8');
const specPath = path.join(WORK_PREVIEW, `spec/${planArg}/spec.json`);
const spec = JSON.parse(fs.readFileSync(specPath, 'utf8'));
for (const texture of Object.values(spec.textures || {})) {
  if (texture.levelPack || texture.levels || texture.inlinePng || !texture.file) continue;
  const bytes = fs.readFileSync(path.join(path.dirname(specPath), texture.file));
  texture.inlinePng = 'data:image/png;base64,' + bytes.toString('base64');
}
const specGz = zlib.gzipSync(Buffer.from(JSON.stringify(spec), 'utf8'));

const gzMap = {
  'preview_config.json.gz': zlib.gzipSync(Buffer.from(previewCfgRaw, 'utf8')).toString('base64'),
  'spec/readback/spec.json.gz': specGz.toString('base64'),
};

for (const mv of cfg.moves) {
  const srcRel = `data/relink_source_${mv.id}.json.gz`;
  const motRel = `data/motion_pair_${mv.id}.json.gz`;
  gzMap[srcRel] = fs.readFileSync(path.join(WORK_PREVIEW, srcRel)).toString('base64');
  gzMap[motRel] = fs.readFileSync(path.join(WORK_PREVIEW, motRel)).toString('base64');
}

const inlineDataScript = `
(() => {
  const GZ_FILES = ${JSON.stringify(gzMap)};
  function b64ToBytes(b64) {
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }
  async function gunzipText(b64) {
    const gzBytes = b64ToBytes(b64);
    return new Response(new Blob([gzBytes]).stream().pipeThrough(new DecompressionStream('gzip'))).text();
  }
  const origFetch = window.fetch ? window.fetch.bind(window) : null;
  window.fetch = async (url, opts) => {
    const key = String(url).replace(/^\\.\\//, '').replace(/^\\/+/, '').split('?')[0];
    if (GZ_FILES[key]) {
      return new Response(b64ToBytes(GZ_FILES[key]), { status: 200, headers: { 'Content-Type': 'application/octet-stream' } });
    }
    if (key === 'preview_config.json') {
      return new Response(await gunzipText(GZ_FILES['preview_config.json.gz']), { status: 200, headers: { 'Content-Type': 'application/json' } });
    }
    if (key === 'spec/v1/spec.json' || key === 'spec/readback/spec.json') {
      return new Response(await gunzipText(GZ_FILES['spec/readback/spec.json.gz']), { status: 200, headers: { 'Content-Type': 'application/json' } });
    }
    if (origFetch) return origFetch(url, opts);
    throw Error('Standalone offline mode cannot fetch: ' + key);
  };
})();
`;

let bundled = htmlSrc.replace(/<script src="([^"]+)"><\/script>/g, (_m, rel) => {
  const full = resolvePreviewFile(rel);
  const code = fs.readFileSync(full, 'utf8').replace(/<\/script/gi, '<\\/script');
  return `<script>\n/* ${rel} */\n${code}\n</script>`;
});

const firstScriptIdx = bundled.indexOf('<script>');
if (firstScriptIdx < 0) throw Error('No <script> tag found in index.html');
bundled = bundled.slice(0, firstScriptIdx)
  + `<script>\n${inlineDataScript.replace(/<\/script/gi, '<\\/script')}\n</script>\n`
  + bundled.slice(firstScriptIdx);

fs.writeFileSync(outHtml, bundled, 'utf8');
const mb = (fs.statSync(outHtml).size / 1e6).toFixed(2);
console.log(`STANDALONE_HTML_OK: ${outHtml} (${mb} MB, moves=${cfg.moves.length}, plan=${planArg})`);
