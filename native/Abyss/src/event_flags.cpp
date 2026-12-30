#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <cstring>
#include "event_flags.h"

int FlagReader::ReadBit(const Layout& l,int flag){
    if(!l.base||flag<7000||flag>7999)return -1;
    const int p=l.shift+flag-7000;uint8_t value=0;SIZE_T read=0;
    if(!ReadProcessMemory(GetCurrentProcess(),l.base+p/8,&value,1,&read)||read!=1)return -1;
    return (value&(l.msb?uint8_t(0x80>>(p&7)):uint8_t(1<<(p&7))))?1:0;
}
bool FlagReader::WritableGroup(const Layout& l){
    if(!l.base||l.shift<0||l.shift>7)return false;
    MEMORY_BASIC_INFORMATION m{};
    if(!VirtualQuery(l.base,&m,sizeof(m))||m.State!=MEM_COMMIT||
       (m.Protect&(PAGE_GUARD|PAGE_NOACCESS))||
       !(m.Protect&(PAGE_READWRITE|PAGE_WRITECOPY|PAGE_EXECUTE_READWRITE|PAGE_EXECUTE_WRITECOPY)))return false;
    const auto begin=reinterpret_cast<uintptr_t>(l.base),end=reinterpret_cast<uintptr_t>(m.BaseAddress)+m.RegionSize;
    return begin+size_t((l.shift+1000+7)/8)<=end;
}
bool FlagReader::WriteBit(const Layout& l,int flag,bool enabled){
    if(!WritableGroup(l)||flag<7000||flag>7999)return false;
    const int p=l.shift+flag-7000;const uint8_t mask=l.msb?uint8_t(0x80>>(p&7)):uint8_t(1<<(p&7));
    __try{auto* at=reinterpret_cast<volatile char*>(l.base+p/8);char old=*at;
        for(int attempt=0;attempt<64;++attempt){const char desired=char(enabled?(uint8_t(old)|mask):(uint8_t(old)&~mask));
            const char found=_InterlockedCompareExchange8(at,desired,old);if(found==old)return true;old=found;}return false;
    }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
int FlagReader::Phase(const Layout& l)const{
    uint64_t value=0;for(int i=0;i<kBeaconCount;++i){const int b=ReadBit(l,kBeaconFirst+i);if(b<0)return -1;value=(value<<1)|unsigned(b);}
    if(value==kBeaconPattern)return 0;
    return value==(kBeaconPattern^((uint64_t{1}<<kBeaconCount)-1))?1:-1;
}
bool FlagReader::ReadPacket(const Layout& l,bool network,abyss::LayerPacket& packet,int& version){
    if(!l.base)return false;
    std::array<uint8_t,126> bytes{};SIZE_T actual=0;const size_t count=size_t((l.shift+1000+7)/8);
    if(!ReadProcessMemory(GetCurrentProcess(),l.base,bytes.data(),count,&actual)||actual!=count)return false;
    auto bit=[&](int flag){const unsigned p=unsigned(l.shift+flag-7000);return uint8_t((bytes[p/8]>>(l.msb?7-(p%8):p%8))&1);};
    for(int i=0;i<abyss::kProtocolReservedBits;++i)packet[i]=bit(network?abyss::NetworkFlag(i):abyss::LocalFlag(i));
    version=bit(abyss::kVersionFlag);return true;
}
bool FlagReader::Coherent(bool network,abyss::LayerPacket& packet)const{
    if(!Ready())return false;
    if(!fixture_){
        auto api=api_.load();abyss_flag_abi::Snapshot a{},b{};
        if(!api||api(unsigned(abyss_flag_abi::Action::Read),&a,sizeof(a))!=1||api(unsigned(abyss_flag_abi::Action::Read),&b,sizeof(b))!=1||
           a.manager!=b.manager||a.data!=b.data||a.player!=b.player||a.role!=b.role)return false;
        if(network&&(abyss_flag_abi::Bit(a,7970)!=1||abyss_flag_abi::Bit(b,7970)!=1))return false;
        for(int i=0;i<abyss::kProtocolReservedBits;++i){const int f=network?abyss::NetworkFlag(i):abyss::LocalFlag(i);
            const int v=abyss_flag_abi::Bit(a,f);if(v<0||v!=abyss_flag_abi::Bit(b,f))return false;packet[i]=std::uint8_t(v);}
        return true;
    }
    const auto l=Snapshot();if(Phase(l)<0)return false;
    abyss::LayerPacket a{},b{};int va=0,vb=0;
    if(!ReadPacket(l,network,a,va)||!ReadPacket(l,network,b,vb)||a!=b||(network&&(!va||!vb)))return false;
    packet=a;return true;
}
bool FlagReader::Update(){
    if(fixture_)return Ready()&&Phase(Snapshot())>=0;
    auto api=api_.load(std::memory_order_acquire);
    if(!api){const auto core=GetModuleHandleW(L"NightreignRoguelikeCore.dll");if(core){api=reinterpret_cast<abyss_flag_abi::Call>(GetProcAddress(core,abyss_flag_abi::ExportName));api_.store(api,std::memory_order_release);}}
    abyss_flag_abi::Snapshot fresh{};
    const bool valid=api&&api(unsigned(abyss_flag_abi::Action::Read),&fresh,sizeof(fresh))==1&&
        fresh.version==abyss_flag_abi::Version&&fresh.size==sizeof(fresh)&&fresh.bank&&fresh.manager;
    std::lock_guard<std::mutex> guard(mx_);
    if(!valid){if(ready_.exchange(false))++interruptions_;layout_={};identity_={};report_="Core native event-bank unavailable; heap_scan=0; writes disabled";return false;}
    if(layout_.base&&reinterpret_cast<uintptr_t>(layout_.base)!=fresh.bank)++interruptions_;
    identity_=fresh;layout_={reinterpret_cast<uint8_t*>(fresh.bank),0,true};
    report_="Core native event-bank ready; bounded_tree=64; read_bytes=125; heap_scan=0";
    ready_.store(true,std::memory_order_release);return true;
}
int FlagReader::Get(int flag)const{
    if(!Ready())return -1;
    if(!fixture_&&flag>=7813&&flag<=7970){auto api=api_.load();abyss_flag_abi::Snapshot s;return api&&api(unsigned(abyss_flag_abi::Action::Read),&s,sizeof(s))==1?abyss_flag_abi::Bit(s,flag):-1;}
    const auto l=Snapshot();return fixture_&&Phase(l)<0?-1:ReadBit(l,flag);
}
bool FlagReader::LocalHost()const{
    if(!Ready()||partyAuthority_.load()==2)return false;
    if(fixture_)return Get(abyss::kHostFlag)==1||Get(abyss::kSoloFlag)==1;
    const auto s=Identity();return s.data&&s.player&&s.role==1;
}
void FlagReader::SetSession(std::uint32_t token,std::uint16_t sequence){
    std::lock_guard<std::mutex> guard(mx_);sessionToken_=token;sessionSequence_=sequence;
}
bool FlagReader::SetLocal(bool mode,const abyss::Layers& layers){
    if(!abyss::ValidLayers(layers))return false;
    if(!fixture_)Update();
    if(!Ready()||!LocalHost())return false;
    auto packet=abyss::EncodeLayers(mode,layers);
    if(fixture_){
        const auto l=Snapshot();if(Phase(l)<0||!WritableGroup(l)||!WriteBit(l,abyss::LocalFlag(0),false))return false;
        for(int i=1;i<abyss::kProtocolPayloadBits;++i)if(!WriteBit(l,abyss::LocalFlag(i),packet[i]!=0))return false;
        if(!WriteBit(l,abyss::LocalFlag(0),mode))return false;
    }else{
        abyss_flag_abi::LocalPacket request;
        for(int i=0;i<abyss::kProtocolReservedBits;++i)request.bits[i]=packet[i];
        {std::lock_guard<std::mutex> guard(mx_);
            const auto token=mode?sessionToken_:0;const auto sequence=mode?sessionSequence_:0;
            for(int i=0;i<32;++i)request.bits[abyss_flag_abi::TokenFirst+i]=uint8_t((token>>i)&1);
            for(int i=0;i<16;++i)request.bits[abyss_flag_abi::SequenceFirst+i]=uint8_t((sequence>>i)&1);
        }
        auto api=api_.load();if(!api||api(unsigned(abyss_flag_abi::Action::WriteLocal),&request,sizeof(request))!=1)return false;
    }
    bool observed=false;abyss::Layers got{};return ReadLocal(observed,got)&&observed==mode&&got==layers;
}
bool FlagReader::SetDiscovery(bool enabled){
    if(fixture_){const auto l=Snapshot();return Ready()&&Phase(l)>=0&&(!enabled||ReadBit(l,abyss::kVersionFlag)==1)&&WriteBit(l,kDiscoveryGate,enabled);}
    auto api=api_.load();std::uint32_t value=enabled?1u:0u;
    return api&&api(unsigned(abyss_flag_abi::Action::Discovery),&value,sizeof(value))==1;
}
bool FlagReader::SetTalent(int flag,bool on){
    if(!((flag>=7450&&flag<=7481)||(flag>=7064&&flag<=7095))||!Ready())return false;   // second range 7064..7095
    const auto l=Snapshot();return (!fixture_||Phase(l)>=0)&&WriteBit(l,flag,on);
}
bool FlagReader::SetLordGuard(int flag,bool on){
    if(flag<7540||flag>7542||!Ready())return false;
    const auto l=Snapshot();return (!fixture_||Phase(l)>=0)&&WriteBit(l,flag,on);
}
bool FlagReader::SetTalk(int flag,bool on){
    if(flag<7400||flag>7449||!Ready())return false;
    const auto l=Snapshot();return (!fixture_||Phase(l)>=0)&&WriteBit(l,flag,on);
}
bool FlagReader::ReadLocal(bool& mode,abyss::Layers& layers)const{
    abyss::LayerPacket packet{};return Coherent(false,packet)&&abyss::DecodeLayers(packet,mode,layers);
}
bool FlagReader::ReadNetwork(bool& mode,abyss::Layers& layers)const{
    abyss::LayerPacket packet{};return Coherent(true,packet)&&abyss::DecodeLayers(packet,mode,layers);
}
bool FlagReader::ReadSession(bool network,std::uint32_t& token,std::uint16_t& sequence)const{
    token=0;sequence=0;abyss::LayerPacket packet{};if(!Coherent(network,packet))return false;
    for(int i=0;i<32;++i)token|=std::uint32_t(packet[abyss_flag_abi::TokenFirst+i])<<i;
    for(int i=0;i<16;++i)sequence|=std::uint16_t(packet[abyss_flag_abi::SequenceFirst+i])<<i;
    return token!=0&&sequence!=0;
}
bool FlagReader::Permit(std::uint32_t token,bool local,bool network){
    if(fixture_)return true;
    auto api=api_.load();if(!api)return false;
    const auto s=Identity();abyss_flag_abi::Lease request;
    request.token=token;request.local=local?1u:0u;request.network=network?1u:0u;
    request.manager=s.manager;request.data=s.data;request.player=s.player;request.role=s.role;
    return api(unsigned(abyss_flag_abi::Action::Lease),&request,sizeof(request))==1;
}
bool FlagReader::AttachForTest(std::span<uint8_t> group,int shift,bool msb){
    if(shift<0||shift>7||group.size()<size_t((shift+1000+7)/8))return false;
    const Layout l{group.data(),shift,msb};if(Phase(l)<0||!WritableGroup(l))return false;
    std::lock_guard<std::mutex> guard(mx_);fixture_=true;layout_=l;report_="attached offline fixture; heap_scan=0";ready_=true;return true;
}

bool FlagReader::ImportNetwork(std::uint64_t lobby,std::uint64_t owner,std::uint64_t self,std::uint32_t token,std::uint16_t sequence,const abyss::Layers& layers){
    if(!token||!sequence||!abyss::ValidLayers(layers))return false;
    auto api=api_.load();if(!api)return false;const auto s=Identity();abyss_flag_abi::NetworkView r;
    r.enabled=1;r.manager=s.manager;r.data=s.data;r.player=s.player;r.role=s.role;r.lobby=lobby;r.owner=owner;r.self=self;
    const auto packet=abyss::EncodeLayers(true,layers);for(int i=0;i<abyss_flag_abi::PacketBits;++i)r.bits[i]=packet[i];
    for(int i=0;i<32;++i)r.bits[abyss_flag_abi::TokenFirst+i]=std::uint8_t((token>>i)&1);
    for(int i=0;i<16;++i)r.bits[abyss_flag_abi::SequenceFirst+i]=std::uint8_t((sequence>>i)&1);
    return api(unsigned(owner==self?abyss_flag_abi::Action::RunView:abyss_flag_abi::Action::NetworkView),&r,sizeof(r))==1;
}
void FlagReader::ClearNetwork(bool localView){auto api=api_.load();abyss_flag_abi::NetworkView r;r.enabled=localView?2:0;if(api)api(unsigned(abyss_flag_abi::Action::NetworkView),&r,sizeof(r));}
