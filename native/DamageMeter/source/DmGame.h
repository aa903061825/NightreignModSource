#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include "DmCore.h"
#include "DmUi.h"

namespace dm::nllord { struct Frame; struct Body; }
namespace dm::game {
enum class Owner : std::uint8_t { Unknown, Local, Foreign };
// Synced：别人那台算好、网络同步过来的异常积累／触发（0x42DB80 收包，见 DmGame.cpp kResistSyncRva）。只用来抵掉轮询看到的同一变化，不记数
enum class EventKind : std::uint8_t { Owned, Incoming, Unattributed, Synced };
struct StatusHit {
    std::uint32_t buildup = 0, procs = 0;
    float fraction = 0;
    bool valid = false;
};
struct Event {
    U64 sequence = 0, at = 0, world = 0, target = 0, targetActor = 0;
    U64 local = 0, localHandle = 0;
    std::uint32_t amount = 0, beforeHp = 0, afterHp = 0;
    std::array<std::uint32_t,5> types{}; // physical, magic, fire, lightning, holy; unclassified stays outside
    std::array<StatusHit,kAilments> status{};
    std::array<std::uint32_t,kAilments> ailmentDamage{};   // amount 里由异常状态结算的部分（出血、冻伤爆发，中毒、腐败每跳…），只用于跳字
    std::uint32_t poise = 0;   // 这一下实际削掉的韧性（只有 Owned）
    EventKind kind = EventKind::Unattributed;
    bool kill = false, summon = false, dot = false, direct = false, secondary = false;
    bool broke = false;        // 这一下让敌人进入破韧状态
    std::uint32_t critShare = 0;      // amount 里致命一击附带的最大生命值伤害，只用于跳字
    std::uint8_t skill = SkillNone;   // 技艺伤害（重演的重放、破标）：跳字单独一条带名字，不算命中次数
    detail::Source source = detail::Other;      // 普攻、战技、技艺……（只有本机的直接命中，见 DmDetail.h）
    std::uint32_t attack = 0, weapon = 0;       // AtkParam 编号、这一下算在哪把武器上；读不到 0
};
enum class Place : std::uint8_t { Unknown, Roundtable, Field };
// family = [GameDataMan]+0x164（0x1FE1D0 读的也是它），raw = [base+0x3C123F8]+0x2C（最高字节 = 区域号）。
// 0 / 0xFFFFFFFF 表示读不到或加载中。单看 family 会漏掉出发，所以优先用 raw。
inline Place ClassifyMap(std::uint32_t family,std::uint32_t raw) noexcept {
    constexpr std::uint32_t Roundtable = 0x0A000000u;
    if (raw && raw != UINT32_MAX) return (raw >> 24) == (Roundtable >> 24) ? Place::Roundtable : Place::Field;
    if (family && family != UINT32_MAX) return family == Roundtable ? Place::Roundtable : Place::Field;
    return Place::Unknown;
}
struct State {
    U64 world = 0, local = 0, localHandle = 0, bodyHandle = 0;
    std::uint32_t mapFamily = UINT32_MAX, mapRaw = UINT32_MAX, bossMaximum = 0;
    Place place = Place::Unknown;
    int hero = -1;
    int downState = -1;   // 本机 PlayerIns+0x710：0 正常、1 倒地、2 被救起；读不到 -1（0x14066F3B0）
    bool valid = false, boss = false, flagsValid = false, victory = false, defeat = false, shot = false;
    unsigned ringDay = 0;   // 1 or 2 only during the active play-area clock
    bool nightlordPhase = false; // 7510 入场或 7511 开战，地图暂不可读时认夜王血条
    ui::LockedPoise lockedPoise;
    std::array<ui::LockedPoise,3> bossPoise{};   // 每条 Boss 血条的韧性（韧性条设置为 Boss 常显时）
    std::array<std::array<char,wire::NameBytes>,3> bossNames{};   // 每条活着的 Boss 血条上的名字（UTF-8，读不到为空）
    std::uint32_t bossLane = 0;   // 活着的 Boss 血条名字 ID 取最小的（读不到 ID 时 1）；没有血条 0
    std::array<std::uint32_t,3> bossIds{};   // 每条活着的血条的名字 ID（同上，读不到 1）
    bool bossKnown = false;       // 这次读到了 Boss 血条界面（菜单、加载时读不到，不能当“血条没了”）
    std::array<U64,3> bossBodies{};   // 每条活着的 Boss 血条当前取韧性的那个身体（ChrIns），读不到 0
    std::array<U64,48> bossHandles{}; std::size_t bossHandleCount = 0;   // 活着的 Boss 血条底下所有身体的句柄（同组的部位、分身都算）
    std::uint32_t aggroMs = 0;    // 这次 Poll 记给本机的“被 Boss 当首要目标”毫秒（只在采样那拍非 0，调用方加一次）
    // 游戏左侧的队友面板：7 个数据槽，rank = 在屏幕上排第几（在用的槽按顺序依次排）；HUD 最近 200ms 没更新时 panelsValid=false
    struct TeamPanel { U64 handle = 0; int rank = -1; bool shown = false; };
    std::array<TeamPanel,7> panels{};
    bool panelsValid = false;
};
// ResistModule 里一种异常在一次命中前后的值：+0x10 剩余、+0x2C 阈值、+0x64 触发次数、+0xB8 触发标志位。
// 游戏积满时（0x42CD70）：标志位置 1、触发次数 +1 但最多记到 5、按次数重算阈值（一般变大）、剩余值重置为新阈值。
// 所以触发的那一下阈值会变，触发 5 次以后次数也不再变，两者都不能单独当依据。
struct ResistSide { std::int32_t remaining = 0, maximum = 0; std::uint32_t procs = 0; bool flag = false; };
struct ResistDelta { std::uint32_t buildup = 0, procs = 0; };
inline ResistDelta ResistChange(const ResistSide& before,const ResistSide& after) noexcept {
    ResistDelta out;
    if (before.maximum <= 0 || after.maximum <= 0 || before.remaining < 0 || after.remaining < 0 ||
        before.remaining > before.maximum || after.remaining > after.maximum || after.procs < before.procs || after.procs - before.procs > 16) return out;
    std::uint32_t procs = after.procs - before.procs;
    // 剩余值回到满（之前不满）只可能是这一下积满了；本帧第一次触发还会新置标志位。
    // 阈值变了、次数没变、标志位没新置：是别的效果改了阈值（免疫、抗性变化），不算触发
    // （旧规则把它当触发，积累记成之前的剩余值，一下几十万，还有误触发）。
    const bool reset = after.remaining == after.maximum && after.maximum == before.maximum && before.remaining < before.maximum;
    if (!procs && (reset || (after.flag && !before.flag))) procs = 1;
    if (procs) {
        out.procs = procs;
        out.buildup = static_cast<std::uint32_t>(before.remaining) + (procs - 1) * static_cast<std::uint32_t>(before.maximum);
    } else if (after.maximum == before.maximum && after.remaining < before.remaining) {
        out.buildup = static_cast<std::uint32_t>(before.remaining - after.remaining);
    }
    return out;
}
// 工作线程每 20ms 轮询一次时用：间隔里有自然衰减（剩余值慢慢回满），不能把“回到满”当触发。
// 触发 = 次数变多、标志位新置，或剩余值一下子涨回去三成以上（次数到 5 以后只剩这一条依据）。
inline ResistDelta PolledResistChange(const ResistSide& before,const ResistSide& after) noexcept {
    ResistDelta out;
    if (before.maximum <= 0 || after.maximum <= 0 || before.remaining < 0 || after.remaining < 0 ||
        before.remaining > before.maximum || after.remaining > after.maximum || after.procs < before.procs || after.procs - before.procs > 16) return out;
    std::uint32_t procs = after.procs - before.procs;
    const std::int64_t jump = std::int64_t(after.remaining) - before.remaining;
    // 剩余值猛涨只在阈值没变时算（阈值被改时剩余值跟着重置，不是触发）
    if (!procs && ((after.flag && !before.flag) || (after.maximum == before.maximum && jump * 10 >= std::int64_t(after.maximum) * 3))) procs = 1;
    if (procs) {
        out.procs = procs;
        out.buildup = static_cast<std::uint32_t>(before.remaining) + (procs - 1) * static_cast<std::uint32_t>(before.maximum);
    } else if (after.maximum == before.maximum && after.remaining < before.remaining) {
        out.buildup = static_cast<std::uint32_t>(before.remaining - after.remaining);
    }
    return out;
}
// 轮询看到的一次异常变化（法术、弹体的积累不在 0x437010 里写，只能这样看到）。ailment = DmCore 顺序
struct ResistObservation {
    U64 at = 0, target = 0, targetActor = 0;
    int ailment = 0;
    std::uint32_t buildup = 0, procs = 0;
    float fraction = 0;
};
// HookRestage：女爵重演的重放扣血 0x430F50（DmRestage.h）
enum HookKind : unsigned { HookApply, HookDirect, HookPeriodic, HookRestage, HookKinds };
struct Statistics {
    U64 captured = 0, dropped = 0, invalid = 0, overlap = 0, polls = 0, hooks = 0;
    U64 recovered = 0, quiet = 0, hookTicks = 0, hookMaxTicks = 0;   // 累计；hookTicks 是 QPC 计数，只含本插件自己的前后处理
    U64 unusable = 0, foreign = 0;   // 读不到受击者/归属而跳过的次数；掉了血但不是本机打的（队友的伤害由队友自己上报）
    std::array<U64,HookKinds> calls{}, overlapBy{};
    std::array<U64,HookKinds> ticksBy{};   // 各钩子在游戏线程上花的 QPC 计数（累计）
    U64 periodicWalks = 0, periodicSilentLoss = 0;   // 周期结算掉了血才走效果链表的次数；走完一个扣血效果都没有的次数
    // 持续伤害按施放者（累计，只算敌人）：只有本机／只有队友／只有认不出的跳数和掉血；几家混着的跳数和分给三家的掉血；
    // 链表没走完（整跳算说不清）的跳数和掉血
    U64 dotLocalTicks = 0, dotLocalAmount = 0, dotForeignTicks = 0, dotForeignAmount = 0, dotUnknownTicks = 0, dotUnknownAmount = 0;
    U64 dotMixedTicks = 0, dotMixedLocal = 0, dotMixedForeign = 0, dotMixedUnknown = 0, dotIncompleteTicks = 0, dotIncompleteAmount = 0;
    // 重演：挂上时认出的施放者（本机／队友／认不出）；重放记给本机的段数、其中本机没掉血按重放量记的段数、记给本机的总量
    U64 restageArmsLocal = 0, restageArmsForeign = 0, restageArmsUnknown = 0, restageLocal = 0, restageEstimated = 0, restageAmount = 0;
    U64 markBreaks = 0;   // 铁之眼标记被打破（0x487C80 里标记血量归零）的次数
    // 破标：挂标请求里认出的挂标人（本机／别人）；破标伤害记给本机的段数、其中本机没掉血按破标伤害记的段数、总量
    U64 markPlacesLocal = 0, markPlacesOther = 0, markLocal = 0, markEstimated = 0, markAmount = 0;
    U64 resistSynced = 0;   // 收到别人同步来的异常积累／触发包（受击者是敌人、读得到）的次数
    bool restageHooks = false, markHook = false, markPlaceHook = false, resistSyncHook = false;
    bool collectionDisabled = false;
};
// SpEffectParam.stateInfo（行 +0x156，u16，NR paramdef）→ DmCore 异常下标；不是异常的返回 kAilments
inline int AilmentOfState(std::uint16_t state) noexcept {
    switch (state) {
    case 6: return 0;                       // Blood Loss
    case 260: return 1;                     // Frostbite
    case 2: return 2;                       // Poison
    case 5: return 3;                       // Scarlet Rot
    case 436: return 4;                     // Sleep
    case 437: return 5;                     // Madness
    case 116: case 117: case 136: return 6; // Death Blight
    default: return kAilments;
    }
}
// 先看 stateInfo；本 MOD 自己加的异常结算行 stateInfo 是 0，按 ID 认（EldenNR-AilmentLifecycle 的叠层爆发、ERR 咒死）
inline int AilmentOfEffect(std::int32_t id,std::uint16_t state) noexcept {
    const int byState = AilmentOfState(state);
    if (byState < kAilments) return byState;
    switch (id) {
    case 9909431: case 9915946: case 9915948: return 2;   // 叠层中毒、毒爆
    case 9909441: case 9915947: return 3;                 // 叠层腐败、腐败爆发
    case 9909405: case 9909412: return 6;                 // 咒死首发、叠层
    default: return kAilments;
    }
}
// 一跳持续伤害里异常结算的部分：按预计扣血比例分，只有一种来源时整跳都给它
inline void SplitAilments(const std::array<float,kAilments+1>& weights,std::uint32_t amount,std::array<std::uint32_t,kAilments>& out) noexcept {
    out = {};
    double total = 0; for (const float w : weights) total += w;
    if (!amount || !(total > 0)) return;
    std::uint32_t used = 0;
    for (std::size_t i = 0; i < kAilments; ++i) {
        if (!(weights[i] > 0)) continue;
        const auto part = weights[i] >= total ? amount : static_cast<std::uint32_t>(std::min<double>(amount,std::floor(double(amount) * weights[i] / total + 0.5)));
        out[i] = std::min(part,amount - used); used += out[i];
    }
}
// 一跳持续伤害按施放者分：以前一跳里只要不止一个人的效果，
// 整跳都算「没分到人」——联机时几个人的灼烧、中毒叠在 Boss 身上，本机那份也跟着丢了。现在按各自的预计扣血分：
// 本机（含召唤物）那份记本机，队友那份由队友自己的插件记，认不出施放者的那份照旧算「没分到人」（异常的部分再按谁触发的认领）。
struct DotShares {
    std::array<float,kAilments+1> all{}, local{}, unknown{};   // 每种异常（最后一格 = 不是异常）的预计扣血
    float foreign = 0;
    std::uint16_t localN = 0, foreignN = 0, unknownN = 0;      // 各家的扣血效果个数（预计扣血都是 0 时按个数分）
    bool complete = false;   // 效果链表完整走完、每个扣血效果的施放者都读到了；没走完整跳算说不清
};
struct DotSplit { std::uint32_t local = 0, unknown = 0; };   // 其余的是队友的
inline double DotTotal(const std::array<float,kAilments+1>& w) noexcept { double t = 0; for (const float x : w) if (x > 0 && std::isfinite(x)) t += x; return t; }
inline DotSplit SplitDot(const DotShares& s,std::uint32_t amount) noexcept {
    DotSplit out;
    if (!amount) return out;
    if (!s.complete) { out.unknown = amount; return out; }
    double l = DotTotal(s.local), u = DotTotal(s.unknown), f = s.foreign > 0 && std::isfinite(s.foreign) ? double(s.foreign) : 0.0;
    if (!(l + u + f > 0)) { l = s.localN; u = s.unknownN; f = s.foreignN; }
    const double t = l + u + f;
    if (!(t > 0)) { out.unknown = amount; return out; }
    out.local = static_cast<std::uint32_t>(std::min<double>(amount,std::floor(double(amount) * l / t + 0.5)));
    out.unknown = f > 0 ? static_cast<std::uint32_t>(std::min<double>(amount - out.local,std::floor(double(amount) * u / t + 0.5))) : amount - out.local;
    return out;
}
// 认不出施放者的扣血效果（诊断，工作线程每 10 秒取一次写 DOT_UNOWNED）：效果 ID（-1 = 读不到）、最近一次的施放者句柄、跳数、预计扣血合计
struct DotUnowned { std::int32_t effect = 0; U64 caster = 0; U64 ticks = 0; double expected = 0; };
void TakeDotUnowned(std::vector<DotUnowned>& out) noexcept;
bool Install(U64 imageBase) noexcept;
bool ImageAccepted() noexcept;
// 缩圈速度：游戏版本对得上、能改场地时钟的速度（只核对一次）；这一拍的时钟对象（没开图 = 0）和它的状态（日志用）
bool ClockReady() noexcept;
U64 ClockObject() noexcept;
struct ClockProbe { U64 object = 0; unsigned ms = 0; float rate = 0, base = 0; unsigned stop = 0; std::uint32_t seconds = 0; bool valid = false; };
ClockProbe ProbeClock() noexcept;
bool Ready() noexcept;
void Poll(State& state, int poiseBars) noexcept; // worker only, 20 Hz maximum; poiseBars = Settings::poiseBars
void TraceFlags(bool reset) noexcept; // worker only, 1 Hz while in a run; read-only flag trace (FLAG_* log lines)
// 夜王入场记录用（DmNightlordEntry.h）：直接读第 7 组和第 9 组（加载中 Poll 读不到角色时也照读），只读。工作线程
struct EntryFlags { bool valid = false, has9 = false; std::uint32_t day = 0, extra = 0; U64 hudAge = ~0ULL; };
void ReadEntryFlags(EntryFlags& out) noexcept;
int EntryLordControl(const nllord::Body& b,U64& controlInvocations) noexcept;
void ReadEntryLords(nllord::Frame& out,U64 me) noexcept; // worker only, inside NL_BEGIN, <= 1 Hz
bool Pop(Event& event) noexcept;
// 本机打中的敌人登记进轮询表（工作线程）；PollResist 每拍读一次它们的异常值，变化写进 out
void WatchTarget(U64 actor,U64 handle,U64 now) noexcept;
void PollResist(U64 now,std::vector<ResistObservation>& out) noexcept;
int Hero(U64 actor) noexcept;
// Boss 血条名字 ID → 名字（队友那边亮的血条，本机没亮时用）；工作线程
bool BossNameOf(std::uint32_t lane,std::array<char,wire::NameBytes>& out) noexcept;
// 结算数据（CS::ResultGameData = [GameDataMan]+0x40，结算画面读的就是它；只读，不调游戏函数）。
// 游戏只存 3 个玩家槽；本机的装备走 PlayerGameData 实时读，本机路线是轨迹 0（总是本机），都不受人数限制。
struct NativeSlot { std::int32_t playerId = -1; char name[wire::NameBytes]{}; std::size_t nameUnits = 0; Loadout loadout; };
struct ResultCapture {
    U64 key = 0;                        // 轨迹对象 + 表头；变了就是另一局的数据
    std::vector<RoutePoint> route;      // 本机路线，完整（游戏最多 5399 点）
    Loadout self;                       // 本机：装备实时读，饰品/数值取结算槽位
    std::vector<PhaseSpan> phases;
    std::vector<LogEvent> events;
    MapContext map;
    std::array<NativeSlot,3> slots{};   // 结算槽位（含本机），只用来补没发消息来的队友
    int localSlot = -1;
    bool selfValid = false;
    int downs = 0, lastDownState = -1;  // 本局倒地次数：倒地状态 0→1 记一次
    bool downsValid = false;
    bool eventsRead = false;            // 读到过结算日志（events 为空也是真的没有）
    std::string tree;                                   // 本机英雄的天赋树（Abyss EldenNR_TreeRecordV1），完整读取时更新，读坏了留着上次的
    PowerCapture powers;                                // 本次启动收到的列表与同局续记的前段
    std::vector<std::pair<U64,std::string>> relicsV2;   // 遗物大改后各人的遗物（Abyss EldenNR_RelicRecordV1；id 0 = 本机），完整读取时更新
    void Reset() { *this = ResultCapture{}; }
};
// 工作线程调用。full = 同时读队友槽位、事件、地图换算（结算前后读；平时每秒只增量读本机路线和装备）
void CaptureResult(ResultCapture& capture,bool full);
bool ReadPowers(ResultCapture& capture) noexcept;
// 这局的模式和难度（永夜模块 EldenNR_RunModeV1，RunRecord::mode 的格式）；没有永夜模块或旧版 = 0
std::uint32_t ReadRunMode() noexcept;
// 深渊的本局诅咒（永夜模块 EldenNR_RunCursesV1，JSON 对象）；不是深渊、没有永夜模块或旧版 = 空
std::string ReadRunCurses();
Statistics Stats() noexcept;
// Boss 仇恨采样（工作线程）：各结果的次数，取完清零。PERF 窗口写进 TEAM 日志
struct AggroStats { U64 samples = 0, mine = 0, teammate = 0, other = 0, positional = 0, none = 0, noChain = 0, changed = 0; };
AggroStats TakeAggroStats() noexcept;
// Pure contract gate used by the real DLL offline test before MinHook is reached.
bool WouldInstall(U64 imageBase) noexcept;
}
