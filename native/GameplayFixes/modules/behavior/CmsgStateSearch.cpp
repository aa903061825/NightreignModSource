// CMSG enclosing-state lookup memo (module "behavior").
// nightreign.exe 1.3.3.0 (SHA-256 9545e873...).
// (player stall capture, static RE, BehUserData path counts for every package line).
//
// When a CustomManualSelectorGenerator activates, the game looks for the state machine state that
// encloses it. The fast path (0x1b4e790) decodes hkbNode::m_userData; when that fails it calls
// FindEnclosingState (0x1b4e880), a depth-first walk over the whole behavior graph:
//
//   StateInfo* Find(ctx,target,node,parentSm,stateInfo)
//     if node->m_id==target->m_id: return stateInfo
//     if node is an hkbStateMachine: for each state s: r=Find(ctx,target,s->generator,node,s); if r: return r
//     else: for each non-null child c of node->getChildren(4): r=Find(ctx,target,c,parentSm,stateInfo); if r: return r
//     return null
//
// The walk keeps no record of what it already searched, so a subtree shared by many parents is
// walked once per path. The player graph c0000 grew to ~11M root-to-leaf paths (vanilla ~40k), so
// one miss costs ~0.3 s: the stall players see every few seconds (Executor sheathing, training).
//
// Memo, per top-level lookup and thread: a node whose call returned null while stateInfo was
// non-null is answered null again without walking it. This is exact. Below such a call every
// stateInfo handed down is non-null (the caller's own, or a state pointer the native loop
// dereferences), so the walk returns non-null at the first node whose m_id matches; a null result
// proves that no node of the subtree matches, whatever parentSm/stateInfo a later caller passes.
// Calls with stateInfo==null (only the graph top, above the first state machine) are never
// remembered, because a match there also returns null. The visiting order is unchanged, so the
// first match, and with it the returned StateInfo, is the native walk's.
//
// Known misses, across lookups: a top-level walk that returned null is answered null again for the
// same (root, parentSm, stateInfo, target m_id, target m_name). The walk only reads the template graph
// under root, which does not change once loaded, and compares m_id, so the same inputs give the same
// answer; found results are never kept. The only caller (0x1b4e790) passes root = ctx+8 (or the
// graph's root generator) and null parentSm/stateInfo, and only when the target's m_userData is 0.
// In c0000 that happens for exactly nine vanilla CMSGs the root cannot reach (SwordArtsWaistR_CMSG,
// SwordArtsToBothHand_CMSG, SwordArtsBackR/ShoulderR/SpeaR, four GuardEnd*Idle_CMSG02): the load walk
// never gives them a state, so every activation walked the whole graph and found nothing
// (Executor sheathing, switching to two hands after a skill, guard end). Now only the first one does.
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cwchar>
#ifndef BEHAVIOR_SELF_TEST
#include "MinHook.h"
#endif

namespace {
// ---------------------------------------------------------------- ABI
constexpr uint32_t kTimestamp=0x69e0dc2a;
constexpr uint32_t kImageSize=0x7c5d600;
// FindEnclosingState from its entry through the child loop's recursive call and result test.
constexpr uintptr_t kFindRva=0x1b4e880;
constexpr uint8_t kFindBytes[]={
    0x48,0x89,0x5c,0x24,0x08,0x4c,0x89,0x4c,0x24,0x20,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x8b,0xec,
    0x48,0x83,0xec,0x50,0x4d,0x8b,0xf1,0x49,0x8b,0xd8,0x4c,0x8b,0xfa,0x4c,0x8b,0xe1,0x0f,0xb7,0x42,0x50,0x66,0x41,0x39,0x40,
    0x50,0x75,0x09,0x48,0x8b,0x45,0x60,0xe9,0x35,0x02,0x00,0x00,0x48,0x8b,0xcb,0xe8,0x9c,0xa8,0x67,0xfe,0x48,0x8d,0x0d,0x25,
    0xb9,0xee,0x01,0x48,0x3b,0xc1,0x75,0x58,0x48,0x63,0xb3,0xe8,0x00,0x00,0x00,0x48,0x85,0xf6,0x0f,0x8e,0x0f,0x02,0x00,0x00,
    0x33,0xff,0x0f,0x1f,0x40,0x00,0x66,0x66,0x0f,0x1f,0x84,0x00,0x00,0x00,0x00,0x00,0x48,0x8b,0x83,0xe0,0x00,0x00,0x00,0x4c,
    0x8b,0x04,0xf8,0x4c,0x89,0x44,0x24,0x20,0x4c,0x8b,0xcb,0x4d,0x8b,0x40,0x60,0x49,0x8b,0xd7,0x49,0x8b,0xcc,0xe8,0x6e,0xff,
    0xff,0xff,0x90,0xe9,0x76,0x7e,0x3c,0xff,0xcc,0xbe,0x2f,0x48,0xff,0xc7,0x48,0x3b,0xfe,0x7c,0xcd,0xe9,0xc7,0x01,0x00,0x00,
    0x33,0xff,0x89,0x7d,0xe8,0x89,0x7d,0xf8,0x48,0x89,0x7d,0xe0,0xc7,0x45,0xec,0x00,0x00,0x00,0x80,0x48,0x89,0x7d,0xf0,0x48,
    0x8d,0x45,0xe0,0x48,0x89,0x45,0x48,0x48,0x8b,0x03,0x4c,0x8d,0x45,0x48,0x8d,0x57,0x04,0x48,0x8b,0xcb,0xff,0x50,0x58,0x48,
    0x8b,0x45,0x48,0x4c,0x63,0x68,0x08,0x4d,0x85,0xed,0x7e,0x4f,0x8b,0xdf,0x8b,0xf7,0x0f,0x1f,0x84,0x00,0x00,0x00,0x00,0x00,
    0x48,0x8b,0x08,0x4c,0x8b,0x04,0x0e,0x4d,0x85,0xc0,0x74,0x2b,0x48,0x8b,0x45,0x60,0x48,0x89,0x44,0x24,0x20,0x4d,0x8b,0xce,
    0x49,0x8b,0xd7,0x49,0x8b,0xcc,0xe8,0xed,0xfe,0xff,0xff,0x4c,0x8b,0xf0,0x48,0x85,0xc0,0x0f,0x85,0x83,0x00,0x00,0x00,0x48,
    0x8b,0x45,0x48,0x4c,0x8b,0x75,0x58};
static_assert(sizeof(kFindBytes)==0x127);
// The state loop's result test, moved out of the function body: test rax,rax; jne return; jmp next state.
constexpr uintptr_t kFindStateTailRva=0xf1678e;
constexpr uint8_t kFindStateTailBytes[]={0x48,0x85,0xc0,0x0f,0x85,0x5a,0x83,0xc3,0x00,0xe9,0x7f,0x81,0xc3,0x00};
constexpr uintptr_t kNodeUserData=0x40;   // hkbNode::m_userData (CMSG: packed state machine/state index)
constexpr uintptr_t kNodeName=0x48;       // hkbNode::m_name (hkStringPtr, bit 0 = owned)
constexpr uintptr_t kNodeId=0x50;         // hkbNode::m_id (uint16)
constexpr uintptr_t kNodeCloneState=0x52; // hkbNode::m_cloneState
constexpr uintptr_t kStateName=0x68;      // hkbStateMachine::StateInfo::m_name
constexpr uintptr_t kStateId=0x70;        // hkbStateMachine::StateInfo::m_stateId

using FindFn=void*(__fastcall*)(void*,void*,void*,void*,void*);
FindFn originalFind=nullptr;
volatile LONG memoEnabled=1;
uintptr_t gameBase=0;
LARGE_INTEGER frequency{};

// ---------------------------------------------------------------- memo tables
// Open addressing on node pointers; a per-lookup stamp empties a table in O(1).
constexpr unsigned kTableBits=17,kTableSize=1u<<kTableBits,kTableMask=kTableSize-1;
constexpr unsigned kTableLimit=kTableSize/10*7;   // past 70% load nothing more is remembered (still exact)
constexpr unsigned kPoolSize=8;                   // concurrent lookups with a table; any more run natively
struct Table {uintptr_t keys[kTableSize];uint32_t stamps[kTableSize];uint32_t stamp;unsigned count;};
struct PoolSlot {volatile LONG busy;Table* volatile table;};
PoolSlot pool[kPoolSize]{};

unsigned Home(uintptr_t key) noexcept {
    return static_cast<unsigned>((static_cast<unsigned long long>(key>>4)*0x9E3779B97F4A7C15ull)>>(64-kTableBits));
}
bool Contains(const Table& t,uintptr_t key) noexcept {
    for(unsigned i=Home(key);;i=(i+1)&kTableMask){
        if(t.stamps[i]!=t.stamp)return false;
        if(t.keys[i]==key)return true;
    }
}
void Insert(Table& t,uintptr_t key) noexcept {
    if(t.count>=kTableLimit)return;
    for(unsigned i=Home(key);;i=(i+1)&kTableMask){
        if(t.stamps[i]!=t.stamp){t.keys[i]=key;t.stamps[i]=t.stamp;++t.count;return;}
        if(t.keys[i]==key)return;
    }
}
void Begin(Table& t) noexcept {
    t.count=0;
    if(++t.stamp==0){memset(t.stamps,0,sizeof(t.stamps));t.stamp=1;}
}
Table* NewTable() noexcept {
    return static_cast<Table*>(VirtualAlloc(nullptr,sizeof(Table),MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
}

volatile LONG64 lookups=0,memoLookups=0,nativeLookups=0,poolBusy=0,allocFailed=0,cachedLookups=0;
volatile LONG64 sumMicros=0,maxMicros=0,over16ms=0,sumCalls=0,sumSkips=0;

// ---------------------------------------------------------------- known misses (see the header)
constexpr unsigned kMisses=64;
struct Miss {const void* root;const void* parentSm;const void* stateInfo;unsigned long long name;uint16_t id;};
Miss misses[kMisses]{};
unsigned missCount=0,missNext=0;
SRWLOCK missLock=SRWLOCK_INIT;

// The target's m_id and an FNV-1a of its m_name; false when either cannot be read (nothing is kept then).
bool MissKey(const void* target,Miss& key) noexcept {
    __try {
        const auto* node=static_cast<const uint8_t*>(target);
        key.id=*reinterpret_cast<const uint16_t*>(node+kNodeId);
        const auto raw=*reinterpret_cast<const uintptr_t*>(node+kNodeName)&~uintptr_t{1};
        const char* text=reinterpret_cast<const char*>(raw);
        if(!text||!text[0])return false;
        unsigned long long h=0xcbf29ce484222325ull;
        for(size_t i=0;i<256&&text[i];++i){h^=static_cast<uint8_t>(text[i]);h*=0x100000001b3ull;}
        key.name=h;
        return true;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
bool SameMiss(const Miss& a,const Miss& b) noexcept {
    return a.root==b.root&&a.parentSm==b.parentSm&&a.stateInfo==b.stateInfo&&a.id==b.id&&a.name==b.name;
}
bool KnownMiss(const Miss& key) noexcept {
    AcquireSRWLockShared(&missLock);
    bool hit=false;
    for(unsigned i=0;i<missCount&&!hit;++i)hit=SameMiss(misses[i],key);
    ReleaseSRWLockShared(&missLock);
    return hit;
}
void RememberMiss(const Miss& key) noexcept {
    AcquireSRWLockExclusive(&missLock);
    bool present=false;
    for(unsigned i=0;i<missCount&&!present;++i)present=SameMiss(misses[i],key);
    if(!present){misses[missNext]=key;missNext=(missNext+1)%kMisses;if(missCount<kMisses)++missCount;}
    ReleaseSRWLockExclusive(&missLock);
}

Table* Acquire(unsigned& index) noexcept {
    for(unsigned i=0;i<kPoolSize;++i){
        if(InterlockedCompareExchange(&pool[i].busy,1,0)!=0)continue;
        Table* t=pool[i].table;
        if(!t){
            t=NewTable();
            if(!t){InterlockedExchange(&pool[i].busy,0);InterlockedIncrement64(&allocFailed);return nullptr;}
            pool[i].table=t;
        }
        index=i;return t;
    }
    InterlockedIncrement64(&poolBusy);
    return nullptr;
}
void Release(unsigned index) noexcept {InterlockedExchange(&pool[index].busy,0);}

// ---------------------------------------------------------------- lookup records (first 64 are logged)
constexpr unsigned kRecords=64;
struct Record {
    volatile LONG ready;
    unsigned remembered;
    bool memo,found,cached;
    uint16_t id;
    uint8_t clone;
    int32_t stateId;
    unsigned long long userData,calls,skips;
    double ms;
    char name[64],state[64];
};
Record records[kRecords]{};
volatile LONG recordNext=0;

void CopyName(char (&out)[64],const void* object,uintptr_t offset) noexcept {
    out[0]=0;
    __try {
        const auto raw=*reinterpret_cast<const uintptr_t*>(static_cast<const uint8_t*>(object)+offset)&~uintptr_t{1};
        const char* text=reinterpret_cast<const char*>(raw);
        if(!text)return;
        size_t i=0;
        for(;i+1<sizeof(out)&&text[i];++i){const char c=text[i];out[i]=(c>=0x20&&c<0x7f&&c!='|')?c:'?';}
        out[i]=0;
    } __except(EXCEPTION_EXECUTE_HANDLER){out[0]='!';out[1]=0;}
}
void Note(void* target,void* result,double ms,unsigned long long calls,unsigned long long skips,unsigned remembered,bool memo,bool cached=false) noexcept {
    InterlockedIncrement64(&lookups);
    InterlockedIncrement64(cached?&cachedLookups:memo?&memoLookups:&nativeLookups);
    const auto micros=static_cast<LONG64>(ms*1000.0);
    InterlockedAdd64(&sumMicros,micros);
    InterlockedAdd64(&sumCalls,static_cast<LONG64>(calls));
    InterlockedAdd64(&sumSkips,static_cast<LONG64>(skips));
    if(ms>=16.0)InterlockedIncrement64(&over16ms);
    for(LONG64 seen=maxMicros;micros>seen;){
        const LONG64 prior=InterlockedCompareExchange64(&maxMicros,micros,seen);
        if(prior==seen)break;
        seen=prior;
    }
    const LONG slot=InterlockedIncrement(&recordNext)-1;
    if(slot<0||static_cast<unsigned>(slot)>=kRecords)return;
    Record& r=records[slot];
    r.ms=ms;r.calls=calls;r.skips=skips;r.remembered=remembered;r.memo=memo;r.found=result!=nullptr;r.cached=cached;
    r.id=0;r.clone=0;r.userData=0;r.stateId=-1;
    __try {
        const auto* node=static_cast<const uint8_t*>(target);
        r.userData=*reinterpret_cast<const unsigned long long*>(node+kNodeUserData);
        r.id=*reinterpret_cast<const uint16_t*>(node+kNodeId);
        r.clone=*(node+kNodeCloneState);
        if(result)r.stateId=*reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(result)+kStateId);
    } __except(EXCEPTION_EXECUTE_HANDLER){}
    CopyName(r.name,target,kNodeName);
    if(result)CopyName(r.state,result,kStateName);else r.state[0]=0;
    InterlockedExchange(&r.ready,1);
}

// ---------------------------------------------------------------- hook
struct Search {Table* table;void* target;unsigned depth;unsigned long long calls,skips;};
thread_local Search search{};

void* TopLevel(void* ctx,void* target,void* node,void* parentSm,void* stateInfo) {
    Search& s=search;
    Miss key{node,parentSm,stateInfo,0,0};
    const bool keyed=memoEnabled&&MissKey(target,key);
    if(keyed&&KnownMiss(key)){
        Note(target,nullptr,0.0,0,0,0,true,true);
        return nullptr;
    }
    unsigned index=0;
    Table* t=memoEnabled?Acquire(index):nullptr;
    if(t)Begin(*t);
    s.table=t;s.target=target;s.depth=1;s.calls=1;s.skips=0;
    LARGE_INTEGER start{},end{};
    QueryPerformanceCounter(&start);
    void* result=nullptr;
    unsigned remembered=0;
    __try {result=originalFind(ctx,target,node,parentSm,stateInfo);}
    __finally {
        remembered=t?t->count:0;
        s.depth=0;s.table=nullptr;s.target=nullptr;
        if(t)Release(index);
    }
    QueryPerformanceCounter(&end);
    if(keyed&&!result)RememberMiss(key);
    const double ms=frequency.QuadPart?static_cast<double>(end.QuadPart-start.QuadPart)*1000.0/static_cast<double>(frequency.QuadPart):0.0;
    Note(target,result,ms,s.calls,s.skips,remembered,t!=nullptr);
    return result;
}
// Replaces the entry of FindEnclosingState, so the native body's recursive calls come back here too.
void* __fastcall HookFind(void* ctx,void* target,void* node,void* parentSm,void* stateInfo) {
    Search& s=search;
    if(!s.depth)return TopLevel(ctx,target,node,parentSm,stateInfo);
    ++s.calls;
    Table* t=s.table;
    if(!t||target!=s.target){
        // No table, or a lookup for another target nested inside this one: native walk.
        ++s.depth;void* r=originalFind(ctx,target,node,parentSm,stateInfo);--s.depth;
        return r;
    }
    const auto key=reinterpret_cast<uintptr_t>(node);
    if(Contains(*t,key)){++s.skips;return nullptr;}
    ++s.depth;
    void* r=originalFind(ctx,target,node,parentSm,stateInfo);
    --s.depth;
    if(!r&&stateInfo)Insert(*t,key);
    return r;
}

#ifndef BEHAVIOR_SELF_TEST
void ModuleLog(const char* event,unsigned long code=0) noexcept {gameplay_host::Log(FIX_MODULE_ID,event,code);}

void ReadSettings() noexcept {
    HMODULE self=nullptr;wchar_t ini[MAX_PATH]{};
    if(!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ReadSettings),&self))return;
    const DWORD n=GetModuleFileNameW(self,ini,MAX_PATH);
    wchar_t* slash=n&&n<MAX_PATH?wcsrchr(ini,L'\\'):nullptr;
    if(!slash||wcscpy_s(slash+1,MAX_PATH-static_cast<size_t>(slash+1-ini),L"NightreignGameplayFixes.ini"))return;
    // memo=0 keeps the hook for timing records but walks natively (A/B against the same build).
    memoEnabled=GetPrivateProfileIntW(L"behavior",L"memo",1,ini)?1:0;
}
void FlushRecords(LONG& flushed) noexcept {
    while(flushed<static_cast<LONG>(kRecords)&&records[flushed].ready){
        const Record& r=records[flushed];
        char line[512]{};
        sprintf_s(line,"LOOKUP|n=%ld|ms=%.3f|calls=%llu|skipped=%llu|remembered=%u|memo=%d|cached=%d|found=%d|cmsg=%s|id=%u|clone=%u|userData=0x%llx|state=%s|stateId=%d",
            flushed+1,r.ms,r.calls,r.skips,r.remembered,r.memo?1:0,r.cached?1:0,r.found?1:0,r.name,static_cast<unsigned>(r.id),
            static_cast<unsigned>(r.clone),r.userData,r.state,r.stateId);
        ModuleLog(line);
        ++flushed;
    }
}
void LogStats() noexcept {
    const long long n=lookups;
    char line[384]{};
    sprintf_s(line,"STATS|lookups=%lld|memo=%lld|cached=%lld|native=%lld|pool_busy=%lld|alloc_failed=%lld|avg_ms=%.3f|max_ms=%.3f|over_16ms=%lld|avg_calls=%lld|avg_skipped=%lld",
        n,static_cast<long long>(memoLookups),static_cast<long long>(cachedLookups),static_cast<long long>(nativeLookups),static_cast<long long>(poolBusy),
        static_cast<long long>(allocFailed),n?static_cast<double>(sumMicros)/1000.0/static_cast<double>(n):0.0,
        static_cast<double>(maxMicros)/1000.0,static_cast<long long>(over16ms),
        n?static_cast<long long>(sumCalls)/n:0LL,n?static_cast<long long>(sumSkips)/n:0LL);
    ModuleLog(line);
}
DWORD WINAPI Control(void*) {
    LONG flushed=0;long long lastLookups=0;ULONGLONG lastStats=GetTickCount64();bool replacedLogged=false;
    for(;;){
        Sleep(1000);
        FlushRecords(flushed);
        const ULONGLONG now=GetTickCount64();
        if(now-lastStats<10000)continue;
        lastStats=now;
        const long long total=lookups;
        if(total!=lastLookups){lastLookups=total;LogStats();}
        if(!replacedLogged&&*reinterpret_cast<volatile const uint8_t*>(gameBase+kFindRva)!=0xE9){
            replacedLogged=true;ModuleLog("HOOK_BYTES_REPLACED");
        }
    }
}
// Same process-wide mutex the overlay DLLs take, so concurrent MinHook installs never race.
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
DWORD WINAPI Install(void*) {
    gameBase=reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    auto* dos=reinterpret_cast<IMAGE_DOS_HEADER*>(gameBase);
    auto* nt=reinterpret_cast<IMAGE_NT_HEADERS64*>(gameBase+dos->e_lfanew);
    if(dos->e_magic!=IMAGE_DOS_SIGNATURE||nt->Signature!=IMAGE_NT_SIGNATURE||
       nt->FileHeader.TimeDateStamp!=kTimestamp||nt->OptionalHeader.SizeOfImage!=kImageSize||
       !Match(kFindRva,kFindBytes)||!Match(kFindStateTailRva,kFindStateTailBytes)){
        ModuleLog("UNSUPPORTED_OR_OCCUPIED_ABI");return 1;
    }
    ReadSettings();
    QueryPerformanceFrequency(&frequency);
    // One table up front, paged in here, so the first lookup in game does not fault it in.
    if(Table* t=NewTable()){
        auto* bytes=reinterpret_cast<volatile uint8_t*>(t);
        for(size_t offset=0;offset<sizeof(Table);offset+=4096)bytes[offset]=0;
        pool[0].table=t;
    }
    void* find=reinterpret_cast<void*>(gameBase+kFindRva);
    {
        HookInstallLock lock;
        if(MH_Initialize()!=MH_OK){ModuleLog("HOOK_INIT_FAILED");return 2;}
        if(MH_CreateHook(find,reinterpret_cast<void*>(HookFind),reinterpret_cast<void**>(&originalFind))!=MH_OK){
            ModuleLog("HOOK_CREATE_FAILED");return 3;
        }
        if(MH_EnableHook(find)!=MH_OK){MH_RemoveHook(find);ModuleLog("HOOK_ENABLE_FAILED");return 4;}
    }
    char line[160]{};
    sprintf_s(line,"READY_CMSG_STATE_LOOKUP_MEMO|memo=%ld|table=%u|pool=%u|known_misses=%u",static_cast<long>(memoEnabled),kTableSize,kPoolSize,kMisses);
    ModuleLog(line);
    HANDLE thread=CreateThread(nullptr,0,Control,nullptr,0,nullptr);
    if(thread)CloseHandle(thread);
    return 0;
}
#endif
}

#ifndef BEHAVIOR_SELF_TEST
BOOL WINAPI DllMain(HINSTANCE,DWORD reason,LPVOID) {
    if(reason==DLL_PROCESS_ATTACH){HANDLE thread=CreateThread(nullptr,0,Install,nullptr,0,nullptr);if(thread)CloseHandle(thread);}
    return TRUE;
}
#else
// ---------------------------------------------------------------- self test (synthetic graphs)
#include <algorithm>
#include <random>
#include <vector>
namespace {
int checks=0;
void Check(bool condition,const char* what){++checks;if(!condition){fprintf(stderr,"FAIL %d %s\n",checks,what);ExitProcess(1);}}
struct NodeHead {uint8_t head[0x40];unsigned long long userData;const char* name;uint16_t id;uint8_t cloneState,type;uint8_t pad[4];};
static_assert(offsetof(NodeHead,userData)==kNodeUserData&&offsetof(NodeHead,name)==kNodeName&&
              offsetof(NodeHead,id)==kNodeId&&offsetof(NodeHead,cloneState)==kNodeCloneState);
struct FakeState;
struct FakeNode : NodeHead {bool isSm=false;std::vector<FakeNode*> children;std::vector<FakeState*> states;};
struct StateHead {uint8_t head[0x60];FakeNode* generator;const char* name;int32_t stateId;uint8_t pad[12];};
static_assert(offsetof(StateHead,generator)==0x60&&offsetof(StateHead,name)==kStateName&&offsetof(StateHead,stateId)==kStateId);
struct FakeState : StateHead {};

// The native body: same order and result rule as 0x1b4e880. Its recursive call reaches `recurse`,
// which is the hooked entry (HookFind) in hooked runs and the body itself in reference runs.
FindFn recurse=nullptr;
thread_local unsigned long long bodies=0;
void* __fastcall FakeNative(void* ctx,void* target,void* node,void* parentSm,void* stateInfo){
    ++bodies;
    auto* n=static_cast<FakeNode*>(node);auto* t=static_cast<FakeNode*>(target);
    if(n->id==t->id)return stateInfo;
    if(n->isSm){
        for(FakeState* s:n->states){void* r=recurse(ctx,target,s->generator,n,s);if(r)return r;}
    }else{
        for(FakeNode* c:n->children){if(!c)continue;void* r=recurse(ctx,target,c,parentSm,stateInfo);if(r)return r;}
    }
    return nullptr;
}
void* Reference(FakeNode* root,FakeNode* target,unsigned long long& visited){
    recurse=FakeNative;bodies=0;
    void* r=FakeNative(nullptr,target,root,nullptr,nullptr);
    visited=bodies;return r;
}
void* Hooked(FakeNode* root,FakeNode* target,unsigned long long& visited){
    recurse=HookFind;originalFind=FakeNative;bodies=0;
    void* r=HookFind(nullptr,target,root,nullptr,nullptr);
    visited=bodies;return r;
}
bool Idle(){
    for(const auto& slot:pool)if(slot.busy)return false;
    return search.depth==0&&search.table==nullptr&&search.target==nullptr;
}
struct Graph {
    std::vector<FakeNode*> nodes;std::vector<FakeState*> states;
    Graph()=default;Graph(const Graph&)=delete;Graph& operator=(const Graph&)=delete;
    ~Graph(){for(auto* n:nodes)delete n;for(auto* s:states)delete s;}
    FakeNode* Node(uint16_t id,bool sm=false){auto* n=new FakeNode{};n->id=id;n->isSm=sm;nodes.push_back(n);return n;}
    FakeState* State(FakeNode* sm,FakeNode* generator){
        auto* s=new FakeState{};s->generator=generator;s->stateId=static_cast<int32_t>(states.size());
        states.push_back(s);sm->states.push_back(s);return s;
    }
};
// Random DAG: node 0 is the graph (not a state machine), node 1 the root state machine; edges only
// go forward, so subtrees are shared by many parents; ids collide on purpose (the native ids are 16-bit).
void Random(Graph& g,std::mt19937& rng,unsigned n,unsigned idRange){
    for(unsigned i=0;i<n;++i)g.Node(static_cast<uint16_t>(rng()%idRange),i==1||(i>1&&rng()%4==0));
    g.nodes[0]->children.push_back(g.nodes[1]);
    if(rng()%2)g.nodes[0]->children.push_back(g.nodes[1+rng()%(n-1)]);  // a second branch above any state machine
    for(unsigned i=1;i+1<n;++i){
        FakeNode* node=g.nodes[i];
        const unsigned fan=i==1?2+rng()%3:rng()%4;
        for(unsigned k=0;k<fan;++k){
            FakeNode* child=g.nodes[i+1+rng()%std::min(n-i-1,10u)];
            if(node->isSm)g.State(node,child);
            else node->children.push_back(rng()%7==0?nullptr:child);
        }
    }
}
}
int main(){
    QueryPerformanceFrequency(&frequency);
    std::mt19937 rng(20261105);
    // 1. Random graphs: every node as target plus one absent id; result must be the native one.
    unsigned long long refTotal=0,hookTotal=0;unsigned lookupsChecked=0;
    for(unsigned graph=0;graph<400;++graph){
        Graph g;Random(g,rng,12+rng()%60,graph%2?8:40);
        std::vector<FakeNode*> targets(g.nodes.begin(),g.nodes.end());
        FakeNode absent{};absent.id=999;targets.push_back(&absent);
        for(FakeNode* target:targets){
            unsigned long long ref=0,hook=0;
            void* expected=Reference(g.nodes[0],target,ref);
            void* actual=Hooked(g.nodes[0],target,hook);
            Check(actual==expected,"memo result equals native result");
            Check(hook<=ref,"memo never walks more");
            Check(Idle(),"lookup state released");
            refTotal+=ref;hookTotal+=hook;++lookupsChecked;
        }
    }
    // 2. Shared diamonds under a state (the c0000 shape): 2^k paths natively, about 3k with the memo.
    {
        Graph g;FakeNode* top=g.Node(1);FakeNode* sm=g.Node(2,true);top->children.push_back(sm);
        FakeNode* entry=g.Node(3);g.State(sm,entry);FakeNode* cur=entry;
        const unsigned k=16;
        for(unsigned i=0;i<k;++i){
            FakeNode* a=g.Node(static_cast<uint16_t>(10+3*i));FakeNode* b=g.Node(static_cast<uint16_t>(11+3*i));
            FakeNode* next=g.Node(static_cast<uint16_t>(12+3*i));
            cur->children={a,b};a->children={next};b->children={next};cur=next;
        }
        FakeNode* innerSm=g.Node(500,true);cur->children={innerSm};FakeNode* leaf=g.Node(501);
        FakeState* leafState=g.State(innerSm,leaf);
        FakeNode absent{};absent.id=999;FakeNode wanted{};wanted.id=501;
        unsigned long long ref=0,hook=0;
        Check(Reference(top,&absent,ref)==nullptr&&Hooked(top,&absent,hook)==nullptr,"diamond miss");
        Check(ref>(1ull<<k)&&hook<=3ull*k+8,"diamond miss walks each node once");
        Check(Reference(top,&wanted,ref)==leafState&&Hooked(top,&wanted,hook)==leafState,"diamond hit returns the leaf state");
        // 40 diamonds: 2^40 native paths; the memo still answers in linear time.
        for(unsigned i=k;i<40;++i){
            FakeNode* a=g.Node(static_cast<uint16_t>(10+3*i));FakeNode* b=g.Node(static_cast<uint16_t>(11+3*i));
            FakeNode* next=g.Node(static_cast<uint16_t>(12+3*i));
            a->children={next};b->children={next};
            FakeNode* last=cur;last->children={a,b};cur=next;
        }
        cur->children={innerSm};
        Check(Hooked(top,&absent,hook)==nullptr&&hook<=3ull*40+8,"40 diamonds miss in linear time");
        Check(Hooked(top,&wanted,hook)==leafState,"40 diamonds hit");
        Check(Idle(),"diamond lookups released");
    }
    // 3. A match above the first state machine returns the null stateInfo and the walk goes on; the
    //    same node reached later through a state must still be found (never remembered at null).
    {
        Graph g;FakeNode* top=g.Node(1);FakeNode* side=g.Node(2);FakeNode* shared=g.Node(77);
        FakeNode* sm=g.Node(3,true);top->children={side,sm};side->children={shared};
        FakeNode* filler=g.Node(4);FakeState* first=g.State(sm,filler);(void)first;
        FakeState* viaState=g.State(sm,shared);
        FakeNode wanted{};wanted.id=77;
        unsigned long long ref=0,hook=0;
        Check(Reference(top,&wanted,ref)==viaState,"native finds the state path");
        Check(Hooked(top,&wanted,hook)==viaState,"memo finds the state path too");
        // Same with the shared node first reached under the state machine and missed (different id).
        FakeNode other{};other.id=4;
        Check(Hooked(top,&other,hook)==first&&Reference(top,&other,ref)==first,"other target");
    }
    // 4. Pool exhausted: native walk, same result; disabled memo: native walk, same count.
    {
        Graph g;Random(g,rng,60,12);FakeNode absent{};absent.id=999;
        unsigned long long ref=0,hook=0;
        for(auto& slot:pool)slot.busy=1;
        const auto busyBefore=poolBusy;
        Check(Hooked(g.nodes[0],g.nodes[30],hook)==Reference(g.nodes[0],g.nodes[30],ref)&&hook==ref,"pool exhausted runs natively");
        Check(poolBusy==busyBefore+1,"pool exhaustion counted");
        for(auto& slot:pool)slot.busy=0;
        memoEnabled=0;
        Check(Hooked(g.nodes[0],&absent,hook)==nullptr&&Reference(g.nodes[0],&absent,ref)==nullptr&&hook==ref,"memo off is native");
        memoEnabled=1;
        Check(Idle(),"released after fallbacks");
    }
    // 5. Stamp wrap clears the table; the limit stops remembering without breaking lookups.
    {
        Graph g;Random(g,rng,50,10);
        unsigned long long ref=0,hook=0;
        Check(pool[0].table!=nullptr,"table allocated");
        pool[0].table->stamp=0xffffffffu;
        for(FakeNode* target:g.nodes)Check(Hooked(g.nodes[0],target,hook)==Reference(g.nodes[0],target,ref),"after stamp wrap");
        Check(pool[0].table->stamp>=1&&pool[0].table->stamp<1000,"stamp wrapped");
        Table& t=*pool[0].table;Begin(t);
        for(uintptr_t i=1;i<=kTableLimit+100;++i)Insert(t,i*16);
        Check(t.count==kTableLimit,"limit holds");
        bool all=true;for(uintptr_t i=1;i<=kTableLimit;++i)all=all&&Contains(t,i*16);
        Check(all,"every remembered key found");
        Check(!Contains(t,(kTableLimit+50)*16)&&!Contains(t,8),"keys past the limit and absent keys not found");
        Begin(t);Check(!Contains(t,16),"new stamp empties the table");
    }
    // 6. A lookup for another target nested inside a running one never uses that memo.
    {
        Graph g;Random(g,rng,40,9);
        unsigned long long ref=0;
        unsigned index=0;Table* t=Acquire(index);Check(t!=nullptr,"acquire");Begin(*t);
        for(FakeNode* n:g.nodes)Insert(*t,reinterpret_cast<uintptr_t>(n));  // poison: everything "searched"
        FakeNode outer{};outer.id=998;
        search.table=t;search.target=&outer;search.depth=1;
        for(FakeNode* target:g.nodes){
            void* expected=Reference(g.nodes[0],target,ref);
            recurse=HookFind;originalFind=FakeNative;
            Check(HookFind(nullptr,target,g.nodes[0],nullptr,nullptr)==expected,"nested other target walks natively");
        }
        search.table=nullptr;search.target=nullptr;search.depth=0;Release(index);
        Check(Idle(),"nested state restored");
    }
    // 7. Records: names, ids and the state come from the native objects; bad pointers are survived.
    {
        Graph g;FakeNode* top=g.Node(1);FakeNode* sm=g.Node(2,true);top->children={sm};
        FakeNode* cmsg=g.Node(42);cmsg->name="Attack_CMSG";cmsg->userData=0x1050003;
        FakeState* st=g.State(sm,cmsg);st->name="Attack";st->stateId=7;
        for(auto& record:records)record.ready=0;
        recordNext=0;
        unsigned long long hook=0;
        Check(Hooked(top,cmsg,hook)==st,"record lookup");
        const Record& r=records[0];
        Check(r.ready&&r.found&&r.id==42&&r.userData==0x1050003&&r.stateId==7,"record fields");
        Check(strcmp(r.name,"Attack_CMSG")==0&&strcmp(r.state,"Attack")==0,"record names");
        char out[64];CopyName(out,reinterpret_cast<void*>(0x10),0);Check(out[0]=='!',"bad pointer survived");
    }
    // 8. Known misses: a top-level miss for the same root/id/name is answered without walking; found
    //    results, other names, other ids, other roots, nameless targets and memo off always walk.
    {
        missCount=0;missNext=0;
        Graph g;Random(g,rng,60,40);Graph h;Random(h,rng,60,40);
        FakeNode orphan{};orphan.id=999;orphan.name="SwordArtsWaistR_CMSG";
        unsigned long long ref=0,hook=0;
        const auto cachedBefore=cachedLookups;
        Check(Reference(g.nodes[0],&orphan,ref)==nullptr,"orphan is a native miss");
        Check(Hooked(g.nodes[0],&orphan,hook)==nullptr&&hook>0,"first orphan lookup walks");
        Check(Hooked(g.nodes[0],&orphan,hook)==nullptr&&hook==0,"repeat orphan lookup answered without walking");
        Check(cachedLookups==cachedBefore+1,"cached lookup counted");
        FakeNode clone{};clone.id=999;clone.name="SwordArtsWaistR_CMSG";
        Check(Hooked(g.nodes[0],&clone,hook)==nullptr&&hook==0,"another object with the same id and name");
        FakeNode renamed{};renamed.id=999;renamed.name="SwordArtsBackR_CMSG";
        Check(Hooked(g.nodes[0],&renamed,hook)==nullptr&&hook>0,"other name walks");
        FakeNode reid{};reid.id=998;reid.name="SwordArtsWaistR_CMSG";
        Check(Hooked(g.nodes[0],&reid,hook)==nullptr&&hook>0,"other id walks");
        Check(Hooked(h.nodes[0],&orphan,hook)==nullptr&&hook>0,"other root walks");
        // a miss keyed with non-null parentSm/stateInfo is not reused for the null top-level arguments
        {
            recurse=HookFind;originalFind=FakeNative;bodies=0;
            FakeNode named{};named.id=995;named.name="Keyed_CMSG";
            Check(HookFind(nullptr,&named,g.nodes[0],g.nodes[1],g.nodes[2])==nullptr&&bodies>0,"miss with arguments");
            Check(Hooked(g.nodes[0],&named,hook)==nullptr&&hook>0,"different top-level arguments walk");
        }
        // every node as a named target, twice: the native result each time, and a found result is never kept
        for(FakeNode* target:g.nodes){
            target->name="Reachable_CMSG";
            void* expected=Reference(g.nodes[0],target,ref);
            for(int k=0;k<2;++k){
                Check(Hooked(g.nodes[0],target,hook)==expected,"named target equals native");
                if(expected)Check(hook>0,"found result is never cached");
            }
            target->name=nullptr;
        }
        FakeNode nameless{};nameless.id=997;
        Check(Hooked(g.nodes[0],&nameless,hook)==nullptr&&hook>0&&Hooked(g.nodes[0],&nameless,hook)==nullptr&&hook>0,"nameless always walks");
        FakeNode empty{};empty.id=994;empty.name="";
        Check(Hooked(g.nodes[0],&empty,hook)==nullptr&&hook>0&&Hooked(g.nodes[0],&empty,hook)==nullptr&&hook>0,"empty name always walks");
        memoEnabled=0;
        FakeNode off{};off.id=996;off.name="Off_CMSG";
        Check(Hooked(g.nodes[0],&off,hook)==nullptr&&hook>0&&Hooked(g.nodes[0],&off,hook)==nullptr&&hook>0,"memo off keeps nothing");
        memoEnabled=1;
        // the table is a ring: past kMisses the oldest entries go, lookups stay exact
        static char ringNames[kMisses+8][16];
        std::vector<FakeNode> ring(kMisses+8);
        for(unsigned i=0;i<ring.size();++i){
            sprintf_s(ringNames[i],"Ring%u",i);ring[i].id=static_cast<uint16_t>(2000+i);ring[i].name=ringNames[i];
            Check(Hooked(g.nodes[0],&ring[i],hook)==nullptr&&hook>0,"ring fill walks once");
        }
        Check(missCount==kMisses,"ring full");
        Check(Hooked(g.nodes[0],&ring[0],hook)==nullptr&&hook>0,"evicted entry walks again");
        Check(Hooked(g.nodes[0],&ring[kMisses+7],hook)==nullptr&&hook==0,"recent entry still kept");
        Check(Idle(),"known-miss lookups released");
    }
    // 9. Threads: concurrent lookups (own pool slots, one shared miss table) return the native results.
    {
        missCount=0;missNext=0;
        Graph g;Random(g,rng,80,30);
        std::vector<FakeNode*> targets(g.nodes.begin(),g.nodes.end());
        static const char* orphanNames[]={"SwordArtsWaistR_CMSG","SwordArtsToBothHand_CMSG","GuardEndIdle_CMSG02","SwordArtsBackR_CMSG"};
        std::vector<FakeNode> orphans(4);
        for(unsigned i=0;i<4;++i){orphans[i].id=static_cast<uint16_t>(900+i);orphans[i].name=orphanNames[i];targets.push_back(&orphans[i]);}
        std::vector<void*> expected;unsigned long long ref=0;
        for(FakeNode* t:targets)expected.push_back(Reference(g.nodes[0],t,ref));
        recurse=HookFind;originalFind=FakeNative;
        struct Work {FakeNode* root;std::vector<FakeNode*>* targets;std::vector<void*>* expected;unsigned seed;volatile LONG* failures;};
        volatile LONG failures=0;
        Work work[4];HANDLE threads[4]{};
        for(unsigned i=0;i<4;++i){
            work[i]={g.nodes[0],&targets,&expected,i,&failures};
            threads[i]=CreateThread(nullptr,0,[](void* p)->DWORD{
                auto& w=*static_cast<Work*>(p);
                for(unsigned k=0;k<4000;++k){
                    const size_t at=(static_cast<size_t>(k)*5+w.seed*13)%w.targets->size();  // 5 is coprime with 84: every target
                    if(HookFind(nullptr,(*w.targets)[at],w.root,nullptr,nullptr)!=(*w.expected)[at])InterlockedIncrement(w.failures);
                }
                return 0;
            },&work[i],0,nullptr);
            Check(threads[i]!=nullptr,"thread started");
        }
        WaitForMultipleObjects(4,threads,TRUE,INFINITE);
        for(HANDLE t:threads)CloseHandle(t);
        Check(failures==0,"threaded lookups equal native");
        Check(missCount>=4,"orphans kept under threads");
        Check(Idle(),"threaded lookups released");
    }
    printf("BEHAVIOR_SEARCH_PASS checks=%d random_lookups=%u native_calls=%llu memo_calls=%llu (synthetic graphs; not gameplay acceptance)\n",
        checks,lookupsChecked,refTotal,hookTotal);
    return 0;
}
#endif
