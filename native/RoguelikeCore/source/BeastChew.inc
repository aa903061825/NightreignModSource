// 大狗嚼嚼嚼, what a bite does (when it closes and how it looks: BeastCarry.h). Included by BeastRide.inc inside namespace beast_ride, before BeastCarry.inc.
//   Gnaw   on the downed ally's own machine: a blow of the beast's owner that does nothing but rescue. 0x66DEC0(downed, rescuer, hit) is what the settlement
//          calls for a real one; of the hit it reads the rescue amount (+0x150) and its multiplier (+0x258). It holds the near-death seconds, names the
//          reviver and tells the room by itself. 指巫女 / 协力 / 嘉豪之路 hear of it as of any other blow (ab10::RescueBefore / RescueAfter)
//   Mend   on the owner's machine: the health comes back on the beast and on its owner alike, as a hit on the beast takes it from both (0x51f31f)
// Every beast does it. The card 【执行者】大狗嚼嚼嚼 8975107 is never offered any more (RewardEligibility.h); one still held does nothing.
namespace carry {
inline constexpr UP kRescueRva = 0x66dec0, kGauge = 0x714;
inline constexpr U8 kRescue[] = {0x48,0x8b,0xc4,0x48,0x89,0x58,0x10,0x48,0x89,0x68,0x20,0x56,0x57,0x41,0x56,0x48,0x81,0xec,0x90,0x00,0x00,0x00};
inline bool chewDead{};
inline bool Rescues() noexcept {
    static int ok = -1; if (ok < 0) { ok = SN::Same(kRescueRva, kRescue, sizeof kRescue) ? 1 : 0; Log("BEAST_CHEW_READY|native=%d", ok); } return ok == 1 && !chewDead;
}
inline void GnawBy(UP ally, UP owner, float amount) noexcept {   // amount: of the gauge
    __try {
        if (!ally || !owner || !(amount > 0) || Read<U8>(ally + 0x710) != 1 || !Rescues()) return;
        const float before = Read<float>(ally + kGauge); if (!(before > 0) || !(before < 1e6f)) return;
        alignas(16) U8 hit[0x400]{}; UP module[2]{0, ally}; const float one = 1; memcpy(hit + 0x150, &amount, 4); memcpy(hit + 0x258, &one, 4);
        const UP packet = reinterpret_cast<UP>(hit); float saved{}; const bool heard = ::relic_sys::ab10::RescueBefore(reinterpret_cast<UP>(module), owner, packet, saved);
        Fn<void(__fastcall*)(UP, UP, UP)>(kRescueRva)(ally, owner, packet); if (heard) ::relic_sys::ab10::RescueAfter(packet, saved);
        static U32 said{}; if (++said <= 80) Log("BEAST_CHEW_GAUGE|ally=%p|amount=%.0f|gauge=%.1f->%.1f|down=%u|seconds=%.1f", reinterpret_cast<void*>(ally), double(amount), double(before), double(Read<float>(ally + kGauge)), unsigned(Read<U8>(ally + 0x730)), double(Read<float>(ally + 0x718)));
    } __except (EXCEPTION_EXECUTE_HANDLER) { chewDead = true; Log("BEAST_CHEW_FAULT"); }
}
inline void Gnaw(UP ally, UP owner, int bites) noexcept { if (bites > 0) GnawBy(ally, owner, BiteGauge * float(bites)); }
inline void Mend(UP chr, int bites, const char* who) noexcept {
    const auto r = SN::ReadActor(SN::World(), chr); if (!r.valid || !r.hp || r.hp >= r.maximumHp) return;
    const U32 to = Fed(r.hp, r.maximumHp, bites); const bool ok = SN::Hp(r.identity, to); static U32 said{}; if (++said <= 120) Log("BEAST_CHEW_HEAL|who=%s|bites=%d|hp=%u->%u/%u|ok=%u", who, bites, r.hp, to, r.maximumHp, unsigned(ok));
}
}   // namespace carry
