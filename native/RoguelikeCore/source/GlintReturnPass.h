#pragma once
#include <cmath>
// Native return-to-shooter calculates v = (target - position) * gain. It slows
// asymptotically and does not read Bullet.hormingStopRange. Only the four private
// victim-owned blades switch to ballistic velocity when within two metres.
//  the two payload rows had no launch point (dmypolyId -1 = the map's origin), so the blade came in
// from there; they now start at point 900, the feet. The native follow covers six times the distance per second, 54 m/s from nine metres up and
// braking all the way, so the speed is the blade row's own instead: initVellocity, accelInRange, maxVellocity.
namespace glint_pass {
inline constexpr U32 followRva=0x350320;
inline constexpr std::array<U8,15> followBytes={0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x70,0x0f,0x29,0x74,0x24,0x60};
inline constexpr U32 numeratorRva=0x32D6630,denominatorRva=0x32F3650,coefficientRva=0x398A25C;
struct V {float x{},y{},z{},w{};};
inline float Len2(V v) noexcept{return v.x*v.x+v.y*v.y+v.z*v.z;}
inline bool Valid(V v) noexcept{return std::isfinite(v.x)&&std::isfinite(v.y)&&std::isfinite(v.z)&&Len2(v)<1.e12F;}
inline V Scale(V v,float n) noexcept{return {v.x*n,v.y*n,v.z*n,0};}
struct Track {UP body{},param{};V previous{},flight{};float remaining{};bool released{},seen{};};
struct Fall {float init{},accel{},top{},age{};};
inline constexpr float CatchUp=12.F;   // metres: an enemy that got farther away than the blade ever starts is caught up with at the native rate
inline float Speed(const Fall& f,float metres,float gain) noexcept {
 float v=f.init+(std::isfinite(f.accel)&&f.accel>0.F&&f.age>0.F?f.accel*f.age:0.F);
 const float top=f.top>f.init?f.top:f.init;if(v>top)v=top;
 return metres>CatchUp?v+(metres-CatchUp)*gain:v;
}
std::array<Track,1024> tracks{};unsigned replaceNext{};SRWLOCK trackLock=SRWLOCK_INIT;
std::atomic<bool> enabled{};std::atomic<unsigned> reports{},falls{};
using FollowFn=void(__fastcall*)(void*,void*,float);
FollowFn original{};
inline bool Selected(int attack,int fx,unsigned follow,float life) noexcept {
 return attack>=89727000&&attack<=89727003&&fx==523093&&follow==5&&std::fabs(life-3.F)<.0001F;
}
bool SelectedParam(UP param) noexcept {
 return param&&Selected(Read<int>(param,-1),Read<int>(param+4,-1),Read<U8>(param+0x9A)&7u,Read<float>(param+0x10,-1.F));
}
float NativeGain() noexcept {
 const float n=Read<float>(imageBase+numeratorRva),d=Read<float>(imageBase+denominatorRva),c=Read<float>(imageBase+coefficientRva);
 if(!std::isfinite(n)||!std::isfinite(d)||!std::isfinite(c)||d<=0.F)return 0.F;
 const float gain=n*c/d;return gain>0.F&&gain<1000.F?gain:0.F;
}
bool Advance(Track& t,V native,V before,float gain,const Fall& fall,V& out) noexcept {
 if(!Valid(native)||!Valid(before)||!std::isfinite(gain)||gain<=0.F||!std::isfinite(fall.init)||fall.init<=0.F||!(fall.top<=100.F))return false;
 if(t.released){out=t.flight;return true;}
 const float length2=Len2(native);
 const bool near2=length2<=4.F*gain*gain;
 V direction=length2>1.e-6F?native:(Len2(t.previous)>1.e-6F?t.previous:before);
 const float norm2=Len2(direction);if(!Valid(direction)||norm2<1.e-6F)return false;
 out=Scale(direction,Speed(fall,std::sqrt(length2)/gain,gain)/std::sqrt(norm2));
 if(near2){t.flight=out;t.released=true;}else t.previous=native;
 return true;
}
void Birth(UP body,UP param,float remaining,V initial) noexcept {
 if(!body||!SelectedParam(param)||!std::isfinite(remaining)||!Valid(initial))return;
 AcquireSRWLockExclusive(&trackLock);
 Track* found=nullptr;for(auto& t:tracks)if(t.body==body){found=&t;break;}
 if(!found)found=&tracks[replaceNext++%tracks.size()];
 // Duplicate FX creation must not re-arm a blade that already passed its target.
 // A recycled body starts with a larger remaining lifetime and gets a new state.
 if(found->body!=body||found->param!=param||remaining>found->remaining+.001F)*found=Track{body,param,initial,{},remaining,false,false};
 ReleaseSRWLockExclusive(&trackLock);
}
void Apply(UP body,UP param,V before) noexcept {
 if(!SelectedParam(param))return;
 const V native=Read<V>(body+0x30);const float remaining=Read<float>(body+0x2D4,-1.F),gain=NativeGain();
 const Fall fall{Read<float>(param+0x28),Read<float>(param+0x2C),Read<float>(param+0x34),Read<float>(param+0x10)-remaining};
 V velocity{};bool replace=false,newRelease=false,first=false;
 AcquireSRWLockExclusive(&trackLock);
 for(auto& t:tracks)if(t.body==body&&t.param==param){
  const bool wasReleased=t.released;replace=Advance(t,native,before,gain,fall,velocity);newRelease=!wasReleased&&t.released;first=!t.seen;t.seen=true;t.remaining=remaining;break;
 }
 ReleaseSRWLockExclusive(&trackLock);
 if(replace)memcpy(reinterpret_cast<void*>(body+0x30),&velocity,3*sizeof(float));
 if(first&&gain>0.F&&falls.fetch_add(1)<8)Log("GLINT_PASS_FALL|above=%.2f|aside=%.2f",static_cast<double>(-native.y/gain),static_cast<double>(std::sqrt(native.x*native.x+native.z*native.z)/gain));
 if(newRelease&&reports.fetch_add(1)<8)Log("GLINT_PASS_RELEASE|private_skill_blade=1|near_radius=2|ballistic_speed=%.3f|no_retarget=1",static_cast<double>(std::sqrt(Len2(velocity))));
}
}
void GlintReturnPassBirth(UP body,int fx) noexcept {
 if(fx!=523093||!body||!glint_pass::enabled.load()||!installed.load())return;
 __try {glint_pass::Birth(body,fate_signals::Param(body),Read<float>(body+0x2D4,-1.F),Read<glint_pass::V>(body+0x30));}
 __except(EXCEPTION_EXECUTE_HANDLER){glint_pass::enabled=false;Log("GLINT_PASS_EXCEPTION|birth_disabled");}
}
void __fastcall GlintReturnFollowHook(void* receiver,void* parameter,float deltaTime) {
 const UP body=reinterpret_cast<UP>(receiver),param=Read<UP>(reinterpret_cast<UP>(parameter));
 const bool selected=glint_pass::enabled.load()&&installed.load()&&glint_pass::SelectedParam(param);
 const auto before=selected?Read<glint_pass::V>(body+0x30):glint_pass::V{};
 glint_pass::original(receiver,parameter,deltaTime);
 if(!selected)return;
 __try {glint_pass::Apply(body,param,before);}
 __except(EXCEPTION_EXECUTE_HANDLER){glint_pass::enabled=false;Log("GLINT_PASS_EXCEPTION|follow_disabled");}
}
bool AddGlintReturnPassPatch(U8* memory,UP start,std::vector<Patch>& patches) {
 if(!ExactGuard(glint_pass::followRva,glint_pass::followBytes.data(),glint_pass::followBytes.size())){Log("GLINT_PASS_GUARD_REJECT|other_core_features_preserved");return false;}
 // Fifteen complete, RIP-independent native prologue bytes. Existing Core arena
 // 0x2800/0x2900 is unused and covered by its 0x3000 instruction-cache flush.
 Code copy;copy.b.assign(glint_pass::followBytes.begin(),glint_pass::followBytes.end());copy.absolute(imageBase+glint_pass::followRva+glint_pass::followBytes.size());memcpy(memory+0x2800,copy.b.data(),copy.b.size());glint_pass::original=reinterpret_cast<glint_pass::FollowFn>(start+0x2800);
 Code relay;relay.absolute(reinterpret_cast<UP>(&GlintReturnFollowHook));memcpy(memory+0x2900,relay.b.data(),relay.b.size());
 auto patch=TerminalEntryPatch(imageBase+glint_pass::followRva,glint_pass::followBytes.data(),glint_pass::followBytes.size(),start+0x2900);if(!patch.address)return false;
 patches.push_back(patch);glint_pass::enabled=true;Log("GLINT_PASS_READY|four_private_skill_blades_only|near_radius=2|public_return_bullets_unchanged");return true;
}
