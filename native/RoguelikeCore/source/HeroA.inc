namespace hero_a {
using Time=std::uint64_t;
constexpr U32 Card=8974102;
//  追踪者 tree nodes (markers, put on by the tree): StakeNode 破衡重桩 = a 袭击桩柱 of the player's own that breaks the enemy's
// stance gives back 20 % of the 绝招 gauge and 3 s of the 技艺 cooldown, once per 15 s; SenseNode 绝处逢生 = any of them that hits
// brings a used 第六感 back, on the card's own 180 s cooldown. 死线轰击 fires copies with their own attack ids, so it feeds neither.
constexpr U32 StakeNode=1264106,SenseNode=1264107,ChargedStake=700000001;
constexpr bool Stake(U32 id) noexcept {return id==ChargedStake||id==700000006||id==700000016;}
struct Timer {
 Time next{};
 bool Enter(Time t,Time period) noexcept {if(t<next)return false;next=t+period;return true;}
};
struct Sense {
 bool ready{},spent{},pending{};unsigned kills{};Timer cd{};
 bool Observe(bool armed,bool inactive) noexcept {
  const bool used=ready&&!armed&&inactive;
  if(armed){ready=true;spent=false;kills=0;pending=false;}
  else if(inactive){ready=false;spent=true;}
  return used;
 }
 void Earn(bool crit,bool kill) noexcept {
  if(!spent)return;
  if(kill&&kills<8)++kills;
  if(crit||kills>=8)pending=true;
 }
 // The tree node : only a stake that lands with 第六感 used up and the cooldown over counts. Saving it up, as Earn does for the
 // card, gave 第六感 back at the end of the cooldown with no stake and started the next 180 s then.
 bool Strike(Time now) noexcept {if(!spent||now<cd.next)return false;pending=true;return true;}
 bool Due(Time now) const noexcept {return spent&&pending&&now>=cd.next;}
 bool Recover(Time now) noexcept {
  if(!spent||!pending||!cd.Enter(now,180000))return false;
  pending=spent=false;kills=0;return true;
 }
};
inline UP Module(UP p,UP slot) noexcept {
 const UP r=Read<UP>(p+0x1b8),m=r?Read<UP>(r+slot):0;
 return m&&Read<UP>(m+8)==p?m:0;
}

inline Sense progress{};
inline std::atomic<UP> local{},poised{};
inline std::atomic<unsigned> earned{};
constexpr unsigned CritBit=0x10000u,ChargedBit=0x20000u;
inline std::atomic<UP> broke{};   // the player whose stake just broke a stance
inline Timer stakeCd{};
struct Stance {UP slot{};float value{};U8 broken{};};
inline Stance ReadStance(UP enemy) noexcept {
 const UP r=Read<UP>(enemy+0x1b8),s=r?Read<UP>(r+0x40):0;
 return s&&Read<UP>(s+8)==enemy?Stance{s,Read<float>(s+0x10),Read<U8>(s+0x20)}:Stance{};
}
inline bool Broken(const Stance& a,const Stance& b) noexcept {
 return a.slot&&a.slot==b.slot&&a.value>0&&!a.broken&&b.value<=0&&b.broken==1;
}
// Before settlement: only for the local player's own stake with the node on.
inline Stance StakeBefore(UP p,UP enemy,UP hit) noexcept {
 if(!p||p!=local.load()||!enemy||!hit||Read<U32>(hit+0x44)!=1||!Stake(Read<U32>(hit+0x40))||!HasAbility(p,StakeNode))return {};
 return ReadStance(enemy);
}
inline void StakeAfter(UP p,UP enemy,const Stance& before) noexcept {
 if(before.slot&&p==local.load()&&Broken(before,ReadStance(enemy)))broke.store(p);
}
inline U32 generation{},removed{};
inline void Hit(const resolve_observer_policy::Evidence& e,Time,bool senseOnly=false) noexcept {
 if(!e.attacker||e.attacker!=local.load()||e.domain!=1||!e.attack||
    (e.after.hp>=e.before.hp&&Read<int>(e.hitData+0x280)<=0))return;
 if(Stake(e.attack)&&HasAbility(e.attacker,SenseNode)){
  // The charge may be spent between a hit and Frame. Do not bank an earlier hit.
  const UP m=Module(e.attacker,0x1a0);
  if(m&&Read<U8>(m+0x10,255)==0)earned.fetch_or(ChargedBit);
 }
 if(senseOnly||!HasAbility(e.attacker,Card))return;
 if(Read<U8>(e.hitData+0x121)==2)earned.fetch_or(CritBit);
 if(!e.after.hp&&e.before.hp)earned.fetch_add(1);
}
inline bool Valid(UP m,UP p,UP slot,UP vt) noexcept {
 return m&&p&&p==LocalPlayer()&&Read<UP>(p)==imageBase+sinner_native::PlayerVtable
    &&m==Module(p,slot)&&Read<UP>(m)==imageBase+vt;
}
inline float __fastcall Tough(UP m){
 const float f=Fn<float(__fastcall*)(UP)>(0x498810)(m);
 const UP p=poised.load();
 return p&&Valid(m,p,0x48,0x2c14ed0)&&HasAbility(p,Card)&&HasAbility(p,8974112)?f+.8f:f;
}
inline void Poise(UP p,bool on) noexcept {
 if(!on&&poised.load()!=p)return;
 if(on&&poised.load()==p)return;
 const UP m=Module(p,0x48);
 if(!on)poised=0;
 if(!Valid(m,p,0x48,0x2c14ed0))return;
 __try {if(on)poised=p;*reinterpret_cast<volatile U8*>(m+0x2d)=1;}
 __except(EXCEPTION_EXECUTE_HANDLER){poised=0;}
}
inline std::atomic<UP> swift{};   //  落叶丹恩的盟誓 (JumpCards.inc): this player while an empowered weapon skill runs
constexpr float Pace(bool sense,bool art) noexcept {return (sense?1.08f:1.f)*(art?1.3f:1.f);}
inline bool Speed(UP m,UP p,float& saved) noexcept {
 const UP q=swift.load();const bool art=q&&Valid(m,q,0x28,0x2c0fef0);
 const bool sense=p&&Valid(m,p,0x28,0x2c0fef0)&&HasAbility(p,Card)&&HasAbility(p,8974125);
 if(!sense&&!art)return false;
 if(art)p=q;
 __try {
  auto& rate=*reinterpret_cast<volatile float*>(m+0x15c0);
  saved=rate;if(!(saved>0&&saved<100.f)||!Valid(m,p,0x28,0x2c0fef0))return false;
  rate=saved*Pace(sense,art);return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline void RestoreSpeed(UP m,float saved) noexcept {
 __try{*reinterpret_cast<volatile float*>(m+0x15c0)=saved;}
 __except(EXCEPTION_EXECUTE_HANDLER){Log("HERO_A_SKIP|restore");}
}
inline void __fastcall Move(UP m){
 const auto step=Fn<void(__fastcall*)(UP)>(0x4051a0);
 float saved{};
 if(!Speed(m,local.load(),saved)){step(m);return;}
 __try{step(m);}__finally{RestoreSpeed(m,saved);}
}
inline void Install(U8* memory,UP start,std::vector<Patch>& patches) {
 struct Call {UP rva,dest,hook;};
 const Call calls[]={
  {0x4987e0,0x498810,UP(&Tough)},
  {0x3e2cba,0x4051a0,UP(&Move)}
 };
 std::vector<Patch> temp;
 UP offset=0xe680;
 for(const auto& c:calls){
  U8 expected[5]={0xe8};const auto delta=int(c.dest)-int(c.rva)-5;
  memcpy(expected+1,&delta,4);
  if(!ExactGuard(c.rva,expected,5)||Read<UP>(start+offset)||Read<UP>(start+offset+8)){
   Log("HERO_A_SKIP|site=%llx|offset=%llx",c.rva,offset);return;
  }
  Code relay;relay.absolute(c.hook);
  auto patch=JumpPatch(imageBase+c.rva,expected,5,start+offset);
  if(!patch.address||relay.b.size()>16)return;
  patch.after[0]=0xe8;temp.push_back(patch);
  memcpy(memory+offset,relay.b.data(),relay.b.size());offset+=16;
 }
 patches.insert(patches.end(),temp.begin(),temp.end());
 reward_eligibility::card_ready::mask.fetch_or(reward_eligibility::card_ready::Sense);
}

inline void Refill(UP mod) noexcept {
 if(!mod)return;
 __try{
  auto& cur=*reinterpret_cast<std::int8_t*>(mod+0x20);
  const auto cap=Read<std::int8_t>(mod+0x21);
  if(cur>=0&&cur<cap&&cap<=99){cur=cap;*reinterpret_cast<float*>(mod+0x24)=0;}
 }__except(EXCEPTION_EXECUTE_HANDLER){}
}
// 技艺 cooldown forward by `seconds`, 绝招 gauge up by `gauge` of its maximum.
inline void Refund(UP mod,float seconds,float gauge) noexcept {
 if(!mod)return;
 __try{
  auto& g=*reinterpret_cast<float*>(mod+0x14);const float top=Read<float>(mod+0x18);
  if(g>=0&&top>0&&top<1.e7f){skillcharge::b2b::Count(mod,gauge*100.f,true);if(g<top)g=(std::min)(top,g+top*gauge);}
  auto& cur=*reinterpret_cast<std::int8_t*>(mod+0x20);const auto cap=Read<std::int8_t>(mod+0x21);
  auto& elapsed=*reinterpret_cast<float*>(mod+0x24);const float need=Read<float>(mod+0x28);
  if(cur<0||cur>=cap||cap>99||!(need>.001f&&need<600&&elapsed>=0&&elapsed<=need+1))return;
  float t=elapsed+seconds;
  while(t>=need&&cur<cap){++cur;t-=need;}
  elapsed=cur==cap?0.f:t;
 }__except(EXCEPTION_EXECUTE_HANDLER){}
}
// The game keeps 第六感 as a charge count in the module at [p+0x1b8]+0x1a0 (+0x10) and puts 700600 (count > 0) or 700601 (0) back
// from it every frame (0x4433c0, ids from PlayerCommonParam +0x124/+0x128), so adding 700600 alone is undone a frame later (v1).
// 0x443250 is the refill a grace and a respawn use: count 1 for 追踪者 plus the copy in the player data (+0xda). 0x443080 spends it.
constexpr U8 RefillBytes[]={0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0xd9,0xc6,0x41,0x10,0x00,0xe8,0xbe,0x8e,0xfe,0xff,0x48,0x8b,0xc8,0x48,0x8b,0x10,0xff,0x92,0x78,0x01,0x00,0x00,0x3c,0x01};
inline Time backAt{};inline bool rechargeSkip{};
inline bool Recharge(UP p) noexcept {
 const UP m=Module(p,0x1a0);
 if(!Valid(m,p,0x1a0,0x2c12148)||!ExactGuard(0x443250,RefillBytes,sizeof RefillBytes))return false;
 __try{Fn<void(__fastcall*)(UP)>(0x443250)(m);}__except(EXCEPTION_EXECUTE_HANDLER){return false;}
 return Read<U8>(m+0x10)==1;
}
inline void Frame(UP p,Time now) noexcept {
 const U32 gen=ability_roots::session.load(),gone=ability_roots::senseRemovals.load();
 if(generation!=gen||removed!=gone){
  progress={};generation=gen;removed=gone;earned=0;local=0;broke=0;stakeCd={};backAt=0;
 }
 if(!p||!Live(p)||Read<U8>(p+0x710,255)!=0){
  if(p)Poise(p,false);
  local=0;earned=0;broke=0;progress.ready=false;return;
 }
 const U32 ids[]={Card,700600,700601,8974111,8974112,StakeNode,SenseNode};U8 have[7]{};
 if(!Present(p,ids,7,have,nullptr))return;
 const bool wylder=Read<U8>(Read<UP>(p+0x5a0)+0xc7)==1,card=wylder&&have[0],node=wylder&&have[6];
 if(!card){
  if(have[3])Remove(p,8974111,"sense",true);
  if(have[4])Remove(p,8974112,"sense",true);
  Poise(p,false);
  if(!wylder||(!node&&!have[5])){local=0;earned=0;broke=0;progress.ready=false;return;}
 }
 local=p;
 if(broke.exchange(0)==p&&have[5]&&stakeCd.Enter(now,15000)){Refund(skillcharge::Module(p),3.f,.2f);Log("WYLDER_STAKE_BREAK|refund=1");}
 if(!card&&!node){earned=0;progress.ready=false;return;}
 const unsigned e=earned.exchange(0);
 if(card&&(e&CritBit))progress.Earn(true,false);
 const U8 charge=Read<U8>(Module(p,0x1a0)+0x10);
 // Process this frame's ready -> empty transition before consuming the hit.
 const bool used=progress.Observe(have[1]!=0,have[2]!=0);
 if(node&&!charge&&(e&ChargedBit)){
  const bool counts=progress.Strike(now);
  Log("WYLDER_SENSE_STAKE|charge=%d|counts=%d|wait=%llu",int(charge),counts?1:0,progress.cd.next>now?progress.cd.next-now:0);
 }
 if(card)for(unsigned i=0;i<(std::min)(8u,e&65535u);++i)progress.Earn(false,true);
 if(card){
 if(used){Refill(skillcharge::Module(p));Apply(p,8974112,"sense",true);}
 Poise(p,used||have[4]);
 if(have[1]!=have[3]){
  if(have[1])Apply(p,8974111,"sense",true);
  else Remove(p,8974111,"sense",true);
 }
 }
 if(backAt&&now>=backAt){Log("WYLDER_SENSE_HELD|ready=%d|charge=%d",have[1]?1:0,int(Read<U8>(Module(p,0x1a0)+0x10)));backAt=0;}
 if(!have[1]&&have[2]&&!charge&&progress.Due(now)){   // a charge still there never costs the cooldown
  if(Recharge(p)){progress.Recover(now);backAt=now+1000;Log("WYLDER_SENSE_BACK|card=%d|node=%d",card?1:0,node?1:0);}
  else if(!rechargeSkip){rechargeSkip=true;Log("HERO_A_SKIP|recharge");}
 }
}
#ifdef NATIVE_SELFTEST
inline bool Test() noexcept {
 Sense a{};
 if(a.Observe(true,false)||!a.Observe(false,true)||a.Observe(false,true))return false;
 for(int i=0;i<7;++i)a.Earn(false,true);
 if(a.Due(1000))return false;
 a.Earn(false,true);if(!a.Recover(1000))return false;
 a.Observe(true,false);a.Observe(false,true);a.Earn(true,false);
 if(a.Due(180999)||!a.Due(181000)||!a.Recover(181000))return false;
 alignas(8) U8 mod[64]{};mod[0x21]=2;Refill(UP(mod));if(mod[0x20]!=2)return false;
 Sense b{};b.Observe(true,false);b.Observe(false,true);b.Earn(true,false);if(!b.Recover(1000)||b.Observe(false,true)||b.Due(999999)||b.Observe(true,false)||!b.Observe(false,true))return false;   // the game puts 700600 back a frame after the refill
 Sense same{};same.Observe(true,false);
 if(!same.Observe(false,true)||!same.Strike(500)||!same.Recover(500)||same.cd.next!=180500)return false;
 Sense n{};n.Observe(true,false);if(n.Strike(1000)||n.pending)return false;   // 第六感 there: nothing happens, no cooldown
 n.Observe(false,true);if(!n.Strike(2000)||!n.Recover(2000))return false;
 n.Observe(true,false);n.Observe(false,true);if(n.Strike(100000)||n.Due(182000))return false;   // cooling down: not saved up
 n.Observe(true,false);if(n.Strike(190000)||n.cd.next!=182000)return false;
 n.Observe(false,true);if(!n.Strike(200000)||!n.Recover(200000)||n.cd.next!=380000)return false;
 if(!Stake(ChargedStake)||!Stake(700000006)||!Stake(700000016)||Stake(1262767)||Stake(700000002))return false;
 if(!Broken({8,40.f,0},{8,0.f,1})||Broken({8,40.f,0},{8,12.f,0})||Broken({8,0.f,1},{8,0.f,1})||Broken({8,40.f,0},{16,0.f,1})||Broken({},{}))return false;
 alignas(8) U8 sk[64]{};auto f=[&](int o)->float&{return *reinterpret_cast<float*>(sk+o);};
 f(0x14)=90.f;f(0x18)=100.f;sk[0x20]=0;sk[0x21]=2;f(0x24)=6.f;f(0x28)=8.f;Refund(UP(sk),3.f,.2f);
 if(f(0x14)!=100.f||sk[0x20]!=1||f(0x24)!=1.f)return false;
 f(0x14)=10.f;Refund(UP(sk),3.f,.2f);if(f(0x14)!=30.f||sk[0x20]!=1||f(0x24)!=4.f)return false;
 f(0x24)=7.f;Refund(UP(sk),3.f,.2f);if(sk[0x20]!=2||f(0x24)!=0.f)return false;
 Timer cd{};if(!cd.Enter(1000,15000)||cd.Enter(15999,15000)||!cd.Enter(16000,15000))return false;
 if(Pace(true,false)!=1.08f||Pace(false,true)!=1.3f||Pace(false,false)!=1.f||swift.load())return false;
 puts("HERO_A_PASS|sense|refill|eight_kills|crit|pending|cooldown|node_not_saved_up|stake_ids|stance_break|refund");return true;
}
#endif
} // namespace hero_a
