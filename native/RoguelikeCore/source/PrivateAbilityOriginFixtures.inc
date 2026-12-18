template<class Require> void PrivateAbilityOriginFixtures(Require& require) {
 unsigned cases=0;
 for(int stage=1;stage<=3;++stage) for(int slot=1;slot<=6;++slot){
  alignas(16)std::array<U8,0x620> body{};alignas(16)std::array<U8,0x180> param{};
  std::array<int,5> states{stage,0,0,0,0};const UP object=reinterpret_cast<UP>(body.data()),data=reinterpret_cast<UP>(param.data());
  *reinterpret_cast<UP*>(body.data()+0x88)=reinterpret_cast<UP>(states.data());
  *reinterpret_cast<UP*>(body.data()+(stage==1?0x598:stage==2?0x5C8:0x5F8))=data;
  *reinterpret_cast<int*>(param.data())=-1;*reinterpret_cast<int*>(param.data()+4)=99308210;
  *reinterpret_cast<float*>(param.data()+0x10)=0.35F;*reinterpret_cast<U32*>(param.data()+0x68)=89763001;
  *reinterpret_cast<float*>(body.data()+0x10)=float(slot)*3.0F;*reinterpret_cast<float*>(body.data()+0x14)=float(slot);*reinterpret_cast<float*>(body.data()+0x18)=-5.0F;
  auto before=body;
  require(AdjustPrivateAbilityOrigin(object,99308210),"private_harmless_root_accepts_offset");
  require(std::fabs(*reinterpret_cast<float*>(body.data()+0x14)-float(slot)-2.0F)<0.00001F,"actual_bullet_position_lifted");
  memcpy(body.data()+0x14,before.data()+0x14,4);require(body==before,"all_unselected_bullet_bytes_preserved");
  *reinterpret_cast<UP*>(body.data()+0x68)=0x1234;before=body;
  require(!AdjustPrivateAbilityOrigin(object,99308210)&&body==before,"existing_visual_not_lifted_twice");
  *reinterpret_cast<UP*>(body.data()+0x68)=0;
  *reinterpret_cast<int*>(param.data())=99305201;before=body;
  require(!AdjustPrivateAbilityOrigin(object,99308210)&&body==before,"public_prayer_does_not_match_private_harmless_root");
  *reinterpret_cast<int*>(param.data())=-1;*reinterpret_cast<U32*>(param.data()+0x68)=89763002;
  require(!AdjustPrivateAbilityOrigin(object,99308210),"later_phase_unchanged");
  *reinterpret_cast<U32*>(param.data()+0x68)=89763001;
  require(!AdjustPrivateAbilityOrigin(object,449990),"storm_origin_unchanged");
  *reinterpret_cast<int*>(body.data()+0x90)=5;require(!AdjustPrivateAbilityOrigin(object,99308210),"bad_native_state_index_rejected");++cases;
 }
 require(!AdjustPrivateAbilityOrigin(0,99308210),"null_origin_rejected");
 printf("PRIVATE_ABILITY_ORIGIN_FIXTURES_PASS|cases=%u|states=1..3|positions=6|private_root_only|position_only|ordinary_prayer_unchanged|not_live_gameplay\n",cases);
}
