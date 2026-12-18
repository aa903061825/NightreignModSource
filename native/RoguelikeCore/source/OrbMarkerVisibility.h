#pragma once
#include <intrin.h>
// 4+ players, potential-ability orbs on a client in a session ([0x3C21EC8]+0xC == 6, the client
// test 5759E0 uses). nrsc wraps the display predicate 572C10 and hides the shares that fold onto
// this machine's owner bits but belong to someone else. Three native paths did not follow it
//(users, ):
// - Markers. 7D9560 -> 5726A0 walks the type-3 (+0x48) and type-2 (+0x58) reward lists and keeps
//   each resting group head near the player whose 2-bit owner equals PGD+8, without asking
//   572C10. A node now needs its orb object (+0xF0: made by 57B540, freed by 580B20) in every
//   session, and on a client also 572C10 (through nrsc): no marker where nothing is drawn or the
//   orb is not ours. Core's Abyss red transport records (owner 1, flags 0x40C0, never drawn:
//   AbyssRedRewardChoice.h) sit in the type-2 list for good and gave an empty marker.
// - Own number. 5726A0 compares that owner with PGD+8 unfolded, so #4..#6 never matched their own
//   orbs. On a client it now compares the folded number (4->2, 5->3, 6->2, the fold nrsc 7D8DC
//   applies to the owner bits); 572C10 then tells #4's orbs from #2's and #6's.
// - Orbs. An orb is made when its record is shown (insert 5803C0, landing 583240, refresh 57CE24)
//   and taken down only by a refresh or a group removal. A record nrsc hides after its orb is up
//   (recipient resolved late) kept an orb nobody here can pick (572D10 asks 572C10). The per-frame
//   walk of the same two lists in 578B80 now takes such an orb down with 5749E0, the call the
//   refresh paths make when 572C10 says no. It never makes an orb.
// Apart from that orb-object test, host, solo, other session states and a guard miss keep the
// native behaviour.
namespace orb_marker {
// Accept points of the two marker loops: mov rdx,[rbx+0x10]; lea r8,[rdi+0x78] (8 bytes), rdi = node, rbx = out vector.
struct Site {U32 rva,back,skip,relay;};
inline constexpr Site kSites[2]={{0x572835,0x57283D,0x572857,0xFE00},{0x572938,0x572940,0x57295A,0xFE40}};
// Own number: movzx esi,word [rax]; test rdi,rdi (6 bytes) at 572773, back to its je 572867.
inline constexpr U32 kOwnRva=0x572773,kOwnBack=0x572779;inline constexpr UP kOwnRelay=0xFE80;
// Per-frame walk: test word [rbx+0xCA],r15w (8 bytes, r15 = 0x800) before its je, rbx = node.
struct Frame {U32 rva,relay;};
inline constexpr Frame kFrames[2]={{0x578E18,0xFEC0},{0x578E51,0xFF00}};
inline constexpr UP kMarkerEnd=0xFEC0,End=0xFF40;   // near page after WeaponSell (..0xFD80) and merchant-sell X (..0xFDA0), checked zero
inline constexpr U32 kLoop3Rva=0x572780,kLoop2Rva=0x572890,kOwnLoadRva=0x57275E,kFrameLoopsRva=0x578DFE,kDespawnRva=0x5749E0;
inline constexpr U32 kClientState=6,kLogLines=60;
// 0x572780..0x572867
inline constexpr std::array<U8,231> kLoop3={0x80,0xBF,0xC8,0x00,0x00,0x00,0x03,0x0F,0x84,0xCA,0x00,0x00,0x00,0x0F,0xB7,0x87,0xCA,0x00,0x00,0x00,0x66,0xC1,0xE8,0x07,0x66,0x83,0xE0,0x03,0x0F,0x86,0xB5,0x00,0x00,0x00,0x48,0x83,0x7F,0x18,0x00,0x0F,0x85,0xAA,0x00,0x00,0x00,0x66,0x3B,0xF0,0x0F,0x85,0xA1,0x00,0x00,0x00,0x80,0xBF,0xF9,0x00,0x00,0x00,0x00,0x0F,0x85,0x94,0x00,0x00,0x00,0x0F,0x2F,0xFE,0x77,0x6D,0x4C,0x8D,0x87,0x94,0x00,0x00,0x00,0x48,0x8D,0x97,0x98,0x00,0x00,0x00,0x48,0x8D,0x4C,0x24,0x28,0xE8,0x50,0xED,0x0B,0x00,0x84,0xC0,0x74,0x73,0xF3,0x0F,0x10,0x5C,0x24,0x40,0xF3,0x0F,0x5C,0x5C,0x24,0x28,0xF3,0x0F,0x10,0x44,0x24,0x44,0xF3,0x0F,0x5C,0x44,0x24,0x2C,0xF3,0x0F,0x10,0x4C,0x24,0x48,0xF3,0x0F,0x5C,0x4C,0x24,0x30,0xF3,0x0F,0x10,0x54,0x24,0x4C,0xF3,0x0F,0x59,0xDB,0xF3,0x41,0x0F,0x5C,0xD1,0xF3,0x0F,0x59,0xC0,0xF3,0x0F,0x59,0xC9,0xF3,0x0F,0x58,0xD8,0xF3,0x0F,0x59,0xD2,0xF3,0x0F,0x58,0xD9,0xF3,0x0F,0x58,0xDA,0x44,0x0F,0x2F,0xC3,0x76,0x22,0x48,0x8B,0x53,0x10,0x4C,0x8D,0x47,0x78,0x48,0x3B,0x53,0x18,0x74,0x0C,0x41,0x8B,0x00,0x89,0x02,0x48,0x83,0x43,0x10,0x04,0xEB,0x08,0x48,0x8B,0xCB,0xE8,0x49,0xB2,0xFF,0xFF,0x48,0x8B,0x47,0x08,0x48,0x8B,0xF8,0x48,0x85,0xC0,0x0F,0x85,0x19,0xFF,0xFF,0xFF};
// 0x572890..0x572967
inline constexpr std::array<U8,215> kLoop2={0x0F,0xB7,0x87,0xCA,0x00,0x00,0x00,0x66,0xC1,0xE8,0x07,0x66,0x83,0xE0,0x03,0x0F,0x86,0xB5,0x00,0x00,0x00,0x48,0x83,0x7F,0x18,0x00,0x0F,0x85,0xAA,0x00,0x00,0x00,0x66,0x3B,0xF0,0x0F,0x85,0xA1,0x00,0x00,0x00,0x80,0xBF,0xF9,0x00,0x00,0x00,0x00,0x0F,0x85,0x94,0x00,0x00,0x00,0x0F,0x2F,0xFE,0x77,0x6D,0x4C,0x8D,0x87,0x94,0x00,0x00,0x00,0x48,0x8D,0x97,0x98,0x00,0x00,0x00,0x48,0x8D,0x4C,0x24,0x28,0xE8,0x4D,0xEC,0x0B,0x00,0x84,0xC0,0x74,0x73,0xF3,0x0F,0x10,0x5C,0x24,0x50,0xF3,0x0F,0x5C,0x5C,0x24,0x28,0xF3,0x0F,0x10,0x44,0x24,0x54,0xF3,0x0F,0x5C,0x44,0x24,0x2C,0xF3,0x0F,0x10,0x4C,0x24,0x58,0xF3,0x0F,0x5C,0x4C,0x24,0x30,0xF3,0x0F,0x10,0x54,0x24,0x5C,0xF3,0x0F,0x59,0xDB,0xF3,0x41,0x0F,0x5C,0xD1,0xF3,0x0F,0x59,0xC0,0xF3,0x0F,0x59,0xC9,0xF3,0x0F,0x58,0xD8,0xF3,0x0F,0x59,0xD2,0xF3,0x0F,0x58,0xD9,0xF3,0x0F,0x58,0xDA,0x44,0x0F,0x2F,0xC3,0x76,0x22,0x48,0x8B,0x53,0x10,0x4C,0x8D,0x47,0x78,0x48,0x3B,0x53,0x18,0x74,0x0C,0x41,0x8B,0x00,0x89,0x02,0x48,0x83,0x43,0x10,0x04,0xEB,0x08,0x48,0x8B,0xCB,0xE8,0x46,0xB1,0xFF,0xFF,0x48,0x8B,0x7F,0x08,0x48,0x85,0xFF,0x0F,0x85,0x29,0xFF,0xFF,0xFF};
// 0x57275E..0x572780 (call 66C6F0 .. movzx esi,word [rax]; test rdi,rdi; je 572867)
inline constexpr std::array<U8,34> kOwnLoad={0xE8,0x8D,0x9F,0x0F,0x00,0x49,0x8B,0x7E,0x50,0x0F,0x57,0xFF,0xF3,0x44,0x0F,0x10,0x0D,0x29,0x0F,0xD8,0x02,0x0F,0xB7,0x30,0x48,0x85,0xFF,0x0F,0x84,0xE8,0x00,0x00,0x00,0x90};
// 0x578DFE..0x578E6E (per-frame walk of the type-3 +0x48 and type-2 +0x58 lists in 578B80)
inline constexpr std::array<U8,112> kFrameLoops={0x49,0x8B,0x5D,0x48,0x48,0x85,0xDB,0x74,0x2E,0x80,0xBB,0xF8,0x00,0x00,0x00,0x00,0x74,0x08,0x48,0x8B,0xCB,0xE8,0x08,0x94,0xFF,0xFF,0x66,0x44,0x85,0xBB,0xCA,0x00,0x00,0x00,0x74,0x0B,0x0F,0x28,0xCE,0x48,0x8B,0xCB,0xE8,0x13,0xA4,0x00,0x00,0x48,0x8B,0x1B,0x48,0x85,0xDB,0x75,0xD2,0x49,0x8B,0x5D,0x58,0x48,0x85,0xDB,0x74,0x30,0x66,0x90,0x80,0xBB,0xF8,0x00,0x00,0x00,0x00,0x74,0x08,0x48,0x8B,0xCB,0xE8,0xCF,0x93,0xFF,0xFF,0x66,0x44,0x85,0xBB,0xCA,0x00,0x00,0x00,0x74,0x0B,0x0F,0x28,0xCE,0x48,0x8B,0xCB,0xE8,0xDA,0xA3,0x00,0x00,0x48,0x8B,0x1B,0x48,0x85,0xDB,0x75,0xD2};
// 0x5749E0..0x574A08 (5749E0 entry: [F8]=0, floating -> 580B20)
inline constexpr std::array<U8,40> kDespawn={0x40,0x53,0x48,0x83,0xEC,0x30,0xB8,0x00,0x08,0x00,0x00,0xC6,0x81,0xF8,0x00,0x00,0x00,0x00,0x48,0x8B,0xD9,0x66,0x85,0x81,0xCA,0x00,0x00,0x00,0x74,0x0A,0x48,0x83,0xC4,0x30,0x5B,0xE9,0x18,0xC1,0x00,0x00};
inline constexpr std::array<U8,8> kAccept={0x48,0x8B,0x53,0x10,0x4C,0x8D,0x47,0x78};
inline constexpr std::array<U8,6> kOwnBytes={0x0F,0xB7,0x30,0x48,0x85,0xFF};
inline constexpr std::array<U8,8> kTest={0x66,0x44,0x85,0xBB,0xCA,0x00,0x00,0x00};
struct Slots {UP session,predicate,despawn;};
inline Slots LiveSlots() noexcept {return {imageBase+0x3C21EC8,imageBase+0x572C10,imageBase+kDespawnRva};}
inline Slots slots{};
inline std::atomic<U32> hidden{},noOrb{},despawned{},lines{},despawnLines{};
inline std::array<std::atomic<U32>,64> recent{},recentDespawn{};
using Predicate=bool(*)(UP);
using Despawn=void(*)(UP);
inline bool Client(const Slots& s) noexcept {
 const UP session=Read<UP>(s.session);
 return session&&Read<U32>(session+0xC)==kClientState;
}
inline bool Once(std::array<std::atomic<U32>,64>& ring,U32 id) noexcept {return ring[(id*0x9E3779B1u)>>26].exchange(id)!=id;}
inline bool __fastcall Keep(UP node) noexcept {
 const Slots s=slots;
 const std::uint16_t flags=Read<std::uint16_t>(node+0xCA);
 const bool orbless=!Read<UP>(node+0xF0);
 if(!orbless&&(!s.predicate||!Client(s)||reinterpret_cast<Predicate>(s.predicate)(node+0x20)))return true;
 const U32 total=orbless?++noOrb:++hidden,id=Read<U32>(node+0x7C);
 if(Once(recent,id)&&lines.fetch_add(1)<kLogLines)
  Log("ORB_MARKER_HIDDEN|id=%08x|owner=%u|why=%s|total=%u",id,(flags>>7)&3u,orbless?"no_orb":"hidden",total);
 return false;
}
// The number 5726A0 compares with the 2-bit owner: folded on a client, as the owner bits are.
inline U32 __fastcall OwnNumber(U32 raw) noexcept {
 if(raw<4||raw>6||!Client(slots))return raw;
 return raw==5?3u:2u;
}
// A shown-then-hidden orb on a client: take it down as the refresh paths do.
inline void __fastcall Settle(UP node) noexcept {
 const Slots s=slots;
 if(!s.predicate||!s.despawn)return;
 const std::uint16_t flags=Read<std::uint16_t>(node+0xCA);
 if(!(flags&0x800)||!(flags&0x180)||Read<UP>(node+0x18)||!Read<UP>(node+0xF0)||!Client(s))return;
 if(reinterpret_cast<Predicate>(s.predicate)(node+0x20))return;
 reinterpret_cast<Despawn>(s.despawn)(node);
 const U32 total=++despawned,id=Read<U32>(node+0x7C);
 if(Once(recentDespawn,id)&&despawnLines.fetch_add(1)<kLogLines)
  Log("ORB_DESPAWN|id=%08x|owner=%u|flight=%u|total=%u",id,(flags>>7)&3u,unsigned(Read<U8>(node+0xF9)),total);
}
inline bool Jump(Code& c,UP at,UP target) {
 c.bytes({0xE9});const auto d=static_cast<std::int64_t>(target)-static_cast<std::int64_t>(at+c.b.size()+4);
 if(d<INT32_MIN||d>INT32_MAX)return false;c.u32(static_cast<U32>(static_cast<std::int32_t>(d)));return true;
}
// Marker relay at `at`: Keep(rdi); kept -> the two replaced instructions, back; else skip.
inline Code Relay(UP at,UP keep,UP back,UP skip) {
 Code c;
 c.bytes({0x48,0x8B,0xCF});c.bytes({0x48,0xB8});c.u64(keep);c.bytes({0xFF,0xD0});   // mov rcx,rdi; mov rax,Keep; call rax
 c.bytes({0x84,0xC0});const auto toSkip=c.jcc(0x84);                                // test al,al; je skip
 c.b.insert(c.b.end(),kAccept.begin(),kAccept.end());                                // mov rdx,[rbx+0x10]; lea r8,[rdi+0x78]
 if(!Jump(c,at,back))return {};
 c.label(toSkip,c.b.size());
 if(!Jump(c,at,skip))return {};
 return c;
}
// Own-number relay: esi = OwnNumber([rax]); test rdi,rdi; back to the je.
inline Code OwnRelay(UP at,UP own,UP back) {
 Code c;
 c.bytes({0x0F,0xB7,0x08});c.bytes({0x48,0xB8});c.u64(own);c.bytes({0xFF,0xD0});   // movzx ecx,word [rax]; mov rax,OwnNumber; call rax
 c.bytes({0x8B,0xF0,0x48,0x85,0xFF});                                                // mov esi,eax; test rdi,rdi
 if(!Jump(c,at,back))return {};
 return c;
}
// Frame relay: Settle(rbx); the replaced test; back to its je.
inline Code FrameRelay(UP at,UP settle,UP back) {
 Code c;
 c.bytes({0x48,0x8B,0xCB});c.bytes({0x48,0xB8});c.u64(settle);c.bytes({0xFF,0xD0});   // mov rcx,rbx; mov rax,Settle; call rax
 c.b.insert(c.b.end(),kTest.begin(),kTest.end());                                      // test word [rbx+0xCA],r15w
 if(!Jump(c,at,back))return {};
 return c;
}
inline bool Clean(const U8* memory,UP from,UP to) {bool clean=true;for(UP i=from;i<to;++i)clean&=memory[i]==0;return clean;}
inline bool PrepareMarkers(U8* memory,UP start,std::vector<Patch>& patches) {
 if(!Clean(memory,kSites[0].relay,kMarkerEnd)){Log("ORB_MARKER_DISABLED|near_page_taken");return false;}
 if(!ExactGuard(kLoop3Rva,kLoop3.data(),kLoop3.size())||!ExactGuard(kLoop2Rva,kLoop2.data(),kLoop2.size())||
    !ExactGuard(kOwnLoadRva,kOwnLoad.data(),kOwnLoad.size())){Log("ORB_MARKER_DISABLED|native_guard");return false;}
 std::array<Patch,3> made{};
 for(int i=0;i<2;++i){
  const Site& s=kSites[i];
  const Code relay=Relay(start+s.relay,reinterpret_cast<UP>(&Keep),imageBase+s.back,imageBase+s.skip);
  const UP room=(i?kOwnRelay:kSites[1].relay)-s.relay;
  if(relay.b.empty()||relay.b.size()>room){Log("ORB_MARKER_DISABLED|relay");return false;}
  memcpy(memory+s.relay,relay.b.data(),relay.b.size());
  made[i]=JumpPatch(imageBase+s.rva,kAccept.data(),kAccept.size(),start+s.relay);
  if(!made[i].address){Log("ORB_MARKER_DISABLED|reach");return false;}
 }
 const Code own=OwnRelay(start+kOwnRelay,reinterpret_cast<UP>(&OwnNumber),imageBase+kOwnBack);
 if(own.b.empty()||own.b.size()>kMarkerEnd-kOwnRelay){Log("ORB_MARKER_DISABLED|relay");return false;}
 memcpy(memory+kOwnRelay,own.b.data(),own.b.size());
 made[2]=JumpPatch(imageBase+kOwnRva,kOwnBytes.data(),kOwnBytes.size(),start+kOwnRelay);
 if(!made[2].address){Log("ORB_MARKER_DISABLED|reach");return false;}
 for(auto& p:made)patches.push_back(p);
 Log("ORB_MARKER_PREPARED|sites=572835,572938|own=572773|client_state=%u|needs=orb,client_572C10",kClientState);return true;
}
inline bool PrepareSettle(U8* memory,UP start,std::vector<Patch>& patches) {
 if(!Clean(memory,kMarkerEnd,End)){Log("ORB_SETTLE_DISABLED|near_page_taken");return false;}
 if(!ExactGuard(kFrameLoopsRva,kFrameLoops.data(),kFrameLoops.size())||!ExactGuard(kDespawnRva,kDespawn.data(),kDespawn.size())){
  Log("ORB_SETTLE_DISABLED|native_guard");return false;}
 std::array<Patch,2> made{};
 for(int i=0;i<2;++i){
  const Frame& f=kFrames[i];
  const Code relay=FrameRelay(start+f.relay,reinterpret_cast<UP>(&Settle),imageBase+f.rva+kTest.size());
  if(relay.b.empty()||relay.b.size()>0x40){Log("ORB_SETTLE_DISABLED|relay");return false;}
  memcpy(memory+f.relay,relay.b.data(),relay.b.size());
  made[i]=JumpPatch(imageBase+f.rva,kTest.data(),kTest.size(),start+f.relay);
  if(!made[i].address){Log("ORB_SETTLE_DISABLED|reach");return false;}
 }
 for(auto& p:made)patches.push_back(p);
 Log("ORB_SETTLE_PREPARED|sites=578E18,578E51|despawn=5749E0|client_state=%u",kClientState);return true;
}
bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 slots=LiveSlots();
 const bool markers=PrepareMarkers(memory,start,patches);
 const bool settle=PrepareSettle(memory,start,patches);
 return markers||settle;
}
#ifdef NATIVE_SELFTEST
// Runs the relays in an executable page against fake nodes, a fake session, predicate and despawn.
namespace fixture {
inline UP seen{},despawnSeen{};inline bool answer{};inline U32 calls{},despawns{};inline bool aligned{true};
inline bool TestPredicate(UP record) {
 ++calls;seen=record;aligned&=(reinterpret_cast<UP>(_AddressOfReturnAddress())&0xF)==8;return answer;
}
inline void TestDespawn(UP node) {
 ++despawns;despawnSeen=node;aligned&=(reinterpret_cast<UP>(_AddressOfReturnAddress())&0xF)==8;
 *reinterpret_cast<UP*>(node+0xF0)=0;
}
}
int Fixtures() {
 unsigned checks=0,failed=0;
 auto check=[&](bool ok,const char* label){++checks;if(!ok){++failed;printf("ORB_MARKER_FIXTURE_FAIL|%s\n",label);}};
 // Each marker site sits in its guarded loop; skip = where that loop's own failed tests go (je 572857 at +7, jbe 57295A at +0xF).
 for(int i=0;i<2;++i){
  const U32 loopRva=i?kLoop2Rva:kLoop3Rva,off=kSites[i].rva-loopRva,jcc=i?0xFu:7u;const U8* loop=i?kLoop2.data():kLoop3.data();
  const std::size_t size=i?kLoop2.size():kLoop3.size();std::int32_t d{};memcpy(&d,loop+jcc+2,4);
  check(off+8<=size&&memcmp(loop+off,kAccept.data(),8)==0&&kSites[i].back==kSites[i].rva+8,"accept_site_in_guarded_loop");
  check(loop[jcc]==0x0F&&loopRva+jcc+6+d==kSites[i].skip,"skip_is_native_next_node");
 }
 // Own-number site: the guarded bytes hold the 6 replaced bytes, then je 572867 at the back address; the load
 // reads the PGD+8 word 66C6F0 just returned in rax, and both loops compare si (cmp si,ax: 66 3B F0).
 {const U32 off=kOwnRva-kOwnLoadRva;std::int32_t call{},je{};memcpy(&call,kOwnLoad.data()+1,4);memcpy(&je,kOwnLoad.data()+off+8,4);
  check(kOwnLoad[0]==0xE8&&kOwnLoadRva+5+call==0x66C6F0,"own_load_after_66C6F0");
  check(memcmp(kOwnLoad.data()+off,kOwnBytes.data(),6)==0&&kOwnBack==kOwnRva+6&&kOwnLoad[off+6]==0x0F&&kOwnLoad[off+7]==0x84&&kOwnBack+6+je==kLoop3Rva+0xE7,"own_site_then_je_past_loops");
  check(memcmp(kLoop3.data()+0x2D,"\x66\x3B\xF0",3)==0&&memcmp(kLoop2.data()+0x20,"\x66\x3B\xF0",3)==0,"loops_compare_si");}
 // Frame sites: test word [rbx+0xCA],r15w then je over the 583240 call, each in the walk of +0x48 / +0x58.
 for(int i=0;i<2;++i){
  const U32 off=kFrames[i].rva-kFrameLoopsRva;
  check(off+10<=kFrameLoops.size()&&memcmp(kFrameLoops.data()+off,kTest.data(),8)==0&&kFrameLoops[off+8]==0x74,"frame_site_in_guarded_walk");
  const U8 list=i?0x58:0x48;const U32 head=i?0x37u:0u;   // mov rbx,[r13+list] at the walk start
  check(kFrameLoops[head]==0x49&&kFrameLoops[head+1]==0x8B&&kFrameLoops[head+2]==0x5D&&kFrameLoops[head+3]==list,"frame_walk_list");
 }
 check(kDespawn[11]==0xC6&&kDespawn[12]==0x81&&kDespawn[13]==0xF8,"despawn_clears_f8");
 auto page=static_cast<U8*>(VirtualAlloc(nullptr,0x1000,MEM_RESERVE|MEM_COMMIT,PAGE_EXECUTE_READWRITE));if(!page)return 1;
 const UP p=reinterpret_cast<UP>(page);
 auto rel=[&](UP from,UP to){const auto d=static_cast<std::int32_t>(to-(from+4));memcpy(reinterpret_cast<void*>(from),&d,4);};
 auto put=[&](UP at,const U8* bytes,std::size_t size){memcpy(page+at,bytes,size);};
 // ---- marker relay: entry push rdi; push rbx; sub rsp,0x28; mov rdi,rcx; mov rbx,rdx; jmp relay (rsp 16-aligned as inside 5726A0)
 constexpr UP E=0x000,R=0x100,B=0x200,S=0x240,X=0x280;
 {const U8 entry[]={0x57,0x53,0x48,0x83,0xEC,0x28,0x48,0x8B,0xF9,0x48,0x8B,0xDA,0xE9};
  // back: mov [rdi+0xD0],rdx; mov [rdi+0xD8],r8; mov eax,1; jmp exit
  const U8 back[]={0x48,0x89,0x97,0xD0,0,0,0,0x4C,0x89,0x87,0xD8,0,0,0,0xB8,1,0,0,0,0xE9};
  const U8 skip[]={0x31,0xC0,0xE9};
  const U8 exit[]={0x48,0x83,0xC4,0x28,0x5B,0x5F,0xC3};
  put(E,entry,sizeof entry);rel(p+E+sizeof entry,p+R);put(B,back,sizeof back);rel(p+B+sizeof back,p+X);
  put(S,skip,sizeof skip);rel(p+S+sizeof skip,p+X);put(X,exit,sizeof exit);}
 const Code relay=Relay(p+R,reinterpret_cast<UP>(&Keep),p+B,p+S);
 check(!relay.b.empty()&&relay.b.size()<=0x40,"relay_fits_slot");
 put(R,relay.b.data(),relay.b.size());
 // ---- own relay: entry push rsi; push rdi; sub rsp,0x28; mov rax,rcx; mov rdi,rdx; mov esi,0xDEAD; jmp relay
 constexpr UP OE=0x300,OR=0x340,OB=0x380,OX=0x3C0;
 {const U8 entry[]={0x56,0x57,0x48,0x83,0xEC,0x28,0x48,0x8B,0xC1,0x48,0x8B,0xFA,0xBE,0xAD,0xDE,0,0,0xE9};
  // back (the je): je zero; mov eax,esi; jmp exit; zero: mov eax,esi; or eax,0x10000; jmp exit
  const U8 back[]={0x74,0x07,0x8B,0xC6,0xE9,0,0,0,0,0x8B,0xC6,0x0D,0,0,1,0,0xE9};
  const U8 exit[]={0x48,0x83,0xC4,0x28,0x5F,0x5E,0xC3};
  put(OE,entry,sizeof entry);rel(p+OE+sizeof entry,p+OR);put(OB,back,sizeof back);rel(p+OB+5,p+OX);rel(p+OB+sizeof back,p+OX);put(OX,exit,sizeof exit);}
 const Code own=OwnRelay(p+OR,reinterpret_cast<UP>(&OwnNumber),p+OB);
 check(!own.b.empty()&&own.b.size()<=kMarkerEnd-kOwnRelay,"own_relay_fits_slot");
 put(OR,own.b.data(),own.b.size());
 // ---- frame relay: entry push rbx; push r15; sub rsp,0x28; mov rbx,rcx; mov r15d,0x800; jmp relay
 constexpr UP FE=0x400,FR=0x440,FB=0x480,FX=0x4C0;
 {const U8 entry[]={0x53,0x41,0x57,0x48,0x83,0xEC,0x28,0x48,0x8B,0xD9,0x41,0xBF,0x00,0x08,0,0,0xE9};
  // back (the je): je zero; mov eax,1; jmp exit; zero: xor eax,eax; jmp exit
  const U8 back[]={0x74,0x0A,0xB8,1,0,0,0,0xE9,0,0,0,0,0x31,0xC0,0xE9};
  const U8 exit[]={0x48,0x83,0xC4,0x28,0x41,0x5F,0x5B,0xC3};
  put(FE,entry,sizeof entry);rel(p+FE+sizeof entry,p+FR);put(FB,back,sizeof back);rel(p+FB+8,p+FX);rel(p+FB+sizeof back,p+FX);put(FX,exit,sizeof exit);}
 const Code frame=FrameRelay(p+FR,reinterpret_cast<UP>(&Settle),p+FB);
 check(!frame.b.empty()&&frame.b.size()<=0x40,"frame_relay_fits_slot");
 put(FR,frame.b.data(),frame.b.size());
 FlushInstructionCache(GetCurrentProcess(),page,0x1000);
 check(Relay(0x10000,reinterpret_cast<UP>(&Keep),0x7FFF00000000ull,0x10000).b.empty(),"relay_refuses_far_target");
 check(OwnRelay(0x10000,reinterpret_cast<UP>(&OwnNumber),0x7FFF00000000ull).b.empty(),"own_relay_refuses_far_target");
 check(FrameRelay(0x10000,reinterpret_cast<UP>(&Settle),0x7FFF00000000ull).b.empty(),"frame_relay_refuses_far_target");
 using Entry=int(*)(UP,UP);
 const auto run=reinterpret_cast<Entry>(p+E);
 const auto runOwn=reinterpret_cast<Entry>(p+OE);
 const auto runFrame=reinterpret_cast<int(*)(UP)>(p+FE);
 struct alignas(16) Node {U8 b[0x100];};
 Node node{};UP vector[4]{0,0,0x1234567800ull,0};
 const UP n=reinterpret_cast<UP>(node.b);
 auto flags=[&](std::uint16_t f){*reinterpret_cast<std::uint16_t*>(n+0xCA)=f;};
 auto orb=[&](UP v){*reinterpret_cast<UP*>(n+0xF0)=v;};
 *reinterpret_cast<U32*>(n+0x7C)=0x48000123u;flags(0x4100);   // owner 2, not floating
 UP sessionCell=0;alignas(16) U8 session[0x20]{};
 const Slots saved=slots;
 const Slots fake{reinterpret_cast<UP>(&sessionCell),reinterpret_cast<UP>(&fixture::TestPredicate),reinterpret_cast<UP>(&fixture::TestDespawn)};
 slots=fake;hidden=0;noOrb=0;lines=0;despawned=0;despawnLines=0;
 auto pass=[&](int expect,U32 calls,const char* label){
  fixture::calls=0;memset(node.b+0xD0,0,16);
  const int r=run(n,reinterpret_cast<UP>(vector));
  const bool replayed=*reinterpret_cast<UP*>(n+0xD0)==vector[2]&&*reinterpret_cast<UP*>(n+0xD8)==n+0x78;
  check(r==expect&&fixture::calls==calls&&(expect?replayed:*reinterpret_cast<UP*>(n+0xD0)==0),label);
 };
 auto state=[&](U32 st){*reinterpret_cast<U32*>(session+0xC)=st;};
 // ---- markers: without an orb object no session keeps a marker, and the predicate is not asked.
 orb(0x1111);
 sessionCell=0;fixture::answer=false;pass(1,0,"no_session_keeps");
 orb(0);pass(0,0,"no_session_orbless_skips");orb(0x1111);
 sessionCell=reinterpret_cast<UP>(session);
 for(U32 st:{0u,1u,2u,3u,4u,5u,7u,0xFFFFFFFFu}){state(st);pass(1,0,"non_client_state_keeps");orb(0);pass(0,0,"non_client_orbless_skips");orb(0x1111);}
 // Abyss red transport record (owner 1, not floating, never drawn) on the host: no marker.
 state(3);flags(0x40C0);orb(0);pass(0,0,"host_red_transport_skips");flags(0x4100);orb(0x1111);
 state(kClientState);flags(0x4100);
 fixture::answer=true;pass(1,1,"client_shown_keeps");
 check(fixture::seen==n+0x20,"predicate_gets_record");
 fixture::answer=false;pass(0,1,"client_hidden_skips");
 check(hidden.load()==1,"hidden_counted");
 for(int i=0;i<200;++i)pass(0,1,"client_hidden_repeat");
 check(hidden.load()==201&&lines.load()==1,"hidden_logged_once_per_record");
 fixture::answer=true;pass(1,1,"client_shown_again_keeps");
 // Client: no orb object -> no marker, predicate not asked; with an orb the predicate decides.
 flags(0x4900);orb(0);pass(0,0,"client_orbless_skips");
 check(noOrb.load()==11&&hidden.load()==201,"orbless_counted_apart");
 orb(0x1111);fixture::answer=true;pass(1,1,"client_orb_shown_keeps");
 fixture::answer=false;pass(0,1,"client_orb_hidden_skips");
 flags(0x4100);orb(0);fixture::answer=true;pass(0,0,"non_floating_orbless_skips");
 orb(0x1111);pass(1,1,"non_floating_orb_shown_keeps");
 check(noOrb.load()==12,"non_floating_orbless_counted");
 check(fixture::aligned,"predicate_stack_aligned");
 slots={reinterpret_cast<UP>(&sessionCell),0,fake.despawn};fixture::answer=false;pass(1,0,"no_predicate_keeps");
 slots=fake;
 // ---- own number: client folds 4..6, everything else is the raw word; je follows rdi.
 {const U32 raws[]={0,1,2,3,4,5,6,7,8,0xFFFF};const U32 folded[]={0,1,2,3,2,3,2,7,8,0xFFFF};
  for(int i=0;i<10;++i){
   alignas(4) std::uint16_t word=static_cast<std::uint16_t>(raws[i]);
   state(kClientState);check(runOwn(reinterpret_cast<UP>(&word),1)==int(folded[i]),"own_client_folds");
   check(runOwn(reinterpret_cast<UP>(&word),0)==int(folded[i]|0x10000),"own_je_on_empty_list");
   state(3);check(runOwn(reinterpret_cast<UP>(&word),1)==int(raws[i]),"own_host_raw");
   sessionCell=0;check(runOwn(reinterpret_cast<UP>(&word),1)==int(raws[i]),"own_no_session_raw");
   sessionCell=reinterpret_cast<UP>(session);
  }}
 // ---- settle: a client takes down a floating head's orb that 572C10 hides; the test result reaches the je.
 auto frameRun=[&](int expect,U32 calls,U32 despawns,const char* label){
  fixture::calls=0;fixture::despawns=0;
  const int r=runFrame(n);
  check(r==expect&&fixture::calls==calls&&fixture::despawns==despawns,label);
 };
 *reinterpret_cast<UP*>(n+0x18)=0;node.b[0xF9]=0;
 flags(0x4900);orb(0x2222);fixture::answer=false;
 sessionCell=0;frameRun(1,0,0,"settle_no_session_idle");
 sessionCell=reinterpret_cast<UP>(session);
 for(U32 st:{0u,1u,2u,3u,4u,5u,7u,0xFFFFFFFFu}){state(st);orb(0x2222);frameRun(1,0,0,"settle_non_client_idle");}
 state(kClientState);
 fixture::answer=true;orb(0x2222);frameRun(1,1,0,"settle_shown_kept");
 fixture::answer=false;orb(0x2222);frameRun(1,1,1,"settle_hidden_despawned");
 check(fixture::seen==n+0x20&&fixture::despawnSeen==n&&*reinterpret_cast<UP*>(n+0xF0)==0,"settle_args");
 frameRun(1,0,0,"settle_orbless_idle");
 for(int i=0;i<200;++i){orb(0x2222);frameRun(1,1,1,"settle_repeat");}
 check(despawned.load()==201&&despawnLines.load()==1,"settle_logged_once_per_record");
 node.b[0xF9]=1;orb(0x2222);frameRun(1,1,1,"settle_in_flight_despawned");node.b[0xF9]=0;
 flags(0x4800);orb(0x2222);frameRun(1,0,0,"settle_needs_owner_bits");
 flags(0x4100);orb(0x2222);frameRun(0,0,0,"settle_needs_floating_and_je_taken");
 flags(0x4900);*reinterpret_cast<UP*>(n+0x18)=0x10;orb(0x2222);frameRun(1,0,0,"settle_needs_group_head");
 *reinterpret_cast<UP*>(n+0x18)=0;
 slots={fake.session,fake.predicate,0};orb(0x2222);frameRun(1,0,0,"settle_no_despawn_idle");
 slots={fake.session,0,fake.despawn};frameRun(1,0,0,"settle_no_predicate_idle");
 slots=fake;
 check(fixture::aligned,"callee_stacks_aligned");
 // Patch shapes: jmp rel32 to the relay + nops over the replaced bytes.
 {const auto patch=JumpPatch(0x140572835ull,kAccept.data(),kAccept.size(),0x140572835ull+0x1000);
  std::int32_t d{};memcpy(&d,patch.after.data()+1,4);
  check(patch.after.size()==8&&patch.after[0]==0xE9&&d==0x1000-5&&patch.after[5]==0x90&&patch.after[7]==0x90&&patch.before==std::vector<U8>(kAccept.begin(),kAccept.end()),"patch_shape");}
 {const auto patch=JumpPatch(0x140572773ull,kOwnBytes.data(),kOwnBytes.size(),0x140572773ull+0x2000);
  check(patch.after.size()==6&&patch.after[0]==0xE9&&patch.after[5]==0x90,"own_patch_shape");}
 {const auto patch=JumpPatch(0x140578E18ull,kTest.data(),kTest.size(),0x140578E18ull+0x3000);
  check(patch.after.size()==8&&patch.after[0]==0xE9&&patch.after[5]==0x90&&patch.after[7]==0x90,"frame_patch_shape");}
 slots=saved;hidden=0;noOrb=0;lines=0;despawned=0;despawnLines=0;for(auto& r:recent)r=0;for(auto& r:recentDespawn)r=0;
 VirtualFree(page,0,MEM_RELEASE);
 if(failed)return 1;
 printf("ORB_MARKER_SELFTEST_PASS|checks=%u|relays_executed|client_state_6_only|marker_needs_orb_every_session|own_number_folded|hidden_orb_despawned\n",checks);
 return 0;
}
#endif
}
