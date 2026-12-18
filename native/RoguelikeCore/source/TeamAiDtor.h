#pragma once
// An AI can outlive its block. Clear the reverse links before the
// original destructor frees the nodes. The AI may have joined long after character creation.
namespace team_ai {
inline constexpr UP VtableRva=0x2c05760,DtorRva=0x308480;
using DtorFn=UP(__fastcall*)(UP,U32);
struct Guard {UP rva;U8 bytes[25];std::size_t size;};
inline constexpr Guard Guards[]={
    {DtorRva,{0x48,0x89,0x5c,0x24,0x10,0x48,0x89,0x6c,0x24,0x20,0x48,0x89,0x4c,0x24,0x08,0x56,0x57,0x41,0x56,0x48,0x83,0xec,0x30,0x8b,0xea},25}, // this, flags
    {0x308499,{0x48,0x8b,0xf9,0x48,0x8d,0x05,0xbd,0xd2,0x8f,0x02,0x48,0x89,0x01},13}, // CSTeamAi vtable
    {0x308544,{0x48,0x8d,0x77,0x08,0x48,0x89,0x74,0x24,0x50,0x48,0x8b,0x4e,0x08,0x48,0x8b,0x41,0x08,0x4c,0x89,0x30,0x48,0x8b,0x11},23}, // dtor breaks the ring
    {0x308d29,{0x4c,0x8b,0x41,0x10,0x48,0x89,0x5c,0x24,0x30,0x49,0x8b,0x18,0x49,0x3b,0xd8,0x74,0x14},17}, // sentinel = [team+10]
    {0x308d40,{0x48,0x39,0x7b,0x10,0x74,0x1a,0x48,0x8b,0x1b,0x49,0x3b,0xd8,0x75,0xf2},14}, // [node+10] AI, [node] next
    {0x308d86,{0x48,0xff,0x4e,0x18},4}, // 64-bit member count
    {0x26d005,{0x49,0x8d,0x8e,0x10,0xdb,0x00,0x00,0x49,0x8b,0xd6,0xe8,0x8c,0x83,0x01,0x00},15}, // ctor(AI+db10, AI)
    {0x2853a0,{0x33,0xc0,0x48,0x89,0x11,0x48,0x89,0x41,0x08},9}, // self and null team
    {0x285af0,{0x48,0x89,0x51,0x08,0xc3},5}, // setter: [this+8] = team
    {0x274e95,{0x48,0x8b,0x83,0x18,0xdb,0x00,0x00,0x48,0x85,0xc0,0x74,0x2c},12}, // [AI+db18], null check
};

inline constexpr U32 LogLimit=32,MaxListed=48;
inline std::atomic<U32> lines{};
inline void LogCleared(UP team,UP cleared,const UP* members) noexcept {
    if(!cleared||lines.fetch_add(1,std::memory_order_relaxed)>=LogLimit)return;
    char list[MaxListed*20+1]{};
    std::size_t used=0;
    const UP listed=cleared<MaxListed?cleared:MaxListed;
    for(UP i=0;i<listed;++i){
        const int n=sprintf_s(list+used,sizeof(list)-used,i?",%p":"%p",reinterpret_cast<void*>(members[i]));
        if(n<=0)break;
        used+=static_cast<std::size_t>(n);
    }
    Log("TEAM_AI_DTOR_CLEAR|team=%p|cleared=%zu|ai=%s|omitted=%zu",reinterpret_cast<void*>(team),cleared,list,cleared-listed);
}

inline bool ClearMember(UP ai,UP team) noexcept {
    __try {
        if(!ai||Read<UP>(ai+0xdb10)!=ai||Read<UP>(ai+0xdb18)!=team)return false;
        // Do not overwrite a reassignment between the checks and the store.
        auto* slot=reinterpret_cast<void* volatile*>(ai+0xdb18);
        auto* expected=reinterpret_cast<void*>(team);
        return InterlockedCompareExchangePointer(slot,nullptr,expected)==expected;
    } __except(EXCEPTION_EXECUTE_HANDLER){return false;} // a bad member must not skip the next one
}

inline UP __fastcall DtorHook(UP team,U32 flags) {
    __try {
        const UP head=Read<UP>(team+0x10);
        UP left=Read<UP>(team+0x18),cleared=0;
        UP members[MaxListed]{};
        // Normal end is the sentinel. The count also bounds a broken cycle. Never edit the list.
        for(UP node=Read<UP>(head);node&&node!=head&&left;--left){
            const UP next=Read<UP>(node),ai=Read<UP>(node+0x10);
            if(ClearMember(ai,team)){
                if(cleared<MaxListed)members[cleared]=ai;
                ++cleared;
            }
            node=next;
        }
        LogCleared(team,cleared,members);
    } __except(EXCEPTION_EXECUTE_HANDLER){}
    return Fn<DtorFn>(DtorRva)(team,flags);
}

inline UP GuardFailure() noexcept {
    __try {
        for(const auto& g:Guards)if(!ExactGuard(g.rva,g.bytes,g.size))return g.rva;
        return Read<UP>(imageBase+VtableRva)==imageBase+DtorRva?0:VtableRva;
    } __except(EXCEPTION_EXECUTE_HANDLER){return 1;}
}
// Slot zero only. The shared install transaction checks the original pointer again before writing.
inline UP Prepare(std::vector<Patch>& patches) {
    if(const UP bad=GuardFailure())return bad;
    const UP old=imageBase+DtorRva,hook=reinterpret_cast<UP>(&DtorHook);
    Patch p;p.address=imageBase+VtableRva;
    p.before.assign(reinterpret_cast<const U8*>(&old),reinterpret_cast<const U8*>(&old)+sizeof(old));
    p.after.assign(reinterpret_cast<const U8*>(&hook),reinterpret_cast<const U8*>(&hook)+sizeof(hook));
    patches.push_back(std::move(p));
    return 0;
}
inline void Report(UP bad,bool committed) noexcept {
    const bool active=!bad&&Read<UP>(imageBase+VtableRva)==reinterpret_cast<UP>(&DtorHook);
    Log("TEAM_AI_DTOR_HOOK|installed=%u|guard=%llx|core_ok=%u",unsigned(active),static_cast<unsigned long long>(bad),unsigned(committed));
}
} // namespace team_ai
