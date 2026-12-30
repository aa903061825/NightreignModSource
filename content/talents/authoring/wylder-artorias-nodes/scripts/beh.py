"""beh.py: c0000 graph = head graph + ten states of FookShot_SM (连翻重斩 on the ground and in the air, 狼之猛袭) -> beh/out.hkx.
1 direct states  2 CMSG userData = state index  3 no two machines may share a 16-bit node id (PortKit check)"""
import hashlib,json,subprocess,sys; from pathlib import Path
W=Path(__file__).resolve().parents[1];T=str(Path(__file__).resolve().parents[5] / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe');REG=str(Path(__file__).resolve().parents[5] / 'tools/deps/HavokTypeRegistry20180100_Nightreign.xml')
STATES=[('WylderFlip1',500020,None),('WylderFlip2',500021,None),('WylderFlip3',500022,None),('WylderFlipW',500023,'a318_500020'),('WylderAirFlip',500030,None),('WylderAirFlipLand',500031,None),('WylderWolf',500040,None),('WylderAirWolf',500041,None),('WylderAirWolfLand',500042,None),('WylderWolfFlame',500024,'a900_500020')]      # name, a318 action, the clip if it is another one's
if __name__=='__main__':
    sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest(); B=W/'beh'; RS=sha(REG)
    def run(*a):
        r=subprocess.run([T,*map(str,a)],capture_output=True,text=True,encoding='utf-8',errors='replace'); print(a[0],r.returncode,(r.stdout+r.stderr).strip()[-400:]); assert r.returncode==0
    def step(cmd,src,dst,pol,tag):
        (B/dst).unlink(missing_ok=True); (B/(dst+'.pending')).unlink(missing_ok=True); pol=dict(ExpectedRegistrySha256=RS,ExpectedInputSha256=sha(B/src),**pol); (B/f'{tag}.json').write_text(json.dumps(pol,indent=1),'utf-8'); run(cmd,REG,B/src,B/f'{tag}.json',B/dst,B/f'{tag}-report.json')
    c=json.load(open(B/'chains.json')); assert c['InputSha256']==sha(B/'in.hkx')
    cen=[r for r in c['SelectedMachineUserDataCensus'] if r['Machine']=='FookShot_SM']; ids={r['m_stateId'] for r in cen}; assert not ids&set(range(12,12+len(STATES))),ids
    def route(k,s,num,clip):
        phys=clip or f'a318_{num}'; p=W/('anim/native' if phys[:4] in('a825','a900') else 'anim/enc')/f'{phys}.hkx'
        return dict(Machine='FookShot_SM',TemplateStateId=8,TemplateStateName='FookShotAdditionalAttack',TemplateEvent='W_FookShotAdditionalAttack',SourceCmsg='FookShotAdditionalAttack_00_CMSG',TemplateClip='a900_500020_hkx_AutoSet_00',NewStateId=12+k,NewStateName=s,NewEvent='W_'+s,LogicalAnimation=f'a318_{num}',PhysicalAnimation=phys,PhysicalPath=str(p),PhysicalSha256=sha(p),CollapsibleManualNames=['FookShotAdditionalAttack Selector'],ExpectedSourceOffsetType=11,ExpectedSourceAnimId=500020)
    step('direct-event-cmsg-routes-v2','in.hkx','s1.hkx',dict(Schema='EldenNR.CmsgDirectEventRoutes.v2',Routes=[route(k,*s) for k,s in enumerate(STATES)]),'p1')
    (B/'sel1.json').write_text(json.dumps([s[0] for s in STATES])); run('dump-state-chains',REG,B/'s1.hkx',B/'sel1.json',B/'chains1.json')
    rows=[r for r in json.load(open(B/'chains1.json'))['SelectedMachineUserDataCensus'] if r['StateName'].startswith('Wylder')]; assert len(rows)==len(STATES); print([(r['StateName'],r['Cmsg'],r['StateArrayIndex'],r['UserData']) for r in rows])
    fix=[dict(Machine=r['Machine'],State=r['StateName'],Cmsg=r['Cmsg'],ExpectedStateArrayIndex=r['StateArrayIndex'],ExpectedUserData=r['UserData']) for r in rows if not r['MatchesStateArrayIndex']]
    step('repair-cmsg-state-bindings','s1.hkx','s2.hkx',dict(Schema='EldenNR.CmsgStateBindingRepair.v1',Bindings=fix),'p2')
    (B/'out.hkx').write_bytes((B/'s2.hkx').read_bytes())
    r=subprocess.run([sys.executable,str(Path(__file__).resolve().parents[5] / 'tools/EldenNR-PortKit/behavior_node_ids.py'),str(B/'out.hkx')],capture_output=True,text=True); print(r.stdout[-600:],r.stderr[-300:]); assert r.returncode==0
