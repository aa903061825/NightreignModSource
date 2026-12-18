"""Read-only fixed-affix collisions and direct weapon-preview text guard.

Does not remove effects, collapse random pools or infer gameplay ownership from
names. Exact numeric display identity is sufficient only for a duplicate label.
Composite multi-line previews still require a caller's reviewed semantic proof.
Text checks cover positive direct previews and, when explicitly requested,
positive generated leaves in the selected weapon's fixed/random tables.
They do not establish acquisition reachability.
A separate narrow
check reports fixed textless mirrors whose five effect slots are explicitly empty
and whose remaining cells exactly match that preview. Other hidden functional
leaves and random pools are not inferred to be blank. No effects are relocated.
"""
from __future__ import annotations
import argparse
import json
from pathlib import Path


FUNCTIONAL_FIELDS = ('onHitSpEffect', 'passiveSpEffectId_1',
                     'passiveSpEffectId_2', 'passiveSpEffectId_3',
                     'permanentSpEffectId')
DISPLAY_FIELDS = frozenset(('attachTextId', 'statusIconId'))


def blank_fixed_mirror_rows(direct_id: int, direct: dict, chains: list[dict],
                            effects: dict) -> list[dict]:
    """Report exact empty fixed mirrors; this is not proof of removable runtime effects."""
    text_id = direct.get('attachTextId')
    if type(direct_id) is not int or direct_id <= 0 or type(text_id) is not int or text_id < 0:
        return []
    comparison = {k: v for k, v in direct.items() if k not in DISPLAY_FIELDS}
    issues = []
    for chain in chains:
        if not chain.get('fixed'):
            continue
        aid = chain.get('attachEffectId')
        if type(aid) is not int or aid <= 0 or aid == direct_id:
            continue
        leaf = effects.get(aid)
        if not isinstance(leaf, dict):
            continue
        if any(type(leaf.get(f)) is not int or leaf[f] >= 0 for f in DISPLAY_FIELDS):
            continue
        if any(type(leaf.get(f)) is not int or leaf[f] != -1 for f in FUNCTIONAL_FIELDS):
            continue
        # Include all remaining keys, including unknown/override/filter fields.
        # Missing, extra or different cells prevent a mirror claim.
        if {k: v for k, v in leaf.items() if k not in DISPLAY_FIELDS} != comparison:
            continue
        issues.append({'carrierId': chain['carrierId'],
                       'occurrence': chain.get('occurrence', 0),
                       'slot': chain.get('slot'), 'tableId': chain.get('tableId'),
                       'previewAttachId': direct_id, 'mirrorAttachId': aid,
                       'attachTextId': leaf['attachTextId'],
                       'statusIconId': leaf['statusIconId'],
                       'reason': 'BLANK_FIXED_DISPLAY_MIRROR'})
    return issues


def duplicate_rows(direct_id: int, direct: dict, chains: list[dict], effects: dict) -> list[dict]:
    text_id=direct.get('attachTextId',-1)
    if not isinstance(text_id,int) or text_id < 0:return []
    issues=[]
    for chain in chains:
        if not chain.get('fixed'):continue
        aid=chain.get('attachEffectId')
        # Identical native attach IDs may already be coalesced by the engine;
        # this guard covers separate mirror/functional rows with the same text.
        if aid==direct_id or aid not in effects:continue
        if effects[aid].get('attachTextId',-1)==text_id:
            issues.append({'carrierId':chain['carrierId'],'occurrence':chain.get('occurrence',0),
                'slot':chain.get('slot'),'tableId':chain.get('tableId'),'previewAttachId':direct_id,
                'functionalAttachId':aid,'attachTextId':text_id})
    return issues


def preview_text_issues(weapon_id: int, attach_id: int, direct: dict | None,
                        texts: dict) -> list[dict]:
    if not isinstance(attach_id, int) or attach_id <= 0:
        return []
    if direct is None:
        return [{'weaponId': weapon_id, 'previewAttachId': attach_id,
                 'reason': 'MISSING_ATTACH_EFFECT'}]
    text_id = direct.get('attachTextId', -1)
    fields = ('AttachEffectName', 'AttachEffectInfo')
    missing = [f for f in fields if not isinstance(texts.get(text_id, {}).get(f), str)
               or not texts[text_id][f].strip()]
    if not missing:
        return []
    return [{'weaponId': weapon_id, 'previewAttachId': attach_id,
             'attachTextId': text_id, 'missingTextFields': missing,
             'reason': 'BLANK_DIRECT_PREVIEW_TEXT'}]


def generated_text_issues(weapon_id: int, chains: list[dict], effects: dict,
                          texts: dict) -> list[dict]:
    """Keep every carrier/slot occurrence; functional leaves still need readable text."""
    issues = []
    for chain in chains:
        choices = chain.get('choices')
        if choices is None:
            choices = [chain.get('attachEffectId')]
        for aid in choices:
            if type(aid) is not int or aid <= 0:
                continue
            row = effects.get(aid)
            tid = row.get('attachTextId', -1) if row is not None else -1
            missing = [f for f in ('AttachEffectName', 'AttachEffectInfo')
                       if not isinstance(texts.get(tid, {}).get(f), str)
                       or not texts[tid][f].strip()]
            if row is not None and not missing:
                continue
            issues.append({'weaponId': weapon_id, 'carrierId': chain['carrierId'],
                           'occurrence': chain.get('occurrence', 0),
                           'slot': chain.get('slot'), 'tableId': chain.get('tableId'),
                           'fixed': chain.get('fixed', False), 'attachEffectId': aid,
                           'attachTextId': tid, 'missingTextFields': missing,
                           'hasFunctionalEffect': bool(row and any(
                               isinstance(row.get(f), int) and row[f] >= 0
                               for f in FUNCTIONAL_FIELDS)),
                           'reason': 'MISSING_GENERATED_ATTACH_EFFECT' if row is None
                           else 'BLANK_GENERATED_AFFIX_TEXT'})
    return issues


def attach_id_table_issues(weapon_id: int, chains: list[dict], attach_rows: set) -> list[dict]:
    """A carrier slot that names an AttachEffectParam ID instead of an AttachEffectTableParam ID.

    No table with that ID exists, so the slot rolls nothing and the weapon panel shows a blank '-' row
    (Winged Greathorn 15110000, ). Missing tables that are not attach IDs (vanilla debug carriers
    such as 3000000's 50000000x) are left alone.
    """
    issues = []
    for chain in chains:
        tid = chain.get('tableId')
        if chain.get('missingTable') and type(tid) is int and tid in attach_rows:
            issues.append({'weaponId': weapon_id, 'carrierId': chain['carrierId'],
                           'occurrence': chain.get('occurrence', 0), 'slot': chain.get('slot'),
                           'tableId': tid, 'reason': 'ATTACH_ID_IN_TABLE_SLOT'})
    return issues


def check(pk, rep, cand, objects, message_dir: Path | None = None,
          check_generated_text: bool = False) -> dict:
    import sync
    ids={i for p,i in objects if p=='EquipParamWeapon'}
    if not ids:return {'checkedWeapons':0,'issues':[], 'previewTextIssues':[], 'blankFixedMirrorIssues':[], 'generatedTextIssues':[], 'attachIdTableIssues':[]}
    cand.fetch({'EquipParamWeapon':ids})
    chains=sync.carrier_chains(pk,cand,ids)
    direct_ids={r['cells'].get('attachEffectId') for wid in ids if (r:=cand.get('EquipParamWeapon',wid))}
    cand.fetch({'AttachEffectParam':{i for i in direct_ids if isinstance(i,int) and i>=0}})
    issues=[]
    preview_issues=[]
    mirror_issues=[]
    generated_issues=[]
    table_issues=[]
    missing_tables={c['tableId'] for cc in chains.values() for c in cc
                    if c.get('missingTable') and type(c.get('tableId')) is int}
    if missing_tables:
        cand.fetch({'AttachEffectParam':missing_tables})
    attach_rows={i for i in missing_tables if cand.get('AttachEffectParam',i)}
    texts={}
    if message_dir is not None:
        if not message_dir.is_dir():
            raise ValueError(f'Message directory does not exist: {message_dir}')
        generated_ids={aid for cc in chains.values() for c in cc
                       for aid in c.get('choices', [c.get('attachEffectId')])
                       if type(aid) is int and aid > 0} if check_generated_text else set()
        if generated_ids:
            cand.fetch({'AttachEffectParam': generated_ids})
        text_ids={r['cells'].get('attachTextId',-1) for aid in direct_ids | generated_ids
                  if isinstance(aid,int) and aid>0 and (r:=cand.get('AttachEffectParam',aid))}
        texts=pk.text_lookup(message_dir,'AttachEffectParam',sorted(text_ids))
    for wid in sorted(ids):
        wr=cand.get('EquipParamWeapon',wid)
        if not wr:continue
        aid=wr['cells'].get('attachEffectId',-1);dr=cand.get('AttachEffectParam',aid)
        if message_dir is not None:
            for issue in preview_text_issues(wid,aid,dr['cells'] if dr else None,texts):
                preview_issues.append(issue)
                rep.add('FAIL','intrinsic-preview-text',f'EquipParamWeapon:{wid}',
                    'Positive direct innate-preview attach lacks a definition or readable name/info; inspect its effect consumers before removing it.',**issue)
            if check_generated_text:
                generated_effects={i:(r['cells'] if (r:=cand.get('AttachEffectParam',i)) else None)
                                   for i in generated_ids}
                for issue in generated_text_issues(wid,chains.get(wid,[]),generated_effects,texts):
                    generated_issues.append(issue)
                    rep.add('FAIL','intrinsic-generated-text',f'EquipParamWeapon:{wid}',
                            'A positive generated affix lacks a definition or readable name/info; preserve its functional effects while repairing its display. Acquisition reachability is separate.',**issue)
        for issue in attach_id_table_issues(wid,chains.get(wid,[]),attach_rows):
            table_issues.append(issue)
            rep.add('FAIL','intrinsic-attach-id-table',f'EquipParamWeapon:{wid}',
                    'A carrier affix slot holds an AttachEffectParam ID; slots take AttachEffectTableParam IDs, so this slot rolls nothing and shows a blank row.',**issue)
        if not dr:continue
        leaves={c['attachEffectId']:(cand.get('AttachEffectParam',c['attachEffectId']) or {}).get('cells',{})
                for c in chains.get(wid,[]) if c.get('fixed')}
        for issue in duplicate_rows(aid,dr['cells'],chains.get(wid,[]),leaves):
            issue={'weaponId':wid,**issue};issues.append(issue)
            rep.add('FAIL','intrinsic-display',f'EquipParamWeapon:{wid}',
                'Separate weapon-preview and fixed generated affix use the same visible text; preserve effects while retaining one display owner.',**issue)
        for issue in blank_fixed_mirror_rows(aid,dr['cells'],chains.get(wid,[]),leaves):
            issue={'weaponId':wid,**issue};mirror_issues.append(issue)
            rep.add('FAIL','intrinsic-fixed-blank-mirror',f'EquipParamWeapon:{wid}',
                'A separate fixed textless row has five explicitly empty effect slots and otherwise exactly mirrors the visible preview; inspect all runtime consumers before changing its carrier.',**issue)
    return {'checkedWeapons':len(ids),'issues':issues,'previewTextIssues':preview_issues,
            'blankFixedMirrorIssues':mirror_issues,
            'generatedTextIssues':generated_issues,
            'attachIdTableIssues':table_issues,
            'generatedTextChecked':check_generated_text and message_dir is not None,
            'previewTextChecked':message_dir is not None,
            'scope':'Exact separate-row display IDs, empty fixed mirrors and optional positive direct/generated text including functional and random leaves; no acquisition or gameplay acceptance claim'}


if __name__=='__main__':
    import portkit as pk
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument('--candidate',type=Path,required=True);ap.add_argument('--weapons',required=True)
    ap.add_argument('--out',type=Path,required=True)
    ap.add_argument('--message-dir',type=Path,help='Also check direct preview names/info in this effective msg/zhocn directory')
    ap.add_argument('--generated-text',action='store_true',help='Also audit configured generated leaves; requires --message-dir and a separate acquisition review')
    args=ap.parse_args()
    if args.generated_text and args.message_dir is None:
        ap.error('--generated-text requires --message-dir')
    class Report:
        def __init__(self):self.entries=[]
        def add(self,*args,**kwargs):self.entries.append({'args':args,'details':kwargs})
    rep=Report();result=check(pk,rep,pk.Regulation('nr',str(args.candidate)),[('EquipParamWeapon',int(x)) for x in args.weapons.split(',')],args.message_dir,args.generated_text)
    result['status']='FAIL' if result['issues'] or result['previewTextIssues'] or result['blankFixedMirrorIssues'] or result['generatedTextIssues'] or result['attachIdTableIssues'] else 'PASS';result['candidate']=str(args.candidate)
    if args.message_dir is not None:result['messageDirectory']=str(args.message_dir)
    args.out.parent.mkdir(parents=True,exist_ok=True);args.out.write_text(json.dumps(result,indent=2),encoding='utf-8')
    print(result['status'],'duplicate displays',len(result['issues']),'blank direct previews',len(result['previewTextIssues']),
          'blank fixed mirrors',len(result['blankFixedMirrorIssues']),
          'blank generated text',len(result['generatedTextIssues']),
          'attach id in table slot',len(result['attachIdTableIssues']))
    raise SystemExit(3 if result['status']=='FAIL' else 0)
