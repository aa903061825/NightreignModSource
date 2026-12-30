#pragma once
#include "abyss_flag_api.h"
#include "AbyssFeatureGate.h"

// Included by the existing Core flag-hook owner. No additional setter hook.
namespace abyss_core_flags {
using namespace abyss_flag_abi;
inline std::atomic<UP> capturedManager{};
inline std::atomic<ULONGLONG> capturedAt{};
inline SRWLOCK leaseLock=SRWLOCK_INIT;
inline Lease lease{};
inline ULONGLONG leaseUntil{};
inline constexpr ULONGLONG LeaseMs=1800, ManagerAgeMs=2500;
template<class T> bool Checked(UP address,T& out) noexcept {
    __try {if(!address)return false;out=*reinterpret_cast<const T*>(address);return true;}
    __except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline bool CopyBytes(void* to,const void* from,std::size_t size) noexcept {
    __try {memcpy(to,from,size);return true;}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline UP Bank(UP manager) noexcept {
    return FindBank(manager,[](UP at,auto& out) noexcept {return Checked(at,out);});
}
inline void Observe(void* manager) noexcept {
    const UP current=reinterpret_cast<UP>(manager);
    if(capturedManager.load(std::memory_order_acquire)!=current)
        capturedManager.store(current,std::memory_order_release);
    const auto now=GetTickCount64();
    if(capturedAt.load(std::memory_order_relaxed)!=now)
        capturedAt.store(now,std::memory_order_release);
}
// remote packet view is process-local and short-lived. Never rewrite the
// game's N bank or let the local hub publisher overwrite an authenticated peer.
inline SRWLOCK remoteLock=SRWLOCK_INIT;
inline NetworkView remoteView{};
inline ULONGLONG remoteUntil{};
inline std::atomic<bool> remoteEngaged{};
template<class Extract>
inline bool RemoteValue(UP manager,U32& value,Extract extract) noexcept {
    if(!remoteEngaged.load(std::memory_order_acquire))return false;
    AcquireSRWLockShared(&remoteLock);
    // A return to local mode while waiting for the lock must still fall back.
    if(!remoteEngaged.load(std::memory_order_relaxed)){
        ReleaseSRWLockShared(&remoteLock);return false;
    }
    const auto& r=remoteView;
    const bool matches=r.enabled==1&&r.manager==manager&&r.data&&r.player;
    const UP data=r.data,player=r.player;
    const U32 role=r.role;
    const auto until=remoteUntil;
    const U32 bits=matches?extract(r):0;
    ReleaseSRWLockShared(&remoteLock);
    // An engaged but invalid view masks the bank, including enabled == 0.
    const bool valid=matches&&data==LocalData()&&player==LocalPlayer()&&role==LocalSlot(data)&&GetTickCount64()<until;
    value=valid?bits:0;return true;
}
inline bool RemoteRead(UP manager,int flag,int& value) noexcept {
    if(flag!=7970&&(flag<NetworkFlag(0)||flag>=NetworkFlag(0)+PacketBits))return false;
    U32 bit;
    if(!RemoteValue(manager,bit,[flag](const NetworkView& r) noexcept {
        return flag==7970?1u:U32(r.bits[flag-NetworkFlag(0)]);
    }))return false;
    value=int(bit);return true;
}
inline void RemoteSnapshot(abyss_flag_abi::Snapshot& s) noexcept {
    NetworkView r;ULONGLONG until=0;bool engaged=false;
    AcquireSRWLockShared(&remoteLock);r=remoteView;until=remoteUntil;engaged=remoteEngaged.load(std::memory_order_relaxed);ReleaseSRWLockShared(&remoteLock);
    if(!engaged)return;
    const bool valid=r.enabled==1&&r.manager==s.manager&&r.data==s.data&&r.player==s.player&&r.role==s.role&&GetTickCount64()<until;
    auto put=[&](int f,bool on){const unsigned n=unsigned(f-7000);const auto mask=std::uint8_t(1u<<(7-n%8));auto& b=s.bytes[n/8];b=on?std::uint8_t(b|mask):std::uint8_t(b&~mask);};
    for(int i=0;i<PacketBits;++i)put(NetworkFlag(i),valid&&r.bits[i]);put(7970,valid);
}
inline bool SnapshotNow(abyss_flag_abi::Snapshot& out) noexcept {
    const UP manager=capturedManager.load(std::memory_order_acquire);
    const auto seen=capturedAt.load(std::memory_order_acquire),now=GetTickCount64();
    if(!manager||now<seen||now-seen>ManagerAgeMs)return false;
    const UP bank=Bank(manager);if(!bank)return false;
    out.manager=manager;out.bank=bank;out.data=LocalData();out.player=LocalPlayer();
    out.role=LocalSlot(out.data);out.map=ReadRewardMap();out.capturedAt=seen;
    if(!CopyBytes(out.bytes.data(),reinterpret_cast<const void*>(bank),BankBytes))return false;
    RemoteSnapshot(out);
    return manager==capturedManager.load(std::memory_order_acquire)&&bank==Bank(manager)&&
        out.data==LocalData()&&out.player==LocalPlayer()&&out.role==LocalSlot(out.data);
}
inline int RawBit(UP bank,int flag) noexcept {
    if(!bank||flag<7000||flag>7999)return -1;
    std::uint8_t byte=0;const unsigned n=unsigned(flag-7000);
    return Checked(bank+n/8,byte)?int((byte>>(7-(n%8)))&1):-1;
}
inline U32 RawToken(UP bank,bool network) noexcept {
    U32 value=0;
    // Sample the entire remote token under one lock and one validity check.
    if(network&&RemoteValue(capturedManager.load(),value,[](const NetworkView& r) noexcept {
        U32 token=0;
        for(int i=0;i<TokenBits;++i)token|=U32(r.bits[TokenFirst+i])<<i;
        return token;
    }))return value;
    for(int i=0;i<TokenBits;++i){
        const int bit=RawBit(bank,network?NetworkFlag(TokenFirst+i):LocalFlag(TokenFirst+i));
        if(bit<0)return 0;value|=U32(bit)<<i;}return value;
}
inline bool WriteBit(UP bank,int flag,bool enabled) noexcept {
    if(!bank||flag<7000||flag>7999)return false;
    const unsigned n=unsigned(flag-7000);const auto mask=std::uint8_t(1u<<(7-(n%8)));
    __try {
        auto* byte=reinterpret_cast<volatile char*>(bank+n/8);char old=*byte;
        for(int attempt=0;attempt<64;++attempt){
            const char desired=char(enabled?(std::uint8_t(old)|mask):(std::uint8_t(old)&~mask));
            const char found=_InterlockedCompareExchange8(byte,desired,old);
            if(found==old)return true;old=found;
        }return false;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline void Revoke() noexcept {
    AcquireSRWLockExclusive(&leaseLock);lease={};leaseUntil=0;ReleaseSRWLockExclusive(&leaseLock);
}
inline bool Allowed(UP manager,bool local) noexcept {
    Lease current;ULONGLONG until=0;
    AcquireSRWLockShared(&leaseLock);current=lease;until=leaseUntil;ReleaseSRWLockShared(&leaseLock);
    const auto now=GetTickCount64();
    if(!current.token||now>=until||current.manager!=manager||
       !(local?current.local:current.network)||!current.data||!current.player||
       current.data!=LocalData()||current.player!=LocalPlayer()||current.role!=LocalSlot(current.data)||
       (local&&current.role!=1))return false;
    const UP bank=Bank(manager);
    return bank&&RawToken(bank,!local)==current.token;
}
inline bool Restricted(U32 flag) noexcept {return flag==7152u||flag==7813u||flag==7002u;}
inline bool PermitRead(void* manager,U32 flag) noexcept {
    return !abyss_feature::Enabled()||!Restricted(flag)||Allowed(reinterpret_cast<UP>(manager),flag==7152u);
}
inline U32 Dispatch(U32 action,void* value,U32 size) noexcept {
    if(action==U32(Action::Read)&&value&&size==sizeof(abyss_flag_abi::Snapshot))abyss_feature::Attach();
    if((action==U32(Action::NetworkView)||action==U32(Action::RunView))&&value&&size==sizeof(NetworkView)){
        NetworkView r;if(!CopyBytes(&r,value,sizeof(r))||r.version!=Version||r.size!=sizeof(r)||r.enabled>2)return 0;
        if(r.enabled==1){
            abyss_flag_abi::Snapshot s;
            if(!r.lobby||!r.owner||!r.self||(action==U32(Action::NetworkView)&&r.owner==r.self)||!SnapshotNow(s)||!s.data||!s.player||!s.role||s.role>6||
               r.manager!=s.manager||r.data!=s.data||r.player!=s.player||r.role!=s.role)return 0;
            for(auto bit:r.bits)if(bit>1)return 0;
            U32 token=0,heartbeatWord=0;for(int i=0;i<32;++i)token|=U32(r.bits[TokenFirst+i])<<i;
            for(int i=0;i<16;++i)heartbeatWord|=U32(r.bits[SequenceFirst+i])<<i;
            if(!r.bits[0]||!token||!heartbeatWord)return 0;
        }
        AcquireSRWLockExclusive(&remoteLock);remoteView=r;
        remoteUntil=r.enabled==1?GetTickCount64()+2000:0;
        remoteEngaged.store(r.enabled!=2,std::memory_order_release);
        ReleaseSRWLockExclusive(&remoteLock);return 1;
    }
    if(action==U32(Action::Lease)&&value&&size==sizeof(Lease)){
        Lease request;if(!CopyBytes(&request,value,sizeof(request))||request.version!=Version||request.size!=sizeof(request))return 0;
        if(!request.token||(!request.local&&!request.network)){Revoke();return 1;}
        abyss_flag_abi::Snapshot s;if(!SnapshotNow(s)||request.manager!=s.manager||request.data!=s.data||request.player!=s.player||request.role!=s.role||!s.data||!s.player||!s.role)return 0;
        if(request.local&&(s.role!=1||RawToken(s.bank,false)!=request.token))return 0;
        if(request.network&&(RawToken(s.bank,true)!=request.token||Bit(s,7970)!=1||Bit(s,7813)!=1))return 0;
        AcquireSRWLockExclusive(&leaseLock);lease=request;leaseUntil=GetTickCount64()+LeaseMs;ReleaseSRWLockExclusive(&leaseLock);return 1;
    }
    abyss_flag_abi::Snapshot s;if(!SnapshotNow(s))return 0;
    if(action==U32(Action::Read)){
        if(!value||size!=sizeof(abyss_flag_abi::Snapshot))return 0;
        return CopyBytes(value,&s,sizeof(s))?1u:0u;
    }
    if(action==U32(Action::Discovery)){
        U32 on=0;if(!value||size!=sizeof(on)||!CopyBytes(&on,value,sizeof(on))||on>1)return 0;
        if(on&&!Allowed(s.manager,false))return 0;
        return WriteBit(s.bank,7002,on!=0)?1u:0u;
    }
    if(action==U32(Action::WriteLocal)){
        LocalPacket request;if(!value||size!=sizeof(request)||!CopyBytes(&request,value,sizeof(request))||request.version!=Version||request.size!=sizeof(request))return 0;
        for(auto bit:request.bits)if(bit>1)return 0;
        if(request.bits[0]&&(!s.data||!s.player||s.role!=1))return 0;
        if(!WriteBit(s.bank,LocalFlag(0),false))return 0;
        for(int i=1;i<PacketBits;++i)if(!WriteBit(s.bank,LocalFlag(i),request.bits[i]!=0))return 0;
        if(Bank(s.manager)!=s.bank||s.data!=LocalData()||s.player!=LocalPlayer())return 0;
        if(!WriteBit(s.bank,LocalFlag(0),request.bits[0]!=0))return 0;
        for(int i=0;i<PacketBits;++i)if(RawBit(s.bank,LocalFlag(i))!=request.bits[i])return 0;
        return 1;
    }return 0;
}
}
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbyssFlagsV1(U32 action,void* value,U32 size) noexcept {
    if(!installed.load(std::memory_order_acquire)||faulted.load())return 0;
    return abyss_core_flags::Dispatch(action,value,size);
}
extern "C" __declspec(dllexport) U32 __cdecl EldenNR_AbyssCoopResumeVersion() noexcept {return 1;}
