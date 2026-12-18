// Shape-cast GSK hang recorder.
// 0x142758360 is the GSK linear-cast core (one caller: the convex-vs-convex shape cast at 0x141B18124, reached from
// DmgMan_ShapeCast 0x53A2C0 -> 0x534620 -> hknp castShape 0x1A17080). Its main loop (head 0x142758FE1) has no iteration
// cap; with a non-finite or absurd coordinate the simplex never settles and all six FD4 runners spin forever (
// PoseStall STUCK: x~1.8e31 / z~1.8e30 in the attack-hitbox-to-target transform).
// Every call is handed to the original unchanged -- the game still hangs, so players notice and send a diagnostic pack
// Diagnostic checks:
//  - the inputs are checked (cast block and both vertex arrays, xyz only); a bad one gets a CASTGUARD_BAD line;
//  - the call is armed in a per-thread slot; a control thread records any call still running after 2 s (the actual
//    hang, whatever its inputs) from the frozen state: stack, cast block, shapes, the heap objects the stack points at
//    (DmgMan frames first), the target body record of each task entry, and every live character. Calls that return
//    never use up the record, so it is still there when the real hang comes.
// kSkipBadCasts=true would return the native "no hit" result for bad inputs instead (both result flags cleared, false
// -> caller's no-hit branch 0x141B183BC).
// Args: rcx/edx = vertices/count of shape B, r8/r9d = vertices/count of shape A, [5] cast block (vectors 0x00..0x50),
// [6] result (flag +0x40), [7] optional second result (flag +0x40). Only xyz are checked; w holds vertex ids/radii.
#include <windows.h>
#include <intrin.h>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include "MinHook.h"

namespace castguard {
constexpr float kLimit=1.0e6f;      // world coordinates and local vertices stay far below this; 1.8e30 is what hung
constexpr int kMaxCheckedVertices=1024;
constexpr int kCastVectors=6;       // +0x00 start, +0x10 path, +0x20/+0x30/+0x40 rotation rows, +0x50 translation

inline __m128 Accumulate(__m128 acc,const float* p,int count,__m128 absMask,__m128 limit) noexcept {
    for(int i=0;i<count;++i){
        const __m128 a=_mm_and_ps(_mm_loadu_ps(p+i*4),absMask);
        acc=_mm_and_ps(acc,_mm_cmple_ps(a,limit));   // NaN compares false
    }
    return acc;
}
inline int Clamp(int count) noexcept {return count<=0?0:(count>kMaxCheckedVertices?kMaxCheckedVertices:count);}
// True when every xyz is finite and within kLimit.
inline bool InputsOk(const float* vertsB,int countB,const float* vertsA,int countA,const float* cast) noexcept {
    const __m128 absMask=_mm_castsi128_ps(_mm_set1_epi32(0x7fffffff));
    const __m128 limit=_mm_set1_ps(kLimit);
    __m128 acc=_mm_castsi128_ps(_mm_set1_epi32(-1));
    if(cast)acc=Accumulate(acc,cast,kCastVectors,absMask,limit);
    if(vertsA)acc=Accumulate(acc,vertsA,Clamp(countA),absMask,limit);
    if(vertsB)acc=Accumulate(acc,vertsB,Clamp(countB),absMask,limit);
    return (_mm_movemask_ps(acc)&7)==7;
}
inline bool VecBad(const float* v) noexcept {
    for(int k=0;k<3;++k){const float a=v[k]<0?-v[k]:v[k];if(!(a<=kLimit))return true;}
    return false;
}
// Which input failed first: 'C'ast block, 'A' or 'B' vertex, and its index (slow path, bad inputs only).
inline void FirstBad(const float* vertsB,int countB,const float* vertsA,int countA,const float* cast,char& side,int& index) noexcept {
    side='?';index=-1;
    if(cast)for(int i=0;i<kCastVectors;++i)if(VecBad(cast+i*4)){side='C';index=i;return;}
    if(vertsA)for(int i=0;i<Clamp(countA);++i)if(VecBad(vertsA+i*4)){side='A';index=i;return;}
    if(vertsB)for(int i=0;i<Clamp(countB);++i)if(VecBad(vertsB+i*4)){side='B';index=i;return;}
}
inline void ClearResults(uint8_t* result,uint8_t* result2) noexcept {
    if(result)*reinterpret_cast<volatile int32_t*>(result+0x40)=0;
    if(result2)*reinterpret_cast<volatile int32_t*>(result2+0x40)=0;
}
// A stack qword worth dumping as an object: 8-aligned, outside [skipLow,skipHigh) (the stack itself) and outside the
// exe image, and the first `size` bytes are committed, readable, non-guard private or mapped memory.
inline bool HeapObjectPointer(uintptr_t v,uintptr_t skipLow,uintptr_t skipHigh,size_t size) noexcept {
    if(v<0x10000||(v&7)||v>=0x7fffffff0000ull||(v>=skipLow&&v<skipHigh))return false;
    MEMORY_BASIC_INFORMATION mbi{};
    if(!VirtualQuery(reinterpret_cast<const void*>(v),&mbi,sizeof(mbi)))return false;
    if(mbi.State!=MEM_COMMIT||(mbi.Type!=MEM_PRIVATE&&mbi.Type!=MEM_MAPPED))return false;
    if(mbi.Protect&(PAGE_GUARD|PAGE_NOACCESS))return false;
    if(!(mbi.Protect&(PAGE_READONLY|PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READ|PAGE_EXECUTE_READWRITE)))return false;
    return v+size<=reinterpret_cast<uintptr_t>(mbi.BaseAddress)+mbi.RegionSize;
}
// Unique heap object pointers in words[first..count), then words[0..first), at most maxOut; fromWord gets the index.
// (Above the three Havok frames sit the DmgMan frames with the task entry and target body: those go first.)
inline int CollectHeapPointers(const uint64_t* words,size_t count,size_t first,uintptr_t skipLow,uintptr_t skipHigh,
                               size_t size,uintptr_t* out,int* fromWord,int maxOut) noexcept {
    if(first>count)first=count;
    const size_t ranges[2][2]={{first,count},{0,first}};
    int n=0;
    for(const auto& r:ranges){
        for(size_t i=r[0];i<r[1]&&n<maxOut;++i){
            const uintptr_t v=static_cast<uintptr_t>(words[i]);
            bool seen=false;for(int k=0;k<n;++k)if(out[k]==v){seen=true;break;}
            if(seen||!HeapObjectPointer(v,skipLow,skipHigh,size))continue;
            out[n]=v;if(fromWord)fromWord[n]=static_cast<int>(i);++n;
        }
    }
    return n;
}

// Hang watchdog bookkeeping. Every call is armed in a slot (hashed by thread, own cache line) before the original runs
// and freed after it returns; the control thread records each call still armed after hangMs exactly once.
enum : LONG {kFree=0,kArmed=1,kRecording=2,kRecorded=3,kNoted=4,kFilling=5};
enum : LONG {kFlagProbe=1,kFlagBadInput=2};
struct alignas(64) Slot {
    volatile LONG state;DWORD tid;LONG serial;LONG flags;ULONGLONG tick;
    const float* vertsB;const float* vertsA;const float* cast;void* const* returnSlot;int countB;int countA;
};
static_assert(sizeof(Slot)==64,"one slot per cache line");
struct alignas(64) WatchCounters {
    volatile LONG fullOwner;    // 1 while a call recorded in full has not returned: one full record at a time
    volatile LONG fullRecords;  // full records of stuck calls so far (capped per process); the probe does not count
    volatile LONG hangs;        // calls seen stuck
    LONG pad[13];
};
static_assert(sizeof(WatchCounters)==64,"own cache line");
constexpr int kSlots=64;
struct Watch {Slot slots[kSlots];WatchCounters c;};
inline ULONGLONG Age(ULONGLONG now,ULONGLONG tick) noexcept {return now>tick?now-tick:0;}
// Slot index, or -1 when the thread's four slots are all taken (the call then runs unwatched).
inline int Arm(Watch& w,DWORD tid,ULONGLONG tick,LONG serial,LONG flags,const float* vertsB,int countB,
               const float* vertsA,int countA,const float* cast,void* const* returnSlot) noexcept {
    for(DWORD k=0;k<4;++k){
        const int i=static_cast<int>(((tid>>2)+k)&(kSlots-1));
        Slot& s=w.slots[i];
        if(s.state!=kFree||InterlockedCompareExchange(&s.state,kFilling,kFree)!=kFree)continue;
        s.tid=tid;s.serial=serial;s.flags=flags;s.tick=tick;s.vertsB=vertsB;s.countB=countB;s.vertsA=vertsA;s.countA=countA;
        s.cast=cast;s.returnSlot=returnSlot;
        InterlockedExchange(&s.state,kArmed);
        return i;
    }
    return -1;
}
// Frees the slot after the original returned. Returns the state it ended in: kArmed (normal) or kRecorded / kNoted
// (it was slow, not stuck). Waits while the control thread is still reading the caller's frames.
inline LONG Disarm(Watch& w,int i) noexcept {
    if(i<0)return kFree;
    Slot& s=w.slots[i];
    const bool probe=(s.flags&kFlagProbe)!=0;
    for(;;){
        const LONG st=s.state;
        if(st==kRecording){Sleep(1);continue;}
        if(InterlockedCompareExchange(&s.state,kFree,st)!=st)continue;
        if(st==kRecorded&&!probe)InterlockedExchange(&w.c.fullOwner,0);
        return st;
    }
}
// Control thread: each armed call older than hangMs is recorded once -- in full (the probe; or a stuck call while no
// other full record is outstanding, at most maxFull per process) or noted (lighter record).
template<class Full,class Note>
inline void Scan(Watch& w,ULONGLONG now,ULONGLONG hangMs,LONG maxFull,Full&& full,Note&& note) noexcept {
    for(auto& s:w.slots){
        if(s.state!=kArmed||Age(now,s.tick)<hangMs)continue;
        if(InterlockedCompareExchange(&s.state,kRecording,kArmed)!=kArmed)continue;
        const ULONGLONG age=Age(now,s.tick);
        if(age<hangMs){InterlockedExchange(&s.state,kArmed);continue;}   // freed and re-armed by a newer call meanwhile
        const bool probe=(s.flags&kFlagProbe)!=0;
        bool takeFull=probe;
        if(!probe){
            InterlockedIncrement(&w.c.hangs);
            if(w.c.fullRecords<maxFull&&InterlockedCompareExchange(&w.c.fullOwner,1,0)==0){
                InterlockedIncrement(&w.c.fullRecords);takeFull=true;
            }
        }
        if(takeFull)full(s,age);else note(s,age);
        InterlockedExchange(&s.state,takeFull?kRecorded:kNoted);
    }
}
}

#ifndef CASTGUARD_SELF_TEST
namespace {
using namespace castguard;
uintptr_t gameBase=0;
constexpr uint32_t kTimestamp=0x69e0dc2a;
constexpr uint32_t kImageSize=0x7c5d600;
constexpr uintptr_t kGskRva=0x2758360;
// PUSH RBP; PUSH RBX; PUSH RSI; PUSH RDI; PUSH R13; PUSH R14; PUSH R15; LEA RBP,[RSP-0x530]; SUB RSP,0x630
constexpr uint8_t kGskBytes[]={0x40,0x55,0x53,0x56,0x57,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8d,0xac,0x24,0xd0,0xfa,0xff,0xff,
    0x48,0x81,0xec,0x30,0x06,0x00,0x00};
// Its only caller: CALL 0x142758360 at 0x141B18124.
constexpr uintptr_t kCallerRva=0x1b18124;
constexpr uint8_t kCallerBytes[]={0xe8,0x37,0x02,0xc4,0x00};
// Character table for the record:
// world=[0x143C0F0A8]; world+0x170B8 = set pointer per group 0..0x84 (0x519140 indexes it); world+0x9A40 = the player set
// (0x5197E0); world+0x174E8 = local player. A set (CS::ChrSet 0x2C15D70 / OpenFieldChrSet 0x2C19B48): +0x10 int count,
// +0x18 table of 16-byte slots, ChrIns* at +0 (0x4AC770 / 0x4AC780). ChrIns +0x08 handle; EnemyIns (vtable 0x2C18120)
// +0x70 NpcParam id. Position: ChrPosition 0x3D0E60 (same signature GF homing/LionVolley checks).
constexpr uintptr_t kWorldGlobalRva=0x3c0f0a8,kWorldChrSets=0x170b8,kWorldPlayerSet=0x9a40,kWorldLocalPlayer=0x174e8;
constexpr int kChrGroups=0x85;
constexpr uintptr_t kChrSetVtable=0x2c15d70,kOpenFieldChrSetVtable=0x2c19b48,kEnemyVtable=0x2c18120;
constexpr uintptr_t kChrPositionRva=0x3d0e60;
constexpr uint8_t kChrPositionBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x49,0x60,0x48,0x8b,0xda,0xe8,0xde,0xae,0xfc,0xff,0x48,0x8b,0xc3,0x48,0x83,0xc4};
using PositionFn=float*(__fastcall*)(void*,float*);
PositionFn chrPosition=nullptr;
// Target body of a DmgMan task entry (0x534620 at 0x5346AB): body = [[[[0x143C1E028]+0x98]+8]+0x28] +
// (task+0x60 & 0xFFFFFF) * 0xB0; rows +0x00..+0x20, position +0x30; cast start = R^T (task+0x30 - body+0x30).
constexpr uintptr_t kBodyGlobalRva=0x3c1e028,kBodyLookupRva=0x5346ab;
constexpr uint8_t kBodyLookupBytes[]={0x48,0x8b,0x80,0x98,0x00,0x00,0x00,0x48,0x8b,0x78,0x08,0x41,0x8b,0x47,0x60,0x25,0xff,0xff,
    0xff,0x00,0x48,0x69,0xd8,0xb0,0x00,0x00,0x00,0x48,0x03,0x5f,0x28};
bool bodyTable=false;

using GskFn=bool(*)(const float*,int,const float*,int,const float*,uint8_t*,uint8_t*);
GskFn originalGsk=nullptr;

// Per-thread-ish call counters on separate cache lines; lossy on stripe collisions (statistics only).
struct alignas(64) Stripe {uint64_t calls;uint64_t sampledCycles;uint64_t samples;uint64_t pad[5];};
Stripe stripes[64]{};
Watch watch{};
volatile LONG bad=0,badReturned=0,slow=0,unwatched=0,records=0,faults=0;
constexpr bool kSkipBadCasts=false;   // false: record, then run the original (hangs as before)
constexpr LONG kBadLines=20,kReturnLines=20,kSlowLines=20;
constexpr ULONGLONG kHangMs=2000;     // a GSK call takes microseconds; 2 s still running = stuck
constexpr LONG kMaxFull=4;            // full records per process (a slow call that returns frees its turn)
constexpr size_t kWindow=0x1000;      // stack above the GSK return slot: Havok frames (~0x630), then DmgMan frames
constexpr size_t kHighFirst=0x630;    // objects are taken from [0x630,kWindow) first, then [0,0x630)
constexpr int kObjectDumps=64;        // heap objects the stack window points at
constexpr size_t kObjectBytes=0x200;
constexpr int kObject2Dumps=64;       // and the heap objects those point at (first 0x100 bytes of each)
constexpr size_t kObject2Bytes=0x100;
constexpr int kMaxChrs=640,kMaxBadChrLines=32;
// Test probe (test packages only): NightreignGameplayFixes.ini [castguard] probe=N makes the N-th call with good inputs
// look stuck: it waits until the control thread has taken the full record (the same path as a real hang), then runs
// normally (the game stalls ~1-3 s once). Proves the record names the attacker and the target. 0 (release) = off.
LONG probeAt=0;
volatile LONG probeCalls=0;

void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}

// Hex dump of [p,p+size) in lines the host log accepts (2 KiB per line). Records only.
void DumpHex(LONG rec,const char* label,const void* p,size_t size) noexcept {
    constexpr size_t kChunk=0x2c0;
    static const char hex[]="0123456789abcdef";
    for(size_t offset=0;offset<size;offset+=kChunk){
        char line[1900]{};
        int n=sprintf_s(line,"CASTGUARD_DUMP|rec=%ld|%s|at=%p|offset=0x%zx|",static_cast<long>(rec),label,
            static_cast<const uint8_t*>(p)+offset,offset);
        if(n<0)return;
        const size_t count=(size-offset)<kChunk?(size-offset):kChunk;
        bool readable=true;
        __try{
            for(size_t i=0;i<count&&n+2<static_cast<int>(sizeof(line));++i){
                const uint8_t b=static_cast<const uint8_t*>(p)[offset+i];
                line[n++]=hex[b>>4];line[n++]=hex[b&15];
            }
        }__except(EXCEPTION_EXECUTE_HANDLER){readable=false;}
        if(!readable){strcat_s(line,"|unreadable");ModuleLog(line);return;}
        line[n]=0;ModuleLog(line);
    }
}

// The reservation (thread stack) that holds p: [AllocationBase, end of the last region with that base).
void ReservationOf(const void* p,uintptr_t& low,uintptr_t& high) noexcept {
    low=high=0;MEMORY_BASIC_INFORMATION mbi{};
    if(!VirtualQuery(p,&mbi,sizeof(mbi)))return;
    low=reinterpret_cast<uintptr_t>(mbi.AllocationBase);
    uintptr_t at=low;
    for(int i=0;i<64;++i){
        MEMORY_BASIC_INFORMATION r{};
        if(!VirtualQuery(reinterpret_cast<const void*>(at),&r,sizeof(r))||r.AllocationBase!=mbi.AllocationBase)break;
        at=reinterpret_cast<uintptr_t>(r.BaseAddress)+r.RegionSize;
    }
    high=at;
}
void* AllocationOf(uintptr_t p) noexcept {
    MEMORY_BASIC_INFORMATION mbi{};
    return VirtualQuery(reinterpret_cast<const void*>(p),&mbi,sizeof(mbi))?mbi.AllocationBase:nullptr;
}
uintptr_t BodyArray() noexcept {
    uintptr_t array=0;
    __try{
        const auto* g=*reinterpret_cast<const uint8_t* const*>(gameBase+kBodyGlobalRva);
        const auto* a=g?*reinterpret_cast<const uint8_t* const*>(g+0x98):nullptr;
        const auto* b=a?*reinterpret_cast<const uint8_t* const*>(a+8):nullptr;
        array=b?*reinterpret_cast<const uintptr_t*>(b+0x28):0;
    }__except(EXCEPTION_EXECUTE_HANDLER){array=0;}
    return array;
}

// The heap objects the stack window points at (DmgMan frames first: task entries, target bodies, attack hitbox), the
// target body record each object would name as a task entry, then the heap objects one level further.
void DumpObjects(LONG rec,void* const* returnSlot,size_t window,uintptr_t low,uintptr_t high) noexcept {
    uintptr_t ptrs[kObjectDumps]{};int from[kObjectDumps]{};int n=0;
    __try{
        n=CollectHeapPointers(reinterpret_cast<const uint64_t*>(returnSlot),window/8,kHighFirst/8,low,high,kObjectBytes,
            ptrs,from,kObjectDumps);
    }__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&faults);}
    char label[64]{};
    for(int i=0;i<n;++i){
        sprintf_s(label,"object|index=%d|from_stack=0x%x",i,from[i]*8);
        DumpHex(rec,label,reinterpret_cast<const void*>(ptrs[i]),kObjectBytes);
    }
    // Body record named by +0x60 of each object, if it lands inside the body array's allocation.
    const uintptr_t array=bodyTable?BodyArray():0;
    void* const arrayAllocation=array?AllocationOf(array):nullptr;
    uintptr_t bodies[kObjectDumps]{};int b=0;
    for(int i=0;i<n&&arrayAllocation;++i){
        uint32_t index=0;bool readable=true;
        __try{index=*reinterpret_cast<const uint32_t*>(ptrs[i]+0x60)&0xffffff;}__except(EXCEPTION_EXECUTE_HANDLER){readable=false;}
        if(!readable)continue;
        const uintptr_t body=array+static_cast<uintptr_t>(index)*0xb0;
        bool seen=false;for(int k=0;k<b&&!seen;++k)seen=bodies[k]==body;
        if(seen||AllocationOf(body)!=arrayAllocation||!HeapObjectPointer(body,low,high,0xb0))continue;
        bodies[b++]=body;
        sprintf_s(label,"body|object=%d|idx=%u",i,index);
        DumpHex(rec,label,reinterpret_cast<const void*>(body),0xb0);
    }
    // One level further (task entry -> hitbox -> owner): heap pointers in the first 0x100 bytes of each object above.
    uintptr_t next[kObject2Dumps]{};int parent[kObject2Dumps]{},field[kObject2Dumps]{};int m=0;
    for(int i=0;i<n&&m<kObject2Dumps;++i){
        for(int f=0;f<static_cast<int>(kObject2Bytes/8)&&m<kObject2Dumps;++f){
            uintptr_t v=0;bool ok=false;
            __try{v=static_cast<uintptr_t>(reinterpret_cast<const uint64_t*>(ptrs[i])[f]);ok=true;}
            __except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
            if(!ok)break;
            bool seen=false;
            for(int a=0;a<n&&!seen;++a)seen=ptrs[a]==v;
            for(int a=0;a<m&&!seen;++a)seen=next[a]==v;
            if(seen||!HeapObjectPointer(v,low,high,kObject2Bytes))continue;
            next[m]=v;parent[m]=i;field[m]=f*8;++m;
        }
    }
    for(int i=0;i<m;++i){
        sprintf_s(label,"object2|parent=%d|field=0x%x",parent[i],field[i]);
        DumpHex(rec,label,reinterpret_cast<const void*>(next[i]),kObject2Bytes);
    }
    char line[200]{};
    sprintf_s(line,"CASTGUARD_OBJECTS|rec=%ld|count=%d|bytes=0x%zx|high_first=0x%zx|bodies=%d|body_array=%p|level2=%d|bytes2=0x%zx",
        static_cast<long>(rec),n,kObjectBytes,kHighFirst,b,reinterpret_cast<void*>(array),m,kObject2Bytes);
    ModuleLog(line);
}

bool PositionBad(const float* p) noexcept {
    for(int k=0;k<3;++k){const float a=p[k]<0?-p[k]:p[k];if(!(a<=kLimit))return true;}
    return false;
}
struct alignas(16) ChrInfo {float pos[4];uint64_t handle;uintptr_t vt;int npc;int read;uint64_t reserved;};   // 48 bytes, no padding
ChrInfo ReadChr(void* chr) noexcept {
    ChrInfo c{};
    __try{
        c.vt=*reinterpret_cast<const uintptr_t*>(chr);c.handle=*reinterpret_cast<const uint64_t*>(static_cast<uint8_t*>(chr)+0x08);
        c.npc=c.vt==gameBase+kEnemyVtable?*reinterpret_cast<const int*>(static_cast<uint8_t*>(chr)+0x70):-1;
        if(chrPosition)chrPosition(chr,c.pos);
        c.read=1;
    }__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&faults);c.read=0;}
    return c;
}
// Every live character in compact lines; players and characters with a bad position also get their own lines.
void DumpCharacters(LONG rec) noexcept {
    char line[1900]{};int used=0,part=0,count=0,badCount=0,players=0;
    const auto flush=[&](){
        if(!used)return;
        char out[1960]{};sprintf_s(out,"CASTGUARD_CHRS|rec=%ld|part=%d|%s",static_cast<long>(rec),part++,line);
        ModuleLog(out);used=0;line[0]=0;
    };
    uint8_t* world=nullptr;uintptr_t local=0;
    __try{
        world=*reinterpret_cast<uint8_t* const*>(gameBase+kWorldGlobalRva);
        if(world)local=*reinterpret_cast<const uintptr_t*>(world+kWorldLocalPlayer);
    }__except(EXCEPTION_EXECUTE_HANDLER){world=nullptr;}
    if(!world){ModuleLog("CASTGUARD_CHRS|no_world");return;}
    for(int group=-1;group<kChrGroups&&count<kMaxChrs;++group){
        // group -1 = the player set embedded at world+0x9A40
        uint8_t* set=nullptr;int slots=0;uint8_t* table=nullptr;
        __try{
            set=group<0?world+kWorldPlayerSet:*reinterpret_cast<uint8_t* const*>(world+kWorldChrSets+static_cast<size_t>(group)*8);
            if(set){
                const uintptr_t vt=*reinterpret_cast<const uintptr_t*>(set);
                if(vt==gameBase+kChrSetVtable||vt==gameBase+kOpenFieldChrSetVtable){
                    slots=*reinterpret_cast<const int*>(set+0x10);table=*reinterpret_cast<uint8_t* const*>(set+0x18);
                }
            }
        }__except(EXCEPTION_EXECUTE_HANDLER){slots=0;table=nullptr;}
        if(!table||slots<=0||slots>4096)continue;
        for(int i=0;i<slots&&count<kMaxChrs;++i){
            void* chr=nullptr;
            __try{chr=*reinterpret_cast<void* const*>(table+static_cast<size_t>(i)*16);}__except(EXCEPTION_EXECUTE_HANDLER){chr=nullptr;}
            if(!chr)continue;
            const ChrInfo c=ReadChr(chr);
            const unsigned long long vtRva=static_cast<unsigned long long>(c.vt>=gameBase?c.vt-gameBase:c.vt);
            const bool isBad=c.read&&PositionBad(c.pos);
            char one[300]{};
            if(group<0){
                ++players;
                sprintf_s(one,"CASTGUARD_CHR_PLAYER|rec=%ld|slot=%d|local=%d|handle=%llx|vtable=%llx|addr=%p|pos=%g,%g,%g|pos_bad=%d",
                    static_cast<long>(rec),i,reinterpret_cast<uintptr_t>(chr)==local?1:0,
                    static_cast<unsigned long long>(c.handle),vtRva,chr,c.pos[0],c.pos[1],c.pos[2],isBad?1:0);
                ModuleLog(one);
            }
            if(isBad&&++badCount<=kMaxBadChrLines){
                sprintf_s(one,"CASTGUARD_CHR_BAD|rec=%ld|group=%d|slot=%d|handle=%llx|vtable=%llx|npc=%d|addr=%p|pos=%g,%g,%g",
                    static_cast<long>(rec),group,i,static_cast<unsigned long long>(c.handle),vtRva,c.npc,chr,c.pos[0],c.pos[1],c.pos[2]);
                ModuleLog(one);
            }
            if(used>static_cast<int>(sizeof(line))-140)flush();
            const int w=sprintf_s(line+used,sizeof(line)-static_cast<size_t>(used),"%d:%llx:%llx:%d:%p:%g,%g,%g;",group,
                static_cast<unsigned long long>(c.handle),vtRva,c.npc,chr,c.pos[0],c.pos[1],c.pos[2]);
            if(w>0)used+=w;
            ++count;
        }
    }
    flush();
    char tail[220]{};
    sprintf_s(tail,"CASTGUARD_CHRS_END|rec=%ld|count=%d|players=%d|bad_positions=%d|local=%p|fields=group:handle:vtable:npc:addr:x,y,z",
        static_cast<long>(rec),count,players,badCount,reinterpret_cast<void*>(local));
    ModuleLog(tail);
}

// head + where the inputs first go bad + both shapes, the cast block and the caller.
void LogInput(const char* head,DWORD tid,const float* vertsB,int countB,const float* vertsA,int countA,const float* cast,
              void* const* returnSlot) noexcept {
    char side='?';int index=-1;float x=0,y=0,z=0;
    __try{
        FirstBad(vertsB,countB,vertsA,countA,cast,side,index);
        const float* v=side=='C'?cast+index*4:side=='A'?vertsA+index*4:side=='B'?vertsB+index*4:nullptr;
        if(v){x=v[0];y=v[1];z=v[2];}
    }__except(EXCEPTION_EXECUTE_HANDLER){InterlockedIncrement(&faults);}
    uintptr_t caller=0;
    __try{caller=returnSlot?reinterpret_cast<uintptr_t>(*returnSlot):0;}__except(EXCEPTION_EXECUTE_HANDLER){caller=0;}
    char line[700]{};
    sprintf_s(line,"%s|tid=%lu|side=%c|index=%d|x=%g|y=%g|z=%g|countA=%d|countB=%d|vertsA=%p|vertsB=%p|cast=%p|return_slot=%p|caller=exe+0x%llx|base=%p",
        head,tid,side,index,x,y,z,countA,countB,vertsA,vertsB,cast,returnSlot,
        static_cast<unsigned long long>(caller>=gameBase?caller-gameBase:caller),reinterpret_cast<void*>(gameBase));
    ModuleLog(line);
}

// One stuck call (or the probe), taken on the control thread while the caller's frames are frozen. Full: stack window,
// cast block, both shapes, objects + bodies + level 2, characters. Noted (another stuck call already has the full
// record): the same without objects and characters.
void RecordHang(const Slot& s,ULONGLONG age,bool full) noexcept {
    const LONG rec=InterlockedIncrement(&records);
    const bool probe=(s.flags&kFlagProbe)!=0;
    char head[160]{};
    sprintf_s(head,"%s|rec=%ld|bad=%ld|input_ok=%d|ms=%llu",probe?"CASTGUARD_PROBE_RECORD":full?"CASTGUARD_HANG":"CASTGUARD_HANG_ALSO",
        static_cast<long>(rec),static_cast<long>(s.serial),(s.flags&kFlagBadInput)?0:1,static_cast<unsigned long long>(age));
    LogInput(head,s.tid,s.vertsB,s.countB,s.vertsA,s.countA,s.cast,s.returnSlot);
    uintptr_t low=0,high=0;ReservationOf(s.returnSlot,low,high);
    const uintptr_t from=reinterpret_cast<uintptr_t>(s.returnSlot);
    const size_t window=(from>=low&&high>from)?((high-from)<kWindow?static_cast<size_t>(high-from):kWindow):0;
    if(window)DumpHex(rec,"stack_from_return_slot",s.returnSlot,window);
    if(s.cast)DumpHex(rec,"cast_block",s.cast,0xb0);
    const auto shape=[](int count){return 0x80+static_cast<size_t>(Clamp(count)<32?Clamp(count):32)*16;};
    if(s.vertsA)DumpHex(rec,"shapeA_minus_0x80",reinterpret_cast<const uint8_t*>(s.vertsA)-0x80,shape(s.countA));
    if(s.vertsB)DumpHex(rec,"shapeB_minus_0x80",reinterpret_cast<const uint8_t*>(s.vertsB)-0x80,shape(s.countB));
    if(full){
        if(window)DumpObjects(rec,s.returnSlot,window,low,high);
        DumpCharacters(rec);
    }
    sprintf_s(head,"CASTGUARD_RECORD_END|rec=%ld|tid=%lu",static_cast<long>(rec),s.tid);
    ModuleLog(head);
}

bool HookGsk(const float* vertsB,int countB,const float* vertsA,int countA,const float* cast,uint8_t* result,uint8_t* result2) {
    const DWORD tid=GetCurrentThreadId();
    Stripe& stripe=stripes[(tid>>2)&63];
    const bool sample=((++stripe.calls)&1023)==0;
    const uint64_t t0=sample?__rdtsc():0;
    const bool ok=InputsOk(vertsB,countB,vertsA,countA,cast);
    void* const* returnSlot=static_cast<void* const*>(_AddressOfReturnAddress());
    LONG serial=0;bool probe=false;
    if(!ok){
        serial=InterlockedIncrement(&bad);
        if(serial<=kBadLines){
            char head[48]{};sprintf_s(head,"CASTGUARD_BAD|n=%ld",static_cast<long>(serial));
            LogInput(head,tid,vertsB,countB,vertsA,countA,cast,returnSlot);
        }
        if constexpr(kSkipBadCasts){ClearResults(result,result2);return false;}
    }else if(probeAt&&InterlockedIncrement(&probeCalls)==probeAt)probe=true;
    const ULONGLONG start=GetTickCount64();
    const int slot=Arm(watch,tid,probe?start-kHangMs:start,serial,(probe?kFlagProbe:0)|(ok?0:kFlagBadInput),
        vertsB,countB,vertsA,countA,cast,returnSlot);
    if(slot<0)InterlockedIncrement(&unwatched);
    if(sample){stripe.sampledCycles+=__rdtsc()-t0;++stripe.samples;}
    if(probe){
        char line[96]{};sprintf_s(line,"CASTGUARD_PROBE|call=%ld|tid=%lu|slot=%d",static_cast<long>(probeAt),tid,slot);ModuleLog(line);
        while(slot>=0&&watch.slots[slot].state!=kRecorded&&GetTickCount64()-start<10000)Sleep(20);
    }
    const bool hit=originalGsk(vertsB,countB,vertsA,countA,cast,result,result2);
    const uint64_t t1=sample?__rdtsc():0;
    const LONG how=Disarm(watch,slot);
    if(sample)stripe.sampledCycles+=__rdtsc()-t1;
    if(how==kRecorded||how==kNoted){
        char line[128]{};
        if(probe)sprintf_s(line,"CASTGUARD_PROBE_DONE|ms=%llu",static_cast<unsigned long long>(GetTickCount64()-start));
        else if(InterlockedIncrement(&slow)<=kSlowLines)
            sprintf_s(line,"CASTGUARD_SLOW_RETURN|tid=%lu|ms=%llu|full=%d",tid,static_cast<unsigned long long>(GetTickCount64()-start),how==kRecorded?1:0);
        if(line[0])ModuleLog(line);
    }
    if(!ok&&InterlockedIncrement(&badReturned)<=kReturnLines){
        char line[128]{};
        sprintf_s(line,"CASTGUARD_BAD_RETURNED|n=%ld|ms=%llu|hit=%d",static_cast<long>(serial),
            static_cast<unsigned long long>(GetTickCount64()-start),hit?1:0);
        ModuleLog(line);
    }
    return hit;
}

double CyclesPerNs() noexcept {
    LARGE_INTEGER f{},a{},b{};QueryPerformanceFrequency(&f);QueryPerformanceCounter(&a);
    const uint64_t c0=__rdtsc();Sleep(200);const uint64_t c1=__rdtsc();QueryPerformanceCounter(&b);
    const double ns=static_cast<double>(b.QuadPart-a.QuadPart)*1e9/static_cast<double>(f.QuadPart);
    return ns>0?static_cast<double>(c1-c0)/ns:0;
}
// Watchdog every 0.5 s; statistics every 60 s when something changed.
DWORD WINAPI Control(void*) {
    const double cpn=CyclesPerNs();
    uint64_t lastCalls=0;LONG lastBad=-1;ULONGLONG lastTick=GetTickCount64(),lastStats=lastTick;
    for(;;){
        Sleep(500);
        Scan(watch,GetTickCount64(),kHangMs,kMaxFull,[](const Slot& s,ULONGLONG age){RecordHang(s,age,true);},
            [](const Slot& s,ULONGLONG age){RecordHang(s,age,false);});
        const ULONGLONG now=GetTickCount64();
        if(now-lastStats<60000)continue;
        lastStats=now;
        uint64_t calls=0,cycles=0,samples=0;
        for(const auto& s:stripes){calls+=s.calls;cycles+=s.sampledCycles;samples+=s.samples;}
        const LONG r=bad;
        if(calls==lastCalls&&r==lastBad)continue;
        const double seconds=static_cast<double>(now-lastTick)/1000.0;
        const double avgNs=(samples&&cpn>0)?static_cast<double>(cycles)/static_cast<double>(samples)/cpn:0;
        char line[400]{};
        sprintf_s(line,"CASTGUARD|calls=%llu|per_s=%.0f|hook_ns_avg=%.1f|hook_ms_per_s=%.4f|samples=%llu|bad=%ld|bad_returned=%ld|hangs=%ld|full=%ld|slow=%ld|unwatched=%ld|faults=%ld",
            static_cast<unsigned long long>(calls),seconds>0?static_cast<double>(calls-lastCalls)/seconds:0,avgNs,
            seconds>0?static_cast<double>(calls-lastCalls)/seconds*avgNs/1e6:0,static_cast<unsigned long long>(samples),
            static_cast<long>(r),static_cast<long>(badReturned),static_cast<long>(watch.c.hangs),static_cast<long>(watch.c.fullRecords),
            static_cast<long>(slow),static_cast<long>(unwatched),static_cast<long>(faults));
        ModuleLog(line);
        lastCalls=calls;lastBad=r;lastTick=now;
    }
}
struct HookInstallLock {
    HANDLE held=nullptr;
    HookInstallLock() noexcept {
        wchar_t name[64]{};swprintf_s(name,L"Local\\EldenNR-HookInstall-%lu",GetCurrentProcessId());
        static HANDLE shared=CreateMutexW(nullptr,FALSE,name);
        const DWORD wait=shared?WaitForSingleObject(shared,3000):WAIT_FAILED;
        if(wait==WAIT_OBJECT_0||wait==WAIT_ABANDONED)held=shared;
    }
    ~HookInstallLock(){if(held)ReleaseMutex(held);}
    HookInstallLock(const HookInstallLock&)=delete;HookInstallLock& operator=(const HookInstallLock&)=delete;
};
template<size_t N> bool Match(uintptr_t rva,const uint8_t (&bytes)[N]) noexcept {
    return memcmp(reinterpret_cast<void*>(gameBase+rva),bytes,N)==0;
}
void ReadSettings() noexcept {
    HMODULE self=nullptr;wchar_t ini[MAX_PATH]{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ReadSettings),&self))return;
    const DWORD n=GetModuleFileNameW(self,ini,MAX_PATH);
    wchar_t* slash=n&&n<MAX_PATH?wcsrchr(ini,L'\\'):nullptr;
    if(!slash||wcscpy_s(slash+1,MAX_PATH-static_cast<size_t>(slash+1-ini),L"NightreignGameplayFixes.ini"))return;
    const UINT at=GetPrivateProfileIntW(L"castguard",L"probe",0,ini);
    probeAt=at>0&&at<1000000?static_cast<LONG>(at):0;
}
DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize||
       !Match(kGskRva,kGskBytes)||!Match(kCallerRva,kCallerBytes)||!Match(kChrPositionRva,kChrPositionBytes)){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    chrPosition=reinterpret_cast<PositionFn>(gameBase+kChrPositionRva);
    bodyTable=Match(kBodyLookupRva,kBodyLookupBytes);
    ReadSettings();
    void* target=reinterpret_cast<void*>(gameBase+kGskRva);
    {
        HookInstallLock lock;
        if(MH_Initialize()!=MH_OK){ModuleLog("HOOK_INIT_FAILED");return 2;}
        if(MH_CreateHook(target,reinterpret_cast<void*>(HookGsk),reinterpret_cast<void**>(&originalGsk))!=MH_OK){
            ModuleLog("HOOK_CREATE_FAILED");return 3;
        }
        if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);ModuleLog("HOOK_ENABLE_FAILED");return 4;}
    }
    char line[200]{};
    sprintf_s(line,"READY_CAST_GUARD|gsk=2758360|caller=1B18124|limit=1e6|on_bad=%s|hang_ms=%llu|max_full=%ld|bodies=%d|probe=%ld",
        kSkipBadCasts?"no_hit":"record_then_native",static_cast<unsigned long long>(kHangMs),static_cast<long>(kMaxFull),
        bodyTable?1:0,static_cast<long>(probeAt));
    ModuleLog(line);
    HANDLE thread=CreateThread(nullptr,0,Control,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
    return 0;
}
}

BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
// Self-test: the check accepts normal shapes and rejects NaN / Inf / the  values on every input; the reject path
// clears both result flags; the object filter; the hang watchdog (single-thread rules and a multi-thread stress); and
// the hot-path costs (check for the  pair, arm + disarm).
#include <cmath>
#include <limits>
#include <chrono>
using namespace castguard;
static int failures=0,checks=0;
static void Check(bool c,const char* what){++checks;if(!c){std::printf("FAIL %s\n",what);++failures;}}

static Watch tw{};
static Watch sw{};
static volatile LONG stressDone=0,stressFull=0,stressNoted=0,stressSlowFull=0,stressSlowNoted=0,stressUnwatched=0;
static DWORD WINAPI StressWorker(void*) {
    const DWORD tid=GetCurrentThreadId();
    alignas(16) float v[4]{};
    for(int i=0;i<150000;++i){
        const int s=Arm(sw,tid,GetTickCount64(),0,0,v,1,v,1,v,nullptr);
        if(s<0){InterlockedIncrement(&stressUnwatched);continue;}
        for(int spin=0;spin<(i&15);++spin)YieldProcessor();
        const LONG how=Disarm(sw,s);
        if(how==kRecorded)InterlockedIncrement(&stressSlowFull);else if(how==kNoted)InterlockedIncrement(&stressSlowNoted);
    }
    InterlockedIncrement(&stressDone);
    return 0;
}

int main(){
    alignas(16) float a[32*4],b[8*4],cast[0xb0/4];
    for(int i=0;i<32;++i){a[i*4]=std::cos(i*0.2f)*0.4f;a[i*4+1]=std::sin(i*0.2f)*0.4f;a[i*4+2]=(i&1)?0.9f:-0.9f;a[i*4+3]=0;}
    for(int i=0;i<8;++i){b[i*4]=(i&1)?0.0037f:-0.0037f;b[i*4+1]=(i&2)?0.0037f:-0.0037f;b[i*4+2]=(i&4)?0.0037f:-0.0037f;b[i*4+3]=0.5f;}
    std::memset(cast,0,sizeof(cast));
    cast[0]=-603.8f;cast[1]=12.f;cast[2]=1450.f;cast[4]=0.4f;cast[5]=-0.1f;cast[6]=0.9f;
    cast[8]=1;cast[13]=1;cast[18]=1;cast[20]=2.5f;cast[21]=-0.3f;cast[22]=4.f;
    // w lanes may hold anything (vertex ids, radii): never checked.
    a[3]=std::numeric_limits<float>::quiet_NaN();cast[7]=std::numeric_limits<float>::infinity();
    Check(InputsOk(b,8,a,32,cast),"normal shapes accepted");
    Check(InputsOk(b,0,a,0,cast),"empty vertex arrays only check the cast block");
    Check(InputsOk(nullptr,8,nullptr,32,nullptr),"null pointers are not dereferenced");
    const float nan=std::numeric_limits<float>::quiet_NaN(),inf=std::numeric_limits<float>::infinity();
    struct Case{float* p;const char* name;char side;int index;} cases[]={
        {&a[17*4+0],"A vertex x NaN",'A',17},{&a[31*4+2],"A last vertex z Inf",'A',31},{&b[7*4+1],"B vertex y NaN",'B',7},
        {&cast[0x50/4],"translation x",'C',5},{&cast[0x10/4+2],"path z",'C',1},{&cast[0x20/4+1],"rotation row",'C',2}};
    for(auto& c:cases){
        for(float bad:{nan,inf,-inf,1.81e31f,-2.0e6f}){
            const float saved=*c.p;*c.p=bad;
            char line[96];std::snprintf(line,sizeof(line),"%s = %g rejected",c.name,bad);
            Check(!InputsOk(b,8,a,32,cast),line);
            char side='?';int index=-1;FirstBad(b,8,a,32,cast,side,index);
            std::snprintf(line,sizeof(line),"%s located",c.name);Check(side==c.side&&index==c.index,line);
            *c.p=saved;
        }
    }
    Check(InputsOk(b,8,a,32,cast),"inputs restored");
    a[5*4]=999999.f;Check(InputsOk(b,8,a,32,cast),"just under the limit accepted");a[5*4]=std::cos(1.0f)*0.4f;
    alignas(16) uint8_t r1[0x50],r2[0x50];std::memset(r1,0xcc,sizeof(r1));std::memset(r2,0xcc,sizeof(r2));
    ClearResults(r1,r2);
    Check(*reinterpret_cast<int32_t*>(r1+0x40)==0&&*reinterpret_cast<int32_t*>(r2+0x40)==0,"both result flags cleared");
    Check(r1[0]==0xcc&&r2[0x44]==0xcc,"only the flags are written");
    ClearResults(r1,nullptr);
    // Object pointer filter: committed private memory only; no stack, image, null, small, unaligned, no-access or
    // too-short region; duplicates once; the high part of the window first.
    {
        auto* heap=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x2000,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
        auto* closed=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x1000,MEM_COMMIT|MEM_RESERVE,PAGE_NOACCESS));
        Check(heap&&closed,"test pages");
        ULONG_PTR low=0,high=0;GetCurrentThreadStackLimits(&low,&high);
        const uint64_t local=reinterpret_cast<uintptr_t>(&low);
        const uint64_t a0=reinterpret_cast<uintptr_t>(heap),a1=reinterpret_cast<uintptr_t>(heap+0x800);
        const uint64_t words[]={0,0x1234,a0,local,reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr)),a0+1,
                                reinterpret_cast<uintptr_t>(closed),reinterpret_cast<uintptr_t>(heap+0x1f00),a1,a0};
        uintptr_t out[8]{};int from[8]{};
        int n=CollectHeapPointers(words,sizeof(words)/8,0,low,high,0x200,out,from,8);
        Check(n==2&&out[0]==a0&&out[1]==a1&&from[0]==2&&from[1]==8,"heap object pointers picked, others skipped");
        Check(CollectHeapPointers(words,sizeof(words)/8,0,low,high,0x200,out,nullptr,1)==1,"stops at the limit");
        n=CollectHeapPointers(words,sizeof(words)/8,8,low,high,0x200,out,from,8);
        Check(n==2&&out[0]==a1&&out[1]==a0&&from[0]==8&&from[1]==9,"high part of the window first");
        n=CollectHeapPointers(words,sizeof(words)/8,8,low,high,0x200,out,from,1);
        Check(n==1&&out[0]==a1,"limit keeps the high part");
        Check(CollectHeapPointers(words,sizeof(words)/8,99,low,high,0x200,out,from,8)==2,"split past the end scans everything");
        VirtualFree(heap,0,MEM_RELEASE);VirtualFree(closed,0,MEM_RELEASE);
    }
    // Hang watchdog rules (tids 4, 8, 12, ... hash to slots 1, 2, 3, ...).
    {
        int fulls=0,notes=0;ULONGLONG lastAge=0;
        const auto full=[&](const Slot&,ULONGLONG age){++fulls;lastAge=age;};
        const auto note=[&](const Slot&,ULONGLONG){++notes;};
        const int s1=Arm(tw,4,1000,0,0,b,8,a,32,cast,nullptr);
        Check(s1==1&&tw.slots[s1].state==kArmed&&tw.slots[s1].vertsA==a&&tw.slots[s1].countB==8,"armed with its inputs");
        Scan(tw,2999,2000,4,full,note);
        Check(fulls==0&&notes==0,"not stuck before 2 s");
        Scan(tw,3000,2000,4,full,note);
        Check(fulls==1&&notes==0&&lastAge==2000&&tw.slots[s1].state==kRecorded&&tw.c.hangs==1,"stuck call recorded in full");
        Scan(tw,9000,2000,4,full,note);
        Check(fulls==1&&notes==0,"recorded once");
        const int s2=Arm(tw,8,1000,7,kFlagBadInput,b,8,a,32,cast,nullptr);
        Scan(tw,3500,2000,4,full,note);
        Check(notes==1&&fulls==1&&tw.slots[s2].state==kNoted&&tw.c.hangs==2,"second stuck call noted while the first is outstanding");
        const int s3=Arm(tw,12,1000,0,kFlagProbe,b,8,a,32,cast,nullptr);
        Scan(tw,3500,2000,4,full,note);
        Check(fulls==2&&tw.c.fullRecords==1&&tw.c.hangs==2&&tw.slots[s3].state==kRecorded,"probe recorded in full without the quota");
        Check(Disarm(tw,s3)==kRecorded&&tw.c.fullOwner==1,"probe return keeps the outstanding record");
        Check(Disarm(tw,s2)==kNoted&&tw.c.fullOwner==1,"noted call return keeps it too");
        Check(Disarm(tw,s1)==kRecorded&&tw.c.fullOwner==0,"slow return frees the full record");
        for(int k=0;k<3;++k){
            const int s=Arm(tw,16,1000,0,0,b,8,a,32,cast,nullptr);
            Scan(tw,5000,2000,4,full,note);
            Check(s>=0&&Disarm(tw,s)==kRecorded,"later stuck call recorded in full again");
        }
        Check(tw.c.fullRecords==4&&fulls==5,"four full records");
        const int s4=Arm(tw,16,1000,0,0,b,8,a,32,cast,nullptr);
        Scan(tw,5000,2000,4,full,note);
        Check(notes==2&&Disarm(tw,s4)==kNoted&&tw.c.fullOwner==0,"after the quota: noted only");
        const int s5=Arm(tw,20,6000,0,0,b,8,a,32,cast,nullptr);
        Scan(tw,5000,2000,4,full,note);
        Check(tw.slots[s5].state==kArmed&&Disarm(tw,s5)==kArmed,"call newer than the scan time is left alone");
        int taken[5];
        for(int k=0;k<5;++k)taken[k]=Arm(tw,24,1000,0,0,b,8,a,32,cast,nullptr);
        Check(taken[0]==6&&taken[3]==9&&taken[4]==-1,"four slots per thread hash, then unwatched");
        for(int k=0;k<4;++k)Disarm(tw,taken[k]);
        Check(Disarm(tw,-1)==kFree,"unwatched call disarms as a no-op");
        bool clean=true;for(const auto& s:tw.slots)clean=clean&&s.state==kFree;
        Check(clean,"all slots free again");
    }
    // Stress: 6 threads arm / disarm while the control loop records everything armed (hangMs 0).
    {
        HANDLE threads[6]{};
        for(auto& t:threads)t=CreateThread(nullptr,0,StressWorker,nullptr,0,nullptr);
        while(stressDone<6){
            Scan(sw,GetTickCount64(),0,1000000,[](const Slot&,ULONGLONG){InterlockedIncrement(&stressFull);},
                [](const Slot&,ULONGLONG){InterlockedIncrement(&stressNoted);});
        }
        WaitForMultipleObjects(6,threads,TRUE,INFINITE);
        for(auto& t:threads)CloseHandle(t);
        bool clean=true;for(const auto& s:sw.slots)clean=clean&&s.state==kFree;
        Check(clean&&sw.c.fullOwner==0,"stress: every slot freed, no record left outstanding");
        Check(stressFull==stressSlowFull&&stressNoted==stressSlowNoted&&sw.c.fullRecords==stressFull&&
              sw.c.hangs==stressFull+stressNoted,"stress: every record matched by its return");
        Check(stressFull>0&&stressNoted>0,"stress exercised both kinds");
        std::printf("stress full=%ld noted=%ld unwatched=%ld\n",static_cast<long>(stressFull),static_cast<long>(stressNoted),
            static_cast<long>(stressUnwatched));
    }
    // Costs: the check for the  pair, and arm + disarm (with the tick read).
    constexpr int kRuns=2000000;volatile int sink=0;
    auto t0=std::chrono::steady_clock::now();
    for(int i=0;i<kRuns;++i){sink+=InputsOk(b,8,a,32,cast);}
    auto t1=std::chrono::steady_clock::now();
    const double ns=std::chrono::duration<double,std::nano>(t1-t0).count()/kRuns;
    Check(sink==kRuns,"benchmark accepted every call");
    static Watch bw{};
    t0=std::chrono::steady_clock::now();
    for(int i=0;i<kRuns;++i){const int s=Arm(bw,GetCurrentThreadId(),GetTickCount64(),0,0,b,8,a,32,cast,nullptr);sink+=Disarm(bw,s);}
    t1=std::chrono::steady_clock::now();
    const double watchNs=std::chrono::duration<double,std::nano>(t1-t0).count()/kRuns;
    Check(sink==kRuns*2,"benchmark arm/disarm returned normally");
    if(failures){std::printf("CASTGUARD_SELF_TEST_FAIL failures=%d\n",failures);return 1;}
    std::printf("CASTGUARD_SELF_TEST_PASS cases=%d check_ns_32_8=%.1f watch_ns=%.1f\n",checks,ns,watchNs);
    return 0;
}
#endif
