/** Stage 7i: Verify standalone single-file HTML via file:// (0 console/GL errors, multi-skill switch, modes, views, axes). */
import fs from 'node:fs';
import path from 'node:path';
import { pathToFileURL } from 'node:url';
import { launchHeadlessChromium } from './vfx_preview_host.mjs';

function getArg(flag, fallback = null) {
  const idx = process.argv.indexOf(flag);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  const pref = process.argv.find(a => a.startsWith(flag + '='));
  return pref ? pref.slice(flag.length + 1) : fallback;
}

const W = path.resolve(getArg('--work') || '.');
const TASK = path.resolve(W, '..');
const cfg = JSON.parse(fs.readFileSync(path.join(W, 'vfx.json'), 'utf8').replace(/^\uFEFF/, ''));
const htmlPath = path.resolve(getArg('--html') || path.join(TASK, cfg.standaloneName || '技能特效预览.html'));
const url = pathToFileURL(htmlPath).href;

const browser = await launchHeadlessChromium();
const page = await browser.newPage({ viewport: { width: 1280, height: 620 } });
const errors = [];
page.on('pageerror', e => errors.push(String(e)));
page.on('console', m => { if (m.type() === 'error') errors.push(m.text()); });

try {
  await page.goto(url);
  await page.waitForFunction(() => window.__ready || window.__failed, null, { timeout: 90000 });
  const failed = await page.evaluate(() => window.__failed);
  if (failed) throw Error('Standalone failed: ' + failed);

  const initCheck = await page.evaluate(() => ({
    move: document.getElementById('move')?.value,
    moves: [...(document.getElementById('move')?.options || [])].map(o => o.value + ':' + o.text),
    renderMode: document.getElementById('renderMode').value,
    views: [...document.getElementById('view').options].map(o => o.value + ':' + o.text),
    speeds: [...document.getElementById('speed').options].map(o => o.value + ':' + o.text),
    stats: window.__stats(),
  }));
  console.log('STANDALONE_INIT:', JSON.stringify(initCheck));
  if (initCheck.renderMode !== 'realgame') throw Error('Default renderMode must be realgame, got: ' + initCheck.renderMode);
  if (initCheck.stats.rightMode !== 'nr_reinhardex_bloom5_lut3d') throw Error('Expected nr_reinhardex_bloom5_lut3d, got: ' + initCheck.stats.rightMode);

  for (const sp of ['1', '0.25']) await page.selectOption('#speed', sp);
  await page.evaluate(() => window.__setAxes(true));
  await page.evaluate(() => window.__setAxes(false));

  for (const m of ['realgame_dark', 'legacy', 'realgame']) {
    await page.selectOption('#renderMode', m);
    await page.evaluate(() => window.__render(window.__stats().time, 'oblique'));
    const st = await page.evaluate(() => window.__stats());
    if (m === 'legacy' && st.rightMode !== 'linear_srgb_16f') throw Error('Legacy toggle failed: ' + st.rightMode);
    if (m === 'realgame' && st.rightMode !== 'nr_reinhardex_bloom5_lut3d') throw Error('Realgame toggle failed: ' + st.rightMode);
  }

  fs.mkdirSync(path.join(W, 'analysis'), { recursive: true });
  const shots = [];
  for (const mv of cfg.moves) {
    if (cfg.moves.length > 1) {
      await page.selectOption('#move', mv.id);
      await page.waitForFunction(id => window.__stats().move === id && window.__ready, mv.id, { timeout: 60000 });
    }
    const tShot = mv.defaultTime ?? 0.5;
    for (const v of ['oblique', 'ingame']) {
      await page.selectOption('#view', v);
      await page.evaluate(([tm, vw]) => window.__render(tm, vw), [tShot, v]);
      const spath = path.join(W, 'analysis', `standalone_${mv.id}_${v}_${tShot.toFixed(2)}.png`);
      await page.screenshot({ path: spath });
      shots.push(spath);
    }
    for (const v of ['side', 'back', 'top']) {
      await page.evaluate(([tm, vw]) => window.__render(tm, vw), [tShot, v]);
    }
  }

  const finalStats = await page.evaluate(() => window.__stats());
  console.log('STANDALONE_FINAL:', JSON.stringify(finalStats), 'consoleErrors=', errors.length);
  if (errors.length) throw Error('Console errors: ' + errors.join('; '));
  if (finalStats.glErrors.some(x => x !== 0)) throw Error('GL errors: ' + JSON.stringify(finalStats.glErrors));

  fs.writeFileSync(path.join(W, 'analysis/standalone-verify.json'), JSON.stringify({
    status: 'PASS', file: htmlPath, bytes: fs.statSync(htmlPath).size,
    url, initCheck, finalStats, shots, consoleErrors: errors,
  }, null, 2));
  console.log('STANDALONE_VERIFY_PASS');
} finally {
  await browser.close();
}
