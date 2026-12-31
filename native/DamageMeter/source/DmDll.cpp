#include "DmRuntime.h"
#include "DmStorage.h"
#include "DmGame.h"
#include "DmLedger.h"
#include "DmNative.h"
#include "DmNrscKey.h"
#include <array>
#include <cstdio>
#include <string>

namespace dm::app { void OfflineOverlayAction(int action) noexcept; unsigned OfflineUiState() noexcept; }
namespace {
HMODULE instance = nullptr;
std::atomic_bool offlineOverlayStarted{false};
void SetDirectory() noexcept {
    wchar_t path[MAX_PATH]{};
    const DWORD count = GetModuleFileNameW(instance,path,MAX_PATH);
    if (!count || count == MAX_PATH) return;
    if (auto* slash = wcsrchr(path,L'\\')) { slash[1] = 0; wcscpy_s(dm::app::gDir,path); }
}
void OfflineScene(int scene) {
    using namespace dm;
    auto view = std::make_shared<app::View>();
    view->revision = GetTickCount64(); view->now = GetTickCount64();
    const U64 self = 76561197960265729ULL;
    const char* names[]{"队员甲", "队员乙", "队员丙"};   // i18n-ignore: selftest data
    for (unsigned i = 0; i < 3; ++i) {
        Row row; row.id = self+i; row.local = i == 0; row.inParty = true; row.hero = static_cast<int>(i);
        CopyName(row.name,sizeof(row.name),names[i],std::strlen(names[i])); view->party.push_back(row);
    }
    view->status.party = 3; view->status.synced = 2;
    view->active = scene != 0;
    view->live.serial = 1; view->live.startMs = view->now - 83000; view->live.endMs = view->now; view->live.boss = true; view->live.bossMaxHp = 240000;
    for (unsigned i = 0; i < 3; ++i) {
        auto row = view->party[i]; row.delta[Damage] = 84231 - 21200*i; row.delta[Taken] = 380 + 216*i; row.delta[Hits] = 33+i;
        row.delta[Phys] = row.delta[Damage]; row.delta[ProcBleed] = i+1; row.delta[Kills] = 2; view->live.rows.push_back(row);
    }
    auto current = std::make_shared<RunRecord>(); current->serial = 2; current->startMs = view->live.startMs; current->endMs = view->now;
    current->finished = false;
    view->current = current;
    auto history = std::make_shared<std::vector<RunRecord>>();
    RunRecord previous = *current; previous.serial = 1; previous.fights.push_back(view->live); previous.finished = true; previous.outcome = RunOutcome::Victory;
    history->push_back(previous); view->runs = history;
    if (scene) view->lockedPoise = {true,156,240,0x10000001ULL,0};   // 锁定第一条 Boss 血条上的敌人：位置按原生布局，不读游戏内存
    if (scene == 2) view->lockedPoise = {true,0,240,0x10000001ULL,0,6.5f,10.0f};   // 破韧，破免窗口开着
    if (scene == 3) view->lockedPoise = {};
    if (scene == 4) {
        PopupEntry damage; damage.id = 1; damage.target = 91; damage.amount = 18452; damage.hits = 7; damage.lastMs = view->now;
        view->popups.push_back(damage);
        PopupEntry buildup; buildup.id = 2; buildup.target = 91; buildup.ailment = 1; buildup.build = .73f; buildup.lastMs = view->now;
        view->popups.push_back(buildup);
    }
    app::PublishOfflineView(view);
}
}

extern "C" __declspec(dllexport) unsigned __cdecl DamageMeterWireVersion() noexcept { return dm::wire::Version; }
// 全队暂停给别的 DLL 用 DmRuntime.h TeamPauseRequest／TeamPauseState
extern "C" __declspec(dllexport) int __cdecl DamageMeterTeamPause(int want, int quiet) noexcept { return dm::app::TeamPauseRequest(want,quiet); }
extern "C" __declspec(dllexport) unsigned long long __cdecl DamageMeterInvasionPauseV1() noexcept { return dm::app::InvasionPause(); }
extern "C" __declspec(dllexport) bool __cdecl DamageMeterSendKudosV1(std::uint64_t to) noexcept { return dm::app::SendKudos(to); }
extern "C" __declspec(dllexport) bool __cdecl DamageMeterSettleKudosV1(settle_abi::KudosV1* out) noexcept { return dm::app::SettleKudos(out); }
extern "C" __declspec(dllexport) bool __cdecl DamageMeterSettleRunV1(settle_abi::RunV1* out) noexcept { return dm::app::SettleRun(out); }
extern "C" __declspec(dllexport) bool __cdecl DamageMeterSettleLineupV1(settle_abi::LineupV1* out) noexcept { return dm::app::SettleLineup(out); }
extern "C" __declspec(dllexport) bool __cdecl DamageMeterSettleShownV1(std::uint32_t seq, std::uint64_t mvp) noexcept { return dm::app::SettleShown(seq,mvp); }
extern "C" __declspec(dllexport) std::uint32_t __cdecl DamageMeterSettleTestV1() noexcept { return dm::app::SettleTest(); }
extern "C" __declspec(dllexport) int __cdecl DamageMeterTableV1(int op) noexcept { return dm::app::SettleTable(op); }
extern "C" __declspec(dllexport) void __cdecl DamageMeterSettleOwnerV1(int on) noexcept { dm::app::SettleOwner(on); }
extern "C" __declspec(dllexport) int __cdecl DamageMeterTeamPauseState() noexcept { return dm::app::TeamPauseState(); }
// 统计面板让位 1 = 别的 DLL 的局内面板开着，0 = 关了
extern "C" __declspec(dllexport) void __cdecl DamageMeterYield(int on) noexcept { dm::app::YieldPanel(on); }
// 长按优先锁定倒地队友（F7「战斗」）：Core 问，1 = 开，0 = 关
extern "C" __declspec(dllexport) int __cdecl EldenNR_HoldLockDownedV1() noexcept { return dm::app::HoldLockDowned(); }
// 一局结束、战绩写盘以后加一（给玩家自制的结算动画）：说明见 DmRuntime.h SettledRun
extern "C" __declspec(dllexport) unsigned __cdecl DamageMeterSettledRunV1(wchar_t* path, unsigned capacity, int* outcome) noexcept { return dm::app::SettledRun(path,capacity,outcome); }

// Offline-only entry: an explicit environment gate prevents a test caller from
// changing a running game's state. This exercises the built DLL, not a replacement executable.
extern "C" __declspec(dllexport) int __cdecl DamageMeterSelfTestW(const wchar_t* outputDirectory) {
    using namespace dm;
    if (!app::gSelfTest || !outputDirectory || !*outputDirectory) return -1;
    try {
        std::wstring directory = outputDirectory;
        if (directory.back() != L'\\' && directory.back() != L'/') directory += L'\\';
        std::wstring folder = directory; folder.pop_back();
        if (!CreateDirectoryW(folder.c_str(),nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return -2;
        app::InitializeLogging(directory);
        unsigned pass = 0, fail = 0;
        auto check = [&](bool okay,const char* label) { if (okay) ++pass; else ++fail; app::Log("SELFTEST_%s %s",okay?"PASS":"FAIL",label); };
        check(!game::Install(reinterpret_cast<U64>(GetModuleHandleW(nullptr))),"wrong_game_skips_native_install");
        check(game::Stats().hooks == 0 && !game::Ready(),"wrong_game_has_zero_native_hooks");
        ui::Settings settings; settings.position = 3; settings.panelX = .34f; settings.panelY = .42f; settings.popupMerge = 3;
        settings.poiseBars = 0; settings.statusPopups = 0; settings.showTaken = 1; settings.settle = 2; settings.mateHide = 2; settings.selfHide = 1; settings.shrinkAllow = 1;
        for (int i = 0; i < ui::Settings::kFxCount; ++i) { settings.fxMate[i] = std::uint8_t(i % 4); settings.fxSelf[i] = std::uint8_t((i + 3) % 4); }
        check(store::SaveSettings(directory,settings),"ini_atomic_save");
        const auto loaded = store::LoadSettings(directory);
        check(store::EncodeSettings(settings) == store::EncodeSettings(loaded),"all_settings_roundtrip");
        const auto invalid = store::DecodeSettings("Live=999\nPanelX=nan\nPopupMerge=-4\nPoiseBars=1\nAllowShrinkPause=9\n");
        check(invalid.live == 2 && invalid.panelX == -1 && invalid.popupMerge == 0 && invalid.poiseBars == 1 && invalid.shrinkAllow == 1,"settings_validation");
        check(store::DecodeSettings("").shrinkAllow == 0 && store::DecodeSettings("AllowShrinkPause=-3\n").shrinkAllow == 0 && loaded.shrinkAllow == 1,"shrink_allow_default_and_roundtrip");
        check(store::DecodeSettings("PoiseBars=7\n").poiseBars == 2 && store::DecodeSettings("ShowLockedPoise=1\n").poiseBars == 2,"poise_bars_default_boss");
        check(store::DecodeSettings("").poiseNumbers == 1 && store::DecodeSettings("PoiseNumbers=0\n").poiseNumbers == 0 && store::DecodeSettings("PoiseNumbers=5\n").poiseNumbers == 1,"poise_numbers_default_on");
        { using S = ui::Settings;
          auto column = [](const std::uint8_t (&fx)[S::kFxCount]) { char t[S::kFxCount + 1]; ui::FxDigits(fx,t); return std::string(t); };
          const auto none = store::DecodeSettings(""), one = store::DecodeSettings("Effects=1\n"), two = store::DecodeSettings("Effects=2\n"), kept = store::DecodeSettings("Effects=2\nHideTeam=0\nHideSelf=0\n"), big = store::DecodeSettings("HideTeam=2\nHideSelf=9\nFxTeam=39x1\nFxSelf=0123012301239\n");
          check(none.mateHide == 0 && none.selfHide == 0 && column(none.fxMate) == "0000000000" && column(none.fxSelf) == "0000000000","effects_default_off");
          check(one.mateHide == 1 && one.selfHide == 0 && two.mateHide == 1 && two.selfHide == 1 && kept.mateHide == 0 && kept.selfHide == 0,"effects_legacy_migration");
          check(big.mateHide == 2 && big.selfHide == 2 && column(big.fxMate) == "3001000000" && column(big.fxSelf) == "0123012301" && loaded.mateHide == 2 && loaded.selfHide == 1 &&
                column(loaded.fxMate) == "0123012301" && column(loaded.fxSelf) == "3012301230","effects_clamp_roundtrip");
          //  前的 ini：按来源隐藏的位 → 隐藏，透明度 1–2 → 半透明、3–4 → 很淡，HideTeam 3 → 整列隐藏，新键写了就不换算
          const auto old = store::DecodeSettings("HideTeam=1\nFadeTeam=2\nFadeSelf=4\nHideSourcesTeam=5\nHideSourcesSelf=66\n"), all = store::DecodeSettings("HideTeam=3\nFadeTeam=1\n"),
                     bad = store::DecodeSettings("HideSourcesTeam=128\nHideSourcesSelf=-1\n"), fresh = store::DecodeSettings("HideTeam=3\nFadeTeam=4\nHideSourcesTeam=1\nFxTeam=0000000001\n");
          check(old.mateHide == 1 && column(old.fxMate) == "3131111111" && column(old.fxSelf) == "2322223222" && all.mateHide == 0 && column(all.fxMate) == "3333333333" &&
                column(bad.fxMate) == "0000000000" && column(bad.fxSelf) == "0000000000" && fresh.mateHide == 0 && column(fresh.fxMate) == "0000000001","effects_fx_migration"); }
        Ledger ledger; game::Event event; event.kind = game::EventKind::Owned; event.amount = 420; event.target = 99; event.direct = true;
        event.types[0] = 420; event.status[0] = {37,1,1,true};
        ledger.Apply(event,ui::Settings{},1000);
        check(ledger.total[Damage] == 420 && ledger.total[Hits] == 1 && ledger.total[Phys] == 420 && ledger.total[ProcBleed] == 1,"actual_ledger_owns_damage_and_status_once");
        check(ledger.total[Poise] == 0 && ledger.total[Breaks] == 0,"personal_poise_slots_zero");
        game::Event incoming; incoming.kind = game::EventKind::Incoming; incoming.amount = 41; ledger.Apply(incoming,settings,1010);
        check(ledger.total[Taken] == 41 && ledger.total[Damage] == 420,"taken_is_separate");
        RunRecord run; run.serial = 3; run.startMs = 1000; run.endMs = 6000; run.finished = true; run.outcome = RunOutcome::Unknown;
        FightRecord fight; fight.serial = 1; fight.startMs = 1000; fight.endMs = 5000;
        Row row; row.id = 76561197960265729ULL; row.local = row.inParty = true; row.delta = ledger.total;
        CopyName(row.name,sizeof(row.name),"中文测试",24);   /* i18n-ignore: selftest data */ fight.rows.push_back(row); run.fights.push_back(fight);
        const std::vector<RunRecord> records{run};
        check(store::SaveHistory(directory,records),"dmh1_atomic_save");
        std::vector<RunRecord> readback;
        check(store::LoadHistory(directory,readback) && readback.size() == 1 && readback[0].Summary().rows[0].delta[Damage] == 420,"dmh1_persistent_readback");
        auto bytes = history::Save(records); bytes.push_back(0);
        check(!history::Load(bytes.data(),bytes.size(),readback) && readback.empty(),"dmh1_rejects_trailing_data_without_partial_results");
        {
            // Exercise the actual ABI with two synthetic identities, without a Steam session.
            auto fixture = std::make_shared<app::View>();
            auto active = std::make_shared<RunRecord>(run);
            active->serial = 2; active->expedition = 109775243000000007ULL;
            fixture->current = active; fixture->settle.seq = active->serial;
            fixture->shotRoster.self = row.id; fixture->shotRoster.nonce = 11;
            fixture->settle.members = {{row.id,true,true},{row.id+1,false,true}};
            app::PublishOfflineView(fixture);
            check(DamageMeterSendKudosV1(row.id+1) && !DamageMeterSendKudosV1(row.id+1),"kudos_send_once");
            check(app::ReceiveKudos(row.id+1,22,{row.id+1,22,active->expedition,row.id}),"kudos_peer");
            settle_abi::KudosV1 list{}; list.size = sizeof list;
            check(DamageMeterSettleKudosV1(&list) && list.seq == active->serial && list.count == 2 &&
                  list.pairs[0].from == row.id && list.pairs[0].to == row.id+1 &&
                  list.pairs[1].from == row.id+1 && list.pairs[1].to == row.id,"kudos_read_both");
        }
        // DllHost 从真实导出读取这局，不需要启动覆盖层。
        auto view = std::make_shared<app::View>();
        view->settle.seq = run.serial;
        view->runs = std::make_shared<const std::vector<RunRecord>>(records);
        app::PublishOfflineView(view);
        const auto report = std::string("{\n  \"kind\": \"ACTUAL_DLL_OFFLINE_SELFTEST\",\n  \"pass\": ") + std::to_string(pass) +
            ",\n  \"fail\": " + std::to_string(fail) + ",\n  \"nativeHooks\": " + std::to_string(game::Stats().hooks) +
            ",\n  \"gameStarted\": false,\n  \"realTwoPcTest\": false\n}\n";
        const bool saved = store::AtomicWrite(directory + L"actual-dll-selftest.json",report.data(),report.size());
        app::Log("ACTUAL_DLL_SELFTEST_RESULT pass=%u fail=%u hooks=%llu",pass,fail,game::Stats().hooks);
        app::CloseLogging(); SetDirectory();
        return saved && fail == 0 ? static_cast<int>(pass) : -3;
    } catch (...) { app::CloseLogging(); return -4; }
}
extern "C" __declspec(dllexport) int __cdecl DamageMeterOfflineOverlay(int scene,int action) {
    if (!dm::app::gSelfTest) return -1;
    try {
        if (!offlineOverlayStarted.exchange(true)) {
            SetDirectory(); dm::app::InitializeLogging(dm::app::gDir);
            dm::app::StartOverlay(instance,dm::ui::Settings{});
        }
        OfflineScene(scene); dm::app::OfflineOverlayAction(action); dm::app::OverlayTick();
        dm::app::FlushLogging(false);
        return 1;
    } catch (...) { return -2; }
}
extern "C" __declspec(dllexport) int __cdecl DamageMeterOfflineOverlayStats(unsigned long long* values,unsigned capacity) noexcept {
    if (!dm::app::gSelfTest || !values || capacity < 5) return 0;
    dm::app::OverlayStats overlay; dm::app::TakeOverlayStats(overlay);
    values[0] = overlay.draws; values[1] = overlay.repeats; values[2] = overlay.busy; values[3] = overlay.cpuMicros;
    values[4] = dm::game::Stats().hooks;
    if (capacity >= 6) values[5] = dm::app::OfflineUiState();
    if (capacity >= 11) { values[6] = overlay.uiMicros; values[7] = overlay.textureUploads; values[8] = overlay.textureStock; values[9] = overlay.textureWaitMicros; values[10] = overlay.bakedFonts; }
    return 1;
}

BOOL APIENTRY DllMain(HMODULE module,DWORD reason,LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        instance = module;
        (void)DisableThreadLibraryCalls(module);
        wchar_t mode[8]{};
        dm::app::gSelfTest = GetEnvironmentVariableW(L"DM_OFFLINE_SELFTEST",mode,8) == 1 && mode[0] == L'1';
        if (!dm::app::gSelfTest) {
            const HANDLE worker = CreateThread(nullptr,0,dm::app::Worker,module,0,nullptr);
            if (!worker) return FALSE;
            CloseHandle(worker);
        }
    } else if (reason == DLL_PROCESS_DETACH) {
        dm::app::stopping.store(true,std::memory_order_release);
        if (!reserved) dm::nrsckey::Uninstall();   // 被 FreeLibrary 卸掉：把 nrsc 查 F4 的槽还回去（进程退出时不动）
    }
    return TRUE;
}
