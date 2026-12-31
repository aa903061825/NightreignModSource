// 伤害统计界面：游戏原生菜单贴图 + 思源宋体（伤害数字用 Cinzel），自己排版、自己画；ImGui 只负责字体和绘制。游戏覆盖层与预览程序共用。
#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>
#include "imgui.h"
#include "DmI18n.h"
#include "DmCore.h"
#include "DmNetLink.h"
#include "DmPadConfig.h"
#include "DmHotkeys.h"

#include "DmShrinkSpeed.h"

namespace dm::ui {
struct UiInput {
    ImVec2 mouse{-1, -1};
    bool mouseValid = false, mousePressed = false, mouseDown = false;
    float wheel = 0;
    bool up = false, down = false, left = false, right = false, confirm = false, back = false;
    bool prevPage = false, nextPage = false;   // Q / E
    int key = 0;                               // 「按键」页等按键时：这一帧新按下的键（虚拟键码，hotkeys::Capturable 那些和 F7）
    float dt = 1.0f / 60.0f;
};
// 设置：存在 DamageMeter.ini，游戏里 F7 改。数值是选项序号。
struct Settings {
    int live = 0;          // 实时面板：0 战斗中显示，1 一直显示，2 关闭
    int position = 0;      // 0 右上，1 右侧居中，2 左侧居中，3 自定义（设置打开时拖动面板）
    float panelX = -1, panelY = -1;   // 自定义位置：面板左上角占屏幕宽高的比例
    int size = 1;          // 0 小，1 标准，2 大
    int showDps = 1, showTaken = 0;
    int poiseBars = 2;     // 韧性条：0 关，1 只看锁定的敌人，2 Boss 一直显示（另加锁定的普通敌人）
    int poiseNumbers = 1;  // 韧性条下面写剩余／最大韧性
    int popups = 1;        // 伤害数字：普通伤害、技艺伤害
    int statusPopups = 1;  // 异常数字：异常积累、触发、持续伤害（前持续伤害归伤害数字）
    int popupSize = 1;     // 0 小，1 标准，2 大
    int popupMerge = 2;    // 伤害缓存：0 关，1 0.6 秒，2 1.2 秒，3 2 秒内连续打同一个敌人合成一个数字
    int settle = 0;        // 结算面板：0 一局结束时弹出，1 每场 Boss 战后也弹出，2 不自动弹出
    int settleStay = 1;    // 0 8 秒，1 12 秒，2 20 秒，3 不自动关
    int idle = 1;          // 打完判定：0 6 秒，1 10 秒，2 15 秒没动静
    int instantDodge = 0;  // 按下即翻滚（GameplayFixes 执行）：0 关（默认），1 开
    int holdLock = 0;      // 长按优先锁定倒地队友（Core 执行，问 EldenNR_HoldLockDownedV1）：0 关（默认），1 开
    int shrinkAllow = 0;   // 允许调整缩圈（暂停缩圈、缩圈速度）：0 关（默认），1 开。多人时只看房主的（DmPause.h RoomRule）
    int netStatus = 1;     // 联机延迟：在游戏左侧队友面板的名字旁边写延迟（丢包时也写丢包）
    // 画面特效（GameplayFixes 执行，只改本机画面，敌人的特效不动）。隐藏＝跳过创建，省性能；透明度＝照常创建、画淡，不省性能。
    int mateHide = 0;      // 精简队友特效：0 关（默认），1 少量，2 大量
    int selfHide = 0;      // 精简自己的特效（子弹、命中火花）：0 关（默认），1 少量，2 大量
    int mateFade = 0;      //  前的队友特效透明度（kFadePct 的序号）；只在读旧 ini 时用，换算进 fxMate
    int selfFade = 0;
    // 「按来源隐藏」的位（SourceId）；只在读旧 ini 时用，换算进 fxMate／fxSelf
    int mateSources = 0, selfSources = 0;
    enum SourceId { SrcPassive, SrcSpell, SrcArt, SrcSkill, SrcUlt, SrcItem, SrcFamily, kSourceCount };   // 潜在能力与其它、魔法与祷告、战技、技艺、绝招、投掷道具、复仇者家人
    static constexpr int kSourceMask = (1 << kSourceCount) - 1;
    static constexpr int kFadePct[5] = {0, 20, 40, 60, 80};
    // 按类别调整 每类特效队友、自己各一档 FxLevel。前 7 类和 SourceId 同序
    enum FxCat { FxPassive, FxSpell, FxArt, FxSkill, FxUlt, FxItem, FxFamily, FxNormal, FxBody, FxTrail, kFxCount };   // …、普通攻击、身上与武器、刀光
    enum FxLevel { FxShow, FxHalf, FxFaint, FxHide, kFxLevels };   // 显示、半透明、很淡、隐藏（不创建）
    static constexpr int kFxFadePct[kFxLevels] = {0, 50, 85, 100};   // 亮度约 100%、50%、15%
    std::uint8_t fxMate[kFxCount]{}, fxSelf[kFxCount]{};
    static constexpr int kIdleSeconds[3] = {6, 10, 15};
    static constexpr int kStaySeconds[4] = {8, 12, 20, 0};
    static constexpr int kMergeMs[4] = {0, 600, 1200, 2000};
};
// 一列档位写成一串数字（ini 的 FxTeam／FxSelf、日志），一类一位
inline void FxDigits(const std::uint8_t (&fx)[Settings::kFxCount], char (&out)[Settings::kFxCount + 1]) noexcept {
    for (int i = 0; i < Settings::kFxCount; ++i) out[i] = char('0' + std::min<int>(fx[i], Settings::kFxLevels - 1));
    out[Settings::kFxCount] = 0;
}
// 跳字（由 dm::PopupCache 的条目换算成屏幕坐标）。age = 距最后一次刷新多久（秒，管淡出），born = 距第一次出现多久（秒，管淡入、弹、飘）。
// from / gap：合并时屏幕上的旧数值、距上一下多久（秒，0 = 没合并过），用来滚数字和轻鼓一下。
// ailment < 0：伤害数字，hits = 缓存里合了几下。ailment ≥ 0：异常积累百分比 build；proc = 积满触发，amount = 触发伤害（0 = 不知道）；
// dot = 异常伤害数字（amount 累计，hits = 跳了几下）。skill > 0：技艺伤害（dm::Skill：重演、破标、致命），数字下面写名字，amount 累计。
struct PopupView { std::uint64_t id = 0; float x = 0, y = 0, age = 0; std::uint64_t amount = 0; bool kill = false, summon = false; int ailment = -1; float build = 0; bool proc = false, dot = false; std::uint32_t hits = 1; float born = 0; std::uint64_t from = 0; float gap = 0; int skill = 0; };
struct Status {
    bool installed = true;          // 采集钩子装上了（游戏版本对得上）
    const char* problem = "";       // 装不上时给玩家看的一句话
    int party = 1, synced = 0;      // 队伍人数、已收到数据的队友数
};
struct LockedPoise {
    bool valid = false;
    float remaining = 0, maximum = 0;
    std::uint64_t handle = 0;   // 锁定目标的句柄（找它头顶血条用）
    int bossSlot = -1;          // 锁定的是 Boss 血条上的敌人（含多部位）时，是第几条 Boss 血条（0 最下面）
    float breakLeft = 0, breakTotal = 0;   // 破韧破免窗口：剩余秒数、这一次的总秒数；没开都是 0
    bool Valid() const noexcept {
        return valid && std::isfinite(remaining) && std::isfinite(maximum)
            && maximum > 0 && remaining >= 0 && remaining <= maximum;
    }
};
// 破韧破免窗口：GameplayFixes 在敌人身上挂 SpEffect 9797000（第 1 次破韧）、9797002–9797016（第 2–16 次），剩多久窗口就剩多久。
// 这一行本来就同步给队友，所以每台电脑各读各的，不加联机消息。
inline bool IsBreakEffect(int id) noexcept { return id == 9797000 || (id >= 9797002 && id <= 9797016); }
// 韧性条贴在游戏自己的血条下面。坐标取自 menu/01_000_fe.gfx 的原生布局（1920×1080 画布，等比缩放后居中）：
// - Boss：BossList 在 (947, 894)，第 i 条（0 最下面）在其下 -35 - 90i 处；血条左端 -486、宽 1000、上沿 -4、高 12。
// - 普通敌人：EnemyTag 坐标是游戏每帧写的头顶血条锚点；血条左端 -94、宽 206、上沿 -4、高 12。
struct PoiseAnchor {
    bool valid = false, boss = false;
    float x = 0, y = 0, w = 0;   // 屏幕像素：血条左端、血条下沿、血条宽
    float scale = 1;             // 原生界面缩放
};
inline void NativeCanvas(ImVec2 display, float& s, float& ox, float& oy) {
    s = std::min(display.x / 1920.0f, display.y / 1080.0f);
    ox = (display.x - 1920.0f * s) * 0.5f; oy = (display.y - 1080.0f * s) * 0.5f;
}
inline PoiseAnchor BossBarAnchor(ImVec2 display, int slot) {
    PoiseAnchor a; float s, ox, oy; NativeCanvas(display, s, ox, oy);
    if (slot < 0 || slot > 2 || s <= 0) return a;
    a.valid = a.boss = true; a.scale = s;
    a.x = ox + (947.0f - 486.0f) * s; a.w = 1000.0f * s;
    a.y = oy + (894.0f - 35.0f - 90.0f * float(slot) - 4.0f + 12.0f) * s;
    return a;
}
inline PoiseAnchor EnemyTagAnchor(ImVec2 display, float tagX, float tagY) {
    PoiseAnchor a; float s, ox, oy; NativeCanvas(display, s, ox, oy);
    if (s <= 0 || !std::isfinite(tagX) || !std::isfinite(tagY) || std::fabs(tagX) > 32768 || std::fabs(tagY) > 32768) return a;
    a.scale = s; a.x = ox + (tagX - 94.0f) * s; a.w = 206.0f * s; a.y = oy + (tagY + 8.0f) * s;
    // 敌人在画面外时游戏把锚点放到画布外，这时不画
    a.valid = a.x + a.w > ox && a.x < ox + 1920.0f * s && a.y > oy && a.y < oy + 1080.0f * s;
    return a;
}
// 联机延迟：贴在游戏左侧第 rank 个队友面板（从上往下数）的名字那一行
struct NetTag { std::uint64_t id = 0; int rank = 0; char name[wire::NameBytes]{}; link::Reading link; };
struct HudState {
    const FightRecord* live = nullptr;          // 这一段（上一场 Boss 战之后）各场相加，含正在打的；没有时 nullptr
    const std::vector<RunRecord>* runs = nullptr;        // 打完的局，最新在后
    const RunRecord* current = nullptr;         // 进行中的这一局（还没打过就 nullptr）
    std::vector<Row> party;                     // 当前队伍（没在打时“一直显示”用）
    std::vector<PopupView> popups;              // 已换算成屏幕坐标的伤害数字
    Status status;
    LockedPoise lockedPoise;          // 工作线程读取，未锁定／读数失效时 valid=false
    std::array<LockedPoise,3> bossPoise{};   // 每条 Boss 血条的敌人韧性（bossSlot = 第几条），设置为 Boss 常显时工作线程读
    // 本帧要画的韧性条：0..2 = 第几条 Boss 血条，3 = 锁定的普通敌人头顶血条。覆盖层／预览每帧填
    struct PoiseBar { bool valid = false; float remaining = 0, maximum = 0; std::uint64_t key = 0; PoiseAnchor anchor; float breakLeft = 0, breakTotal = 0; };   // break…：破韧破免窗口，没开都是 0
    std::array<PoiseBar,4> poiseBars{};
    bool liveIdle = false;                      // live 这一段里此刻没在打（时长停走，显示变暗）
    bool yield = false;                         // 别的 DLL 的局内面板开着（DamageMeterYield）：统计面板不画
    std::vector<NetTag> netTags;                // 此刻游戏左侧显示着面板、也认得出是谁的队友
    float hudScale = 1;                         // 预览用：录像里游戏 HUD 被放大时对齐（游戏里恒为 1）
    // 全队暂停 工作线程每次发布时填
    struct Pause {
        int available = 0;          // 0 = 不能用（GameplayFixes 没有暂停），1 = 能用，2 = 现在用不了（不在出征中、加载中）
        bool paused = false;        // 全队暂停中（本机在出征里才算）
        bool mine = false;          // 是本机按的
        int frozen = -1;            // GameplayFixes 上一帧的结果（GetWorldPause）：1 = 停住了，2 = 游戏自己的暂停
        float heldSeconds = 0;      // 这次暂停已经停了多久
        char by[wire::NameBytes]{}; // 谁按的（读不到名字为空；暂停缩圈继续后是按继续的人）
        int reason = 0;             // pause::Reason：0 有人按的，1 暂停的人离队自动继续，2 本机回圆桌
        int role = -1;              // 暂停缩圈：房主或单人 1，队员 0，未知 -1
        bool applied = false;       // 暂停缩圈：时钟确认的状态；paused 是菜单可撤销的请求
        bool quiet = false;         // 全队暂停：别的 DLL 替本机按的、它自己的界面写着暂停 ，本机不显示横幅
        // 下面三项只在 shrink 里用（缩圈的房间规则，暂停缩圈和缩圈速度共用）；不允许时两行的 available = 3
        int rule = -1;              // 允许 1／禁止 0（-1 工作线程还没填）
        bool ruled = false;         // 规则是房主的（本机是队员）：「允许调整缩圈」那行只显示
        bool ruleHidden = false;    // 联机出征途中锁定：隐藏「允许调整缩圈」这一行（回圆桌再显示）
    } pause;
    // 缩圈速度 available 同上，0 = 游戏版本对不上，3 = 房间不允许
    struct Speed {
        int available = 0;
        int value = 0;              // DmShrinkSpeed.h 的档位，0 = 原速
        bool mine = false;          // 是本机调的
        int reason = 0;             // pause::Reason
        char by[wire::NameBytes]{};
    } speed;
    Pause shrink;                   // 暂停缩圈 ，字段同上；available 0 = 没有无缝联机，3 = 房间不允许
};
// F7 设置的页：0 画面特效，1 伤害统计，2 按键，3 手柄，4 战斗，5 对局（暂停时按 F7 直接到对局页）
constexpr int kTabs = 6, kPadTab = 3, kFightTab = 4, kGameTab = 5;
// 暂停缩圈的提示：刚停时大横幅停几秒再收成小提示；继续时「缩圈已恢复」停几秒
constexpr float kShrinkBannerSeconds = 4.0f, kShrinkNoteSeconds = 3.0f;
struct UiAssets { ImTextureID atlas{}; ImFont* body = nullptr; ImFont* bold = nullptr; ImFont* number = nullptr; };

class Hud {
public:
    Settings settings;
    // 「按键」页（快捷键整理）：各 MOD 现在的全局键。宿主打开设置时读、设置开着时各 ini 变了就重读（等按键时不读）；
    // 这里改了的行宿主用 TakeKeyWrites 取走，写回各自的 ini
    hotkeys::State keys;
    bool Capturing() const { return settingsOpen_ && capture_ >= 0; }   // 正在等按键：宿主把 F7 也放进 UiInput::key，不关设置
    int TakeKeyWrites(int out[hotkeys::kBinds]) {
        const int n = keyWriteCount_;
        for (int i = 0; i < n; ++i) out[i] = keyWrites_[i];
        keyWriteCount_ = 0; return n;
    }
    // 「手柄」页：扳机快速松开（存在表情轮盘的 EmoteWheel.ini；宿主在 F7 打开时读进来，改了交给工作线程写回）
    pad::TriggerConfig pad;
    // 按键：宿主只轮询 F7（起 F8/F9/F10/F12 去掉，功能都在设置里）
    void ToggleSettings();
    void ToggleHistory(const HudState& state);
    void SetSettleOwner(bool owned) noexcept;
    int Table(int op, std::uint32_t serial) noexcept;
    // 设置里点了「本局结算」：宿主下一帧照原 F9 的做法准备进行中的这一局，再调 ToggleHistory
    bool TakeHistoryRequest() { const bool r = historyRequest_; historyRequest_ = false; return r; }
    // 「对局」页按了暂停／继续：宿主交给工作线程（切换）
    bool TakePauseRequest() { const bool r = pauseRequest_; pauseRequest_ = false; return r; }
    // 「对局」页按了暂停缩圈／继续：宿主交给工作线程（切换）
    bool TakeShrinkRequest() { const bool r = shrinkRequest_; shrinkRequest_ = false; return r; }
    // 「对局」页调了缩圈速度：宿主交给工作线程；没调返回 speed::kNone
    int TakeSpeedRequest() { return dial_.Take(); }
    ImVec2 SpeedStopCenter(int value) const;   // 这一档在屏幕上的位置（预览截图模拟鼠标用）
    // 「战斗」页的左手防御 永夜的开关（EldenNR_DualGuardV1）。宿主设置开着时每帧问一次：
    // dualGuard -1 = 没有永夜（写不可用），0 关，1 开；点了宿主取 TakeDualRequest 交给永夜
    int TakeDualRequest() { const int r = dualRequest_; dualRequest_ = -1; return r; }
    int dualGuard = -1;
    bool dodgeReady = false;   // 按下即翻滚：GameplayFixes 装好了（没有就写不可用）；开关在 settings.instantDodge
    int SettingsTab() const { return tab_; }
    void Toast(const char* text);
    void Toast(const char* text, float seconds);
    void FightFinished(const FightRecord& record, const RunRecord* run, bool manualOnly = false);   // 每场 Boss 战后也弹时用
    void RunFinished(const RunRecord& run);     // 一局结束：按设置弹出本局结算
    void CloseAll();
    void ClearFight() { lastLive_ = {}; liveEndedAt_ = -100; lastLiveSerial_ = 0; }
    bool WantsInput() const { return settingsOpen_ || browse_; }
    bool SettingsOpen() const { return settingsOpen_; }
    bool Browsing() const { return browse_; }
    // 这一帧有没有东西要画（没有就不录制、不提交 GPU 命令）
    bool NeedsDraw(const HudState& state) const;
    bool TakeSettingsChanged() { const bool c = settingsChanged_; settingsChanged_ = false; return c; }
    bool TakePadChanged() { const bool c = padChanged_; padChanged_ = false; return c; }
    void Frame(ImDrawList* draw, ImVec2 display, const UiInput& in, const HudState& state, const UiAssets& assets);
    // 预览截图用：固定时钟
    void SetTime(float t) { time_ = t; }
    float Time() const { return time_; }

private:
    struct Box { float x = 0, y = 0, w = 0, h = 0; std::uint32_t tag = 0; bool Contains(ImVec2 p) const { return p.x >= x && p.x < x + w && p.y >= y && p.y < y + h; } };
    void DrawLive(const HudState& state);
    void DrawSettlement(const HudState& state);
    void DrawSettings(const HudState& state, const UiInput& in);
    void DrawPopups(const HudState& state);
    void DrawPoise(const HudState& state);
    void DrawToast();
    void DrawNetTags(const HudState& state);
    void HandleSettings(const UiInput& in);
    void HandleBrowse(const UiInput& in, const HudState& state);
    void ShowRun(std::uint32_t serial, int page, bool browse, bool resultAuto = false);
    void Change(int row, int delta);
    int Value(int row) const;
    std::string ValueText(int row) const;
    void SwitchTab(int tab);
    void DrawKeysPage(float x, float y, float w, float a);
    void DrawSources(float X, float W, float listY, float helpY, float a, float slide);
    void DrawSourcesCrumb(float X, float tabsY, float a);
    void HandleSources(const UiInput& in);
    void OpenSources(bool open);
    void SetFx(int row, int side, int level);
    void HandleKeys(const UiInput& in);
    void PressKey(int bind, int vk);
    void QueueKeyWrite(int bind);
    void DrawPauseBanner();
    void DrawShrinkBanner();
    void DrawSpeedNote();
    int SpeedValue() const { return dial_.Value(speed_.value); }
    int SpeedStopAt(float x) const;
    void SetSpeed(int value);
    float RowGrow(int row) const;
    void DrawSpeedDial(float x0, float x1, float y, float focus, float a);

    float time_ = 0;
    ImVec2 display_{};
    // 实时面板
    std::uint32_t lastLiveSerial_ = 0;
    FightRecord lastLive_{};            // 刚打完的一场，结束后再停留几秒
    float liveEndedAt_ = -100;
    // 结算
    bool settleShown_ = false, browse_ = false, settleOwned_ = false;
    bool resultAuto_ = false; // 只标记夜王或局末自动打开的表，普通 Boss 表不随 Owner 关闭
    std::uint32_t runSerial_ = 0;       // 看的是哪一局
    int page_ = 0;                      // 0 = 全局，k = 这局第 k 场 Boss 战
    float settleAt_ = -100, pageAt_ = -100; int pageDir_ = 1;
    std::vector<Box> arrowBoxes_, tabBoxes_;
    std::uint64_t summaryKey_ = ~0ULL; FightRecord summary_{};   // 全局页缓存（局号 + 场数）
    // 设置
    bool settingsOpen_ = false, settingsChanged_ = false, padChanged_ = false, historyRequest_ = false, pauseRequest_ = false, shrinkRequest_ = false;
    int dualRequest_ = -1;
    int tab_ = 0;                       // 0 画面特效，1 伤害统计，2 按键，3 手柄，4 战斗，5 对局
    int rowOf_[kTabs] = {};             // 每页选中的是第几个可选行
    HudState::Pause pause_{};           // 这一帧的暂停状态（Frame 开头从 HudState 抄）
    float pauseAt_ = -100;              // 横幅淡入：这次暂停在本机出现的时刻
    HudState::Pause shrink_{};          // 这一帧的暂停缩圈状态
    float shrinkAt_ = -100;             // 缩圈提示：这次暂停／继续在本机出现的时刻
    HudState::Speed speed_{};           // 这一帧的缩圈速度
    speed::Dial dial_;                  // 本机正在调的
    Box speedBox_{}; float speedX_ = 0, speedDx_ = 1;   // 刻度条：能点的范围、第一档的横坐标和档距（像素）
    int speedHover_ = -1;               // 鼠标指着第几档
    float speedKnob_ = -1, rowH_ = -1, speedAt_ = -100;
    bool speedNote_ = false;            // 刚回到原速：提示几秒（回圆桌时不提示）
    bool shrinkResumeNote_ = false;     // 刚继续：提示「缩圈已恢复」几秒（回圆桌时不提示）
    float settingsAt_ = -100, rowY_ = -1, valueAt_ = -100; int valueDir_ = 1;
    float tabAt_ = -100, tabX_ = -1, tabW_ = 0, panelH_ = -1; int tabDir_ = 1;
    // 「按键」页：等哪一行的按键（-1 没在等）；刚才那一下的结果（hotkeys::Verdict，-1 没有，100 恢复默认）停几秒；要写回的行
    int capture_ = -1; float captureAt_ = -100;
    int keyNote_ = -1, keyNoteOther_ = -1; float keyNoteAt_ = -100;
    int keyWrites_[hotkeys::kBinds]{}; int keyWriteCount_ = 0;
    // 画面特效 →「按类别调整」那一页：开着没有；光标在哪一行（0 全部，k 第 k 类）、哪一边（0 队友 1 自己）、哪一档；刚改的那一格（行*2+边）
    // srcColX_：光标框滑动中的横坐标；srcKnob_：每格的钮滑动中的横坐标（-1 = 下一帧直接放到位）
    bool sourcesOpen_ = false; int srcRow_ = 0, srcCol_ = 0, srcStop_ = 0, srcFlip_ = -1; float srcFlipAt_ = -100, srcColX_ = -1;
    float srcKnob_[2][Settings::kFxCount + 1]{};
    std::vector<Box> srcBoxes_; Box crumbBox_{};
    std::vector<Box> rowBoxes_, leftBoxes_, rightBoxes_, settingTabBoxes_;
    Box liveBox_{}, settingsBox_{};     // 拖动面板用（屏幕坐标）
    bool dragging_ = false; ImVec2 dragGrab_{};
    // 锁定目标韧性条：掉韧性时留一段淡色残影再缩（像原生血条的黄条），换目标就重来
    struct PoiseRail { std::uint64_t key = 0; PoiseAnchor at{}; float shown = -1, trail = 0, hitAt = -100, breakAt = -100, seenAt = -100, fadeIn = -100, value = 0, maximum = 0, violet = 0, span = 0; };   // violet 破韧破免窗口的雾的淡入淡出，span 它的剩余时间 0..1
    std::array<PoiseRail,4> rails_{};
    float poiseLast_ = 0;
    // 提示
    char toast_[1024]{}; float toastAt_ = -100, toastSeconds_ = 2.4f;
    // 联机延迟：每个队友一格，换人淡入、离开淡出（淡出时用最后一次读数）；变卡时亮一下
    struct NetRow { NetTag tag{}; float t = 0, pulse = 0; int tier = -1; bool here = false; };
    std::array<NetRow,link::PanelRows> netRows_{};
    float frameDt_ = 1.0f / 60.0f;
};
}
