// Exercise the production adapter against owned memory and native endpoints.
// No game process, network, DLL initialization or real inventory is used.
#include "WeaponDropRepair.cpp"
#include <cstdlib>
namespace fixture {
std::array<uint8_t,0x600> manager{};
std::array<uint8_t,0x17500> world{};
std::array<uint8_t,0x100> player{},selected{},other{},ground{};
std::array<uint8_t,0x200> queue{};
bool selectedLive{},otherLive{};unsigned checks{},spawnCalls{},applyCalls{},removeCalls{},forwardCalls{};int mode{};
template<class T>void Put(Ptr at,T value){std::memcpy(reinterpret_cast<void*>(at),&value,sizeof(value));}
template<size_t N>Ptr P(std::array<uint8_t,N>& data){return reinterpret_cast<Ptr>(data.data());}
void Check(bool ok,const char* name){++checks;if(!ok){std::fprintf(stderr,"DROP_RUNTIME_FAIL %s\n",name);std::exit(1);}}
Ptr __fastcall Find(Ptr m,U32 id){if(m!=P(manager))return 0;if(id==Read<U32>(P(selected)+0x78)&&selectedLive)return P(selected);if(id==Read<U32>(P(other)+0x78)&&otherLive)return P(other);return 0;}
void __fastcall Spawn(Ptr m,Ptr data,uint8_t variant,int16_t flags){
 ++spawnCalls;Check(m==P(manager)&&data==P(selected)+0x20&&variant==1&&flags==0,"native producer receives selected payload exactly once");
 if(mode==0)return;
 Put(m+0x1c,U32(1));
 if(mode==1){std::memcpy(ground.data()+0x20,reinterpret_cast<void*>(data),0x58);Put(P(ground)+0x78,U32(0x211));Put(m+0x38,P(ground));}
 if(mode==2||mode==3){std::memcpy(queue.data(),reinterpret_cast<void*>(data),0x58);Put(P(queue)+0x58,U32(0x11));if(mode==3)Put(P(queue)+8,U32(1));Put(m+0x90,P(queue));Put(m+0x98,P(queue)+0xc8);}
}
void __fastcall Apply(Ptr m,Ptr node){++applyCalls;Check(m==P(manager)&&node==P(selected),"native selected choice cleanup endpoint");otherLive=false;}
void __fastcall Remove(Ptr m,U32 id){++removeCalls;Check(m==P(manager),"native removal uses original manager");if(id==Read<U32>(P(selected)+0x78))selectedLive=false;if(id==Read<U32>(P(other)+0x78))otherLive=false;}
void __fastcall Forward(void*,U32){++forwardCalls;}
void Code(Ptr rva,void* destination){const uint8_t op[]={0xff,0x25,0,0,0,0};std::memcpy(reinterpret_cast<void*>(game+rva),op,6);std::memcpy(reinterpret_cast<void*>(game+rva+6),&destination,8);}
void Reset(int route){
 manager={};world={};player={};selected={};other={};ground={};queue={};state={};selectedLive=otherLive=true;spawnCalls=applyCalls=removeCalls=forwardCalls=0;mode=route;
 Put(game+0x3c10b68,P(manager));Put(game+0x3c0f0a8,P(world));Put(P(world)+0x174e8,P(player));Put(P(player)+8,Ptr(0xabcdef));
 Put(P(selected)+0x78,U32(0x102));Put(P(other)+0x78,U32(0x122));Put(P(selected)+0x10,P(other));Put(P(other)+0x18,P(selected));
 for(auto* n:{&selected,&other}){Put(P(*n)+0x80,Ptr(0xabcdef));Put(P(*n)+0xca,U16(0x5843));Put(P(*n)+0xd8,U32(67000001));Put(P(*n)+0x20,uint8_t(1));Put(P(*n)+0x28,U32(6670002));Put(P(*n)+0x70,U16(1));}
 Put(P(manager)+0x58,P(selected));forwardRequest=&Forward;
}
}
int main(){using namespace fixture;
 game=reinterpret_cast<Ptr>(VirtualAlloc(nullptr,0x3c12000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));Check(game!=0,"owned native fixture image");
 Code(0x582680,reinterpret_cast<void*>(&Find));Code(0x574b50,reinterpret_cast<void*>(&Spawn));Code(0x57cf30,reinterpret_cast<void*>(&Apply));Code(0x580f70,reinterpret_cast<void*>(&Remove));FlushInstructionCache(GetCurrentProcess(),reinterpret_cast<void*>(game),0x590000);
 for(int route:{1,2}){Reset(route);RequestHook(manager.data(),0x102);Check(spawnCalls==1&&applyCalls==1&&removeCalls==1&&!selectedLive&&!otherLive,"actual adapter confirms producer then removes sphere");Check(forwardCalls==0,"private conversion is not also forwarded");RequestHook(manager.data(),0x102);Check(spawnCalls==1,"old click never produces another weapon");}
 Reset(0);RequestHook(manager.data(),0x102);Check(spawnCalls==1&&applyCalls==0&&removeCalls==0&&selectedLive&&otherLive,"native early return retains both choices");mode=1;RequestHook(manager.data(),0x102);Check(!selectedLive&&spawnCalls==2,"real subsequent retry after rejected producer succeeds");
 Reset(3);RequestHook(manager.data(),0x102);RequestHook(manager.data(),0x122);Check(spawnCalls==1&&applyCalls==0&&selectedLive&&otherLive,"unmatched native queue cannot consume or duplicate");
 Reset(1);Put(P(selected)+0xca,U16(0x58c3));Put(P(selected)+0x78,U32(0x112));RequestHook(manager.data(),0x112);Check(forwardCalls==1&&spawnCalls==0,"owned AND networked rewards forward unchanged");
 for(int route:{1,2})for(bool network:{false,true}){
  Reset(route);const U32 id=network?6706:6690;
  Put(P(selected)+0x78,id);Put(P(other)+0x78,id+32);Put(P(selected)+0xca,U16(0x0859));Put(P(other)+0xca,U16(0x0859));
  RequestHook(manager.data(),id);Check(spawnCalls==1&&applyCalls==1&&!selectedLive&&!otherLive&&forwardCalls==0,"owner-zero sample uses confirmed producer and consumes once");
  RequestHook(manager.data(),id);Check(spawnCalls==1,"owner-zero repeat cannot duplicate");
 }
 VirtualFree(reinterpret_cast<void*>(game),0,MEM_RELEASE);std::printf("DROP_RUNTIME_PASS checks=%u production_request_and_memory_adapter=1 NOT_GAMEPLAY\n",checks);
}
