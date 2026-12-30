import hashlib,json,subprocess,sys; from pathlib import Path
W=Path(__file__).resolve().parents[1];T=str(Path(__file__).resolve().parents[5] / 'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe');REG=str(Path(__file__).resolve().parents[5] / 'tools/deps/HavokTypeRegistry20180100_Nightreign.xml')
STATES=[('WylderToss',500050,None)]
if __name__=='__main__':
    sha=lambda p:hashlib.sha256(Path(p).read_bytes()).hexdigest(); B=W/'beh'; RS=sha(REG)
    def run(*a):
        r=subprocess.run([T,*map(str,a)],capture_output=True,text=True,encoding='utf-8',errors='replace'); print(a[0],r.returncode,(r.stdout+r.stderr).strip()[-400:]); assert r.returncode==0
    def step(cmd,src,dst,pol,tag):
        (B/dst).unlink(missing_ok=True); (B/(dst+'.pending')).unlink(missing_ok=True); pol=dict(ExpectedRegistrySha256=RS,ExpectedInputSha256=sha(B/src),**pol); (B/f'{tag}.json').write_text(json.dumps(pol,indent=1),'utf-8'); run(cmd,REG,B/src,B/f'{tag}.json',B/dst,B/f'{tag}-report.json')
    c=json.load(open(B/'chains.json')); assert c['InputSha256']==sha(B/'in.hkx')
    cen=[r for r in c['SelectedMachineUserDataCensus'] if r['Machine']=='FookShot_SM']; ids={r['m_stateId'] for r in cen}; assert not ids&set(range(25,25+len(STATES))),ids
    def route(k,s,num,clip):
        phys=clip or f'a318_{num}'; p=W/('anim/native' if phys[:4] in('a825','a900') else 'anim/enc')/f'{phys}.hkx'
        return dict(Machine='FookShot_SM',TemplateStateId=8,TemplateStateName='FookShotAdditionalAttack',TemplateEvent='W_FookShotAdditionalAttack',SourceCmsg='FookShotAdditionalAttack_00_CMSG',TemplateClip='a900_500020_hkx_AutoSet_00',NewStateId=25+k,NewStateName=s,NewEvent='W_'+s,LogicalAnimation=f'a318_{num}',PhysicalAnimation=phys,PhysicalPath=str(p),PhysicalSha256=sha(p),CollapsibleManualNames=['FookShotAdditionalAttack Selector'],ExpectedSourceOffsetType=11,ExpectedSourceAnimId=500020)
    step('direct-event-cmsg-routes-v2','in.hkx','s1.hkx',dict(Schema='EldenNR.CmsgDirectEventRoutes.v2',Routes=[route(k,*s) for k,s in enumerate(STATES)]),'p1')
    (B/'sel1.json').write_text(json.dumps([s[0] for s in STATES])); run('dump-state-chains',REG,B/'s1.hkx',B/'sel1.json',B/'chains1.json')
    rows=[r for r in json.load(open(B/'chains1.json'))['SelectedMachineUserDataCensus'] if r['StateName']=='WylderToss']; assert len(rows)==len(STATES); print([(r['StateName'],r['Cmsg'],r['StateArrayIndex'],r['UserData']) for r in rows])
    fix=[dict(Machine=r['Machine'],State=r['StateName'],Cmsg=r['Cmsg'],ExpectedStateArrayIndex=r['StateArrayIndex'],ExpectedUserData=r['UserData']) for r in rows if not r['MatchesStateArrayIndex']]
    if fix: step('repair-cmsg-state-bindings','s1.hkx','s2.hkx',dict(Schema='EldenNR.CmsgStateBindingRepair.v1',Bindings=fix),'p2')
    (B/'out.hkx').write_bytes((B/('s2.hkx' if fix else 's1.hkx')).read_bytes())
    r=subprocess.run([sys.executable,str(Path(__file__).resolve().parents[5] / 'tools/EldenNR-PortKit/behavior_node_ids.py'),str(B/'out.hkx')],capture_output=True,text=True); print(r.stdout[-600:],r.stderr[-300:]); assert r.returncode==0

