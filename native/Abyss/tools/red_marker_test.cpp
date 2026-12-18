// Production marker consumers with substituted native renderer/predicate only.
#include <Windows.h>
#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <stdexcept>
using UP=std::uintptr_t;using U32=std::uint32_t;using U8=std::uint8_t;
static unsigned checks=0,rendered=0,predicated=0,queued=0;
static bool context=true;
template<class T> T Read(UP at) noexcept {__try{return at?*reinterpret_cast<T*>(at):T{};}__except(EXCEPTION_EXECUTE_HANDLER){return {};}}
static void __fastcall OriginalRenderer(void*){++rendered;}
static bool __fastcall OriginalPredicate(void*){++predicated;return true;}
template<class T>T Fn(UP rva){if(rva==0x572220)return reinterpret_cast<T>(&OriginalRenderer);if(rva==0x572c10)return reinterpret_cast<T>(&OriginalPredicate);throw std::runtime_error("unexpected native target");}
template<class... A>static void Log(const char*,A...){}
#include "../core/AbyssRedRewardChoice.h"
U32 AbyssRedRewardChoiceMarkerGoods() noexcept{return abyss::kRedRewardMarkerGoods;}
bool AbyssRedRewardChoiceContext(U32& epoch,U32& map) noexcept {epoch=9;map=0x3c000000;return context;}
bool AbyssQueueRedRewardChoice(U32,UP,U32,U32) noexcept{++queued;return true;}
static void Check(bool pass,const char* label){++checks;if(!pass)throw std::runtime_error(label);}
static void Put(std::array<U8,256>& b,std::size_t at,auto value){memcpy(b.data()+at,&value,sizeof(value));}
int main(){try{
 auto require=[](bool ok,const char* why){Check(ok,why);};AbyssRedRewardChoiceFixtures(require);
 std::array<U8,256> b{};Put(b,0x20,U8(1));Put(b,0x28,U32(0x40000000u|abyss::kRedRewardMarkerGoods));Put(b,0x70,std::uint16_t(1));Put(b,0x7c,U32(0x48000005));Put(b,0x80,UP(0x1e1e011a1100000aull));
 const UP record=reinterpret_cast<UP>(b.data());const auto original=b;
 for(int quantity:{0,1,2}){
  Put(b,0x70,std::uint16_t(quantity));
  Check(!AbyssRedRewardVisibilityHook(b.data()+0x20),"marker leaked into native predicate/pickup consumer");AbyssRedRewardRendererHook(b.data());
  Check(!rendered&&!predicated&&!queued,"marker drew a visual or classification queued a reward");
 }
 b=original;Check(TryReceiveAbyssRedRewardChoice(0x1000,record)&&queued==1,"valid exclusive marker did not produce one personal reward");
 for(int i=0;i<6;++i)Check(TryReceiveAbyssRedRewardChoice(0x1000,record)&&queued==1,"duplicate serialized marker produced extra reward");
 Check(b==original,"marker filtering mutated native record, ownership, or quantity");
 for(U32 packed:{U32(0x40000000u|abyss::kRedRewardMarkerGoods+1),U32(0x40000000u|103),U32(0x10000000u|abyss::kRedRewardMarkerGoods),U32(0)}){
  Put(b,0x28,packed);auto before=b;const auto r=rendered,p=predicated;
  Check(AbyssRedRewardVisibilityHook(b.data()+0x20),"ordinary native predicate was suppressed");AbyssRedRewardRendererHook(b.data());
  Check(rendered==r+1&&predicated==p+1&&b==before,"ordinary renderer was not passed through untouched");
  Check(!TryReceiveAbyssRedRewardChoice(0x1000,record)&&queued==1,"ordinary pickup scheduled hidden-marker reward");
 }
 unsigned sites=0;auto guard=[&](UP,const void*,std::size_t n){++sites;return n==5;};
 Check(AbyssRedRewardChoiceGuards(guard,[]{return true;})&&sites==32,"full predicate/renderer guard coverage missing");
 Check(!AbyssRedRewardChoiceGuards([](UP,const void*,std::size_t){return false;},[]{return true;}),"mismatched native callsites accepted");
 std::printf("{\"status\":\"PASS\",\"checks\":%u,\"predicateSites\":17,\"rendererSites\":13,\"dedicatedMarkerGoods\":%u,\"zeroQuantityMarkerHidden\":true,\"ordinaryPickupsUntouched\":true,\"nativeFunctionsMocked\":true,\"gameLaunched\":false}\n",checks,abyss::kRedRewardMarkerGoods);return 0;
 }catch(const std::exception& e){std::fprintf(stderr,"RED_MARKER_TEST_FAILED: %s\n",e.what());return 1;}}
