"""beh.py: c0000 graph = head graph + three states of FookShot_SM (the claw's follow-up as a charged attack) -> beh/out.hkx.
1 direct states  2 CMSG userData = state index  3 no two machines may share a 16-bit node id (PortKit check)"""
import hashlib, json, subprocess, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent)); from ids import CLIPS
W = Path(__file__).resolve().parents[1]; T = str(Path(__file__).resolve().parents[5] / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe'); REG = str(Path(__file__).resolve().parents[5] / 'tools/deps/HavokTypeRegistry20180100_Nightreign.xml'); FIRST = 22
sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest(); B = W / 'beh'; RS = sha(REG); NAMES = [s for s, _ in CLIPS.values()]
def run(*a):
    r = subprocess.run([T, *map(str, a)], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding='utf-8', errors='replace'); print(a[0], r.returncode, (r.stdout + r.stderr).strip()[-300:], flush=True); assert r.returncode == 0
def step(cmd, src, dst, pol, tag):
    (B / dst).unlink(missing_ok=True); (B / (dst + '.pending')).unlink(missing_ok=True); pol = dict(ExpectedRegistrySha256=RS, ExpectedInputSha256=sha(B / src), **pol); (B / f'{tag}.json').write_text(json.dumps(pol, indent=1), 'utf-8'); run(cmd, REG, B / src, B / f'{tag}.json', B / dst, B / f'{tag}-report.json')
if __name__ == '__main__':
    c = json.load(open(B / 'chains.json')); assert c['InputSha256'] == sha(B / 'in.hkx'); ids = {r['m_stateId'] for r in c['SelectedMachineUserDataCensus'] if r['Machine'] == 'FookShot_SM'}; assert not ids & set(range(FIRST, FIRST + len(CLIPS))), ids
    def route(k, num, s, phys):
        p = W / f'anim/{phys}.hkx'
        return dict(Machine='FookShot_SM', TemplateStateId=8, TemplateStateName='FookShotAdditionalAttack', TemplateEvent='W_FookShotAdditionalAttack', SourceCmsg='FookShotAdditionalAttack_00_CMSG', TemplateClip='a900_500020_hkx_AutoSet_00', NewStateId=FIRST + k, NewStateName=s, NewEvent='W_' + s,
                    LogicalAnimation=f'a318_{num}', PhysicalAnimation=phys, PhysicalPath=str(p), PhysicalSha256=sha(p), CollapsibleManualNames=['FookShotAdditionalAttack Selector'], ExpectedSourceOffsetType=11, ExpectedSourceAnimId=500020)
    step('direct-event-cmsg-routes-v2', 'in.hkx', 's1.hkx', dict(Schema='EldenNR.CmsgDirectEventRoutes.v2', Routes=[route(k, n, *v) for k, (n, v) in enumerate(CLIPS.items())]), 'p1')
    (B / 'sel1.json').write_text(json.dumps(NAMES)); run('dump-state-chains', REG, B / 's1.hkx', B / 'sel1.json', B / 'chains1.json')
    rows = [r for r in json.load(open(B / 'chains1.json'))['SelectedMachineUserDataCensus'] if r['StateName'] in NAMES]; assert len(rows) == len(CLIPS); print([(r['StateName'], r['Cmsg'], r['StateArrayIndex'], r['UserData']) for r in rows])
    step('repair-cmsg-state-bindings', 's1.hkx', 's2.hkx', dict(Schema='EldenNR.CmsgStateBindingRepair.v1', Bindings=[dict(Machine=r['Machine'], State=r['StateName'], Cmsg=r['Cmsg'], ExpectedStateArrayIndex=r['StateArrayIndex'], ExpectedUserData=r['UserData']) for r in rows if not r['MatchesStateArrayIndex']]), 'p2')
    (B / 'out.hkx').write_bytes((B / 's2.hkx').read_bytes())
    r = subprocess.run([sys.executable, str(Path(__file__).resolve().parents[5] / 'tools/EldenNR-PortKit/behavior_node_ids.py'), str(B / 'out.hkx')], stdin=subprocess.DEVNULL, capture_output=True, text=True); print(r.stdout[-500:], r.stderr[-300:]); assert r.returncode == 0
    (B / 'sel2.json').write_text(json.dumps(NAMES)); run('dump-state-chains', REG, B / 'out.hkx', B / 'sel2.json', B / 'chains2.json')
    d = json.load(open(B / 'chains2.json')); assert all(r['MatchesStateArrayIndex'] for r in d['SelectedMachineUserDataCensus']); print('GRAPH_PASS', sha(B / 'out.hkx')[:12])
