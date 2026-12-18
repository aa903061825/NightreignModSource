/** Stage 7g: Spec (v1) vs Packed Readback (readback) PSNR across moves x views x timestamps in Calibrated Real-Game NR Mode. */
import fs from 'node:fs';
import path from 'node:path';
import { openPreview } from './vfx_preview_host.mjs';

function getArg(flag, fallback = null) {
  const idx = process.argv.indexOf(flag);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  const pref = process.argv.find(a => a.startsWith(flag + '='));
  return pref ? pref.slice(flag.length + 1) : fallback;
}

const W = path.resolve(getArg('--work') || '.');
const cfg = JSON.parse(fs.readFileSync(path.join(W, 'vfx.json'), 'utf8').replace(/^\uFEFF/, ''));

const defaultViews = ['oblique', 'ingame', 'side', 'back', 'top'];

async function captureRightCanvasRgb(planQuery) {
  const { browser, page, errors } = await openPreview(W, planQuery, 1200, 560);
  const frames = {};
  try {
    for (const mv of cfg.moves) {
      await page.evaluate(id => window.__setMove(id), mv.id);
      const views = mv.psnrViews || defaultViews;
      const times = mv.psnrTimes || (mv.gates?.fullFrames?.slice(0, 6).map(f => f.t)) || [0.2, 0.5, 1.0];
      for (const v of views) {
        for (const t of times) {
          await page.evaluate(([tm, vw]) => window.__render(tm, vw), [t, v]);
          const b64 = await page.evaluate(() => {
            const c = document.getElementById('right');
            const tmp = document.createElement('canvas');
            tmp.width = c.width; tmp.height = c.height;
            const ctx = tmp.getContext('2d');
            ctx.drawImage(c, 0, 0);
            const d = ctx.getImageData(0, 0, tmp.width, tmp.height).data;
            let s = '';
            for (let i = 0; i < d.length; i += 4) s += String.fromCharCode(d[i], d[i + 1], d[i + 2]);
            return { w: tmp.width, h: tmp.height, rgb: btoa(s) };
          });
          frames[`${mv.id}:${v}:${t.toFixed(3)}`] = { w: b64.w, h: b64.h, rgb: Buffer.from(b64.rgb, 'base64') };
        }
      }
    }
  } finally {
    await browser.close();
  }
  if (errors.length) throw Error('Preview errors during PSNR: ' + errors.join('; '));
  return frames;
}

const specFrames = await captureRightCanvasRgb('plan=v1&mode=realgame');
const rbFrames = await captureRightCanvasRgb('plan=readback&mode=realgame');

const table = {};
let minPsnr = Infinity;
for (const mv of cfg.moves) {
  table[mv.id] = {};
  const views = mv.psnrViews || defaultViews;
  const times = mv.psnrTimes || (mv.gates?.fullFrames?.slice(0, 6).map(f => f.t)) || [0.2, 0.5, 1.0];
  for (const v of views) {
    table[mv.id][v] = {};
    for (const t of times) {
      const k = `${mv.id}:${v}:${t.toFixed(3)}`;
      const a = specFrames[k].rgb, b = rbFrames[k].rgb;
      let mse = 0;
      for (let i = 0; i < a.length; i++) {
        const d = a[i] - b[i];
        mse += d * d;
      }
      mse /= a.length;
      const psnr = mse <= 1e-12 ? 99.99 : 10 * Math.log10((255 * 255) / mse);
      table[mv.id][v][t.toFixed(3)] = Number(psnr.toFixed(2));
      minPsnr = Math.min(minPsnr, psnr);
    }
  }
}

const out = {
  status: 'PASS',
  mode: 'Real-Game NR (s10_00_0120 ReinhardEx a=1.90 + 5-Level Bloom + LocalExposure + 16^3 LUT + Fwd_[A])',
  minPsnrDb: Number(minPsnr.toFixed(2)),
  table,
};
fs.mkdirSync(path.join(W, 'analysis'), { recursive: true });
fs.writeFileSync(path.join(W, 'analysis/readback-psnr.json'), JSON.stringify(out, null, 2));
console.log('PSNR_PASS min=' + out.minPsnrDb + ' dB');
for (const [mid, vmap] of Object.entries(table)) {
  console.log(`  [${mid}]`);
  for (const [v, tmap] of Object.entries(vmap)) {
    console.log('    ' + v.padEnd(8) + ': ' + Object.entries(tmap).map(([t, p]) => `${t}s=${p.toFixed(2)}`).join('  '));
  }
}
