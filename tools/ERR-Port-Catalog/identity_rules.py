"""Guarded catalog identity aliases and explicit user replacement targets.
These establish row identity/design intent, never gameplay acceptance.
"""
import json
from pathlib import Path

RULES_PATH = Path(__file__).with_name('identity-rules.json')

def _norm(value):
    return ' '.join(str(value or '').replace('’', "'").split()).casefold()

def _rules():
    return json.loads(RULES_PATH.read_text(encoding='utf-8-sig'))

def resolve_alias(index, item):
    for rule in _rules().get('aliases', []):
        if item['table'] != rule['table'] or item['sourceId'] != rule['sourceId']:
            continue
        if (_norm(item['english']) != _norm(rule['sourceEnglish']) or
                item.get('sourceFields', {}).get('equipModelId') != rule['sourceModelId']):
            raise ValueError('Catalog source identity alias guard failed: '+str(item['sourceId']))
        row = index.rows.get(rule['table'], {}).get(rule['targetId'])
        if row is None:
            # A missing confirmed root must not fall through to a similarly named
            # infusion variant. Keep only this identity unresolved.
            return {'state':'unmatched','exists':False,'rowId':None,'candidateIds':[],
                    'method':'已核实的目标根行缺失；禁止回退匹配到同名质变行',
                    'identityEvidence':rule['evidence'],'requiredTargetId':rule['targetId']}
        cells = row['cells']
        name = index.names[rule['table']]
        if (cells.get('equipModelId') != rule['targetModelId'] or
                cells.get('wepType') != rule['targetWeaponType'] or
                _norm(name['en'].get(rule['targetId'])) != _norm(rule['targetEnglish'])):
            raise ValueError('Catalog target identity alias guard failed: '+str(rule['targetId']))
        return {'state':'matched','exists':True,'rowId':rule['targetId'],
                'candidateIds':[rule['targetId']],
                'method':'已核实跨语言别名；源／目标名称、模型及类别守卫通过',
                'identityEvidence':rule['evidence'],
                'name':name['zh'].get(rule['targetId'],''),
                'english':name['en'].get(rule['targetId'],''),'row':row}
    return None

def attach_replacement_target(current, item):
    for rule in _rules().get('replacementTargets', []):
        if item['key'] != rule['sourceKey']:
            continue
        if _norm(item['english']) != _norm(rule['sourceEnglish']):
            raise ValueError('Replacement source name guard failed')
        row=current.rows.get(item['table'],{}).get(rule['targetId'])
        names=current.names[item['table']]
        verified=bool(row and row['cells'].get('equipModelId')==rule['targetModelId']
                      and _norm(names['en'].get(rule['targetId']))==_norm(rule['targetEnglish'])
                      and names['zh'].get(rule['targetId'])==rule['targetName'])
        item['implementationTarget']={'kind':'USER_SELECTED_REPLACEMENT_NOT_IDENTITY_ALIAS',
                                     'weaponId':rule['targetId'],'name':rule['targetName'],
                                     'definitionVerified':verified,
                                     'authorization':rule['authorization'],
                                     'gameplayAccepted':False}
        item['note'] += ' 用户指定替换目标：'+rule['targetName']+'（'+str(rule['targetId'])+'）；不是已完成移植。'
        if not verified:
            item['note'] += ' 当前目标定义未通过身份检查，需重新核对。'
