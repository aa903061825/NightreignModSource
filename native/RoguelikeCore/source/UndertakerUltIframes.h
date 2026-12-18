#pragma once
// NightCurse 血债血偿.
// The 绝招's i-frames are the TAE type-0 flag 146 over the whole clip (no condition field, re-set every update). The flag
// setter's 146-only case at 0x40E4E9 is detoured: an actor listed in the table gets bit 59 cleared and skips the stock
// OR; everyone else takes the stock path unchanged. The relay, table and guards are the sinner runtime's
// (core-sy9 SinnerInvasion.h UltRelay / PrepareUltIframes / UltIframesOff, tested
// in game), so a merged Core keeps one owner of this site: there, Tick just registers into the sinner table.
// Listing the player while the node marker is on would suppress invincibility on every Ultimate Art. Limit it to
// the free one: the player is listed from the tick the 血债血偿 window is spent until that 绝招's look state ends. HKS
// UndertakerBeginUltimate clears the window 1260049 and the token 709300 together at every cast; when the window runs out
// on its own the token (4 s, re-added while the window is on) is still up. The look state 1260139 / 1260140 (4.5 s) is put
// on by NCUTUltStart in that same call. Damage to a player is resolved on its own machine, so the local list is the one
// that matters. UT_DEBT logs the window / token / cooldown / look bits as they change (a run shows whether a bleed opened
// the window at all).
namespace undertaker_ult_iframes {
inline constexpr int DebtNode=1260035;   //夜咒送葬者天赋「血债血偿」已点亮 (flag 7463)
inline constexpr int DebtWindow=1260049,FreeToken=709300,DebtCooldown=1260009;   // HKS NCUTSelfBled / NCUTFormTick
inline constexpr int UltLookGold=1260139,UltLookCrimson=1260140;                 // HKS NCUTUltStart, every 绝招, 4.5 s
inline constexpr std::uint64_t LookWaitMs=500,DebtUltMaxMs=6000;
//  merged Core (联机: tree + 遗物 + 罪人): the sinner runtime owns 0x40E4E9 and the 0xF000 relay; this is its table.
using sinner_invasion::UltFlagSlots;using sinner_invasion::ultFlagTable;using sinner_invasion::UltIframesOff;
inline std::atomic<bool> prepared{};
inline UP registered{};
inline UP watched{};               // the player the bits below belong to
inline U8 debtBits{0xFF};          // window | token<<1 | cooldown<<2 | look<<3; 0xFF = not read yet
inline std::uint64_t debtSince{};  // the free 绝招 started (0 = none)
inline bool lookSeen{};
inline unsigned debtLines{};
#ifdef NATIVE_SELFTEST
inline bool fixtureClock{};inline std::uint64_t fixtureNow{};
#endif
inline std::uint64_t Now() noexcept {
#ifdef NATIVE_SELFTEST
 if(fixtureClock)return fixtureNow;
#endif
 return GetTickCount64();
}
// No patch of its own: the sinner relay (SinnerInvasion.h PrepareUltIframes) does the work once it is committed.
inline bool Prepare(U8*,UP,std::vector<Patch>&) noexcept {
 prepared.store(true);Log("UT_ULT_IFRAMES_PREPARED|shared=sinner_table|free_ult_only=1");return true;
}
// Is the free 绝招 on? Updates the bits and the start / end of the free 绝招 for this tick.
inline bool DebtUlt(UP player) noexcept {
 if(player!=watched){watched=player;debtBits=0xFF;debtSince=0;lookSeen=false;}
 const bool lit=player&&private_trance::Marked(player,DebtNode);
 if(!lit){debtBits=0xFF;debtSince=0;return false;}
 const auto has=[player](int id){return private_trance::Marked(player,id);};
 const bool window=has(DebtWindow),token=has(FreeToken),cooldown=has(DebtCooldown),look=has(UltLookGold)||has(UltLookCrimson);
 const U8 bits=static_cast<U8>((window?1:0)|(token?2:0)|(cooldown?4:0)|(look?8:0));
 const std::uint64_t now=Now();
 if(bits!=debtBits&&debtLines++<96)Log("UT_DEBT|window=%d|token=%d|cooldown=%d|ult_look=%d",window,token,cooldown,look);
 // spent = the window and the token went in the same tick (a window that runs out leaves its token up)
 if(debtBits!=0xFF&&(debtBits&1)&&!window&&!token){debtSince=now?now:1;lookSeen=false;Log("UT_DEBT_ULT|start");}
 debtBits=bits;
 if(!debtSince)return false;
 if(look)lookSeen=true;
 const std::uint64_t age=now-debtSince;
 if((lookSeen&&!look)||age>DebtUltMaxMs||(!lookSeen&&age>LookWaitMs)){
  Log("UT_DEBT_ULT|end|ms=%llu|look_seen=%d",static_cast<unsigned long long>(age),lookSeen);debtSince=0;return false;
 }
 return true;
}
// Game update thread, once a frame after LOCAL_READY: list the local player while its free 绝招 is on.
inline void Tick(UP player) noexcept {
 if(!prepared.load()||!sinner_invasion::ultFlagHooked.load()||!private_trance::originalHas)return;
 const bool want=player&&DebtUlt(player);
 if(registered&&(registered!=player||!want)){(void)UltIframesOff(registered,false);Log("UT_ULT_IFRAMES|off|actor=%p",reinterpret_cast<void*>(registered));registered=0;}
 if(want&&registered!=player&&UltIframesOff(player,true)){registered=player;Log("UT_ULT_IFRAMES|on|actor=%p|free_ult=1",reinterpret_cast<void*>(player));}
}
#ifdef NATIVE_SELFTEST
inline UP fixtureMarkedActor{};
inline std::array<int,8> fixtureIds{};
inline void FixtureSet(std::initializer_list<int> ids) noexcept {fixtureIds={};std::size_t i=0;for(const int id:ids)if(i<fixtureIds.size())fixtureIds[i++]=id;}
inline bool __fastcall FixtureHas(void* actor,int id){
 if(reinterpret_cast<UP>(actor)!=fixtureMarkedActor||!id)return false;
 for(const int x:fixtureIds)if(x==id)return true;
 return false;
}
inline bool Listed(UP a) noexcept {for(auto s:ultFlagTable)if(s==a)return true;return false;}
inline int Fixtures() {
 // relay shape: 16 compares, stock path first, the selected path clears bit 59 and leaves through the epilogue
 const Code c=sinner_invasion::UltRelay(0x1000,0x2000,0x3000);
 if(c.b.size()>sinner_invasion::UltRelayLimit||c.b[0]!=0x51||c.b[1]!=0x48||c.b[2]!=0xb9){printf("UT_ULT_IFRAMES_FIXTURE_FAIL|relay_head\n");return 1;}
 const U8 clear[]={0x59,0x80,0x63,0x5f,0xf7};
 if(std::search(c.b.begin(),c.b.end(),std::begin(clear),std::end(clear))==c.b.end()){printf("UT_ULT_IFRAMES_FIXTURE_FAIL|clear_bit59\n");return 2;}
 const auto savedHas=private_trance::originalHas;const bool savedPrepared=prepared.load(),savedHooked=sinner_invasion::ultFlagHooked.load();
 private_trance::originalHas=&FixtureHas;prepared.store(true);sinner_invasion::ultFlagHooked.store(true);fixtureClock=true;fixtureNow=1000;
 const UP a=0x10000,b=0x20000;
 const auto step=[&](UP p,std::uint64_t ms){fixtureNow+=ms;Tick(p);};
 int rc=0;
 const auto fail=[&](const char* what,int code){if(!rc){printf("UT_ULT_IFRAMES_FIXTURE_FAIL|%s\n",what);rc=code;}};
 fixtureMarkedActor=a;
 // lit only: an ordinary 绝招 keeps its i-frames
 FixtureSet({DebtNode});step(a,16);FixtureSet({DebtNode,UltLookGold});step(a,16);
 if(Listed(a))fail("ordinary_ult",3);
 // bleed opens the window (+ token, cooldown); the cast spends window and token together, the look state comes on
 FixtureSet({DebtNode,DebtWindow,FreeToken,DebtCooldown});step(a,16);step(a,16);
 if(Listed(a))fail("window_only",4);
 FixtureSet({DebtNode,DebtCooldown,UltLookCrimson});step(a,16);
 if(!Listed(a)||registered!=a)fail("free_ult_listed",5);
 step(a,2000);step(a,2000);
 {U32 n=0;for(auto s:ultFlagTable)n+=s==a;if(n!=1)fail("idempotent",6);}
 FixtureSet({DebtNode,DebtCooldown});step(a,16);
 if(Listed(a)||registered)fail("look_end_unlists",7);
 // the next ordinary 绝招 (cooldown still on) keeps its i-frames
 FixtureSet({DebtNode,DebtCooldown,UltLookGold});step(a,16);
 if(Listed(a))fail("next_ult_ordinary",8);
 // a window that runs out on its own (token still up) is not a cast
 FixtureSet({DebtNode,DebtWindow,FreeToken});step(a,16);FixtureSet({DebtNode,FreeToken,UltLookGold});step(a,16);
 if(Listed(a))fail("window_timeout",9);
 // spent but no look state within 0.5 s: dropped
 FixtureSet({DebtNode,DebtWindow,FreeToken});step(a,16);FixtureSet({DebtNode});step(a,16);
 if(!Listed(a))fail("spent_wait",10);
 step(a,600);
 if(Listed(a))fail("no_look_drop",11);
 // 6 s cap
 FixtureSet({DebtNode,DebtWindow,FreeToken});step(a,16);FixtureSet({DebtNode,UltLookGold});step(a,16);
 step(a,3000);step(a,3100);
 if(Listed(a))fail("cap",12);
 // node off mid-ult, or the player changes: unlisted, and the other actor is never listed
 FixtureSet({DebtNode,DebtWindow,FreeToken});step(a,16);FixtureSet({DebtNode,UltLookGold});step(a,16);
 if(!Listed(a))fail("relist",13);
 FixtureSet({UltLookGold});step(a,16);
 if(Listed(a))fail("node_off",14);
 FixtureSet({DebtNode,DebtWindow,FreeToken});step(a,16);FixtureSet({DebtNode,UltLookGold});step(a,16);step(b,16);
 if(Listed(a)||Listed(b))fail("player_changed",15);
 for(auto& s:ultFlagTable)s=0;
 registered=0;watched=0;debtBits=0xFF;debtSince=0;lookSeen=false;debtLines=0;fixtureMarkedActor=0;fixtureIds={};fixtureClock=false;
 private_trance::originalHas=savedHas;prepared.store(savedPrepared);sinner_invasion::ultFlagHooked.store(savedHooked);
 if(rc)return rc;
 printf("UT_ULT_IFRAMES_FIXTURES_PASS\n");return 0;
}
#endif
}
