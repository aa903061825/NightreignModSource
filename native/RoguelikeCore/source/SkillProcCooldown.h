#pragma once
// 技艺辉剑 / 技艺雷击  on the same enemy at most once per 0.3 s and 1 s
// (8972860/861/864/865) is permanent and has no interval, so every hit of a skill put a payload on its victim: 狼袭 with its 14 orbs, 15 on one
// enemy. A params interval sits on the victim and would be shared by the whole room, so the clock is here, where a settled hit puts its effects
// on the victim (calls to 0x3C80A0), only for the local player's hits, one clock per enemy and card. Two calls: 0x43C8ED adds what the attacker's
// listeners give (every normal skill), 0x43C76D the rows the attack or its bullet names itself (执行者's 玛莲妮亚 slashes, Bullet 9778000..
// spEffectId0/1, 15 hits). A teammate's payload arrives already gated by their own machine.
// for damage nor for friend or foe, so the hit itself is read here (Judge): 暖火 touches allies and enemies every 0.5 s for 15 s without hurting.
namespace skill_proc_cooldown {
inline constexpr U32 ApplyRva=0x3C80A0;
struct Site {U32 rva;std::array<U8,14> bytes;unsigned size;constexpr U32 call() const noexcept {return rva+size-5;}};
inline constexpr Site Sites[]={
 {0x43C8E5,{0x45,0x33,0xC9,0x4D,0x8B,0xC7,0x8B,0xD6,0xE8,0xAE,0xB7,0xF8,0xFF},13},        // xor r9d,r9d; mov r8,r15; mov edx,esi; call 0x3C80A0
 {0x43C764,{0x45,0x33,0xC9,0x4C,0x8B,0x45,0x50,0x8B,0xD7,0xE8,0x2E,0xB9,0xF8,0xFF},14}};  // xor r9d,r9d; mov r8,[rbp+50]; mov edx,edi; call 0x3C80A0
constexpr bool CallsApply(const Site& s) noexcept {
 const unsigned n=s.size;const U32 rel=U32(s.bytes[n-4])|U32(s.bytes[n-3])<<8|U32(s.bytes[n-2])<<16|U32(s.bytes[n-1])<<24;
 return s.bytes[n-5]==0xE8&&s.rva+n+rel==ApplyRva;
}
static_assert(Sites[0].call()==0x43C8ED&&Sites[1].call()==0x43C76D&&CallsApply(Sites[0])&&CallsApply(Sites[1]));
inline constexpr UP Relay=0x7C00;inline constexpr std::size_t RelayLimit=0x20;
// The relay puts R14, the hit, into the caller's slot [rsp+0x68] (nothing in 0x43BE60 uses it), which the hook sees as its 14th argument.
using ApplyFn=UP(__fastcall*)(void*,int,void*,U8,void*,void*,U8,U8,U8,U8,U8,U8,U32);   // the 13 arguments of 0x3C80A0 (SinnerNative.h SourcedApplyRva)
enum Card : int {None=-1,Glint=0,Lightning=1};
inline constexpr std::uint64_t Cooldown[]={300,1000};   // ms, by Card
constexpr Card CardOf(int payload) noexcept {return payload==8972870||payload==8972871?Glint:payload==8972874||payload==8972875?Lightning:None;}
// The hit: +0x40 attack, +0x44 its table (1 = AtkParam_Pc), +0x122 kind (3 = sorcery), +0x280 HP damage.
struct Blow {int attack{},table{-1},damage{};U8 kind{};};
inline Blow BlowOf(UP hit) noexcept {return hit?Blow{Read<int>(hit+0x40),Read<int>(hit+0x44,-1),Read<int>(hit+0x280),Read<U8>(hit+0x122)}:Blow{};}
constexpr bool In(int id,std::initializer_list<int> list) noexcept {for(int i:list)if(i==id)return true;return false;}
// 混合魔法's attacks: its own, 元素超载's copies (x0.7), 多重咏唱's copies.
constexpr bool Mix(int a) noexcept {return (a>=80000&&a<=82999)||(a>=9795060&&a<=9795068)||(a>=9795200&&a<=9795212)||In(a,{209808227,209808228,209808404,209808405,209808406,209808407,209809227,209809228,209809404,209809405,209809406,209809407});}
// The parts of it that go on by themselves take the cards' weaker rows  纯火 ground fire, 纯魔 follow-ups, 纯雷 / 引雷针 water, 怨火 contact, 吐息, 寒冷风暴.
constexpr bool Lasting(int a) noexcept {return In(a,{80002,80101,80201,81000,82100,82202,82210,82300,82310,82311,9795064,9795067,9795068,9795201,9795203,9795205,9795206,209808228,209808404,209808407,209809228,209809404,209809407});}
// The scans of a skill without damage (HKS RoguelikeAbilityRequestSelfOrNearby) carry their strike themselves; the listener doubled it.
constexpr bool OwnStrike(int a) noexcept {return a==89727200||a==89727300;}
constexpr bool Friend(U8 team) noexcept {return team==1||team==2||team==8||team==12||team==47;}   // BlaiddSummon.inc Friendly
// 0 = this hit strikes nobody, else the row it strikes with.
constexpr int Judge(int payload,const Blow& b,bool friendly) noexcept {
 if(b.table<0)return payload;
 const bool own=b.table==1;
 if(b.damage<=0&&(friendly||b.kind==3||(own&&Mix(b.attack))))return 0;
 if(own&&OwnStrike(b.attack))return 0;
 return own&&Lasting(b.attack)?(payload==8972870?8972871:payload==8972874?8972875:payload):payload;
}
struct Clock {std::uint64_t enemy{},at{};Card card{None};};
struct Clocks {
 std::array<Clock,128> list{};
 // true = this hit may strike, and the enemy's clock starts again. A strike that is held back does not restart it.
 bool Pass(std::uint64_t enemy,Card card,std::uint64_t now) noexcept {
  Clock* oldest=&list[0];
  for(auto& c:list){
   if(c.card==card&&c.enemy==enemy){if(now-c.at<Cooldown[card])return false;c.at=now;return true;}
   if(c.at<oldest->at)oldest=&c;
  }
  *oldest={enemy,now,card};return true;
 }
};
Clocks clocks{};SRWLOCK clockLock=SRWLOCK_INIT;std::atomic<bool> enabled{};std::atomic<unsigned> held{};
ApplyFn original{};
inline bool Allowed(UP enemy,int payload,UP attacker,UP local,std::uint64_t now) noexcept {
 const Card card=CardOf(payload);
 if(card==None||!enemy||!attacker||attacker!=local)return true;
 const auto handle=Read<std::uint64_t>(enemy+8);if(!handle)return true;
 AcquireSRWLockExclusive(&clockLock);const bool pass=clocks.Pass(handle,card,now);ReleaseSRWLockExclusive(&clockLock);
 return pass;
}
inline bool Gate(void* enemy,int& payload,void* attacker,UP hit) noexcept {
 if(CardOf(payload)==None||!enabled.load(std::memory_order_relaxed)||!installed.load(std::memory_order_acquire))return true;
 const char* why="held";const Blow b=BlowOf(hit);
 __try {
  const UP e=reinterpret_cast<UP>(enemy);
  if(const int row=Judge(payload,b,enemy==attacker||Friend(Read<U8>(e+0x74)));!row)why="no_strike";
  else {payload=row;if(Allowed(e,payload,reinterpret_cast<UP>(attacker),LocalPlayer(),GetTickCount64()))return true;}
 }__except(EXCEPTION_EXECUTE_HANDLER){enabled=false;return true;}
 if(held.fetch_add(1)<16)Log("SKILL_PROC_COOLDOWN|payload=%d|%s=1|attack=%d|kind=%u|damage=%d",payload,why,b.attack,static_cast<unsigned>(b.kind),b.damage);
 return false;
}
UP __fastcall Hook(void* enemy,int payload,void* attacker,U8 a4,void* a5,void* a6,U8 a7,U8 a8,U8 a9,U8 a10,U8 a11,U8 a12,U32 a13,UP hit) {
 return Gate(enemy,payload,attacker,hit)?original(enemy,payload,attacker,a4,a5,a6,a7,a8,a9,a10,a11,a12,a13):0;   // the caller reads nothing back
}
inline Code RelayCode(UP target) {Code c;c.bytes({0x4C,0x89,0x74,0x24,0x70});c.absolute(target);return c;}   // mov [rsp+70],r14; jmp target
bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 for(const auto& s:Sites)if(!ExactGuard(s.rva,s.bytes.data(),s.size)){Log("SKILL_PROC_COOLDOWN_DISABLED|guard=%x",s.call());return false;}
 for(std::size_t i=0;i<RelayLimit;++i)if(memory[Relay+i]){Log("SKILL_PROC_COOLDOWN_DISABLED|relay_busy");return false;}
 const Code relay=RelayCode(reinterpret_cast<UP>(&Hook));if(relay.b.size()>RelayLimit)return false;
 std::array<Patch,2> made{};
 for(std::size_t i=0;i<made.size();++i){const auto& s=Sites[i];made[i]=JumpPatch(imageBase+s.call(),s.bytes.data()+s.size-5,5,start+Relay);if(!made[i].address)return false;made[i].after[0]=0xE8;}
 memcpy(memory+Relay,relay.b.data(),relay.b.size());for(auto& p:made)patches.push_back(p);
 original=Fn<ApplyFn>(ApplyRva);enabled=true;
 Log("SKILL_PROC_COOLDOWN_READY|calls=2|glint_ms=%u|lightning_ms=%u|per_enemy=1|local_hits_only=1",static_cast<unsigned>(Cooldown[Glint]),static_cast<unsigned>(Cooldown[Lightning]));return true;
}
#ifdef NATIVE_SELFTEST
namespace test {
unsigned calls{};bool wrong{};
UP __fastcall Native(void* e,int p,void* a,U8 a4,void* a5,void* a6,U8 a7,U8 a8,U8 a9,U8 a10,U8 a11,U8 a12,U32 a13){
 ++calls;if(!e||!p||!a||a4!=4||a5!=e||a6!=a||a7!=7||a8!=8||a9!=9||a10!=10||a11!=11||a12!=12||a13!=0x10)wrong=true;return 77;}
inline std::array<UP,14> seen{};
UP __fastcall Fourteen(void* e,int p,void* a,U8 a4,void* a5,void* a6,U8 a7,U8 a8,U8 a9,U8 a10,U8 a11,U8 a12,U32 a13,UP hit){
 seen={reinterpret_cast<UP>(e),UP(U32(p)),reinterpret_cast<UP>(a),a4,reinterpret_cast<UP>(a5),reinterpret_cast<UP>(a6),a7,a8,a9,a10,a11,a12,a13,hit};return 0;}
}
inline int RelayProbe(void* hit,void* enemy,void* attacker) noexcept {
 auto* page=static_cast<U8*>(VirtualAlloc(nullptr,0x1000,MEM_COMMIT|MEM_RESERVE,PAGE_EXECUTE_READWRITE));if(!page)return 11;
 const Code relay=RelayCode(reinterpret_cast<UP>(&test::Fourteen));memcpy(page+0x200,relay.b.data(),relay.b.size());
 // push r14; sub rsp,0x80 (aligned); r14 = hit; a5..a13 at +0x20..+0x60 as in 0x43C8AD..0x43C8E0; call relay; add rsp,0x80; pop r14; ret
 Code c;c.bytes({0x41,0x56,0x48,0x81,0xEC,0x80,0,0,0,0x49,0xBE});c.u64(reinterpret_cast<UP>(hit));
 const auto slot=[&](U8 at,UP v){c.bytes({0x48,0xB8});c.u64(v);c.bytes({0x48,0x89,0x44,0x24,at});};
 slot(0x20,0x1111);slot(0x28,0x2222);for(int i=0;i<6;++i)slot(U8(0x30+8*i),UP(7+i));slot(0x60,0x10);slot(0x68,0xDEAD);
 c.bytes({0x48,0xB9});c.u64(reinterpret_cast<UP>(enemy));c.bytes({0xBA});c.u32(8972870);c.bytes({0x49,0xB8});c.u64(reinterpret_cast<UP>(attacker));c.bytes({0x45,0x33,0xC9});
 c.bytes({0x48,0xB8});c.u64(reinterpret_cast<UP>(page+0x200));c.bytes({0xFF,0xD0,0x48,0x81,0xC4,0x80,0,0,0,0x41,0x5E,0xC3});
 if(c.b.size()>0x200){VirtualFree(page,0,MEM_RELEASE);return 12;}memcpy(page,c.b.data(),c.b.size());FlushInstructionCache(GetCurrentProcess(),page,0x1000);
 test::seen={};reinterpret_cast<void(*)()>(page)();VirtualFree(page,0,MEM_RELEASE);
 const std::array<UP,14> want{reinterpret_cast<UP>(enemy),8972870,reinterpret_cast<UP>(attacker),0,0x1111,0x2222,7,8,9,10,11,12,0x10,reinterpret_cast<UP>(hit)};
 return test::seen==want?0:13;
}
inline int SelfTest() noexcept {
 static_assert(CardOf(8972870)==Glint&&CardOf(8972871)==Glint&&CardOf(8972874)==Lightning&&CardOf(8972875)==Lightning);
 static_assert(CardOf(8972869)==None&&CardOf(8972872)==None&&CardOf(8972873)==None&&CardOf(8972876)==None&&CardOf(0)==None&&CardOf(-1)==None);
 Clocks c{};
 // one skill, three enemies in the same frame: all are struck, and each by both cards
 for(std::uint64_t e:{11ull,12ull,13ull})for(Card k:{Glint,Lightning})if(!c.Pass(e,k,1000))return 1;
 for(std::uint64_t e:{11ull,12ull,13ull})for(Card k:{Glint,Lightning})if(c.Pass(e,k,1000)||c.Pass(e,k,1299))return 2;
 for(std::uint64_t e:{11ull,12ull,13ull})if(c.Pass(e,Lightning,1300)||c.Pass(e,Lightning,1999))return 9;
 if(!c.Pass(11,Glint,1300)||c.Pass(11,Glint,1599)||!c.Pass(12,Glint,1599)||!c.Pass(11,Glint,1600)||!c.Pass(11,Lightning,2000)||c.Pass(11,Lightning,2999)||!c.Pass(11,Lightning,3000))return 3;
 // a hit every 50 ms for three seconds: ten strikes, held hits do not push the next one back
 {Clocks d{};int n=0;for(std::uint64_t t=5000;t<8000;t+=50)n+=d.Pass(21,Glint,t);if(n!=10)return 4;n=0;for(std::uint64_t t=5000;t<8000;t+=50)n+=d.Pass(21,Lightning,t);if(n!=3)return 4;}
 // more enemies than clocks: the oldest goes, the newest are still held
 {Clocks d{};for(std::uint64_t e=1;e<=200;++e)if(!d.Pass(e,Glint,9000+e))return 5;if(d.Pass(200,Glint,9201)||d.Pass(100,Glint,9201)||!d.Pass(1,Glint,9201))return 6;}
 // who hits what: another player's hit and every other effect go through untouched
 alignas(16) std::array<U8,0x40> foe{},me{},mate{};const std::uint64_t id=0x1234500007ull;memcpy(foe.data()+8,&id,8);
 const UP f=reinterpret_cast<UP>(foe.data()),m=reinterpret_cast<UP>(me.data()),o=reinterpret_cast<UP>(mate.data());clocks={};
 if(!Allowed(f,8972870,m,m,20000)||Allowed(f,8972871,m,m,20100)||!Allowed(f,8972870,o,m,20100)||!Allowed(f,8972860,m,m,20100)||!Allowed(f,8972874,m,m,20100)||!Allowed(f,8972870,m,m,20300))return 7;
 // which hits strike, and with which row
 static_assert(Mix(80000)&&Mix(82310)&&Mix(9795060)&&Mix(9795212)&&!Mix(79999)&&!Mix(83000)&&!Mix(690000000)&&!Lasting(80000)&&!Lasting(81005)&&!Lasting(82010)&&Lasting(81000));
 static_assert(Judge(8972870,{},true)==8972870);                                   // no hit to read: as before
 static_assert(Judge(8972870,{600000000,1,500,2},false)==8972870&&Judge(8972874,{600000150,1,0,2},false)==8972874);   // other heroes' skills, also those that deal nothing
 static_assert(Judge(8972874,{81200,1,0,3},false)==0&&Judge(8972874,{81200,1,0,3},true)==0&&Judge(8972874,{81201,1,0,0},true)==0&&Judge(8972870,{690000003,1,0,2},true)==0);   // 暖火; anything friendly
 static_assert(Judge(8972870,{690000000,1,0,3},false)==0&&Judge(8972870,{690000000,1,0,2},false)==8972870);
 static_assert(Judge(8972870,{80000,1,300,3},false)==8972870&&Judge(8972870,{80002,1,40,3},false)==8972871&&Judge(8972874,{81000,1,40,3},false)==8972875&&Judge(8972875,{81000,1,40,3},false)==8972875);
 static_assert(Judge(8972874,{80002,0,40,3},false)==8972874);                      // another table's row of the same number
 static_assert(Judge(8972874,{89727300,1,114,2},false)==0&&Judge(8972870,{89727200,1,0,2},false)==0);
 alignas(16) static std::array<U8,0x2C8> blow{};{const int atk=80002,table=1,hurt=40;memcpy(blow.data()+0x40,&atk,4);memcpy(blow.data()+0x44,&table,4);memcpy(blow.data()+0x280,&hurt,4);blow[0x122]=3;}
 if(const Blow b=BlowOf(reinterpret_cast<UP>(blow.data()));b.attack!=80002||b.table!=1||b.damage!=40||b.kind!=3)return 10;
 // the relay: the real bytes, called like the settlement calls them; the hit arrives as the 14th argument, all others where they were
 {const auto got=RelayProbe(blow.data(),foe.data(),me.data());if(got)return got;}
 // the hook hands all thirteen arguments on
 clocks={};const auto saved=original;original=&test::Native;test::calls=0;test::wrong=false;
 const UP r=Hook(foe.data(),8330700,me.data(),4,foe.data(),me.data(),7,8,9,10,11,12,0x10,0);original=saved;
 if(r!=77||test::calls!=1||test::wrong)return 8;
 std::printf("SKILL_PROC_COOLDOWN_PASS|glint=300|lightning=1000|mix=1|friends_untouched=1|relay_hit=1|per_enemy=1|per_card=1|other_effects_untouched=1|real_game=0\n");return 0;
}
#endif
}
