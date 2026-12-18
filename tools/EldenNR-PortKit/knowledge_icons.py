"""Menu icons that the game actually resolves: Knowledge images and 160px item-icon atlases.

Knowledge: the menu detail page reads menu/00_solo in both qualities (20_solo_dlc01 alone is insufficient).
Item icons: using ERR's `<TextureAtlas imagePath="...png">` layouts (no width/height) under bare member
names leaves spells without icons in the training-ground list. Older sizeless layouts with a
full W:\\CL member path show (67 icons) and bare-named CR layouts with sizes show (36), so only the
combination is failed; which of the two the engine needs is not proven.
"""
from __future__ import annotations

import json
import os
from pathlib import Path
import shutil
import subprocess
import sys


def effective_asset(project, roots, relative):
    """Resolve the actual package chain; a different current package is never a fallback."""
    project = Path(project)
    replay = str(project / 'tools/EldenNR-ComponentReplay')
    if replay not in sys.path:
        sys.path.insert(0, replay)
    from semantic_compose import effective_file
    for root in roots:
        root = Path(root)
        local = root / relative
        if local.is_file():
            return local
        if root.name == 'overlay' and (root.parent / 'package.json').is_file():
            root = root.parent
        found = effective_file(project, root, relative)
        if found:
            return Path(found)
    return None


def inspect(project, roots, icons, work):
    work = Path(work)
    work.mkdir(parents=True, exist_ok=True)
    banks = []
    for quality in ('h', 'l'):
        paths = {part: effective_asset(project, roots, f'menu/00_solo_{quality}.tpf{part}')
                 for part in ('bhd', 'bdt')}
        banks.append({'quality': quality, 'header': str(paths['bhd']) if paths['bhd'] else None,
                      'data': str(paths['bdt']) if paths['bdt'] else None})
    request = work / 'knowledge-request.json'
    output = work / 'knowledge-readback.json'
    request.write_text(json.dumps({'project': str(project), 'banks': banks, 'icons': sorted(set(icons))}),
                       encoding='utf8')
    pwsh = os.environ.get('ELDENNR_PWSH') or shutil.which('pwsh') or 'pwsh'
    result = subprocess.run([pwsh, '-NoProfile', '-File', str(Path(__file__).with_suffix('.ps1')),
                             '-Request', str(request), '-Output', str(output)],
                            capture_output=True, text=True, encoding='utf8', errors='replace')
    if result.returncode:
        raise ValueError((result.stderr or result.stdout)[-2400:])
    return json.loads(output.read_text(encoding='utf-8-sig'))


def check(pk, cand, base, rep, objects, work):
    selected = []
    for param, rid in objects:
        if param not in ('Magic', 'EquipParamWeapon', 'EquipParamGoods'):
            continue
        row = cand.get(param, rid)
        icon = row['cells'].get('iconId') if row else None
        if isinstance(icon, int) and icon >= 0:
            selected.append((param, rid, icon))
    if not selected:
        return
    try:
        result = inspect(pk.PROJECT, [Path(cand.path).parent, Path(base.path).parent],
                         [icon for _, _, icon in selected], work)
        for param, rid, icon in selected:
            for bank in result:
                entry = bank['icons'][str(icon)]
                rep.add('PASS' if entry['valid'] else 'FAIL', 'knowledge-icon', f'{param}:{rid}.iconId',
                        f"Knowledge {icon} ({bank['quality']})：{entry['reason']}",
                        iconId=icon, quality=bank['quality'], bank=bank.get('header'),
                        member=entry.get('member'))
    except Exception as error:
        rep.add('FAIL', 'knowledge-icon', '-', '无法读取实际 Knowledge bank：' + str(error))
    try:
        atlas = inspect_atlas(pk.PROJECT, [Path(cand.path).parent, Path(base.path).parent],
                              [icon for _, _, icon in selected], work)
        for param, rid, icon in selected:
            for quality in atlas:
                hit = quality['icons'].get(str(icon))
                problem = atlas_problem(hit)
                rep.add('FAIL' if problem else 'PASS', 'item-icon-atlas', f'{param}:{rid}.iconId',
                        f"MENU_ItemIcon_{icon:05d} ({quality['quality']})：" + (problem or f"{hit['layout'].split(chr(92))[-1]} 正常"),
                        iconId=icon, quality=quality['quality'], layout=hit.get('layout') if hit else None)
    except Exception as error:
        rep.add('FAIL', 'item-icon-atlas', '-', '无法读取实际图标图集：' + str(error))


def atlas_problem(hit):
    if not hit:
        return '01_common 图集里没有这个图标'
    if not hit.get('texture'):
        return f"layout 指向的贴图 {hit['imagePath']} 不在 01_common tpf 里"
    tw, th = hit['texture']
    sized = hit.get('width') is not None or hit.get('height') is not None
    if sized and (str(hit.get('width')) != str(tw) or str(hit.get('height')) != str(th)):
        return f"TextureAtlas 尺寸 {hit.get('width')}x{hit.get('height')} 与贴图实际 {tw}x{th} 不符"
    if not sized and '\\' not in hit['layout']:
        return (f"layout 成员 {hit['layout']} 是裸文件名且 TextureAtlas 没写 width/height（实际 {tw}x{th}）；"
                '这种组合在 spells5 v2 训练场不显示。照原生写法：成员名用 W:/CL/…/01_Common/High 或 Low 全路径，'
                '并写 width/height')
    if hit['x'] + hit['w'] > tw or hit['y'] + hit['h'] > th:
        return f"图标矩形 ({hit['x']},{hit['y']},{hit['w']}x{hit['h']}) 超出贴图 {tw}x{th}"
    return None


def inspect_atlas(project, roots, icons, work):
    work = Path(work)
    work.mkdir(parents=True, exist_ok=True)
    qualities = []
    for quality in ('h', 'l'):
        layout = effective_asset(project, roots, f'menu/01_common_{quality}.sblytbnd.dcx')
        tpf = effective_asset(project, roots, f'menu/01_common_{quality}.tpf.dcx')
        if not layout or not tpf:
            raise ValueError(f'缺少 menu/01_common_{quality} 图集')
        qualities.append({'quality': quality, 'layout': str(layout), 'tpf': str(tpf)})
    request = work / 'atlas-request.json'
    output = work / 'atlas-readback.json'
    request.write_text(json.dumps({'project': str(project), 'qualities': qualities, 'icons': sorted(set(icons))}),
                       encoding='utf8')
    pwsh = os.environ.get('ELDENNR_PWSH') or shutil.which('pwsh') or 'pwsh'
    result = subprocess.run([pwsh, '-NoProfile', '-File', str(Path(__file__).with_name('item_icon_atlas.ps1')),
                             '-Request', str(request), '-Output', str(output)],
                            capture_output=True, text=True, encoding='utf8', errors='replace')
    if result.returncode:
        raise ValueError((result.stderr or result.stdout)[-2400:])
    data = json.loads(output.read_text(encoding='utf-8-sig'))
    return data if isinstance(data, list) else [data]
