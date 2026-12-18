#include "PeerSessionRuntime.hpp"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>
using namespace peer_session;
static int checks=0,failed=0;
static void Check(bool ok,const char* label) {
    ++checks; if(!ok) {++failed;std::printf("FAIL %s\n",label);}
}
static Identity Id(unsigned n) { Identity id{};id.steam_id=0x0110000100000000ULL+n;return id; }
struct Mock {
    void** vtable=nullptr;
    int result=3, retry_result=1, connection_state=5, second_state=5;
    int calls=0,state_calls=0,accepted=0;
    int flags_seen[8]{},channels_seen[8]{};
    uint32_t sizes[8]{};
    const void* buffers[8]{};
    uint64_t targets[8]{};
};
static int SendMock(void* self,const Identity* id,const void* data,uint32_t bytes,int flags,int channel) {
    auto& m=*static_cast<Mock*>(self);const int n=m.calls++;
    if(n<8) {m.flags_seen[n]=flags;m.channels_seen[n]=channel;m.sizes[n]=bytes;m.buffers[n]=data;m.targets[n]=id?id->steam_id:0;}
    const int result=(flags&32)?m.retry_result:m.result;
    if(result==1)++m.accepted;
    return result;
}
static int StateMock(void* self,const Identity*,void* info,void* status) {
    auto& m=*static_cast<Mock*>(self);
    Check(info==nullptr && status==nullptr,"state call does not assume SDK info struct layout");
    return m.state_calls++==0?m.connection_state:m.second_state;
}
static bool OtherMock(void*,const Identity*) {return true;}
static Outcome Run(Policy& p,Mock& m,const Identity* id,int flags=8,int channel=77,uint64_t time=10000,bool enabled=true) {
    static const unsigned char payload[]={0x94,0x17,0x22};
    return Forward(p,SendMock,StateMock,&m,id,payload,sizeof(payload),flags,channel,time,enabled);
}
static void UnitTests() {
    {
        Policy p;Mock m;auto id=Id(4);auto o=Run(p,m,&id);
        Check(o.retried && o.first==3 && o.final_result==1,"locally broken reliable session retries once");
        Check(m.calls==2 && m.accepted==1,"first rejected packet was not queued twice");
        Check(m.flags_seen[0]==8 && m.flags_seen[1]==40,"SDK restart bit 32 preserves reliable bit 8");
        Check(m.buffers[0]==m.buffers[1] && m.sizes[0]==m.sizes[1] && m.targets[0]==m.targets[1] && m.channels_seen[0]==m.channels_seen[1],"retry forwards exact buffer size identity and channel");
    }
    for(int result: {1,2,8,15,16,25,84}) {
        Policy p;Mock m;m.result=result;auto id=Id(3);auto o=Run(p,m,&id);
        Check(!o.retried && m.calls==1 && m.state_calls==0 && o.final_result==result,"all other provider results pass through unmodified");
    }
    for(int state: {-3,0,1,2,3,4,6,99}) {
        Policy p;Mock m;m.connection_state=state;m.second_state=state;auto id=Id(4);auto o=Run(p,m,&id);
        Check(!o.retried && m.calls==1 && o.final_result==3,"none connecting connected remote-close and unknown states not restarted");
    }
    for(int state: {0,1,2,3,4}) {
        Policy p;Mock m;m.second_state=state;auto id=Id(4);auto o=Run(p,m,&id);
        Check(!o.retried && m.calls==1,"state changed before retry preserves close or new connection");
    }
    for(int result: {2,3,8,15,25}) {
        Policy p;Mock m;m.retry_result=result;auto id=Id(4);auto o=Run(p,m,&id);
        Check(o.retried && m.calls==2 && o.final_result==result,"failed retry returns actual failure not fake success");
    }
    for(int flags: {0,1,4,8,9,64}) {
        Policy p;Mock m;auto id=Id(4);auto o=Run(p,m,&id,flags,0);
        Check(o.retried && m.flags_seen[1]==(flags|32),"unreliable or reliable flags preserved except explicit restart");
    }
    for(int flags: {-1,32,40}) {
        Policy p;Mock m;auto id=Id(4);auto o=Run(p,m,&id,flags);
        Check(!o.retried && m.calls==1,"invalid or already-restarting sends are not retried");
    }
    {
        Policy p;Mock m;auto id=Id(4);auto o=Run(p,m,&id,8,-1);
        Check(!o.retried,"invalid channel refused");
    }
    for(int variant=0;variant<5;++variant) {
        Policy p;Mock m;auto id=Id(4);
        if(variant==0)id.type=0;
        if(variant==1)id.size=136;
        if(variant==2)id.steam_id=0;
        if(variant==3)id.steam_id=0x0170000100000004ULL;
        auto o=Run(p,m,variant==4?nullptr:&id);
        Check(!o.retried && m.calls==1,"invalid identity is never synthesized or accepted by patch");
    }
    {
        Policy p;Mock m;auto id=Id(4);auto o=Run(p,m,&id,8,77,10000,false);
        Check(!o.retried && o.final_result==3 && m.state_calls==0,"observe-only mode is exact pass-through");
    }
    {
        Policy p;auto id=Id(4);
        Check(p.Reserve(id,3,5,8,0,0),"first failure at time zero allowed");
        Check(!p.Reserve(id,3,5,8,77,1),"channels share same peer cooldown");
        Check(!p.Reserve(id,3,5,8,77,4999),"cooldown lower bound");
        Check(p.Reserve(id,3,5,8,77,5000),"cooldown boundary");
        Check(!p.Reserve(id,3,5,8,77,4999),"clock reversal does not bypass cooldown");
        for(unsigned attempt=2;attempt<12;++attempt)Check(p.Reserve(id,3,5,8,0,attempt*5000),"bounded subsequent attempts");
        Check(!p.Reserve(id,3,5,8,0,60000),"circuit stops after twelve failures");
    }
    {
        Policy p;for(unsigned i=1;i<=32;++i)Check(p.Reserve(Id(i),3,5,8,0,1),"fixed peer table safe capacity");
        Check(!p.Reserve(Id(33),3,5,8,0,1),"table saturation fails closed, no eviction cooldown bypass");
    }
    for(unsigned count:{4U,6U}) {
        for(unsigned local=1;local<=count;++local) {
            Policy p;
            for(unsigned remote=1;remote<=count;++remote) {
                if(local==remote)continue;
                Mock m;const bool broken=(local==1&&remote==4)||(local==4&&remote==1);
                m.result=broken?3:1;
                auto id=Id(remote);auto o=Run(p,m,&id,8,0);
                Check(o.retried==broken && o.final_result==1 && m.calls==(broken?2:1),"four/six peer matrix only 1-4 edge affected");
            }
        }
    }
    {
        Policy p;std::atomic<int> granted{0};std::vector<std::thread> ts;
        for(int i=0;i<64;++i)ts.emplace_back([&]{if(p.Reserve(Id(4),3,5,8,0,10000))++granted;});
        for(auto& t:ts)t.join();
        Check(granted==1,"parallel calls reserve at most one retry per peer cooldown");
    }
}
static void RuntimeTests() {
    wchar_t temp[MAX_PATH]{};GetTempPathW(MAX_PATH,temp);
    wchar_t logfile[MAX_PATH]{};swprintf_s(logfile,L"%sPeerSessionFixture-%lu.log",temp,GetCurrentProcessId());
    SetLogSink([](const char* text) { std::printf("HOST_LOG %s\n", text); });
    Check(!Install(nullptr,true),"null interface rejected before memory write");
    void** table=static_cast<void**>(VirtualAlloc(nullptr,4096,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
    if(!table){Check(false,"allocate fixture vtable");return;}
    for(unsigned i=0;i<6;++i)table[i]=reinterpret_cast<void*>(&OtherMock);
    table[0]=reinterpret_cast<void*>(&SendMock);table[5]=reinterpret_cast<void*>(&StateMock);
    void* original_slots[6]{};memcpy(original_slots,table,sizeof(original_slots));
    DWORD old=0;VirtualProtect(table,4096,PAGE_READONLY,&old);
    Mock m;m.vtable=table;
    Check(Install(&m,true),"actual production hook installs through protected vtable transaction");
    MEMORY_BASIC_INFORMATION mbi{};VirtualQuery(table,&mbi,sizeof(mbi));
    Check(mbi.Protect==PAGE_READONLY,"vtable page permissions restored");
    for(unsigned i=1;i<6;++i)Check(table[i]==original_slots[i],"receive accept close close-channel and state slots untouched");
    auto fn=reinterpret_cast<Send>(table[0]);auto id=Id(4);unsigned char payload[]={0xaa,0xbb};
    Check(fn(&m,&id,payload,sizeof(payload),8,77)==1 && m.calls==2 && m.flags_seen[1]==40,"production patched vtable routes to guarded retry");
    Check(fn(&m,&id,payload,sizeof(payload),8,77)==3 && m.calls==3,"production cooldown is enforced across sends");
    SetEnabled(false);auto id2=Id(5);const int prior=m.calls;
    Check(fn(&m,&id2,payload,sizeof(payload),8,77)==3 && m.calls==prior+1,"disabled actual hook passes original failure through");
    Mock other;other.vtable=table;
    Check(fn(&other,&id2,payload,sizeof(payload),8,77)==3 && other.calls==1,"other interface object sharing table is not changed");
    Check(!Install(&other,true),"second different interface is not silently claimed installed");
    // The production DLL intentionally pins hooks for process lifetime. This
    // fixture also leaves the table intact until process exit (no unload race).
}
int main(int argc,char** argv) {
    if(argc>1 && strcmp(argv[1],"--negative-control")==0) {
        Policy p;Mock m;auto id=Id(4);auto o=Run(p,m,&id,8,0,10000,false);
        if(o.final_result!=3 || m.calls!=1 || o.retried){std::puts("NEGATIVE_CONTROL_INVALID");return 1;}
        std::puts("NEGATIVE_CONTROL_REPRODUCED broken_pair_remains_NoConnection=1 recovery_enabled=0");return 0;
    }
    UnitTests();RuntimeTests();
    std::printf("RESULT checks=%d passed=%d failed=%d simulation_only=1 multiplayer_acceptance=0\n",checks,checks-failed,failed);
    return failed?1:0;
}
