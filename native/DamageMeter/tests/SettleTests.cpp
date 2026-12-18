#include "DmSettle.h"
#include "DmUi.h"

using namespace dm;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool ok, const char* what, int line) {
    ++checks;
    if (!ok) { ++failures; std::printf("FAIL line %d %s\n", line, what); }
}
#define CHECK(x) Check(!!(x), #x, __LINE__)

Row Player(U64 id, bool local, U64 damage) {
    Row r; r.id = id; r.local = local; r.inParty = true; r.delta[Damage] = damage;
    return r;
}
void Numbers() {
    RunRecord run; run.serial = 17;
    Row mine = Player(1, true, 10); mine.hero = 9; mine.team = true;
    mine.delta[TeamPoise] = 64; mine.delta[TeamBreaks] = 5; mine.delta[AggroMs] = 1234;
    mine.delta[Taken] = 14; mine.delta[Kills] = 1; mine.delta[BuildRot] = 700;
    for (int i = 0; i < kAilments; ++i) mine.delta[ProcBleed+i] = i+1;
    Row peer = Player(2, false, 500); peer.hero = 10;
    FightRecord old; old.rows = {peer, Player(3,false,400), Player(4,false,300), Player(5,false,200), mine};
    run.fights.push_back(old);
    FightRecord boss; boss.boss = true; boss.rows = {Player(1,true,23),Player(2,false,3)};
    boss.rows[0].delta[ProcBleed] = 2; boss.rows[0].delta[Kills] = 3;
    settle::State s; s.seq = run.serial;
    const auto first = s.Read(&run,&boss);
    CHECK(first.size == sizeof(first) && first.seq == 17 && first.count == 4);
    CHECK(first.size == 1104 && sizeof(first.mates[0]) == 272);
    CHECK(first.mates[0].steamId == 1 && first.mates[1].steamId == 2 &&
          first.mates[2].steamId == 3 && first.mates[3].steamId == 4);
    const auto& me = first.mates[0];
    CHECK(me.local && !me.left && me.hero == 9 && me.damage == 33 && me.taken == 14);
    CHECK(me.poise == 64 && me.aggroMs == 1234 && me.kills == 4 && me.procs == 30);
    CHECK(me.downs == -1 && me.rescues == -1 && !me.titles[0][0] && !me.titles[1][0] && !me.titles[2][0]);
    const auto& other = first.mates[1];
    CHECK(!other.local && other.damage == 503 && other.hero == -1 && other.poise == -1 && other.aggroMs == -1);
    CHECK(other.downs == -1 && other.rescues == -1 && other.kills == 0 && other.procs == 0 && other.taken == 0);
    CHECK(first.mates[2].damage == 400 && first.mates[3].damage == 300);
    run.fights.push_back(boss); run.finished = true;
    Loadout result; result.id = 2; result.downs = 3; result.rescues = 0; run.loadouts.push_back(result);
    const auto last = s.Read(&run,nullptr);
    CHECK(last.seq == first.seq && last.mates[0].damage == me.damage && last.mates[1].damage == other.damage);
    CHECK(last.mates[1].downs == 3 && last.mates[1].rescues == 0);
    CHECK(last.mates[0].steamId == me.steamId && last.mates[1].steamId == other.steamId);
    RunRecord unknown; unknown.serial = s.seq; unknown.fights.emplace_back().rows.push_back(Player(0,true,10));
    const auto noId = s.Read(&unknown,nullptr);
    CHECK(noId.count == 1 && !noId.mates[0].steamId && !noId.mates[1].steamId);
    s.seq = 18;
    CHECK(s.Read(&run,nullptr).count == 0);
}
void RosterAndResults() {
    RunRecord run; run.serial = 2;
    FightRecord f; f.rows = {Player(2,false,300),Player(1,true,100)}; run.fights.push_back(f);
    Sample self; self.id = 1; self.local = self.inParty = true; self.hero = 0;
    Sample mate; mate.id = 2; mate.inParty = true; mate.hero = 8;
    CopyName(mate.name,sizeof mate.name,"队友",sizeof "队友");
    Sample quiet; quiet.id = 3; quiet.inParty = true; quiet.hasTotals = false;
    settle::State s; s.seq = run.serial; s.Observe({mate,self,quiet},true);
    s.Observe({self},false); // 过图暂时读不到，不能把所有人判成离队
    const auto live = s.Read(&run,nullptr);
    CHECK(live.count == 3 && live.mates[0].local && live.mates[0].hero == 0);
    CHECK(!live.mates[1].left && live.mates[1].hero == 8 && !std::strcmp(live.mates[1].name,"队友"));
    CHECK(!live.mates[2].left && live.mates[2].damage == 0 && live.mates[2].poise == -1);
    s.Observe({self,quiet},true); // 上一场之后才掉，原来的 Row.inParty 还是 true
    const auto dropped = s.Read(&run,nullptr);
    CHECK(dropped.count == 3 && dropped.mates[1].left && dropped.mates[1].damage == 300);
    CHECK(dropped.mates[1].steamId == mate.id && dropped.mates[2].steamId == quiet.id);
    CHECK(!dropped.mates[0].left && !dropped.mates[2].left && dropped.mates[1].downs == -1);
    s.Observe({self,mate,quiet},true);
    s.members[0].downs = 0; s.members[0].rescues = 2; // DMR1 补到，历史记录尚未更新
    const auto back = s.Read(&run,nullptr);
    CHECK(back.count == 3 && !back.mates[1].left && back.mates[1].downs == 0 && back.mates[1].rescues == 2);
    CHECK(settle::Rescues(false,{}) == -1 && settle::Rescues(true,{}) == 0);
    CHECK(settle::Rescues(true,{{0,5005,5},{1,5001,5},{2,5005,0},{3,5005,5}}) == 2);
}
void Table() {
    ui::Hud hud;
    RunRecord run; run.serial = 9;
    FightRecord boss; boss.boss = true; run.fights.push_back(boss);
    ui::HudState state; state.current = &run;
    CHECK(hud.Table(1,0) == -1 && hud.Table(0,0) == 0);
    hud.RunFinished(run);
    CHECK(hud.Table(0,9) == 1 && !hud.Browsing());
    hud.SetSettleOwner(true);
    CHECK(hud.Table(0,9) == 0);
    hud.settings.settle = 1;
    hud.RunFinished(run);
    CHECK(hud.Table(0,9) == 0);
    hud.ToggleHistory(state);
    CHECK(hud.Browsing() && hud.Table(0,9) == 1);
    hud.SetSettleOwner(true); hud.RunFinished(run);
    CHECK(hud.Browsing() && hud.Table(0,9) == 1);
    hud.ToggleHistory(state);
    CHECK(!hud.WantsInput() && hud.Table(0,9) == 0);
    CHECK(hud.Table(1,9) == 1 && hud.Table(1,9) == 1 && hud.Browsing());
    hud.SetSettleOwner(true); hud.RunFinished(run);
    CHECK(hud.Table(0,9) == 1 && hud.Table(99,9) == -1);
    CHECK(hud.Table(3,9) == 0 && !hud.WantsInput() && hud.Table(3,9) == 1);
    CHECK(hud.Table(2,9) == 0 && hud.Table(2,9) == 0);
    hud.SetSettleOwner(false); hud.FightFinished(boss,&run);
    CHECK(hud.Table(0,9) == 1 && !hud.Browsing());
    hud.Table(2,9); hud.settings.settle = 2; hud.RunFinished(run);
    CHECK(hud.Table(0,9) == 0);
    hud.ToggleHistory(state);
    CHECK(hud.Table(0,9) == 1 && hud.WantsInput());
}
void SettingsHistory() {
    // 实际走 F7 → 伤害统计 → 首行「查看」→ 宿主消费请求，不创建窗口。
    ImGui::CreateContext();
    auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr;
    io.DisplaySize = ImVec2(1920,1080);
    CHECK(io.Fonts->Build());
    ui::Hud hud; hud.SetSettleOwner(true);
    RunRecord run; run.serial = 10; run.fights.emplace_back();
    ui::HudState state; state.current = &run;
    hud.ToggleSettings();
    auto frame = [&](bool next, bool confirm) {
        ui::UiInput in; in.nextPage = next; in.confirm = confirm;
        ImGui::NewFrame();
        hud.Frame(ImGui::GetBackgroundDrawList(),io.DisplaySize,in,state,{});
        ImGui::EndFrame();
    };
    frame(true,false);
    CHECK(hud.SettingsOpen() && hud.SettingsTab() == 1 && !hud.TakeHistoryRequest());
    frame(false,true);
    const bool requested = hud.TakeHistoryRequest();
    CHECK(requested && !hud.TakeHistoryRequest());
    if (requested) hud.ToggleHistory(state);
    hud.SetSettleOwner(true);
    CHECK(!hud.SettingsOpen() && hud.Browsing() && hud.Table(0,10) == 1);
    ImGui::DestroyContext();
}
void BossPopups() {
    constexpr std::uint32_t field = 0x3C2B2400, gate = 0x0C000000, arena = 0x12000000, lane = 907580000;
    CHECK(settle::NightlordBar(0x10000000,false,true,lane,lane));
    CHECK(settle::NightlordBar(0x100A0000,false,true,lane,lane));
    CHECK(settle::NightlordBar(0x13000000,false,true,lane,lane));
    CHECK(settle::NightlordBar(UINT32_MAX,true,true,lane,lane));
    CHECK(!settle::NightlordBar(gate,true,true,lane,lane));
    CHECK(!settle::NightlordBar(arena,true,false,lane,lane));
    CHECK(!settle::NightlordBar(arena,true,true,lane,lane+1));
    ui::Hud hud; hud.SetSettleOwner(true); hud.settings.settle = 1;
    RunRecord run; run.serial = 11;
    FightTracker tracker;
    Sample me; me.local = me.inParty = true; me.id = 1;
    tracker.Update(1,{me},0,0);
    auto fight = [&](U64 t, std::uint32_t map) {
        me.total[Damage] += 125;
        tracker.Update(t,{me},lane,500,settle::NightlordBar(map,false,true,lane,lane));
        tracker.Update(t+3100,{me},0,0);
        tracker.Update(t+5700,{me},0,0);
        FightRecord boss; EndReason why{};
        CHECK(tracker.TakeFinished(boss,why) && why == EndReason::Boss && boss.HasLocal());
        run.fights.push_back(boss);
        return boss;
    };
    // 分阶段血条已结束，7513 还没到。收场时地图和旗标均不可读。
    const auto lord = fight(100,arena);
    const auto early = settle::FinishedBoss({},lord,false,false);
    hud.FightFinished(early,&run);
    CHECK(early.resultFight && hud.Table(0,11) == 0 && hud.NeedsDraw({}));
    // 同一名字 ID 再次开场不继承夜王标记；Owner 每帧重设也不能吞掉普通表。
    const auto normal = fight(7000,field);
    const auto mid = settle::FinishedBoss({},normal,false,false);
    hud.FightFinished(mid,&run); hud.SetSettleOwner(true);
    CHECK(!mid.resultFight && hud.Table(0,11) == 1 && !hud.Browsing());
    hud.Table(2,11);
    for (int mode : {0,2}) {
        hud.settings.settle = mode; hud.FightFinished(mid,&run);
        CHECK(hud.Table(0,11) == 0);
    }
    hud.settings.settle = 1;
    hud.FightFinished(settle::FinishedBoss({},normal,true,false),&run); // 7513 先到
    CHECK(hud.Table(0,11) == 0);
    for (auto outcome : {RunOutcome::Victory, RunOutcome::Defeat}) {
        run.outcome = outcome;
        hud.FightFinished(settle::FinishedBoss({},normal,false,true),&run); // 7512 / 7516 的收尾期
        CHECK(hud.Table(0,11) == 0);
        hud.RunFinished(run);
        CHECK(hud.Table(0,11) == 0);
    }
    hud.SetSettleOwner(false); hud.FightFinished(early,&run);
    CHECK(hud.Table(0,11) == 1);
    hud.Table(2,11); hud.RunFinished(run);
    CHECK(hud.Table(0,11) == 1);
}
}
int main() {
    Numbers(); RosterAndResults(); Table(); SettingsHistory(); BossPopups();
    std::printf("RESULT SettleTests pass=%u fail=%u\n",checks-failures,failures);
    return failures ? 1 : 0;
}
