"""restore the original Golden Seed icon on the independent usable row.
The source candidate is immutable. Only one field of Goods7500100 may differ.
"""
from pathlib import Path
from local_inputs import CLI, DEFS, effective_file, resolve_pwsh
import argparse,shutil
from phase2_common import Inputs,read_json,save_json,sha256
from repair_native_reward_items import TOOL,run,expected_row

def build(a):
 source,target,work=a.source.resolve(),a.target.resolve(),a.work.resolve()
 if work.exists():raise ValueError('New output directory required')
 proof=read_json(a.icon_source)
 if proof['game']!='er' or proof['param']!='EquipParamGoods' or len(proof['rows'])!=1 or proof['rows'][0]['id']!=10010:raise ValueError('Original Golden Seed row proof required')
 if sha256(Path(proof['regulation']))!=proof['regulationSha256'].lower():raise ValueError('Original regulation changed after its read-only export')
 icon=[c['value'] for c in proof['rows'][0]['cells'] if c['internalName']=='iconId']
 if len(icon)!=1 or not isinstance(icon[0],int) or icon[0]<=0:raise ValueError('Missing original icon field')
 icon=icon[0];seed=7500100
 before=Inputs(source/'raw-stage2');input_reg=source/'delta/regulation.bin';input_hash=sha256(input_reg)
 if before.manifest['regulationSha256']!=input_hash:raise ValueError('Input content/raw identity mismatch')
 if before.value('EquipParamGoods',seed,'iconId')==icon:raise ValueError('Source already has original icon; use an explicit no-change review')
 changes={'iconId':icon};cli=CLI;defs=DEFS
 work.mkdir(parents=True);(work/'delta').mkdir()
 # Reuse unchanged event/lots/mutation evidence, not a new gameplay claim.
 for name in ('event-consumer-tests.json','event-merge.json','field-direction.md','run-model.json','mutation-caps.json','extra-boss-map.json'):
  shutil.copyfile(source/name,work/name)
 event=source/'delta/event/common.emevd.dcx'
 if read_json(work/'event-merge.json')['outputSha256']!=sha256(event):raise ValueError('Unchanged event evidence mismatch')
 (work/'delta/event').mkdir();shutil.copyfile(event,work/'delta/event/common.emevd.dcx')
 operations=[dict(type='cloneMatchingRow',targetParam='EquipParamGoods',sourceParam='EquipParamGoods',sourceRowId=seed,
  sourceFieldMatches=before.fields('EquipParamGoods',seed,changes),targetRowId=seed,targetRowName=before.names['EquipParamGoods'][seed],allowDuplicateTargetId=True,
  insertion='after-target-id-group',fieldOverrides=changes),dict(type='removeRow',targetParam='EquipParamGoods',rowId=seed,occurrence=0,
  expectedFields=before.fields('EquipParamGoods',seed,changes))]
 save_json(work/'param-apply.json',dict(schemaVersion=2,conflictPolicy='error',expectedInputSha256=input_hash,operations=operations))
 output=work/'delta/regulation.bin'
 run([cli,'apply','--input',input_reg,'--output',output,'--config',work/'param-apply.json','--schema-dir',defs,'--report',work/'param-apply-report.json'],work/'param-apply.log')
 run([cli,'audit','--before',input_reg,'--after',output,'--schema-dir',defs,'--report',work/'param-audit.json'],work/'param-audit.log')
 tables=','.join(t['name'] for t in before.manifest['tables'])
 run([a.exporter,output,defs,work/'raw-stage2',tables],work/'param-export.log')
 after=Inputs(work/'raw-stage2');audit=read_json(work/'param-audit.json')
 if audit['auditErrors'] or audit['afterSha256'].lower()!=sha256(output):raise ValueError('Serialized PARAM audit failed')
 checked=0
 for name,param in before.params.items():
  if set(param.rows)!=set(after.params[name].rows) or before.names[name]!=after.names[name]:raise ValueError('Row identities or names changed: '+name)
  for row in param.rows:
   count=len(param.duplicates.get(row,[param.rows[row]]));current=len(after.params[name].duplicates.get(row,[after.params[name].rows[row]]))
   if count!=current:raise ValueError('Row occurrence count changed')
   for occurrence in range(count):
    expected=expected_row(before,name,row,changes) if name=='EquipParamGoods' and row==seed else before.row_bytes(name,row,occurrence)
    if expected!=after.row_bytes(name,row,occurrence):raise ValueError(f'Unexpected row byte delta {name}/{row}/{occurrence}')
    checked+=1
 old={(m['id'],m['name']):m['sha256'] for m in before.manifest['allMembers']};new={(m['id'],m['name']):m['sha256'] for m in after.manifest['allMembers']}
 changed=[name.replace('\\','/').split('/')[-1] for (mid,name),digest in old.items() if new.get((mid,name))!=digest]
 if old.keys()!=new.keys() or changed!=['EquipParamGoods.param']:raise ValueError('Unexpected binder changes')
 seed_fields=after.fields('EquipParamGoods',seed,('iconId','refCategory','goodsUseAnim','maxNum','isEquip','isAutoEquip','isConsume','isRemoveItem_forGameClear','refId_default','refId_1','level2RefId','level2RefId_1','level3RefId','level3RefId_1'))
 if any(seed_fields[f]!=-1 for f in ('refId_default','refId_1','level2RefId','level2RefId_1','level3RefId','level3RefId_1')):raise ValueError('Seed may not carry another SpEffect reference')
 if seed_fields['maxNum']!=1 or seed_fields['isAutoEquip'] or seed_fields['goodsUseAnim']!=65 or not seed_fields['isEquip']:raise ValueError('Existing manual-use contract changed')
 atlas=effective_file(target,'menu/01_common_h.sblytbnd.dcx')
 if not atlas:raise ValueError('Effective native item atlas not found')
 text_files=[];resource_reports=[]
 for language in ('zhocn','engus'):
  physical=f'msg/{language}/item_dlc01.msgbnd.dcx';original=source/'delta'/physical
  out=work/'delta'/physical;out.parent.mkdir(parents=True,exist_ok=True);shutil.copyfile(original,out)
  report_path=work/f'{language}-native-seed-resource-readback.json'
  run([resolve_pwsh(),'-NoProfile','-File',TOOL/'tools/inspect_seed_resources.ps1','-ItemPath',out,'-IconPath',atlas,'-ReportPath',report_path,'-IconId',icon,'-GoodsId',seed],work/f'{language}-native-seed-resource.log')
  resources=read_json(report_path)
  if resources['status']!='PASS' or not resources['icons'] or len(resources['members'])!=6:raise ValueError('Missing original icon or actual FMG consumers')
  for m in resources['members']:
   is_name='GoodsName' in m['memberName'];expected=('黄金种子' if is_name else '使用后，获得潜在能力') if language=='zhocn' else ('Golden Seed' if is_name else 'Use to acquire a latent power.')
   if len(m['entries'])!=1 or m['entries'][0]['id']!=seed or m['entries'][0]['text']!=expected:raise ValueError('Exact seed text mismatch: '+m['memberName'])
  if sha256(original)!=sha256(out):raise ValueError('Unchanged text binder changed')
  report=work/f'{language}-text-readback.json';save_json(report,dict(status='PASS',scope='BYTE_IDENTICAL_V10R1_TEXT_WITH_EXACT_SEED_ROW_READBACK',input=str(original),output=str(out),physicalPath=physical,inputSha256=sha256(original),outputSha256=sha256(out),nativeSeedResourceReadback=str(report_path)))
  text_files.append(dict(physicalPath=physical,output=str(out),outputSha256=sha256(out),readback=str(report)))
  resource_reports.append(str(report_path))
 ids=read_json(source/'phase2a-ids.json');ids['goldenSeed'].update(iconId=icon,iconSourceGame='ER',iconSourceGoods=10010,opening='native carry constructor + usable slot; no delayed positive quantity',description='使用后，获得潜在能力')
 save_json(work/'phase2a-ids.json',ids);shutil.copyfile(a.icon_source,work/'original-golden-seed-row.json')
 result=dict(status='PASS',scope='V10R2_SINGLE_FIELD_ORIGINAL_GOLDEN_SEED_ICON',inputSha256=input_hash,outputSha256=sha256(output),
  existingRowsByteChecked=checked,changedMembers=changed,onlyChangedFields={'EquipParamGoods/7500100':['iconId']},seedFields=seed_fields,
  sourceIconId=icon,sourceGoodsId=10010,sourceRegulationSha256=proof['regulationSha256'].lower(),
  effectiveAtlas=str(atlas),effectiveAtlasSha256=sha256(atlas),resourceReadbacks=resource_reports,
  gameplayEvidence='PENDING_USER_PLAYTEST',gameLaunched=False,networkUsed=False)
 save_json(work/'param-semantic-readback.json',result);save_json(work/'generation-report.json',result)
 save_json(work/'content-files-report.json',dict(status='PASS',regulationSha256=sha256(output),files=text_files))
 print(f'NATIVE_OPENING_CONTENT_PASS original_icon={icon} unchanged_rows_checked={checked} changed_fields=1')
if __name__=='__main__':
 parser=argparse.ArgumentParser()
 for name in ('source','target','work','icon-source','exporter'):parser.add_argument('--'+name,type=Path,required=True)
 build(parser.parse_args())
