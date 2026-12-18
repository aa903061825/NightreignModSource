"""Opt-in contract for arrows intended to pass actors and hit the terrain.

This checks explicit PARAM semantics, not terrain distance, renderer visibility
or audibility. Normal arrows are unaffected when no profile is supplied.
"""
import math
import hashlib
from pathlib import Path


def check(candidate, report, nodes, profile, source_reader=None):
    separate_visual = isinstance(profile, dict) and profile.get('schema') == 'EldenNR.GroundImpactProfile.v2'
    allowed = {'schema', 'minimumArrowLife', 'maximumImpactLife', 'arrows'}
    if isinstance(profile, dict):
        allowed |= {'terrainCollisionOnly', 'nativeTriggerSource', 'waveContract'} & set(profile)
    if separate_visual:
        allowed |= {'minimumVisualLife', 'intervalBranches'}
        if 'visualSource' in profile:
            allowed.add('visualSource')
    try:
        if not isinstance(profile, dict) or set(profile) != allowed:
            raise ValueError('Invalid ground-impact profile fields')
        if profile['schema'] not in ('EldenNR.GroundImpactProfile.v1', 'EldenNR.GroundImpactProfile.v2'):
            raise ValueError('Unknown ground-impact profile schema')
        for field in ('minimumArrowLife', 'maximumImpactLife') + (('minimumVisualLife',) if separate_visual else ()):
            v = profile[field]
            if isinstance(v, bool) or not isinstance(v, (float, int)) or not math.isfinite(v) or v <= 0:
                raise ValueError('Positive finite lifetime bound required: ' + field)
        arrows = profile['arrows']
        if 'terrainCollisionOnly' in profile and profile['terrainCollisionOnly'] is not True:
            raise ValueError('terrainCollisionOnly must explicitly be true')
        if profile.get('terrainCollisionOnly') and 'nativeTriggerSource' not in profile:
            raise ValueError('Ground trigger declaration requires actual native constructor source; enum labels alone are insufficient')
        if 'nativeTriggerSource' in profile:
            source = profile['nativeTriggerSource']
            fields = {'regulationPath', 'sha256', 'arrowBulletId', 'impactParentBulletId', 'impactBulletId'}
            if not isinstance(source, dict) or set(source) != fields:
                raise ValueError('Invalid native trigger source fields')
            if any(type(source[k]) is not int or source[k] <= 0 for k in fields - {'regulationPath', 'sha256'}):
                raise ValueError('Positive native trigger selectors required')
            if not isinstance(source['regulationPath'], str) or not isinstance(source['sha256'], str) or len(source['sha256']) != 64:
                raise ValueError('Native trigger regulation path and SHA256 required')
        if 'waveContract' in profile:
            from ground_wave_checks import validate
            validate(profile['waveContract'])
        if not isinstance(arrows, list) or not arrows:
            raise ValueError('Nonempty arrow selectors required')
        seen = set()
        for entry in arrows:
            entry_fields = {'id', 'impactId', 'flightSfxId', 'hitSfxId', 'terminalImpact'}
            if separate_visual:
                entry_fields |= {'visualId', 'visualSfxId'}
            if not isinstance(entry, dict) or set(entry) != entry_fields:
                raise ValueError('Invalid arrow selector fields')
            keys = ('id', 'impactId', 'flightSfxId') + (('visualId', 'visualSfxId') if separate_visual else ('hitSfxId',))
            for k in keys:
                if type(entry[k]) is not int or entry[k] <= 0:
                    raise ValueError('Positive integer selector required: ' + k)
            if separate_visual and (type(entry['hitSfxId']) is not int or entry['hitSfxId'] != -1):
                raise ValueError('Separate visuals require hitSfxId=-1')
            if type(entry['terminalImpact']) is not bool or entry['id'] in seen:
                raise ValueError('Duplicate arrow or invalid terminalImpact flag')
            seen.add(entry['id'])
        if separate_visual:
            branches = profile['intervalBranches']
            if not isinstance(branches, list) or not branches:
                raise ValueError('Nonempty interval branches required')
            carriers = set()
            for branch in branches:
                if not isinstance(branch, dict) or set(branch) != {'carrierId', 'childId'}:
                    raise ValueError('Invalid interval branch fields')
                if any(type(branch[k]) is not int or branch[k] <= 0 for k in branch):
                    raise ValueError('Positive interval branch selectors required')
                if branch['carrierId'] in carriers:
                    raise ValueError('Duplicate interval carrier')
                carriers.add(branch['carrierId'])
            declared = {(b['carrierId'], b['childId']) for b in branches}
            if any((e['impactId'], e['visualId']) not in declared for e in arrows):
                raise ValueError('Every separate visual requires its explicit interval branch')
            if 'visualSource' in profile:
                source = profile['visualSource']
                if isinstance(source,dict) and source.get('kind')=='TAE':
                    from tae_visual_source import validate_profile
                    validate_profile(source)
                elif not isinstance(source, dict) or set(source) != {'regulationPath', 'sha256', 'producerBulletId', 'fxrId'}:
                    raise ValueError('Invalid native visual source fields')
                elif any(type(source[k]) is not int or source[k] <= 0 for k in ('producerBulletId', 'fxrId')):
                    raise ValueError('Positive native visual selectors required')
                elif not isinstance(source['regulationPath'], str) or not isinstance(source['sha256'], str) or len(source['sha256']) != 64:
                    raise ValueError('Native regulation path and SHA256 required')
    except (ValueError, KeyError, TypeError) as exc:
        report.add('FAIL', 'ground-impact-profile', '-', str(exc))
        return

    if separate_visual and 'visualSource' in profile:
        source = profile['visualSource']
        try:
            if source.get('kind')=='TAE':
                from tae_visual_source import check_source
                check_source(source)
            else:
                actual_hash = hashlib.sha256(Path(source['regulationPath']).read_bytes()).hexdigest()
                if actual_hash != source['sha256'].lower() or source_reader is None:
                    raise ValueError('Native source changed or typed source reader unavailable')
                native = source_reader('nr', source['regulationPath'])
                native.fetch({'Bullet': {source['producerBulletId']}})
                row = native.get('Bullet', source['producerBulletId'])
                if row is None or row['cells'].get('sfxId_Bullet') != source['fxrId']:
                    raise ValueError('Declared full ground visual is not the producer Bullet.sfxId_Bullet; a hit-only layer cannot satisfy this source contract')
        except (ValueError, OSError, KeyError, TypeError) as exc:
            owner=f"TAE:{source['animationId']}" if source.get('kind')=='TAE' else f"Bullet:{source['producerBulletId']}"
            report.add('FAIL', 'ground-visual-source', owner, str(exc))

    def require(cells, row_id, field, expected):
        actual = cells.get(field)
        if actual != expected:
            report.add('FAIL', 'ground-impact-contract', f'Bullet:{row_id}.{field}',
                       f'已声明为地面落箭，{field} 应为 {expected}，实际为 {actual}',
                       value=actual, expected=expected)

    trigger_conditions = None
    if 'nativeTriggerSource' in profile:
        source = profile['nativeTriggerSource']
        try:
            actual_hash = hashlib.sha256(Path(source['regulationPath']).read_bytes()).hexdigest()
            if actual_hash != source['sha256'].lower() or source_reader is None:
                raise ValueError('Native trigger source changed or typed reader unavailable')
            native = source_reader('nr', source['regulationPath'])
            native.fetch({'Bullet':{source['arrowBulletId'],source['impactParentBulletId'],source['impactBulletId']}})
            arrow = native.get('Bullet', source['arrowBulletId'])
            parent = native.get('Bullet', source['impactParentBulletId'])
            impact = native.get('Bullet', source['impactBulletId'])
            if any(x is None for x in (arrow, parent, impact)) or parent['cells'].get('HitBulletID') != source['impactBulletId']:
                raise ValueError('Declared native impact pair is missing or disconnected')
            trigger_conditions = (arrow['cells']['launchConditionType'], impact['cells']['launchConditionType'])
        except (ValueError, OSError, KeyError, TypeError) as exc:
            report.add('FAIL','ground-trigger-source','-',str(exc))

    for e in arrows:
        selected = [('Bullet', e['id']), ('Bullet', e['impactId'])]
        if any(key not in nodes or candidate.get(*key) is None for key in selected):
            report.add('FAIL', 'ground-impact-scope', f"Bullet:{e['id']}",
                       '声明的箭或落地判伤不在本次实际对象闭包内')
            continue
        arrow = candidate.get('Bullet', e['id'])['cells']
        impact = candidate.get('Bullet', e['impactId'])['cells']
        if trigger_conditions is not None:
            # Preserve the real arrow constructor and actual native impact
            # producer independently. Generic enum labels are not runtime
            # proof for a sentinel absent from the native source graph.
            require(arrow, e['id'], 'launchConditionType', trigger_conditions[0])
            require(impact, e['impactId'], 'launchConditionType', trigger_conditions[1])
        for field, expected in dict(isPenetrateChr=1, isPenetrateObj=1,
                isPenetrateMap=0, isAttackSFX=0, isDisableHitSfx_byChrAndObj=1,
                homingAngle=0, HitBulletID=e['impactId'], sfxId_Bullet=e['flightSfxId'],
                sfxId_Hit=e['hitSfxId']).items():
            require(arrow, e['id'], field, expected)
        life = arrow.get('life')
        if not isinstance(life, (int, float)) or not math.isfinite(life) or life + 1e-6 < profile['minimumArrowLife']:
            report.add('FAIL', 'ground-impact-lifetime', f"Bullet:{e['id']}.life",
                       '箭的寿命低于已声明的落地载体寿命下限', value=life, minimum=profile['minimumArrowLife'])
        for field, expected in dict(sfxId_Bullet=-1, isEndlessHit=0, dmgHitRecordLifeTime=0,
                intervalCreateBulletId=e['visualId'] if separate_visual else -1).items():
            require(impact, e['impactId'], field, expected)
        for i in range(5):
            require(impact, e['impactId'], f'spEffectId{i}', 0)
        if e['terminalImpact']:
            require(impact, e['impactId'], 'HitBulletID', -1)
        life = impact.get('life')
        if not isinstance(life, (int, float)) or not math.isfinite(life) or not 0 < life <= profile['maximumImpactLife'] + 1e-6:
            report.add('FAIL', 'ground-impact-duration', f"Bullet:{e['impactId']}.life",
                       '单次落地判伤寿命超出已声明的瞬时窗口', value=life, maximum=profile['maximumImpactLife'])
        if separate_visual:
            key = ('Bullet', e['visualId'])
            visual = candidate.get(*key)
            if key not in nodes or visual is None:
                report.add('FAIL', 'ground-impact-scope', f"Bullet:{e['visualId']}", '独立视觉载体不在实际闭包内')
                continue
            cells = visual['cells']
            for field, expected in dict(atkId_Bullet=-1, sfxId_Bullet=e['visualSfxId'],
                    sfxId_Hit=-1, sfxPostureType=1, HitBulletID=-1, intervalCreateBulletId=-1,
                    initVellocity=0, gravityInRange=0, gravityOutRange=0, FollowType=0,
                    EmittePosType=0, isPenetrateChr=1, isPenetrateObj=1, isPenetrateMap=1,
                    hitRadius=0, isEndlessHit=0, spEffectIDForShooter=-1).items():
                require(cells, e['visualId'], field, expected)
            for i in range(5):
                require(cells, e['visualId'], f'spEffectId{i}', 0)
            life = cells.get('life')
            if not isinstance(life, (int, float)) or not math.isfinite(life) or life + 1e-6 < profile['minimumVisualLife']:
                report.add('FAIL', 'ground-visual-lifetime', f"Bullet:{e['visualId']}.life",
                           '独立视觉载体不能先于声明的特效播放窗口结束', value=life)

    if separate_visual:
        for branch in profile['intervalBranches']:
            key = ('Bullet', branch['carrierId'])
            carrier = candidate.get(*key)
            if key not in nodes or ('Bullet', branch['childId']) not in nodes or carrier is None:
                report.add('FAIL', 'ground-impact-scope', str(key), '周期分支不在实际闭包内')
                continue
            cells = carrier['cells']
            require(cells, key[1], 'intervalCreateBulletId', branch['childId'])
            require(cells, key[1], 'intervalCreateWaitTime', 0)
            values = [cells.get(k) for k in ('life', 'intervalCreateTimeMin', 'intervalCreateTimeMax')]
            if any(not isinstance(v, (int, float)) or not math.isfinite(v) or v <= 0 for v in values):
                valid = False
            else:
                life, low, high = values
                valid = high >= low and high <= life and 2 * low > life
            if not valid:
                report.add('FAIL', 'ground-interval-window', f'Bullet:{key[1]}',
                           '声明的周期分支须有一个完整周期落在载体寿命内，第二个完整周期位于寿命外；不据此推断引擎首帧行为', values=values)
    if 'waveContract' in profile:
        from ground_wave_checks import check as check_waves
        check_waves(candidate, report, nodes, profile['waveContract'])
