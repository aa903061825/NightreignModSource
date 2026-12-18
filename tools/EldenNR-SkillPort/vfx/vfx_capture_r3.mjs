/** Visual/Motion MP4 & Contact-Sheet Capture Tool for SkillPort VFX.
 *
 * Modes:
 *   --mode=layers    : Side-by-side (原作单层 | NR 单层) MP4 and sampled comparisons per layer.
 *   --mode=composite : 3-column (原作 Relink | v2 封包回读 | v3 封包回读) MP4 at 1.0x & 0.5x + contact-sheet PNG.
 *
 * Usage:
 *   node vfx_capture_r3.mjs --work=<WORK/vfx> --mode=layers --move=xian --plan=v1 --view=oblique
 *   node vfx_capture_r3.mjs --work=<WORK/vfx> --mode=composite --move=xian --plan=readback --v2plan=v2_baseline_readback
 */
import fs from 'node:fs';
import path from 'node:path';
import os from 'node:os';
import { spawn } from 'node:child_process';
import { launchHeadlessChromium } from './vfx_preview_host.mjs';

const SHARED_PREVIEW = path.join(import.meta.dirname, 'preview');
const FFMPEG_CANDIDATES = [
  process.env.FFMPEG_PATH || 'ffmpeg',
  'ffmpeg',
];
const FFMPEG = FFMPEG_CANDIDATES.find(p => p === 'ffmpeg' || fs.existsSync(p));

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.gz': 'application/octet-stream',
  '.png': 'image/png',
};

function getArg(flag, fallback = null) {
  const idx = process.argv.indexOf(flag);
  if (idx >= 0 && idx + 1 < process.argv.length) return process.argv[idx + 1];
  const pref = process.argv.find(a => a.startsWith(flag + '='));
  return pref ? pref.slice(flag.length + 1) : fallback;
}

const W = path.resolve(getArg('--work') || '.');
const mode = getArg('--mode', 'layers');
const onlyMove = getArg('--move', null);
const planV3 = getArg('--plan', 'v1');
const planV2 = getArg('--v2plan', 'v2_baseline_readback');
const renderMode = getArg('--rmode', 'realgame');
const viewArg = getArg('--view', 'oblique');
const outDir = path.resolve(getArg('--out', path.join(W, 'analysis/r3')));
const onlyLayersArg = getArg('--layers', null); // comma-separated e.g. "1022:L02,1022:L13"
const fpsOut = Number(getArg('--fps', '30'));
const maxLayerSpan = Number(getArg('--max-span', 'Infinity'));
const noMp4 = process.argv.includes('--no-mp4');
const flightProfile = getArg('--flight-profile');
const flightLayer = Number(getArg('--flight-layer', '-1'));
const flightPlan = getArg('--baseline-plan', 'v3_r3c_baseline');
const requestedShots = getArg('--flight-shots')?.split(',').map(Number);

const wide = Number(getArg('--width', '1152'));
const high = Number(getArg('--height', '584'));

fs.mkdirSync(outDir, { recursive: true });
const cfg = JSON.parse(fs.readFileSync(path.join(W, 'vfx.json'), 'utf8').replace(/^\uFEFF/, ''));
const targetMoves = onlyMove ? cfg.moves.filter(m => m.id === onlyMove) : cfg.moves;
if (!targetMoves.length) throw Error('No matching move for --move=' + onlyMove);

async function openTab(browser, vfxDir, query, width, height) {
  const workPreview = path.join(vfxDir, 'preview');
  const page = await browser.newPage({ viewport: { width, height } });
  const errors = [];
  page.on('pageerror', e => errors.push(String(e)));
  page.on('console', m => { if (m.type() === 'error') errors.push(m.text()); });
  await page.route('http://skillport.local/**', r => {
    const rel = decodeURIComponent(new URL(r.request().url()).pathname).replace(/^\/+/, '');
    for (const root of [workPreview, SHARED_PREVIEW]) {
      const fp = path.join(root, rel);
      if (fs.existsSync(fp) && fs.statSync(fp).isFile()) {
        return r.fulfill({ body: fs.readFileSync(fp), contentType: MIME[path.extname(fp)] || 'application/octet-stream' });
      }
    }
    return r.fulfill({ status: 404, body: '' });
  });
  await page.goto('http://skillport.local/index.html?capture=1&' + query);
  await page.waitForFunction(() => window.__ready || window.__failed, null, { timeout: 90000 });
  const failed = await page.evaluate(() => window.__failed);
  if (failed) throw Error(failed);
  await page.evaluate(() => {
    const target = document.createElement('canvas');
    const context = target.getContext('2d');
    window.capturePanels = panels => {
      const sources = panels.map(([id]) => document.getElementById(id));
      target.width = sources.reduce((sum, c) => sum + c.width, 0);
      target.height = Math.max(...sources.map(c => c.height));
      let x = 0;
      for (const [index, [, label]] of panels.entries()) {
        const canvas = sources[index];
        context.drawImage(canvas, x, 0);
        context.font = '13px "Microsoft YaHei UI", sans-serif';
        context.fillStyle = 'rgba(12, 15, 21, 0.85)';
        context.fillRect(x, 0, canvas.width, 22);
        context.fillStyle = '#fff';
        context.fillText(label, x + 8, 16, canvas.width - 16);
        x += canvas.width;
      }
      return target.toDataURL('image/jpeg', 0.91).split(',')[1];
    };
    const sample = document.createElement('canvas');
    sample.width = 192;
    sample.height = 110;
    const pixels = sample.getContext('2d', { willReadFrequently: true });
    const snapshot = id => {
      pixels.drawImage(document.getElementById(id), 0, 0, sample.width, sample.height);
      return pixels.getImageData(0, 0, sample.width, sample.height).data;
    };
    window.layerMetrics = (t, view) => {
      const images = ['left', 'right'].map(snapshot);
      window.__renderIsolated(t, view, [], [], [], []);
      const background = ['left', 'right'].map(snapshot);
      const totals = [0, 1].map(() => ({ area: 0, rgb: [0, 0, 0], luma: 0, dark: 0, energy: 0 }));
      let intersection = 0, union = 0;
      for (let i = 0; i < images[0].length; i += 4) {
        const present = [false, false];
        for (let side = 0; side < 2; side++) {
          const delta = [0, 1, 2].map(c => (images[side][i + c] - background[side][i + c]) / 255);
          const contrast = Math.max(...delta.map(Math.abs));
          if (contrast < 0.035) continue;
          const total = totals[side];
          present[side] = true;
          const luma = delta[0] * 0.2126 + delta[1] * 0.7152 + delta[2] * 0.0722;
          total.area++;
          total.energy += contrast;
          total.luma += luma;
          if (luma < -0.015) total.dark++;
          for (let c = 0; c < 3; c++) total.rgb[c] += delta[c];
        }
        if (present[0] || present[1]) union++;
        if (present[0] && present[1]) intersection++;
      }
      return { t, totals, iou: union ? intersection / union : null };
    };
  });
  return { page, errors };
}

function spawnFfmpegMjpeg(outPath, fps) {
  const proc = spawn(FFMPEG, [
    '-y', '-loglevel', 'error',
    '-f', 'image2pipe', '-vcodec', 'mjpeg', '-framerate', String(fps), '-i', '-',
    '-vf', 'pad=ceil(iw/2)*2:ceil(ih/2)*2',
    '-c:v', 'libx264', '-pix_fmt', 'yuv420p', '-crf', '20', '-preset', 'fast', '-movflags', '+faststart',
    outPath,
  ], { stdio: ['pipe', 'ignore', 'pipe'] });
  let errTxt = '';
  proc.stderr.on('data', d => { errTxt += d.toString(); });
  const done = new Promise((res, rej) => {
    proc.on('close', code => code === 0 ? res() : rej(new Error(`ffmpeg exit ${code}: ${errTxt}`)));
  });
  return {
    write(buf) {
      if (!proc.stdin.write(buf)) return new Promise(r => proc.stdin.once('drain', r));
      return Promise.resolve();
    },
    async close() { proc.stdin.end(); await done; },
  };
}

function makeContactSheet(imgBuffers, outPngPath, cols = 2) {
  if (!imgBuffers.length) return Promise.resolve();
  const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'skillport-sheet-'));
  const paths = imgBuffers.map((b, i) => {
    const p = path.join(tmpDir, `f_${i}.jpg`);
    fs.writeFileSync(p, b);
    return p;
  });
  return new Promise((res, rej) => {
    const py = spawn('py', ['-3.11', '-c', `
import sys, math
from PIL import Image
paths = sys.argv[2:-1]
cols = int(sys.argv[1])
out_p = sys.argv[-1]
ims = [Image.open(p) for p in paths]
w, h = ims[0].size
rows = math.ceil(len(ims) / cols)
canvas = Image.new("RGB", (w * cols, h * rows), (16, 20, 28))
for i, im in enumerate(ims):
    canvas.paste(im, ((i % cols) * w, (i // cols) * h))
canvas.save(out_p)
`, String(cols), ...paths, outPngPath], { stdio: ['ignore', 'ignore', 'pipe'] });
    let e = '';
    py.stderr.on('data', d => { e += d.toString(); });
    py.on('close', code => {
      for (const p of paths) { try { fs.unlinkSync(p); } catch {} }
      try { fs.rmdirSync(tmpDir); } catch {}
      code === 0 ? res() : rej(new Error('sheet err: ' + e));
    });
  });
}

// Persistent Python Pillow 3-column horizontal stitcher for composite mode
function createTripleStitcher() {
  const py = spawn('py', ['-3.11', '-u', '-c', `
import io, struct, sys
from PIL import Image
inp = sys.stdin.buffer
out = sys.stdout.buffer
while True:
    hdr = inp.read(12)
    if len(hdr) < 12:
        break
    l0, l1, l2 = struct.unpack('<III', hdr)
    b0 = inp.read(l0)
    b1 = inp.read(l1)
    b2 = inp.read(l2)
    i0 = Image.open(io.BytesIO(b0)).convert('RGB')
    i1 = Image.open(io.BytesIO(b1)).convert('RGB')
    i2 = Image.open(io.BytesIO(b2)).convert('RGB')
    h = max(i0.height, i1.height, i2.height)
    c = Image.new('RGB', (i0.width + i1.width + i2.width, h), (16, 20, 28))
    c.paste(i0, (0, 0))
    c.paste(i1, (i0.width, 0))
    c.paste(i2, (i0.width + i1.width, 0))
    buf = io.BytesIO()
    c.save(buf, format='JPEG', quality=92)
    data = buf.getvalue()
    out.write(struct.pack('<I', len(data)))
    out.write(data)
    out.flush()
`], { stdio: ['pipe', 'pipe', 'pipe'] });
  let err = '';
  py.stderr.on('data', d => { err += d.toString(); });
  let buf = Buffer.alloc(0);
  const waiters = [];
  py.stdout.on('data', chunk => {
    buf = Buffer.concat([buf, chunk]);
    while (waiters.length && buf.length >= 4) {
      const sz = buf.readUInt32LE(0);
      if (buf.length < 4 + sz) break;
      const frame = buf.subarray(4, 4 + sz);
      buf = buf.subarray(4 + sz);
      waiters.shift()(Buffer.from(frame));
    }
  });
  return {
    stitch(b0, b1, b2) {
      return new Promise((res, rej) => {
        if (py.exitCode !== null) return rej(new Error('stitcher exited: ' + err));
        waiters.push(res);
        const h = Buffer.alloc(12);
        h.writeUInt32LE(b0.length, 0);
        h.writeUInt32LE(b1.length, 4);
        h.writeUInt32LE(b2.length, 8);
        py.stdin.write(Buffer.concat([h, b0, b1, b2]));
      });
    },
    close() { py.stdin.end(); },
  };
}

// Compute active time window & grouped NR keys per unique Relink layer from converter report + spec.json
function buildLayerCatalog(moveId, sourceWindows) {
  const rep = JSON.parse(fs.readFileSync(path.join(W, 'analysis/r3-converter-report.json'), 'utf8'));
  const spec = JSON.parse(fs.readFileSync(path.join(W, 'preview/spec', planV3, 'spec.json'), 'utf8'));
  const mv = cfg.moves.find(m => m.id === moveId);
  const taeByFxr = Object.fromEntries((mv.taeSchedule || []).map(e => [Number(e.fxrId), e]));
  const byGroup = Object.fromEntries((spec.groups || []).map(g => [g.key, g]));

  // Group converter report entries by unique (layer) within this move, keeping first active window
  const map = new Map();
  for (const row of rep.layers || []) {
    if (row.move !== moveId) continue;
    if (['non_geometric', 'surface_conditional_raycast'].includes(row.status)) continue;
    const gkeys = row.groups || (row.group ? [row.group] : []);
    const tae = taeByFxr[Number(row.probe)];
    if (!tae) continue;
    const lkey = row.layer; // e.g. "1022:L13"
    if (!map.has(lkey)) {
      map.set(lkey, {
        layer: lkey,
        prof: lkey.split(':')[0],
        lidx: Number(lkey.split(':L')[1]),
        status: row.status,
        nrNode: row.nrNode,
        shader: row.shader || '',
        geom: row.geom || '',
        gaps: row.gaps || [],
        probe: Number(row.probe),
        tStart: Infinity,
        tEnd: -Infinity,
        groups: [],
        fxrIds: new Set(),
      });
    }
    const item = map.get(lkey);
    item.fxrIds.add(Number(row.probe));
    if (gkeys.length) item.status = row.status;
    for (const gk of gkeys) {
      item.groups.push(gk);
      const g = byGroup[gk];
      if (!g) continue;
      const dly = Number(g.emission?.delay || 0);
      const life = Array.isArray(g.native?.life) ? Math.max(...g.native.life) : Number(g.native?.life || 0.4);
      const dur = Number(g.emission?.duration || 0) + life;
      const t0 = Number(tae.start) + dly;
      const t1 = Math.min(Number(tae.end), t0 + dur);
      // Anchor layer clip around FIRST occurrence if the same profile (like 1022) repeats across waves
      if (t0 < item.tStart) {
        item.tStart = t0;
        item.tEnd = Math.min(mv.duration, t1 + 0.05);
      }
    }
  }
  for (const [layer, source] of sourceWindows) {
    if (!map.has(layer)) {
      const [prof, index] = layer.split(':L');
      map.set(layer, { layer, prof, lidx: Number(index), status: 'no_nr_node',
        tStart: Infinity, tEnd: -Infinity, groups: [], fxrIds: new Set(), gaps: [] });
    }
    map.get(layer).source = source;
  }
  return [...map.values()].map(x => {
    const t0 = Math.min(x.tStart, x.source?.start ?? Infinity);
    const t1 = Math.max(x.tEnd, x.source?.end ?? -Infinity);
    const start = Number.isFinite(t0) ? Math.max(0, t0 - 1 / 30) : 0;
    return { ...x, fxrIds: [...x.fxrIds], tStart: start,
      tEnd: Math.min(mv.duration, start + maxLayerSpan, Math.max(start + 0.25, t1 + 1 / 30)) };
  }).sort((a, b) => a.layer.localeCompare(b.layer));
}

function validBounds(o) {
  return o.boxMin.every((v, i) => Number.isFinite(v) && Number.isFinite(o.boxMax[i]) && v <= o.boxMax[i]);
}

function fitCaptureCamera(objects, direction, aspect, fov = 42) {
  const bounds = objects.filter(validBounds);
  if (!bounds.length) return null;
  const axes = [0, 1, 2];
  const lo = axes.map(i => Math.min(...bounds.map(o => o.boxMin[i])));
  const hi = axes.map(i => Math.max(...bounds.map(o => o.boxMax[i])));
  const center = axes.map(i => (lo[i] + hi[i]) / 2);
  const unit = a => { const length = Math.hypot(...a); return length > 1e-5 ? a.map(v => v / length) : [0, 0, 1]; };
  const eye = unit(direction);
  const horizontal = unit([eye[2], 0, -eye[0]]);
  const vertical = [eye[1] * horizontal[2], eye[2] * horizontal[0] - eye[0] * horizontal[2], -eye[1] * horizontal[0]];
  const dot = (a, b) => a.reduce((sum, x, i) => sum + x * b[i], 0);
  const tanV = Math.tan(fov * Math.PI / 360);
  let distance = 1.4;
  for (let mask = 0; mask < 8; mask++) {
    const corner = axes.map(i => ((mask & (1 << i)) ? hi[i] : lo[i]) - center[i]);
    const fit = Math.max(Math.abs(dot(corner, horizontal)) / (tanV * aspect), Math.abs(dot(corner, vertical)) / tanV);
    distance = Math.max(distance, dot(corner, eye) + 1.13 * fit + 0.25);
  }
  return { target: center, off: eye.map(v => v * distance), fov };
}

function layerOf(o) {
  return o.profile.split(':').at(-1) + ':L' + String(o.layer).padStart(2, '0');
}

const browser = await launchHeadlessChromium();
try {
  if (mode === 'layers') {
    const layersOut = path.join(outDir, 'layers');
    fs.mkdirSync(layersOut, { recursive: true });
    const { page, errors } = await openTab(browser, W, `plan=${planV3}&view=${viewArg}&time=0.0&mode=${renderMode}`, wide, high);
    const summaryRows = [];

    for (const mv of targetMoves) {
      await page.evaluate(id => window.__setMove(id), mv.id);
      const sourceWindows = new Map();
      const timeline = [];
      const scanHz = 30;
      const aspect = await page.evaluate(() => {
        const c = document.getElementById('left');
        return c.width / c.height;
      });
      const direction = mv.views?.[viewArg]?.off || [5.8, 4.4, 7.2];
      await page.evaluate(() => window.__setCaptureCamera(null));
      // Scan both sides so even an offscreen or moving layer has a world-space camera target.
      for (let frame = 0; frame <= Math.ceil(mv.duration * scanHz); frame++) {
        const time = frame / scanHz;
        const state = await page.evaluate(([t, v]) => window.__inspectState(t, v), [time, viewArg]);
        state.left = state.left.filter(o => Number.isInteger(o.layer) && o.profile && (o.col?.[3] ?? 1) > 0.001);
        timeline.push(state);
        for (const layer of new Set(state.left.map(layerOf))) {
          const entry = sourceWindows.get(layer) ?? { start: time, end: time };
          entry.end = time;
          sourceWindows.set(layer, entry);
        }
      }
      let catalog = buildLayerCatalog(mv.id, sourceWindows);
      if (onlyLayersArg) {
        const allow = new Set(onlyLayersArg.split(',').map(s => s.trim()));
        catalog = catalog.filter(c => allow.has(c.layer));
      }
      console.log(`[layers] move=${mv.id} plan=${planV3} view=${viewArg} layers=${catalog.length}`);
      for (const item of catalog) {
        const leftPat = [`${item.prof} / layer ${item.lidx} `];
        const safeName = `${mv.id}_${item.prof}_L${String(item.lidx).padStart(2, '0')}`;
        const mp4Path = path.join(layersOut, `${safeName}.mp4`);
        const sheetPath = path.join(layersOut, `${safeName}_sheet.png`);
        const span = Math.max(0.20, item.tEnd - item.tStart);
        const nFrames = noMp4 ? 6 : Math.max(5, Math.round(span * fpsOut) + 1);
        const ff = noMp4 ? null : spawnFfmpegMjpeg(mp4Path, fpsOut);
        const keyBufs = [];
        const measurements = [];
        const coverage = { fitted: 0, fallback: 0, sourceBounds: 0, nrBounds: 0 };
        const groups = new Set(item.groups);
        const fxrs = new Set(item.fxrIds);
        const frames = timeline.map(state => ({
          left: state.left.filter(o => layerOf(o) === item.layer && validBounds(o)),
          right: state.right.filter(o => groups.has(o.group) && (!fxrs.size || fxrs.has(o.fxrId)) && validBounds(o)),
        }));
        const cameras = frames.map(frame => fitCaptureCamera([...frame.left, ...frame.right], direction, aspect));
        const active = cameras.flatMap((camera, i) => camera ? [i] : []);
        const at = Array.from({ length: nFrames }, (_, i) => item.tStart + span * i / (nFrames - 1));
        const tickAt = t => Math.min(frames.length - 1, Math.round(t * scanHz));
        const available = at.flatMap((t, i) => cameras[tickAt(t)] ? [i] : []);
        const keysFrom = available.length ? available : at.map((_, i) => i);
        const keyIdx = new Set(Array.from({ length: Math.min(6, keysFrom.length) },
          (_, k) => keysFrom[Math.round(k * (keysFrom.length - 1) / Math.max(1, Math.min(6, keysFrom.length) - 1))]));
        for (let fi = 0; fi < nFrames; fi++) {
          const t = at[fi];
          const tick = Math.min(frames.length - 1, Math.round(t * scanHz));
          const before = frames[Math.min(frames.length - 1, Math.floor(t * scanHz))];
          const after = frames[Math.min(frames.length - 1, Math.ceil(t * scanHz))];
          const leftBounds = [...before.left, ...after.left];
          const rightBounds = [...before.right, ...after.right];
          if (leftBounds.length) coverage.sourceBounds++;
          if (rightBounds.length) coverage.nrBounds++;
          const fitted = fitCaptureCamera([...leftBounds, ...rightBounds], direction, aspect);
          if (fitted) coverage.fitted++;
          else coverage.fallback++;
          const nearest = active.reduce((best, i) => Math.abs(i - tick) < Math.abs(best - tick) ? i : best, Infinity);
          const camera = fitted || cameras[nearest] || null;
          const { jpg, metrics } = await page.evaluate(([tm, vw, lp, rg, fx, lblL, lblR, measure, camera]) => {
            window.__setCaptureCamera(camera);
            window.__renderIsolated(tm, vw, lp, rg, [], fx);
            const jpg = window.capturePanels([['left', lblL], ['right', lblR]]);
            return { jpg, metrics: measure ? window.layerMetrics(tm, vw) : null };
          }, [
            t, viewArg, leftPat, item.groups, item.fxrIds,
            `原作 ${item.layer} (${item.geom}) · t=${t.toFixed(3)}s`,
            `NR v3 ${item.layer} (${item.nrNode}) · t=${t.toFixed(3)}s`,
            keyIdx.has(fi), camera,
          ]);
          const buf = Buffer.from(jpg, 'base64');
          if (ff) await ff.write(buf);
          if (keyIdx.has(fi)) keyBufs.push(buf);
          if (metrics) measurements.push(metrics);
        }
        if (ff) await ff.close();
        await makeContactSheet(keyBufs, sheetPath, 2);
        summaryRows.push({
          move: mv.id, layer: item.layer, status: item.status, nrNode: item.nrNode,
          geom: item.geom, shader: item.shader, gaps: item.gaps, sourceWindow: item.source ?? null,
          measurements, cameraCoverage: coverage, view: viewArg,
          tStart: +item.tStart.toFixed(3), tEnd: +item.tEnd.toFixed(3),
          mp4: `layers/${safeName}.mp4`, sheet: `layers/${safeName}_sheet.png`,
        });
        console.log(`  LAYER_OK ${safeName} [${item.tStart.toFixed(2)}..${item.tEnd.toFixed(2)}s] (${nFrames}f) -> ${item.nrNode}`);
      }
    }
    if (errors.length) throw Error(errors.join('\n'));
    fs.writeFileSync(path.join(outDir, 'layers_manifest.json'), JSON.stringify(summaryRows, null, 2));
    console.log(`LAYERS_CAPTURE_DONE: ${summaryRows.length} layers`);
  } else if (mode === 'flight') {
    if (!flightProfile || flightLayer < 0 || targetMoves.length !== 1) {
      throw Error('Flight mode needs --move, --flight-profile and --flight-layer');
    }
    const mv = targetMoves[0];
    const shots = (mv.relink?.timeline || []).map((event, index) => ({ event, index }))
      .filter(({ event }) => event.trajectory);
    const current = await openTab(browser, W, `plan=${planV3}&view=oblique&mode=${renderMode}`, wide, high);
    const previous = await openTab(browser, W, `plan=${flightPlan}&view=oblique&mode=${renderMode}`, wide, high);
    for (const tab of [current, previous]) await tab.page.evaluate(id => window.__setMove(id), mv.id);
    const aspect = await current.page.evaluate(() => {
      const c = document.getElementById('left');
      return c.width / c.height;
    });
    const direction = mv.views?.oblique?.off || [5.8, 4.4, 7.2];
    const stitcher = createTripleStitcher();
    const manifestPath = path.join(outDir, 'flight_manifest.json');
    let manifest = requestedShots && fs.existsSync(manifestPath) ? JSON.parse(fs.readFileSync(manifestPath, 'utf8')) : [];
    for (const [shotIndex, { event, index }] of shots.entries()) {
      if (requestedShots && !requestedShots.includes(shotIndex + 1)) continue;
      const start = Number(event.start ?? event.time ?? 0);
      const finish = Math.min(Number(mv.captureEnd ?? mv.duration), start + 0.50);
      const n = Math.round((finish - start) * 60) + 1;
      const key = Math.min(n - 1, 6);
      const name = `${mv.id}_flight_${shotIndex+1}`;
      const mp4 = name + '_05x.mp4';
      const sheet = name + '.png';
      const video = noMp4 ? null : spawnFfmpegMjpeg(path.join(outDir, mp4), 30);
      const times = noMp4 ? [key] : Array.from({ length: n }, (_, i) => i);
      let representative;
      let tracked = 0;
      for (const i of times) {
        const t = start + i / 60;
        const { focus, world } = await current.page.evaluate(([t, index, profile, layer, event]) => {
          window.__setCaptureCamera(null);
          const state = window.__inspectState(t, 'oblique', ':' + profile);
          return {
            focus: state.left.filter(o => o.profile.endsWith(':' + profile) && o.layer === layer && o.eventIndex === index),
            world: window.__captureTrajectoryAnchor(event, t),
          };
        }, [t, index, flightProfile, flightLayer, event]);
        const fallback = world.every(Number.isFinite) ? { target: world, off: direction, fov: 40 } : null;
        const camera = fitCaptureCamera(focus, direction, aspect, 40) || fallback;
        if (!camera) throw Error(`No finite camera for flight ${shotIndex + 1} at ${t}`);
        if (focus.length) tracked++;
        const [left, right] = await current.page.evaluate(([t, camera]) => {
          window.__setCaptureCamera(camera);
          window.__render(t, 'oblique');
          return [
            window.capturePanels([['left', `原作 · t=${t.toFixed(3)}s`]]),
            window.capturePanels([['right', `新 v3 · t=${t.toFixed(3)}s`]]),
          ];
        }, [t, camera]);
        const old = await previous.page.evaluate(([t, camera]) => {
          window.__setCaptureCamera(camera);
          window.__render(t, 'oblique');
          return window.capturePanels([['right', `上一版 v3 · t=${t.toFixed(3)}s`]]);
        }, [t, camera]);
        const stitched = await stitcher.stitch(...[left, old, right].map(b => Buffer.from(b, 'base64')));
        if (video) await video.write(stitched);
        if (i === key) representative = stitched;
      }
      if (video) await video.close();
      if (tracked === 0) throw Error(`Flight ${shotIndex+1} never found its tracking geometry`);
      await makeContactSheet([representative], path.join(outDir, sheet), 1);
      manifest = manifest.filter(f => f.shot !== shotIndex + 1);
      manifest.push({ move: mv.id, shot: shotIndex+1, start, finish, frameCount: n, tracked, sheet, mp4 });
      manifest.sort((a, b) => a.shot - b.shot);
      fs.writeFileSync(manifestPath, JSON.stringify(manifest, null, 2));
      console.log(`FLIGHT_OK ${name}: ${tracked} tracking frames; built ${sheet}`);
    }
    stitcher.close();
    const errors = [...current.errors, ...previous.errors];
    if (errors.length) throw Error(errors.join('\n'));
  } else if (mode === 'composite') {
    const views = viewArg === 'both' ? ['ingame', 'oblique'] : [viewArg];
    const v2Cache = fs.mkdtempSync(path.join(os.tmpdir(), 'skillport-v2-'));
    const keyTimesFor = id => id === 'xian' ? [0.21, 0.28, 0.62, 0.70, 1.58, 1.66]
      : [0.65, 1.50, 2.05, 2.25, 3.50, 3.74];
    const sampleFps = 60;
    const frameCount = mv => Math.round(Number(mv.captureEnd ?? mv.duration) * sampleFps) + 1;
    const keyFrames = mv => new Set(keyTimesFor(mv.id).map(t => Math.round(t * sampleFps)));
    const cachePath = (mv, view, frame) => path.join(v2Cache, `${mv.id}_${view}_${frame}.jpg`);
    const tabV2 = await openTab(browser, W, `plan=${planV2}&view=${views[0]}&time=0.0&mode=${renderMode}`, wide, high);
    for (const mv of targetMoves) {
      await tabV2.page.evaluate(id => window.__setMove(id), mv.id);
      for (const vw of views) {
        const keys = keyFrames(mv);
        for (let fi = 0; fi < frameCount(mv); fi++) {
          if (noMp4 && !keys.has(fi)) continue;
          const jpg = await tabV2.page.evaluate(([t, view]) => {
            window.__render(t, view);
            return window.capturePanels([['right', `NR v2 · t=${t.toFixed(3)}s`]]);
          }, [fi / sampleFps, vw]);
          fs.writeFileSync(cachePath(mv, vw, fi), Buffer.from(jpg, 'base64'));
        }
      }
    }
    if (tabV2.errors.length) throw Error(tabV2.errors.join('\n'));
    await tabV2.page.context().close();
    const tabV3 = await openTab(browser, W, `plan=${planV3}&view=${views[0]}&time=0.0&mode=${renderMode}`, wide, high);
    const stitcher = createTripleStitcher();
    const manifest = [];

    for (const mv of targetMoves) {
      await tabV3.page.evaluate(id => window.__setMove(id), mv.id);
      // Capture the configured duration, including the release and return to idle.
      const tEnd = Number(mv.captureEnd ?? mv.duration);
      const nFrames = frameCount(mv);

      for (const vw of views) {
        const vwTag = vw === 'ingame' ? 'behind' : vw;
        const mp4_1x = path.join(outDir, `${mv.id}_${vwTag}_1x.mp4`);
        const mp4_05x = path.join(outDir, `${mv.id}_${vwTag}_05x.mp4`);
        const sheetPng = path.join(outDir, `${mv.id}_${vwTag}_sheet.png`);
        const ff1x = noMp4 ? null : spawnFfmpegMjpeg(mp4_1x, 30);
        const ff05x = noMp4 ? null : spawnFfmpegMjpeg(mp4_05x, 30);
        const keyFrameSet = keyFrames(mv);
        const keyBufs = [];


        console.log(`[composite] move=${mv.id} view=${vw} (${vwTag}) t=0..${tEnd}s (${nFrames}f @ 60Hz -> 1x & 0.5x MP4)`);
        for (let fi = 0; fi < nFrames; fi++) {
          if (noMp4 && !keyFrameSet.has(fi)) continue;
          const t = fi / sampleFps;
          const [left, right] = await tabV3.page.evaluate(([t, view]) => {
            window.__render(t, view);
            return [
              window.capturePanels([['left', `原作 · t=${t.toFixed(3)}s`]]),
              window.capturePanels([['right', `NR v3 · t=${t.toFixed(3)}s`]]),
            ];
          }, [t, vw]);
          const b0 = Buffer.from(left, 'base64');
          const b1 = fs.readFileSync(cachePath(mv, vw, fi));
          fs.unlinkSync(cachePath(mv, vw, fi));
          const b2 = Buffer.from(right, 'base64');
          const stitched = await stitcher.stitch(b0, b1, b2);
          if (ff05x) await ff05x.write(stitched);
          if (ff1x && fi % 2 === 0) await ff1x.write(stitched);
          if (keyFrameSet.has(fi)) keyBufs.push(stitched);
        }
        if (ff1x) await ff1x.close();
        if (ff05x) await ff05x.close();
        await makeContactSheet(keyBufs, sheetPng, 1);
        manifest.push({
          move: mv.id, view: vwTag, tEnd,
          mp4_1x: `${mv.id}_${vwTag}_1x.mp4`,
          mp4_05x: `${mv.id}_${vwTag}_05x.mp4`,
          sheet: `${mv.id}_${vwTag}_sheet.png`,
        });
        console.log(`  COMP_OK ${mv.id}_${vwTag} -> 1x & 0.5x MP4 + sheet`);
      }
    }
    stitcher.close();
    fs.rmdirSync(v2Cache);
    if (tabV3.errors.length) throw Error(tabV3.errors.join('\n'));
    fs.writeFileSync(path.join(outDir, 'composite_manifest.json'), JSON.stringify(manifest, null, 2));
    console.log(`COMPOSITE_CAPTURE_DONE: ${manifest.length * 2} MP4s`);
  }
} finally {
  await browser.close();
}
