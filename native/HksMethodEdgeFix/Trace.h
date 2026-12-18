#pragma once
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <cstdint>
#include <cstddef>
namespace hks_lifetime {
#ifdef HKS_RETAIN_OBJECT_HISTORY
constexpr uint32_t Capacity=4096;
constexpr uint32_t Schema=3;
#else
constexpr uint32_t Capacity=65536;
constexpr uint32_t Schema=2;
#endif
constexpr uint32_t Create=1,Destroy=2,CreateBegin=3;
constexpr uint32_t MarkBegin=4,MarkEnd=5,VisitBegin=6,VisitEnd=7;
constexpr uint32_t BarrierBegin=8,BarrierEnd=9;
struct Event {
 uint64_t commit=0,sequence=0,tick=0,object=0,method=0,owner=0,caller=0;
 uint32_t tid=0,kind=0,chunkType=0,readFlags=0;
 unsigned char objectBytes[80]{},methodBytes[80]{},debugBytes[72]{};
 char source[96]{},name[96]{};
 uint64_t memoryManager=0;
 uint32_t gcRead=0,reserved=0;
 unsigned char managerBytes[512]{};
};
static_assert(sizeof(Event)==1024);
struct Header {
 char magic[16]{};
 uint32_t schema=Schema,eventBytes=sizeof(Event),capacity=Capacity,pid=0;
 uint64_t creationTime=0,imageBase=0,total=0,unreadable=0;
 uint32_t state=0,reserved=0;
 char imageHash[72]{};
};
static_assert(sizeof(Header)==144);
constexpr size_t MappingBytes=sizeof(Header)+sizeof(Event)*Capacity;
using Creator=void*(*)(void*,void*,void*);
using Destructor=uintptr_t(*)(void*,void*);
using Marker=uint32_t(*)(void*);
using Visitor=uintptr_t(*)(void*,void*,void*,uintptr_t);
bool Install(void* createTarget,void* destroyTarget,Header* mapping,void* markTarget=nullptr,void* visitTarget=nullptr,bool repairMarkedClosure=false);
bool InstallRepairOnly(void* markTarget,void* visitTarget);
bool GuardRepairOnly(const unsigned char* base,size_t bytes,const char* hash);
void Stop();
bool Guard(const unsigned char* base,size_t bytes,const char* hash);
void Observe(uint32_t kind,void* owner,void* object,void* method,void* caller);
}
