// Actual production Core ABI and fixed-bank lookup. No fake scanner or game process.
using UP=std::uintptr_t;using U32=std::uint32_t;using U8=std::uint8_t;
static UP bridgeData=0x20000,bridgePlayer=0x30000;
static U32 bridgeRole=1;
static ULONGLONG bridgeNow=10000;
static std::atomic<bool> installed{true},faulted{false};
static UP LocalData(){return bridgeData;}
static UP LocalPlayer(){return bridgePlayer;}
static U32 LocalSlot(UP data){return data?bridgeRole:0;}
static U32 ReadRewardMap(){return 0x3c000000u;}
static ULONGLONG BridgeClock(){return bridgeNow;}
#define GetTickCount64 BridgeClock
#include "../core/AbyssFlagBridge.h"
#undef GetTickCount64
static unsigned nativeBridgeCases=0;
template<class T,std::size_t N>static void TreePut(std::array<U8,N>& bytes,std::size_t offset,T value){Check(offset+sizeof(T)<=N,"native tree fixture bounds");memcpy(bytes.data()+offset,&value,sizeof(value));}
static void Relocation(){
    abyss_feature::attached=false;Check(abyss_core_flags::PermitRead(nullptr,7152)&&abyss_core_flags::PermitRead(nullptr,7813)&&abyss_core_flags::PermitRead(nullptr,7002),"ordinary shared Core flag behavior changed before explicit Abyss ABI attach");
    Block a,b;std::array<U8,128> manager{},sentinel{},node{};
    const UP mp=reinterpret_cast<UP>(manager.data()),sp=reinterpret_cast<UP>(sentinel.data()),np=reinterpret_cast<UP>(node.data());
    TreePut(manager,0x1c,U32(1000));TreePut(manager,0x20,U32(125));TreePut(manager,0x38,sp);
    TreePut(sentinel,8,np);TreePut(sentinel,0x19,U8(1));
    TreePut(node,0,sp);TreePut(node,0x10,sp);TreePut(node,0x20,U32(7));TreePut(node,0x28,U32(2));TreePut(node,0x30,reinterpret_cast<UP>(a.group));
    Check(abyss_core_flags::Bank(mp)==reinterpret_cast<UP>(a.group),"bounded native tree rejected bank7");
    FlagReader reader;reader.AttachNativeForTest(EldenNR_AbyssFlagsV1);
    Check(!reader.Update(),"native bridge invented an unobserved manager");
    abyss_core_flags::Observe(manager.data());Check(reader.Update()&&reader.Ready()&&reader.LocalHost(),"native bank not ready immediately without beacon scan");
    Check(!abyss_core_flags::PermitRead(manager.data(),7152)&&!abyss_core_flags::PermitRead(manager.data(),7813)&&abyss_core_flags::PermitRead(manager.data(),7500),"default mode fence touched ordinary flags or trusted persisted mode");
    abyss::Layers layers{};layers[0]=63;layers[1]=64;layers[2]=99;layers[3]=100;layers[4]=5;layers[5]=5;layers[8]=-10;layers[18]=1;reader.SetSession(0x12345678,1);
    Check(reader.SetLocal(true,layers),"actual Core local packet write failed");
    U32 token=0;std::uint16_t sequence=0;Check(reader.ReadSession(false,token,sequence)&&token==0x12345678&&sequence==1,"actual Core token/sequence roundtrip failed");
    Check(reader.Permit(token,true,false)&&abyss_core_flags::PermitRead(manager.data(),7152)&&!abyss_core_flags::PermitRead(manager.data(),7813),"local lease enabled unpublished network mode");
    a.Set(7970,false);for(int i=0;i<abyss_flag_abi::PacketBits;++i)a.Set(abyss_flag_abi::NetworkFlag(i),a.Get(abyss_flag_abi::LocalFlag(i))!=0);a.Set(7970,true);
    Check(reader.Permit(token,true,true)&&abyss_core_flags::PermitRead(manager.data(),7813)&&reader.SetDiscovery(true)&&a.Get(7002),"coherent publication did not grant actual Core network/discovery lease");
    Check(!reader.Permit(token+1,true,true),"wrong token accepted by Core");
    bridgeNow+=1801;Check(!abyss_core_flags::PermitRead(manager.data(),7152)&&!abyss_core_flags::PermitRead(manager.data(),7813),"Core lease survived expiry");
    abyss_core_flags::Observe(manager.data());Check(reader.Update()&&reader.Permit(token,true,true),"fresh lease could not recover expiry");
    ++bridgeData;Check(!abyss_core_flags::PermitRead(manager.data(),7813),"foreign player-data owner inherited lease");--bridgeData;
    bridgeRole=2;Check(!abyss_core_flags::PermitRead(manager.data(),7152),"client inherited host lease");reader.Update();Check(!reader.SetLocal(true,layers),"native client wrote L bank");
    Check(reader.Permit(token,false,true)&&abyss_core_flags::PermitRead(manager.data(),7813),"client network-only lease rejected");
    Check(reader.Permit(0,false,false)&&!abyss_core_flags::PermitRead(manager.data(),7813),"explicit revoke retained client lease");
    //The guest has actor slot 1 in the hub, then slot 2 during loading.
    // Lobby authority remains client; every option must reach the same Core getter.
    for(U32 actorSlot:{1u,2u,3u,4u,5u,6u}){
        bridgeRole=actorSlot;reader.SetLobbyAuthority(2);reader.Update();
        const auto before=std::array<U8,125>{};(void)before;
        std::array<U8,125> rawBefore{};memcpy(rawBefore.data(),a.group,125);
        Check(!reader.LocalHost()&&!reader.SetLocal(true,layers),"lobby guest with slot1 obtained host write authority");
        Check(reader.ImportNetwork(101,111,222,0x24681357,9,layers),"actual Core remote view import failed");
        bool mode=false;abyss::Layers imported{};
        Check(reader.ReadNetwork(mode,imported)&&mode&&imported==layers,"all18 layers failed effective Core snapshot readback");
        Check(!memcmp(rawBefore.data(),a.group,125),"remote import wrote the physical game event bank");
        Check(reader.Permit(0x24681357,false,true)&&abyss_core_flags::PermitRead(manager.data(),7813),"fresh remote lease rejected for scene-local actor slot");
        int bit=-1;const auto encoded=abyss::EncodeLayers(true,layers);
        for(int i=0;i<abyss_flag_abi::TokenFirst;++i){Check(abyss_core_flags::RemoteRead(mp,abyss::NetworkFlag(i),bit)&&bit==encoded[i],"native EMEVD getter lost a remote option bit");}
        // Simulate the ordinary local-hub EMEVD publisher replacing every N bit.
        for(int i=0;i<abyss_flag_abi::PacketBits;++i)a.Set(abyss::NetworkFlag(i),false);a.Set(7970,false);
        Check(reader.ReadNetwork(mode,imported)&&mode&&imported==layers,"local hub publisher overwrote the authoritative view");
        Check(reader.ImportNetwork(101,222,222,0x24681357,9,layers),"authenticated successor RunView rejected");
        auto legacy=abyss_core_flags::remoteView;Check(!EldenNR_AbyssFlagsV1(unsigned(abyss_flag_abi::Action::NetworkView),&legacy,sizeof(legacy)),"legacy self-owned NetworkView must still reject");
        bridgeNow+=2001;abyss_core_flags::Observe(manager.data());
        Check(!abyss_core_flags::PermitRead(manager.data(),7813)&&!reader.ReadNetwork(mode,imported),"remote view or mode lease survived expiry");
        reader.ClearNetwork();Check(!abyss_core_flags::PermitRead(manager.data(),7813),"remote clear revived saved flags");
    }
    reader.ClearNetwork(true);reader.SetLobbyAuthority(0);
    bridgeRole=1;b.Set(abyss::kDay1Flag,true);TreePut(node,0x30,reinterpret_cast<UP>(b.group));
    abyss_core_flags::Observe(manager.data());Check(reader.Update()&&reader.Get(abyss::kDay1Flag)==1&&reader.Interruptions()>=1,"native pointer relocation required a scan or used old bank");
    bridgeNow+=2501;Check(!reader.Update()&&!reader.Ready()&&reader.Get(7592)==-1&&!reader.SetLocal(true,layers),"retired native manager retained readiness/writes");
    abyss_core_flags::Observe(manager.data());Check(reader.Update(),"native manager reacquisition failed");
    TreePut(node,0x20,U32(8));Check(!reader.Update(),"wrong tree group accepted");TreePut(node,0x20,U32(7));
    TreePut(node,0,np);Check(!reader.Update(),"cyclic tree did not fail within fixed bound");TreePut(node,0,sp);
    TreePut(node,0x28,U32(1));TreePut(node,0x30,U32(1));TreePut(manager,0x28,reinterpret_cast<UP>(b.group)-125);
    Check(reader.Update()&&reader.Identity().bank==reinterpret_cast<UP>(b.group),"indexed native bank encoding rejected");
    TreePut(manager,0x1c,U32(999));Check(!reader.Update(),"wrong native divisor accepted");TreePut(manager,0x1c,U32(1000));
    TreePut(node,0x28,U32(3));Check(!reader.Update(),"unknown native bank kind accepted");
    abyss_core_flags::Revoke();abyss_core_flags::capturedManager=0;reader.Update();nativeBridgeCases=24;
}
