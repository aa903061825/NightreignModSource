"""Opt-in native ailment identity, effect-slot and provider preservation gate.

Native lifecycle routing can key on incoming IDs, so an identical private copy
does not satisfy this contract. This checks PARAM wiring, not gameplay.
"""
import hashlib
import math
import re
from pathlib import Path


def validate(profile):
    if (not isinstance(profile, dict) or set(profile) != {
            'schema', 'source', 'states', 'bindings', 'nativeRows', 'expectedRows', 'forbiddenRows'}
            or profile['schema'] != 'EldenNR.NativeAilmentProfile.v1'):
        raise ValueError('Invalid native ailment profile')
    source = profile['source']
    if (not isinstance(source, dict) or set(source) != {'regulationPath', 'sha256'}
            or not isinstance(source['regulationPath'], str)
            or not Path(source['regulationPath']).is_absolute()
            or not isinstance(source['sha256'], str)
            or not re.fullmatch('[0-9a-f]{64}', source['sha256'])):
        raise ValueError('Hash-bound absolute NR source required')
    for name in ('states', 'nativeRows', 'forbiddenRows'):
        values = profile[name]
        if (not isinstance(values, list) or not values
                or any(type(v) is not int or v <= 0 for v in values)
                or len(set(values)) != len(values)):
            raise ValueError('Unique positive selectors required: ' + name)
    if not isinstance(profile['bindings'], list) or not profile['bindings']:
        raise ValueError('Explicit effect bindings required')
    seen = set()
    for binding in profile['bindings']:
        if not isinstance(binding, dict) or set(binding) != {'table', 'rowId', 'field', 'effectId'}:
            raise ValueError('Invalid effect binding')
        if (binding['table'] not in ('Bullet', 'AtkParam_Pc', 'SpEffectParam', 'Magic')
                or type(binding['rowId']) is not int or binding['rowId'] <= 0
                or type(binding['effectId']) is not int or binding['effectId'] <= 0
                or not isinstance(binding['field'], str) or not binding['field']):
            raise ValueError('Invalid typed effect binding')
        key = (binding['table'], binding['rowId'], binding['field'])
        if key in seen:
            raise ValueError('Duplicate effect binding')
        seen.add(key)
        if binding['effectId'] not in profile['nativeRows']:
            raise ValueError('Effect binding must select a preserved native provider')
    if not isinstance(profile['expectedRows'], list) or not profile['expectedRows']:
        raise ValueError('Expected condition/bonus rows required')
    seen = set()
    for row in profile['expectedRows']:
        if (not isinstance(row, dict) or set(row) != {'id', 'fields'}
                or type(row['id']) is not int or row['id'] <= 0 or row['id'] in seen
                or not isinstance(row['fields'], dict) or not row['fields']
                or any(not isinstance(k, str) or not k or type(v) not in (int, float)
                       or not math.isfinite(v) for k, v in row['fields'].items())):
            raise ValueError('Invalid expected condition/bonus row')
        seen.add(row['id'])
    return source


def check(candidate, report, nodes, profile, source_reader):
    try:
        source = validate(profile)
        path = Path(source['regulationPath'])
        if hashlib.sha256(path.read_bytes()).hexdigest() != source['sha256']:
            raise ValueError('Native ailment source hash mismatch')
        native = source_reader('nr', path)
        status_ids = {i for t, i in nodes if t == 'SpEffectParam'}
        native.fetch({'SpEffectParam': status_ids | set(profile['nativeRows'])})
        candidate.fetch({'SpEffectParam': set(profile['nativeRows'])})
        if any(native.get('SpEffectParam', i) is None for i in profile['nativeRows']):
            raise ValueError('Selected native provider missing from pinned source')
    except (ValueError, TypeError, KeyError, OSError) as exc:
        report.add('FAIL', 'native-ailment-profile', '-', str(exc))
        return

    for binding in profile['bindings']:
        key = (binding['table'], binding['rowId'])
        row = candidate.get(*key)
        value = row['cells'].get(binding['field']) if row else None
        if key not in nodes or type(value) is not int or value != binding['effectId']:
            report.add('FAIL', 'native-ailment-binding',
                       f"{key[0]}:{key[1]}.{binding['field']}",
                       '异常消费者没有保留指定的 NR 原生身份／命中槽',
                       expected=binding['effectId'], value=value)

    for i in profile['nativeRows']:
        row = candidate.get('SpEffectParam', i)
        if row is None or row['cells'] != native.get('SpEffectParam', i)['cells']:
            report.add('FAIL', 'native-ailment-provider', f'SpEffectParam:{i}',
                       '原生异常入口、后继、图标／文本或 DOT 定义被改写')

    for i in status_ids:
        row = candidate.get('SpEffectParam', i)
        if row and row['cells'].get('stateInfo') in profile['states']:
            source_row = native.get('SpEffectParam', i)
            if source_row is None or row['cells'] != source_row['cells']:
                report.add('FAIL', 'native-ailment-owner', f'SpEffectParam:{i}',
                           '实际异常闭包使用了私有副本或改写过的异常 Owner，不能替代原生路由身份')

    for i in profile['forbiddenRows']:
        if ('SpEffectParam', i) in nodes:
            report.add('FAIL', 'native-ailment-retired', f'SpEffectParam:{i}',
                       '应退出的旧异常副本仍被实际施法引用')

    for expected in profile['expectedRows']:
        key = ('SpEffectParam', expected['id'])
        row = candidate.get(*key)
        if key not in nodes or row is None:
            report.add('FAIL', 'native-ailment-condition', f'SpEffectParam:{key[1]}',
                       '指定的条件／额外伤害消费者缺失')
            continue
        for field, value in expected['fields'].items():
            actual = row['cells'].get(field)
            if (type(actual) not in (int, float) or not math.isfinite(actual)
                    or not math.isclose(actual, value, rel_tol=1e-6, abs_tol=1e-6)):
                report.add('FAIL', 'native-ailment-condition', f'SpEffectParam:{key[1]}.{field}',
                           '原生状态条件／独立额外伤害合同不符', expected=value, value=actual)
