#pragma once
#include <windows.h>
#include <atomic>
#include <memory>
#include <string>
#include <vector>
#include "DmCore.h"
#include "DmLineup.h"
#include "DmKudos.h"
#include "DmUi.h"

namespace dm::app {
struct View {
    U64 revision = 0, now = 0, fightFinished = 0, runFinished = 0, cleared = 0;
    bool active = false;     // 实时面板有东西显示：正在打，或这一段（上一场 Boss 战之后）打完的小怪战
    bool fighting = false;   // 此刻在战斗中
    FightRecord live;        // 实时面板：这一段各场相加（含正在打的）
    FightRecord fight;       // 正在打的这一场本身（fighting 时有效），本局结算里接在已打完的各场后面
    FightRecord lastFight;   // 刚结束的一段（Boss 战打完时），面板留几秒“已结束”
    std::shared_ptr<const RunRecord> current;
    std::shared_ptr<const std::vector<RunRecord>> runs;
    settle::State settle;
    lineup::Roster shotRoster;
    std::vector<Row> party;
    std::vector<PopupEntry> popups;
    ui::Status status;
    ui::LockedPoise lockedPoise;
    std::array<ui::LockedPoise,3> bossPoise{};
    std::vector<ui::NetTag> netTags;   // 联机延迟：游戏左侧在显示、认得出是谁的队友面板
    ui::HudState::Pause pause;         // 全队暂停：F7「对局」页和暂停横幅
    ui::HudState::Pause shrink;        // 暂停缩圈：F7「对局」页第二行和缩圈横幅
    ui::HudState::Speed speed;         // 缩圈速度：F7「对局」页第三行和上方的小提示
};
extern wchar_t gDir[MAX_PATH]; // own DLL directory, never the process working directory
extern bool gSelfTest;
void Log(const char* format, ...) noexcept; // bounded enqueue; worker owns the file handle
bool TryView(std::shared_ptr<const View>& out) noexcept;
void SettingsChanged(const ui::Settings& settings) noexcept;
void DiscardFight() noexcept;
// F7「对局」页按了暂停／继续：工作线程下一拍切换并告诉队友
void PauseRequested() noexcept;
// F7「对局」页按了暂停缩圈／继续：工作线程下一拍切换并告诉队友；房主那台替无缝联机按 F4
void ShrinkPauseRequested() noexcept;
// F7「对局」页调了缩圈速度（DmShrinkSpeed.h 的档位）：工作线程下一拍改并告诉队友
void ShrinkSpeedRequested(int value) noexcept;
// 别的 DLL 要全队暂停（DmPause.h ExternalToggle）：工作线程下一拍处理。返回 0 收下，-1 这里停不了
int TeamPauseRequest(int want, int quiet) noexcept;
// 全队暂停现在的样子（DmPause.h PublicState），工作线程每拍更新
int TeamPauseState() noexcept;
U64 InvasionPause() noexcept;
bool SendKudos(U64 to) noexcept;
bool SettleKudos(settle_abi::KudosV1* out) noexcept;
bool ReceiveKudos(U64 sender, U64 peerNonce, const kudos::Message& msg) noexcept;
bool SettleRun(settle_abi::RunV1* out) noexcept;
bool SettleLineup(settle_abi::LineupV1* out) noexcept;
// 结算页亮出的 MVP（settle_abi.h ShownFn）：工作线程下一拍写进这局战绩
bool SettleShown(std::uint32_t seq, U64 mvp) noexcept;
std::uint32_t SettleTest() noexcept;
bool ReceiveLineup(const lineup::Message& msg, const lineup::Room& room, U64 now) noexcept;
int SettleTable(int op) noexcept;
void SettleOwner(int on) noexcept;
// 别的 DLL 的局内面板开着 统计面板先让开，跳字照常
void YieldPanel(int on) noexcept;
int HoldLockDowned() noexcept;   // 长按优先锁定倒地队友：1 开，0 关
bool PanelYielded() noexcept;
// 一局结束、战绩写盘以后（给玩家自制的结算动画用，导出 DamageMeterSettledRunV1）：
// 返回本次游戏里已写盘的局数；path 收到最新那局 Records\run-*.json 的完整路径（capacity 按 wchar_t 计，放不下给空串），
// outcome 收到 RunOutcome（0 没分出胜负 1 胜利 2 失败 3 中途离开）
unsigned SettledRun(wchar_t* path, unsigned capacity, int* outcome) noexcept;
// F7「手柄」页改了扳机设置：工作线程攒 0.4 秒再写进表情轮盘的 EmoteWheel.ini
void PadChanged(const pad::TriggerConfig& config) noexcept;
// F7「按键」页改了键：工作线程马上写进各 MOD 自己的 ini（DmHotkeysIo.h），它们一秒内自己重读
void KeysChanged(const int* binds, int count, const hotkeys::State& keys) noexcept;
void StartOverlay(HMODULE module, const ui::Settings& settings);
// 覆盖层 10 秒窗口：画了几帧、同一 Present 重复跳过、提交环忙跳过；Present 线程上本插件花的时间（含界面）、其中界面构建（NewFrame→Render）、单帧最长；字形图集更新次数
struct OverlayStats { U64 draws = 0, repeats = 0, busy = 0, cpuMicros = 0, uiMicros = 0, uiMaxMicros = 0, textureUploads = 0, textureStock = 0, textureWaitMicros = 0, bakedFonts = 0; };
void TakeOverlayStats(OverlayStats& out) noexcept;
void OverlayTick() noexcept; // worker-side hook-chain maintenance, never a Present-time scan
void InitializeLogging(const std::wstring& directory);
void FlushLogging(bool force = false) noexcept;
void CloseLogging() noexcept;
DWORD WINAPI Worker(void* module);
extern std::atomic_bool stopping;
void PublishOfflineView(const std::shared_ptr<const View>& view);
}
