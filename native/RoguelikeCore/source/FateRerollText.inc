// 命运武器 reroll panel: the weapon's and its affixes' names in the game's language. After RunRecord.inc (its text getter and guard).
namespace fate_weapon::offer {
using MsgFn = UP(__fastcall*)(UP, int, int, int);
inline bool Kept(const wchar_t* w) noexcept { return w && *w && wcscmp(w, L"%null%"); }
inline bool Line(const wchar_t* w, char (&out)[abi_::NameBytes]) noexcept {   // UTF-8, one line, cut at a whole character; under the caller's __try
    size_t o = 0;
    for (const wchar_t* p = w; *p; ++p) {
        char b[8]; const bool pair = *p >= 0xD800 && *p < 0xDC00 && p[1];
        const wchar_t c = *p == L'\n' || *p == L'\r' ? L' ' : *p;
        const int n = WideCharToMultiByte(CP_UTF8, 0, pair ? p : &c, pair ? 2 : 1, b, sizeof b, nullptr, nullptr);
        if (n <= 0 || o + size_t(n) + 1 >= sizeof out) break;
        memcpy(out + o, b, size_t(n)); o += size_t(n); if (pair) ++p;
    }
    out[o] = 0; return o > 0;
}
// AttachEffectName.fmg, then its _dlc01 part
inline bool NativeName(U32 affix, char (&out)[abi_::NameBytes]) noexcept {
    out[0] = 0;
    if (!affix || affix == ~0u || !run_record::Abi()) return false;
    __try {
        const UP repo = Read<UP>(imageBase + run_record::kRepoRva); if (!repo) return false;
        for (const int fmg : {44, 409}) {
            const auto w = reinterpret_cast<const wchar_t*>(Fn<MsgFn>(run_record::kMsgGetRva)(repo, fmg, static_cast<int>(TextOf(affix)), 0));
            if (Kept(w)) return Line(w, out);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return false; }
}
// EquipParamWeapon's iconId (+0xBE; the lookup drops the +N digits); WeaponName.fmg, then its _dlc01 part: its own infusion, then the plain one
inline bool NativeWeapon(U32 weapon, U32& icon, char (&out)[abi_::NameBytes]) noexcept {
    out[0] = 0; icon = 0;
    if (!weapon || weapon >> 28 || !run_record::Abi()) return false;
    __try {
        if (const UP row = merchant_sell::WeaponRow(weapon)) icon = Read<std::uint16_t>(row + 0xBE);
        const UP repo = Read<UP>(imageBase + run_record::kRepoRva); if (!repo) return false;
        for (const U32 id : {weapon - weapon % 100u, weapon - weapon % 10000u}) for (const int fmg : {11, 426}) {
            const auto w = reinterpret_cast<const wchar_t*>(Fn<MsgFn>(run_record::kMsgGetRva)(repo, fmg, static_cast<int>(id), 0));
            if (Kept(w)) return Line(w, out);
        }
        return false;
    } __except (EXCEPTION_EXECUTE_HANDLER) { out[0] = 0; return false; }
}
}   // namespace fate_weapon::offer
