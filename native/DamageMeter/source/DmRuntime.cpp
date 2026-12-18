#include "DmRuntime.h"
#include "DmStorage.h"
#include "DmRecords.h"
#include "DmLedger.h"
#include "DmNetwork.h"
#include "DmNative.h"
#include "DmGame.h"
#include "DmPadIni.h"
#include "DmHotkeysIo.h"
#include "DmNrscKey.h"
#include "DmNightlordEntry.h"
#include "DmNightlordTrace.h"
#include <algorithm>
#include <chrono>
#include <ctime>

namespace dm::app {
wchar_t gDir[MAX_PATH]{};
bool gSelfTest = false;
std::atomic_bool stopping{false};
namespace {
SRWLOCK viewLock = SRWLOCK_INIT, settingsLock = SRWLOCK_INIT;
std::shared_ptr<const View> published;
kudos::Sync votes; // 与 published 共用 viewLock。网络和文件只在工作线程、锁外处理。
lineup::Sync shots; // viewLock；锁内不做汇总、访问游戏对象或收发
ui::Settings pendingSettings;
std::atomic_bool settingsPending{false}, discardPending{false}, pausePending{false}, shrinkPending{false};
// 别的 DLL 要的全队暂停：-1 没有，0 放开，1 停；quiet 本机不显示横幅。工作线程发布的状态：DmPause.h PublicState
std::atomic_int externalPause{-1}, publicPause{-1};
std::atomic<U64> invasionPause{}; // accumulated paused ms << 1 | current hold, one consistent sample
std::atomic_bool externalQuiet{false};
pad::TriggerConfig pendingPad;
int pendingKeys[hotkeys::kBinds][2]{}; int pendingKeyCount = 0;   // 「按键」页要写的行和键（settingsLock）
// 夜王入场记录 NightlordEntry.log（DmNightlordEntry.h）：工作线程直接写（一局几十行，卡住时进程可能被强关，
// 不排队）；第一行要写时才建文件，超过 256KB 换成 .previous
class EntryLog {
public:
    explicit EntryLog(std::wstring path) : path_(std::move(path)) {}
    ~EntryLog() { if (handle_ != INVALID_HANDLE_VALUE) CloseHandle(handle_); }
    EntryLog(const EntryLog&) = delete; EntryLog& operator=(const EntryLog&) = delete;
    void Write(const char* text) noexcept {
        if (handle_ == INVALID_HANDLE_VALUE && !Open()) return;
        Raw(text);
        if (bytes_ > kLimit) { CloseHandle(handle_); handle_ = INVALID_HANDLE_VALUE; (void)MoveFileExW(path_.c_str(),(path_ + L".previous").c_str(),MOVEFILE_REPLACE_EXISTING); }
    }
private:
    static constexpr U64 kLimit = 256 * 1024;
    std::wstring path_;
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    U64 bytes_ = 0;
    bool failed_ = false;
    bool Open() noexcept {
        if (failed_ || path_.empty()) return false;
        handle_ = CreateFileW(path_.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ | FILE_SHARE_DELETE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) { failed_ = true; Log("NL_ENTRY_LOG_OPEN_FAILED error=%lu",GetLastError()); return false; }
        LARGE_INTEGER size{}; bytes_ = GetFileSizeEx(handle_,&size) ? static_cast<U64>(size.QuadPart) : 0;
        SYSTEMTIME t{}; GetLocalTime(&t);
        char header[160];
        std::snprintf(header,sizeof header,"NL_SESSION pid=%lu date=%04u-%02u-%02u build=nl-entry cols=tick_ms,local_time",GetCurrentProcessId(),t.wYear,t.wMonth,t.wDay);
        Raw(header);
        return true;
    }
    void Raw(const char* text) noexcept {
        SYSTEMTIME t{}; GetLocalTime(&t);
        char line[1100];
        const int n = std::snprintf(line,sizeof line,"%llu %02u:%02u:%02u.%03u %s\r\n",GetTickCount64(),t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,text);
        if (n <= 0) return;
        DWORD written = 0;
        const DWORD size = static_cast<DWORD>(std::min<std::size_t>(static_cast<std::size_t>(n),sizeof line - 1));
        if (WriteFile(handle_,line,size,&written,nullptr)) bytes_ += written;
    }
};
void EntryTick(nlentry::Tracker& tracker,EntryLog& file,const game::State& state,U64 now) noexcept {
    game::EntryFlags flags; game::ReadEntryFlags(flags);
    nlentry::Sample s;
    s.now = now; s.flagsValid = flags.valid; s.has9 = flags.has9; s.day = flags.day; s.extra = flags.extra; s.hudAge = flags.hudAge;
    s.mapValid = state.valid && state.mapRaw && state.mapRaw != UINT32_MAX;
    s.mapRaw = state.mapRaw; s.mapFamily = state.mapFamily;
    s.roundtable = state.valid && state.place == game::Place::Roundtable;
    auto sink = [&](const char* text) {
        file.Write(text);
        if (!std::strncmp(text,"NL_BEGIN",8) || !std::strncmp(text,"NL_END",6)) Log("%s (NightlordEntry.log)",text);
    };
    const auto before = tracker.phase;
    tracker.Tick(s,sink);
    // 只在现有 NL_BEGIN 开窗。7511 后收尾时 NL_ENTRY 本身可能还要继续很久。
    static nllord::Tracker lords;  // 工作线程独占，两个采样缓冲不占线程栈
    if (lords.Active() || (before != tracker.phase && tracker.phase == nlentry::Tracker::Phase::Open)) {
        const auto clock = []() noexcept -> U64 {
            return static_cast<U64>(std::chrono::duration_cast<std::chrono::nanoseconds>(
                std::chrono::steady_clock::now().time_since_epoch()).count());
        };
        lords.Tick(before,tracker.phase,clock()/1000000,s,
            [&](nllord::Frame& frame) { game::ReadEntryLords(frame,state.local); },game::EntryLordControl,clock,
            [&](const char* line) { file.Write(line); });
    }
    if (!tracker.StuckDue(now)) return;
    // 卡着的时候各队友：DM 通道还收不收得到（live）、Steam 连接状态／延迟／丢包
    std::vector<Row> party; net::PartyRows(party);
    const auto stats = net::Stats(now);
    char peers[720]{}; std::size_t used = 0;
    for (const auto& row : party) {
        if (row.local || used + 96 >= sizeof peers) continue;
        link::Reading reading; const bool linked = net::Link(row.id,reading);
        used += static_cast<std::size_t>(std::snprintf(peers + used,sizeof peers - used,"%s%llu:live=%u:link=%d:ping=%d:loss=%d",used ? "," : "",row.id,
            net::PeerLive(row.id,now) ? 1U : 0U,linked ? reading.state : -99,linked ? reading.ping : -1,linked ? reading.LossPercent() : -1));
    }
    if (used + 80 < sizeof peers) std::snprintf(peers + used,sizeof peers - used,"%sparty=%zu rx=%llu/%llu",used ? " " : "- ",party.size(),stats.messagesRx,stats.legacyRx);
    tracker.Stuck(now,peers,sink);
}
std::atomic_bool padPending{false};
std::atomic_bool keysPending{false};

U64 WallNow() noexcept { return static_cast<U64>(std::time(nullptr)); }
void Publish(const std::shared_ptr<const View>& view, const kudos::Room& room, const RunRecord* record) noexcept {
    std::shared_ptr<const View> old;
    AcquireSRWLockExclusive(&viewLock);
    old.swap(published); published = view;
    votes.Publish(view->settle.seq,room,record);
    ReleaseSRWLockExclusive(&viewLock);
}
void Archive(std::vector<RunRecord>& archive,RunRecord&& run) {
    archive.push_back(std::move(run));
    if (archive.size() > store::RetainedRuns) archive.erase(archive.begin());
}
Loadout LocalLoadout(const game::ResultCapture& c,U64 self) {
    Loadout l = c.self; l.id = self; l.source = LoadoutSource::Self; l.route = c.route;
    l.downs = c.downsValid ? c.downs : -1;
    // 救人：本机结算日志里的 5005
    l.rescues = settle::Rescues(c.eventsRead,c.events);
    return l;
}
// 队友没发结算信息时，用游戏原生结算槽位按名字补（槽位里的名字最多 16 个字，长名字按前缀认）；认不准就不补
const game::NativeSlot* NativeSlotFor(const Row& row,const game::ResultCapture& c,std::array<bool,3>& used) {
    int found = -1, matches = 0;
    for (int s = 0; s < 3; ++s) {
        const auto& slot = c.slots[s];
        if (used[s] || slot.playerId < 0 || !slot.name[0] || !row.name[0]) continue;
        const std::size_t length = std::strlen(slot.name);
        const bool same = std::strcmp(slot.name,row.name) == 0 || (slot.nameUnits >= 16 && std::strncmp(slot.name,row.name,length) == 0);
        if (same) { found = s; ++matches; }
    }
    if (matches != 1) return nullptr;
    used[found] = true;
    return &c.slots[found];
}
// 结算信息并进这一局：本机自己读的，队友发来的，其余用原生槽位补
void AttachResult(RunRecord& result,const game::ResultCapture& c,U64 self) {
    result.loadouts.clear();
    result.phases = c.phases; result.events = c.events; result.map = c.map;
    std::array<bool,3> used{};
    if (c.localSlot >= 0 && c.localSlot < 3) used[c.localSlot] = true;
    const auto all = result.Summary();
    for (const auto& row : all.rows) {
        Loadout l;
        if (row.local || row.id == self) {
            if (!c.selfValid && c.route.empty()) continue;
            l = LocalLoadout(c,self); l.route = ThinRoute(l.route);
        } else if (net::PeerLoadout(row.id,result.startMs,l)) {
        } else if (const auto* slot = NativeSlotFor(row,c,used)) {
            l = slot->loadout; l.route = ThinRoute(l.route);
        } else continue;
        if (const auto* v2 = RelicsV2Of(c.relicsV2,row.local || row.id == self ? 0 : row.id)) l.relicsV2 = *v2;   // 遗物大改后的遗物（Abyss 给的）
        if (row.local || row.id == self) { if (TreeOk(c.tree)) l.tree = c.tree; }   // 天赋树：本机读的，队友发来的
        else net::PeerTree(row.id,result.startMs,l.tree);
        l.id = row.id; result.loadouts.push_back(std::move(l));
    }
    AttachPowers(result,c.powers.Snapshot(),self);
}
// 本局写完以后才收到的队友结算信息：补进去重写这一局的 JSON
bool PatchPeers(RunRecord& result,const game::ResultCapture& c,U64 self) {
    bool changed = false;
    const auto all = result.Summary();
    for (const auto& row : all.rows) {
        if (row.local || row.id == self) continue;
        std::string tree;
        const bool hasTree = net::PeerTree(row.id,result.startMs,tree);   // 天赋树（DMV1）可能比结算信息晚到，也可能只有它
        Loadout l;
        if (!net::PeerLoadout(row.id,result.startMs,l)) {
            if (hasTree) for (auto& old : result.loadouts) if (old.id == row.id && old.tree != tree) { old.tree = tree; changed = true; }
            continue;
        }
        if (const auto* v2 = RelicsV2Of(c.relicsV2,row.id)) l.relicsV2 = *v2;
        if (hasTree) l.tree = tree;
        l.id = row.id;
        bool replaced = false;
        for (auto& old : result.loadouts) if (old.id == row.id) { if (old.source != LoadoutSource::Peer || old.route.size() != l.route.size() || old.tree != l.tree) { l.powers = std::move(old.powers); old = std::move(l); changed = true; } replaced = true; }
        if (!replaced) { result.loadouts.push_back(std::move(l)); changed = true; }
    }
    return changed;
}
void SaveCheckpoint(const std::wstring& directory,const std::vector<RunRecord>& archive,const RunTracker& run,U64 now) {
    auto checkpoint = archive;
    if (run.InRun() && !run.Current().fights.empty()) {
        auto unfinished = run.Current(); unfinished.endMs = now; unfinished.outcome = RunOutcome::Unknown;
        checkpoint.push_back(std::move(unfinished));
    }
    if (!store::SaveHistory(directory,checkpoint)) Log("HISTORY_WRITE_FAILED error=%lu",GetLastError());
}
// 画面特效由 GameplayFixes 执行，这里只把设置交给它（按模块名和导出名找，找不到就不管）。
// 新 GF 导出 SetEffectOptions(队友隐藏, 自己隐藏, 队友透明度%, 自己透明度%)；旧 GF 只有 SetEffectThrottleLevel(0..2)，透明度不支持。
// 按来源隐藏另走 SetEffectSources(队友位, 自己位)（起的 GF；旧 GF 没有就不管）。
int EffectsKey(const ui::Settings& s) noexcept {
    return s.mateHide | s.selfHide << 4 | s.mateFade << 8 | s.selfFade << 12 | s.mateSources << 16 | s.selfSources << 21;
}
// 全队暂停的冻结由 GameplayFixes 做：SetWorldPause(1) 拿住／续上租约（停续 3 秒游戏自己恢复），(0) 放掉；
// GetWorldPause 是它上一帧的结果（-1 没装上，0 在跑，1 停住，2 游戏自己的暂停，3 游戏不让停，4 没有本机角色）。
// 找不到导出（旧 GF）就当没有暂停；每 2 秒再找一次（GF 可能比本 DLL 晚就绪）
struct WorldPause {
    using SetFn = int(*)(int);
    using GetFn = int(*)();
    SetFn set = nullptr; GetFn get = nullptr;
    U64 nextLookup = 0;
    bool held = false;
    bool Ready(U64 now) noexcept {
        if (set && get) return get() >= 0;
        if (now < nextLookup) return false;
        nextLookup = now + 2000;
        const HMODULE fixes = GetModuleHandleW(L"NightreignGameplayFixes.dll");
        if (!fixes) return false;
        set = reinterpret_cast<SetFn>(reinterpret_cast<void*>(GetProcAddress(fixes,"SetWorldPause")));
        get = reinterpret_cast<GetFn>(reinterpret_cast<void*>(GetProcAddress(fixes,"GetWorldPause")));
        if (!set || !get) { set = nullptr; get = nullptr; return false; }
        return get() >= 0;
    }
    int State() const noexcept { return get ? get() : -1; }
    // 每拍调：要停就续租约，不停了放一次
    void Hold(bool on) noexcept {
        if (!set) return;
        if (on) { (void)set(1); held = true; }
        else if (held) { (void)set(0); held = false; }
    }
};
bool ApplyEffects(const ui::Settings& s) noexcept {
    const HMODULE fixes = GetModuleHandleW(L"NightreignGameplayFixes.dll");
    if (!fixes) return false;
    using SetOptions = int(*)(int,int,int,int);
    using SetSources = int(*)(int,int);
    if (const auto sources = reinterpret_cast<SetSources>(reinterpret_cast<void*>(GetProcAddress(fixes,"SetEffectSources"))))
        (void)sources(s.mateSources,s.selfSources);
    if (const auto set = reinterpret_cast<SetOptions>(reinterpret_cast<void*>(GetProcAddress(fixes,"SetEffectOptions"))))
        return set(s.mateHide,s.selfHide,ui::Settings::kFadePct[s.mateFade],ui::Settings::kFadePct[s.selfFade]) == 0;
    using SetLevel = int(*)(int);
    const auto set = reinterpret_cast<SetLevel>(reinterpret_cast<void*>(GetProcAddress(fixes,"SetEffectThrottleLevel")));
    const int level = s.selfHide ? 2 : s.mateHide ? 1 : 0;
    return set && set(level) == level;
}
}

bool TryView(std::shared_ptr<const View>& out) noexcept {
    if (!TryAcquireSRWLockShared(&viewLock)) return false;
    auto next = published;
    ReleaseSRWLockShared(&viewLock);
    if (!next || (out && out->revision == next->revision)) return false;
    out.swap(next); return true;
}
void PublishOfflineView(const std::shared_ptr<const View>& view) {
    if (!gSelfTest) return;
    const auto* record = view->current.get();
    if (!record && view->runs && !view->runs->empty()) record = &view->runs->back();
    Publish(view,kudos::FromRoster(view->settle,record ? record->expedition : 0,view->shotRoster.self,view->shotRoster.nonce),record);
}
namespace {
lineup::Order PickLineup(const View& view) {
    auto run = view.settle.Read(view.current.get(),view.fighting ? &view.fight : nullptr);
    const auto& roster = view.shotRoster;
    // 圆桌测试或开局还没记到战斗时，只排现在在场的人，不翻上一局的战绩。
    if (!run.count) {
        run.mates[0].steamId = roster.self; run.count = 1; run.mates[0].local = 1;
        for (unsigned i = 0; i < roster.count && run.count < 4; ++i) {
            if (roster.actors[i].id != roster.self) run.mates[run.count++].steamId = roster.actors[i].id;
        }
    }
    return lineup::Pick(run,roster);
}
void ShotTick(U64 now) noexcept {
    lineup::Message msg;
    AcquireSRWLockExclusive(&viewLock);
    shots.Tick(now);
    const bool send = shots.TakeSend(msg);
    ReleaseSRWLockExclusive(&viewLock);
    if (send) net::SendLineup(msg);
}
}
bool ReceiveLineup(const lineup::Message& msg, const lineup::Room& room, U64 now) noexcept {
    AcquireSRWLockExclusive(&viewLock);
    const bool accepted = shots.Receive(msg,room,now);
    ReleaseSRWLockExclusive(&viewLock);
    return accepted;
}
bool SettleLineup(settle_abi::LineupV1* out) noexcept {
    if (!out || out->size != sizeof(*out)) return false;
    AcquireSRWLockShared(&viewLock);
    const auto result = shots.Read(published ? published->shotRoster : lineup::Roster{},GetTickCount64());
    ReleaseSRWLockShared(&viewLock);
    *out = result; return true;
}
std::uint32_t SettleTest() noexcept {
    AcquireSRWLockShared(&viewLock);
    const auto view = published;
    ReleaseSRWLockShared(&viewLock);
    if (!view || stopping.load() || !view->shotRoster.ready) return 0;
    try {
        const auto order = PickLineup(*view);
        const auto room = net::ShotRoom();
        AcquireSRWLockExclusive(&viewLock);
        const auto serial = shots.TriggerTest(room,view->shotRoster,order,GetTickCount64());
        ReleaseSRWLockExclusive(&viewLock);
        return serial;
    } catch (...) { return 0; }
}
bool SendKudos(U64 to) noexcept {
    AcquireSRWLockExclusive(&viewLock);
    const bool accepted = !stopping.load() && votes.Give(to);
    ReleaseSRWLockExclusive(&viewLock);
    return accepted;
}
bool ReceiveKudos(U64 sender, U64 peerNonce, const kudos::Message& msg) noexcept {
    AcquireSRWLockExclusive(&viewLock);
    const bool accepted = votes.Receive(sender,peerNonce,msg);
    ReleaseSRWLockExclusive(&viewLock);
    return accepted;
}
bool SettleKudos(settle_abi::KudosV1* out) noexcept {
    if (!out || out->size != sizeof(*out)) return false;
    AcquireSRWLockShared(&viewLock);
    *out = votes.Read();
    ReleaseSRWLockShared(&viewLock);
    return true;
}
bool SettleRun(settle_abi::RunV1* out) noexcept {
    if (!out || out->size != sizeof(*out)) return false;
    // 锁内只取引用。读者不用等战绩落盘，也不在渲染线程访问采集器或联机表。
    AcquireSRWLockShared(&viewLock);
    const auto view = published;
    ReleaseSRWLockShared(&viewLock);
    try {
        if (!view) { *out = settle::State{}.Read(nullptr,nullptr); return true; }
        auto* run = view->current.get();
        if (!run && view->runs && !view->runs->empty()) run = &view->runs->back();
        *out = view->settle.Read(run,view->current && view->fighting ? &view->fight : nullptr);
        return true;
    } catch (...) { return false; }
}
void SettingsChanged(const ui::Settings& settings) noexcept {
    AcquireSRWLockExclusive(&settingsLock);
    pendingSettings = settings;
    ReleaseSRWLockExclusive(&settingsLock);
    settingsPending.store(true,std::memory_order_release);
}
void DiscardFight() noexcept { discardPending.store(true,std::memory_order_release); }
void PauseRequested() noexcept { pausePending.store(true,std::memory_order_release); }
void ShrinkPauseRequested() noexcept { shrinkPending.store(true,std::memory_order_release); }
int TeamPauseRequest(int want, int quiet) noexcept {
    if (want != 0 && want != 1) return -1;
    if (want == 1 && publicPause.load(std::memory_order_acquire) < 0) return -1;
    externalQuiet.store(quiet != 0,std::memory_order_release);
    externalPause.store(want,std::memory_order_release);
    return 0;
}
int TeamPauseState() noexcept { return publicPause.load(std::memory_order_acquire); }
U64 InvasionPause() noexcept { return invasionPause.load(std::memory_order_acquire); }
std::atomic_bool panelYield{false};
void YieldPanel(int on) noexcept { panelYield.store(on != 0,std::memory_order_release); }
bool PanelYielded() noexcept { return panelYield.load(std::memory_order_acquire); }
namespace {
SRWLOCK settledLock = SRWLOCK_INIT;
unsigned settledCount = 0;
int settledOutcome = 0;
std::wstring settledPath;
void NoteSettled(std::wstring path, int outcome) {
    AcquireSRWLockExclusive(&settledLock);
    settledPath = std::move(path); settledOutcome = outcome; ++settledCount;
    ReleaseSRWLockExclusive(&settledLock);
}
}
unsigned SettledRun(wchar_t* path, unsigned capacity, int* outcome) noexcept {
    AcquireSRWLockShared(&settledLock);
    const unsigned count = settledCount;
    if (outcome) *outcome = settledOutcome;
    if (path && capacity) {
        if (settledPath.size() < capacity) wmemcpy(path,settledPath.c_str(),settledPath.size() + 1);
        else path[0] = 0;
    }
    ReleaseSRWLockShared(&settledLock);
    return count;
}
void PadChanged(const pad::TriggerConfig& config) noexcept {
    AcquireSRWLockExclusive(&settingsLock);
    pendingPad = config;
    ReleaseSRWLockExclusive(&settingsLock);
    padPending.store(true,std::memory_order_release);
}
void KeysChanged(const int* binds, int count, const hotkeys::State& keys) noexcept {
    AcquireSRWLockExclusive(&settingsLock);
    for (int i = 0; i < count; ++i) {
        const int bind = binds[i];
        if (bind < 0 || bind >= hotkeys::kBinds) continue;
        int at = 0;
        while (at < pendingKeyCount && pendingKeys[at][0] != bind) ++at;
        if (at == pendingKeyCount && pendingKeyCount < hotkeys::kBinds) ++pendingKeyCount;
        if (at < pendingKeyCount) { pendingKeys[at][0] = bind; pendingKeys[at][1] = keys.vk[bind]; }
    }
    ReleaseSRWLockExclusive(&settingsLock);
    keysPending.store(true,std::memory_order_release);
}

DWORD WINAPI Worker(void* argument) {
    const auto module = static_cast<HMODULE>(argument);
    try {
        wchar_t path[MAX_PATH]{};
        const DWORD count = GetModuleFileNameW(module,path,MAX_PATH);
        if (!count || count == MAX_PATH) return 0;
        auto* slash = wcsrchr(path,L'\\'); if (!slash) return 0; slash[1] = 0;
        wcscpy_s(gDir,path);
        const std::wstring directory = gDir;
        InitializeLogging(directory);
        // The DLL is resident once hooks are installed. DllMain never waits for a
        // worker or tears down an in-flight game/Steam/graphics hook.
        HMODULE pinned = nullptr;
        (void)GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN|GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,reinterpret_cast<LPCWSTR>(&Worker),&pinned);
        const U64 image = reinterpret_cast<U64>(GetModuleHandleW(nullptr));
        (void)game::Install(image);
        auto settings = store::LoadSettings(directory);
        pendingSettings = settings;
        std::vector<RunRecord> archive;
        if (!store::LoadHistory(directory,archive)) {
            const auto old = directory + store::HistoryFile;
            const auto kept = old + L".rejected-" + std::to_wstring(GetTickCount64());
            if (GetFileAttributesW(old.c_str()) != INVALID_FILE_ATTRIBUTES && !MoveFileExW(old.c_str(),kept.c_str(),0))
                Log("HISTORY_BACKUP_FAILED error=%lu",GetLastError());
        }
        RunTracker run;
        for (const auto& previous : archive) run.SeedSerial(previous.serial);
        // 断线续记：上次出征中途离开（断线回圆桌、游戏关了）且没分出胜负的那局；回到同一次出征就接着记
        struct Suspended { RunRecord run; ResumeNote note; bool fromDisk = false; } suspended;
        bool hasSuspended = false;
        {
            ResumeNote note;
            if (store::LoadResume(directory,note)) {
                const auto it = std::find_if(archive.rbegin(),archive.rend(),[&](const RunRecord& r) { return note.Matches(r); });
                if (it != archive.rend() && it->outcome == RunOutcome::Unknown && note.Fresh(static_cast<std::int64_t>(WallNow()))) {
                    it->kudos = note.kudos;
                    AttachPowers(*it,note.powers,0);   // 补写未结算的检查点 JSON 时也保留
                    suspended = {*it,note,true}; hasSuspended = true;
                    Log("RUN_SUSPENDED_LOADED serial=%u expedition=%llu age_s=%lld fights=%zu",note.serial,note.expedition,static_cast<long long>(static_cast<std::int64_t>(WallNow()) - note.lastWall),it->fights.size());
                } else store::DeleteResume(directory);
            }
        }
        // 旧版只存了 .dmh：启动时把还没有 JSON 的旧局补写出来，启动器战绩页才看得到
        unsigned exported = 0;
        for (const auto& previous : archive) exported += store::SaveRecord(directory,previous,true) ? 1U : 0U;
        // 局内 F9 只翻本次启动打完的局；更早的局还在 archive 里存盘（启动器战绩页读）
        std::vector<RunRecord> session;
        auto historyView = std::make_shared<const std::vector<RunRecord>>(session);
        std::shared_ptr<const RunRecord> currentView;
        FightTracker fight;
        Ledger ledger;
        game::State state;
        std::vector<Sample> samples;
        std::vector<game::ResistObservation> observations; observations.reserve(16*7);
        // 实时面板一段：上一场 Boss 战打完（或出发、F12）以来打完的各场。小怪战打完不清零，接着往上加，Boss 战打完再清
        std::vector<FightRecord> segment;
        FightRecord lastFight;
        EndReason lastEndReason = EndReason::Idle;
        U64 revision = 0, finishedFights = 0, finishedRuns = 0, cleared = 0;
        U64 nextGame = 0, nextPublish = 0, nextPerf = 0, nextOverlay = 0, settingsDue = 0, padDue = 0;
        pad::TriggerConfig padWanted;
        U64 previousWorld = 0, boundaryDeadline = 0, endDeadline = 0, knownSelf = 0;
        game::Place previousPlace = game::Place::Unknown, loggedPlace = game::Place::Unknown;
        std::uint32_t loggedFamily = 0, loggedRaw = 0;
        bool endedHere = false, victoryArmed = false, defeatArmed = false;
        RunOutcome pendingOutcome = RunOutcome::Unknown;
        // 结算信息：出征中每秒增量读本机路线和装备，每 15 秒和结算时全读一次；结算时发给队友
        game::ResultCapture capture;
        U64 nextCapture = 0, nextFullCapture = 0, patchUntil = 0, seenLoadouts = 0;
        settle::State settlement;
        U64 settleLoadouts = 0;
        bool shotHigh = false;
        lineup::Roster shotRoster;
        bool shotSampled = false;
        U64 nextFlagTrace = 0; bool flagTraceReset = false;
        nlentry::Tracker entryTracker; EntryLog entryLog(directory + L"NightlordEntry.log");
        // 特效精简：GameplayFixes 可能比本 DLL 晚就绪，没交上就每 2 秒再试；改了设置重新交
        int effectsApplied = -1; U64 nextEffects = 0, effectsSince = GetTickCount64(); bool effectsMissingLogged = false;
        // 全队暂停：GameplayFixes 的租约；本机此刻停着没有（日志只记变化，停着时每 10 秒记一条）
        WorldPause worldPause; bool pauseHeld = false; U64 pauseHeldSince = 0, nextPauseLog = 0; int pauseGfLogged = -2;
        U64 quietEpoch = 0;   // the pause another DLL asked for quietly: this player's banner stays hidden while it lasts
        // 暂停缩圈：nrsc 查 F4 的导入槽（DmNrscKey.h，没装上每 3 秒再试）；房主那台替它按 F4 的状态机（DmShrink.h）
        shrink::Driver shrinkDriver; auto shrinkHook = nrsckey::Install::Failed; bool shrinkHookLogged = false; U64 nextShrinkHook = 0;
        pause::InvasionClock invasionClock;
        bool shrinkShown = false; int shrinkRole = -2; U64 nextShrinkLog = 0, nextShrinkRole = 0;
        bool loadoutSent = false;
        // 本机在哪场（Boss 血条名字 ID，0 = 小怪），见 FightTracker
        std::uint32_t laneKey = 0, loggedFightSerial = 0; U64 laneSeen = 0, nextExpedition = 0, nextResumeNote = 0, nextLive = 0;
        int liveHero = -1; bool liveFailed = false;
        U64 workerTicks = 0, workerMicros = 0, workerMaxMicros = 0, previousCaptured = 0;
        // 工作线程按段计时（10 秒窗口的合计和单拍最长），找 PERF worker_cpu_us 花在哪（2.6.8 实机 p95 每 10 秒 0.7 秒、单拍最长 1.3 秒）
        static constexpr const char* kSectionNames[] = {"poll","net_tick","events","run_state","fight","run_end","net_stats","view","overlay_tick"};
        constexpr std::size_t kSections = sizeof(kSectionNames) / sizeof(kSectionNames[0]);
        std::array<U64,kSections> sectionMicros{}, sectionMax{};
        std::chrono::steady_clock::time_point sectionAt{};
        const auto section = [&](std::size_t index) {
            const auto t = std::chrono::steady_clock::now();
            const auto d = static_cast<U64>(std::max<std::int64_t>(0,std::chrono::duration_cast<std::chrono::microseconds>(t - sectionAt).count()));
            sectionMicros[index] += d; sectionMax[index] = std::max(sectionMax[index],d); sectionAt = t;
        };
        game::Statistics previousNative;
        std::array<bool,16> peerLive{};
        std::array<U64,16> peerIds{};
        U64 netTagKey = 0;   // 联机延迟：面板位置 → 队友的对应变了才记日志
        net::Initialize(image);
        StartOverlay(module,settings);
        Log("WORKER_READY tick_ms=20 game_poll_ms=50 roster_ms=200 history_loaded=%zu history_limit=%zu records=%u popup_anchor=fixed_upper_center",archive.size(),store::RetainedRuns,exported);
        FlushLogging(true);
        auto resumeNote = [&](const RunRecord& record) {
            ResumeNote note;
            note.serial = record.serial; note.wallStart = record.wallStart; note.expedition = record.expedition;
            note.lastWall = static_cast<std::int64_t>(WallNow());
            note.powers = capture.powers.Snapshot(); note.kudos = record.kudos;
            return note;
        };
        bool kudosOpen = false;
        kudos::Batch batch;
        auto flushKudos = [&](bool close) {
            if (!kudosOpen) return;
            AcquireSRWLockExclusive(&viewLock);
            votes.Drain(batch,close);
            ReleaseSRWLockExclusive(&viewLock);
            if (close) { kudosOpen = false; net::HoldKudosPeers({}); }
            const auto* record = batch.Commit(run,session,net::SendKudos);
            if (!record) return;
            if (run.InRun()) {
                // 赞可能发生在最后一个检查点之后，不能等 30 秒才存续记。
                if (!store::SaveResume(directory,resumeNote(*record))) Log("RESUME_WRITE_FAILED error=%lu",GetLastError());
            } else {
                // 结算页一般晚于 RUN_FINISHED。和迟到的装备/天赋共用 session.back()，不重复通知结算。
                if (hasSuspended && suspended.note.Matches(*record)) {
                    suspended.run.kudos = suspended.note.kudos = record->kudos;
                    if (!store::SaveResume(directory,suspended.note)) Log("RESUME_WRITE_FAILED error=%lu",GetLastError());
                }
                if (!store::SaveRecord(directory,*record)) Log("RECORD_WRITE_FAILED error=%lu",GetLastError());
                else Log("RECORD_KUDOS serial=%u count=%zu",record->serial,record->kudos.size());
            }
        };
        while (!stopping.load(std::memory_order_acquire)) {
            const auto began = std::chrono::steady_clock::now();
            sectionAt = began;
            const U64 now = GetTickCount64();
            bool dirty = false;
            if (settingsPending.exchange(false,std::memory_order_acq_rel)) {
                AcquireSRWLockShared(&settingsLock); settings = pendingSettings; ReleaseSRWLockShared(&settingsLock);
                store::Clamp(settings);
                settingsDue = now + 400; // coalesce dragging; no per-frame disk flush or log spam
                nextEffects = 0; dirty = true;
            }
            if (settingsDue && now >= settingsDue) {
                settingsDue = 0;
                if (!store::SaveSettings(directory,settings)) Log("SETTINGS_WRITE_FAILED error=%lu",GetLastError());
                Log("SETTINGS_SAVED live=%d poise_bars=%d popups=%d status=%d merge=%d position=%d x=%.4f y=%.4f hide=%d/%d fade=%d/%d sources=%d/%d",settings.live,settings.poiseBars,settings.popups,settings.statusPopups,settings.popupMerge,settings.position,double(settings.panelX),double(settings.panelY),settings.mateHide,settings.selfHide,settings.mateFade,settings.selfFade,settings.mateSources,settings.selfSources);
            }
            if (padPending.exchange(false,std::memory_order_acq_rel)) {
                AcquireSRWLockShared(&settingsLock); padWanted = pendingPad; ReleaseSRWLockShared(&settingsLock);
                padDue = now + 400;
            }
            if (padDue && now >= padDue) {
                padDue = 0;
                const bool ok = pad::Write(padWanted);
                Log("PAD_TRIGGER_SAVED ok=%d error=%lu quick=%d drop=%d rise=%d",ok ? 1 : 0,ok ? 0UL : GetLastError(),padWanted.quick,padWanted.drop,padWanted.rise);
            }
            if (keysPending.exchange(false,std::memory_order_acq_rel)) {
                int keys[hotkeys::kBinds][2]{}; int n = 0;
                AcquireSRWLockExclusive(&settingsLock);
                n = pendingKeyCount; for (int i = 0; i < n; ++i) { keys[i][0] = pendingKeys[i][0]; keys[i][1] = pendingKeys[i][1]; }
                pendingKeyCount = 0;
                ReleaseSRWLockExclusive(&settingsLock);
                for (int i = 0; i < n; ++i) {
                    const bool ok = hotkeys::Save(keys[i][0],keys[i][1]);
                    Log("HOTKEY_SAVED ok=%d error=%lu bind=%d vk=%d value=%s",ok ? 1 : 0,ok ? 0UL : GetLastError(),keys[i][0],keys[i][1],hotkeys::Value(keys[i][0],keys[i][1]).c_str());
                }
            }
            if (effectsApplied != EffectsKey(settings) && now >= nextEffects) {
                nextEffects = now + 2000;
                if (ApplyEffects(settings)) { effectsApplied = EffectsKey(settings); Log("EFFECTS_APPLIED hide=%d/%d fade=%d/%d sources=%d/%d",settings.mateHide,settings.selfHide,settings.mateFade,settings.selfFade,settings.mateSources,settings.selfSources); }
                else if (!effectsMissingLogged && now - effectsSince > 30000) { effectsMissingLogged = true; Log("EFFECTS_PROVIDER_MISSING hide=%d/%d fade=%d/%d",settings.mateHide,settings.selfHide,settings.mateFade,settings.selfFade); }
            }
            if (now >= nextGame) {
                nextGame = now + 50; game::Poll(state,settings.poiseBars);
                if (state.aggroMs) { ledger.AddAggro(state.aggroMs); dirty = true; }
                EntryTick(entryTracker,entryLog,state,now);
            }
            section(0);
            // 联机大厅的头像用本机当前角色：换了马上写，平时 10 秒一次（启动器 30 秒没更新就不认）。
            // 一时读不到角色（加载、换角色中途）不写，免得头像闪；写失败只记一次，不每拍重试
            if (state.valid && state.hero >= 0 && (state.hero != liveHero || now >= nextLive)) {
                const bool changed = state.hero != liveHero;
                nextLive = now + 10000; liveHero = state.hero;
                if (store::SaveLive(directory,state.hero)) { if (changed) Log("LIVE_HERO hero=%d",state.hero); }
                else if (!liveFailed) { liveFailed = true; Log("LIVE_WRITE_FAILED error=%lu",GetLastError()); }
            }
            // 本机在哪场：开始亮 Boss 血条时定下（队友已经在打其中某条血条的那场就并进去，否则取最小的名字 ID），
            // 血条一直亮着就不换（换阶段、换名字、又来一条都还是这场）。血条没了再留 3 秒（打死那一下和转阶段的空档算 Boss 的）；
            // 读不到血条界面（开菜单、加载）不当“血条没了”，最多留 60 秒；结算中、圆桌里都算 0
            if (state.bossKnown) {
                if (state.bossLane) {
                    if (!laneKey) {
                        laneKey = state.bossLane;
                        for (const auto key : fight.ActiveBossLanes()) for (const auto id : state.bossIds) if (id && id == key) laneKey = key;
                    }
                    laneSeen = now;
                } else if (laneKey && now - laneSeen > 3000) laneKey = 0;
            } else if (laneKey && now - laneSeen > 60000) laneKey = 0;
            const std::uint32_t lane = endDeadline || (state.valid && state.place == game::Place::Roundtable) ? 0 : laneKey;
            Counters baseline; U64 hintAge = 0;
            const bool hinting = fight.Hint(net::Self(),now,baseline,hintAge);
            if (state.valid && state.place == game::Place::Roundtable) flushKudos(true);
            net::Tick(now,ledger.total,lane,baseline,hinting,hintAge);
            flushKudos(false);
            if (net::Self() && !knownSelf) {
                knownSelf = net::Self();
                net::Samples(samples,false,now);
                fight.Update(now,samples,net::PublishedLane(),0); // seed before applying the first owned event
            }
            section(1);
            if (knownSelf) {
                game::Event event; unsigned budget = 0;
                while (budget++ < 2048 && game::Pop(event)) {
                    ledger.Apply(event,settings,now); dirty = dirty || event.kind != game::EventKind::Synced;
                    if (event.kind == game::EventKind::Owned && event.direct && event.amount) game::WatchTarget(event.targetActor,event.target,now);
                }
                game::PollResist(now,observations);
                for (const auto& o : observations) ledger.Observe(o,now);
            }
            ledger.Tick(now,settings);
            net::Samples(samples,fight.Active(),now);
            fight.config.idleMs = U64(ui::Settings::kIdleSeconds[std::clamp(settings.idle,0,2)])*1000;
            section(2);
            // 只有确认在圆桌才不记战斗，避免读不到地图时丢掉整局数据。
            const auto place = state.valid ? state.place : game::Place::Unknown;
            const bool roundtable = place == game::Place::Roundtable, mission = place == game::Place::Field;
            if (state.valid && (state.mapFamily != loggedFamily || (state.mapRaw >> 24) != (loggedRaw >> 24) || place != loggedPlace)) {
                Log("MAP_STATE family=0x%08X raw=0x%08X place=%u",state.mapFamily,state.mapRaw,unsigned(place));
                loggedFamily = state.mapFamily; loggedRaw = state.mapRaw; loggedPlace = place;
            }
            // 全队暂停（DmPause.h）：本机按了就切换（停着时谁都能继续；要停得能停：GF 有暂停、不在圆桌）。
            // 全队暂停中且本机不在圆桌就每拍续 GF 的租约；回到圆桌本机就不停了（不告诉别人）。
            // 读不到地图（加载中）不算离开，GF 自己在没有本机角色时不停
            {
                const bool provider = worldPause.Ready(now);
                const bool atRoundtable = state.valid && roundtable;
                if (pausePending.exchange(false,std::memory_order_acq_rel)) {
                    const auto current = net::PauseState();
                    if (current.paused || (provider && !atRoundtable)) { if (net::PauseSet(!current.paused,now)) dirty = true; }
                    else Log("PAUSE_REQUEST_REFUSED provider=%u roundtable=%u",provider?1U:0U,atRoundtable?1U:0U);
                }
                if (const int want = externalPause.exchange(-1,std::memory_order_acq_rel); want >= 0) {   // 深渊「本局诅咒」
                    const auto current = net::PauseState();
                    const bool mine = current.author == 1 || (current.author && current.author == net::Self());
                    const bool quiet = externalQuiet.load(std::memory_order_acquire);
                    const bool toggle = pause::ExternalToggle(want,current.paused,mine,provider && !atRoundtable);
                    if (toggle && net::PauseSet(want == 1,now)) {
                        dirty = true;
                        quietEpoch = want == 1 && quiet ? net::PauseState().epoch : 0;
                    }
                    Log("PAUSE_EXTERNAL want=%d quiet=%u paused=%u mine=%u provider=%u roundtable=%u toggled=%u",want,quiet?1U:0U,
                        current.paused?1U:0U,mine?1U:0U,provider?1U:0U,atRoundtable?1U:0U,toggle?1U:0U);
                }
                if (net::TakePauseChanged()) dirty = true;
                if (atRoundtable && net::PauseLeave(now)) dirty = true;
                const auto ps = net::PauseState();
                {
                    const bool mine = ps.author == 1 || (ps.author && ps.author == net::Self());
                    publicPause.store(pause::PublicState(provider && !atRoundtable,ps.paused,mine),std::memory_order_release);
                    if (quietEpoch && (!ps.paused || ps.epoch != quietEpoch)) quietEpoch = 0;   // over, or someone else's now
                }
                const bool hold = ps.paused && !atRoundtable && provider;
                worldPause.Hold(hold);
                const int gf = worldPause.State();
                if (hold != pauseHeld) {
                    pauseHeld = hold; pauseHeldSince = now; nextPauseLog = now + 10000; dirty = true;
                    Log("PAUSE_HOLD on=%u epoch=%llu author=%llu self=%llu gf=%d",hold?1U:0U,ps.epoch,ps.author,net::Self(),gf);
                } else if (hold && now >= nextPauseLog) {
                    nextPauseLog = now + 10000;
                    const auto counts = net::PauseStats();
                    Log("PAUSE_HELD seconds=%llu gf=%d tx=%llu rx=%llu",(now - pauseHeldSince) / 1000,gf,counts.tx,counts.rx);
                }
                if (hold && gf != pauseGfLogged) { pauseGfLogged = gf; Log("PAUSE_GF_STATE gf=%d",gf); }
                if (!hold) pauseGfLogged = -2;
            }
            // 暂停缩圈（DmPause.h 的 Shrink 那份 + DmShrink.h）：谁按都行，状态和全队暂停一样对齐、每台都显示横幅；
            // 真正停缩圈的是无缝联机的「房主 F4」，只有房主（单人时就是自己）那台替它按，按一下切换一次。
            {
                const bool atRoundtable = state.valid && roundtable;
                if (shrinkHook != nrsckey::Install::Done && now >= nextShrinkHook) {
                    nextShrinkHook = now + 3000;
                    const auto r = nrsckey::TryInstall();
                    if (r != shrinkHook || !shrinkHookLogged) { shrinkHookLogged = true; Log("SHRINK_HOOK state=%s",nrsckey::InstallName(r)); }
                    shrinkHook = r;
                }
                const bool hookReady = shrinkHook == nrsckey::Install::Done;
                if (shrinkPending.exchange(false,std::memory_order_acq_rel)) {
                    const auto current = net::PauseState(pause::Shrink);
                    if (current.paused || (hookReady && !atRoundtable)) { if (net::PauseSet(!current.paused,now,pause::Shrink)) dirty = true; }
                    else Log("SHRINK_REQUEST_REFUSED hook=%s roundtable=%u",nrsckey::InstallName(shrinkHook),atRoundtable?1U:0U);
                }
                if (net::TakePauseChanged(pause::Shrink)) dirty = true;
                if (atRoundtable && net::PauseLeave(now,pause::Shrink)) dirty = true;
                const auto ss = net::PauseState(pause::Shrink);
                const bool want = ss.paused && !atRoundtable;
                invasionPause.store(invasionClock.Sample(now, pauseHeld, want),std::memory_order_release);
                const bool roleDue = (want || shrinkDriver.Applied() || shrinkDriver.Waiting()) && (now >= nextShrinkRole || shrinkRole == -2);   // 房主身份最多每秒查一次
                if (roleDue) nextShrinkRole = now + 1000;
                const int role = roleDue ? net::ShrinkRole() : shrinkRole;
                if (role != shrinkRole && (want || shrinkDriver.Applied())) Log("SHRINK_ROLE role=%d",role);
                shrinkRole = role;
                const auto step = shrinkDriver.Tick(nrsckey::tap,want,role == 1,mission,atRoundtable,hookReady,now);
                const U64 polls = nrsckey::f4Polls.load(std::memory_order_relaxed);
                if (step.armed) Log("SHRINK_TAP armed=1 want=%u applied=%u polls=%llu",want?1U:0U,shrinkDriver.Applied()?1U:0U,polls);
                if (step.toggled) { Log("SHRINK_TAP delivered=1 applied=%u polls=%llu epoch=%llu",shrinkDriver.Applied()?1U:0U,polls,ss.epoch); dirty = true; }
                if (step.cancelled) Log("SHRINK_TAP cancelled=1 applied=%u",shrinkDriver.Applied()?1U:0U);
                if (step.slow) Log("SHRINK_TAP_SLOW waited_ms=%llu polls=%llu place=%u",U64(shrink::SlowTapMs),polls,unsigned(place));
                if (step.carried) Log("SHRINK_CARRY applied=1 role=%d",shrinkRole);   // 停着回圆桌，下一局进场地放开
                if (want != shrinkShown) {
                    shrinkShown = want; dirty = true; nextShrinkLog = now + 30000;
                    Log("SHRINK_SHOWN on=%u epoch=%llu author=%llu self=%llu role=%d applied=%u hook=%s",want?1U:0U,ss.epoch,ss.author,net::Self(),role,shrinkDriver.Applied()?1U:0U,nrsckey::InstallName(shrinkHook));
                } else if (want && now >= nextShrinkLog) {
                    nextShrinkLog = now + 30000;
                    const auto counts = net::PauseStats(pause::Shrink);
                    Log("SHRINK_HELD seconds=%llu role=%d applied=%u polls=%llu tx=%llu rx=%llu",now >= ss.since ? (now - ss.since) / 1000 : 0,role,shrinkDriver.Applied()?1U:0U,polls,counts.tx,counts.rx);
                }
            }
            auto beginRun = [&](U64 start) {
                flushKudos(true); // 收清上一局在本拍最后一次点击，发新快照前不再受理
                run.Begin(start,WallNow());
                kudosOpen = true;
                currentView = std::make_shared<const RunRecord>(run.Current());
                capture.Reset(); nextResumeNote = 0; capture.map.raw = state.mapRaw; loadoutSent = false; patchUntil = 0; nextFullCapture = now + 15000;
                settlement = {}; settlement.seq = run.Current().serial; settleLoadouts = 0; shotHigh = false;
                shotSampled = false;
                AcquireSRWLockExclusive(&viewLock); shots.BeginRun(); ReleaseSRWLockExclusive(&viewLock);
                pendingOutcome = RunOutcome::Unknown; endDeadline = 0;
                victoryArmed = state.flagsValid && !state.victory;
                defeatArmed = state.flagsValid && !state.defeat;
                dirty = true;
            };
            if (place != game::Place::Unknown) {
                if (roundtable && !run.InRun()) endedHere = false;
                if (mission && !run.InRun() && !endedHere && previousPlace != game::Place::Field) {
                    beginRun(now);
                    Log("RUN_BEGIN serial=%u map=0x%08X family=0x%08X flags_valid=%u",run.Current().serial,state.mapRaw,state.mapFamily,state.flagsValid?1U:0U);
                    flagTraceReset = true; nextFlagTrace = 0;
                }
                if (run.InRun() && state.flagsValid) {
                    if (!state.victory) victoryArmed = true;
                    if (!state.defeat) defeatArmed = true;
                    if (victoryArmed && state.victory) { pendingOutcome = RunOutcome::Victory; if (!endDeadline) endDeadline = now + net::DepartureGraceMs; }
                    else if (defeatArmed && state.defeat && pendingOutcome != RunOutcome::Victory) { pendingOutcome = RunOutcome::Defeat; if (!endDeadline) endDeadline = now + net::DepartureGraceMs; }
                }
                if (run.InRun() && roundtable && !endDeadline) endDeadline = now + net::DepartureGraceMs;
                previousPlace = place;
            }
            if (run.InRun() && mission && state.downState >= 0) {
                if (capture.lastDownState == 0 && state.downState == 1) { ++capture.downs; Log("LOCAL_DOWN count=%d",capture.downs); }
                capture.lastDownState = state.downState; capture.downsValid = true;
            }
            // 断线续记：记下这次出征的房间；回到上次没打完的同一次出征就把那局接上（局号、文件名不变）
            if (run.InRun() && mission && now >= nextExpedition) {
                nextExpedition = now + 1000;
                if (game::ReadPowers(capture)) nextResumeNote = 0;
                run.SetMode(game::ReadRunMode());   // 这局的模式和难度
                if ((run.Current().mode & 15U) == 4) run.SetCurses(game::ReadRunCurses());   // 深渊的本局诅咒
                if (const U64 expedition = net::Expedition()) {
                    run.SetExpedition(expedition);
                    const auto wall = static_cast<std::int64_t>(WallNow());
                    if (hasSuspended && run.Current().expedition == suspended.note.expedition && suspended.note.Fresh(wall)) {
                        RunRecord previous = std::move(suspended.run);
                        auto same = [&](const RunRecord& r) { return r.serial == previous.serial && r.wallStart == previous.wallStart; };
                        archive.erase(std::remove_if(archive.begin(),archive.end(),same),archive.end());
                        session.erase(std::remove_if(session.begin(),session.end(),same),session.end());
                        historyView = std::make_shared<const std::vector<RunRecord>>(session); patchUntil = 0;
                        const std::uint32_t replaced = run.Current().serial;
                        const std::size_t before = previous.fights.size();
                        run.Adopt(std::move(previous),now,wall,suspended.fromDisk);
                        capture.powers.previous = std::move(suspended.note.powers);
                        settlement.seq = run.Current().serial;
                        Log("RUN_RESUMED serial=%u replaced=%u fights_before=%zu fights=%zu gap_s=%lld from_disk=%u expedition=%llu",run.Current().serial,replaced,before,run.Current().fights.size(),
                            static_cast<long long>(wall - suspended.note.lastWall),suspended.fromDisk?1U:0U,expedition);
                        hasSuspended = false; suspended = {}; nextResumeNote = 0;
                        currentView = std::make_shared<const RunRecord>(run.Current());
                        SaveCheckpoint(directory,archive,run,now); dirty = true;
                    } else if (hasSuspended) {   // 另一次出征，或者隔太久了：那局就按断开时写的算
                        Log("RUN_SUSPENDED_DROPPED serial=%u expedition=%llu now_expedition=%llu age_s=%lld",suspended.note.serial,suspended.note.expedition,run.Current().expedition,static_cast<long long>(wall - suspended.note.lastWall));
                        hasSuspended = false; suspended = {}; store::DeleteResume(directory);
                    }
                    // 游戏中途关掉也能接上：每 30 秒记一次这局（.dmh 里没打完的那局靠打完一场时存的检查点）
                    if (!hasSuspended && now >= nextResumeNote) {
                        nextResumeNote = now + 30000;
                        const auto note = resumeNote(run.Current());
                        if (note.Valid() && !store::SaveResume(directory,note)) Log("RESUME_WRITE_FAILED error=%lu",GetLastError());
                    }
                }
            }
            if (run.InRun() && mission && now >= nextFlagTrace) { nextFlagTrace = now + 1000; game::TraceFlags(flagTraceReset); flagTraceReset = false; }
            // 7513 只补一次完整读取（含本机 5005），不提前发 DMR1、判胜或结束本局。
            const bool shotStart = run.InRun() && mission && state.flagsValid && state.shot && !shotHigh;
            if (run.InRun() && mission && state.flagsValid) {
                if (!state.shot && (!shotSampled || shotHigh)) {
                    AcquireSRWLockExclusive(&viewLock); shots.Arm(); ReleaseSRWLockExclusive(&viewLock);
                }
                shotSampled = true; shotHigh = state.shot;
            }
            if (run.InRun() && mission && (now >= nextCapture || shotStart)) {
                nextCapture = now + 1000;
                const bool full = shotStart || now >= nextFullCapture;
                if (full) nextFullCapture = now + 15000;
                game::CaptureResult(capture,full);
                if (shotStart) dirty = true;
            }
            // 胜负一出（或回到圆桌）就把本机结算信息发给队友，各台电脑写战绩时都有
            if (run.InRun() && endDeadline && !loadoutSent) {
                if (mission) game::CaptureResult(capture,true);
                net::SendLoadout(LocalLoadout(capture,net::Self())); loadoutSent = true;
                dirty = true;
                if (TreeOk(capture.tree)) net::SendTree(capture.tree);
            }
            if (state.valid && state.world) {
                if (previousWorld && previousWorld != state.world && fight.Active() && !boundaryDeadline) boundaryDeadline = now + net::DepartureGraceMs;
                previousWorld = state.world;
            }
            section(3);
            if (run.InRun() || (!roundtable && !endedHere)) {
                const auto publishedLane = net::PublishedLane();
                fight.Update(now,samples,publishedLane,state.bossMaximum,
                    settle::NightlordBar(state.mapRaw,state.nightlordPhase,state.boss,laneKey,publishedLane));
                if (state.boss && !endDeadline) for (const auto& name : state.bossNames) fight.NoteBossName(laneKey,name.data());
                // 队友那边亮的 Boss 血条，本机没亮：按名字 ID 查名字
                for (const auto key : fight.UnnamedBossLanes()) { std::array<char,wire::NameBytes> name{}; if (game::BossNameOf(key,name)) fight.NoteBossName(key,name.data()); }
                if (!run.InRun() && fight.Active()) beginRun(fight.StartMs());
            } else {
                // Roundtable HP changes never manufacture an expedition record.
                fight.Update(now,samples,false,0); fight.Discard(); segment.clear();
            }
            if (fight.Serial() != loggedFightSerial) { loggedFightSerial = fight.Serial(); Log("FIGHT_BEGIN serial=%u lane=%u local_lane=%u peers=%zu",fight.Serial(),fight.SerialLane(),net::PublishedLane(),samples.size()); }
            if (discardPending.exchange(false,std::memory_order_acq_rel)) {
                fight.Discard(); ledger.ClearDisplay(); lastFight = {}; segment.clear(); ++cleared; boundaryDeadline = 0;
                Log("FIGHT_DISCARDED lifetime_damage=%llu lifetime_counters_preserved=1",ledger.total[Damage]); dirty = true;
            }
            if (boundaryDeadline && now >= boundaryDeadline) { fight.WorldChanged(); boundaryDeadline = 0; }
            if (endDeadline && now >= endDeadline) fight.WorldChanged();
            FightRecord finished;
            while (fight.TakeFinished(finished,lastEndReason)) {
                // 本机打的 Boss 战打完：这一段（含之前的小怪战）作为“已结束”给面板留几秒，然后清零；小怪战打完只并进这一段。
                // 队友在别处打的 Boss 战只记进这一局，不弹结算
                if (finished.boss) {
                    if (finished.HasLocal()) {
                        lastFight = settle::FinishedBoss(segment,finished,shotHigh,endDeadline != 0);
                        segment.clear(); ++finishedFights;
                    }
                }
                else segment.push_back(finished);
                if (run.InRun()) {
                    run.AddFight(finished,WallNow());
                    currentView = std::make_shared<const RunRecord>(run.Current());
                    SaveCheckpoint(directory,archive,run,now);
                }
                U64 localProcs = 0;
                for (const auto& row : finished.rows) if (row.local) for (int i = 0; i < kAilments; ++i) localProcs += row.delta[ProcBleed + i];
                Log("FIGHT_FINISHED serial=%u run=%u boss=%u lane=%u mine=%u reason=%u rows=%zu damage=%llu unassigned=%llu duration_ms=%llu local_procs=%llu boss_name=%s",finished.serial,run.InRun()?run.Current().serial:0,finished.boss?1U:0U,finished.lane,finished.HasLocal()?1U:0U,unsigned(lastEndReason),finished.rows.size(),finished.TotalDamage(),finished.unattributed,finished.DurationMs(),localProcs,finished.bossName[0]?finished.bossName:"-");
                dirty = true;
            }
            section(4);
            if (endDeadline && now >= endDeadline) {
                run.End(now,pendingOutcome); endDeadline = 0; endedHere = mission;
                RunRecord result;
                if (run.TakeFinished(result)) {
                    if (mission) game::CaptureResult(capture,true);
                    if (mission) game::ReadPowers(capture);
                    AttachResult(result,capture,net::Self());
                    patchUntil = now + 180000; seenLoadouts = net::LoadoutRevision();
                    int weapons = 0; for (const auto& w : capture.self.weapons) weapons += w.Valid() ? 1 : 0;
                    int relics = 0; for (const auto& r : capture.self.relics.slots) relics += r.Valid() ? 1 : 0;
                    int relicsV2 = 0, trees = 0; for (const auto& l : result.loadouts) { relicsV2 += l.relicsV2.empty() ? 0 : 1; trees += l.tree.empty() ? 0 : 1; }
                    Log("RESULT_CAPTURE self=%u weapons=%d level=%d vessel=%d relics=%d relics_v2=%d/%zu trees=%d route=%zu native_slots=%d local_slot=%d phases=%zu events=%zu map=%u loadouts=%zu",
                        capture.selfValid?1U:0U,weapons,capture.self.level,capture.self.relics.vessel,relics,relicsV2,capture.relicsV2.size(),trees,capture.route.size(),int(capture.slots[0].playerId>=0)+int(capture.slots[1].playerId>=0)+int(capture.slots[2].playerId>=0),
                        capture.localSlot,capture.phases.size(),capture.events.size(),capture.map.valid?1U:0U,result.loadouts.size());
                    Log("RUN_FINISHED serial=%u outcome=%u fights=%zu bosses=%d duration_ms=%llu expedition=%llu",result.serial,unsigned(result.outcome),result.fights.size(),result.BossCount(),result.DurationMs(),result.expedition);
                    // 没分出胜负就离开了出征（断线、退回圆桌）：先照常写战绩，回到同一次出征时再接上
                    if (result.outcome == RunOutcome::Unknown && result.expedition) {
                        suspended = {}; suspended.run = result; suspended.run.loadouts.clear(); suspended.fromDisk = false; hasSuspended = true;
                        suspended.note = resumeNote(result);
                        if (!store::SaveResume(directory,suspended.note)) Log("RESUME_WRITE_FAILED error=%lu",GetLastError());
                        Log("RUN_SUSPENDED serial=%u expedition=%llu fights=%zu window_s=%lld",result.serial,result.expedition,result.fights.size(),static_cast<long long>(ResumeNote::kWindowSeconds));
                    } else { hasSuspended = false; suspended = {}; store::DeleteResume(directory); }
                    if (!store::SaveRecord(directory,result)) Log("RECORD_WRITE_FAILED error=%lu",GetLastError());
                    else {
                        const auto name = records::FileName(result);
                        NoteSettled(directory + store::RecordsDirectory + std::wstring(name.begin(),name.end()),int(result.outcome));
                    }
                    session.push_back(result);
                    if (session.size() > store::RetainedRuns) session.erase(session.begin());
                    Archive(archive,std::move(result)); ++finishedRuns;
                    historyView = std::make_shared<const std::vector<RunRecord>>(session);
                    if (!store::SaveHistory(directory,archive)) Log("HISTORY_WRITE_FAILED error=%lu",GetLastError());
                } else settlement = {}; // 没打过的局不回退到上一局
                currentView.reset(); fight.Discard(); segment.clear(); dirty = true;
            }
            section(5);
            if (patchUntil && (now >= patchUntil || session.empty())) patchUntil = 0;
            if (patchUntil && net::LoadoutRevision() != seenLoadouts) {
                seenLoadouts = net::LoadoutRevision();
                if (PatchPeers(session.back(),capture,net::Self())) {
                    if (!store::SaveRecord(directory,session.back())) Log("RECORD_WRITE_FAILED error=%lu",GetLastError());
                    Log("RECORD_PATCHED serial=%u loadouts=%zu",session.back().serial,session.back().loadouts.size());
                }
            }
            if (!fight.Active()) fight.ForgetAbsent();
            // Aggregate explicit down transitions once, rather than logging every
            // poll of an absent peer or mislabelling a successful send as receipt.
            const auto netStats = net::Stats(now);
            std::vector<Row> currentParty; net::PartyRows(currentParty);
            for (std::size_t i = 0; i < currentParty.size() && i < peerIds.size(); ++i) {
                if (currentParty[i].local) continue;
                const auto id = currentParty[i].id;
                bool received = false;
                // Readiness is displayed in aggregate; raw counter values are never
                // used as liveness (a teammate dealing zero damage may be synchronized).
                received = net::PeerLive(id,now);
                if (peerIds[i] == id && peerLive[i] && !received) Log("PEER_SYNC_DOWN peer=%llu timeout_ms=%llu",id,net::PeerTimeoutMs);
                peerIds[i] = id; peerLive[i] = received;
            }
            section(6);
            ShotTick(now);
            const bool loadoutsChanged = net::LoadoutRevision() != settleLoadouts;
            if (loadoutsChanged) dirty = true;
            if (dirty || now >= nextPublish) {
                const bool animated = fight.Active() || !ledger.popups.Entries().empty() || state.lockedPoise.Valid() || state.bossPoise[0].Valid() || state.bossPoise[1].Valid() || state.bossPoise[2].Valid();
                nextPublish = now + (animated ? 50 : 200);
                auto view = std::make_shared<View>();
                view->revision = ++revision; view->now = now; view->fightFinished = finishedFights; view->runFinished = finishedRuns; view->cleared = cleared;
                view->fighting = fight.FocusActive();
                view->active = view->fighting || !segment.empty();
                if (view->active) {
                    if (view->fighting) fight.Live(view->fight,now);
                    view->live = SegmentSummary(segment,view->fighting ? &view->fight : nullptr);
                }
                view->lastFight = lastFight; view->current = currentView; view->runs = historyView;
                // 结算拆队以后沿用收尾前的名单。DMR1 可以在两秒收尾期内到，也可以在写盘后到。
                if (run.InRun() && !endDeadline && !roundtable)
                    settlement.Observe(samples,netStats.rosterReady && !netStats.unresolved);
                settleLoadouts = net::LoadoutRevision();
                const auto* result = currentView ? currentView.get() : (session.empty() ? nullptr : &session.back());
                if (result && result->serial == settlement.seq) {
                    for (auto& m : settlement.members) {
                        if (m.local) {
                            m.downs = capture.downsValid ? capture.downs : -1;
                            m.rescues = settle::Rescues(capture.eventsRead,capture.events);
                        } else if (loadoutsChanged && (currentView || patchUntil)) {
                            Loadout peer;
                            if (net::PeerLoadout(m.id,result->startMs,peer)) { m.downs = peer.downs; m.rescues = peer.rescues; }
                        }
                    }
                }
                view->settle = settlement;
                if (shotStart || !shotRoster.at || now - shotRoster.at >= 200) {
                    shotRoster = net::ShotRoster(now);
                    if (!shotRoster.count && state.valid && state.localHandle)
                        shotRoster.actors[shotRoster.count++] = {shotRoster.self,state.localHandle,false};
                }
                view->shotRoster = shotRoster;
                if (shotStart) {
                    const auto order = PickLineup(*view);
                    const auto room = net::ShotRoom();
                    AcquireSRWLockExclusive(&viewLock);
                    shots.Rise(room,shotRoster,order,now);
                    ReleaseSRWLockExclusive(&viewLock);
                    ShotTick(now);
                }
                view->party = std::move(currentParty); view->popups = ledger.popups.Entries();
                view->status = net::Status(now); view->lockedPoise = state.lockedPoise; view->bossPoise = state.bossPoise;
                {
                    const auto ps = net::PauseState();
                    auto& p = view->pause;
                    p.available = !worldPause.set ? 0 : (state.valid && state.place == game::Place::Roundtable) ? 2 : 1;
                    p.paused = pauseHeld; p.frozen = worldPause.State();
                    p.mine = ps.author == 1 || (ps.author && ps.author == net::Self());
                    p.heldSeconds = pauseHeld && now >= ps.since ? float(now - ps.since) / 1000.0f : 0.0f;
                    if (pauseHeld && !p.mine) net::PauseAuthor(ps.author,p.by,sizeof(p.by));
                    p.quiet = pauseHeld && p.mine && quietEpoch && ps.epoch == quietEpoch;
                }
                {
                    const auto ss = net::PauseState(pause::Shrink);
                    auto& p = view->shrink;
                    p.available = shrinkHook != nrsckey::Install::Done ? 0 : (state.valid && state.place == game::Place::Roundtable) ? 2 : 1;
                    p.paused = shrinkShown; p.reason = ss.reason; p.role = shrinkRole; p.applied = shrinkDriver.Applied();
                    p.mine = ss.author == 1 || (ss.author && ss.author == net::Self());
                    p.heldSeconds = shrinkShown && now >= ss.since ? float(now - ss.since) / 1000.0f : 0.0f;
                    if (ss.epoch && !p.mine) net::PauseAuthor(ss.author,p.by,sizeof(p.by));
                }
                // 联机延迟：游戏左侧每个在显示的队友面板 → 句柄认出是谁 → 这个人的会话读数
                int panels = 0, unmatched = 0;
                if (settings.netStatus && state.panelsValid) for (const auto& panel : state.panels) {
                    if (!panel.shown) continue;
                    ++panels;
                    ui::NetTag tag; tag.rank = panel.rank;
                    if (!net::PeerByHandle(panel.handle,tag.id,tag.name,sizeof(tag.name))) { ++unmatched; continue; }
                    if (net::Link(tag.id,tag.link)) view->netTags.push_back(tag);
                }
                U64 key = U64(panels) * 1000003ULL + U64(unmatched);
                for (const auto& tag : view->netTags) key = key * 1099511628211ULL ^ (tag.id + U64(tag.rank) * 7919ULL);
                if (key != netTagKey) {
                    netTagKey = key;
                    char map[256]{}; std::size_t used = 0;
                    for (const auto& tag : view->netTags) if (used + 40 < sizeof(map)) used += static_cast<std::size_t>(std::snprintf(map + used,sizeof(map) - used,"%s%d:%llu",used ? "," : "",tag.rank,tag.id));
                    Log("NET_TAGS panels=%d unmatched=%d shown=%zu map=%s hud=%u",panels,unmatched,view->netTags.size(),used ? map : "-",state.panelsValid ? 1U : 0U);
                }
                const auto room = kudosOpen ? kudos::FromRoster(settlement,run.InRun() ? run.Current().expedition :
                    (result ? result->expedition : 0),net::Self(),net::Nonce()) : kudos::Room{};
                if (endDeadline || !run.InRun()) net::HoldKudosPeers(room);
                Publish(view,room,result);
            }
            section(7);
            if (now >= nextOverlay) { nextOverlay = now + 1000; OverlayTick(); }
            section(8);
            const auto duration = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - began).count();
            const U64 micros = static_cast<U64>(std::max<std::int64_t>(0,duration));
            ++workerTicks; workerMicros += micros; workerMaxMicros = std::max(workerMaxMicros,micros);
            if (now >= nextPerf) {
                nextPerf = now + 10000;
                const auto native = game::Stats();
                OverlayStats overlay; TakeOverlayStats(overlay);
                Log("PERF window_ms=10000 worker_ticks=%llu worker_cpu_us=%llu worker_max_us=%llu native_events=%llu native_dropped=%llu native_invalid=%llu native_overlap=%llu native_disabled=%u draws=%llu repeat_skip=%llu gpu_busy=%llu render_cpu_us=%llu ui_us=%llu ui_max_us=%llu tex_uploads=%llu tex_stock=%llu tex_wait_us=%llu baked_fonts=%llu",
                    workerTicks,workerMicros,workerMaxMicros,native.captured - previousCaptured,native.dropped,native.invalid,native.overlap,native.collectionDisabled?1U:0U,
                    overlay.draws,overlay.repeats,overlay.busy,overlay.cpuMicros,overlay.uiMicros,overlay.uiMaxMicros,overlay.textureUploads,overlay.textureStock,overlay.textureWaitMicros,overlay.bakedFonts);
                // 钩子：调用次数和本插件在游戏线程上花的时间（本窗口内），交叠按钩子分（累计）
                LARGE_INTEGER frequency{}; QueryPerformanceFrequency(&frequency);
                const auto us = [&](U64 ticks) { return frequency.QuadPart > 0 ? ticks * 1000000ULL / static_cast<U64>(frequency.QuadPart) : 0ULL; };
                Log("HOOKS calls_apply=%llu calls_direct=%llu calls_periodic=%llu periodic_quiet=%llu hook_cpu_us=%llu hook_max_us=%llu overlap_apply=%llu overlap_direct=%llu overlap_periodic=%llu recovered=%llu skipped_unreadable=%llu loss_not_mine=%llu",
                    native.calls[game::HookApply] - previousNative.calls[game::HookApply],native.calls[game::HookDirect] - previousNative.calls[game::HookDirect],
                    native.calls[game::HookPeriodic] - previousNative.calls[game::HookPeriodic],native.quiet - previousNative.quiet,
                    us(native.hookTicks - previousNative.hookTicks),us(native.hookMaxTicks),
                    native.overlapBy[game::HookApply],native.overlapBy[game::HookDirect],native.overlapBy[game::HookPeriodic],native.recovered,
                    native.unusable - previousNative.unusable,native.foreign - previousNative.foreign);
                // 按钩子分的游戏线程耗时；周期结算掉了血才走效果链表（起）
                Log("HOOKS_COST apply_us=%llu direct_us=%llu periodic_us=%llu periodic_walks=%llu periodic_silent_loss=%llu",
                    us(native.ticksBy[game::HookApply] - previousNative.ticksBy[game::HookApply]),us(native.ticksBy[game::HookDirect] - previousNative.ticksBy[game::HookDirect]),
                    us(native.ticksBy[game::HookPeriodic] - previousNative.ticksBy[game::HookPeriodic]),
                    native.periodicWalks - previousNative.periodicWalks,native.periodicSilentLoss - previousNative.periodicSilentLoss);
                // 女爵重演、铁之眼破标：本窗口有动静才写
                {
                    const U64 restageCalls = native.calls[game::HookRestage] - previousNative.calls[game::HookRestage];
                    const U64 arms = (native.restageArmsLocal + native.restageArmsForeign + native.restageArmsUnknown) -
                        (previousNative.restageArmsLocal + previousNative.restageArmsForeign + previousNative.restageArmsUnknown);
                    const U64 places = (native.markPlacesLocal + native.markPlacesOther) - (previousNative.markPlacesLocal + previousNative.markPlacesOther);
                    if (restageCalls || arms || places || native.markBreaks != previousNative.markBreaks)
                        Log("SKILL_DAMAGE restage_calls=%llu restage_local=%llu restage_estimated=%llu restage_amount=%llu arms_local=%llu arms_foreign=%llu arms_unknown=%llu restage_us=%llu "
                            "mark_breaks=%llu mark_places_local=%llu mark_places_other=%llu mark_local=%llu mark_estimated=%llu mark_amount=%llu",
                            restageCalls,native.restageLocal - previousNative.restageLocal,native.restageEstimated - previousNative.restageEstimated,
                            native.restageAmount - previousNative.restageAmount,native.restageArmsLocal - previousNative.restageArmsLocal,
                            native.restageArmsForeign - previousNative.restageArmsForeign,native.restageArmsUnknown - previousNative.restageArmsUnknown,
                            us(native.ticksBy[game::HookRestage] - previousNative.ticksBy[game::HookRestage]),native.markBreaks - previousNative.markBreaks,
                            native.markPlacesLocal - previousNative.markPlacesLocal,native.markPlacesOther - previousNative.markPlacesOther,
                            native.markLocal - previousNative.markLocal,native.markEstimated - previousNative.markEstimated,native.markAmount - previousNative.markAmount);
                }
                // 持续伤害按施放者：本窗口有持续伤害才写。local/foreign/unknown = 只有一家的跳数:掉血，
                // mixed = 几家混着的跳数和分给本机／队友／认不出的掉血，incomplete = 链表没走完整跳算说不清
                {
                    const auto d = [&](U64 now,U64 before) { return now - before; };
                    const U64 ticks = d(native.dotLocalTicks,previousNative.dotLocalTicks) + d(native.dotForeignTicks,previousNative.dotForeignTicks) +
                        d(native.dotUnknownTicks,previousNative.dotUnknownTicks) + d(native.dotMixedTicks,previousNative.dotMixedTicks) + d(native.dotIncompleteTicks,previousNative.dotIncompleteTicks);
                    if (ticks)
                        Log("DOT local=%llu:%llu foreign=%llu:%llu unknown=%llu:%llu mixed=%llu local_part=%llu foreign_part=%llu unknown_part=%llu incomplete=%llu:%llu",
                            d(native.dotLocalTicks,previousNative.dotLocalTicks),d(native.dotLocalAmount,previousNative.dotLocalAmount),
                            d(native.dotForeignTicks,previousNative.dotForeignTicks),d(native.dotForeignAmount,previousNative.dotForeignAmount),
                            d(native.dotUnknownTicks,previousNative.dotUnknownTicks),d(native.dotUnknownAmount,previousNative.dotUnknownAmount),
                            d(native.dotMixedTicks,previousNative.dotMixedTicks),d(native.dotMixedLocal,previousNative.dotMixedLocal),
                            d(native.dotMixedForeign,previousNative.dotMixedForeign),d(native.dotMixedUnknown,previousNative.dotMixedUnknown),
                            d(native.dotIncompleteTicks,previousNative.dotIncompleteTicks),d(native.dotIncompleteAmount,previousNative.dotIncompleteAmount));
                    std::vector<game::DotUnowned> unowned; game::TakeDotUnowned(unowned);
                    for (const auto& u : unowned) Log("DOT_UNOWNED effect=%d caster=0x%llx ticks=%llu expected=%.0f",u.effect,u.caster,u.ticks,u.expected);
                }
                previousNative = native;
                {
                    const auto a = game::TakeAggroStats(); const auto t = net::Team();
                    Log("TEAM poise=%llu breaks=%llu aggro_ms=%llu aggro_samples=%llu aggro_mine=%llu aggro_teammate=%llu aggro_other=%llu aggro_positional=%llu aggro_none=%llu aggro_no_chain=%llu team_tx=%llu team_rx=%llu team_unmatched=%llu",
                        ledger.total[TeamPoise],ledger.total[TeamBreaks],ledger.total[AggroMs],a.samples,a.mine,a.teammate,a.other,a.positional,a.none,a.noChain,t.tx,t.rx,t.unmatched);
                }
                Log("AILMENT_CLAIMS polled=%llu polled_dropped=%llu synced=%llu dot=%llu dot_unclaimed=%llu segment_fights=%zu",ledger.polledClaims,ledger.polledDropped,ledger.syncedChanges,ledger.dotClaims,ledger.dotUnclaimed,segment.size());
                Log("NETWORK channel=%d members=%d unresolved=%d synced=%d messages_tx=%llu legacy_tx=%llu messages_rx=%llu legacy_rx=%llu accepted=%llu duplicate=%llu rejected=%llu proc_links=%llu proc_ambiguous=%llu",
                    net::Channel,netStats.members,netStats.unresolved,netStats.synced,netStats.messagesTx,netStats.legacyTx,netStats.messagesRx,netStats.legacyRx,netStats.accepted,netStats.duplicates,netStats.rejected,ledger.procLinks,ledger.procAmbiguous);
                {
                    char line[640]{}; std::size_t used = 0;
                    for (std::size_t i = 0; i < kSections && used + 64 < sizeof(line); ++i)
                        used += static_cast<std::size_t>(std::snprintf(line + used,sizeof(line) - used,"%s%s_us=%llu %s_max_us=%llu",i ? " " : "",kSectionNames[i],sectionMicros[i],kSectionNames[i],sectionMax[i]));
                    Log("PERF_WORKER %s",line);
                    sectionMicros = {}; sectionMax = {};
                }
                workerTicks = workerMicros = workerMaxMicros = 0; previousCaptured = native.captured;
            }
            FlushLogging(false);
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - began).count();
            Sleep(static_cast<DWORD>(elapsed < 20 ? 20 - elapsed : 1));
        }
        flushKudos(true);
        SaveCheckpoint(directory,archive,run,GetTickCount64()); net::Close(); Log("WORKER_STOP"); CloseLogging();
    } catch (...) {
        Log("WORKER_DISABLED reason=cpp_exception collector_remains_bounded=1"); FlushLogging(true);
    }
    return 0;
}
}
