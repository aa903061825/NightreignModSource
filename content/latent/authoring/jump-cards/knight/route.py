"""knight/graph/head.hkx -> knight/graph/out.hkx: two private routes behind the item-throw branch of JumpAttack_Start_Falling (JumpAttack_HandCondition 4),
JumpAttack_Land 3 / 4 = the death knight's bolt and leap, one hand / two hands (the black knight's dive had 3 / 4 and these 5 / 6). py -3 knight/route.py"""
import hashlib, json, subprocess
from pathlib import Path
K = Path(__file__).resolve().parent; W = K.parent; G = K / 'graph'; P = Path(__file__).resolve().parents[5]; R = P / 'tools/deps/HavokTypeRegistry20180100_Nightreign.xml'
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest(); H = {'a319_040010': W / 'dk/raw/a319_040010.hkx'}; UP = lambda s: s.upper()
KIDS = ['JumpItemThrowBottle_Start_Falling_CMSG_Scholar20260927_ExactRouteSwitch', 'JumpItemThrowBottle_Start_Falling_LandCMSG', 'JumpItemThrowBottle_Start_Falling_Land_High_CMSG']
route = lambda n, logical, phys='a319_040010': dict(Selector=n, LogicalAnimation=logical, PhysicalAnimation=phys, TemplateNode='JumpItemThrowBottle_Start_Falling_CMSG', TemplateClip='a000_053000_hkx_AutoSet_01', PhysicalPath=str(H[phys]), PhysicalSha256=sha(H[phys]))
import re; case = re.search(r'Hash\(string \w+\)\s*=>\s*([^;]+);', (P / 'tools/HavokGraphMergeTool/CmsgOffsetWrapper.cs').read_text('utf-8')); print('hash form:', case and case.group(1)[:90])
fix = UP if case and 'ToHexString' in case.group(1) and 'ToLower' not in case.group(1) else str
policy = dict(Schema='EldenNR.CmsgManualSelectorRoutes.v1', ExpectedRegistrySha256=fix(sha(R)), ExpectedInputSha256=fix(sha(G / 'head.hkx')), SelectorName='JumpItemThrowBottle_Start_Falling_ConditionSelector', VariableName='JumpAttack_Land',
    ExpectedChildren=KIDS, NameSuffix='_JumpKnight20261226', Nodes=[dict(Name=KIDS[1], ExpectedOffsetType=11, ExpectedAnimationId=53004, PermitStageRemap=True, Routes=[route(3, 'a319_040030'), route(4, 'a319_040031')])])
for r in policy['Nodes'][0]['Routes']: r['PhysicalSha256'] = fix(r['PhysicalSha256'])
(G / 'policy.json').write_text(json.dumps(policy, indent=1) + '\n', 'utf-8')
for f in ('out.hkx', 'out.hkx.pending', 'report.json'): (G / f).unlink(missing_ok=True)
r = subprocess.run(['dotnet', str(P / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.dll'), 'append-manual-selector-cmsg-routes', str(R), str(G / 'head.hkx'), str(G / 'policy.json'), str(G / 'out.hkx'), str(G / 'report.json')], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding='utf-8')
print(r.returncode, (r.stdout + r.stderr)[-900:]); print('out', (G / 'out.hkx').is_file() and sha(G / 'out.hkx')[:8])
