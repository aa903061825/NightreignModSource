"""Default file-availability checks for PARAM FXR roots and their authored audio."""
from __future__ import annotations
import json
import os
import re
from pathlib import Path
import shutil
import struct
import subprocess
from knowledge_icons import effective_asset


def event_hash(name):
    value = 2166136261
    for b in name.lower().encode('utf8'):
        value = ((value * 16777619) & 0xffffffff) ^ b
    return value


def events(path):
    data = Path(path).read_bytes()
    found = set()
    offset = 0
    while offset + 8 <= len(data):
        tag, size = struct.unpack_from('<4sI', data, offset)
        start, end = offset + 8, offset + 8 + size
        if end > len(data):
            raise ValueError('Truncated Wwise bank: ' + str(path))
        if tag == b'HIRC':
            count, = struct.unpack_from('<I', data, start)
            pos = start + 4
            for _ in range(count):
                typ, length = struct.unpack_from('<BI', data, pos)
                if length < 4 or pos + 5 + length > end:
                    raise ValueError('Invalid Wwise object: ' + str(path))
                if typ == 4:
                    found.add(struct.unpack_from('<I', data, pos + 5)[0])
                pos += 5 + length
            if pos != end:
                raise ValueError('Invalid HIRC length: ' + str(path))
        offset = end
    if offset != len(data):
        raise ValueError('Invalid Wwise framing: ' + str(path))
    return found


def read_banks(pk, roots, ids, work, tae=None, base_tae=None, banks=None):
    """FXR inventory of the resident banks (ce -> dlc01 -> c0000) along the package chain of `roots`."""
    work = Path(work)
    work.mkdir(parents=True, exist_ok=True)
    # The player bank is resident too: beta3 vanilla points 10196 Bullet and
    # 866 SpEffectVfx rows at FXRs that exist only in sfxbnd_c0000.
    if banks is None:
        banks = [effective_asset(pk.PROJECT, roots, 'sfx/sfxbnd_' + name + '.ffxbnd.dcx')
                 for name in ('commoneffects', 'commoneffects_dlc01', 'c0000')]
    request = work / 'effect-request.json'
    output = work / 'effect-readback.json'
    request.write_text(json.dumps({'project': str(pk.PROJECT), 'banks': [str(b) for b in banks if b],
                                   'ids': sorted(ids), 'directory': str(work / 'fxr'),
                                   'tae': str(tae) if tae else None,
                                   'baseTae': str(base_tae) if base_tae else None}), encoding='utf8')
    pwsh = os.environ.get('ELDENNR_PWSH') or shutil.which('pwsh') or 'pwsh'
    result = subprocess.run([pwsh, '-NoProfile', '-File', str(Path(__file__).with_suffix('.ps1')),
                             '-Request', str(request), '-Output', str(output)],
                            capture_output=True, text=True, encoding='utf8', errors='replace')
    if result.returncode:
        raise ValueError((result.stderr or result.stdout)[-2400:])
    return json.loads(output.read_text(encoding='utf-8-sig')), output


def enchant_sizes(reg):
    """Every enchantSfxSize a weapon can carry; an offset VFX plays midstSfxId + that size."""
    cache = reg.__dict__.setdefault('_enchant_sizes', None)
    if cache is None:
        cache = sorted({r['cells'].get('enchantSfxSize') or 0 for r in reg.column('EquipParamWeapon', ['enchantSfxSize'])})
        reg.__dict__['_enchant_sizes'] = cache
    return cache


def check(pk, cand, base, rep, changed, work, skip=(), fxr_map=None, src=None, rev=None):
    """fxr_map: the idmap's external FXR map {source id: target id}; a changed TAE event still naming a moved source
    FXR plays the base's file of that number instead of the port's copy. src / rev (source regulation, idmap
    {(param, target): source}) tell a lost ported SpEffect from a source event naming a row no game has."""
    references = {}
    families = []
    for param, rid in changed:
        row = cand.get(param, rid)
        if not row:
            continue
        for field, value in row['cells'].items():
            if isinstance(value, int) and value > 0 and (
                    param == 'Magic' and field in ('castSfxId', 'fireSfxId', 'effectSfxId') or
                    param == 'Bullet' and field in ('sfxId_Bullet', 'sfxId_Hit', 'sfxId_Flick') or
                    param == 'SpEffectVfxParam' and field in ('initSfxId', 'midstSfxId', 'finishSfxId')):
                references.setdefault(value, []).append(f'{param}:{rid}.{field}')
        #  Vyke's enchant VFX had isUseOffsetEnchantSfxSize=1, so the game plays
        # midstSfxId + the weapon's enchantSfxSize (NR 303151..303159). Only the base FXR was copied to a private ID,
        # so every weapon with size > 0 got another spell's effect or nothing.
        cells = row['cells']
        if param == 'SpEffectVfxParam' and cells.get('isUseOffsetEnchantSfxSize') and (cells.get('midstSfxId') or 0) > 0:
            families.append((f'{param}:{rid}.midstSfxId', cells['midstSfxId']))
    family_ids = {mid + size for _, mid in families for size in enchant_sizes(cand)}
    roots = [Path(cand.path).parent, Path(base.path).parent]
    try:
        tae = effective_asset(pk.PROJECT, roots[:1], 'chr/c0000.anibnd.dcx')
        base_tae = effective_asset(pk.PROJECT, roots[1:], 'chr/c0000.anibnd.dcx')
        if not references and not family_ids and tae == base_tae:
            return
        readback, output = read_banks(pk, roots, set(references) | family_ids, work, tae, base_tae)
        inventory = readback['effects']
        for item in readback.get('taeEffects') or []:
            references.setdefault(item['fxrId'], []).append(item['owner'])
            #  ERTE Friede scythe: Type118 swing lights kept 450060 (moved to 16210014) and 450521/401002,
            # so the skill and its R1 follow-up showed NR's own files or an ER-format one: no frost trail.
            moved = (fxr_map or {}).get(item['fxrId'])
            if moved is not None and moved != item['fxrId']:
                rep.add('FAIL', 'source-id-leak', item['owner'],
                        f"TAE 特效事件仍用源 FXR {item['fxrId']}，ID 表已改为 {moved}；游戏会播基底同号文件",
                        value=item['fxrId'], expected=moved)
        for rid, owners in references.items():
            entry = inventory.get(str(rid))
            rep.add('PASS' if entry else 'FAIL', 'effect-bank', owners[0],
                    f'FXR {rid} ' + ('存在于有效公共 bank' if entry else '未进入有效公共 bank'),
                    fxrId=rid, bank=entry.get('bank') if entry else None)
            #  Leda's needle FXR 450983 (model s84111) and the other 4509xx art effects were the
            # raw ER copies in the resident c0000 bank (header byte 0); NR decodes them with its own layout, so model
            # appearances turned the wrong way and parts went missing. Vanilla NR FXRs all carry 1.
            if entry and entry.get('nrHeader') == 0 and entry.get('models'):
                rep.add('FAIL', 'fxr-er-format', owners[0],
                        f"FXR {rid} 是未转换的 ER 格式（头字节 0）且含模型资源 {entry['models'][:3]}；NR 按自己的布局解码，模型朝向／部件会错，"
                        "用 FxrAdapter 转成 NR 格式后放进本任务的 bank", fxrId=rid, bank=entry.get('bank'))
            #  Leda's converted 450983 went into dlc01 while the raw ER copy stayed in resident c0000;
            # which one the game registers depends on bank load order. New content must point at an unambiguous (private) ID.
            if entry and entry.get('shadows'):
                # Both copies already in the base: pre-existing load-order overlap, only a WARN for this port.
                ours = any(Path(b).resolve().is_relative_to(roots[0].resolve()) for b in [entry['bank']] + entry['shadows'])
                if ours:
                    # Adding any private FXR rewrites the whole c0000 bank; an overlap whose copies all match the base is not this port's.
                    prior = read_banks(pk, roots[1:], {rid}, work / 'shadow-base')[0]['effects'].get(str(rid))
                    ours = not (prior and sorted(prior.get('shadowSha256') or []) == sorted(entry.get('shadowSha256') or [])
                                and Path(prior['path']).read_bytes() == Path(entry['path']).read_bytes())
                rep.add('FAIL' if ours else 'WARN', 'fxr-shadow', owners[0],
                        f"FXR {rid} 在多个常驻 bank 里内容不同（生效 {Path(entry['bank']).name}，另有 {[Path(b).name for b in entry['shadows']]}）；"
                        "实际加载哪份取决于 bank 注册顺序，新内容改用私有 FXR ID", fxrId=rid, bank=entry.get('bank'))
        for owner, mid in families:
            sizes = enchant_sizes(cand)
            missing = [mid + s for s in sizes if str(mid + s) not in inventory]
            taken = {mid + s: references[mid + s][0] for s in sizes if s and mid + s in references}
            # Vanilla families have gaps too (303471 has no +3), so a gap alone is only a WARN; a size that lands on
            # another effect is always wrong.
            level = 'FAIL' if taken else 'WARN' if missing else 'PASS'
            rep.add(level, 'enchant-sfx-family', owner,
                    f'附魔特效按武器 enchantSfxSize 播放 {mid}+{sizes}；' + ('整组存在' if level == 'PASS' else
                    (f'{sorted(taken)} 是别的效果（{sorted(set(taken.values()))[:3]}）；' if taken else '') +
                    (f'缺 {missing}；' if missing else '') +
                    'NR 原生已有这组附魔特效时直接引用原号；必须私有时整组按同偏移迁入'),
                    fxrId=mid, missing=missing, taken=sorted(taken))
        #  Eclipse Blade lived in a2000.tae and played its motion without any TAE event
        # (no cast FXR, no SpEffect). NR, ER/ERR and every accepted port keep c0000 groups at a000-a999.
        for item in readback.get('taeAnimations') or []:
            group = re.fullmatch(r'a(\d+)\.tae', item['file'])
            if group:
                rep.add('FAIL' if int(group[1]) > 999 else 'PASS', 'tae-group-range', item['file'],
                        f'TAE 组 {group[1]}' + ('超出 a999：游戏只播动作、不执行 TAE 事件；换 0–999 内的空组' if int(group[1]) > 999 else ' 在 0–999 内'))
        #  阿扎什之怒's art kept ERR's Type331 event naming 940/942 (its 40 s fire buff); NR has no
        # such rows, so the art added nothing. A changed TAE event's SpEffect must exist in the candidate unless the
        # source has no row of that number either (ERR's own dangling events stay no-ops).
        speffects = {}
        for item in readback.get('taeSpEffects') or []:
            speffects.setdefault(item['spEffectId'], []).append(item['owner'])
        if speffects:
            cand.fetch({'SpEffectParam': set(speffects)})
            if src is not None:
                src.fetch({'SpEffectParam': set(speffects)})
            missing = {i: o for i, o in speffects.items() if not cand.get('SpEffectParam', i)}
            for rid, owners in sorted(missing.items()):
                ported = (rev or {}).get(('SpEffectParam', rid)) is not None or (src is not None and src.get('SpEffectParam', rid))
                rep.add('FAIL' if ported else 'INFO' if src is not None else 'WARN', 'tae-speffect-row', owners[0],
                        f'TAE 事件加的 SpEffect {rid} 不在候选 regulation' +
                        ('：源里有这行，移植漏了或没换号，游戏里这个效果不会出现' if ported else
                         '；源里也没有这行（源自身的空引用）' if src is not None else '；无源 regulation 可对照'),
                        spEffectId=rid, owners=owners[:5])
            rep.add('PASS', 'tae-speffect-row', '-', f'{len(speffects) - len(missing)}/{len(speffects)} 个 TAE SpEffect 引用存在于候选 regulation')
        audio = work / 'fxr-audio.json'
        tracer_file = work / 'fxr-tracers.json'
        result = subprocess.run(['node', str(Path(__file__).with_suffix('.mjs')), str(output), str(audio), str(tracer_file)],
                                capture_output=True, text=True, encoding='utf8', errors='replace')
        if result.returncode:
            raise ValueError((result.stderr or result.stdout)[-2400:])
        sound_refs = json.loads(audio.read_text(encoding='utf8'))
        #  the art's swing light 450060 (all six trails -2/-2, base-to-tip) on dummy 300 with
        # tip -1 never drew in NR, while the same FXR as the weapon's default trace (300 -> 303) did. ER fills a tip -1
        # from the weapon's trace pair; NR's own -2-only trails (9790027/9790030) always carry a tip.
        tracers = json.loads(tracer_file.read_text(encoding='utf8'))
        for item in readback.get('taeEffects') or []:
            ends = tracers.get(str(item['fxrId'])) or []
            if item.get('type') == 118 and item.get('tip') == -1 and ends and all(t == '-2/-2' for t in ends):
                # WARN, not FAIL: filled the tip (300 -> 303) and the light still did not show in game
                rep.add('WARN', 'blade-tip', item['owner'],
                        f"Type118 刀光 FXR {item['fxrId']} 的 {len(ends)} 条拖尾都是两点式（-2/-2），尖端挂点 -1；NR 原版这类刀光都带尖端。"
                        "weaponport actions 会按武器默认拖尾补尖端；芙莉德 v7 补了仍不显示，需要实测，必要时用 bladeCompanions 加单点刀光",
                        fxrId=item['fxrId'])
            if item.get('type') == 118 and item.get('slot') == -1:
                # FAIL since the same lights on -1 showed rarely or never, on assigned slots all showed
                rep.add('FAIL', 'blade-slot', item['owner'],
                        f"Type118 刀光 FXR {item['fxrId']} 的 SlotID 是 -1；NR 原版约 4000 条刀光只有约 80 条用 -1。"
                        "芙莉德大镰刀 v9 战技刀光 -1 时不显示或偶尔显示，v10 分配槽位后都显示。weaponport actions 的 blade_slots 会自动分配槽位",
                        fxrId=item['fxrId'])
        sound_banks = [effective_asset(pk.PROJECT, roots, 'sd/' + name + '.bnk')
                       for name in ('cs_main', 'cs_smain')]
        available = set().union(*(events(b) for b in sound_banks if b))
        for entry in readback['taeSounds']:
            name = f"Play_s{entry['soundId']:09d}"
            present = event_hash(name) in available
            rep.add('PASS' if present else 'FAIL', 'tae-sound-bank', entry['owner'],
                    name + (' 存在于有效常驻 bank' if present else ' 不在有效 cs_main/cs_smain bank'),
                    soundId=entry['soundId'], event=name)
        for sound, owners in sound_refs.items():
            name = f'Play_s{int(sound):09d}'
            present = event_hash(name) in available
            if 'fxr-sound-bank' in skip:
                rep.add('INFO', 'fxr-sound-bank', 'FXR:' + ','.join(map(str, owners)),
                        name + '：显式 --skip fxr-sound-bank；仍已读取音库并记录实际存在状态',
                        soundId=int(sound), event=name, fxrIds=owners, skipped=True, present=present)
                continue
            rep.add('PASS' if present else 'FAIL', 'fxr-sound-bank', 'FXR:' + ','.join(map(str, owners)),
                    name + (' 存在于有效常驻 bank' if present else ' 不在有效 cs_main/cs_smain bank'),
                    soundId=int(sound), event=name, fxrIds=owners)
    except Exception as error:
        rep.add('FAIL', 'effect-bank', '-', '有效 FXR／音频读取失败：' + str(error))
