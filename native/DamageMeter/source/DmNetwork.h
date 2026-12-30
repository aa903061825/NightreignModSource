#pragma once
#include <array>
#include <vector>
#include "DmCore.h"
#include "DmUi.h"
#include "DmNetLink.h"
#include "DmPause.h"
#include "DmLineup.h"
#include "DmKudos.h"

namespace dm::net {
inline constexpr int Channel = 19817;
inline constexpr U64 ChangedSendMs = 100, HeartbeatMs = 1000, PeerTimeoutMs = 5000, DepartureGraceMs = 2000;
struct Member {
    U64 id = 0, actor = 0, handle = 0;
    int hero = -1;
    char name[wire::NameBytes]{};
    bool local = false;
};
struct Statistics {
    U64 messagesTx = 0, legacyTx = 0, messagesRx = 0, legacyRx = 0, rejected = 0, duplicates = 0, accepted = 0;
    int members = 0, unresolved = 0, synced = 0;
    bool rosterReady = false, messages = false, legacy = false;
};
void Initialize(U64 imageBase);
// total/lane：本机此刻的累计和所在场（Boss 血条名字 ID，0 = 小怪），定下来的那份发给队友、也给本机记账（Samples）
void Tick(U64 now,const Counters& total,std::uint32_t lane,const Counters& baseline,bool fighting,U64 fightAge);
std::uint32_t PublishedLane() noexcept;
U64 PublishRevision() noexcept;   // 每发布一次本机累计加一
// 这次出征的 Steam 房间（RevenantFix 重连桥）；重连回同一次出征时不变。读不到为 0
U64 Expedition() noexcept;
U64 Self() noexcept;
U64 Nonce() noexcept;
const Member* Local() noexcept;
bool PeerLive(U64 id,U64 now) noexcept;
void Samples(std::vector<Sample>& out,bool includeDeparted,U64 now);
void PartyRows(std::vector<Row>& out);
lineup::Room ShotRoom() noexcept; // 只取 RF 当前快照，不访问工作线程的联机表
lineup::Roster ShotRoster(U64 now) noexcept;
void HoldKudosPeers(const kudos::Room& room) noexcept;
void SendKudos(const kudos::Room& room, U64 to) noexcept;
void SendLineup(const lineup::Message& msg) noexcept;
ui::Status Status(U64 now);
Statistics Stats(U64 now) noexcept;
// 结算信息（DMR1）：结算时把本机装备、路线发给队友；队友发来的按 Steam ID 存，since（本机毫秒）之后收到的才算本局
void SendLoadout(const Loadout& self);
bool PeerLoadout(U64 id,U64 since,Loadout& out);
// 天赋树（DMV1）：和结算信息同时发；队友发来的按 Steam ID 存，since 之后收到的才算本局（收到也让 LoadoutRevision 变，好补写战绩）
void SendTree(const std::string& json);
bool PeerTree(U64 id,U64 since,std::string& out);
U64 LoadoutRevision() noexcept;
// 团队数据帧（DMT1）收发计数：发出、收下、没对上统计帧丢掉的
struct TeamCounts { U64 tx = 0, rx = 0, unmatched = 0; };
TeamCounts Team() noexcept;
// 联机延迟：队友的 Steam 会话读数（Tick 里每人每秒读一次）；还没读到返回 false
bool Link(U64 id,link::Reading& out) noexcept;
// 全队暂停／暂停缩圈（DmPause.h，kind = pause::World／pause::Shrink），都在工作线程调：本机按了暂停／继续（和现在一样返回 false）；
// 离开出征时本机不再停（不告诉别人）；当前状态；队友的改动（含暂停的人离队后自动继续）取一次；作者名字（队友名单里找，找不到为空）
bool PauseSet(bool paused,U64 now,int kind = pause::World,std::uint8_t reason = pause::Pressed) noexcept;
// 缩圈速度：改成这个档位（DmShrinkSpeed.h，0 = 原速）；和现在一样返回 false
bool SpeedSet(int value,U64 now,std::uint8_t reason = pause::Pressed) noexcept;
// Before net::Tick: isolate shrink and speed while loading or outside the field.
bool RingField(bool field,bool table,U64 now) noexcept;
bool PauseLeave(U64 now,int kind = pause::World) noexcept;
pause::State PauseState(int kind = pause::World) noexcept;
bool TakePauseChanged(int kind = pause::World) noexcept;
void PauseAuthor(U64 author,char* name,std::size_t size) noexcept;
struct PauseCounts { U64 tx = 0, rx = 0; };
PauseCounts PauseStats(int kind = pause::World) noexcept;
// 1 房主或单人，0 队员，-1 未知
int ShrinkRole() noexcept;
// 缩圈的房间规则（DmPause.h RuleTracker）：own = 本机的「允许调整缩圈」。工作线程每拍调；房主身份每秒查一次。
// 本机是房主（且有队友）时 Tick 把本局有效规则发给队友，队员收房主的；联机出征中锁定
pause::Rule ShrinkRule(bool own,bool atRoundtable,bool inMission,U64 now) noexcept;
// 渲染线程只取一次后台判定；0=没有，1=目标不在，2=目标仍在。
int TakeLanBackendNotice() noexcept;
// 游戏 HUD 上的角色句柄 → 队友（Steam ID、名字）；不是已认出的队友返回 false
bool PeerByHandle(U64 handle,U64& id,char* name,std::size_t size) noexcept;
void Close();
}
