#pragma once
#include <Windows.h>
#include <array>
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <limits>
#include "phase2_native_contract.h"
#include "abyss_native_menu.h"

namespace abyss_player_level {
using Address=std::uintptr_t;
using ReadMemory=abyss_menu::ReadMemory;
inline bool Pointer(Address p) noexcept {return p>=0x10000 && p<0x800000000000ull && !(p&7);}
inline bool GuardGame(Address image,ReadMemory read=abyss_menu::ReadProcess,void* context=nullptr) {
    using namespace abyss_native_contract;
    IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
    if(!abyss_menu::Read(read,context,image,dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<0||dos.e_lfanew>4096||
       !abyss_menu::Read(read,context,image+dos.e_lfanew,nt)||nt.Signature!=IMAGE_NT_SIGNATURE||
       nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||
       nt.FileHeader.TimeDateStamp!=gameTimestamp||nt.OptionalHeader.SizeOfImage!=gameImageSize)return false;
    for(const auto& signature:signatures){
        std::array<unsigned char,64> actual{};
        if(signature.size>actual.size()||!read(context,image+signature.rva,actual.data(),signature.size)||
           std::memcmp(actual.data(),signature.bytes.data(),signature.size))return false;
    }
    return true;
}
struct Snapshot {Address data=0;int level=-1,slot=0;bool valid=false;};
// Caller verifies the immutable PE once. This hot path only reads the Core's
// own local GameDataMan chain; it never walks host or remote player lists.
inline Snapshot Inspect(Address image,ReadMemory read=abyss_menu::ReadProcess,void* context=nullptr) {
    using namespace abyss_native_contract;
    Snapshot result{};Address manager=0,data=0,vt=0,managerAgain=0,dataAgain=0,vtAgain=0;
    int level=0,slot=-1,levelAgain=0,slotAgain=-1;
    if(!image||!abyss_menu::Read(read,context,image+managerRva,manager)||!Pointer(manager)||
       !abyss_menu::Read(read,context,manager+managerDataOffset,data)||!Pointer(data)||
       !abyss_menu::Read(read,context,data,vt)||vt!=image+playerDataVtableRva||
       !abyss_menu::Read(read,context,data+slotOffset,slot)||slot<0||slot>6||
       !abyss_menu::Read(read,context,data+levelOffset,level)||level<1||level>999)return result;
    // Reject a torn snapshot or a character-data replacement during map loading.
    if(!abyss_menu::Read(read,context,image+managerRva,managerAgain)||managerAgain!=manager||
       !abyss_menu::Read(read,context,manager+managerDataOffset,dataAgain)||dataAgain!=data||
       !abyss_menu::Read(read,context,data,vtAgain)||vtAgain!=vt||
       !abyss_menu::Read(read,context,data+slotOffset,slotAgain)||slotAgain!=slot||
       !abyss_menu::Read(read,context,data+levelOffset,levelAgain)||levelAgain!=level)return result;
    result.data=data;result.level=level;result.slot=std::max(1,slot);result.valid=true;return result;
}
} // namespace abyss_player_level
