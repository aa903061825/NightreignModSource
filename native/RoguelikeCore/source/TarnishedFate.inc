// 褪色者的命运, given once 回归基本功 and 白狼战鬼的觉悟 are both held: the game's own get-item route (quest::get_item::Give:
// 0x57CA60 -> 0x57A0F0, a type 0xB goods -> 0x57A222 = PassiveChoiceHook), so it is held, listed, announced and recorded like a
// picked card. On the update thread, a moment after the second pick's own notice; never from inside that pick, which is still in
// the same acquisition. The two can also be there without a pick (F6, a rejoin): then after 3 s, so a card the run already had is back.
namespace tarnished_fate {
struct State {bool done{};U32 tries{};std::uint64_t next{};};
inline State state{};   // update thread
// The saved list too: after a rejoin the actor may not carry the row yet.
inline bool Held(UP player,U32 id) noexcept {
 if(HasAbility(player,id)||ability_roots::Selected(player,id))return true;
 const auto owner=ability_roots::LocalOwner(player);std::array<U32,ability_roots::savedCount*2> entries{};
 return owner.player&&ability_roots::ReadSaved(owner,entries)&&ability_roots::Contains(entries,id);
}
// No native route: the same commit as a pick, without the notice.
inline void Direct(UP player,U32 id) noexcept {
 alignas(8) std::array<U8,0x50> record{};const U32 packed=selection_abi::goodsCategoryBits|id;const std::uint16_t one=1;
 memcpy(record.data(),&packed,4);memcpy(record.data()+0x48,&one,2);
 PassiveChoiceHook(reinterpret_cast<void*>(player),static_cast<int>(id),false,record.data());
}
// give(id): 1 = ran, 0 = not now, -1 = faulted inside (never replayed), -2 = no native route
template<class Give> inline void Step(UP player,std::uint64_t now,bool alive,Give give) noexcept {
 auto& s=state;
 if(!alive)return;
 if(!HasAbility(player,Basics)||!HasAbility(player,Wolf)){s={};return;}
 if(s.done)return;
 if(!s.next){s.next=now+(taken.exchange(false)?800:3000);return;}
 if(now<s.next)return;
 const bool had=Held(player,Card);int ran=0;
 if(!had){
  giving=true;ran=give(Card);giving=false;
  if(!ran&&++s.tries<5){s.next=now+1000;return;}
  if(!ran||ran==-2){giving=true;Direct(player,Card);giving=false;}
 }
 Log("TARNISHED_FATE_GIVE|item=%u|had=%u|route=%d|try=%u",Card,unsigned(had),ran,s.tries);
 s.done=true;
}
inline void Tick(UP player,std::uint64_t now) noexcept {
 if(training_ground::Inside())return;   // its own list there (TrainingGround.h Fate)
 const UP health=Read<UP>(Read<UP>(player+0x1B8));
 const bool alive=health&&Read<UP>(health+8)==player&&Read<int>(health+0x140,-1)>0;
 Step(player,now,alive,[](U32 id) noexcept {return quest::get_item::Abi()?quest::get_item::Give(selection_abi::goodsCategoryBits|id):-2;});
}
}
