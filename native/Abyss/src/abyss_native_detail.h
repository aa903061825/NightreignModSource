// Game-owned detail visibility, restricted to the reserved entrance's binding.
// No save flags, PARAM changes, or opaque covering rectangles are involved.
#pragma once
#include "abyss_native_entry.h"

namespace abyss_detail {
using abyss_menu::Address;
using abyss_entry::Row;
struct Bindings {
    using Bind=void(*)(void*,const Row*);
    using Visibility=void(*)(void*,unsigned char);
    Bind bind=nullptr;
    Visibility visibility=nullptr;
};

class Runtime {
public:
    Address image=0;
    Bindings original{};
    std::atomic<bool> enabled{false};
    std::atomic<unsigned> binds{0},hidden{0},restored{0},rejected{0};
    bool Enabled()const{return enabled.load(std::memory_order_acquire);}
    // This publishes a request made through the native visibility consumer. It
    // is not a GPU visibility readback or a statement of gameplay acceptance.
    bool HiddenFor(Address dialog)const{
        return Enabled()&&dialog&&hiddenDetail_.load(std::memory_order_acquire)==dialog+abyss_entry_contract::detailOffset;
    }

    void BindFrom(void* detail,const Row* row,Address caller){
        const Address view=reinterpret_cast<Address>(detail);
        Row copy{};
        const bool scoped=Enabled()&&caller==image+abyss_entry_contract::detailBindCallerRva;
        const bool readable=abyss_menu::ReadProcess(nullptr,reinterpret_cast<Address>(row),&copy,sizeof copy);
        const bool custom=readable&&abyss_entry::Custom(abyss_entry::Id(copy));
        original.bind(detail,row);
        if(!scoped)return;
        binds.fetch_add(1,std::memory_order_relaxed);
        // Only a live callback on this same object can restore it. Never retain
        // a pointer to dereference after the native dialog has been destroyed.
        if(!custom){
            if(readable&&hiddenDetail_.load(std::memory_order_acquire)==view){
                if(ItemListMatches(view)){
                    original.visibility(reinterpret_cast<void*>(view+abyss_entry_contract::detailItemListOffset),1);
                    restored.fetch_add(1,std::memory_order_relaxed);
                }else rejected.fetch_add(1,std::memory_order_relaxed);
                hiddenDetail_.store(0,std::memory_order_release);
            }
            return;
        }
        if(!abyss_entry::runtime.Enabled()||view<abyss_entry_contract::detailOffset){
            RejectFor(view);return;
        }
        const Address dialog=view-abyss_entry_contract::detailOffset;
        const auto s=abyss_menu::Inspect(image,dialog,abyss_menu::ReadProcess,nullptr,abyss_entry_contract::menuId);
        if(!s.confirmed()||s.selectedId!=abyss_entry_contract::menuId||!ItemListMatches(view)){
            RejectFor(view);return;
        }
        // 9FFA20 binds the native "ItemList" child into detail+E0. That root
        // contains BossName, affinity, description, Extend and the swirl art.
        // 777770 resolves the native widget and ED1360 updates visibility with
        // the native dirty bit (0x40); it is the game's own drawing consumer.
        original.visibility(reinterpret_cast<void*>(view+abyss_entry_contract::detailItemListOffset),0);
        hiddenDetail_.store(view,std::memory_order_release);
        hidden.fetch_add(1,std::memory_order_relaxed);
    }
    bool Install(Address base);
private:
    bool ItemListMatches(Address view)const{
        const Address widget=view+abyss_entry_contract::detailItemListOffset;
        Address vtable=0;std::uint32_t type=0;
        return abyss_menu::Read(abyss_menu::ReadProcess,nullptr,widget,vtable)&&
            vtable==image+abyss_entry_contract::detailWidgetVtableRva&&
            abyss_menu::Read(abyss_menu::ReadProcess,nullptr,
                widget+abyss_entry_contract::detailPrimitiveOffset+abyss_entry_contract::detailPrimitiveTypeOffset,type)&&
            (type&abyss_entry_contract::detailPrimitiveTypeMask)==abyss_entry_contract::detailPrimitiveType;
    }
    void RejectFor(Address view){
        rejected.fetch_add(1,std::memory_order_relaxed);
        if(hiddenDetail_.load(std::memory_order_acquire)==view){
            if(ItemListMatches(view)){
                original.visibility(reinterpret_cast<void*>(view+abyss_entry_contract::detailItemListOffset),1);
                restored.fetch_add(1,std::memory_order_relaxed);
            }
            hiddenDetail_.store(0,std::memory_order_release);
        }
    }
    std::atomic<Address> hiddenDetail_{0};
};
inline Runtime runtime;
__declspec(noinline) inline void HookBind(void* detail,const Row* row){
    runtime.BindFrom(detail,row,reinterpret_cast<Address>(_ReturnAddress()));
}

inline bool Runtime::Install(Address base){
    if(Enabled())return image==base;
    // Entrance hooks may already own their prologues, so check only the PE
    // identity and the independently pinned detail functions/call boundary.
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    if(!abyss_menu::Read(abyss_menu::ReadProcess,nullptr,base,dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<0||dos.e_lfanew>4096||
       !abyss_menu::Read(abyss_menu::ReadProcess,nullptr,base+unsigned(dos.e_lfanew),nt)||nt.Signature!=IMAGE_NT_SIGNATURE||
       nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||
       nt.FileHeader.TimeDateStamp!=abyss_menu_contract::gameTimestamp||nt.OptionalHeader.SizeOfImage!=abyss_menu_contract::gameImageSize)return false;
    for(const auto& sig:abyss_entry_contract::detailSignatures){
        std::array<unsigned char,64> current{};
        if(sig.size>current.size()||sig.rva>abyss_menu_contract::gameImageSize-sig.size||
           !abyss_menu::ReadProcess(nullptr,base+sig.rva,current.data(),sig.size)||
           std::memcmp(current.data(),sig.bytes.data(),sig.size))return false;
    }
    image=base;
    original.visibility=reinterpret_cast<Bindings::Visibility>(base+abyss_entry_contract::detailVisibilityRva);
    void* target=reinterpret_cast<void*>(base+abyss_entry_contract::detailBindRva);
    if(MH_CreateHook(target,reinterpret_cast<void*>(HookBind),reinterpret_cast<void**>(&original.bind))!=MH_OK)return false;
    if(MH_EnableHook(target)!=MH_OK){MH_RemoveHook(target);return false;}
    enabled.store(true,std::memory_order_release);return true;
}
} // namespace abyss_detail
