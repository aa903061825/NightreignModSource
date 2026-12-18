"""Opt-in native spell constructor and reachable damage contract.

The caller selects the native positional rows to preserve. This proves their
PARAM identity and a live damage path, not runtime collision or world position.
No placement policy is imposed on spells without a profile.
"""
import hashlib
import math
import re
from pathlib import Path


def validate(profile):
    fields = {'schema', 'source', 'casts', 'preserveRows', 'bulletMap', 'attackMap'}
    if isinstance(profile, dict) and 'castLimits' in profile:
        fields.add('castLimits')
    if not isinstance(profile, dict) or set(profile) != fields:
        raise ValueError('Invalid spell-emission profile fields')
    if profile['schema'] != 'EldenNR.SpellEmissionProfile.v1':
        raise ValueError('Unknown spell-emission profile schema')
    source = profile['source']
    if (not isinstance(source, dict) or set(source) != {'regulationPath', 'sha256'}
            or not isinstance(source['regulationPath'], str)
            or not Path(source['regulationPath']).is_absolute()
            or not isinstance(source['sha256'], str)
            or not re.fullmatch('[0-9a-f]{64}', source['sha256'])):
        raise ValueError('Absolute native regulation path and SHA256 required')
    for name in ('bulletMap', 'attackMap'):
        mapping = profile[name]
        if (not isinstance(mapping, dict)
                or any(not isinstance(k, str) or not re.fullmatch('[1-9][0-9]*', k)
                       or type(v) is not int or v <= 0 for k, v in mapping.items())
                or len(set(mapping.values())) != len(mapping)):
            raise ValueError('Invalid or ambiguous typed mapping: ' + name)
    for name in ('casts', 'preserveRows'):
        if not isinstance(profile[name], list) or not profile[name]:
            raise ValueError('Nonempty selectors required: ' + name)
    casts = set()
    for cast in profile['casts']:
        if not isinstance(cast, dict) or set(cast) != {
                'magicId', 'refIndex', 'sourceBulletId', 'targetBulletId', 'damagingBullets'}:
            raise ValueError('Invalid cast selector')
        for key in ('magicId', 'sourceBulletId', 'targetBulletId', 'refIndex'):
            if type(cast[key]) is not int or cast[key] <= 0:
                raise ValueError('Positive integer cast selector required')
        identity = (cast['magicId'], cast['refIndex'])
        if cast['refIndex'] > 10 or identity in casts:
            raise ValueError('Invalid or duplicate Magic reference selector')
        casts.add(identity)
        damage = cast['damagingBullets']
        if (not isinstance(damage, list) or not damage
                or any(type(v) is not int or v <= 0 for v in damage)
                or len(set(damage)) != len(damage)):
            raise ValueError('Unique positive damage bullet selectors required')
        if profile['bulletMap'].get(str(cast['sourceBulletId'])) != cast['targetBulletId']:
            raise ValueError('Cast constructor is absent from typed mapping')
    rows = set()
    for row in profile['preserveRows']:
        if not isinstance(row, dict) or set(row) != {'sourceId', 'targetId', 'fields'}:
            raise ValueError('Invalid preserved row selector')
        if any(type(row[k]) is not int or row[k] <= 0 for k in ('sourceId', 'targetId')):
            raise ValueError('Positive preserved row selectors required')
        if (row['targetId'] in rows
                or profile['bulletMap'].get(str(row['sourceId'])) != row['targetId']):
            raise ValueError('Duplicate or unmapped preserved row')
        rows.add(row['targetId'])
        fields = row['fields']
        if (not isinstance(fields, list) or not fields
                or any(not isinstance(f, str) or not f for f in fields)
                or len(set(fields)) != len(fields)):
            raise ValueError('Unique preserved fields required')
    if 'castLimits' in profile:
        limits = profile['castLimits']
        if not isinstance(limits, list) or not limits:
            raise ValueError('Nonempty cast-limit selectors required')
        seen = set()
        for limit in limits:
            if not isinstance(limit, dict) or set(limit) != {'limitId', 'maximumCasts', 'emitters'}:
                raise ValueError('Invalid cast-limit selector')
            if any(type(limit[k]) is not int or limit[k] <= 0 for k in ('limitId', 'maximumCasts')):
                raise ValueError('Positive cast limit required')
            if limit['limitId'] > 255 or limit['limitId'] in seen:
                raise ValueError('Invalid or duplicate byte limit group')
            seen.add(limit['limitId'])
            emitters = limit['emitters']
            if not isinstance(emitters, list) or not emitters:
                raise ValueError('Persistent emitter selectors required')
            ids, counts = set(), set()
            for emitter in emitters:
                if not isinstance(emitter, dict) or set(emitter) != {'id', 'countProducerId', 'countPerCast'}:
                    raise ValueError('Invalid persistent emitter selector')
                if any(type(emitter[k]) is not int or emitter[k] <= 0 for k in emitter):
                    raise ValueError('Positive persistent emitter values required')
                if emitter['id'] in ids:
                    raise ValueError('Duplicate persistent emitter')
                ids.add(emitter['id'])
                counts.add(emitter['countPerCast'])
            if len(counts) != 1 or limit['maximumCasts'] * next(iter(counts)) > 255:
                raise ValueError('Shared cast group requires equal bounded per-cast emitter counts')
    return source


def check(candidate, report, nodes, profile, source_reader):
    try:
        source = validate(profile)
        path = Path(source['regulationPath'])
        if hashlib.sha256(path.read_bytes()).hexdigest() != source['sha256']:
            raise ValueError('Native constructor source hash mismatch')
        native = source_reader('nr', path)
        native.fetch({'Magic': {c['magicId'] for c in profile['casts']},
                      'Bullet': {r['sourceId'] for r in profile['preserveRows']}})
        for cast in profile['casts']:
            row = native.get('Magic', cast['magicId'])
            n = cast['refIndex']
            if (row is None or row['cells'].get(f'refCategory{n}') != 1
                    or row['cells'].get(f'refId{n}') != cast['sourceBulletId']):
                raise ValueError('Declared source constructor does not match native Magic')
        for row in profile['preserveRows']:
            original = native.get('Bullet', row['sourceId'])
            if original is None or any(f not in original['cells'] for f in row['fields']):
                raise ValueError('Preserved source row or field missing')
    except (ValueError, KeyError, TypeError, OSError) as error:
        report.add('FAIL', 'spell-emission-profile', '-', str(error))
        return

    for row in profile['preserveRows']:
        key = ('Bullet', row['targetId'])
        actual = candidate.get(*key)
        if key not in nodes or actual is None:
            report.add('FAIL', 'spell-emission-scope', str(key),
                       '声明的位置载体不在本次实际闭包内')
            continue
        original = native.get('Bullet', row['sourceId'])['cells']
        for field in row['fields']:
            expected = original[field]
            mapping = (profile['bulletMap'] if field in ('HitBulletID', 'intervalCreateBulletId')
                       else profile['attackMap'] if field == 'atkId_Bullet' else {})
            expected = mapping.get(str(expected), expected)
            value = actual['cells'].get(field)
            same = value == expected
            if type(value) in (int, float) and type(expected) in (int, float):
                same = math.isfinite(value) and math.isclose(value, expected, rel_tol=1e-6, abs_tol=1e-6)
            if not same:
                report.add('FAIL', 'spell-emission-native', f"Bullet:{row['targetId']}.{field}",
                           '原生位置构造载体发生变化', expected=expected, value=value)

    for cast in profile['casts']:
        key = ('Magic', cast['magicId'])
        magic = candidate.get(*key)
        n = cast['refIndex']
        if (key not in nodes or magic is None
                or magic['cells'].get(f'refCategory{n}') != 1
                or magic['cells'].get(f'refId{n}') != cast['targetBulletId']):
            report.add('FAIL', 'spell-emission-cast', f"Magic:{cast['magicId']}.refId{n}",
                       '施法引用没有接入已声明的原生位置构造链')
            continue
        visited, pending = set(), [cast['targetBulletId']]
        while pending:
            bullet_id = pending.pop()
            if bullet_id in visited:
                continue
            visited.add(bullet_id)
            row = candidate.get('Bullet', bullet_id)
            if row is None or ('Bullet', bullet_id) not in nodes:
                continue
            cells = row['cells']
            for field in ('HitBulletID', 'intervalCreateBulletId'):
                child = cells.get(field, -1)
                if type(child) is int and child > 0:
                    pending.append(child)
        for bullet_id in cast['damagingBullets']:
            row = candidate.get('Bullet', bullet_id)
            attack = None
            if row is not None:
                attack_id = row['cells'].get('atkId_Bullet', -1)
                if type(attack_id) is int and attack_id > 0:
                    candidate.fetch({'AtkParam_Pc': {attack_id}})
                    attack = candidate.get('AtkParam_Pc', attack_id)
            if (bullet_id not in visited or ('Bullet', bullet_id) not in nodes or row is None
                    or attack is None
                    or not any(type(attack['cells'].get(f)) in (int, float)
                               and math.isfinite(attack['cells'][f]) and attack['cells'][f] > 0
                               for f in ('atkPhys', 'atkMag', 'atkFire', 'atkThun', 'atkDark'))
                    or not any(type(row['cells'].get(f)) in (int, float)
                               and math.isfinite(row['cells'][f]) and row['cells'][f] > 0
                               for f in ('life', 'lifeRandomRange'))
                    or type(row['cells'].get('hitRadius')) not in (int, float)
                    or not math.isfinite(row['cells']['hitRadius']) or row['cells']['hitRadius'] <= 0):
                report.add('FAIL', 'spell-emission-damage', f'Bullet:{bullet_id}',
                           '施法链缺少可达、存活且具有实际伤害与判定半径的弹体')

    for limit in profile.get('castLimits', []):
        limit_id = limit['limitId']
        candidate.fetch({'BulletCreateLimitParam': {limit_id}})
        row = candidate.get('BulletCreateLimitParam', limit_id)
        expected = limit['maximumCasts'] * limit['emitters'][0]['countPerCast']
        if (('BulletCreateLimitParam', limit_id) not in nodes or row is None
                or row['cells'].get('limitNum_byGroup') != expected
                or row['cells'].get('isLimitEachOwner') != 1):
            report.add('FAIL', 'spell-emission-limit', f'BulletCreateLimitParam:{limit_id}',
                       '每名施法者的持续落雨载体上限与声明的施法次数不一致', expected=expected)
        expected_emitters = {e['id'] for e in limit['emitters']}
        for emitter in limit['emitters']:
            carrier = candidate.get('Bullet', emitter['id'])
            producer = candidate.get('Bullet', emitter['countProducerId'])
            cells = carrier['cells'] if carrier else {}
            count_cells = producer['cells'] if producer else {}
            # The selected counter must cover persistent periodic emitters, not
            # the short-lived fan-out row that disappears before the rain ends.
            if (('Bullet', emitter['id']) not in nodes or ('Bullet', emitter['countProducerId']) not in nodes
                    or cells.get('createLimitGroupId') != limit_id
                    or type(cells.get('life')) not in (int, float)
                    or not math.isfinite(cells['life']) or cells['life'] <= 0
                    or type(cells.get('intervalCreateBulletId')) is not int
                    or cells['intervalCreateBulletId'] <= 0
                    or type(cells.get('intervalCreateTimeMax')) not in (int, float)
                    or not math.isfinite(cells['intervalCreateTimeMax']) or cells['intervalCreateTimeMax'] <= 0
                    or cells.get('numShoot') != 1
                    or count_cells.get('numShoot') != emitter['countPerCast']):
                report.add('FAIL', 'spell-emission-limit', f"Bullet:{emitter['id']}",
                           '数量限制未覆盖实际持续落雨载体，或每次生成数量不符')
        actual_emitters = {row_id for table, row_id in nodes if table == 'Bullet'
                           and candidate.get(table, row_id) is not None
                           and candidate.get(table, row_id)['cells'].get('createLimitGroupId') == limit_id}
        if actual_emitters != expected_emitters:
            report.add('FAIL', 'spell-emission-limit', f'BulletCreateLimitParam:{limit_id}',
                       '同一限制组混入了短暂构造弹体或遗漏持续落雨载体',
                       expected=sorted(expected_emitters), actual=sorted(actual_emitters))
