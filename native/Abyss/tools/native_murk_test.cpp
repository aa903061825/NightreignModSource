// Executes both the exact native credit adapter fixture and the production installer.
// No game process is opened. All executable pages and profile objects belong to this EXE.
#if defined(NDEBUG)
#error Native Murk regression requires assertions, including side-effecting fixture setup.
#endif
#define main NativeAdapterFixtureMain
#include "native_murk_adapter_fixture.inc"
#undef main
#include "abyss_native_murk.h"
#include "abyss_tuning.h"
#include <cstdarg>

static void RuntimeTrace(const char* fmt, ...) {
    va_list args; va_start(args,fmt); vprintf(fmt,args); va_end(args); putchar('\n');
}
static std::wstring Utf8Path(const char* path) {
    const int length=MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,nullptr,0);
    assert(length>0);
    std::wstring result(size_t(length),L'\0');
    assert(MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,path,-1,result.data(),length)==length);
    return result;
}
static void WriteAwardStub(uint8_t* image) {
    const uint8_t before[]={0x48,0x83,0xec,0x28};
    const uint8_t after[]={0x48,0x83,0xc4,0x28,0xc3};
    std::memcpy(image+kAwardCallRva-sizeof(before),before,sizeof(before));
    // Keep the exact original E8 call and target. Only MinHook changes the credit entry.
    std::memcpy(image+kAwardReturnRva,after,sizeof(after));
    DWORD old=0;
    assert(VirtualProtect(image+(kAwardCallRva&~0xfff),0x1000,PAGE_EXECUTE_READ,&old));
    assert(VirtualProtect(image+(kCreditRva&~0xfff),0x1000,PAGE_EXECUTE_READ,&old));
    assert(FlushInstructionCache(GetCurrentProcess(),image+kAwardCallRva-4,32));
    assert(FlushInstructionCache(GetCurrentProcess(),image+kCreditRva,kCreditBytes.size()));
}
// The offline mock only records the 32-bit count. Use the original prologue and
// the two independent return PCs in the award list. This runs in the fixture only.
using MakeRow = void*(__fastcall*)(void*,const uint32_t*,int32_t,const void*);
static MakeRow RowStub(uint8_t* image) {
    constexpr size_t entry=0x8b99f0, call=0x1fcb56;
    for(auto rva:{entry,call}) assert(VirtualAlloc(image+(rva&~size_t(4095)),4096,MEM_COMMIT,PAGE_READWRITE));
    const uint8_t row[]={0x4c,0x8b,0xdc,0x49,0x89,0x4b,0x08,0x53,0x48,0x83,0xec,0x40,
        0x44,0x89,0x01,0x48,0x8b,0xc1,0x48,0x83,0xc4,0x40,0x5b,0xc3};
    const uint8_t invoke[]={0x48,0x83,0xec,0x28,0xe8,0x95,0xce,0x6b,0,0x48,0x83,0xc4,0x28,0xc3};
    std::memcpy(image+entry,row,sizeof row);
    std::memcpy(image+call-4,invoke,sizeof invoke);
    for(auto rva:{entry,call}){
        DWORD old=0;
        assert(VirtualProtect(image+(rva&~size_t(4095)),4096,PAGE_EXECUTE_READ,&old));
        assert(FlushInstructionCache(GetCurrentProcess(),image+rva-4,40));
    }
    return reinterpret_cast<MakeRow>(image+call-4);
}
int main(int argc,char** argv) {
    assert(argc==2); // Required pinned EXE file, read only.
    assert(NativeAdapterFixtureMain(argc,argv)==0);
    const auto game=Utf8Path(argv[1]);
    wchar_t fixturePath[32768]{};
    assert(GetModuleFileNameW(nullptr,fixturePath,32768)>0);
    assert(MH_Initialize()==MH_OK);
    std::array<uint8_t*,2> images{fixture(),fixture()};
    assert(images[0]!=images[1]);
    for (unsigned lane=0;lane<images.size();++lane) {
        auto* image=images[lane];
        auto* mappedNt=reinterpret_cast<IMAGE_NT_HEADERS64*>(image+
            reinterpret_cast<IMAGE_DOS_HEADER*>(image)->e_lfanew);
        // Matches the actual loader-mutated PE header, not only a preferred-base fixture.
        mappedNt->OptionalHeader.ImageBase=reinterpret_cast<uintptr_t>(image);
        assert(murk_original::ValidateMappedImage(image,kImageSize,kExeSha256));
        mappedNt->OptionalHeader.ImageBase+=0x10000;
        assert(!murk_original::ValidateMappedImage(image,kImageSize,kExeSha256));
        mappedNt->OptionalHeader.ImageBase=reinterpret_cast<uintptr_t>(image);
        uint8_t manager[16]{};
        uint8_t local[0x210]{},foreign[0x210]{};
        *reinterpret_cast<void**>(manager+8)=local;
        *reinterpret_cast<void**>(image+kGameDataManRva)=manager;
        const auto makeRow=RowStub(image);
        const auto otherRow=reinterpret_cast<MakeRow>(image+0x8b99f0);
        auto shown=[&](MakeRow make,int amount,uint32_t id=0x8000000au) {
            int result=-1;
            assert(make(&result,&id,amount,nullptr)==&result);
            return result;
        };
        WriteAwardStub(image);
        const auto award=reinterpret_cast<CreditFn>(image+kAwardCallRva-4);
        const auto generic=reinterpret_cast<CreditFn>(image+kCreditRva);
        abyss_native_murk::Runtime rejected;
        assert(!rejected.Install(reinterpret_cast<uintptr_t>(image),fixturePath,RuntimeTrace));
        assert(!rejected.Ready());
        assert(std::memcmp(image+kCreditRva,kCreditBytes.data(),kCreditBytes.size())==0);
        abyss_native_murk::Runtime runtime;
        assert(runtime.Install(reinterpret_cast<uintptr_t>(image),game.c_str(),RuntimeTrace));
        assert(runtime.Ready());
        put32(local,0xd0,100);put32(local,0x198,10);
        assert(award(local,25)==25 && get32(local,0xd0)==125);
        assert(!runtime.Poll().applied); // Ordinary runs preserve the original amount.
        assert(runtime.ArmConfirmed(1,4.0));
        put32(local,0xd0,100);put32(local,0x198,10);
        assert(generic(local,3)==3 && get32(local,0xd0)==103);
        assert(!runtime.Poll().applied); // Same credit leaf, wrong caller.
        put32(foreign,0xd0,40);
        assert(award(foreign,7)==7 && get32(foreign,0xd0)==47);
        assert(!runtime.Poll().applied); // Not this machine's local PGD.
        put32(local,0xd0,100);put32(local,0x198,10);
        assert(award(local,100)==250 && get32(local,0xd0)==350 && get64(local,0x198)==260);
        const auto first=runtime.Poll();
        assert(first.applied && first.runGeneration==1 && first.originalAmount==100 &&
               first.submittedAmount==250 && first.actualDelta==250 && first.balanceBefore==100 && first.balanceAfter==350);
        assert(shown(otherRow,100)==100 && shown(makeRow,100,0x8000000bu)==100 && shown(makeRow,98)==98);
        assert(shown(makeRow,100)==250);
        assert(shown(makeRow,100)==100 && get32(local,0xd0)==350); // one display, no second payment
        assert(runtime.ArmConfirmed(1,4.0)); // Re-observation cannot re-arm a used generation.
        assert(award(local,10)==10 && get32(local,0xd0)==360);
        assert(runtime.Poll().balanceAfter==350);
        for (int i=0;i<20;++i) (void)runtime.Poll();
        assert(get32(local,0xd0)==360); // UI polling cannot grant any currency.
        runtime.Clear("ordinary native departure");
        assert(award(local,10)==10 && get32(local,0xd0)==370);
        assert(!runtime.Poll().applied);
        assert(runtime.ArmConfirmed(2,2.0));
        put32(local,0xd0,100);
        assert(award(local,3)==5 && get32(local,0xd0)==105); // Half-up rounding.
        assert(runtime.Poll().applied);
        runtime.Clear("new run");
        assert(runtime.ArmConfirmed(3,4.0));
        *reinterpret_cast<void**>(image+kGameDataManRva)=reinterpret_cast<void*>(1);
        assert(award(local,10)==10 && get32(local,0xd0)==115);
        assert(!runtime.Poll().applied); // Loading read fails before consuming claim.
        *reinterpret_cast<void**>(image+kGameDataManRva)=manager;
        assert(award(local,10)==25 && get32(local,0xd0)==140);
        assert(runtime.Poll().applied);
        runtime.Clear("new run");
        assert(runtime.ArmConfirmed(4,1e308));
        put32(local,0xd0,999999950);put32(local,0x198,0xfffffff5u);
        assert(award(local,100)==49 && get32(local,0xd0)==999999999 && get64(local,0x198)==0xffffffffULL);
        assert(shown(makeRow,100)==49);
        assert(!runtime.Poll().applied && runtime.Poll().actualDelta==49); // Cap: same credit as original; no false bonus label.
        runtime.Clear("new run");
        assert(runtime.ArmConfirmed(5,4.0));
        assert(award(local,100)==0 && get32(local,0xd0)==kMaxBalance);
        assert(!runtime.Poll().applied); // Never show a bonus that could not be credited.
        assert(shown(makeRow,100)==0);
        for (int scenario=0;scenario<6;++scenario) {
            abyss::Layers layers{};
            if(scenario==1) for(int i=0;i<4;++i) layers[i]=100;
            else layers[0]=layers[2]=30;
            if(scenario==2 || scenario==4) layers[15]=-10;
            if(scenario==3 || scenario==4) layers[10]=-10;
            if(scenario==5) layers[15]=10;
            runtime.Clear("balance candidate");
            assert(runtime.ArmConfirmed(6+scenario,abyss::RewardMultiplier(layers)));
            put32(local,0xd0,100);put32(local,0x198,0);
            const int expectedAmounts[]={182,817,122,145,90,262};
            const int expected=expectedAmounts[scenario];
            assert(award(local,100)==expected && get32(local,0xd0)==100+expected);
            assert(runtime.Poll().actualDelta==expected && runtime.Poll().applied);
            assert(std::floor(100*abyss::MurkMultiplier(layers)+.5)==expected);
        }
        runtime.Clear("last screen gone");
        assert(shown(makeRow,100)==100);
        assert(runtime.ArmConfirmed(12,4.0));
        put32(local,0xd0,0);
        assert(award(local,30000)==75000);
        assert(shown(makeRow,30000)==75000); // no uint16 wrap
        assert(runtime.ArmConfirmed(13,4.0));
        assert(award(local,100)==250);
        *reinterpret_cast<void**>(manager+8)=foreign;
        assert(shown(makeRow,100)==100);
        *reinterpret_cast<void**>(manager+8)=local;
        runtime.Clear("fixture teardown");
        puts("MURK_DISPLAY_PASS actual=250,49,0,75000 other_row_unchanged=1 one_use=1 cleared=1 foreign=1");
        assert(runtime.UninstallForTest());
        assert(std::memcmp(image+kCreditRva,kCreditBytes.data(),kCreditBytes.size())==0);
        printf("R8_MURK_MINHOOK_LANE_PASS lane=%u base=%p original_restored=1\n",lane,static_cast<void*>(image));
    }
    for (auto* image:images) assert(VirtualFree(image,0,MEM_RELEASE));
    assert(MH_Uninitialize()==MH_OK);
    puts("R8_NATIVE_MURK_RUNTIME_PASS actualMinHookInstall=1 mappedBases=2 originalMachineCode=1 localProfileOnly=1 ordinaryUnchanged=1 balanceReadback=1 liveGame=0");
    return 0;
}
