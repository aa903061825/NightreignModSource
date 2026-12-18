#pragma once
#include "Trace.h"
namespace hks_lifetime {
constexpr uint32_t HistoryCapacity=65536,AnomalyCapacity=32;
constexpr uint32_t Seen=1,Destroyed=2,ConstructorSeen=4,Marked=8,MissingEdge=16;
constexpr uint64_t UnreadableMethod=1,WrongMethodLayout=2,ChangedMethod=4,ChangedCache=8,DestroyedMethod=16,WrongClosureLayout=32;
// Compact durable snapshots exclude the high-frequency 512-byte manager dump.
struct HistorySnapshot {
 uint64_t sequence=0,tick=0,method=0,owner=0,caller=0,memoryManager=0;
 uint32_t tid=0,kind=0,chunkType=0,readFlags=0;
 unsigned char objectBytes[80]{},methodBytes[80]{},debugBytes[72]{};
 char source[96]{},name[96]{};
 uint32_t gcFirstWords[4]{},allocationColor=0,gcRead=0;
};
static_assert(sizeof(HistorySnapshot)==512);
struct HistoryEntry {
 uint64_t commit=0,address=0,generation=0,bindingCount=0,destroyCount=0;
 uint64_t lastMarkSequence=0,lastMarkTick=0,lastGapSequence=0,lastGapTick=0;
 uint64_t lastGapMethod=0,lastGapManager=0;
 uint32_t lastGapGcWords[4]{},lastGapAllocationColor=0,type=0,flags=0,reserved=0;
 uint64_t padding=0;
 HistorySnapshot firstValid{},lastDestroy{};
};
static_assert(sizeof(HistoryEntry)==1152);
struct HistoryAnomaly {
 uint64_t commit=0,sequence=0,reasons=0;
 Event current{};
 HistoryEntry closure{},method{},originalMethod{};
};
static_assert(sizeof(HistoryAnomaly)==4504);
struct HistoryHeader {
 char magic[16]{};
 uint32_t schema=1,entryBytes=sizeof(HistoryEntry),capacity=HistoryCapacity,pid=0;
 uint64_t creationTime=0,imageBase=0,updates=0,uniqueAddresses=0,droppedLookups=0,maxProbe=0,anomalyCount=0;
 uint32_t state=0,anomalyCapacity=AnomalyCapacity;
 char imageHash[72]{};
 uint64_t lastEventSequence=0;
 uint32_t snapshotBytes=sizeof(HistorySnapshot),anomalyBytes=sizeof(HistoryAnomaly);
 uint64_t droppedAnomalies=0;
};
static_assert(sizeof(HistoryHeader)==192);
constexpr size_t HistoryMappingBytes=sizeof(HistoryHeader)+HistoryCapacity*sizeof(HistoryEntry)+AnomalyCapacity*sizeof(HistoryAnomaly);
// Caller owns the recorder lock. SetHistory must precede enabling hooks.
bool SetHistory(HistoryHeader* mapping);
void Remember(const Event& event);
void StopHistory();
}
