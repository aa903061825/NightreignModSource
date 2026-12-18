"""fxr: every FXR the batch reaches (TAE 96/118 events, Bullet/SpEffectVfx/weapon sfx fields, FXR-to-FXR 2001
references until closed) gets a private dlc01 copy in NR format; params and TAE events are remapped to it.

Writes fxr/{lookup,selected,analysis,mapping,converted,adaptations,resource-missing,sounds}.json and
param-rows-final.json (param-rows.json with sfx fields remapped). IDs below 10000 are NR-shared commons.
"""
from __future__ import annotations

import re

from core import BINDER, ERR, P, load, save
from plan import reservations
from sources import source_file

NODE = 'node'
SFX_FIELDS = ('sfxId', 'traceSfxId', 'residentSfxId_')
SFX_NAMED = ('midstSfxId', 'initSfxId', 'finishSfxId')
SCRIPT = __import__('pathlib').Path(__file__).with_name('fxr.mjs')
SFX_TEMPLATE = 's84006.flver'  # NR one-mesh S[AMSN] effect model (albedo, shared s00003_m metallic, normal)


def sfx_field(k):
    return k.startswith(SFX_FIELDS) or k in SFX_NAMED


def lookup(b):
    F = b.work / 'fxr'
    banks = [('nr', b.effective(rel)) for rel in ('sfx/sfxbnd_commoneffects.ffxbnd.dcx', 'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx',
                                                  'sfx/sfxbnd_c0000.ffxbnd.dcx') if b.effective(rel)]
    banks += [('err', p) for p in sorted((ERR / 'sfx').glob('*common*ffxbnd.dcx'))]
    look = {'nr': {}, 'err': {}}
    for side, path in banks:
        report = F / (side + '-' + path.name + '-members.json')
        if not report.exists():
            b.run([BINDER, 'memberlist', path, report, 'shortname'], 'fxr/list-' + side + '-' + path.name)
        for m in load(report)['Members']:
            look[side].setdefault(m['Name'].lower(), dict(binder=str(path), member=m))
    save(F / 'lookup.json', look)
    return look


def select(b, look, roots):
    F = b.work / 'fxr'
    selected, missing = [], []
    for i in sorted(roots):
        name = f'f{i:09d}.fxr'
        r = look['err'].get(name) or look['nr'].get(name)
        if not r:
            missing.append(i)
            continue
        if i < 10000:
            continue
        resname = name.replace('.fxr', '.ffxreslist')
        rr = look['err'].get(resname) or look['nr'].get(resname)
        if not rr:
            raise SystemExit('源 ResourceList 缺失 ' + resname)
        dst = F / 'source' / str(i)
        dst.mkdir(parents=True, exist_ok=True)
        for item, nm in ((r, name), (rr, resname)):
            if not (dst / nm).exists():
                b.run([BINDER, 'extractmembers', item['binder'], dst, dst / (nm + '-extract.json'), nm], 'fxr/extract-' + nm)
        nat = look['nr'].get(name)
        if nat and r is not nat and not (F / 'native' / name).exists():
            # NR ships the same ID: its copy shows which ER-only words NR stores as 0 (fxr.mjs).
            b.run([BINDER, 'extractmembers', nat['binder'], F / 'native', F / 'native' / (name + '-extract.json'), name],
                  'fxr/native-' + name)
        selected.append(dict(id=i, path=str(dst / name), resPath=str(dst / resname), member=r['member'],
                             resourceMember=rr['member'], sourceBinder=r['binder']))
    save(F / 'selected.json', selected)
    save(F / 'missing.json', missing)
    return selected, missing


def native_reuse(b, ids):
    """FXRs the base already has in NR format (header byte 1) that NR's own same-ID row uses from the same field the
    source used: they stay native, as PortKit's native-reuse gate requires (a private copy loses the offset-addressed
    family), unless NR's file of that number is another effect (native_reuse.different_effects)."""
    import sys
    from core import PORTKIT
    sys.path.insert(0, str(PORTKIT))
    import portkit as pk
    from effect_bank import read_banks
    closure = load(b.work / 'closure-complete.json')
    owners = {}
    for fxr_id, refs in closure.get('external', {}).get('fxr', {}).items():
        for ref in refs:
            param, rest = ref.split(':', 1)
            rid, field = rest.split('.', 1)
            owners.setdefault(int(fxr_id), []).append((param, int(rid.split('[')[0]), field.split('[')[0]))
    ids = {i for i in ids if i in owners}
    if not ids:
        return set()
    readback, _ = read_banks(pk, [b.effective('regulation.bin').parent], ids, b.work / 'fxr' / 'native-reuse')
    base = pk.Regulation('nr', b.effective('regulation.bin'))
    want = {}
    for refs in owners.values():
        for param, rid, _ in refs:
            want.setdefault(param, set()).add(rid)
    base.fetch(want)
    keep = set()
    for i in ids:
        entry = readback['effects'].get(str(i))
        if entry and entry.get('nrHeader') == 1 and any(
                (base.get(p, r) or {}).get('cells', {}).get(f) == i for p, r, f in owners[i]):
            keep.add(i)
    from native_reuse import different_effects
    return keep - different_effects(pk, pk.Regulation('er', ERR / 'regulation.bin'), readback['effects'], keep,
                                    b.work / 'fxr' / 'native-reuse')


def private_models(b, look):
    """Source effect models whose number NR uses for another model (vertex count or materials differ) get a private
    number; fxr.mjs points the converted FXRs and their reslists at it and assemble ships the source FLVER under it.
    melee-b ERR s88240 (dlc02) is the thrown Smithscript hammer, NR s88240 a 110-vertex prop, so the
    private 402060-402062 showed NR's model and nothing seemed to fly out."""
    F = b.work / 'fxr'
    need = sorted({m for x in load(F / 'analysis.json') for m in x['resources']['models']})
    pairs = {}
    for m in need:
        s, n = look['err'].get(f's{m:05d}.flver'), look['nr'].get(f's{m:05d}.flver')
        if s and n and s['member'].get('Sha256') != n['member'].get('Sha256'):
            pairs[m] = (s, n)
    out = {}
    if pairs:
        paths = []
        for m, sides in pairs.items():
            for side, item in zip(('err', 'nr'), sides):
                dst = F / 'models' / side
                if not (dst / f's{m:05d}.flver').exists():
                    b.run([BINDER, 'extractmembers', item['binder'], dst, dst / f's{m:05d}.flver-extract.json', f's{m:05d}.flver'],
                          f'fxr/model-{side}-{m}')
                paths.append(str(dst / f's{m:05d}.flver'))
        b.run(['pwsh', '-NoProfile', '-File', SCRIPT.with_name('sfx-models.ps1'), '-List', ';'.join(paths),
               '-Out', F / 'models/summary.json'], 'fxr/model-summary')
        summary = {k.lower(): v for k, v in load(F / 'models/summary.json').items()}
        used = {int(k[1:6]) for side in look.values() for k in side if k[:1] == 's' and k[1:6].isdigit()}
        # one block of ten per pool (92600 for 15600000, 92700 for 15700000), clear of NR's and the source's names
        free = (n for n in range(92000 + int(b.cfg['pool']) // 10000 % 100 * 10, 100000) if n not in used)
        def _norm_sfx(info):
            return dict(vertices=info.get('vertices'),
                        materials=[re.sub(r'\.(mtd|matxml|matbin)$', '', str(x), flags=re.I) for x in info.get('materials', [])])
        for m in pairs:
            a, c = (summary[str(F / 'models' / side / f's{m:05d}.flver').lower()] for side in ('err', 'nr'))
            if _norm_sfx(a) != _norm_sfx(c):
                out[m] = next(free)
                print('FXR_MODEL_PRIVATE', m, '->', out[m], a, c, flush=True)
    textures = {}
    sfx_wep = {int(k): int(v) for k, v in b.cfg.get('sfxModelWeapons', {}).items()}
    for m, n in out.items():
        mats = summary[str(F / 'models' / 'err' / f's{m:05d}.flver').lower()]['materials']
        if m not in sfx_wep and all(re.match(r'(s\d+_)?S\[', x, re.I) for x in mats):
            continue
        # A weapon parts material (ERR s88240: P[WP_A_0880]_Metal, version 131098, melee-a  still showed nothing
        # in flight) or an ER-only sXXXXX_S[AMSN]_di material absent from NR allmaterial (ERR s88350 Smithscript Shield)
        # becomes an NR S[AMSN] effect model with the weapon's own albedo/normal maps (sfx-model-convert.ps1)
        if m in sfx_wep:
            w = sfx_wep[m]
        else:
            wp = {int(x) for mat in mats for x in re.findall(r'P\[WP_A_(\d{4})\]', mat, re.I)}
            if len(wp) != 1:
                raise SystemExit(f'特效模型 s{m:05d} 的材质 {mats} 不是特效材质，也不是单一武器的部件材质，没法转成 NR 特效模型')
            w = wp.pop()
        binder = source_file(f'parts/wp_a_{w:04d}.partsbnd.dcx')
        dst = F / 'models' / 'parts'
        tpf = dst / f'WP_A_{w:04d}.tpf'
        if not tpf.exists():
            b.run([BINDER, 'extractmembers', binder, dst, dst / f'wp_a_{w:04d}-extract.json', tpf.name], f'fxr/parts-tpf-{w}')
        template = look['nr'][SFX_TEMPLATE]
        tdst = F / 'models' / 'nr'
        if not (tdst / SFX_TEMPLATE).exists():
            b.run([BINDER, 'extractmembers', template['binder'], tdst, tdst / (SFX_TEMPLATE + '-extract.json'), SFX_TEMPLATE],
                  'fxr/model-template')
        b.run(['pwsh', '-NoProfile', '-File', SCRIPT.with_name('sfx-model-convert.ps1'), '-Source', F / 'models' / 'err' / f's{m:05d}.flver',
               '-Template', tdst / SFX_TEMPLATE, '-Tpf', tpf, '-Number', n, '-OutDir', F / 'models' / 'private'], f'fxr/model-convert-{m}')
        rep = load(F / 'models' / 'private' / f's{n:05d}-convert-report.json')
        textures[n] = dict(reslist=rep['reslist'], tpfs=[x['name'] for x in rep['tpfs']])
    save(F / 'model-mapping.json', {str(k): v for k, v in out.items()})
    save(F / 'model-textures.json', {str(k): v for k, v in textures.items()})
    return out


def ship_models(b, look, names):
    """Source-only effect models (NR has no model of that number) shipped as they are stayed ER-format: one packed
    stream and a full ER matxml path (assets flver-layout / flver-material; Friede scythe ER s80120 of FXR
    440506). Each is rebuilt on an NR effect model with the same vertex semantics (sfx-model-layout.ps1) into
    fxr/resources/<name>, which assemble ships instead of extracting the raw source member."""
    import json
    import subprocess
    from core import CACHE, sha
    if not names:
        return
    F = b.work / 'fxr'
    out, raw = F / 'resources', F / 'resources' / 'raw'
    raw.mkdir(parents=True, exist_ok=True)
    nr_bank = b.effective('sfx/sfxbnd_commoneffects.ffxbnd.dcx')
    lib = CACHE / 'nr-sfx-models' / sha(nr_bank)[:16]
    if not (lib / 'layouts-v2.json').exists():
        members = [m['Name'] for m in load(F / f'nr-{nr_bank.name}-members.json')['Members'] if m['Name'].lower().endswith('.flver')]
        b.run([BINDER, 'extractmembers', nr_bank, lib, lib / 'extract.json', *members], 'fxr/nr-sfx-models')
        scan = ('[Reflection.Assembly]::LoadFrom("' + str(P / 'tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll') + '")|Out-Null;'
                '$r=@{};foreach($f in Get-ChildItem "' + str(lib) + '" -Filter *.flver){$x=[SoulsFormats.FLVER2]::Read($f.FullName);'
                'if($x.Meshes.Count -ne 1 -or $x.Header.Version -ne 0x20021 -or $x.Meshes[0].UseBoneWeights){continue};$m=$x.Meshes[0];'
                '$s=@($m.VertexBuffers|%{$x.BufferLayouts[$_.LayoutIndex]}|%{$_}|?{$_.Semantic -ne "BoneIndices"}|%{"$($_.Semantic)/$($_.Type)"}) -join ",";'
                '$k="$s|$($x.Nodes.Count)";if(!$r.ContainsKey($k)){$r[$k]=$f.Name}};$r|ConvertTo-Json|Set-Content "' + str(lib / 'layouts-v2.json') + '" -Encoding utf8')
        subprocess.run(['pwsh', '-NoProfile', '-Command', scan], check=True)
    layouts = load(lib / 'layouts-v2.json')  # "<semantics>|<node count>" -> first NR one-mesh rigid model
    # The shader reads the stream its material expects. Placing ER s80120 (S[A]_add_GXFlver) on S[A] s80201's six
    # streams with S[A]'s GX list and it never showed. NR's own models of that material (s83011 ...) are one packed
    # stream without Tangent, so a template with the source's material leaf comes first (sfx-model-layout direct path).
    if not (lib / 'materials-v1.json').exists():
        scan = ('[Reflection.Assembly]::LoadFrom("' + str(P / 'tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll') + '")|Out-Null;'
                '$r=@{};foreach($f in Get-ChildItem "' + str(lib) + '" -Filter *.flver){$x=[SoulsFormats.FLVER2]::Read($f.FullName);'
                'if($x.Meshes.Count -ne 1 -or $x.Header.Version -ne 0x20021 -or $x.Meshes[0].UseBoneWeights -or $x.Meshes[0].VertexBuffers.Count -ne 1){continue};$m=$x.Meshes[0];'
                '$s=@($x.BufferLayouts[$m.VertexBuffers[0].LayoutIndex]|%{"$($_.Semantic)/$($_.Type)"}) -join ",";'
                '$k="$((($x.Materials[$m.MaterialIndex].MTD -split "[\\\\/]")[-1]).ToLowerInvariant())|$s|$($x.Nodes.Count)";if(!$r.ContainsKey($k)){$r[$k]=$f.Name}};'
                '$r|ConvertTo-Json|Set-Content "' + str(lib / 'materials-v1.json') + '" -Encoding utf8')
        subprocess.run(['pwsh', '-NoProfile', '-Command', scan], check=True)
    by_material = load(lib / 'materials-v1.json')  # "<material leaf>|<packed semantics>|<node count>" -> NR model
    inventory = F / 'nr-allmaterial-members.json'  # fxr runs before models, which lists the same binder
    if not inventory.exists():
        from sources import original
        binder = b.effective('material/allmaterial.matbinbnd.dcx') or original('nr', '/material/allmaterial.matbinbnd.dcx')
        b.run([BINDER, 'memberlist', binder, inventory, 'shortname'], 'fxr/list-allmaterial')
    report = []
    for name in names:
        src = look['err'][name.lower()]
        if not (raw / name).exists():
            b.run([BINDER, 'extractmembers', src['binder'], raw, raw / (name + '-extract.json'), name], 'fxr/resource-' + name)
        probe = ('[Reflection.Assembly]::LoadFrom("' + str(P / 'tools/FlverMergeTool/bin/Release/net8.0/SoulsFormats.dll') + '")|Out-Null;'
                 '$x=[SoulsFormats.FLVER2]::Read("' + str(raw / name) + '");@($x.Meshes|%{$m=$_;@($m.VertexBuffers|%{$x.BufferLayouts[$_.LayoutIndex]}|%{$_}|'
                 '?{$_.Semantic -ne "BoneIndices"}|%{"$($_.Semantic)/$($_.Type)"}) -join ","}|%{"$_|$($x.Nodes.Count)"})|ConvertTo-Json -AsArray -Compress;'
                 '@($x.Materials|%{(($_.MTD -split "[\\\\/]")[-1]).ToLowerInvariant()})|Select-Object -Unique|ConvertTo-Json -AsArray -Compress')
        lines = subprocess.run(['pwsh', '-NoProfile', '-Command', probe], check=True, capture_output=True, text=True).stdout.split('\n')
        sigs, leaves = set(json.loads(lines[0])), json.loads(lines[1])
        if len(sigs) != 1:
            raise SystemExit(f'特效模型 {name} 的网格顶点布局不一 {sorted(sigs)}')
        sem, nodes = next(iter(sigs)).rsplit('|', 1)
        packed = ','.join(x for x in sem.split(',') if not x.startswith(('Tangent/', 'Bitangent/')))
        same = by_material.get(f'{leaves[0]}|{packed}|{nodes}') if len(leaves) == 1 else None
        if not same and next(iter(sigs)) not in layouts:
            raise SystemExit(f'特效模型 {name} 的顶点布局 {sorted(sigs)} 没有同布局的 NR 特效模型可当模板')
        template = lib / (same or layouts[next(iter(sigs))])
        (out / name).unlink(missing_ok=True)
        b.run(['pwsh', '-NoProfile', '-File', SCRIPT.with_name('sfx-model-layout.ps1'), '-Source', raw / name, '-Template', template,
               '-Out', out / name, '-MaterialInventory', inventory], 'fxr/model-layout-' + name)
        report.append(dict(load(out / (name + '-report.json')), model=name))
    save(F / 'shipped-models.json', report)
    print('FXR_SHIPPED_MODELS', [(r['model'], r['template'], [m['after'] for m in r['materials']]) for r in report], flush=True)


def fxr(b):
    F = b.work / 'fxr'
    F.mkdir(exist_ok=True)
    look = lookup(b)
    roots = set(load(b.work / 'extra-refs.json')['fxr'])
    for r in load(b.work / 'closure-complete.json')['rows']:
        if r['param'] in ('Bullet', 'SpEffectVfxParam', 'EquipParamWeapon'):
            roots |= {int(v) for k, v in r['cells'].items() if isinstance(v, (int, float)) and v > 0 and sfx_field(k)}
    native = native_reuse(b, roots)
    # batch nativeFxrs [{id, reason}]: the base already holds an NR conversion of this source FXR from an earlier port,
    # textures included (melee-catalyst 永恒螺旋's art rune 541320 is 旋流's; a private copy kept ERR's dlc02
    # texture 60650, which in NR is another image, while the base copy points at s60700)
    for x in b.cfg.get('nativeFxrs', []):
        i = int(x['id'])
        if f'f{i:09d}.fxr' not in look['nr']:
            raise SystemExit(f'nativeFxrs {i}：基底没有 f{i:09d}.fxr')
        if i in roots:
            native.add(i)
    save(F / 'native-reused.json', sorted(native))
    roots -= native
    while True:  # FXR -> FXR references (type 2001 children) until closed
        selected, missing = select(b, look, roots)
        b.run([NODE, SCRIPT, b.work, 'analyze'], 'fxr/analyze')
        more = {s for x in load(F / 'analysis.json') for s in x['references']['sfx']} - roots
        if not more:
            break
        roots |= more
    start = reservations(b)['private-fxr']['start']
    mapping = {str(x['id']): start + k for k, x in enumerate(selected)}
    # pathBullets trail.scaled: a scaled
    # private copy of the converted trail FXR (fxr.mjs) under the next private ID; actions.py uses it on those clips
    scaled = []
    for d in load(b.work / 'design.json'):
        tr = (d.get('pathBullets') or {}).get('trail') or {}
        if tr.get('scaled'):
            if str(tr['ffx']) not in mapping:
                raise SystemExit(f"trail.scaled 的 FXR {tr['ffx']} 不在本批私有 FXR 里")
            scaled.append(dict(source=tr['ffx'], scale=tr['scaled']['scale'], targetId=start + len(mapping) + len(scaled)))
    # persistentBlades span ( the small scythe's frost light on the great scythe came out sideways):
    # a copy whose trails all run base-to-tip (-2/-2), so the ribbon lies along the blade whatever the dummy axes
    for w in b.weapons:
        for rule in w.get('persistentBlades', []):
            if rule.get('span') and not any(x['source'] == rule['fx'] and x.get('span') for x in scaled):
                if str(rule['fx']) not in mapping:
                    raise SystemExit(f"persistentBlades span 的 FXR {rule['fx']} 不在本批私有 FXR 里")
                scaled.append(dict(source=rule['fx'], scale=1, span=True, targetId=start + len(mapping) + len(scaled)))
    save(F / 'scaled.json', scaled)
    if len(mapping) + len(scaled) > reservations(b)['private-fxr'].get('count', 100):
        raise SystemExit(f'私有 FXR {len(mapping)} 个超过 Reserve 数量，调大 reserve.py private-fxr count')
    save(F / 'mapping.json', mapping)
    models = private_models(b, look)
    b.run([NODE, SCRIPT, b.work, 'convert'], 'fxr/convert')
    rows = load(b.work / 'param-rows.json')
    count = 0
    donors = load(b.work / 'native-selected.json')
    dropped_fxr = {int(x) for x in b.cfg.get('dropFxrs', [])}
    for r in rows:
        for f in r.get('fields', []):
            if f['after'] in dropped_fxr and sfx_field(f['field']):
                f['after'] = -1
                count += 1
            elif str(f['after']) in mapping and sfx_field(f['field']):
                f['after'] = mapping[str(f['after'])]
                count += 1
        # a row built on its own native same-ID row omits fields equal to it; their source FXR still moves
        # (source-id-leak, melee-b Bullet 200003240 -> 15700023 kept sfxId_Bullet 451325)
        dc = donors.get(r['table'], {}).get(str(r.get('donorRowId')), {}).get('cells', {})
        listed = {f['field'] for f in r.get('fields', [])}
        for k, v in dc.items():
            if k not in listed and sfx_field(k):
                if v in dropped_fxr:
                    r.setdefault('fields', []).append(dict(field=k, after=-1))
                    count += 1
                elif str(v) in mapping:
                    r.setdefault('fields', []).append(dict(field=k, after=mapping[str(v)]))
                    count += 1
    save(b.work / 'param-rows-final.json', rows)
    im = load(b.work / 'idmap.json')
    # replaced, not merged: an FXR that became native-reused keeps no stale private target (source-id-leak, )
    im.setdefault('external', {})['fxr'] = mapping
    save(b.work / 'idmap.json', im)
    need, sounds = set(), set()
    for x in load(F / 'converted.json'):
        sounds.update(x['resources']['sounds'])
        res = x['resources']
        for t in res['textures']:
            typed = f's{t["resource"]:05d}_{t["type"]}.tpf'
            bare = f's{t["resource"]:05d}.tpf'
            if typed.lower() in look['nr'] or typed.lower() in look['err']:
                need.add(typed)
            elif bare.lower() in look['nr'] or bare.lower() in look['err']:
                need.add(bare)
            else:
                need.add(typed)
        need |= {f's{m:05d}.flver' for m in res['models']} | {f's{a:05d}.anibnd' for a in res.get('anibnds', [])}
    private = {f's{v:05d}.flver': f's{k:05d}.flver' for k, v in models.items()}
    absent = sorted(n for n in need if n.lower() not in look['nr'] and n not in private)
    save(F / 'resource-missing.json', absent)
    ship_models(b, look, [n for n in absent if n.lower().endswith('.flver')])
    save(F / 'private-models.json', [dict(target=t, source=s) for t, s in sorted(private.items())])
    # Reusing native visual bytes does not prove their referenced event is in
    # the resident sound banks. Include that dependency in the audio import.
    native_readback = F / 'native-reuse/effect-readback.json'
    if native_readback.exists():
        from core import PORTKIT
        audio_refs = F / 'native-reuse/fxr-audio.json'
        b.run([NODE, PORTKIT / 'effect_bank.mjs', native_readback, audio_refs], 'fxr/native-audio')
        sounds.update(int(sid) for sid, owners in load(audio_refs).items() if set(owners) & native)
    save(F / 'sounds.json', sorted(sounds))
    print('FXR', len(selected), 'PARAM_REMAPS', count, 'MISSING_IDS', missing, 'RESOURCES_TO_SHIP', absent, 'SOUNDS', len(sounds), flush=True)
