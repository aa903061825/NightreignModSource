"""Author exact three-candidate lots and a reserved hidden red-event marker.

The supplied content is immutable. Existing rows, members and seed FMGs are
preserved except the three declared slot-05 fields in each red extra row.
The native red body rows and every Golden Seed byte remain unchanged.
"""
from __future__ import annotations
import argparse
import shutil
import struct
import subprocess
from pathlib import Path
from local_inputs import CLI, DEFS
from phase2_common import Inputs, TYPES, read_json, save_json, sha256


def run(args: list[str]) -> None:
    subprocess.run(args, check=True, stdout=subprocess.DEVNULL)


def expected_row(inputs: Inputs, table: str, row: int, changes: dict) -> bytes:
    value = bytearray(inputs.row_bytes(table, row))
    for name, replacement in changes.items():
        field = inputs.schemas[table]['fields'][name]
        fmt, at = '<' + TYPES[field['type']][0], field['offset']
        if field.get('bits'):
            original = struct.unpack_from(fmt, value, at)[0]
            mask = ((1 << field['bits']) - 1) << field['bitOffset']
            replacement = (original & ~mask) | (replacement << field['bitOffset'])
        struct.pack_into(fmt, value, at, replacement)
    return bytes(value)


def build(source: Path, work: Path, reservations: Path, original_reservations: Path,
          marker_reservations: Path, export_tool: Path, text_report: Path) -> None:
    source, work = source.resolve(), work.resolve()
    if work.exists():
        raise ValueError('Use a new output directory')
    ids = read_json(source / 'phase2a-ids.json')
    purple, level = ids['lots']['purple'], ids['lots']['levelUp']
    reserved = set()
    for path in (reservations, original_reservations):
        report = read_json(path)
        if report['status'] != 'PASS' or not report['committed']:
            raise ValueError('ID reservation did not pass')
        for result in report['results']:
            allocation = result.get('reservation')
            if allocation and allocation['type'] == 'ItemLotParam_enemy' and allocation['state'] == 'RESERVED':
                reserved.update(range(allocation['start'], allocation['end'] + 1))
    new = read_json(reservations)
    red = next(x['reservation']['start'] for x in new['results']
               if x['requestId'] == 'abyss-v9-red-choice-service')
    groups = {'purple': [purple+i for i in range(3)],
              'levelUp': [level+i for i in range(3)], 'redChoice': [red+i for i in range(3)]}
    additions = groups['purple'][1:] + groups['levelUp'][1:] + groups['redChoice']
    if not set(additions).issubset(reserved):
        raise ValueError('Every new row must be reserved')
    marker_report = read_json(marker_reservations)
    if marker_report['status'] != 'PASS' or not marker_report['committed']:
        raise ValueError('Marker Goods reservation did not pass')
    marker_allocation = next(x['reservation'] for x in marker_report['results']
                             if x['requestId'] == 'abyss-v9-red-event-marker-goods')
    if marker_allocation['type'] != 'EquipParamGoods' or marker_allocation['state'] != 'RESERVED' or \
       marker_allocation['start'] != marker_allocation['end']:
        raise ValueError('Marker requires one exclusive EquipParamGoods ID')
    marker = marker_allocation['start']
    input_reg = source / 'delta/regulation.bin'
    input_hash = sha256(input_reg)
    text = read_json(text_report)
    if text['status'] != 'PASS' or text['regulationSha256'] != input_hash:
        raise ValueError('Seed content does not match the input regulation')
    work.mkdir(parents=True)
    cli = CLI
    defs = DEFS
    tables = ','.join(dict.fromkeys([x['name'] for x in read_json(source/'raw-stage2/manifest.json')['tables']] + ['EquipParamGoods']))
    run([str(export_tool), str(input_reg), str(defs), str(work/'raw-base'), tables])
    before = Inputs(work/'raw-base')
    table = 'ItemLotParam_enemy'
    if marker in before.params['EquipParamGoods'].rows:
        raise ValueError('Reserved marker Goods already exists')
    seed = ids.get('goldenSeed', {}).get('goodsId', 21410000)
    if not 0 < marker < 0x7fffff:
        raise ValueError('Marker Goods ID exceeds native ordinary-item encoding')
    marker_changes = {'maxNum': 1, 'isConsume': 0, 'isOnlyOne': 1, 'rarity': 0}
    # The seed template has no native use/carry SpEffect. The dedicated marker
    # also has no FMG or player grant; Core blocks display/query/collect by ID.
    for field in ('refId_default','refId_1','level2RefId','level2RefId_1',
                  'level3RefId','level3RefId_1','carrySpEffectId','emptySpEffectId'):
        if before.value('EquipParamGoods', seed, field) != -1:
            raise ValueError('Marker template unexpectedly has a native effect')
    operations = []
    for key, rows in groups.items():
        if rows[0]+3 in before.params[table].rows:
            raise ValueError('Choice chain has no terminating physical gap')
        for row in rows:
            if row not in additions:
                continue
            if row in before.params[table].rows:
                raise ValueError('New reserved row is already present')
            operations.append({'type':'cloneMatchingRow', 'targetParam':table, 'sourceParam':table,
                'sourceRowId': purple if key=='purple' else level, 'sourceFieldMatches':{},
                'targetRowId':row, 'targetRowName':f'[Abyss] {key} choice {row-rows[0]+1} / INERT',
                'insertion':'after-target-id-group', 'fieldOverrides':{}})
    candidate_operations = list(operations)
    operations.append({'type':'cloneMatchingRow','targetParam':'EquipParamGoods',
        'sourceParam':'EquipParamGoods','sourceRowId':seed,'sourceFieldMatches':{},
        'targetRowId':marker,'targetRowName':'[AbyssV9] hidden red event marker / never collect',
        'insertion':'after-target-id-group','fieldOverrides':marker_changes})
    red_changes = {'lotItemId05':marker,'lotItemCategory05':1,'lotItemNum05':1}
    red_rows = [ids['lots']['redSmall'], ids['lots']['redLarge']]
    for row in red_rows:
        if len(before.params[table].duplicates.get(row, [before.params[table].rows[row]])) != 1:
            raise ValueError('Red extra Owner is ambiguous')
        if before.value(table,row,'lotItemBasePoint05') != 0:
            raise ValueError('Red marker slot is not inert')
        # Clone immediately after the existing unique occurrence, then remove
        # only that exact original occurrence. This preserves its row position.
        operations.extend([
            {'type':'cloneMatchingRow','targetParam':table,'sourceParam':table,
             'sourceRowId':row,'sourceFieldMatches':{},'targetRowId':row,
             'allowDuplicateTargetId':True,'insertion':'after-target-id-group',
             'fieldOverrides':red_changes},
            {'type':'removeRow','targetParam':table,'rowId':row,'occurrence':0,
             'expectedFields':before.fields(table,row,red_changes)}])
    plan = {'schemaVersion':2,'conflictPolicy':'error','expectedInputSha256':input_hash,'operations':operations}
    save_json(work/'param-apply.json', plan)
    (work/'delta').mkdir()
    output = work/'delta/regulation.bin'
    run([str(cli),'apply','--input',str(input_reg),'--output',str(output),'--config',str(work/'param-apply.json'),
         '--schema-dir',str(defs),'--report',str(work/'param-apply-report.json')])
    run([str(cli),'audit','--before',str(input_reg),'--after',str(output),'--schema-dir',str(defs),
         '--report',str(work/'param-audit.json')])
    run([str(export_tool),str(output),str(defs),str(work/'raw-stage2'),tables])
    after = Inputs(work/'raw-stage2')
    audit = read_json(work/'param-audit.json')
    if audit['auditErrors'] or audit['beforeSha256'].lower()!=input_hash or audit['afterSha256'].lower()!=sha256(output):
        raise ValueError('Official container audit failed')
    checked = 0
    for name, param in before.params.items():
        added = set(additions) if name == table else {marker} if name == 'EquipParamGoods' else set()
        if set(after.params[name].rows) != set(param.rows) | added:
            raise ValueError('Unexpected row inventory change')
        for row in param.rows:
            old = param.duplicates.get(row,[param.rows[row]])
            current = after.params[name].duplicates.get(row,[after.params[name].rows[row]])
            if len(old) != len(current):
                raise ValueError('Existing row occurrence count changed')
            for occurrence in range(len(old)):
                expected = expected_row(before,name,row,red_changes) if name==table and row in red_rows \
                           else before.row_bytes(name,row,occurrence)
                if expected!=after.row_bytes(name,row,occurrence):
                    raise ValueError(f'Existing row changed: {name}/{row}/{occurrence}')
                if name!=table or row not in red_rows:
                    checked += 1
    for op in candidate_operations:
        if before.row_bytes(table,op['sourceRowId']) != after.row_bytes(table,op['targetRowId']):
            raise ValueError('Appended candidate differs from its exact source row')
    if expected_row(before,'EquipParamGoods',seed,marker_changes) != after.row_bytes('EquipParamGoods',marker):
        raise ValueError('Marker Goods differs outside its declared fields')
    old_members = {(x['id'],x['name']):x['sha256'] for x in before.manifest['allMembers']}
    new_members = {(x['id'],x['name']):x['sha256'] for x in after.manifest['allMembers']}
    changed = [name.replace('\\','/').split('/')[-1] for (member,name),value in old_members.items()
               if new_members.get((member,name))!=value]
    if old_members.keys()!=new_members.keys() or sorted(changed)!=['EquipParamGoods.param','ItemLotParam_enemy.param']:
        raise ValueError('Unrelated binder member changed')
    for key, rows in groups.items():
        actual = [r for r in range(rows[0],rows[0]+4) if r in after.params[table].rows]
        if actual!=rows:
            raise ValueError('Native choice chain is not exactly three rows')
        for row in rows:
            weights = [after.value(table,row,f'lotItemBasePoint{i:02}') for i in range(1,9)]
            if weights != [10000,0,0,0,0,0,0,0]:
                raise ValueError('On-disk added reward must remain inert')
            for slot,item in ((2,4200100),(3,4200200),(4,4200600)):
                if after.value(table,row,f'lotItemId{slot:02}')!=item or \
                   after.value(table,row,f'lotItemCategory{slot:02}')!=7 or \
                   after.value(table,row,f'lotItemNum{slot:02}')!=1:
                    raise ValueError('Candidate ability pool/quantity mismatch')
    ids['lots']['redChoice'] = red
    ids['lots']['choiceRows'] = groups
    ids['lots']['redMarkerGoods'] = marker
    ids['lots']['redMarkerSlot'] = 5
    ids['lots']['independentEntryGapAbsentIds'] = [rows[-1]+1 for rows in groups.values()]
    ids['lots'].pop('unusedReservedLot', None)
    save_json(work/'phase2a-ids.json',ids)
    save_json(work/'param-semantic-readback.json',{'status':'PASS','scope':'EXACT_THREE_CANDIDATES_AND_HIDDEN_RED_EVENT_MARKER',
        'inputSha256':input_hash,'outputSha256':sha256(output),'existingRowsByteIdentical':checked,
        'newRows':len(additions)+1,'choiceRows':groups,'inertOnDisk':True,'changedMembers':changed,
        'redMarkerGoods':marker,'redExtraChangedRows':red_rows,'redExtraChangedFields':red_changes,
        'originalRedBodyByteIdentical':[row-1 for row in red_rows],
        'goldenSeedByteIdentical':seed,
        'officialAuditSha256':sha256(work/'param-audit.json'),'blocked':ids['blocked'],
        'gameLaunched':False,'networkUsed':False})
    for name in ('event-consumer-tests.json','event-merge.json','field-direction.md','run-model.json',
                 'mutation-caps.json','extra-boss-map.json'):
        shutil.copyfile(source/name,work/name)
    event = source/'delta/event/common.emevd.dcx'
    if read_json(source/'event-merge.json')['outputSha256']!=sha256(event):
        raise ValueError('Unchanged event payload is unverified')
    (work/'delta/event').mkdir()
    shutil.copyfile(event,work/'delta/event/common.emevd.dcx')
    for file in text['files']:
        if sha256(Path(file['output']))!=file['outputSha256']:
            raise ValueError('Unchanged seed FMG is unverified')
    text['preservedFromRegulationSha256'] = text['regulationSha256']
    text['regulationSha256'] = sha256(output)
    text['preservationEvidence'] = str(work/'param-semantic-readback.json')
    save_json(work/'content-files-report.json',text)
    save_json(work/'generation-report.json',{'status':'PASS','sourceContent':str(source),
        'sourceRegulationSha256':input_hash,'outputSha256':sha256(output),
        'operations':len(operations),'newRows':len(additions)+1,'choiceRows':groups,'redMarkerGoods':marker,
        'unchangedOriginalEvidence':str(source/'generation-report.json'),
        'exportToolSha256':sha256(export_tool),'regulationCliSha256':sha256(cli),'gameLaunched':False})
    if sha256(input_reg)!=input_hash:
        raise ValueError('Immutable input changed during the build')
    print(f'CHOICE_CONTENT_PASS added={len(additions)+1} existing_rows={checked} chains=3 marker={marker} changed_members=2')


if __name__ == '__main__':
    p = argparse.ArgumentParser()
    for name in ('source-content','work','reservations','original-reservations','marker-reservations','export-tool','text-report'):
        p.add_argument('--'+name,required=True,type=Path)
    a = p.parse_args()
    build(a.source_content,a.work,a.reservations,a.original_reservations,a.marker_reservations,a.export_tool,a.text_report)
