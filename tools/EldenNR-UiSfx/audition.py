# -*- coding: utf-8 -*-
"""Zero-dependency self-contained HTML interactive audition studio for EldenNR UI SFX.

Features:
  - Embedded base64 WAV decoded via Web Audio API (zero-latency playback directly from file://)
  - Grouped A/B comparison (e.g. CueName__take1 / take2 / take3 grouped together)
  - 5x rapid-click fatigue test with subtle pitch jitter (simulates real hover/scrolling spam)
  - Objective acoustic badges (duration, onset latency, peak dBFS, centroid Hz, harshness, PASS/WARN/FAIL)
  - Waveform envelope sparkline per sound
  - Pick/Maybe/Reject toggles + short Chinese feedback notes + 1-click JSON export / clipboard copy
"""
from __future__ import annotations

import base64
import html
import json
import re
from pathlib import Path
from typing import Any

import dsp


def _group_key(stem: str) -> tuple[str, str]:
    clean = re.sub(r"^\d+[_\-]", "", stem)
    m = re.match(r"^(?P<base>.+?)__(?P<tag>.+)$", clean)
    if m:
        return m.group("base"), m.group("tag")
    return clean, stem


def build_audition_html(
    wav_dir: Path,
    out_html: Path,
    title: str = "EldenNR UI 音效试听台",
    tier_map: dict[str, str] | None = None,
    write_bat: bool = True,
) -> Path:
    wavs = sorted(wav_dir.glob("*.wav"))
    if not wavs:
        raise ValueError(f"No .wav files found in {wav_dir}")
    tier_map = tier_map or {}
    items: list[dict[str, Any]] = []
    for p in wavs:
        x = dsp.load_audio(p, target_rate=dsp.WORK_RATE)
        base, variant = _group_key(p.stem)
        meta: dict[str, Any] = {}
        mp = p.with_suffix(".meta.json")
        if mp.is_file():
            try:
                meta = json.loads(mp.read_text(encoding="utf-8"))
            except Exception:
                meta = {}
        tier = tier_map.get(p.stem) or tier_map.get(base) or meta.get("tier")
        info = dsp.analyze_audio(x, dsp.WORK_RATE, tier=tier, name=p.stem)
        b64 = base64.b64encode(p.read_bytes()).decode("ascii")
        items.append({
            "id": p.stem,
            "file": p.name,
            "group": base,
            "variant": variant,
            "source": meta.get("source", ""),
            "prompt": meta.get("prompt") or meta.get("title") or meta.get("note") or "",
            "b64": b64,
            "audit": info,
        })

    payload_json = json.dumps(items, ensure_ascii=False)
    safe_title = html.escape(title)
    doc = f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8" />
<meta name="viewport" content="width=device-width,initial-scale=1" />
<title>{safe_title}</title>
<style>
:root {{
  --bg: #0f1116; --panel: #171a22; --card: #1d212c; --border: #2c3242;
  --gold: #d4b06a; --gold-soft: rgba(212,176,106,0.16);
  --text: #e7e5df; --muted: #989eb0;
  --pass: #4fbf7f; --warn: #e0a84b; --fail: #df6161;
  --pick: #39a96b; --maybe: #c99238; --reject: #b94a4a;
}}
* {{ box-sizing: border-box; }}
body {{
  margin: 0; font-family: "Microsoft YaHei UI", "Segoe UI", sans-serif;
  background: radial-gradient(circle at top, #181c28 0%, var(--bg) 60%);
  color: var(--text); min-height: 100vh;
}}
header {{
  position: sticky; top: 0; z-index: 20;
  background: rgba(15,17,22,0.92); backdrop-filter: blur(8px);
  border-bottom: 1px solid var(--border); padding: 14px 22px;
  display: flex; flex-wrap: wrap; align-items: center; gap: 14px; justify-content: space-between;
}}
h1 {{ margin: 0; font-size: 18px; color: var(--gold); letter-spacing: 0.5px; }}
.toolbar {{ display: flex; flex-wrap: wrap; align-items: center; gap: 12px; font-size: 13px; }}
.toolbar label {{ display: flex; align-items: center; gap: 6px; color: var(--muted); }}
input[type=range] {{ accent-color: var(--gold); cursor: pointer; }}
input[type=text], select {{
  background: var(--card); color: var(--text); border: 1px solid var(--border);
  border-radius: 6px; padding: 6px 10px; font-size: 13px;
}}
button {{
  background: var(--card); color: var(--text); border: 1px solid var(--border);
  border-radius: 6px; padding: 6px 11px; font-size: 12px; cursor: pointer;
  transition: border-color .15s, background .15s, transform .06s;
}}
button:hover {{ border-color: var(--gold); background: #242938; }}
button:active {{ transform: translateY(1px); }}
button.primary {{ background: var(--gold-soft); border-color: var(--gold); color: #f3ddb0; }}
main {{ max-width: 1360px; margin: 18px auto 64px; padding: 0 20px; }}
.summary {{
  display: flex; flex-wrap: wrap; gap: 12px; margin-bottom: 16px;
  font-size: 13px; color: var(--muted);
}}
.pill {{
  background: var(--panel); border: 1px solid var(--border); border-radius: 999px;
  padding: 4px 12px;
}}
.group {{
  background: var(--panel); border: 1px solid var(--border); border-radius: 10px;
  padding: 14px 16px; margin-bottom: 14px;
}}
.group-hdr {{
  display: flex; align-items: center; justify-content: space-between;
  margin-bottom: 10px; padding-bottom: 8px; border-bottom: 1px solid rgba(255,255,255,0.06);
}}
.group-title {{ font-size: 15px; font-weight: 600; color: #f0e4cc; }}
.group-sub {{ font-size: 12px; color: var(--muted); }}
.grid {{
  display: grid; grid-template-columns: repeat(auto-fill, minmax(310px, 1fr)); gap: 10px;
}}
.card {{
  background: var(--card); border: 1px solid var(--border); border-radius: 8px;
  padding: 11px 12px; display: flex; flex-direction: column; gap: 8px;
  transition: border-color .15s, box-shadow .15s;
}}
.card.playing {{ border-color: var(--gold); box-shadow: 0 0 0 1px var(--gold-soft); }}
.card.vote-pick {{ border-color: var(--pick); }}
.card.vote-maybe {{ border-color: var(--maybe); }}
.card.vote-reject {{ border-color: var(--reject); opacity: 0.62; }}
.row {{ display: flex; align-items: center; justify-content: space-between; gap: 8px; }}
.name {{ font-weight: 600; font-size: 13px; word-break: break-all; }}
.badge {{
  font-size: 11px; padding: 2px 7px; border-radius: 4px; font-weight: 600;
}}
.badge.PASS {{ background: rgba(79,191,127,0.16); color: var(--pass); }}
.badge.WARN {{ background: rgba(224,168,75,0.16); color: var(--warn); }}
.badge.FAIL {{ background: rgba(223,97,97,0.18); color: var(--fail); }}
.spark {{
  display: flex; align-items: flex-end; gap: 2px; height: 26px; padding: 3px 4px;
  background: rgba(0,0,0,0.22); border-radius: 4px; cursor: pointer;
}}
.spark i {{
  flex: 1; background: linear-gradient(to top, #7f6537, var(--gold)); border-radius: 1px;
  min-height: 2px; display: block;
}}
.metrics {{
  display: flex; flex-wrap: wrap; gap: 6px; font-size: 11px; color: var(--muted);
}}
.metrics span {{ background: rgba(255,255,255,0.04); padding: 2px 6px; border-radius: 4px; }}
.prompt {{ font-size: 11px; color: #a7aec2; line-height: 1.4; }}
.issues {{ font-size: 11px; color: var(--warn); }}
.issues.fail {{ color: var(--fail); }}
.actions {{ display: flex; flex-wrap: wrap; gap: 6px; align-items: center; }}
.vote-btn.active-pick {{ background: rgba(57,169,107,0.26); border-color: var(--pick); color: #bdf2d3; }}
.vote-btn.active-maybe {{ background: rgba(201,146,56,0.26); border-color: var(--maybe); color: #f6ddb0; }}
.vote-btn.active-reject {{ background: rgba(185,74,74,0.26); border-color: var(--reject); color: #f4bebe; }}
.note-in {{ width: 100%; font-size: 12px; padding: 5px 8px; }}
#toast {{
  position: fixed; right: 20px; bottom: 20px; background: #232836; color: #f3ddb0;
  border: 1px solid var(--gold); border-radius: 8px; padding: 9px 14px; font-size: 13px;
  opacity: 0; pointer-events: none; transition: opacity .2s;
}}
#toast.show {{ opacity: 1; }}
</style>
</head>
<body>
<header>
  <h1>{safe_title}</h1>
  <div class="toolbar">
    <label>总音量 <input id="vol" type="range" min="0" max="150" value="100" /><span id="volTxt">100%</span></label>
    <input id="filter" type="text" placeholder="筛选名称/描述..." />
    <select id="voteFilter">
      <option value="all">全部状态</option>
      <option value="pick">仅看已选用</option>
      <option value="maybe">仅看备选</option>
      <option value="unrated">仅看未评</option>
      <option value="issues">仅看告警/失败</option>
    </select>
    <button id="playSeq">顺序连播可见</button>
    <button id="stopAll">停止</button>
    <button class="primary" id="exportBtn">导出挑选结果 JSON</button>
    <button id="copyBtn">复制结果</button>
  </div>
</header>
<main>
  <div class="summary" id="summary"></div>
  <div id="root"></div>
</main>
<div id="toast"></div>
<script>
const ITEMS = {payload_json};
const STORAGE_KEY = "eldennr_uisfx_votes_" + location.pathname;
let state = {{}};
try {{ state = JSON.parse(localStorage.getItem(STORAGE_KEY) || "{{}}"); }} catch {{ state = {{}}; }}

let ctx = null;
const buffers = new Map();
let activeSources = [];
let seqTimer = null;
let lastId = null;

function toast(msg) {{
  const el = document.getElementById("toast");
  el.textContent = msg;
  el.classList.add("show");
  clearTimeout(el._t);
  el._t = setTimeout(() => el.classList.remove("show"), 2000);
}}

function getCtx() {{
  if (!ctx) ctx = new (window.AudioContext || window.webkitAudioContext)();
  if (ctx.state === "suspended") ctx.resume();
  return ctx;
}}

async function getBuffer(id) {{
  if (buffers.has(id)) return buffers.get(id);
  const item = ITEMS.find(x => x.id === id);
  const bin = atob(item.b64);
  const arr = new Uint8Array(bin.length);
  for (let i = 0; i < bin.length; i++) arr[i] = bin.charCodeAt(i);
  const buf = await getCtx().decodeAudioData(arr.buffer.slice(0));
  buffers.set(id, buf);
  return buf;
}}

async function playOne(id, pitch = 1.0, delaySec = 0.0) {{
  lastId = id;
  const ac = getCtx();
  const buf = await getBuffer(id);
  const src = ac.createBufferSource();
  src.buffer = buf;
  src.playbackRate.value = pitch;
  const g = ac.createGain();
  g.gain.value = (Number(document.getElementById("vol").value) || 100) / 100;
  src.connect(g);
  g.connect(ac.destination);
  const t = ac.currentTime + delaySec;
  src.start(t);
  activeSources.push(src);
  const card = document.querySelector(`[data-id="${{CSS.escape(id)}}"]`);
  if (card) {{
    setTimeout(() => card.classList.add("playing"), delaySec * 1000);
    src.onended = () => {{
      activeSources = activeSources.filter(s => s !== src);
      card.classList.remove("playing");
    }};
  }}
}}

function playSpam(id) {{
  const jitters = [1.0, 1.018, 0.986, 1.022, 0.992];
  jitters.forEach((p, i) => playOne(id, p, i * 0.11));
}}

function stopAll() {{
  clearTimeout(seqTimer);
  activeSources.forEach(s => {{ try {{ s.stop(); }} catch {{}} }});
  activeSources = [];
  document.querySelectorAll(".card.playing").forEach(c => c.classList.remove("playing"));
}}

function saveState() {{
  try {{ localStorage.setItem(STORAGE_KEY, JSON.stringify(state)); }} catch {{}}
  updateSummary();
}}

function setVote(id, v) {{
  state[id] = state[id] || {{}};
  state[id].vote = state[id].vote === v ? "" : v;
  saveState();
  render();
}}

function setNote(id, txt) {{
  state[id] = state[id] || {{}};
  state[id].note = txt;
  saveState();
}}

function buildExport() {{
  return {{
    title: document.title,
    exportedAt: new Date().toISOString(),
    picks: ITEMS.filter(x => (state[x.id]?.vote || "") === "pick").map(x => ({{ id: x.id, group: x.group, file: x.file, note: state[x.id]?.note || "" }})),
    maybes: ITEMS.filter(x => (state[x.id]?.vote || "") === "maybe").map(x => ({{ id: x.id, group: x.group, file: x.file, note: state[x.id]?.note || "" }})),
    rejects: ITEMS.filter(x => (state[x.id]?.vote || "") === "reject").map(x => ({{ id: x.id, group: x.group, file: x.file, note: state[x.id]?.note || "" }})),
    allNotes: Object.fromEntries(Object.entries(state).filter(([_, v]) => v.vote || v.note)),
  }};
}}

function updateSummary() {{
  const pass = ITEMS.filter(x => x.audit.status === "PASS").length;
  const warn = ITEMS.filter(x => x.audit.status === "WARN").length;
  const fail = ITEMS.filter(x => x.audit.status === "FAIL").length;
  const pick = ITEMS.filter(x => state[x.id]?.vote === "pick").length;
  const maybe = ITEMS.filter(x => state[x.id]?.vote === "maybe").length;
  const rej = ITEMS.filter(x => state[x.id]?.vote === "reject").length;
  document.getElementById("summary").innerHTML = `
    <span class="pill">共 ${{ITEMS.length}} 条</span>
    <span class="pill" style="color:var(--pass)">PASS ${{pass}}</span>
    <span class="pill" style="color:var(--warn)">WARN ${{warn}}</span>
    <span class="pill" style="color:var(--fail)">FAIL ${{fail}}</span>
    <span class="pill" style="color:var(--pick)">已选用 ${{pick}}</span>
    <span class="pill" style="color:var(--maybe)">备选 ${{maybe}}</span>
    <span class="pill" style="color:var(--reject)">淘汰 ${{rej}}</span>
    <span class="pill">快捷键：Space 重播上一条 · 1~9 播前 9 条</span>
  `;
}}

function filteredItems() {{
  const q = document.getElementById("filter").value.trim().toLowerCase();
  const vf = document.getElementById("voteFilter").value;
  return ITEMS.filter(x => {{
    if (q && !(x.id.toLowerCase().includes(q) || x.group.toLowerCase().includes(q) || (x.prompt || "").toLowerCase().includes(q))) return false;
    const v = state[x.id]?.vote || "";
    if (vf === "pick" && v !== "pick") return false;
    if (vf === "maybe" && v !== "maybe") return false;
    if (vf === "unrated" && v !== "") return false;
    if (vf === "issues" && x.audit.status === "PASS") return false;
    return true;
  }});
}}

function render() {{
  updateSummary();
  const list = filteredItems();
  const groups = new Map();
  for (const it of list) {{
    if (!groups.has(it.group)) groups.set(it.group, []);
    groups.get(it.group).push(it);
  }}
  const root = document.getElementById("root");
  root.innerHTML = "";
  for (const [gname, gitems] of groups.entries()) {{
    const sec = document.createElement("section");
    sec.className = "group";
    sec.innerHTML = `<div class="group-hdr"><div class="group-title">${{gname}}</div><div class="group-sub">${{gitems.length}} 个版本 · Tier: ${{gitems[0].audit.tier}}</div></div>`;
    const grid = document.createElement("div");
    grid.className = "grid";
    for (const it of gitems) {{
      const a = it.audit;
      const st = state[it.id] || {{}};
      const vcls = st.vote ? `vote-${{st.vote}}` : "";
      const card = document.createElement("div");
      card.className = `card ${{vcls}}`;
      card.dataset.id = it.id;
      const bars = a.spark.map(h => `<i style="height:${{Math.max(8, h)}}%"></i>`).join("");
      const issues = [...a.fails, ...a.warns];
      card.innerHTML = `
        <div class="row">
          <div class="name">${{it.variant !== "default" ? it.variant : it.id}}</div>
          <span class="badge ${{a.status}}">${{a.status}}</span>
        </div>
        <div class="spark" title="点击播放">${{bars}}</div>
        <div class="metrics">
          <span>${{Math.round(a.duration_s * 1000)}} ms</span>
          <span>起音 ${{a.onset_ms}} ms</span>
          <span>峰值 ${{a.peak_dbfs}} dBFS</span>
          <span>RMS ${{a.rms_dbfs}} dBFS</span>
          <span>质心 ${{a.centroid_hz}} Hz</span>
          <span>尖锐段 ${{Math.round(a.bands.harsh_2500_6500 * 100)}}%</span>
          <span>1k+单峰 ${{a.tonal_narrow_pct || 0}}%</span>
          ${{it.source ? `<span>${{it.source}}</span>` : ""}}
        </div>
        ${{it.prompt ? `<div class="prompt">${{it.prompt}}</div>` : ""}}
        ${{issues.length ? `<div class="issues ${{a.fails.length ? 'fail' : ''}}">${{issues.join(" · ")}}</div>` : ""}}
        <div class="actions">
          <button class="primary btn-play">▶ 试听</button>
          <button class="btn-spam" title="连续触发 5 次并加微音高抖动，测久听是否吵耳">5× 连点</button>
          <button class="vote-btn ${{st.vote === 'pick' ? 'active-pick' : ''}}" data-v="pick">👍 选用</button>
          <button class="vote-btn ${{st.vote === 'maybe' ? 'active-maybe' : ''}}" data-v="maybe">⭐ 备选</button>
          <button class="vote-btn ${{st.vote === 'reject' ? 'active-reject' : ''}}" data-v="reject">👎 淘汰</button>
        </div>
        <input class="note-in" type="text" placeholder="写点听感备注（如：尾音偏长 / 再柔和一点）" value="${{(st.note || '').replace(/"/g, '&quot;')}}" />
      `;
      card.querySelector(".spark").onclick = () => playOne(it.id);
      card.querySelector(".btn-play").onclick = () => playOne(it.id);
      card.querySelector(".btn-spam").onclick = () => playSpam(it.id);
      card.querySelectorAll(".vote-btn").forEach(b => b.onclick = () => setVote(it.id, b.dataset.v));
      card.querySelector(".note-in").oninput = e => setNote(it.id, e.target.value);
      grid.appendChild(card);
    }}
    sec.appendChild(grid);
    root.appendChild(sec);
  }}
}}

document.getElementById("vol").oninput = e => {{ document.getElementById("volTxt").textContent = e.target.value + "%"; }};
document.getElementById("filter").oninput = render;
document.getElementById("voteFilter").onchange = render;
document.getElementById("stopAll").onclick = stopAll;
document.getElementById("playSeq").onclick = () => {{
  stopAll();
  const list = filteredItems();
  let idx = 0;
  function next() {{
    if (idx >= list.length) return;
    const it = list[idx++];
    playOne(it.id);
    seqTimer = setTimeout(next, Math.max(350, it.audit.duration_s * 1000 + 260));
  }}
  next();
}};
document.getElementById("exportBtn").onclick = () => {{
  const blob = new Blob([JSON.stringify(buildExport(), null, 2)], {{ type: "application/json" }});
  const a = document.createElement("a");
  a.href = URL.createObjectURL(blob);
  a.download = "ui_sfx_selection.json";
  a.click();
  toast("已下载 ui_sfx_selection.json");
}};
document.getElementById("copyBtn").onclick = async () => {{
  await navigator.clipboard.writeText(JSON.stringify(buildExport(), null, 2));
  toast("已复制挑选结果 JSON 到剪贴板");
}};
window.addEventListener("keydown", e => {{
  if (e.target.tagName === "INPUT" || e.target.tagName === "SELECT") return;
  if (e.code === "Space" && lastId) {{ e.preventDefault(); playOne(lastId); }}
  if (e.key >= "1" && e.key <= "9") {{
    const list = filteredItems();
    const it = list[Number(e.key) - 1];
    if (it) playOne(it.id);
  }}
}});

render();
</script>
</body>
</html>
"""
    out_html.parent.mkdir(parents=True, exist_ok=True)
    out_html.write_text(doc, encoding="utf-8")
    if write_bat:
        bat = out_html.parent / "打开试听面板.bat"
        bat.write_text(f'@echo off\r\nstart "" "%~dp0{out_html.name}"\r\n', encoding="utf-8")
    return out_html
