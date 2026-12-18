namespace tier_fixture {
 int lastLookup=-1;
 UP __fastcall lookup(void* row,int id){lastLookup=id;*static_cast<int*>(row)=id;return reinterpret_cast<UP>(row);}
}
template<class Require>void PersonalTierTransactionFixtures(Require& require,UP d,UP p){
 using namespace fixture;
 endpoint(personal_tier::lookupRva,reinterpret_cast<UP>(&tier_fixture::lookup));
 unsigned cases=0;
 for(U32 role=1;role<=6;++role)for(unsigned f=0;f<personal_tier::families.size();++f){
  const auto& family=personal_tier::families[f];const auto length=personal_tier::lengths[f];
  for(unsigned previous=0;previous<=length;++previous)for(unsigned offered=0;offered<length;++offered){
   reset(role);for(unsigned n=0;n<previous;++n)ownedTierEffects.push_back(family[n]);
   std::array<U8,0x50> selected{};std::array<UP,2> row{};*reinterpret_cast<U32*>(selected.data())=selection_abi::goodsCategoryBits|family[offered];*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;
   const auto original=selected;const auto expected=family[std::min(previous,length-1)];
   PersonalTierLookupHook(row.data(),static_cast<int>(family[offered]),selected.data());
   require(tier_fixture::lastLookup==static_cast<int>(expected)&&row[0]==expected,"personal_lookup_uses_local_next_tier_not_offered_tier");
   require(Read<U32>(reinterpret_cast<UP>(selected.data()))==(selection_abi::goodsCategoryBits|expected),"selected_goods_and_effect_lookup_stay_aligned");
   require(std::equal(selected.begin()+4,selected.end(),original.begin()+4),"quantity_and_other_selection_fields_preserved");
   require(LocalData()==d&&LocalPlayer()==p&&queueSize==0,"no_remote_write_or_extra_arsenal_request");++cases;
  }
  reset(role);
  for(unsigned choice=0;choice<length;++choice){
   std::array<U8,0x50> selected{};std::array<UP,2> row{};*reinterpret_cast<U32*>(selected.data())=selection_abi::goodsCategoryBits|family[length-1];*reinterpret_cast<std::uint16_t*>(selected.data()+0x48)=1;
   PersonalTierLookupHook(row.data(),static_cast<int>(family[length-1]),selected.data());
   require(tier_fixture::lastLookup==static_cast<int>(family[choice]),"one_real_choice_advances_one_local_step");ownedTierEffects.push_back(family[choice]);
  }
 }
 for(U32 role=1;role<=6;++role){
  reset(role);
  for(unsigned n=0;n<6;++n){
   const U32 offer=n%2?8972240u:9402504u;
   std::array<U8,0x50> rec{};std::array<UP,2> buff{};
   *reinterpret_cast<U32*>(rec.data())=selection_abi::goodsCategoryBits|offer;
   *reinterpret_cast<std::uint16_t*>(rec.data()+0x48)=1;
   PersonalTierLookupHook(buff.data(),static_cast<int>(offer),rec.data());
   const U32 expect=n==0?8972240u:9402500u+(std::min)(n,4u);
   require(tier_fixture::lastLookup==static_cast<int>(expect)&&Read<U32>(reinterpret_cast<UP>(rec.data()))==(selection_abi::goodsCategoryBits|expect),"blood_oath_selected_identity");
   ownedTierEffects.push_back(expect);
  }
 }
 printf("BLOOD_OATH_SELECTION_PASS|slots=1..6|36_choices|cap_plus4|selected_goods_lookup\n");
 reset(1);std::array<U8,0x50> ordinary{};std::array<UP,2> row{};*reinterpret_cast<U32*>(ordinary.data())=0x400002BC;*reinterpret_cast<std::uint16_t*>(ordinary.data()+0x48)=1;const auto before=ordinary;
 PersonalTierLookupHook(row.data(),700,ordinary.data());require(ordinary==before&&tier_fixture::lastLookup==700,"ordinary_goods_untouched");
 *reinterpret_cast<U32*>(ordinary.data())=0x20000000u|8972002u;const auto wrong=ordinary;PersonalTierLookupHook(row.data(),8972002,ordinary.data());require(ordinary==wrong&&tier_fixture::lastLookup==8972002,"non_goods_record_not_normalized");
 printf("PERSONAL_TIER_SELECTION_PASS|cases=%u|five_families|slots=1..6|one_selection_one_local_step|goods_effect_identity_aligned|not_live_gameplay\n",cases);
}
