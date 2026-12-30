#include <windows.h>
#include "param_patch.h"
#include "pack_bridge.h"
#include <cstdio>
#include <cstring>
#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <cmath>
#include <limits>

using namespace abyss;

// PARAM blob layout (as loaded from regulation.bin):
//   +0x00 u32 rowNamesOffset   +0x0A u16 rowCount   +0x10 u64 typeStringOffset
//   +0x40 rows[rowCount] {u32 id, u32 pad, u64 dataOffset, u64 nameOffset}
struct RowEntry { uint32_t id, pad; uint64_t data, name; };

uint8_t* ParamPatcher::Table::Row(int id) const {
    __try {
    if (!base) return nullptr;
    auto* rows_ = reinterpret_cast<const RowEntry*>(base + 0x40);
    // The bundled NpcParam contains two inserted blocks out of ID order.
    if (!sorted) {
        for (int i = 0; i < rows; ++i) if ((int)rows_[i].id == id) return base + rows_[i].data;
        return nullptr;
    }
    int lo = 0, hi = rows - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if ((int)rows_[mid].id == id) return base + rows_[mid].data;
        if ((int)rows_[mid].id < id) lo = mid + 1; else hi = mid - 1;
    }
    return nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}

static bool Readable(DWORD protect) {
    if (protect & (PAGE_GUARD | PAGE_NOACCESS)) return false;
    return (protect & (PAGE_READWRITE | PAGE_READONLY | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE)) != 0;
}

// Do not change protection on pages shared with the game's heap allocator.
// A retired allocation may still be committed, so protection alone is never
// sufficient: restoration also checks the table directory and our last write.
static bool WritableRange(const void* at, size_t n) {
    MEMORY_BASIC_INFORMATION mbi{};
    if (!at || !n || !VirtualQuery(at, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT ||
        (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) ||
        !(mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY))) return false;
    auto begin = reinterpret_cast<uintptr_t>(at);
    auto end = reinterpret_cast<uintptr_t>(mbi.BaseAddress) + mbi.RegionSize;
    return begin < end && n <= end - begin;
}

static bool CopyBytes(void* dst, const void* src, size_t n) {
    __try { memcpy(dst, src, n); return true; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

static bool EqualBytes(const void* a, const void* b, size_t n) {
    __try { return memcmp(a, b, n) == 0; }
    __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}


struct ParsedParam { int rows; size_t firstData, dataEnd, typeOffset; };
// Only the NR wide PARAM container structure is fixed here. Type/name offsets,
// row counts and row addresses are always taken from a validated live header.
// The optional 深渊 tables after the managed ones (通货膨胀, 扶不起), located only when a run needs them.
// NpcThinkParam (万人迷's chase; NR row 228 bytes, 3111 rows in regulation 1eee3745).
static constexpr int kShopLineup = kManagedParamCount, kSystemCommon = kManagedParamCount + 1, kNpcThink = kManagedParamCount + 2, kLastTable = kNpcThink;
static const char* TableType(int t) {
    return t == kShopLineup ? "SHOP_LINEUP_PARAM" : t == kSystemCommon ? "GAME_SYSTEM_COMMON_PARAM_ST" : t == kNpcThink ? "NPC_THINK_PARAM_ST" : kManagedParamType[t];
}
static size_t TableRowSize(int t) { return t == kShopLineup ? 64 : t == kSystemCommon ? 1200 : t == kNpcThink ? 228 : kManagedParamRowSize[t]; }
// +0x88 -> +0x80 -> +0x80 = the table (accessor 0xE9E680, reader 0xE7DDEB). The index of a table is checked by its name in
// the game's own list (0x39B3C40, 16 bytes each: wide name, index), so another game build is noticed and not misread.
// Until now the tables were searched in memory by their looks. The regulation is loaded more than once, an old copy stays
// readable for the rest of the session, and pages that are not resident are skipped, so the search could take a table the
static constexpr uintptr_t kRepoSlotRva = 0x3C28880, kRepoNamesRva = 0x39B3C40;
static constexpr int kRepoIndex[] = {0x0F, 0xF4, 0xF8, 0xC2, 0x14, 0xF7, 0x1D, 0x92, 0x09};
static_assert(std::size(kRepoIndex) == size_t(kLastTable) + 1);
static const char* TableName(int t) {
    return t == kShopLineup ? "ShopLineupParam" : t == kSystemCommon ? "GameSystemCommonParam" : t == kNpcThink ? "NpcThinkParam" : kManagedParamNames[t];
}
static bool RepoNamesMatch(uintptr_t image) {
    __try {
        for (int t = 0; t <= kLastTable; ++t) {
            const auto entry = image + kRepoNamesRva + uintptr_t(kRepoIndex[t]) * 16;
            const auto* wide = *reinterpret_cast<const wchar_t* const*>(entry);
            if (*reinterpret_cast<const uint32_t*>(entry + 8) != uint32_t(kRepoIndex[t]) || !wide) return false;
            const char* name = TableName(t);
            size_t i = 0;
            for (; name[i]; ++i) if (wide[i] != wchar_t(name[i])) return false;
            if (wide[i]) return false;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Null: the regulation is not loaded (or was dropped).
static uint8_t* ReadRepo(uintptr_t image, int index) {
    __try {
        const auto repo = *reinterpret_cast<const uintptr_t*>(image + kRepoSlotRva);
        if (!repo) return nullptr;
        const auto entry = repo + uintptr_t(index) * 0x48;
        if (!*reinterpret_cast<const uint32_t*>(entry + 0x80)) return nullptr;
        const auto resource = *reinterpret_cast<const uintptr_t*>(entry + 0x88);
        const auto holder = resource ? *reinterpret_cast<const uintptr_t*>(resource + 0x80) : 0;
        return holder ? *reinterpret_cast<uint8_t* const*>(holder + 0x80) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return nullptr; }
}
bool ParamPatcher::NativeTable(int t, uint8_t*& base) {
    base = nullptr;
    static const auto image = reinterpret_cast<uintptr_t>(GetModuleHandleW(nullptr));
    static const bool usable = RepoNamesMatch(image);
    if (!usable || t < 0 || t > kLastTable) return false;
    base = ReadRepo(image, kRepoIndex[t]);
    return true;
}
bool (*ParamPatcher::nativeLookup)(int, uint8_t*&) = ParamPatcher::NativeTable;

static bool ParseParam(uint8_t* p, size_t available, int t, ParsedParam& out) {
    __try {
        if (!p || t < 0 || t > kLastTable || available < 0x58) return false;
        const uint16_t count = *(uint16_t*)(p + 0xA);
        const uint64_t type = *(uint64_t*)(p + 0x10);
        const uint32_t names = *(uint32_t*)p;
        const size_t directory = 0x40 + size_t(count) * sizeof(RowEntry);
        const size_t textLen = strlen(TableType(t)) + 1;
        if (!count || directory > available || type < directory || type > available ||
            textLen > available - size_t(type) || names < directory || names > available ||
            memcmp(p + type, TableType(t), textLen)) return false;
        const auto* rows = reinterpret_cast<const RowEntry*>(p + 0x40);
        const size_t dataEnd = std::min<size_t>(names, size_t(type));
        uint64_t first = rows[0].data;
        if (first < directory || first >= dataEnd) return false;
        for (int i = 0; i < count; ++i) {
            if (rows[i].data > dataEnd || TableRowSize(t) > dataEnd - size_t(rows[i].data) ||
                rows[i].data != first + uint64_t(i) * TableRowSize(t) ||
                (i && (t == kNpcThink ? (int)rows[i].id < (int)rows[i-1].id : (int)rows[i].id <= (int)rows[i-1].id))) return false;   // NpcThink: every row by index, a repeated id is harmless
        }
        // ITEMLOT_PARAM_ST is also used by map lots. Private enemy-lot anchors
        // must be present before the scanner accepts a candidate of that type.
        // ShopLineupParam_Recipe shares the type; the lineup table's first rows tell them apart.
        if (t == kShopLineup && (count < 2 || rows[0].id != 1 || rows[1].id != 2000)) return false;
        if (t == kSystemCommon && (count != 1 || rows[0].id != 0)) return false;
        if (t == kNpcThink && count < 100) return false;
        if (t == kRewardLots) {
            for (int required : kRewardLotAnchors) {
                bool present = false;
                for (int i = 0; i < count; ++i) if (int(rows[i].id) == required) { present = true; break; }
                if (!present) return false;
            }
        }
        out = {int(count), size_t(first), dataEnd, size_t(type)};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// the scans read only pages in the working set. NR commits its heaps whole at start (MAIN up to 3 GB,
// GFX 3.5 GB, HAVOK, MO_WWISE, ...). A committed page that was never touched takes no RAM until it is read, and
// reading it makes the system give it one. Reading every committed page made all of them resident: on a 32 GB PC
// the first boot scan (before the regulation loads, so 0/6, 4.3 s) took the game from ~6 to ~11.5 GB, and 16 GB
// machines paged for a minute per scan and never finished booting.
// The tables are written when the regulation loads, so their pages are resident; an untouched page holds none.
namespace {
struct WsBlock { void* va; ULONG_PTR attributes; };   // PSAPI_WORKING_SET_EX_INFORMATION; attributes bit 0 = resident
using QueryWsFn = BOOL(WINAPI*)(HANDLE, PVOID, DWORD);
QueryWsFn QueryWs() {
    static const QueryWsFn fn = reinterpret_cast<QueryWsFn>(
        GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "K32QueryWorkingSetEx"));
    return fn;
}
constexpr size_t kPage = 4096;
constexpr uintptr_t kWindow = uintptr_t(256) << 20;   // around tables already found, read whole
constexpr uintptr_t kMaxSpan = uintptr_t(1) << 30;    // found tables farther apart than this: no window
bool Resident(const void* at) {
    const QueryWsFn query = QueryWs();
    WsBlock b{reinterpret_cast<void*>(uintptr_t(at) & ~uintptr_t(kPage - 1)), 0};
    return !query || !query(GetCurrentProcess(), &b, sizeof b) || (b.attributes & 1);
}
// Runs of resident pages, one query per 4096 pages (16 MiB). If the query fails, every page counts as resident.
class ResidentRuns {
public:
    size_t read = 0, skipped = 0;   // bytes
    // fn(runBegin, runEnd) returns false to stop.
    template <class F> bool ForEach(uint8_t* begin, uint8_t* end, F&& fn) {
        const QueryWsFn query = QueryWs();
        uint8_t* run = nullptr;
        uint8_t* at = begin;
        while (at + kPage <= end) {
            const size_t n = (std::min)(blocks_.size(), size_t(end - at) / kPage);
            for (size_t i = 0; i < n; ++i) blocks_[i] = {at + i * kPage, 0};
            const bool ok = query && query(GetCurrentProcess(), blocks_.data(), DWORD(n * sizeof(WsBlock)));
            for (size_t i = 0; i < n; ++i) {
                uint8_t* page = at + i * kPage;
                if (!ok || (blocks_[i].attributes & 1)) { if (!run) run = page; read += kPage; continue; }
                skipped += kPage;
                if (run && !fn(run, page)) return false;
                run = nullptr;
            }
            at += n * kPage;
        }
        return !run || fn(run, at);
    }
private:
    std::vector<WsBlock> blocks_ = std::vector<WsBlock>(4096);
};
struct Region { uint8_t* base; uint8_t* end; };
std::vector<Region> ReadableRegions() {
    std::vector<Region> regions;
    MEMORY_BASIC_INFORMATION mbi{};
    for (uint8_t* addr = nullptr; VirtualQuery(addr, &mbi, sizeof mbi);) {
        auto* end = (uint8_t*)mbi.BaseAddress + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && Readable(mbi.Protect) &&
            !(mbi.Protect & (PAGE_NOCACHE | PAGE_WRITECOMBINE)))
            regions.push_back({(uint8_t*)mbi.BaseAddress, end});
        if (end <= addr) break;
        addr = end;
    }
    return regions;
}
// A directory-shaped header whose type string sits on a page that is not resident is skipped in a resident scan:
// reading it would bring that page in (a random one for the many false candidates in a heap).
bool TypeResident(uint8_t* p, size_t remaining) {
    const uint64_t type = *(uint64_t*)(p + 0x10);
    return type < remaining && Resident(p + type) && (remaining - type < 48 || Resident(p + type + 47));
}
}  // namespace

// Like the author's scanner, one SEH frame per call and aligned heap steps.
// A directory-shaped header is required before touching the variable type string.
// [begin, end) is a run of resident pages (residentOnly) or a whole range inside a region ending at limit: headers
// are read inside [begin, end), a candidate's checks may read on to limit (its type string and row directory).
static int ScanRegion(uint8_t* begin, uint8_t* end, uint8_t* limit, bool residentOnly, uint8_t** hits, int* kinds,
                      const bool* need) {
    int n = 0;
    bool found[kManagedParamCount]{};
    __try {
        for (uint8_t* p = begin; p + 0x58 <= end; p += 16) {
            const size_t remaining = size_t(limit - p);
            const uint16_t count = *(uint16_t*)(p + 0xA);
            if (!count) continue;
            const size_t directory = 0x40 + size_t(count) * sizeof(RowEntry);
            const uint64_t first = *(uint64_t*)(p + 0x48);
            if (directory > remaining || first < directory || first > remaining || first - directory > 4096) continue;
            if (residentOnly && !TypeResident(p, remaining)) continue;
            for (int t = 0; t < kManagedParamCount; ++t) {
                if (!need[t] || found[t]) continue;
                ParsedParam parsed{};
                if (ParseParam(p, remaining, t, parsed)) {
                    hits[n] = p; kinds[n++] = t; found[t] = true;
                }
            }
            bool done = true;
            for (int t = 0; t < kManagedParamCount; ++t) if (need[t] && !found[t]) done = false;
            if (done) break;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return n;
}

bool ParamPatcher::BuildTable(int param, uint8_t* base, size_t size, Table& out) {
    ParsedParam p{};
    if (!ParseParam(base, size, param, p)) return false;
    Table tb;
    tb.base = base; tb.rows = p.rows; tb.rowSize = TableRowSize(param);
    tb.firstData = p.firstData; tb.dataEnd = p.dataEnd; tb.typeOffset = p.typeOffset;
    tb.identity.resize(0x40 + size_t(tb.rows) * sizeof(RowEntry));
    if (!CopyBytes(tb.identity.data(), base, tb.identity.size())) return false;
    if (param == kSpEffect && (!tb.Row(877001) || !tb.Row(877005) || !tb.Row(7000))) return false;
    if (param == kChaosCorrect && !tb.Row(7700)) return false;
    out = std::move(tb);   // a rejected candidate leaves `out` as it was
    return true;
}

bool ParamPatcher::AdoptTable(int param, uint8_t* base, size_t size) {
    Table tb;
    if (!BuildTable(param, base, size, tb)) return false;
    tables_[param] = std::move(tb);
    return true;
}

bool ParamPatcher::BuildNative(int param, Table& out) {
    uint8_t* base = nullptr;
    MEMORY_BASIC_INFORMATION mbi{};
    if (!nativeLookup(param, base) || !base || !VirtualQuery(base, &mbi, sizeof mbi) || mbi.State != MEM_COMMIT ||
        !Readable(mbi.Protect)) return false;
    return BuildTable(param, base, size_t(uintptr_t(mbi.BaseAddress) + mbi.RegionSize - uintptr_t(base)), out) && CheckTable(param, out);
}
// False: the game reads this table somewhere else now.
static bool StillNative(int t, const uint8_t* base) {
    uint8_t* now = nullptr;
    return !ParamPatcher::nativeLookup(t, now) || now == base;
}
bool ParamPatcher::AdoptNative() {
    if (activeTableCount_ != kManagedParamCount || !NativeUsable()) return false;
    for (int t = 0; t < kManagedParamCount; ++t) {
        if (tables_[t].live && StillNative(t, tables_[t].base)) continue;
        Table fresh;
        if (!BuildNative(t, fresh)) { located_ = false; return false; }
        tables_[t] = std::move(fresh);
        if (!Recover(t)) { tables_[t] = {}; located_ = false; return false; }
    }
    located_ = true;
    return true;
}
static bool LockWithin(std::recursive_mutex& mutex, unsigned waitMs);
bool ParamPatcher::FollowMoved(unsigned waitMs) {
    if (!LockWithin(mutex_, waitMs)) return false;
    std::lock_guard<std::recursive_mutex> lock(mutex_, std::adopt_lock);
    if (!NativeUsable()) return false;
    RecoverOptional();
    if (!located_) return false;
    bool moved = false;
    for (int t = 0; t < activeTableCount_ && !moved; ++t) {
        uint8_t* now = nullptr;
        moved = nativeLookup(t, now) && now && now != tables_[t].base;   // null: between two loads, look again
    }
    const bool wanted[kOptionalTables] = {curseShopMissing_, curseSystemMissing_, curseThinkMissing_};
    for (int i = 0; i < kOptionalTables && !moved && applied_ && curse_.on; ++i) {
        const int t = kManagedParamCount + i;
        uint8_t* now = nullptr;
        if (nativeLookup(t, now) && now) moved = tables_[t].base ? now != tables_[t].base : wanted[i] && now != optionalSeen_[i];
    }
    if (!moved) return false;
    const bool written = applied_;
    const Layers layers = appliedLayers_;
    // Locate may have completed between two waves, before the host's next
    // Prepared tick. Only ResumePrepared is allowed to authorize that write.
    const uint64_t request = written ? preparedRequest_ : interruptedRequest_;
    RefreshTables();
    RestoreOwned();
    const bool clean = !lastConflicts_;   // a row another owner changed stays theirs: no second strength on top of ours
    const bool ok = AdoptNative() && CaptureBaseline();
    located_ = ok;
    const auto pending = curse_;
    if (written) curse_ = appliedCurse_;
    if (request && clean && (!written || !ok)) interruptedRequest_ = request;
    const bool again = ok && written && clean && Apply(layers, appliedLater_, request);
    curse_ = pending;
    char text[256];
    snprintf(text, sizeof text, "PARAM tables moved: SpEffect=%p Correct=%p; adopted=%d; were applied=%d; applied again=%d; ",
        tables_[kSpEffect].base, tables_[kChaosCorrect].base, ok ? 1 : 0, written ? 1 : 0, again ? 1 : 0);
    report_ = text + report_;
    return true;
}

bool ParamPatcher::CheckTable(int t, Table& tb) {
    tb.live = tb.writable = false;
    if (!tb.base) return false;
    MEMORY_BASIC_INFORMATION mbi{};
    ParsedParam parsed{};
    bool exists = false;
    if (VirtualQuery(tb.base, &mbi, sizeof mbi) && mbi.State == MEM_COMMIT && Readable(mbi.Protect)) {
        const uintptr_t end = uintptr_t(mbi.BaseAddress) + mbi.RegionSize;
        exists = uintptr_t(tb.base) < end && ParseParam(tb.base, end - uintptr_t(tb.base), t, parsed) &&
            !tb.identity.empty() && EqualBytes(tb.base, tb.identity.data(), tb.identity.size());
        tb.writable = exists && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
            (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
            tb.dataEnd <= end - uintptr_t(tb.base);
    }
    tb.live = exists;
    return exists;
}

void ParamPatcher::Detach(int t) {
    if (backups_.empty()) return;
    auto& tb = tables_[t];
    Detached old;
    for (auto& entry : backups_) if (entry.param == t) old.rows.push_back(std::move(entry));
    if (old.rows.empty()) return;
    old.base = uintptr_t(tb.base);
    old.directory = std::move(tb.identity);
    auto& slots = detached_[t];
    if (slots[0].base) slots[1] = std::move(slots[0]);
    slots[0] = std::move(old);
}

// A previously patched copy may return after its curse was turned off.
// Do not replace a tracked table or its journal to clean up a different copy.
void ParamPatcher::RecoverOptional() {
    for (int t = kManagedParamCount; t <= kLastTable; ++t) {
        const auto& saved = detached_[t];
        if (!saved[0].base && !saved[1].base) continue;
        uint8_t* now = nullptr;
        if (!nativeLookup(t, now) || !now || now == tables_[t].base ||
            (uintptr_t(now) != saved[0].base && uintptr_t(now) != saved[1].base)) continue;
        Table fresh;
        if (BuildNative(t, fresh) && fresh.base == now) Recover(t, fresh);
    }
}

bool ParamPatcher::Recover(int t, const Table& tb) {
    if (!tb.live || !tb.base) return true;
    for (auto& saved : detached_[t]) {
        if (saved.base != uintptr_t(tb.base)) continue;
        if (saved.directory != tb.identity) { saved = {}; continue; }
        uint8_t* current = nullptr;
        if (!tb.writable || !nativeLookup(t, current) || current != tb.base ||
            !EqualBytes(current, tb.identity.data(), tb.identity.size())) return false;
        for (const auto& row : saved.rows) {
            const size_t off = uintptr_t(row.at) - saved.base;
            if (off < tb.firstData || off >= tb.dataEnd || row.written.size() > tb.dataEnd - off) return false;
            // A reused address with fresh data and third-party changes are not our writes.
            auto* at = current + off;
            if (EqualBytes(at, row.written.data(), row.written.size()) &&
                !CopyBytes(at, row.bytes.data(), row.bytes.size())) return false;
        }
        saved = {};
    }
    return true;
}

bool ParamPatcher::RefreshTables() {
    RecoverOptional();
    lastQueries_ = 0;
    bool all = true;
    for (int i = 0; i < activeTableCount_ + kOptionalTables; ++i) {
        // the optional tables never block the others
        const bool optional = i >= activeTableCount_;
        const int t = optional ? kManagedParamCount + (i - activeTableCount_) : i;
        auto& tb = tables_[t];
        if (optional && !tb.base) continue;
        if (tb.base) ++lastQueries_;
        const bool moved = tb.base && !StillNative(t, tb.base);
        if (moved) Detach(t);
        if (moved || !CheckTable(t, tb)) { tb = {}; if (!optional) all = false; }
    }
    located_ = all;
    if (!all) baseline_.ready = false;
    return all;
}

// The memory scan (a second or more; a player whose regulation never matched rescanned for good)
// runs without mutex_: callers on the Present thread (SetCurse from the co-op client poll, Report, ...)
// took the same lock and waited out every scan. The known tables' re-check runs unlocked too, on copies:
// its VirtualQuery walks the whole heap arena (~10 ms a GB, NR's arenas are that big). The lock covers
// only taking the copies and writing the result back.
bool ParamPatcher::Locate() {
    Table known[kManagedParamCount];
    {
        std::lock_guard<std::recursive_mutex> lock(mutex_);
        activeTableCount_ = kManagedParamCount;
        if (applied_) return located_;
        for (int t = 0; t < kManagedParamCount; ++t) known[t] = tables_[t];
    }
    bool have[kManagedParamCount]{};
    int found = 0;
    for (int t = 0; t < kManagedParamCount; ++t) {
        have[t] = StillNative(t, known[t].base) && CheckTable(t, known[t]);
        if (!have[t]) known[t].live = false;
        else ++found;
    }
    Table fresh[kManagedParamCount];
    const bool native = NativeUsable();
    if (native) for (int t = 0; t < kManagedParamCount; ++t)
        if (!have[t] && BuildNative(t, fresh[t])) { have[t] = true; ++found; }
    const auto regions = native ? std::vector<Region>{} : ReadableRegions();
    auto scan = [&](uint8_t* begin, uint8_t* end, uint8_t* limit, bool residentOnly) {
        bool need[kManagedParamCount];
        for (int t = 0; t < kManagedParamCount; ++t) need[t] = !have[t];
        uint8_t* hits[kManagedParamCount]{}; int kinds[kManagedParamCount]{};
        const int n = ScanRegion(begin, end, limit, residentOnly, hits, kinds, need);
        for (int i = 0; i < n; ++i) {
            const int t = kinds[i];
            if (!have[t] && BuildTable(t, hits[i], size_t(limit - hits[i]), fresh[t])) { have[t] = true; ++found; }
        }
        return found < kManagedParamCount;
    };
    ResidentRuns runs;
    for (auto it = regions.rbegin(); it != regions.rend() && found < kManagedParamCount; ++it)
        runs.ForEach(it->base, it->end, [&](uint8_t* b, uint8_t* e) { return scan(b, e, it->end, true); });
    // Some tables found, others not: a page of theirs may have left the working set (the regulation's tables are
    // loaded together, all nine within ~41 MiB on). Read the window around the found ones whole, once per
    // window, and only when the previous scan saw the same window: a scan in the middle of the regulation load also
    // finds a part, and reading then would page in up to ~0.5 GB of heap for nothing.
    size_t windowRead = 0;
    static std::atomic<uintptr_t> seenLo{0}, seenHi{0}, readLo{0}, readHi{0};
    if (!native && found && found < kManagedParamCount) {
        uintptr_t lo = UINTPTR_MAX, hi = 0;
        for (int t = 0; t < kManagedParamCount; ++t) {
            const auto* b = known[t].live ? known[t].base : fresh[t].base;
            if (have[t] && b) { lo = (std::min)(lo, uintptr_t(b)); hi = (std::max)(hi, uintptr_t(b)); }
        }
        const bool seen = (seenLo.exchange(lo) == lo) & (seenHi.exchange(hi) == hi);
        const bool read = readLo.load() == lo && readHi.load() == hi;
        if (lo <= hi && hi - lo <= kMaxSpan && seen && !read) {
            readLo = lo; readHi = hi;
            const uintptr_t from = (lo > kWindow ? lo - kWindow : 0) & ~uintptr_t(kPage - 1), to = hi + kWindow;
            for (auto it = regions.rbegin(); it != regions.rend() && found < kManagedParamCount; ++it) {
                const uintptr_t b = (std::max)(uintptr_t(it->base), from), e = (std::min)(uintptr_t(it->end), to);
                if (b >= e) continue;
                windowRead += e - b;
                scan((uint8_t*)b, (uint8_t*)e, it->end, false);
            }
        }
    } else {
        seenLo = 0; seenHi = 0;
    }
    for (int t = 0; t < kManagedParamCount; ++t)
        if (fresh[t].base && !(StillNative(t, fresh[t].base) && CheckTable(t, fresh[t]))) { fresh[t] = {}; have[t] = false; --found; }
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (applied_) return located_;   // applied while the scan ran: its tables stand
    bool all = true;
    for (int t = 0; t < kManagedParamCount; ++t) {
        auto& tb = tables_[t];
        if (tb.base == known[t].base) {   // a table another path (Restore, ...) replaced meanwhile stays as it is
            if (known[t].live) { tb.live = true; tb.writable = known[t].writable; }
            else {
                tb = std::move(fresh[t]);
                if (!Recover(t)) tb = {};
            }
        }
        if (!tb.base || !tb.live) all = false;
    }
    if (!all) baseline_.ready = false;
    const bool ok = all && CaptureBaseline();
    located_ = ok;
    char text[384];
    snprintf(text, sizeof text, "dynamic PARAM locate %d/%d; SpEffect=%p rows=%d; Correct=%p rows=%d; anchors=%s; "
        "%s; resident %zu MiB, skipped %zu MiB, window %zu MiB",
        found, kManagedParamCount, tables_[kSpEffect].base, tables_[kSpEffect].rows,
        tables_[kChaosCorrect].base, tables_[kChaosCorrect].rows, ok ? "valid" : "pending",
        native ? "source=repository" : "source=scan", runs.read >> 20, runs.skipped >> 20, windowRead >> 20);
    report_ = text;
    if (native && !all) {   // which ones: not loaded yet, or a regulation of another version
        for (int t = 0; t < kManagedParamCount; ++t) if (!tables_[t].live) {
            uint8_t* at = nullptr;
            nativeLookup(t, at);
            snprintf(text, sizeof text, "; %s %s", TableName(t), at ? "refused" : "not loaded");
            report_ += text;
        }
    }
    return ok;
}

// [begin, end) and limit as in ScanRegion.
static uint8_t* ScanOptional(uint8_t* begin, uint8_t* end, uint8_t* limit, bool residentOnly, int table) {
    __try {
        for (uint8_t* p = begin; p + 0x58 <= end; p += 16) {
            const size_t remaining = size_t(limit - p);
            const uint16_t count = *(uint16_t*)(p + 0xA);
            if (!count) continue;
            const size_t directory = 0x40 + size_t(count) * sizeof(RowEntry);
            const uint64_t first = *(uint64_t*)(p + 0x48);
            if (directory > remaining || first < directory || first > remaining || first - directory > 4096) continue;
            if (residentOnly && !TypeResident(p, remaining)) continue;
            ParsedParam parsed{};
            if (ParseParam(p, remaining, table, parsed)) return p;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return nullptr;
}

// An optional 深渊 table: one scan the first time a run needs it, newest allocations first. Resident pages first
// (see ResidentRuns), then the window around the managed tables (the regulation's tables are loaded together).
bool ParamPatcher::LocateOptional(int table) {
    if (NativeUsable()) {
        Table fresh;
        nativeLookup(table, optionalSeen_[table - kManagedParamCount]);
        if (!BuildNative(table, fresh)) return false;
        tables_[table] = std::move(fresh);
        if (!Recover(table)) { tables_[table] = {}; return false; }
        return true;
    }
    const auto regions = ReadableRegions();
    bool adopted = false;
    ResidentRuns runs;
    for (auto it = regions.rbegin(); it != regions.rend() && !adopted; ++it)
        runs.ForEach(it->base, it->end, [&](uint8_t* b, uint8_t* e) {
            uint8_t* hit = ScanOptional(b, e, it->end, true, table);
            adopted = hit && AdoptTable(table, hit, size_t(it->end - hit));
            return !adopted;
        });
    uintptr_t lo = UINTPTR_MAX, hi = 0;
    for (int t = 0; t < kManagedParamCount; ++t)
        if (tables_[t].base) { lo = (std::min)(lo, uintptr_t(tables_[t].base)); hi = (std::max)(hi, uintptr_t(tables_[t].base)); }
    if (!adopted && lo <= hi && hi - lo <= kMaxSpan) {
        const uintptr_t from = (lo > kWindow ? lo - kWindow : 0) & ~uintptr_t(kPage - 1), to = hi + kWindow;
        for (auto it = regions.rbegin(); it != regions.rend() && !adopted; ++it) {
            const uintptr_t b = (std::max)(uintptr_t(it->base), from), e = (std::min)(uintptr_t(it->end), to);
            if (b >= e) continue;
            uint8_t* hit = ScanOptional((uint8_t*)b, (uint8_t*)e, it->end, false, table);
            adopted = hit && AdoptTable(table, hit, size_t(it->end - hit));
        }
    }
    RefreshTables();
    return tables_[table].live;
}

bool ParamPatcher::AttachOptionalForTest(int table, std::span<uint8_t> bytes) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const bool ok = AdoptTable(table, bytes.data(), bytes.size());
    RefreshTables();
    return ok && tables_[table].live;
}
bool ParamPatcher::AttachShopForTest(std::span<uint8_t> shop) { return AttachOptionalForTest(kShopLineup, shop); }
bool ParamPatcher::AttachSystemForTest(std::span<uint8_t> system) { return AttachOptionalForTest(kSystemCommon, system); }
bool ParamPatcher::AttachThinkForTest(std::span<uint8_t> think) { return AttachOptionalForTest(kNpcThink, think); }

bool ParamPatcher::AttachForTest(std::span<uint8_t> spEffect, std::span<uint8_t> correct) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Restore();
    activeTableCount_ = kParamCount;
    for (auto& tb : tables_) tb = {};
    bool ok = AdoptTable(kSpEffect, spEffect.data(), spEffect.size()) &&
              AdoptTable(kChaosCorrect, correct.data(), correct.size()) && RefreshTables() && CaptureBaseline();
    located_ = ok;
    report_ = ok ? "actual input PARAMs attached and validated" : "invalid input PARAM structure/anchors";
    return ok;
}

bool ParamPatcher::Write(int param, uint8_t* at, const void* src, size_t n) {
    const auto& tb = tables_[param];
    const auto begin = reinterpret_cast<uintptr_t>(tb.base);
    const auto target = reinterpret_cast<uintptr_t>(at);
    if (!tb.base || target < begin + tb.identity.size() || target >= begin + tb.dataEnd ||
        n > begin + tb.dataEnd - target || !tb.writable ||
        !EqualBytes(tb.base, tb.identity.data(), 0x40)) return false;
    uint64_t firstData;
    memcpy(&firstData, tb.identity.data() + 0x48, sizeof firstData);
    if (target < begin + firstData) return false;
    size_t row = (target - begin - firstData) / tb.rowSize;
    auto* rowAt = tb.base + firstData + row * tb.rowSize;
    size_t offset = at - rowAt;
    if (row >= size_t(tb.rows) || offset + n > tb.rowSize) return false;
    auto found = backupIndex_.find(rowAt);
    Backup* backup = nullptr;
    if (found == backupIndex_.end()) {
        Backup fresh{rowAt, std::vector<uint8_t>(tb.rowSize), std::vector<uint8_t>(tb.rowSize), param};
        if (!CopyBytes(fresh.bytes.data(), rowAt, tb.rowSize)) return false;
        fresh.written = fresh.bytes;
        if (!CopyBytes(fresh.written.data() + offset, src, n)) return false;
        if (fresh.bytes == fresh.written) return true;
        backupIndex_[rowAt] = backups_.size();
        backups_.push_back(std::move(fresh));
        backup = &backups_.back();
    } else {
        backup = &backups_[found->second];
        if (!EqualBytes(rowAt, backup->written.data(), tb.rowSize)) return false;
        if (!CopyBytes(backup->written.data() + offset, src, n)) return false;
    }
    // One journal entry per row, including overlapping copies/field writes.
    // Restoring an intermediate patch can corrupt a fresh allocation that
    // happens to occupy the same address with an identical PARAM directory.
    if (!CopyBytes(at, backup->written.data() + offset, n)) return false;
    return true;
}


// The author's whole-row journal and last-write comparison are retained. Retired
// allocations and rows changed by another owner are never restored blindly.
void ParamPatcher::RestoreOwned() {
    preparedRequest_ = interruptedRequest_ = 0;
    size_t restored = 0, skipped = 0, retired = 0;
    for (auto it = backups_.rbegin(); it != backups_.rend(); ++it) {
        const auto& tb = tables_[it->param];
        if (!tb.live) { ++retired; continue; }   // the game reads another table now: nothing of ours is in it
        if (!tb.writable || !EqualBytes(tb.base, tb.identity.data(), 0x40) || !EqualBytes(it->at, it->written.data(), it->written.size()) ||
            !CopyBytes(it->at, it->bytes.data(), it->bytes.size())) { ++skipped; continue; }
        ++restored;
    }
    backups_.clear(); backupIndex_.clear();
    lastSkipped_ = skipped + retired; lastConflicts_ = skipped;
    applied_ = false; actual_.ready = false; murkActive_ = false; phase2Writes_ = 0;
    char text[192];
    snprintf(text, sizeof text, "param restore: %zu rows restored, %zu retired/changed rows skipped; %zu memory queries",
        restored, lastSkipped_, lastQueries_);
    report_ = text;
}
void ParamPatcher::Restore() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    RefreshTables();
    RestoreOwned();
}

static bool ReadFloat(const uint8_t* row, const FloatField& field, double& value) {
    float f = 0;
    if (!row || !CopyBytes(&f, row + field.offset, sizeof f) || !std::isfinite(f) || f < 0) return false;
    value = f;
    return true;
}
abyss::PanelStats ParamPatcher::ReadStats(int row) const {
    PanelStats result;
    result.sourceRow = row;
    const uint8_t* p = tables_[kSpEffect].Row(row);
    bool ok = ReadFloat(p, kHealthField, result.health) && ReadFloat(p, kToughnessField, result.toughness);
    for (size_t i = 0; i < result.attack.size(); ++i) ok = ReadFloat(p, kAttackFields[i], result.attack[i]) && ok;
    for (size_t i = 0; i < result.resistance.size(); ++i) {
        ok = ReadFloat(p, kResistanceFields[i], result.resistance[i]) && ok;
        result.resistanceDirection[i] = baseline_.resistanceDirection[i];
    }
    result.ready = ok && result.health > 0;
    return result;
}
bool ParamPatcher::CaptureBaseline() {
    int row = -1;
    const auto* correct = tables_[kChaosCorrect].Row(7700);
    if (!correct || !CopyBytes(&row, correct + kCorrectFieldOffsets[2], sizeof row)) return false;
    auto result = ReadStats(row);
    if (!result.ready) return false;
    for (size_t i = 0; i < result.resistance.size(); ++i) {
        double d1 = 0, d5 = 0;
        if (!ReadFloat(tables_[kSpEffect].Row(877001), kResistanceFields[i], d1) ||
            !ReadFloat(tables_[kSpEffect].Row(877005), kResistanceFields[i], d5)) return false;
        result.resistanceDirection[i] = d5 >= d1 ? 1 : -1;
    }
    baseline_ = result;
    return true;
}

bool ParamPatcher::ResumePrepared(uint64_t departure, const Layers& layers, const abyss_curse::Spec& curse) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (!departure || interruptedRequest_ != departure || !located_ || applied_ || appliedLater_ ||
        layers != appliedLayers_ || !(curse == appliedCurse_) || !(curse == curse_) || !NativeUsable()) return false;
    for (int t = 0; t < kManagedParamCount; ++t) {
        uint8_t* live = nullptr;
        if (!nativeLookup(t, live) || !live) return false;
    }
    return Apply(layers, false, departure);
}

bool ParamPatcher::Apply(const Layers& layers, bool laterDay, uint64_t departure) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    const bool runMurkProbe = applied_.load() ? murkActive_.load() : murkRequested_.load();
    lastWrites_ = 0;
    if (!ValidLayers(layers)) { report_ = "refused: layer count outside tuning cap"; return false; }
    if (!RefreshTables()) {
        RestoreOwned();
        if (!AdoptNative()) { report_ += "; locate fresh PARAM allocations"; return false; }
    } else RestoreOwned();
    if (lastConflicts_) { report_ += "; refused rearm after an external row change"; return false; }
    for (int t = 0; t < activeTableCount_; ++t) if (!tables_[t].writable) { report_ = "refused: PARAM table not writable"; return false; }
    if (!CaptureBaseline()) { report_ = "refused: invalid runtime representative baseline"; return false; }

    struct Owner { int group, source; int ids[5]; };
    std::map<int, Owner> owners;
    std::map<int, std::vector<uint8_t>> sourceRows;
    conflictReport_.clear(); conflicts_ = 0;
    const auto& correct = tables_[kChaosCorrect];
    const auto& sp = tables_[kSpEffect];
    const auto* groups = reinterpret_cast<const RowEntry*>(correct.base + 0x40);
    // Player-side groups (Revenant's three summons, Executor's beast form) are 1.0 at every
    // native depth. Enemy factors must not reach them.
    constexpr int kPlayerSideGroups[] = {99000, 99001, 99002, 99010};
    int playerSide = 0;
    for (int i = 0; i < correct.rows; ++i) {
        if (std::find(std::begin(kPlayerSideGroups), std::end(kPlayerSideGroups), int(groups[i].id)) != std::end(kPlayerSideGroups)) { ++playerSide; continue; }
        int ids[std::size(kCorrectFieldOffsets)]{};
        uint8_t* at = correct.base + groups[i].data;
        for (size_t j = 0; j < std::size(ids); ++j) {
            if (!CopyBytes(&ids[j], at + kCorrectFieldOffsets[j], sizeof(int))) {
                report_ = "refused: correction group has absent SpEffect reference"; return false;
            }
        }
        if (std::all_of(std::begin(ids), std::end(ids), [](int id) { return id == -1; })) continue;
        for (int id : ids) if (!sp.Row(id)) { report_ = "refused: active correction group has absent reference"; return false; }
        if (!sourceRows.count(ids[2])) {
            auto& bytes = sourceRows[ids[2]]; bytes.resize(sp.rowSize);
            if (!CopyBytes(bytes.data(), sp.Row(ids[2]), sp.rowSize)) { report_ = "source row retired"; return false; }
        }
        for (int target : ids) {
            Owner owner{int(groups[i].id), ids[2], {}};
            std::copy(std::begin(ids), std::end(ids), std::begin(owner.ids));
            auto [prior, inserted] = owners.emplace(target, owner);
            if (!inserted && prior->second.source != owner.source) {
                ++conflicts_;
                conflictReport_ += "target=" + std::to_string(target) + " chosenGroup=" + std::to_string(prior->second.group) +
                    " chosenSource=" + std::to_string(prior->second.source) + " rejectedGroup=" + std::to_string(owner.group) +
                    " rejectedSource=" + std::to_string(owner.source) + "\n";
            }
        }
    }
    // 深渊: the x5 / x6 / x7 rows are shared by every block (a rat, a night boss and a nightlord can
    // read the same row), and the first group owns them. A group of another class gets its own copies
    // of its five rows, the class curses go on those, and the group row points at them for the run.
    struct Split { uint8_t* at; int ids[5]; };
    std::vector<Split> splits;
    curseSplits_ = curseSplitSkipped_ = 0;
    if (curse_.on) {
        std::map<std::pair<int, int>, int> sets;   // (first target, class) -> first copy row
        for (int i = 0; i < correct.rows; ++i) {
            const int group = int(groups[i].id);
            if (std::find(std::begin(kPlayerSideGroups), std::end(kPlayerSideGroups), group) != std::end(kPlayerSideGroups)) continue;
            uint8_t* at = correct.base + groups[i].data;
            int ids[5]{};
            for (size_t j = 0; j < 5; ++j) CopyBytes(&ids[j], at + kCorrectFieldOffsets[j], sizeof(int));
            const auto own = owners.find(ids[0]);
            if (own == owners.end() || own->second.group == group || CurseClass(own->second.group) == CurseClass(group)) continue;
            auto [set, fresh] = sets.emplace(std::pair{ids[0], CurseClass(group)}, 0);
            if (fresh) {
                if (int(curseSplits_) == kCurseSplitSets) { sets.erase(set); ++curseSplitSkipped_; continue; }
                set->second = CurseSplitRow(int(curseSplits_++));
                for (int k = 0; k < 5; ++k) {
                    if (!sp.Row(set->second + k)) { report_ = "refused: 深渊 class copy row missing"; return false; }
                    Owner copy{group, ids[2], {}};
                    std::copy(std::begin(ids), std::end(ids), std::begin(copy.ids));
                    owners.emplace(set->second + k, copy);
                }
            }
            Split s{at, {}};
            for (int k = 0; k < 5; ++k) s.ids[k] = set->second + k;
            splits.push_back(s);
        }
    }
    struct Planned { uint8_t* at; std::vector<uint8_t> before, bytes; };
    std::vector<Planned> plan;
    plan.reserve(owners.size());
    const double health = EffectFactor(Effect::Health, laterDay, layers);
    const double attack = EffectFactor(Effect::Attack, laterDay, layers);
    const double toughness = 1.0 / EffectFactor(Effect::Toughness, laterDay, layers);
    const double resistance = EffectFactor(Effect::Resistance, laterDay, layers);
    auto scale = [](std::vector<uint8_t>& bytes, const FloatField& field, double factor) {
        double original = 0;
        if (field.offset + sizeof(float) > bytes.size() || !ReadFloat(bytes.data(), field, original)) return false;
        const double value = original * factor;
        if (!std::isfinite(value) || value > std::numeric_limits<float>::max()) return false;
        const float f = static_cast<float>(value);
        memcpy(bytes.data() + field.offset, &f, sizeof f);
        return true;
    };
    const auto* packHost=pack_bridge::Active();
    for (const auto& [target, owner] : owners) {
        Planned item{sp.Row(target), std::vector<uint8_t>(sp.rowSize), sourceRows.at(owner.source)};
        if (!item.at || !CopyBytes(item.before.data(), item.at, sp.rowSize)) { report_ = "target row retired"; return false; }
        // 深渊: the 深夜 row of the curse level and the class curses replace 永夜's 深夜 3 source.
        if (curse_.on && (!CurseSource(owner.group, owner.ids, item.bytes) || !CurseScale(item.bytes, owner.group, laterDay))) {
            report_ = "refused: 深渊 strength row missing or overflowing"; return false;
        }
        if(packHost&&kHealthField.offset+sizeof(float)<=item.bytes.size()){
            float rate{};
            memcpy(&rate,item.bytes.data()+kHealthField.offset,sizeof rate);
            rate=pack_bridge::Enemy(packHost,owner.group,laterDay,curse_.on,curse_.Total(),curse_.Push(),curse_.Strength(),rate);
            memcpy(item.bytes.data()+kHealthField.offset,&rate,sizeof rate);
        }
        // 坚韧: toughnessDamageCutRate only reaches the flinch toughness; break poise (SA)
        // takes saReceiveDamageRate, the same field native depth and co-op scaling use.
        bool ok = scale(item.bytes, kHealthField, health) && scale(item.bytes, kToughnessField, toughness) &&
            scale(item.bytes, kSaReceiveField, toughness);
        for (const auto& field : kAttackFields) ok = scale(item.bytes, field, attack) && ok;
        for (size_t i = 0; i < std::size(kResistanceFields); ++i)
            ok = scale(item.bytes, kResistanceFields[i], baseline_.resistanceDirection[i] >= 0 ? resistance : 1.0/resistance) && ok;
        if (!ok) { report_ = "refused: invalid/overflowing field before any mutation"; return false; }
        plan.push_back(std::move(item));
    }
    // Validate the full plan before writing, then check each target's preimage.
    for (const auto& item : plan) {
        if (!EqualBytes(item.at, item.before.data(), sp.rowSize) || !Write(kSpEffect, item.at, item.bytes.data(), sp.rowSize)) {
            RestoreOwned(); report_ += "; atomic apply rolled back after a changed target"; return false;
        }
    }
    for (const auto& s : splits)
        for (int k = 0; k < 5; ++k)
            if (!Write(kChaosCorrect, s.at + kCorrectFieldOffsets[k], &s.ids[k], sizeof(int))) {
                RestoreOwned(); report_ = "refused: 深渊 correction group redirect not writable"; return false;
            }
    if (!ApplyAdditional(layers, runMurkProbe)) {
        RestoreOwned(); report_ += "; phase2 transaction refused and restored"; return false;
    }
    curseRows_ = 0;
    if (curse_.on && !ApplyCursePlayer()) {
        RestoreOwned(); report_ += "; 深渊 rows refused and restored"; return false;
    }
    if (curse_.on && !ApplyCurseShop()) {
        RestoreOwned(); report_ += "; 深渊 shop prices refused and restored"; return false;
    }
    if (curse_.on && !ApplyCurseSystem()) {
        RestoreOwned(); report_ += "; 深渊 revive thresholds refused and restored"; return false;
    }
    if (curse_.on && !ApplyCurseChase()) {
        RestoreOwned(); report_ += "; 深渊 chase rows refused and restored"; return false;
    }
    if (curse_.on && !ApplyCurseSummon()) {
        RestoreOwned(); report_ += "; 深渊 summon strength refused and restored"; return false;
    }
    lastWrites_ = backups_.size();
    actual_ = ReadStats(baseline_.sourceRow);
    if (!actual_.ready) { RestoreOwned(); report_ += "; actual field readback failed"; return false; }
    applied_ = true;
    appliedLayers_ = layers; appliedLater_ = laterDay; appliedCurse_ = curse_;
    preparedRequest_ = laterDay ? 0 : departure;
    uint16_t redBase = 0, redInput = 0;
    size_t chainInputs = 0;
    if (activeTableCount_ == kManagedParamCount) {
        const auto* red = tables_[kMutationCategory].Row(1000);
        if (red) {
            CopyBytes(&redInput, red + kMutationCountOffsets[0], sizeof redInput);
            redBase = redInput;
            if (const auto found = backupIndex_.find(red); found != backupIndex_.end())
                memcpy(&redBase, backups_[found->second].bytes.data() + kMutationCountOffsets[0], sizeof redBase);
        }
        for (const auto& slot : kBossContinuations) {
            const auto* boss = tables_[kBossLotResults].Row(slot.rowId);
            int16_t value = -1;
            if (boss && CopyBytes(&value, boss + kExtraBossOffsets[slot.night - 1], sizeof value) && value > 0)
                ++chainInputs;
        }
    }
    char text[512];
    snprintf(text, sizeof text, "Abyss %s: %d correction groups (%d player-side native), %zu unique targets, %zu journaled rows, %zu shared-source conflicts; %zu memory queries; actual HP=%.6g attack=%.6g tough=%.6g resist=%.6g; encounter_table red_layer=%d red_row1000_depth1=%u->%u thunder=%d native_chain_slots=%zu/%zu",
        laterDay ? "day2+" : "day1", correct.rows, playerSide, owners.size(), lastWrites_, conflicts_, lastQueries_,
        actual_.health, actual_.attack[0], actual_.toughness, actual_.resistance[0],
        int(layers[6]), unsigned(redBase), unsigned(redInput), int(layers[7]), chainInputs, std::size(kBossContinuations));
    report_ = text;
    if (curse_.on) {
        snprintf(text, sizeof text, "; 深渊 %d (strength %d, total %d%s): %zu curse rows, %zu class splits (%zu over the pool), %zu shop rows, %zu chase rows, summon HP x%.3f attack x%.3f%s%s%s", curse_.Level(),
            curse_.Strength(), curse_.Total(), curse_.brave ? ", 勇敢举动" : "", curseRows_, curseSplits_, curseSplitSkipped_, curseShopRows_, curseThinkRows_, double(curseSummonHp_), double(curseSummonAtk_),
            curseShopMissing_ ? " (ShopLineupParam not found: 通货膨胀 inactive)" : "",
            curseSystemMissing_ ? " (GameSystemCommonParam not found: 扶不起 inactive)" : "",
            curseThinkMissing_ ? " (NpcThinkParam not found: 万人迷 chase inactive)" : "");
        report_ += text;
    }
    return true;
}

bool ParamPatcher::BeforeNativeRoll(const Layers& layers, bool laterDay) {
    // Apply revalidates all six allocation identities and restores only our
    // journaled rows before writing. A foreign edit refuses the rearm.
    if (!Apply(layers, laterDay)) return false;
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    auto refuse = [&](const char* why) {
        RestoreOwned();
        report_ = why;
        return false;
    };
    if (activeTableCount_ != kManagedParamCount || !applied_) {
        return refuse("native roll refused: six encounter PARAMs unavailable");
    }
    for (const auto& entry : backups_) {
        if (!EqualBytes(entry.at, entry.written.data(), entry.written.size())) {
            return refuse("native roll refused: owned encounter input changed");
        }
    }
    const double factor = ScaleRun(layers).mutation * kRedMutationTestFactor;
    std::vector<MutationTarget> targets;
    if (!MutationTargets(targets)) return refuse("native roll refused: mutation row absent");
    for (const auto& c : targets) {
        const auto* now = tables_[kMutationCategory].Row(c.rowId);
        if (!now) return refuse("native roll refused: mutation row absent");
        for (size_t offset : kMutationCountOffsets) {
            uint16_t value = 0, baseline = 0;
            if (!CopyBytes(&value, now + offset, sizeof value)) return refuse("native roll refused: mutation row retired");
            baseline = value;
            if (const auto found = backupIndex_.find(now); found != backupIndex_.end())
                memcpy(&baseline, backups_[found->second].bytes.data() + offset, sizeof baseline);
            const uint16_t expected = uint16_t(std::min<double>(std::round(double(baseline) * factor), c.cap));
            if (value != expected) return refuse("native roll refused: mutation quota differs");
        }
    }
    report_ += "; native roll encounter inputs verified before dispatcher";
    return true;
}

// The game thread must not wait out a whole locator scan; a bounded wait then gives up.
static bool LockWithin(std::recursive_mutex& mutex, unsigned waitMs) {
    const ULONGLONG start = GetTickCount64();
    for (;;) {
        if (mutex.try_lock()) return true;
        if (GetTickCount64() - start >= waitMs) return false;
        Sleep(1);
    }
}

ParamPatcher::NativeApply ParamPatcher::PrepareWorld(bool proven, const Layers& layers, const abyss_curse::Spec& curse,
                                                      bool laterDay, unsigned waitMs, std::string& detail) {
    detail.clear();
    if (!LockWithin(mutex_, waitMs)) return NativeApply::Busy;
    std::lock_guard<std::recursive_mutex> lock(mutex_, std::adopt_lock);
    // Different curses can have identical DerivedLayers. A pending SetCurse has not yet changed the live rows.
    const bool match = applied_ && appliedLayers_ == layers && appliedCurse_ == curse && appliedLater_ == laterDay;
    if (!proven || match) {
        if (FollowMoved(0)) detail = report_;
        if (applied_) return NativeApply::Already;
        if (!proven) return NativeApply::Unproven;
    }
    const auto result = ApplyForWorldGeneration(layers, curse, laterDay, 0);
    detail = report_;
    return result;
}

ParamPatcher::NativeApply ParamPatcher::ApplyForWorldGeneration(const Layers& layers, const abyss_curse::Spec& curse, bool laterDay, unsigned waitMs) {
    if (!LockWithin(mutex_, waitMs)) return NativeApply::Busy;
    std::lock_guard<std::recursive_mutex> lock(mutex_, std::adopt_lock);
    // The game may have re-allocated the tables since the last locate (title → hall →
    // expedition rejoin; the stale addresses refused and this world was generated vanilla, the
    // tables were found again 1.6 s later). Locate here, inside the loading screen: 0.4–0.9 s.
    ULONGLONG relocateMs = 0;
    bool relocated = false;
    if (!located_ || !RefreshTables()) {
        RestoreOwned();
        const ULONGLONG at = GetTickCount64();
        relocated = Locate();
        relocateMs = GetTickCount64() - at;
        if (!relocated) {
            report_ = "world generation: PARAM tables not located (" + std::to_string(relocateMs) + " ms scan); " + report_;
            return NativeApply::Refused;
        }
    }
    curse_ = curse;
    const bool ok = Apply(layers, laterDay);
    if (relocated) report_ = "relocated in " + std::to_string(relocateMs) + " ms; " + report_;
    return ok ? NativeApply::Applied : NativeApply::Refused;
}

bool ParamPatcher::MutationQuota(int rowId, std::array<uint16_t, 5>& out, unsigned waitMs) const {
    out = {};
    if (!LockWithin(mutex_, waitMs)) return false;
    std::lock_guard<std::recursive_mutex> lock(mutex_, std::adopt_lock);
    const auto& table = tables_[kMutationCategory];
    if (activeTableCount_ != kManagedParamCount || !located_ || !table.live) return false;
    const auto* row = table.Row(rowId);
    if (!row) return false;
    for (size_t i = 0; i < out.size(); ++i)
        if (!CopyBytes(&out[i], row + kMutationCountOffsets[i], sizeof out[i])) return false;
    return true;
}

#include "phase2_param_patch.inc"
#include "curse_param_patch.inc"
