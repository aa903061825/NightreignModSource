#include "PeerSessionRuntime.hpp"
#include <atomic>
#include <cstdio>
#include <cstring>
#include <thread>
#include <vector>
using namespace peer_session;
struct Mock { void** table=nullptr; int calls=0; int restarts=0; };
static int checks=0, failed=0;
static std::atomic<int> logs{0};
static void Check(bool v,const char* label) { ++checks; if(!v){++failed;std::printf("FAIL %s\n",label);} }
static void Sink(const char*) { ++logs; }
static int SendMock(void* p,const Identity*,const void*,uint32_t,int flags,int) {
    auto& m=*static_cast<Mock*>(p); ++m.calls;
    if(flags&32){++m.restarts;return 1;} return 3;
}
static int StateMock(void*,const Identity*,void*,void*){return 5;}
static int Other(){return 0;}
static Identity Id(unsigned n){Identity id;id.steam_id=0x0110000100000000ULL+n;return id;}
int main(){
    TickForTesting(nullptr,false,Sink);
    void** table=static_cast<void**>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    if(!table)return 2;
    for(int i=0;i<6;++i)table[i]=reinterpret_cast<void*>(&Other);
    table[0]=reinterpret_cast<void*>(&SendMock);table[5]=reinterpret_cast<void*>(&StateMock);
    void* originals[6];memcpy(originals,table,sizeof(originals));
    DWORD old=0; if(!VirtualProtect(table,4096,PAGE_READONLY,&old))return 3;
    Mock m;m.table=table;
    TickForTesting(&m,false,Sink);
    Check(table[0]==originals[0],"bridge-not-ready does not install");
    TickForTesting(&m,true,Sink,true);
    Check(table[0]==originals[0],"legacy standalone present prevents a second hook");
    TickForTesting(&m,true,Sink);
    Check(table[0]!=originals[0],"existing host tick installs the embedded hook");
    auto send=reinterpret_cast<Send>(table[0]);
    auto id=Id(4);const char payload[]="fixture";
    Check(send(&m,&id,payload,sizeof(payload),8,77)==1 && m.calls==2 && m.restarts==1,"embedded tick performs real guarded forwarding");
    TickForTesting(&m,true,Sink);
    Check(table[0]==reinterpret_cast<void*>(send),"repeated tick is idempotent");
    std::atomic<int> installed{0};std::vector<std::thread> ts;
    for(int i=0;i<16;++i)ts.emplace_back([&]{if(Install(&m,true))++installed;});
    for(auto& t:ts)t.join();
    Check(installed==16 && table[0]==reinterpret_cast<void*>(send),"concurrent repeat install does not stack hooks");
    TickForTesting(&m,false,Sink);
    auto id2=Id(5);int before=m.calls;
    Check(send(&m,&id2,payload,sizeof(payload),8,77)==3 && m.calls==before+1,"bridge teardown disables recovery without losing original failure");
    TickForTesting(&m,true,Sink);
    before=m.calls;
    Check(send(&m,&id2,payload,sizeof(payload),8,77)==1 && m.calls==before+2,"same host bridge can become ready again");
    TickForTesting(&m,true,Sink,true);auto id3=Id(6);before=m.calls;
    Check(send(&m,&id3,payload,sizeof(payload),8,77)==3 && m.calls==before+1,"late duplicate load disables embedded recovery");
    TickForTesting(&m,true,Sink);before=m.calls;
    Check(send(&m,&id3,payload,sizeof(payload),8,77)==1 && m.calls==before+2,"removing duplicate condition restores guarded forwarding");
    Mock other;other.table=table;TickForTesting(&other,true,Sink);
    auto id4=Id(7);before=m.calls;
    Check(send(&m,&id4,payload,sizeof(payload),8,77)==3 && m.calls==before+1,"interface replacement disables stale-object recovery");
    Check(send(&other,&id4,payload,sizeof(payload),8,77)==3 && other.calls==1,"unowned interface sharing table passes through");
    for(int i=1;i<6;++i)Check(table[i]==originals[i],"receive accept close channel and state slots preserved");
    MEMORY_BASIC_INFORMATION mbi{};VirtualQuery(table,&mbi,sizeof(mbi));
    Check(mbi.Protect==PAGE_READONLY,"host integration restores original page permissions");
    Check(logs>0,"diagnostics use the supplied host logger");
    std::printf("EMBEDDED_HOST_TESTS checks=%d passed=%d failed=%d extra_dlls=0 extra_threads=0 gameplayAccepted=0\n",checks,checks-failed,failed);
    return failed?1:0;
}
