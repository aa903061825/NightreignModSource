"""c0000 行为图：给 FookShot_SM 加六个只算跳跃攻击的连翻重斩状态。输入 beh/in.hkx 和 anim/<片段>.hkx，输出 beh/out.hkx。
依次加入直连状态、把 CMSG 的 userData 改成状态下标、核对没有两个状态机共用 16 位节点编号。"""
import hashlib, json, subprocess, sys
from pathlib import Path
W = Path(__file__).resolve().parents[1]; R = Path(__file__).resolve().parents[5]; B = W / 'beh'; FIRST = 26
T = str(R / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe'); REG = str(R / 'tools/deps/HavokTypeRegistry20180100_Nightreign.xml')
CLIPS = {500060: ('WylderFlip1Jump', 'a318_500020'), 500061: ('WylderFlip2Jump', 'a318_500021'), 500062: ('WylderFlip3Jump', 'a318_500022'),
         500063: ('WylderFlipWJump', 'a318_500020'), 500070: ('WylderAirFlipJump', 'a318_500030'), 500071: ('WylderAirFlipLandJump', 'a318_500031')}
NAMES = [s for s, _ in CLIPS.values()]; sha = lambda p: hashlib.sha256(Path(p).read_bytes()).hexdigest()


def run(*a):
    r = subprocess.run([T, *map(str, a)], stdin=subprocess.DEVNULL, capture_output=True, text=True, encoding='utf-8', errors='replace')
    print(a[0], r.returncode, (r.stdout + r.stderr).strip()[-300:], flush=True)
    assert r.returncode == 0


def step(cmd, src, dst, policy, tag):
    (B / dst).unlink(missing_ok=True)
    policy = dict(ExpectedRegistrySha256=sha(REG), ExpectedInputSha256=sha(B / src), **policy)
    (B / f'{tag}.json').write_text(json.dumps(policy, indent=1), 'utf-8')
    run(cmd, REG, B / src, B / f'{tag}.json', B / dst, B / f'{tag}-report.json')


def chains(graph, names, tag):
    (B / f'{tag}-names.json').write_text(json.dumps(names))
    run('dump-state-chains', REG, B / graph, B / f'{tag}-names.json', B / f'{tag}.json')
    return json.loads((B / f'{tag}.json').read_text('utf-8'))['SelectedMachineUserDataCensus']


def route(k, num, state, clip):
    p = W / f'anim/{clip}.hkx'
    return dict(Machine='FookShot_SM', TemplateStateId=8, TemplateStateName='FookShotAdditionalAttack', TemplateEvent='W_FookShotAdditionalAttack',
                SourceCmsg='FookShotAdditionalAttack_00_CMSG', TemplateClip='a900_500020_hkx_AutoSet_00', NewStateId=FIRST + k, NewStateName=state,
                NewEvent='W_' + state, LogicalAnimation=f'a318_{num}', PhysicalAnimation=clip, PhysicalPath=str(p), PhysicalSha256=sha(p),
                CollapsibleManualNames=['FookShotAdditionalAttack Selector'], ExpectedSourceOffsetType=11, ExpectedSourceAnimId=500020)


if __name__ == '__main__':
    used = {r['m_stateId'] for r in chains('in.hkx', ['WylderFlip1', 'WylderFlip2', 'WylderFlip3', 'WylderFlipW', 'WylderAirFlip', 'WylderAirFlipLand', 'FookShotAdditionalAttack'], 'chains') if r['Machine'] == 'FookShot_SM'}
    assert not used & set(range(FIRST, FIRST + len(CLIPS))), used
    step('direct-event-cmsg-routes-v2', 'in.hkx', 's1.hkx', dict(Schema='EldenNR.CmsgDirectEventRoutes.v2', Routes=[route(k, n, *v) for k, (n, v) in enumerate(CLIPS.items())]), 'routes')
    rows = [r for r in chains('s1.hkx', NAMES, 'chains1') if r['StateName'] in NAMES]
    assert len(rows) == len(CLIPS)
    step('repair-cmsg-state-bindings', 's1.hkx', 'out.hkx', dict(Schema='EldenNR.CmsgStateBindingRepair.v1', Bindings=[
        dict(Machine=r['Machine'], State=r['StateName'], Cmsg=r['Cmsg'], ExpectedStateArrayIndex=r['StateArrayIndex'], ExpectedUserData=r['UserData'])
        for r in rows if not r['MatchesStateArrayIndex']]), 'bindings')
    assert all(r['MatchesStateArrayIndex'] for r in chains('out.hkx', NAMES, 'chains2'))
    r = subprocess.run([sys.executable, str(R / 'tools/EldenNR-PortKit/behavior_node_ids.py'), str(B / 'out.hkx')], capture_output=True, text=True)
    print(r.stdout[-500:], r.stderr[-300:])
    assert r.returncode == 0
