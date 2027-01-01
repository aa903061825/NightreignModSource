// Offline entry regression: production source is included, but its initializer
// is never called. Synthetic key output is intercepted, and PARAMs are private copies.
#include <windows.h>
#include <vector>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <array>
#include <thread>
#include <functional>
#include <memory>
// Only the rejoin fixture supplies a private session for the guarded lord getters.
static HMODULE rejoinLordImage{};
#define GetModuleHandleW(name) (rejoinLordImage?rejoinLordImage:GetModuleHandleW(name))
#include "../src/abyss_native_lord.h"
#undef GetModuleHandleW
static ULONGLONG testNow=10000;
static std::vector<INPUT> sentKeys;
static bool rejectKeys=false;
static HWND inputWindow=reinterpret_cast<HWND>(0x1234),inputForeground=inputWindow;
static POINT inputCursor{};
static RECT inputClient{0,0,960,540};
static std::array<SHORT,256> asyncKeys{};
static unsigned forwardedMessages=0,rawCleanups=0;
static bool rawApiFailure=false;
static std::vector<RAWINPUT> bufferedRaw;
static HWND WINAPI OfflineForeground(){return inputForeground;}
static SHORT WINAPI OfflineAsync(int vk){return asyncKeys.at(vk);}
static BOOL WINAPI OfflineCursor(LPPOINT p){*p=inputCursor;return TRUE;}
static BOOL WINAPI OfflineClientPoint(HWND,LPPOINT){return TRUE;}
static BOOL WINAPI OfflineClientRect(HWND,LPRECT r){*r=inputClient;return TRUE;}
static UINT WINAPI OfflineRaw(HRAWINPUT handle,UINT command,LPVOID out,PUINT size,UINT header){
    if(rawApiFailure||header!=sizeof(RAWINPUTHEADER)||!handle||!size||(command!=RID_INPUT&&command!=RID_HEADER))return UINT(-1);
    const UINT required=command==RID_HEADER?sizeof(RAWINPUTHEADER):reinterpret_cast<const RAWINPUT*>(handle)->header.dwSize;
    if(!out){*size=required;return 0;}
    if(*size<required)return UINT(-1);
    memcpy(out,handle,required);*size=required;return required;
}
static UINT WINAPI OfflineRawBuffer(PRAWINPUT out,PUINT size,UINT header){
    if(rawApiFailure||!size||header!=sizeof(RAWINPUTHEADER))return UINT(-1);
    const UINT count=static_cast<UINT>(bufferedRaw.size()),required=count*sizeof(RAWINPUT);
    if(!out){*size=required;return 0;}
    if(*size<required)return UINT(-1);
    memcpy(out,bufferedRaw.data(),required);bufferedRaw.clear();*size=required;return count;
}
static BOOL WINAPI OfflineKeyboardState(PBYTE out){for(int vk=0;vk<256;++vk)out[vk]=(asyncKeys[vk]&0x8000)?0x80:0;return TRUE;}
static LRESULT WINAPI OfflineDefWindow(HWND,UINT,WPARAM,LPARAM){++rawCleanups;return 0;}
static LRESULT CALLBACK OfflineGameWindow(HWND,UINT,WPARAM,LPARAM){++forwardedMessages;return 99;}
static LRESULT WINAPI OfflineCallWindow(WNDPROC proc,HWND h,UINT m,WPARAM w,LPARAM l){return proc(h,m,w,l);}
static ULONGLONG WINAPI OfflineClock(){return testNow;}
static UINT WINAPI OfflineSendInput(UINT count,LPINPUT input,int size){
    if(rejectKeys||size!=sizeof(INPUT)||!input)return 0;
    sentKeys.insert(sentKeys.end(),input,input+count);return count;
}
#define GetTickCount64 OfflineClock
#define SendInput OfflineSendInput
#define GetForegroundWindow OfflineForeground
#define GetAsyncKeyState OfflineAsync
#define GetCursorPos OfflineCursor
#define ScreenToClient OfflineClientPoint
#define GetClientRect OfflineClientRect
#define GetRawInputData OfflineRaw
#define DefWindowProcW OfflineDefWindow
#define CallWindowProcW OfflineCallWindow
#define DllMain AbyssUncalledDllMain
#include "../src/dll_main.cpp"
#undef DllMain
#undef SendInput
#undef GetTickCount64
#undef GetForegroundWindow
#undef GetAsyncKeyState
#undef GetCursorPos
#undef ScreenToClient
#undef GetClientRect
#undef GetRawInputData
#undef DefWindowProcW
#undef CallWindowProcW

static int checks=0,menuCases=0,departureCases=0,windowInputCases=0;
static void Check(bool value,const char* message){++checks;if(!value)throw std::runtime_error(message);}
struct Block {
    uint8_t* p=nullptr;size_t size=0;
    explicit Block(size_t n):size(n){p=static_cast<uint8_t*>(VirtualAlloc(nullptr,n,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE));Check(p!=nullptr,"fixture allocation failed");}
    ~Block(){if(p)VirtualFree(p,0,MEM_RELEASE);}
    template<class T>void Put(size_t at,T value){Check(at+sizeof(T)<=size,"fixture write out of range");memcpy(p+at,&value,sizeof value);}
    std::span<uint8_t> Span(){return {p,size};}
};
static std::vector<uint8_t> Load(const std::filesystem::path& p){
    std::ifstream f(p,std::ios::binary);if(!f)throw std::runtime_error("missing real PARAM input");return {std::istreambuf_iterator<char>(f),{}};
}
static constexpr uintptr_t fakeImage=0x140000000ull;
static void SetupMenu(Block& b,int count,int target){
    using namespace abyss_menu_contract;
    memset(b.p,0,b.size);b.Put<uintptr_t>(0,fakeImage+dialogVtableRva);
    b.Put<int>(nativeCountOffset,count);b.Put<int>(nativeSelectedOffset,count-1);b.Put<int>(nativeVisibleRowsOffset,9);
    b.Put<uintptr_t>(modelOffset,fakeImage+modelVtableRva);
    b.Put<uintptr_t>(modelOffset+16,reinterpret_cast<uintptr_t>(b.p+0xa000));
    b.Put<uintptr_t>(modelOffset+24,reinterpret_cast<uintptr_t>(b.p+0xa000+count*rowStride));
    b.Put<uintptr_t>(modelOffset+32,reinterpret_cast<uintptr_t>(b.p+0xa000+count*rowStride));
    for(int i=0;i<count;++i)b.Put<int>(0xa000+i*rowStride+rowTargetOffset,i==count-1?target:i);
}
struct Race {Block* b;int reads=0;};
static bool RaceRead(void* ctx,uintptr_t at,void* out,size_t n){auto& r=*static_cast<Race*>(ctx);if(++r.reads==5)r.b->Put<int>(abyss_menu_contract::nativeCountOffset,8);return abyss_menu::ReadProcess(nullptr,at,out,n);}
struct AbiFixture {bool wrongTimestamp=false;int corruptSignature=-1;};
static bool AbiRead(void* ctx,uintptr_t at,void* out,size_t n){
    auto& f=*static_cast<AbiFixture*>(ctx);using namespace abyss_menu_contract;
    if(at==fakeImage&&n==sizeof(IMAGE_DOS_HEADER)){IMAGE_DOS_HEADER d{};d.e_magic=IMAGE_DOS_SIGNATURE;d.e_lfanew=0x80;memcpy(out,&d,n);return true;}
    if(at==fakeImage+0x80&&n==sizeof(IMAGE_NT_HEADERS64)){IMAGE_NT_HEADERS64 nt{};nt.Signature=IMAGE_NT_SIGNATURE;nt.FileHeader.Machine=IMAGE_FILE_MACHINE_AMD64;nt.OptionalHeader.Magic=IMAGE_NT_OPTIONAL_HDR64_MAGIC;nt.FileHeader.TimeDateStamp=gameTimestamp+(f.wrongTimestamp?1:0);nt.OptionalHeader.SizeOfImage=gameImageSize;memcpy(out,&nt,n);return true;}
    for(size_t i=0;i<std::size(signatures);++i){const auto& s=signatures[i];if(at==fakeImage+s.rva&&n==s.size){memcpy(out,s.bytes.data(),n);if(static_cast<int>(i)==f.corruptSignature)static_cast<uint8_t*>(out)[0]^=1;return true;}}
    return false;
}
static void TestMenu(){
    using namespace abyss_menu;using namespace abyss_menu_contract;
    Block memory(0x10000);
    for(int n:{1,2,9,19,64})for(int target:{0,7,18,99,100,101}){
        SetupMenu(memory,n,target);const auto s=Inspect(fakeImage,reinterpret_cast<uintptr_t>(memory.p));
        Check(s.readable&&s.count==n&&s.selected==n-1&&s.lastTarget==target,"native list model readback mismatch");
        Check(s.confirmed()==(target==100),"entrance accepted a non-DeepNight final native row");++menuCases;
    }
    const auto inspect=[&](){return Inspect(fakeImage,reinterpret_cast<uintptr_t>(memory.p));};
    SetupMenu(memory,9,100);memory.Put<int>(nativeCountOffset,0);Check(!inspect().readable,"zero rows accepted");++menuCases;
    SetupMenu(memory,9,100);memory.Put<int>(nativeCountOffset,65);Check(!inspect().readable,"oversized count accepted");++menuCases;
    SetupMenu(memory,9,100);memory.Put<int>(nativeSelectedOffset,9);Check(!inspect().readable,"out-of-range cursor accepted");++menuCases;
    SetupMenu(memory,9,100);memory.Put<int>(nativeVisibleRowsOffset,21);Check(!inspect().readable,"invalid visible row count accepted");++menuCases;
    SetupMenu(memory,9,100);memory.Put<uintptr_t>(0,1);Check(inspect().status==Status::WrongDialog,"wrong dialog vtable accepted");++menuCases;
    SetupMenu(memory,9,100);memory.Put<uintptr_t>(modelOffset,1);Check(inspect().status==Status::WrongModel,"wrong model vtable accepted");++menuCases;
    SetupMenu(memory,9,100);memory.Put<uintptr_t>(modelOffset+24,reinterpret_cast<uintptr_t>(memory.p+0xa001+9*40));Check(!inspect().readable,"misaligned native vector accepted");++menuCases;
    SetupMenu(memory,9,100);memory.Put<uintptr_t>(modelOffset+16,0);Check(!inspect().readable,"null vector accepted");++menuCases;
    SetupMenu(memory,9,100);Race race{&memory};Check(Inspect(fakeImage,reinterpret_cast<uintptr_t>(memory.p),RaceRead,&race).status==Status::RetiredSnapshot,"teardown snapshot accepted");++menuCases;
    Check(!Inspect(fakeImage,1).readable,"unmapped dialog accepted");++menuCases;
    SetupMenu(memory,9,100);DWORD old=0;Check(VirtualProtect(memory.p,memory.size,PAGE_READONLY,&old)!=0,"cannot protect readonly fixture");Check(inspect().confirmed(),"readonly native data rejected");Check(VirtualProtect(memory.p,memory.size,old,&old)!=0,"cannot restore fixture protection");++menuCases;
    AbiFixture abi{};Check(GuardGame(fakeImage,AbiRead,&abi),"pinned ABI fixture rejected");abi.wrongTimestamp=true;Check(!GuardGame(fakeImage,AbiRead,&abi),"changed game image accepted");abi.wrongTimestamp=false;
    for(size_t i=0;i<std::size(signatures);++i){abi.corruptSignature=static_cast<int>(i);Check(!GuardGame(fakeImage,AbiRead,&abi),"changed native accessor signature accepted");}
    // Execute ONLY the extracted, position-independent native read-only getters.
    // These spans contain arithmetic/reads/RET and no calls, writes, or game initializer.
    const Signature* getter=nullptr;const Signature* counter=nullptr;
    for(const auto& s:signatures){if(s.rva==0x8dd300)getter=&s;if(s.rva==0x8dd360)counter=&s;}
    Check(getter&&counter,"missing guarded native getter spans");Block code(4096);
    memcpy(code.p,getter->bytes.data(),getter->size);memcpy(code.p+128,counter->bytes.data(),counter->size);
    Check(VirtualProtect(code.p,code.size,PAGE_EXECUTE_READ,&old)!=0,"pure-getter test code protection failed");FlushInstructionCache(GetCurrentProcess(),code.p,code.size);
    using GetRow=uintptr_t(*)(void*,int);using GetCount=int(*)(void*);
    auto get=reinterpret_cast<GetRow>(code.p);auto countFn=reinterpret_cast<GetCount>(code.p+128);
    for(int n:{1,2,9,19,64}){SetupMenu(memory,n,100);void* model=memory.p+modelOffset;Check(countFn(model)==n,"actual native count getter differs from decoded model");for(int i=0;i<n;++i)Check(get(model,i)==reinterpret_cast<uintptr_t>(memory.p+0xa000+i*40),"actual native row getter differs from decoded stride");}
}
static void ResetCoopSolo(){
    auto& r=abyss_coop::runtime;Check(r.ResetForTest(),"live transport unexpectedly running in offline fixture");
    abyss_coop::Api a;a.matchmaking=a.user=reinterpret_cast<void*>(1);
    a.self=[](void*)->std::uint64_t{return 1;};a.owner=[](void*,std::uint64_t)->std::uint64_t{return 1;};
    a.count=[](void*,std::uint64_t)->int{return 1;};a.member=[](void*,std::uint64_t,int)->std::uint64_t{return 1;};
    a.data=[](void*,std::uint64_t,const char*)->const char*{return "";};a.setData=[](void*,std::uint64_t,const char*,const char*)->bool{return true;};
    a.memberData=[](void*,std::uint64_t,std::uint64_t,const char*)->const char*{return "";};a.setMemberData=[](void*,std::uint64_t,const char*,const char*){};
    r.AttachForTest(a);r.SeeLobby(1);r.Pump(testNow);
    gFlags.SetLobbyAuthority(0);gCoopClientLobby=gCoopClientOwner=0;gCoopClientSawDay=false;gCoopClientArmedToken=0;gCoopOpeningRetiredToken=0;abyss_presentation::runtime.Revoke();
}
// The owner's room with one teammate who receipts every proposal at once. A native party
// (dialog state 2) needs somebody else in the room; alone it never gets ready.
static std::string pairWire,pairAck;
static void ResetCoopPair(){
    auto& r=abyss_coop::runtime;Check(r.ResetForTest(),"live transport unexpectedly running in offline fixture");pairWire.clear();pairAck.clear();
    abyss_coop::Api a;a.matchmaking=a.user=reinterpret_cast<void*>(1);
    a.self=[](void*)->std::uint64_t{return 1;};a.owner=[](void*,std::uint64_t)->std::uint64_t{return 1;};
    a.count=[](void*,std::uint64_t)->int{return 2;};a.member=[](void*,std::uint64_t,int i)->std::uint64_t{return i?2:1;};
    a.data=[](void*,std::uint64_t,const char*)->const char*{return "";};
    a.setData=[](void*,std::uint64_t,const char*,const char* value)->bool{pairWire=value;return true;};
    a.memberData=[](void*,std::uint64_t,std::uint64_t,const char*)->const char*{abyss_coop::Packet p{};pairAck=abyss_coop::Decode(pairWire,p)?abyss_coop::Ack(p):"";return pairAck.c_str();};
    a.setMemberData=[](void*,std::uint64_t,const char*,const char*){};
    r.AttachForTest(a);r.SeeLobby(1);r.Pump(testNow);
}
// Launches without Seamless (the private-server profile) used to have no built-in
// Deep Night; the fixture switches that provider on and off.
static bool fixtureDeepNight=true,fixtureSeamless=true;
static void ResetDeparture(){
    fixtureDeepNight=true;fixtureSeamless=true;
    abyss_opening::runtime.RevokeSession();
    rejectKeys=false;
    gCore.ready=false;gCore.ui=AbyssUI{};
    gHostSessionToken=0;gRemoteSessionToken=0;gSessionAllowed=false;gSessionRevoked=false;gOrdinarySeparated=false;gPartyVeilHold=false;gPartyVeilToken=0;
    gSessionPulseAt=gSessionOwnerMissingAt=gSessionNetworkAt=0;gSessionHostData=0;gSessionWasOutside=false;
    gRemoteFence.Reset();gIdentityNextPoll=~ULONGLONG{0};gNetworkPacketSeen=false;gNetworkStable=0;
    abyss_departure::runtime.Cancel();abyss_departure::runtime.installed=false;
    abyss_entry::runtime.uiOwnsInput=false;abyss_entry::runtime.enabled=false;
    gDepartureHandoff.Reset();gDepartureBeginFrame=0;gMenuSnapshot={};gMenuSnapshot.deepNightIndex=8;gAuto={};gAutoStartReq=false;gAutoResult=0;gUiVisible=false;gSortieFocused=false;gBlockUntil=0;gClient=false;gCommitted=false;gArmingFailed=false;gArmingAttempted=false;gRun={};gRunActive=false;gAwaitRestore=false;gProgressIni.clear();sentKeys.clear();testNow=10000;ResetCoopSolo();
    gDepartureLostAt=0;gDepartureLostToken=0;gDepartureLostList=0;gDepartureFailedUi=false;gSortieShownSerial=0;
}
static SortieState NativeList(){SortieState s;s.visible=true;s.nighterReady=true;s.deepNightConfirmed=true;s.nativeCount=9;s.nativeSel=8;s.visibleRows=9;return s;}
#include "native_departure_test.inc"
#include "coop_client_runtime_test.inc"
#include "phase2_runtime_test.inc"
#include "arming_retry_test.inc"
#include "window_input_test.inc"
#include "guest_suspend_test.inc"
#include "owner_load_test.inc"
#include "failed_departure_test.inc"
#include "lord_repeat_test.inc"
#include "rejoin_gap_test.inc"
#include "boss_refill_test.inc"
static void TestCommittedNativeEncounter(const std::filesystem::path& raw){
    using namespace abyss;
    std::array<std::unique_ptr<Block>,kManagedParamCount> tables{};
    std::array<std::span<uint8_t>,kManagedParamCount> spans{};
    for(int i=0;i<kManagedParamCount;++i){
        const auto bytes=Load(raw/(std::string(kManagedParamNames[i])+".param"));
        tables[i]=std::make_unique<Block>(bytes.size());memcpy(tables[i]->p,bytes.data(),bytes.size());
        spans[i]=tables[i]->Span();
    }
    ResetDeparture();gPatcher.Restore();
    Check(gPatcher.AttachAllForTest(spans),"six real encounter PARAM copies did not attach");
    NativeFlagsFixture flags;NativeMenuFixture menu;Layers layers{};layers[6]=2;layers[7]=1;
    QueueNative(flags,menu,layers);ArmNative(flags,menu);
    const auto mutation=std::vector<uint8_t>(tables[2]->p,tables[2]->p+tables[2]->size);
    const auto results=std::vector<uint8_t>(tables[3]->p,tables[3]->p+tables[3]->size);
    gArmedLayers[6]=gArmedLayers[7]=0;gCore.ui.layers[6]=gCore.ui.layers[7]=0;
    Check(ReadEncounterCommit().layers[6]==2&&ReadEncounterCommit().layers[7]==1,
          "committed encounter intent followed later mutable UI state");
    abyss_departure::runtime.beforeNativeRoll=BeforeNativeRollFromNative;
    abyss_departure::runtime.Pump(menu.dialog.p);DepartureTransactionStep(menu.State());
    Check(menu.allowedCalls==1&&menu.acceptedCalls==1&&abyss_departure::runtime.phase==abyss_departure::Phase::Submitted,
          "six-PARAM host callback did not reach original native dispatcher");
    Check(!memcmp(tables[2]->p,mutation.data(),mutation.size())&&!memcmp(tables[3]->p,results.data(),results.size())&&
          gPatcher.Report().find("native roll encounter inputs verified")!=std::string::npos,
          "native pre-roll replay used mutable UI layers or changed committed encounter bytes");
    abyss_departure::runtime.beforeNativeRoll=nullptr;AutoAbort("offline six-PARAM cleanup");
    ResetDeparture();flags.snapshot.role=2;flags.Attach();gClient=true;
    const auto before=ReadEncounterCommit();
    gHostSessionToken=before.token;abyss_departure::runtime.dialog=reinterpret_cast<uintptr_t>(menu.dialog.p);
    abyss_departure::runtime.serial=before.generation;abyss_departure::runtime.phase=abyss_departure::Phase::Executing;
    Check(!BeforeNativeRollFromNative(reinterpret_cast<uintptr_t>(menu.dialog.p),before.generation),
          "guest was allowed to reroll host encounter inputs");
    gClient=false;abyss_departure::runtime.Cancel();gHostSessionToken=0;
}
int wmain(int argc,wchar_t** argv){
    gDeepNightAvailable=[]{return fixtureDeepNight;};gSeamlessLoaded=[]{return fixtureSeamless;};
    try{
        if(argc==2&&!wcscmp(argv[1],L"--odds-departure")){
            // Production PollOdds, OddsUI, party transition and a private talk-flag bank.
            Block bank(128);
            auto set=[&](int f){const int b=f-7000;bank.p[b/8]|=uint8_t(1u<<(b%8));};
            for(int i=0;i<abyss::kBeaconCount;++i)
                if((abyss::kBeaconPattern>>(abyss::kBeaconCount-1-i))&1)set(abyss::kBeaconFirst+i);
            set(abyss::kHubFlag);
            Check(gFlags.AttachForTest(bank.Span(),0,false),"odds offline bank");
            gCore.ready=true;gFrameNo=100;PollOdds();
            auto request=[](){
                Check(gFlags.SetTalk(npc_talk::kFlagOddsClosed,false)&&gFlags.SetTalk(npc_talk::kFlagOddsOpen,true),"odds talk request");
                PollOdds();
                Check(gFlags.Get(npc_talk::kFlagOddsOpen)==0,"request not consumed");
            };
            auto closed=[](){return !gCore.od.Visible()&&gFlags.Get(npc_talk::kFlagOddsClosed)==1;};
            request();Check(gCore.od.Visible()&&gCreditsOwnsInput,"open at hub");
            PollOdds();Check(gCore.od.Visible(),"closed while only waiting for other members");
            const auto odds=gCore.od.terrain.on;
            gPartyVeilHold=gCore.ui.StartPartyDeparture(76);
            Check(gPartyVeilHold,"party handoff not started");
            PollOdds();
            std::cout<<"ODDS_HANDOFF|visible="<<gCore.od.Visible()<<"|closedFlag="<<gFlags.Get(npc_talk::kFlagOddsClosed)<<std::endl;
            Check(closed(),"odds page held the party handoff");
            Check(gCore.od.terrain.on==odds,"odds silently changed");
            request();Check(closed(),"late talk reopened over departure");
            gCore.ui.EndPartyHold();gPartyVeilHold=false;gCore.ui.DepartureLeft();
            request();Check(gCore.od.Visible(),"odds blocked after cancellation");
            gHeroSelect.run=3;gHeroSelect.lastFrame=gFrameNo;
            Check(ScreenShown(gHeroSelect),"fixture hero select");
            PollOdds();Check(closed(),"selection behind full-screen odds");
            request();Check(closed(),"late talk replaced selection");
            gFrameNo+=10;request();Check(gCore.od.Visible(),"stale selection blocked odds");
            Check(sentKeys.empty(),"synthetic input");
            std::cout<<"ODDS_DEPARTURE_PASS|checks="<<checks<<"|no_game"<<std::endl;return 0;
        }
        if(argc==3&&(!wcscmp(argv[1],L"--rejoin-gap")||!wcscmp(argv[1],L"--rejoin-quit"))){
            TestRejoinGap(argv[2],!wcscmp(argv[1],L"--rejoin-gap"));return 0;
        }
        if(argc==4&&wcscmp(argv[1],L"--boss-refill")==0){TestBossRefill(argv[2],_wtoi(argv[3]));return 0;}   // part 0-3: owner*2+shenyuan, 4-7 the same through RunPoll, 8 solo
        if(argc==3&&wcscmp(argv[1],L"--guest-suspend")==0){TestGuestSuspendTables(argv[2]);return 0;}   // alone
        if(argc==3&&wcscmp(argv[1],L"--member-ready")==0){   // alone, the full run fails earlier (bridged guest)
            const std::filesystem::path raw=argv[2];
            const auto spBytes=Load(raw/L"SpEffectParam.param"),correctBytes=Load(raw/L"ChaosMatchingCorrectParam.param");Block sp(spBytes.size()),correct(correctBytes.size());
            memcpy(sp.p,spBytes.data(),spBytes.size());memcpy(correct.p,correctBytes.data(),correctBytes.size());Check(gPatcher.AttachForTest(sp.Span(),correct.Span()),"co-op private PARAM attach");
            TestMemberReadyHeld();abyss_opening::runtime.enabled=false;ResetDeparture();gPatcher.Restore();
            std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"memberReadyVariants\":4}"<<std::endl;return 0;
        }
        if(argc==2&&wcscmp(argv[1],L"--lord-repeat")==0){TestLordRepeat();std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"lordRepeatCases\":"<<lordRepeatCases<<"}"<<std::endl;return 0;}
        if(argc==2&&wcscmp(argv[1],L"--owner-load")==0){TestOwnerLoad();std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"ownerLoadCases\":"<<ownerLoadCases<<"}"<<std::endl;return 0;}
        if(argc==2&&wcscmp(argv[1],L"--failed-departure")==0){TestFailedDeparture();std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"failedDepartureCases\":"<<failedDepartureCases<<"}"<<std::endl;return 0;}
        if(argc==2&&wcscmp(argv[1],L"--window-input")==0){
            abyss_departure::runtime.nativeState=1;
            abyss_departure::runtime.Observe(reinterpret_cast<void*>(0x1234));
            Check(abyss_departure::runtime.nativeState.load()==1,"retired menu pointer changed native readiness state");
            abyss_departure::runtime.acceptedNativeState=2;
            abyss_departure::runtime.Cancel();
            Check(abyss_departure::runtime.acceptedNativeState.load()==-1,"accepted mode snapshot survived revoke");
            TestWindowInput();
            std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"windowInputCases\":"<<windowInputCases<<",\"productionWindowAndPollInput\":true,\"nativeModalMouseMessages\":0,\"nativeModalAsyncState\":0,\"nativeModalRawPackets\":0,\"uiOriginalReadsPreserved\":true,\"bufferedUiClickRetained\":true,\"firstFrameModalBackdrop\":true,\"closingRestoresNativeInput\":true,\"originalRawErrorsPreserved\":true,\"gameLaunched\":false,\"realInputSent\":false}"<<std::endl;
            return 0;
        }
        Check(argc==2,"usage: AbyssEntryTests <raw-param-dir> | --window-input | --guest-suspend <raw-param-dir>");TestMenu();TestWindowInput();TestNativeFrameMappingAndReceipt();TestBeforeRollPump();TestDeparture(argv[1]);TestCoopClientRuntime(argv[1]);TestLevelReader();TestDiscoveryGate();TestRuntimeRewards(argv[1]);TestHandoff();TestNativeIds();TestProbeDebugContract();TestArmingRetry(argv[1]);TestOwnerLoad();TestFailedDeparture();TestEffectRange();TestCommittedNativeEncounter(argv[1]);

        std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"nativeIdCases\":"<<nativeIdCases<<",\"autoTargetCases\":"<<autoTargetCases<<",\"levelReaderCases\":"<<levelReaderCases<<",\"discoveryLayouts\":"<<discoveryLayouts<<",\"rewardRuntimeCases\":"<<rewardRuntimeCases<<",\"handoffCases\":"<<handoffCases<<",\"menuCases\":"<<menuCases<<",\"departureCases\":"<<departureCases<<",\"armingRetryRounds\":"<<armingRetryRounds<<",\"relocatedLocalPacketReconciled\":true,\"actualEffectEnumerationReadOnly\":true"<<",\"windowInputCases\":"<<windowInputCases<<",\"productionWindowAndPollInput\":true,\"actualNativeGetterSpans\":true,\"productionDepartureSourceIncluded\":true,\"realParamPrivateCopies\":true,\"nativeConfirmDispatcherFixture\":true,\"nativeAcceptedObserverFixture\":true,\"coopClientRuntimeCycles\":3,\"slot1GuestPredepartureAck\":true,\"guestNativeLoadingRebind\":true,\"guestFailedCoreOrOpeningNoAck\":true,\"coopRetryCycles\":3,\"nativePartyWaitPreserved\":true,\"clientNativeReadyRetainsLease\":true,\"departureVeilSeconds\":2.4,\"syntheticInputCalls\":0,\"unsafeEntryRefused\":true,\"abortRestoresParams\":true,\"realInputSent\":false,\"gameLaunched\":false}"<<std::endl;return 0;
    }catch(const std::exception& e){std::cerr<<"ENTRY_TEST_FAILED: "<<e.what()<<std::endl;return 1;}
}
