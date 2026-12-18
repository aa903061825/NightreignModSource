"""Bind the native seed-selection detour to one existing chain and exact inputs."""
from pathlib import Path
import argparse, hashlib, json
import pefile

p=argparse.ArgumentParser()
for name in ('exe','regulation','core','selection','out'):p.add_argument('--'+name,required=True)
a=p.parse_args()
out=Path(a.out);out.mkdir(parents=True,exist_ok=True)
data=Path(a.exe).read_bytes();game_sha=hashlib.sha256(data).hexdigest()
assert game_sha=='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
pe=pefile.PE(data=data,fast_load=True)
def at(rva,n):
    o=pe.get_offset_from_rva(rva);return data[o:o+n]
assert at(0x6AEEAB,18)==bytes.fromhex('8B C8 48 3B F9 0F 86 29 03 00 00 45 8B 24 8F 48 8B CE')
assert at(0x6AEEE5,21)==bytes.fromhex('48 8B 05 6C 43 56 03 44 89 A0 48 0B 00 00 41 80 FE 02 0F 94 C0')
selection=json.loads(Path(a.selection).read_text(encoding='utf-8-sig'))
reg_sha=hashlib.sha256(Path(a.regulation).read_bytes()).hexdigest()
assert reg_sha==selection['regulationSha256']
lot=selection['LotResultPlayAreaParam'];assert len(lot)==1
row=lot[0];target=row['id'];fields=row['fields']
assert fields['patternId']==target and fields['extraBossId1']>0 and fields['extraBossId2']<0
flag_rows=selection['LotResultMapPatternFlag']
assert all(r['fields']['patternId']==target for r in flag_rows)
assert sum(r['fields']['eventFlag']==7700 for r in flag_rows)==1
assert not any(r['fields']['eventFlag']==7720 for r in flag_rows)
core_sha=hashlib.sha256(Path(a.core).read_bytes()).hexdigest()
header=('#pragma once\n#include <cstdint>\nnamespace seed_spec {\n'
        f'inline constexpr std::int32_t pattern={target};\n'
        'inline constexpr std::uint32_t patternCount=5200;\n'
        f'inline constexpr const char* gameSha256="{game_sha}";\n'
        f'inline constexpr const char* coreSha256="{core_sha}";\n'
        f'inline constexpr const char* regulationSha256="{reg_sha}";\n}}\n')
(out/'SeedSpec.generated.h').write_text(header,encoding='utf-8')
report={'status':'PASS','gameSha256':game_sha,'coreSha256':core_sha,'regulationSha256':reg_sha,
        'selectionReport':str(Path(a.selection).resolve()),'selectionReportSha256':hashlib.sha256(Path(a.selection).read_bytes()).hexdigest(),
        'selectedOriginalPattern':target,'originalLotRow':row,'originalFlagRows':flag_rows,
        'patchRva':'0x6AEEAB','patchLength':5,'continuationRva':'0x6AEEBA','boundsRva':'0x6AF1DF',
        'fallbackEntriesPreserved':['0x6AEE8B -> 0x6AEEBA','0x6AEE94 -> 0x6AEEBA'],
        'parameterFilesChanged':False,'bossCombinationsChanged':False,'coreDllChanged':False,
        'runtimeValidation':'Runtime chooser requires the exact formal Core and read-only cached target with 7700 and no 7720. Actual Setup_current remains a gameplay readback.'}
(out/'input-binding.json').write_text(json.dumps(report,ensure_ascii=False,indent=2)+'\n',encoding='utf-8')
print(json.dumps({'status':'PASS','pattern':target,'formalCoreSha256':core_sha,'regulationSha256':reg_sha}))
