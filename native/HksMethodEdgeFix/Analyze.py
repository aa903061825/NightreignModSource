"""Offline bounded lifetime-ring reader; matching addresses alone do not prove a writer."""
from pathlib import Path
import argparse,json,struct,hashlib
from ReadHistory import analyze_history
HEADER=144; EVENT=496; CAPACITY=65536
HASH='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
def read(path):return json.loads(path.read_text(encoding='utf-8-sig'))
def cstring(data):return data.split(b'\0',1)[0].decode('utf8',errors='replace')
def analyze(path,capture=None,references=None):
 b=path.read_bytes()
 if len(b)<HEADER or cstring(b[:16])!='NRHKSLIFE1':raise ValueError('invalid ring identity/length')
 schema,size,capacity,pid=struct.unpack_from('<4I',b,16)
 born,base,total,unreadable=struct.unpack_from('<4Q',b,32)
 state,repairs=struct.unpack_from('<2I',b,64)
 image_hash=cstring(b[72:144])
 if (schema,size,capacity) not in [(1,496,CAPACITY),(2,1024,CAPACITY),(3,1024,4096)] or image_hash!=HASH:raise ValueError('unsupported ring schema/image')
 if len(b)!=HEADER+capacity*size:raise ValueError('invalid ring length')
 if capture and (pid!=capture['processId'] or born!=capture['creationTime']):raise ValueError('capture PID/creation mismatch')
 targets=set()
 if capture:targets.add(int(capture['registers']['rbx'],16))
 if references:
  for r in references['records']:
   if r['tag']==9:targets.add(int(r['objectCandidate'],16))
 events=[];invalid=0;kinds={}
 for seq in range(max(1,total-capacity+1),total+1):
  data=b[HEADER+((seq-1)%capacity)*size:HEADER+((seq-1)%capacity+1)*size]
  commit,sequence,tick,obj,method,owner,caller=struct.unpack_from('<7Q',data)
  tid,kind,chunk,flags=struct.unpack_from('<4I',data,56)
  if commit!=seq or sequence!=seq:invalid+=1;continue
  kinds[str(kind)]=kinds.get(str(kind),0)+1
  if targets and obj not in targets and method not in targets:continue
  if not targets and len(events)>=8:continue
  event={'sequence':seq,'tick':tick,'tid':tid,'kind':{1:'closure-created',2:'chunk-destroy-enter',3:'closure-create-enter',4:'method-mark-enter',5:'method-mark-return',6:'closure-visit-enter',7:'closure-visit-return',8:'method-edge-repair-enter',9:'method-edge-repair-return'}.get(kind,'unknown'),'chunkType':chunk,'object':hex(obj),'method':hex(method),'owner':hex(owner),'caller':hex(caller),'callerRva':hex(caller-base) if base and base<=caller<base+0x10000000 else None,'readFlags':flags,'source':cstring(data[304:400]),'name':cstring(data[400:496]),'objectBytes':data[72:152].hex(),'methodBytes':data[152:232].hex(),'debugBytes':data[232:304].hex()}
  if schema>=2:
   manager,read_gc=struct.unpack_from('<QI',data,496)
   event.update(memoryManager=hex(manager),gcRead=read_gc,managerBytes=data[512:1024].hex())
   if read_gc:event.update(allocationColor=struct.unpack_from('<I',data,512+0x10)[0],gcControlFirstWords=list(struct.unpack_from('<4I',data,512+0x58)))
  events.append(event)
 return {'status':'PASS','schema':schema,'capacity':capacity,'pid':pid,'creationTime':born,'imageBase':hex(base),'totalEvents':total,'overwrittenEvents':max(0,total-capacity),'invalidOrUncommitted':invalid,'unreadableEvents':unreadable,'state':state,'methodEdgeRepairs':repairs,'kindCounts':kinds,'matchedEvents':events,'ringSha256':hashlib.sha256(b).hexdigest(),'historicalWriterProven':False,'limits':['Events before hook installation unavailable','Circular history can overwrite old events','Destroy-enter is observed before destructor completion','Snapshot of other game threads is not atomic','Addresses may be reused; compare sequence, method bytes and cached closure fields']}
def main():
 p=argparse.ArgumentParser();p.add_argument('--events',type=Path);p.add_argument('--history',type=Path);p.add_argument('--capture',type=Path);p.add_argument('--references',type=Path);p.add_argument('--output',type=Path,required=True);p.add_argument('--fixture',action='store_true');p.add_argument('--history-fixture',action='store_true');a=p.parse_args()
 if not a.events and not a.history:p.error('--events or --history required')
 capture=read(a.capture) if a.capture else None
 result=analyze(a.events,capture,read(a.references) if a.references else None) if a.events else analyze_history(a.history,capture)
 if a.events and a.history:
  durable=analyze_history(a.history,capture)
  if any(result[k]!=durable[k] for k in ('pid','creationTime','imageBase')):raise ValueError('event/history identity mismatch')
  result['objectHistory']=durable
 if a.fixture:
  assert result['totalEvents']==(68008 if result['schema']>=2 else 68004) and result['invalidOrUncommitted']==0 and result['kindCounts']=={'2':result['capacity']} and result['state']==2
  first=analyze(a.events.with_name('first-events.bin'))
  assert first['totalEvents']==4 and first['matchedEvents'][0]['kind']=='closure-create-enter'
  assert first['matchedEvents'][1]['source']=='fixture_c0000.hks' and first['matchedEvents'][1]['readFlags']==31
  assert first['matchedEvents'][2]['chunkType']==5 and first['matchedEvents'][3]['readFlags']==1
  if result['schema']>=2:
   phases=analyze(a.events.with_name('phase-events.bin'))
   es=phases['matchedEvents'];assert len(es)==8 and phases['totalEvents']==8
   assert es[4]['kind']=='method-mark-enter' and es[5]['kind']=='method-mark-return'
   assert es[4]['objectBytes'][:2]=='14' and es[5]['objectBytes'][:2]=='15'
   assert es[6]['kind']=='closure-visit-enter' and es[7]['kind']=='closure-visit-return'
   assert es[1]['gcRead']==es[2]['gcRead']==es[6]['gcRead']==1
   assert es[1]['managerBytes']==es[2]['managerBytes']==es[6]['managerBytes']
  try:analyze(a.events,{'processId':0,'creationTime':0})
  except ValueError:pass
  else:raise AssertionError('wrong PID not rejected')
  if a.history:
   durable=result['objectHistory'];assert durable['invalidOrUncommittedEntries']==durable['invalidOrUncommittedAnomalies']==0 and durable['updates']==68008 and durable['state']==2
   assert any(e['type']==4 and e['creationHookObserved'] and e['firstValidObservation']['sequence']==2 for e in durable['matchedEntries'])
   assert any(e['type']==5 and e['firstValidObservation']['sequence']==1 and e['lastDestroyEnter']['sequence']==68008 for e in durable['matchedEntries'])
 if a.history_fixture:
  assert result['state']==2 and result['updates']>68000 and result['invalidOrUncommittedEntries']==result['invalidOrUncommittedAnomalies']==0
  assert result['droppedLookups']>0 and result['maxProbe']<=256 and result['anomalyCount']==32 and result['droppedAnomalies']>0
  fault=result['matchedAnomalies'][0];assert fault['sequence']==5 and fault['reasonBits']==18
  assert fault['closureHistory']['firstValidObservation']['sequence']==2 and fault['methodHistory']['firstValidObservation']['sequence']==1 and fault['methodHistory']['lastDestroyEnter']['sequence']==4
  assert fault['methodHistory']['firstValidObservation']['source']=='fixture_original_method.hks'
  try:analyze_history(a.history,{'processId':0,'creationTime':0})
  except ValueError:pass
  else:raise AssertionError('wrong history PID not rejected')
 with a.output.open('x',encoding='utf8') as f:json.dump(result,f,ensure_ascii=False,indent=2)
 keys=['status','totalEvents','overwrittenEvents','invalidOrUncommitted','kindCounts'] if a.events else ['status','updates','uniqueAddresses','droppedLookups','anomalyCount']
 print(json.dumps({k:result[k] for k in keys}))
if __name__=='__main__':main()
