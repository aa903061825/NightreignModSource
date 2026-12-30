// Runs the game's own two rate selections, copied out of nightreign.exe, before and after the patch.
#include <vector>
namespace {
int checks=0;
void Check(bool ok,const char* msg) {++checks;if(!ok){std::fprintf(stderr,"FAIL %d: %s\n",checks,msg);std::fflush(stderr);ExitProcess(1);}}

// The file laid out as in memory (headers and sections only, nothing is run from here).
std::vector<uint8_t> Image(const char* path) {
    HANDLE f=CreateFileA(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_WRITE|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    Check(f!=INVALID_HANDLE_VALUE,"open nightreign.exe");
    auto read=[&](uint64_t at,void* to,DWORD size){
        LARGE_INTEGER p{};p.QuadPart=static_cast<LONGLONG>(at);DWORD got=0;
        Check(SetFilePointerEx(f,p,nullptr,FILE_BEGIN)&&ReadFile(f,to,size,&got,nullptr)&&got==size,"read nightreign.exe");
    };
    uint8_t head[0x1000];read(0,head,sizeof head);
    const auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(head);
    const auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(head+dos->e_lfanew);
    std::vector<uint8_t> image(0x1000000);                       // the first 16 MB hold both functions
    std::memcpy(image.data(),head,sizeof head);
    const auto* s=IMAGE_FIRST_SECTION(nt);
    for(int i=0;i<nt->FileHeader.NumberOfSections;++i){
        if(s[i].VirtualAddress>=image.size())continue;
        const size_t room=image.size()-s[i].VirtualAddress;
        read(s[i].PointerToRawData,image.data()+s[i].VirtualAddress,static_cast<DWORD>(s[i].SizeOfRawData<room?s[i].SizeOfRawData:room));
    }
    CloseHandle(f);return image;
}
using RateFn=float(__fastcall*)(const void* playerCommonParam,int scholars);
// push rdi; save xmm7/xmm8; edi = count; xmm0 = xmm7 = xmm8 = 1.0 (what the function holds there); <game bytes>; restore; ret
RateFn Harness(const uint8_t* code,size_t size) {
    static const uint8_t in[]={0x57,0x48,0x83,0xec,0x20,0x0f,0x11,0x3c,0x24,0x44,0x0f,0x11,0x44,0x24,0x10,0x8b,0xfa,0xb8,0x00,0x00,0x80,0x3f,
        0x66,0x0f,0x6e,0xc0,0x0f,0x28,0xf8,0x44,0x0f,0x28,0xc0};
    static const uint8_t out[]={0x0f,0x10,0x3c,0x24,0x44,0x0f,0x10,0x44,0x24,0x10,0x48,0x83,0xc4,0x20,0x5f,0xc3};
    auto* mem=static_cast<uint8_t*>(VirtualAlloc(nullptr,0x1000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
    Check(mem!=nullptr,"VirtualAlloc");
    std::memcpy(mem,in,sizeof in);std::memcpy(mem+sizeof in,code,size);std::memcpy(mem+sizeof in+size,out,sizeof out);
    FlushInstructionCache(GetCurrentProcess(),mem,0x1000);
    return reinterpret_cast<RateFn>(mem);
}
}
int main(int argc,char** argv) {
    Check(argc==2,"usage: ScholarLinkTests nightreign.exe");
    auto image=Image(argv[1]);
    Check(Supported(image.data()),"the supported game version");
    Check(SitesMatch(image.data()),"both sites are the bytes we expect");

    uint8_t param[0x300]{};                                      // PlayerCommonParam row 0, the rates in regulation.bin
    auto set=[&](size_t at,float a,float b,float c){const float v[]={a,b,c};std::memcpy(param+at,v,sizeof v);};
    set(0x1bc,-0.3f,-0.4f,-0.5f);set(0x27c,-0.2f,-0.25f,-0.3f);
    struct Case {const char* name;size_t begin,end;float rate[4];};
    const Case cases[]={{"ally_damage",0x44c542,0x44c577,{1.0f,-0.3f,-0.4f,-0.5f}},{"enemy_heal",0x44d3eb,0x44d464,{1.0f,-0.2f,-0.25f,-0.3f}}};
    for(const auto& c:cases){
        const auto before=Harness(image.data()+c.begin,c.end-c.begin);
        for(int n=0;n<=6;++n)Check(before(param,n)==(n<4?c.rate[n]:1.0f),"unpatched: four and more fall to +1.0");
    }
    Check(PatchAll(image.data()),"patch");
    Check(!SitesMatch(image.data()),"a second install is refused");
    for(const auto& c:cases){
        const auto after=Harness(image.data()+c.begin,c.end-c.begin);
        std::printf("%s",c.name);
        for(int n=0;n<=6;++n){const float r=after(param,n);std::printf(" %d:%.2f",n,r);Check(r==c.rate[n<3?n:3],"patched: the third rate covers the rest");}
        std::puts("");
    }
    const auto untouched=Image(argv[1]);int changed=0;
    for(size_t i=0;i<image.size();++i)changed+=image[i]!=untouched[i];
    Check(changed==2,"two bytes changed, nothing else");
    std::printf("SCHOLAR_LINK_TESTS_PASS checks=%d\n",checks);
    return 0;
}
