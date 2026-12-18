/* Generic Multi-Skill Dual-Pane Preview for SkillPort VFX.
 *   Left  = Relink source skill with authentic Relink effect runtime (Hable Filmic + Bloom)
 *   Right = NR native FXR + S[Magic_Dagger] + calibrated NR post-process (exposure=5.80, preExposure=4.80)
 */
(async () => {
  'use strict';
  const T = window.THREE;
  const $ = id => document.getElementById(id);
  const q = new URLSearchParams(location.search);
  const errors = [];
  window.addEventListener('error', e => errors.push(String(e.message || e)));
  window.addEventListener('unhandledrejection', e => errors.push(String(e.reason || e)));
  window.__errors = errors;

  async function fetchGzJson(url) {
    const resp = await fetch(url);
    if (!resp.ok) throw Error('Failed to load ' + url + ' (' + resp.status + ')');
    const buf = await resp.arrayBuffer();
    const text = await new Response(new Blob([buf]).stream().pipeThrough(new DecompressionStream('gzip'))).text();
    return JSON.parse(text);
  }

  function createDaytimeGroundTexture() {
    const sz = 512;
    const c = document.createElement('canvas');
    c.width = sz; c.height = sz;
    const ctx = c.getContext('2d');
    ctx.fillStyle = '#535834';
    ctx.fillRect(0, 0, sz, sz);
    let seed = 133791;
    const rand = () => { seed = (seed * 1664525 + 1013904223) >>> 0; return seed / 4294967296; };
    for (let i = 0; i < 420; i++) {
      const x = rand() * sz, y = rand() * sz, r = 6 + rand() * 26;
      const g = Math.floor(68 + rand() * 38);
      const rc = Math.floor(70 + rand() * 40);
      const b = Math.floor(38 + rand() * 24);
      ctx.fillStyle = `rgba(${rc},${g},${b},0.28)`;
      ctx.beginPath(); ctx.arc(x, y, r, 0, Math.PI * 2); ctx.fill();
    }
    for (let i = 0; i < 4800; i++) {
      const x = rand() * sz, y = rand() * sz;
      const len = 3 + rand() * 9;
      const ang = (rand() - 0.5) * 1.1;
      const bright = rand();
      ctx.strokeStyle = bright > 0.62
        ? `rgba(${115 + Math.floor(rand() * 45)},${108 + Math.floor(rand() * 38)},${55 + Math.floor(rand() * 25)},0.75)`
        : (bright > 0.25
          ? `rgba(${64 + Math.floor(rand() * 28)},${72 + Math.floor(rand() * 28)},${34 + Math.floor(rand() * 18)},0.75)`
          : `rgba(28,30,18,0.68)`);
      ctx.lineWidth = 1.0 + rand() * 0.9;
      ctx.beginPath();
      ctx.moveTo(x, y);
      ctx.lineTo(x + Math.sin(ang) * len, y - Math.cos(ang) * len);
      ctx.stroke();
    }
    const tex = new T.CanvasTexture(c);
    tex.colorSpace = T.SRGBColorSpace;
    tex.wrapS = tex.wrapT = T.RepeatWrapping;
    tex.repeat.set(14, 14);
    tex.anisotropy = 8;
    tex.needsUpdate = true;
    return tex;
  }

  const sharedGroundTex = createDaytimeGroundTexture();

  function createRig(scene, cloakColor, armorColor, bladeColor, mirrorZ = false) {
    const group = new T.Group();
    if (mirrorZ) group.scale.set(1, 1, -1);
    scene.add(group);
    const cloakMat = new T.MeshStandardMaterial({ color: cloakColor, roughness: 0.82, metalness: 0.08 });
    const armorMat = new T.MeshStandardMaterial({ color: armorColor, roughness: 0.82, metalness: 0.08 });
    const jointMat = new T.MeshStandardMaterial({ color: 0xbec5d4, roughness: 0.82, metalness: 0.08 });
    const bladeMat = new T.MeshStandardMaterial({ color: bladeColor, emissive: bladeColor, emissiveIntensity: 0.12, roughness: 0.28, metalness: 0.78 });
    const head = new T.Mesh(new T.SphereGeometry(0.118, 16, 12), armorMat);
    group.add(head);
    const jointGeo = new T.SphereGeometry(0.044, 10, 8);
    const limbGeo = new T.CylinderGeometry(0.040, 0.033, 1.0, 12);
    const bladeGeo = new T.BoxGeometry(0.022, 1.0, 0.052);
    const joints = Array.from({ length: 20 }, () => { const m = new T.Mesh(jointGeo, jointMat); group.add(m); return m; });
    const limbs = Array.from({ length: 19 }, (_, i) => { const m = new T.Mesh(limbGeo, i < 4 ? cloakMat : armorMat); group.add(m); return m; });
    const blade = new T.Mesh(bladeGeo, bladeMat);
    group.add(blade);
    const a = new T.Vector3(), b = new T.Vector3(), dir = new T.Vector3(), up = new T.Vector3(0, 1, 0);

    function setPose(jPos, hilt, tip, segments) {
      for (let i = 0; i < 20; i++) joints[i].position.fromArray(jPos[i]);
      head.position.fromArray(jPos[5]);
      for (let i = 0; i < segments.length; i++) {
        const [i0, i1] = segments[i];
        a.fromArray(jPos[i0]); b.fromArray(jPos[i1]);
        dir.subVectors(b, a);
        const len = Math.max(0.001, dir.length());
        const m = limbs[i];
        m.position.copy(a).add(b).multiplyScalar(0.5);
        m.quaternion.setFromUnitVectors(up, dir.divideScalar(len));
        const rad = i < 4 ? 2.45 : (i >= 11 ? 1.35 : 1.05);
        m.scale.set(rad, len, rad);
      }
      a.fromArray(hilt); b.fromArray(tip);
      dir.subVectors(b, a);
      const blen = Math.max(0.05, dir.length());
      blade.position.copy(a).add(b).multiplyScalar(0.5);
      blade.quaternion.setFromUnitVectors(up, dir.divideScalar(blen));
      blade.scale.set(1, blen, 1);
    }
    return { group, setPose, meshes: [head, ...limbs, blade] };
  }

  // Calibrated daytime environment matching background parity (|dRGB| <= 0.03)
  function createDaytimeEnvironment(scene, isRight = false, rightEnv = null) {
    const env = new T.Group();
    const rg = (rightEnv && Array.isArray(rightEnv.groundColor) && rightEnv.groundColor.length === 3) ? rightEnv.groundColor : [0.94, 0.70, 0.43];
    const rw = (rightEnv && Array.isArray(rightEnv.wallColor) && rightEnv.wallColor.length === 3) ? rightEnv.wallColor : [0.68, 0.48, 0.34];
    const groundMat = new T.MeshStandardMaterial({
      map: sharedGroundTex,
      color: isRight ? new T.Color(rg[0], rg[1], rg[2]) : new T.Color(1.90, 1.15, 0.55),
      roughness: 0.92,
      metalness: 0.0,
    });
    const ground = new T.Mesh(new T.PlaneGeometry(56, 56), groundMat);
    ground.rotation.x = -Math.PI / 2;
    ground.position.set(0, -0.005, 8);
    env.add(ground);

    const dummy = new T.Group();
    const woodMat = new T.MeshStandardMaterial({ color: 0x564636, roughness: 0.88, metalness: 0.05 });
    const wrapMat = new T.MeshStandardMaterial({ color: 0x3f3730, roughness: 0.92, metalness: 0.05 });
    const post = new T.Mesh(new T.CylinderGeometry(0.16, 0.20, 1.55, 12), woodMat);
    post.position.y = 0.775;
    dummy.add(post);
    const torso = new T.Mesh(new T.CylinderGeometry(0.24, 0.21, 0.78, 12), wrapMat);
    torso.position.y = 0.98;
    dummy.add(torso);
    const head = new T.Mesh(new T.SphereGeometry(0.15, 12, 10), woodMat);
    head.position.y = 1.52;
    dummy.add(head);
    env.add(dummy);

    const wallMat = new T.MeshStandardMaterial({
      color: isRight ? new T.Color(rw[0], rw[1], rw[2]) : new T.Color(1.12, 0.72, 0.44),
      roughness: 0.90,
      metalness: 0.0,
    });
    const wall = new T.Mesh(new T.BoxGeometry(56, 11.0, 0.6), wallMat);
    wall.position.set(0, 5.2, 14);
    env.add(wall);

    scene.add(env);
    return { env, ground, dummy, wall };
  }

  function lerpArr(a, b, u) { return a.map((v, i) => v + (b[i] - v) * u); }
  function sampleFrame(motionSide, t, fps, totalFrames) {
    const f = Math.max(0, Math.min(totalFrames - 1, t * fps));
    const i0 = Math.floor(f), i1 = Math.min(totalFrames - 1, i0 + 1), u = f - i0;
    const j0 = motionSide.joints[i0], j1 = motionSide.joints[i1];
    const joints = u < 1e-6 ? j0 : j0.map((p, k) => lerpArr(p, j1[k], u));
    const hilt = u < 1e-6 ? motionSide.wepHilt[i0] : lerpArr(motionSide.wepHilt[i0], motionSide.wepHilt[i1], u);
    const tip = u < 1e-6 ? motionSide.wepTip[i0] : lerpArr(motionSide.wepTip[i0], motionSide.wepTip[i1], u);
    return { joints, hilt, tip };
  }

  const planArg = q.get('plan') || 'v1';
  const specBase = planArg === 'readback' ? 'spec/readback' : `spec/${planArg}`;
  const [previewCfg, nrSpec] = await Promise.all([
    fetch('preview_config.json').then(r => { if (!r.ok) throw Error('Failed to load preview_config.json'); return r.json(); }),
    fetch(specBase + '/spec.json').then(r => { if (!r.ok) throw Error('Failed to load ' + specBase + '/spec.json'); return r.json(); }),
  ]);

  document.title = `${previewCfg.title || '技能特效预览'} · 原作 vs NR 原生`;
  $('pageTitle').childNodes[0].nodeValue = previewCfg.title || '技能特效预览';
  $('pageSubtitle').textContent = previewCfg.subtitle || '';

  const moveSel = $('move');
  moveSel.innerHTML = '';
  for (const mv of previewCfg.moves) {
    const opt = document.createElement('option');
    opt.value = mv.id;
    opt.textContent = mv.label || mv.id;
    moveSel.appendChild(opt);
  }
  moveSel.hidden = previewCfg.moves.length <= 1;

  function makeViewport(canvasId) {
    const renderer = new T.WebGLRenderer({ canvas: $(canvasId), antialias: true, alpha: false, preserveDrawingBuffer: true });
    renderer.setPixelRatio(1);
    renderer.outputColorSpace = T.SRGBColorSpace;
    renderer.toneMapping = T.NoToneMapping;
    const scene = new T.Scene();
    const camera = new T.PerspectiveCamera(42, 1, 0.05, 180);
    const hemi = new T.HemisphereLight(0xfff4e0, 0x3b402c, 1.35);
    scene.add(hemi);
    const sun = new T.DirectionalLight(0xfff5e4, 2.8);
    sun.position.set(6, 11, 7);
    scene.add(sun);
    const grid = new T.GridHelper(60, 60, 0x3a4354, 0x252c38);
    grid.position.z = 12;
    scene.add(grid);
    const axesGroup = new T.Group();
    axesGroup.visible = false;
    const originAxes = new T.AxesHelper(1.25);
    originAxes.renderOrder = 999;
    axesGroup.add(originAxes);
    const waveAxes = Array.from({ length: 8 }, () => {
      const h = new T.AxesHelper(0.60);
      h.renderOrder = 999;
      h.visible = false;
      axesGroup.add(h);
      return h;
    });
    scene.add(axesGroup);
    const dayEnv = createDaytimeEnvironment(scene, canvasId === 'right', canvasId === 'right' ? previewCfg.rightEnv : null);
    const depthTarget = new T.WebGLRenderTarget(1, 1, { minFilter: T.NearestFilter, magFilter: T.NearestFilter, depthBuffer: true });
    depthTarget.depthTexture = new T.DepthTexture(1, 1, T.UnsignedIntType);
    const colorTarget = new T.WebGLRenderTarget(1, 1, { minFilter: T.LinearFilter, magFilter: T.LinearFilter, depthBuffer: true });
    return { renderer, scene, camera, hemi, sun, grid, axesGroup, originAxes, waveAxes, dayEnv, depthTarget, colorTarget, pipeline: null };
  }

  const left = makeViewport('left');
  const right = makeViewport('right');
  window.__renderers = [left.renderer, right.renderer];
  window.__scenes = [left.scene, right.scene];
  window.__cameras = [left.camera, right.camera];

  const leftRig = createRig(left.scene, 0xd8a2c8, 0xb896c0, 0xc9b8ff, false);
  const rightRig = createRig(right.scene, 0x7a1c28, 0x7e8392, 0xc2ccd8, true);

  const nrFxRoot = new T.Group();
  nrFxRoot.scale.set(1, 1, -1);
  right.scene.add(nrFxRoot);

  // Calibrated Roundtable Hold GPARAM (UNTOUCHED: exposure=5.80, preExposure=4.80)
  let nrPostParams = {
    exposure: 5.8,
    preExposure: 4.80,
    slotDither: 0.0,
    reinhardContrast: 1.90,
    whiteBalance: 1.0,
    glareThreshold: 0.45,
    glareBloomAlpha: 0.25,
    glareLuminance: 1.0,
    glareRadiusScale: 1.0,
    glareSmooth: 1.0,
    bloomDesat: 0.0,
    localExpEnable: 1,
    localExpMiddleOffset: -3.0,
    localExpMiddleRange: 0.0,
    localExpHighlight: 0.0,
    localExpShadow: 0.07,
    localExpDetailBoost: 0.0,
    colorH: 0.0, colorS: 1.0, colorV: 1.0, contrast: 1.0,
    colorShift: [1, 1, 1], colorScale: [1, 1, 1],
    vignettePower: 0.53, vignetteRange: 1.30, vignetteShape: 0.20, vignetteAspectMax: 4.0,
    vignetteColor: [0, 0, 0, 0.9],
    lutGamma: 1.0, lut3DBlend: 1.0,
  };

  const DEFAULT_VIEWS = {
    oblique: { label: '斜上',     off: [4.2, 3.6, 6.2],      lookY: 1.0,  lookZ: 0.0,  fov: 40 },
    ingame:  { label: '实机背后', off: [-0.08, 1.85, -2.55], lookY: 0.62, lookZ: 1.30, fov: 48 },
    side:    { label: '侧面',     off: [7.2, 1.5, 0.2],      lookY: 1.0,  lookZ: 0.0,  fov: 40 },
    back:    { label: '背面',     off: [-1.8, 2.2, -6.8],    lookY: 1.0,  lookZ: 0.0,  fov: 40 },
    top:     { label: '顶视',     off: [0.01, 9.2, -0.01],   lookY: 1.0,  lookZ: 0.0,  fov: 40 },
  };
  const M900_ROT = new T.Matrix4().makeBasis(new T.Vector3(-1, 0, 0), new T.Vector3(0, 1, 0), new T.Vector3(0, 0, -1));

  // Shared NR texture + geometry cache across all moves
  const nrAssetCache = await window.SKILLPORT_NR_RUNTIME.loadAssetCache(nrSpec, specBase);
  const moveDataCache = new Map();

  let activeMove = null;
  let motion = null;
  let srcPack = null;
  let relinkFx = null;
  let nrFx = null;
  let DURATION = 3.5;
  let srcRef = [0, 0, 0];
  let nrRef = [0, 0, 0];
  let currentViews = { ...DEFAULT_VIEWS };
  let cameraOverride = null;
  let time = q.has('time') ? Number(q.get('time')) : 0.5;
  let currentView = q.get('view') || 'oblique';
  let playing = !q.has('capture');
  let lastNow = performance.now();

  if (q.get('bg')) $('bg').value = q.get('bg');
  if (q.get('mode')) $('renderMode').value = q.get('mode');
  else if (q.get('linear') === '1') $('renderMode').value = 'legacy';
  if (q.get('follow') === '0') $('follow').checked = false;
  if (q.get('axes') === '1' && $('axes')) $('axes').checked = true;
  $('play').textContent = playing ? '暂停' : '播放';

  function isRealGameMode() { return $('renderMode').value !== 'legacy'; }
  function isDaytimeGround() { return $('renderMode').value === 'realgame'; }

  function srcGroundAt(t) {
    const f = Math.max(0, Math.min(motion.frames - 1, t * motion.fps));
    const i0 = Math.floor(f), i1 = Math.min(motion.frames - 1, i0 + 1), u = f - i0;
    const g0 = motion.src.rootGround[i0], g1 = motion.src.rootGround[i1];
    return new T.Vector3(g0[0] + (g1[0] - g0[0]) * u, 0, g0[2] + (g1[2] - g0[2]) * u);
  }
  function srcRoot3DAt(t) {
    const arr = motion.src.root3D || motion.src.rootGround;
    const f = Math.max(0, Math.min(motion.frames - 1, t * motion.fps));
    const i0 = Math.floor(f), i1 = Math.min(motion.frames - 1, i0 + 1), u = f - i0;
    const p0 = arr[i0], p1 = arr[i1];
    return new T.Vector3(p0[0] + (p1[0] - p0[0]) * u, p0[1] + (p1[1] - p0[1]) * u, p0[2] + (p1[2] - p0[2]) * u);
  }
  function srcPelvisAt(t) {
    const arr = motion.src.pelvisPos || motion.src.rootGround;
    const f = Math.max(0, Math.min(motion.frames - 1, t * motion.fps));
    const i0 = Math.floor(f), i1 = Math.min(motion.frames - 1, i0 + 1), u = f - i0;
    const p0 = arr[i0], p1 = arr[i1];
    return new T.Vector3(p0[0] + (p1[0] - p0[0]) * u, p0[1] + (p1[1] - p0[1]) * u, p0[2] + (p1[2] - p0[2]) * u);
  }
  function srcWepHiltAt(t) {
    const arr = motion.src.wepHilt || motion.src.rootGround;
    const f = Math.max(0, Math.min(motion.frames - 1, t * motion.fps));
    const i0 = Math.floor(f), i1 = Math.min(motion.frames - 1, i0 + 1), u = f - i0;
    const p0 = arr[i0], p1 = arr[i1];
    return new T.Vector3(p0[0] + (p1[0] - p0[0]) * u, p0[1] + (p1[1] - p0[1]) * u, p0[2] + (p1[2] - p0[2]) * u);
  }
  function nrRootAt(t) {
    const f = Math.max(0, Math.min(motion.frames - 1, t * motion.fps));
    const i0 = Math.floor(f), i1 = Math.min(motion.frames - 1, i0 + 1), u = f - i0;
    const m0 = motion.nr.rootMotion[i0], m1 = motion.nr.rootMotion[i1];
    return new T.Vector3(m0[0] + (m1[0] - m0[0]) * u, m0[1] + (m1[1] - m0[1]) * u, m0[2] + (m1[2] - m0[2]) * u);
  }
  function nrDmy900At(t, ev) {
    const p = nrRootAt(t);
    const useY = ev?.useRootY ? p.y : 0;
    const out = M900_ROT.clone().setPosition(new T.Vector3(p.x, useY, p.z));
    return out;
  }

  function relinkAnchorForEvent(part, at, ev) {
    const tAnchor = ev?.worldFixed ? (ev.start ?? ev.time ?? 0) : at;
    if (ev?.trajectory) {
      const tr = ev.trajectory;
      const t0 = tr.spawnTime ?? ev.start ?? ev.time ?? 0;
      const dt = Math.max(0, at - t0);
      let org = new T.Vector3(0, 0, 0);
      if (tr.originMode === 'groundAtStart') org = srcGroundAt(t0);
      else if (tr.originMode === 'root3DAtStart') org = srcRoot3DAt(t0);
      else if (tr.originMode === 'pelvisAtStart') org = srcPelvisAt(t0);
      const sp = tr.startPos || [0, 0, 0];
      const vel = tr.vel || [0, 0, 0];
      const acc = tr.accel || [0, 0, 0];
      const pos = new T.Vector3(
        org.x + sp[0] + vel[0] * dt + 0.5 * acc[0] * dt * dt,
        org.y + sp[1] + vel[1] * dt + 0.5 * acc[1] * dt * dt,
        org.z + sp[2] + vel[2] * dt + 0.5 * acc[2] * dt * dt
      );
      const m = new T.Matrix4();
      if (tr.rotDeg) {
        const DEG = Math.PI / 180;
        m.makeRotationFromEuler(new T.Euler(tr.rotDeg[0] * DEG, tr.rotDeg[1] * DEG, tr.rotDeg[2] * DEG, 'ZYX'));
      }
      m.setPosition(pos);
      return m;
    }
    if (part === 1024 && motion.src.wepHilt) {
      return new T.Matrix4().setPosition(srcWepHiltAt(tAnchor));
    }
    const base = ev?.anchorMode === 'root3D'
      ? srcRoot3DAt(tAnchor)
      : (ev?.anchorMode === 'pelvis' ? srcPelvisAt(tAnchor) : srcGroundAt(tAnchor));
    if (ev?.anchorOffset) {
      base.x += ev.anchorOffset[0] || 0;
      base.y += ev.anchorOffset[1] || 0;
      base.z += ev.anchorOffset[2] || 0;
    }
    return new T.Matrix4().setPosition(base);
  }

  function resize(force = false) {
    for (const vp of [left, right]) {
      const c = vp.renderer.domElement;
      const w = Math.max(1, c.clientWidth || 640);
      const h = Math.max(1, c.clientHeight || 480);
      if (force || c.width !== w || c.height !== h) {
        vp.renderer.setSize(w, h, false);
        vp.depthTarget.setSize(w, h);
        vp.colorTarget.setSize(w, h);
        vp.pipeline?.setSize(w, h);
        vp.camera.aspect = w / h;
        vp.camera.updateProjectionMatrix();
      }
    }
  }

  function rebuildPipelines() {
    const mode = $('renderMode').value;
    const realgame = mode !== 'legacy';
    const daytime = mode === 'realgame';
    left.pipeline?.dispose?.();
    right.pipeline?.dispose?.();

    nrFx?.setRenderMode(realgame, nrPostParams.exposure, nrPostParams.preExposure, nrPostParams.slotDither);

    left.pipeline = window.RELINK_RENDER_PIPELINE.create({
      THREE: T, renderer: left.renderer, scene: left.scene, camera: left.camera,
      depthTarget: left.depthTarget, colorTarget: left.colorTarget,
      effectRoot: () => relinkFx?.root, helpers: () => [left.grid, left.axesGroup], linear: true,
      postProcess: true,
    });

    if (realgame) {
      right.pipeline = window.NR_POSTPROCESS_PIPELINE.create({
        THREE: T, renderer: right.renderer, scene: right.scene, camera: right.camera,
        depthTarget: right.depthTarget, colorTarget: right.colorTarget,
        effectRoot: () => nrFxRoot, helpers: () => [right.grid, right.axesGroup],
        params: { ...nrPostParams },
      });
    } else {
      right.pipeline = window.RELINK_RENDER_PIPELINE.create({
        THREE: T, renderer: right.renderer, scene: right.scene, camera: right.camera,
        depthTarget: right.depthTarget, colorTarget: right.colorTarget,
        effectRoot: () => nrFxRoot, helpers: () => [right.grid, right.axesGroup], linear: true,
      });
    }

    for (const vp of [left, right]) {
      vp.dayEnv.env.visible = daytime;
      vp.grid.visible = !daytime;
      if (daytime) {
        const isRight = vp === right;
        vp.sun.color.setRGB(1.0, 0.86, 0.62);
        vp.hemi.color.setRGB(0.95, 0.88, 0.72);
        vp.hemi.groundColor.setRGB(0.32, 0.24, 0.14);
        vp.hemi.intensity = isRight ? 0.20 : 0.72;
        vp.sun.intensity = isRight ? 1.05 : 1.30;
      } else {
        vp.sun.color.setHex(0xfff5e4);
        vp.hemi.color.setHex(0xfff4e0);
        vp.hemi.groundColor.setHex(0x3b402c);
        vp.hemi.intensity = 1.1;
        vp.sun.intensity = 1.6;
      }
    }
    $('bg').disabled = daytime;
    resize(true);
  }

  async function loadMove(moveId) {
    window.__ready = false;
    $('status').hidden = false;
    $('status').textContent = `正在加载技能 ${moveId}…`;
    const mv = previewCfg.moves.find(m => m.id === moveId) || previewCfg.moves[0];
    activeMove = mv;
    moveSel.value = mv.id;

    if (relinkFx) {
      if (relinkFx.root && relinkFx.root.parent) relinkFx.root.parent.remove(relinkFx.root);
      relinkFx.dispose?.();
      relinkFx = null;
    }
    if (nrFx) {
      nrFx.dispose();
      nrFx = null;
    }

    if (!moveDataCache.has(mv.id)) {
      const [sp, mp] = await Promise.all([
        fetchGzJson(`data/relink_source_${mv.id}.json.gz`),
        fetchGzJson(`data/motion_pair_${mv.id}.json.gz`),
      ]);
      moveDataCache.set(mv.id, { srcPack: sp, motion: mp });
    }
    const cached = moveDataCache.get(mv.id);
    srcPack = cached.srcPack;
    motion = cached.motion;
    DURATION = mv.duration ?? motion.duration;
    $('seek').max = DURATION.toFixed(4);

    // Populate view & layer dropdowns for active move
    currentViews = { ...DEFAULT_VIEWS, ...(mv.views || {}) };
    const viewSel = $('view');
    const prevView = currentView;
    viewSel.innerHTML = '';
    for (const [vk, vc] of Object.entries(currentViews)) {
      const opt = document.createElement('option');
      opt.value = vk;
      opt.textContent = vc.label || vk;
      viewSel.appendChild(opt);
    }
    currentView = currentViews[prevView] ? prevView : 'oblique';
    viewSel.value = currentView;

    const laySel = $('layers');
    laySel.innerHTML = '';
    const filters = mv.layerFilters && mv.layerFilters.length ? mv.layerFilters : [{ value: 'all', label: '完整连播' }];
    for (const lf of filters) {
      const opt = document.createElement('option');
      opt.value = lf.value;
      opt.textContent = lf.label;
      laySel.appendChild(opt);
    }
    laySel.value = filters[0].value;

    $('leftTitle').textContent = mv.leftLabel || `原作 Relink · ${mv.label}`;
    $('rightTitle').textContent = mv.rightLabel || `NR 原生 · ${mv.label}`;

    const refF = Math.min(mv.refFrame ?? Math.floor(motion.frames * 0.25), motion.frames - 1);
    srcRef = motion.src.rootGround[refF];
    nrRef = motion.nr.rootMotion[refF];
    left.dayEnv.ground.position.set(srcRef[0], -0.005, srcRef[2]);
    left.dayEnv.dummy.position.set(srcRef[0], 0.0, srcRef[2] + (mv.dummyZ ?? 2.65));
    left.dayEnv.wall.position.set(srcRef[0], 1.9, srcRef[2] + (mv.wallZ ?? 14.0));
    right.dayEnv.ground.position.set(nrRef[0], -0.005, -nrRef[2]);
    right.dayEnv.dummy.position.set(nrRef[0], 0.0, -nrRef[2] + (mv.dummyZ ?? 2.65));
    right.dayEnv.wall.position.set(nrRef[0], 1.9, -nrRef[2] + (mv.wallZ ?? 14.0));

    const charId = mv.character || previewCfg.character || 'pl1400';
    const wepId = mv.weapon || previewCfg.weapon || 'wp1400';
    relinkFx = window.RELINK_EFFECTS.create({
      THREE: T,
      scene: left.scene,
      camera: left.camera,
      renderer: left.renderer,
      assetBase: 'data/',
      profiles: srcPack.profiles,
      textures: srcPack.textures,
      geometries: srcPack.geometries,
      fixedPrograms: srcPack.native_fixed_programs,
      getModelContexts: () => [
        { native_context_selector: 0, native_caller_model_id: charId, native_caller_instance_id: charId, available: true },
        { native_context_selector: 1, native_caller_model_id: wepId, native_caller_instance_id: wepId, available: true },
        { native_context_selector: 255, native_caller_model_id: charId, native_caller_instance_id: charId, available: true },
      ],
      getAnchorAt: relinkAnchorForEvent,
      getSourceMeshes: () => leftRig.meshes,
      getCallerRotationAt: () => [0, 0, 0],
      getFixedSceneInputs: (_at, _ev, _lay, clock) => ({
        caller_vector: null,
        scene_wind: [0, 0, 0],
        wind_receiver: { receiverVector: [0, 0, 0], sceneDeltaSeconds: (clock?.nativeStep || 0) / 60, nativeWindFrame: clock?.nativeAge || 0 },
      }),
      getScreenConfiguration: () => ({
        logicalWidth: left.renderer.domElement.clientWidth || 640,
        logicalHeight: left.renderer.domElement.clientHeight || 480,
        renderWidth: left.depthTarget.width,
        renderHeight: left.depthTarget.height,
      }),
      getSceneDepth: () => ({
        texture: left.depthTarget.depthTexture,
        colorTexture: left.colorTarget.texture,
        width: left.depthTarget.width,
        height: left.depthTarget.height,
        near: left.camera.near,
        far: left.camera.far,
        projectionMatrixInverse: left.camera.projectionMatrixInverse,
        cameraMatrixWorld: left.camera.matrixWorld,
        viewMatrix: left.camera.matrixWorldInverse,
      }),
    });
    await relinkFx.ready;
    await relinkFx.setTimeline(srcPack.timeline);

    nrFx = await window.SKILLPORT_NR_RUNTIME.create({
      spec: nrSpec,
      taeSchedule: mv.taeSchedule,
      duration: DURATION,
      scene: right.scene,
      camera: right.camera,
      rootGroup: nrFxRoot,
      getAnchorAt: nrDmy900At,
      getSceneColor: () => ({ texture: right.colorTarget.texture, width: right.colorTarget.width, height: right.colorTarget.height }),
      base: specBase,
      layerFilters: filters,
      assetCache: nrAssetCache,
    });
    window.__relinkFx = relinkFx;
    window.__nrFx = nrFx;

    rebuildPipelines();
    time = Math.min(DURATION, mv.defaultTime ?? 0.5);
    $('status').hidden = true;
    window.__ready = true;
    render(time, currentView);
  }

  function setCameras(t, view) {
    const cfg = cameraOverride || currentViews[view] || DEFAULT_VIEWS.oblique;
    const off = cfg.off;
    const follow = $('follow').checked;
    const lCenter = follow ? srcGroundAt(t) : new T.Vector3(srcRef[0], 0, srcRef[2]);
    const nrR = nrRootAt(t);
    const rCenter = follow ? new T.Vector3(nrR.x, 0, -nrR.z) : new T.Vector3(nrRef[0], 0, -nrRef[2]);

    for (const [vp, ctr] of [[left, lCenter], [right, rCenter]]) {
      if (vp.camera.fov !== cfg.fov) {
        vp.camera.fov = cfg.fov;
        vp.camera.updateProjectionMatrix();
      }
      const target = cfg.target || [ctr.x + (cfg.lookX || 0), cfg.lookY, ctr.z + (cfg.lookZ || 0)];
      vp.camera.position.set(
        (cfg.target ? target[0] : ctr.x) + off[0],
        target[1] + off[1],
        (cfg.target ? target[2] : ctr.z) + off[2],
      );
      vp.camera.lookAt(...target);
      vp.camera.updateMatrixWorld(true);
    }
  }

  function updateAxesMarkers(t) {
    const show = Boolean($('axes')?.checked);
    left.axesGroup.visible = show;
    right.axesGroup.visible = show;
    if (!show) return;
    const lOrg = srcGroundAt(t);
    const nrR = nrRootAt(t);
    const rOrg = new T.Vector3(nrR.x, 0, -nrR.z);
    left.originAxes.position.copy(lOrg);
    right.originAxes.position.copy(rOrg);

    const am = activeMove?.axesMarkers || {};
    const lPatterns = Array.isArray(am.leftMatch) ? am.leftMatch : (am.leftMatch ? [am.leftMatch] : []);
    const rGroups = Array.isArray(am.rightGroup) ? am.rightGroup : (am.rightGroup ? [am.rightGroup] : []);
    const lMats = [], rMats = [];
    if (lPatterns.length) {
      relinkFx.root.traverse(o => {
        if (o.isMesh && o.visible && lPatterns.some(p => (o.name || '').includes(p))) {
          o.updateMatrixWorld(true);
          lMats.push(o.matrixWorld.clone());
        }
      });
    }
    if (rGroups.length) {
      nrFxRoot.traverse(o => {
        if (o.isMesh && o.visible && rGroups.includes(o.userData?.nrGroup)) {
          o.updateMatrixWorld(true);
          rMats.push(o.matrixWorld.clone());
        }
      });
    }
    const pos = new T.Vector3(), quat = new T.Quaternion(), scl = new T.Vector3();
    for (const [vp, mats] of [[left, lMats], [right, rMats]]) {
      for (let i = 0; i < vp.waveAxes.length; i++) {
        const h = vp.waveAxes[i];
        if (i < mats.length) {
          mats[i].decompose(pos, quat, scl);
          h.position.copy(pos);
          h.quaternion.copy(quat);
          h.visible = true;
        } else {
          h.visible = false;
        }
      }
    }
  }

  function applyLeftLayerFilter(layerFilter) {
    if (!layerFilter || layerFilter === 'all') return;
    const f = (activeMove?.layerFilters || []).find(x => x.value === layerFilter);
    if (!f || !f.left) return;
    const pats = Array.isArray(f.left) ? f.left : [f.left];
    relinkFx.root.traverse(o => {
      if (!o.isMesh || !o.visible) return;
      const nm = o.name || '';
      const pid = o.userData?.profile_id || '';
      if (!pats.some(p => nm.includes(p) || pid.includes(p))) o.visible = false;
    });
  }

  function getPhaseLabel(t) {
    for (const ph of activeMove?.phases || []) {
      if (t < ph.end) return ph.label;
    }
    return activeMove?.label || '';
  }

  function render(t = time, view = currentView) {
    if (!activeMove) return;
    time = Math.max(0, Math.min(DURATION, Number(t) || 0));
    currentView = view;
    resize();
    setCameras(time, view);

    const sp = sampleFrame(motion.src, time, motion.fps, motion.frames);
    leftRig.setPose(sp.joints, sp.hilt, sp.tip, motion.segments);
    const np = sampleFrame(motion.nr, time, motion.fps, motion.frames);
    rightRig.setPose(np.joints, np.hilt, np.tip, motion.segments);

    const layerFilter = $('layers').value;
    relinkFx.update(time);
    applyLeftLayerFilter(layerFilter);
    const nrActive = nrFx.update(time, layerFilter);
    updateAxesMarkers(time);

    const daytime = isDaytimeGround();
    const bgLeft = daytime ? new T.Color(0x525d66) : new T.Color($('bg').value);
    const bgRight = daytime ? new T.Color(0x424b51) : new T.Color($('bg').value);
    left.renderer.setClearColor(bgLeft);
    right.renderer.setClearColor(bgRight);
    left.scene.background = bgLeft;
    right.scene.background = bgRight;

    left.pipeline.render();
    right.pipeline.render();

    const phaseLabel = getPhaseLabel(time);
    const rModeText = isRealGameMode()
      ? `NR ReinhardEx(a=${nrPostParams.reinhardContrast.toFixed(2)})+Bloom`
      : right.pipeline.stats.mode;
    const lModeText = left.pipeline.postProcess ? 'Relink 游戏画面 (Hable+Bloom)' : left.pipeline.stats.mode;
    $('leftInfo').textContent = `${phaseLabel} · 原层 ${relinkFx.status().rendered_layers} · ${lModeText}`;
    $('rightInfo').textContent = `${phaseLabel} · NR 实例 ${nrActive} · ${rModeText}`;
    $('seek').value = time;
    $('clock').textContent = `${time.toFixed(3)} / ${DURATION.toFixed(3)} s`;
  }

  function renderIsolated(t = time, view = currentView, leftPatterns = null, rightGroups = null, excludeRightGroups = null, rightFxrIds = null) {
    time = Math.max(0, Math.min(DURATION, Number(t) || 0));
    currentView = view;
    resize();
    setCameras(time, view);
    const sp = sampleFrame(motion.src, time, motion.fps, motion.frames);
    leftRig.setPose(sp.joints, sp.hilt, sp.tip, motion.segments);
    const np = sampleFrame(motion.nr, time, motion.fps, motion.frames);
    rightRig.setPose(np.joints, np.hilt, np.tip, motion.segments);

    relinkFx.update(time);
    const hidL = [], hidR = [];
    if (Array.isArray(leftPatterns)) {
      relinkFx.root.traverse(o => {
        if ((o.isMesh || o.isSprite) && o.visible) {
          const nm = o.name || '';
          const pid = o.userData?.profile_id || '';
          if (!leftPatterns.some(p => nm.includes(p) || pid.includes(p))) { o.visible = false; hidL.push(o); }
        }
      });
    }
    nrFx.update(time, 'all');
    if (Array.isArray(rightGroups) || (Array.isArray(excludeRightGroups) && excludeRightGroups.length) || Array.isArray(rightFxrIds)) {
      right.scene.traverse(o => {
        if (o.isMesh && o.visible && o.userData?.nrGroup) {
          const g = o.userData.nrGroup;
          const fxKey = String(o.userData.nrFxrId || '');
          const fxNum = Number(fxKey.split('_').pop());
          const groupMatch = !Array.isArray(rightGroups) || rightGroups.some(p => g === p || (p.endsWith('*') && g.startsWith(p.slice(0, -1))));
          const fxMatch = !Array.isArray(rightFxrIds) || rightFxrIds.includes(fxNum);
          if (!groupMatch || !fxMatch ||
              (Array.isArray(excludeRightGroups) && excludeRightGroups.includes(g))) {
            o.visible = false; hidR.push(o);
          }
        }
      });
    }
    updateAxesMarkers(time);

    const daytime = isDaytimeGround();
    const bgLeft = daytime ? new T.Color(0x525d66) : new T.Color($('bg').value);
    const bgRight = daytime ? new T.Color(0x424b51) : new T.Color($('bg').value);
    left.renderer.setClearColor(bgLeft); right.renderer.setClearColor(bgRight);
    left.scene.background = bgLeft; right.scene.background = bgRight;
    left.pipeline.render();
    right.pipeline.render();
    for (const o of hidL) o.visible = true;
    for (const o of hidR) o.visible = true;
  }

  window.__setMove = async id => { await loadMove(id); };
  window.__render = render;
  window.__renderIsolated = renderIsolated;
  window.__inspectState = (tm, vw = 'ingame', profileFilter = '') => {
    render(tm, vw);
    left.scene.updateMatrixWorld(true);
    right.scene.updateMatrixWorld(true);
    const outL = [], outR = [];
    const box = new T.Box3(), p = new T.Vector3(), qv = new T.Quaternion(), s = new T.Vector3();
    const point = new T.Vector3();
    function currentBounds(o) {
      const geometry = o.geometry;
      const pos = geometry?.getAttribute('position');
      const range = geometry?.drawRange;
      if (pos && Number.isFinite(range?.count)) {
        box.makeEmpty();
        const indices = geometry.index;
        const end = Math.min(range.start + range.count, indices?.count ?? pos.count);
        for (let i = range.start; i < end; i++) {
          point.fromBufferAttribute(pos, indices ? indices.getX(i) : i);
          box.expandByPoint(point);
        }
        box.applyMatrix4(o.matrixWorld);
      } else {
        box.setFromObject(o);
      }
    }
    relinkFx.root.traverseVisible(o => {
      if ((o.isMesh || o.isSprite) && o.visible) {
        const pid = o.userData?.profile_id || '';
        if (profileFilter && !pid.includes(profileFilter) && !(o.name || '').includes(profileFilter)) return;
        o.matrixWorld.decompose(p, qv, s);
        currentBounds(o);
        outL.push({
          name: o.name, profile: pid, layer: o.userData?.layer, particle: o.userData?.particle,
          eventIndex: o.userData?.captureEventIndex,
          pos: p.toArray().map(v => +v.toFixed(3)),
          scale: s.toArray().map(v => +v.toFixed(3)),
          boxMin: box.min.toArray().map(v => +v.toFixed(3)),
          boxMax: box.max.toArray().map(v => +v.toFixed(3)),
          col: o.material?.uniforms?.nativeColor?.value?.toArray?.()?.map(v => +v.toFixed(3)),
        });
      }
    });
    right.scene.traverseVisible(o => {
      if (o.isMesh && o.visible && o.userData?.nrGroup) {
        o.matrixWorld.decompose(p, qv, s);
        box.setFromObject(o);
        outR.push({
          group: o.userData.nrGroup,
          fxrId: Number(String(o.userData.nrFxrId || "").split("_").pop()),
          pos: p.toArray().map(v => +v.toFixed(3)),
          scale: s.toArray().map(v => +v.toFixed(3)),
          boxMin: box.min.toArray().map(v => +v.toFixed(3)),
          boxMax: box.max.toArray().map(v => +v.toFixed(3)),
        });
      }
    });
    return { move: activeMove.id, t: tm, relinkStatus: relinkFx.status(), left: outL, right: outR };
  };
  window.__setAxes = b => { if ($('axes')) $('axes').checked = !!b; render(time, currentView); };
  window.__setCameraOverride = cfg => { cameraOverride = cfg; render(time, currentView); };
  window.__setCaptureCamera = cfg => { cameraOverride = cfg; };
  window.__captureTrajectoryAnchor = (event, t) =>
    new T.Vector3().setFromMatrixPosition(relinkAnchorForEvent(-1, t, event)).toArray();
  window.__setLayer = k => { $('layers').value = k; render(time, currentView); };
  window.__setSpeed = s => { $('speed').value = String(s); };
  window.__setMode = m => { $('renderMode').value = m; rebuildPipelines(); render(time, currentView); };
  window.__setNrPost = p => {
    Object.assign(nrPostParams, p || {});
    if (right.pipeline?.params) Object.assign(right.pipeline.params, nrPostParams);
    nrFx?.setRenderMode(isRealGameMode(), nrPostParams.exposure, nrPostParams.preExposure, nrPostParams.slotDither);
    render(time, currentView);
  };
  window.__stats = () => ({
    move: activeMove?.id, time, view: currentView, mode: $('renderMode').value,
    leftMode: left.pipeline?.stats?.mode, rightMode: right.pipeline?.stats?.mode,
    relinkStatus: relinkFx?.status?.(),
    glErrors: [left.renderer.getContext().getError(), right.renderer.getContext().getError()],
    errors: errors.slice(),
  });

  moveSel.onchange = () => { loadMove(moveSel.value); };
  $('view').onchange = () => render(time, $('view').value);
  $('layers').onchange = () => render(time, currentView);
  $('bg').onchange = () => render(time, currentView);
  $('follow').onchange = () => render(time, currentView);
  if ($('axes')) $('axes').onchange = () => render(time, currentView);
  $('renderMode').onchange = () => { rebuildPipelines(); render(time, currentView); };
  $('seek').oninput = () => { playing = false; $('play').textContent = '播放'; render(Number($('seek').value), currentView); };
  $('play').onclick = () => { playing = !playing; $('play').textContent = playing ? '暂停' : '播放'; lastNow = performance.now(); };
  $('restart').onclick = () => { time = 0; playing = true; $('play').textContent = '暂停'; lastNow = performance.now(); render(0, currentView); };
  window.addEventListener('resize', () => render(time, currentView));

  const initMove = q.get('move') || previewCfg.moves[0].id;
  await loadMove(initMove);
  if (q.has('time')) render(Number(q.get('time')), currentView);

  function tick(now) {
    requestAnimationFrame(tick);
    const dt = Math.min(0.05, (now - lastNow) / 1000);
    lastNow = now;
    if (playing && window.__ready) {
      let next = time + dt * Number($('speed').value);
      if (next > DURATION) next = 0;
      render(next, currentView);
    }
  }
  requestAnimationFrame(tick);
})().catch(e => {
  window.__failed = String(e.stack || e);
  const el = document.getElementById('status');
  if (el) { el.hidden = false; el.textContent = '加载失败：' + e.message; }
  console.error(e);
});
