// Production detail routing and pinned PE relocation. No game is loaded or run.
#include <windows.h>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <vector>
#include "abyss_native_detail.h"
using abyss_menu::Address;
using abyss_entry::Row;
static unsigned checks=0,binds=0,hides=0,shows=0;
static bool visible=true;
static void* changedWidget=nullptr;
static void Check(bool ok,const char* message){++checks;if(!ok)throw std::runtime_error(message);}
static void Bind(void*,const Row* row){
    ++binds;
    // Simulate a custom refresh replacing content, but keep the existing root
    // visibility for real rows. Restoring them must call Visibility(1).
    if(abyss_entry::Id(*row)==abyss_entry_contract::menuId)visible=true;
}
static void Visibility(void* widget,unsigned char show){changedWidget=widget;visible=show!=0;if(show)++shows;else ++hides;}
static void Put(void* p,std::size_t at,Address value){std::memcpy(static_cast<unsigned char*>(p)+at,&value,sizeof value);}
static void PutInt(void* p,std::size_t at,int value){std::memcpy(static_cast<unsigned char*>(p)+at,&value,sizeof value);}
struct Model {Address vtable=0,allocator=0,begin=0,end=0,capacity=0;};
static void Detour(void*,const Row*){}

static void PinnedPrologue(const char* path){
    std::ifstream file(path,std::ios::binary);std::vector<unsigned char> raw((std::istreambuf_iterator<char>(file)),{});
    Check(raw.size()>4096,"pinned game missing");
    auto* dos=reinterpret_cast<const IMAGE_DOS_HEADER*>(raw.data());
    Check(dos->e_magic==IMAGE_DOS_SIGNATURE,"bad PE identity");
    auto* nt=reinterpret_cast<const IMAGE_NT_HEADERS64*>(raw.data()+dos->e_lfanew);
    Check(nt->FileHeader.TimeDateStamp==abyss_menu_contract::gameTimestamp&&nt->OptionalHeader.SizeOfImage==abyss_menu_contract::gameImageSize,"game contract changed");
    auto* sections=IMAGE_FIRST_SECTION(nt);
    auto Bytes=[&](unsigned rva,unsigned count)->const unsigned char*{
        for(unsigned i=0;i<nt->FileHeader.NumberOfSections;++i){const auto& sec=sections[i];
            if(rva>=sec.VirtualAddress&&rva+count<=sec.VirtualAddress+sec.SizeOfRawData&&sec.PointerToRawData+rva-sec.VirtualAddress+count<=raw.size())
                return raw.data()+sec.PointerToRawData+rva-sec.VirtualAddress;
        }return nullptr;
    };
    for(const auto& sig:abyss_entry_contract::detailSignatures){
        auto* bytes=Bytes(sig.rva,sig.size);
        Check(bytes&&std::memcmp(bytes,sig.bytes.data(),sig.size)==0,"detail consumer byte guard differs");
    }
    const auto* input=Bytes(abyss_entry_contract::detailBindRva,64);
    Check(input!=nullptr,"detail binding not backed by PE bytes");
    auto* page=static_cast<unsigned char*>(VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));
    Check(page!=nullptr,"private fixture allocation failed");
    std::memcpy(page,input,64);void* original=nullptr;
    Check(MH_Initialize()==MH_OK,"private MinHook initialization failed");
    Check(MH_CreateHook(page,reinterpret_cast<void*>(Detour),&original)==MH_OK&&original,"pinned bind prologue cannot be relocated");
    Check(MH_EnableHook(page)==MH_OK,"private bind hook enable failed");
    Check(MH_DisableHook(page)==MH_OK,"private bind hook disable failed");
    Check(std::memcmp(page,input,64)==0,"bind prologue not restored");
    Check(MH_RemoveHook(page)==MH_OK,"private bind hook cleanup failed");
    MH_Uninitialize();VirtualFree(page,0,MEM_RELEASE);
}

int main(int argc,char** argv){try{
    Check(argc==2,"usage: AbyssNativeDetailTests <pinned game exe>");
    abyss_detail::Runtime runtime;runtime.image=0x100000000;runtime.original={Bind,Visibility};runtime.enabled=true;
    abyss_entry::runtime.enabled=true;
    std::vector<unsigned char> dialog(0x2200);
    Row rows[3]{};abyss_entry::SetId(rows[0],7);abyss_entry::SetId(rows[1],100);abyss_entry::SetId(rows[2],abyss_entry_contract::menuId);
    Model model{runtime.image+abyss_menu_contract::modelVtableRva,0,reinterpret_cast<Address>(rows),reinterpret_cast<Address>(rows+3),reinterpret_cast<Address>(rows+3)};
    Put(dialog.data(),0,runtime.image+abyss_menu_contract::dialogVtableRva);
    std::memcpy(dialog.data()+abyss_menu_contract::modelOffset,&model,sizeof model);
    PutInt(dialog.data(),abyss_menu_contract::nativeCountOffset,3);
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);
    PutInt(dialog.data(),abyss_menu_contract::nativeVisibleRowsOffset,9);
    void* detail=dialog.data()+abyss_entry_contract::detailOffset;
    void* widget=static_cast<unsigned char*>(detail)+abyss_entry_contract::detailItemListOffset;
    Put(widget,0,runtime.image+abyss_entry_contract::detailWidgetVtableRva);
    PutInt(widget,abyss_entry_contract::detailPrimitiveOffset+abyss_entry_contract::detailPrimitiveTypeOffset,abyss_entry_contract::detailPrimitiveType);
    const auto caller=runtime.image+abyss_entry_contract::detailBindCallerRva;
    const auto idBefore=rows[2];
    for(int cycle=0;cycle<3;++cycle){
        PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);
        runtime.BindFrom(detail,&rows[2],caller);
        Check(!visible&&runtime.HiddenFor(reinterpret_cast<Address>(dialog.data())),"custom detail still visible after native bind");
        Check(changedWidget==dialog.data()+abyss_entry_contract::detailOffset+abyss_entry_contract::detailItemListOffset,"wrong native child hidden");
        Check(std::memcmp(&idBefore,&rows[2],sizeof(Row))==0,"custom row mutated");
        // A native refresh makes its own content visible; the production hook
        // must reapply suppression after each refresh, not merely once.
        runtime.BindFrom(detail,&rows[2],caller);
        Check(!visible,"native refresh defeated detail suppression");
        PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,1);
        runtime.BindFrom(detail,&rows[1],caller);
        Check(visible&&!runtime.HiddenFor(reinterpret_cast<Address>(dialog.data())),"Deep Night detail not restored");
        const unsigned restoreCount=shows;
        PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,0);
        runtime.BindFrom(detail,&rows[0],caller);
        Check(visible&&shows==restoreCount,"ordinary row visibility altered");
    }
    Check(runtime.hidden==6&&runtime.restored==3&&shows==3,"three-cycle suppression/restore counters incorrect");
    const auto hideCount=hides;
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);
    runtime.BindFrom(detail,&rows[2],0);
    Check(visible&&hides==hideCount,"unrelated binder caller changed");
    runtime.enabled=false;runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"disabled detail hook changed native visibility");
    runtime.enabled=true;abyss_entry::runtime.enabled=false;runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"inactive entrance hid native content");
    abyss_entry::runtime.enabled=true;
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,1);runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"stale custom row hid a real selection");
    PutInt(dialog.data(),abyss_menu_contract::nativeSelectedOffset,2);
    Put(dialog.data(),0,0);runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"wrong dialog hidden");
    Put(dialog.data(),0,runtime.image+abyss_menu_contract::dialogVtableRva);
    abyss_entry::SetId(rows[1],8);runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"missing Deep Night target hidden");
    abyss_entry::SetId(rows[1],100);
    Put(dialog.data(),abyss_menu_contract::modelOffset,0);runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"wrong model hidden");
    Put(dialog.data(),abyss_menu_contract::modelOffset,model.vtable);
    Put(widget,0,0);runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"wrong ItemList wrapper hidden");
    Put(widget,0,runtime.image+abyss_entry_contract::detailWidgetVtableRva);
    PutInt(widget,abyss_entry_contract::detailPrimitiveOffset+abyss_entry_contract::detailPrimitiveTypeOffset,2);
    runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&hides==hideCount,"non-visibility primitive hidden");
    Check(runtime.rejected==7,"guard rejection counters incorrect");
    PutInt(widget,abyss_entry_contract::detailPrimitiveOffset+abyss_entry_contract::detailPrimitiveTypeOffset,abyss_entry_contract::detailPrimitiveType);
    runtime.BindFrom(detail,&rows[2],caller);
    Check(!visible&&runtime.HiddenFor(reinterpret_cast<Address>(dialog.data())),"custom hide failed after rejected inputs");
    const auto beforeRejectedRestore=shows;
    abyss_entry::runtime.enabled=false;
    runtime.BindFrom(detail,&rows[2],caller);
    Check(visible&&!runtime.HiddenFor(reinterpret_cast<Address>(dialog.data()))&&shows==beforeRejectedRestore+1,"rejected refresh retained hidden native panel");
    PinnedPrologue(argv[1]);
    std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"gameExecuted\":false,\"nativeVisibilityRequested\":false,\"method\":\"production routing with private visibility boundary; pinned PE prologue relocation\"}\n";
    return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
