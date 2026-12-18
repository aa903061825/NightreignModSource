// Offline verification of the author beacon reader and the phase-1 reserved protocol.
// Only this process's VirtualAlloc fixtures are read or written. No game is started.
#include <windows.h>
#include <intrin.h>
#include <atomic>
#include <array>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <thread>
#include <vector>
#include "event_flags.h"

static int checks=0,layouts=0,packets=0;
static void Check(bool ok,const char* message){++checks;if(!ok)throw std::runtime_error(message);}
struct Block {
    uint8_t* allocation=nullptr;
    uint8_t* group=nullptr;
    int shift=0;bool msb=true;
    explicit Block(int alignment=0,bool big=true):shift(alignment),msb(big){
        allocation=(uint8_t*)VirtualAlloc(nullptr,4096,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
        if(!allocation)throw std::runtime_error("VirtualAlloc failed");
        memset(allocation,0xA6,4096);group=allocation+128;
        for(int f=7000;f<=7999;++f)Set(f,false);
    }
    ~Block(){if(allocation)VirtualFree(allocation,0,MEM_RELEASE);}
    Block(const Block&)=delete;Block& operator=(const Block&)=delete;
    int Position(int flag)const{return shift+flag-7000;}
    uint8_t Mask(int flag)const{int bit=Position(flag)&7;return msb?uint8_t(0x80>>bit):uint8_t(1<<bit);}
    void Set(int flag,bool on){
        int p=Position(flag);auto* at=(volatile char*)(group+p/8);uint8_t mask=Mask(flag);char old=*at;
        for(;;){char value=char(on?uint8_t(old)|mask:uint8_t(old)&uint8_t(~mask));char found=_InterlockedCompareExchange8(at,value,old);if(found==old)break;old=found;}
    }
    int Get(int flag)const{return (group[Position(flag)/8]&Mask(flag))?1:0;}
    void Beacon(int phase){for(int i=0;i<abyss::kBeaconCount;++i)Set(abyss::kBeaconFirst+i,((abyss::kBeaconPattern>>(abyss::kBeaconCount-1-i))&1)!=(phase!=0));}
    std::span<uint8_t> Span(){return {group,size_t((shift+1000+7)/8)};}
    std::vector<uint8_t> Bytes()const{return {allocation,allocation+4096};}
    bool OnlyLocalChanged(const std::vector<uint8_t>& before)const{
        std::array<uint8_t,4096> owned{};
        for(int i=0;i<abyss::kProtocolPayloadBits;++i){int flag=abyss::LocalFlag(i);owned[128+Position(flag)/8]|=Mask(flag);}
        for(size_t i=0;i<owned.size();++i)if(((before[i]^allocation[i])&~owned[i])!=0)return false;
        return true;
    }
    void Mirror(){
        Set(abyss::kVersionFlag,false);
        for(int i=0;i<abyss::kProtocolPayloadBits;++i)Set(abyss::NetworkFlag(i),Get(abyss::LocalFlag(i))!=0);
        Set(abyss::kVersionFlag,true);
    }
};

static void Layout(int shift,bool msb){
    Block b(shift,msb);b.Beacon(0);b.Set(abyss::kHostFlag,true);
    FlagReader r;
    Check(r.AttachForTest(b.Span(),shift,msb),"valid whole-group layout rejected");
    for(int invalid:{-1,0,6999,8000,2147483647})Check(r.Get(invalid)==-1,"out-of-group read accepted");
    Check(abyss::LocalFlag(-1)==-1&&abyss::LocalFlag(157)==-1&&abyss::NetworkFlag(157)==-1,"allocation bounds not enforced");
    for(int n:{-10,-3,0,1,3,5,49,50,63,64,65,99,100})for(bool enabled:{false,true}){
        abyss::Layers layers{},out{};for(size_t i=0;i<abyss::kOptionCount;++i)layers[i]=int8_t(std::clamp(n,abyss::MinLayer(i),abyss::MaxLayer(i)));bool mode=!enabled;
        auto before=b.Bytes();Check(r.SetLocal(enabled,layers),"host local packet write rejected");
        Check(b.OnlyLocalChanged(before),"local write changed N, beacon, future tail, or adjacent bits");
        auto packet=abyss::EncodeLayers(enabled,layers);
        for(int bit=0;bit<abyss::kProtocolPayloadBits;++bit)Check(b.Get(abyss::LocalFlag(bit))==packet[bit],"local bit encoding mismatch");
        Check(r.ReadLocal(mode,out)&&mode==enabled&&out==layers,"L signed-layer readback mismatch");
        b.Set(abyss::kVersionFlag,false);Check(!r.ReadNetwork(mode,out),"unpublished network packet accepted");
        b.Mirror();Check(r.ReadNetwork(mode,out)&&mode==enabled&&out==layers,"network packet roundtrip mismatch");
        b.Set(abyss::kHostFlag,false);b.Set(abyss::kSoloFlag,false);before=b.Bytes();
        Check(!r.SetLocal(!enabled,layers)&&before==b.Bytes(),"client was allowed to write local or network flags");
        b.Set(abyss::kSoloFlag,true);Check(r.SetLocal(enabled,layers),"solo was not allowed to write local flags");
        b.Set(abyss::kSoloFlag,false);b.Set(abyss::kHostFlag,true);++packets;
    }
    {   // 夜王连战 rides the top bit of 红皮敌人数量's field: L 7194 / N 7855, the boss-map events read L 7194
        abyss::Layers chain{},out{};chain[18]=1;bool mode=false;
        Check(abyss::kSwitchBits[0].bit==42&&abyss::LocalFlag(42)==7194&&abyss::NetworkFlag(42)==7855,"chain switch flag moved");
        Check(r.SetLocal(true,chain)&&b.Get(7194)==1&&b.Get(abyss::LocalFlag(37))==0&&r.ReadLocal(mode,out)&&out==chain&&out[6]==0,"chain switch roundtrip");
        chain[6]=3;Check(r.SetLocal(true,chain)&&r.ReadLocal(mode,out)&&out[6]==3&&out[18]==1,"chain switch beside 3 red layers");
        chain[18]=0;Check(r.SetLocal(true,chain)&&b.Get(7194)==0&&r.ReadLocal(mode,out)&&out[6]==3&&out[18]==0,"red layers without chain switch");
        b.Mirror();Check(r.ReadNetwork(mode,out)&&out==chain,"network packet without chain switch");
    }
    constexpr size_t badIndex=abyss::kFieldOptionCount-1;abyss::Layers bad{};bad[badIndex]=int8_t(abyss::MaxLayer(badIndex)+1);auto before=b.Bytes();
    Check(!r.SetLocal(true,bad)&&before==b.Bytes(),"out-of-range outgoing option accepted");
    for(int bit=0;bit<6;++bit)b.Set(abyss::LocalFlag(1+int(badIndex)*6+bit),true);
    bool localMode=false;abyss::Layers localOutput{};
    Check(!r.ReadLocal(localMode,localOutput),"out-of-range local readback accepted");
    for(int bit=0;bit<6;++bit)b.Set(abyss::NetworkFlag(1+int(badIndex)*6+bit),true);
    bool mode=false;abyss::Layers output{};Check(!r.ReadNetwork(mode,output),"out-of-range incoming option accepted");
    DWORD old=0;Check(VirtualProtect(b.allocation,4096,PAGE_READONLY,&old)!=0,"readonly fixture setup failed");
    abyss::Layers zero{};Check(!r.SetLocal(true,zero),"read-only allocation was written");
    DWORD ignored=0;VirtualProtect(b.allocation,4096,old,&ignored);
    FlagReader invalid;
    Check(!invalid.AttachForTest({b.group,124},shift,msb),"truncated whole-group allocation accepted");
    Check(!invalid.AttachForTest(b.Span(),8,msb),"invalid alignment accepted");
    b.Beacon(1);Check(r.Get(abyss::kHostFlag)==1,"complement beacon phase not accepted");
    VirtualFree(b.allocation,0,MEM_RELEASE);b.allocation=nullptr;b.group=nullptr;
    Check(r.Get(abyss::kHostFlag)==-1&&!r.SetLocal(true,zero)&&!r.ReadLocal(localMode,localOutput),"retired memory was accepted");
    ++layouts;
}

#include "native_flag_bridge_test.inc"

int main(){
    try{
        for(int shift=0;shift<8;++shift)for(bool msb:{false,true})Layout(shift,msb);
        Relocation();
        printf("{\"status\":\"PASS\",\"layouts\":%d,\"packets\":%d,\"checks\":%d,\"optionalDefaultOff\":true,\"nativeLookup\":true,\"heapScan\":false,\"maximumBankBytes\":125,\"relocation\":true,\"hostSoloOnlyWrites\":true,\"neighborAndFuturePreservation\":true,\"wholeGroupBounds\":true,\"readOnlyAndRetiredRefusal\":true,\"gameLaunched\":false}\n",layouts,packets,checks);
        return 0;
    }catch(const std::exception& e){fprintf(stderr,"FLAG_TEST_FAIL: %s\n",e.what());return 1;}
}
