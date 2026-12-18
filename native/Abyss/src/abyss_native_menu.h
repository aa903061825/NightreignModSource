// Read-only native sortie list inspection. No native function calls or game writes.
#pragma once
#include <Windows.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include "native_menu_contract.h"
namespace abyss_menu {
using Address=std::uintptr_t;
using ReadMemory=bool(*)(void*,Address,void*,std::size_t);
inline bool ReadProcess(void*,Address at,void* output,std::size_t size) {
    SIZE_T read=0;
    return at&&size&&at<=std::numeric_limits<Address>::max()-size&&
        ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(at),output,size,&read)&&read==size;
}
template<class T> bool Read(ReadMemory fn,void* context,Address at,T& out){return fn(context,at,&out,sizeof out);}
inline bool GuardGame(Address image,ReadMemory fn=ReadProcess,void* context=nullptr){
    using namespace abyss_menu_contract;
    IMAGE_DOS_HEADER dos{};
    if(!Read(fn,context,image,dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<0||dos.e_lfanew>4096)return false;
    IMAGE_NT_HEADERS64 nt{};
    if(!Read(fn,context,image+static_cast<unsigned>(dos.e_lfanew),nt)||nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.Machine!=IMAGE_FILE_MACHINE_AMD64||nt.OptionalHeader.Magic!=IMAGE_NT_OPTIONAL_HDR64_MAGIC||nt.FileHeader.TimeDateStamp!=gameTimestamp||nt.OptionalHeader.SizeOfImage!=gameImageSize)return false;
    for(const auto& sig:signatures){
        std::array<unsigned char,64> bytes{};
        if(sig.size>bytes.size()||sig.rva>gameImageSize-sig.size||!fn(context,image+sig.rva,bytes.data(),sig.size)||std::memcmp(bytes.data(),sig.bytes.data(),sig.size))return false;
    }
    return true;
}
constexpr int kCurseMenuId=3001;
enum class Status {Unavailable,WrongDialog,InvalidBounds,WrongModel,RetiredSnapshot,NotDeepNight,DeepNight,MissingAbyss,AmbiguousTarget};
struct Snapshot {
    Status status=Status::Unavailable;
    bool readable=false;
    int count=0,selected=0,visibleRows=0,lastTarget=-1;
    int selectedId=-1,deepNightIndex=-1,abyssIndex=-1;
    // 深渊 (kCurseMenuId) is a second custom row that departs exactly like 永夜. A
    // selected 深渊 row reports the 永夜 ID and index so departure code needs no change.
    bool curseSelected=false;int curseIndex=-1;
    bool confirmed()const{return status==Status::DeepNight;}
};
// requiredAbyssId=0 preserves the tested phase-1 overlay fallback. A native-row
// candidate must supply its officially reserved ID: BOTH rows then are required.
inline Snapshot Inspect(Address image,Address dialog,ReadMemory fn=ReadProcess,void* context=nullptr,int requiredAbyssId=0){
    using namespace abyss_menu_contract;
    Snapshot s{};Address vt=0;
    if(requiredAbyssId<0||requiredAbyssId==int(deepNightTargetId)){s.status=Status::InvalidBounds;return s;}
    if(!image||!dialog||dialog>std::numeric_limits<Address>::max()-modelOffset-40||!Read(fn,context,dialog,vt))return s;
    if(vt!=image+dialogVtableRva){s.status=Status::WrongDialog;return s;}
    std::array<std::int32_t,4> native{};
    if(!fn(context,dialog+nativeCountOffset,native.data(),sizeof native))return s;
    s.count=native[0];s.selected=native[1];s.visibleRows=native[3];
    if(s.count<1||s.count>64||s.selected<0||s.selected>=s.count||s.visibleRows<1||s.visibleRows>20){s.status=Status::InvalidBounds;return s;}
    std::array<Address,5> model{};
    if(!fn(context,dialog+modelOffset,model.data(),sizeof model))return s;
    if(model[0]!=image+modelVtableRva){s.status=Status::WrongModel;return s;}
    const Address begin=model[2],end=model[3],capacity=model[4];
    if(!begin||end<begin||capacity<end||(end-begin)%rowStride||(end-begin)/rowStride!=static_cast<Address>(s.count)||capacity-begin>1024*1024){s.status=Status::InvalidBounds;return s;}
    std::array<std::int32_t,64> ids{};
    int deepCount=0,abyssCount=0,curseCount=0;
    for(int i=0;i<s.count;++i){
        if(!Read(fn,context,begin+Address(i)*rowStride+rowTargetOffset,ids[i]))return s;
        if(ids[i]==int(deepNightTargetId)){s.deepNightIndex=i;++deepCount;}
        if(requiredAbyssId>0&&ids[i]==requiredAbyssId){s.abyssIndex=i;++abyssCount;}
        if(requiredAbyssId>0&&ids[i]==kCurseMenuId){s.curseIndex=i;++curseCount;}
    }
    // Reject a replacement or in-place target reordering during observation.
    std::array<Address,5> currentModel{};std::array<std::int32_t,4> currentNative{};Address currentVt=0;
    if(!Read(fn,context,dialog,currentVt)||!fn(context,dialog+modelOffset,currentModel.data(),sizeof currentModel)||!fn(context,dialog+nativeCountOffset,currentNative.data(),sizeof currentNative)||currentVt!=vt||currentModel!=model||currentNative!=native){s.status=Status::RetiredSnapshot;return s;}
    for(int i=0;i<s.count;++i){std::int32_t again=-1;if(!Read(fn,context,begin+Address(i)*rowStride+rowTargetOffset,again)||again!=ids[i]){s.status=Status::RetiredSnapshot;return s;}}
    s.readable=true;s.lastTarget=ids[s.count-1];s.selectedId=ids[s.selected];
    if(curseCount==1&&s.selected==s.curseIndex){s.curseSelected=true;s.selectedId=requiredAbyssId;s.abyssIndex=s.selected;}
    if(deepCount>1||abyssCount>1||curseCount>1)s.status=Status::AmbiguousTarget;
    else if(deepCount!=1)s.status=Status::NotDeepNight;
    else if(requiredAbyssId>0&&abyssCount!=1)s.status=Status::MissingAbyss;
    else s.status=Status::DeepNight;
    return s;
}
inline const char* StatusText(Status status){
    switch(status){
    case Status::DeepNight:return "native DeepNight row ID 100 located";
    case Status::NotDeepNight:return "native DeepNight row ID 100 missing";
    case Status::MissingAbyss:return "reserved native Abyss row missing";
    case Status::AmbiguousTarget:return "native target ID duplicated";
    case Status::WrongDialog:return "native dialog identity mismatch";
    case Status::WrongModel:return "native row-model identity mismatch";
    case Status::InvalidBounds:return "native list bounds mismatch";
    case Status::RetiredSnapshot:return "native list changed during read";
    default:return "native list unavailable";
    }
}
} // namespace abyss_menu
