#define FARLOAD_CHECK
#include "farload.cpp"
#include <initializer_list>
#include <iterator>
#define CHECK(x) do {if (!(x)) {printf("FAILED line %d: %s\n",__LINE__,#x);exit(1);}} while(0)
extern "C" int Exercise(const void*,DWORD,uint32_t,uint32_t);

using namespace fl;
constexpr DWORD target=0x3c2a2560;
static Byte* fixture;
static Event events[capacity];
static void put(Byte* p,size_t n,const void* src) {
    CHECK(VirtualAlloc(p,n,MEM_COMMIT,PAGE_READWRITE));
    memcpy(p,src,n);
}
static Byte* fixtureFromDisk(const wchar_t* path) {
    HANDLE h=CreateFileW(path,GENERIC_READ,FILE_SHARE_READ|FILE_SHARE_DELETE,nullptr,OPEN_EXISTING,0,nullptr);
    CHECK(h!=INVALID_HANDLE_VALUE);
    HANDLE mapping=CreateFileMappingW(h,nullptr,PAGE_READONLY,0,0,nullptr);
    CHECK(mapping);
    const auto file=(const Byte*)MapViewOfFile(mapping,FILE_MAP_READ,0,0,0);
    CHECK(file);
    const auto nt=(const IMAGE_NT_HEADERS64*)(file+((const IMAGE_DOS_HEADER*)file)->e_lfanew);
    auto base=(Byte*)VirtualAlloc(nullptr,nt->OptionalHeader.SizeOfImage,MEM_RESERVE,PAGE_NOACCESS);
    CHECK(base);
    put(base,4096,file);
    // Copy only the guard windows, never load or initialize the game image.
    for (auto& a:sites::anchors) {
        auto s=IMAGE_FIRST_SECTION(nt);
        unsigned i=0;
        for (;i<nt->FileHeader.NumberOfSections;++i,++s) {
            DWORD off=a.rva-s->VirtualAddress;
            if (off>=s->SizeOfRawData || off+a.length>s->SizeOfRawData) continue;
            put(base+a.rva,a.length,file+s->PointerToRawData+off);
            break;
        }
        CHECK(i<nt->FileHeader.NumberOfSections);
        if (memcmp(base+a.rva,a.bytes,a.length)) printf("mismatch at %08lx\n",a.rva);
        CHECK(!memcmp(base+a.rva,a.bytes,a.length));
    }
    UnmapViewOfFile(file); CloseHandle(mapping); CloseHandle(h);
    return base;
}
static void rx(DWORD rva) {
    DWORD old;
    CHECK(VirtualProtect(fixture+rva,32,PAGE_EXECUTE_READ,&old));
    CHECK(FlushInstructionCache(GetCurrentProcess(),fixture+rva,32));
}
static int run(bool stay,DWORD key,float metresValue,float vanilla=0) {
    const uint32_t orig=State::squared(vanilla?vanilla:(stay?253.44f:230.4f));
    return Exercise(fixture+(stay?0x6b4ba30:0x75303e5),key,State::squared(metresValue),orig);
}
static void configFile(const char* s) {
    FILE* fp=nullptr;
    CHECK(fopen_s(&fp,"mock.cfg","wb")==0 && fp);
    CHECK(fwrite(s,1,strlen(s),fp)==strlen(s));
    CHECK(!fclose(fp));
}
static void show(unsigned n) {
    CHECK(state.take(events)==n);
    for (unsigned i=0;i<n;++i) {
        char line[320];
        CHECK(format(line,events[i])>0);
        printf("%s",line);
    }
}
int wmain(int argc,wchar_t** argv) {
    setvbuf(stdout,nullptr,_IONBF,0);
    SetUnhandledExceptionFilter([](EXCEPTION_POINTERS* e)->LONG {
        printf("exception %lx at %p (module+%llx, fixture+%llx), access %p, stack %llx\n",e->ExceptionRecord->ExceptionCode,
            e->ExceptionRecord->ExceptionAddress, e->ContextRecord->Rip-uintptr_t(GetModuleHandleW(nullptr)),
            e->ContextRecord->Rip-uintptr_t(fixture), (void*)e->ExceptionRecord->ExceptionInformation[1], e->ContextRecord->Rsp);
        return EXCEPTION_EXECUTE_HANDLER;
    });
    CHECK(argc==2 && sites::identity(argv[1]) && !sites::identity(L"BeluratFarLoad.dll"));
    fixture=fixtureFromDisk(argv[1]);
    CHECK(sites::matches(fixture) && !sites::matches(nullptr));
    for (auto& a:sites::anchors) {
        sites::Patch mismatch;
        fixture[a.rva]^=1;
        CHECK(!mismatch.install(fixture) && !mismatch.relays && !Active);
        fixture[a.rva]^=1;
        CHECK(sites::matches(fixture));
    }
    printf("PASS SHA256, size, PE, SEH and %zu single-anchor rejections without writes\n",std::size(sites::anchors));
    rx(0x75303e5); rx(0x6b4ba30);
    sites::Patch patch;
    CHECK(patch.install(fixture));
    for (auto& w:patch.words) {
        CHECK(w.live && !memcmp(fixture+w.rva,&w.after,2));
        printf("fixture %08lx %04x -> %04x\n",w.rva,unsigned(USHORT(w.before)),unsigned(USHORT(w.after)));
    }
    for (auto& a:sites::anchors) for (size_t i=0;i<a.length;++i) {
        const auto p=a.rva+i;
        if (p==0x75303f2 || p==0x75303f3 || p==0x6b4ba38 || p==0x6b4ba39) continue;
        CHECK(fixture[p]==Byte(a.bytes[i]));
    }
    // Stand-ins for the four native continuations, after verification.
    for (DWORD rva:{0x64b6fbu,0x64b700u,0x64b380u,0x64b37bu}) {
        Byte code[]={0xb0,Byte(rva==0x64b6fb || rva==0x64b380),0xc3};
        memcpy(fixture+rva,code,sizeof(code));
    }
    rx(0x64b6fb); rx(0x64b37b);
    Config config;
    CHECK(readConfig(L"farload.cfg",config) && config==Config{});
    state.configure(&config,true);
    CHECK(run(false,target,0)==1 && run(true,target,0)==1);
    CHECK(run(false,target,160)==1 && run(false,target,160.001f)==0);
    CHECK(run(true,target,180)==1 && run(true,target,180.001f)==0);
    CHECK(run(false,target,162.32f)==0 && run(true,target,162.32f)==1);
    CHECK(run(false,target,230.4f)==0 && run(true,target,253.44f)==0);
    CHECK(run(false,target,230.41f)==0 && run(true,target,253.45f)==0);
    CHECK(run(false,target,145,115.2f)==0 && run(true,target,152,126.72f)==0);
    show(4);

    unsigned n=0;
    for (DWORD key=0x3c2a2500; key<=0x3c2a25ff; ++key) {
        if (key==target) continue;
        CHECK(run(false,key,210)==1 && run(true,key,234)==1);
        ++n;
    }
    for (DWORD key:{0x3c2a2460u,0x3c2b2460u,0x3c2b2560u,0x3c151261u,0x3c0a0962u,0x3d2a2560u}) {
        CHECK(run(false,key,210)==1 && run(true,key,234)==1);
        ++n;
    }
    CHECK(!state.take(events));
    printf("PASS native branches, thresholds, scale cap, target-only (%u non-target keys)\n",n);
    Key key{false};
    CHECK(!key.press(true,false) && !key.press(true,true) && !key.press(false,true));
    CHECK(key.press(true,true) && !key.press(true,true));
    state.toggle();
    for (bool stay:{false,true}) {
        for (float lim:{115.2f,126.72f,230.4f,253.44f,406.f}) {
            for (int i=0;i<=5000;++i) {
                float d=float(i)/10.f;
                CHECK(run(stay,target,d,lim)==int(State::squared(d)<=State::squared(lim)));
            }
        }
    }
    show(1);
    CHECK(!key.press(false,true) && key.press(true,true));
    state.toggle();
    CHECK(!run(true,target,162.32f) && !run(false,target,162.32f));
    CHECK(!run(true,target,172) && !run(true,target,172));
    CHECK(run(false,target,160) && run(true,target,172));
    CHECK(!run(true,target,181));
    show(4);
    printf("PASS original 50010 comparisons, key edge/capture, stationary re-arm and return band\n");
    configFile("\xef\xbb\xbf# test\r\n exit_m=210.5\r\nenter_m = 190 # m\r\n");
    CHECK(readConfig(L"mock.cfg",config) && config.enter==190 && config.exit==210.5f);
    state.configure(&config);
    CHECK(run(false,target,172) && run(true,target,210.5f) && !run(true,target,211));
    for (auto s:{"","enter_m=120","enter_m=0\nexit_m=180","enter_m=200\nexit_m=175",
                 "enter_m=NaN\nexit_m=180","enter_m=150\nexit_m=300","enter_m=161\nenter_m=167\nexit_m=170"}) {
        configFile(s);
        CHECK(!readConfig(L"mock.cfg",config));
        state.configure(nullptr);
        CHECK(run(false,target,172) && run(true,target,210));
    }
    state.toggle();
    configFile("enter_m=160\nexit_m=180\n");
    CHECK(readConfig(L"mock.cfg",config));
    state.configure(&config);
    CHECK(!Active && run(false,target,175));
    show(5);
    printf("PASS reload, invalid edit keeps last pair, original mode survives reload\n");
    return 0;
}



