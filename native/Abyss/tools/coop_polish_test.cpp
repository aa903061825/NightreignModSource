// Executes production presentation/descriptor code and isolated native factory bytes.
// No game process, Steam callbacks, imports, TLS, game entrypoint or saves.
#include "abyss_native_rank.h"
#include "native_image_fixture.h"
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
using namespace abyss_native_rank;
static int checks=0;
static void Check(bool ok,const char* message){++checks;if(!ok)throw std::runtime_error(message);}
static void* FakeFactory(void* out,unsigned level){
    Descriptor d{};for(unsigned i=0;i<56;++i)d.bytes[i]=static_cast<unsigned char>(i+31);
    d.bytes[56]=3;unsigned id=40202+level;std::memcpy(d.bytes.data()+60,&id,4);std::memcpy(out,&d,64);return out;
}
static void Policies(){
    for(unsigned role=0;role<2;++role){
        abyss_presentation::Runtime p;
        for(unsigned round=1;round<=3;++round){
            const unsigned token=round*100+17;const std::uint64_t now=round*10000;
            p.Refresh(token,int(round),true,true,now);
            Check(!p.Consume(now).token,"lobby acknowledgement must not show veil");
            Check(p.NativeAccepted(token,round,now+100),"native receipt recorded");
            Check(!p.Consume(now+101).token,"early native receipt cannot show veil");
            Check(!p.NativeCarry(token+1,round,now+200),"wrong token carry");
            Check(p.NativeCarry(token,round,now+200),"authenticated original carry commits veil");
            Check(!p.NativeCarry(token,round,now+201),"duplicate carry");
            p.Refresh(0,0,true,false,now+300);
            Check(!p.Consume(now+301).token,"loading cannot show veil");
            p.Refresh(token,int(round),true,true,now+12000);
            const auto d=p.Consume(now+12016);
            Check(d.token==token&&d.serial==round&&d.at==now+200,"carry survives loading to first drawable frame");
            Check(!p.Consume(now+117).token,"single consumption");
            Check(!p.NativeAccepted(token,round,now+12020),"native reinit cannot replay");
            p.Revoke();Check(!p.Read(now+201).token,"hub resets display");
            p.Refresh(token,int(round),true,true,now+250);
            Check(!p.NativeAccepted(token,round,now+12030),"same token cannot replay after revoke");
            p.Revoke();
        }
    }
    abyss_presentation::Runtime p;
    p.Refresh(777,8,false,true,1000);
    Check(p.Read(1000).level==8,"solo numeral");
    Check(p.NativeAccepted(777,1,1001)&&!p.Consume(1002).token,"solo also waits for original carry");
    p.Refresh(778,0,true,true,2000);Check(p.NativeAccepted(778,1,2001),"new token");
    // A party ready check plus HeroSelect can last minutes; the token, not age, ties the carry.
    Check(p.NativeCarry(778,1,62002)&&!p.Consume(62003).token,"long party wait carry commits, stale view shows nothing");
    p.Refresh(778,0,true,true,62004);Check(p.Consume(62005).token==778,"party veil on arrival");
    p.Refresh(781,2,true,true,70000);Check(p.NativeCarry(781,5,70001)&&p.Consume(70002).token==781,"follower carry needs no accepted callback");
    Check(!p.NativeCarry(781,5,70003)&&!p.NativeAccepted(781,5,70004),"played token cannot replay");
    p.Refresh(779,0,true,true,25000);Check(p.NativeAccepted(779,1,25001),"abort queued setup");
    p.Revoke();Check(!p.Consume(25002).token,"abort clears queued veil");
    p.Refresh(780,1,true,true,6000);Check(!p.Read(21001).token,"heartbeat expiry");
    Check(!p.Read(5999).token,"clock rollback");
    for(int lv:{-2,-1,0,1,8,11,12,99,100}){
        p.Refresh(900,lv,true,true,1000);
        Check(bool(p.Read(1000).token)==(lv>=0&&lv<=99),"0..99 display range");
    }
    p.Refresh(901,4,true,false,1000);Check(!p.Read(1000).token,"revoked authority");
    // Multiple native callbacks may race; one authenticated event is published.
    p.Refresh(902,4,true,true,1000);std::atomic<int> winners=0;
    std::vector<std::thread> threads;
    for(int i=0;i<12;++i)threads.emplace_back([&]{if(p.NativeAccepted(902,42,1001))++winners;});
    for(auto& t:threads)t.join();Check(winners==1,"concurrent publication is exactly once");
    Check(p.NativeCarry(902,42,1010)&&p.Consume(1017).token==902,"concurrent committed delivery");
}
static void DescriptorPolicy(){
    abyss_presentation::Runtime p;Runtime r;r.original=FakeFactory;r.image=0x180000000ull;r.enabled=true;r.presentation=&p;
    for(int level=0;level<=13;++level){
        p.Refresh(70+level,level,level%2,true,1000);
        Descriptor native{},out{};FakeFactory(&native,5);
        const unsigned emblem=abyss_native_rank::kFirstEmblem+unsigned(std::min(level,11));
        Check(r.From(&out,5,r.image+abyss_rank_contract::heroCaller,1001)==&out,"output ownership");
        Check(ImageId(out)==emblem,"difficulty emblem maps 0..11, higher levels keep the Lv11 emblem");
        Check(std::memcmp(out.bytes.data(),native.bytes.data(),60)==0,"all descriptor metadata retained");
        for(unsigned caller:{0x8ED50Bu,0x9075B4u,0xA6A145u,0xA6A164u,0xA6F9EBu}){
            r.From(&out,5,r.image+caller,1001);
            Check(ImageId(out)==emblem,"map badge and other in-game emblem callers follow the 永夜 level");
        }
        r.From(&out,5,0x7ff600000000ull,1001);
        Check(out.bytes==native.bytes,"callers outside the game image untouched");
        r.From(&out,4,r.image+abyss_rank_contract::heroCaller,1001);
        Check(ImageId(out)==40206,"non-depth5 native context is preserved");
        r.From(&out,5,r.image+abyss_rank_contract::heroCaller,17001);
        Check(out.bytes==native.bytes,"stale session preserves original native badge");
        p.Revoke();r.From(&out,5,r.image+abyss_rank_contract::heroCaller,1002);
        Check(out.bytes==native.bytes,"ordinary mode preserves original bytes");
    }
}
static void NativeFactory(const std::wstring& path){
    abyss_fixture::Image im(path,true,0x190000000ull);Check(im.relocationCount>0,"ASLR fixture relocations");
    auto& r=abyss_native_rank::runtime;
    Check(!r.Install(im.base(),path,false,nullptr),"missing numeral asset opt-in rejects");
    unsigned char saved=im.bytes[abyss_rank_contract::factoryRva],bad=0xcc;
    im.Write(abyss_rank_contract::factoryRva,&bad,1);
    Check(!r.Install(im.base(),path,true,nullptr),"foreign image-factory patch rejected");
    im.Write(abyss_rank_contract::factoryRva,&saved,1);
    std::array<unsigned char,32> setter{};std::memcpy(setter.data(),im.bytes+0x5e79f0,setter.size());
    Check(r.Install(im.base(),path,true,nullptr),"actual native factory trampoline installed");
    Descriptor out{};r.original(&out,5);Check(ImageId(out)==40207,"native original factory produces tier5");
    // Fixture-only caller uses the exact production return address. It is not
    // a synthetic input, native departure, or an execution of HeroSelect.
    std::array<unsigned char,14> stub{0x48,0x83,0xec,0x28,0xe8,0,0,0,0,0x48,0x83,0xc4,0x28,0xc3};
    const std::int32_t displacement=static_cast<std::int32_t>(abyss_rank_contract::factoryRva-abyss_rank_contract::heroCaller);
    std::memcpy(stub.data()+5,&displacement,4);im.Write(0x9D6A76,stub.data(),stub.size());
    auto call=reinterpret_cast<Factory>(im.base()+0x9D6A76);
    abyss_presentation::Runtime p;r.presentation=&p;
    for(int level=0;level<=8;++level){
        p.Refresh(1010+level,level,true,true,GetTickCount64());
        Check(call(&out,5)==&out,"native scoped output pointer");
        Check(ImageId(out)==abyss_native_rank::kFirstEmblem+unsigned(level),"real hook scoped native image id");
        auto unscoped=reinterpret_cast<Factory>(im.base()+abyss_rank_contract::factoryRva);
        unscoped(&out,5);Check(ImageId(out)==40207,"unscoped real hook returns original tier5");
    }
    p.Revoke();call(&out,5);Check(ImageId(out)==40207,"real native ordinary badge restored");
    Check(std::memcmp(setter.data(),im.bytes+0x5e79f0,setter.size())==0,"Core-owned setter untouched");
    Check(MH_DisableHook(reinterpret_cast<void*>(im.base()+abyss_rank_contract::factoryRva))==MH_OK,"disable fixture hook");
    Check(MH_RemoveHook(reinterpret_cast<void*>(im.base()+abyss_rank_contract::factoryRva))==MH_OK,"remove fixture hook");
    r.enabled=false;r.presentation=&abyss_presentation::runtime;
}
int wmain(int argc,wchar_t** argv){
    try{
        Check(argc==2,"usage: AbyssCoopPolishTests <pinned-game-exe>");
        Check(MH_Initialize()==MH_OK,"MinHook fixture init");
        Policies();DescriptorPolicy();NativeFactory(argv[1]);
        Check(MH_Uninitialize()==MH_OK,"fixture shutdown");
        std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"readyOnlyVeil\":true,\"hostClientThreeRounds\":true,\"levelEmblems0to11AllCallers\":true,\"nativeFactoryTrampoline\":true,\"ASLR\":true,\"nativeDepth\":5,\"coreSetterPreserved\":true,\"gameLaunched\":false,\"gameplayVerified\":false}\n";
        return 0;
    }catch(const std::exception& e){std::cerr<<"FAIL after "<<checks<<": "<<e.what()<<'\n';return 1;}
}
