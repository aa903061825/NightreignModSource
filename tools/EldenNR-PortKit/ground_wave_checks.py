"""Explicit wave cardinality/radius/attack contract; no engine timing claim."""
import math

FIELDS = {'receiverId', 'mainArrowId', 'sideArrowId', 'arrowCount', 'impactIds',
          'attackId', 'radius', 'damageCorrection', 'statusCorrection',
          'pullKnockback', 'pullSpEffectId'}
AUDIO_FIELDS = {'mainVisualId', 'sideVisualId', 'mainGroundSfxId',
                'silentGroundSfxId', 'mainFlightSfxId', 'silentFlightSfxId'}

def validate(waves):
    if not isinstance(waves, list) or not waves:
        raise ValueError('Nonempty waveContract required')
    seen = set()
    for w in waves:
        if not isinstance(w, dict) or set(w) not in (FIELDS, FIELDS | {'audioRoute'}):
            raise ValueError('Invalid waveContract fields')
        for k in ('receiverId', 'mainArrowId', 'attackId', 'arrowCount', 'pullSpEffectId'):
            if type(w[k]) is not int or w[k] <= 0:
                raise ValueError('Positive wave selector/count required: ' + k)
        if w['receiverId'] in seen:
            raise ValueError('Duplicate receiver')
        seen.add(w['receiverId'])
        if type(w['sideArrowId']) is not int or (w['arrowCount'] == 1 and w['sideArrowId'] != -1) or (w['arrowCount'] > 1 and w['sideArrowId'] <= 0):
            raise ValueError('sideArrowId must match one main plus optional side arrows')
        if not isinstance(w['impactIds'], list) or len(w['impactIds']) != (1 if w['arrowCount'] == 1 else 2) or any(type(i) is not int or i <= 0 for i in w['impactIds']):
            raise ValueError('Main and enabled side impact selectors required')
        for k in ('radius', 'damageCorrection', 'statusCorrection', 'pullKnockback'):
            if type(w[k]) not in (int, float) or not math.isfinite(w[k]):
                raise ValueError('Finite wave scalar required: ' + k)
        if w['radius'] <= 0 or w['pullKnockback'] >= 0:
            raise ValueError('Positive radius and inward negative knockback required')
        if 'audioRoute' in w:
            audio = w['audioRoute']
            if not isinstance(audio, dict) or set(audio) != AUDIO_FIELDS:
                raise ValueError('Invalid wave audioRoute fields')
            if any(type(audio[k]) is not int or audio[k] <= 0 for k in AUDIO_FIELDS - {'sideVisualId'}):
                raise ValueError('Positive audio route selectors required')
            if type(audio['sideVisualId']) is not int or (w['arrowCount'] == 1 and audio['sideVisualId'] != -1) or (w['arrowCount'] > 1 and audio['sideVisualId'] <= 0):
                raise ValueError('Side audio visual must match enabled side arrows')
            if audio['mainVisualId'] == audio['sideVisualId'] or audio['mainGroundSfxId'] == audio['silentGroundSfxId'] or audio['mainFlightSfxId'] == audio['silentFlightSfxId']:
                raise ValueError('Main audible and side silent routes must be distinct')

def check(candidate, report, nodes, waves):
    def require(param, id, expected):
        key = (param, id)
        row = candidate.get(*key)
        if key not in nodes or row is None:
            report.add('FAIL', 'ground-wave-scope', f'{param}:{id}', '声明的阶段消费者不在实际闭包内')
            return
        for field, value in expected.items():
            actual = row['cells'].get(field)
            equal = actual == value or (type(actual) in (int, float) and type(value) in (int, float) and abs(actual-value) < 1e-5)
            if not equal:
                report.add('FAIL', 'ground-wave-contract', f'{param}:{id}.{field}', '阶段参数与声明的弹数、范围、攻击效果或声音路由不符', value=actual, expected=value)
    for w in waves:
        require('Bullet', w['receiverId'], {'HitBulletID':w['mainArrowId'], 'intervalCreateBulletId':w['sideArrowId']})
        require('Bullet', w['mainArrowId'], {'numShoot':1})
        if w['arrowCount'] > 1:
            require('Bullet', w['sideArrowId'], {'numShoot':w['arrowCount']-1})
        for id in w['impactIds']:
            require('Bullet', id, {'atkId_Bullet':w['attackId'], 'hitRadius':w['radius'], 'hitRadiusMax':w['radius'], 'spreadTime':0})
        expected={f'atk{t}Correction':w['damageCorrection'] for t in ('Phys','Mag','Fire','Thun','Dark')}
        expected.update(statusAilmentAtkPowerCorrectRate=w['statusCorrection'], knockbackDist=w['pullKnockback'], spEffectId1=w['pullSpEffectId'], isArrowAtk=0)
        require('AtkParam_Pc', w['attackId'], expected)
        if 'audioRoute' in w:
            a = w['audioRoute']
            require('Bullet', w['mainArrowId'], {'sfxId_Bullet': a['mainFlightSfxId']})
            require('Bullet', w['impactIds'][0], {'intervalCreateBulletId': a['mainVisualId']})
            require('Bullet', a['mainVisualId'], {'sfxId_Bullet': a['mainGroundSfxId'], 'numShoot': 1, 'atkId_Bullet': -1})
            if w['arrowCount'] > 1:
                require('Bullet', w['sideArrowId'], {'sfxId_Bullet': a['silentFlightSfxId']})
                require('Bullet', w['impactIds'][1], {'intervalCreateBulletId': a['sideVisualId']})
                require('Bullet', a['sideVisualId'], {'sfxId_Bullet': a['silentGroundSfxId'], 'numShoot': 1, 'atkId_Bullet': -1})
