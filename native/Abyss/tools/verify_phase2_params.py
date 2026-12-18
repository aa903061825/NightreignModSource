"""Independently verify append-only Phase2 PARAM writes against exact raw rows."""
from __future__ import annotations
import argparse
import hashlib
import struct
from collections import defaultdict
from pathlib import Path
from phase2_common import Inputs, TYPES, read_json, save_json, sha256


def successor(root: Path) -> None:
    model_path = root.parent / 'values' / 'run-model-v11r7.json'
    model = read_json(model_path)
    results = {}
    footprint = {}
    owner_rows = {}
    consumer_events = {}
    directions = {binding['optionIndex']: binding['fields'] for binding in
                  read_json(root / 'previous/field-directions.json')['bindings']}
    for label in ('A', 'B'):
        work = root / label
        before, after = Inputs(work / 'raw-base'), Inputs(work / 'raw-output')
        config = read_json(work / 'param-apply.json')
        ids = read_json(work / 'phase2a-ids.json')
        generation = read_json(work / 'generation-report.json')
        audit = read_json(work / 'param-audit.json')
        assert not audit['auditErrors']
        assert audit['beforeSha256'].lower() == before.manifest['regulationSha256'].lower()
        assert audit['afterSha256'].lower() == after.manifest['regulationSha256'].lower()
        assert config['expectedInputSha256'] == audit['beforeSha256']
        assert sha256(work / 'delta' / 'regulation.bin') == audit['afterSha256']
        assert generation['modelSha256'] == sha256(model_path)
        operations = config['operations']
        replacements = {op['rowId'] for op in operations if op['type'] == 'removeRow'}
        clones = {op['targetRowId']: op for op in operations if op['type'] == 'cloneMatchingRow'}
        assert replacements == set(generation['changedExistingRows'])
        assert set(clones) == replacements | set(generation['appendedRows'])
        assert set(generation['appendedRows']) == set(range(12540167, 12540216))
        assert len(replacements) == 106 and len(ids['effects']) == 182
        param = 'SpEffectParam'
        assert set(after.params[param].rows) - set(before.params[param].rows) == set(generation['appendedRows'])
        assert set(before.params[param].rows) - set(after.params[param].rows) == set()
        unchanged = 0
        overrides_checked = 0
        effect_by_row = {effect['id']: effect for effect in ids['effects']}
        changed_fields = []
        new_rows = []
        for row in before.params[param].rows:
            if row not in replacements:
                old = before.params[param].duplicates.get(row, [before.params[param].rows[row]])
                new = after.params[param].duplicates.get(row, [after.params[param].rows[row]])
                assert len(old) == len(new), (label, row, 'duplicate count')
                for occurrence in range(len(old)):
                    assert before.row_bytes(param, row, occurrence) == after.row_bytes(param, row, occurrence), (label, row, occurrence)
                    unchanged += 1
                assert before.names[param][row] == after.names[param][row], (label, row, 'name')
        for row, operation in clones.items():
            assert operation['sourceParam'] == operation['targetParam'] == param
            assert not operation['sourceFieldMatches']
            source = row if row in replacements else operation['sourceRowId']
            expected = bytearray(before.row_bytes(param, source))
            fields = operation['fieldOverrides'] if row not in replacements else {
                field: operation['fieldOverrides'][field] for field in directions[effect_by_row[row]['optionIndex']]}
            for field, value in fields.items():
                definition = before.schemas[param]['fields'][field]
                fmt = '<' + TYPES[definition['type']][0]
                if definition.get('bits'):
                    old = struct.unpack_from(fmt, expected, definition['offset'])[0]
                    mask = ((1 << definition['bits']) - 1) << definition['bitOffset']
                    value = (int(old) & ~mask) | ((int(value) << definition['bitOffset']) & mask)
                struct.pack_into(fmt, expected, definition['offset'], value)
                overrides_checked += 1
            assert bytes(expected) == after.row_bytes(param, row), (label, row, 'unapproved field difference')
            if row in replacements:
                assert before.names[param][row] == after.names[param][row], (label, row, 'name')
                differences = [{'field': field, 'before': before.value(param, row, field),
                                'after': after.value(param, row, field)} for field in fields
                               if before.value(param, row, field) != after.value(param, row, field)]
                assert differences, (label, row, 'no actual change')
                changed_fields.append({'rowId': row, 'optionIndex': effect_by_row[row]['optionIndex'],
                                       'value': effect_by_row[row]['value'], 'fields': differences})
            else:
                new_rows.append({'rowId': row, 'sourceRowId': source,
                                 'optionIndex': effect_by_row[row]['optionIndex'],
                                 'value': effect_by_row[row]['value'],
                                 'fieldOverrides': fields})
        old_members = {(entry['id'], entry['name']): entry for entry in before.manifest['allMembers']}
        new_members = {(entry['id'], entry['name']): entry for entry in after.manifest['allMembers']}
        assert old_members.keys() == new_members.keys()
        changed_members = [key for key in old_members if old_members[key]['sha256'] != new_members[key]['sha256']]
        assert len(changed_members) == 1 and changed_members[0][1].replace('\\', '/').endswith('/SpEffectParam.param')
        categories = {}
        for effect in ids['effects']:
            assert after.value(param, effect['id'], 'spCategory') == effect['category']
            assert categories.setdefault(effect['optionIndex'], effect['category']) == effect['category']
            if effect['optionIndex'] >= 0:
                expected_layer = effect['value'] + 10 if effect['optionIndex'] != 17 else effect['value']
                assert effect['layer'] == expected_layer
                assert effect['firstNetworkFlag'] == model['options'][effect['optionIndex']]['networkFirstFlag']
        assert len(set(categories.values())) == len(categories)
        for index in range(8, 17):
            assert {effect['value'] for effect in ids['effects'] if effect['optionIndex'] == index} == set(range(-10, 0)) | set(range(1, 11))
        assert len([effect for effect in ids['effects'] if effect['optionIndex'] == 17]) == 1
        results[label] = {'inputSha256': audit['beforeSha256'], 'outputSha256': audit['afterSha256'],
                          'unchangedExistingRowsByteIdentical': unchanged, 'changedExistingRows': sorted(replacements),
                          'newRows': generation['appendedRows'], 'approvedFieldWritesChecked': overrides_checked,
                          'unchangedBinderMembers': len(old_members) - 1, 'changedMember': changed_members[0][1],
                          'officialAuditSha256': sha256(work / 'param-audit.json')}
        merge = read_json(work / 'event-merge.json')
        assert merge['status'] == 'PASS' and merge['sourceSha256'] == sha256(Path(merge['source']))
        assert merge['outputSha256'] == sha256(work / 'delta' / 'event' / 'common.emevd.dcx')
        assert merge['originalEvents'] == 339 and merge['initializersAppended'] == 49
        assert read_json(work / 'event-consumer-tests.json')['status'] == 'PASS'
        owner_rows[label] = hashlib.sha256(b''.join(after.row_bytes(param, effect['id'])
                                                  for effect in ids['effects'])).hexdigest()
        consumer_events[label] = merge['addedEvents']
        footprint[label] = {'sourceRegulationSha256': audit['beforeSha256'],
                            'outputRegulationSha256': audit['afterSha256'],
                            'sourceCommonSha256': merge['sourceSha256'],
                            'outputCommonSha256': merge['outputSha256'],
                            'param': param, 'changedExisting': sorted(changed_fields, key=lambda item: item['rowId']),
                            'appended': sorted(new_rows, key=lambda item: item['rowId']),
                            'preservedOriginalEvents': merge['originalEvents'],
                            'appendedEvents': generation['appendedEvents'],
                            'unchangedBinderMembers': len(old_members) - 1}
    assert owner_rows['A'] == owner_rows['B'], 'A/B Abyss owner PARAM rows differ'
    assert consumer_events['A'] == consumer_events['B'], 'A/B Abyss consumer semantics differ'
    assert [effect['id'] for effect in read_json(root / 'A' / 'phase2a-ids.json')['effects']] == [
        effect['id'] for effect in read_json(root / 'B' / 'phase2a-ids.json')['effects']]
    report = {'status': 'PASS', 'scope': 'V11R7_FINAL_VALUES_A_B_FROZEN_NATIVE_PARAM',
              'modelSha256': sha256(model_path), 'outputs': results, 'gameLaunched': False, 'networkUsed': False}
    save_json(root / 'param-semantic-readback.json', report)
    for label in ('A', 'B'):
        save_json(root / label / 'param-semantic-readback.json',
                  {**report, 'selectedOutput': label,
                   'selectedOutputSha256': results[label]['outputSha256']})
    save_json(root / 'semantic-delta-manifest.json', {'status': 'PASS',
              'modelSha256': sha256(model_path), 'outputs': footprint,
              'ownerRowsSha256': owner_rows['A'], 'ownerRowsEqualAcrossOutputs': True,
              'consumerEventsEqualAcrossOutputs': True,
              'eventConsumerTestCasesPerOutput': 190496, 'gameLaunched': False})
    print('PARAM_SUCCESSOR_READBACK_PASS A/B 181 nonzero + discovery; unchanged members preserved')


def main() -> None:
    ap=argparse.ArgumentParser()
    ap.add_argument('--successor', action='store_true')
    ap.add_argument('--work',required=True,type=Path)
    a=ap.parse_args(); w=a.work.resolve()
    if a.successor:
        return successor(w)
    before,after=Inputs(w/'raw-base'),Inputs(w/'raw-stage2')
    config=read_json(w/'param-apply.json'); ids=read_json(w/'phase2a-ids.json')
    audit=read_json(w/'param-audit.json')
    if audit['auditErrors']:
        raise ValueError('Official audit errors: '+str(audit['auditErrors']))
    assert audit['beforeSha256'].lower()==before.manifest['regulationSha256'].lower()
    assert audit['afterSha256'].lower()==after.manifest['regulationSha256'].lower()
    additions=defaultdict(set); checked=0; overrides_checked=0
    for op in config['operations']:
        assert op['type']=='cloneMatchingRow'
        t=op['targetParam']; row=op['targetRowId']; source=op['sourceRowId']
        assert row not in before.params[t].rows and row not in additions[t]
        expected=bytearray(before.row_bytes(t,source)); additions[t].add(row)
        for key,value in op['fieldOverrides'].items():
            f=before.schemas[t]['fields'][key]; fmt='<'+TYPES[f['type']][0]
            if f.get('bits'):
                old=struct.unpack_from(fmt,expected,f['offset'])[0]
                mask=((1<<f['bits'])-1)<<f['bitOffset']
                value=(int(old)&~mask)|((int(value)<<f['bitOffset'])&mask)
            struct.pack_into(fmt,expected,f['offset'],value)
            overrides_checked+=1
        assert bytes(expected)==after.row_bytes(t,row),f'New row differs from exact clone + declared fields: {t}/{row}'
    for t,p in before.params.items():
        assert set(after.params[t].rows)-set(p.rows)==additions[t],f'Unexpected new row: {t}'
        assert not (set(p.rows)-set(after.params[t].rows)),f'Removed row: {t}'
        for row in p.rows:
            old=p.duplicates.get(row,[p.rows[row]])
            new=after.params[t].duplicates.get(row,[after.params[t].rows[row]])
            assert len(old)==len(new),(t,row,'occurrence count')
            for occurrence in range(len(old)):
                assert before.row_bytes(t,row,occurrence)==after.row_bytes(t,row,occurrence),(t,row,occurrence)
                checked+=1
    oldmembers={(x['id'],x['name']):x for x in before.manifest['allMembers']}
    newmembers={(x['id'],x['name']):x for x in after.manifest['allMembers']}
    assert oldmembers.keys()==newmembers.keys(),'Binder identity set changed'
    changed=[]
    for key,old in oldmembers.items():
        if old['sha256']!=newmembers[key]['sha256']:
            name=old['name'].replace('\\','/').split('/')[-1]
            assert name in {'SpEffectParam.param','ItemLotParam_enemy.param'},name
            changed.append(name)
    assert sorted(changed)==['ItemLotParam_enemy.param','SpEffectParam.param']
    byoption=defaultdict(set)
    for e in ids['effects']:
        assert after.value('SpEffectParam',e['id'],'spCategory')==e['category']
        byoption[e['optionIndex']].add(e['category'])
    assert all(len(x)==1 for x in byoption.values())
    assert len({next(iter(x)) for x in byoption.values()})==len(byoption)
    for row in [ids['lots'][x] for x in ('purple','levelUp','redSmall','redLarge')]:
        assert [after.value('ItemLotParam_enemy',row,f'lotItemBasePoint{i:02}') for i in range(1,9)]==[10000,0,0,0,0,0,0,0]
    for row in ids['lots']['independentEntryGapAbsentIds']:
        assert row not in after.params['ItemLotParam_enemy'].rows
    witnesses=[]
    for row in before.params['ItemLotParam_enemy'].rows:
        weights=[before.value('ItemLotParam_enemy',row,f'lotItemBasePoint{i:02}') for i in range(1,9)]
        total=sum(weights)
        if total in (2000,14005) and not any(x['sum']==total for x in witnesses):
            witnesses.append({'row':row,'weights':weights,'sum':total,'normalized':[v/total for v in weights]})
    assert {x['sum'] for x in witnesses}=={2000,14005},'Missing non-1000 native weight witnesses'
    save_json(w/'lot-weights.json',{'status':'PASS','nativeWitnesses':witnesses,'newWeights':ids['lots']['weights'],
        'redExtraTotal':10000,'redExtraOrbProbability':(288+9+3)/10000,
        'conditionalOrbDistribution':[288/300,9/300,3/300],
        'consecutiveLotExecution':'PENDING_USER_GAMEPLAY','gameLaunched':False})
    lines=['# 掉落表权重核对','',
      '原生表存在总权重不是 1000 的行；按各项权重除以本行总权重计算，不把权重数值当成固定千分比。',
      '以下为当前冻结基底的实际行证据；连续 ItemLot 遍历及实际掉落仍需游戏测试。','']
    for x in witnesses: lines.append(f"- 原生行 {x['row']}：权重 {x['weights']}，合计 {x['sum']}。")
    lines += ['', '新增紫球：紫色 1000 / 合计 1000。升级球：蓝 960、紫 30、金 10 / 合计 1000。',
      '红皮追加：空 9700、蓝 288、紫 9、金 3 / 合计 10000；总球率 3%，条件配比 96% / 3% / 1%。',
      '磁盘上四个新增掉落表均为空项 10000；只有出击运行时按档位启用，结算恢复。',
      f"开局表 {ids['lots']['purple']} 与升级表 {ids['lots']['levelUp']} 之间及各自后方保持未占用行，防止互相串联。"]
    (w/'lot-weights.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    result={'status':'PASS','scope':'APPEND_ONLY_NONBLOCKED_PHASE2A_PARAMETERS',
      'existingRowsByteIdentical':checked,'newRows':sum(len(x) for x in additions.values()),
      'newRowFieldOverridesChecked':overrides_checked,'changedMembers':changed,
      'unchangedMembers':len(oldmembers)-len(changed),'blocked':ids['blocked'],
      'inputSha256':before.manifest['regulationSha256'],'outputSha256':after.manifest['regulationSha256'],
      'officialAuditSha256':sha256(w/'param-audit.json'),'gameLaunched':False,'networkUsed':False}
    save_json(w/'param-semantic-readback.json',result)
    print('PARAM_READBACK_PASS original_rows='+str(checked)+' added='+str(result['newRows'])+' changed_members='+str(len(changed)))

if __name__=='__main__': main()
