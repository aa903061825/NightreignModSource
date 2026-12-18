// Reference shots from the UnityAssetViewer /preview page (read-only use of the viewer).
// usage: node viewer_shots.mjs OUT_DIR GAME SKILL PHASE TIMES VIEWS [W H]
//   TIMES: comma list of seconds or "a:b:step"; VIEWS: comma list of default,overview,front,top
//   Saves the canvas only, with the viewer's Relink post-process (game look) on.
// Output: OUT_DIR/<phase>_<view>_<t>.png + shots.json (phase duration, errors)
import fs from 'node:fs';
import path from 'node:path';
import { createRequire } from 'node:module';
const require = createRequire(import.meta.url);
const { chromium } = require('playwright');

const [out, game, skill, phase, timesArg, viewsArg, W = '2200', H = '1400'] = process.argv.slice(2);
if (!viewsArg) { console.error('usage: node viewer_shots.mjs OUT GAME SKILL PHASE TIMES VIEWS [W H]'); process.exit(2); }
fs.mkdirSync(out, { recursive: true });
const parseTimes = s => s.includes(':') ? (([a, b, st]) => { const r = []; for (let t = a; t <= b + 1e-9; t += st) r.push(+t.toFixed(3)); return r; })(s.split(':').map(Number)) : s.split(',').map(Number);
const times = parseTimes(timesArg), views = viewsArg.split(',');
const base = process.env.NR_VIEWER_URL;
if (!base) throw new Error('Set NR_VIEWER_URL to the preview endpoint');
const CHROME = process.env.CHROME_PATH || chromium.executablePath();
const browser = await chromium.launch({ executablePath: CHROME, headless: true, args: ['--no-proxy-server', '--use-angle=d3d11', '--ignore-gpu-blocklist'] });
const page = await browser.newPage({ viewport: { width: +W, height: +H } });
const errors = []; page.on('pageerror', e => errors.push(String(e))); page.on('crash', () => console.error('PAGE CRASH')); browser.on('disconnected', () => console.error('BROWSER GONE'));
const result = { game, skill, phase, shots: [] };
for (const view of views) {
  const q = new URLSearchParams({ game, skill, phase, time: '0' }); if (view === 'front' || view === 'top') q.set('view', view);
  for (let attempt = 0; ; attempt++) {
    try { await page.goto(`${base}?${q}`, { timeout: 180000, waitUntil: 'domcontentloaded' }); break; }
    catch (e) { if (attempt >= 1) throw e; console.error('retry', view, String(e.message).slice(0, 120)); }
  }
  await page.waitForFunction(() => window.VFX_RESOURCE_PREVIEW?.ready || window.VFX_RESOURCE_PREVIEW?.error, null, { timeout: 120000 });
  const err = await page.evaluate(() => window.VFX_RESOURCE_PREVIEW.error);
  if (err) { console.error('preview error', err); process.exit(1); }
  result.duration = await page.evaluate(() => window.VFX_VIEWER.state.duration);
  result.unrendered = await page.evaluate(() => window.VFX_VIEWER.state.unrenderedLayers);
  await page.evaluate(() => window.VFX_VIEWER.setGameLook?.(true));
  if (view === 'overview') await page.click('#relinkOverview');
  for (const t of times) {
    if (t > result.duration) continue;
    await page.evaluate(tm => window.VFX_VIEWER.seek(tm), t);
    await page.waitForTimeout(150);
    const file = path.join(out, `${phase.replace(/[^\w.-]+/g, '_')}_${view}_${t.toFixed(2)}.png`);
    await page.locator('#canvas').screenshot({ path: file });
    result.shots.push({ view, t, file });
  }
}
result.errors = errors;
fs.writeFileSync(path.join(out, `shots-${phase.replace(/[^\w.-]+/g, '_')}.json`), JSON.stringify(result, null, 1));
console.log('OK', phase, 'duration', result.duration, 'shots', result.shots.length, 'errors', errors.length, 'unrendered', JSON.stringify(result.unrendered));
await browser.close();
