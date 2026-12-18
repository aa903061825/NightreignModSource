"""Migrate the two private ordinary items to native-representable reserved IDs.

Only task-local outputs are written; the input candidate/content are immutable.
Uses the project's PARAM exporter, semantic Regulation CLI and FMG owner editor.
"""
from __future__ import annotations
import argparse
import shutil
import subprocess
import sys
from pathlib import Path
from local_inputs import CLI, DEFS, PROJECT, effective_file, resolve_pwsh
from phase2_common import Inputs, read_json, save_json, sha256
from build_choice_reward_content import expected_row
TOOL=Path(__file__).resolve().parents[1]

def run(args, log: Path):
    result=subprocess.run([str(v) for v in args],cwd=PROJECT,capture_output=True,text=True,encoding='utf-8',errors='replace')
    log.parent.mkdir(parents=True,exist_ok=True)
    log.write_text(result.stdout+result.stderr,encoding='utf-8')
    if result.returncode:
        raise RuntimeError(f'Failed {result.returncode}: {log}')

def build(a):
    source,target,work=a.source.resolve(),a.target.resolve(),a.work.resolve()
    if work.exists():
        raise ValueError('Use a fresh task-local output')
    proof=read_json(a.reservations)
    if proof.get('status')!='PASS' or not proof.get('committed'):
        raise ValueError('Committed official reservation required')
    allocated={x['reservation']['start'] for x in proof['results'] if x.get('reservation',{}).get('type')=='EquipParamGoods'}
    seed,marker=a.seed_id,a.marker_id
    if not {seed,marker}.issubset(allocated) or seed==marker or any(n<=0 or n>=0x7fffff for n in (seed,marker)):
        raise ValueError('New ordinary IDs must be reserved and survive the native 23-bit codec')
    before=Inputs(source/'raw-stage2')
    input_reg=source/'delta/regulation.bin'
    input_hash=sha256(input_reg)
    if before.manifest['regulationSha256']!=input_hash:
        raise ValueError('Actual input differs from validated raw export')
    cli=CLI
    defs=DEFS
    old_seed,old_marker=21410000,21410010
    if any(n in before.params['EquipParamGoods'].rows for n in (seed,marker)):
        raise ValueError('Reserved IDs already exist in the content')
    seed_changes={'maxNum':1,'isAutoEquip':0}
    marker_changes={'maxNum':1,'isEquip':0,'isAutoEquip':0,'isConsume':0,'isOnlyOne':1,
                    'enable_live':0,'enable_gray':0,'enable_white':0,'enable_black':0,'enable_multi':0}
    operations=[]
    for old,new,changes,label in ((old_seed,seed,seed_changes,'Golden Seed'),(old_marker,marker,marker_changes,'private reward transport')):
        operations.append(dict(type='cloneMatchingRow',targetParam='EquipParamGoods',sourceParam='EquipParamGoods',
            sourceRowId=old,sourceFieldMatches={},targetRowId=new,targetRowName=f'[Abyss native item] {label}',
            insertion='after-target-id-group',fieldOverrides=changes))
        operations.append(dict(type='removeRow',targetParam='EquipParamGoods',rowId=old,occurrence=0,
            expectedFields=before.fields('EquipParamGoods',old,('iconId','maxNum','isConsume'))))
    red_rows=[20000001,20000011]
    red_changes={'lotItemId05':marker}
    for row in red_rows:
        if before.value('ItemLotParam_enemy',row,'lotItemId05')!=old_marker or before.value('ItemLotParam_enemy',row,'lotItemBasePoint05')!=0:
            raise ValueError('Expected inherited inert marker slot is missing')
        operations += [dict(type='cloneMatchingRow',targetParam='ItemLotParam_enemy',sourceParam='ItemLotParam_enemy',
            sourceRowId=row,sourceFieldMatches={},targetRowId=row,allowDuplicateTargetId=True,
            insertion='after-target-id-group',fieldOverrides=red_changes),
            dict(type='removeRow',targetParam='ItemLotParam_enemy',rowId=row,occurrence=0,
                expectedFields=before.fields('ItemLotParam_enemy',row,red_changes))]
    work.mkdir(parents=True)
    save_json(work/'param-apply.json',dict(schemaVersion=2,conflictPolicy='error',expectedInputSha256=input_hash,operations=operations))
    output=work/'delta/regulation.bin';output.parent.mkdir()
    run([cli,'apply','--input',input_reg,'--output',output,'--config',work/'param-apply.json','--schema-dir',defs,'--report',work/'param-apply-report.json'],work/'param-apply.log')
    run([cli,'audit','--before',input_reg,'--after',output,'--schema-dir',defs,'--report',work/'param-audit.json'],work/'param-audit.log')
    tables=','.join(t['name'] for t in before.manifest['tables'])
    run([a.exporter,output,defs,work/'raw-stage2',tables],work/'param-export.log')
    after=Inputs(work/'raw-stage2')
    audit=read_json(work/'param-audit.json')
    if audit['auditErrors'] or audit['afterSha256'].lower()!=sha256(output):
        raise ValueError('Serialized parameter audit failed')
    checked=0
    for name,param in before.params.items():
        wanted=set(param.rows)
        if name=='EquipParamGoods':wanted=(wanted-{old_seed,old_marker})|{seed,marker}
        if set(after.params[name].rows)!=wanted:raise ValueError('Unexpected row set: '+name)
        for row in param.rows:
            if name=='EquipParamGoods' and row in (old_seed,old_marker):continue
            occurrences=param.duplicates.get(row,[param.rows[row]])
            current=after.params[name].duplicates.get(row,[after.params[name].rows[row]])
            if len(occurrences)!=len(current):raise ValueError('Occurrence count changed')
            for occurrence in range(len(occurrences)):
                expected=expected_row(before,name,row,red_changes) if name=='ItemLotParam_enemy' and row in red_rows else before.row_bytes(name,row,occurrence)
                if expected!=after.row_bytes(name,row,occurrence):raise ValueError(f'Unrelated parameter delta {name}/{row}/{occurrence}')
                checked+=1
    for old,new,changes in ((old_seed,seed,seed_changes),(old_marker,marker,marker_changes)):
        if expected_row(before,'EquipParamGoods',old,changes)!=after.row_bytes('EquipParamGoods',new):raise ValueError('New native item differs from explicit fields')
    old_members={(v['id'],v['name']):v['sha256'] for v in before.manifest['allMembers']}
    new_members={(v['id'],v['name']):v['sha256'] for v in after.manifest['allMembers']}
    changed=[name.replace('\\','/').split('/')[-1] for (mid,name),h in old_members.items() if new_members.get((mid,name))!=h]
    if old_members.keys()!=new_members.keys() or sorted(changed)!=['EquipParamGoods.param','ItemLotParam_enemy.param']:
        raise ValueError('Unexpected binder membership changes')
    ids=read_json(source/'phase2a-ids.json');ids['lots']['redMarkerGoods']=marker
    ids['goldenSeed']={'goodsId':seed,'obsoleteGoodsId':old_seed,'nativeOrdinaryItem':True}
    save_json(work/'phase2a-ids.json',ids)
    for name in ('event-consumer-tests.json','event-merge.json','field-direction.md','run-model.json','mutation-caps.json','extra-boss-map.json'):
        shutil.copyfile(source/name,work/name)
    event=source/'delta/event/common.emevd.dcx'
    if read_json(work/'event-merge.json')['outputSha256']!=sha256(event):raise ValueError('Event preservation evidence mismatch')
    (work/'delta/event').mkdir();shutil.copyfile(event,work/'delta/event/common.emevd.dcx')
    text_files=[]
    for language in ('zhocn','engus'):
        physical=f'msg/{language}/item_dlc01.msgbnd.dcx'
        item=effective_file(target,physical)
        if not item:raise ValueError('Missing effective item text '+language)
        out=work/'delta'/physical;out.parent.mkdir(parents=True,exist_ok=True)
        run([resolve_pwsh(),'-NoProfile','-File',TOOL/'tools/Migrate-RewardItemText.ps1','-InputFile',item,'-OutputFile',out,
            '-PhysicalPath',physical,'-WorkRoot',work,'-SeedId',seed,'-MarkerId',marker,'-Language',language],work/f'{language}-text.log')
        report=read_json(work/f'{language}-text-readback.json')
        if report['status']!='PASS' or report['newEntries']!=12:raise ValueError('Text readback missing')
        text_files.append({'physicalPath':physical,'output':str(out),'outputSha256':sha256(out),'readback':str(work/f'{language}-text-readback.json')})
    result=dict(status='PASS',scope='NATIVE_23BIT_ORDINARY_ITEM_MIGRATION',inputSha256=input_hash,outputSha256=sha256(output),
        existingRowsByteChecked=checked,changedMembers=changed,seedId=seed,markerId=marker,removedPrivateIds=[old_seed,old_marker],
        newItemClosedUseRoute='native goodsUseAnim65 -> Core exact seed use notification -> native purple three-choice -> successful debit',
        blocked=ids['blocked'],gameLaunched=False,networkUsed=False)
    save_json(work/'param-semantic-readback.json',result)
    save_json(work/'generation-report.json',result)
    save_json(work/'content-files-report.json',dict(status='PASS',regulationSha256=sha256(output),files=text_files))
    (TOOL/'src/gen/nr/abyss_golden_seed.h').write_text('// Generated from the official ordinary-item reservation and serialized content.\n#pragma once\n#include <cstdint>\nnamespace abyss {\ninline constexpr std::uint32_t kGoldenSeedGoods='+str(seed)+'u;\ninline constexpr std::uint32_t kRedRewardMarkerGoods='+str(marker)+'u;\nstatic_assert(kGoldenSeedGoods<0x7fffffu && kRedRewardMarkerGoods<0x7fffffu);\n}\n',encoding='utf-8')
    print(f'NATIVE_ITEM_MIGRATION_PASS seed={seed} marker={marker} preservedRows={checked}')

if __name__=='__main__':
    parser=argparse.ArgumentParser()
    for name in ('source','target','work','reservations','exporter'):parser.add_argument('--'+name,type=Path,required=True)
    parser.add_argument('--seed-id',type=int,required=True);parser.add_argument('--marker-id',type=int,required=True)
    build(parser.parse_args())
