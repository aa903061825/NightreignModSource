"""Generate field layout from the exact local NR XML and verify against SoulsFormats readback.
No network access. Does not modify regulation.bin or the frozen base.
"""
from __future__ import annotations
import argparse, hashlib, json, re, struct, sys
from pathlib import Path
import xml.etree.ElementTree as ET

TYPES = {'u8': ('B',1), 's8': ('b',1), 'dummy8': ('B',1), 'u16': ('H',2),
         's16': ('h',2), 'u32': ('I',4), 's32': ('i',4), 'f32': ('f',4),
         'f64': ('d',8), 'fixstr': ('B',1), 'fixstrW': ('H',2)}
ATTACK = ['physicsAttackPowerRate','magicAttackPowerRate','fireAttackPowerRate','thunderAttackPowerRate','darkAttackPowerRate']
RESIST = ['registPoizonChangeRate','registDiseaseChangeRate','registBloodChangeRate','registCurseChangeRate',
          'registFreezeChangeRate','registSleepChangeRate','registMadnessChangeRate']
FIELDS = ['maxHpRate', *ATTACK, 'toughnessDamageCutRate', 'saReceiveDamageRate', *RESIST, 'soulRate','haveSoulRate']

def digest(path: Path) -> str:
    return hashlib.sha256(path.read_bytes()).hexdigest()

def layout(path: Path, version: int):
    root = ET.parse(path).getroot()
    fields, pos, bit_type, bit_used = {}, 0, None, 0
    for f in root.find('Fields'):
        if int(f.get('FirstVersion','0')) > version or (f.get('RemovedVersion') and int(f.get('RemovedVersion')) <= version):
            continue
        m = re.fullmatch(r'(\w+)\s+(\w+)(?::(\d+)|\[(\d+)\])?(?:\s*=\s*.*)?', f.attrib['Def'])
        if not m: raise ValueError('Unparsed field definition: ' + f.attrib['Def'])
        typ, name, bits, length = m.groups()
        fmt, size = TYPES[typ]
        if bits:
            n = int(bits)
            if bit_type is not None and (TYPES[bit_type][1] != size or bit_used + n > size * 8):
                pos += TYPES[bit_type][1]; bit_type, bit_used = None, 0
            if bit_type is None: bit_type, bit_used = typ, 0
            fields[name] = {'offset':pos, 'type':typ, 'bitOffset':bit_used, 'bits':n}
            bit_used += n
        else:
            if bit_type is not None:
                pos += TYPES[bit_type][1]; bit_type, bit_used = None, 0
            fields[name] = {'offset':pos, 'type':typ, 'arrayLength':int(length or 1)}
            pos += size * int(length or 1)
    if bit_type is not None: pos += TYPES[bit_type][1]
    return {'type':root.findtext('ParamType'), 'rowSize':pos, 'fields':fields,
            'xml':str(path), 'xmlSha256':digest(path), 'regulationVersion':version}

class Param:
    def __init__(self, path: Path, schema: dict):
        self.path, self.data, self.schema = path, path.read_bytes(), schema
        data = self.data
        self.count = struct.unpack_from('<H',data,0xA)[0]
        self.type_offset = struct.unpack_from('<Q',data,0x10)[0]
        self.names_offset = struct.unpack_from('<I',data,0)[0]
        assert data[self.type_offset:data.index(b'\0',self.type_offset)].decode('ascii') == schema['type']
        assert self.count and 0x40 + self.count * 24 <= len(data)
        self.rows = {}
        self.duplicates = {}
        prior_id, prior_at = -2**31, None
        for i in range(self.count):
            row, _, at, name = struct.unpack_from('<iIQQ',data,0x40+i*24)
            assert at >= 0x40 + self.count*24, (path, row, 'directory')
            if row in self.rows: self.duplicates.setdefault(row,[self.rows[row]]).append(at)
            if schema['type'] in ('SP_EFFECT_PARAM_ST','CHAOS_MATCHING_CORRECT_PARAM_ST'):
                assert row > prior_id, (path, row, 'runtime table requires sorted directory')
            assert at + schema['rowSize'] <= min(self.type_offset,self.names_offset)
            if prior_at is not None: assert at - prior_at == schema['rowSize'], (path, row, 'row stride')
            self.rows.setdefault(row, at); prior_id, prior_at = row, at
    def value(self, row, field):
        if row in self.duplicates: raise ValueError(f'Ambiguous composite row {self.path.name}:{row}; use all directory entries')
        d = self.schema['fields'][field]
        return struct.unpack_from('<'+TYPES[d['type']][0],self.data,self.rows[row]+d['offset'])[0]
    def record(self, row, fields):
        return {f:self.value(row,f) for f in fields}

def main():
    ap=argparse.ArgumentParser(); ap.add_argument('--work',type=Path,required=True)
    a=ap.parse_args(); work=a.work.resolve()
    root=Path(__file__).resolve().parents[1]; gen=root/'src'/'gen'/'nr'; gen.mkdir(parents=True,exist_ok=True)
    typed=json.loads((work/'typed-field-readback.json').read_text(encoding='utf-8-sig')); version=int(typed['regulationVersion'])
    from local_inputs import DEFS as defs, EMEDF as emedf
    names=['SpEffectParam','ChaosMatchingCorrectParam','SessionRewardByModeRankParam','SessionRewardCommonParam',
           'EquipParamGoods','ItemLotParam_map','ItemLotParam_enemy','ItemTableParam']
    xml_by_type={ET.parse(p).getroot().findtext('ParamType'):p for p in defs.glob('*.xml')}
    schemas={}
    for n in names:
        raw=(work/'raw-param'/(n+'.param')).read_bytes()
        at=struct.unpack_from('<Q',raw,0x10)[0]
        type_name=raw[at:raw.index(b'\0',at)].decode('ascii')
        schemas[n]=layout(xml_by_type[type_name],version)
    params={n:Param(work/'raw-param'/(n+'.param'),schemas[n]) for n in names}
    checks=0
    for n,rows in typed['tables'].items():
        for row in rows:
            for field,value in row['fields'].items():
                got=params[n].value(row['id'],field)
                assert abs(got-value) <= max(1e-6,abs(value)*1e-6), (n,row['id'],field,got,value)
                checks+=1
    sp=params['SpEffectParam']; correct=params['ChaosMatchingCorrectParam']
    direction={f:1 if sp.value(877005,f)>=sp.value(877001,f) else -1 for f in RESIST}
    owners,conflicts,groups={},[],[]
    for group in sorted(correct.rows):
        ids=[int(correct.value(group,'spEffect%02d'%i)) for i in range(5)]
        if all(i == -1 for i in ids):
            groups.append({'group':group,'ids':ids,'disabled':'all slots are the native -1 sentinel'});continue
        if ids[2] not in sp.rows: raise ValueError(f'Correction group {group} has absent depth-3 source {ids[2]}')
        for target in ids:
            if target not in sp.rows: raise ValueError(f'Correction group {group} has absent target {target}')
            if target in owners:
                if owners[target]['source'] != ids[2]:
                    conflicts.append({'target':target,'chosen':owners[target], 'rejected':{'group':group,'source':ids[2]}})
            else: owners[target]={'group':group,'source':ids[2]}
        groups.append({'group':group,'ids':ids})
    assert 7700 in correct.rows
    baseline_row=int(correct.value(7700,'spEffect02'))
    out=['// Generated from local NR XML; actual raw PARAM and SoulsFormats values verified. Do not hand-edit.',
         '#pragma once','#include <array>','#include <cstddef>','namespace abyss {',
         'enum ParamIndex { kSpEffect = 0, kChaosCorrect = 1, kParamCount = 2 };',
         'inline constexpr const char* kParamType[] = {"SP_EFFECT_PARAM_ST", "CHAOS_MATCHING_CORRECT_PARAM_ST"};',
         'inline constexpr size_t kParamRowSize[] = {%d, %d};'%(schemas['SpEffectParam']['rowSize'],schemas['ChaosMatchingCorrectParam']['rowSize']),
         'struct FloatField { const char* name; size_t offset; };']
    def field(n): return '{"%s", %d}'%(n,schemas['SpEffectParam']['fields'][n]['offset'])
    out += ['inline constexpr FloatField kHealthField = '+field('maxHpRate')+';',
            'inline constexpr FloatField kAttackFields[] = {'+', '.join(field(n) for n in ATTACK)+'};',
            'inline constexpr FloatField kToughnessField = '+field('toughnessDamageCutRate')+';',
            'inline constexpr FloatField kSaReceiveField = '+field('saReceiveDamageRate')+';',
            'inline constexpr FloatField kResistanceFields[] = {'+', '.join(field(n) for n in RESIST)+'};',
            'inline constexpr size_t kCorrectFieldOffsets[] = {'+', '.join(str(schemas['ChaosMatchingCorrectParam']['fields']['spEffect%02d'%i]['offset']) for i in range(5))+'};',
            '} // namespace abyss','']
    (gen/'schema_fields.h').write_text('\n'.join(out),encoding='utf-8')
    (work/'schema-layout.json').write_text(json.dumps({'status':'PASS','typedFieldChecks':checks,'schemas':schemas},ensure_ascii=False,indent=2),encoding='utf-8')
    proof={'status':'PASS','groups':groups,'targetOwners':owners,'conflicts':conflicts,'policy':'lowest correction row ID wins',
           'baselinePreviewGroup':7700,'baselinePreviewSource':baseline_row,'baseline':sp.record(baseline_row,FIELDS),
           'directions':direction,'rawHashes':{n:digest(p.path) for n,p in params.items()},'regulationVersion':version,'readonlyCompositeIds':{n:len(p.duplicates) for n,p in params.items() if p.duplicates}}
    (work/'group-mapping.json').write_text(json.dumps(proof,ensure_ascii=False,indent=2),encoding='utf-8')
    md=['# 异常抗性字段方向','',f'输入：实际冻结基底 regulation 版本 {version}，SpEffectParam 877001 与 877005。',
        '偏移来自现有 NR XML，并与 SoulsFormats 类型化字段回读交叉验证。此项仅是工程证据，不是实机结论。','',
        '| 字段 | 深度 1 | 深度 5 | 应用方向 |','|---|---:|---:|---|']
    for f in RESIST: md.append(f'| {f} | {sp.value(877001,f):g} | {sp.value(877005,f):g} | '+('相等，按设计乘以 (1 + 0.1n)' if sp.value(877001,f)==sp.value(877005,f) else '乘以 (1 + 0.1n)' if direction[f]>0 else '除以 (1 + 0.1n)')+' |')
    md+=['',f'修正表 {len(groups)} 组，{len(owners)} 个独立目标行；不同第三层源共享目标的冲突 {len(conflicts)} 项。',
         '冲突固定选择 ChaosMatchingCorrectParam 行号较小的一组；详见 group-mapping.json。','']
    (work/'field-direction.md').write_text('\n'.join(md),encoding='utf-8')
    from event_flag_probe import analyze
    inv=json.loads((work/'event-flag-inventory.json').read_text(encoding='utf-8-sig'))
    result=analyze(inv,json.loads(emedf.read_text(encoding='utf-8-sig')),7000,7999)
    occupied={r['id'] for r in result['occupied']}
    intervals=[]; begin=None
    for flag in range(7000,8001):
        if flag<8000 and flag not in occupied:
            if begin is None: begin=flag
        elif begin is not None:
            intervals.append([begin,flag-1]);begin=None
    result['freeIntervals']=intervals;result['eventFileCount']=len(inv['files']);result['emedfSha256']=digest(emedf)
    (work/'flag-occupancy-analysis.json').write_text(json.dumps(result,ensure_ascii=False,indent=2),encoding='utf-8')
    print(json.dumps({'status':'PASS','typedFieldChecks':checks,'rowSizes':{n:s['rowSize'] for n,s in schemas.items()},
          'groupCount':len(groups),'targetCount':len(owners),'sharedSourceConflicts':len(conflicts),
          'baselineGroup':7700,'baselineSource':baseline_row,'baseline':proof['baseline'],
          'flagFreeIntervals':intervals,'unknownOpcodeCount':len(result['unresolvedInstructionDiagnostics'])},ensure_ascii=False))
if __name__=='__main__': main()
