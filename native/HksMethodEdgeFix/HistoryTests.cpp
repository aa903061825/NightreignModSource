#include "History.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstring>
using namespace hks_lifetime;
static int checks=0;
static void Check(bool b,const char* label){++checks;if(!b)throw std::runtime_error(label);}
template<class T>static void Put(unsigned char* b,size_t off,T value){std::memcpy(b+off,&value,sizeof(value));}
int wmain(int argc,wchar_t** argv){try{
 Check(argc==2,"history output required");
 auto header=static_cast<HistoryHeader*>(VirtualAlloc(nullptr,HistoryMappingBytes,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));Check(header!=nullptr,"bounded history allocation");
 *header=HistoryHeader{};strcpy_s(header->magic,"NRHKSHISTORY1");strcpy_s(header->imageHash,"9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a");header->pid=GetCurrentProcessId();
 header->schema=2;Check(!SetHistory(header),"unknown schema refused");header->schema=1;
 Check(SetHistory(header),"single durable mapping attached");Check(!SetHistory(header),"second mapping refused");
 constexpr uint64_t m=0x200000,c=0x300000,m2=0x400000,mh=(80ULL<<10)|(5ULL<<2),ch=(56ULL<<10)|(4ULL<<2);
 Event e{};e.object=m;e.method=m;e.chunkType=5;e.kind=CreateBegin;e.readFlags=31;e.tick=100;
 Put<uint64_t>(e.objectBytes,0,mh);Put<uint64_t>(e.methodBytes,0,mh);Put<uint64_t>(e.methodBytes,0x30,0x111000);Put<uint64_t>(e.methodBytes,0x20,0x222000);
 strcpy_s(e.source,"fixture_original_method.hks");strcpy_s(e.name,"RestageFixture");
 uint64_t seq=0;auto emit=[&]{e.sequence=++seq;e.tick=100+seq;Remember(e);};emit();
 e.object=c;e.chunkType=4;e.kind=Create;Put<uint64_t>(e.objectBytes,0,ch);Put<uint64_t>(e.objectBytes,0x10,m);Put<uint64_t>(e.objectBytes,0x21,0x111000);Put<uint64_t>(e.objectBytes,0x29,0x222000);emit();
 auto entries=reinterpret_cast<HistoryEntry*>(header+1);auto get=[&](uint64_t p)->HistoryEntry*{for(uint32_t n=0;n<HistoryCapacity;++n)if(entries[n].address==p)return entries+n;return nullptr;};
 Check(get(c)&&get(c)->firstValid.sequence==2&&get(m)&&get(m)->firstValid.sequence==1,"creation relation retained");
 e.kind=VisitBegin;Put<uint64_t>(e.objectBytes,0,ch|1);e.gcRead=1;e.memoryManager=0x900000;Put<uint32_t>(e.managerBytes,0x10,2);Put<uint32_t>(e.managerBytes,0x58,7);emit();
 Check(get(c)->lastGapSequence==3&&get(c)->lastGapGcWords[0]==7&&get(c)->lastGapAllocationColor==2,"marked closure white method gap retained");
 Event closure=e;e.object=m;e.chunkType=5;e.kind=Destroy;std::memcpy(e.objectBytes,e.methodBytes,80);emit();
 Check(get(m)->lastDestroy.sequence==4&&get(m)->destroyCount==1,"pre-destructor snapshot retained");
 e=closure;e.kind=VisitBegin;Put<uint64_t>(e.methodBytes,0,72ULL<<10);e.readFlags=3;emit();
 auto anomalies=reinterpret_cast<HistoryAnomaly*>(entries+HistoryCapacity);
 Check(header->anomalyCount==1&&anomalies[0].commit==5&&anomalies[0].reasons==(WrongMethodLayout|DestroyedMethod),"first wrong-type reference freezes birth and destruction");
 Check(anomalies[0].closure.firstValid.sequence==2&&anomalies[0].method.firstValid.sequence==1&&anomalies[0].method.lastDestroy.sequence==4,"frozen lifecycle sequence exact");
 e.object=m;e.kind=MarkBegin;e.chunkType=0;emit();Check(header->anomalyCount==2,"invalid method marker captured before forwarded call");
 e.object=m;e.kind=CreateBegin;e.chunkType=5;e.readFlags=31;Put<uint64_t>(e.objectBytes,0,mh);Put<uint64_t>(e.methodBytes,0,mh);Put<uint64_t>(e.methodBytes,0x30,0x777000);Put<uint64_t>(e.methodBytes,0x20,0x888000);strcpy_s(e.source,"fixture_reused_method.hks");emit();
 Check(get(m)->generation==2&&get(m)->firstValid.sequence==7&&get(m)->lastDestroy.sequence==4,"address reuse increments observed incarnation and retains last destruction");
 e.object=c;e.kind=VisitBegin;e.chunkType=4;std::memcpy(e.objectBytes,closure.objectBytes,80);emit();Check(anomalies[2].reasons==ChangedCache,"cache mismatch compared with original constructor binding");
 e.method=m2;Put<uint64_t>(e.objectBytes,0x10,m2);emit();Check(anomalies[3].reasons==(ChangedMethod|ChangedCache)&&anomalies[3].originalMethod.address==m,"changed closure reference preserves original method entry");
 e.method=1;e.readFlags=1;Put<uint64_t>(e.objectBytes,0x10,1);emit();Check(anomalies[4].reasons==(UnreadableMethod|ChangedMethod),"unreadable method recorded without dereference");
 e=closure;e.kind=VisitBegin;e.readFlags=3;Put<uint64_t>(e.methodBytes,0,72ULL<<10);
 for(uint32_t n=0;n<68000;++n)emit();
 Check(anomalies[0].commit==5&&anomalies[0].method.firstValid.sequence==1&&anomalies[0].method.lastDestroy.sequence==4,"first anomaly survives repeated visits and address reuse");
 Check(get(c)->firstValid.sequence==2&&get(c)->lastGapSequence==9&&anomalies[0].closure.lastGapSequence==3,"ordinary GC scans do not evict creation or frozen original gap history");
 // Deliberately fill the finite table: no unbounded probe, overwrite, or silent loss.
 e.kind=CreateBegin;e.chunkType=5;e.readFlags=3;Put<uint64_t>(e.objectBytes,0,mh);Put<uint64_t>(e.methodBytes,0,mh);
 for(uint32_t n=0;n<HistoryCapacity+512;++n){e.method=e.object=0x10000000ULL+uint64_t(n)*0x100;emit();}
 Check(header->droppedLookups>0&&header->maxProbe<=256&&header->uniqueAddresses<=HistoryCapacity,"full table reports bounded loss");
 Check(get(c)->firstValid.sequence==2&&anomalies[0].commit==5,"table pressure preserves original keys and frozen anomaly");
 e=closure;e.kind=VisitBegin;e.readFlags=1;
 for(uint32_t n=0;n<AnomalyCapacity+3;++n){e.method=0x500000+n*0x100;Put<uint64_t>(e.objectBytes,0x10,e.method);emit();}
 Check(header->anomalyCount==AnomalyCapacity&&header->droppedAnomalies>0&&anomalies[0].commit==5,"anomaly capacity reports loss and never overwrites first evidence");
 StopHistory();const auto count=header->updates;emit();Check(header->updates==count&&header->state==2,"stopped history ignores further events");
 std::filesystem::create_directories(argv[1]);std::ofstream f(std::filesystem::path(argv[1])/L"history.bin",std::ios::binary);f.write(reinterpret_cast<char*>(header),HistoryMappingBytes);f.close();Check(bool(f),"offline fixture history written");
 std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"historyUpdates\":"<<count<<",\"droppedLookups\":"<<header->droppedLookups<<",\"gameLaunched\":false}\n";return 0;
 }catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
