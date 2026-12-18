#include "Trace.h"
#ifdef HKS_RETAIN_OBJECT_HISTORY
#include "History.h"
#endif
#include "MinHook.h"
#include <intrin.h>
#include <cstring>
#include <atomic>
namespace hks_lifetime {
static SRWLOCK lock=SRWLOCK_INIT;
static Header* output=nullptr;
static std::atomic<bool> recording{false};
static Creator originalCreate=nullptr;
static Destructor originalDestroy=nullptr;
static Marker originalMark=nullptr;
static Visitor originalVisit=nullptr;
static bool repairMarkedClosure=false;
static bool Copy(void* dst,const void* src,size_t n) noexcept {
 const auto a=reinterpret_cast<uintptr_t>(src);
 if(a<0x10000 || a>=0x800000000000ULL || n>0x800000000000ULL-a)return false;
 __try {std::memcpy(dst,src,n);return true;}
 __except(EXCEPTION_EXECUTE_HANDLER){std::memset(dst,0,n);return false;}
}
template<class T> static T Field(const unsigned char* b,size_t off){T v{};std::memcpy(&v,b+off,sizeof(v));return v;}
static bool String(char* dst,uint64_t p) noexcept {
 uint64_t size=0;
 if(!Copy(&size,reinterpret_cast<void*>(p+8),8))return false;
 size&=0x3fffffffffffffffULL;
 if(size>1024*1024)return false;
 const size_t n=static_cast<size_t>(size<95?size:95);
 if(!Copy(dst,reinterpret_cast<void*>(p+0x14),n))return false;
 dst[n]=0;return true;
}
void Observe(uint32_t kind,void* owner,void* object,void* method,void* caller){
 if(!recording.load(std::memory_order_relaxed))return;
 uint64_t flags=0;
 if(!Copy(&flags,object,8))return;
 const auto type=uint32_t((flags>>2)&255);
 if(kind==Destroy && type!=4 && type!=5)return;
 Event e{};e.tick=GetTickCount64();e.tid=GetCurrentThreadId();e.kind=kind;e.chunkType=type;
 e.object=reinterpret_cast<uintptr_t>(object);e.owner=reinterpret_cast<uintptr_t>(owner);e.caller=reinterpret_cast<uintptr_t>(caller);
 size_t objectSize=static_cast<size_t>(flags>>10);if(objectSize>80)objectSize=80;
 if(objectSize>=16&&Copy(e.objectBytes,object,objectSize))e.readFlags|=1;
 if(kind==Destroy)method=type==5?object:reinterpret_cast<void*>(Field<uint64_t>(e.objectBytes,0x10));
 e.method=reinterpret_cast<uintptr_t>(method);
 uint64_t manager=0;
 if(kind==Create || kind==CreateBegin)Copy(&manager,reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(owner)+0x10),8);
 else if(kind==Destroy)manager=reinterpret_cast<uintptr_t>(owner);
 else if(kind==VisitBegin || kind==VisitEnd || kind==BarrierBegin || kind==BarrierEnd)manager=reinterpret_cast<uintptr_t>(owner)-0x58;
 e.memoryManager=manager;
 if(manager && Copy(e.managerBytes,reinterpret_cast<void*>(manager),sizeof(e.managerBytes)))e.gcRead=1;
 if(Copy(e.methodBytes,method,80)){
  e.readFlags|=2;
  // Type 5, 80-byte method layout independently derived from this exact EXE.
  auto mf=Field<uint64_t>(e.methodBytes,0);
  if(((mf>>2)&255)==5 && (mf>>10)==80){
   const auto debug=Field<uint64_t>(e.methodBytes,0x48);
   if(debug && Copy(e.debugBytes,reinterpret_cast<void*>(debug),72)){
    e.readFlags|=4;
    if(String(e.source,Field<uint64_t>(e.debugBytes,0x28)))e.readFlags|=8;
    if(String(e.name,Field<uint64_t>(e.debugBytes,0x30)))e.readFlags|=16;
   }
  }
 }
 AcquireSRWLockExclusive(&lock);
 if(recording.load(std::memory_order_relaxed)&&output){
  e.sequence=output->total+1;
#ifdef HKS_RETAIN_OBJECT_HISTORY
  Remember(e);
#endif
  auto slots=reinterpret_cast<Event*>(output+1);auto& dst=slots[(e.sequence-1)%Capacity];
  InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&dst.commit),0);
  std::memcpy(reinterpret_cast<char*>(&dst)+8,reinterpret_cast<char*>(&e)+8,sizeof(e)-8);
  MemoryBarrier();InterlockedExchange64(reinterpret_cast<volatile LONG64*>(&dst.commit),static_cast<LONG64>(e.sequence));
  output->total=e.sequence;if((e.readFlags&3)!=3)++output->unreadable;
 }
 ReleaseSRWLockExclusive(&lock);
}
static void* CreateHook(void* state,void* method,void* env){
 Observe(CreateBegin,state,method,method,_ReturnAddress());
 void* p=originalCreate(state,method,env);
 if(p)Observe(Create,state,p,method,_ReturnAddress());
 return p;
}
static uintptr_t DestroyHook(void* memory,void* object){
 Observe(Destroy,memory,object,nullptr,_ReturnAddress());
 return originalDestroy(memory,object);
}
static uint32_t MarkHook(void* method){
 Observe(MarkBegin,nullptr,method,method,_ReturnAddress());
 const auto result=originalMark(method);
 Observe(MarkEnd,nullptr,method,method,_ReturnAddress());
 return result;
}
static void RepairEdge(void* gc,void* closure,uint64_t method,void* caller){
 if(repairMarkedClosure){
  uint64_t closureHeader=0,methodHeader=0;
  if(Copy(&closureHeader,closure,8)&&Copy(&methodHeader,reinterpret_cast<void*>(method),8)&&
     ((closureHeader>>2)&255)==4 && (closureHeader>>10)>=56 && (closureHeader&1) &&
     ((methodHeader>>2)&255)==5 && (methodHeader>>10)==80 && !(methodHeader&1)){
   // The original visitor skips marked closures entirely. Repair their missing
   // method edge before sweep, using the game's recursive marker and accounting.
   Observe(BarrierBegin,gc,closure,reinterpret_cast<void*>(method),caller);
   const uint32_t count=originalMark(reinterpret_cast<void*>(method));
   auto bytes=static_cast<unsigned char*>(gc);
   uint32_t remaining=0,cost=0;
   std::memcpy(&remaining,bytes+4,4);std::memcpy(&cost,bytes+0x20,4);
   remaining-=count*cost;std::memcpy(bytes+4,&remaining,4);
   if(output)InterlockedIncrement(reinterpret_cast<volatile LONG*>(&output->reserved));
   Observe(BarrierEnd,gc,closure,reinterpret_cast<void*>(method),caller);
  }
 }
}
static uintptr_t VisitHook(void* gc,void* closure,void* previous,uintptr_t depth){
 uint64_t method=0;Copy(&method,reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(closure)+0x10),8);
 Observe(VisitBegin,gc,closure,reinterpret_cast<void*>(method),_ReturnAddress());
 RepairEdge(gc,closure,method,_ReturnAddress());
 const auto result=originalVisit(gc,closure,previous,depth);
 Observe(VisitEnd,gc,closure,reinterpret_cast<void*>(method),_ReturnAddress());
 return result;
}
static uintptr_t RepairOnlyVisitHook(void* gc,void* closure,void* previous,uintptr_t depth){
 uint64_t method=0;Copy(&method,reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(closure)+0x10),8);
 RepairEdge(gc,closure,method,_ReturnAddress());
 return originalVisit(gc,closure,previous,depth);
}
bool InstallRepairOnly(void* markTarget,void* visitTarget){
 if(!markTarget||!visitTarget||MH_Initialize()!=MH_OK)return false;
 originalMark=reinterpret_cast<Marker>(markTarget);repairMarkedClosure=true;
 // No recording mapping, constructor/destructor hooks or method-marker hook.
 if(MH_CreateHook(visitTarget,reinterpret_cast<void*>(RepairOnlyVisitHook),reinterpret_cast<void**>(&originalVisit))!=MH_OK)return false;
 if(MH_EnableHook(visitTarget)!=MH_OK){MH_RemoveHook(visitTarget);return false;}
 return true;
}
bool Install(void* createTarget,void* destroyTarget,Header* mapping,void* markTarget,void* visitTarget,bool repair){
 if(!mapping||MH_Initialize()!=MH_OK)return false;
 if((markTarget==nullptr)!=(visitTarget==nullptr))return false;
 if(repair && !markTarget)return false;
 repairMarkedClosure=repair;
 void* targets[]={createTarget,destroyTarget,markTarget,visitTarget};
 void* hooks[]={reinterpret_cast<void*>(CreateHook),reinterpret_cast<void*>(DestroyHook),reinterpret_cast<void*>(MarkHook),reinterpret_cast<void*>(VisitHook)};
 void** originals[]={reinterpret_cast<void**>(&originalCreate),reinterpret_cast<void**>(&originalDestroy),reinterpret_cast<void**>(&originalMark),reinterpret_cast<void**>(&originalVisit)};
 const unsigned count=markTarget?4:2;
 unsigned made=0;
 for(;made<count;++made)if(MH_CreateHook(targets[made],hooks[made],originals[made])!=MH_OK)break;
 if(made!=count){for(unsigned i=0;i<made;++i)MH_RemoveHook(targets[i]);return false;}
 output=mapping;recording=true;
 for(unsigned i=0;i<count;++i)if(MH_QueueEnableHook(targets[i])!=MH_OK){recording=false;return false;}
 if(MH_ApplyQueued()!=MH_OK){recording=false;for(unsigned i=0;i<count;++i)MH_DisableHook(targets[i]);return false;}
 output->state=1;return true;
}
void Stop(){recording=false;AcquireSRWLockExclusive(&lock);if(output)output->state=2;
#ifdef HKS_RETAIN_OBJECT_HISTORY
StopHistory();
#endif
ReleaseSRWLockExclusive(&lock);}
bool Guard(const unsigned char* b,size_t bytes,const char* hash){
 if(!b||bytes<0x70f8ac7||!hash||std::strcmp(hash,"9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a"))return false;
 const unsigned char ctor[]={0xe9,0x3d,0xae,0x6e,0xff};
 const unsigned char dtor[]={0x48,0x89,0x6c,0x24,0x18,0x56,0x41,0x56,0x41,0x57,0x48,0x83,0xec,0x20};
 const unsigned char allocator[]={0x48,0xc1,0xe3,0x08,0x48,0x0b,0xde,0x48,0xc1,0xe3,0x02};
 const unsigned char mark[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18};
 const unsigned char visit[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x40};
 return !std::memcmp(b+0x1660b70,ctor,sizeof(ctor))&&!std::memcmp(b+0x165bc90,dtor,sizeof(dtor))&&!std::memcmp(b+0x165c99c,allocator,sizeof(allocator))&&!std::memcmp(b+0x167e250,mark,sizeof(mark))&&!std::memcmp(b+0x167e070,visit,sizeof(visit));
}
bool GuardRepairOnly(const unsigned char* b,size_t bytes,const char* hash){
 if(!b||bytes<0x167e370||!hash||std::strcmp(hash,"9545e8732919bb6a63904cb73223641b3c4f9a67869be5722612acca413e8b3a"))return false;
 const unsigned char mark[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18};
 const unsigned char visit[]={0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x40};
 return !std::memcmp(b+0x167e250,mark,sizeof(mark))&&!std::memcmp(b+0x167e070,visit,sizeof(visit));
}
}
