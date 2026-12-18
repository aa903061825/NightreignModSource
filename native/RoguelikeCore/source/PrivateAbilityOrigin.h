#pragma once
#include <cmath>
// Current-image Bullet::SpawnFlightFXR receiver. The original routine reads the
// same position vector at +0x10 for its SFX transform. The narrow private root
// predicate is keyed to the unique next-stage ID, not the public prayer FXR.
namespace ability_origin_abi {
inline constexpr U32 rva=0x34AD90;
inline constexpr std::array<U8,15> bytes={0x48,0x8B,0xC4,0x48,0x89,0x58,0x10,0x57,0x48,0x81,0xEC,0x40,0x01,0,0};
inline constexpr U32 nextStage=89763001;
inline constexpr int flightFx=99308210;
inline constexpr float height=2.0F;
}

// All entries are private ability roots. The public prayer and public Icecrag are excluded.
constexpr float PrivateAbilityOriginHeight(int fx,U32 successor,float life) noexcept {
 const bool serpent=fx==99308210 && (successor==89763001 || successor==89767211)
    && life>0.34999F && life<0.35001F;
 const bool ice=fx==523032 && (successor==89767201 || successor==89767231)
    && life>0.49999F && life<0.50001F;
 return serpent||ice?2.0F:0.0F;
}
static_assert(PrivateAbilityOriginHeight(99308210,89763001,0.35F)==2.0F);
static_assert(PrivateAbilityOriginHeight(99308210,89767211,0.35F)==2.0F);
static_assert(PrivateAbilityOriginHeight(523032,89767201,0.5F)==2.0F);
static_assert(PrivateAbilityOriginHeight(523032,89767231,0.5F)==2.0F);
static_assert(PrivateAbilityOriginHeight(523032,89763001,0.5F)==0.0F);
static_assert(PrivateAbilityOriginHeight(523032,89767201,0.35F)==0.0F);
static_assert(PrivateAbilityOriginHeight(99308210,89767201,0.35F)==0.0F);
static_assert(PrivateAbilityOriginHeight(523032,0,0.5F)==0.0F);

using AbilityFlightFxFn=void(__fastcall*)(void*,int);
AbilityFlightFxFn originalAbilityFlightFx{};
std::atomic<unsigned> privateOriginReports{};
bool AdjustPrivateAbilityOrigin(UP body,int fx) noexcept {
 if(!body||(fx!=ability_origin_abi::flightFx && fx!=523032))return false;
 __try {
  const int index=*reinterpret_cast<const int*>(body+0x90);
  const UP states=*reinterpret_cast<const UP*>(body+0x88);
  if(!states||index<0||index>=5)return false;
  const int state=*reinterpret_cast<const int*>(states+static_cast<UP>(index)*4);
  const UP slot=state==1?0x598:state==2?0x5C8:state==3?0x5F8:0;
  if(!slot)return false;
  const UP param=*reinterpret_cast<const UP*>(body+slot);
  if(!param||*reinterpret_cast<const int*>(param)!=-1
    ||*reinterpret_cast<const int*>(param+4)!=fx
    ||*reinterpret_cast<const UP*>(body+0x68)!=0)return false;
  const float shift=PrivateAbilityOriginHeight(fx,*reinterpret_cast<const U32*>(param+0x68),*reinterpret_cast<const float*>(param+0x10));
  if(shift<=0.0F)return false;
  float* position=reinterpret_cast<float*>(body+0x10);
  for(unsigned i=0;i<3;++i)if(!std::isfinite(position[i])||std::fabs(position[i])>1000000.0F)return false;
  const float originalY=position[1];
  position[1]+=shift;
  if(privateOriginReports.fetch_add(1)<3)Log("PRIVATE_ABILITY_ORIGIN|before_y=%.3f|after_y=%.3f|shift=2.00|first_three_only",static_cast<double>(originalY),static_cast<double>(position[1]));
  return true;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
void __fastcall PrivateAbilityFlightFxHook(void* body,int fx) {
 (void)AdjustPrivateAbilityOrigin(reinterpret_cast<UP>(body),fx);
 originalAbilityFlightFx(body,fx);
}
bool AddPrivateAbilityOriginPatch(U8* memory,UP start,std::vector<Patch>& patches) {
 if(!ExactGuard(ability_origin_abi::rva,ability_origin_abi::bytes.data(),ability_origin_abi::bytes.size()))return false;
 // All fifteen original prologue bytes are RIP-independent and instruction-complete.
 Code trampoline;trampoline.b.assign(ability_origin_abi::bytes.begin(),ability_origin_abi::bytes.end());
 trampoline.absolute(imageBase+ability_origin_abi::rva+ability_origin_abi::bytes.size());
 memcpy(memory+0x1C00,trampoline.b.data(),trampoline.b.size());
 originalAbilityFlightFx=reinterpret_cast<AbilityFlightFxFn>(start+0x1C00);
 Code relay;relay.absolute(reinterpret_cast<UP>(&PrivateAbilityFlightFxHook));memcpy(memory+0x1D00,relay.b.data(),relay.b.size());
 auto patch=JumpPatch(imageBase+ability_origin_abi::rva,ability_origin_abi::bytes.data(),ability_origin_abi::bytes.size(),start+0x1D00);
 if(!patch.address)return false;
 patches.push_back(patch);return true;
}
