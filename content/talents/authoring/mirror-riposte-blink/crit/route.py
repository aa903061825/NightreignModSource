"""crit/graph/head.hkx -> crit/graph/out.hkx: EldenNRNativeCriticalRoute 3 (staff) and 4 (seal) on the six critical selectors and the fallback one.
Logical clips a041_0317xx (staff) / a041_0318xx (seal), physical clips the dagger's a023_0317xx. py -3 crit/route.py [n selectors]"""
import hashlib, json, subprocess, sys, re, time
from pathlib import Path
K = Path(__file__).resolve().parent; G = K / 'graph'; P = Path(__file__).resolve().parents[5]; R = P / 'tools/deps/HavokTypeRegistry20180100_Nightreign.xml'; DLL = P / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.dll'
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()
case = re.search(r'Hash\(string \w+\)\s*=>\s*([^;]+);', (P / 'tools/HavokGraphMergeTool/CmsgOffsetWrapper.cs').read_text('utf-8')); fix = str.upper if 'ToLower' not in case.group(1) else str
PHYS = {31700: 'a023_031700', 31710: 'a023_031710', 31720: 'a023_031720', 31730: 'a023_031720', 31750: 'a023_031750', 31760: 'a023_031760'}
CLIP = {31700: 'a023_031700_hkx_AutoSet_00', 31710: 'a023_031710_hkx_AutoSet_00', 31720: 'a023_031720_hkx_AutoSet_00', 31730: 'a023_031730_hkx_AutoSet_00', 31750: 'a023_031750.hkx', 31760: 'a023_031760.hkx'}
tree = json.loads((G / 'tree-throw.json').read_text('utf-8')); kids = {}
def walk(n):
    if n.get('kids') and n.get('name', '').endswith('_CMSG__ExecutorVariant_ExactRouteSwitch'): kids[n['name']] = [x['name'] for x in n['kids'] if x['via'].startswith('m_generators[')]
    for k in n.get('kids') or []: walk(k)
for s in tree['states']: walk(s['tree'])
jobs = [(f'Throw{i}_CMSG', i) for i in PHYS] + [('ThrowErrorHandling_CMSG', 31700)]; jobs = jobs[:int(sys.argv[1])] if len(sys.argv) > 1 else jobs
src = G / 'head.hkx'; reps = []
for f in [G / 'out.hkx', *G.glob('step-*'), *G.glob('policy-*'), *G.glob('report-*')]: f.unlink(missing_ok=True)
for n, (node, i) in enumerate(jobs):
    t0 = time.time(); hkx = K / f'hkx/{PHYS[i]}.hkx'; sel = node + '__ExecutorVariant_ExactRouteSwitch'; suffix = '_MirrorCrit20261227' + ('E' if node.startswith('ThrowError') else ''); out = G / f'step-{n}.hkx'
    route = lambda k, logical: dict(Selector=k, LogicalAnimation=f'a041_{logical:06d}', PhysicalAnimation=PHYS[i], TemplateNode=node, TemplateClip=CLIP[i], PhysicalPath=str(hkx), PhysicalSha256=fix(sha(hkx)))
    policy = dict(Schema='EldenNR.CmsgManualSelectorRoutes.v1', ExpectedRegistrySha256=fix(sha(R)), ExpectedInputSha256=fix(sha(src)), SelectorName=sel, VariableName='EldenNRNativeCriticalRoute', ExpectedChildren=kids[sel], NameSuffix=suffix, AllowNestedSource=True,
        Nodes=[dict(Name=node, ExpectedOffsetType=16, ExpectedAnimationId=i, PermitStageRemap=True, Routes=[route(3, i), route(4, i + 100)])])
    (G / f'policy-{n}.json').write_text(json.dumps(policy, indent=1) + '\n', 'utf-8')
    r = subprocess.run(['dotnet', str(DLL), 'append-manual-selector-cmsg-routes', str(R), str(src), str(G / f'policy-{n}.json'), str(out), str(G / f'report-{n}.json')], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding='utf-8')
    print(n, sel, r.returncode, (r.stdout + r.stderr)[-500:].strip(), round(time.time() - t0), 's', flush=True)
    if r.returncode or not out.is_file(): sys.exit(1)
    if n: src.unlink()
    src = out
src.rename(G / 'out.hkx'); print('ROUTE_PASS', len(jobs), 'selectors', sha(G / 'out.hkx')[:8], (G / 'out.hkx').stat().st_size, flush=True)
