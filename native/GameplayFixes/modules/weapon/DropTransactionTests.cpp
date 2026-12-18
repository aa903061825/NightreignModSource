#include "DropTransaction.hpp"
#include <cstdio>
#include <cstdlib>
#include <vector>
using namespace weapon_drop;
struct Api {
 std::array<std::array<uint8_t,0x100>,3> nodes{};std::array<bool,3> live{};
 unsigned spawned{},applied{},removed{};SpawnResult answer=SpawnResult::Accepted;bool releaseSiblings=true,recycle=false;State* state{};Result reentry=Result::Native;
 Ptr manager(){return 0x1234;}Ptr localSource(){return 0xabcdef;}Ptr seamlessSource(){return 0xabce53;}
 template<class T>T read(Ptr p){T v{};if(p)std::memcpy(&v,reinterpret_cast<void*>(p),sizeof(v));return v;}
 template<class T>void put(unsigned i,size_t o,T v){std::memcpy(nodes[i].data()+o,&v,sizeof(v));}
 Ptr ptr(unsigned i){return reinterpret_cast<Ptr>(nodes[i].data());}
 Ptr find(Ptr m,U32 id){if(m!=manager())return 0;for(unsigned i=0;i<3;++i)if(live[i]&&read<U32>(ptr(i)+0x78)==id)return ptr(i);return 0;}
 Api(unsigned count=3){for(unsigned i=0;i<count;++i){live[i]=true;put(i,0x78,U32(0x102+32*i));put(i,0x80,localSource());put(i,0xca,U16(0x5843));put(i,0xd8,U32(67000001));put(i,0x20,uint8_t(1));put(i,0x28,U32(6670002));put(i,0x70,U16(1));put(i,0x10,i+1<count?ptr(i+1):Ptr(0));put(i,0x18,i?ptr(i-1):Ptr(0));}}
 SpawnResult spawn(Ptr m,Ptr n){++spawned;if(state)reentry=Place(*this,*state,m,read<U32>(n+0x78));return answer;}
 void apply(Ptr,Ptr selected){++applied;if(releaseSiblings)for(unsigned i=0;i<3;++i)if(ptr(i)!=selected)live[i]=false;if(recycle)for(unsigned i=0;i<3;++i)if(ptr(i)==selected)put(i,0x80,Ptr(0x9876));}
 void remove(Ptr,U32 id){++removed;for(unsigned i=0;i<3;++i)if(read<U32>(ptr(i)+0x78)==id)live[i]=false;}
};
unsigned checks{};void check(bool p,const char* m){++checks;if(!p){std::fprintf(stderr,"FAIL %s\n",m);std::exit(1);}}
int main(){
 for(unsigned count:{1u,3u})for(unsigned selected=0;selected<count;++selected){Api a(count);State s{};a.state=&s;const auto before=a.nodes;
  check(Place(a,s,a.manager(),0x102+32*selected)==Result::Placed,"private choice placed");check(a.spawned==1&&a.applied==1,"one native ground drop and native apply");check(a.reentry==Result::Blocked,"native reentry cannot duplicate");check(!a.live[0]&&!a.live[1]&&!a.live[2],"old sphere and unselected options removed");check(a.nodes==before,"no manual node flag or item writes");check(Place(a,s,a.manager(),0x102+32*selected)==Result::Native&&a.spawned==1,"repeated old handle cannot mint");
 }
 {Api a;State s{};a.answer=SpawnResult::Rejected;const auto before=a.nodes;check(Place(a,s,a.manager(),0x102)==Result::Retryable,"native rejection retryable");check(a.nodes==before&&a.applied==0&&a.removed==0&&s.used==0,"failed drop preserves full sphere");a.answer=SpawnResult::Accepted;check(Place(a,s,a.manager(),0x102)==Result::Placed,"next real attempt may succeed");}
 {Api a;State s{};a.answer=SpawnResult::Uncertain;check(Place(a,s,a.manager(),0x102)==Result::Blocked,"uncertain native result retained");check(a.removed==0&&a.applied==0,"uncertain spawn cannot consume source");check(Place(a,s,a.manager(),0x122)==Result::Blocked&&a.spawned==1,"other choice cannot duplicate pending transaction");}
 for(unsigned variant=0;variant<7;++variant){Api a;State s{};
  if(variant==0)a.put(0,0xca,U16(0x58c3)); // Native owned choice.
  if(variant==1)a.put(0,0x78,U32(0x112)); // Network-enabled choice.
  if(variant==2)a.put(0,0x80,Ptr(0x9999)); // Another owner.
  if(variant==3)a.put(0,0x28,U32(0x10000001)); // Unsupported category (protector).
  if(variant==4)a.put(1,0x18,Ptr(0)); // Broken chain.
  if(variant==5)a.put(0,0x10,a.ptr(0)); // Cycle.
  if(variant==6)a.put(0,0x20,uint8_t(2)); // Not one item.
  check(Place(a,s,a.manager(),variant==1?0x112:0x102)==Result::Native&&a.spawned==0,"unowned scope stays native");
  static const Scope why[]={Scope::NotPrivate,Scope::NodeType,Scope::ForeignSource,Scope::Category,Scope::ChainMismatch,Scope::ChainMismatch,Scope::NotSingleEntry};
  Choice c{};check(Classify(a,a.manager(),variant==1?0x112:0x102,c)==why[variant],"forward reason logged");
 }
 // Talismans and goods share the placement transaction; counts follow the category rule.
 for(auto item:{std::pair<U32,U16>{U32(0x20000fa1),U16(1)},std::pair<U32,U16>{U32(0x40002774),U16(1)},std::pair<U32,U16>{U32(0x40002774),U16(2)},std::pair<U32,U16>{U32(0x40002774),U16(999)}}){Api a;State s{};for(unsigned i=0;i<3;++i){a.put(i,0x28,item.first);a.put(i,0x70,item.second);}
  Choice c{};check(Classify(a,a.manager(),0x102,c)==Scope::Ours,"talisman/goods choice is ours");check(Place(a,s,a.manager(),0x102)==Result::Placed&&a.spawned==1,"talisman/goods placed once");check(Place(a,s,a.manager(),0x102)==Result::Native&&a.spawned==1,"placed choice gone");}
 for(auto item:{std::pair<U32,U16>{U32(0x20000fa1),U16(2)},std::pair<U32,U16>{U32(6670002),U16(2)},std::pair<U32,U16>{U32(0x40002774),U16(0)},std::pair<U32,U16>{U32(0x40002774),U16(1000)}}){Api a;State s{};a.put(0,0x28,item.first);a.put(0,0x70,item.second);
  Choice c{};check(Classify(a,a.manager(),0x102,c)==Scope::Quantity&&Place(a,s,a.manager(),0x102)==Result::Native&&a.spawned==0,"bad count stays native");}
 {Api a;State s{};a.recycle=true;check(Place(a,s,a.manager(),0x102)==Result::Placed&&a.removed==0,"recycled selected identity never removed");}
 {Api a;State s{};a.releaseSiblings=false;check(Place(a,s,a.manager(),0x122)==Result::Placed&&a.removed==3,"remaining identities cleaned with native removal");}
 std::printf("DROP_TRANSACTION_PASS checks=%u selected_world_drop=1 old_sphere=0 NOT_GAMEPLAY\n",checks);
}
