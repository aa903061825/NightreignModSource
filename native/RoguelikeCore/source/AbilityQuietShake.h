#pragma once
// Every camera shake is one call of 0x586850(manager, rumble id, position, {falloff start, end, flags}). It has six callers. An
// ability reaches it only through TAE event 144 (0x414820 -> call 0x415011, rdi = the acting character): c4210's grab 1003011
// (0.733 s, id 102) and c2010's swings. A player hit shakes only when its AtkParam row sets HitRumbleId (+0x98..+0xA4, call
// 0x4447FF), which no ability row does. Event 145 is for the local player's own animation. 0x430B6A is the local player being
// hit, 0xBC142D a cutscene, 0x71C35B an object, 0x5FDF74 an event script.
// The relay adds the acting character as the fifth argument ([rsp+20] of the caller is an outgoing argument slot, free here).
namespace ability_shake {
inline constexpr UP CallRva=0x415011,SiteRva=0x414FFB,ActorRva=0x414F35,RequestRva=0x586850;
inline constexpr std::array<U8,27> SiteBytes{0xC6,0x45,0xDA,0x01,0x8B,0x45,0xD8,0x89,0x44,0x24,0x78,0x4C,0x8D,0x4C,0x24,0x70,0x4C,0x8D,0x45,0xF0,0x8B,0xD3,0xE8,0x3A,0x18,0x17,0x00};
inline constexpr std::array<U8,4> ActorBytes{0x48,0x8B,0x7F,0x18};   // mov rdi,[rdi+18]
inline constexpr std::array<U8,16> RequestBytes{0x48,0x89,0x5C,0x24,0x18,0x55,0x57,0x41,0x57,0x48,0x83,0xEC,0x40,0x48,0x8B,0xF9};
inline constexpr UP RelayOffset=0xE840,RelayLimit=0x20;
using Request=void(__fastcall*)(UP,int,const float*,const void*);
inline Request original{};
inline std::atomic<unsigned> muted{0};
inline bool Ours(UP chr) noexcept {
 if(!chr)return false;
 for(const auto& f:relic_sys::hawk::fl)if(f.bird.chr==chr)return true;
 for(const auto& row:relic_sys::hawk::sky)for(const auto& f:row)if(f.bird.chr==chr)return true;
 return sinner_native::NpcRow(chr)==relic_sys::blaidd::kNpc;   // his private NpcParam row, the same on every machine
}
inline void __fastcall Ask(UP man,int id,const float* at,const void* range,UP chr) noexcept {
 if(Ours(chr)){if(muted.fetch_add(1,std::memory_order_relaxed)<6)Log("ABILITY_SHAKE_MUTED|id=%d|npc=%u",id,sinner_native::NpcRow(chr));return;}
 original(man,id,at,range);
}
inline Code Relay(UP target) {
 Code c;c.bytes({0x48,0x89,0x7C,0x24,0x28});c.absolute(target);return c;   // mov [rsp+28],rdi ; jmp target
}
// Optional: a guard miss leaves the native shake (logged); the rest of Core installs.
inline bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) noexcept {
 if(!ExactGuard(SiteRva,SiteBytes.data(),SiteBytes.size())||!ExactGuard(ActorRva,ActorBytes.data(),ActorBytes.size())
  ||!ExactGuard(RequestRva,RequestBytes.data(),RequestBytes.size())){Log("ABILITY_SHAKE_SKIP|native_guard");return false;}
 original=Fn<Request>(RequestRva);
 const Code relay=Relay(reinterpret_cast<UP>(&Ask));
 if(relay.b.size()>RelayLimit){Log("ABILITY_SHAKE_SKIP|relay_size");return false;}
 for(UP i=0;i<RelayLimit;++i)if(memory[RelayOffset+i]){Log("ABILITY_SHAKE_SKIP|relay_busy");return false;}
 memcpy(memory+RelayOffset,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+CallRva,SiteBytes.data()+(CallRva-SiteRva),5,start+RelayOffset);if(!patch.address)return false;
 patch.after[0]=0xE8;patches.push_back(patch);
 Log("ABILITY_SHAKE_PREPARED|call=%llx",static_cast<unsigned long long>(CallRva));
 return true;
}
#ifdef NATIVE_SELFTEST
inline int asked{};
inline int Fixtures() {
 const Code c=Relay(0x1122334455667788);
 if(c.b.size()!=19||c.b[0]!=0x48||c.b[4]!=0x28||c.b[5]!=0xFF||c.b[6]!=0x25){printf("ABILITY_SHAKE_FIXTURE_FAIL|relay\n");return 1;}
 if(CallRva+5+0x17183A!=RequestRva||SiteRva+SiteBytes.size()!=CallRva+5){printf("ABILITY_SHAKE_FIXTURE_FAIL|target\n");return 2;}
 alignas(16) std::array<U8,0x100> other{},wolf{},bird{},late{};
 const auto at=[](std::array<U8,0x100>& x){return reinterpret_cast<UP>(x.data());};
 for(auto* x:{&other,&wolf,&bird,&late}){*reinterpret_cast<U32*>(x->data()+0x68)=x==&wolf?relic_sys::blaidd::kNpc:42100000u;*reinterpret_cast<U32*>(x->data()+0x70)=5;}
 auto& a=relic_sys::hawk::fl[2].bird.chr;auto& b=relic_sys::hawk::sky[5][2].bird.chr;const UP a0=a,b0=b;a=at(bird);b=at(late);
 const auto keep=original;original=[](UP,int,const float*,const void*){++asked;};asked=0;
 for(auto* x:{&bird,&late,&wolf})Ask(0,102,nullptr,nullptr,at(*x));
 const bool quiet=asked==0;Ask(0,102,nullptr,nullptr,at(other));Ask(0,102,nullptr,nullptr,0);
 const bool rest=asked==2;original=keep;a=a0;b=b0;
 if(!quiet||!rest){printf("ABILITY_SHAKE_FIXTURE_FAIL|quiet=%d|rest=%d\n",int(quiet),int(rest));return 3;}
 printf("ABILITY_SHAKE_FIXTURES_PASS\n");return 0;
}
#endif
}
