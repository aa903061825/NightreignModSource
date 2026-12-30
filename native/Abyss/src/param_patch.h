// Runtime PARAM patching adapted from the authorized Abyss author implementation.
// No disk regulation edits, private rows, relic redirects, or fixed table offsets/counts.
#pragma once
#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>
#include "abyss_model.h"
#include "abyss_curse.h"
#include "phase2_runtime.h"

class ParamPatcher {
public:
    static constexpr int kCurseSplitSets = 12;   // 深渊 class copies of shared correction rows (five rows each; 10 in use since )
    // Slow discovery belongs on the locator worker, never on Present.
    bool Locate();
    bool Located() const { return located_.load(); }
    // the game's own table pointers (SoloParamRepository). False: not this game build, the tables are looked for in
    // memory. True: `base` is the table the game reads now, null while the regulation is not loaded.
    static bool NativeTable(int table, uint8_t*& base);
    static bool NativeUsable() { uint8_t* base = nullptr; return nativeLookup(abyss::kSpEffect, base); }
    static bool (*nativeLookup)(int table, uint8_t*& base);   // tests hand in a private repository
    // The game loads the regulation again on its way into a session, into new tables. Takes the new ones, and what was applied
    // is applied to them right away: a departure under way, or a world about to be generated, has no poll in between that would
    // do it. Also when a 深渊 table that was missing has come. waitMs: how long it may wait for the lock. True: tables had moved.
    bool FollowMoved(unsigned waitMs = 0);
    // Applied, and with this setting (a rejoiner may still hold the last run's).
    bool AppliedAs(const abyss::Layers& layers) const { std::lock_guard<std::recursive_mutex> l(mutex_); return applied_ && appliedLayers_ == layers; }
    // departure: the 准备 it is for (0: none), see ResumePrepared.
    bool Apply(const abyss::Layers& layers, bool laterDay, uint64_t departure = 0);
    // The game reloaded the tables one after another while the host waited for the others: what was written is gone, and it is not
    // written again on its own. Once all are back, the same 准备 (same request, layers, curse) may write it again.
    bool ResumePrepared(uint64_t departure, const abyss::Layers& layers, const abyss_curse::Spec& curse);
    // The 深渊 curse the next Apply uses (off = a 永夜 run). A different curse needs a new Apply.
    void SetCurse(const abyss_curse::Spec& curse) { std::lock_guard<std::recursive_mutex> l(mutex_); curse_ = curse; }
    abyss_curse::Spec Curse() const { std::lock_guard<std::recursive_mutex> l(mutex_); return curse_; }
    size_t CurseRows() const { std::lock_guard<std::recursive_mutex> l(mutex_); return curseRows_; }
    size_t CurseShopRows() const { std::lock_guard<std::recursive_mutex> l(mutex_); return curseShopRows_; }
    size_t CurseSplits() const { std::lock_guard<std::recursive_mutex> l(mutex_); return curseSplits_; }
    bool CurseSystemWritten() const { std::lock_guard<std::recursive_mutex> l(mutex_); return curseSystemRows_ > 0; }
    size_t CurseThinkRows() const { std::lock_guard<std::recursive_mutex> l(mutex_); return curseThinkRows_; }   // 万人迷's chase
    // Invoke on the game's update thread after native departure readiness, immediately
    // before dispatch can copy the encounter tables into its world-roll result.
    // Replays the owned transaction against the current PARAM allocations.
    bool BeforeNativeRoll(const abyss::Layers& layers, bool laterDay);
    // Game-thread entry right before the native world generation reads the encounter tables.
    // Waits at most waitMs for the transaction lock (until the locator held it for a whole scan).
    enum class NativeApply { Busy, Refused, Applied, Already, Unproven };
    // One lock budget for relocation, recognizing the actual written settings and applying a proven run.
    NativeApply PrepareWorld(bool proven, const abyss::Layers&, const abyss_curse::Spec&, bool laterDay,
                             unsigned waitMs, std::string& detail);
    // curse: the run's 深渊 setting (off = 永夜); a rejoiner's patcher may still hold the last run's.
    NativeApply ApplyForWorldGeneration(const abyss::Layers& layers, const abyss_curse::Spec& curse, bool laterDay, unsigned waitMs);
    // Live depth1..5 quotas of a ChaosMatchingMutationCategoryParam row (diagnostics only).
    bool MutationQuota(int rowId, std::array<uint16_t, 5>& out, unsigned waitMs) const;
    void Restore();
    // The nine-prime probe is compiled out of normal builds and latched at departure.
    bool RequestMurkProbe(bool enabled) {
#if defined(ABYSS_TEST_PROBES)
        murkRequested_ = enabled; return true;
#else
        murkRequested_ = false; return !enabled;
#endif
    }
    bool MurkProbeRequested() const { return murkRequested_.load(); }
    bool MurkProbeActive() const { return murkActive_.load(); }
    size_t Phase2Writes() const { std::lock_guard<std::recursive_mutex> l(mutex_); return phase2Writes_; }
    bool AttachAllForTest(std::span<std::span<uint8_t>> inputs);
    bool Applied() const { return applied_.load(); }
    std::string Report() const { std::lock_guard<std::recursive_mutex> l(mutex_); return report_; }
    // Present-thread reader. Locate() used to hold the mutex for its whole memory scan,
    // so a blocking read here stalled the first frames for ~9 s.
    // Since the scan and the table checks run unlocked; the try-lock stays for the short write-back.
    abyss::PanelStats Baseline() const {
        std::unique_lock<std::recursive_mutex> l(mutex_,std::try_to_lock);
        if(l.owns_lock())baselineSeen_=baseline_;
        return baselineSeen_;
    }
    abyss::PanelStats ActualWritten() const { std::lock_guard<std::recursive_mutex> l(mutex_); return actual_; }
    size_t LastMemoryQueries() const { std::lock_guard<std::recursive_mutex> l(mutex_); return lastQueries_; }
    size_t LastWrites() const { std::lock_guard<std::recursive_mutex> l(mutex_); return lastWrites_; }
    size_t LastRestoreSkipped() const { std::lock_guard<std::recursive_mutex> l(mutex_); return lastSkipped_; }
    size_t SharedSourceConflicts() const { std::lock_guard<std::recursive_mutex> l(mutex_); return conflicts_; }
    std::string ConflictReport() const { std::lock_guard<std::recursive_mutex> l(mutex_); return conflictReport_; }
    // The preview/test executable uses the exact same validation and patch/restore path
    // over VirtualAlloc copies of actual decrypted input. Never attaches to another process.
    bool AttachForTest(std::span<uint8_t> spEffect, std::span<uint8_t> correct);
    bool AttachShopForTest(std::span<uint8_t> shop);   // after AttachForTest / AttachAllForTest
    bool AttachSystemForTest(std::span<uint8_t> system);   // GameSystemCommonParam, likewise
    bool AttachThinkForTest(std::span<uint8_t> think);     // NpcThinkParam, likewise

private:
    struct Table {
        uint8_t* base = nullptr;
        int rows = 0;
        size_t rowSize = 0, firstData = 0, dataEnd = 0, typeOffset = 0;
        bool sorted = true, writable = false, live = false;
        std::vector<uint8_t> identity;
        uint8_t* Row(int id) const;
    };
    struct Backup {
        uint8_t* at;
        std::vector<uint8_t> bytes;
        std::vector<uint8_t> written;
        int param;
    };
    // Validates a candidate into `out` without touching the patcher (Locate's unlocked scan uses it).
    static bool BuildTable(int param, uint8_t* base, size_t size, Table& out);
    // One table still there and unchanged (sets live/writable); RefreshTables' per-table step, and
    // Locate's on copies without the lock (the VirtualQuery walks the whole heap arena).
    static bool CheckTable(int t, Table& tb);
    bool AdoptTable(int param, uint8_t* base, size_t size);
    static bool BuildNative(int param, Table& out);   // from the repository; false: not loaded or not a table of ours
    bool AdoptNative();   // every managed table from the repository, under the lock: no memory scan
    bool RefreshTables(); // one VirtualQuery per table per transaction
    bool Write(int param, uint8_t* at, const void* src, size_t n);
    void RestoreOwned(); // uses the live/writable cache for this transaction
    abyss::Layers appliedLayers_{};
    abyss_curse::Spec appliedCurse_{};   // SetCurse updates the request, not the rows already written
    bool appliedLater_ = false;
    uint64_t preparedRequest_ = 0, interruptedRequest_ = 0;
    size_t lastConflicts_ = 0;   // of the skipped rows, those still in a table the game reads (another owner changed them)
    uint8_t* optionalSeen_[3] = {};   // where a 深渊 table was at the last look for it
    bool CaptureBaseline();
    bool ApplyAdditional(const abyss::Layers& layers, bool murkProbe);
    struct MutationTarget { int rowId; uint16_t cap; };
    bool MutationTargets(std::vector<MutationTarget>& out) const;
    bool CurseSource(int group, const int (&ids)[5], std::vector<uint8_t>& out) const;
    bool CurseScale(std::vector<uint8_t>& row, int group, bool laterDay) const;
    bool ApplyCursePlayer();
    bool ApplyCurseShop();
    bool ApplyCurseSystem();
    bool ApplyCurseChase();
    bool ApplyCurseSummon();   // 召唤物强度 SpEffectParam 20109940 (curse_param_patch.inc)
    bool LocateOptional(int table);
    bool AttachOptionalForTest(int table, std::span<uint8_t> bytes);
    // 深渊 enemy classes (curse_param_patch.inc): a correction group's class, and the five copy rows
    // of the n-th split (a group whose targets another class owns gets its own copies).
    static int CurseClass(int group);
    static int CurseSplitRow(int set);
    abyss_curse::Spec curse_{};
    size_t curseRows_ = 0, curseShopRows_ = 0, curseSplits_ = 0, curseSplitSkipped_ = 0, curseSystemRows_ = 0, curseThinkRows_ = 0;
    bool curseShopMissing_ = false, curseSystemMissing_ = false, curseThinkMissing_ = false;
    float curseSummonHp_ = 0, curseSummonAtk_ = 0;   // 召唤物强度 as written this run (0: the row is not in the regulation)
    abyss::PanelStats ReadStats(int row) const;
    // + the optional 深渊 tables, found on demand: ShopLineupParam (通货膨胀), GameSystemCommonParam (扶不起),
    // NpcThinkParam (万人迷's chase)
    static constexpr int kOptionalTables = 3;
    Table tables_[abyss::kManagedParamCount + kOptionalTables];
    int activeTableCount_ = abyss::kManagedParamCount;
    std::atomic<bool> murkRequested_ = false, murkActive_ = false;
    size_t phase2Writes_ = 0;
    // The repository can rotate A -> B -> A. Never touch A while detached. Keep at most two detached
    // generations per kind, only changed rows, not the entire PARAM. Slots include the outgoing table.
    struct Detached { uintptr_t base{}; std::vector<uint8_t> directory; std::vector<Backup> rows; };
    Detached detached_[abyss::kManagedParamCount + kOptionalTables][2];
    void Detach(int t);
    void RecoverOptional();
    bool Recover(int t, const Table& tb);
    bool Recover(int t) { return Recover(t, tables_[t]); }
    std::vector<Backup> backups_;
    std::unordered_map<const uint8_t*, size_t> backupIndex_;
    std::atomic<bool> located_ = false, applied_ = false;
    mutable std::recursive_mutex mutex_;
    std::string report_, conflictReport_;
    abyss::PanelStats baseline_, actual_;
    mutable abyss::PanelStats baselineSeen_;
    size_t lastQueries_ = 0, lastWrites_ = 0, lastSkipped_ = 0, conflicts_ = 0;
};
