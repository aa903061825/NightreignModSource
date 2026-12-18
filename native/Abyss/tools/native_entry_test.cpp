// Exercises production entrance routing with fixture native boundaries. No game
// process is attached or started. Pinned prologues are decoded but never called.
#include <windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
static ULONGLONG testNow=10000;
static ULONGLONG WINAPI OfflineClock(){return testNow;}
#define GetTickCount64 OfflineClock
#include "abyss_native_entry.h"
#include "native_departure_contract.h"
#undef GetTickCount64
using namespace abyss_entry;
static unsigned checks=0,appends=0,constructs=0,destroys=0,confirms=0,metadataCalls=0;
static bool missing=false;
static void Check(bool ok,const char* text){++checks;if(!ok)throw std::runtime_error(text);}
struct Model {Address vtable=0,allocator=0,begin=0,end=0,capacity=0;};
static void Append(void* p,const Row* row){auto& m=*static_cast<Model*>(p);std::memcpy(reinterpret_cast<void*>(m.end),row,sizeof(Row));m.end+=sizeof(Row);++appends;}
static Row* Get(void* p,int i){return reinterpret_cast<Row*>(static_cast<Model*>(p)->begin)+i;}
static Row* Construct(Row* r,int id,unsigned char,unsigned char){SetId(*r,id);Address p=missing?0:0x12340000;std::memcpy(r->bytes+24,&p,8);++constructs;return r;}
static void Destroy(Row*){++destroys;}
static Address Metadata(void*,int,int,unsigned char){++metadataCalls;return 0x1234;}
static void Confirm(void*){++confirms;}
static void Put(void* p,std::size_t at,Address value){std::memcpy(static_cast<unsigned char*>(p)+at,&value,sizeof value);}
static void PutInt(void* p,std::size_t at,int value){std::memcpy(static_cast<unsigned char*>(p)+at,&value,sizeof value);}
static void Detour(){ }

static void Prologues(const char* path){
    std::ifstream file(path,std::ios::binary);std::vector<unsigned char> data((std::istreambuf_iterator<char>(file)),{});
    Check(!data.empty(),"pinned game file missing");
    auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(data.data());
    Check(dos->e_magic==IMAGE_DOS_SIGNATURE,"wrong PE");
    auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(data.data()+dos->e_lfanew);
    Check(nt->FileHeader.TimeDateStamp==abyss_menu_contract::gameTimestamp&&nt->OptionalHeader.SizeOfImage==abyss_menu_contract::gameImageSize,"game identity changed");
    auto* sections=IMAGE_FIRST_SECTION(nt);
    Check(MH_Initialize()==MH_OK,"fixture MinHook init failed");
    for(auto rva:{abyss_entry_contract::appendRva,abyss_entry_contract::getterRva,abyss_entry_contract::metadataRva,abyss_entry_contract::confirmRva,abyss_departure_contract::updateRva,abyss_departure_contract::acceptedRva,abyss_departure_contract::confirmRva,abyss_departure_contract::cancelRva}){
        const unsigned char* input=nullptr;
        for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i){const auto& s=sections[i];
            if(rva>=s.VirtualAddress&&rva+64<=s.VirtualAddress+s.SizeOfRawData)input=data.data()+s.PointerToRawData+rva-s.VirtualAddress;
        }
        Check(input!=nullptr,"RVA not backed by pinned PE");
        auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
        Check(page!=nullptr,"fixture allocation failed");std::memcpy(page,input,64);void* trampoline=nullptr;
        Check(MH_CreateHook(page,reinterpret_cast<void*>(Detour),&trampoline)==MH_OK,"actual pinned prologue cannot be relocated");
        Check(trampoline!=nullptr,"missing trampoline");
        Check(MH_EnableHook(page)==MH_OK,"private prologue hook enable failed");
        Check(MH_DisableHook(page)==MH_OK,"private prologue hook disable failed");
        Check(std::memcmp(page,input,64)==0,"hook rollback changed original prologue");
        Check(MH_RemoveHook(page)==MH_OK,"private hook cleanup failed");VirtualFree(page,0,MEM_RELEASE);
    }
    MH_Uninitialize();
}

int main(int argc,char** argv){try{
    Check(argc==2,"usage: AbyssNativeEntryTests <pinned game exe>");
    Runtime r;r.image=0x100000000;
    r.original={Append,Get,Metadata,Confirm,Construct,Destroy};r.enabled=true;
    Row rows[66]{};Model m{r.image+abyss_menu_contract::modelVtableRva,0,reinterpret_cast<Address>(rows),reinterpret_cast<Address>(rows),reinterpret_cast<Address>(rows+66)};
    Row normal{};SetId(normal,7);Row deep{};SetId(deep,100);
    r.AppendFrom(&m,&normal,r.image+abyss_entry_contract::appendCallerRva);
    Check(appends==1&&constructs==0,"ordinary row changed");
    r.AppendFrom(&m,&deep,r.image+abyss_entry_contract::appendCallerRva);
    Check(appends==3&&constructs==1&&destroys==1&&Id(rows[2])==abyss_entry_contract::menuId,"native row not added exactly once");
    const Row before=rows[2];
    Check(r.GetFrom(&m,2,0)==&rows[2],"display getter altered custom identity");
    Check(Id(*r.GetFrom(&m,2,r.image+abyss_entry_contract::getterCallerRva))==100,"entrance leaked into expedition target enumeration");
    Check(std::memcmp(&before,&rows[2],40)==0,"target filtering mutated the real row");
    Check(r.GetFrom(&m,0,r.image+abyss_entry_contract::getterCallerRva)==&rows[0],"ordinary target was filtered");
    r.AppendFrom(&m,&deep,r.image+abyss_entry_contract::appendCallerRva);
    Check(constructs==1&&r.added==1,"duplicate entrance inserted");
    m.end=m.begin;missing=true;
    r.AppendFrom(&m,&deep,r.image+abyss_entry_contract::appendCallerRva);
    Check(m.end-m.begin==40&&r.missingParam==1&&destroys==2,"missing PARAM did not fail closed");
    missing=false;m.end=m.begin;constructs=0;
    r.AppendFrom(&m,&deep,0);Check(constructs==0,"unrelated append call injected entrance");
    Check(r.MetadataFrom(nullptr,abyss_entry_contract::menuId,0,0,r.image+abyss_entry_contract::metadataCallerRva)==0&&metadataCalls==0,"entrance reached fixed native target metadata");
    Check(r.MetadataFrom(nullptr,100,3,1,r.image+abyss_entry_contract::metadataCallerRva)==0x1234&&metadataCalls==1,"existing metadata changed");
    Check(r.MetadataFrom(nullptr,abyss_entry_contract::menuId,0,0,0)==0x1234&&metadataCalls==2,"unrelated metadata call changed");

    std::vector<unsigned char> dialog(0x2200);rows[0]=normal;rows[1]=deep;SetId(rows[2],abyss_entry_contract::menuId);
    m.end=m.begin+3*sizeof(Row);
    Put(dialog.data(),0,r.image+abyss_menu_contract::dialogVtableRva);
    std::memcpy(dialog.data()+abyss_menu_contract::modelOffset,&m,sizeof m);
    PutInt(dialog.data(),abyss_menu_contract::nativeCountOffset,3);
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);
    PutInt(dialog.data(),abyss_menu_contract::nativeVisibleRowsOffset,9);
    Check(abyss_menu::Inspect(r.image,reinterpret_cast<Address>(dialog.data()),abyss_menu::ReadProcess,nullptr,abyss_entry_contract::menuId).confirmed(),"fixture not a consistent native list");
    r.ConfirmFrom(dialog.data());Check(r.Pending()&&confirms==0,"native confirm failed to route the entrance");
    r.ConfirmFrom(dialog.data());Check(confirms==0,"repeated confirmation leaked into native launch");
    Check(r.Consume(dialog.data())&&!r.Pending()&&r.opened==1,"queued UI request not consumed exactly once");
    Check(!r.Consume(dialog.data()),"opening press consumed twice");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,1);
    r.ConfirmFrom(dialog.data());Check(confirms==1&&!r.Pending(),"Deep Night confirmation changed");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,0);
    r.ConfirmFrom(dialog.data());Check(confirms==2,"normal confirmation changed");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);
    r.ConfirmFrom(dialog.data());Check(!r.Consume(nullptr)&&!r.Pending(),"retired dialog request opened");
    r.ConfirmFrom(dialog.data());PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,0);
    Check(!r.Consume(dialog.data()),"changed selection opened stale entrance");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);SetId(rows[1],8);
    r.ConfirmFrom(dialog.data());Check(!r.Pending()&&confirms==2,"missing Deep Night allowed native custom launch");
    SetId(rows[1],100);const auto savedDialog=dialog;const Row savedEntrance=rows[2];
    r.uiOwnsInput=true;
    r.ConfirmFrom(dialog.data());Check(!r.Pending()&&confirms==2,"native entrance reopened or launched while Abyss owned input");
    Check(dialog==savedDialog&&std::memcmp(&savedEntrance,&rows[2],40)==0,"UI takeover rewrote native model data");
    Check(Id(*r.GetFrom(dialog.data()+abyss_menu_contract::modelOffset,2,0x9ec6b1+r.image))==abyss_entry_contract::menuId,"native confirmation still aliased the entrance");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,1);
    // The custom transaction now calls the guarded backend dispatcher, never
    // this visible-row confirmation while its modal owns input. Reproduce
    // native hover drift to100: it must not silently launch ordinary Deep Night.
    r.ConfirmFrom(dialog.data());Check(confirms==2&&!r.Pending(),"modal-owned Deep Night click leaked to ordinary launch");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,0);
    r.ConfirmFrom(dialog.data());Check(confirms==2&&!r.Pending(),"modal-owned ordinary row confirmation leaked");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,1);
    r.uiOwnsInput=false;
    r.ConfirmFrom(dialog.data());Check(confirms==3&&!r.Pending(),"released input blocked actual ordinary Deep Night target");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);
    r.uiOwnsInput=false;r.ConfirmFrom(dialog.data());Check(r.Consume(dialog.data()),"released takeover blocked later settings entry");
    r.enabled=false;r.ConfirmFrom(dialog.data());Check(confirms==4,"disabled feature intercepted confirmation");
    Check(!r.Install(0),"unsupported image was patched");
    Prologues(argv[1]);
    std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"gameExecuted\":false,\"gameplayVerified\":false}"<<std::endl;
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<std::endl;return 1;}}
