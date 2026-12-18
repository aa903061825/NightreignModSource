"""天雷 (option 7). Generate the PARAM changes and local storm event from explicit IDs.

The cycle reapplies a short trigger, then each bolt moves to a random spot before
warning and striking. A plain periodic behavior with a gravity drop did not spawn a bolt.
- SpEffect cycle  clone 8460501: permanent, shows a lightning buff icon, re-applies the trigger every CYCLE s.
- SpEffect apply  clone 8460502: lasts 0.1 s, fires the behavior once per application.
- Behavior        clone 990820020: bullet = volley.
- Bullet volley   clone 190820088: sits at the player's feet for a random VOLLEY time and releases one placer
                  every ~0.6 s -> 1-5 bolts (lifeRandomRange adds 0..range: native rows use range > life).
- Bullet placer   clone 190820056: slides along the ground (FollowType 4, as the breath incantations) in a random
                  direction (shootAngleYMaxRandom 360, as the fire-pot shards) for 1-8 m, then marks the spot.
- Bullet warning  clone 190820057 (flame-pillar warning): Ancient Dragon red-lightning warning 645110 for 1 s.
- Bullet strike   clone 4510932 (Ancient Dragon rain strike): red-lightning bolt 334032 (the weapon passive's bolt,
                  commoneffects) instead of the dragon's brighter 645111; new attack on both teams.
645110 is resident through a custom sfxbnd_c0000 (vanilla only has it in c4510).
- AtkParam_Pc     clone 12982026: 150 lightning, no weapon correction, hits enemies, allies and self.
Event: one local consumer appended to the packaged common.emevd (emevd_tool abyss-thunder); the effect is
present only while N selects option 7 and the shared combat marker 12536009 is on the local player.
Inputs are read-only; outputs stay in the given Work directory.
"""
from __future__ import annotations
import argparse
import hashlib
import itertools
import json
import shutil
import struct
import subprocess
import sys
from pathlib import Path
from local_inputs import CLI, DEFS, PROJECT, required_path

TOOL = Path(__file__).resolve().parents[1]

SCHEMA = DEFS
FORMAT = {0: 'B', 1: 'H', 2: 'I', 3: 'b', 4: 'h', 5: 'i', 6: 'f'}
OPTION, LEVEL = 7, 1
# Tuning (天雷): one volley every ~3-8 s, 1-5 bolts, 7 m, 150 lightning.
CYCLE, VOLLEY, BOLT_GAP = 5.0, (0.65, 2.4), (0.55, 0.65)
SLIDE_SPEED, SLIDE_TIME = 8.0, (0.125, 0.875)  # 1-8 m from the player
WARNING_LIFE, STRIKE_LIFE, DAMAGE = 1.0, 0.3, 150
ICON = 20506  # native lightning buff icon: visible while 天雷 is armed (in combat)
WARNING_SFX, STRIKE_SOURCE, STRIKE_SFX = 645110, 4510932, 334032


def load(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))


def save(path, document):
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text(json.dumps(document, ensure_ascii=False, indent=2), encoding='utf-8')


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def run(argv, log, cwd=PROJECT):
    result = subprocess.run([str(v) for v in argv], cwd=cwd, capture_output=True, text=True,
                            encoding='utf-8', errors='replace')
    Path(log).write_text(result.stdout + result.stderr, encoding='utf-8')
    if result.returncode:
        raise RuntimeError(f'Command failed ({result.returncode}); read {log}')
    return result.stdout


def reserve(args, work):
    def req(rid, kind, lo, hi, count, path, purpose):
        return dict(requestId=rid, type=kind, action='allocate', range=[lo, hi], count=count,
                    physicalPath=path, purpose=purpose)
    request = dict(requests=[
        req('abyss-thunder-speffect', 'SpEffectParam', 12540200, 12549999, 1, 'regulation.bin',
            '永夜 天雷: local storm effect, present only in combat while option 7 is selected'),
        req('abyss-thunder-behavior', 'BehaviorParam_PC', 990830000, 990839999, 1, 'regulation.bin',
            '永夜 天雷: storm effect behavior -> clock bullet'),
        req('abyss-thunder-bullets', 'Bullet', 190830000, 190839999, 4, 'regulation.bin',
            '永夜 天雷: clock, volley, drop, strike'),
        req('abyss-thunder-attack', 'AtkParam_Pc', 12983000, 12983999, 1, 'regulation.bin',
            '永夜 天雷: fixed 150 lightning, both teams'),
        req('abyss-thunder-event', 'Event', 96000181, 96001000, 1, 'event/common.emevd.dcx',
            '永夜 天雷: local consumer of N option 7 and combat marker 12536009'),
        req('abyss-thunder-apply', 'SpEffectParam', 12540200, 12549999, 1, 'regulation.bin',
            '永夜 天雷 v2: one-shot apply-behavior effect re-applied by the storm cycle'),
    ], plannedOwners=[])
    save(work / 'reservation-request.json', request)
    report = load(args.reservations)
    save(work / 'reservation-report.json', report)
    if report.get('status') != 'PASS' or report.get('committed') is not True:
        raise ValueError('Reservation was not committed')
    ids = {}
    for entry in report['results']:
        item = entry.get('reservation')
        if not item or item.get('state') != 'RESERVED':
            raise ValueError('Unresolved reservation: ' + entry.get('requestId', '?'))
        ids[item['requestId']] = (item['start'], item['end'])
    if set(ids) != {r['requestId'] for r in request['requests']}:
        raise ValueError('Missing or unexpected thunder ID ranges')
    for r in request['requests']:
        start, end = ids[r['requestId']]
        if not r['range'][0] <= start <= end <= r['range'][1]:
            raise ValueError('ID outside configured range')
    if ids['abyss-thunder-apply'] == ids['abyss-thunder-speffect']:
        raise ValueError('Thunder SpEffect rows must be distinct')
    for rid, (start, end) in ids.items():
        want = 4 if rid == 'abyss-thunder-bullets' else 1  # Four bullet IDs are reserved, three are used.
        if end - start + 1 != want:
            raise ValueError('Reservation width changed: ' + rid)
    return ids


def rows(ids, warning_sfx=WARNING_SFX):
    sp, beh, atk = ids['abyss-thunder-speffect'][0], ids['abyss-thunder-behavior'][0], ids['abyss-thunder-attack'][0]
    apply = ids['abyss-thunder-apply'][0]
    # Bullet ids keep their original reservation.
    volley, warning, strike, placer = range(ids['abyss-thunder-bullets'][0], ids['abyss-thunder-bullets'][0] + 4)
    moving = dict(initVellocity=SLIDE_SPEED, maxVellocity=SLIDE_SPEED, minVellocity=SLIDE_SPEED)
    plan = [
        ('SpEffectParam', 8460501, sp, '[Abyss] SkyThunder storm', dict(effectEndurance=-1.0, motionInterval=CYCLE,
            cycleOccurrenceSpEffectId=apply, invocationConditionsStateChange1=0, isWaitModeDelete=0, iconId=ICON)),
        ('SpEffectParam', 8460502, apply, '[Abyss] SkyThunder trigger', dict(effectEndurance=0.1, behaviorId=beh, iconId=-1)),
        ('BehaviorParam_PC', 990820020, beh, '[Abyss] SkyThunder storm', dict(refType=1, refId=volley)),
        # Volley, placer and warning keep native no-target dummy attacks (12982021 / 12982019).
        ('Bullet', 190820088, volley, '[Abyss] SkyThunder volley', dict(atkId_Bullet=12982021, initVellocity=0.0,
            maxVellocity=0.0, minVellocity=0.0, shootAngleXZ=0, HitBulletID=-1, EmittePosType=0, FollowType=2,
            isPenetrateMap=1, life=VOLLEY[0], lifeRandomRange=VOLLEY[1], intervalCreateBulletId=placer,
            intervalCreateTimeMin=BOLT_GAP[0], intervalCreateTimeMax=BOLT_GAP[1], intervalCreateWaitTime=0.0)),
        ('Bullet', 190820056, placer, '[Abyss] SkyThunder placer', dict(moving, numShoot=1, shootInterval=0.0,
            EmittePosType=0, randomCreateRadius=0.0, FollowType=4, dist=12.0, shootAngleYMaxRandom=360.0,
            life=SLIDE_TIME[0], lifeRandomRange=SLIDE_TIME[1], isPenetrateChr=1, isPenetrateObj=1, HitBulletID=warning)),
        ('Bullet', 190820057, warning, '[Abyss] SkyThunder warning', dict(sfxId_Bullet=warning_sfx, sfxPostureType=1,
            life=WARNING_LIFE, lifeRandomRange=0.0, HitBulletID=strike)),
        ('Bullet', STRIKE_SOURCE, strike, '[Abyss] SkyThunder strike', dict(atkId_Bullet=atk, HitBulletID=-1,
            sfxId_Bullet=STRIKE_SFX, sfxPostureType=1, life=STRIKE_LIFE, hitRadius=1.5, hitRadiusMax=1.5,
            isHitBothTeam=1, isPenetrateChr=1, isPenetrateObj=1)),
        ('AtkParam_Pc', 12982026, atk, '[Abyss] SkyThunder 150 lightning', dict(atkThun=DAMAGE, atkThunCorrection=0,
            atkStamCorrection=0, opposeTarget=1, friendlyTarget=1, selfTarget=1)),
    ]
    return plan, dict(speffect=sp, apply=apply, behavior=beh, attack=atk, volley=volley, placer=placer,
                      warning=warning, strike=strike, warningSfx=warning_sfx, strikeSfx=STRIKE_SFX)


def author(work, regulation, plan):
    ops = [dict(type='cloneMatchingRow', targetParam=t, sourceParam=t, sourceRowId=src, sourceFieldMatches={},
                targetRowId=dst, targetRowName=name, insertion='after-target-id-group', fieldOverrides=fields)
           for t, src, dst, name, fields in plan]
    save(work / 'param-apply.json', dict(schemaVersion=2, conflictPolicy='error', expectedInputSha256=sha(regulation),
                                         operations=ops))
    out = work / 'regulation.bin'
    run([CLI, 'apply', '--input', regulation, '--output', out, '--config', work / 'param-apply.json',
         '--schema-dir', SCHEMA, '--report', work / 'param-apply-report.json', '--force'], work / 'param-apply.log')
    run([CLI, 'audit', '--before', regulation, '--after', out, '--schema-dir', SCHEMA,
         '--report', work / 'param-audit.json'], work / 'param-audit.log')
    for t, src, dst, name, fields in plan:
        report = work / f'readback-{t}-{dst}.json'
        run([CLI, 'rows', '--input', out, '--param', t, '--row-id', dst, '--schema-dir', SCHEMA, '--report', report],
            work / f'readback-{t}-{dst}.log')
        got = load(report)['rows']
        if len(got) != 1:
            raise ValueError(f'{t}/{dst} missing after serialization')
        for key, value in fields.items():
            actual = got[0]['fields'][key]
            if (abs(float(actual) - float(value)) > 1e-4) if isinstance(value, float) else actual != value:
                raise ValueError(f'{t}/{dst}.{key} = {actual}, expected {value}')
    return out


def build_event(work, common, config):
    tool = work / 'event-tool'
    src = TOOL / 'tools/emevd_tool'
    sf = required_path('ABYSS_SOULSFORMATS')
    run(['dotnet', 'build', src / 'emevd_tool.csproj', '-c', 'Release', '-o', tool, f'-p:SoulsFormatsDll={sf}',
         f'-p:BaseIntermediateOutputPath={work / "event-obj"}\\'], work / 'event-build.log')
    shutil.copy2(required_path('ABYSS_GAME') / 'oo2core_9_win64.dll', tool)
    for dll in sf.parent.glob('*.dll'):
        if dll.name not in ('PortRead.dll', 'SoulsFormats.dll'):
            shutil.copy2(dll, tool)
    save(work / 'event-config.json', config)
    out = work / 'event/common.emevd.dcx'
    run([tool / 'emevd_tool.exe', 'abyss-thunder', common, out, work / 'event-config.json', work / 'event-merge.json'],
        work / 'event-merge.log')
    return out


def verify_event(work, config):
    report = load(work / 'event-merge.json')
    for key in ('originalInstructionsPreserved', 'originalEventParametersPreserved', 'originalOrderPreserved',
                'stringsAndLinkedFilesPreserved'):
        assert report[key], key
    assert report['status'] == 'PASS' and report['initializersAppended'] == 1
    schema = load(config['emedfPath'])
    defs = {(b['index'], i['index']): i for b in schema['main_classes'] for i in b['instrs']}

    def decode(i):
        data, values, pos = bytes.fromhex(i['args']), [], 0
        for a in defs[i['bank'], i['id']]['args']:
            fmt = '<' + FORMAT[a['type']]
            width = struct.calcsize(fmt)
            aligned = (pos + width - 1) // width * width
            values.append(struct.unpack_from(fmt, data, aligned)[0])
            pos = aligned + width
        return i['bank'], i['id'], values
    (event,) = report['addedEvents']
    assert event['id'] == config['eventId']
    program = [decode(i) for i in event['instructions']]
    flags, own, combat = config['networkFlags'], config['effectId'], config['combatMarker']
    first = 1 + OPTION * 6
    allowed = {flags[0], config['versionFlag'], *flags[first:first + 6]}

    def execute(state, hub, present, in_combat):
        groups, output, pc = {}, [], 0

        def cond(g, value):
            groups[g] = groups.get(g, True) and value
        while pc < len(program):
            bank, op, a = program[pc]
            if (bank, op) == (3, 0):
                assert a[3] in allowed
                cond(a[0], state.get(a[3], False) == bool(a[1]))
            elif (bank, op) == (3, 8):
                cond(a[0], hub == bool(a[1]))
            elif (bank, op) == (4, 5):
                assert a[1] == 10000 and a[2] in (own, combat)
                cond(a[0], (present if a[2] == own else in_combat) == bool(a[3]))
            elif (bank, op) == (0, 0):
                cond(a[0], groups[a[2]] == bool(a[1]))
            elif (bank, op) == (1000, 1):
                if groups[a[2]] == bool(a[1]):
                    pc += a[0]
            elif (bank, op) == (2004, 8):
                assert a == [10000, own]
                output.append('add')
            elif (bank, op) == (2004, 21):
                assert a == [10000, own]
                output.append('clear')
            else:
                assert (bank, op) in {(2000, 2), (1001, 0), (1000, 4)}, (bank, op)
            pc += 1
        return output
    cases = 0
    for level, mode, version, hub, present, in_combat in itertools.product(range(64), *[[False, True]] * 5):
        state = {flags[0]: mode, config['versionFlag']: version}
        for bit in range(6):
            state[flags[first + bit]] = bool((level >> bit) & 1)
        active = mode and version and not hub and level == LEVEL and in_combat
        expected = ['add'] if active and not present else ['clear'] if not active and present else []
        actual = execute(state, hub, present, in_combat)
        assert actual == expected, (level, mode, version, hub, present, in_combat, expected, actual)
        cases += 1
    return cases


def build(args):
    work = args.work.resolve()
    if work.exists():
        raise ValueError('Choose a new output directory')
    work.mkdir(parents=True, exist_ok=True)
    regulation, common = args.regulation.resolve(), args.common.resolve()
    before = (sha(regulation), sha(common))
    base = load(args.event_config)
    ids = reserve(args, work)
    plan, named = rows(ids)
    new_regulation = author(work, regulation, plan)
    flags = base['networkFlags']
    config = dict(emedfPath=base['emedfPath'], emedfSha256=base['emedfSha256'], networkFlags=flags,
                  versionFlag=base['versionFlag'], combatMarker=base['combatMarker'], optionIndex=OPTION, layer=LEVEL,
                  firstNetworkFlag=flags[1 + OPTION * 6], effectId=named['speffect'],
                  eventId=ids['abyss-thunder-event'][0], sourceCommonSha256=before[1])
    new_common = build_event(work, common, config)
    cases = verify_event(work, config)
    if (sha(regulation), sha(common)) != before:
        raise ValueError('An input changed while building')
    result = dict(schema='EldenNR.AbyssThunder.v4', status='ENGINEERING_PASS_GAMEPLAY_PENDING', option=OPTION, layer=LEVEL,
                  ids=named, eventId=config['eventId'], firstNetworkFlag=config['firstNetworkFlag'],
                  tuning=dict(cycleSeconds=CYCLE, volleySeconds=[VOLLEY[0], VOLLEY[0] + VOLLEY[1]], boltGapSeconds=list(BOLT_GAP),
                              boltsPerCycle=[1, 5], distanceMeters=[SLIDE_SPEED * SLIDE_TIME[0],
                              SLIDE_SPEED * sum(SLIDE_TIME)], warningSeconds=WARNING_LIFE, warningSfx=WARNING_SFX,
                              strikeSource=STRIKE_SOURCE, strikeSfx=STRIKE_SFX, icon=ICON,
                              lightningDamage=DAMAGE, hitsBothTeams=True, combatOnly=True),
                  regulation=dict(source=str(regulation), sourceSha256=before[0], output=str(new_regulation),
                                  sha256=sha(new_regulation)),
                  common=dict(source=str(common), sourceSha256=before[1], output=str(new_common), sha256=sha(new_common)),
                  eventTruthTableCases=cases, gameLaunched=False, coopTested=False)
    save(work / 'thunder-content.json', result)
    print(f'THUNDER_CONTENT_PASS speffect={named["speffect"]} apply={named["apply"]} bullets={named["volley"]}-{named["placer"]} '
          f'attack={named["attack"]} event={config["eventId"]} truth_cases={cases}')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--regulation', type=Path, required=True)
    parser.add_argument('--common', type=Path, required=True)
    parser.add_argument('--event-config', type=Path, required=True)
    parser.add_argument('--reservations', type=Path, required=True, help='Local verified allocation report (JSON)')
    build(parser.parse_args())
