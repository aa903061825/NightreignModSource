#pragma once
#include <cmath>
// NightCurse (夜咒) Undertaker blink,.
// c0000.hks adds the request 1260019 with one of 1260020+k (k = 0..7: 45° steps from the body's front,
// + toward the right) together with the vanish state 1260011 (invisible, no damage, Radagon vanish FFX for
// 0.3 s). 0.30 s later this local update moves the player through the native position submitter the
// debug marker teleport uses (instant mode, orientation kept, physics/fall handling by the game); the
// current action is never touched. Local player only: teammates see the move through the normal position sync.
// Destination: the farthest spot up to 4.5 m, every 0.25 m back to 0.8 m,
// where a body fits: walkable ground (+0.8 m .. -4 m), 1.8 m head room, nothing within 0.35 m of the body axis at
// knee / chest / head, and a clear view from the body now at three heights plus both shoulders. None = stays in place.
// Casting two centre rays at fixed heights and stepping 0.45 m back along the ray: an oblique wall was left
// 0.45 m x sin(angle) from the body axis (the capsule sank into it), the body's width and anything under 0.9 m or
// between the two rays (windows, fence gaps, door edges, overhangs) went unseen.
namespace undertaker_blink {
constexpr U32 Any=1260019,First=1260020;
constexpr float Distance=4.5f,MinMove=0.8f,Step=0.25f,StepUp=0.8f,Drop=4.f,Lift=2.f;
constexpr float Radius=0.35f,Shoulder=0.25f,Head=1.8f;   // body axis clearance, side sight lines, head room
constexpr std::uint64_t DelayMs=300,ExpireMs=1000;   // right as the 0.3 s vanish SFX ends, as Radagon (c2190 a20001: vanish
                                                     // SFX 0-0.3 s, then the move); 0.28 s dragged the SFX along
constexpr float LockSeconds=0.001f;                  // native warp control lasts one update (was 1.0 s, see Submit)
struct alignas(16) Vec {float x{},y{},z{},w{1};};
struct Pending {UP player{};float dx{},dz{};std::uint64_t due{};int k{-1};bool live{};};
inline Pending pending{};inline bool held{};inline int abiState=-1;inline std::atomic<unsigned> reports{};
struct Guard {UP rva;std::array<U8,16> bytes;};
// Entry point guards for game build 0x69E0DC2A.
inline constexpr Guard Guards[]={
 {0xd81490,{0x48,0x8b,0xc4,0x48,0x89,0x58,0x08,0x48,0x89,0x70,0x18,0x48,0x89,0x78,0x20,0x55}},   // ray query
 {0x3ceb20,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x49,0x60,0x48,0x8b,0xda,0xe8,0x8e,0xd0}},   // orientation
 {0x3c3c60,{0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x50,0x48,0x8d,0x05,0x47,0x76,0x84}},   // warp context
 {0x3c1e30,{0x48,0x89,0x5c,0x24,0x18,0x57,0x48,0x81,0xec,0x80,0x00,0x00,0x00,0x0f,0x29,0x7c}},   // warp submit
 {0x3d0e60,{0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x49,0x60,0x48,0x8b,0xda,0xe8,0xde,0xae}},   // position
};
inline bool Abi() noexcept {
 if(abiState<0){
  bool ok=true;
  __try{for(const auto& g:Guards)if(memcmp(reinterpret_cast<void*>(imageBase+g.rva),g.bytes.data(),g.bytes.size())){ok=false;break;}}
  __except(EXCEPTION_EXECUTE_HANDLER){ok=false;}
  abiState=ok?1:0;Log(ok?"UT_BLINK_READY|native_ray_and_warp_guards=5":"UT_BLINK_DISABLED|native_guard_mismatch");
 }
 return abiState==1;
}
inline bool Finite(const Vec& p) noexcept {return std::isfinite(p.x)&&std::isfinite(p.y)&&std::isfinite(p.z)&&std::fabs(p.x)<1.e5f&&std::fabs(p.y)<1.e5f&&std::fabs(p.z)<1.e5f;}
// -1 = no physics world / fault, 0 = clear, 1 = hit (fraction along from→to, surface normal).
inline int Ray(const Vec& from,const Vec& to,float& fraction,Vec& normal) noexcept {
 const UP physics=Read<UP>(imageBase+0x3c1e028);if(!physics||!Read<UP>(physics+0x98))return -1;
 alignas(16) Vec a=from,b=to;U8 hit=0;fraction=-1;normal={};
 __try{Fn<void*(__fastcall*)(void*,U8*,const Vec*,const Vec*,U32,float*,Vec*)>(0xd81490)(nullptr,&hit,&a,&b,2,&fraction,&normal);}
 __except(EXCEPTION_EXECUTE_HANDLER){return -1;}
 return hit&&std::isfinite(fraction)&&fraction>=0&&fraction<=1?1:0;
}
inline bool Current(UP player,Vec& p) noexcept {
 p={};__try{Fn<void*(__fastcall*)(void*,Vec*)>(0x3d0e60)(reinterpret_cast<void*>(player),&p);}
 __except(EXCEPTION_EXECUTE_HANDLER){return false;}
 return Finite(p);
}
// Body front and right on the ground plane. Physics module = PlayerIns+0x1B8 → +0x68 (+0x08 owner, +0x50
// orientation xyzw). Actor axes measured on native rolls: front -Z, right -X (wardrobe walk vote agrees).
inline bool Facing(UP player,float& fx,float& fz,float& rx,float& rz) noexcept {
 const UP modules=Read<UP>(player+0x1B8),physics=modules?Read<UP>(modules+0x68):0;
 if(!physics||Read<UP>(physics+8)!=player)return false;
 const float x=Read<float>(physics+0x50),y=Read<float>(physics+0x54),z=Read<float>(physics+0x58),w=Read<float>(physics+0x5C);
 const float n=x*x+y*y+z*z+w*w;if(!std::isfinite(n)||n<0.96f||n>1.04f)return false;
 fx=-2.f*(x*z+w*y);fz=-(1.f-2.f*(x*x+y*y));
 rx=-(1.f-2.f*(y*y+z*z));rz=-2.f*(x*z-w*y);
 const float lf=std::sqrt(fx*fx+fz*fz),lr=std::sqrt(rx*rx+rz*rz);
 if(!(lf>0.3f)||!(lr>0.3f))return false;
 fx/=lf;fz/=lf;rx/=lr;rz/=lr;return true;
}
inline bool Submit(UP player,const Vec& destination) noexcept {
 __try{
  const UP modules=Read<UP>(player+0x60),control=modules?Read<UP>(modules+0xd0):0;
  if(!control||Read<U8>(control+0x68))return false;
  alignas(16) Vec rotation{};Fn<void*(__fastcall*)(void*,Vec*)>(0x3ceb20)(reinterpret_cast<void*>(player),&rotation);
  if(!Finite(rotation))return false;
  alignas(16) Vec target=destination;target.w=1;
  alignas(16) U8 context[0x40]{};
  // Native context and instant position/orientation modes, as the debug marker teleport (494CCF).
  // the first float is how long the controller owns the character (ChrCtrl+0x60, counted down by dt in
  // 0x3c2100; while >0, +0x68 is set and 0x3c1df0/0x3c1dd0 report position/rotation as controlled, so the
  // player can neither walk nor turn). The debug teleport's 1.0 s froze every blink for a second (
  //). Mode 1 places position/rotation only on the request frame (+0x6a), so one frame is enough.
  Fn<void*(__fastcall*)(void*,const Vec*,const Vec*,U32,U32,float,float)>(0x3c3c60)(context,&target,&rotation,1,1,LockSeconds,1.f);
  Fn<void(__fastcall*)(void*,const void*)>(0x3c1e30)(reinterpret_cast<void*>(control),context);
  return Read<U8>(control+0x6a)&&Read<U32>(control+0x18)==1;
 }__except(EXCEPTION_EXECUTE_HANDLER){return false;}
}
inline int Blocked(const Vec& from,const Vec& to) noexcept {float fraction{};Vec normal{};return Ray(from,to,fraction,normal);}
struct Rejects {int ground{},sight{},head{},body{};};
// Does a body fit t metres along (dx,dz)? 1 = yes (feet in out), 0 = no, -1 = no physics world.
inline int Spot(const Vec& start,float dx,float dz,float t,Vec& out,Rejects& why) noexcept {
 const float x=start.x+dx*t,z=start.z+dz*t;
 float fraction{};Vec normal{};
 // Ground: the first surface under the column from 2 m over the feet now; walkable, not over a step up.
 const Vec top{x,start.y+Lift,z,1},bottom{x,start.y-Drop,z,1};
 int r=Ray(top,bottom,fraction,normal);if(r<0)return -1;
 if(r!=1||!(normal.y>=0.5f)){++why.ground;return 0;}
 const float g=top.y+(bottom.y-top.y)*fraction;
 if(!(g<=start.y+StepUp)){++why.ground;return 0;}
 // Clear view from the body now: centre at knee, waist and chest, both shoulders at waist. The far end sits at the
 // same height over the higher of the two floors: a step up is a slight climb, a drop is a level line and then the
 // ground column above (already clear: its first hit is the floor).
 const float base=g>start.y?g:start.y,sx=-dz,sz=dx;
 struct Line {float h,side;};
 for(const Line l:{Line{0.5f,0.f},Line{1.f,0.f},Line{1.6f,0.f},Line{1.f,-Shoulder},Line{1.f,Shoulder}}){
  r=Blocked({start.x+sx*l.side,start.y+l.h,start.z+sz*l.side,1},{x+sx*l.side,base+l.h,z+sz*l.side,1});
  if(r<0)return -1;if(r){++why.sight;return 0;}
 }
 // Head room over the feet, then nothing within the body's radius at knee, chest and head (8 directions each).
 r=Blocked({x,g+0.1f,z,1},{x,g+Head,z,1});if(r<0)return -1;if(r){++why.head;return 0;}
 for(const float h:{0.5f,1.1f,1.7f})for(int i=0;i<8;++i){
  const float a=static_cast<float>(i)*0.78539816f;
  r=Blocked({x,g+h,z,1},{x+std::cos(a)*Radius,g+h,z+std::sin(a)*Radius,1});
  if(r<0)return -1;if(r){++why.body;return 0;}
 }
 out={x,g+0.05f,z,1};return Finite(out)?1:0;
}
inline void Move(const Pending& p) noexcept {
 Vec start{};if(!Current(p.player,start)){Log("UT_BLINK_SKIPPED|k=%d|position_unavailable",p.k);return;}
 Rejects why{};Vec dest{};float dist=Distance;int found=0;
 for(;dist>=MinMove-0.001f;dist-=Step){
  found=Spot(start,p.dx,p.dz,dist,dest,why);
  if(found<0){Log("UT_BLINK_SKIPPED|k=%d|no_ray_world",p.k);return;}
  if(found)break;
 }
 if(!found){
  if(reports.fetch_add(1)<64)Log("UT_BLINK_IN_PLACE|k=%d|no_room|ground=%d|sight=%d|head=%d|body=%d",p.k,why.ground,why.sight,why.head,why.body);
  return;
 }
 const bool sent=Submit(p.player,dest);
 if(reports.fetch_add(1)<64)Log("UT_BLINK_MOVE|k=%d|dist=%.2f|ground=%d|sight=%d|head=%d|body=%d|from=%.2f,%.2f,%.2f|to=%.2f,%.2f,%.2f|submitted=%d",
  p.k,dist,why.ground,why.sight,why.head,why.body,start.x,start.y,start.z,dest.x,dest.y,dest.z,sent?1:0);
}
inline void Tick(UP player,std::uint64_t now) noexcept {
 const bool on=HasAbility(player,Any);
 if(on&&!held){
  int k=-1;for(int i=0;i<8&&k<0;++i)if(HasAbility(player,First+static_cast<U32>(i)))k=i;
  float fx{},fz{},rx{},rz{};
  if(k>=0&&Abi()&&Facing(player,fx,fz,rx,rz)){
   const float a=static_cast<float>(k)*0.78539816f,c=std::cos(a),s=std::sin(a);
   float dx=c*fx+s*rx,dz=c*fz+s*rz;const float l=std::sqrt(dx*dx+dz*dz);
   if(l>0.5f){dx/=l;dz/=l;pending={player,dx,dz,now+DelayMs,k,true};}
  }else if(reports.fetch_add(1)<64)Log("UT_BLINK_REQUEST_DROPPED|k=%d|abi=%d",k,abiState);
 }
 held=on;
 if(pending.live&&pending.player!=player)pending={};
 if(pending.live&&now>=pending.due){const Pending p=pending;pending={};if(now-p.due<ExpireMs)Move(p);}
}
}
