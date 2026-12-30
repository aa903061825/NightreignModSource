//  潜在能力倾向 (StyleLean.h). Inside once_fixture: the inert image, item tables and player come from OnceFixtures.inc.
namespace style_test {
using namespace style;
inline U8 rows[8][0x200]{};
inline UP AttackRow(U32 attack) noexcept {return attack>=900000001u&&attack<900000009u?reinterpret_cast<UP>(rows[attack-900000001u]):0;}
inline U32 seen[4]{};          // the weights a generation rolled with: 8010101 法术/战技, 8410000 闪避, 8100001 近战/弓, 8000001 none (生存 by hand)
inline int inner{};
inline void* innerContext{};inline UP innerActor{};inline U32 innerSeen[4]{};
inline void Look(U32 (&out)[4]) noexcept {out[0]=gold[4].weight;out[1]=gold[5].weight;out[2]=gold[7].weight;out[3]=gold[1].weight;}
inline void Probe() noexcept {
 if(inner){--inner;Look(seen);ScopedGenerate(innerContext,0,true,nullptr,-1,innerActor,route::Enemy,2);U32 again[4]{};Look(again);
  if(memcmp(again,seen,sizeof seen)){printf("STYLE_FIXTURE_FAIL|outer weights after an inner generation\n");std::abort();}
 }else if(innerContext)Look(innerSeen);
 else Look(seen);
}
inline U8 records[2][0xf0]{};inline UP mateData{};
inline UP __fastcall Session(UP,UP pgd){return pgd==mateData?reinterpret_cast<UP>(records[1]):0;}
template<class Require,class Group> void Check(Require& require,Group& group,UP (&n)[3],UP d,UP p,UP src){
 using namespace fixture;
 reset(1);sixPlayerNrscBase=0;group(18,0xABC0,1,6200000);
 const auto oldPlay=style::play;static style::Table oldTable;oldTable=style::table;const auto oldHub=quest::atHub.exchange(false);const auto oldRow=style::attackRow;
 const UP oldMods=Read<UP>(p+0x1B8);const int oldSlot=sinner_invasion::timeActSlot.exchange(-1);
 style::table=style::Table{};style::attackRow=&AttackRow;const U32 oldRelics=style::relicStyles.exchange(0);const U8 oldPick=style::picked.exchange(0);
 const U32 blue[2]={gold[4].item,gold[7].item};gold[4].item=8010101;gold[7].item=8100001;   // the shared table holds the blue orb's ones
 const auto fresh=[&]{style::play=style::Play{};style::lastGauge={};style::lastGaugeAt=0;style::lastCritAt=0;style::lastItemAt=0;style::lastItem=0;style::lastEvadeAt=0;style::lastMetAt=0;};
 const auto tags=[&](U32 k,U8 a,U8 b=0){memset(rows[k],0,sizeof rows[k]);rows[k][0x4E]=a;rows[k][0x1CA]=b;return 900000001u+k;};
 const U32 sword=tags(0,130),charge=tags(1,130,100),spell=tags(2,113),arrow=tags(3,105),art=tags(4,122),plain=tags(5,0),ult=tags(6,0,123),skill=tags(7,112,130);
 std::uint64_t at=1000000;
 const auto hit=[&](U32 attack,U32 damage,int times,U32 domain=1,bool crit=false){while(times--)style::Hit(style::Gauges{},0,attack,domain,damage,crit,at+=2000);};
 const auto level=[&](style::Kind k){return U32(style::Own().v[k]);};
 // ---- damage shares
 fresh();hit(sword,200,19);require(!level(Melee),"style_too_early");
 hit(sword,200,1);require(level(Melee)==100&&!level(Spell)&&!level(Charge)&&!level(Crit),"style_melee_only");
 hit(sword,200,400);int swing=0;while(level(Spell)<1&&swing<400){hit(spell,200,1);++swing;}
 require(swing>=15&&swing<=40,"style_new_weapon_shows");
 while(level(Spell)<100&&swing<400){hit(spell,200,1);++swing;}
 require(swing>=40&&swing<=90,"style_new_weapon_full");const int full=swing;
 hit(spell,200,200);require(level(Spell)==100&&level(Melee)==0,"style_old_weapon_forgotten");
 fresh();hit(plain,5000,50);hit(sword,5000,50,0);require(style::play.hits==0&&!level(Melee),"style_unlabelled_and_summons");
 fresh();for(int i=0;i<30;++i){hit(sword,200,2);hit(charge,250,1);}
 require(level(Melee)==100&&level(Charge)>50&&level(Charge)<75,"style_charge_share");   // 250 / 650 = 38 %
 fresh();for(int i=0;i<20;++i){hit(sword,200,10);hit(art,500,1);hit(ult,300,1);}
 require(level(Art)>30&&level(Art)<50&&level(Ultimate)>50&&level(Ultimate)<80,"style_art_ultimate_ranges");   // 17.9 % and 10.7 %
 fresh();hit(skill,200,30);hit(arrow,200,60);require(level(Skill)>0&&level(Arrow)>50,"style_two_at_once");
 fresh();quest::atHub=true;hit(sword,200,60);quest::atHub=false;require(!style::play.hits,"style_not_at_the_roundtable");
 // ---- critical hits and 道具
 fresh();for(int i=0;i<3;++i){at+=5000;style::Hit({},0,plain,1,900,true,at);style::Hit({},0,plain,1,900,true,at+400);}
 require(style::play.crits==3&&style::play.hits==6&&style::play.part[Crit]==style::play.all&&!level(Crit),"style_critical_once");
 // the first camp: 15 blows and 5 small enemies executed. Without a relic for it nothing yet, and a normal fight washes it out
 U32 lean[8]{};const auto relic=[&](U32 mask){style::relicStyles=mask;};
 const auto executions=[&](U32 blows,U32 each,U32 rounds){while(rounds--){hit(sword,100,int(blows));hit(plain,each,1,1,true);}};
 fresh();executions(3,300,5);relic(B(Crit));lean[0]=level(Crit);relic(0);require(!level(Crit)&&lean[0]==100,"style_critical_first_camp");
 executions(19,350,3);require(style::play.hits==80&&!level(Crit),"style_critical_washed_out");
 fresh();executions(19,350,15);lean[1]=level(Crit);relic(B(Crit));lean[2]=level(Crit);relic(0);require(!lean[1]&&lean[2]>5&&lean[2]<50,"style_critical_everybody");   // one stance break in 20 blows
 fresh();executions(4,400,30);lean[3]=level(Crit);relic(B(Crit));lean[4]=level(Crit);relic(0);require(lean[3]>=80&&lean[4]==100,"style_critical_player");
 // relics: half a lean from the start, gone when the run has shown something else; half the share is enough
 fresh();relic(B(Spell)|B(Guard)|B(Item));require(level(Spell)==50&&level(Guard)==50&&level(Item)==50&&!level(Skill),"style_relic_start");
 hit(sword,200,60);lean[5]=level(Spell);hit(sword,200,40);require(lean[5]==25&&!level(Spell)&&!level(Guard)&&level(Melee)==100,"style_relic_unused_fades");
 fresh();relic(0);for(int i=0;i<40;++i){hit(sword,200,3);hit(spell,200,1);}lean[6]=level(Spell);relic(B(Spell));lean[7]=level(Spell);relic(0);
 require(lean[6]<35&&lean[7]>=80,"style_relic_half_the_share");   // a quarter of the damage
 fresh();for(int i=0;i<200;++i){at+=1000;style::play.hits=100;}for(U32 g=301;g<306;++g){style::lastItem=0;style::Used(p,301);}
 require(level(Item)==50,"style_item_half");relic(B(Item));require(level(Item)==100,"style_relic_item");relic(0);
 {namespace peers=relic_sys::peers;namespace sr=relic_sys::peers::style_relics;using relic_sys::Rec;
  const auto line=[](const char* fid){return static_cast<std::int16_t>(sr::IndexOf(fid));};
  Rec r{};r.uid=0x7FFFFF01u;r.grade=6;r.line[0]=line("NF-critical-cycle");r.line[1]=line("NF-6001400");r.line[2]=line("NF-8320300");
  require(sr::Of(r)==(B(Crit)|B(Jump)),"style_relic_lines");
  r.line[2]=line("NF-7330000");r.var[2]=0;require(sr::Of(r)==B(Crit),"style_relic_sword_class");r.var[2]=5;require(sr::Of(r)==(B(Crit)|B(Arrow)),"style_relic_bow_class");
  Rec made=r;made.line[0]=-2;require(sr::Of(made)==B(Arrow),"style_relic_made_line");
  Rec core{};core.core=1;for(int i=0;i<3;++i){core.line[i]=-1;core.tune[i]=-1;}require(!sr::Of(core),"style_relic_core");
  AcquireSRWLockExclusive(&relic_sys::storeLock);relic_sys::store.relics.push_back(r);const U8 active=relic_sys::store.active[3];const U32 slot=relic_sys::store.equip[3][1][2];
  relic_sys::store.active[3]=1;relic_sys::store.equip[3][1][2]=r.uid;ReleaseSRWLockExclusive(&relic_sys::storeLock);
  const U32 on=peers::StyleOfHero(3);relic_sys::store.active[3]=2;const U32 off=peers::StyleOfHero(3);
  AcquireSRWLockExclusive(&relic_sys::storeLock);relic_sys::store.active[3]=active;relic_sys::store.equip[3][1][2]=slot;relic_sys::store.relics.pop_back();ReleaseSRWLockExclusive(&relic_sys::storeLock);
  require((on&(B(Crit)|B(Arrow)))==(B(Crit)|B(Arrow))&&!(off&B(Crit))&&!peers::StyleOfHero(-1),"style_relic_equipped");}
 printf("STYLE_RELIC_PASS|first_camp=0/%u|everybody=%u/%u|crit_player=%u/%u|unused_after_60=%u|quarter_spell=%u/%u|lines=%zu\n",lean[0],lean[1],lean[2],lean[3],lean[4],lean[5],lean[6],lean[7],std::size(relic_sys::peers::style_relics::kHints));
 fresh();style::Used(p,300);style::Used(p,300);require(style::play.items==1,"style_item_two_paths_one_use");
 style::Used(p,301);style::Used(p,10055);style::Used(reinterpret_cast<UP>(remote.data()),301);require(style::play.items==2&&level(Item)==20,"style_item_kinds");
 // ---- ailments: the gauge moves inside the settlement, or only by the next hit
 alignas(16) U8 enemy[0x200]{},mods[0x400]{},resist[0x100]{};const UP e=reinterpret_cast<UP>(enemy),r=reinterpret_cast<UP>(resist);
 Put(e+0x1B8,reinterpret_cast<UP>(mods));Put(reinterpret_cast<UP>(mods)+0x20,r);Put(r,imageBase+0x2C113C8);Put(r+8,e);
 for(int t=0;t<7;++t)Put(r+0x10+4*t,1000);
 require(style::ReadGauges(e).ok&&!style::ReadGauges(p).ok,"style_gauge_guard");
 fresh();for(int i=0;i<30;++i){const auto b=style::Before(p,e);Put(r+0x10+8,1000-10*i-5);style::Hit(b,e,sword,1,200,false,at+=500);}
 require(level(Ailment)==100&&level(Bleed)==100&&!level(Frost)&&!level(Rot)&&level(Melee)==100,"style_bleed_inside");
 fresh();for(int i=0;i<40;++i){const auto b=style::Before(p,e);style::Hit(b,e,sword,1,200,false,at+=500);Put(r+0x10+16,900-10*i);}
 require(level(Frost)==100&&!level(Bleed),"style_frost_after");
 fresh();{const auto b=style::Before(p,e);Put(r+0x64+4,1);Put(r+0x14,1000);style::Hit(b,e,sword,1,200,false,at+=500);}
 require(style::play.part[Rot]>0,"style_rot_proc");
 fresh();for(int i=0;i<30;++i){const auto b=style::Before(p,e);style::Hit(b,e,sword,1,200,false,at+=500);Put(r+0x18,1000);}
 require(!level(Ailment),"style_plain_weapon");
 require(!style::Before(reinterpret_cast<UP>(remote.data()),e).ok,"style_teammate_hit");
 // ---- defence
 alignas(16) U8 own[0x400]{},action[0x80]{},act[0x100]{};const UP o=reinterpret_cast<UP>(own),a=reinterpret_cast<UP>(action),ta=reinterpret_cast<UP>(act);
 Put(p+0x1B8,o);Put(o+8,a);Put(o+0x18,ta);Put(ta,imageBase+sinner_invasion::TimeActVtableRva);Put(ta+8,p);Put(ta+0xE8,1u);Put(ta+0x20,27010);
 struct {int id{5000},version{},table{},pad{};UP row{};} attack;const UP desc=reinterpret_cast<UP>(&attack);
 const auto roll=[&]{style::lastEvadeAt=0;style::Evaded(p,desc);};
 fresh();roll();require(!style::play.attacks,"style_evade_needs_iframe");
 Put(a+0x58,U8(2));roll();style::Evaded(p,desc);require(style::play.attacks==1&&style::play.evade==1,"style_evade_once_a_roll");
 attack.table=1;roll();attack.table=0;Put(ta+0x20,30000);roll();style::lastEvadeAt=0;style::Evaded(reinterpret_cast<UP>(remote.data()),desc);
 require(style::play.attacks==1,"style_evade_enemy_attack_own_roll");
 {namespace jc=relic_sys::jump_cards;const auto kept=[&](UP who,int clip){Put(a+0x58,U8(0x82));Put(ta+0x20,clip);jc::stone=who;jc::Unroll(p);const U8 left=Read<U8>(a+0x58);jc::stone=0;return left==0x82?1:left==0x80?0:-1;};   // 石像鬼的觉悟
  require(kept(p,27010)==0&&kept(p,185027240)==0,"gargoyle_roll_avoids_nothing");require(kept(p,40000)==1&&kept(0,27010)==1&&kept(e,27010)==1,"gargoyle_other_iframes_stay");
  Put(ta+0xE8,2u);Put(ta+0x34,907579000);require(kept(p,27010)==0,"gargoyle_roll_under_a_stance");Put(ta+0xE8,1u);Put(ta+0x34,0);Put(a+0x58,U8(2));}
 Put(ta+0x20,27010);for(int i=0;i<9;++i)roll();require(level(Evade)==100&&!level(Guard),"style_evade");
 for(int i=0;i<30;++i){style::lastMetAt=0;style::Met(p,true);}style::Met(p,true);style::Met(reinterpret_cast<UP>(remote.data()),true);
 require(style::play.attacks==40&&level(Guard)==100&&level(Evade)<30,"style_guard");
 fresh();for(int i=0;i<30;++i){style::lastMetAt=0;style::Met(p,i%10==0);}require(!level(Guard)&&!level(Evade),"style_just_hit");
 {alignas(16) U8 module[0x20]{},record[0x300]{};Put(reinterpret_cast<UP>(module)+8,p);record[0x2b4]=1;fresh();
  relic_sys::general_v1::Unguard(reinterpret_cast<UP>(module),reinterpret_cast<UP>(record));require(style::play.guard==1&&record[0x2b4]==1,"style_guard_hook");}
 // ---- a real generation: the fitting cards twice, everything else and everything afterwards as it was
 U32 ctx[10]={6200000},other[10]={6200000};const U32 plainWeights[4]={100,100,100,100};const auto same=[](const U32 (&x)[4],U32 k0,U32 k1,U32 k2,U32 k3){return x[0]==k0&&x[1]==k1&&x[2]==k2&&x[3]==k3;};
 const auto now=[&](U32 k0,U32 k1,U32 k2,U32 k3){U32 w[4]{};Look(w);return same(w,k0,k1,k2,k3);};
 endpoint(0x56ABB0,reinterpret_cast<UP>(&Generate));endpoint(quest_odds::GroupRva,reinterpret_cast<UP>(&Table));endpoint(quest_odds::RowRva,reinterpret_cast<UP>(&At));   // the reroll checks swap these
 probe=&Probe;innerContext=nullptr;inner=0;
 fresh();ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Enemy,1);require(same(seen,100,100,100,100)&&!style::table.n,"style_no_data_untouched");
 hit(sword,200,30);ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Enemy,1);
 require(same(seen,100,100,200,100)&&now(100,100,100,100)&&style::table.n>0,"style_local_lean_and_restore");
 for(auto site:{route::Object,route::Direct,route::Award}){ScopedGenerate(ctx,0,true,nullptr,-1,p,site,1);require(same(seen,100,100,200,100)&&now(100,100,100,100),"style_every_route");}
 // picked by hand: whole from the start, the higher of the two and never both, a blue orb's cards never
 {const auto draw=[&](U8 pick){style::picked=pick;ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Enemy,1);require(now(100,100,100,100),"style_pick_restored");};
  const auto weight=[&](int i){return route::Weight(Gold,reinterpret_cast<UP>(&gold[i]));};
  fresh();draw(1);require(same(seen,150,100,150,150),"style_pick_melee");draw(2);require(same(seen,150,100,150,150),"style_pick_ranged");
  draw(16);require(same(seen,150,200,150,150)&&weight(5)==200&&weight(1)==150&&weight(4)==150&&weight(2)==100,"style_pick_survival");
  // 8010101 and 8100001 go with every category, all six at once is still one ×1.5
  draw(3);require(same(seen,150,100,150,150)&&weight(4)==150&&weight(7)==150,"style_pick_in_two_once");
  draw(63);require(same(seen,150,200,150,150)&&weight(4)==150&&weight(7)==150,"style_pick_all_once");
  draw(4);require(same(seen,150,100,150,150),"style_pick_art");draw(17);require(same(seen,150,200,150,150),"style_pick_two");
  hit(sword,200,30);draw(1);require(same(seen,150,100,200,150)&&weight(7)==200,"style_pick_and_play_not_multiplied");
  draw(16);require(same(seen,150,200,200,150),"style_pick_beside_play");
  gold[4].item=blue[0];gold[7].item=blue[1];style::table.param=0;draw(63);
  require(same(seen,100,200,100,150)&&weight(4)==100&&weight(7)==100,"style_blue_never");
  gold[4].item=8010101;gold[7].item=8100001;style::table.param=0;draw(0);require(same(seen,100,100,200,100),"style_pick_gone");
  // 执行者's option: 大狗嚼嚼嚼 alone, ×5; 技艺与绝招 beside it stays ×2 for the rest and never multiplies it
  {const Row keep=gold[1];gold[1].item=8975107;gold[1].flag=0;style::table.param=0;fresh();
   draw(0);require(same(seen,100,100,100,100)&&weight(1)==100,"style_chew_plain");
   draw(4);require(same(seen,150,100,150,200)&&weight(1)==200,"style_chew_art");
   draw(64);require(same(seen,100,100,100,500)&&weight(1)==500&&weight(4)==100&&weight(5)==100,"style_chew_own");
   draw(68);require(same(seen,150,100,150,500)&&weight(1)==500,"style_chew_not_multiplied");
   draw(127);require(same(seen,150,200,150,500)&&weight(1)==500,"style_chew_all");
   gold[1]=keep;style::table.param=0;style::picked=0;fresh();hit(sword,200,30);}
  // cards of one category beside the stat cards: 大力 (近战) and 调香师的赐福 (远程); then 芦苇的命运 (近战); then a stat card no category had before
  {const Row keep[2]={gold[1],gold[5]};gold[1].item=8974009;gold[1].flag=0;gold[5].item=8972199;gold[5].flag=0;style::table.param=0;fresh();
   draw(0);require(same(seen,100,100,100,100),"style_general_no_pick");
   draw(1);require(same(seen,150,100,150,200),"style_general_melee");draw(2);require(same(seen,150,200,150,100),"style_general_ranged");
   draw(8);require(same(seen,150,100,150,100),"style_general_neither");draw(3);require(same(seen,150,200,150,200),"style_general_both");
   gold[1].item=9778630;style::table.param=0;draw(1);require(same(seen,150,100,150,200),"style_reeds_melee");draw(62);require(same(seen,150,200,150,100),"style_reeds_melee_only");
   gold[1].item=8020001;style::table.param=0;draw(0);require(same(seen,100,100,100,100),"style_stamina_no_pick");draw(64);require(same(seen,100,100,100,100),"style_stamina_own_option");
   draw(32);require(same(seen,150,100,150,150),"style_stamina_any_category");
   gold[1]=keep[0];gold[5]=keep[1];style::table.param=0;style::picked=0;fresh();hit(sword,200,30);}
  // 跳跃攻击: 葛孚雷的盟誓 left 近战 for it, 大力 stayed; the stat cards go with it as with every category
  {const Row keep[2]={gold[1],gold[5]};gold[1].item=8974035;gold[1].flag=0;gold[5].item=8974009;gold[5].flag=0;style::table.param=0;fresh();
   draw(0);require(same(seen,100,100,100,100),"style_jump_no_pick");draw(1);require(same(seen,150,200,150,100),"style_jump_not_melee");
   draw(128);require(same(seen,150,100,150,200)&&weight(1)==200&&weight(4)==150,"style_jump_pick");draw(129);require(same(seen,150,200,150,200),"style_jump_beside_melee");
   draw(255);require(same(seen,150,200,150,200)&&weight(1)==200,"style_jump_all_once");
   gold[1].item=8600300;style::table.param=0;draw(1);require(same(seen,150,200,150,100),"style_storm_not_melee");draw(32);require(same(seen,150,100,150,200),"style_storm_effects");
   draw(160);require(same(seen,150,100,150,200),"style_storm_once");
   gold[1]=keep[0];gold[5]=keep[1];style::table.param=0;style::picked=0;fresh();hit(sword,200,30);}
  // 弹幕大师 and 调香师之路 weigh the table's 100, 200 with 远程; 弹幕大师 twice that for somebody who holds it
  {const Row keep[2]={gold[1],gold[5]};gold[1].item=8972193;gold[1].flag=19530093;gold[5].item=8972454;gold[5].flag=quest_master::Flag;
   const auto owned=ownedTierEffects;ownedTierEffects.clear();style::table.param=0;fresh();
   draw(0);require(same(seen,100,100,100,100)&&weight(1)==100&&weight(5)==100,"style_master_first");
   draw(1);require(same(seen,150,100,150,100),"style_master_other_category");
   draw(2);require(same(seen,150,200,150,200)&&weight(1)==200&&weight(5)==200,"style_master_ranged");
   for(const U32 id:quest_master::Tiers){
    ownedTierEffects={id};
    draw(0);require(same(seen,100,200,100,100)&&weight(1)==100&&weight(5)==200,"style_master_again");
    draw(2);require(same(seen,150,400,150,200)&&weight(1)==200&&weight(5)==400,"style_master_again_ranged");}
   ownedTierEffects={8972447u,8972448u,8972449u,8972433u};draw(0);require(same(seen,100,100,100,100)&&weight(5)==100,"style_master_only_the_card");
   // 残影释放 (近战) beside it: x2 once held, on top of the lean, and neither card raises the other
   gold[1].item=echo_release::Card;gold[1].flag=echo_release::Flag;style::table.param=0;ownedTierEffects.clear();
   draw(0);require(same(seen,100,100,100,100)&&weight(1)==100&&weight(5)==100,"style_echo_first");
   for(const U32 id:echo_release::Tiers){
    ownedTierEffects={id};
    draw(0);require(same(seen,100,100,100,200)&&weight(1)==200&&weight(5)==100,"style_echo_again");
    draw(1);require(same(seen,150,100,150,400)&&weight(1)==400&&weight(5)==100,"style_echo_again_melee");}
   ownedTierEffects={quest_master::Card};draw(0);require(same(seen,100,200,100,100)&&weight(1)==100&&weight(5)==200,"style_echo_not_by_master");
   ownedTierEffects={quest_master::Card,echo_release::Card};draw(0);require(same(seen,100,200,100,200)&&weight(1)==200&&weight(5)==200,"style_both_again");
   ownedTierEffects=owned;
   gold[1]=keep[0];gold[5]=keep[1];style::table.param=0;style::picked=0;fresh();hit(sword,200,30);}
  // handed over with the tree: a mask, never an effect to add
  const auto oldTree=relic_sys::tree;const bool oldLoaded=relic_sys::store.loaded;relic_sys::store.loaded=true;
  const auto send=[&](int hero,std::initializer_list<U32> ids){relic_api::Req q{};q.size=sizeof q;q.op=relic_api::OpTree;q.a=hero;for(const U32 id:ids)q.uid[q.n++]=0x80000000u|id;return relic_sys::RequestImpl(&q);};
  require(send(6,{1263200u,1263240u,1263244u})==relic_api::Ok&&style::picked==17,"style_pick_tree");
  relic_sys::Want w{};relic_sys::Compute(6,w);bool school=false,token=false;for(U32 i=0;i<w.n;++i){school|=w.ids[i]==1263200u;token|=style::PickBit(w.ids[i])!=0;}
  require(school&&!token&&w.schoolMask==school_odds::EffectBit(1263200u),"style_pick_no_effect");
  require(send(6,{1263200u,1263239u,1263248u})==relic_api::Ok&&!style::picked,"style_pick_taken_back");
  require(send(7,{1263242u,1263246u})==relic_api::Ok&&style::picked==68,"style_pick_own_tree");
  require(send(7,{1263246u,1263247u})==relic_api::Ok&&style::picked==192&&send(0,{1263247u})==relic_api::Ok&&style::picked==128,"style_pick_jump_tree");
  require(send(6,{1263242u})==relic_api::Ok&&style::picked==4&&send(-1,{})==relic_api::Ok&&!style::picked,"style_pick_no_hero");
  relic_sys::tree=oldTree;relic_sys::store.loaded=oldLoaded;++relic_sys::treeSeq;
  printf("STYLE_PICK_PASS|cards=%zu|melee|ranged|art|survival|two|in_two_once|all_once|general=1.5|reeds|not_multiplied|blue_never|chew=5|jump|master_again=2|echo_again=2|tree|no_effect\n",std::size(style::PickCards));}
 // a teammate: its own levels, never this machine's
 const UP q=reinterpret_cast<UP>(remote.data());const auto oldRemote=remote;alignas(16) U8 pgd[0x100]{};mateData=reinterpret_cast<UP>(pgd);
 Put(q+0x190,q);Put(q+0x10,q);Put(q+0x5A0,mateData);
 namespace peers=relic_sys::peers;namespace SN=sinner_native;
 const UP oldManager=Read<UP>(imageBase+SN::SessionSlotRva);alignas(16) U8 session[0x100]{};const UP first=reinterpret_cast<UP>(records);
 Put(imageBase+SN::SessionSlotRva,reinterpret_cast<UP>(session));Put(reinterpret_cast<UP>(session)+0x78,first);Put(reinterpret_cast<UP>(session)+0x80,first+sizeof records);
 Put(first+0xf0+0x10,std::uint64_t(7777));endpoint(SN::SessionLookupRva,reinterpret_cast<UP>(&Session));
 const auto oldAbiState=peers::s.rosterAbi;const auto oldMateN=peers::mateN;const auto oldMate=peers::mates[0];
 peers::s.rosterAbi=1;peers::mateN=1;peers::mates[0]=peers::Mate{};peers::mates[0].steam=7777;
 ScopedGenerate(ctx,0,true,nullptr,-1,q,route::Enemy,2);require(same(seen,100,100,100,100),"style_old_core_teammate_neutral");
 peers::StyleMsg m{};m.level[Evade]=100;m.level[Spell]=50;peers::TakeStyle(7777,m);
 ScopedGenerate(ctx,0,true,nullptr,-1,q,route::Enemy,2);require(same(seen,150,200,100,100)&&now(100,100,100,100),"style_teammate_levels");
 m.level[Evade]=101;const U32 dropped=peers::s.dropped;peers::TakeStyle(7777,m);require(peers::s.dropped==dropped+1&&peers::mates[0].style[Evade]==100,"style_bad_message");
 m=peers::StyleMsg{};peers::TakeStyle(8888,m);require(peers::mates[0].style[Evade]==100,"style_unknown_sender");
 // its picks ride in the same message; an older Core's 0 and a mask that is none = its play alone
 m=peers::StyleMsg{};m.level[Spell]=50;m.h.pad[0]=16;peers::TakeStyle(7777,m);style::picked=1;
 ScopedGenerate(ctx,0,true,nullptr,-1,q,route::Enemy,2);require(same(seen,150,200,150,150)&&now(100,100,100,100),"style_teammate_pick");style::picked=0;
 {const Row keep=gold[1];gold[1].item=8975107;gold[1].flag=0;style::table.param=0;m.h.pad[1]=1;peers::TakeStyle(7777,m);
  ScopedGenerate(ctx,0,true,nullptr,-1,q,route::Enemy,2);require(same(seen,150,200,150,500)&&now(100,100,100,100)&&peers::mates[0].pick==80,"style_teammate_own_pick");
  gold[1]=keep;style::table.param=0;m.h.pad[1]=0;}
 {const Row keep=gold[1];gold[1].item=8974035;gold[1].flag=0;style::table.param=0;auto j=peers::StyleMsg{};j.level[Jump]=style::kJumpSent;peers::TakeStyle(7777,j);   // a teammate's 跳跃攻击
  ScopedGenerate(ctx,0,true,nullptr,-1,q,route::Enemy,2);require(same(seen,150,100,150,200)&&peers::mates[0].pick==128&&!peers::mates[0].style[Jump],"style_teammate_jump_pick");
  j.level[Jump]=100;peers::TakeStyle(7777,j);require(!peers::mates[0].pick&&peers::mates[0].style[Jump]==100,"style_teammate_jump_level");gold[1]=keep;style::table.param=0;}
 m.h.pad[0]=64;peers::TakeStyle(7777,m);ScopedGenerate(ctx,0,true,nullptr,-1,q,route::Enemy,2);require(same(seen,150,100,100,100),"style_teammate_bad_pick");
 m=peers::StyleMsg{};m.level[Evade]=100;m.level[Spell]=50;peers::TakeStyle(7777,m);require(peers::mates[0].style[Evade]==100&&!peers::mates[0].pick,"style_teammate_old_core");
 //  亮出你的剑: this machine rolls the teammate's orb; only what the teammate's own Core sent counts, never this player's numbers
 {
  namespace ds=draw_sword;namespace el=reward_eligibility;constexpr U32 flag=ds::Flag;
  const auto oldOwned=ownedTierEffects;ownedTierEffects.clear();
  const auto asked=[&](UP who){const UP was=el::recipient;el::recipient=who;const U32 ok=RewardEligibilityFlagHook(nullptr,flag);el::recipient=was;return ok;};
  const auto fight=[&](U32 hits,U32 share){ds::Transition(true);ds::Transition(false);U32 run=0;ds::Snapshot(&run);for(U32 i=0;i<hits;++i)ds::Record({run,share,true});ds::Record({run,(100-share)*hits,false});};
  peers::StatsMsg st{};
  fight(30,40);require(peers::OwnSword()==1&&!asked(q),"sword_mate_silent_own_numbers_not_borrowed");
  peers::TakeStats(7777,st);require(!asked(q),"sword_mate_old_core");
  st.pad[1]=1;peers::TakeStats(8888,st);require(!asked(q),"sword_mate_other_sender");
  fight(30,39);peers::TakeStats(7777,st);require(!peers::OwnSword()&&asked(q),"sword_mate_offered");
  {const auto v=el::SwordEligibility(q);require(v.mate&&!v.local&&v.Allowed(),"sword_mate_verdict");}
  Put(q+0x10,UP(0));require(!asked(q),"sword_mate_bad_actor");Put(q+0x10,q);
  ownedTierEffects={ds::Card};require(!asked(q),"sword_mate_held");ownedTierEffects.clear();
  st.pad[1]=2;peers::TakeStats(7777,st);require(!asked(q),"sword_mate_bad_value");
  st.pad[1]=1;peers::TakeStats(7777,st);st.pad[1]=0;peers::TakeStats(7777,st);require(!asked(q),"sword_mate_new_run");
  fight(30,40);ownedTierEffects={ds::Card};require(!peers::OwnSword(),"sword_own_held_not_sent");
  ownedTierEffects=oldOwned;ds::Transition(true);ds::Transition(false);
  printf("DRAW_SWORD_MATE_PASS|silent|old_core|other_sender|offered|held|bad_value|new_run\n");
 }
 // one inside another: each with its own recipient's weights
 inner=1;innerContext=other;innerActor=q;ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Enemy,1);
 require(same(seen,100,100,200,100)&&same(innerSeen,150,200,100,100)&&now(100,100,100,100)&&!style::depth,"style_nested");
 innerContext=nullptr;
 // the table is replaced: the next generation finds the rows again and never raises a raised row
 style::table.param=0;ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Enemy,1);require(same(seen,100,100,200,100)&&now(100,100,100,100),"style_table_moved");
 {const U32 item=gold[7].item;gold[7].item=8100501;ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Enemy,1);require(now(100,100,100,100),"style_row_changed_undone");
  gold[7].item=item;ScopedGenerate(ctx,0,true,nullptr,-1,p,route::Enemy,1);require(same(seen,100,100,200,100)&&now(100,100,100,100),"style_row_found_again");}
 // the pre-open replacement and 刷新
 require(route::Weight(Gold,reinterpret_cast<UP>(&gold[7]))==200&&route::Weight(Gold,reinterpret_cast<UP>(&gold[1]))==100&&
         route::Weight(Gold,reinterpret_cast<UP>(&gold[5]))==100,"style_open_and_reroll_weight");
 (void)plainWeights;(void)n;(void)d;(void)src;
 style::relicStyles=B(Crit);style::Tick(at+=100000);require(style::relicStyles.load()==B(Crit),"style_relics_kept_in_the_run");
 quest::atHub=true;style::Tick(at+=100000);quest::atHub=false;require(!style::play.hits&&style::play.serial==1&&!style::relicStyles.load(),"style_new_run");
 style::relicStyles=B(Crit);style::TakeRelics();require(style::relicStyles.load()==relic_sys::peers::StyleOfRelics(),"style_relics_at_the_start");
 probe=nullptr;remote=oldRemote;peers::s.rosterAbi=oldAbiState;peers::mateN=oldMateN;peers::mates[0]=oldMate;Put(imageBase+SN::SessionSlotRva,oldManager);
 Put(p+0x1B8,oldMods);sinner_invasion::timeActSlot=oldSlot;style::attackRow=oldRow;style::play=oldPlay;style::relicStyles=oldRelics;style::picked=oldPick;gold[4].item=blue[0];gold[7].item=blue[1];style::table=oldTable;quest::atHub=oldHub;
 reset(1);
 printf("STYLE_LEAN_PASS|cards=%zu|shares|switch_full_after=%d|critical|items|ailments|evade|guard|local|teammate|nested|restore|open_weight\n",std::size(style::Cards),full);
}
} // namespace style_test
