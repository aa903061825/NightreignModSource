#pragma once
#include <Windows.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
namespace meter_peer {
using U64=std::uint64_t;
inline bool Individual(U64 id) noexcept {return ((id>>56)&255)==1&&((id>>52)&15)==1&&((id>>32)&0xFFFFF)==1&&static_cast<std::uint32_t>(id)!=0;}
inline bool Pointer(U64 p) noexcept {return p>=0x10000ULL&&p<0x0000800000000000ULL&&(p&7)==0;}
template<class T> bool Read(U64 p,T& out) noexcept {if(!p)return false;__try{std::memcpy(&out,reinterpret_cast<const void*>(p),sizeof(T));return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}}
struct NativeReader {
    // Current-game session lookup consumes PlayerGameData, NOT ChrIns.
    // ChrIns+0x5a0 is proved by 0x66c6f0. 0x1fe530 returns remote PGD.
    // Keep the native Seamless-expanded accessor; never guess a peer by slot/IP.
    // Native records: +78/+80, stride 0xf0, authenticated Steam identity +10.
    using Lookup=U64(__fastcall*)(U64,U64);
    U64 managerSlot=0;Lookup lookup=nullptr;bool ready=false;
    mutable const char* failure="not_initialized";
    struct Cached {U64 actor=0,handle=0,pgd=0,manager=0,record=0,id=0,retryAt=0;};
    std::array<Cached,16> cache{};U64 cacheHits=0;
    bool Fail(const char* reason)const noexcept {failure=reason;return false;}
    U64 ResolveCached(U64 actor,U64 handle) noexcept {
        const U64 now=GetTickCount64();Cached* slot=nullptr;
        for(auto& c:cache)if(c.actor==actor){slot=&c;break;}
        if(!slot)for(auto& c:cache)if(!c.actor){slot=&c;break;}
        if(!slot)slot=&cache[static_cast<std::size_t>((actor>>4)%cache.size())];
        auto& c=*slot;U64 pgd=0,actual=0,manager=0,id=0,begin=0,end=0;
        const bool actorValid=Read(actor+8,actual)&&actual==handle&&Read(actor+0x5a0,pgd)&&Pointer(pgd);
        if(c.actor!=actor||c.handle!=handle||c.pgd!=pgd){c={};c.actor=actor;c.handle=handle;c.pgd=pgd;}
        if(actorValid&&c.id&&Read(managerSlot,manager)&&manager==c.manager&&Read(manager+0x78,begin)&&Read(manager+0x80,end)&&c.record>=begin&&c.record<end&&end>=begin&&(end-begin)<=32*0xf0&&(c.record-begin)%0xf0==0&&Read(c.record+0x10,id)&&id==c.id){++cacheHits;failure="none_cached";return c.id;}
        c.id=0;if(now<c.retryAt)return 0;c.retryAt=now+1000;
        const U64 result=Resolve(actor,handle);
        if(result&&Read(managerSlot,manager)){c.id=result;c.manager=manager;c.record=Call(manager,pgd);c.retryAt=0;}
        return result;
    }
    U64 attempts=0,resolved=0,failed=0;
    bool Initialize(U64 base) noexcept {
        IMAGE_DOS_HEADER dos{};IMAGE_NT_HEADERS64 nt{};
        if(!Read(base,dos)||dos.e_magic!=IMAGE_DOS_SIGNATURE||dos.e_lfanew<=0||dos.e_lfanew>0x100000||!Read(base+static_cast<U64>(dos.e_lfanew),nt)||nt.Signature!=IMAGE_NT_SIGNATURE||nt.FileHeader.TimeDateStamp!=1776344106U||nt.OptionalHeader.SizeOfImage!=130405888U)return false;
        constexpr std::array<unsigned char,20> signature{{0x40,0x55,0x56,0x41,0x56,0x48,0x83,0xec,0x20,0x45,0x33,0xf6,0x48,0x8b,0xea,0x48,0x8b,0xf1,0x44,0x38}};
        std::array<unsigned char,20> actual{};if(!Read(base+0xDF0630,actual)||actual!=signature)return false;
        constexpr std::array<unsigned char,7> pgdInstruction{{0x48,0x8b,0x81,0xa0,0x05,0x00,0x00}};
        std::array<unsigned char,7> pgdActual{};
        if(!Read(base+0x66c6f6,pgdActual)||pgdActual!=pgdInstruction)return Fail("actor_pgd_abi_mismatch");
        managerSlot=base+0x03C21EC8;lookup=reinterpret_cast<Lookup>(base+0xDF0630);ready=true;failure="none";return true;
    }
    U64 Call(U64 manager,U64 actor)const noexcept {
        __try{return lookup(manager,actor);}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}
    }
    U64 Resolve(U64 actor,U64 expectedHandle) noexcept {
        ++attempts;U64 id=0;if(!ResolveChecked(actor,expectedHandle,id)){++failed;return 0;}++resolved;return id;
    }
    bool ResolveChecked(U64 actor,U64 expectedHandle,U64& id)const noexcept {
        id=0;if(!ready||!lookup||!Pointer(actor)||!expectedHandle)return Fail("not_ready_or_actor_invalid");
        U64 manager=0,first=0,last=0,handle=0,pgd=0;
        if(!Read(actor+8,handle)||handle!=expectedHandle)return Fail("actor_handle_changed");
        if(!Read(actor+0x5a0,pgd)||!Pointer(pgd))return Fail("actor_pgd_missing");
        if(!Read(managerSlot,manager)||!Pointer(manager))return Fail("session_manager_missing");
        if(!Read(manager+0x78,first)||!Read(manager+0x80,last)||!Pointer(first)||last<=first)return Fail("native_session_table_empty");
        if((last-first)%0xf0||last-first>32*0xf0)return Fail("native_session_table_invalid");
        const U64 record=Call(manager,pgd);U64 value=0;
        if(record<first||record>=last||(record-first)%0xf0)return Fail("pgd_record_not_found");
        if(!Read(record+0x10,value)||!Individual(value))return Fail("record_identity_invalid");
        U64 firstAgain=0,lastAgain=0,managerAgain=0,idAgain=0,handleAgain=0,pgdAgain=0;
        if(!Read(managerSlot,managerAgain)||managerAgain!=manager||!Read(manager+0x78,firstAgain)||firstAgain!=first||!Read(manager+0x80,lastAgain)||lastAgain!=last||!Read(actor+8,handleAgain)||handleAgain!=handle||!Read(actor+0x5a0,pgdAgain)||pgdAgain!=pgd||!Read(record+0x10,idAgain)||idAgain!=value||Call(manager,pgd)!=record)return Fail("identity_changed_during_read");
        id=value;failure="none";return true;
    }
};
struct SteamIdentity {
    using Getter=void*(__cdecl*)();using GetId=U64(__cdecl*)(void*);
    using LocalName=const char*(__cdecl*)(void*);using PeerName=const char*(__cdecl*)(void*,U64);
    void* user=nullptr;void* friends=nullptr;GetId getId=nullptr;LocalName localName=nullptr;PeerName peerName=nullptr;
    void Bind(HMODULE module) noexcept {
        if(!module)return;
        const char* users[]={"SteamAPI_SteamUser_v023","SteamAPI_SteamUser_v022","SteamAPI_SteamUser_v021","SteamAPI_SteamUser_v020"};
        __try {
            if(!user)for(const char* name:users){auto get=reinterpret_cast<Getter>(GetProcAddress(module,name));if(get&&(user=get())!=nullptr)break;}
            if(!friends){auto get=reinterpret_cast<Getter>(GetProcAddress(module,"SteamAPI_SteamFriends_v017"));if(get)friends=get();}
            getId=reinterpret_cast<GetId>(GetProcAddress(module,"SteamAPI_ISteamUser_GetSteamID"));
            localName=reinterpret_cast<LocalName>(GetProcAddress(module,"SteamAPI_ISteamFriends_GetPersonaName"));
            peerName=reinterpret_cast<PeerName>(GetProcAddress(module,"SteamAPI_ISteamFriends_GetFriendPersonaName"));
        }__except(EXCEPTION_EXECUTE_HANDLER){user=nullptr;friends=nullptr;}
    }
    U64 Self()const noexcept {if(!user||!getId)return 0;__try{const U64 id=getId(user);return Individual(id)?id:0;}__except(EXCEPTION_EXECUTE_HANDLER){return 0;}}
    bool Name(U64 id,char* out,std::size_t size)const noexcept {
        if(!friends||!out||size<2)return false;
        __try {
            const char* name=id==Self()?(localName?localName(friends):nullptr):(peerName?peerName(friends,id):nullptr);
            if(!name||!name[0]||std::strcmp(name,"[unknown]")==0||std::strcmp(name,"[unknown_user]")==0)return false;
            std::size_t i=0;for(;i+1<size&&name[i];++i){const unsigned char c=static_cast<unsigned char>(name[i]);if(c<32||c==127)return false;out[i]=name[i];}out[i]=0;
            if(name[i]){while(i&&((static_cast<unsigned char>(name[i])&0xC0)==0x80))--i;out[i]=0;}
            return out[0]!=0;
        }__except(EXCEPTION_EXECUTE_HANDLER){out[0]=0;return false;}
    }
};
}
