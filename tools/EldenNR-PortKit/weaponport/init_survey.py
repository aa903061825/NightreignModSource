"""init: freeze base, dump the PARAM tables every later stage reads, closure + idmap skeleton + design sheet.
survey: source TAE groups and events, base behavior graph / CMSG audit / Debug variable consumers, binder and FMG
inventories. Both only read sources; nothing is reserved or written into packages.
"""
from __future__ import annotations

import datetime
import re

from core import BINDER, ERR, ER, FMG_INVENTORY, GRAPH, P, load, save

ERR_TABLES = ['EquipParamWeapon', 'SwordArtsParam', 'BehaviorParam_PC', 'AtkParam_Pc', 'Bullet']
ER_TABLES = ['EquipParamWeapon', 'SwordArtsParam', 'BehaviorParam_PC', 'AtkParam_Pc', 'Bullet']
NR_TABLES = ['EquipParamWeapon', 'EquipParamCustomWeapon', 'SwordArtsParam', 'BehaviorParam_PC', 'AtkParam_Pc', 'Bullet',
             'SpEffectVfxParam', 'AttachEffectParam', 'AttachEffectTableParam', 'ItemTableParam', 'SwordArtsTableParam',
             'AttackElementCorrectParam', 'WepAbsorpPosParam']


def freeze(work):
    frozen = work / 'source-base.json'
    if frozen.exists():
        return load(frozen)
    cfg = load(work / 'batch.json')
    base = (work / cfg['base']).resolve()
    if not base.is_dir():
        raise FileNotFoundError(base)
    cur = dict(path=str(base), packageId=cfg.get('baseId', base.name))
    record = dict(taskId=work.name, currentCandidate=cur, **cur)
    save(frozen, record)
    return record


def init(b):
    out = {'layers': [str(r) for r in b.layers],
           'effective': {r: str(b.effective(r)) if b.effective(r) else None for r in [
               'regulation.bin', 'action/script/c0000.hks', 'chr/c0000.anibnd.dcx', 'chr/c0000.behbnd.dcx',
               'sfx/sfxbnd_commoneffects.ffxbnd.dcx', 'sfx/sfxbnd_commoneffects_dlc01.ffxbnd.dcx',
               'sfx/sfxbnd_c0000.ffxbnd.dcx', 'sd/cs_main.bnk', 'sd/cs_smain.bnk',
               'msg/zhocn/item_dlc01.msgbnd.dcx', 'msg/zhocn/menu_dlc01.msgbnd.dcx']}}
    save(b.work / 'effective-inputs.json', out)
    roots = ','.join(str(w['source']) for w in b.weapons)
    for t in ERR_TABLES:
        b.query('err', 'er', ERR / 'regulation.bin', t, roots if t == 'EquipParamWeapon' else '*')
    for t in ER_TABLES:
        b.query('er', 'er', ER / 'regulation.bin', t)
    for t in NR_TABLES:
        b.query('nr', 'nr', b.effective('regulation.bin'), t)
    args = ['closure']
    for w in b.weapons:
        args += ['--root', f"EquipParamWeapon:{w['source']}"]
    if not (b.work / 'closure.json').exists():
        b.portkit(*args, '--game', 'er', '--regulation', ERR / 'regulation.bin', '--target-game', 'nr',
                  '--target-regulation', b.effective('regulation.bin'), '--cells', '--out', b.work / 'closure.json',
                  label='closure')
    if not (b.work / 'idmap.json').exists():
        b.portkit('idmap-init', '--closure', b.work / 'closure.json', '--out', b.work / 'idmap.json', label='idmap-init')
    b.portkit('design-sheet', '--closure', b.work / 'closure.json', '--out', b.work / 'design-sheet.md', label='design-sheet')


def source_groups(b):
    """Every TAE group the batch's source weapons route through: motion, special-attack and skill groups."""
    weps = b.table('err', 'EquipParamWeapon', ','.join(str(w['source']) for w in b.weapons))
    arts = b.table('err', 'SwordArtsParam')
    groups = set()
    for w in b.weapons:
        c = weps[w['source']]['cells']
        if not w.get('nativeMoveset'):
            groups.add(c['wepmotionCategory'])
            sp = w.get('specialGroup', c.get('spAtkcategory'))
            if sp:
                groups.add(sp)
        t = arts[c['swordArtsParamId']]['cells']['swordArtsTypeNew']
        if not w.get('nrArt') and t != 255:
            groups.add(600 + t)
    return sorted(groups)


def survey(b):
    import portkit as pk
    import port_gates as pg
    S = b.work / 'source'
    S.mkdir(exist_ok=True)
    reader = pg.AnimationReader(pk, [ERR], S / 'reader', 'er')
    events = {}
    for g in source_groups(b):
        acts = reader.tae(g)
        if not acts:
            events[str(g)] = []
            print('TAE', g, 'ABSENT', flush=True)
            continue
        events[str(g)] = list(acts.values())
        f = pg.extract(reader.binder, f'a{g:02d}.tae', S / f'tae-{g}')
        save(S / f'a{g}.path.json', dict(path=str(f)))
        print('TAE', g, len(acts), flush=True)
    save(b.work / 'events.json', events)
    graph = S / 'base-behavior/7000500_c0000.hkx'
    if not graph.exists():
        b.run([BINDER, 'extractmembersbyname', b.effective('chr/c0000.behbnd.dcx'), graph.parent,
               S / 'base-behavior-extract.json', 'fullpath',
               r'W:\CL\data\Target\INTERROOT_win64\action\c0000\Export\Behaviors\c0000.hkx'], 'extract-graph')
    save(S / 'base-graph.json', dict(path=str(graph)))
    if not (b.work / 'base-cmsg.json').exists():
        b.run([GRAPH, 'audit-cmsg-occurrences', pg.NRREG, graph, b.work / 'base-cmsg.json'], 'survey-cmsg')
    names = b.effective('action/variablenameid.txt').read_text('cp932')
    (S / 'variablenameid.txt').write_text(names, encoding='utf-8')
    # Debug01–20 are occupied. batch.json routeVariableCandidates lists other unused native int symbols.
    # (bow actions use HandChangeControlTest_R/L, RollingTest, RollingTurnTestFlag the same way)
    save(S / 'variable-selection.json', ['Debug' + str(x).zfill(2) for x in range(1, 21)] + b.cfg.get('routeVariableCandidates', []))
    b.run([GRAPH, 'inspect-variable-consumers', pg.NRREG, graph, S / 'variable-selection.json', S / 'debug-consumers.json'],
          'survey-variables')
    for name, path in [('source-main', ERR / 'chr/c0000.anibnd.dcx'), ('base-main', b.effective('chr/c0000.anibnd.dcx')),
                       ('base-extra', b.effective('chr/c0000_a9x.anibnd.dcx'))]:
        b.run([BINDER, 'memberlist', path, S / (name + '-members.json'), 'shortname'], 'survey-' + name)
    # a standalone source mod may ship only engus text (Friede scythe ): fall back to vanilla ER
    from sources import source_file
    for label, path in [('source-item', source_file('msg/zhocn/item_dlc02.msgbnd.dcx')),
                        ('base-item', b.effective('msg/zhocn/item_dlc01.msgbnd.dcx'))]:
        b.run([FMG_INVENTORY, path, S / (label + '.json')], 'survey-' + label)
    print('DEBUG', [(n, i) for i, n in re.findall(r'(?m)^\s*(\d+)\s*=\s*"?([\w]+)', names) if n.startswith('Debug')])
