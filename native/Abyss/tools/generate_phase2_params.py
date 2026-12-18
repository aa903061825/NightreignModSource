"""Build the append-only phase-2 PARAM recipe from the production C++ model.
The official Regulation CLI is the only regulation writer. Never mutates raw input.
"""
from __future__ import annotations
import argparse
from collections import Counter
from pathlib import Path
from phase2_common import Inputs, read_json, save_json, sha256


def reserved(work: Path) -> dict:
    result = {}
    for name in ('reservation-report.json', 'reservation-lot-gap-report.json',
                 'reservation-twoway-report.json', 'reservation-twoway-events-report.json'):
        doc = read_json(work / name)
        if not doc.get('committed') or doc.get('status') not in ('PASS', 'INCOMPLETE'):
            raise ValueError('Reservation was not committed: ' + name)
        for entry in doc['results']:
            item = entry.get('reservation')
            if not item and entry.get('requestId') == 'abyss-twoway-local-effect-events' and name == 'reservation-twoway-report.json':
                continue  # retried against the event owner in reservation-twoway-events-report.json
            if not item or item['state'] != 'RESERVED':
                raise ValueError('Unresolved reservation')
            result[item['requestId']] = item
    return result


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument('--successor', action='store_true')
    parser.add_argument('--work', required=True, type=Path)
    args = parser.parse_args()
    work = args.work.resolve()
    if args.successor:
        return successor(work)
    native = Inputs(work / 'raw-base')
    model = read_json(work / 'run-model.json')
    if model.get('schemaVersion') != 2 or model['optionCount'] != 18 or model['payloadBits'] != 109:
        raise ValueError('Unexpected production model (expected the 18-option two-way export)')
    options = model['options']
    allocations = reserved(work)
    first = allocations['abyss-twoway-player-effects']['start']
    category = allocations['abyss-phase2a-player-categories']['start']
    event = allocations['abyss-twoway-local-effect-events']['start']
    discovery_flag = allocations['abyss-phase2a-discovery-local-gate']['start']
    purple = allocations['abyss-phase2a-personal-lots']['start']
    mixed = allocations['abyss-phase2a-level-lot-gap']['start']
    if abs(purple-mixed) <= 1:
        raise ValueError('Independent lots must have a physical row gap')
    operations, effects, directions, blocked = [], [], [], []
    names = native.names['SpEffectParam']
    decoration = ['iconId', 'secondaryIconId', 'vfxId', 'spEffectTextId_1', 'spEffectTextId_2']
    neutral_decoration = native.fields('SpEffectParam', 350000, decoration)
    resistance = [f'change{k}ResistPoint' for k in ('Poison','Disease','Blood','Curse','Freeze','Sleep','Madness')]
    attack = [k+'AttackRate' for k in ('physics','magic','fire','thunder','dark')]
    defense = [k+'DamageCutRate' for k in ('slash','blow','thrust','neutral','magic','fire','thunder','dark')]
    # Template and field identities, not a second tuning table. Values come exclusively from ScaleRun,
    # for both slider sides: the boost side writes the same field with a factor on the other side of 1.
    bindings = {
        8: (320500, 'attack', attack),
        9: (310000, 'health', ['maxHpRate']),
        10: (340000, 'damageTaken', defense),
        11: (340740, 'stamina', ['consumeStaminaRate']),
        12: (350000, 'flask', ['changeHpEstusFlaskCorrectRate']),
        13: (8360000, 'ultimate', ['ultimateArtGaugeRate']),
        14: (651, 'heal', ['hpRecoverRate']),
        15: (8500000, 'rune', ['soulRate']),
        16: (8762000, 'statusResist', resistance),
        17: (8766000, 'erosion', ['changeHpRate']),
    }

    def clone(table: str, source: int, target: int, name: str, fields: dict) -> None:
        if source not in native.params[table].rows or target in native.params[table].rows:
            raise ValueError(f'Invalid clone identity: {table}/{source}->{target}')
        for field in fields:
            if field not in native.schemas[table]['fields']:
                raise ValueError(f'Unknown physical field: {table}/{field}')
        operations.append({'type':'cloneMatchingRow','targetParam':table,'sourceParam':table,
            'sourceRowId':source,'sourceFieldMatches':{},'targetRowId':target,'targetRowName':name,
            'insertion':'after-target-id-group','fieldOverrides':fields})

    offset = 0
    for index in range(8, 18):
        option = options[index]
        template, key, fields = bindings[index]
        for layer in option['layers']:
            value, stored, run = layer['layer'], layer['stored'], layer['run']
            if value == 0:
                continue
            overrides = dict(neutral_decoration)
            overrides.update({f:run[key] for f in fields})
            overrides['spCategory'] = category+index-8
            if key == 'heal':
                # Native 651 applies the same change to two independent branches; retain only non-flask healing.
                overrides['changeHpEstusFlaskCorrectRate'] = 1
            if key == 'erosion':
                # The local event owns the one-second cadence and combat/HP gates; no persistent damaging effect.
                overrides.update(changeHpRate=1.0,changeHpPoint=0,effectEndurance=0.0,
                                 motionInterval=0.0,conditionHpRate=5.0)
            if key == 'attack':
                overrides['conditionHpRate'] = -1.0
            row_id = first+offset
            clone('SpEffectParam',template,row_id,f'[AbyssTwoWay] {option["name"]} / {value:+d}',overrides)
            # layer = the stored six-bit code (value + boostCap) that the event matches exactly.
            effects.append({'optionIndex':index,'layer':stored,'value':value,'id':row_id,'category':category+index-8,
                'eventId':event+offset,'firstNetworkFlag':option['networkFirstFlag'],
                'templateId':template,'kind':'erosion' if key=='erosion' else 'continuous'})
            offset += 1
        directions.append({'optionIndex':index,'name':option['name'],'templateId':template,
            'templateName':names[template],'nativeValues':native.fields('SpEffectParam',template,fields),
            'modelField':key,'fields':fields,'separateCategory':category+index-8,
            'values':[option['layers'][0]['layer'],option['layers'][-1]['layer']]})
    reserved_effects = allocations['abyss-twoway-player-effects']
    if offset + 1 != reserved_effects['end'] - first + 1:
        raise ValueError('Two-way player row layout changed; reserve a new block')
    clone('SpEffectParam',311000,first+offset,'[AbyssTwoWay] Tier I / Native item discovery',
          {**neutral_decoration,'spCategory':category+13})
    effects.append({'optionIndex':-1,'layer':1,'id':first+offset,'category':category+13,
        'eventId':event+offset,'localGateFlag':discovery_flag,'templateId':311000,'kind':'discovery'})

    # All four added lots are inert in the on-disk regulation. The run patcher owns enabling/restoring weights.
    def inert_lot(row_id: int, purpose: str) -> None:
        overrides = {'getItemFlagId':0,'cumulateNumFlagId':0,'cumulateNumMax':0}
        for slot in range(1,9):
            suffix = f'{slot:02}'
            item = {2:4200100,3:4200200,4:4200600}.get(slot,0)
            overrides.update({
                'lotItemId'+suffix:item,'lotItemCategory'+suffix:7 if item else 0,
                'lotItemBasePoint'+suffix:10000 if slot==1 else 0,
                'lotItemNum'+suffix:1 if item else 0,'enableLuck'+suffix:0,
                'cumulateLotPoint'+suffix:0,'cumulateReset'+suffix:0,'getItemFlagId'+suffix:0,
                'lotActionButtonTypeA_'+suffix:0,'lotActionButtonTypeB_'+suffix:0})
        clone('ItemLotParam_enemy',6110012,row_id,'[Abyss2A] '+purpose+' / INERT',overrides)
    for row_id, purpose in [(purple,'Personal purple'),(mixed,'Personal level-up 96/3/1'),
                           (20000001,'Red small extra 3%'),(20000011,'Red large extra 3%')]:
        inert_lot(row_id,purpose)
    lots = {'purple':purple,'levelUp':mixed,'dayEnd':6110012,'redSmall':20000001,'redLarge':20000011,
            'weights':{'inert':[10000,0,0,0],'purple':[0,0,1000,0],
                       'levelUp':[0,960,30,10],'redExtra':[9700,288,9,3]},
            'independentEntryGapAbsentIds':[purple+1,mixed+1],
            'unusedReservedLot':purple+1}

    # Native candidate counts and nightly continuation mappings are derived once, never selected at runtime.
    mt = 'ChaosMatchingMutationEnemyTableParam'
    candidates = Counter(native.value(mt,row,'categoryId') for row in native.params[mt].rows)
    mutations = []
    ct = 'ChaosMatchingMutationCategoryParam'
    for row in native.params[ct].rows:
        category_id = native.value(ct,row,'categoryId')
        mutations.append({'id':row,'categoryId':category_id,'candidateCount':candidates[category_id],
            'baseCounts':[native.value(ct,row,f'depth{d}Count') for d in range(1,6)]})
    lt = 'LotResultPlayAreaParam'
    mappings, positive = [], []
    for night in (1,2):
        samples = []
        for row in native.params[lt].rows:
            extra = native.value(lt,row,f'extraBossId{night}')
            if extra > 0:
                samples.append({'sourceRow':row,'night':night,
                    'boss':native.value(lt,row,f'bossId{night}'),
                    'extra':extra,'modifier':native.value(lt,row,f'extraBossModifier{night}')})
        if not samples:
            raise ValueError('Night has no native continuation sample')
        positive.extend(samples)
        for row in native.params[lt].rows:
            if native.value(lt,row,f'extraBossId{night}') != -1:
                continue
            boss = native.value(lt,row,f'bossId{night}')
            exact = [s for s in samples if s['boss']==boss]
            source = exact or samples
            frequencies = Counter((s['extra'],s['modifier']) for s in source)
            choice = sorted(frequencies, key=lambda value:(-frequencies[value], value))[0]
            witness = min(s['sourceRow'] for s in source if (s['extra'],s['modifier'])==choice)
            mappings.append({'id':row,'night':night,'boss':boss,'extraBoss':choice[0],
                             'extraModifier':choice[1],'sourceRow':witness,
                             'rule':'same-night-and-main-boss' if exact else 'same-night-most-frequent'})

    config = {'schemaVersion':2,'conflictPolicy':'error','expectedInputSha256':native.manifest['regulationSha256'],
              'operations':operations}
    save_json(work/'param-apply.json',config)
    save_json(work/'phase2a-ids.json',{'schemaVersion':1,'effects':effects,'lots':lots,
        'discoveryFlag':discovery_flag,'combatMarker':12536009,'blocked':blocked})
    save_json(work/'mutation-caps.json',{'status':'PASS','rows':mutations,'sourceTable':mt,
        'candidateCounts':dict(sorted(candidates.items()))})
    save_json(work/'extra-boss-map.json',{'status':'PASS','nativeSampleSlots':len(positive),
        'nativeSampleRows':len(set(s['sourceRow'] for s in positive)),'samples':positive,'mappings':mappings,
        'playAreaRowsUnchanged':len(native.params['PlayAreaCreateParam'].rows)})
    save_json(work/'field-directions.json',{'status':'PARTIAL_BLOCKED' if blocked else 'PASS',
        'bindings':directions,'blocked':blocked,'modelSha256':sha256(work/'run-model.json'),
        'nativeSpEffectSha256':sha256(work/'raw-base/SpEffectParam.param')})
    save_json(work/'generation-report.json',{'status':'PARTIAL_BLOCKED' if blocked else 'PASS',
        'generatedEffects':len(effects),'generatedLots':4,'operations':len(operations),
        'blockedOptions':blocked,'modelSha256':sha256(work/'run-model.json'),
        'baseSha256':native.manifest['regulationSha256'],'regulationWritten':False})
    lines = ['# 双向滑条：玩家效果字段方向','',
      '所有倍率由编译后的 ScaleRun 导出；此处只记录原生字段映射。实际游戏效果仍需用户实测。',
      '每项效果使用独立 spCategory，同项所有取值（增强端与削弱端）共用一类；事件按该项 6 位存储值（取值 + 增强上限）精确匹配，同一时刻只有一行生效。','']
    for row in directions:
        lines.append(f'- {row["name"]}：模板 {row["templateId"]}（{row["templateName"]}）；字段 {", ".join(row["fields"])}；模型 {row["modelField"]}；分类 {row["separateCategory"]}。')
    lines += ['', '发现力：完整继承 311000 的 itemDropRate=0.4，不擅自改写成 1.4。',
      '治疗量：651 的 hpRecoverRate 按模型缩放，changeHpEstusFlaskCorrectRate 重置为原生中性值 1，因此不重复削减圣杯瓶。',
      '攻击增益：使用玩家 physics/magic/fire/thunder/darkAttackRate；取消原模板 conditionHpRate=100 的满血条件。',
      '受到伤害：使用原生八种 DamageCutRate，不使用敌人的 DiffenceRate。',
      '侵蚀：继承 8766000 的正值扣血方向。changeHpRate=1、changeHpPoint=0、瞬时效果；事件负责一秒节奏及战斗门控。conditionHpRate 使用原生百分数单位 5，非 0.05；5% 停止点须实测，不能把离线行值当作运行实证。',
      '精力：增强端为精力消耗减少（consumeStaminaRate 小于 1）；精力回复速度只有整数加值，不做百分比。']
    (work/'field-direction.md').write_text('\n'.join(lines)+'\n',encoding='utf-8')
    print(f'GENERATED effects={len(effects)} lots=4 operations={len(operations)} blocked={len(blocked)}')

def build_successor(stage, native, model, model_path, old, prior, original_ops, base_common,
                    existing, bindings, row_block, event_block):
    import copy
    operations, effects, changed, appended = [], [], [], []
    next_row, next_event = row_block['start'], event_block['start']
    for index in range(8, 18):
        binding = bindings[index]
        option = model['options'][index]
        field_names = binding['fields']
        model_key = binding['modelField']
        for layer in option['layers']:
            value = layer['layer']
            if value == 0:
                continue
            old_effect = existing.get((index, value))
            if old_effect:
                effect = copy.deepcopy(old_effect)
                template_op = original_ops[effect['id']]
            else:
                effect = copy.deepcopy(next(row for row in prior['effects'] if row['optionIndex'] == index))
                effect.update(value=value, layer=layer['stored'], id=next_row, eventId=next_event)
                template_op = original_ops[next(row['id'] for row in prior['effects'] if row['optionIndex'] == index)]
                next_row += 1
                next_event += 1
                appended.append(effect['id'])
            assert effect['layer'] == layer['stored'] and effect['category'] == binding['separateCategory']
            assert effect['firstNetworkFlag'] == option['networkFirstFlag']
            overrides = dict(template_op['fieldOverrides'])
            overrides.update({field: layer['run'][model_key] for field in field_names})
            operation = copy.deepcopy(template_op)
            operation['targetRowId'] = effect['id']
            operation['targetRowName'] = template_op['targetRowName'] if old_effect else f'[AbyssTwoWay] {option["name"]} / {value:+d}'
            operation['fieldOverrides'] = overrides
            assert operation['sourceRowId'] == binding['templateId']
            assert operation['targetRowId'] in native.params['SpEffectParam'].rows if old_effect else operation['targetRowId'] not in native.params['SpEffectParam'].rows
            if old_effect:
                for field, expected in template_op['fieldOverrides'].items():
                    actual = native.value('SpEffectParam', effect['id'], field)
                    assert abs(actual - expected) < 0.00001, (stage, effect['id'], field, actual, expected)
                differs = any(abs(native.value('SpEffectParam', effect['id'], field) - overrides[field]) > 0.00001 for field in field_names)
                if differs:
                    operations.append({'type': 'removeRow', 'targetParam': 'SpEffectParam',
                                       'rowId': effect['id'], 'expectedFields': {'spCategory': effect['category']}})
                    operations.append(operation)
                    changed.append(effect['id'])
            else:
                operations.append(operation)
            effects.append(effect)
    assert len(effects) == 181 and len(appended) == 49
    assert next_row == row_block['end'] + 1 and next_event == event_block['end'] + 1
    discovery = next(row for row in prior['effects'] if row['optionIndex'] == -1)
    assert discovery['id'] in native.params['SpEffectParam'].rows
    effects.append(discovery)
    save_json(stage / 'phase2a-ids.json', {'schemaVersion': 1, 'effects': effects,
              'lots': prior['lots'], 'discoveryFlag': prior['discoveryFlag'],
              'combatMarker': prior['combatMarker'], 'blocked': []})
    save_json(stage / 'param-apply.json', {'schemaVersion': 2, 'conflictPolicy': 'error',
              'expectedInputSha256': native.manifest['regulationSha256'], 'operations': operations})
    old_event = read_json(old / 'event-config.json')
    assert base_common.is_file(), base_common
    assert old_event['versionFlag'] == model['versionFlag']
    assert old_event['hubFlag'] == model['hubFlag']
    assert old_event['networkFlags'][0] == model['modeFlag']
    old_event.update(commonPath=str(base_common), commonSha256=sha256(base_common),
                     effects=effects, blocked=[], inputModelSha256=sha256(model_path))
    save_json(stage / 'event-config.json', old_event)
    save_json(stage / 'generation-report.json', {'status': 'PASS', 'modelSha256': sha256(model_path),
              'baseSha256': native.manifest['regulationSha256'], 'baseCommonSha256': sha256(base_common),
              'effects': len(effects), 'changedExistingRows': changed,
              'appendedRows': appended, 'appendedEvents': list(range(event_block['start'], event_block['end'] + 1)),
              'operations': len(operations), 'regulationWritten': False, 'eventWritten': False})

def successor(work: Path) -> None:
    old = work / 'previous'
    model_path = work.parent / 'values' / 'run-model-v11r7.json'
    model = read_json(model_path)
    assert model['schemaVersion'] == 2 and model['optionCount'] == 18
    assert model['payloadBits'] == 109 and model['reservedBits'] == 157
    prior = read_json(old / 'phase2a-ids.json')
    prior_config = read_json(old / 'param-apply.json')
    bindings = {row['optionIndex']: row for row in read_json(old / 'field-directions.json')['bindings']}
    original_ops = {op['targetRowId']: op for op in prior_config['operations'] if op['targetParam'] == 'SpEffectParam'}
    existing = {(row['optionIndex'], row.get('value')): row for row in prior['effects'] if row['optionIndex'] >= 0}
    report = read_json(work / 'reservation-report.json')
    assert report['status'] == 'PASS' and report['committed']
    reservations = {entry['requestId']: entry['reservation'] for entry in report['results']}
    row_block = reservations['abyss-v11r7-final-player-effects']
    event_block = reservations['abyss-v11r7-final-local-events']
    assert row_block['state'] == event_block['state'] == 'RESERVED'
    assert (row_block['start'], row_block['end']) == (12540167, 12540215)
    assert (event_block['start'], event_block['end']) == (96000181, 96000229)
    frozen = {label: work / label / 'input' for label in ('A', 'B')}
    for label in ('A', 'B'):
        stage = work / label
        native = Inputs(stage / 'raw-base')
        expected = read_json(stage / 'input.json')['regulationSha256'].lower()
        assert native.manifest['regulationSha256'].lower() == expected
        assert sha256(frozen[label] / 'regulation.bin').lower() == expected
        build_successor(stage, native, model, model_path, old, prior, original_ops,
                        frozen[label] / 'event' / 'common.emevd.dcx',
                        existing, bindings, row_block, event_block)

if __name__ == '__main__':
    main()
