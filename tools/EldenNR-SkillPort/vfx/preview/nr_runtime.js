/* Generic Native NR FXR multi-event runner for SkillPort VFX preview.
 * Uses ABI_ENGINE.Simulation, ABI_FAMILIES (S[Magic_Dagger] DXIL GLSL), and ABI_RICH_CONTRACT hard gates.
 * Supports shared texture/geometry cache across multiple skills and detached (follow=false) world-anchored events.
 */
(() => {
  'use strict';
  const T = window.THREE;
  const E = window.ABI_ENGINE;
  const F = window.ABI_FAMILIES;
  const DEG = Math.PI / 180;

  function b64Bytes(b64) {
    const bin = atob(b64);
    const out = new Uint8Array(bin.length);
    for (let i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
    return out;
  }

  async function loadTexture(t, base) {
    if (t.levelPack) {
      const bytes = b64Bytes(t.levelPack);
      const levels = JSON.parse(await new Response(new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip'))).text());
      return loadTexture({ ...t, levelPack: null, levels }, base);
    }
    if (t.levels) {
      const levels = t.levels.map(l => ({ data: b64Bytes(l.data), width: l.w, height: l.h }));
      const x = new T.DataTexture(levels[0].data, t.w, t.h);
      x.mipmaps = levels;
      x.generateMipmaps = false;
      x.flipY = false;
      x.colorSpace = T.NoColorSpace;
      x.wrapS = x.wrapT = T.RepeatWrapping;
      x.magFilter = T.LinearFilter;
      x.minFilter = T.LinearMipmapLinearFilter;
      x.needsUpdate = true;
      return x;
    }
    const resp = await fetch(t.inlinePng || (base + '/' + t.file));
    if (!resp.ok) throw Error('Failed to load NR texture: ' + t.file);
    const bmp = await createImageBitmap(await resp.blob(), { premultiplyAlpha: 'none', colorSpaceConversion: 'none', imageOrientation: 'none' });
    const x = new T.Texture(bmp);
    x.flipY = false;
    x.colorSpace = T.NoColorSpace;
    x.wrapS = x.wrapT = T.RepeatWrapping;
    x.magFilter = T.LinearFilter;
    x.minFilter = T.LinearMipmapLinearFilter;
    x.needsUpdate = true;
    return x;
  }

  function makeGeometry(m) {
    const g = new T.BufferGeometry();
    g.setAttribute('position', new T.Float32BufferAttribute(m.position, 3));
    g.setAttribute('normal', new T.Float32BufferAttribute(m.normal, 3));
    g.setAttribute('uv', new T.Float32BufferAttribute(m.uv, 2));
    g.setAttribute('aCol', new T.Float32BufferAttribute(m.color, 4));
    g.setIndex(m.index);
    return g;
  }

  function setBlend(mat, blendMode, cullBack = false) {
    mat.transparent = true;
    mat.depthTest = true;
    mat.depthWrite = false;
    mat.side = cullBack ? T.BackSide : T.DoubleSide;
    mat.blending = T.CustomBlending;
    mat.blendSrc = blendMode === 'source' ? T.OneFactor : T.SrcAlphaFactor;
    mat.blendDst = blendMode === 'add' ? T.OneFactor : (blendMode === 'source' ? T.ZeroFactor : T.OneMinusSrcAlphaFactor);
    mat.blendSrcAlpha = T.ZeroFactor;
    mat.blendDstAlpha = blendMode === 'source' ? T.ZeroFactor : T.OneMinusSrcAlphaFactor;
    mat.toneMapped = false;
    return mat;
  }

  const BB_VS = `varying vec2 q; varying vec4 vc; attribute vec4 aCol;
    void main() { q = uv; vc = aCol; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }`;
  const BB_FS = `uniform sampler2D tex, texMask; uniform vec4 tint, maskUv; uniform vec2 atlas;
    uniform float frame, colorScale, sprite, invExposure, alphaThreshold, layered;
    varying vec2 q; varying vec4 vc;
    void main() {
      float fi = mod(floor(frame), atlas.x * atlas.y);
      vec2 p = (clamp(q, 0.0, 0.999) + vec2(mod(fi, atlas.x), floor(fi / atlas.x))) / atlas;
      vec4 v = texture2D(tex, p);
      if (layered > 0.5) {
        vec4 m = texture2D(texMask, (q - 0.5) * maskUv.xy + 0.5 + maskUv.zw);
        v.a *= mix(1.0, dot(m.rgb, vec3(1.0 / 3.0)), m.a);
      }
      float alpha = v.a * clamp(tint.a, 0.0, 1.0) * vc.a;
      if (alpha <= alphaThreshold) discard;
      vec3 rgb = v.rgb * tint.rgb * colorScale * invExposure;
      if (sprite > 0.5) {
        float len = length(tint.rgb);
        vec3 n = len > 0.00001 ? tint.rgb / len : vec3(0.0);
        rgb = v.rgb * v.rgb * n * n * len * colorScale * invExposure;
      }
      gl_FragColor = vec4(rgb, alpha);
    }`;

  function makeMaterial(g, textures, blendOverride, getModeState) {
    const modeStr = blendOverride ?? g.blend;
    const isAdd = modeStr === 'add';
    const ms = getModeState ? getModeState() : { realGame: true, invExposure: 1.0, preExposure: 1.0, slotDither: 0.0 };
    if (g.program === 'magic_dagger') {
      const vs = F.COMMON_VS.replace('#version 300 es', '').replaceAll('aPos', 'position').replaceAll('aNrm', 'normal').replace('aUv1', 'uv1').replaceAll('aUv', 'uv');
      const tiles = (g.uvTile && g.uvTile.length === 4)
        ? g.uvTile.map(v => new T.Vector4(v[0], v[1], v[2] || 0, v[3] || 0))
        : Array.from({ length: 4 }, () => new T.Vector4(1, 1, 0, 0));
      const ar = g.alphaRef || [14 / 255, 42 / 255];
      const uniforms = {
        uModel: { value: new T.Matrix4() },
        uViewProj: { value: new T.Matrix4() },
        uUvOff: { value: new T.Vector2() },
        uCam: { value: new T.Vector3() },
        uTime: { value: 0 },
        uDifMapMulCol: { value: new T.Vector4(1, 1, 1, 1) },
        uSlot: { value: new T.Vector4(1, 1, 1, 1) },
        uTile: { value: tiles },
        uSrgbMatColor: { value: ms.realGame ? 1.0 : 0.0 },
        uAlphaRef: { value: new T.Vector2(ar[0], ar[1]) },
        uEnableFwdA: { value: ms.realGame ? 1.0 : 0.0 },
        uSlotDither: { value: ms.slotDither || 0.0 },
        uPreExposure: { value: ms.realGame ? (ms.preExposure || 1.0) : 1.0 },
        uIsAdditive: { value: isAdd ? 1.0 : 0.0 },
      };
      for (const [k, val] of Object.entries({ ...F.MAGIC_DAGGER_DEFAULTS, ...g.statics })) {
        if (k === 'colorScale') continue;
        uniforms[k] = { value: Array.isArray(val) ? (val.length === 2 ? new T.Vector2(...val) : new T.Vector4(...val)) : val };
      }
      for (let i = 1; i < 5; i++) uniforms['tex' + i] = { value: textures[g.textures['tex' + i]] };
      const mat = new T.RawShaderMaterial({
        glslVersion: T.GLSL3,
        vertexShader: vs,
        fragmentShader: F.MAGIC_DAGGER_FS.replace('#version 300 es', ''),
        uniforms,
      });
      return setBlend(mat, modeStr, Boolean(g.cullBack));
    }
    if (g.program === 'soft_nolight' || g.program === 'nolight') {
      const vs = F.COMMON_VS.replace('#version 300 es', '').replaceAll('aPos', 'position').replaceAll('aNrm', 'normal').replace('aUv1', 'uv1').replaceAll('aUv', 'uv');
      const t0 = (g.uvTile && Array.isArray(g.uvTile[0])) ? g.uvTile[0] : [1, 1, 0, 0];
      const dm = g.diffuseMapColor || [1, 1, 1, 1];
      const st = { ...F.SOFT_NOLIGHT_DEFAULTS, ...(g.statics || {}) };
      const c0 = Array.isArray(st.color_0) ? st.color_0 : [1, 1, 1, 1];
      const uniforms = {
        uModel: { value: new T.Matrix4() },
        uViewProj: { value: new T.Matrix4() },
        uUvOff: { value: new T.Vector2() },
        uTile0: { value: new T.Vector4(t0[0], t0[1], t0[2] || 0, t0[3] || 0) },
        uDifMapMulCol: { value: new T.Vector4(dm[0], dm[1], dm[2], dm[3] ?? 1) },
        uSlot: { value: new T.Vector4(1, 1, 1, 1) },
        color_0: { value: new T.Vector4(c0[0], c0[1], c0[2], c0[3] ?? 1) },
        float_0: { value: Number(st.float_0 ?? 0.001) },
        uSrgbMatColor: { value: ms.realGame ? 1.0 : 0.0 },
        uPreExposure: { value: ms.realGame ? (ms.preExposure || 1.0) : 1.0 },
        tex0: { value: textures[g.textures.tex0 ?? g.textures.tex1] },
      };
      const mat = new T.RawShaderMaterial({
        glslVersion: T.GLSL3,
        vertexShader: vs,
        fragmentShader: F.SOFT_NOLIGHT_FS.replace('#version 300 es', ''),
        uniforms,
      });
      return setBlend(mat, modeStr, Boolean(g.cullBack));
    }
    const cols = Math.max(1, g.native.columns || 1);
    const rows = Math.max(1, Math.ceil((g.native.totalFrames || 1) / cols));
    const mat = new T.ShaderMaterial({
      vertexShader: BB_VS,
      fragmentShader: BB_FS,
      uniforms: {
        tex: { value: textures[g.textures.tex1] },
        texMask: { value: textures[g.textures.tex2 || g.textures.tex1] },
        maskUv: { value: new T.Vector4(1, 1, 0, 0) },
        layered: { value: g.textures.tex2 ? 1 : 0 },
        tint: { value: new T.Vector4(1, 1, 1, 1) },
        atlas: { value: new T.Vector2(cols, rows) },
        frame: { value: 0 },
        sprite: { value: 1 },
        colorScale: { value: g.native.colorScale || 1 },
        invExposure: { value: ms.invExposure },
        alphaThreshold: { value: 0 },
      },
    });
    return setBlend(mat, modeStr);
  }

  async function loadAssetCache(spec, base) {
    for (const fxr of Object.values(spec.nativeFxrs || {})) {
      window.ABI_RICH_CONTRACT.tree(fxr);
    }
    const textures = {};
    for (const [k, t] of Object.entries(spec.textures || {})) {
      textures[k] = await loadTexture(t, base);
    }
    const modelGeoms = new Map();
    for (const g of (spec.groups || []).filter(x => x.mesh)) {
      modelGeoms.set(g.key, makeGeometry(spec.meshes[g.mesh]));
    }
    const byKey = Object.fromEntries((spec.groups || []).map(g => [g.key, g]));
    return { textures, modelGeoms, byKey };
  }

  async function create({ spec, taeSchedule, duration, scene, camera, rootGroup, getAnchorAt, getSceneColor, base = 'spec/v1', layerFilters = null, assetCache = null }) {
    const cache = assetCache || await loadAssetCache(spec, base);
    const { textures, modelGeoms, byKey } = cache;
    const schedule = taeSchedule || spec.taeSchedule || [];
    const totalDur = duration ?? spec.duration ?? 5.0;

    const sims = [];
    for (let idx = 0; idx < schedule.length; idx++) {
      const ev = schedule[idx];
      const id = ev.fxrId ?? ev.ffx;
      const fxr = spec.nativeFxrs[String(id)];
      if (!fxr) throw Error('Missing nativeFxrs entry for FXR ' + id);
      const protos = new Map();
      for (const b of spec.nativeBindings[String(id)] || []) {
        protos.set('f' + id + '/' + b.path.join('/'), byKey[b.key]);
      }
      const host = {
        anchor: (globalTime, _dummy, _wep) => getAnchorAt(ev.follow === false ? ev.start : globalTime, ev),
        rootTransform: (globalTime) => getAnchorAt(globalTime, ev),
      };
      const sim = new E.Simulation(
        { id, fxrId: id, start: ev.start, end: ev.end, duration: totalDur, dummy: ev.dummy ?? ev.dmy ?? 900, follow: ev.follow !== false, sourceKey: 'nightreign' },
        { [id]: fxr },
        host
      );
      sims.push({ ev, id, simKey: `${idx}_${id}`, sim, protos });
    }

    const pool = new Map();
    const objects = [];
    const invDisplay = new T.Matrix4().makeScale(1, 1, -1);
    const filterMap = new Map((layerFilters || []).map(f => [f.value, f]));

    function getMesh(simKey, p, g) {
      const key = simKey + ':' + p.a.def.path + ':' + p.serial;
      let o = pool.get(key);
      if (o) return o;
      const a = p.a.c.appearance;
      if (a.type === 609) {
        o = new T.PointLight(0xffffff, 0, 6, 0.65);
      } else if (a.type === 10015) {
        o = new T.Mesh(modelGeoms.get(g.key), makeMaterial(g, textures, null, getModeState));
      } else if (a.type === 603 || a.type === 604) {
        const geo = new T.PlaneGeometry(1, 1);
        const uvAttr = geo.attributes.uv;
        for (let i = 0; i < uvAttr.count; i++) uvAttr.setY(i, 1.0 - uvAttr.getY(i));
        uvAttr.needsUpdate = true;
        geo.setAttribute('aCol', new T.Float32BufferAttribute(Array(16).fill(1), 4));
        const bm = a.blendMode === 1 ? 'source' : (a.blendMode === 4 || a.blendMode === 0 || a.blendMode === 7 ? 'add' : 'alpha');
        o = new T.Mesh(geo, makeMaterial(g, textures, bm, getModeState));
      } else if (a.type === 607) {
        const mat = new T.ShaderMaterial({
          uniforms: {
            normalTex: { value: textures[g.textures.normal] },
            maskTex: { value: textures[g.textures.mask] },
            sceneTex: { value: null },
            opacity: { value: 0 },
            screenSize: { value: new T.Vector2(1, 1) },
            strength: { value: 0.007 },
          },
          vertexShader: 'varying vec2 q; void main() { q = uv; gl_Position = projectionMatrix * modelViewMatrix * vec4(position, 1.0); }',
          fragmentShader: `uniform sampler2D normalTex, maskTex, sceneTex; uniform float opacity, strength; uniform vec2 screenSize; varying vec2 q;
            void main() {
              vec2 d = (texture2D(normalTex, q + vec2(0.0, -0.5)).rg * 2.0 - 1.0) * strength;
              float a = texture2D(maskTex, q).r * opacity;
              if (a <= 0.001) discard;
              gl_FragColor = vec4(texture2D(sceneTex, gl_FragCoord.xy / screenSize + d).rgb, a);
            }`,
          transparent: true, side: T.DoubleSide, depthWrite: false, toneMapped: false,
        });
        mat.blending = T.CustomBlending;
        mat.blendSrc = T.SrcAlphaFactor;
        mat.blendDst = T.OneMinusSrcAlphaFactor;
        mat.userData.native_screen_blur = true;
        o = new T.Mesh(new T.PlaneGeometry(1, 1), mat);
      } else {
        throw Error('Unsupported native NR appearance: ' + a.type);
      }
      o.frustumCulled = false;
      o.renderOrder = (a.type === 603 && a.blendMode === 1) ? 250 : (300 + (g.drawOrder ?? g.index));
      o.userData.nrGroup = g.key;
      o.userData.nrKind = g.kind;
      o.userData.nrFxrId = simKey;
      rootGroup.add(o);
      objects.push(o);
      pool.set(key, o);
      return o;
    }

    function layerVisible(layerFilter, g, simId) {
      if (!layerFilter || layerFilter === 'all') return true;
      const f = filterMap.get(layerFilter);
      if (f && f.right) {
        const r = f.right;
        if (r.fxrIds && !r.fxrIds.includes(simId)) return false;
        if (r.kinds && !r.kinds.includes(g.kind)) return false;
        if (r.groups && !r.groups.includes(g.key)) return false;
        return true;
      }
      return g.kind === layerFilter || g.key === layerFilter || String(simId) === layerFilter;
    }

    const camQ = new T.Quaternion();
    const localCamPos = new T.Vector3();

    let pointLightGain = 2.8;
    let modeState = { realGame: true, invExposure: 1.0 / 5.8, preExposure: 4.80, slotDither: 0.0 };
    function getModeState() { return modeState; }
    function setPointLightGain(g) { pointLightGain = Number(g) || 0; }
    function setRenderMode(realGame, exposure = 5.8, preExposure = 4.80, slotDither = 0.0) {
      modeState = {
        realGame: !!realGame,
        invExposure: realGame ? 1.0 / Math.max(0.1, Number(exposure) || 1.0) : 1.0,
        preExposure: realGame ? (Number(preExposure) || 1.0) : 1.0,
        slotDither: realGame ? (Number(slotDither) || 0.0) : 0.0,
      };
      for (const o of objects) {
        const u = o.material?.uniforms;
        if (!u) continue;
        if (u.uSrgbMatColor) u.uSrgbMatColor.value = modeState.realGame ? 1.0 : 0.0;
        if (u.uEnableFwdA) u.uEnableFwdA.value = modeState.realGame ? 1.0 : 0.0;
        if (u.uPreExposure) u.uPreExposure.value = modeState.preExposure;
        if (u.uSlotDither) u.uSlotDither.value = modeState.slotDither;
        if (u.invExposure) u.invExposure.value = modeState.invExposure;
      }
    }

    function update(time, layerFilter = 'all') {
      for (const o of objects) {
        o.visible = false;
        if (o.isPointLight) o.intensity = 0;
      }
      rootGroup.updateMatrixWorld(true);
      const sceneBg = getSceneColor?.();
      localCamPos.copy(camera.position).applyMatrix4(invDisplay);

      const viewDir = new T.Vector3(0, 0, -1).applyQuaternion(camera.quaternion);
      const camUp = new T.Vector3(0, 1, 0).applyQuaternion(camera.quaternion);
      const zL = viewDir.clone().multiply(new T.Vector3(-1, -1, 1)).normalize();
      const yL = camUp.clone().multiply(new T.Vector3(1, 1, -1)).normalize();
      const xL = new T.Vector3().crossVectors(yL, zL).normalize();
      yL.crossVectors(zL, xL).normalize();
      camQ.setFromRotationMatrix(new T.Matrix4().makeBasis(xL, yL, zL));

      let activeCount = 0;
      for (const entry of sims) {
        const { ev, id, simKey, sim, protos } = entry;
        if (time < ev.start) {
          if (sim.lastTime >= ev.start) sim.reset();
          continue;
        }
        const particles = sim.seek(time);
        for (const p of particles) {
          const a = p.a.c.appearance;
          const g = protos.get(p.a.def.path);
          if (!g) throw Error('Unbound native FXR path: ' + p.a.def.path);
          const o = getMesh(simKey, p, g);
          o.visible = layerVisible(layerFilter, g, id);
          if (!o.visible) continue;
          activeCount++;

          const age = Math.max(0, sim.time - (p.appearanceBorn ?? p.born));
          const ctx = {
            particleAge: age,
            activeTime: p.born - p.a.born + age,
            emissionTime: p.emissionTime ?? p.born,
            externalValues1: { 0: sim.time + 1e-7 >= p.a.stopTime ? 1 : 0 },
          };
          const evAttr = (k, d = 0) =>
            a.type === 10015 && (k === 'offsetUV' || k === 'unk_er_p1_20' || /^unk_nr_p1_(2[4-9]|3[0-9]|4[0-3])$/.test(k))
              ? E.value(a[k], age, p.serial, d, ctx)
              : E.attribute(a, k, ctx, p.serial, d);

          o.position.copy(p.pos);
          if (a.type === 609) {
            const c = evAttr('diffuseColor', [1, 1, 1, 1]);
            o.color.setRGB(c[0], c[1], c[2]);
            o.intensity = evAttr('diffuseMultiplier') * pointLightGain;
            o.distance = evAttr('radius');
            continue;
          }

          const rot = a.type === 10015
            ? [0, 0, 0]
            : ['X', 'Y', 'Z'].map(k => evAttr('rotation' + k) + E.attributeIntegral(a, 'angularSpeed' + k, age, ctx, p.serial, 'angularSpeedMultiplier' + k));
          const spin = new T.Quaternion().setFromEuler(new T.Euler(rot[0] * DEG, rot[1] * DEG, rot[2] * DEG, 'YXZ'));
          const baseQ = new T.Quaternion();
          if (a.type === 10015) {
            if (a.orientation === 2) {
              const fwd = new T.Vector3(0, 0, 1).applyQuaternion(p.rotation);
              baseQ.setFromUnitVectors(fwd, p.direction).multiply(p.rotation);
            } else if (a.orientation === 1) {
              baseQ.copy(camQ);
            } else if (a.orientation === 4) {
              const direction = camera.position.clone().sub(o.position);
              baseQ.setFromAxisAngle(new T.Vector3(0, 1, 0), Math.atan2(direction.x, direction.z));
            }
          } else if (a.orientation === 1) {
            baseQ.copy(camQ);
          } else if (a.orientation === 2) {
            baseQ.copy(p.rotation);
          }
          o.quaternion.copy(baseQ).multiply(spin);

          if (a.type === 10015 || a.type === 607) {
            let sz = ['X', 'Y', 'Z'].map(k => evAttr('size' + k, 1));
            if (a.uniformScale) sz = [sz[0], sz[0], sz[0]];
            o.scale.fromArray(sz).multiply(p.scale);
          } else {
            const w = evAttr('width', 1) * p.scale.x;
            const h = (a.uniformScale ? evAttr('width', 1) : evAttr('height', 1)) * p.scale.y;
            o.scale.set(w, h, 1);
          }
          o.updateMatrix();
          o.updateMatrixWorld(true);

          const c1 = evAttr('color1', [1, 1, 1, 1]);
          const c2 = evAttr('color2', [1, 1, 1, 1]);
          const c3 = evAttr('color3', [1, 1, 1, 1]);
          const tint = c1.map((v, i) => v * c2[i] * c3[i] * p.color[i]);
          const rgbMul = evAttr('rgbMultiplier', 1);
          const alphaMul = evAttr('alphaMultiplier', 1);
          const u = o.material.uniforms;

          if (a.type === 607) {
            u.opacity.value = evAttr('color', [1, 1, 1, 1])[3] * p.color[3] * alphaMul;
            u.strength.value = evAttr('intensity', 0.007);
            if (sceneBg) {
              u.sceneTex.value = sceneBg.texture;
              u.screenSize.value.set(sceneBg.width, sceneBg.height);
            }
          } else if (g.program === 'magic_dagger') {
            u.uModel.value.copy(o.matrixWorld);
            u.uViewProj.value.multiplyMatrices(camera.projectionMatrix, camera.matrixWorldInverse);
            u.uCam.value.copy(camera.position);
            u.uTime.value = sim.time;
            u.uSlot.value.fromArray(tint.map((v, i) => v * (i < 3 ? rgbMul * evAttr('rgbMultiplier2', 1) : alphaMul)));
            const off = evAttr('offsetUV', [0, 0]);
            const vel = E.attributeIntegral(a, 'speedUV', age, ctx, p.serial, 'speedMultiplierUV');
            u.uUvOff.value.set(off[0] + (vel?.[0] || 0), off[1] + (vel?.[1] || 0));
            const fields = {
              SC_Mask_Threshold: 'float_37',
              SC_Emissive: 'float_1',
              SC_Albedo02_Strength: 'float_3',
              SC_Albedo01_Strength: 'float_4',
            };
            for (let i = 0; i < 4; i++) {
              const words = a['unk_nr_s10_' + i] || [];
              const chars = [];
              for (const w of words) chars.push(w & 65535, (w >>> 16) & 65535);
              const name = String.fromCharCode(...chars).replace(/\0.*$/s, '');
              const field = fields[name];
              if (field && u[field]) u[field].value = evAttr('unk_nr_p1_' + (24 + 5 * i));
            }
          } else if (g.program === 'soft_nolight' || g.program === 'nolight') {
            u.uModel.value.copy(o.matrixWorld);
            u.uViewProj.value.multiplyMatrices(camera.projectionMatrix, camera.matrixWorldInverse);
            u.uSlot.value.fromArray(tint.map((v, i) => v * (i < 3 ? rgbMul * evAttr('rgbMultiplier2', 1) : alphaMul)));
            const off = evAttr('offsetUV', [0, 0]);
            const vel = E.attributeIntegral(a, 'speedUV', age, ctx, p.serial, 'speedMultiplierUV');
            u.uUvOff.value.set(off[0] + (vel?.[0] || 0), off[1] + (vel?.[1] || 0));
          } else {
            u.tint.value.fromArray(tint.map((v, i) => v * (i < 3 ? 1 : alphaMul)));
            u.colorScale.value = rgbMul;
            u.alphaThreshold.value = evAttr('alphaThreshold', 0) / 255;
            if (a.type === 604) {
              u.maskUv.value.set(
                evAttr('layer2ScaleU', 1), evAttr('layer2ScaleV', 1),
                evAttr('layer2OffsetU') + age * evAttr('layer2SpeedU'),
                evAttr('layer2OffsetV') + age * evAttr('layer2SpeedV'),
              );
            }
            u.frame.value = evAttr('frameIndex') + evAttr('frameIndexOffset');
          }
        }
      }
      return activeCount;
    }

    return {
      update,
      setPointLightGain,
      setRenderMode,
      objects,
      sims,
      dispose() {
        for (const o of objects) {
          rootGroup.remove(o);
          o.material?.dispose?.();
        }
      },
    };
  }

  window.SKILLPORT_NR_RUNTIME = { create, loadAssetCache };
})();
