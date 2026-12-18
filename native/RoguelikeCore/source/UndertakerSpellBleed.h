#pragma once
// NightCurse: 猩红恍惚 spell bleed is back on the SpEffect route (stateInfo 152 rows 1260052/53, payload scaled by each spell
// attack's statusAilmentAtkPowerCorrectRate). The previous fixed-slot injection is gone; only the hit-type probe stays, so a run's log
// still shows which category sorceries / incantations / skills carry (sorceries 3, a weapon skill 12; incantations unseen).
// Called from ironeye_triple::Settlement, the existing 0x43BE60 entry hook; no new patch site.
namespace ut_spell_bleed {
constexpr int CrimsonBuff=1260040,CrimsonBuffEnhanced=1260041;
inline std::array<std::atomic<unsigned>,16> probes{};
inline bool EnemyVictim(UP module) noexcept {
 const UP actor=Read<UP>(module+8);
 return actor&&Read<UP>(actor)==imageBase+0x2C18120&&Read<UP>(actor+8)!=0;
}
inline void Probe(UP module,UP attacker,UP hit) noexcept {
 const UP player=LocalPlayer();
 if(!player||!hit||attacker!=player)return;
 const bool enhanced=ironeye_poison::Has(player,CrimsonBuffEnhanced);
 if(!enhanced&&!ironeye_poison::Has(player,CrimsonBuff))return;
 if(!EnemyVictim(module))return;
 const unsigned type=Read<U8>(hit+0x122,0xFF),flags=Read<U8>(hit+0x2C1,0xFF);
 const U32 attack=Read<U32>(hit+0x40),domain=Read<U32>(hit+0x44,~0u);
 // First hits of each type in a run; +0x188 / +0x18C = the attack's ailment rates (the 152 payload's multiplier).
 if(probes[type<15?type:15].fetch_add(1)<6)Log("CRIMSON_HIT_PROBE|type=%u|attack=%u|domain=%u|flags2c1=%02X|enhanced=%d|ailment_rate=%.2f|by_point=%.2f",
  type,attack,domain,flags,enhanced?1:0,Read<float>(hit+0x188),Read<float>(hit+0x18C));
}
}
