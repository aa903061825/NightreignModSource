"""Reserve and author the run-local Golden Seed without replacing unrelated owners.

Uses a local allocation report, the regulation CLI and the supplied FMG writer.
The production item-use path is Core's existing countable/success-consume gate;
no detector effect, new animation, texture or EMEVD event is needed.
"""
from __future__ import annotations
import argparse
import hashlib
import json
import shutil
import subprocess
import sys
from pathlib import Path
from local_inputs import CLI, DEFS, PROJECT, effective_file, resolve_pwsh

TOOL = Path(__file__).resolve().parents[1]

def load(path):
    return json.loads(Path(path).read_text(encoding='utf-8-sig'))

def save(path, document):
    Path(path).parent.mkdir(parents=True, exist_ok=True)
    Path(path).write_text(json.dumps(document, ensure_ascii=False, indent=2), encoding='utf-8')

def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()

def run(argv, log):
    result = subprocess.run([str(v) for v in argv], cwd=PROJECT, capture_output=True,
                            text=True, encoding='utf-8', errors='replace')
    Path(log).write_text(result.stdout + result.stderr, encoding='utf-8')
    if result.returncode:
        raise RuntimeError(f'Command failed ({result.returncode}); read {log}')

def build(args):
    if not 0 < args.goods_id < 0x7fffff:
        raise ValueError('Ordinary seed Goods ID exceeds native 23-bit encoding')
    work, content, target = args.work.resolve(), args.content.resolve(), args.target.resolve()
    if work.exists() or work == content or content.is_relative_to(work):
        raise ValueError('Choose a new output directory separate from your writable content copy')
    work.mkdir(parents=True, exist_ok=True)
    regulation = content / 'delta/regulation.bin'
    original_sha = sha(regulation)
    item_physical, icon_physical = 'msg/zhocn/item_dlc01.msgbnd.dcx', 'menu/01_common_h.sblytbnd.dcx'
    item = effective_file(target, item_physical)
    icon = effective_file(target, icon_physical)
    if not item or not icon:
        raise ValueError('Effective source item FMG or native icon layout is missing')
    pwsh = resolve_pwsh()
    run([pwsh, '-NoProfile', '-File', TOOL/'tools/inspect_seed_resources.ps1',
         '-ItemPath', item, '-IconPath', icon, '-ReportPath', work/'resources-before.json',
         '-IconId', args.icon_id], work/'resource-inspect.log')
    resources = load(work/'resources-before.json')
    if len(resources['icons']) != 1 or len(resources['members']) != 6:
        raise ValueError('Native icon or the six existing Goods text consumers are ambiguous')
    layout = resources['icons'][0]
    requests = [dict(requestId='abyss-v6-golden-seed-goods', type='EquipParamGoods',
                     action='reserve', id=args.goods_id, physicalPath='regulation.bin',
                     purpose='Run-local 黄金种子; CountableSuccessConsume gate on actual native item use')]
    for member in resources['members']:
        requests.append(dict(requestId='abyss-v6-golden-seed-text-'+str(member['memberId']),
                             type='FMGEntry', action='reserve', id=args.goods_id,
                             physicalPath=item_physical, memberName=member['memberName'],
                             purpose='Item text: 黄金种子 / 使用后，获得潜在能力'))
    requests.append(dict(requestId='abyss-v6-golden-seed-native-icon', type='MenuIcon',
                         action='reuse', id=args.icon_id, physicalPath=icon_physical,
                         memberName=layout['memberName'], contentSha256=layout['contentSha256'],
                         purpose='Unchanged native Holy-Shrouding Cracked Tear (Goods11031) icon; no texture import'))
    reservation = dict(requests=requests, plannedOwners=[
        f'PARAM:EquipParamGoods/{args.goods_id}',
        *[f'FMG:{item_physical}:{m["memberId"]}/{args.goods_id}' for m in resources['members']]])
    save(work/'reservation-request.json', reservation)
    proof = load(args.reservations)
    save(work/'reservation-report.json', proof)
    if proof.get('committed') is not True:
        raise ValueError('Supply a committed ID allocation report')
    outcomes = proof.get('results', proof.get('outcomes', []))
    if proof.get('status') not in ('PASS', 'RESERVED') or not outcomes or any(
            r.get('status') not in ('AVAILABLE', 'ALLOCATED', 'REUSED') for r in outcomes):
        raise ValueError('Formal reservation did not verify every requested identity')
    if {r['requestId'] for r in requests} != {r['requestId'] for r in outcomes}:
        raise ValueError('Expected allocations for Goods, six text rows and the icon')
    for result in outcomes:
        entry = result.get('reservation') or result
        expected = args.icon_id if result['requestId'].endswith('-icon') else args.goods_id
        if entry.get('start', entry.get('id')) != expected or entry.get('end', expected) != expected:
            raise ValueError('Mismatched allocation: ' + result['requestId'])
    cli = CLI
    schema = DEFS
    overrides = dict(iconId=args.icon_id, refId_default=-1, refId_1=-1,
                     level2RefId=-1, level2RefId_1=-1, level3RefId=-1, level3RefId_1=-1,
                     useLimitSpEffectType=0, maxNum=99, isConsume=1, isOnlyOne=0,
                     isDrop=0, isDeposit=0, maxRepositoryNum=0, isRemoveItem_forGameClear=1,
                     isUseMultiPlayPreparation=0, enableSparringGrounds=0,
                     carrySpEffectId=-1, emptySpEffectId=-1, rarity=2)
    config = dict(schemaVersion=2, conflictPolicy='error', expectedInputSha256=original_sha,
                  operations=[dict(type='cloneMatchingRow', targetParam='EquipParamGoods',
                                   sourceParam='EquipParamGoods', sourceRowId=10102,
                                   sourceFieldMatches={}, targetRowId=args.goods_id,
                                   targetRowName='[AbyssV6] 黄金种子', insertion='after-target-id-group',
                                   fieldOverrides=overrides)])
    save(work/'param-apply.json', config)
    run([cli, 'apply', '--input', regulation, '--output', work/'regulation.bin', '--config',
         work/'param-apply.json', '--schema-dir', schema, '--report', work/'param-apply-report.json'], work/'param-apply.log')
    run([cli, 'audit', '--before', regulation, '--after', work/'regulation.bin', '--schema-dir', schema,
         '--report', work/'param-audit.json'], work/'param-audit.log')
    run([cli, 'rows', '--input', work/'regulation.bin', '--param', 'EquipParamGoods',
         '--row-id', args.goods_id, '--schema-dir', schema, '--report', work/'goods-readback.json'], work/'goods-readback.log')
    actual = load(work/'goods-readback.json')['rows']
    if len(actual) != 1 or any(actual[0]['fields'][key] != value for key, value in overrides.items()):
        raise ValueError('Golden Seed PARAM fields differ after serialization')
    text_output = work/item_physical
    text_output.parent.mkdir(parents=True, exist_ok=True)
    tasks = []
    for member in resources['members']:
        text = '黄金种子' if 'GoodsName' in member['memberName'] else '使用后，获得潜在能力'
        tasks.append(dict(kind='FMG_ROWS', componentId='AbyssV6GoldenSeed-WorkRecipe', componentRoot=str(work),
                          spec=dict(memberId=member['memberId'], memberName=member['memberName'], rows=[
                              dict(id=args.goods_id, occurrence=0, beforeExists=False, before=None,
                                   afterExists=True, after=text)])))
    save(work/'fmg-owner-request.json', dict(projectRoot=str(PROJECT), physicalPath=item_physical,
         targetFile=str(item), outputFile=str(text_output), inspectOnly=False, tasks=tasks))
    run([pwsh, '-NoProfile', '-File', TOOL/'tools/Write-GoodsText.ps1',
         '-RequestPath', work/'fmg-owner-request.json', '-ReportPath', work/'fmg-owner-report.json'], work/'fmg-owner.log')
    text_proof = load(work/'fmg-owner-report.json')
    if text_proof['status'] != 'APPLIED' or text_proof['applied'] != 6 or text_proof['writes'] != 1:
        raise ValueError('Six exact FMG entries were not written and serialized back')
    run([pwsh, '-NoProfile', '-File', TOOL/'tools/inspect_seed_resources.ps1', '-ItemPath', text_output,
         '-IconPath', icon, '-ReportPath', work/'resources-after.json', '-IconId', args.icon_id,
         '-GoodsId', args.goods_id, '-BeforeItemPath', item], work/'resource-readback.log')
    for member in load(work/'resources-after.json')['members']:
        expected = '黄金种子' if 'GoodsName' in member['memberName'] else '使用后，获得潜在能力'
        if member['entries'] != [dict(id=args.goods_id, text=expected)]:
            raise ValueError('An actual text consumer did not read back the specified text')
    if sha(regulation) != original_sha:
        raise ValueError('Content PARAM changed concurrently; refusing to replace it')
    shutil.copyfile(regulation, work/'regulation-before.bin')
    import tempfile
    with tempfile.NamedTemporaryFile(dir=regulation.parent, delete=False) as tmp:
        with (work/'regulation.bin').open('rb') as source:
            shutil.copyfileobj(source, tmp)
    Path(tmp.name).replace(regulation)
    destination = content/'delta'/item_physical
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=destination.parent, delete=False) as tmp:
        with text_output.open('rb') as source:
            shutil.copyfileobj(source, tmp)
    Path(tmp.name).replace(destination)
    ids = dict(schema='EldenNR.AbyssGoldenSeed.v1', goodsId=args.goods_id, packedGoodsId=0x40000000|args.goods_id,
               iconId=args.icon_id, iconSourceGoods=11031, userName='黄金种子', userDescription='使用后，获得潜在能力',
               sourceRegulationSha256=original_sha, regulationSha256=sha(regulation),
               textSha256=sha(destination), reservationReport=str(work/'reservation-report.json'),
               nativeUse='Existing Core StoneGate precise packed-Goods branch; no marker, Event, new texture or animation',
               overlayFiles=[dict(path='regulation.bin', sha256=sha(regulation)),
                             dict(path=item_physical, sha256=sha(destination))],
               fmgReadback=str(work/'resources-after.json'), fmgOwnerReport=str(work/'fmg-owner-report.json'),
               status='ENGINEERING_PASS_GAMEPLAY_PENDING', gameLaunched=False)
    save(work/'golden-seed-ids.json', ids)
    save(content/'golden-seed-ids.json', ids)
    (work/'abyss_golden_seed.h').write_text(
        '// Generated from verified allocation and serialized Golden Seed content.\n#pragma once\n#include <cstdint>\n'
        f'namespace abyss {{inline constexpr std::uint32_t kGoldenSeedGoods={args.goods_id}u;}}\n', encoding='utf-8')
    print(f'GOLDEN_SEED_CONTENT_PASS goods={args.goods_id} reused_native_icon={args.icon_id} exact_fmg_entries=6')

if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--content', type=Path, required=True)
    parser.add_argument('--target', type=Path, required=True)
    parser.add_argument('--reservations', type=Path, required=True, help='Local verified allocation report (JSON)')
    parser.add_argument('--goods-id', type=int, default=7500100)
    parser.add_argument('--icon-id', type=int, default=431)
    build(parser.parse_args())
