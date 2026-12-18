#include "History.h"
#include <cstring>
namespace hks_lifetime {
static HistoryHeader* history=nullptr;
template<class T>static T Field(const unsigned char* b,size_t off){T v{};std::memcpy(&v,b+off,sizeof(v));return v;}
static bool ValidMethod(const Event& e){const auto h=Field<uint64_t>(e.methodBytes,0);return (e.readFlags&2)&&((h>>2)&255)==5&&(h>>10)==80;}
static bool ValidClosure(const Event& e){const auto h=Field<uint64_t>(e.objectBytes,0);return (e.readFlags&1)&&((h>>2)&255)==4&&(h>>10)>=56;}
static HistoryEntry* Entries(){return reinterpret_cast<HistoryEntry*>(history+1);}
static HistoryAnomaly* Anomalies(){return reinterpret_cast<HistoryAnomaly*>(Entries()+HistoryCapacity);}
static HistoryEntry* Find(uint64_t address,bool insert){
 if(!address)return nullptr;
 auto hash=address;hash^=hash>>33;hash*=0xff51afd7ed558ccdULL;hash^=hash>>33;
 const auto start=uint32_t(hash)&(HistoryCapacity-1);
 // A full or badly clustered table remains bounded; loss is explicitly counted.
 for(uint32_t n=0;n<256;++n){
  auto& entry=Entries()[(start+n)&(HistoryCapacity-1)];
  if(entry.address==address){if(n+1>history->maxProbe)history->maxProbe=n+1;return &entry;}
  if(!entry.address){
   if(!insert)return nullptr;
   entry.address=address;++history->uniqueAddresses;
   if(n+1>history->maxProbe)history->maxProbe=n+1;
   return &entry;
  }
 }
 if(insert)++history->droppedLookups;
 return nullptr;
}
static HistorySnapshot Snapshot(const Event& e){
 HistorySnapshot s{};s.sequence=e.sequence;s.tick=e.tick;s.method=e.method;s.owner=e.owner;s.caller=e.caller;s.memoryManager=e.memoryManager;
 s.tid=e.tid;s.kind=e.kind;s.chunkType=e.chunkType;s.readFlags=e.readFlags;
 std::memcpy(s.objectBytes,e.objectBytes,sizeof(s.objectBytes));std::memcpy(s.methodBytes,e.methodBytes,sizeof(s.methodBytes));
 std::memcpy(s.debugBytes,e.debugBytes,sizeof(s.debugBytes));std::memcpy(s.source,e.source,sizeof(s.source));std::memcpy(s.name,e.name,sizeof(s.name));
 s.gcRead=e.gcRead;if(e.gcRead){std::memcpy(s.gcFirstWords,e.managerBytes+0x58,sizeof(s.gcFirstWords));s.allocationColor=Field<uint32_t>(e.managerBytes,0x10);}
 return s;
}
static void Begin(HistoryEntry* e){if(e)InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&e->commit),0);}
static void Commit(HistoryEntry* e,uint64_t sequence){if(e){MemoryBarrier();InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&e->commit),static_cast<LONG64>(sequence));}}
static void Bind(HistoryEntry* entry,const Event& e,uint32_t type,bool constructor){
 if(!entry)return;
 Begin(entry);++entry->bindingCount;
 if(!(entry->flags&Seen)||(entry->flags&Destroyed)||constructor){
  ++entry->generation;entry->firstValid=Snapshot(e);entry->type=type;
  entry->flags=Seen|(constructor?ConstructorSeen:0);
  entry->lastMarkSequence=entry->lastMarkTick=entry->lastGapSequence=entry->lastGapTick=0;
  entry->lastGapMethod=entry->lastGapManager=0;
  std::memset(entry->lastGapGcWords,0,sizeof(entry->lastGapGcWords));entry->lastGapAllocationColor=0;
 }
 Commit(entry,e.sequence);
}
static void Freeze(const Event& e,uint64_t reasons,HistoryEntry* closure,HistoryEntry* method){
 auto anomalies=Anomalies();
 // Preserve the first evidence for each affected pair, regardless of later scans.
 for(uint32_t n=0;n<AnomalyCapacity;++n)if(anomalies[n].commit&&anomalies[n].current.object==e.object&&anomalies[n].current.method==e.method&&anomalies[n].reasons==reasons)return;
 if(history->anomalyCount>=AnomalyCapacity){++history->droppedAnomalies;return;}
 auto& a=anomalies[history->anomalyCount++];a.sequence=e.sequence;a.reasons=reasons;a.current=e;a.current.commit=e.sequence;
 if(closure)a.closure=*closure;
 if(method)a.method=*method;
 if(closure&&closure->firstValid.method){if(auto original=Find(closure->firstValid.method,false))a.originalMethod=*original;}
 MemoryBarrier();InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&a.commit),static_cast<LONG64>(e.sequence));
}
bool SetHistory(HistoryHeader* mapping){
 if(!mapping||history||std::memcmp(mapping->magic,"NRHKSHISTORY1",13)||mapping->schema!=1||mapping->capacity!=HistoryCapacity||mapping->entryBytes!=sizeof(HistoryEntry)||mapping->anomalyCapacity!=AnomalyCapacity)return false;
 history=mapping;history->state=1;return true;
}
void Remember(const Event& e){
 if(!history||history->state!=1)return;
 ++history->updates;history->lastEventSequence=e.sequence;
 const bool methodValid=ValidMethod(e),closureValid=ValidClosure(e);
 HistoryEntry* method=nullptr;HistoryEntry* closure=nullptr;
 if(methodValid)method=Find(e.method,true);else method=Find(e.method,false);
 if((e.kind==Create||e.kind==VisitBegin||e.kind==BarrierBegin)&&closureValid)closure=Find(e.object,true);
 else if(e.kind==Destroy&&e.chunkType==4)closure=Find(e.object,true);
 if(e.kind==CreateBegin&&methodValid)Bind(method,e,5,false);
 if(e.kind==Create&&closureValid){
  if(methodValid)Bind(method,e,5,false);
  Bind(closure,e,4,true);
 }
 if(e.kind==VisitBegin&&closureValid&&closure&&!(closure->flags&Seen))Bind(closure,e,4,false);
 if(e.kind==VisitBegin&&methodValid&&method&&!(method->flags&Seen))Bind(method,e,5,false);
 if((e.kind==MarkBegin||e.kind==MarkEnd)&&methodValid&&method&&!(method->flags&Seen))Bind(method,e,5,false);
 if(e.kind==Destroy){
  auto entry=e.chunkType==4?closure:Find(e.object,true);
  if(entry){Begin(entry);entry->lastDestroy=Snapshot(e);++entry->destroyCount;entry->flags|=Destroyed;entry->type=e.chunkType;Commit(entry,e.sequence);}
 }
 if((e.kind==MarkEnd||e.kind==BarrierEnd)&&methodValid&&method){Begin(method);method->flags|=Marked;method->lastMarkSequence=e.sequence;method->lastMarkTick=e.tick;Commit(method,e.sequence);}
 if(e.kind==VisitBegin&&closureValid){
  uint64_t reasons=0;
  if(!(e.readFlags&2))reasons|=UnreadableMethod;else if(!methodValid)reasons|=WrongMethodLayout;
  if(closure&&closure->firstValid.method!=e.method)reasons|=ChangedMethod;
  if(method&&(method->flags&Destroyed)&&closure&&method->lastDestroy.sequence>closure->firstValid.sequence)reasons|=DestroyedMethod;
  const auto closureHeader=Field<uint64_t>(e.objectBytes,0),methodHeader=Field<uint64_t>(e.methodBytes,0);
  if(closure&&methodValid&&(closureHeader&1)&&!(methodHeader&1)){
   Begin(closure);closure->flags|=MissingEdge;closure->lastGapSequence=e.sequence;closure->lastGapTick=e.tick;closure->lastGapMethod=e.method;closure->lastGapManager=e.memoryManager;
   if(e.gcRead){std::memcpy(closure->lastGapGcWords,e.managerBytes+0x58,sizeof(closure->lastGapGcWords));closure->lastGapAllocationColor=Field<uint32_t>(e.managerBytes,0x10);}
   Commit(closure,e.sequence);
  }
  // Cache changes are observations, not necessarily corruption. Only freeze a
  // mismatch if the constructor's own original cache agreed with its method.
  if(methodValid&&closure&&(closure->flags&ConstructorSeen)&&
     Field<uint64_t>(closure->firstValid.objectBytes,0x21)==Field<uint64_t>(closure->firstValid.methodBytes,0x30)&&
     Field<uint64_t>(closure->firstValid.objectBytes,0x29)==Field<uint64_t>(closure->firstValid.methodBytes,0x20)&&
     (Field<uint64_t>(e.objectBytes,0x21)!=Field<uint64_t>(e.methodBytes,0x30)||Field<uint64_t>(e.objectBytes,0x29)!=Field<uint64_t>(e.methodBytes,0x20)))reasons|=ChangedCache;
  if(reasons)Freeze(e,reasons,closure,method);
 }else if(e.kind==VisitBegin&&!closureValid)Freeze(e,WrongClosureLayout,nullptr,method);
 if(e.kind==MarkBegin&&!methodValid)Freeze(e,(e.readFlags&2)?WrongMethodLayout:UnreadableMethod,nullptr,method);
}
void StopHistory(){if(history)history->state=2;}
}
