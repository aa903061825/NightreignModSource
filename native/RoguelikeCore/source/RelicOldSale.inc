//遗物大改 「旧遗物」: once per save lane, the old relics the game lets you sell (EquipParamAntique isSalable) go for
// 暗痕 at the game's own price, with the game's own sale (exe 9545e873, static):
//   0x1408B9A70 BuildMenuGaItem(out 0x108, &handle) -> 0x140809930 SellOne(item, 1, -1) -> 0x1401FA350 destroy [item, item+0x108)
// SellOne removes the item and adds count x price to the 暗痕 (clamped at 999,999,999); it does not look at 喜爱, vessels,
// presets or isSalable, so they are checked here first, the way the ritual menu does (喜爱 = list entry +0x10; vessels and
// presets via TakeLoadout; isSalable = EquipParamAntique row +6 via 0x140E6C4D0). The save files are copied first (the
// launcher's backup is not visible from here); no copy, no sale this time. Included inside namespace relic_sys.
inline constexpr UP SellOneRva = 0x809930, BuildItemRva = 0x8B9A70, DestroyItemsRva = 0x1FA350, GetEntryRva = 0x1F6D80, AntiqueRowRva = 0xE6C4D0;
inline constexpr U8 SellOneBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x18, 0x48, 0x89, 0x6c, 0x24, 0x20, 0x56, 0x57, 0x41, 0x56, 0x48, 0x81};
inline constexpr U8 BuildItemBytes[] = {0x48, 0x89, 0x4c, 0x24, 0x08, 0x55, 0x53, 0x57, 0x48, 0x8b, 0xec, 0x48, 0x83, 0xec, 0x50, 0x48};
inline constexpr U8 DestroyItemsBytes[] = {0x48, 0x3b, 0xca, 0x74, 0x7a, 0x48, 0x89, 0x4c, 0x24, 0x08, 0x53, 0x55, 0x56, 0x57, 0x41, 0x56};
inline constexpr U8 GetEntryBytes[] = {0x40, 0x53, 0x48, 0x83, 0xec, 0x20, 0x8b, 0x41, 0x70, 0x33, 0xdb, 0xff, 0xc0, 0x4c, 0x8b, 0xc1};
inline constexpr U8 AntiqueRowBytes[] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x6c, 0x24, 0x10, 0x48, 0x89, 0x74, 0x24, 0x18, 0x57};
inline std::atomic<bool> saleAbi{};
inline bool PrepareOldSale() noexcept {
    saleAbi = ExactGuard(SellOneRva, SellOneBytes, sizeof SellOneBytes) && ExactGuard(BuildItemRva, BuildItemBytes, sizeof BuildItemBytes) &&
              ExactGuard(DestroyItemsRva, DestroyItemsBytes, sizeof DestroyItemsBytes) && ExactGuard(GetEntryRva, GetEntryBytes, sizeof GetEntryBytes) &&
              ExactGuard(AntiqueRowRva, AntiqueRowBytes, sizeof AntiqueRowBytes);
    return saleAbi.load();
}
// the save files (NR*) next to the relic store, copied into EldenNR-RelicSaleBackup\<time>\ (every file or nothing)
inline bool BackupSaves(wchar_t (&where)[1024]) noexcept {
    wchar_t dir[1024]{}; wcscpy_s(dir, store.path); wchar_t* q = wcsrchr(dir, L'\\'); if (!q) return false; *q = 0;
    wchar_t app[MAX_PATH]{}; if (!GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH) || _wcsnicmp(dir, app, wcslen(app)) != 0) return false;   // saves live under APPDATA only
    SYSTEMTIME t{}; GetLocalTime(&t);
    wchar_t root[1024]{}; swprintf_s(root, L"%s\\EldenNR-RelicSaleBackup", dir); CreateDirectoryW(root, nullptr);
    swprintf_s(where, L"%s\\%04u%02u%02u-%02u%02u%02u", root, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
    if (!CreateDirectoryW(where, nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    wchar_t pat[1100]{}; swprintf_s(pat, L"%s\\NR*", dir);
    WIN32_FIND_DATAW f{}; HANDLE h = FindFirstFileW(pat, &f); if (h == INVALID_HANDLE_VALUE) return false;
    U32 n = 0; bool ok = true;
    do {
        if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        wchar_t a[1400]{}, b[1400]{}; swprintf_s(a, L"%s\\%s", dir, f.cFileName); swprintf_s(b, L"%s\\%s", where, f.cFileName);
        if (CopyFileW(a, b, FALSE)) ++n; else ok = false;
    } while (FindNextFileW(h, &f));
    FindClose(h);
    return ok && n > 0;
}
struct SaleItem { U32 handle, row; };
// what can go: relics in the list, not 喜爱, not in a vessel or a preset, isSalable
inline U32 SaleCandidates(SaleItem* out, U32 cap, U32& fav, U32& held, U32& kept, bool& read) noexcept {
    fav = held = kept = 0; read = false;
    auto* s = new (std::nothrow) Loadout{}; if (!s) return 0;
    static U32 busy[2048];   // game update thread only
    U32 n = 0;
    __try {
        if (!TakeLoadout(*s)) { delete s; return 0; }
        read = true;
        U32 nb = 0; auto add = [&](U32 h) { if (h && nb < 2048) busy[nb++] = h; };
        for (U32 v = 0; v < s->vesselCount; ++v) for (U32 h : s->vessels[v].h) add(h);
        const int presets = Read<int>(s->owner + 0x1F78); const UP base = s->owner + 0x30 + ((0 - (s->owner + 0x30)) & 7);
        for (int i = 0; i >= 0 && i < presets && i < 128; ++i) { const UP p = base + UP(i) * 0x50; if (!Read<U8>(p)) continue; for (int k = 0; k < 6; ++k) add(Read<U32>(p + 0x30 + 4 * k)); }
        for (U32 h : s->equipped) add(h);
        const UP list = s->pg + 0x3A0;   // inventory (pg+0x1D8) +0x1C8
        const U32 scan = Read<U32>(list + 0x70) + 1u;
        for (U32 i = 0; i < scan && i < 0x4000; ++i) {
            const UP e = Fn<UP(__fastcall*)(UP, U32)>(GetEntryRva)(list, i); if (!e) continue;
            const U32 h = Read<U32>(e); if (((h >> 28) & 7) != 4) continue;
            U32 id = 0; int ae[3], curse[3]; if (!RelicItem(h, id, ae, curse)) continue;
            ++held;
            if (Read<U8>(e + 0x10)) { ++fav; continue; }
            if (std::find(busy, busy + nb, h) != busy + nb) { ++kept; continue; }
            alignas(8) U8 wrap[24]{}; Fn<UP(__fastcall*)(void*, int)>(AntiqueRowRva)(wrap, static_cast<int>(id));
            const UP row = *reinterpret_cast<UP*>(wrap + 8); if (!row || !Read<U8>(row + 6)) continue;
            if (n < cap) out[n++] = {h, id};
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_OLD_SALE_EXCEPTION|stage=list"); n = 0; }
    delete s;
    return n;
}
inline bool SellOne(const SaleItem& it) noexcept {
    alignas(16) U8 item[0x108]{};
    bool sold = false;
    __try {
        U32 h = it.handle;
        Fn<void*(__fastcall*)(void*, const U32*)>(BuildItemRva)(item, &h);
        const bool same = Read<int>(reinterpret_cast<UP>(item) + 0x50) >= 0 && Read<U32>(reinterpret_cast<UP>(item) + 0x58) == it.handle &&
                          (Read<U32>(reinterpret_cast<UP>(item) + 0x54) & 0x0FFFFFFFu) == it.row;
        if (same) { Fn<void(__fastcall*)(void*, int, int)>(SellOneRva)(item, 1, -1); sold = true; }
        Fn<void(__fastcall*)(void*, void*)>(DestroyItemsRva)(item, item + 0x108);
    } __except (EXCEPTION_EXECUTE_HANDLER) { Log("RELIC_OLD_SALE_EXCEPTION|stage=sell|handle=%08x", it.handle); return false; }
    return sold;
}
// at the hub, once the world has stood still a while; runs again on the next launch until it is done
// 新版本进入前: at Core start (before the game reads a save) every %APPDATA%\Nightreign\<id> folder that has saves and no
// EldenNR-RelicBackup yet gets its NR* files copied to EldenNR-RelicBackup\<time>-first (once per folder). The launcher's
// update backup is the other half (release).
inline void FirstBackup() noexcept {
    wchar_t app[MAX_PATH]{}; if (!GetEnvironmentVariableW(L"APPDATA", app, MAX_PATH)) return;
    wchar_t pat[1024]{}; swprintf_s(pat, L"%s\\Nightreign\\*", app);
    WIN32_FIND_DATAW d{}; HANDLE h = FindFirstFileW(pat, &d); if (h == INVALID_HANDLE_VALUE) return;
    U32 dirs = 0, copied = 0, failed = 0;
    do {
        if (!(d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || d.cFileName[0] == L'.') continue;
        wchar_t dir[1024]{}; swprintf_s(dir, L"%s\\Nightreign\\%s", app, d.cFileName);
        wchar_t root[1100]{}; swprintf_s(root, L"%s\\EldenNR-RelicBackup", dir);
        if (GetFileAttributesW(root) != INVALID_FILE_ATTRIBUTES) continue;   // done before
        wchar_t sp[1100]{}; swprintf_s(sp, L"%s\\NR*", dir);
        WIN32_FIND_DATAW f{}; HANDLE s = FindFirstFileW(sp, &f); if (s == INVALID_HANDLE_VALUE) continue;
        SYSTEMTIME t{}; GetLocalTime(&t);
        wchar_t to[1200]{}; swprintf_s(to, L"%s\\%04u%02u%02u-%02u%02u%02u-first", root, t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond);
        ++dirs;
        if (!CreateDirectoryW(root, nullptr) || !CreateDirectoryW(to, nullptr)) { FindClose(s); ++failed; continue; }
        do {
            if (f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
            wchar_t a[1400]{}, c[1400]{}; swprintf_s(a, L"%s\\%s", dir, f.cFileName); swprintf_s(c, L"%s\\%s", to, f.cFileName);
            if (CopyFileW(a, c, FALSE)) ++copied; else ++failed;
        } while (FindNextFileW(s, &f));
        FindClose(s);
    } while (FindNextFileW(h, &d));
    FindClose(h);
    if (dirs) Log("RELIC_FIRST_BACKUP|folders=%u|files=%u|failed=%u", dirs, copied, failed);
}

// every launch looks once more, even after a finished sale: a save copied or restored over this lane (the launcher's
// 存档复制, 云存档, a backup) brings the old relics back, and the game refuses to depart once it holds too many (a player
// with 1956: the first sale sold 512, then a copy put all of them back). Sells all of them in one go (was 512 at most).
inline constexpr U32 kSaleMax = 0x4000;   // = the list scan limit
inline void OldSale(std::uint64_t now) noexcept {
    static std::uint64_t lastTry = 0; static bool backedUp = false, looked = false; static wchar_t where[1024]{};
    if ((store.oldSale && looked) || (lastTry && now - lastTry < 30000)) return;
    lastTry = now;
    if (!saleAbi.load()) { static bool said = false; if (!said) { said = true; Log("RELIC_OLD_SALE|abi=0|left_alone"); } return; }
    static SaleItem items[kSaleMax]; U32 fav = 0, held = 0, kept = 0; bool read = false;   // game update thread only
    const U32 n = SaleCandidates(items, kSaleMax, fav, held, kept, read);
    if (read) looked = true;
    if (!n) {
        if (read && !store.oldSale) { Exclusive l; store.oldSale = 1; store.dirty = true; Save(); }
        Log("RELIC_OLD_SALE|nothing|held=%u|fav=%u|kept=%u", held, fav, kept); return;
    }
    if (!backedUp) {
        backedUp = BackupSaves(where);
        Log("RELIC_OLD_SALE_BACKUP|ok=%u|to=%ls", unsigned(backedUp), where);
        if (!backedUp) return;   // try again later / next launch
    }
    const int before = Murk(); U32 sold = 0; bool capped = false;
    for (U32 i = 0; i < n; ++i) {
        if (Murk() >= 999000000) { capped = true; break; }   // at the cap: the rest waits for the next time
        if (SellOne(items[i])) ++sold;
    }
    const int after = Murk();
    {
        Exclusive l;
        if (sold && !store.oldNotice) store.oldSold = 0, store.oldMurk = 0;   // the last notice was seen: this one counts only this sale
        store.oldSold += sold; store.oldMurk += (after > before && before >= 0) ? after - before : 0;
        if (sold) store.oldNotice = 1;
        if (!capped) store.oldSale = 1;
        store.dirty = true; ++store.seq; Save();
    }
    Log("RELIC_OLD_SALE|asked=%u|sold=%u|murk=%d->%d|capped=%u|held=%u|fav=%u|kept=%u", n, sold, before, after, unsigned(capped), held, fav, kept);
}

// 回忆任务: m18 18002600/601 want 追踪者 (hero 1) carrying SpEffect 9760, which only the
// equipped relic's AE 11002 gave. Old relics can't be equipped any more, so holding it counts: Core puts 9760 on.
// 似骨石 needs nothing: m11 11002602/603 already only check hero 7 + holding 17002 (3[04] own).
inline constexpr U32 kSilverTear = 11002, kSilverTearMarker = 9760;
inline bool Holds(U32 want) noexcept {
    const UP pg = PlayerData(); if (!pg || !saleAbi.load()) return false;
    __try {
        const UP list = pg + 0x3A0;
        const U32 scan = Read<U32>(list + 0x70) + 1u;
        for (U32 i = 0; i < scan && i < 0x4000; ++i) {
            const UP e = Fn<UP(__fastcall*)(UP, U32)>(GetEntryRva)(list, i); if (!e) continue;
            const U32 h = Read<U32>(e); if (((h >> 28) & 7) != 4) continue;
            U32 id = 0; int ae[3], curse[3];
            if (RelicItem(h, id, ae, curse) && id == want) return true;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return false;
}
struct Tear { std::uint64_t at{}; UP chr{}; int held{-1}; bool on{}; };
inline Tear tear{};
inline void TearTick(UP chr, std::uint64_t now) noexcept {   // hub and sortie, every 2 s
    if (!chr || (chr == tear.chr && now - tear.at < 2000)) return;
    if (chr != tear.chr) { tear = Tear{}; tear.chr = chr; }
    tear.at = now;
    const int hero = Hero();
    const bool held = hero == 0 && Holds(kSilverTear);
    if (int(held) != tear.held) { tear.held = held; Log("RELIC_TEAR|held=%d|hero=%d", int(held), hero); }
    if (held) { if (!Has(chr, kSilverTearMarker)) { Apply(chr, kSilverTearMarker, tear.on ? "tear_again" : "tear", tear.on); tear.on = true; } }
    else if (tear.on) { if (Has(chr, kSilverTearMarker)) Remove(chr, kSilverTearMarker, "tear_gone"); tear.on = false; }
}
