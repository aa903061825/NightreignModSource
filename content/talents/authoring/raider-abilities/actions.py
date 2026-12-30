from layout import *
import struct,tempfile
def ids(items):return [a['id'] for a in items]
def bits(v):return struct.unpack('<i',struct.pack('<f',v))[0]
def segments(a):
 cursor=0
 for e in sorted((e for e in a['events'] if e['type']==608),key=lambda e:e['start']):
  assert cursor<=e['start']<e['end']<=100
  if cursor<e['start']:yield cursor,e['start'],1.,1.,None
  x,y=struct.unpack_from('<ff',bytes.fromhex(e['rawHex']))
  yield e['start'],e['end'],x,y,e
  cursor=e['end']
 if cursor<100:yield cursor,100,1.,1.,None
def build(out):
 base=inputs(out)
 src=out/'source';d=out/'tae';d.mkdir(exist_ok=True)
 lib={}; sources=[]
 for g in [729,888,904]:
  f=src/f'a{g}.tae';lib[g]=dump(f,d/'dump.json')
  sources.append(dict(id=str(g),path=str(f),sha256=sha(f),binder=False))
 def ref(g,s,e):return dict(source=str(g),action=s,index=e['index'],type=e['type'],parameterSha256=e['rawSha256'])
 speed,=[e for e in lib[729][800066]['events'] if e['type']==608]
 assert speed['start']==0 and speed['end']==100 and struct.unpack_from('<ff',bytes.fromhex(speed['rawHex']))==(2.,2.)
 actions=[]
 for i,n,g,s,off,t,phys in plans():
  assert i not in lib[729]
  a=lib[g][s];physid=int(phys[1:4])*1000000+int(phys[5:])
  if g!=904:assert a['miniHeader']['importsHKX'] and a['miniHeader']['importHKXSourceAnimID']==physid
  ev=[];replaced=0
  for e in a['events']:
   if g==888 and e['type']==608:continue
   v=ref(g,s,e)
   if g!=888 and e['type']==2 and struct.unpack_from('<i',bytes.fromhex(e['rawHex']),8)[0]==6220:
    v['patches']=[dict(offset=8,before=6220,after=6994)];replaced+=1
   ev.append(v)
  if g==888:
   for start,end,x,y,origin in segments(a):
    if origin:
     v=ref(g,s,origin)
     v['patches']=[dict(offset=k,before=bits(f),after=bits(2*f)) for k,f in [(0,x),(4,y)]]
    else:
     v=ref(729,800066,speed)
     v['timeBits']=dict(start=bits(start),end=bits(end))
    ev.append(v)
  else:assert replaced==1
  actions.append(dict(id=i,physicalAnimationId=physid,animationFileName=phys+'.hkt',importsHKX=True,loop=a['miniHeader']['isLoopByDefault'],events=ev))
 subset=d/'subset.tae';full=d/'a729.tae'
 deps=P/'tools/TaeEventDump/bin/Release/net8.0'
 write(d/'request.json',dict(schemaVersion=1,oodlePath=str(deps/'oo2core_9_win64.dll'),soulsFormatsAssembly=str(deps/'SoulsFormats.dll'),sources=sources,outputs=[dict(path=str(subset),headerSource='729',internalId=2729,actions=actions)],reportPath=str(d/'build.json')))
 if not subset.exists():run('pwsh','-NoProfile','-File',P/'tools/EldenNR-TaeSourceAdapter/Invoke-TaePlannedBuild.ps1','-RequestPath',d/'request.json',log=d/'build.log')
 if not full.exists():run(P/'tools/TaeMergeTool/bin/Release/net8.0/TaeMergeTool.exe','selectiveanimations',subset,src/'a729.tae',full,d/'merge.json',*ids(actions),log=d/'merge.log')
 loaded=dump(full,d/'dump.json')
 assert set(loaded)==set(lib[729])|set(ids(actions))
 # Decoded TAE retains alignment in raw payloads. Compare only padding outside the last nonzero payload byte separately.
 def sig(a,old=False,roar=False,skip=False):
  seq=[];links={}
  for e in a['events']:
   if skip and e['type']==608:continue
   raw=bytes.fromhex(e['rawHex'])
   if old and roar and e['type']==2 and struct.unpack_from('<i',raw,8)[0]==6220:
    raw=raw[:8]+struct.pack('<i',6994)+raw[12:]
   key=e['groupIndex']
   group=(links.setdefault(key,len(links)),a['groups'][key]['groupType'],a['groups'][key]['groupData']) if key is not None and key>=0 else None
   seq.append((e['type'],e['startBits'],e['endBits'],e['unk04'],group,raw.rstrip(b'\0')))
  return seq
 for i,a in lib[729].items():
  z=loaded[i];assert sig(a)==sig(z) and a['miniHeader']==z['miniHeader'] and a['animFileName']==z['animFileName'],i
 proof=[]
 for spec,act in zip(plans(),actions):
  i,n,g,s,off,t,phys=spec;a=lib[g][s];z=loaded[i]
  assert z['miniHeader']['importsHKX'] and z['miniHeader']['importHKXSourceAnimID']==act['physicalAnimationId'] and z['miniHeader']['isLoopByDefault']==a['miniHeader']['isLoopByDefault']
  x,y=sig(a,True,g!=888,g==888),sig(z,skip=g==888)
  assert x==y,(i,len(x),len(y),next(((u,v) for u,v in zip(x,y) if u!=v),None))
  rates=[(e['start'],e['end'],*struct.unpack_from('<ff',bytes.fromhex(e['rawHex']))) for e in z['events'] if e['type']==608]
  if g==888:
   assert rates==[(l,r,2*x,2*y) for l,r,x,y,_ in segments(a)],(i,rates)
   assert len(y)+len(rates)==len(z['events'])
  judges=[(e['type'],e['start'],struct.unpack_from('<i',bytes.fromhex(e['rawHex']),8)[0]) for e in z['events'] if e['type'] in (1,2)]
  proof.append(dict(target=i,source=[g,s],hkx=phys,events=len(z['events']),originalSpeeds=[(l,r,x,y) for l,r,x,y,_ in segments(a)] if g==888 else [],speeds=rates,judges=judges,groupsAndPayloads=True))
  print('TAE',i,g,s,phys,'events',len(y),'608',rates,'judges',len(judges))
 write(d/'readback.json',dict(status='PASS',preserved=len(lib[729]),afterSha256=sha(full),actions=proof))
 print('TAE PASS',len(proof),'original',len(lib[729]),sha(full))
if __name__=='__main__':build(W/sys.argv[1])
