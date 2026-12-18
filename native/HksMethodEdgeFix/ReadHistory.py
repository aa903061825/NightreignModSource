"""Read durable keyed HKS history. Observed bindings are not allocator stack traces."""
from pathlib import Path
import hashlib
import struct

HASH='9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a'
HEADER,ENTRY,SNAPSHOT,ANOMALY,CAPACITY,ANOMALIES=192,1152,512,4504,65536,32
KINDS={1:'closure-created',2:'chunk-destroy-enter',3:'closure-create-enter',4:'method-mark-enter',5:'method-mark-return',6:'closure-visit-enter',7:'closure-visit-return',8:'method-edge-repair-enter',9:'method-edge-repair-return'}
REASONS={1:'unreadable-method',2:'wrong-method-type-or-size',4:'closure-method-reference-changed',8:'closure-cache-disagrees-with-method',16:'method-destruction-observed-after-closure-binding',32:'wrong-closure-type-or-size'}
def cstring(b):return b.split(b'\0',1)[0].decode('utf8',errors='replace')
def snapshot(b):
 seq,tick,method,owner,caller,manager=struct.unpack_from('<6Q',b)
 if not seq:return None
 tid,kind,chunk,flags=struct.unpack_from('<4I',b,48)
 gc=list(struct.unpack_from('<4I',b,488));color,read=struct.unpack_from('<2I',b,504)
 return dict(sequence=seq,tick=tick,method=hex(method),owner=hex(owner),caller=hex(caller),memoryManager=hex(manager),tid=tid,kind=KINDS.get(kind,'unknown'),chunkType=chunk,readFlags=flags,objectBytes=b[64:144].hex(),methodBytes=b[144:224].hex(),debugBytes=b[224:296].hex(),source=cstring(b[296:392]),name=cstring(b[392:488]),gcRead=read,allocationColor=color if read else None,gcControlFirstWords=gc if read else None)
def entry(b):
 commit,address,generation,bindings,destroys,mark,mark_tick,gap,gap_tick,gap_method,gap_manager=struct.unpack_from('<11Q',b)
 if not address:return None
 color,typ,flags=struct.unpack_from('<3I',b,104)
 return dict(commit=commit,address=hex(address),observedIncarnation=generation,validBindingObservations=bindings,destroyEnterObservations=destroys,type=typ,flags=flags,creationHookObserved=bool(flags&4),destructionSinceLastValidBinding=bool(flags&2),lastMethodMarkSequence=mark,lastMethodMarkTick=mark_tick,lastMissingEdgeSequence=gap,lastMissingEdgeTick=gap_tick,lastMissingEdgeMethod=hex(gap_method),lastMissingEdgeManager=hex(gap_manager),lastMissingEdgeGcFirstWords=list(struct.unpack_from('<4I',b,88)) if gap else None,lastMissingEdgeAllocationColor=color if gap else None,firstValidObservation=snapshot(b[128:640]),lastDestroyEnter=snapshot(b[640:1152]))
def current_event(b):
 commit,seq,tick,obj,method,owner,caller=struct.unpack_from('<7Q',b)
 tid,kind,chunk,flags=struct.unpack_from('<4I',b,56)
 manager,read_gc=struct.unpack_from('<QI',b,496)
 return dict(commit=commit,sequence=seq,tick=tick,object=hex(obj),method=hex(method),owner=hex(owner),caller=hex(caller),tid=tid,kind=KINDS.get(kind,'unknown'),chunkType=chunk,readFlags=flags,objectBytes=b[72:152].hex(),methodBytes=b[152:232].hex(),debugBytes=b[232:304].hex(),source=cstring(b[304:400]),name=cstring(b[400:496]),memoryManager=hex(manager),gcRead=read_gc,managerBytes=b[512:1024].hex())
def analyze_history(path:Path,capture=None,targets=None):
 b=path.read_bytes()
 if len(b)<HEADER or cstring(b[:16])!='NRHKSHISTORY1':raise ValueError('invalid durable-history identity')
 schema,size,capacity,pid=struct.unpack_from('<4I',b,16)
 born,base,updates,unique,dropped,max_probe,anomaly_count=struct.unpack_from('<7Q',b,32)
 state,anomaly_capacity=struct.unpack_from('<2I',b,88)
 image_hash=cstring(b[96:168]);last_seq=struct.unpack_from('<Q',b,168)[0]
 snapshot_size,anomaly_size=struct.unpack_from('<2I',b,176);dropped_anomalies=struct.unpack_from('<Q',b,184)[0]
 if (schema,size,capacity,anomaly_capacity,snapshot_size,anomaly_size)!=(1,ENTRY,CAPACITY,ANOMALIES,SNAPSHOT,ANOMALY) or image_hash!=HASH:raise ValueError('unsupported durable-history schema/image')
 if len(b)!=HEADER+ENTRY*CAPACITY+ANOMALY*ANOMALIES:raise ValueError('invalid durable-history length')
 if anomaly_count>ANOMALIES or unique>CAPACITY or max_probe>256:raise ValueError('invalid durable-history counters')
 if capture and (pid!=capture['processId'] or born!=capture['creationTime']):raise ValueError('capture PID/creation mismatch')
 targets=set(targets or [])
 if capture:targets.add(int(capture['registers']['rbx'],16))
 anomalies=[];invalid_anomalies=0
 for n in range(anomaly_count):
  off=HEADER+ENTRY*CAPACITY+n*ANOMALY;data=b[off:off+ANOMALY]
  commit,seq,reasons=struct.unpack_from('<3Q',data)
  if not commit or commit!=seq:invalid_anomalies+=1;continue
  event=current_event(data[24:1048])
  if event['commit']!=seq or event['sequence']!=seq:invalid_anomalies+=1;continue
  item=dict(sequence=seq,reasons=[v for k,v in REASONS.items() if reasons&k],reasonBits=reasons,current=event,closureHistory=entry(data[1048:2200]),methodHistory=entry(data[2200:3352]),originalMethodHistory=entry(data[3352:4504]))
  if not targets or int(event['object'],16) in targets or int(event['method'],16) in targets:anomalies.append(item)
 related=set(targets)
 for a in anomalies:
  for k in ('closureHistory','methodHistory','originalMethodHistory'):
   if a[k]:related.add(int(a[k]['address'],16))
 entries=[];invalid_entries=0;observed=0
 for n in range(CAPACITY):
  data=b[HEADER+n*ENTRY:HEADER+(n+1)*ENTRY];commit,address=struct.unpack_from('<2Q',data)
  if not address:continue
  observed+=1
  if not commit:invalid_entries+=1;continue
  first_method=struct.unpack_from('<Q',data,128+16)[0]
  if related and address not in related and first_method not in related:continue
  if not related and len(entries)>=8:continue
  entries.append(entry(data))
 return dict(status='PASS',schema=schema,pid=pid,creationTime=born,imageBase=hex(base),updates=updates,lastEventSequence=last_seq,uniqueAddresses=unique,observedSlots=observed,droppedLookups=dropped,maxProbe=max_probe,anomalyCount=anomaly_count,droppedAnomalies=dropped_anomalies,invalidOrUncommittedEntries=invalid_entries,invalidOrUncommittedAnomalies=invalid_anomalies,state=state,matchedEntries=entries,matchedAnomalies=anomalies,historySha256=hashlib.sha256(b).hexdigest(),historicalWriterProven=False,limits=['First valid binding is observed at a hook, not necessarily object allocation','Observed incarnations indicate address reuse after recorded destruction or a new closure constructor','Destroy-enter precedes destructor completion','Keyed birth/destruction history survives normal event-ring overwrite, but finite table and anomaly limits can lose records','Snapshots do not suspend other game threads','Events before hook installation and arbitrary writes between hooks remain unavailable'])
