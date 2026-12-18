#pragma once
// 4+ players, chest and tower orbs (record type 3). Every recipient's share of one
// drop carries the object in +0x80, so native 57A840 (same +0x80, group bit 14,
// same folded owner) chains the choices of #2/#4/#6 and of #3/#5 into one group,
// and the host's pick handler 57D400 removes that whole group: one pick took the
// other players' orbs. This takes the type-3 call at 5806B3 (type 2 keeps its own
// hook at 5807D4) and joins exactly like 57A840, except that a node never joins
// another player's share, read from fields written before nrsc folds r:
//   variant 3: node+0xB4 (record +0x94) = r + 0x59 (native 581F33);
//   variant 4: node+0x88 (record +0x68) = K + 100r (nrsc 7D91B), so two shares
//              that fold onto one owner differ by 200 or 400.
// Anything else, or anything undecided, joins as native: a miss is the old grouping.
namespace object_choice_split {
inline constexpr U32 callRva=0x5806B3;
inline constexpr std::array<U8,5> callBytes={0xE8,0x88,0xA1,0xFF,0xFF};   // call 57A840
inline constexpr UP Relay=0xFD00,End=0xFD20;   // near page after RelicEngine's shop (..0xFC80), checked zero
inline constexpr U32 kLogLines=200;
std::atomic<U32> splits{},lines{};

inline U32 Fold(U32 r) noexcept {if(r<=3)return r;U32 m=r%3;if(!m)m=1;return (m+1)&3u;}   // nrsc 7D8DC
inline U32 Owner(UP node) noexcept {return (Read<std::uint16_t>(node+0xCA)>>7)&3u;}
inline U32 Variant(UP node) noexcept {return Read<U8>(node+0xC8);}
inline bool Object(UP node) noexcept {return (Read<U32>(node+0x78)&0xFu)==3u;}   // 6A1B50
// Real recipient of a variant-3 node; 0 when the field does not fit its owner bits.
inline U32 Recipient3(UP node) noexcept {
 const U32 r=Read<U32>(node+0xB4)-0x59u;
 return r>=1&&r<=6&&Fold(r)==Owner(node)?r:0;
}
// a and b already share +0x80 and owner bits. True only when they are provably two shares.
inline bool OtherShare(UP a,UP b) noexcept {
 if(!Object(a)||!Object(b))return false;
 const U32 v=Variant(a);if(v!=Variant(b))return false;
 if(v==3){const U32 ra=Recipient3(a),rb=Recipient3(b);return ra&&rb&&ra!=rb;}
 if(v==4){const auto d=static_cast<std::int64_t>(Read<std::uint64_t>(a+0x88)-Read<std::uint64_t>(b+0x88));
  return d==200||d==-200||d==400||d==-400;}
 return false;
}
void __fastcall GroupHook(void* manager,void* head,void* added) {
 const UP n=reinterpret_cast<UP>(added);
 if(n&&Read<U32>(n+0xD8,~0u)!=~0u)reward_eligibility::once::Attach(n);
 const auto flags=Read<std::uint16_t>(n+0xCA);
 const U32 owner=(flags>>7)&3u,variant=Variant(n);
 const UP src=Read<UP>(n+0x80);
 if(!head||!n||!Object(n)||(variant!=3&&variant!=4)||static_cast<U32>(src)==0xFFFFFFFFu||!(flags&0x4000u)||!owner){
  Fn<NativeGroupFn>(private_group_abi::functionRva)(manager,head,added);return;
 }
 *reinterpret_cast<UP*>(n+0x18)=0;*reinterpret_cast<UP*>(n+0x10)=0;
 U32 skipped=0;UP joined=0;
 for(UP c=reinterpret_cast<UP>(head);c;c=*reinterpret_cast<UP*>(c)){
  if(c==n||*reinterpret_cast<UP*>(c+0x80)!=src)continue;
  const auto f=*reinterpret_cast<std::uint16_t*>(c+0xCA);
  if(!(f&0x4000u)||((f>>7)&3u)!=owner)continue;
  if(OtherShare(n,c)){++skipped;continue;}
  UP tail=c;while(const UP next=*reinterpret_cast<UP*>(tail+0x10))tail=next;
  *reinterpret_cast<UP*>(tail+0x10)=n;*reinterpret_cast<UP*>(n+0x18)=tail;joined=c;
  break;
 }
 if(!skipped)return;
 const U32 total=++splits;
 if(lines.fetch_add(1)<kLogLines)
  Log("OBJECT_CHOICE_SPLIT|id=%08x|variant=%u|owner=%u|r=%u|x68=%llx|skipped=%u|joined=%u|total=%u",Read<U32>(n+0x7C),variant,owner,
   variant==3?Recipient3(n):0u,static_cast<unsigned long long>(Read<std::uint64_t>(n+0x88)),skipped,joined?1u:0u,total);
}
bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 bool clean=true;for(UP i=Relay;i<End;++i)clean&=memory[i]==0;
 if(!clean){Log("OBJECT_CHOICE_SPLIT_DISABLED|near_page_taken");return false;}
 if(!ExactGuard(callRva,callBytes.data(),callBytes.size())
   ||!ExactGuard(private_group_abi::functionRva,private_group_abi::functionBytes.data(),private_group_abi::functionBytes.size())){
  Log("OBJECT_CHOICE_SPLIT_DISABLED|native_guard");return false;
 }
 Code relay;relay.absolute(reinterpret_cast<UP>(&GroupHook));
 if(relay.b.size()>End-Relay)return false;
 memcpy(memory+Relay,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+callRva,callBytes.data(),5,start+Relay);if(!patch.address)return false;
 patch.after[0]=0xE8;patches.push_back(patch);
 Log("OBJECT_CHOICE_SPLIT_PREPARED|call=%x|variants=3,4",callRva);return true;
}
#ifdef NATIVE_SELFTEST
// Runs the extracted native 57A840 next to the hook on lists built like 5803C0
// (new node pushed at the front, grouping called with head == added).
int Fixtures() {
 unsigned checks=0,failed=0;
 auto check=[&](bool ok,const char* label){++checks;if(!ok){++failed;printf("OBJECT_CHOICE_SPLIT_FIXTURE_FAIL|%s\n",label);}};
 auto page=static_cast<U8*>(VirtualAlloc(nullptr,0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));if(!page)return 1;
 memcpy(page,private_group_abi::functionBytes.data(),private_group_abi::functionBytes.size());
 FlushInstructionCache(GetCurrentProcess(),page,private_group_abi::functionBytes.size());
 const UP savedBase=imageBase;imageBase=reinterpret_cast<UP>(page)-private_group_abi::functionRva;
 const auto native=Fn<NativeGroupFn>(private_group_abi::functionRva);
 struct Node {alignas(16) U8 b[0x100];};
 struct Spec {U32 type,variant,owner,x94;UP src,x68;bool grouped;U32 tag;};
 auto build=[](std::vector<Node>& nodes,const std::vector<Spec>& specs){
  nodes.assign(specs.size(),Node{});
  for(std::size_t i=0;i<specs.size();++i){const UP n=reinterpret_cast<UP>(nodes[i].b);const auto& s=specs[i];
   *reinterpret_cast<U32*>(n+0x78)=s.type;*reinterpret_cast<U32*>(n+0x7C)=0x60000000u|static_cast<U32>(i);
   *reinterpret_cast<UP*>(n+0x80)=s.src;*reinterpret_cast<UP*>(n+0x88)=s.x68;*reinterpret_cast<U32*>(n+0xB4)=s.x94;
   *reinterpret_cast<U8*>(n+0xC8)=static_cast<U8>(s.variant);
   *reinterpret_cast<std::uint16_t*>(n+0xCA)=static_cast<std::uint16_t>((s.grouped?0x4000u:0u)|0x40u|((s.owner&3u)<<7));}
 };
 auto insert=[&](std::vector<Node>& nodes,const std::vector<std::size_t>& order,bool hook){
  UP head=0;
  for(auto i:order){const UP n=reinterpret_cast<UP>(nodes[i].b);*reinterpret_cast<UP*>(n)=head;head=n;
   (hook?&GroupHook:native)(nullptr,reinterpret_cast<void*>(n),reinterpret_cast<void*>(n));}
 };
 auto links=[](const std::vector<Node>& nodes){   // as node indices + 1, so two copies compare
  const UP base=reinterpret_cast<UP>(nodes[0].b);std::vector<UP> v;
  auto index=[&](UP p){return p?(p-base)/sizeof(Node)+1:0;};
  for(const auto& x:nodes){v.push_back(index(Read<UP>(reinterpret_cast<UP>(x.b)+0x10)));v.push_back(index(Read<UP>(reinterpret_cast<UP>(x.b)+0x18)));}
  return v;};
 // Groups as sorted lists of tags; every group must be a well-formed chain.
 auto groups=[](const std::vector<Node>& nodes,const std::vector<Spec>& specs,bool& wellFormed){
  std::vector<std::vector<U32>> out;std::size_t seen=0;wellFormed=true;
  for(std::size_t i=0;i<nodes.size();++i){const UP h=reinterpret_cast<UP>(nodes[i].b);if(Read<UP>(h+0x18))continue;
   std::vector<U32> g;UP prev=0;
   for(UP c=h;c;prev=c,c=Read<UP>(c+0x10)){if(Read<UP>(c+0x18)!=prev||g.size()>nodes.size()){wellFormed=false;break;}
    const auto k=static_cast<std::size_t>((c-reinterpret_cast<UP>(nodes[0].b))/sizeof(Node));g.push_back(specs[k].tag);++seen;}
   std::sort(g.begin(),g.end());out.push_back(g);}
  wellFormed&=seen==nodes.size();std::sort(out.begin(),out.end());return out;
 };
 std::uint64_t rng=0x9E3779B97F4A7C15ull;auto next=[&]{rng^=rng<<13;rng^=rng>>7;rng^=rng<<17;return rng;};
 const UP object=0x0000000600012345ull,key=0x00000008000A0000ull;
 // One chest drop: shares r = 1..players, three choices each; tag = r.
 auto chest=[&](U32 variant,U32 players,bool perShareX68){
  std::vector<Spec> s;
  for(U32 r=1;r<=players;++r)for(U32 c=0;c<3;++c)
   s.push_back({3,variant,Fold(r),variant==3?r+0x59:0x5Au,object,perShareX68?key+100ull*r:key,true,r});
  return s;
 };
 for(U32 variant:{3u,4u}){
  const auto specs=chest(variant,6,true);std::vector<std::size_t> order(specs.size());for(std::size_t i=0;i<order.size();++i)order[i]=i;
  std::vector<Node> a,b;build(a,specs);build(b,specs);insert(a,order,false);insert(b,order,true);bool okA,okB;
  const auto ga=groups(a,specs,okA),gb=groups(b,specs,okB);
  check(okA&&ga.size()==3,"native_merges_2_4_6_and_3_5");
  check(okB&&gb.size()==6,"hook_one_group_per_share");
  bool pure=true;for(const auto& g:gb)pure&=g.size()==3&&g.front()==g.back();check(pure,"hook_groups_hold_one_share_each");
  for(unsigned round=0;round<200;++round){   // arrival order on a client
   for(std::size_t i=order.size();i>1;--i)std::swap(order[i-1],order[next()%i]);
   build(b,specs);insert(b,order,true);const auto g=groups(b,specs,okB);bool one=okB&&g.size()==6;
   for(const auto& x:g)one&=x.size()==3&&x.front()==x.back();check(one,"any_arrival_order_one_group_per_share");
   if(!one)break;
  }
  for(std::size_t i=0;i<order.size();++i)order[i]=i;
 }
 {  // Three players, or variant 4 without per-share keys: identical to native.
  for(int c=0;c<3;++c){
   const auto specs=c==0?chest(3,3,true):c==1?chest(4,3,false):chest(4,6,false);
   std::vector<std::size_t> order(specs.size());for(std::size_t i=0;i<order.size();++i)order[i]=i;
   for(unsigned round=0;round<50;++round){
    std::vector<Node> a,b;build(a,specs);build(b,specs);insert(a,order,false);insert(b,order,true);
    check(links(a)==links(b),"no_split_rule_equals_native");
    for(std::size_t i=order.size();i>1;--i)std::swap(order[i-1],order[next()%i]);
   }
  }
 }
 {  // Random lists the rule never fires on (x94 only r=1 or nonsense, x68 never 200/400 apart): identical to native.
  const UP srcs[]={object,object+8,0xFFFFFFFFull,0x12345678FFFFFFFFull};const UP keys[]={key,key+100,key+1000};
  const U32 x94s[]={0x5A,0x10,0x200,0};
  for(unsigned round=0;round<4000;++round){
   const std::size_t count=1+next()%24;std::vector<Spec> specs;
   for(std::size_t i=0;i<count;++i)specs.push_back({static_cast<U32>(2+next()%3)|static_cast<U32>(next()%2?0x20u:0u),static_cast<U32>(next()%3==0?0:3+next()%2),
    static_cast<U32>(next()%4),x94s[next()%4],srcs[next()%4],keys[next()%3],next()%4!=0,static_cast<U32>(i)});
   std::vector<std::size_t> order(count);for(std::size_t i=0;i<count;++i)order[i]=i;
   for(std::size_t i=order.size();i>1;--i)std::swap(order[i-1],order[next()%i]);
   std::vector<Node> a,b;build(a,specs);build(b,specs);insert(a,order,false);insert(b,order,true);
   if(links(a)!=links(b)){check(false,"random_lists_equal_native");break;}
   ++checks;
  }
 }
 {  // Rule edges.
  std::vector<Node> n;build(n,{{3,3,2,0x5B,object,key,true,0},{3,3,2,0x5D,object,key,true,1},{3,4,2,0x5A,object,key+200,true,2},
   {3,4,2,0x5A,object,key+300,true,3},{2,3,2,0x5D,object,key,true,4},{3,3,2,0x5C,object,key,true,5},{3,4,2,0x5A,object,key+600,true,6}});
  const auto at=[&](int i){return reinterpret_cast<UP>(n[i].b);};
  check(OtherShare(at(0),at(1)),"variant3_r2_vs_r4");
  check(!OtherShare(at(0),at(2)),"variant3_vs_variant4_joins");
  check(OtherShare(at(2),at(6))&&!OtherShare(at(2),at(3)),"variant4_400_splits_100_joins");
  check(!OtherShare(at(1),at(4)),"type2_never_splits");
  check(!OtherShare(at(0),at(5)),"variant3_r_not_fitting_owner_joins");
 }
 check(Fold(4)==2&&Fold(5)==3&&Fold(6)==2&&Fold(1)==1&&Fold(3)==3,"fold_matches_nrsc");
 imageBase=savedBase;splits=0;lines=0;VirtualFree(page,0,MEM_RELEASE);
 if(failed)return 1;
 printf("OBJECT_CHOICE_SPLIT_SELFTEST_PASS|checks=%u|native_57a840_executed|shares_split_variant3_4|native_equal_elsewhere\n",checks);
 return 0;
}
#endif
}
