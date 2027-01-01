// Authorized author D3D12 host, adapted to EldenNR phase 1. --params must name actual decrypted PARAM files.
#include <windows.h>
#include <d3d12.h>
#include <dxgi1_4.h>
#include <xinput.h>
#include <cstdio>
#include <cstdlib>
#include <algorithm>
#include <string>
#include <vector>
#include "overlay_core.h"
#include "pad_names.h"
#include "abyss_rank.h"
#include "param_patch.h"
#include "preview_party_sim.h"
#include "preview_lan_sim.h"
#include "preview_sound.h"
#include "abyss_lottery_sfx.h"
#include "preview_relic_sim.h"
#include "plan_code.h"
#include "name_text.h"
#include "record_names.h"
#include <imm.h>
#pragma comment(lib, "imm32.lib")
// exactly the 夜烬 of the top level (LevelFromEmbers counts level by level: 2^40 took ~1 ms a call, the 天赋树 page
// ~90 ms a frame in the preview)
static long long PreviewEmbers() { long long e = 0; for (int k = 0; k < yongye::kLevelMax; ++k) e += yongye::LevelCost(k); return e; }
// 方案 (--relic plan:...): three of 送葬者's plans (relics as targets, a tree spent greedily from a seed)
static yongye::Build PreviewTree(int h, int seed) {
    using namespace yongye;
    Build b{};
    for (int pass = 0; pass < 6; ++pass)
        for (int id = HeroFrom(h); id < HeroTo(h); ++id) {
            const Def& d = DefIn(h, b, id);
            if (IsInfo(id) || ChoiceIn(d) || (id * 7 + seed) % 4 == 0 || !Reachable(b, id) || b.v[id] >= MaxRank(d)) continue;
            Build t = b; ++t.v[id];
            if (BuildSpent(h, t) <= kLevelMax) b = t;
        }
    Prune(b);
    return b;
}
static std::vector<std::string> PreviewPlans() {
    using preview_relic::Make;
    std::vector<std::string> out;
    auto put = [](plan::Plan& p, int s, const relic_api::Rec& r, int i0, int i1, int i2) {
        p.relic[s].on = true; p.relic[s].rec = r; p.relic[s].rec.uid = 0; p.relic[s].rec.flags = 0;
        p.relic[s].imp[0] = uint8_t(i0); p.relic[s].imp[1] = uint8_t(i1); p.relic[s].imp[2] = uint8_t(i2);
    };
    {
        plan::Plan p; p.hero = 9; p.name = "流血速攻"; p.tree = true; p.build = PreviewTree(9, 1);
        put(p, 0, Make(6, "NF-outpost-growth", "NF-7006600", "NF-guard-heal"), 3, 3, 1);
        put(p, 1, Make(5, "NF-passive-hp", "NF-6610400", "NF-damage-reduction-all"), 2, 2, 2);
        put(p, 2, Make(6, "NF-6090000", "NF-ultimate-charge-rate", "NF-7330000"), 3, 2, 1);
        put(p, 3, Make(5, "NF-7012300", "NF-6001500", "NF-6610700"), 1, 3, 2);
        put(p, 4, Make(4, "NF-kill-heal-team", "NF-6611400", "NF-6610600"), 2, 1, 1);
        relic_api::Rec c = preview_relic::Core(0, 3);
        put(p, 6, c, 3, 2, 1);
        out.push_back(plan::Encode(p));
    }
    {
        plan::Plan p; p.hero = 9; p.name = "Tank 不倒翁"; p.tree = false;
        put(p, 0, Make(5, "NF-guard-heal", "NF-damage-reduction-all", "NF-knockback-defense"), 3, 3, 2);
        put(p, 1, Make(5, "NF-passive-hp", "NF-6610400", "NF-7001000"), 2, 2, 1);
        put(p, 2, Make(4, "NF-attack-negation", "NF-6003000", "NF-6610600"), 3, 1, 1);
        out.push_back(plan::Encode(p));
    }
    {
        plan::Plan p; p.hero = 9; p.name = "夜王速通 · 绝招流"; p.tree = true; p.build = PreviewTree(9, 3);
        out.push_back(plan::Encode(p));
    }
    {   // another hero's tree (天赋树 导入 turns the page to it)
        plan::Plan p; p.hero = 0; p.name = "测试天赋"; p.tree = true; p.build = PreviewTree(0, 4);
        out.push_back(plan::Encode(p));
    }
    return out;
}
#include <filesystem>
#include <fstream>
#include <sstream>
#include <cstring>

#pragma comment(lib, "d3d12.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "xinput.lib")


struct PreviewParamMemory {
    void* data=nullptr;size_t size=0;
    bool Load(const std::filesystem::path& file){
        std::ifstream in(file,std::ios::binary);if(!in)return false;
        std::vector<uint8_t> bytes((std::istreambuf_iterator<char>(in)),{});
        size=bytes.size();if(!size)return false;
        data=VirtualAlloc(nullptr,size,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
        if(!data)return false;memcpy(data,bytes.data(),size);return true;
    }
    std::span<uint8_t> Span(){return {static_cast<uint8_t*>(data),size};}
    ~PreviewParamMemory(){if(data)VirtualFree(data,0,MEM_RELEASE);}
};
static bool ParsePreviewLayers(const std::string& text,abyss::Layers& layers){
    if(text.find(',')==std::string::npos){char* end=nullptr;long n=strtol(text.c_str(),&end,10);if(!end||*end||n<-127||n>127)return false;for(size_t i=0;i<layers.size();++i)layers[i]=int8_t(std::clamp<long>(n,abyss::MinLayer(i),abyss::MaxLayer(i)));return true;}
    std::istringstream in(text);std::string part;size_t i=0;
    while(std::getline(in,part,',')){if(i>=layers.size())return false;char* end=nullptr;long n=strtol(part.c_str(),&end,10);if(!end||*end||n<abyss::MinLayer(i)||n>abyss::MaxLayer(i))return false;layers[i++]=int8_t(n);}
    return i==layers.size();
}

static constexpr int kFrames = 2;
static ID3D12Device* gDev;
static ID3D12CommandQueue* gQueue;
static IDXGISwapChain3* gSwap;
static ID3D12DescriptorHeap* gRtvHeap;
static ID3D12Resource* gBack[kFrames];
static D3D12_CPU_DESCRIPTOR_HANDLE gRtv[kFrames];
static ID3D12CommandAllocator* gAlloc[kFrames];
static ID3D12GraphicsCommandList* gCl;
static ID3D12Fence* gFence;
static UINT64 gFenceVal, gFrameFence[kFrames];
static HANDLE gEvent;
static UiInput gIn;
static bool gPerf = false;   //  --perf: BuildFrame ms per frame to stdout
static bool gMouseKnown; static bool gNoMouse = false; static float gSyMouse[3] = {-1, -1, -1};
static bool gRelicMode;   // --relic: digits are typed (自制 search), not scenes
static int gRequestedScene=-1;
static bool gInvitePreview=false;  // --party-invite: F9 is the invitation key, not a scene
//  修改器投票: --cheat-vote (a teammate found) / --cheat-vote-self; --vote-party N, --vote-cast-at S,
// --vote-fail (nobody else votes), --vote-total S. The party sim gives the faces; no invitation.
static struct VoteSim {
    bool on=false,self=false,fail=false,notice=false,silent=false; int party=6; float t=0,total=60,castAt=-1,otherAt=3.f;
    int votes=0,stage=0,others=0; bool voted=false; float stageT=0;
    int Need()const{return std::max(1,(party-1)/2);}
    void Reset(){t=0;votes=0;stage=0;voted=false;stageT=0;others=0;}
} gVote;
static int gLottery=0;            // --lottery: 命运轮盘 panel with a stand-in Core; 1-8 fix the next prize, O reopens
static int gLotteryKey=-1;         // 0..7 next prize, -1 = by the odds
static bool gLotteryReopen=false;
static bool gRelicReopen=false, gSettleReopen=false;   // --relic: L opens the page again, O the 结算 (closing one left an empty window)
static int gRelicSettleN=0;   // --relic settle:N
//  远征结算 --settle-team 3|2|1|3left|3loss|1loss [--settle-marks N]: 战绩 before 获得的遗物 (stand-in players)
static std::string gSettleTeam; static int gSettleMarks=0;
// --settle-intro: the overlay over the camera on the MVP first (on the --bg shot), then the banner and the pages
static bool gSettleIntro=false, gIntroPending=false; static RankResult gIntroResult{};
//  --settle-wait S: 战绩 right after the shot, Core settles S s on (继续 waits); --settle-kudos: the teammates' 赞 come in
static float gSettleWait=-1; static bool gSettleKudos=false; static ULONGLONG gTeamAt=0;
//  --settle-give T: this player gives the first teammate one T s after 战绩 opens; --settle-kudos-off: the meter refuses it
static float gSettleGive=-1; static bool gSettleKudosOff=false;
static void PreviewOpenTeam(RelicUI& rl){ if(gSettleWait>=0){ rl.DebugSettleWait(gSettleWait); rl.OpenTeamNow(); } else rl.OpenSettle(); gTeamAt=GetTickCount64(); }
static RelicUI::SettleRun PreviewSettleRun(const std::string& spec){
    RelicUI::SettleRun r; r.won=spec.find("loss")==std::string::npos;
    using M=RelicUI::SettleMate;
    M a; a.name="佐伊小姐可爱捏"; a.hero=3; a.local=true; a.steamId=1001; a.damage=1284512; a.poise=2140; a.procs=18; a.rescues=1; a.aggroMs=64000; a.taken=98000; a.kills=9; a.downs=1; a.titles={"放血大师"};
    M b; b.name="Alter Ego"; b.hero=1; b.steamId=1002; b.damage=842300; b.poise=5820; b.procs=2; b.rescues=4; b.aggroMs=211000; b.taken=240000; b.kills=4; b.downs=0; b.titles={"破韧专家","救世主"};
    M c; c.name="酱油"; c.hero=8; c.steamId=1003; c.damage=1690000; c.poise=1200; c.procs=6; c.rescues=0; c.aggroMs=31000; c.taken=61000; c.kills=14; c.downs=2; c.titles={"收割者"};
    const int n=atoi(spec.c_str());
    if(n==1){a.titles.clear();r.mates={a};}
    else if(n==2){c.titles={"收割者"};r.mates={a,c};}
    else{if(spec.find("left")!=std::string::npos)c.left=true;r.mates={a,b,c};}
    return r;
}
static bool gTreePreview=false;     //  --tree: the 天赋树 page alone
static int gTreeNode=-1, gTreeHero=9; static std::string gTreeLit, gTreeView, gTreeSwap; static yongye::Build gTreeKeep{};   //  raider preview (task copy only); --tree-view
static bool gOddsPreview=false;     //  --odds: the 出征设置 page alone
static std::string gOddsSpec;     //  its spec
//  --training PAGE:ROW:PROW:PICK:AFF:A0:A1:A2:CNT:LVL:FILTER:HELD:SUB:PFILTER (PROW -3: the keys on the second row) 训练场 alone (PAGE 0 武器 1 护符 2 潜在能力 3 敌人;
// ROW the list row picked; PROW -2 mouse (no key cursor), -1 the keys on the list, 0.. the keys on that panel row; PICK the
// 词条 slot being picked (-1 none); AFF the 质变 index; A0..A2 词条 rows (-1 none); CNT / LVL 敌人; FILTER the chip; HELD how
// many abilities held); --training-q TEXT its 搜索, --training-toast TEXT a toast
static bool gTrainingPreview=false;
//  --loading-tip N: 加载提示 N (loading_tips.h kTips), fully shown, over a black screen
static int gLoadingTip=-1;
static bool gLoadingSim=false;
//  --reroll N [--reroll-cards K] [--reroll-pad xbox|ps]: 潜在能力 刷新's control with N charges under K cards
static int gTossHint=-1,gTossPad=0;   // --toss-hint N [--toss-pad xbox|ps]: 深渊投掷's hint after N presses
static int gReroll=0,gRerollCards=3,gRerollPad=0;static unsigned gRerollPrice=0;   // --reroll-price N [--reroll-poor]: 一掷千金, no charges left
// --forge-switch 0|1: the forge menu's 重随已有词条; --fate-pick N: 命运武器's panel (0 to choose, 1 the last one rolled, 2 one rolled and one
// left, 3 a locked slot, an empty one and a long name, 4 a language without glyphs); --reroll-pad for the pad's keys
static int gForgeShot=-1,gPickShot=-1; static bool gPickCancel=false;
static int gLoadingTipSize=loadtips::kSizeDefault;   // --loading-tip-size N: 字号 percent
static std::string gTrainingSpec, gTrainingQuery, gTrainingToast;
//  --guide STEP[:SOLD:MURK]: 新手引导 on --relic / --tree at that step, settled (STEP -1: as a first opening, it comes
// up after the page is in); SOLD / MURK: the 旧遗物 sale this save had (0: none, no 遗物已改版 step)
static bool gGuide=false; static int gGuideStep=-1, gGuideMurk=0; static unsigned gGuideSold=0;
static int gNames=0;
static int gRelicOpenAt=-1;   //  --relic-open-at F
static int gRelicSaveAt=-1;          //  --relic-save F: 保存为方案 opened at frame F (the 装备 page, after Core's list came in) // --names: 1 the player's names on 送葬者's 预设 / 器皿, 2 one being typed
static bool gSelectPreview=false;   //  --relic view:…:1 (选角): no 永夜 page behind, the --bg shot shows
static int gLanPreview=0;          // --lan-host 1 / --lan-guest 2: F10 is the 邀请队友 list, F9 accepts
static bool gRunPreview=false;     // 深渊's 本局诅咒: K opens it, P stands in for a teammate's pause
static bool gRunTeammatePause=false;
static bool gShenyuanPage=false;  // --shenyuan (preview only): the 深渊 page
static int gSyPush=-1;            // --sy-push N: 手动强度
static int gSyBest=-2, gSyStep=-99, gSyPlans=-1; static float gSyStepAt=3.2f; static bool gSyDialog=false; static int gSyParty=0; static bool gSyClient=false, gSyWish=false;
static std::string gSyTiers; static int gSyStill=0; static int gSyFocus=-99; static float gSyLoop=0; static int gSyBrave=0; static std::string gSyBans; static bool gSyBanPick=false;
// --quest-board: the 任务 tracker and list with the relic-line quests, a stand-in for Core's view.
// J opens the list; --quest-panel-at T opens it at T s (shots). 据点讨伐 moves at 0.5 s, 营地与沼泽 fills up at 0.9 s.
// v6 如履薄冰: banks a 6th orb at 1.2 s, first down protected at 2 s, second takes 3 at 3 s, night pays 3 at 4.5 s.

// --record: the 记录 list with a made-up expedition, a stand-in for Core's view. L opens it (遗物 查看's 记录 page;
// at the hub as here 记录 alone); --record-at T opens it at T s (shots), --record-tab N picks a tab (→), --record-scroll N
// scrolls N rows down (↓). with --relic view the teammates have theirs (--relic-record TAB:ROWS opens 查看 on 记录).
static bool gRecordBoard=false;
namespace preview_record {
using K = RecordKind;
constexpr uint32_t kFavor = 0xE0000000u;
static const RecordRow rows[] = {   // real cards (goods), so the names have their numbers
    {"提升血量上限", K::Power, 1, false, 0, 1, 95, 0x407A1200u, 1},
    {"玛丽卡的烙印", K::Power, 1, false, 0, 1, 210, 0x4088E6E0u, 1},
    {"提升物理减伤率与强韧度", K::Power, 1, false, 0, 1, 302, 0x40000000u | 8200000, 1},
    {"提升物理攻击力", K::Power, 1, false, 0, 1, 431, 0x407B98A0u, 1},
    {"减少行动消耗的精力", K::Power, 1, false, 0, 1, 512, 0x4088EEB0u, 1},
    {"白金之子的盟誓", K::Power, 2, false, 0, 1, 640, 0x40000000u | 9402000, 1},
    {"白金之子的盟誓+1", K::Power, 2, false, 0, 1, 702, 0x40000000u | 9402001, 1},
    {"提升近战攻击力", K::Power, 2, false, 0, 1, 838, 0x4088E80Du, 1},
    {"死斗的赐福", K::Power, 2, false, 1, 1, 1022, 0x4088E7A0u, 1},
    {"提升物理攻击力", K::Power, 2, false, 1, 1, 1090, 0x407B98A1u, 1},
    {"提升精力上限", K::Power, 1, false, 1, 1, 1326, 0x407A6020u, 1},
    {"调香师的赐福", K::Power, 2, false, 1, 2, 1402, 0x40000000u | 8972199, 1},
    {"提升物理减伤率与强韧度", K::Power, 2, false, 1, 1, 1466, 0x40000000u | 8200001, 1},
    {"提升让敌人失去平衡的能力", K::Power, 2, false, 1, 1, 1530, 0x407BE6C1u, 2},
    {"恶兆王的盟誓", K::Power, 3, false, 1, 1, 1688, 0x4088F3C4u, 1},
    {"蕾娜菈的觉悟", K::Power, 3, false, 2, 1, 1803, 0x4088EEB4u, 1},
};
static const bool longCards = std::getenv("ABYSS_PREVIEW_LONG_CARDS") != nullptr;   // the cards with the longest numbers, for the tip's wrapping in every language
static const RecordRow longRows[] = {
    {"维克的觉悟", K::Power, 3, false, 0, 1, 100, 0x40000000u | 8974005, 1}, {"黑刀的盟誓", K::Power, 3, false, 0, 1, 200, 0x40000000u | 8972180, 1},
    {"鲜血贵族的命运", K::Power, 3, false, 0, 1, 300, 0x40000000u | 8710002, 1}, {"鲜血王朝的赐福", K::Power, 2, false, 0, 1, 400, 0x40000000u | 8660200, 1},
    {"神鸟战士的盟誓", K::Power, 3, false, 0, 1, 500, 0x40000000u | 8974038, 1}, {"卡利亚的盟誓", K::Power, 2, false, 0, 1, 600, 0x40000000u | 8972241, 1},
    {"石像鬼的觉悟", K::Power, 3, false, 0, 1, 700, 0x40000000u | 8974036, 1}, {"落叶丹恩的盟誓", K::Power, 3, false, 0, 1, 800, 0x40000000u | 8974033, 1},
    {"增加异常抗性和圣杯瓶恢复量", K::Power, 1, false, 0, 2, 900, 0x40000000u | 8440000, 1}, {"血星的盟誓+1", K::Power, 2, false, 0, 1, 1000, 0x40000000u | 9402501, 1},
};
static const RecordRow mateA[] = {   // the 守护者
    {"大盾", K::Gear, 0, false, 0, 1, 52},
    {"圣杯露滴", K::Item, -1, false, 0, 2, 140},
    {"提升格挡时的精力消耗", K::Power, 1, false, 0, 1, 233},
    {"提升神圣属性减伤率", K::Power, 1, false, 0, 1, 233},
    {"铁之星杖", K::Gear, 1, false, 0, 1, 410},
    {"受到攻击时提升攻击力", K::Power, 2, false, 0, 1, 655},
    {"大盾", K::Gear, 0, true, 1, 1, 902},
    {"黄金树大盾", K::Gear, 3, false, 1, 1, 902},
    {"苔药", K::Item, -1, false, 1, 3, 1080},
    {"守护的盟誓", K::Power, 3, false, 1, 1, 1326},
    {"提升生命力", K::Power, 2, false, 1, 1, 1326},
    {"锻造石【2】", K::Item, -1, false, 2, 2, 1760},
};
static const RecordRow mateB[] = {   // the 女爵
    {"提升灵巧", K::Power, 1, false, 0, 1, 3},
    {"提升魔力攻击力", K::Power, 1, false, 0, 1, 3},
    {"短刀", K::Gear, 0, false, 0, 1, 41},
    {"提升魔力攻击力", K::Power, 1, false, 0, 1, 300},
    {"夜与火之剑", K::Gear, 3, false, 1, 1, 1012},
    {"短刀", K::Gear, 0, true, 1, 1, 1015},
    {"连续攻击时恢复专注值", K::Power, 2, false, 1, 1, 1326},
};
static RecordBoard board, boardA, boardB;
static void Fill() {
    board.rows = rows; board.count = int(sizeof rows / sizeof rows[0]); board.key = "L"; board.serial = 1;
    if (longCards) board.rows = longRows, board.count = int(sizeof longRows / sizeof longRows[0]);
    boardA.rows = mateA; boardA.count = int(sizeof mateA / sizeof mateA[0]); boardA.serial = 1;
    boardB.rows = mateB; boardB.count = int(sizeof mateB / sizeof mateB[0]); boardB.serial = 1;
}
static const RecordBoard* Peer(uint64_t s) { return s == 76561198000000001ull ? &boardA : s == 76561198000000002ull ? &boardB : nullptr; }
}
static bool gQuestBoard=false;
static bool gQuestThin=false;
static int gQuestFate=0;       // --quest-fate N : 命运武器 alone, 1 white: a stage paid at 1 s, 2 the last one, 3 not forged, 4 red
static bool gQuestNew=false;   // --quest-new : only 嘉豪之路, so the list shows its stage rows
namespace preview_quest {
static QuestView views[9];
static QuestBoard board;
static void Fill(float t) {
    auto relic = [](QuestView& x, uint32_t id, const char* name, const char* rule, int count, int goal) {
        x = QuestView{}; x.id = id; x.name = name; x.measure = "层数"; x.rule = rule; x.compact = true;
        x.count = count; x.tiers = 1; x.tier[0].goal = goal; x.tier[0].reward = "层数已满"; x.tier[0].look = QuestLook::Boost;
        x.done = count >= goal ? 1 : 0;
    };
    QuestView& f = views[0]; f = QuestView{}; f.id = 1; f.name = "锻造之路"; f.measure = "击败敌人"; f.rule = "击败敌人，按数量获得锻造石";
    f.count = 63; f.done = 2; f.tiers = 3;
    static const char* const r[3] = {"锻造石【1】", "锻造石【2】", "古龙岩锻造石"}; static const int g[3] = {30, 60, 120};
    for (int k = 0; k < 3; ++k) { f.tier[k].goal = g[k]; f.tier[k].reward = r[k]; }
    relic(views[1], 6, "据点讨伐", "击败据点强敌，每层攻击力 +1.5%", t >= .5f ? 12 : 11, 30);
    relic(views[2], 7, "大教堂与锻造村", "击败大教堂、锻造村的强敌，每层血量上限 +5%、受到的伤害 -5%", 3, 10);
    relic(views[3], 8, "营地与沼泽", "击败大型营地、沼泽的强敌，每层感应 +4、异常状态抵抗力 +30", t >= .9f ? 10 : 9, 10);
    relic(views[4], 9, "要塞与遗迹", "击败要塞、遗迹的强敌，每层精力上限 +7.5%、强韧度 +10%", 1, 10);
    relic(views[5], 10, "魔法师塔与寺院", "解开魔法师塔、寺院的机关，每层专注值上限 +18%、获得的卢恩 +5.5%", 2, 7);
    QuestView& u = views[6]; u = QuestView{}; u.id = 11; u.name = "定时补给"; u.measure = "时间"; u.rule = "每 6 分钟获得出击时持有的道具";
    // no last grant, Core sends the grants so far and the next one; the second grant lands at 0.7 s
    const int grants = t >= .7f ? 2 : 1;
    u.compact = true; u.clock = true; u.count = t >= .7f ? 722 : 715; u.tiers = grants + 1;
    for (int k = 0; k < u.tiers; ++k) { u.tier[k].goal = 360 * (k + 1); u.tier[k].reward = "出击道具"; u.tier[k].brief = "补给"; }
    u.done = grants;
    QuestView& b = views[7]; b = QuestView{}; b.id = 12; b.name = "如履薄冰"; b.measure = "积攒"; b.bank = true;
    b.rule = "升级或击败恐怖强敌时积攒，击败夜晚首领后获得"; b.tag = t < 2.f || t >= 4.5f ? "" : t < 3.f ? "倒地失去 3" : "倒地失去 2"; b.tagCost = true;
    b.tiers = 2; for (int k = 0; k < 2; ++k) { b.tier[k].goal = k + 1; b.tier[k].reward = "潜在能力或装备"; b.tier[k].look = QuestLook::Purple; }
    b.count = t >= 4.5f ? 0 : t >= 3.f ? 3 : t >= 1.2f ? 6 : 5;
    b.fails = t >= 3.f ? 1 : 0; b.lost = t >= 3.f ? 3 : 0; b.done = t >= 4.5f ? 1 : 0; b.paid = t >= 4.5f ? 3 : 0;
    QuestView& j = views[8]; j = QuestView{}; j.id = 15; j.name = "嘉豪之路"; j.measure = "豪意值"; j.rule = "救援、弹反、空中施放绝招，按豪意值获得武器";
    static const char* const jr[4] = {"嘉豪的小圆盾", "诺克斯仪式匕首", "阿史米之刃", "黑月大剑"};
    static const char* const jb[4] = {"小圆盾", "仪式匕首", "阿史米之刃", "黑月大剑"};
    static const QuestLook jl[4] = {QuestLook::Gold, QuestLook::Purple, QuestLook::Purple, QuestLook::Gold};
    j.tiers = 4; j.count = t >= .8f ? 700 : 600; j.done = 1;
    for (int k = 0; k < 4; ++k) { j.tier[k].goal = k == 0 ? 500 : k == 1 ? 1000 : k == 2 ? 3000 : 9000; j.tier[k].reward = jr[k]; j.tier[k].brief = jb[k]; j.tier[k].look = jl[k]; }
    static QuestView fate; fate = QuestView{};
    if (gQuestFate) {
        const int n = gQuestFate >= 3 ? 1 : 3, paid = gQuestFate == 2 ? 2 : 0;
        fate.id = 17; fate.tiers = n;
        for (int k = 0; k < n; ++k) fate.tier[k].goal = 180 * (k + 1);
        fate.count = gQuestFate == 3 ? 0 : gQuestFate == 4 ? 47 + int(t) : 180 * paid + 179 + std::min(int(t), 1 + (paid < 2 ? int(t) : 0)); fate.done = std::min(n, fate.count / 180);
        FillFateQuest(fate, gQuestFate == 3, false, false, unsigned(fate.done), false);
    }
    if (gQuestFate) { board.quests = &fate; board.count = 1; board.key = "J"; return; }
    board.quests = gQuestThin ? views + 7 : gQuestNew ? views + 8 : views; board.count = gQuestThin ? 1 : gQuestNew ? 1 : 9; board.key = "J";
}
}

static void WaitFence(UINT64 v) {
    if (gFence->GetCompletedValue() < v) {
        gFence->SetEventOnCompletion(v, gEvent);
        WaitForSingleObject(gEvent, INFINITE);
    }
}

static void CreateRtvs() {
    for (int i = 0; i < kFrames; ++i) {
        gSwap->GetBuffer(i, IID_PPV_ARGS(&gBack[i]));
        gDev->CreateRenderTargetView(gBack[i], nullptr, gRtv[i]);
    }
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_KEYDOWN:
        if (lp & (1LL << 30)) return 0; // repeat is implemented once in the layer UI
        gIn.keyDown = int(wp);          // 遗物 设置: a row waiting for a key
        if (wp == VK_BACK) gIn.textBack = true;
        if (wp == VK_RETURN) gIn.keyEnter = true;
        if (wp == VK_ESCAPE) gIn.keyEsc = true;
        if (wp == VK_OEM_4) gIn.coarseLeft = true;
        if (wp == VK_OEM_6) gIn.coarseRight = true;
        if(gLottery&&wp>='1'&&wp<='8'){gLotteryKey=int(wp-'1');return 0;}
        if(gLottery&&wp=='O'){gLotteryReopen=true;return 0;}
        if(gRelicMode&&wp==VK_OEM_3)gRelicReopen=true;
        if(gRelicMode&&wp=='O')gSettleReopen=true;
        if(!gRelicMode&&wp>='1'&&wp<='9'){gRequestedScene=int(wp-'1');return 0;}
        if(!gRelicMode&&wp=='0'){gRequestedScene=9;return 0;}
        if(wp==VK_F9&&(gInvitePreview||gLanPreview)){gIn.invite=true;gIn.padActive=false;return 0;}
        if(wp==VK_F10&&gLanPreview){gIn.lanPanel=true;gIn.padActive=false;return 0;}
        if(wp=='K'&&gRunPreview){gIn.runList=true;gIn.padActive=false;return 0;}
        if(wp=='J'&&gQuestBoard){gIn.questPanel=true;gIn.padActive=false;return 0;}
        if(wp=='L'&&gRecordBoard){gIn.recordPanel=true;gIn.padActive=false;return 0;}
        if(wp=='P'&&gRunPreview){gRunTeammatePause=true;return 0;}
        if(wp==VK_F9){gRequestedScene=10;return 0;}
        if(wp==VK_F10){gRequestedScene=11;return 0;}
        switch (wp) {
        case VK_UP: gIn.up = gIn.arrowUp = true; break;
        case 'W': gIn.up = true; break;
        case VK_DOWN: gIn.down = gIn.arrowDown = true; break;
        case 'S': gIn.down = true; break;
        case VK_LEFT: case 'A': gIn.left = true; break;
        case VK_RIGHT: case 'D': gIn.right = true; break;
        case VK_RETURN: case VK_SPACE: case 'E': gIn.confirm = true; break;
        case VK_ESCAPE: case 'Q': case VK_BACK: gIn.back = true; break;
        case 'F': gIn.commit = true; break;
        case 'R': gIn.reset = true; break;
        case 'X': gIn.second = true; break;
        case 'V': gIn.veto = true; break;
        case 'I': gIn.info = true; break;
        case VK_DELETE: gIn.del = true; break;
        case VK_PRIOR: case 'Z': gIn.catPrev = true; break;
        case VK_NEXT: case 'C': gIn.catNext = true; break;
        }
        gIn.padActive = false;
        return 0;
    case WM_IME_SETCONTEXT: return DefWindowProcW(h, msg, wp, lp & ~LPARAM(ISC_SHOWUICOMPOSITIONWINDOW));   // the field shows the word
    case WM_IME_STARTCOMPOSITION: return 0;
    case WM_IME_ENDCOMPOSITION: nametext::Compose().clear(); return 0;
    case WM_IME_CHAR: return 0;
    case WM_IME_COMPOSITION:
        if (const HIMC c = ImmGetContext(h)) {
            auto read = [&](DWORD which) { const LONG n = ImmGetCompositionStringW(c, which, nullptr, 0); std::wstring t(size_t(std::max<LONG>(n, 0)) / sizeof(wchar_t), L'\0'); if (n > 0) ImmGetCompositionStringW(c, which, t.data(), DWORD(n)); return t; };
            if (lp & GCS_RESULTSTR) gIn.text += read(GCS_RESULTSTR);
            nametext::Compose() = (lp & GCS_COMPSTR) ? read(GCS_COMPSTR) : std::wstring();
            const nametext::Field f = nametext::Now();
            if (f.x >= 0) { CANDIDATEFORM cf{0, CFS_EXCLUDE, {LONG(f.x), LONG(f.y + f.h)}, {LONG(f.x), LONG(f.y), LONG(f.x) + 1, LONG(f.y + f.h)}}; ImmSetCandidateWindow(c, &cf); }
            ImmReleaseContext(h, c);
        }
        return 0;
    case WM_CHAR:   // 遗物 自制: the search
        if (wp >= 0x20 && wp != 0x7f && gIn.text.size() < 32) gIn.text += wchar_t(wp);
        return 0;
    case WM_MOUSEWHEEL:
        gIn.wheel += GET_WHEEL_DELTA_WPARAM(wp) / WHEEL_DELTA;
        return 0;
    case WM_MOUSEMOVE:
        if (gNoMouse) return 0;
        gIn.mouse = {(float)(short)LOWORD(lp), (float)(short)HIWORD(lp)};
        gIn.mouseMoved = gMouseKnown;
        gMouseKnown = true;
        return 0;
    case WM_RBUTTONDOWN:
        gIn.mouse = {(float)(short)LOWORD(lp), (float)(short)HIWORD(lp)};
        gIn.rclick = true;
        return 0;
    case WM_LBUTTONDOWN:
        gIn.mouse = {(float)(short)LOWORD(lp), (float)(short)HIWORD(lp)};
        gIn.click = true;
        return 0;
    case WM_SIZE:
        if (gSwap && wp != SIZE_MINIMIZED) {
            for (int i = 0; i < kFrames; ++i) WaitFence(gFrameFence[i]);
            for (auto*& b : gBack) { b->Release(); b = nullptr; }
            gSwap->ResizeBuffers(0, LOWORD(lp), HIWORD(lp), DXGI_FORMAT_UNKNOWN, 0);
            CreateRtvs();
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

// Gamepad: same mapping the in-game hook uses.
static const RelicUI* gPadRelic = nullptr;   //  遗物 设置's pad column while the relic page is up (as the game's PollInput)
//  --pad-script F:BUTTONS;F:BUTTONS…: no pad here, the pad held from frame F (A B X Y LB RB LT RT Start View L3 R3
// Up Down Left Right joined by +, - none); a press is a frame with the button after one without it
static std::vector<std::pair<int, XINPUT_STATE>> gPadScript;
static int gPadFrame = 0;
static std::string gMouseScript;
static void ParsePadScript(const std::string& t) {
    static const struct { const char* n; WORD b; } kB[] = {{"A", XINPUT_GAMEPAD_A}, {"B", XINPUT_GAMEPAD_B}, {"X", XINPUT_GAMEPAD_X}, {"Y", XINPUT_GAMEPAD_Y},
        {"LB", XINPUT_GAMEPAD_LEFT_SHOULDER}, {"RB", XINPUT_GAMEPAD_RIGHT_SHOULDER}, {"Start", XINPUT_GAMEPAD_START}, {"View", XINPUT_GAMEPAD_BACK},
        {"L3", XINPUT_GAMEPAD_LEFT_THUMB}, {"R3", XINPUT_GAMEPAD_RIGHT_THUMB}, {"Up", XINPUT_GAMEPAD_DPAD_UP}, {"Down", XINPUT_GAMEPAD_DPAD_DOWN},
        {"Left", XINPUT_GAMEPAD_DPAD_LEFT}, {"Right", XINPUT_GAMEPAD_DPAD_RIGHT}};
    size_t at = 0;
    while (at < t.size()) {
        size_t end = t.find(';', at); if (end == std::string::npos) end = t.size();
        const std::string e = t.substr(at, end - at); at = end + 1;
        const size_t colon = e.find(':'); if (colon == std::string::npos) continue;
        XINPUT_STATE st{};
        std::string names = e.substr(colon + 1) + "+";
        for (size_t p = 0, q; (q = names.find('+', p)) != std::string::npos; p = q + 1) {
            const std::string n = names.substr(p, q - p);
            if (n == "LT") st.Gamepad.bLeftTrigger = 255;
            else if (n == "RT") st.Gamepad.bRightTrigger = 255;
            else for (const auto& b : kB) if (n == b.n) st.Gamepad.wButtons |= b.b;
        }
        gPadScript.push_back({std::atoi(e.c_str()), st});
    }
}
static bool gPadOff = false;   //  shots: a pad in someone's hands (or drifting) does not steer the shot
static void PollPad(XINPUT_STATE& prev) {
    XINPUT_STATE st{};
    if (gPadOff && gPadScript.empty()) return;
    static DWORD slot = 0;   // the first connected pad, not only slot 0; empty slots are slow, so a lost one is looked for once a second
    static ULONGLONG nextScan = 0;
    if (!gPadScript.empty()) { for (const auto& e : gPadScript) if (e.first <= gPadFrame) st = e.second; }
    else if (XInputGetState(slot, &st) != ERROR_SUCCESS) {
        if (GetTickCount64() < nextScan) return;
        nextScan = GetTickCount64() + 1000;
        DWORD found = XUSER_MAX_COUNT;
        for (DWORD i = 0; i < XUSER_MAX_COUNT && found == XUSER_MAX_COUNT; ++i) if (i != slot && XInputGetState(i, &st) == ERROR_SUCCESS) found = i;
        if (found == XUSER_MAX_COUNT) return;
        slot = found;
    }
    // the left stick moves like the d-pad (as in game)
    if (st.Gamepad.sThumbLY > 16000) st.Gamepad.wButtons |= XINPUT_GAMEPAD_DPAD_UP;
    if (st.Gamepad.sThumbLY < -16000) st.Gamepad.wButtons |= XINPUT_GAMEPAD_DPAD_DOWN;
    if (st.Gamepad.sThumbLX < -16000) st.Gamepad.wButtons |= XINPUT_GAMEPAD_DPAD_LEFT;
    if (st.Gamepad.sThumbLX > 16000) st.Gamepad.wButtons |= XINPUT_GAMEPAD_DPAD_RIGHT;
    WORD now = st.Gamepad.wButtons, was = prev.Gamepad.wButtons;
    auto pressed = [&](WORD b) { return (now & b) && !(was & b); };
    bool any = false;
    if (pressed(XINPUT_GAMEPAD_DPAD_UP)) gIn.up = any = true;
    if (pressed(XINPUT_GAMEPAD_DPAD_DOWN)) gIn.down = any = true;
    if (pressed(XINPUT_GAMEPAD_DPAD_LEFT)) gIn.left = any = true;
    if (pressed(XINPUT_GAMEPAD_DPAD_RIGHT)) gIn.right = any = true;
    gIn.confirmHeld |= (now & XINPUT_GAMEPAD_A) != 0;
    if (pressed(XINPUT_GAMEPAD_A)) gIn.confirm = any = true;
    if (pressed(XINPUT_GAMEPAD_B)) gIn.back = any = true;
    auto act = [&](WORD xbox) {
        const WORD b = gPadRelic && gPadRelic->OwnsPad() ? WORD(gPadRelic->PadPhys(xbox)) : xbox;
        return pressed(b) && !(b == XINPUT_GAMEPAD_RIGHT_THUMB && (now & XINPUT_GAMEPAD_LEFT_THUMB)) && !(b == XINPUT_GAMEPAD_LEFT_THUMB && (now & XINPUT_GAMEPAD_RIGHT_THUMB));
    };
    if (act(XINPUT_GAMEPAD_Y)) gIn.reset = gIn.del = any = true;
    if (act(XINPUT_GAMEPAD_X)) gIn.second = gIn.overwrite = any = true;
    if (act(XINPUT_GAMEPAD_BACK)) gIn.veto = gIn.aux = any = true;
    if (act(XINPUT_GAMEPAD_RIGHT_THUMB)) gIn.info = any = true;
    if (act(XINPUT_GAMEPAD_LEFT_THUMB)) gIn.stickL = any = true;
    if (act(XINPUT_GAMEPAD_START)) gIn.commit = any = true;
    gIn.padDown = WORD(now & ~was);
    if (gIn.padDown) any = true;
    constexpr WORD sticks = XINPUT_GAMEPAD_LEFT_THUMB | XINPUT_GAMEPAD_RIGHT_THUMB;
    if ((now & sticks) == sticks && (was & sticks) != sticks) gIn.invite = any = true;  // L3+R3
    if (pressed(XINPUT_GAMEPAD_LEFT_SHOULDER)) gIn.coarseLeft = any = true;
    if (pressed(XINPUT_GAMEPAD_RIGHT_SHOULDER)) gIn.coarseRight = any = true;
    const bool lt = st.Gamepad.bLeftTrigger > 128, rt = st.Gamepad.bRightTrigger > 128;  // analog triggers: edge at 128
    if (lt && !(prev.Gamepad.bLeftTrigger > 128)) gIn.catPrev = any = true;
    if (rt && !(prev.Gamepad.bRightTrigger > 128)) gIn.catNext = any = true;
    gIn.leftHeld = gIn.leftHeld || (now & XINPUT_GAMEPAD_DPAD_LEFT);
    gIn.upHeld = gIn.upHeld || (now & XINPUT_GAMEPAD_DPAD_UP);
    gIn.downHeld = gIn.downHeld || (now & XINPUT_GAMEPAD_DPAD_DOWN);
    gIn.rightHeld = gIn.rightHeld || (now & XINPUT_GAMEPAD_DPAD_RIGHT);
    gIn.coarseLeftHeld = (now & XINPUT_GAMEPAD_LEFT_SHOULDER) != 0;
    gIn.coarseRightHeld = (now & XINPUT_GAMEPAD_RIGHT_SHOULDER) != 0;
    if (any) gIn.padActive = true;
    prev = st;
}

static bool SaveBackbuffer(ID3D12Resource* bb, const char* path) {
    D3D12_RESOURCE_DESC d = bb->GetDesc();
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT fp;
    UINT64 total;
    gDev->GetCopyableFootprints(&d, 0, 1, 0, &fp, nullptr, nullptr, &total);
    D3D12_RESOURCE_DESC bd{};
    bd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    bd.Width = total;
    bd.Height = bd.DepthOrArraySize = bd.MipLevels = 1;
    bd.SampleDesc.Count = 1;
    bd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    D3D12_HEAP_PROPERTIES hp{D3D12_HEAP_TYPE_READBACK};
    ID3D12Resource* rb;
    if (FAILED(gDev->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &bd, D3D12_RESOURCE_STATE_COPY_DEST, nullptr, IID_PPV_ARGS(&rb)))) return false;
    gAlloc[0]->Reset();
    gCl->Reset(gAlloc[0], nullptr);
    D3D12_RESOURCE_BARRIER b{};
    b.Transition.pResource = bb;
    b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
    b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
    b.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
    gCl->ResourceBarrier(1, &b);
    D3D12_TEXTURE_COPY_LOCATION dst{rb, D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT};
    dst.PlacedFootprint = fp;
    D3D12_TEXTURE_COPY_LOCATION src{bb, D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX};
    gCl->CopyTextureRegion(&dst, 0, 0, 0, &src, nullptr);
    std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
    gCl->ResourceBarrier(1, &b);
    gCl->Close();
    ID3D12CommandList* l[] = {gCl};
    gQueue->ExecuteCommandLists(1, l);
    gQueue->Signal(gFence, ++gFenceVal);
    WaitFence(gFenceVal);

    uint8_t* p;
    rb->Map(0, nullptr, (void**)&p);
    UINT w = (UINT)d.Width, h = d.Height;
    FILE* f = nullptr;
    fopen_s(&f, path, "wb");
    if (!f) return false;
    BITMAPFILEHEADER fh{0x4D42, (DWORD)(54 + w * h * 4), 0, 0, 54};
    BITMAPINFOHEADER ih{sizeof(ih), (LONG)w, -(LONG)h, 1, 32, BI_RGB};
    fwrite(&fh, sizeof fh, 1, f);
    fwrite(&ih, sizeof ih, 1, f);
    std::vector<uint8_t> row(w * 4);
    for (UINT y = 0; y < h; ++y) {
        const uint8_t* s = p + fp.Offset + (size_t)y * fp.Footprint.RowPitch;
        if (d.Format == DXGI_FORMAT_R10G10B10A2_UNORM) { fwrite(s, 4, w, f); continue; }  // raw words, decoded by tools/decode_hdr.py
        for (UINT x = 0; x < w; ++x) {  // RGBA -> BGRA
            row[x * 4 + 0] = s[x * 4 + 2];
            row[x * 4 + 1] = s[x * 4 + 1];
            row[x * 4 + 2] = s[x * 4 + 0];
            row[x * 4 + 3] = 255;
        }
        fwrite(row.data(), 1, row.size(), f);
    }
    fclose(f);
    rb->Unmap(0, nullptr);
    rb->Release();
    return true;
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, PWSTR, int) {
    int W = 1920, H = 1080, focus = 0, frames = 0;
    abyss::Layers requestedLayers{}; bool haveLayers=false; std::string paramDir;
    bool presetTab=false,presetsSample=false,padSony=false;
    bool dialog = false, pad = false, hosttest = false, hdr = false, client = false; float cursorCap = 120;
    int sortie = 0;
    bool soloHint = false;
    int deepDepth = 5; bool deepFollow = false;  // --native-deep: the 深夜 depth strip
    bool hudPreview = false;  // 1 = expedition list with the entry, 2 = entry focused
    float departAt = -1;
    std::string syCurse;
    int syDepart = 0; float syHold = 9.5f;   // 勇敢举动 departure as in game
    std::string syRun; int syRunBrave = 0, syRunPause = 0, syRunFocus = -1, syRunAskFocus = 0; bool syRunCoop = false;   // 本局诅咒
    std::vector<float> syRunPress; std::vector<std::pair<float, int>> syRunAnswer;
    uint64_t points = 11500;
    bool rankPage = false;
    bool walkerPreview = false;
    std::string resultKind, relicKind;   // relicKind: pull | pool | settle (遗物, a stand-in Core)
    bool resultLoop = false;
    float resultAt = 0;
    std::string bgPak;
    std::string shot;
    float fontScaleArg = 0;
    int textScaleArg = 100;
    float dragArg[4] = {-1, -1, -1, -1};   // --drag: pressed at frame 20, moved while held, let go at frame 60
    std::string screenName;
    bool party = false, partyAuto = false;  // party host: confirming waits for teammates, then fades out
    int partyRoom = 0, partyMembers = 0;    // 1 = room host, 2 = room teammate (scripted others)
    bool partySelfScript = false, partyChosen = false; float partyAcceptAt = -1;
    float inviteOpenAt = -1;                // screenshots: the invitation key at this second
    bool lanFail = false; float lanAcceptAt = -1, lanPanelAt = .6f; std::vector<std::pair<int,float>> lanInvites;
    float partyWait = 3.5f, shotAt = -1, questPanelAt = -1;
    float recordAt = -1; int recordTab = 0, recordScroll = 0; std::string relicRecord;
    bool mute = false;
    bool credits = false, creditsLive = false;
    float creditsSkip = 0;
    uint32_t lotRunes = 250000, lotSpins = 0, lotFree = 0, lotCoupon = 0; float lotSpinAt = -1, lotStopAt = -1, lotSkipAt = -1; bool lotQuick = false;
    // wWinMain only fills __wargv; the arguments are plain ASCII
    auto arg = [](int i) { std::wstring w = __wargv[i]; std::string text;for(auto c:w)text.push_back(static_cast<char>(c));return text; };
    std::string treeSpec; bool planCodes = false;
    std::string relicPad;   //  --relic-pad Start,Y,View,X,R3: 遗物 设置's pad column (筛选 排序 喜爱 卖出 详情)
    std::string relicQuery; bool relicTyping = false;   //  --relic-q TEXT / --relic-typing: the line list's 搜索 (with pick:)
    std::string relicLines, relicChips; std::wstring relicIme;   //  --relic-lines E,E:N / --relic-chips C:G / --relic-ime TEXT
    std::string relicAuto;   //  --relic-auto E,E,E:N/E,E:N  抽取's 自动标记 喜爱 / 卖出 lines (kEffects ids) and 至少 N 条
                             //  several 组合 a side: E,E:N;E,E:N; * every pool line, -E one out
    int relicComboAt = -1;   //  --relic-combo-at KI: list K (0 喜爱 1 卖出), 组合 I edited
    bool relicKeep = false;  //  --relic-keep: 卖出's 每种留一件 on
    bool relicFavFilter = false;   //  --relic-fav-filter: 筛选's 自动喜爱 on (with --relic-auto)
    std::string relicBan;    //  --relic-ban E,E,E  抽取's 排除 (kEffects ids, 简称 or text)
    std::string relicStar, relicStarTrip;   //  --relic-star E,E  the line list's 收藏 (as --relic-ban); --relic-star-roundtrip OUT.txt
    std::string relicExport;   //  --relic-export OUT.txt: 导出's text of the page as set up, then exit
    std::string relicDrawTrip;   //  --relic-draw-roundtrip OUT.txt: 排除 / 自动标记 (set by --relic-ban / --relic-auto) through settings.ini's text; report to OUT, exit 0 / 1
    for (int i = 1; i < __argc; ++i) {
        std::string a = arg(i);
        auto next = [&]() { return i + 1 < __argc ? arg(++i) : std::string(); };
        if (a == "--loading-tip") { gLoadingTip = atoi(next().c_str()); continue; }
        if (a == "--loading-tip-size") { gLoadingTipSize = atoi(next().c_str()); continue; }
        if (a == "--toss-hint") { gTossHint = atoi(next().c_str()); continue; }
        if (a == "--toss-pad") { gTossPad = next() == "ps" ? 2 : 1; continue; }
        if (a == "--reroll") { gReroll = atoi(next().c_str()); continue; }
        if (a == "--forge-switch") { gForgeShot = atoi(next().c_str()); continue; }
        if (a == "--fate-pick") { gPickShot = atoi(next().c_str()); if (gPickShot == 5) { gPickShot = 0; gPickCancel = true; } continue; }
        if (a == "--reroll-price") { gReroll = 1; gRerollPrice |= unsigned(atoi(next().c_str())); continue; }
        if (a == "--reroll-poor") { gRerollPrice |= ability_reroll_abi::kPoor; continue; }
        if (a == "--reroll-cards") { gRerollCards = atoi(next().c_str()); continue; }
        if (a == "--reroll-pad") { gRerollPad = next() == "ps" ? 2 : 1; continue; }
        if (a == "--loading-sim") { gLoadingSim = true; continue; }   //  轮换: a load from the start, never ending
        if (a == "--training") { gTrainingSpec = next(); gTrainingPreview = true; continue; }   //  训练场 (own if, as --odds)
        if (a == "--settle-team") { gSettleTeam = next(); continue; }   //  远征结算 (own ifs: the chain below is at the nesting limit)
        if (a == "--settle-marks") { gSettleMarks = atoi(next().c_str()); continue; }
        if (a == "--settle-intro") { gSettleIntro = true; continue; }
        if (a == "--settle-wait") { gSettleWait = (float)atof(next().c_str()); continue; }
        if (a == "--settle-kudos") { gSettleKudos = true; continue; }
        if (a == "--settle-give") { gSettleGive = (float)atof(next().c_str()); continue; }
        if (a == "--settle-kudos-off") { gSettleKudosOff = true; continue; }
        if ((a == "--training-q" || a == "--training-toast") && i + 1 < __argc) {   // UTF-8 from the wide argument
            const wchar_t* w = __wargv[++i]; char u[256] = {};
            WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u - 1, nullptr, nullptr);
            (a == "--training-q" ? gTrainingQuery : gTrainingToast) = u;
            continue;
        }
        if (a == "--relic-ban" && i + 1 < __argc) {   //  UTF-8 (lines by their 简称 / text); own if (nesting limit)
            char u[2048]{}; WideCharToMultiByte(CP_UTF8, 0, __wargv[++i], -1, u, sizeof u - 1, nullptr, nullptr); relicBan = u;
            continue;
        }
        if (a == "--relic-export") { relicExport = next(); continue; }
        if (a == "--relic-draw-roundtrip") { relicDrawTrip = next(); continue; }
        if (a == "--relic-star" && i + 1 < __argc) {   //  UTF-8, as --relic-ban
            char u[2048]{}; WideCharToMultiByte(CP_UTF8, 0, __wargv[++i], -1, u, sizeof u - 1, nullptr, nullptr); relicStar = u;
            continue;
        }
        if (a == "--relic-star-roundtrip") { relicStarTrip = next(); continue; }
        if (a == "--cheat-vote" || a == "--cheat-vote-self") { gVote.on = true; gVote.self = a == "--cheat-vote-self"; partyRoom = 2; gInvitePreview = true; continue; }
        if (a == "--vote-party") { gVote.party = std::clamp(std::atoi(next().c_str()), 2, 6); continue; }
        if (a == "--vote-cast-at") { gVote.castAt = (float)atof(next().c_str()); continue; }
        if (a == "--vote-total") { gVote.total = (float)atof(next().c_str()); continue; }
        if (a == "--vote-fail") { gVote.fail = true; continue; }
        if (a == "--cheat-silent") { gVote.on = gVote.silent = true; partyRoom = 1; gInvitePreview = true; continue; }
        if (a == "--cheat-notice") { gVote.on = gVote.self = gVote.notice = true; partyRoom = 2; gInvitePreview = true; continue; }
        if (a == "--sy-still") { gSyStill = std::atoi(next().c_str()); continue; }   //  深渊 出击 hand-off: 1 the host waits for teammates, 2 solo past the veil's 30 s hold
        if (a == "--relic-combo-at") { relicComboAt = std::atoi(next().c_str()); continue; }   //  own ifs (nesting limit)
        if (a == "--relic-keep") { relicKeep = true; continue; }
        if (a == "--relic-fav-filter") { relicFavFilter = true; continue; }   //  筛选 其他: 自动喜爱 on
        if (a == "--relic-dupes") { preview_relic::dupes = std::atoi(next().c_str()); continue; }
        if (a == "--relic-favs") { preview_relic::favEvery = std::atoi(next().c_str()); continue; }
        if (a == "--odds") { gOddsSpec = next(); gOddsPreview = true; continue; }   //  出征设置 (own if: the else-if chain below is at MSVC's nesting limit): PAGE:ROW:COL:ON:TIER:SEL:L0:..:L17 (PAGE 0 特异地形 1 夜王 (永夜之王 on the same page, ROW 1; 2 = 1); ON = terrain card bits, -1 all; TIER 0..3; SEL the entry picked (lord_model.h); L levels 0..4, -1 默认; ROW -1 = mouse, no key cursor)
        if (a == "--size") sscanf_s(next().c_str(), "%dx%d", &W, &H);
        else if (a == "--credits") credits = true;
        else if (a == "--credits-live") credits = creditsLive = true;
        else if (a == "--credits-skip") creditsSkip = (float)atof(next().c_str());   // shots: start the roll this many seconds in
        else if (a == "--focus") focus = atoi(next().c_str());
        else if (a == "--layers") {haveLayers=ParsePreviewLayers(next(),requestedLayers);if(!haveLayers)return 11;}
        else if (a == "--params") paramDir=next();
        else if (a == "--dialog") dialog = true;
        else if (a == "--pad") pad = true;
        else if (a == "--pad-sony") pad = padSony = true;
        else if (a == "--preset-tab") presetTab = true;
        else if (a == "--presets-sample") presetsSample = true;
        else if (a == "--client") client = true;  // guest: layers are read-only, follows the host
        else if (a == "--cursor-cap") cursorCap = (float)atof(next().c_str());  // focus-frame cap width in sprite px (default 120)
        else if (a == "--shot") shot = next();
        else if (a == "--text-scale") textScaleArg = atoi(next().c_str());   // 字号 % (100–140)
        else if (a == "--drag") sscanf_s(next().c_str(), "%f,%f,%f,%f", &dragArg[0], &dragArg[1], &dragArg[2], &dragArg[3]);
        else if (a == "--font-scale") fontScaleArg = (float)atof(next().c_str());  // bake the font atlas for this window scale
        else if (a == "--quest-board") gQuestBoard = true;
        else if (a == "--quest-fate" || a == "--quest-new" || a == "--quest-thin") { gQuestBoard = true; if (a == "--quest-fate") { gQuestFate = atoi(next().c_str()); continue; } gQuestThin = a == "--quest-thin"; gQuestNew = !gQuestThin; }
        else if (a == "--record") gRecordBoard = true;
        else if (a == "--record-at") gRecordBoard = true, recordAt = (float)atof(next().c_str());
        else if (a == "--record-tab") recordTab = atoi(next().c_str());
        else if (a == "--record-scroll") recordScroll = atoi(next().c_str());
        else if (a == "--relic-record") gRecordBoard = true, relicRecord = next();   // TAB:ROWS (with --relic view)
        else if (a == "--quest-panel-at") gQuestBoard = true, questPanelAt = (float)atof(next().c_str());
        else if (a == "--shot-at") shotAt = (float)atof(next().c_str());  // seconds after start instead of --frames
        else if (a == "--party") party = true;
        else if (a == "--party-auto") party = partyAuto = true;  // confirm at once
        else if (a == "--party-wait") partyWait = (float)atof(next().c_str());  // stand-in for teammates' receipts
        else if (a == "--screen") screenName=next();
        else if (a == "--party-room") partyRoom = 1;        // you host; teammates suggest and knock
        else if (a == "--party-guest") partyRoom = 2;       // you are a teammate; the host moves live
        else if (a == "--party-chosen") partyRoom = partyRoom ? partyRoom : 2, partyChosen = true;  // teammate after the host confirmed 永夜
        else if (a == "--party-invite") partyRoom = 2, gInvitePreview = true;  // teammate at the hub: the host opens 永夜
        else if (a == "--invite-open-at") inviteOpenAt = (float)atof(next().c_str());
        else if (a == "--relic") { relicKind = next(); gRelicMode = true; }
        else if (a == "--names") gNames = std::atoi(next().c_str());
        else if (a == "--relic-save") gRelicSaveAt = std::atoi(next().c_str());
        else if (a == "--relic-open-at") gRelicOpenAt = std::atoi(next().c_str());
        else if (a == "--relic-auto" && i + 1 < __argc) {   // UTF-8 (lines by their 简称 / text)
            const wchar_t* w = __wargv[++i]; char u[1024] = {};
            WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u - 1, nullptr, nullptr); relicAuto = u;
        }
        else if (a == "--relic-q" && i + 1 < __argc) {   // UTF-8 from the wide argument (arg() keeps ASCII only)
            const wchar_t* w = __wargv[++i]; char u[256] = {};
            WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u - 1, nullptr, nullptr); relicQuery = u;
        }
        else if (a == "--relic-typing") relicTyping = true;
        else if (a == "--relic-lines" && i + 1 < __argc) {
            const wchar_t* w = __wargv[++i]; char u[1024] = {};
            WideCharToMultiByte(CP_UTF8, 0, w, -1, u, sizeof u - 1, nullptr, nullptr); relicLines = u;
        }
        else if (a == "--relic-chips") relicChips = next();
        else if (a == "--relic-ime" && i + 1 < __argc) relicIme = __wargv[++i];
        else if (a == "--relic-pad") relicPad = next();
        else if (a == "--pad-script" || a == "--mouse-script") { const std::string t = next(); if (a == "--pad-script") ParsePadScript(t); else gMouseScript = t; }
        else if (a == "--guide") { gGuide = true; sscanf_s(next().c_str(), "%d:%u:%d", &gGuideStep, &gGuideSold, &gGuideMurk); }
        else if (a == "--tree") { treeSpec = next(); gTreePreview = true; }   // 天赋树: H:IMP:TO:FLY:LOW:ACT (IMP 1..4: 导入 a preview plan, TO its row; FLY 1: the 预设 window; LOW 1: 夜烬等级 1)
        else if (a == "--tree-node") gTreeNode = atoi(next().c_str());   //  (task copy only): the node card
        else if (a == "--tree-lit" || a == "--tree-view" || a == "--tree-swap") (a == "--tree-lit" ? gTreeLit : a == "--tree-view" ? gTreeView : gTreeSwap) = next();   // slot ids lit, comma list;  --tree-view Z:FX:FY zoom on that point of the tree's bounds (one branch: C1061)
        else if (a == "--plan-codes") planCodes = true;                       // print the preview plans' 方案码 and quit
        else if (a == "--relic-core") sscanf_s(next().c_str(), "%d:%d:%d:%d:%d", &preview_relic::wornEngine, &preview_relic::wornTunes, &preview_relic::wornTune[0], &preview_relic::wornTune[1], &preview_relic::wornTune[2]);   // the worn 核心遗物: engine, 调律 (yours and the first teammate's)
        else if (a == "--lottery") gLottery = 1;   // 命运轮盘 over the game frame, spinning again by itself
        else if (a == "--lottery-prize") gLotteryKey = atoi(next().c_str());  // next spin: 0..7
        else if (a == "--lottery-runes") lotRunes = uint32_t(atof(next().c_str()));     // runes held (default 250000)
        else if (a == "--lottery-spins") lotSpins = uint32_t(atoi(next().c_str()));     // spins already made this expedition
        else if (a == "--lottery-coupon") { gLottery = 1; lotCoupon = lotFree = 1; }    // opened by a 轮盘券: one free spin, then only 离开
        else if (a == "--lottery-spin-at") lotSpinAt = (float)atof(next().c_str());     // screenshots: press 转动 at T s
        else if (a == "--lottery-stop-at") lotStopAt = (float)atof(next().c_str());     // … 停下 at T s
        else if (a == "--lottery-skip-at") lotSkipAt = (float)atof(next().c_str());     // … 跳过 at T s
        else if (a == "--lottery-quick") lotQuick = true;   // 快速转动 ticked from the start
        else if (a == "--lan-host") gLanPreview = 1;   // 邀请队友 list with scripted LAN players
        else if (a == "--lan-guest") gLanPreview = 2;  // an invitation arrives; F9 accepts
        else if (a == "--lan-fail") lanFail = true;    // guest: the first join does not go through
        else if (a == "--lan-accept-at") lanAcceptAt = (float)atof(next().c_str());
        else if (a == "--lan-panel-at") lanPanelAt = (float)atof(next().c_str());  // host: <0 keeps the list closed
        else if (a == "--lan-invite-at") { const int row = atoi(next().c_str()); lanInvites.push_back({row, (float)atof(next().c_str())}); }
        else if (a == "--members") partyMembers = atoi(next().c_str());
        else if (a == "--party-self") partySelfScript = true;  // screenshots: a scripted suggestion of your own
        else if (a == "--party-accept-at") partyAcceptAt = (float)atof(next().c_str());  // screenshots: the host presses X on row 0
        else if (a == "--frames") frames = atoi(next().c_str());
        else if (a == "--mute") mute = true;   // screenshots: no sound
        else if (a == "--dump-lottery-sfx") {   // the wheel's sounds as WAVs into a folder, then exit
            const std::string out = next();
            for (int s = 0; s < int(LotSfx::Count); ++s) {
                const lottery_sfx::Clip c = lottery_sfx::Load(LotSfx(s));
                const lottery_sfx::Wave& w = c.pcm;
                std::ofstream f(out + "/" + std::to_string(s) + ".wav", std::ios::binary);
                const uint32_t bytes = uint32_t(w.size() * 2), rate = uint32_t(c.rate), rate2 = rate * 2, fmtLen = 16, riff = 36 + bytes;
                const uint16_t pcm = 1, ch = 1, align = 2, bits = 16;
                f.write("RIFF", 4); f.write((const char*)&riff, 4); f.write("WAVEfmt ", 8); f.write((const char*)&fmtLen, 4);
                f.write((const char*)&pcm, 2); f.write((const char*)&ch, 2); f.write((const char*)&rate, 4); f.write((const char*)&rate2, 4);
                f.write((const char*)&align, 2); f.write((const char*)&bits, 2); f.write("data", 4); f.write((const char*)&bytes, 4);
                for (float v : w) { const int16_t q = int16_t(std::clamp(v, -1.f, 1.f) * 32767); f.write((const char*)&q, 2); }
            }
            return 0;
        }
        else if (a == "--hosttest") hosttest = true;  // load EldenNR-Abyss.dll and let it hook this swapchain
        else if (a == "--hdr") hdr = true;
        else if (a == "--sortie") sortie = 1;
        else if (a == "--sortie-focus") sortie = 2;
        else if (a == "--native-sortie") sortie = 3;
        else if (a == "--solo-hint") soloHint = true, sortie = sortie ? sortie : 3;  // seamless multiplayer while alone: the banner
        else if (a == "--native-deep") sortie = 4;  // native list with 深夜 (ID 100) focused: depth strip
        else if (a == "--depth") deepDepth = atoi(next().c_str());
        else if (a == "--follow") deepFollow = true;  // party member: the room owner's depth, read-only
        else if (a == "--hud") hudPreview = true;
        else if (a == "--depart") departAt = (float)atof(next().c_str()), sortie = sortie ? sortie : 1;  // veil, seconds in
        else if (a == "--sy-curse") syCurse = next();  // 深渊 departure: one tier digit per curse
        else if (a == "--sy-depart") syDepart = atoi(next().c_str());  // 勇敢举动 departure: a fixed draw at this level, looping
        else if (a == "--sy-run") syRun = next();                               // in a 深渊 run with these tiers: K shows them
        else if (a == "--sy-run-brave") syRunBrave = atoi(next().c_str());      // ... 勇敢举动 at this level (a fixed draw)
        else if (a == "--sy-run-coop") syRunCoop = true;                        // a team: K asks whether to pause everyone
        else if (a == "--sy-run-pause") syRunPause = atoi(next().c_str());      // -1 no pause to be had, 0 running, 1 ours, 2 a teammate's
        else if (a == "--sy-run-press") syRunPress.push_back((float)atof(next().c_str()));   // press K at T s
        else if (a == "--sy-run-answer") { const std::string v = next(); const size_t c = v.find(':');
            syRunAnswer.push_back({(float)atof(v.substr(0, c).c_str()), c == std::string::npos ? 0 : atoi(v.substr(c + 1).c_str())}); }
        else if (a == "--sy-run-focus") syRunFocus = atoi(next().c_str());
        else if (a == "--sy-run-ask-focus") syRunAskFocus = atoi(next().c_str());
        else if (a == "--sy-hold") syHold = (float)atof(next().c_str());  // Duration of the veil during the hand-off.
        else if (a == "--sy-mouse") sscanf_s(next().c_str(), "%f,%f,%f", &gSyMouse[0], &gSyMouse[1], &gSyMouse[2]);   // shots: the mouse held here, a click at that frame
        else if (a == "--shenyuan") gShenyuanPage = true;
        else if (a == "--sy-tiers") gSyTiers = next();
        else if (a == "--sy-brave") gSyBrave = atoi(next().c_str());   // 勇敢举动 at this level
        else if (a == "--sy-bans") gSyBans = next();                   // ... with these bans (option indices, comma-separated)
        else if (a == "--sy-ban-pick") gSyBanPick = true;              // ... picking bans on the board
        else if (a == "--perf") gPerf = true;
        else if (a == "--no-mouse") gNoMouse = gPadOff = true;          // shots: ignore the desktop mouse (and the pad)
        else if (a == "--sy-focus") gSyFocus = atoi(next().c_str());
        else if (a == "--sy-best") gSyBest = atoi(next().c_str());              // highest cleared total (-1 = none)
        else if (a == "--sy-step") gSyStep = atoi(next().c_str());              // one step up on this curse (-1: 勇敢举动's level) ...
        else if (a == "--sy-step-at") gSyStepAt = (float)atof(next().c_str());  // ... this many seconds after opening
        else if (a == "--sy-plans") gSyPlans = atoi(next().c_str());            // the 方案 library open on this row
        else if (a == "--sy-dialog") gSyDialog = true;                          // the 踏入深渊 confirmation up
        else if (a == "--sy-party") gSyParty = atoi(next().c_str());            // N teammates besides you (you host)
        else if (a == "--sy-client") gSyClient = true;                          // ... you are the second member instead
        else if (a == "--sy-wish") gSyWish = true;                              // ... one teammate suggests a curse, one a whole set
        else if (a == "--sy-loop") gSyLoop = (float)atof(next().c_str());
        else if (a == "--sy-push") gSyPush = atoi(next().c_str());              // 手动强度
        else if (a == "--points") points = _strtoui64(next().c_str(),nullptr,10);
        else if (a == "--rankpage") rankPage = true;
        else if (a == "--walker") walkerPreview = true;  // 永夜漫步者 already unlocked
        else if (a == "--result") resultKind = next(), resultAt = (float)atof(next().c_str());  // win|rankup|fail1|fail2|fail3|quit <sec>
        else if (a == "--result-loop") resultLoop = true;  // replay win / rank-up / loss / quit (with --rankpage: the progress page)
        else if (a == "--bg") bgPak = next();  // tools/make_bg_pak.py output // hosttest: HDR10 swapchain (R10G10B10A2 + ST.2084)
    }
    if (planCodes) {
        std::ofstream o("plan-codes.txt");
        for (const auto& c : PreviewPlans()) o << c << '\n';
        return 0;
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    WNDCLASSEXW wc{sizeof(wc), CS_CLASSDC, WndProc, 0, 0, inst};
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.lpszClassName = L"AbyssPreview";
    RegisterClassExW(&wc);
    RECT r{0, 0, W, H};
    AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND hwnd = CreateWindowW(wc.lpszClassName, L"EldenNR 永夜预览  1-0 切换界面  F9 游戏过场  F10 完整过场", WS_OVERLAPPEDWINDOW, 40, 40,
                              r.right - r.left, r.bottom - r.top, nullptr, nullptr, inst, nullptr);

    if (hosttest) {
        SetEnvironmentVariableW(L"ELDENNR_ABYSS_PREVIEW_OPEN", L"1");  // the DLL polls real key state, so ask it to open directly
        if (!LoadLibraryW(L"EldenNR-Abyss.dll")) return 10;
        Sleep(1500);  // hooks are installed on the DLL's init thread
    }
    if (FAILED(D3D12CreateDevice(nullptr, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&gDev)))) return 1;
    D3D12_COMMAND_QUEUE_DESC qd{D3D12_COMMAND_LIST_TYPE_DIRECT};
    gDev->CreateCommandQueue(&qd, IID_PPV_ARGS(&gQueue));
    IDXGIFactory4* fac;
    CreateDXGIFactory1(IID_PPV_ARGS(&fac));
    DXGI_SWAP_CHAIN_DESC1 sd{};
    sd.Width = W;
    sd.Height = H;
    sd.Format = hdr ? DXGI_FORMAT_R10G10B10A2_UNORM : DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = kFrames;
    sd.SwapEffect = hosttest ? DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL : DXGI_SWAP_EFFECT_FLIP_DISCARD;
    IDXGISwapChain1* sc1;
    if (FAILED(fac->CreateSwapChainForHwnd(gQueue, hwnd, &sd, nullptr, nullptr, &sc1))) return 2;
    sc1->QueryInterface(IID_PPV_ARGS(&gSwap));
    sc1->Release();
    if (hdr) gSwap->SetColorSpace1(DXGI_COLOR_SPACE_RGB_FULL_G2084_NONE_P2020);
    fac->Release();

    D3D12_DESCRIPTOR_HEAP_DESC hd{D3D12_DESCRIPTOR_HEAP_TYPE_RTV, kFrames};
    gDev->CreateDescriptorHeap(&hd, IID_PPV_ARGS(&gRtvHeap));
    UINT inc = gDev->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_RTV);
    for (int i = 0; i < kFrames; ++i) {
        gRtv[i].ptr = gRtvHeap->GetCPUDescriptorHandleForHeapStart().ptr + i * inc;
        gDev->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&gAlloc[i]));
    }
    CreateRtvs();
    gDev->CreateCommandList(0, D3D12_COMMAND_LIST_TYPE_DIRECT, gAlloc[0], nullptr, IID_PPV_ARGS(&gCl));
    gCl->Close();
    gDev->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&gFence));
    gEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);

    if (hosttest) {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        MSG m{};
        for (int frame = 0; m.message != WM_QUIT; ++frame) {
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); }
            UINT bi = gSwap->GetCurrentBackBufferIndex();
            WaitFence(gFrameFence[bi]);
            gAlloc[bi]->Reset();
            gCl->Reset(gAlloc[bi], nullptr);
            D3D12_RESOURCE_BARRIER b{};
            b.Transition.pResource = gBack[bi];
            b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
            b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
            b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
            gCl->ResourceBarrier(1, &b);
            const float clear[4] = {0.35f, 0.30f, 0.22f, 1};  // "game" frame (PQ-encoded when --hdr)
            gCl->ClearRenderTargetView(gRtv[bi], clear, 0, nullptr);
            std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
            gCl->ResourceBarrier(1, &b);
            gCl->Close();
            ID3D12CommandList* l[] = {gCl};
            gQueue->ExecuteCommandLists(1, l);
            gSwap->Present(1, 0);
            gQueue->Signal(gFence, ++gFenceVal);
            gFrameFence[bi] = gFenceVal;
            if (!shot.empty() && frame >= std::max(frames, 3)) {
                WaitFence(gFenceVal);
                Sleep(50);
                SaveBackbuffer(gBack[bi], shot.c_str());  // FLIP_SEQUENTIAL keeps the presented contents
                break;
            }
        }
        return 0;
    }

    std::wstring dir = ModuleDir(nullptr);
    OverlayCore core;
    std::wstring ini = shot.empty() ? dir + L"\\EldenNR-Abyss.ini" : L"";  // screenshots never touch saved state
    struct PresetSampleFile {
        std::wstring path;
        ~PresetSampleFile(){if(!path.empty())DeleteFileW(path.c_str());}
    } sampleFile;
    if(presetsSample){
        // Keep both interactive samples and screenshots away from the normal preferences.
        wchar_t path[MAX_PATH]{};
        if(!GetTempFileNameW(dir.c_str(),L"pre",0,path))return 17;
        sampleFile.path=ini=path;
        for(int slot=1;slot<=2;++slot){
            wchar_t section[40];swprintf_s(section,L"EldenNRAbyssPreset%d",slot);
            WritePrivateProfileStringW(section,L"Saved",slot==1?L"2000-01-01 09:00":L"2000-01-01 10:00",ini.c_str());
            for(size_t i=0;i<abyss::kOptionCount;++i){
                int value=0;
                if(slot==1){if(i<4)value=12-int(i)*2;if(i==8)value=-3;if(i==11)value=-2;if(i==18)value=1;}
                else value=abyss::kOptions[i].boostCap?-2:abyss::MaxLayer(i);
                wchar_t key[32],v[16];swprintf_s(key,L"Layer%zu",i);swprintf_s(v,L"%d",value);
                WritePrivateProfileStringW(section,key,v,ini.c_str());
            }
        }
    }
    core.fontScaleOverride = fontScaleArg;
    core.rl.SetTextSize(textScaleArg);
    if (!core.Init(hwnd, gDev, gQueue, kFrames, DXGI_FORMAT_R8G8B8A8_UNORM, dir, ini)) {
        if(shot.empty())MessageBoxA(hwnd, core.error.c_str(), "Abyss UI preview", MB_ICONERROR);
        else {std::ofstream error(shot+".error.txt");error<<core.error;}
        return 3;
    }
    PreviewParamMemory spInput,correctInput;
    ParamPatcher param;
    bool sampleBaseline=false;
    if(!paramDir.empty()){
        const std::filesystem::path p(paramDir);
        if(!spInput.Load(p/L"SpEffectParam.param")||!correctInput.Load(p/L"ChaosMatchingCorrectParam.param")||
           !param.AttachForTest(spInput.Span(),correctInput.Span()))return 12;
        core.ui.baseline=param.Baseline();
    }else{
        // Preview-only sample captured from the local third-layer PARAM row
        // 877003. No PARAM files or invented live game values are packaged.
        auto& b=core.ui.baseline;
        b.ready=true;b.sourceRow=877003;b.correctionGroup=7700;
        b.health=1.758;b.toughness=1.0;
        b.attack.fill(2.195);b.resistance.fill(1.0);
        b.resistanceDirection.fill(1);
        sampleBaseline=true;
    }
    core.ui.client=client;
    core.ui.cursorCap=cursorCap;
    if(haveLayers)core.ui.layers=requestedLayers;
    if (!bgPak.empty()) {
        std::wstring w(bgPak.begin(), bgPak.end());
        if (core.sprites.Load(w, gDev, gQueue, core.heap)) core.backdrop = "PREVIEW_BG";
    }
    SortieState sortieState;
    sortieState.visible = sortie > 0;
    sortieState.nighterReady = true; // explicit preview fixture, not a gameplay probe
    sortieState.deepNightConfirmed = true;
    sortieState.effectsReady = core.ui.baseline.ready;
    sortieState.nativeCount = 19;
    sortieState.nativeSel = 18;
    sortieState.nativeEntry=sortie>=3;sortieState.nativeAbyssSelected=sortie==3;
    sortieState.nativeSelectedId=sortie==3?3000:100;
    sortieState.nativeDetailSuppressed=sortie==3;
    sortieState.deepDepth=std::clamp(deepDepth,1,5);sortieState.deepDepthFollow=deepFollow;
    core.ui.onDeepDepth=[&](int depth){sortieState.deepDepth=depth;};
    if (sortie == 2) core.ui.DebugSortieFocus(kModeWalk);
    if (departAt >= 0) {
        core.ui.DebugDepart(departAt);
        sortieState.depart = 1;
    }
    for (int m = 0; m < kModeCount; ++m) {
        core.ui.points[m] = points;
        core.ui.walker[m] = walkerPreview;
    }
    auto makeResult=[&](const std::string& kind,uint64_t before){
        RankResult r;
        r.mode = core.ui.mode;
        r.layers=core.ui.layers;
        r.victory=kind=="win"||kind=="rankup";
        r.abandoned=kind=="quit";
        r.stage=kind=="fail2"?2:kind=="fail3"?3:1;
        r.score=abyss::DifficultyPoints(r.layers);
        r.earned=r.victory?abyss::WinPoints(r.layers):0;
        // rankup: start half a win below the next tier so the count crosses it
        if(kind=="rankup"&&!walkerPreview){const uint64_t top=abyss_rank::LevelCeil(abyss_rank::Level(before));before=top>r.earned/2?top-r.earned/2:0;}
        r.before=before;
        r.after=abyss::AddPoints(r.before,r.earned);
        r.walkerBefore = walkerPreview;
        r.walkerAfter = walkerPreview || abyss_rank::ReachesWalker(r.after);
        return r;
    };
    bool resultPreview = !resultKind.empty() || resultLoop;
    if (!resultKind.empty()) {
        const RankResult r=makeResult(resultKind,points);
        if (rankPage) core.ui.DebugRankPage(r, resultAt);
        else if (gSettleIntro) { gIntroResult = r; gIntroPending = true; }   // after the camera's overlay
        else core.ui.DebugResult(r, resultAt);  // nothing else opens; the banner sits over the game frame
    }
    if (!relicPad.empty()) {
        unsigned short pb[RelicUI::kPadBinds]{};
        size_t at = 0;
        for (int i = 0; i < RelicUI::kPadBinds && at <= relicPad.size(); ++i) {
            const size_t end = std::min(relicPad.find(',', at), relicPad.size());
            pb[i] = padname::BitOf(relicPad.substr(at, end - at).c_str()); at = end + 1;
        }
        core.rl.SetPadBinds(pb);
    }
    if (!relicKind.empty()) {   // 遗物 with a stand-in Core: 抽取 results / 词条池 / 获得的遗物 over the result screen
        // settle[:N:SCROLL:MX:MY] (获得的遗物: N of them, scrolled, the mouse)
        int setN = 12; float setSc = 0, setMx = -1, setMy = -1;
        const bool settle = relicKind.rfind("settle", 0) == 0;
        if (settle) sscanf_s(relicKind.c_str(), "settle:%d:%f:%f:%f", &setN, &setSc, &setMx, &setMy);
        gRelicSettleN = settle ? setN : 0;
        float lookX = -1, lookY = -1; int lookSocket = -1;   // look:MX:MY[:SOCKET] (装备, the mouse)
        if (relicKind.rfind("look", 0) == 0) sscanf_s(relicKind.c_str(), "look:%f:%f:%d", &lookX, &lookY, &lookSocket);
        {   // sum:SCROLL:MX:MY:SET / look:MX:MY:SOCKET:SET (SET 1: the copies set)
            float f[3]; int s = 0, set = 0;
            if (relicKind.rfind("sum", 0) == 0) sscanf_s(relicKind.c_str(), "sum:%f:%f:%f:%d", f, f + 1, f + 2, &set);
            if (relicKind.rfind("look", 0) == 0) sscanf_s(relicKind.c_str(), "look:%f:%f:%d:%d", f, f + 1, &s, &set);
            preview_relic::wornSet = set;
        }
        preview_relic::recastDemo = relicKind.rfind("recast", 0) == 0;   // 重铸
        preview_relic::Seed(settle || relicKind.rfind("view", 0) == 0, settle ? setN : 0);
        core.rl.DebugBind(reinterpret_cast<void*>(&preview_relic::Poll), reinterpret_cast<void*>(&preview_relic::Request));
        if (core.yy.progress.build[9].Empty()) {   //  保存为方案 on 装备: 送葬者's 天赋 as --relic plan has it
            core.yy.progress.best = 9; core.yy.progress.embers = PreviewEmbers(); core.yy.progress.build[9] = PreviewTree(9, 6);
        }
        core.rl.onCurrentTree = [&core](int h, yongye::Build& b) { b = core.yy.progress.build[h]; return !b.Empty(); };
        if (relicKind.rfind("view", 0) == 0) { core.rl.DebugPeers(reinterpret_cast<void*>(&preview_relic::Peers)); core.rl.DebugStats(reinterpret_cast<void*>(&preview_relic::Stats));
            gRecordBoard = true; core.recordPeer = preview_record::Peer;   // 记录: everyone's 记录 on 查看's second page
            RelicUI::debugName = [](uint64_t id) {   // Steam names, one with a character our font lacks (酱)
                return std::string(id == 0 ? "酱油" : id % 2 ? "佐伊小姐可爱捏" : "Alter Ego"); };
            //  天赋: your 送葬者 (two presets, the build now none of them) and the teammates' trees; view:…:TAB:SELECT (选角)
            using namespace yongye;
            Progress& p = core.yy.progress;
            p.best = 9; p.embers = PreviewEmbers();
            uint32_t seed = 0x9E3779B9u;
            auto grow = [&](int h, int form, int points) {
                p.build[h] = Build{};
                if (form > 0 && kFormRoot[h] >= 0 && CanChoose(p, h, kFormRoot[h], form) == Why::Ok) Choose(p, h, kFormRoot[h], form);
                for (int pass = 0; pass < 60 && p.Spent(h) < points; ++pass)
                    for (int id = HeroFrom(h); id < HeroTo(h) && p.Spent(h) < points; ++id) {
                        seed = seed * 1664525u + 1013904223u;
                        if ((seed >> 28) < 6 || IsPickRoot(id)) continue;
                        if (const Choice* c = ChoiceIn(p.DefAt(h, id))) { const int k = int((seed >> 8) % c->count); if (CanChoose(p, h, id, k) == Why::Ok) Choose(p, h, id, k); }
                        else if (CanAdd(p, h, id) == Why::Ok) Add(p, h, id);
                    }
                return p.build[h];
            };
            preview_relic::treeBuild[0] = grow(1, 0, 30);
            preview_relic::treeBuild[1] = grow(3, 0, 24);
            core.yy.presets[9][0] = {true, grow(9, 1, 30)};
            core.yy.presets[9][1] = {true, grow(9, 2, 26)};
            core.yy.presets[9][2] = {};
            grow(9, 1, 22);
            core.rl.DebugTreePeers(reinterpret_cast<void*>(&preview_relic::TreePeers));
            int vk = 0, vtab = 0, vsel = 0; float vx = 0, vy = 0;
            if (sscanf_s(relicKind.c_str(), "view:%d:%f:%f:%d:%d", &vk, &vx, &vy, &vtab, &vsel) >= 5 && vsel) { preview_relic::head.inRun = 0; core.rl.DebugSelect(true); gSelectPreview = true; }
        }
        if (settle) {
            if (!gSettleTeam.empty() || gSettleIntro) core.rl.SetSettleMode(0);   //  设置 结算动画 (off by default): these show it
            if (!gSettleTeam.empty()) { core.rl.SetSettleRun(PreviewSettleRun(gSettleTeam)); core.rl.onMeter_ = [] { OutputDebugStringA("SETTLE_METER\n"); }; }
            if (!gSettleTeam.empty()) core.rl.onKudos_ = [](uint64_t) { return !gSettleKudosOff; };   //  the meter's answer
            if (gSettleIntro) core.rl.ShowMvpIntro();
            else PreviewOpenTeam(core.rl);
            core.rl.DebugSettleMarks(gSettleMarks); core.rl.DebugSettleScroll(setSc);
            if (gSettleTeam.find("p1") != std::string::npos) core.rl.DebugSettlePage(1); if (setMx >= 0) core.rl.DebugMouse(setMx, setMy);
        }
        else {
            if (gGuide && gGuideStep < 0) core.rl.DebugGuideDue(gGuideSold, gGuideMurk);
            core.rl.Open(); core.rl.DebugSkipIntro(); core.rl.DebugTab(gGuide ? 0 : 2);
            if (!relicRecord.empty()) { int tab = 0, rows = 0; float mx = -1, my = -1; sscanf_s(relicRecord.c_str(), "%d:%d:%f:%f", &tab, &rows, &mx, &my); core.rl.DebugRecord(tab, rows); if (mx >= 0) core.rl.DebugMouse(mx, my); }   //  TAB:ROWS[:MX:MY] (the 潜在能力 tip)
            if (!relicAuto.empty() || !relicLines.empty() || !relicBan.empty() || !relicStar.empty()) {   //  --relic-auto (before pull: its draw is marked by them);  --relic-lines;  --relic-ban
                std::vector<int> lists[5]; int need[5] = {1, 1, 1, 1, 1};
                std::vector<std::pair<std::vector<int>, int>> more[2];   //  組合 past the first: E,E:N;E,E:N
                std::vector<int> must[5]; std::vector<std::vector<int>> moreMust[2];   //  E! = 必须
                const size_t slash = relicAuto.find('/');
                // one 组合: E,E,…:N (E: an id, a 简称 or text; * every pool line a 抽取 can roll, -E leaves one out)
                auto parse = [&](const std::string& part, std::vector<int>& v, int& nd, std::vector<int>& mu) {
                    const size_t colon = part.find(':');
                    const std::string ids = part.substr(0, colon);
                    if (colon != std::string::npos) nd = std::atoi(part.c_str() + colon + 1);
                    for (size_t p = 0; p < ids.size();) {
                        const size_t q = std::min(ids.find(',', p), ids.size());
                        std::string tok = ids.substr(p, q - p);
                        p = q + 1;
                        if (tok.empty()) continue;
                        relic::BuildEffects();
                        if (tok == "*") {
                            for (int e = 1; e < int(relic::kEffects.size()); ++e)
                                if (relic::kEffects[e].pick && relic::kEffects[e].pool && relic::kEffects[e].kind != relic::Kind::Tune) v.push_back(e);
                            continue;
                        }
                        const bool drop = tok[0] == '-', req = tok.back() == '!';
                        if (drop) tok.erase(0, 1);
                        if (req) tok.pop_back();
                        if (tok.empty()) continue;
                        int found = -1;
                        if (tok[0] >= '0' && tok[0] <= '9') found = std::atoi(tok.c_str());
                        else
                            for (int e = 1; e < int(relic::kEffects.size()); ++e)   // a line's 简称 or its text
                                if ((relic::kEffects[e].tag && tok == relic::kEffects[e].tag) || tok == relic::kEffects[e].text) { found = e; break; }
                        if (found < 0) continue;
                        if (drop) v.erase(std::remove(v.begin(), v.end(), found), v.end());
                        else if (std::find(v.begin(), v.end(), found) == v.end()) v.push_back(found);   // * then E!: once
                        if (req && !drop) mu.push_back(found);
                    }
                };
                for (int s = 0; s < 5; ++s) {
                    std::string part = s == 4 ? relicStar : s == 3 ? relicBan : s == 2 ? relicLines : s ? (slash == std::string::npos ? "" : relicAuto.substr(slash + 1)) : relicAuto.substr(0, slash);
                    if (s < 2)
                        for (size_t semi = part.find(';'); semi != std::string::npos; semi = part.find(';')) {
                            const size_t next = part.find(';', semi + 1);
                            const std::string one = part.substr(semi + 1, next == std::string::npos ? std::string::npos : next - semi - 1);
                            more[s].push_back({{}, 1});
                            moreMust[s].emplace_back();
                            parse(one, more[s].back().first, more[s].back().second, moreMust[s].back());
                            part.erase(semi, next == std::string::npos ? std::string::npos : next - semi);
                        }
                    parse(part, lists[s], need[s], must[s]);
                }
                core.rl.DebugAuto(lists[0], lists[1], need[0], need[1]);
                for (int s = 0; s < 2; ++s) for (auto& [v, nd] : more[s]) core.rl.DebugCombo(s, v, nd);
                for (int s = 0; s < 2; ++s) {
                    core.rl.DebugMust(3 + s, 0, must[s]);
                    for (size_t j = 0; j < moreMust[s].size(); ++j) core.rl.DebugMust(3 + s, int(j) + 1, moreMust[s][j]);
                }
                if (relicComboAt >= 0) core.rl.DebugComboAt(relicComboAt / 10, relicComboAt % 10);
                if (relicFavFilter) core.rl.DebugFavFilter();
                if (!relicLines.empty()) { core.rl.DebugLines(lists[2], need[2]); core.rl.DebugMust(0, 0, must[2]); }
                if (!relicBan.empty()) core.rl.DebugBan(lists[3]);
                if (!relicStar.empty()) core.rl.DebugStar(lists[4]);
            }
            if (!relicStarTrip.empty()) {   //  收藏 through settings.ini's text and back
                relic::BuildEffects();
                const std::string report = core.rl.DebugStarRoundTrip();
                FILE* f = nullptr;
                if (fopen_s(&f, relicStarTrip.c_str(), "wb") == 0 && f) { fwrite(report.data(), 1, report.size(), f); fclose(f); }
                ExitProcess(report.size() >= 5 && report.compare(report.size() - 5, 5, "PASS\n") == 0 ? 0 : 1);
            }
            if (!relicDrawTrip.empty()) {   //  排除 / 自动标记 through settings.ini's text and back
                relic::BuildEffects();
                const std::string report = core.rl.DebugDrawRoundTrip();
                FILE* f = nullptr;
                if (fopen_s(&f, relicDrawTrip.c_str(), "wb") == 0 && f) { fwrite(report.data(), 1, report.size(), f); fclose(f); }
                ExitProcess(report.size() >= 5 && report.compare(report.size() - 5, 5, "PASS\n") == 0 ? 0 : 1);
            }
            if (!relicChips.empty()) { int c = -1, g = -1; sscanf_s(relicChips.c_str(), "%d:%d", &c, &g); core.rl.DebugPickChips(c, g); }
            if (!relicIme.empty()) nametext::Compose() = relicIme;
            if (relicKind == "pull") core.rl.DebugPull(10, 30.f, 0);
            else if (relicKind.rfind("row:", 0) == 0) { int k = 0, tab = 0; sscanf_s(relicKind.c_str(), "row:%d:%d", &k, &tab); core.rl.DebugHero(9); core.rl.DebugTab(tab); core.rl.DebugRow(k); }   // v40: row:K[:TAB] the k-th of the list chosen (its 详情 / 强化)
            else if (relicKind == "export") {   //  导出: the page, its toast up; --relic-export: its text to a file (the clipboard is left alone)
                core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugMouse(4.f, 4.f); core.rl.DebugToast("已复制遗物列表"); core.rl.DebugHold(.6f, 8);
                if (!relicExport.empty()) {
                    core.rl.DebugFilterFav(false);
                    const std::string text = core.rl.ExportText();
                    FILE* f = nullptr;
                    if (fopen_s(&f, relicExport.c_str(), "wb") == 0 && f) { fwrite(text.data(), 1, text.size(), f); fclose(f); }
                    ExitProcess(text.empty() ? 1 : 0);
                }
            }
            else if (relicKind == "clean") { core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugClean(); }   // v40: 清理非常规
            else if (relicKind.rfind("favpick", 0) == 0) {   //  favpick:N[:DONE[:T[:FAVFILTER[:CORE]]]] 卖出's 喜爱 side, N chosen (-1 全选); DONE 1 喜爱 2 取消喜爱, T s in
                int n = -1, done = 0, ff = 0, cm = 0; float t = 0; sscanf_s(relicKind.c_str(), "favpick:%d:%d:%f:%d:%d", &n, &done, &t, &ff, &cm);
                core.rl.DebugTab(0); core.rl.DebugHero(9); if (ff) core.rl.DebugFilterFav(); if (cm) { core.rl.DebugSocket(6); core.rl.DebugCore(preview_relic::wornEngine, 0); }
                core.rl.DebugMouse(4.f, 4.f); core.rl.DebugFavPick(n, done, t);
            }
            else if (relicKind == "sellall") { core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugKeepOne(relicKeep); core.rl.DebugSellAll(); core.rl.DebugMouse(4.f, 4.f); }   //  卖出 + 全选 (--relic-keep: 每种留一件)
            else if (relicKind.rfind("pool", 0) == 0) { int c = -1, g = -1; sscanf_s(relicKind.c_str(), "pool:%d:%d", &c, &g); core.rl.DebugPool(c, g); }
            // equip[:socket[:info]] / upgrade / lines[:row] / view
            else if (relicKind.rfind("corefav", 0) == 0) {   // corefav:ROW[:T[:MOUSE]] the 核心遗物 view, keys on ROW; T >= 0: 喜爱 it, T s in; MOUSE: over its star
                int row = 0, ms = 0; float t = -1; sscanf_s(relicKind.c_str(), "corefav:%d:%f:%d", &row, &t, &ms);
                core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugSocket(6); core.rl.DebugCore(preview_relic::wornEngine, row);
                if (ms) core.rl.DebugMouse(1782.f, 600.f + 92.f * row + 42.f); else core.rl.DebugMouse(4.f, 4.f);
                if (t >= 0) core.rl.DebugCoreFav(t);
            }
            else if (relicKind.rfind("coresell", 0) == 0) {   // coresell:N[:CONFIRM[:ROW]] the 核心遗物 view in 卖出, N chosen (CONFIRM 1 the check, 2 sold)
                int n = 0, cf = 0, row = 0; sscanf_s(relicKind.c_str(), "coresell:%d:%d:%d", &n, &cf, &row);
                core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugSocket(6); core.rl.DebugCore(preview_relic::wornEngine, row); core.rl.DebugMouse(4.f, 4.f);
                if (cf == 2) core.rl.DebugSellFx(n, .2f);   // sold, .2 s into its show
                else if (n >= 0) core.rl.DebugSell(n);
                if (cf == 1) core.rl.DebugConfirm();
            }
            else if (relicKind.rfind("equip", 0) == 0) { int s = -1, inf = 0, foc = 0; sscanf_s(relicKind.c_str(), "equip:%d:%d:%d", &s, &inf, &foc); core.rl.DebugTab(0); core.rl.DebugHero(9); if (s >= 0) core.rl.DebugSocket(s); if (inf) core.rl.DebugInfo(inf - 1); if (foc) core.rl.DebugKeysOn(foc); }   //  FOCUS: 1 器皿 row, 2 保存为方案
            else if (relicKind.rfind("upgrade", 0) == 0) {   // upgrade[:FILTERROW[:WORN[:VESSEL[:HOVER]]]] (送葬者; the 筛选 panel,
                int fr = -1, worn = 0, ves = 0, hov = 0;                       // 已装备 on, another vessel chosen, the mouse on 强化)
                sscanf_s(relicKind.c_str(), "upgrade:%d:%d:%d:%d", &fr, &worn, &ves, &hov);
                core.rl.DebugHero(9); core.rl.DebugVessel(ves); core.rl.DebugTab(1);
                if (worn) core.rl.DebugFilterWorn();
                core.rl.DebugRow(2); core.rl.DebugTarget(5);
                if (hov) core.rl.DebugMouse(890.f, 772.f); else core.rl.DebugMouse(4.f, 4.f);
                if (fr >= 0) core.rl.DebugFilterPanel(fr);
            }
            else if (relicKind.rfind("look", 0) == 0) { core.rl.DebugTab(0); core.rl.DebugHero(9); if (lookSocket >= 0) core.rl.DebugSocket(lookSocket); core.rl.DebugMouse(lookX, lookY); }
            else if (relicKind.rfind("tip", 0) == 0) { int row = 0; sscanf_s(relicKind.c_str(), "tip:%d", &row); core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugRow(0); core.rl.DebugMouse(1300.f, 841.f + 30.f * row); }
            else if (relicKind.rfind("settings", 0) == 0) { int row = 0, cap = 0; sscanf_s(relicKind.c_str(), "settings:%d:%d", &row, &cap); core.rl.DebugHero(9); { const bool o[RelicUI::kPrefs] = {false, true, false, false}; core.rl.SetPrefs(o); } core.rl.DebugSetting(row, cap); core.rl.DebugMouse(4.f, 4.f); { char g[8]{}; if (GetEnvironmentVariableA("RELIC_GUARD_MINE", g, 8)) core.rl.SetGuardIni(atoi(g)); } }   //  防误卖 shots
            else if (relicKind.rfind("fx:", 0) == 0) {   // motion review: fx:WHAT:T
                char what[24]{}; float t = 0;
                sscanf_s(relicKind.c_str(), "fx:%23[^:]:%f", what, unsigned(sizeof what), &t);
                const std::string w = what;
                core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugMouse(4.f, 4.f);
                if (w == "open") { core.rl.Close(); core.rl.Open(); core.rl.DebugHold(t, 1); }
                else if (w == "close") { core.rl.DebugClose(); core.rl.DebugHold(t, 1); }
                else if (w == "tab") { core.rl.DebugTab(3); core.rl.DebugTabFrom(0); core.rl.DebugHold(t, 2); }
                else if (w == "filter") { core.rl.DebugFilterPanel(0); core.rl.DebugHold(t, 4); }
                else if (w == "pick") { core.rl.DebugCondPick(0, 2); core.rl.DebugHold(t, 4); }
                else if (w == "confirm") { core.rl.DebugSell(3); core.rl.DebugConfirm(); core.rl.DebugHold(t, 4); }
                else if (w == "sigil") { core.rl.DebugTab(2); core.rl.DebugSigil(); core.rl.DebugHold(t, 4); }
                else if (w == "toast") { core.rl.DebugToast("已登记成“喜爱”。"); core.rl.DebugHold(t, 8); }
                else if (w == "equip") core.rl.DebugEquipFx(8, t);
                else if (w == "unequip") core.rl.DebugEquipFx(0, t);
                else if (w == "sell") core.rl.DebugSellFx(3, t);
                else if (w == "fav") core.rl.DebugFav(8, t);
                else if (w == "up") { core.rl.DebugTab(1); core.rl.DebugRow(0); core.rl.DebugTarget(5); core.rl.DebugUpgradeNow(t); }
                else if (w == "pull") { core.rl.DebugTab(2); core.rl.DebugPull(10, t, 0); }
            }
            else if (relicKind.rfind("view:", 0) == 0) {   // view:MEMBER:MX:MY (查看, a teammate, the mouse);:TAB:SELECT:PICK:TILE
                int k = 0, tab = 0, sel = 0, pick = -1, tile = -1; float mx = 4, my = 4;
                sscanf_s(relicKind.c_str(), "view:%d:%f:%f:%d:%d:%d:%d", &k, &mx, &my, &tab, &sel, &pick, &tile);
                core.rl.DebugMember(k); core.rl.DebugMouse(mx, my); core.rl.DebugViewTab(tab);
                if (pick >= 0) core.rl.DebugPick(pick);
                if (tile >= 0) core.rl.DebugTreeTile(tile);
                if (k < 0) { core.rl.DebugMember(0); core.rl.Close(); gSelectPreview = true; if (k == -2) core.rl.DebugWorldMap(true); }   //  view:-1:…:1 选角 / view:-2:…:0 the map, 查看 closed (its key hint)
            }
            else if (relicKind.rfind("sum", 0) == 0) {   // sum:SCROLL:MX:MY (遗物带来的效果 scrolled, the mouse on a total)
                float sc = 0, mx = 4, my = 4; sscanf_s(relicKind.c_str(), "sum:%f:%f:%f", &sc, &mx, &my);
                core.rl.DebugTab(0); core.rl.DebugHero(9); core.rl.DebugSumScroll(sc); core.rl.DebugMouse(mx, my);
            }
            else if (relicKind.rfind("pick:", 0) == 0) { int k = 0, row = 1, srt = 0; sscanf_s(relicKind.c_str(), "pick:%d:%d:%d", &k, &row, &srt); core.rl.DebugTab(k >= 3 ? 2 : 0); core.rl.DebugHero(9); core.rl.DebugPickSort(srt != 0); core.rl.DebugCondPick(k, row); core.rl.DebugMouse(4.f, 4.f); if (!relicQuery.empty() || relicTyping || relicComboAt >= 0) core.rl.DebugPickQuery(relicQuery, relicTyping); }   //  a 组合 chosen: its first ticked line in view
            else if (relicKind.rfind("plan", 0) == 0) {   //  方案: plan:SEL:NAMING:MX:MY:WEB (the mouse on a socket shows its lines; WEB 1: the 2nd / 3rd as the site's 网页 / 收藏 rows)
                //  套用到: …:WEB:TO:VESSEL:TREE:ROW (TO 1: the panel, that 器皿 / 天赋 card chosen, the keys on ROW 0 遗物 1 天赋)
                int sel = 0, naming = 0, web = 0, to = 0, toV = 0, toT = 0, toRow = 0, save = 0; float mx = 4, my = 4;   //  SAVE 1: 保存当前's dialog (2: a name typed)
                sscanf_s(relicKind.c_str(), "plan:%d:%d:%f:%f:%d:%d:%d:%d:%d:%d", &sel, &naming, &mx, &my, &web, &to, &toV, &toT, &toRow, &save);
                core.yy.progress.best = 9; core.yy.progress.embers = PreviewEmbers();   // 送葬者's 天赋: two presets and a build in use
                core.yy.presets[9][0] = {true, PreviewTree(9, 2)};
                core.yy.presets[9][1] = {true, PreviewTree(9, 5)};
                core.yy.presets[9][2] = {};
                core.yy.progress.build[9] = PreviewTree(9, 6);
                core.rl.onApplyTree = [&core](int h, const yongye::Build& b) { return core.yy.UseBuild(h, b); };   // the game's hook (dll_main) without the 出击 refresh
                core.rl.onCurrentTree = [&core](int h, yongye::Build& b) { b = core.yy.progress.build[h]; return !b.Empty(); };
                std::vector<std::string> codes = PreviewPlans();
                std::string site;
                if (web == 2 && !codes.empty()) site = "m\t" + codes[0] + "\tx\n";   //  WEB 2: an own plan the site has (已上传)
                else if (web && codes.size() >= 3) {
                    site = "m\t" + codes[1] + "\t不倒翁 · 网页改版\nf\t" + codes[2] + "\t夜王速通 · 绝招流\n";
                    codes.resize(1);
                }
                core.rl.DebugHero(9); core.rl.DebugPlans(codes, sel, site);
                if (naming) core.rl.DebugPlanRename("夜王速通");
                if (to >= 2) core.rl.DebugPlanApply(toV, toT);   // TO 2: 套用 at once (the toast); 3: then the panel again (what the cards hold now)
                if (to == 1 || to == 3) core.rl.DebugPlanTo(toV, toT, toRow);
                if (save) core.rl.DebugPlanSave(save == 2 ? "Boss 速攻" : nullptr);
                core.rl.DebugMouse(mx, my);
            }
            if (gGuide && gGuideStep >= 0) core.rl.DebugGuide(gGuideStep, gGuideSold, gGuideMurk);   //  新手引导
            else if (relicKind.rfind("lines", 0) == 0) { int row = 1; sscanf_s(relicKind.c_str(), "lines:%d", &row); core.rl.DebugTab(3); core.rl.DebugHero(9); core.rl.DebugLineRow(row); core.rl.DebugMouse(4.f, 4.f); if (!relicQuery.empty() || relicTyping) core.rl.DebugLineQuery(relicQuery, relicTyping); }
            if (relicKind.rfind("recastfx:", 0) == 0) {   // 重铸 (own if: the chain above is long): recastfx:K:PICK:T the k-th on 强化 recast (its first line to PICK), T s into the sweep
                int k = 0, pick = 2; float t = .3f; sscanf_s(relicKind.c_str(), "recastfx:%d:%d:%f", &k, &pick, &t);
                core.rl.DebugHero(9); core.rl.DebugTab(1); core.rl.DebugRow(k); core.rl.DebugRecastNow(pick, t); core.rl.DebugMouse(4.f, 4.f);
            } else if (relicKind.rfind("recast", 0) == 0) {   // recast:K:FOCUS:PICK the k-th on 强化 (FOCUS -1: no dialog), the keys on its FOCUS-th line, at PICK (-1 as it is)
                int k = 0, focus = 0, pick = -1; sscanf_s(relicKind.c_str(), "recast:%d:%d:%d", &k, &focus, &pick);
                core.rl.DebugHero(9); core.rl.DebugTab(1); core.rl.DebugRow(k); if (focus >= 0) core.rl.DebugRecast(focus, pick); core.rl.DebugMouse(4.f, 4.f);
            }
        }
    }
    if (gOddsPreview) {   //  出征设置: closed with Q it opens again (the preview has nothing under it)
        int v[6 + lords::kLords];   // PAGE ROW COL ON TIER SEL, then a level per entry (lord_model.h's order)
        std::fill(std::begin(v), std::end(v), -1);
        v[0] = 0; v[2] = 0; v[4] = 1; v[5] = 0;
        { int n = 0; for (const char* p = gOddsSpec.c_str(); *p && n < int(std::size(v)); ++n) { v[n] = atoi(p); p = strchr(p, ':'); if (!p) break; ++p; } }
        const int pg = v[0], row = v[1], col = v[2];
        if (v[3] >= 0) core.od.terrain.on = uint8_t(v[3]);
        core.od.terrain.tier = uint8_t(std::clamp(v[4], 0, 3));
        for (int i = 0; i < lords::kLords; ++i) if (v[6 + i] >= 0) core.od.lords.level[i] = uint8_t(std::min(v[6 + i], 4));
        core.od.DebugSelect(std::clamp(v[5], 0, lords::kLords - 1));
        core.od.Open(); core.od.DebugSkipIntro(); core.od.DebugPage(pg);
        if (row >= 0) core.od.DebugFocus(row, col);
    }
    if (gTrainingPreview) {   //  训练场: closed with Q it opens again
        int v[16] = {0, 0, -2, -1, 0, -1, -1, -1, 1, 0, 0, 0, 0, 0, -1, 0};   // 最新
        { int n = 0; for (const char* p = gTrainingSpec.c_str(); *p && n < int(std::size(v)); ++n) { v[n] = atoi(p); p = strchr(p, ':'); if (!p) break; ++p; } }
        auto& tr = core.tr;
        tr.preview = true;
        tr.DebugHeld(v[11]);
        tr.Open(); tr.DebugSkipIntro(); tr.DebugPage(v[0]);
        if (v[10] || v[12]) tr.DebugFilter(v[10], v[12]);
        if (!gTrainingQuery.empty() && v[3] < 0) tr.DebugQuery(gTrainingQuery.c_str());
        tr.DebugRow(v[1]);
        if (v[0] == 0) tr.DebugWeapon(v[4], v[5], v[6], v[7], v[14]);
        if (v[0] == 3) tr.DebugEnemy(std::clamp(v[8], 1, 5), std::clamp(v[9], 0, 5));
        if (v[0] == 2 && v[9]) tr.DebugLevel(v[9]);
        if (v[3] >= 0) { tr.DebugPick(v[3]); if (v[13]) tr.DebugFilter(v[13]); if (!gTrainingQuery.empty()) tr.DebugQuery(gTrainingQuery.c_str()); }
        if (v[15]) tr.DebugSort(true);
        if (v[2] == -1) tr.DebugList(); else if (v[2] == -3) tr.DebugSubFocus(); else if (v[2] >= 0) tr.DebugPanel(v[2]);
        if (!gTrainingToast.empty()) tr.DebugToast(gTrainingToast.c_str(), .3f);
    }
    if (gTreePreview) {   //  天赋树 page: 送葬者 with two presets and a build in use (as --relic plan)
        int th = 9, imp = 0, to = -1, fly = 0, low = 0, act = 0, save = 0, sel = -1, col = 1; long long emb = -1;   // ACT 1: 导入 at once (the toast, the tree after); EMB: 夜烬 (the game's test points write 99999)
        float smx = -1, smy = -1;   //  SAVE 1..3: 保存为方案 over the page (2 遗物 off, 3 天赋 off), SMX / SMY its mouse; IMP 9: 导入 from the button, SEL / COL the plan picked
        sscanf_s(treeSpec.c_str(), "%d:%d:%d:%d:%d:%d:%lld:%d:%d:%d:%f:%f", &th, &imp, &to, &fly, &low, &act, &emb, &save, &sel, &col, &smx, &smy);
        gTreeHero = th;
        if (gGuide && gGuideStep < 0) core.yy.DebugGuideDue();   //  新手引导
        core.yy.Open(); core.yy.DebugSkipIntro(); core.yy.DebugTab(1);
        core.yy.progress.best = low ? 9 : yongye::MaxLayers(); core.yy.progress.embers = low ? 0 : PreviewEmbers();
        core.yy.presets[9][0] = {true, PreviewTree(9, 2)};
        core.yy.presets[9][1] = {true, PreviewTree(9, 5)};
        core.yy.presets[9][2] = {};
        core.yy.progress.build[9] = low ? yongye::Build{} : PreviewTree(9, 6);
        if (emb >= 0) core.yy.progress.embers = emb;
        core.yy.DebugHero(th);
        if (fly >= 100) core.yy.DebugFly(YongyeUI::kFlyChoice, fly - 100, std::max(to % 100, 0)), to >= 100 ? core.yy.DebugLean(to / 100 - 1) : void();   // TO 100 * (card + 1) + row; FLY 100+slot = that pick's option list, TO its row
        else if (fly) { core.yy.DebugFly(YongyeUI::kFlyPreset, 0, 0); if (fly >= 10) core.yy.DebugDelArm(fly - 10); }   // FLY 10+row = its 删除 pressed once
        const std::vector<std::string> codes = PreviewPlans();
        {   // relic_ui's stand-in Core (保存为方案's relics) and the 方案 library (导入's list)
            preview_relic::Seed(false, 0);
            core.rl.DebugBind(reinterpret_cast<void*>(&preview_relic::Poll), reinterpret_cast<void*>(&preview_relic::Request));
            core.rl.onCurrentTree = [&core](int h, yongye::Build& b) { b = core.yy.progress.build[h]; return !b.Empty(); };
            auto more = [](const char* name, int seed) { plan::Plan p; p.hero = 9; p.name = name; p.tree = true; p.build = PreviewTree(9, seed); return plan::Encode(p); };
            const std::vector<std::string> own = {codes[0], codes[1], codes[2], more("开荒 · 稳妥加点", 7)};
            const std::string site = "m\t" + more("Boss 速攻 · 网页改版", 8) + "\tBoss 速攻 · 网页改版\n"
                                   + "f\t" + more("大佬配置 · 速杀", 9) + "\t大佬配置 · 速杀\n"
                                   + "f\t" + more("送葬者 · 稳健流", 5) + "\t送葬者 · 稳健流\n";
            core.rl.DebugPlans(own, -1, site);
        }
        if (imp >= 1 && imp <= int(codes.size())) core.yy.DebugImport(codes[imp - 1], to);
        if (imp == 9) core.yy.ImportOpen(std::string(), false);
        if (sel >= 0) core.yy.DebugImportPick(sel, col);
        if (act) core.yy.DebugImportDo();
        if (save) {
            core.rl.DebugSaveOver(9, save == 2 ? 0 : -1, save == 3 ? 0 : -1);
            if (smx >= 0) core.rl.DebugMouse(smx, smy);
        }
        if (gGuide && gGuideStep >= 0) core.yy.DebugGuide(gGuideStep);   //  新手引导
        gTreeKeep = core.yy.progress.build[th];   //  --tree-swap T:* puts it back
        if (!gTreeLit.empty()) {   //  (task copy only)
            yongye::Build b{}; size_t at = 0;
            while (at < gTreeLit.size()) { const int id = atoi(gTreeLit.c_str() + at); { const size_t e = gTreeLit.find_first_of(",=", at); if (id >= 0 && id < yongye::kSlotTotal) b.v[id] = e != std::string::npos && gTreeLit[e] == '=' ? yongye::Rank(atoi(gTreeLit.c_str() + e + 1)) : 1; } const size_t k = gTreeLit.find(',', at); if (k == std::string::npos) break; at = k + 1; }
            core.yy.progress.build[th] = b;
        }
        if (gTreeNode >= 0) { core.yy.DebugNode(gTreeNode); core.yy.DebugHover(gTreeNode); }
        if (!gTreeView.empty()) { float z = 1.6f, fx = .5f, fy = .5f; sscanf_s(gTreeView.c_str(), "%f:%f:%f", &z, &fx, &fy); core.yy.DebugLook(z, fx, fy); }
    }
    if (gNames & 1) {
        core.yy.presetName[9][0] = "Boss速攻"; core.yy.presetName[9][1] = "夜王 · 绝招流";
        core.yy.vesselName[9][0] = "速攻流"; core.yy.vesselName[9][2] = "Tanky";
    }
    if (gNames & 2) { core.yy.DebugNaming(1, "夜王速"); core.rl.DebugVesselNaming("速攻"); }
    if (gForgeShot < 0 && gPickShot < 0 && gTossHint < 0 && gReroll <= 0 && gLoadingTip < 0 && !gLoadingSim && !gShenyuanPage && !gQuestBoard && !gRecordBoard && !sortie && !hudPreview && syRun.empty() && !syRunBrave && !resultPreview && !gLottery && !credits && relicKind.empty() && !gTreePreview) core.ui.Open();
    if(haveLayers)core.ui.layers=requestedLayers;
    core.ui.DebugSetFocus(focus);
    if (!shot.empty()) core.ui.DebugSkipIntro();
    if (soloHint) core.ui.ShowSortieHint("房间里只有你一个人，多人模式会一直等队友。一个人玩请把无缝模式改成单人再出击。");
    if (dialog) core.ui.DebugOpenDialog();
    core.ui.onCommit = [](const abyss::Layers& value) { OutputDebugStringA(("EldenNR Abyss difficulty=" + std::to_string(abyss::DifficultyPoints(value)) + "\n").c_str()); return true; };
    // ready check (here the empty frame) takes over when it ends, then the settings reopen.
    uint64_t partyGeneration = 0; ULONGLONG partyCommitAt = 0, partyReleasedAt = 0;
    if (party) {
        core.ui.deferCommitVeil = true; core.ui.commitVeil = false;
        core.ui.onCommit = [&](const abyss::Layers&) { core.ui.SetHandoffGeneration(++partyGeneration); partyCommitAt = GetTickCount64(); return true; };
        SetWindowTextW(hwnd, L"永夜预览 · 联机队长：选好难度按出击确认，等队友约 3.5 秒后渐隐（深灰底＝游戏画面）");
        if (partyAuto) { core.ui.DebugSkipIntro(); core.ui.DebugSetFocus(int(abyss::kOptionCount)); core.ui.DebugOpenDialog(); }
    }
    // --sy-still: 深渊's 出击 hand-off as dll_main does it, the board drawn by curseStill underneath: 1 the host's
    // waiting screen until the stand-in receipts (--party-wait s), 2 solo: the veil, then the board with its status line
    if (gSyStill) {
        core.ui.curseStill = [&core](ImDrawList* d, ImVec2 sc, float a, float dim) { core.sy.DrawStill(d, sc, a, dim); };
        core.ui.curseReveal = [&core](ImDrawList* d, ImVec2 sc, const shenyuan::Tiers& t, float life, float a) { core.sy.DrawReveal(d, sc, t, life, a); };
        core.ui.curseRevealSeconds = [&core](const shenyuan::Tiers& t) { return core.sy.RevealSeconds(t); };
        if (!gSyTiers.empty()) core.sy.tiers = shenyuan::TiersFromDigits(gSyTiers.c_str());
        abyss_curse::Spec spec{}; spec.on = true; spec.tiers = core.sy.tiers;
        core.ui.deferCommitVeil = true; core.ui.commitVeil = gSyStill != 1;
        core.ui.SetHandoffGeneration(++partyGeneration);
        party = true; if (gSyStill == 1) partyCommitAt = GetTickCount64();
        core.ui.AdoptCommit(spec);
        SetWindowTextW(hwnd, gSyStill == 1 ? L"深渊预览 · 组队房主按出击后（深灰底＝游戏画面）" : L"深渊预览 · 单人出击，30 秒后游戏还没接手");
    }
    // 永夜 party room: everyone but you is scripted (see preview_party_sim.h).
    PreviewPartySim partySim;
    if (partyRoom) {
        const std::wstring avatars = dir + L"\\preview_party.pak";
        if (GetFileAttributesW(avatars.c_str()) != INVALID_FILE_ATTRIBUTES) core.sprites.Load(avatars, gDev, gQueue, core.heap);
        if (!core.ui.Visible() && !gInvitePreview) core.ui.Open();
        partySim.chosen = partyChosen;
        if (gVote.on) partyMembers = gVote.party;
        partySim.Init(core, gDev, gQueue, partyRoom == 2, partyMembers ? partyMembers : (partyRoom == 2 ? 4 : 5), partySelfScript);
        if (gInvitePreview) { if (!gVote.on) partySim.InviteScript(); core.ui.DebugClearPresentation(); }
        if (shot.empty() && !gInvitePreview) partySim.t = -1.f;   // a live window: a moment to look around before the room wakes up
        if (partyAcceptAt >= 0) core.ui.DebugSetFocus(0);
        SetWindowTextW(hwnd, partyChosen ? (gInvitePreview ? L"永夜预览 · 队友：房主已确认永夜，右上方会有提示，F9（手柄 L3+R3）打开看看（深灰底＝游戏画面）"
                                                           : L"永夜预览 · 队友：房主已确认永夜，还能看、提建议、附议；F 或 准备出发 直接准备，Esc 返回（房主和其他队友是脚本）")
                           : gInvitePreview ? L"永夜预览 · 队友：房主打开永夜后右上方会出现，F9（手柄 L3+R3）打开，再按一次或 Esc 收起（深灰底＝游戏画面）"
                             : partyRoom == 2 ? L"永夜预览 · 联机队友：← → 给房主提建议，X 附议，R 撤回，F 催房主（房主和其他队友是脚本）"
                                              : L"永夜预览 · 联机房主：队友会提建议、催你出击；X 采纳，V 驳回（队友都是脚本）");
        if (gVote.on) SetWindowTextW(hwnd, gVote.silent ? L"作弊检测预览 · 房主" : gVote.self ? L"修改器投票预览 · 被检测到的玩家（队友是脚本，看完会重播）"
                                                      : L"修改器投票预览 · 队友：F9（手柄 L3+R3）或点卡片投「请离」，不投就是留下（其他队友是脚本，看完会重播）");
    }
    if(presetTab)core.ui.DebugPresetTab(focus);
    // LAN invitations: every other player is scripted (see preview_lan_sim.h).
    PreviewLanSim lanSim;
    if (gLanPreview) {
        const std::wstring avatars = dir + L"\\preview_party.pak";
        if (GetFileAttributesW(avatars.c_str()) != INVALID_FILE_ATTRIBUTES) core.sprites.Load(avatars, gDev, gQueue, core.heap);
        core.ui.DebugClearPresentation();
        lanSim.Init(core, gDev, gQueue, gLanPreview == 1, lanFail);
        for (const auto& [row, at] : lanInvites) lanSim.AutoInvite(row, at);
        SetWindowTextW(hwnd, gLanPreview == 1 ? L"局域网邀请预览 · 房主：F10 打开或收起列表，↑↓ 选人，Enter 或点击邀请（其他玩家都是脚本）"
                                              : L"局域网邀请预览 · 队友：右上方收到邀请，F9（手柄 L3+R3）或点击接受（深灰底＝游戏画面）");
    }
    // 命运轮盘: a stand-in for Core. Same odds (装备 白20 蓝18 紫10 金4 · 能力 蓝15 紫8 金3 · 道具22);
    // a spin costs (n + 1) x 33333 runes and is answered ~120 ms after 转动.
    uint32_t lotterySeed = GetTickCount() | 1u, lotAnswered = 0, lotStatus = 0, lotPendingId = 0;
    ULONGLONG lotPendingAt = 0;
    auto lotPrice = [&] { return (lotSpins + 1) * 33333u; };
    auto lotteryRoll = [&] {
        lotterySeed = lotterySeed * 1664525u + 1013904223u;
        int prize = gLotteryKey;
        if (prize < 0 || prize > 7) {
            static const int w[8] = {20, 18, 10, 4, 15, 8, 3, 22};
            int roll = int((lotterySeed >> 8) % 100u);
            for (prize = 0; prize < 7 && roll >= w[prize]; ++prize) roll -= w[prize];
        }
        gLotteryKey = -1;
        core.ui.StartLottery(LotteryPrize(prize), lotterySeed >> 4);
    };
    // the game's menu sounds for the UI cues (sounds\*.wav beside the exe), as dll_main.cpp maps them in game
    static preview_sound::Player sound;
    if (!mute && sound.Init(dir + L"\\sounds") && sound.Loaded())
        core.ui.onCue = [](AbyssUiCue cue) {
            using P = preview_sound::Player;
            switch (cue) {
            case AbyssUiCue::Navigate: case AbyssUiCue::LayerChange: case AbyssUiCue::PageSwitch: sound.Play(P::Cursor); break;
            case AbyssUiCue::Confirm: case AbyssUiCue::SecondConfirm: sound.Play(P::Decide); break;
            case AbyssUiCue::Cancel: sound.Play(P::Back); break;
            default: break;
            }
        };
    if (core.ui.onCue) core.od.onCue = core.ui.onCue;   //  出征设置: the same menu sounds
    if (core.ui.onCue) core.tr.onCue = core.ui.onCue;   //  训练场
    static lottery_sfx::Player lotterySfx;
    if (gLottery && !mute && lotterySfx.Init(.6f))   // the wheel's own sounds, as in game (lottery_volume 60)
        core.ui.onLotterySfx = [](LotSfx s, float gain, float pitch) { lotterySfx.Play(s, gain, pitch); };
    if (gLottery) {
        core.ui.DebugClearPresentation();
        if (!shot.empty()) lotterySeed = 12345u;
        static uint32_t nextId = 0;
        core.ui.onLotterySpin = [&] { lotPendingId = ++nextId; lotPendingAt = GetTickCount64(); return lotPendingId; };
        core.ui.onLotteryReveal = [&](LotteryPrize) { lotStatus = 5; };
        core.ui.SetLotteryQuick(lotQuick);
        core.ui.OpenLottery();
        SetWindowTextW(hwnd, L"命运轮盘预览 · Enter/点击 转动 · 转动中 Enter 停下、Esc 跳过 · Esc 离开（O 重新打开）· 1-8 指定下一次：白装 蓝装 紫装 金装 蓝能力 紫能力 金能力 道具");
    }
    static const char* scenes[]={"settings-enemy","settings-player","sortie",
        "confirm","confirm-cancel","confirm-pressed","result","points","rankup",
        "entry","depart-game","depart-full"};
    auto activateScene=[&](int scene){
        if(scene<0||scene>=12)return;
        core.ui.DebugClearPresentation();
        core.ui.SetFullDeparturePreview(scene==11);
        sortie=0;sortieState.visible=false;sortieState.nativeEntry=false;
        sortieState.nativeAbyssSelected=false;sortieState.nativeSelectedId=-1;
        sortieState.nativeDetailSuppressed=false;sortieState.depart=0;
        resultPreview=false;rankPage=false;hudPreview=false;
        if(scene==0||scene==1||scene==3||scene==4||scene==5){
            core.ui.Open();
            core.ui.DebugSkipIntro();
            core.ui.DebugSetFocus(scene==1?8:0);
            if(scene>=3){core.ui.DebugOpenDialog();core.ui.DebugDialogFocus(scene==4?1:0);
                if(scene==5)core.ui.DebugDialogPressed();}
        }else if(scene==2||scene==9){
            sortie=scene==9?3:2;sortieState.visible=true;
            sortieState.nativeEntry=scene==9;sortieState.nativeAbyssSelected=scene==9;
            sortieState.nativeSelectedId=scene==9?3000:100;
            sortieState.nativeDetailSuppressed=scene==9;
            if(scene==2)core.ui.DebugSortieFocus(0);
        }else if(scene>=6&&scene<=8){
            RankResult r{};r.layers=core.ui.layers;r.mode=core.ui.mode;r.settled=true;r.victory=true;
            r.before=scene==8?9998:points;
            r.earned=abyss::WinPoints(r.layers);
            r.after=abyss::AddPoints(r.before,r.earned);
            r.walkerBefore=scene==8?false:walkerPreview;
            r.walkerAfter=abyss_rank::ReachesWalker(r.after);
            resultPreview=true;rankPage=scene==6;
            if(rankPage)core.ui.DebugRankPage(r,2.f);
            else core.ui.DebugResult(r,3.f);
        }else{
            sortie=1;sortieState.visible=true;sortieState.depart=1;
            if(scene==10&&shot.empty()&&departAt<0)core.ui.DebugDepartLoop(5.f);
            else core.ui.DebugDepart(departAt>=0?departAt:0.f);
        }
    };
    int activeScene=-1;
    // --result-loop: win, rank-up, loss and quit in turn, each played through with a short gap (window title names it).
    static const char* const kLoopKinds[]={"win","rankup","fail1","quit"};
    static const wchar_t* const kLoopTitles[]={L"永夜结算预览 · 胜利",L"永夜结算预览 · 胜利并升级",L"永夜结算预览 · 失败",L"永夜结算预览 · 中途离开"};
    int loopIndex=0;bool loopIdle=true;ULONGLONG loopMark=GetTickCount64();
    if(!screenName.empty()){
        for(int i=0;i<12;++i)if(screenName==scenes[i]){activeScene=i;break;}
        if(activeScene<0)return 15;
        activateScene(activeScene);
    }
    if (!syCurse.empty()) {
        core.ui.curse.on = true;
        for (size_t i = 0; i < syCurse.size() && i < core.ui.curse.tiers.size(); ++i) core.ui.curse.tiers[i] = std::min(syCurse[i] - '0', 3);
    }
    if (syDepart > 0) {   // the in-game hand-off: the veil holds syHold s, the reveal on the same callbacks as dll_main
        uint32_t seed = uint32_t(syDepart * 7919);
        core.ui.curse.on = true; core.ui.curse.brave = true;
        core.ui.curse.tiers = shenyuan::BraveDraw(syDepart, true, [&](int k) { seed = seed * 1103515245u + 12345u; return int((seed >> 8) % uint32_t(k)); });
        core.ui.curseReveal = [&](ImDrawList* dl, ImVec2 sc, const shenyuan::Tiers& t, float life, float a) { core.sy.DrawReveal(dl, sc, t, life, a); };
        core.ui.curseRevealSeconds = [&](const shenyuan::Tiers& t) { return core.sy.RevealSeconds(t); };
        sortie = 1; sortieState.visible = true; sortieState.depart = 1;
        core.ui.DebugDepartLoop(syHold);
    }

    abyss_curse::Spec runSpec{};
    if (!syRun.empty()) {
        runSpec.on = true;
        runSpec.tiers = shenyuan::TiersFromDigits(syRun.c_str());
        if (gSyPush >= 0) runSpec.push = gSyPush;   // 手动强度
    }
    if (syRunBrave > 0) {
        uint32_t seed = uint32_t(syRunBrave * 7919);
        runSpec.on = true; runSpec.brave = true;
        runSpec.tiers = shenyuan::BraveDraw(syRunBrave, !syRunCoop, [&](int k) { seed = seed * 1103515245u + 12345u; return int((seed >> 8) % uint32_t(k)); });
    }
    int runPause = syRunPause, runWish = -1; ULONGLONG runWishAt = 0;
    size_t runPressed = 0, runAnswered = 0;
    if (runSpec.on) {
        gRunPreview = true;
        core.sy.debugPauseBanner = true;
        if (syRunFocus >= 0) core.sy.DebugRunFocus(syRunFocus, syRunAskFocus);
        char title[256];
        sprintf_s(title, "深渊 本局诅咒预览 · 深渊 %d · %d 项%s · K 打开／关闭 · 方向键或鼠标选择 · Esc 关闭 · P 模拟队友暂停／继续",
                  shenyuan::Level(shenyuan::Total(runSpec.tiers)), shenyuan::CurseCount(runSpec.tiers), syRunCoop ? " · 联机" : " · 单人");
        wchar_t wide[256]{};
        MultiByteToWideChar(CP_UTF8, 0, title, -1, wide, 256);
        SetWindowTextW(hwnd, wide);
    }
    if (sortie == 4) SetWindowTextW(hwnd, deepFollow ? L"深夜深度预览 · 队友：跟随房主，不能调整（灰色是游戏画面的占位）"
                                                    : L"深夜深度预览 · ← → 或点菱形调整（灰色是游戏画面的占位）");
    ShowWindow(hwnd, shot.empty() ? SW_SHOW : SW_SHOWNOACTIVATE);
    XINPUT_STATE padPrev{};
    if (dragArg[0] >= 0) core.rl.DebugMouse(-1.f, -1.f);   // --drag: the relic page follows the scripted mouse
    int frame = 0;
    const ULONGLONG startTick = GetTickCount64();
    if (credits) {
        core.ui.Close();
        if (mute) core.credits.musicGain = [] { return 0.f; };   // screenshots: no music box
        core.credits.Open(creditsLive);
        core.credits.Skip(creditsSkip);
        SetWindowTextW(hwnd,L"Abyss · 致谢（按住空格 / A 加速，Esc / B 退出）");
    }
    MSG msg{};
    while (msg.message != WM_QUIT) {
        if (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
            continue;
        }
        if(gRequestedScene>=0){activeScene=gRequestedScene;gRequestedScene=-1;activateScene(activeScene);}
        if(resultLoop&&activeScene<0){
            const ULONGLONG now=GetTickCount64();
            auto next=[&]{
                const RankResult r=makeResult(kLoopKinds[loopIndex],points);
                if(rankPage)core.ui.DebugPageReplay(r);else core.ui.ShowResult(r);
                SetWindowTextW(hwnd,kLoopTitles[loopIndex]);loopIndex=(loopIndex+1)%4;loopIdle=false;loopMark=now;
            };
            if(rankPage){  // the page has no end of its own: 6.5 s shown, 0.7 s faded out
                if(loopIdle&&now-loopMark>=700)next();
                else if(!loopIdle&&now-loopMark>=6500){loopIdle=true;loopMark=now;}
            }else if(!core.ui.ResultActive()){
                if(!loopIdle){loopIdle=true;loopMark=now;}
                else if(now-loopMark>=800)next();
            }
        }
        gIn.shift=(GetAsyncKeyState(VK_SHIFT)&0x8000)!=0;
        gIn.leftHeld=(GetAsyncKeyState(VK_LEFT)&0x8000)!=0;
        gIn.rightHeld=(GetAsyncKeyState(VK_RIGHT)&0x8000)!=0;
        {const bool fg=GetForegroundWindow()==hwnd;
         gIn.upHeld=fg&&((GetAsyncKeyState(VK_UP)|GetAsyncKeyState('W'))&0x8000)!=0;gIn.downHeld=fg&&((GetAsyncKeyState(VK_DOWN)|GetAsyncKeyState('S'))&0x8000)!=0;}
        gIn.mouseHeld=GetForegroundWindow()==hwnd&&(GetAsyncKeyState(VK_LBUTTON)&0x8000)!=0;
        if (dragArg[0] >= 0 && frame >= 20 && frame <= 60) {
            const float t = (frame - 20) / 40.f, s = std::min(W / 1920.f, H / 1080.f);
            gIn.mouse = {(W - 1920 * s) * .5f + (dragArg[0] + (dragArg[2] - dragArg[0]) * t) * s,
                         (H - 1080 * s) * .5f + (dragArg[1] + (dragArg[3] - dragArg[1]) * t) * s};
            gIn.click = frame == 20; gIn.mouseHeld = frame < 60; gIn.mouseMoved = true;
        }
        if (frame == gRelicSaveAt) core.rl.DebugPlanSave(nullptr);
        if (gRelicOpenAt > 1 && frame == 1) core.rl.Close();
        if (frame == gRelicOpenAt) core.rl.Open();
        if (gSyMouse[0] >= 0 && frame >= 10) {
            const float s = std::min(W / 1920.f, H / 1080.f);
            gIn.mouse = {(W - 1920 * s) * .5f + gSyMouse[0] * s, (H - 1080 * s) * .5f + gSyMouse[1] * s};
            gIn.mouseMoved = frame == 10 || frame == int(gSyMouse[2]) + 1; gIn.click = frame == int(gSyMouse[2]);
        }
        gIn.confirmHeld=GetForegroundWindow()==hwnd&&((GetAsyncKeyState(VK_SPACE)|GetAsyncKeyState(VK_RETURN))&0x8000)!=0;
        gPadRelic = &core.rl; gPadFrame = frame;
        static ImVec2 scriptAt{-1, -1};
        for (size_t p = 0; p < gMouseScript.size();) {
            int f = 0; float mx = 0, my = 0; char c = 0;
            if (sscanf_s(gMouseScript.c_str() + p, "%d:%f,%f%c", &f, &mx, &my, &c, 1) >= 3 && f == frame) { scriptAt = {mx, my}; gIn.mouseMoved = true; gIn.click = gIn.mouseHeld = c == 'c'; }
            const size_t e = gMouseScript.find(';', p); if (e == std::string::npos) break; p = e + 1;
        }
        if (scriptAt.x >= 0) gIn.mouse = scriptAt;
        PollPad(padPrev);
        if (pad) {gIn.padActive = true;gIn.padSony=padSony;}  // force pad glyphs in screenshots (left = no-op on the list)
        if (gLottery) {
            const ULONGLONG nowTick = GetTickCount64();
            const float t = float(nowTick - startTick) / 1000.f;
            if (lotPendingId && nowTick - lotPendingAt >= 120) {
                lotAnswered = lotPendingId; lotPendingId = 0;
                if (lotFree) { lotFree = 0; lotStatus = 1; lotteryRoll(); }
                else if (lotCoupon) lotStatus = 6;
                else if (lotRunes < lotPrice()) lotStatus = 2;
                else { lotRunes -= lotPrice(); ++lotSpins; lotStatus = 1; lotteryRoll(); }
            }
            if (gLotteryReopen && !core.ui.LotteryActive()) core.ui.OpenLottery();
            gLotteryReopen = false;
            if (lotSpinAt >= 0 && t >= lotSpinAt) { gIn.confirm = true; lotSpinAt = -1; }
            if (lotStopAt >= 0 && t >= lotStopAt) { gIn.confirm = true; lotStopAt = -1; }
            if (lotSkipAt >= 0 && t >= lotSkipAt) { gIn.back = true; lotSkipAt = -1; }
            core.ui.SetLotteryView({lotFree ? 0u : lotPrice(), lotRunes, lotSpins, lotAnswered, lotStatus, lotFree, lotCoupon});
        }
        if (gRelicMode) {
            if (gRelicReopen && !core.rl.Visible()) core.rl.Open();
            if (gSettleReopen && gRelicSettleN > 0 && !core.rl.Visible() && !core.rl.IntroOn()) {
                preview_relic::Seed(true, gRelicSettleN);
                if (gSettleIntro) { core.rl.ShowMvpIntro(); gIntroPending = true; }
                else { PreviewOpenTeam(core.rl); core.rl.DebugSettleMarks(gSettleMarks); }
            }
            if (gIntroPending && !core.rl.IntroOn()) {   // the camera is back: the result screen, its banner, 战绩
                gIntroPending = false;
                if (gSettleWait < 0) core.ui.DebugResult(gIntroResult, 0);   //  战绩 right after the shot: the banner comes with the result screen
                PreviewOpenTeam(core.rl); core.rl.DebugSettleMarks(gSettleMarks);
            }
            if (gSettleKudos && gTeamAt) {   //  the room's 赞: Alter Ego to you, 酱油 to Alter Ego, 酱油 to you
                const float k = float(GetTickCount64() - gTeamAt) / 1000.f;
                static int sent = 0;
                const struct { float at; uint64_t from, to; } kKudos[] = {{2.4f, 1002, 1001}, {3.6f, 1003, 1002}, {5.0f, 1003, 1001}};
                if (k < .1f) sent = 0;
                while (sent < 3 && k >= kKudos[sent].at) { core.rl.KudosIn(kKudos[sent].from, kKudos[sent].to); ++sent; }
            }
            if (gSettleGive >= 0 && gTeamAt && float(GetTickCount64() - gTeamAt) / 1000.f >= gSettleGive) { core.rl.DebugKudosGive(); gSettleGive = -1; }
            gRelicReopen = gSettleReopen = false;
        }
        if (gLanPreview) {
            static ULONGLONG lanTick = GetTickCount64();
            const ULONGLONG nowTick = GetTickCount64();
            lanSim.Tick(float(nowTick - lanTick) / 1000.f); lanTick = nowTick;
            if (lanPanelAt >= 0 && gLanPreview == 1 && lanSim.t >= lanPanelAt) { core.ui.OpenLanPanel(); lanPanelAt = -1; }
            if (lanAcceptAt >= 0 && lanSim.t >= lanAcceptAt) { gIn.invite = true; lanAcceptAt = -1; }
        }
        if (partyRoom) {
            static ULONGLONG partyTick = GetTickCount64();
            const ULONGLONG nowTick = GetTickCount64();
            partySim.Tick(float(nowTick - partyTick) / 1000.f, gIn); partyTick = nowTick;
            if (partyAcceptAt >= 0 && partySim.t >= partyAcceptAt) { gIn.second = true; partyAcceptAt = -1; }
            if (inviteOpenAt >= 0 && partySim.t >= inviteOpenAt) { gIn.invite = true; inviteOpenAt = -1; }
        }
        if (party) {
            const ULONGLONG now = GetTickCount64();
            if (partyAuto && frame == 3) gIn.confirm = true;  //  → 确定
            if (partyCommitAt && now - partyCommitAt >= ULONGLONG(partyWait * 1000)) {
                core.ui.ReleaseNativeHandoff(partyGeneration); partyCommitAt = 0; partyReleasedAt = now;
            }
        }
        const bool partyBusy = party && (core.ui.HandoffActive() || core.ui.LeaveActive() ||
                                         (partyReleasedAt && GetTickCount64() - partyReleasedAt < 2000));
        if (gShenyuanPage) {
            static ULONGLONG syOpenedAt = 0, syGoneAt = 0;
            const ULONGLONG nowSy = GetTickCount64();
            if (!core.sy.Visible()) {
                if (!syGoneAt) syGoneAt = nowSy;
                if (!syOpenedAt || nowSy - syGoneAt >= 600) {
                    core.sy.onCommit = [](const shenyuan::Tiers&, bool, int, int) { return true; };
                    core.sy.Open();
                    if (!gSyTiers.empty()) core.sy.tiers = shenyuan::TiersFromDigits(gSyTiers.c_str());
                    if (gSyPush >= 0) core.sy.DebugPush(gSyPush);
                    if (gSyBrave > 0) core.sy.DebugBrave(gSyBrave);
                    if (gSyBrave > 0 && (!gSyBans.empty() || gSyBanPick)) { int v[shenyuan::kBanMax]{}, n = 0; for (const char* p = gSyBans.c_str(); *p && n < shenyuan::kBanMax;) { v[n++] = atoi(p); while (*p && *p != ',') ++p; if (*p) ++p; } core.sy.DebugBans(shenyuan::CleanBans(v, n), gSyBanPick); }
                    if (gSyFocus != -99) core.sy.DebugRow(gSyFocus);
                    if (gSyBest != -2) { core.sy.bestTotal = gSyBest; core.sy.DebugNoTip(); }
                    if (gSyPlans >= 0) core.sy.DebugPlans(gSyPlans);
                    if (gSyDialog) core.sy.DebugDialog();
                    if (gSyParty > 0) {
                        static const char* names[] = {"夜行者", "白狼", "露米", "阿铁", "小葵"};
                        static const ImU32 cols[] = {IM_COL32(236, 200, 120, 255), IM_COL32(120, 200, 236, 255), IM_COL32(236, 130, 170, 255),
                                                     IM_COL32(150, 220, 140, 255), IM_COL32(200, 160, 250, 255), IM_COL32(240, 160, 110, 255)};
                        core.sy.party.clear();
                        for (int k = 0; k <= std::min(gSyParty, 5); ++k) {
                            ShenyuanUI::Member m;
                            const bool self = gSyClient ? k == 1 : k == 0;
                            m.name = self ? "我" : names[k % 5]; m.colour = cols[k]; m.self = self; m.focus = self ? -1 : (k * 7) % shenyuan::kOptionCount;
                            core.sy.party.push_back(m);
                        }
                        core.sy.client = gSyClient;
                        if (gSyWish && core.sy.party.size() > 2) {
                            const int other = gSyClient ? 2 : 1;
                            core.sy.suggestions.push_back({other, 3, 2, "", 1, 1});
                            ShenyuanUI::Suggestion s{gSyClient ? 0 : 2, shenyuan::kOptionCount, 0, "", 2, 1};
                            s.plan = shenyuan::PresetTiers(shenyuan::kPresets[2]); s.planName = "硬仗";
                            core.sy.suggestions.push_back(s);
                        }
                    }
                    syOpenedAt = nowSy; syGoneAt = 0;
                }
            } else if (static ULONGLONG stepped = 0; gSyStep != -99 && stepped != syOpenedAt && nowSy - syOpenedAt >= ULONGLONG(gSyStepAt * 1000)) {
                stepped = syOpenedAt; core.sy.DebugStep(gSyStep);
            } else if (gSyLoop > 0 && nowSy - syOpenedAt >= ULONGLONG(gSyLoop * 1000)) core.sy.Close();
        }
        if (gForgeShot < 0 && gPickShot < 0 && gTossHint < 0 && gReroll <= 0 && gLoadingTip < 0 && !gLoadingSim && !gShenyuanPage && activeScene<0 && !gQuestBoard && !gRecordBoard && !sortie && !hudPreview && !runSpec.on && !resultPreview && !partyBusy && !gInvitePreview && !gLanPreview && !gLottery && !credits && !gSelectPreview && !gTreePreview && !core.ui.Visible()) core.ui.Open();

        UINT bi = gSwap->GetCurrentBackBufferIndex();
        WaitFence(gFrameFence[bi]);
        gAlloc[bi]->Reset();
        gCl->Reset(gAlloc[bi], nullptr);
        D3D12_RESOURCE_BARRIER b{};
        b.Transition.pResource = gBack[bi];
        b.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
        b.Transition.StateBefore = D3D12_RESOURCE_STATE_PRESENT;
        b.Transition.StateAfter = D3D12_RESOURCE_STATE_RENDER_TARGET;
        gCl->ResourceBarrier(1, &b);
        // stand-in for the game frame underneath
        const float clear[4] = {0.10f, 0.11f, 0.13f, 1};
        gCl->ClearRenderTargetView(gRtv[bi], clear, 0, nullptr);
        gCl->OMSetRenderTargets(1, &gRtv[bi], FALSE, nullptr);
        HudState hudState;
        hudState.show = hudPreview;
        hudState.layers = core.ui.layers;
        if (!syCurse.empty()) hudState.curse = core.ui.curse;
        if (runSpec.on) {   // as dll_main fills it; the pause stands in for the damage meter's
            const float t = float(GetTickCount64() - startTick) / 1000.f;
            if (runPressed < syRunPress.size() && t >= syRunPress[runPressed]) { gIn.runList = true; ++runPressed; }
            if (runAnswered < syRunAnswer.size() && t >= syRunAnswer[runAnswered].first) {
                core.sy.DebugRunFocus(syRunFocus >= 0 ? syRunFocus : 0, syRunAnswer[runAnswered].second); gIn.confirm = true; ++runAnswered;
            }
            if (gRunTeammatePause) { gRunTeammatePause = false; runPause = runPause == 2 ? 0 : runPause == 0 ? 2 : runPause; }
            if (runWish >= 0 && GetTickCount64() >= runWishAt) {
                if (runWish == 1 && runPause == 0) runPause = 1;
                if (runWish == 0 && runPause == 1) runPause = 0;
                runWish = -1;
            }
            hudState.run.curse = runSpec; hudState.run.coop = syRunCoop; hudState.run.pause = runPause; hudState.run.key = "K";
        }
        hudState.rankPage = rankPage && (!resultLoop || !loopIdle);
        if (!gTreeSwap.empty() && float(GetTickCount64() - startTick) / 1000.f >= float(atof(gTreeSwap.c_str()))) {   // 星图: --tree-swap T:IDS
            yongye::Build b{};
            if (gTreeSwap.find('*') != std::string::npos) b = gTreeKeep;   // the build the preview started with
            else for (size_t at = gTreeSwap.find(':'); at != std::string::npos; at = gTreeSwap.find(',', at)) {
                ++at;
                const int id = atoi(gTreeSwap.c_str() + at);
                if (at < gTreeSwap.size() && id >= 0 && id < yongye::kSlotTotal) b.v[id] = 1;
            }
            core.yy.progress.build[gTreeHero] = b;
            gTreeSwap.clear();
        }
        if (gQuestBoard) {
            static bool panelPressed = false;
            const float t = float(GetTickCount64() - startTick) / 1000.f;
            if (questPanelAt >= 0 && !panelPressed && t >= questPanelAt) { gIn.questPanel = true; panelPressed = true; }
            preview_quest::Fill(t);
            hudState.quests = &preview_quest::board;
        }
        if (gRecordBoard) {   // the list opens at --record-at, then the tab and the scroll go in one key a frame
            static int step = 0; static int frames = 0;
            const float t = float(GetTickCount64() - startTick) / 1000.f;
            if (recordAt >= 0 && step == 0 && t >= recordAt) { gIn.recordPanel = true; step = 1; }
            else if (step >= 1 && ++frames > 2) {
                frames = 0;
                if (step - 1 < recordTab) { gIn.right = true; ++step; }
                else if (step - 1 - recordTab < recordScroll) { gIn.down = true; ++step; }
            }
            preview_record::Fill();
            hudState.record = &preview_record::board;
        }
        if (gVote.on) {   // 修改器投票: scripted teammates; F9 / L3+R3 / a click is your vote
            static ULONGLONG voteTick = GetTickCount64();
            const ULONGLONG nowTick = GetTickCount64();
            const float vdt = std::min(.1f, float(nowTick - voteTick) / 1000.f); voteTick = nowTick;
            auto& vs = gVote; vs.t += vdt;
            if (vs.stage == 0 && vs.t >= .6f) vs.stage = vs.silent ? 5 : vs.notice ? 4 : 1, vs.stageT = 0;
            if (vs.stage >= 4 && vs.stageT >= 9.f && shot.empty()) vs.Reset();
            vs.stageT += vdt;
            if (vs.stage == 1) {
                if (vs.castAt >= 0 && vs.t >= vs.castAt) { gIn.invite = true; vs.castAt = -1; }
                const int scripted = vs.self ? vs.Need() : vs.fail ? 0 : vs.Need() - 1;
                if (vs.others < scripted && vs.t >= vs.otherAt + 3.f * vs.others) { ++vs.others; ++vs.votes; }
                if (vs.votes >= vs.Need()) vs.stage = 2, vs.stageT = 0;
                else if (vs.stageT >= vs.total) vs.stage = 3, vs.stageT = 0;
            } else if (vs.stage >= 2 && vs.stageT >= 7.f && shot.empty()) vs.Reset();   // live window: again
            auto& v = hudState.vote;
            v.stage = vs.stage; v.self = vs.self; v.votes = vs.votes; v.need = vs.Need(); v.voted = vs.voted;
            v.total = vs.total; v.left = vs.stage == 1 ? std::max(0.f, vs.total - vs.stageT) : 0; v.pad = pad || gIn.padActive; v.key = "F9";
            const auto& pv = partySim.view;
            v.detail = vs.notice ? "sample.exe" : nullptr;
            v.target = vs.self ? pv.Self() : pv.count > 2 ? &pv.members[2] : pv.count > 1 ? &pv.members[1] : nullptr;
        }
        if (gInvitePreview) {
            static bool padLast = false;
            if (gIn.padActive) padLast = true; else if (gIn.invite || gIn.up || gIn.down || gIn.back || gIn.mouseMoved) padLast = false;
            auto& inv = hudState.invite;
            inv.hostOpen = partySim.hostOpen && !gVote.on; inv.chosen = partySim.chosen; inv.allowed = !core.ui.Visible(); inv.host = partySim.view.Host();
            inv.pad = pad || padLast;
        }
        if (gLanPreview) {
            static bool lanPadLast = false;
            if (gIn.padActive) lanPadLast = true; else if (gIn.invite || gIn.lanPanel || gIn.up || gIn.down || gIn.back || gIn.mouseMoved) lanPadLast = false;
            lanSim.view.pad = pad || lanPadLast; lanSim.view.key = "F9";
            hudState.lan = &lanSim.view;
        }
        {   // 记录's names: the game's atlas (record_names.h), the damage meter's serif face beside the build as in the game
            static record_names::Atlas atlas;
            static const std::vector<std::wstring> fonts = {ModuleDir(nullptr) + L"\\fonts\\"};
            std::string what;
            LARGE_INTEGER a0{}, a1{}, af{}; QueryPerformanceCounter(&a0);
            atlas.Frame(core.ui, core.sprites, gDev, gQueue, core.heap, ImVec2(float(W), float(H)), fonts, what);
            QueryPerformanceCounter(&a1); QueryPerformanceFrequency(&af);
            static double worst = 0; const double took = double(a1.QuadPart - a0.QuadPart) * 1000.0 / double(af.QuadPart); worst = std::max(worst, took);
            if (took > .3) { printf("record atlas frame %.3f ms drawn=%zu\n", took, atlas.Drawn()); fflush(stdout); }
            static size_t said = 0;
            if (!what.empty() || atlas.Drawn() != said) { said = atlas.Drawn(); printf("record names %s em=%d serif=%d drawn=%zu frame_worst_ms=%.3f ms_per_name=%.3f\n", what.c_str(), atlas.Em(), atlas.Serif(), said, worst, atlas.MsPerName()); fflush(stdout); }
        }
        for (const auto& n : core.rl.TakeNameWants()) {   // 查看's names, the game's way (dll_main RelicNameUpload), uploaded at once
            party_raster::Image im; char key[48]; sprintf_s(key, "RELIC_NAME_%zu", std::hash<std::string>{}(n));
            if (party_raster::Render(n, 44, true, im) && (core.sprites.Get(key) || core.sprites.AddRgba(key, UINT(im.w), UINT(im.h), im.rgba.data(), gDev, gQueue, core.heap)))
                core.rl.SetNameStrip(n, core.sprites.Get(key).tex, float(im.w), float(im.h), float(im.em));
        }
        LARGE_INTEGER pf0{}, pf1{}, pff{};
        if (gPerf) QueryPerformanceCounter(&pf0);
        gIn.ctrl = GetKeyState(VK_CONTROL) < 0;   //  (the game: PollInput's own key state)
        if (gTrainingPreview && !core.tr.Visible()) {   // Q closed it; open it again a moment later
            static ULONGLONG closedAt = 0;
            if (!closedAt) closedAt = GetTickCount64();
            else if (GetTickCount64() - closedAt > 600) { closedAt = 0; core.tr.Open(); }
        }
        if (gOddsPreview && !core.od.Visible()) {   // Q closed it; open it again a moment later
            static ULONGLONG closedAt = 0;
            if (!closedAt) closedAt = GetTickCount64();
            else if (GetTickCount64() - closedAt > 600) { closedAt = 0; core.od.Open(); }
        }
        core.tips.force = gLoadingTip;
        core.tips.simulate = gLoadingSim;
        core.tips.size = loadtips::ClampSize(gLoadingTipSize);
        if (gTossHint >= 0) {
            core.tossView = {sizeof(ally_toss_abi::View), 1, unsigned(gTossHint), 10};
            core.tossFresh = true;
            if (gTossPad) { gIn.padUsed = true; gIn.padSony = gTossPad == 2; }
        }
        if (gReroll > 0) {
            core.rerollView = {sizeof(ability_reroll_abi::View), 1, 1, gRerollPrice ? 0u : unsigned(gReroll), unsigned(gRerollCards), 0x1234u, 0, gRerollPrice};
            core.rerollFresh = true;
            if (gRerollPad) { gIn.padUsed = true; gIn.padSony = gRerollPad == 2; }
        }
        if (gForgeShot >= 0) { core.forgeView = {sizeof(forge_switch_abi::View), 7, unsigned(gForgeShot & 1), 1}; core.forgeFresh = true; }
        if (gPickShot >= 0) {
            auto& v = core.pickView; v = {}; v.version = 1; v.serial = 1; v.shown = 1; v.left = gPickShot == 1 ? 0 : gPickShot == 2 ? 1 : 1; v.grade = gPickShot == 3 ? 4 : 2;
            const char* n[3] = {"蓄力攻击时，刮起冰风暴", "蓄力攻击时，喷洒黑焰", gPickShot == 1 || gPickShot == 2 ? "蓄力攻击时，释放雷电" : "提升物理攻击力"};
            const std::uint32_t id[3] = {8880000, 8880200, gPickShot == 1 || gPickShot == 2 ? frame > 12 ? 8882100u : 8100000u : 8100000u};
            for (int i = 0; i < 3; ++i) { v.affix[i] = id[i]; strcpy_s(v.name[i], n[i]); }
            if ((gPickShot == 1 || gPickShot == 2) && frame > 12) { v.version = 2; v.rolled = 3; v.rolls = 1; }
            else if (gPickShot == 1 || gPickShot == 2) { ++v.left; strcpy_s(v.name[2], "提升物理攻击力"); }
            if (gPickShot == 3) { v.locked = 1; v.affix[1] = 0; v.name[1][0] = 0; strcpy_s(v.name[2], "Successive attacks grant powerful holy damage bonus and a small amount of status recovery for allies"); v.left = 3; }
            if (gPickShot == 4) for (auto& s : v.name) strcpy_s(s, "\xEB\xAC\xBC\xEB\xA6\xAC");
            const bool dagger = gPickShot >= 3; v.weapon = dagger ? 5750000 : 2040000; v.icon = dagger ? 10167 : 10057; v.grade = gPickShot == 3 ? 4 : gPickShot == 4 ? 3 : 2;
            strcpy_s(v.weaponName, gPickShot == 3 ? "Scholar's Thrusting Sword" : gPickShot == 4 ? "\xEB\xAC\xBC" : "卡利亚骑士剑");
            core.pickFresh = true;
            if (std::vector<unsigned char> px; !core.sprites.Get(weapon_art::Key(v.icon).c_str()) && core.weaponArt.Read(v.icon, px))
                core.sprites.AddRgba(weapon_art::Key(v.icon).c_str(), weapon_art::kSize, weapon_art::kSize, px.data(), gDev, gQueue, core.heap);
        }
        if (gPickCancel && core.pick.Selected() != forgeui::Pick::kGiveUp) gIn.up = true;
        if ((gForgeShot >= 0 || gPickShot >= 0) && gRerollPad) { gIn.padUsed = true; gIn.padSony = gRerollPad == 2; }
        nametext::TakeFrame();   // last frame's field (the game's host turns the IME on by it; here the window always has one)
        const bool built = core.BuildFrame(gIn, false, ImVec2(float(W), float(H)), sortie || party ? &sortieState : nullptr, &hudState);
        if (gPerf) { QueryPerformanceCounter(&pf1); QueryPerformanceFrequency(&pff); printf("perf %d %.3f\n", frame, 1000.0 * double(pf1.QuadPart - pf0.QuadPart) / double(pff.QuadPart)); fflush(stdout); }
        if (built) {
            if (!core.Render(gCl,bi)) { std::ofstream err(shot+".error.txt"); err<<core.error; return 16; }
        }
        if (const int w = core.sy.TakePauseWish(); w >= 0) { runWish = w; runWishAt = GetTickCount64() + 150; }
        if (std::uint64_t lanId = 0; core.ui.TakeLanInvite(lanId)) lanSim.Asked(lanId);
        if (core.ui.TakeLanAccept()) lanSim.Accept();
        if (core.ui.TakeInviteOpen()) core.ui.Open();   // the DLL opens the teammate screen the same way
        if (core.ui.TakeVoteCast() && gVote.stage == 1 && !gVote.voted) { gVote.voted = true; ++gVote.votes; }
        std::swap(b.Transition.StateBefore, b.Transition.StateAfter);
        gCl->ResourceBarrier(1, &b);
        gCl->Close();
        ID3D12CommandList* l[] = {gCl};
        gQueue->ExecuteCommandLists(1, l);
        bool shotNow = !shot.empty() && (shotAt >= 0 ? GetTickCount64() - startTick >= ULONGLONG(shotAt * 1000)
                                                       : frame + 1 >= std::max(frames, 3));
        if (!shotNow) gSwap->Present(1, 0);  // FLIP_DISCARD: read back before presenting
        gQueue->Signal(gFence, ++gFenceVal);
        gFrameFence[bi] = gFenceVal;
        UiInput next;
        next.mouse = gIn.mouse;
        gIn = next;
        ++frame;
        if (shotNow) {
            WaitFence(gFenceVal);
            if(!SaveBackbuffer(gBack[bi],shot.c_str()))return 14;
            std::ofstream evidence(shot+".json");
            evidence<<"{\"renderer\":\"author-D3D12-GPU-readback\",\"realFrame\":true,\"gameLaunched\":false,\"width\":"<<W
                <<",\"height\":"<<H<<",\"fontAtlas\":{\"width\":"<<core.fontAtlasWidth<<",\"height\":"<<core.fontAtlasHeight
                <<",\"scale\":"<<core.fontScale<<",\"text\":"<<uitext::scale<<",\"px\":\""<<core.fontSizes<<"\",\"buildMs\":"<<core.fontBuildMs<<"}"
                <<",\"baselineSource\":"<<core.ui.baseline.sourceRow
                <<",\"sampleBaseline\":"<<(sampleBaseline?"true":"false")
                <<",\"credits\":{\"active\":"<<(core.credits.Active()?"true":"false")
                <<",\"names\":"<<core.credits.NameCount()<<",\"source\":\""<<core.credits.Source()
                <<"\",\"missingGlyphs\":"<<core.credits.MissingGlyphs()<<",\"textureCreates\":"<<core.credits.TextureCreates()
                <<",\"textureUpdates\":"<<core.credits.TextureUpdates()<<",\"endAt\":"<<core.credits.EndTime()
                <<",\"fonts\":\""<<core.credits.FontSources()<<"\",\"music\":"<<core.credits.MusicState()<<"}"
                <<",\"difficultyPoints\":"<<abyss::DifficultyPoints(core.ui.layers)<<",\"layers\":[";
            for(size_t j=0;j<core.ui.layers.size();++j){if(j)evidence<<',';evidence<<int(core.ui.layers[j]);}
            const auto& base=core.ui.baseline;
            evidence<<"],\"baseline\":{\"ready\":"<<(base.ready?"true":"false")
                <<",\"health\":"<<base.health<<",\"toughness\":"<<base.toughness<<",\"attack\":[";
            for(size_t j=0;j<base.attack.size();++j){if(j)evidence<<',';evidence<<base.attack[j];}
            evidence<<"],\"resistance\":[";
            for(size_t j=0;j<base.resistance.size();++j){if(j)evidence<<',';evidence<<base.resistance[j];}
            evidence<<"],\"resistanceDirection\":[";
            for(size_t j=0;j<base.resistanceDirection.size();++j){if(j)evidence<<',';evidence<<base.resistanceDirection[j];}
            evidence<<"]}}";
            break;
        }
    }
    WaitFence(gFenceVal);
    core.Shutdown();
    return 0;
}
