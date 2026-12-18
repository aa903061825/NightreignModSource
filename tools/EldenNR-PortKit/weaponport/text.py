"""text: Chinese names/captions for weapons (every variant row), arts and intrinsic affixes, item icons (private
atlas per source layout) and knowledge (training-ground medium) icons.

batch.json per weapon:
    "artInfo": one-line art summary (required unless the base has the same art's text; the source caption is
               printed when it is missing)
    "artCaption": optional full caption override
    "caption": optional weapon caption override
Defaults follow NR's own text: NR keeps ER's wording, ERR
adds numbers and mechanics lines (战吼 物理攻击力+12%, 昆兰 伤害+10%), so captions come from vanilla ER, ERR only
where ER lacks the row; a weapon caption drops sentences on ashes of war (NR has none); an art NR already has keeps
the base's caption and info; another art caption loses its "战技：" header and its soft line breaks, as the base's.
Writes text-{ops,definitions,reservations,decisions}.json, icons/knowledge-members.json and sets SwordArtsParam
textId = row ID in param-rows-final.json.
"""
from __future__ import annotations

import re
from pathlib import Path

from core import BINDER, CACHE, FMG_INVENTORY, P, file_key, load, save
from reserve import donor_offsets
from sources import original, source_file

HERE = Path(__file__).resolve().parent
FMG_PATH = 'msg/zhocn/item_dlc01.msgbnd.dcx'
FIELDS = ['WeaponName', 'WeaponCaption', 'WeaponInfo', 'ArtsName', 'ArtsCaption', 'ArtsInfo', 'AttachEffectName', 'AttachEffectInfo']


def canon(name):
    return name.replace('_dlc01', '').replace('_dlc02', '').replace('.fmg', '')


def layout_owners(b, binder, dst, icons, label):
    """icon name (MENU_ItemIcon_/MENU_StatusIcon_<id>.png) -> layout member of `binder` holding it (extracted once into dst)."""
    if not (dst / 'extract.json').exists():
        dst.mkdir(parents=True, exist_ok=True)
        b.run([BINDER, 'memberlist', binder, dst / 'members.json', 'shortname'], f'icons/layouts-{label}', check=False)
        inventory = load(dst / 'members.json')
        if not inventory.get('Members') or len({m['Name'] for m in inventory['Members']}) != len(inventory['Members']):
            raise ValueError(f'Unreadable or ambiguous icon member inventory: {binder}')
        names = [m['Name'] for m in load(dst / 'members.json')['Members'] if m['Name'].endswith('.layout')]
        b.run([BINDER, 'extractmembers', binder, dst, dst / 'extract.json', *names], f'icons/extract-layouts-{label}')
    found = {}
    for m in load(dst / 'extract.json')['Extracted']:
        text = Path(m['Path']).read_text('utf-8', 'replace')
        for i in icons:
            if f'"{i}"' in text:
                found.setdefault(i, m['Name'])
    return found


def icon_name(i, status=False):
    return f'MENU_{"StatusIcon" if status else "ItemIcon"}_{i:05d}.png'


def icon_layouts(b, quality, folder, icons, err=False, root=None):
    """icon name -> layout member holding it in ER's 01_common (DLC icons are in SB_Icon_08_dlc, base ones elsewhere),
    or in ERR's own when `err` (ERR adds buff icons such as 20794, melee-a ), or in another mod's `root`
    (weapons[].iconSource). Returns (binder, payload, found)."""
    from core import ERR
    err = err or bool(b.cfg.get('sourceRoot'))
    rel = f'menu/{folder}/01_common'
    if root is not None:
        if not (root / (rel + '.sblytbnd.dcx')).is_file():
            rel = 'menu/hi/01_common'
        binder, payload = root / (rel + '.sblytbnd.dcx'), root / (rel + '.tpf.dcx')
        found = layout_owners(b, binder, CACHE / ('alt-menu-layouts-' + file_key(binder)) / quality, icons, 'alt-' + quality)
        missing = [i for i in icons if i not in found]
        if missing:
            raise SystemExit(f'{root} 的图标布局里找不到 {missing}')
        return binder, payload, found
    if err and not (ERR / (rel + '.sblytbnd.dcx')).is_file():
        rel = 'menu/hi/01_common'  # ERR ships hi only: its low atlas gets the hi icons
    binder, payload = ((source_file(rel + '.sblytbnd.dcx'), source_file(rel + '.tpf.dcx')) if err else
                       (original('er', '/' + rel + '.sblytbnd.dcx'), original('er', '/' + rel + '.tpf.dcx')))
    cache_label = ('source-menu-layouts-' + file_key(binder)) if b.cfg.get('sourceRoot') else ('err-menu-layouts' if err else 'menu-layouts')
    found = layout_owners(b, binder, CACHE / cache_label / quality, icons,
                          ('err-' if err else '') + quality)
    missing = [i for i in icons if i not in found]
    if missing and err and rel != 'menu/hi/01_common' and (ERR / 'menu/hi/01_common.sblytbnd.dcx').is_file():
        # Some source mods (e.g. ERTE) update menu/hi/01_common for new weapons without updating menu/low/01_common.
        binder, payload = source_file('menu/hi/01_common.sblytbnd.dcx'), source_file('menu/hi/01_common.tpf.dcx')
        cache_label = ('source-menu-layouts-' + file_key(binder)) if b.cfg.get('sourceRoot') else 'err-menu-layouts'
        found = layout_owners(b, binder, CACHE / cache_label / quality, icons, 'err-hi-fallback-' + quality)
        missing = [i for i in icons if i not in found]
    if missing:
        raise SystemExit(f'{"ERR" if err else "ER"} 图标布局里找不到 {missing}')
    return binder, payload, found


def base_icon_layouts(b, quality, icons):
    """icon -> layout of the frozen base that already owns the name. The base may already carry ER's whole atlas
    (2.6.8 ships SB_Icon_08_dlc): importing again stops Build with PRIVATE_ICON_NAME_ALREADY_OWNED_BY_ANOTHER_LAYOUT
    (melee-a )."""
    from core import sha
    binder = b.effective(f'menu/01_common_{quality}.sblytbnd.dcx')
    return layout_owners(b, binder, CACHE / 'base-layouts' / sha(binder)[:16], icons, 'base-' + quality)


def text(b):
    import port_gates as pg
    D = load(b.work / 'design.json')
    cfg = {w['source']: w for w in b.weapons}
    source, target = load(b.work / 'source/source-item.json'), load(b.work / 'source/base-item.json')
    er_item = b.work / 'source/er-item.json'
    if not er_item.exists():
        b.run([FMG_INVENTORY, original('er', '/msg/zhocn/item_dlc02.msgbnd.dcx'), er_item], 'survey-er-item')
    lookup, base, er = {}, {}, {}
    for m in source['Members']:
        lookup.setdefault(canon(m['MemberName']), {}).update({r['RowId']: r['Text'] for r in m.get('Rows', []) if r.get('Text')})
    for m in load(er_item)['Members']:
        er.setdefault(canon(m['MemberName']), {}).update({r['RowId']: r['Text'] for r in m.get('Rows', []) if r.get('Text')})
    for m in target['Members']:
        base[canon(m['MemberName'])] = {r['RowId']: r.get('Text') for r in m.get('Rows', []) if r.get('Occurrence', 0) == 0}

    def vanilla(cat, i, name_cat):
        # ER's row of the same object (same name), else the ERR text
        same = er.get(name_cat, {}).get(i) == lookup[name_cat].get(i)
        return er.get(cat, {}).get(i) if same and er.get(cat, {}).get(i) else lookup[cat][i]
    desired = {k: {} for k in FIELDS}
    missing_info = []
    for d in D:
        w = cfg[d['source']]
        root, src, name = d['target'], d['source'], d['name']
        old = base['WeaponName'].get(d['donor'], '')
        for off in donor_offsets(b, d['donor'])[0]:
            t = base['WeaponName'].get(d['donor'] + off)
            desired['WeaponName'][root + off] = t.replace(old, name) if t and old and old in t else name
            caption = w.get('caption') or re.sub(r'[^。\n]*(?:\n[^。\n]*)*战灰[^。]*。', '', vanilla('WeaponCaption', src, 'WeaponName'))
            desired['WeaponCaption'][root + off] = caption.rstrip()
            desired['WeaponInfo'][root + off] = ''
        if d.get('intrinsic'):
            i = d['intrinsic']
            desired['AttachEffectName'][i['id']] = i['name']
            desired['AttachEffectInfo'][i['id']] = i['info'].rstrip('。')
        art, sart = d['targetArt'], d['sourceArt']
        if d.get('nrArt'):  # NR's own art row keeps NR's own text
            continue
        desired['ArtsName'][art] = w.get('artName') or lookup['ArtsName'][sart]
        # a source mod with no zhocn text (Friede scythe ) has no row: batch.json artName/artCaption/artInfo
        native = sart in lookup.get('ArtsName', {}) and base['ArtsName'].get(sart) == lookup['ArtsName'][sart]
        caption = w.get('artCaption') or vanilla('ArtsCaption', sart, 'ArtsName')
        desired['ArtsCaption'][art] = w.get('artCaption') or (native and base['ArtsCaption'].get(sart)) or \
            re.sub(r'^(?:专用)?战技：[^\n]*\n\s*', '', caption).replace('\n', '')
        info = w.get('artInfo') or (native and base['ArtsInfo'].get(sart))
        if not info:
            missing_info.append((name, lookup['ArtsName'][sart], caption))
        desired['ArtsInfo'][art] = info or ''
    if missing_info:
        for x in missing_info:
            print('ART', *x, sep='\n  ')
        raise SystemExit('batch.json 每把武器写 artInfo（战技一句话说明，参考上面的原文）')
    ops, ids, requests = [], [], []
    fp = P / '_pending-merges/footprints' / f'{b.task}.json'
    held = {x['requestId']: x for x in (load(fp).get('idReservations', []) if fp.exists() else [])
            if x.get('state') == 'RESERVED' and str(x.get('requestId', '')).startswith('text-')}
    for m in target['Members']:
        c = canon(m['MemberName'])
        if c not in desired:
            continue
        before = {r['RowId']: r for r in m.get('Rows', []) if r.get('Occurrence', 0) == 0}
        rows = []
        for i, t in desired[c].items():
            old = before.get(i)
            rows.append(dict(id=i, occurrence=0, beforeExists=old is not None, before=old['Text'] if old else None, afterExists=True,
                             after=t, allowNullPlaceholder=old is None or old['Text'] is None))
            rec = dict(type='FMGEntry', id=i, physicalPath=FMG_PATH, memberId=m['MemberId'],
                       definitionOwner=f'FMGEntry:{FMG_PATH}:{m["MemberId"]}:{i}', semanticName=(t or c)[:60],
                       consumers=[f'{b.prefix} Chinese item/art/intrinsic text'], remappable=False)
            # semanticName is part of a slot's reservation identity: a slot this task holds from an earlier round keeps
            # its label when the text changes (melee-a  merge: 15600005 became another affix; a new label is
            # REVISION_SLOT_OR_POLICY_CHANGED, an unchanged request with a new label an occupant of its own slot)
            prior = held.get(f'text-{m["MemberId"]}-{i}')
            if prior:
                rec['semanticName'] = prior['semanticName']
            ids.append(rec)
            if old is None:
                q = dict(rec, requestId=f'text-{m["MemberId"]}-{i}', action='reserve')
                requests.append(q)
        if not rows:
            continue
        ops.append(dict(id='text-' + m['MemberName'], kind='FMG_ROWS', path=FMG_PATH,
                        spec=dict(preserveMemberOrder=True, memberId=m['MemberId'], memberName=m['FullName'], rows=rows)))
    weps = b.table('err', 'EquipParamWeapon', ','.join(str(w['source']) for w in b.weapons))
    # weapons[].iconSource {root, id}: another mod's picture of the same weapon; params.py writes the id into the weapon row
    alt = {d['source']: cfg[d['source']]['iconSource'] for d in D if cfg[d['source']].get('iconSource')}
    icons = [int(alt[d['source']]['id']) if d['source'] in alt else weps[d['source']]['cells']['iconId'] for d in D]
    alt_root = {int(a['id']): Path(a['root']) for a in alt.values()}
    # Explicit native icon reuse is an asset choice, not a foreign-layout bypass:
    # require the same source/donor model, category and icon identity first.
    native_icons = set()
    for d in D:
        if not cfg[d['source']].get('nativeIcon'):
            continue
        src = weps[d['source']]['cells']
        owner = cfg[d['source']]['nativeIcon']
        if owner is True:
            dst = b.table('nr', 'EquipParamWeapon', str(d['donor']))[d['donor']]['cells']
            keys = ('iconId', 'equipModelId', 'weaponCategory')
            if any(src[k] != dst[k] for k in keys):
                raise SystemExit(f"{d['name']}: nativeIcon source/donor identity differs")
        else:
            # nativeIcon: <weapon id> — the source mod reuses a vanilla weapon's icon (Friede scythe  shows the
            # Grave Scythe's 10721): that weapon has the same icon and model in ER and in NR, so it is the same picture
            dst = b.table('nr', 'EquipParamWeapon', str(owner))[int(owner)]['cells']
            er = b.table('er', 'EquipParamWeapon')[int(owner)]['cells']
            if src['iconId'] != dst['iconId'] or any(er[k] != dst[k] for k in ('iconId', 'equipModelId')):
                raise SystemExit(f"{d['name']}: nativeIcon {owner} 的图标／模型在 ER 与 NR 不同，不能当同一张图")
        native_icons.add(icon_name(src['iconId']))
    # buff icons of private SpEffects come along from ERR's own 01_common unless the base already has them
    # (melee-a 20266/20794 stopped Build with MISSING_OR_AMBIGUOUS_FINAL_ICON_LAYOUT)
    status = sorted({f['after'] for r in load(b.work / 'param-rows-final.json') if r['table'] == 'SpEffectParam'
                     for f in r['fields'] if f['field'] == 'iconId' and f['after'] > 0})
    # ERR-original weapon icons (e.g. 45083/45091/45098/45785/45800) live only in ERR's 01_common, not vanilla ER.
    weapon_names = [icon_name(i) for i in icons if i not in alt_root]
    er_found = layout_owners(b, original('er', '/menu/hi/01_common.sblytbnd.dcx'), CACHE / 'menu-layouts/h', weapon_names, 'er-probe-h')
    er_weapon_names = [n for n in weapon_names if n in er_found]
    err_weapon_names = [n for n in weapon_names if n not in er_found]
    groups = [(False, er_weapon_names, None), (True, err_weapon_names, None), (True, [icon_name(i, True) for i in status], None)]
    groups += [(False, [icon_name(i) for i in alt_root if alt_root[i] == r], r) for r in dict.fromkeys(alt_root.values())]
    tag = b.prefix[2:] if b.prefix.startswith('NR') else b.prefix
    base_member = int(b.cfg['pool']) // 100
    for q, folder in (('h', 'hi'), ('l', 'low')):
        k = 0
        for err, names, root in groups:
            if not names:
                continue
            present = base_icon_layouts(b, q, names)
            binder, payload, where = icon_layouts(b, q, folder, [n for n in names if not err or n not in present], err, root)
            # weapon icons: the base may carry ER's whole atlas under the same layout; elsewhere it may be another image.
            # NR keeps ER's buff icons under its own SB_Status layouts, so a present status name just shows.
            foreign = {n: present[n] for n in present if not err and present[n] != where[n]}
            foreign = {n: owner for n, owner in foreign.items() if n not in native_icons}
            if foreign:
                raise SystemExit(f'基底已有同名图标但在别的布局里（可能是别的图），需给这些武器换 iconId：{foreign}')
            names = [n for n in names if n not in present]  # already in the base atlas: the icon just shows
            if not names:
                continue
            for layout_name in sorted(set(where.values())):
                layout = pg.extract(binder, layout_name, b.work / 'icons' / (q + ('-err' if err else '') + ('-alt' if root else '')))
                # the private atlas keeps the source texture and coordinates; a bare member name with an unsized
                # TextureAtlas does not show in the training ground (item-icon-atlas; ERTE's layouts carry no size,
                # Friede scythe ), so the source layout gets the texture's real size first
                xml = Path(layout).read_text('utf-8-sig')
                head = re.search(r'<TextureAtlas\b[^>]*>', xml).group(0)
                if not re.search(r'\bwidth=', head):
                    b.run(['pwsh', '-NoProfile', '-File', HERE / 'atlas-size.ps1', '-Tpf', payload,
                           '-Texture', layout_name.replace('.layout', '')], f'icons/size-{q}-{k}')
                    size = (b.work / 'logs' / f'icons/size-{q}-{k}.log').read_text('utf-8', 'replace').split()[-2:]
                    sized = Path(layout).parent / 'sized' / Path(layout).name
                    sized.parent.mkdir(exist_ok=True)
                    sized.write_text(xml.replace(head, head[:-1].rstrip('/ ') + f' width="{size[0]}" height="{size[1]}">', 1), encoding='utf-8')
                    layout = sized
                texture = f'SB_Icon_{tag}' + (f'_{k}' if k else '')
                ops.append(dict(id=f'icons-{q}' + (f'-{k}' if k else ''), kind='ICON_IMPORT', path=f'menu/01_common_{q}.tpf.dcx',
                                spec=dict(quality=q, privateAtlas=True, derivePrivateAtlas=True, sourceTextureName=layout_name.replace('.layout', ''),
                                          textureName=texture, memberName=texture + '.layout', memberId=base_member + k, sourceLayout=str(layout),
                                          payload=str(payload), layoutPhysicalPath=f'menu/01_common_{q}.sblytbnd.dcx',
                                          names=[n for n in names if where.get(n) == layout_name],
                                          layoutMemberName=texture + '.layout')))
                k += 1
    def knowledge_source(folder, extension):
        from core import ERR
        rel = f'menu/{folder}/00_solo.{extension}'
        if not (ERR / rel).is_file() and (ERR / f'menu/hi/00_solo.{extension}').is_file():
            rel = f'menu/hi/00_solo.{extension}'
        return source_file(rel)
    # Native atlas reuse also uses the native knowledge image bytes. Importing
    # ER's compression variant under the already-owned name conflicts at Build.
    item_jobs = []
    for q, folder in (('h', 'hi'), ('l', 'low')):
        source_ids = [i for i in icons if icon_name(i) not in native_icons and i not in alt_root]
        for r in dict.fromkeys(alt_root.values()):
            sub = folder if (r / f'menu/{folder}/00_solo.tpfbhd').is_file() else 'hi'
            item_jobs.append(dict(quality=q, bhd=str(r / f'menu/{sub}/00_solo.tpfbhd'), bdt=str(r / f'menu/{sub}/00_solo.tpfbdt'),
                                  loose=[str(x) for x in sorted(r.glob('menu/deploy/projects/*/solo'))],
                                  ids=[i for i in alt_root if alt_root[i] == r]))
        native_ids = [i for i in icons if icon_name(i) in native_icons]
        if source_ids:
            from core import ERR
            # a source mod's own loose knowledge pictures (ERTE 45262 sits in menu/deploy/projects/ERTESOTE/solo; ERR's own
            # weapons 45083/45091/... in ERR's, melee-d )
            loose = sorted(Path(b.cfg.get('sourceRoot') or ERR).glob('menu/deploy/projects/*/solo'))
            item_jobs.append(dict(quality=q, bhd=str(knowledge_source(folder, 'tpfbhd')),
                                  bdt=str(knowledge_source(folder, 'tpfbdt')), ids=source_ids,
                                  loose=[str(x) for x in loose]))
        if native_ids:
            item_jobs.append(dict(quality=q, bhd=str(b.effective(f'menu/00_solo_{q}.tpfbhd')),
                                  bdt=str(b.effective(f'menu/00_solo_{q}.tpfbdt')), ids=native_ids))
    job = dict(out=str(b.work / 'icons/knowledge'), items=item_jobs)
    save(b.work / 'icons/knowledge-job.json', job)
    b.run(['pwsh', '-NoProfile', '-File', HERE / 'knowledge.ps1', '-Job', b.work / 'icons/knowledge-job.json'], 'icons/knowledge')
    rows = load(b.work / 'param-rows-final.json')
    for r in rows:
        if r['table'] == 'SwordArtsParam':
            f = next((x for x in r['fields'] if x['field'] == 'textId'), None)
            if f:
                f['after'] = r['rowId']
            else:
                r['fields'].append(dict(field='textId', after=r['rowId']))
    save(b.work / 'param-rows-final.json', rows)
    save(b.work / 'text-ops.json', ops)
    save(b.work / 'text-definitions.json', ids)
    save(b.work / 'text-reservations.json', requests)
    save(b.work / 'text-decisions.json', desired)
    print('TEXT', [(k, len(v)) for k, v in desired.items()], 'ICON_OPS', sum(o['kind'] == 'ICON_IMPORT' for o in ops), flush=True)
