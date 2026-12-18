/** Shared Playwright preview launcher serving <WORK/vfx/preview> with fallback to shared tools/EldenNR-SkillPort/vfx/preview. */
import fs from 'node:fs';
import http from 'node:http';
import path from 'node:path';
import { createRequire } from 'node:module';

const require = createRequire(import.meta.url);
const { chromium } = require('playwright');

const SHARED_PREVIEW = path.join(import.meta.dirname, 'preview');
const BUNDLED_CHROME = process.env.CHROME_PATH || chromium.executablePath();

const MIME = {
  '.html': 'text/html; charset=utf-8',
  '.js': 'text/javascript; charset=utf-8',
  '.json': 'application/json; charset=utf-8',
  '.gz': 'application/octet-stream',
  '.png': 'image/png',
};

export async function launchHeadlessChromium() {
  const opts = {
    headless: true,
    args: ['--no-proxy-server', '--use-angle=d3d11', '--ignore-gpu-blocklist'],
  };
  if (fs.existsSync(BUNDLED_CHROME)) {
    opts.executablePath = BUNDLED_CHROME;
  } else {
    opts.channel = 'msedge';
  }
  return chromium.launch(opts);
}

export async function openPreview(vfxDir, query = '', width = 1280, height = 600) {
  const workPreview = path.join(path.resolve(vfxDir), 'preview');
  const server = http.createServer((req, res) => {
    const rel = decodeURIComponent(new URL(req.url, 'http://127.0.0.1').pathname).replace(/^\/+/, '');
    for (const root of [workPreview, SHARED_PREVIEW]) {
      const fp = path.join(root, rel);
      if (fs.existsSync(fp) && fs.statSync(fp).isFile()) {
        res.writeHead(200, {
          'Content-Type': MIME[path.extname(fp)] || 'application/octet-stream',
          'Cache-Control': 'no-store',
        });
        fs.createReadStream(fp).pipe(res);
        return;
      }
    }
    res.writeHead(404);
    res.end('');
  });
  await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
  const port = server.address().port;

  const browser = await launchHeadlessChromium();
  const origClose = browser.close.bind(browser);
  browser.close = async (...args) => {
    try { server.close(); } catch {}
    return origClose(...args);
  };

  const page = await browser.newPage({ viewport: { width, height } });
  const errors = [];
  page.on('pageerror', e => errors.push(String(e)));
  page.on('console', m => { if (m.type() === 'error') errors.push(m.text()); });

  await page.goto(`http://127.0.0.1:${port}/index.html?capture=1&` + query);
  await page.waitForFunction(() => window.__ready || window.__failed, null, { timeout: 90000 });
  const failed = await page.evaluate(() => window.__failed);
  if (failed) throw Error(failed);
  return { browser, page, errors };
}
