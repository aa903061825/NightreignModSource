"""Check actual Type795 references in new/changed player TAE members.

The shared ER/NR template encodes ToughnessParamID as u8. This checks physical
rows and their native SpEffect consumer, not crash causality or in-game poise.
"""
from collections import defaultdict
from pathlib import Path
import re


def check_events(reg, animations, member):
    refs = defaultdict(list)
    issues = []
    for aid, animation in animations.items():
        for event in animation['Events']:
            if event['Type'] != 795:
                continue
            ident = event['Parameters'].get('ToughnessParamID')
            if not isinstance(ident, int) or not 0 <= ident <= 255:
                issues.append(dict(level='FAIL', check='tae-toughness-reference',
                    object=f'{member}:{aid}', message='Type795 ToughnessParamID must fit its actual u8 field'))
                continue
            refs[ident].append(dict(animationId=int(aid), eventIndex=event['Index']))
    if not refs:
        return issues
    reg.fetch({'ToughnessParam': set(refs)})
    effects = set()
    for ident, consumers in sorted(refs.items()):
        row = reg.get('ToughnessParam', ident)
        obj = f'ToughnessParam:{ident}'
        if row is None:
            issues.append(dict(level='FAIL', check='tae-toughness-reference', object=obj,
                member=member, consumers=consumers,
                message='Changed TAE Type795 requires a missing physical ToughnessParam row'))
            continue
        effect = row['cells'].get('spEffectId')
        if isinstance(effect, int) and effect >= 0:
            effects.add(effect)
    if effects:
        reg.fetch({'SpEffectParam': effects})
        for effect in sorted(effects):
            if reg.get('SpEffectParam', effect) is None:
                issues.append(dict(level='FAIL', check='tae-toughness-effect-reference',
                    object=f'SpEffectParam:{effect}', member=member,
                    message='The selected ToughnessParam requires a missing physical SpEffectParam row'))
    if not issues:
        issues.append(dict(level='PASS', check='tae-toughness-reference', object=member,
            referenceIds=sorted(refs), eventCount=sum(map(len, refs.values())),
            effectIds=sorted(effects), message='Type795 u8 selectors and native effect dependencies exist'))
    return issues


def audit(pk, candidate, base, work):
    import port_gates as g
    from weapon_nr import tae_animations
    roots = [Path(candidate)] + ([Path(base)] if base and base != '-' else [])
    binder = g.effective_file(roots, 'chr/c0000.anibnd.dcx')
    if binder is None:
        return []
    # A base without its own anibnd inherits the native binder; native TAE members are not changes.
    prior = g.effective_file(roots[1:], 'chr/c0000.anibnd.dcx') or g.native_animation_root(work) / 'chr/c0000.anibnd.dcx'
    before = g.memberlist(prior, work) if prior.is_file() else {}
    changed = [(name, m) for name, m in g.memberlist(binder, work).items()
               if re.fullmatch(r'a\d+\.tae', name)
               and (name not in before or m['Sha256'] != before[name]['Sha256'])]
    if not changed:
        return []
    regulation = g.effective_file(roots, 'regulation.bin')
    if regulation is None:
        raise ValueError('Changed TAE requires an explicit effective regulation.bin')
    reg = pk.Regulation('nr', str(regulation))
    items = []
    for name, member in changed:
        category = int(re.fullmatch(r'a(\d+)\.tae', name)[1])
        if member['ID'] != 5000000 + category:
            raise ValueError(f'TAE filename/category member identity differs: {name}')
        animations = tae_animations(pk, binder, category, Path(work) / 'events')
        if animations is None:
            raise ValueError(f'Cannot read changed TAE member: {name}')
        items.extend(check_events(reg, animations, name))
    return items
