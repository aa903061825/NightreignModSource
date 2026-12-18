#pragma once
// Extends the existing PersonalTierLookupHook. Only a real GoodsType11 selected
// record is normalized; no new hook, per-frame list counter, or private network protocol.
namespace repeat_choice {
inline constexpr U32 tierBase=9402000;
inline constexpr unsigned stride=100, maximum=99;
inline constexpr std::array<U32,5> roots={8430000,8610000,8610100,8650000,8650100};
// Unlike the five weapon passives, the Blood Star root is a real first card:
 // HKS checks it when starting the window and at each emission.
inline constexpr U32 bloodRoot=8972240u, bloodBase=tierBase+5u*stride, bloodMax=5u;
inline constexpr unsigned BloodRank(U32 id) noexcept {
 return id==bloodRoot?1u:id>bloodBase&&id<bloodBase+bloodMax?id-bloodBase+1u:0u;
}
inline constexpr U32 BloodId(unsigned rank) noexcept {
 return rank==1u?bloodRoot:rank>=2u&&rank<=bloodMax?bloodBase+rank-1u:0u;
}
struct BloodProgress {
 unsigned legacy{},highest{};
 void See(U32 id) noexcept {
  if(id==bloodRoot)++legacy;
  highest=(std::max)(highest,BloodRank(id));
 }
 unsigned Level() const noexcept {return (std::min)(bloodMax,(std::max)(legacy,highest));}
};
inline constexpr U32 BloodNext(unsigned held) noexcept {return BloodId(held>=bloodMax?bloodMax:held+1u);}
int Family(U32 id) noexcept {
 if(BloodRank(id))return static_cast<int>(roots.size());
 for(unsigned f=0;f<roots.size();++f)
  if(id==roots[f]||(id>=tierBase+f*stride&&id<tierBase+f*stride+maximum))return static_cast<int>(f);
 return -1;
}
template<class Has>U32 Next(U32 offered,Has has,unsigned& previous) noexcept {
 const int family=Family(offered);previous=0;if(family<0)return offered;
 if(BloodRank(offered)){
  for(unsigned rank=bloodMax;rank;--rank)if(has(BloodId(rank))){previous=rank;break;}
  return BloodNext(previous);
 }
 const U32 first=tierBase+static_cast<U32>(family)*stride;
 // Highest actually acquired native tier, as in the existing skill/stat families.
 // The public weapon passive is deliberately not evidence of a prior selection.
 for(unsigned n=maximum;n>0;--n)if(has(first+n-1)){previous=n;break;}
 return first+std::min(previous,maximum-1);
}
#ifdef NATIVE_SELFTEST
int Fixtures() {
 unsigned checks=0;
 if(BloodRank(9402500)||BloodRank(9402505)||BloodRank(8972241)||BloodId(0)||BloodId(6))return 5;
 BloodProgress old{};old.See(bloodRoot);old.See(bloodRoot);
 if(old.Level()!=2u)return 6;
 for(unsigned n=0;n<=bloodMax;++n){
  BloodProgress x{};
  for(unsigned rank=1;rank<=n;++rank)x.See(BloodId(rank));
  if(x.Level()!=n||BloodRank(BloodNext(n))!=(std::min)(n+1u,bloodMax))return 7;
  for(unsigned offered=1;offered<=bloodMax;++offered){
   unsigned prior=99;
   if(Next(BloodId(offered),[&](U32 id){return id==BloodId(n);},prior)!=BloodNext(n)||prior!=n)return 8;
  }
 }
 printf("BLOOD_OATH_LEVEL_PASS|legacy|base_to_plus4|2_to_6|foreign_offer|cap\n");
 for(unsigned f=0;f<roots.size();++f)for(unsigned count=0;count<=maximum;++count){
  const U32 first=tierBase+f*stride;
  for(unsigned offeredKind=0;offeredKind<3;++offeredKind){
   U32 offered=offeredKind==0?roots[f]:first+(offeredKind==1?0:maximum-1);unsigned before=777;
   auto has=[&](U32 id){return count>0&&id==first+count-1;};
   const auto next=Next(offered,has,before);
   if(before!=count||next!=first+std::min(count,maximum-1))return 1;
   if(Family(next)!=static_cast<int>(f))return 2;
   ++checks;
  }
  unsigned before=777;
  if(Next(roots[f],[&](U32 id){return id==roots[f];},before)!=first||before!=0)return 3;
  ++checks;
 }
 unsigned n=7;if(Next(12345,[](U32){return true;},n)!=12345||n!=0||Family(tierBase+99)!=-1)return 4;
 printf("REPEAT_ABILITY_CHOICE_PASS|checks=%u|five_families|native_selected_record_route|0_to99|public_weapon_not_a_selection|clear_reacquire|no_polling_or_new_network_protocol|NOT_GAMEPLAY\n",checks+1);
 return 0;
}
#endif
}
