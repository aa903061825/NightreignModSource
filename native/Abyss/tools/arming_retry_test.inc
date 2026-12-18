#include "native_session_test.inc"
static void TestEffectRange(){
    Block actor(4096),state(4096),nodes(4096);
    actor.Put<uintptr_t>(0x190,reinterpret_cast<uintptr_t>(state.p));
    state.Put<uintptr_t>(0x10,reinterpret_cast<uintptr_t>(actor.p));
    state.Put<uintptr_t>(8,reinterpret_cast<uintptr_t>(nodes.p));
    const int ids[]={12540034,123,12540166,12540034};
    for(unsigned i=0;i<std::size(ids);++i){nodes.Put<int>(i*64+8,ids[i]);nodes.Put<uintptr_t>(i*64+0x38,i+1<std::size(ids)?reinterpret_cast<uintptr_t>(nodes.p+(i+1)*64):0);}
    const auto snapshot=std::vector<uint8_t>(nodes.p,nodes.p+nodes.size);
    auto list=nr_readonly::ReadEffectRange(reinterpret_cast<uintptr_t>(actor.p),12540034,12540166);
    Check(list.valid&&list.count==2&&list.ids[0]==12540034&&list.ids[1]==12540166,"F8 actual effect filter/duplicate handling differs");
    Check(!memcmp(snapshot.data(),nodes.p,nodes.size),"read-only F8 effect enumeration modified actor list");
    nodes.Put<uintptr_t>(3*64+0x38,reinterpret_cast<uintptr_t>(nodes.p));
    Check(!nr_readonly::ReadEffectRange(reinterpret_cast<uintptr_t>(actor.p),12540034,12540166).valid,"cyclic effect list accepted");
    state.Put<uintptr_t>(0x10,reinterpret_cast<uintptr_t>(nodes.p));
    Check(!nr_readonly::ReadEffectRange(reinterpret_cast<uintptr_t>(actor.p),12540034,12540166).valid,"foreign effect owner accepted");
}
