#pragma once
#include "abyss_coop.h"
#include "abyss_native_lord.h"
#include "abyss_session.h"

namespace abyss_lord_follow {
using abyss_native_lord::Pair;

// A member whose game holds another nightlord than the room owner's takes the owner's, while the
// run is still in the field (the m19 / m16 load reads it at day 3; abyss_native_lord.h).:
// the host crashed, came back through the previous-session path as a member with none set, and
// fought Gladius alone while the team fought Libra.
inline void FollowOwnerLord(abyss_coop::Runtime& runtime,abyss_coop::LogFn log,const abyss_coop::State& s,const abyss::ExpeditionObservation& o){
 if(s.party.GetRole()!=abyss_coop::Role::Client||s.packet.stage!=abyss_coop::Stage::Playing||!s.packet.token||(!s.fresh&&!s.retained))return;
 abyss_coop::Lord owner{};if(!runtime.OwnerLord(s.packet.token,owner))return;
 abyss_native_lord::Pair local{};if(!abyss_native_lord::Read(local))return;
 const abyss_native_lord::Pair want{owner.lord,owner.everdark};
 if(local==want)return;
 const bool field=o.known&&!o.hub&&!o.won&&!o.lost&&!o.day3&&(o.day1||o.day2);
 static std::uint64_t logged=0;
 const std::uint64_t key=std::uint64_t(s.packet.token)<<24|std::uint64_t(local.lord)<<16|std::uint64_t(local.everdark)<<8|std::uint64_t(want.lord)<<1|want.everdark|(field?1ull<<56:0);
 if(!field){
  if(logged!=key){logged=key;log("ABYSS_NIGHTLORD_FOLLOW|edge=not_in_field|token=%u|owner=%llu|local=%u/%u|owner_lord=%u/%u|day1=%u|day2=%u|day3=%u|hub=%u",
   s.packet.token,s.party.owner,unsigned(local.lord),unsigned(local.everdark),unsigned(want.lord),unsigned(want.everdark),unsigned(o.day1),unsigned(o.day2),unsigned(o.day3),unsigned(o.hub));}
  return;
 }
 const bool ok=abyss_native_lord::Write(want);
 if(logged!=key||ok){logged=key;log("ABYSS_NIGHTLORD_FOLLOW|edge=%s|token=%u|owner=%llu|from=%u/%u|to=%u/%u|day1=%u|day2=%u",ok?"written":"write_failed",
  s.packet.token,s.party.owner,unsigned(local.lord),unsigned(local.everdark),unsigned(want.lord),unsigned(want.everdark),unsigned(o.day1),unsigned(o.day2));}
}

// At world setup a restart can still show the hub, no day flags and no armed client.
// Use the proven Playing run, not the field poll or the map id of the initial world.
// This runs on the game thread: no Steam access, waiting for B or taking the pump lock.
inline void AtWorld(std::uint32_t map,const abyss_coop::Packet& run,abyss_coop::WorldProof proof,
                    const abyss_reconnect::Snapshot& t,const abyss_coop::WorldLord& source,abyss_coop::LogFn log){
 using namespace abyss_coop;
 Pair local{};const Pair want{source.value.lord,source.value.everdark};
 const auto follow=[&]()->const char*{
  if(proof==WorldProof::None)return "no_proven_run";
  if(t.self==run.owner)return "local_owner";
  if(!source.owner||source.self!=t.self||source.owner!=run.owner||!run.Member(source.owner)||
     (t.owner&&t.owner!=source.owner)||(source.lobby!=run.master&&source.lobby!=run.expedition))return "owner_mismatch";
  if(proof==WorldProof::MasterRoom&&(source.lobby!=run.master||!source.advancedAt||
     GetTickCount64()-source.advancedAt>FreshMs))return "stale_master";
  if(!source.value.Valid())return "no_owner_lord";
  if(source.value.token!=run.token)return "token_mismatch";
  if(!abyss_native_lord::Read(local))return "read_failed";
  if(local==want)return "matched";
  return abyss_native_lord::Write(want)?"written":"write_failed";
 };
 const char* edge=follow();
 log("ABYSS_NIGHTLORD_FOLLOW|edge=%s|source=world_generation|map=%08X|proof=%s|token=%u|owner=%llu|lobby=%llu|owner_token=%u|from=%u/%u|to=%u/%u",
     edge,map,WorldProofName(proof),run.token,source.owner,source.lobby,source.value.token,
     unsigned(local.lord),unsigned(local.everdark),unsigned(want.lord),unsigned(want.everdark));
}
}
