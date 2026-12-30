// Runs the game's own append code out of the mapped nightreign.exe against a stand-in allocator that notices a double free.
#include <atomic>
#include <cstdlib>
#include <thread>
#include <vector>
namespace {
int checks=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);std::fflush(stderr);ExitProcess(1);}}
void NoteClash(LONG,const void*) noexcept {}

// Blocks are never handed back to the OS while a run is on: a late write by a racing thread must land somewhere harmless.
struct Block {std::atomic<int> freed;size_t size;};
std::atomic<long> allocated{0},released{0},doubleFrees{0};
std::vector<void*> blocks;SRWLOCK blocksLock=SRWLOCK_INIT;
void* __fastcall Allocate(void*,size_t size,size_t) {
    auto* b=static_cast<uint8_t*>(VirtualAlloc(nullptr,size+0x100,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));
    if(!b)ExitProcess(2);
    new(b) Block{};reinterpret_cast<Block*>(b)->size=size;++allocated;
    AcquireSRWLockExclusive(&blocksLock);blocks.push_back(b);ReleaseSRWLockExclusive(&blocksLock);
    return b+0x40;
}
void __fastcall Free(void*,void* p) {
    if(!p)return;
    if(reinterpret_cast<Block*>(static_cast<uint8_t*>(p)-0x40)->freed.exchange(1))++doubleFrees;else ++released;
}
void* allocatorTable[32]{};
struct Allocator {void** table=allocatorTable;} allocator;
void Unexpected() {std::fputs("FAIL: unexpected allocator slot\n",stderr);std::fflush(stderr);ExitProcess(3);}

struct Vector {void* allocator;uint8_t *begin,*end,*cap;};
struct Entry {
    alignas(16) uint8_t raw[0x298]{};
    Entry(){
        const uint32_t key[2]={0xffffffff,0x6805};std::memcpy(raw,key,8);
        for(size_t at:{0x8,0x28,0x48,0x68,0x88,0xa8})At(at).allocator=&allocator;
    }
    Vector& At(size_t offset){return *reinterpret_cast<Vector*>(raw+offset);}
};
constexpr size_t kVectorAt[]={0x8,0xa8,0x68,0x28,0x48},kRecordSize[]={0x28,0x20,0x30,0x78,0x70};
void FreeBlocks() {for(void* b:blocks)VirtualFree(b,0,MEM_RELEASE);blocks.clear();}

struct Result {long doubles=0;size_t bytes=0;bool faulted=false;};
int Guarded(AppendFn fn,void* entry,const void* record) {
    __try{fn(entry,record);return 0;}__except(EXCEPTION_EXECUTE_HANDLER){return 1;}
}
// `threads` characters append `each` records to one entry at the same moment, round after round on a fresh entry.
Result Race(uint8_t* image,int site,int threads,int each,int rounds) {
    Result out;const auto fn=reinterpret_cast<AppendFn>(image+kSites[site].rva);
    const long before=doubleFrees;std::atomic<bool> faulted{false};
    for(int r=0;r<rounds&&!faulted;++r){
        Entry entry;std::atomic<int> ready{0};std::vector<std::thread> pool;
        for(int t=0;t<threads;++t)pool.emplace_back([&]{
            alignas(16) uint8_t record[0x100]{};
            ++ready;while(ready<threads)YieldProcessor();
            for(int i=0;i<each&&!faulted;++i)if(Guarded(fn,entry.raw,record))faulted=true;
        });
        for(auto& t:pool)t.join();
        auto& v=entry.At(kVectorAt[site]);out.bytes=static_cast<size_t>(v.end-v.begin);
        FreeBlocks();
        if(doubleFrees!=before)break;
    }
    out.doubles=doubleFrees-before;out.faulted=faulted;return out;
}
}

constexpr DWORD kSawDoubleFree=77;
DWORD Child(const char* exe,int site) {
    char self[MAX_PATH]{},line[1024]{};GetModuleFileNameA(nullptr,self,MAX_PATH);
    sprintf_s(line,"\"%s\" \"%s\" race %d",self,exe,site);
    STARTUPINFOA start{sizeof start};PROCESS_INFORMATION made{};DWORD exit=0;
    if(!CreateProcessA(nullptr,line,nullptr,nullptr,FALSE,CREATE_NO_WINDOW,nullptr,nullptr,&start,&made))return 0;
    if(WaitForSingleObject(made.hProcess,30000)!=WAIT_OBJECT_0)TerminateProcess(made.hProcess,1);
    GetExitCodeProcess(made.hProcess,&exit);CloseHandle(made.hThread);CloseHandle(made.hProcess);return exit;
}
int main(int argc,char** argv) {
    std::setvbuf(stdout,nullptr,_IONBF,0);
    if(argc<2){std::fputs("usage: JamaisVuTests <nightreign.exe>\n",stderr);return 2;}
    for(auto& slot:allocatorTable)slot=reinterpret_cast<void*>(&Unexpected);
    allocatorTable[0x50/8]=reinterpret_cast<void*>(&Allocate);allocatorTable[0x68/8]=reinterpret_cast<void*>(&Free);
    auto* const image=reinterpret_cast<uint8_t*>(LoadLibraryExA(argv[1],nullptr,DONT_RESOLVE_DLL_REFERENCES));
    Check(image!=nullptr,"the exe maps");
    Check(Supported(image),"it is the supported build");
    Check(SitesMatch(image),"the five appends are where they should be");
    if(argc==4){                                                 // the child: until the first double free, or not at all
        SetErrorMode(SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX);
        const auto r=Race(image,std::atoi(argv[3]),4,60,2000);ExitProcess(r.doubles?kSawDoubleFree:r.faulted?STATUS_ACCESS_VIOLATION:0);
    }

    // One thread, game code alone: what a correct run looks like.
    size_t record[kSiteCount]{};
    for(int s=0;s<kSiteCount;++s){
        const auto one=Race(image,s,1,1,1),many=Race(image,s,1,50,1);
        Check(!one.faulted&&!many.faulted&&!many.doubles,"one thread appends cleanly");
        record[s]=one.bytes;
        Check(record[s]==kRecordSize[s]&&many.bytes==50*record[s],"every record is there");
    }
    // Four threads, game code alone: the crash. In a process of its own, because it can take the process down like in the game
    // (the exe's protected stubs leave no unwind data, so no handler of ours gets to see the fault).
    for(int s=0;s<kSiteCount;++s){
        const auto exit=Child(argv[1],s);
        std::printf("unlocked site=%zx child=%08lx %s\n",static_cast<size_t>(kSites[s].rva),exit,exit==kSawDoubleFree?"double free":"crashed");
        Check(exit==kSawDoubleFree||exit==STATUS_ACCESS_VIOLATION||exit==0xc0000374,"without the lock the game code breaks");
    }

    Check(HookAll(image)==MH_OK,"the hooks go in");
    for(int s=0;s<kSiteCount;++s){
        const long a=allocated,f=released;
        const auto r=Race(image,s,4,60,400);
        std::printf("locked   site=%zx double_free=%ld fault=%d bytes=%zu\n",static_cast<size_t>(kSites[s].rva),r.doubles,r.faulted,r.bytes);
        Check(!r.doubles&&!r.faulted,"no double free with the lock");
        Check(r.bytes==4*60*record[s],"and no record lost");
        Check(allocated-a-(released-f)==400,"only the last buffer of each round is still held");
    }
    Check(clashes>0,"clashes on one entry are counted");
    std::printf("JAMAIS_VU_TESTS_PASS checks=%d clashes=%ld\n",checks,clashes);
    std::fflush(stdout);
    ExitProcess(0);                                              // the mapped exe has no business being unloaded
}
