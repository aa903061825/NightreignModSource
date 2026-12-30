"""Extend the two-way stomp switch. Add a dedicated selector-31 leaf under the existing default heavy nodes."""
from layout import *
tool=P/'tools/HavokGraphMergeTool/bin/Release/net8.0/HavokGraphMergeTool.exe'
def build(out):
 b=inputs(out);d=out/'behavior';d.mkdir(exist_ok=True);src=out/'source';before=src/'7000500_c0000.hkx'
 assert 'RaiderStompRoute' in Path(b['names']).read_text('cp932') and 'RaiderFollowupPrivateNativeRoute' in Path(b['names']).read_text('cp932')
 def node(x):
  i,n,g,s,off,t,phys=x
  f=src/'physical'/(phys+'.hkx')
  assert f.is_file()
  route=dict(Selector=i-801000+2 if g!=888 else 31,LogicalAnimation=f'a729_{i:06}',PhysicalAnimation=phys,TemplateNode=n,TemplateClip=t,PhysicalPath=str(f),PhysicalSha256=sha(f),CharacterId='c0000')
  return dict(Name=n,ExpectedOffsetType=off,ExpectedAnimationId=s if g!=729 else 729541000,PermitStageRemap=True,Routes=[route])
 rows=[node(x) for x in plans()]
 pol=dict(Schema='EldenNR.CmsgManualSelectorRoutes.v1',ExpectedRegistrySha256=sha(REG),ExpectedInputSha256=sha(before),SelectorName='SmashAttackStart_CMSG_RaiderCrucibleStomp_ExactRouteSwitch',VariableName='RaiderStompRoute',ExpectedChildren=[x['Name'] for x in rows[:2]],Nodes=rows[:2],NameSuffix='_RaiderRoar')
 write(d/'roar.json',pol);mid=d/'roar.hkx'
 if not mid.exists():
  print(run(tool,'append-manual-selector-cmsg-routes',REG,before,d/'roar.json',mid,d/'roar-rb.json'),flush=True)
 check=load(d/'roar-rb.json');assert check['InputSha256'].lower()==sha(before) and check['OutputSha256'].lower()==sha(mid) and check['AllOriginalGraphFieldsAndSharingPreservedAfterRemovingDeclaredRoutes']
 switch=dict(Schema='EldenNR.CmsgConstantRoutes.v1',ExpectedRegistrySha256=sha(REG),ExpectedInputSha256=sha(mid),VariableName='RaiderFollowupPrivateNativeRoute',VariableTemplate='WeaponChangeType',ManualTemplate='AddFookShotSelector',SelectorCount=32,Nodes=rows[2:],NameSuffix='_RaiderSurge',ReuseExistingVariable=True)
 write(d/'surge.json',switch);final=d/'7000500_c0000.hkx'
 if not final.exists():print(run(tool,'constant-cmsg-routes',REG,mid,d/'surge.json',final,d/'surge-rb.json'),flush=True)
 check=load(d/'surge-rb.json');assert check['InputSha256'].lower()==sha(mid) and check['OutputSha256'].lower()==sha(final) and check['WrappedNodes']==10
 switch.update(ExpectedInputSha256=sha(final))
 write(d/'inspect.json',switch)
 print(run(tool,'inspect-constant-cmsg-routes',REG,final,d/'inspect.json',d/'inspect-rb.json'),flush=True)
 print('GRAPH PASS',sha(final))
if __name__=='__main__':build(W/sys.argv[1])

