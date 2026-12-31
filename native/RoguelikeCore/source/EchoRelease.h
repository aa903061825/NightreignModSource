#pragma once
// 残影释放 / Echo Release (EchoReleasePolicy.h).
//  - What it looks like: every machine watches the animation queue of everyone who holds the card (the card's SpEffect is synced). A charged heavy
//    or a weapon skill of EchoClips.generated.h (only clips that hit something are in it) is played again DelayMs later by a hidden copy of the
//    player with the same weapons, along the way the player really went, in the look of Godfrey's golden shade; it shows shortly before the first hit and
//    fades as soon as the last one is over. It goes with him through the stages of a skill that hit nothing (kStages, ). The fade is the game's own (veil), its effects fade in step. Its effects and projectiles are drawn weaker (tint, ). They stay on while it fades and go with it; no mist of its own (blue on gold, and still there 0.8 s after it).
//    No network message of our own.
//  - The copy only looks: its TAE events are filtered at the two dispatchers (Gate), so its attack, bullet, SpEffect, cost and camera events never run.
//    The gold blade trail is a type 96 event we feed to the native handler while the clip hits. An effect that hangs on a state of the player (StateInfo at
//    +0x10) is checked on the player and passed on without the condition: the copy never has the state.
//  - What it does, owner's machine only: a settled hit of a charged heavy / weapon skill is written down (Record) and lands again DelayMs later through
//    our own bullet at the same spot of the same enemy, whose settled number is replaced (IroneyeTripleDamage.h Settlement). A projectile that has an
//    own row (kShots), also one that a relic or weapon effect hangs on the clip, is fired again from the copy's weapon. Neither counts for on-hit cards, styles or another echo.
#include "BeastRideSit.h"      // EchoPose.h
namespace beast_ride::body {inline bool Hook() noexcept; inline pose::Bone* PoseOf(UP chr, UP behavior, int want, int* count) noexcept;}
namespace echo_release {
namespace PC = player_clone; namespace SN = sinner_native; namespace R = relic_sys; namespace C = sinner_invasion::coop;
using Time = std::uint64_t;
struct Clip { U32 id; std::uint16_t first, last; };        // clip ms: the first hit begins, the last one is over
struct Gone { U32 id; std::uint16_t from, to; };           // clip ms: the clip itself hides the body
struct ShotOf { U32 behavior; std::uint16_t row; };
#include "EchoClips.generated.h"
inline Time Now() noexcept { return R::hawk::Clock(); }
// Art 372, right/left held Suncatcher only. Its private actions leave the generated
// 04xxxx group. Use the same timing as cliptable (type 2 has an 80 ms tail).
inline constexpr Clip HeldReleases[] = {
    {376571110u,1033,1147}, {376571120u,1033,1147}, // Golden Sweep: 719, 720/722
    {376571151u,1933,2013}, {376571152u,1933,2013}, // Strength Burst: 794
    {376571131u,1533,1613}, {376571132u,1533,1613}, // Strength Follow: 794
};
constexpr const Clip* HeldRelease(U32 id) noexcept {
    if (id >= 376571110u && id <= 376571152u)
        for (const auto& c : HeldReleases) if (c.id == id) return &c;
    return nullptr;
}
// skill in them. The burst and the two volleys of missiles have rows of their own there too (scripts/params.py); GameplayFixes gives the echo's missiles
// their enemies (WolfOrbs.h). Out of the air he dives first, which hits nothing, and strikes as he comes down: the echo dives along only when he did come
// down (Lands), which it knows DelayMs ahead.
inline constexpr U32 WolfDive = 318500041u, WolfLand = 318500042u;
inline constexpr Clip kWolf[] = {{318500040u,1500,2033}, {WolfDive,0,1050}, {WolfLand,117,633}};
inline constexpr ShotOf kWolfShots[] = {{700000770u,1238}, {700000773u,1239}, {700000774u,1240}};      // the burst, the volleys
inline constexpr U32 WolfOrbAtk = ShotAtk + 684u;      // 8 % a missile: ShotRate % of that is no whole number, so this row has all of it
constexpr const Clip* Wolf(U32 id) noexcept { for (const auto& c : kWolf) if (c.id == id) return &c; return nullptr; }
constexpr bool WolfRise(int row) noexcept { return row == 1239 || row == 1240; }      // they go straight up, wherever he aims
constexpr bool WolfShot(U32 attack) noexcept { return attack == 1267050u || attack == 1267056u; }
// Only override already eligible clips. No stance or cancellation
// can start an echo through this table. Nominal upper bounds, Cue::Cut shortens them.
inline constexpr Clip kSustained[] = {
    {149040000u,533,867},
    {149040030u,533,867},
    {149040040u,533,867},
    {152040000u,833,1233},
    {152040003u,0,1300},
    {152040030u,833,1233},
    {152040033u,0,1300},
    {152040040u,833,1233},
    {152040043u,0,1300},
    {228040000u,967,3333},
    {299040000u,1000,6800},
    {630040070u,533,2333},
    {671040000u,967,3067},
    {671040030u,967,3067},
    {671040040u,967,3067},
    {802040003u,0,1000},
    {802040033u,0,1000},
    {802040043u,0,1000},
    {804040000u,1467,2600},
    {806040003u,0,1433},
    {806040004u,700,1667},
    {847040000u,1533,1733},
    {902040000u,867,3467},
    {903040000u,1967,3600},
    {910040000u,867,3467},
    {918040070u,533,2333},
    {956040000u,1000,3333},
    {997040000u,1533,1733},
};
constexpr U32 RepeatMs(int behavior) noexcept {
    switch (behavior) {
    case 301301901:
        return 10u;
    case 300601107:
        return 33u;
    case 300000590: case 300000596: case 302003905: case 715603210:
    case 717703540: case 800000723: case 802003723:
        return 50u;
    case 302106901: case 302106921: case 400000926: case 400213926:
    case 600000885: case 600000898: case 600212898:
        return 60u;
    case 300601103:
        return 66u;
    case 300703906: case 800000879: case 800703879:
        return 70u;
    case 300601105: case 300601106: case 303216905: case 417804118:
    case 417804119: case 600000850: case 601701850: case 800000730:
    case 800000732: case 800000733: case 801216730:
        return 100u;
    case 400000927: case 400213927: case 600000880: case 618000000:
    case 800000930:
        return 150u;
    case 300214906: case 300214907: case 618000002: case 618000003:
    case 618000004: case 618000005: case 700000173:
        return 200u;
    case 618000006:
        return 270u;
    case 116901535: case 116901536: case 800000931:
        return 300u;
    case 300000300:
        return 400u;
    case 300214905:
        return 1000u;
    default: return 0;
    }
}
inline const Clip* Find(int id) noexcept {
    if (const auto* c = HeldRelease(U32(id))) return c;
    if (const auto* c = Wolf(U32(id))) return c;
    if (id <= 0) return nullptr;
    const auto* at = std::lower_bound(std::begin(kClips), std::end(kClips), U32(id), [](const Clip& c, U32 v) { return c.id < v; });
    if (at == std::end(kClips) || at->id != U32(id)) return nullptr;
    const auto* longer = std::lower_bound(std::begin(kSustained),std::end(kSustained),U32(id),[](const Clip& c,U32 v){return c.id<v;});
    return longer!=std::end(kSustained) && longer->id==U32(id) ? longer : at;
}
inline const Clip* FindStage(int id) noexcept {
    if (id <= 0) return nullptr;
    const auto* at = std::lower_bound(std::begin(kStages), std::end(kStages), U32(id), [](const Clip& c, U32 v) { return c.id < v; });
    return at != std::end(kStages) && at->id == U32(id) ? at : nullptr;
}
inline bool IsStage(const Clip* c) noexcept { return c >= std::begin(kStages) && c < std::end(kStages); }
inline int ShotFor(int behavior) noexcept {
    if (behavior <= 0) return -1;
    for (const auto& s : kWolfShots) if (s.behavior == U32(behavior)) return int(s.row);
    for (const auto& s : kExtraSkills) if (s.behavior == U32(behavior)) return int(s.row);
    const auto* at = std::lower_bound(std::begin(kShots), std::end(kShots), U32(behavior), [](const ShotOf& c, U32 v) { return c.behavior < v; });
    return at != std::end(kShots) && at->behavior == U32(behavior) ? int(at->row) : -1;
}
// Only the charged a318 actions have chase cues. The jump-only variants
// 500060..63/70/71 have no charge tag and must never schedule a second hit.
inline constexpr U32 ClawCard=8974240u, AirSlash=318500030u, AirLand=318500031u;
inline constexpr Clip kChases[] = {
    {318500020,733,1700}, {318500021,800,1767}, {318500022,900,1213}, {318500023,733,1700},
    {318500025,800,1213}, {318500026,667,1047}, {318500027,800,1213},
    {AirSlash,733,65535}, {AirLand,0,867}
};
constexpr const Clip* Chase(U32 id) noexcept {
    if (id>=318500020u && id<=AirLand) for (const auto& c:kChases) if(c.id==id)return &c;
    return nullptr;
}
constexpr bool Both(U32 rank, bool card) noexcept { return rank!=0 && card; }
inline bool ChaseOwner(UP owner, U32 rank) noexcept {
    U8 on{};return owner && rank && R::Present(owner,&ClawCard,1,&on,nullptr,true) && Both(rank,on!=0);
}
// Exact behavior -> shot offset from the read-back manifest. Only missing or chase-specific
// rows live here. Several weapon variants can share one projectile.
inline constexpr ShotOf kChaseShots[] = {
    {300000999u,1278},{300310999u,1279},{600000602u,1275},{600000603u,1276},{600000604u,1277},{600301021u,1281},{600301038u,1301},
    {600310021u,1282},{600310038u,1302},{600314021u,1283},{600314038u,1283},{600403025u,1295},{600403042u,1312},{600601047u,1273},
    {600601048u,1274},{600810026u,1297},{600810043u,1314},{600903025u,1296},{600903042u,1313},{600914021u,1284},{600914038u,1303},
    {601115022u,1288},{601115024u,1294},{601115039u,1288},{601115041u,1311},{601202022u,1289},{601202039u,1307},{601504022u,1290},
    {601504039u,1308},{601602021u,1285},{601602038u,1304},{601720021u,1286},{601720038u,1305},{602301031u,1300},{602301046u,1317},
    {606751022u,1291},{606751039u,1309},{609510022u,1292},{609510039u,1310},{609932029u,1299},{609932045u,1316},{615600027u,1298},
    {615600044u,1315},{615900021u,1287},{615900023u,1293},{615900038u,1306},{615900040u,1293},{700000775u,1280},{700310775u,1279},
    {900100050u,1270},{900101050u,1270},{900103050u,1270},{900104050u,1270},{900107050u,1270},{900109050u,1270},{900110050u,1270},
    {900115050u,1270},{900116050u,1270},{900117050u,1270},{900200050u,1271},{900201050u,1271},{900202050u,1271},{900204050u,1271},
    {900205050u,1271},{900206050u,1271},{900207050u,1271},{900208050u,1271},{900209050u,1271},{900210050u,1271},{900211050u,1271},
    {900212050u,1271},{900213050u,1271},{900214050u,1271},{900215050u,1271},{900228050u,1271},{900300050u,1271},{900301050u,1271},
    {900302050u,1271},{900303050u,1271},{900305050u,1271},{900306050u,1271},{900307050u,1271},{900309050u,1271},{900310050u,1271},
    {900311050u,1271},{900312050u,1271},{900314050u,1271},{900315050u,1271},{900317050u,1271},{900318050u,1271},{900319050u,1271},
    {900330050u,1271},{900350050u,1271},{900400050u,1272},{900401050u,1272},{900402050u,1272},{900403050u,1272},{900404050u,1272},
    {900405050u,1271},{900406050u,1272},{900407050u,1272},{900500050u,1271},{900501050u,1271},{900502050u,1271},{900503050u,1271},
    {900601050u,1272},{900602050u,1272},{900603050u,1272},{900604050u,1272},{900700050u,1271},{900701050u,1271},{900702050u,1271},
    {900703050u,1271},{900706050u,1271},{900707050u,1271},{900710050u,1271},{900712050u,1271},{900714050u,1271},{900800050u,1271},
    {900801050u,1271},{900802050u,1271},{900803050u,1271},{900804050u,1271},{900805050u,1271},{900810050u,1271},{900900050u,1271},
    {900901050u,1271},{900902050u,1271},{900903050u,1271},{900904050u,1271},{900905050u,1271},{900906050u,1271},{900910050u,1271},
    {900914050u,1271},{900980050u,1271},{901000050u,1271},{901001050u,1271},{901002050u,1271},{901005050u,1271},{901010050u,1271},
    {901011050u,1271},{901100050u,1271},{901101050u,1271},{901102050u,1271},{901103050u,1271},{901105050u,1271},{901107050u,1271},
    {901110050u,1270},{901112050u,1271},{901113050u,1271},{901115050u,1271},{901116050u,1271},{901200050u,1271},{901201050u,1271},
    {901202050u,1271},{901205050u,1271},{901216050u,1271},{901217050u,1271},{901300050u,1271},{901301050u,1271},{901302050u,1271},
    {901320050u,1271},{901330050u,1271},{901400050u,1271},{901401050u,1271},{901406050u,1271},{901407050u,1271},{901412050u,1271},
    {901414050u,1271},{901490050u,1271},{901491050u,1271},{901500050u,1271},{901501050u,1271},{901503050u,1271},{901504050u,1271},
    {901511050u,1271},{901600050u,1271},{901601050u,1271},{901602050u,1271},{901604050u,1271},{901605050u,1271},{901606050u,1271},
    {901611050u,1271},{901612050u,1271},{901700050u,1271},{901701050u,1271},{901702050u,1271},{901703050u,1271},{901705050u,1271},
    {901707050u,1271},{901711050u,1271},{901720050u,1271},{901800050u,1271},{901801050u,1271},{901802050u,1271},{901804050u,1271},
    {901810050u,1271},{901811050u,1271},{901812050u,1271},{901900050u,1271},{901901050u,1271},{901902050u,1271},{901906050u,1271},
    {902000050u,1272},{902003050u,1272},{902005050u,1272},{902006050u,1272},{902100050u,1270},{902101050u,1270},{902102050u,1270},
    {902106050u,1270},{902112050u,1270},{902113050u,1270},{902121050u,1270},{902122050u,1270},{902151050u,1270},{902200050u,1270},
    {902201050u,1270},{902210050u,1270},{902220050u,1270},{902300050u,1271},{902301050u,1271},{902302050u,1271},{902303050u,1271},
    {902304050u,1271},{902305050u,1271},{902306050u,1271},{902307050u,1271},{902308050u,1271},{902309050u,1271},{902310050u,1271},
    {902311050u,1271},{902312050u,1271},{902350050u,1271},{902400000u,1219},{902400010u,1114},{902400020u,1113},{902400030u,1220},
    {902400050u,1270},{902400060u,1111},{902400070u,1221},{902400071u,1222},{902400072u,1223},{902400080u,1224},{902404000u,1219},
    {902404010u,1114},{902404020u,1113},{902404030u,1220},{902404050u,1270},{902404060u,1111},{902404070u,1221},{902404071u,1222},
    {902404072u,1223},{902404080u,1224},{903000050u,1271},{903020050u,1271},{903100050u,1271},{903200050u,1271},{903208050u,1271},
    {903215050u,1271},{903216050u,1271},{905000000u,1256},{905000010u,1258},{905000020u,1262},{905000030u,1266},{905010000u,1256},
    {905010010u,1258},{905010020u,1262},{905010030u,1266},{905011000u,1256},{905011010u,1258},{905011020u,1262},{905011030u,1266},
    {905013000u,1256},{905013010u,1258},{905013020u,1262},{905013030u,1266},{905020000u,1256},{905020010u,1258},{905020020u,1262},
    {905020030u,1266},{905021000u,1256},{905021010u,1258},{905021020u,1262},{905021030u,1266},{905022000u,1256},{905022010u,1258},
    {905022020u,1262},{905022030u,1266},{905023000u,1256},{905023010u,1258},{905023020u,1262},{905023030u,1266},{905024000u,1256},
    {905024010u,1258},{905024020u,1262},{905024030u,1266},{905027000u,1256},{905027010u,1258},{905027020u,1262},{905027030u,1266},
    {905028000u,1256},{905028010u,1258},{905028020u,1262},{905028030u,1266},{905029000u,1256},{905029010u,1258},{905029020u,1262},
    {905029030u,1266},{905050000u,1257},{905050010u,1259},{905050020u,1263},{905050030u,1267},{905100010u,1260},{905100020u,1264},
    {905100030u,1268},{905200010u,1261},{905200020u,1265},{905200030u,1269},{906400050u,1270},{906401050u,1270},{906600050u,1271},
    {906700050u,1271},{906701050u,1271},{906751050u,1271},{906800050u,1270},{907800050u,1271},{907801050u,1271},{908992050u,1271},
    {908993050u,1271},{909510050u,1272},{909930050u,1272},{909931050u,1272},{909932050u,1272},{912003050u,1271},{912531050u,1271},
    {912532050u,1271},{912533050u,1271},{912534050u,1271},{912535050u,1271},{915050050u,1271},{915051050u,1271},{915052050u,1271},
    {915053050u,1271},{915600050u,1271},{915601050u,1271},{915602050u,1271},{915603050u,1271},{915604050u,1271},{915606050u,1271},
    {915607050u,1271},{915608050u,1272},{915609050u,1272},{915900050u,1271},{915901050u,1271},{915902050u,1271},{915903050u,1270},
    {915904050u,1271},{916300050u,1271},{916800050u,1272},{916801050u,1271},{916802050u,1271},{916803050u,1271},{916901050u,1271},
    {917100050u,1271},{917300050u,1271},{917301050u,1271},{917302050u,1271},{917303050u,1271},{917304050u,1271},{917305050u,1271},
    {917600050u,1271},{917601050u,1271},{917602050u,1271},{917603050u,1270},{917604050u,1270},{917700050u,1271},{917701050u,1271},
    {917702050u,1271},{917703050u,1271},{917800050u,1271},{917801050u,1271},{917802050u,1271},{917803050u,1271},{917804050u,1270},
    {917900050u,1270},{917901050u,1270},{917902050u,1270},{917903050u,1270},{917904050u,1270},{917905050u,1270},{917906050u,1270},
    {918000000u,1219},{918000010u,1114},{918000020u,1113},{918000030u,1220},{918000050u,1270},{918000060u,1111},{918000070u,1221},
    {918000071u,1222},{918000072u,1223},{918000080u,1224},{918001000u,1219},{918001010u,1114},{918001020u,1113},{918001030u,1220},
    {918001050u,1270},{918001060u,1111},{918001070u,1221},{918001071u,1222},{918001072u,1223},{918001080u,1224},{918002050u,1271},
    {997701050u,1270},{997702050u,1270},{997703050u,1270},{997704050u,1270},{997705050u,1270},{997706050u,1270},{997707050u,1270},
};
inline int ChaseShot(int behavior, bool active) noexcept {
    if(active && behavior>0) {
        const auto* at=std::lower_bound(std::begin(kChaseShots),std::end(kChaseShots),U32(behavior),[](const ShotOf& a,U32 b){return a.behavior<b;});
        if(at!=std::end(kChaseShots) && at->behavior==U32(behavior)) return int(at->row);
    }
    return ShotFor(behavior);
}
constexpr bool ChaseAtk(U32 attack) noexcept { return attack>=209836696u && attack<=209836761u; }
constexpr bool ChaseBurst(U32 attack) noexcept { return attack==209836742u || attack==209836761u; }
constexpr bool FlatShot(int row) noexcept { return row>=1273 && row<=1277; }
constexpr bool FlameAtk(U32 attack) noexcept { return attack==9799520u || attack==9799530u || attack==9799531u; }
constexpr bool FlipBlade(U32 attack) noexcept { return attack>=1267200u && attack<=1267221u; }
constexpr bool NextSlash(U32 a,U32 b) noexcept {
    return ((a==318500020u || a==318500023u || a==AirLand) && b==318500021u) || (a==318500021u && b==318500022u);
}
inline std::atomic<U32> localChase{};
inline std::atomic<Time> lastFlame{},lastV310{},lastWave{};
inline void MarkShot(int behavior,Time now) noexcept {
    if(behavior==300000999 || behavior==700000775)lastFlame=now;
    if(behavior==300310999 || behavior==700310775)lastV310=now;
    if(behavior>=600000602 && behavior<=600000604)lastWave=now;
}
constexpr bool WaveAtk(U32 attack) noexcept {return attack>=1267060u && attack<=1267062u;}
inline bool RepeatedShot(U32 attack,Time now) noexcept {
    if(attack==8974360u)return true; // the original 303400002 is also in kHandled
    if(!FlameAtk(attack) && !WaveAtk(attack))return false;
    // Independent traces. 9799530 has 24 children (3.25 s total), the regular jet lasts 1.6 s.
    const bool wave=WaveAtk(attack),longJet=attack==9799530u||attack==9799531u;
    const Time firedAt=(wave?lastWave:(longJet?lastV310:lastFlame)).load(std::memory_order_relaxed);
    return firedAt && now>=firedAt && now-firedAt<=(wave?400u:(longJet?4500u:2300u));
}
inline bool Bodyless(U32 clip, Time ms) noexcept { for (const auto& x : kGone) if (x.id == clip && ms >= x.from && ms < x.to) return true; return false; }
constexpr bool IsSkill(U32 clip) noexcept { const U32 n = clip % 1000000u; return (n >= 40000u && n < 45000u) || PrivateArt(clip) || HeldRelease(clip) != nullptr || Wolf(clip) != nullptr; }
// When the echo appears, clip ms: a charged heavy 0.62 s before the hit, a skill 1 s before it, so that it is there before the player leaves the ground.
constexpr Time ShowAt(const Clip& c) noexcept { const Time lead = IsSkill(c.id) ? 1000u : 620u; return c.first > lead ? c.first - lead : 0u; }
constexpr bool SameSkill(U32 a, U32 b) noexcept { return a / 1000000u == b / 1000000u && IsSkill(a) && IsSkill(b); }
constexpr Time TailMs = 120u, FadeMs = 500u, RiseMs = 320u, StepMs = 340u, BridgeMs = 250u, ChainMs = 450u, LooseMs = 300u;      // ChainMs: it waits this long for the next blow of the same skill
constexpr float Pi = 3.14159265f;

// Snapshot each cue, not the owner 600 ms later (the next cast may
// already have switched hands). TAE 712 selects the attachment by grip, whereas
// the default attack reference is a separate PlayerIns integer (0x66B8C0).
struct HeldWeapons {
    int active[3]{}, ids[6]{}, hand{-1};
    bool valid{};
};
inline HeldWeapons WeaponsAt(UP owner) noexcept {
    HeldWeapons w{};
    const UP a = owner ? Read<UP>(owner + 0x670) : 0;
    if (!a) return w;
    w.hand = Read<int>(owner + 0x704,-1);
    for (int i=0;i<3;++i) w.active[i]=Read<int>(a+4*i,-1);
    if (U32(w.active[0])>3 || U32(w.active[1])>2 || U32(w.active[2])>2) return w;
    for (int i=0;i<6;++i) w.ids[i]=Read<int>(a+0x9C+4*i,-1);
    w.valid=true;
    return w;
}
inline void EquipCue(PC::Slot& slot, UP owner, const HeldWeapons& w) noexcept {
    if (!w.valid || !owner || !slot.actor || slot.actor==owner) return;
    __try {
        const UP a=Read<UP>(slot.actor+0x670), pg=Read<UP>(slot.actor+0x5A0);
        const UP oa=Read<UP>(owner+0x670), op=Read<UP>(owner+0x5A0);
        if (!a || !pg || !oa || !op || a==oa || pg==op || a==op+0x270 || pg+0x270==oa) return;
        for (const UP dst : {a,pg+0x270}) {
            memcpy(reinterpret_cast<void*>(dst),w.active,sizeof w.active);
            memcpy(reinterpret_cast<void*>(dst+0x9C),w.ids,sizeof w.ids);
        }
        if (U32(w.hand)<=5) *reinterpret_cast<int*>(slot.actor+0x704)=w.hand;
        slot.lastLookHash=0;   // the parked sync may have seen a newer loadout
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline bool RightReference(UP chr, U8 kind) noexcept {
    if (kind==1 || kind==2) return kind==1;
    const UP a=Read<UP>(chr+0x670);
    const int grip=a?Read<int>(a,-1):-1;
    return grip==2 ? false : grip==3 || Read<int>(chr+0x704,1)!=0;
}
// ---- what the owner plays
struct Cue { const Clip* clip{}; Time start{}, moved{}; float at{-1.f}; bool open{}; HeldWeapons weapons{};
    Time Reached() const noexcept { return at > 0 ? Time(at * 1000.f) : 0u; }
    bool Cut() const noexcept { return !open && Reached() < clip->last; }        // dodged, staggered, released early
    bool Missed() const noexcept { return !open && Reached() < clip->first; }    // nothing hit, nothing to repeat
};
// Is this hitless clip the next stage of what he is doing? Only when he left the clip before it while that was hitting: taking a stance is no blow.
inline bool Follows(const Cue& p, const Clip& stage, Time now) noexcept {
    return p.clip && SameSkill(p.clip->id, stage.id) && p.Reached() >= p.clip->first && p.Reached() < p.clip->last + TailMs && now - p.moved <= 200;
}
struct Entry { int id; float at; };
// both hands (0x66B928). One in each hand: a heavy is the right one's, a skill can be either's (法杖 right, sword left), so one melee weapon is enough.
inline constexpr U32 kFarSkills[] = {243u, 700u, 701u, 702u, 703u, 705u, 708u, 769u, 867u, 868u, 872u, 890u, 891u, 916u};
constexpr bool FarClip(U32 clip, U32 grip, int right, int left) noexcept {
    if (IsSkill(clip)) for (const U32 g : kFarSkills) if (clip / 1000000u == g) return true;
    if (grip == 2) return R::general_v1::RangedType(left);
    if (!R::general_v1::RangedType(right)) return false;
    return grip == 3 || !IsSkill(clip) || left < 0 || R::general_v1::RangedType(left);
}
inline bool FarWeapon(UP chr, U32 clip) noexcept {
    __try {
        const UP held = chr ? Read<UP>(chr + recluse_latent::kEquipOffset) : 0;
        return held && FarClip(clip, Read<U32>(held), recluse_latent::ActiveHandWeaponType(chr, true), recluse_latent::ActiveHandWeaponType(chr, false));
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
struct Watch {
    static constexpr U32 Count = 8;
    Cue cue[Count]{}; U32 n{};        // cue of serial s = cue[s % Count]
    Cue& Of(U32 s) noexcept { return cue[s % Count]; }
    // The ten newest entries of the queue. Every playing layer is queued again each frame; a finished clip lingers for up to ten pushes.
    void Sample(const Entry* e, U32 k, Time now, UP owner = 0, bool chase = false) noexcept {
        const U32 from = n > Count ? n - Count : 0;
        for (U32 s = from; s < n; ++s) {
            Cue& c = Of(s); if (!c.open) continue;
            const Entry* here = nullptr;
            for (U32 i = 0; i < k && !here; ++i) if (e[i].id > 0 && U32(e[i].id) == c.clip->id) here = &e[i];
            if (!here) { if (now - c.moved > 60) c.open = false; continue; }
            if (here->at == c.at) { if (now - c.moved > 300) c.open = false; continue; }   // longer than a hit stop
            if (here->at + .05f < c.at) { c.open = false; continue; }                      // the same clip from the start: a new cue below
            c.at = here->at; c.moved = now;
        }
        for (U32 i = 0; i < k; ++i) {
            const Clip* clip = chase ? Chase(U32(e[i].id)) : nullptr; if(!clip) clip=Find(e[i].id); const Clip* stage = clip ? nullptr : FindStage(e[i].id); if (stage) clip = stage; if (!clip) continue;
            bool dup = false; for (U32 j = 0; j < i; ++j) dup |= e[j].id == e[i].id;
            if (dup) continue;
            Cue* last = nullptr; for (U32 s = from; s < n; ++s) if (Of(s).clip == clip) last = &Of(s);
            if (last && last->open) continue;
            if (last && e[i].at == last->at) continue;                                     // what is left of the finished one
            if (last && e[i].at > last->at && e[i].at - last->at < .5f && now - last->moved < 1500) { last->open = true; last->at = e[i].at; last->moved = now; continue; }
            if (FarWeapon(owner, clip->id)) continue;
            if (e[i].at > 1.f) continue;                                                   // came in half way
            if (stage && (!n || !Follows(Of(n - 1), *stage, now))) continue;
            Cue& c = Of(n++); c = {clip, now - Time((e[i].at > 0 ? e[i].at : 0.f) * 1000.f), now, e[i].at, true, WeaponsAt(owner)};
        }
    }
};
// ---- the way the owner went, relative to the placement point (it moves with the game's origin)
struct Pose { Time at{}; float x{}, y{}, z{}, yaw{}; bool ground{true}; };
struct Path {
    static constexpr U32 Count = 256;      // 0.6 s at up to 240 fps
    Pose ring[Count]{}; U32 n{};
    void Push(Time t, const SN::Position& p, float yaw, bool ground = true) noexcept {
        if (n) {
            const Pose& l = ring[(n - 1) % Count]; if (t < l.at + 4) return;
            const float dx = p.x - l.x, dy = p.y - l.y, dz = p.z - l.z;
            if (dx * dx + dy * dy + dz * dz > 36.f) n = 0;      // a warp, not a step
        }
        ring[n++ % Count] = {t, p.x, p.y, p.z, yaw, ground};
        if (n >= Count * 2) n -= Count;
    }
    bool At(Time t, Pose& out) const noexcept {
        if (!n) return false;
        const U32 have = n < Count ? n : Count; Pose b = ring[(n - 1) % Count];
        for (U32 i = 1; i <= have; ++i) {
            const Pose& a = ring[(n - i) % Count];
            if (a.at <= t) {
                if (b.at <= a.at) { out = a; return true; }
                const float u = float(t - a.at) / float(b.at - a.at);
                out = {t, a.x + (b.x - a.x) * u, a.y + (b.y - a.y) * u, a.z + (b.z - a.z) * u, a.yaw + std::remainder(b.yaw - a.yaw, 2 * Pi) * u, a.ground && b.ground}; return true;
            }
            b = a;
        }
        out = b; return true;
    }
};
inline float Curve(float u) noexcept { u = u < 0 ? 0 : u > 1 ? 1 : u; return u * u * (3 - 2 * u); }

// ---- the copy's events. Kept: blending, turning, root motion and hit flags of the clip itself; while it shows also effects, sounds and opacity.
constexpr bool Moves(U32 t) noexcept {
    switch (t) { case 16: case 32: case 34: case 35: case 139: case 224: case 232: case 233: case 600: case 601: case 603: case 604: case 605: case 607: case 608:
        case 712: case 790: case 791: case 792: case 800: case 907: case 10150: return true; default: return false; }
}
constexpr bool Looks(U32 t) noexcept {
    return t == 96 || t == 112 || t == 113 || (t >= 118 && t <= 121) || t == 123 || (t >= 128 && t <= 134) || t == 138 || (t >= 150 && t <= 154) || t == 193 || t == 194;
}
constexpr bool Sounds(U32 t) noexcept { return (t >= 128 && t <= 134) || t == 138 || (t >= 150 && t <= 154); }
constexpr bool Allowed(U32 t, bool shown, bool fading = false) noexcept { return Moves(t) || (shown && Looks(t) && (!fading || !Sounds(t))); }   // fading: its effects stay on, they fade with it (tint::Paint)
static_assert(!Allowed(0, true) && !Allowed(1, true) && !Allowed(2, true) && !Allowed(5, true) && !Allowed(66, true) && !Allowed(67, true) && !Allowed(330, true) && !Allowed(331, true) &&
    !Allowed(302, true) && !Allowed(144, true) && !Allowed(145, true) && Allowed(96, true) && !Allowed(96, false) && Allowed(224, false) && !Allowed(129, false) &&
    Allowed(96, true, true) && !Allowed(129, true, true) && Allowed(193, true, true) && Allowed(224, true, true));
inline constexpr U32 TrailFx = 9780161u;      // the gold trail of the 执行者 blade
// Effects of a clip that stay solid and run on their own clock. The echo gets our golden twin, from the start of the clip on (its first second is
// invisible), so that its animation is in step with the copy; it ends when the event does.
struct Twin { U32 fx, own; };
inline constexpr Twin kTwins[] = {{42652132u, 41003401u}};      // 龙王岩剑: the dragon
constexpr U32 TwinOf(U32 fx) noexcept { for (const auto& t : kTwins) if (t.fx == fx) return t.own; return 0; }
struct Trail { U32 fx; int dmy, second; U32 flags; U32 rest[4]; };       // the payload of TAE type 96
#pragma warning(push)
#pragma warning(disable : 4324)   // the payload is read like the TAE file: 16 byte aligned
struct Held { UP ins; U32 base; };                                       // an effect of the copy that is still alive, and the colour it has when the copy is all there
struct Veil {                                                            // what the dispatchers know about one copy
    static constexpr U32 Most = 48; Held held[Most]{}; SRWLOCK lock = SRWLOCK_INIT; std::atomic<float> glow{}; std::atomic<U32> kept{};
    std::atomic<UP> chr{}, owner{}; std::atomic<bool> live{}, shown{}, fading{}, chase{}; std::atomic<U32> look{}; std::atomic<Time> from{}, until{};
    Time hitAt{}; bool on{}; std::atomic<bool> bare{}; U32 stamp{}; std::atomic<U32> dropped{}, passed{}, trails{}, twins{}, dimmed{}, blades{};
    alignas(16) Trail trail{TrailFx, 10300, -1, 0x00010100u, {}};
    struct Plain { alignas(16) U8 data[32]; UP of; }; Plain plain[24]{}; U32 plainN{};     // payloads without their condition; the native handler knows an effect by its payload's address
};
#pragma warning(pop)
inline constexpr U32 Seats = 6;
inline Veil veils[Seats]{};
inline std::atomic<U32> frames{};
inline std::atomic<UP> shooter{};             // the local owner while in one of the clips of the table
using Dispatch = UP(__fastcall*)(UP, UP, UP, UP);
inline std::atomic<Dispatch> beforeA{}, beforeB{};
inline std::atomic<bool> gated{};
struct Shot { Time due{}; int row{-1}, dmy{}, source{}; };
struct Due { Time handle{}, at{}; int amount{}; float x{}, y{}, z{}; U8 state{}; };   // 0 free, 1 waiting, 2 sent
inline SRWLOCK gate = SRWLOCK_INIT;
inline std::array<Shot, 128> shots{}; // 600 ms of several simultaneous streams
inline std::array<Due, 64> dues{};
// An airborne blade can touch the enemy before floor contact. Wait for the actual
// landing clip. A fall loop between the two is possible; its duration is not fixed.
// Strike queue state 3 never fires and cannot satisfy TakeStrike until confirmed.
inline std::atomic<bool> pendingDive{};
inline void FinishDive(bool landed) noexcept {
    AcquireSRWLockExclusive(&gate);
    pendingDive=false;
    for(auto& x:dues) if(x.state==3) { if(landed)x.state=1;else x={}; }
    ReleaseSRWLockExclusive(&gate);
}
inline void OnChaseCue(U32 clip) noexcept {
    if(pendingDive.load(std::memory_order_relaxed)) FinishDive(clip==AirLand);
    if(clip==AirSlash) pendingDive=true;
}
inline void PutStrike(Due d,U32 attack) noexcept {
    AcquireSRWLockExclusive(&gate);
    if(FlipBlade(attack) && pendingDive.load(std::memory_order_relaxed)) d.state=3;
    for(auto& x:dues)if(!x.state){x=d;break;}
    ReleaseSRWLockExclusive(&gate);
}
inline void StopChase() noexcept { localChase=0;lastFlame=0;lastV310=0;lastWave=0;pendingDive=false; }
inline constexpr UP SlotARva = 0x2C10370u, EntryARva = 0x410CA0u, SlotBRva = 0x2C10378u, EntryBRva = 0x414820u, HandRva = 0x416D10u, SourceRva = 0x66B2D0u, StateRva = 0x508E20u, OutOfPlayRva = 0x39CF50u;
inline constexpr PC::NativeGuard kEntries[] = {
    {EntryARva, {0x48,0x8b,0xc4,0x48,0x89,0x58,0x18,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x8d,0xa8,0x38,0xfe,0xff,0xff,0x48,0x81,0xec}},
    {EntryBRva, {0x48,0x8b,0xc4,0x48,0x89,0x58,0x18,0x55,0x56,0x57,0x41,0x56,0x41,0x57,0x48,0x8d,0x68,0xa8,0x48,0x81,0xec,0x30,0x01,0x00}},
    {HandRva, {0x40,0x53,0x48,0x83,0xec,0x20,0x48,0x8b,0x49,0x18,0x0f,0xb6,0xda,0x48,0x8b,0x01,0xff,0x90,0x60,0x02,0x00,0x00,0x8d,0x4b}},
    {SourceRva, {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x83,0xec,0x50,0x48,0x8b,0x01,0x8b,0xda,0xff,0x90,0x50,0x02,0x00,0x00,0x8b,0xf8,0x85}},
    {StateRva, {0x44,0x0f,0xb7,0xd2,0x4c,0x8b,0xd9,0x66,0x45,0x85,0xd2,0x48,0xb8,0x89,0x88,0x88,0x88,0x88,0x88,0x88,0x88,0x45,0x8b,0xc2}},
    {OutOfPlayRva, {0x40,0x53,0x48,0x83,0xec,0x20,0x44,0x8b,0x81,0xf8,0x00,0x00,0x00,0x48,0x8b,0xd9,0x41,0x8b,0xc0,0x41,0x83,0xc8,0x40,0x83}},
};
// ---- how strong its effects are (FxOpacity, FxLight)
// Every effect of the game has a colour of its own (CSFD4SfxIns +0x70, RGBA8, white when made; nothing in the game sets it). The game hands it to the engine
// every frame, which multiplies particles, models and lights with it. So an effect of the copy gets its colour the moment it is made, no copied effect files.
//  - 0xEDE8E0 makes an effect for a character, 0xEDE820 one for its model (+0x58, weapons); both ask the owner something with the new effect still in rbx,
//    and that call is ours. 0x353590 makes all effects of a projectile (param id at +0xA4, the same number on every machine): its four calls are ours.
//  - A weapon trail never looks at +0x70: the engine's own setter 0x2330E70 is called for it after every update of its slot (ChrSingleTraceSfxSlot).
//  - The entries of the makers belong to GameplayFixes (modules/effects: 画面特效). It checks their first bytes, 0xEDE852 and 0x4C67AF, and gives up ALL of its
//    effect settings when they differ: never patch those. Its fading multiplies with +0x70, so both work together.
namespace tint {
inline constexpr U32 White = 0xFFFFFFFFu, Colour = (FxLight * 255u / 100u) * 0x010101u | (FxOpacity * 255u / 100u) << 24;
inline constexpr UP StateAt = 0x10, ColourAt = 0x70, IdAt = 0x78, EngineAt = 0x90, ModelAt = 0x58, BulletIdAt = 0xA4, TrailAt = 0x38;
inline constexpr UP OwnerRva = 0x3D4180u, GroupRva = 0xAE4FB0u, BulletFxRva = 0x353590u, SetterRva = 0x2330E70u, TrailVtable = 0x2CB58D8u, TrailSlotRva = 0x2C16898u, TrailUpdateRva = 0x4C6480u;
struct Call { UP rva, target; U8 before; std::array<U8, 24> bytes; U8 n; };      // rva: the call; bytes: what stands there, from `before` bytes ahead of it
inline constexpr Call kCalls[6] = {
    {0xEDE94Au, OwnerRva, 7, {0x83,0x4b,0x14,0x08,0x48,0x8b,0xce,0xe8,0x31,0x58,0x4f,0xff,0x81,0x63,0x14,0xff,0xfb,0xff,0xff,0x0f,0xb6,0xc8}, 22},
    {0xEDE862u, GroupRva, 3, {0x48,0x8b,0xce,0xe8,0x49,0x67,0xc0,0xff,0x48,0x8b,0xc8,0x48,0x8d,0x54,0x24,0x30}, 16},
    {0x34B0A8u, BulletFxRva, 0, {0xe8,0xe3,0x84,0x00,0x00}, 5}, {0x3521A9u, BulletFxRva, 0, {0xe8,0xe2,0x13,0x00,0x00}, 5},
    {0x3525FCu, BulletFxRva, 0, {0xe8,0x8f,0x0f,0x00,0x00}, 5}, {0x3534DEu, BulletFxRva, 0, {0xe8,0xad,0x00,0x00,0x00}, 5},
};
constexpr bool Points(const Call& c) noexcept {      // the bytes really are a call of the target
    U32 d = 0; for (int i = 3; i >= 0; --i) d = d << 8 | c.bytes[c.before + 1 + i]; return c.bytes[c.before] == 0xE8 && U32(c.rva) + 5 + d == U32(c.target);
}
static_assert(Points(kCalls[0]) && Points(kCalls[1]) && Points(kCalls[2]) && Points(kCalls[3]) && Points(kCalls[4]) && Points(kCalls[5]));
inline constexpr std::array<U8, 24> kSetter{0x48,0x89,0x54,0x24,0x10,0x48,0x89,0x4c,0x24,0x08,0x56,0x57,0x48,0x83,0xec,0x28,0x48,0x8b,0x44,0x24,0x40,0x48,0x83,0x78};
inline std::atomic<U32> shotFx{}, on{}; inline std::atomic<bool> setter{};
inline std::atomic<Dispatch> beforeTrail{};
constexpr U32 Scaled(U32 colour, float by) noexcept {      // all four lanes: light and opacity
    U32 r = 0; const float k = by < 0 ? 0 : by > 1 ? 1 : by; for (int i = 0; i < 32; i += 8) r |= U32(float(colour >> i & 255u) * k + .5f) << i; return r;
}
static_assert(Scaled(White, 1.f) == White && Scaled(0x80402010u, .5f) == 0x40201008u && !Scaled(Colour, 0.f));
inline bool Dim(UP ins, float glow = 1.f) noexcept {
    __try { if (!ins || Read<U32>(ins + ColourAt) != White) return false; *reinterpret_cast<U32*>(ins + ColourAt) = Scaled(Colour, glow); return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// The copy's living effects are kept hold of the way the game does it (count at +8, the last one to let go deletes through the first function of the
// table), so that their colour can follow the fade. The count has no say in when an effect ends; once it has (+0x10 past 1) it is let go. An ended effect's
// particles belong to the engine alone: they are never touched, they die in the colour they have.
inline void LetGo(UP ins) noexcept {
    __try { if (InterlockedExchangeAdd(reinterpret_cast<volatile LONG*>(ins + 8), -1) == 1) (*reinterpret_cast<void(__fastcall**)(UP)>(Read<UP>(ins)))(ins); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void Keep(Veil& v, UP ins) noexcept {
    AcquireSRWLockExclusive(&v.lock);
    for (auto& h : v.held) if (!h.ins) { __try { InterlockedIncrement(reinterpret_cast<volatile LONG*>(ins + 8)); h = {ins, Colour}; ++v.kept; } __except (EXCEPTION_EXECUTE_HANDLER) { h = {}; } break; }
    ReleaseSRWLockExclusive(&v.lock);
}
inline void Paint(Veil& v, float glow, bool drop = false) noexcept {      // drop: let go of all of them
    v.glow.store(glow, std::memory_order_relaxed); UP over[Veil::Most]{}; U32 n = 0;
    AcquireSRWLockExclusive(&v.lock);
    for (auto& h : v.held) if (h.ins) {
        bool ended = true;
        __try {
            const U32 state = Read<U32>(h.ins + StateAt); ended = drop || state > 1;
            if (state <= 1) {
                const U32 c = Scaled(h.base, glow); *reinterpret_cast<U32*>(h.ins + ColourAt) = c;
                if (state == 1 && setter && Read<UP>(h.ins) == imageBase + TrailVtable) {
                    alignas(16) float lanes[4]; for (int i = 0; i < 4; ++i) lanes[i] = float(c >> (8 * i) & 255u) / 255.f;
                    Fn<void(__fastcall*)(UP, const float*)>(SetterRva)(h.ins + EngineAt, lanes);
                }
            }
        } __except (EXCEPTION_EXECUTE_HANDLER) {}
        if (ended) { over[n++] = h.ins; h = {}; }
    }
    ReleaseSRWLockExclusive(&v.lock);
    for (U32 i = 0; i < n; ++i) LetGo(over[i]);
}
inline Veil* Of(UP who) noexcept {      // the copy itself or its model
    if (who) for (auto& v : veils) if (const UP chr = v.chr.load(std::memory_order_relaxed); chr && (who == chr || who == Read<UP>(chr + ModelAt))) return &v;
    return nullptr;
}
inline void Made(UP who, UP ins) noexcept {
    Veil* v = Of(who); if (!v || !ins) return;
    for (const auto& t : kTwins) if (Read<U32>(ins + IdAt) == t.own) return;      // our own effects are as see-through as they should be
    if (Dim(ins, v->glow.load(std::memory_order_relaxed))) { ++v->dimmed; Keep(*v, ins); }
}
constexpr bool OwnBullet(U32 id) noexcept { return id >= ShotRow && id < ShotAtk; }
inline UP __fastcall ForCharacter(UP chr, UP ins) { Made(chr, ins); return Fn<UP(__fastcall*)(UP)>(OwnerRva)(chr); }
inline UP __fastcall ForModel(UP model, UP ins) { Made(model, ins); return Fn<UP(__fastcall*)(UP)>(GroupRva)(model); }
inline UP __fastcall ForBullet(UP bullet, UP out, UP fx, UP at, UP turn) {
    const UP r = Fn<UP(__fastcall*)(UP, UP, UP, UP, UP)>(BulletFxRva)(bullet, out, fx, at, turn);      // the entry: GameplayFixes comes along
    if (OwnBullet(Read<U32>(bullet + BulletIdAt)) && Dim(Read<UP>(out))) ++shotFx; return r;
}
inline UP __fastcall TrailUpdate(UP slot, UP b, UP owner, UP d) {
    const UP r = beforeTrail.load(std::memory_order_relaxed)(slot, b, owner, d);
    __try {
        if (Veil* v = Of(Read<UP>(owner))) if (const UP ins = Read<UP>(slot + TrailAt); ins && Read<UP>(ins) == imageBase + TrailVtable && Read<U32>(ins + StateAt) == 1) {
            const float k = v->glow.load(std::memory_order_relaxed); alignas(16) const float c[4] = {k * FxLight / 100.f, k * FxLight / 100.f, k * FxLight / 100.f, k * FxOpacity / 100.f};
            Fn<void(__fastcall*)(UP, const float*)>(SetterRva)(ins + EngineAt, c); ++v->blades;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return r;
}
// Each one by itself optional: without it the effects of that kind stay as bright as the player's.
inline U32 Prepare(std::vector<Patch>& patches) {
    const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(imageBase); const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(imageBase + dos->e_lfanew);
    U8* page = static_cast<U8*>(NearMemory(imageBase, nt->OptionalHeader.SizeOfImage)); if (!page) { Log("ECHO_TINT_PREPARE|on=0|near_memory"); return 0; }
    const UP at = reinterpret_cast<UP>(page); Code relay[3];
    for (int i = 0; i < 2; ++i) relay[i].bytes({0x48, 0x8B, 0xD3});      // mov rdx, rbx: the new effect
    relay[0].absolute(reinterpret_cast<UP>(&ForCharacter)); relay[1].absolute(reinterpret_cast<UP>(&ForModel)); relay[2].absolute(reinterpret_cast<UP>(&ForBullet));
    for (int i = 0; i < 3; ++i) memcpy(page + i * 0x40, relay[i].b.data(), relay[i].b.size());
    DWORD old{}; if (!VirtualProtect(page, 0x10000, PAGE_EXECUTE_READ, &old)) { Log("ECHO_TINT_PREPARE|on=0|protect"); return 0; }
    FlushInstructionCache(GetCurrentProcess(), page, 0x100); U32 ok = 0;
    for (U32 i = 0; i < 6; ++i) {
        const Call& c = kCalls[i]; if (!ExactGuard(c.rva - c.before, c.bytes.data(), c.n)) continue;
        auto p = JumpPatch(imageBase + c.rva, c.bytes.data() + c.before, 5, at + (i < 2 ? i : 2) * 0x40); if (!p.address) continue;
        p.after[0] = 0xE8; patches.push_back(std::move(p)); ok |= 1u << i;
    }
    setter = ExactGuard(SetterRva, kSetter.data(), kSetter.size());
    on = ok; Log("ECHO_TINT_PREPARE|on=%02X|trail=%u|colour=%08X", ok, unsigned(setter.load()), Colour); return ok;
}
}
// ---- how much of the copy is there
// ChrIns +0x270 is a factor of what the game draws the body, its armour and weapons with (0x3CF870: +0x268 the clip's own keys x +0x270 x +0x278 camouflage x +0x27C),
// and +0x274 what it changes by in a second (0x3E2170, every frame; 0x3CE050 / 0x3CE090 start a fade in / out). We set the factor each frame and keep the change at 0.
// Without this code in the exe: the ten 10 % steps of 影切 (the steps could be seen).
namespace body {
inline constexpr UP FactorAt = 0x270, ChangeAt = 0x274;
inline constexpr U8 kUpdate[] = {0xf3,0x0f,0x10,0x8f,0x74,0x02,0x00,0x00,0xf3,0x0f,0x10,0x15,0x1c,0x15,0xf1,0x02,0x0f,0x2e,0xce}, kChange[] = {0xf3,0x0f,0x59,0x46,0x08,0xf3,0x0f,0x58,0x87,0x70,0x02,0x00,0x00,0xf3,0x0f,0x11,0x87,0x70,0x02,0x00,0x00},
    kDraw[] = {0xf3,0x0f,0x59,0x83,0x68,0x02,0x00,0x00,0xf3,0x0f,0x59,0x83,0x70,0x02,0x00,0x00,0xf3,0x0f,0x59,0x83,0x78,0x02,0x00,0x00};
inline std::atomic<bool> smooth{};
inline void Check() noexcept { smooth = ExactGuard(0x3E2170u, kUpdate, sizeof kUpdate) && ExactGuard(0x3E218Au, kChange, sizeof kChange) && ExactGuard(0x3CF8BBu, kDraw, sizeof kDraw); }
inline bool Set(UP chr, float o) noexcept {
    __try { if (!chr) return false; *reinterpret_cast<float*>(chr + FactorAt) = o; *reinterpret_cast<float*>(chr + ChangeAt) = 0.f; return true; } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool Moved(UP chr, float o) noexcept { return chr && Read<float>(chr + FactorAt, o) != o; }      // someone else wrote it since (only counted: 0x4E30A0 and 0x3E8110 write it too)
}
// Does this character have an effect with this StateInfo now? What 0x40CD80 (projectiles, +0xE) and 0x415D50 (effects, +0x10) ask before they act.
inline bool NativeState(UP chr, std::uint16_t state) noexcept {
    __try { const UP held = chr ? Read<UP>(chr + 0x190) : 0; return held && Fn<bool(__fastcall*)(UP, std::uint16_t)>(StateRva)(held, state); } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline bool (*HasState)(UP, std::uint16_t) noexcept = &NativeState;
inline void Queue(const Shot& s) noexcept {
    AcquireSRWLockExclusive(&gate);
    Shot* to = &shots[0]; for (auto& x : shots) { if (x.row < 0) { to = &x; break; } if (x.due < to->due) to = &x; }
    *to = s; ReleaseSRWLockExclusive(&gate);
}
// One bullet event of the owner: an active event is dispatched every frame, one press fires once.
struct Fired { UP params{}; Time seen{}; };
inline Fired fired[24]{};
inline bool FirstFrame(UP params, Time now) noexcept {
    Fired* to = &fired[0];
    for (auto& f : fired) { if (f.params == params) { const bool first = now - f.seen > 80; f.seen = now; return first; } if (f.seen < to->seen) to = &f; }
    *to = {params, now}; return true;
}
// 0x40CDD4: on a sustained type 2 (+0xD == 1), dispatch continues every active
// frame. Our requests are one-shot: replay at Bullet.shootInterval only while
// those frames arrive. Never spawn an emitter that can outlive a release, pay
// FP again or need a remote stop. A hitch does not dump missed shots at once.
struct Pulse {
    UP owner{}, params{}; int behavior{}; Time seen{}, next{};
    bool Due(UP actor, UP p, int b, Time now, bool start, U32 rate) noexcept {
        const bool same=actor==owner && p==params && b==behavior && now>=seen;
        if (same && now==seen) return false;
        if (!same || start || now-seen>300) {
            *this={actor,p,b,now,now+rate};
            return true;
        }
        seen=now;
        if (!rate || now<next) return false;
        next+=((now-next)/rate+1)*rate;
        return true;
    }
};
inline std::array<Pulse,48> streams{};
inline bool DuePulse(UP owner, UP p, int b, Time now, bool start, U32 rate) noexcept {
    AcquireSRWLockExclusive(&gate);
    Pulse* slot=&streams.front();
    for(auto& x:streams) {
        if(x.owner==owner && x.params==p && x.behavior==b){slot=&x;break;}
        if(x.seen<slot->seen)slot=&x;
    }
    const bool fire=slot->Due(owner,p,b,now,start,rate);
    ReleaseSRWLockExclusive(&gate);
    return fire;
}
// The owner's own shot (TAE type 2), read the way 0x40CD80 does: hand byte +0x13 -> attack source, judge +8 -> BehaviorParam_PC.
inline void ShotSeen(UP self, UP ev, UP chr) noexcept {
    __try {
        const UP p = Read<UP>(ev + 8); if (!p) return;
        const bool start=Read<U8>(ev+0x18)!=0, held=Read<U8>(p+0xD)==1;
        if (!start && !held) return;
        if (const auto state = Read<std::uint16_t>(p + 0xE); state && !HasState(chr, state)) return;     // the extra of a relic or weapon effect he doesn't have
        const Time now = Now(); if (!held && !FirstFrame(p, now)) return;
        const int hand = Fn<int(__fastcall*)(UP, U8, UP)>(HandRva)(self, Read<U8>(p + 0x13), ev);
        const int source = Fn<int(__fastcall*)(UP, int)>(SourceRva)(chr, hand);
        const UP lookup = Read<UP>(Read<UP>(chr) + 0x328);
        const int behavior = reinterpret_cast<int(__fastcall*)(UP, int, int, int, U8)>(lookup)(chr, Read<int>(p + 8), source, 0, U8(Read<U8>(p + 0x10) == 1));
        const bool chase=localChase.load(std::memory_order_relaxed)!=0;
        const int row = ChaseShot(behavior,chase);
        if (held) {
            const U32 rate=RepeatMs(behavior);
            if (row<0 || (!rate && !start) || !DuePulse(chr,p,behavior,now,start,rate)) return;
        }
        if(chase && row>=0) MarkShot(behavior,now);
        static std::atomic<unsigned> lines{}; if (lines.fetch_add(1) < 160) Log("ECHO_SHOT_SEEN|judge=%d|behavior=%d|row=%d|dmy=%d|source=%d|state=%u", Read<int>(p + 8), behavior, row, Read<int>(p), source, unsigned(Read<std::uint16_t>(p + 0xE)));
        if (row >= 0) Queue({now + DelayMs, row, Read<int>(p), source});
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
// An effect of the clip that hangs on a state: the same effect without the condition when the owner has the state. fx: another effect in its place.
inline UP Conditional(Dispatch native, Veil& v, UP self, UP ev, UP p, std::uint16_t state, U32 fx, UP c, UP d) {
    if (state && !HasState(v.owner.load(std::memory_order_relaxed), state)) return 0;
    Veil::Plain* to = nullptr; for (auto& x : v.plain) if (x.of == p) { to = &x; break; }
    if (!to) { to = &v.plain[v.plainN++ % std::size(v.plain)]; to->of = p; }
    memcpy(to->data, reinterpret_cast<const void*>(p), Read<U32>(ev)==129u?32:24); memset(to->data + 0x10, 0, 2); if (fx) memcpy(to->data, &fx, 4);      // every time: a clip loaded again may put something else at the same address
    alignas(16) U8 own[0x40]; memcpy(own, reinterpret_cast<const void*>(ev), sizeof own); const UP q = reinterpret_cast<UP>(to->data); memcpy(own + 8, &q, 8);
    return native(self, reinterpret_cast<UP>(own), c, d);
}
inline void FeedTrail(Veil& v, UP self, bool first) noexcept {
    alignas(16) U8 ev[0x40]{}; const UP p = reinterpret_cast<UP>(&v.trail); const U32 type = 96;
    memcpy(ev, &type, 4); memcpy(ev + 8, &p, 8); ev[0x18] = first ? 1 : 0;
    __try { (void)beforeA.load()(self, reinterpret_cast<UP>(ev), 0, 0); } __except (EXCEPTION_EXECUTE_HANDLER) { v.shown = false; }
}
// Two private TAE cues are carriers for the weapon's presentation only. They normally
// give an SpEffect to the shooter. Resolve them on each machine, then apply the
// one-second visual on the non-attacking clone, never on the player.
constexpr U32 LookFor(U32 behavior) noexcept {
    switch(behavior) {
    case 600301028:return 8974250u; case 600310028:return 8974251u;
    case 600403028:return 8974252u; case 600810028:return 8974253u;
    case 600914028:return 8974254u; case 601115028:return 8974255u;
    case 601504028:return 8974256u; case 606751028:return 8974257u;
    case 609510028:return 8974258u; case 602301032:return 8974259u;
    default:return 0;
    }
}
inline void LookEvent(Veil& v,UP self,UP ev) noexcept {
    __try {
        const UP p=Read<UP>(ev+8);if(!p || !Read<U8>(ev+0x18))return;
        const int j=Read<int>(p+8);if(j!=6028 && j!=6032)return;
        const UP actor=v.owner.load(std::memory_order_relaxed);
        if(!actor || !HasState(actor,Read<std::uint16_t>(p+14)))return;
        const int hand=Fn<int(__fastcall*)(UP,U8,UP)>(HandRva)(self,Read<U8>(p+0x13),ev);
        const int src=Fn<int(__fastcall*)(UP,int)>(SourceRva)(actor,hand);
        const UP lookup=Read<UP>(Read<UP>(actor)+0x328);
        const U32 effect=LookFor(U32(reinterpret_cast<int(__fastcall*)(UP,int,int,int,U8)>(lookup)(actor,j,src,0,U8(Read<U8>(p+0x10)==1))));
        U32 empty=0;if(effect)v.look.compare_exchange_strong(empty,effect);
    } __except(EXCEPTION_EXECUTE_HANDLER) {}
}
inline void ShowLook(Veil& v,UP copy) noexcept {
    if(v.look.load(std::memory_order_relaxed)<=1 || !copy)return;
    const U32 fx=v.look.exchange(1);
    if(fx>=8974250u && fx<=8974259u)SN::ApplyHere(copy,fx);
}
inline UP Gate(Dispatch native, UP self, UP ev, UP c, UP d, bool second) {
    const UP chr = Read<UP>(self + 0x18);
    if (second && chr && chr == shooter.load(std::memory_order_relaxed) && Read<U32>(ev) == 2) ShotSeen(self, ev, chr);
    else if (chr) for (auto& v : veils) if (v.chr.load(std::memory_order_relaxed) == chr) {
        const U32 type = Read<U32>(ev), frame = frames.load(std::memory_order_relaxed); const bool shown = v.shown.load(std::memory_order_relaxed); const Time now = Now();
        if (type == 1 && Read<U8>(ev + 0x18)) v.hitAt = now;
        const bool fading = v.fading.load(std::memory_order_relaxed), want = shown && !fading && !v.bare.load(std::memory_order_relaxed) && ((now >= v.from.load() && now < v.until.load()) || (v.hitAt && now < v.hitAt + 130));
        if (want && v.stamp != frame) { v.stamp = frame; const bool first = !v.on; v.on = true; ++v.trails; FeedTrail(v, self, first); }     // not fed any more it ends by itself
        if (!want) v.on = false;
        if (type == 96) if (const UP p = Read<UP>(ev + 8)) if (const U32 own = TwinOf(Read<U32>(p))) {
            if (fading || !v.live.load(std::memory_order_relaxed)) { ++v.dropped; return 0; }      // never the solid one
            ++v.twins; return Conditional(native, v, self, ev, p, Read<std::uint16_t>(p + 0x10), own, c, d); }
        if(second && type==2 && shown && !fading && v.chase.load(std::memory_order_relaxed))LookEvent(v,self,ev);
        const bool voice = type == 129 && Read<int>(Read<UP>(ev + 8), 0) == 7;
        if (!Allowed(type, shown, fading) || voice) { ++v.dropped; return 0; }
        ++v.passed;
        if(type==129 && v.chase.load(std::memory_order_relaxed)) if(const UP p=Read<UP>(ev+8)) {
            const U32 sound=Read<U32>(p+4);
            if((sound==450154 || sound==450155) && Read<std::uint16_t>(p+16)==2094)
                return Conditional(native,v,self,ev,p,2094,0,c,d);
        }
        if (type == 96) if (const UP p = Read<UP>(ev + 8)) if (const auto state = Read<std::uint16_t>(p + 0x10)) return Conditional(native, v, self, ev, p, state, 0, c, d);
        break;
    }
    return native(self, ev, c, d);
}
inline UP __fastcall EventA(UP a, UP b, UP c, UP d) { return Gate(beforeA.load(std::memory_order_relaxed), a, b, c, d, false); }
inline UP __fastcall EventB(UP a, UP b, UP c, UP d) { return Gate(beforeB.load(std::memory_order_relaxed), a, b, c, d, true); }
inline bool Swap(UP rva, UP hook, std::atomic<Dispatch>& before, UP native = 0) noexcept {
    __try {
        auto* slot = reinterpret_cast<UP*>(imageBase + rva); const UP was = *slot; DWORD old{}, unused{};
        if (!was || (native && was != imageBase + native) || !VirtualProtect(slot, sizeof *slot, PAGE_READWRITE, &old)) return false;
        before = reinterpret_cast<Dispatch>(was);
        const bool ok = InterlockedCompareExchange64(reinterpret_cast<volatile LONG64*>(slot), LONG64(hook), LONG64(was)) == LONG64(was);
        VirtualProtect(slot, sizeof *slot, old, &unused); return ok;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
// Taken the first time somebody holds the card. No copy is made unless both are ours: without the filter it would hit by itself.
inline bool Hook() noexcept {
    static bool tried{}; if (tried) return gated; tried = true;
    UP bad = PC::AbiOk() ? 0 : 1;
    __try { for (const auto& g : kEntries) if (!bad && !SN::Same(g.rva, g.bytes.data(), g.bytes.size())) bad = g.rva; } __except (EXCEPTION_EXECUTE_HANDLER) { bad = 2; }
    const bool a = !bad && Swap(SlotARva, reinterpret_cast<UP>(&EventA), beforeA), b = a && Swap(SlotBRva, reinterpret_cast<UP>(&EventB), beforeB);
    if (a && b && tint::setter && Swap(tint::TrailSlotRva, reinterpret_cast<UP>(&tint::TrailUpdate), tint::beforeTrail, tint::TrailUpdateRva)) tint::on |= 0x40u;
    body::Check();
    gated = a && b; Log("ECHO_HOOK|on=%u|tint=%02X|a=%u|b=%u|smooth=%u|guard=%llx", unsigned(a && b), tint::on.load(), unsigned(a), unsigned(b), unsigned(body::smooth.load()), static_cast<unsigned long long>(bad)); return gated;
}

// ---- the second hit
inline std::atomic<U32> localRank{};
inline bool Tag(UP hit, U32 n) noexcept { return (Read<U32>(hit + 0x124 + 4 * (n / 32)) >> (n % 32) & 1u) != 0; }
inline bool Ranged(int type) noexcept { return R::general_v1::RangedType(type); }
// Hit rows a projectile with an echo of its own shares with a direct hit (kHandled leaves them out, else the direct hit had no echo): attack, the projectile's
// Bullet row. 永罚大剑's flying thorns were repeated twice, as a shot and as a strike . From shots.json and the regulation (fargroups.py).
struct Shared { U32 attack, bullet; };
inline constexpr Shared kShared[] = {{2210106u, 200070106u}, {2210116u, 200070116u}, {2210301u, 200070301u}, {2210306u, 200070306u}, {2210309u, 200070309u}, {2210311u, 200070311u}, {2210316u, 200070316u}, {2210319u, 200070319u}, {2210636u, 200070636u}, {17900210u, 17902905u}, {17900213u, 17902907u}, {17900244u, 17902912u}, {17900251u, 17902914u}, {17900341u, 17902929u}, {17900345u, 17902931u}, {17900357u, 17902933u}, {17900364u, 17902936u}, {17900365u, 17902937u}, {600000866u, 4750270u}};
// The source of a settled hit: hit +0x228, its kind by the third function of its table, 3 = a projectile (as the settlement asks, 0x43C140 / 0x43C204).
inline bool FiredAgain(UP hit, U32 attack) noexcept {
    const Shared* s = nullptr; for (const auto& x : kShared) if (x.attack == attack) s = &x;
    if (!s) return false;
    __try {
        const UP from = Read<UP>(hit + 0x228), table = from ? Read<UP>(from) : 0, kind = table ? Read<UP>(table + 0x10) : 0;
        return kind && reinterpret_cast<int(__fastcall*)(UP)>(kind)(from) == 3 && Read<U32>(from + tint::BulletIdAt) == s->bullet;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}
inline constexpr bool SlashCopy(U32 attack) noexcept { return attack >= 8974300u && attack <= 8974318u; }
// Does this settled hit of the local player come from a charged heavy or a weapon skill of a melee weapon?
// +0x122: 1 / 2 right / left hand, 12 weapon skill. Tags: 100 charged, 111 / 112 skills; 105, 113, 118 character skills and ultimates.
inline bool Counts(UP hit, U32 attack, int weaponType) noexcept {
    if ((attack>=1267300u && attack<=1267321u) || (attack>=1267160u && attack<=1267162u)) return false; // even for an art source (kind 12)
    if (attack == Strike || attack == 8975200u || CopiedShot(attack)) return false;    // ours, 影切, every copied projectile
    const U8 kind = Read<U8>(hit + 0x122); if (kind != 1 && kind != 2 && kind != 12) return false;
    if (Tag(hit, 105) || Tag(hit, 113) || Tag(hit, 118)) return false;
    if (kind != 12 && !Tag(hit, 100) && !Tag(hit, 111) && !Tag(hit, 112)) return false;
    if (gated && std::binary_search(std::begin(kHandled), std::end(kHandled), attack)) return false;                       // its projectile is fired again
    if (gated && (FiredAgain(hit, attack) || WolfShot(attack) || SlashCopy(attack))) return false;
    if (gated && RepeatedShot(attack,(FlameAtk(attack)||WaveAtk(attack))?Now():0)) return false;
    return weaponType >= 0 && !Ranged(weaponType);
}
inline std::atomic<unsigned> hitLines{}, strikeLines{};
inline void Record(UP module, UP attacker, UP hit) noexcept {
    const U32 rank = localRank.load(std::memory_order_relaxed); if (!rank || !hit || !attacker || attacker != LocalPlayer()) return;
    __try {
        if (Read<U32>(hit + 0x44, ~0u) != 1) return;
        const UP victim = Read<UP>(module + 8); if (!victim || Read<UP>(victim) != imageBase + SN::EnemyVtable) return;
        const U32 attack = Read<U32>(hit + 0x40); const int weapon = Read<int>(hit + 0x190, -1);
        const int type = weapon > 0 ? recluse_latent::WeaponTypeOf(weapon) : recluse_latent::ActiveHandWeaponType(attacker, RightReference(attacker, Read<U8>(hit + 0x122)));
        const int amount = Part(Read<int>(hit + 0x280), rank); const bool counts = amount > 0 && Counts(hit, attack, type);
        const auto at = SN::CurrentPoint(victim); if (!SN::Finite(at)) return;
        SN::Position p{Read<float>(hit + 0x1F0, NAN), Read<float>(hit + 0x1F4, NAN), Read<float>(hit + 0x1F8, NAN), 1.f};
        const float dx = p.x - at.x, dy = p.y - at.y, dz = p.z - at.z; const bool touch = SN::Finite(p) && dx * dx + dy * dy + dz * dz < 900.f;
        if (hitLines.fetch_add(1) < 200)
            Log("ECHO_HIT|attack=%u|kind=%u|weapon=%d|type=%d|counts=%u|hp=%d|echo=%d|contact=%u:%.2f,%.2f,%.2f", attack, unsigned(Read<U8>(hit + 0x122)), weapon, type, unsigned(counts), Read<int>(hit + 0x280), amount,
                unsigned(touch), double(dx), double(dy), double(dz));
        if (!counts) return;
        const Due d{Read<Time>(victim + 8), Now() + DelayMs, amount, touch ? dx : 0.f, touch ? dy : 1.f, touch ? dz : 0.f, 1};
        PutStrike(d,attack);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline bool IsStrike(UP attacker, UP hit) noexcept { return hit && attacker && Read<U32>(hit + 0x40) == Strike && Read<U32>(hit + 0x44, ~0u) == 1 && attacker == LocalPlayer(); }
// Everything the echo hits with, its projectiles too: ResolveHitObserver.h keeps it from the on-hit cards.
inline bool Own(UP attacker, UP hit) noexcept {
    return IsStrike(attacker, hit) || (hit && attacker && OwnShot(Read<U32>(hit + 0x40)) && Read<U32>(hit + 0x44, ~0u) == 1 && attacker == LocalPlayer());
}
// What the strike that just landed on this enemy is worth: the oldest one sent at it. 0 for somebody who only stood in the way.
inline int TakeStrike(Time victim) noexcept {
    int amount = 0; Due* old = nullptr;
    AcquireSRWLockExclusive(&gate);
    for (auto& x : dues) if (x.state == 2 && x.handle == victim && (!old || x.at < old->at)) old = &x;
    if (old) { amount = old->amount; *old = {}; }
    ReleaseSRWLockExclusive(&gate); return amount;
}
inline int StrikeAmount(UP module) noexcept {
    const UP victim = Read<UP>(module + 8); const int amount = victim ? TakeStrike(Read<Time>(victim + 8)) : 0;
    if (strikeLines.fetch_add(1) < 200) Log("ECHO_STRIKE|victim=%p|hp=%d", reinterpret_cast<void*>(victim), amount);
    return amount;
}
// A hit row of the echo's own projectile: ShotRate % in the row -> Share % per pick (of a copy that 弹幕大师 adds to it, a share of that: ScaleCopy)
inline bool ShotScale(U32 attack, U32& num, U32& den) noexcept {
    if (!OwnShot(attack)) return false;
    const U32 rank = localRank.load(std::memory_order_relaxed); num = Share * (rank ? (std::min)(rank, 4u) : 1u); den = attack == WolfOrbAtk || ChaseAtk(attack) ? 100u : ShotRate;
    if(ChaseBurst(attack)) {
        const UP data=LocalData();const int level=data?Read<int>(data+0x68,1):1;
        num*=ut_burst::LevelPermille(level);den*=1000u;
    }
    return true;
}

// ---- what it costs: frame times with an echo on screen and without, and our own share of a frame
struct Meter { std::uint64_t n{}, sum{}, max{}, slow{}; void Add(std::uint64_t us) noexcept { ++n; sum += us; if (us > max) max = us; slow += us > 25000; } double Mean() const noexcept { return n ? double(sum) / double(n) : 0; } };
inline Meter with{}, without{}, ours{};
inline std::uint64_t Micros() noexcept {
    static const LONGLONG hz = [] { LARGE_INTEGER q{}; QueryPerformanceFrequency(&q); return q.QuadPart > 0 ? q.QuadPart : 1; }();
    LARGE_INTEGER c{}; QueryPerformanceCounter(&c); return std::uint64_t(c.QuadPart / hz) * 1000000u + std::uint64_t(c.QuadPart % hz) * 1000000u / std::uint64_t(hz);
}
inline void Report() noexcept {
    static unsigned lines{}; if (lines < 240) { ++lines;
        Log("ECHO_PERF|echo_ms=%.2f|max=%.2f|slow=%llu/%llu|other_ms=%.2f|max=%.2f|slow=%llu/%llu|code_us=%.1f|max=%llu", with.Mean() / 1000, double(with.max) / 1000, with.slow, with.n, without.Mean() / 1000, double(without.max) / 1000,
            without.slow, without.n, ours.Mean(), ours.max); }
    with = without = ours = {};
}
// ---- the copies
inline PC::Kit Kit() noexcept {
    auto k = recluse_tree::kCloneKit; k.tag = "ECHO"; k.spiritSp = GoldSp; k.rightBlade = -1;      // -1: the owner's own weapons in both hands
    k.fallbackAction1 = 0; k.fallbackAction2 = 0; k.bulletSource = PC::kSourceNone;
    k.summonMistSp = 8975230; k.recallMistSp = 8975231; k.fadeFirst = 8975210; k.fadeLast = 8975219; k.fadeHoldMs = 550; k.fadeTailMs = 280; return k;
}
struct Ghost {
    PC::Slot slot{}; UP owner{}; Time handle{}, steam{}; U32 rank{};
    Watch watch{}; Path path{}; U32 next{}, now{};      // now = serial of the clip on the copy, when playing
    Time touchAt{}; bool playing{}, shown{}, fading{}, level{}, settled{}, away{}; Time base{}, shownAt{}, riseAt{}, fadeAt{}, syncAt{}; U32 alpha{}; float lift{}, floor{}, seen{}, from{}; U32 fought{};      // seen: how much of it is there; from: how much there was when it began to come or go
    U32 placed{}, refused{}, action{}, solid{}; U8 layer{0xff};
};
inline Ghost ghosts[Seats]{};
#include "EchoPose.h"
// Solid ground under this character now? Physics module +0x92 (standing), +0x93 (touching): what the behaviour script's IsFalling asks (0x442160).
inline bool Grounded(UP chr) noexcept {
    __try { const UP m = chr ? Read<UP>(chr + 0x1b8) : 0, ph = m ? Read<UP>(m + 0x68) : 0; return !ph || Read<UP>(ph + 8) != chr || Read<U8>(ph + 0x92) || Read<U8>(ph + 0x93); } __except (EXCEPTION_EXECUTE_HANDLER) { return true; }
}
// Nobody can touch the copy. It is held in place by the warp of every frame, and for a held body the game picks a layer of its own (0x32) before it looks
// at the "no hits" bit of PC::NoCharacterHit: the player stood on it and hung in the air . Bit 0x40 comes first: terrain only, held or not.
inline void Untouchable(Ghost& g) noexcept {
    (void)PC::NoCharacterHit(Kit(), g.slot.actor);
    __try {
        const UP ctrl = Read<UP>(g.slot.actor + 0x60), proxy = ctrl ? Read<UP>(ctrl + 0x28) : 0;
        if (!proxy || Read<UP>(ctrl) != imageBase + PC::kPlayerCtrlVtable || Read<UP>(ctrl + 0x10) != g.slot.actor) return;
        const U8 before = Read<U8>(proxy + 0xEC);
        if (!(Read<U32>(ctrl + 0xF8) & 0x40u)) Fn<void(__fastcall*)(UP, U8)>(OutOfPlayRva)(ctrl, 1);
        const U8 after = Read<U8>(proxy + 0xEC); if (after != 1) ++g.solid;
        static std::atomic<unsigned> lines{}; if (after != g.layer && lines.fetch_add(1) < 60) Log("ECHO_LAYER|seat=%u|was=%02x|layer=%02x|held=%u|flags=%08X", U32(&g - ghosts), before, after, unsigned(Read<U8>(proxy + 0x114)), Read<U32>(ctrl + 0xF8));
        g.layer = after;
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline U32 Index(const Ghost& g) noexcept { return U32(&g - ghosts); }
inline U32 RankOf(UP actor) noexcept {
    U8 on[4]{}; if (!actor || !R::Present(actor, Tiers.data(), 4, on, nullptr, true)) return 0;
    for (U32 n = 4; n; --n) if (on[n - 1]) return n; return 0;
}
inline bool Drop(Ghost& g, UP world, const char* why) noexcept {
    Veil& v = veils[Index(g)]; v.live = v.shown = v.fading = false; tint::Paint(v, 0.f, true);
    const bool gone = PC::Destroy(Kit(), g.slot, world, why);
    if (gone) { v.chr = 0; v.on = false; g = {}; } return gone;       // a delete the game refused: still filtered, tried again by Watch
}
inline void Hidden(Ghost& g) noexcept {
    { Veil& v = veils[Index(g)]; v.live = v.shown = v.fading = false; tint::Paint(v, 0.f); }      // those of its weapons stay with it, dark
    if (body::smooth) (void)body::Set(g.slot.actor, 0.f);      // stays gone until Reveal, whenever the hiding effect takes hold
    __try { if (g.alpha) SN::RemoveEffect(g.slot.actor, g.alpha); if (!SN::HasEffect(g.slot.actor, Kit().hideSp)) SN::ApplyHere(g.slot.actor, Kit().hideSp); } __except (EXCEPTION_EXECUTE_HANDLER) {}
    PC::DressEffects(g.slot.actor,false);
    g.alpha = 0; g.seen = 0; g.shown = g.fading = false; g.slot.phase = PC::Phase::Parked;
}
inline bool Play(const SN::Identity& t, U32 id) noexcept {      // over whatever it plays now (beast_ride::Play)
    if (!t.behavior || Read<UP>(t.behavior + 8) != t.actor || (Read<U8>(t.actor + 0x551) & 1)) return false;
    const UP h = t.behavior + 0x1800; if (Read<UP>(h + 8) != t.actor || SN::ActionIndex(t.behavior, id) < 0) return false;
    if (!SN::SetValue(h + 0x24, id) || !SN::SetBit(h + 0x34, 0xff, false)) return false;
    return Fn<bool(__fastcall*)(void*)>(SN::ActionStartRva)(reinterpret_cast<void*>(h));
}
inline void Opacity(Ghost& g, float o) noexcept {
    if (body::smooth && body::Moved(g.slot.actor, g.seen)) ++g.fought;
    g.seen = o = o < 0 ? 0 : o > 1 ? 1 : o; tint::Paint(veils[Index(g)], o);
    if (body::smooth) { (void)body::Set(g.slot.actor, o); return; }
    const U32 next = o >= .95f ? 0u : 8975210u + U32((o > 0 ? o : 0.f) * 10.f + .5f); if (next == g.alpha) return;
    __try { if (g.alpha) SN::RemoveEffect(g.slot.actor, g.alpha); if (next && !SN::HasEffect(g.slot.actor, next)) SN::ApplyHere(g.slot.actor, next); g.alpha = next; } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
inline void Fade(Ghost& g, Time t) noexcept { g.fading = true; g.fadeAt = t; g.from = g.seen; veils[Index(g)].fading = true; }      // from what is there of it now
inline void Rise(Ghost& g, Time t) noexcept { g.fading = false; g.riseAt = t; g.from = g.seen; veils[Index(g)].fading = false; }
inline float Seen(const Ghost& g, Time t) noexcept { return g.fading ? g.from * (1.f - Curve(float(t - g.fadeAt) / float(FadeMs))) : g.from + (1.f - g.from) * Curve(float(t - g.riseAt) / float(RiseMs)); }
// He stands on the ground here, and just before and after at the same height: so will the echo beside him. In the air it keeps his height exactly.
// (The height alone is not enough: at the top of a leap it is just as flat, and the echo was let go up there. .)
inline bool Level(const Ghost& g, Time t) noexcept {
    Pose p0{}, p1{}, p2{}; const bool have = g.path.At(t - DelayMs, p1) && g.path.At(t - DelayMs - 300, p0) && g.path.At(t - DelayMs + 300, p2);
    return have && p0.ground && p1.ground && p2.ground && std::fabs(p1.y - p0.y) < .3f && std::fabs(p2.y - p1.y) < .3f;
}
inline void Reveal(Ghost& g, Time t) noexcept {
    const auto k = Kit(); const UP a = g.slot.actor;
    __try {
        PC::ClearHideAndFade(k, a); for (U32 sp : {k.spiritSp, k.protectSp}) if (!SN::HasEffect(a, sp)) SN::ApplyHere(a, sp);
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    g.level = Level(g, t); g.shown = true; g.settled = false; g.lift = 0; g.shownAt = t; g.alpha = 0; Opacity(g, 0.f); Rise(g, t);
    { Pose p{}; g.floor = g.path.At(t - DelayMs, p) ? p.y : 0.f; }
    veils[Index(g)].shown = true;
}
// The next clip whose moment has come. One that was cut before its first hit is passed over.
inline void Begin(Ghost& g, const SN::Identity& id, Time t) noexcept {
    if (g.watch.n - g.next > Watch::Count) g.next = g.watch.n - Watch::Count;
    while (g.next != g.watch.n && t >= g.watch.Of(g.next).start + DelayMs) {
        const U32 s = g.next++; Cue& c = g.watch.Of(s); if (c.Missed()) continue;
        if (t > c.start + DelayMs + 400) continue;          // too late to be in step
        const bool stage = IsStage(c.clip); if (stage && (!g.shown || g.fading)) continue;      // never out of nothing
        EquipCue(g.slot,g.owner,c.weapons);
        const bool ok = Play(id, c.clip->id); g.action = c.clip->id;
        static std::atomic<unsigned> lines{};
        if (lines.fetch_add(1) < 240) Log("ECHO_PLAY|seat=%u|clip=%u|stage=%u|ok=%u|index=%d|first=%u|last=%u|late=%llu", Index(g), c.clip->id, unsigned(stage), unsigned(ok), id.behavior ? SN::ActionIndex(id.behavior, c.clip->id) : -2, unsigned(c.clip->first), unsigned(c.clip->last), t - c.start - DelayMs);
        if (!ok) { if (g.shown && !g.fading) Fade(g, t); g.playing = false; if (!g.shown) veils[Index(g)].live = false; continue; }
        if (g.fading) Rise(g, t);      // the next blow while it was going: it comes back from where it was (it used to vanish at once)
        g.playing = true; g.now = s; g.base = c.start + DelayMs; g.slot.phase = PC::Phase::Casting;
        Veil& v = veils[Index(g)]; v.live = true; v.chase = Chase(c.clip->id)!=nullptr; v.look=0; v.from = g.base + c.clip->first - (std::min)(Time(c.clip->first), Time(100)); v.until = g.base + c.clip->first + 130; if (stage || c.clip->id == WolfDive || c.clip->id == AirSlash) v.from = v.until = 0; v.bare = Bodyless(c.clip->id, c.clip->first);     // no blade in sight, no trail
        SN::Position dp{}, dr{}; v.trail.dmy = PC::DmyPose(g.slot.actor, 10300, dp, dr) ? 10300 : 10100;
    }
}
// Out of the air: is what comes after this dive the blow on the ground?
inline bool Lands(Watch& w,U32 now,U32 next) noexcept {
    const Cue& c=w.Of(now);
    if(c.clip->id==AirSlash)return next!=w.n && w.Of(next).clip->id==AirLand;
    if(Chase(c.clip->id))return c.Reached()>=c.clip->first;
    return c.clip->id!=WolfDive || (next!=w.n && w.Of(next).clip->id==WolfLand);
}
inline bool Done(Watch& w,U32 now,U32 next,Time age) noexcept {
    const Cue& c=w.Of(now);
    // The air timer can freeze or be replaced by a free fall. Only a recorded landing may show it.
    if(c.clip->id==AirSlash) return next!=w.n && w.Of(next).clip->id!=AirLand;
    const bool cut=c.Cut();
    return c.Missed() || age >= (cut ? (std::min)(c.Reached(), Time(c.clip->last)) : c.clip->last) + (cut ? 0u : TailMs);
}
inline bool Link(const Cue& c,const Cue* nx,Time t) noexcept {
    if(!nx||nx->Missed())return false;
    const Time slack=NextSlash(c.clip->id,nx->clip->id)?DelayMs:(SameSkill(nx->clip->id,c.clip->id)?ChainMs:BridgeMs);
    return nx->start+DelayMs<=t+slack;
}
constexpr bool Carried(const Pose& p, float floor) noexcept { return p.ground && p.y - floor < .25f && floor - p.y < .25f; }
inline void Stand(Ghost& g, const SN::Reading& r, Time t) noexcept {
    const auto home = SN::Placement(g.owner); Pose p{}; if (!SN::Finite(home) || !g.path.At(t - DelayMs, p)) return;
    // A fixed warp keeps the character fixed for about 0.2 s, so the ground gets the hidden copy LooseMs before it steps out.
    SN::Position to{home.x + p.x, home.y + p.y, home.z + p.z, 1.f}; bool hold = true;
    if (!g.shown && (g.playing || g.next != g.watch.n)) {
        const Cue& c = g.watch.Of(g.playing ? g.now : g.next); if (t + LooseMs >= c.start + DelayMs + ShowAt(*c.clip) && Level(g, t)) { to.y = r.point.y; hold = false; }
    }
    if (g.shown) {
        const float u = Curve(float(t - g.shownAt) / float(StepMs)); const auto side = ::blind_sword::Beside(SN::Position{}, p.yaw); to.x += u * side.x; to.z += u * side.z;
        // While it steps aside the ground carries it, and shows how much lower or higher that is than his way. Only as long as he stands himself: a leap that
        // began in this time was taken for a slope (永罚大剑, .7 m too low, its landing was in the floor).
        if (g.level && !g.settled && u < 1 && Carried(p, g.floor)) { g.lift = std::clamp(r.point.y - to.y, -.7f, .7f); to.y = r.point.y; hold = false; }
        else { g.settled = true; to.y += g.lift; }
    }
    if (!SN::Finite(to)) return;
    const SN::Position turn{0.f, std::remainder(p.yaw, 2 * Pi), 0.f, 0.f}; bool ok = SN::WarpTo(r.identity, to, turn, hold);
    if (!ok && !hold && g.shown) { ++g.refused; ok = SN::WarpTo(r.identity, to, turn, true); }       // still fixed: at this height, but in step
    if (ok) { SN::Place(g.slot.actor, to); ++g.placed; } else ++g.refused;
}
inline void Step(Ghost& g, UP world, Time t) noexcept {
    if (!g.owner || SN::Resolve(world, g.handle) != g.owner) return;
    SN::Position rel{}; if (::blind_sword::Relative(g.owner, rel)) g.path.Push(t, rel, SN::Yaw(g.owner), Grounded(g.owner));
    Entry e[10]{}; U32 k = 0;
    if (const UP ta = sinner_invasion::TimeAct(g.owner)) {
        const U32 w = Read<U32>(ta + 0xe8, 99);
        if (w < 10) for (U32 back = 1; back <= 10; ++back) { const UP at = ta + 0x20 + ((w + 10 - back) % 10) * 0x14; e[k++] = {Read<std::int32_t>(at, -1), Read<float>(at + 8)}; }
    }
    const U32 had=g.watch.n;
    bool follows=false;
    for(U32 i=0;i<k;++i) if(Chase(U32(e[i].id))) {follows=ChaseOwner(g.owner,g.rank);break;}
    g.watch.Sample(e,k,t,g.owner,follows);
    if(!Index(g)) {
        for(U32 i=had;i<g.watch.n;++i) OnChaseCue(g.watch.Of(i).clip->id);
        const Cue* recent=g.watch.n?&g.watch.Of(g.watch.n-1):nullptr;
        const bool diving=pendingDive.load(std::memory_order_relaxed);
        // A held final pose can stop advancing in TimeAct, or turn into FallLoop.
        // Give the native landing transition a few frames after touching the ground.
        if(diving && recent && !recent->open && Grounded(g.owner)) {
            if(!g.touchAt)g.touchAt=t;
            else if(t-g.touchAt>250) FinishDive(false);
        } else g.touchAt=0;
        const bool waiting=pendingDive.load(std::memory_order_relaxed);
        const U32 chase=waiting?AirSlash:(follows && recent && recent->open && Chase(recent->clip->id)?recent->clip->id:0u);
        localChase=chase;
        bool in=waiting;
        for(const auto& c:g.watch.cue) in |= c.open && !IsStage(c.clip) && (!Chase(c.clip->id)||chase!=0);
        shooter=in && gated ? g.owner : 0;
    }
    auto& s = g.slot; if (!s.actor || s.world != world || (s.phase != PC::Phase::Parked && s.phase != PC::Phase::Casting)) return;
    if (Index(g)) {     // a teammate's echo is only a look: not from far away
        const auto me = SN::CurrentPoint(LocalPlayer()), he = SN::CurrentPoint(g.owner); const float dx = me.x - he.x, dy = me.y - he.y, dz = me.z - he.z, dd = dx * dx + dy * dy + dz * dz;
        if (SN::Finite(me) && SN::Finite(he)) g.away = dd > (g.away ? 45.f * 45.f : 55.f * 55.f); if (g.away && !g.playing) g.next = g.watch.n;
    }
    const bool busy = g.playing || g.shown || g.next != g.watch.n; if (!busy) return;
    const auto r = SN::ReadActor(world, s.actor);
    if (!r.valid || r.identity.handle != s.handle || PC::Dead(r)) { Drop(g, world, r.valid ? "dead" : "lost"); return; }
    if (r.aiKnown && r.aiEnabled) (void)SN::Ai(r.identity, false);
    Untouchable(g);
    if (had != g.watch.n && !g.shown) (void)PC::SyncLook(s, g.owner, false, -1);
    Begin(g, r.identity, t);
    if (g.playing) {
        const Cue& c = g.watch.Of(g.now); const Time age = t - g.base;
        const bool over = Done(g.watch,g.now,g.next,age) ||
            (c.clip->id==AirSlash && g.next==g.watch.n && !c.open && !g.shown && Grounded(g.owner) && t>c.moved+350);
        if (!g.shown && !over && age >= ShowAt(*c.clip) && Lands(g.watch, g.now, g.next)) Reveal(g, t);
        if (over && !g.fading) {
            const Cue* nx = g.next != g.watch.n ? &g.watch.Of(g.next) : nullptr;
            const bool more = g.shown && Link(c,nx,t);
            if (!g.shown) { g.playing = false; Hidden(g); }
            else if (!more) Fade(g, t);
        }
    }
    if(g.shown && !g.fading && Chase(g.action))ShowLook(veils[Index(g)],s.actor);
    if (g.shown) Opacity(g, Seen(g, t));
    mirror::Follow(Index(g), g.owner, g.handle, s.actor, s.handle, t, t - DelayMs, g.shown);
    if (g.shown && g.fading && t - g.fadeAt >= FadeMs) {
        auto& v = veils[Index(g)]; const auto posed = mirror::Take(Index(g)); static std::atomic<unsigned> lines{};
        if (lines.fetch_add(1) < 240) Log("ECHO_DONE|seat=%u|clip=%u|shown_ms=%llu|placed=%u|refused=%u|fought=%u|level=%u|lift=%.2f|solid=%u|dropped=%u|passed=%u|trails=%u|twins=%u|dimmed=%u|kept=%u|blades=%u|shot_fx=%u|tint=%02X|posed=%u|pose_late=%u|pose_missed=%u", Index(g), g.action, t - g.shownAt, g.placed, g.refused, g.fought, unsigned(g.level), double(g.lift), g.solid,
            v.dropped.exchange(0), v.passed.exchange(0), v.trails.exchange(0), v.twins.exchange(0), v.dimmed.exchange(0), v.kept.exchange(0), v.blades.exchange(0), tint::shotFx.exchange(0), tint::on.load(), posed.wrote, posed.late, posed.missed);
        Report();
        g.placed = g.refused = g.solid = g.fought = 0; g.playing = false; Hidden(g); return;
    }
    if (g.playing || g.shown || g.next != g.watch.n) Stand(g, r, t);
}
// A character looks along yaw + pi, a projectile flies along the z axis of its rotation (with the plain yaw the echo's laser went backwards).
inline SN::Position Ahead(float yaw) noexcept { return {-std::sin(yaw), 0.f, -std::cos(yaw), 0.f}; }
// Straight ahead; at a locked enemy in front also up or down to it.
inline SN::Position Aim(const SN::Position& from, float yaw) noexcept {
    const auto front = Ahead(yaw); float x = front.x, y = 0, z = front.z;
    __try {
        const auto h = PC::LocalLockHandle(); const UP a = h ? SN::Resolve(SN::World(), h) : 0;
        if (a && Read<UP>(a) == imageBase + SN::EnemyVtable) {
            const auto p = SN::CurrentPoint(a); const float dx = p.x - from.x, dy = p.y + 1.f - from.y, dz = p.z - from.z, flat = std::sqrt(dx * dx + dz * dz);
            if (flat > .5f && dx * x + dz * z > .5f * flat && std::fabs(dy) < flat) { const float l = std::sqrt(flat * flat + dy * dy); x = dx / l; y = dy / l; z = dz / l; }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    const float l = std::sqrt(x * x + z * z); alignas(16) PC::Mat4 m{};
    const float right[3] = {z / l, 0, -x / l}, up[3] = {y * right[2], z * right[0] - x * right[2], -y * right[0]};
    for (int i = 0; i < 3; ++i) { m.m[0][i] = right[i]; m.m[1][i] = up[i]; }
    m.m[2][0] = x; m.m[2][1] = y; m.m[2][2] = z; m.m[3][0] = from.x; m.m[3][1] = from.y; m.m[3][2] = from.z; m.m[3][3] = 1;
    SN::Position p{}, rot{}; return PC::MatrixPose(m, p, rot) ? rot : SN::Position{0.f, std::remainder(yaw + Pi, 2 * Pi), 0.f, 1.f};
}
// The owner's own second hits and shots whose moment has come.
inline void Fire(UP player, UP world, Time t) noexcept {
    Shot out[8]{}; Due hits[16]{}; U32 a = 0, b = 0;
    AcquireSRWLockExclusive(&gate);
    for (auto& x : shots) if (x.row >= 0 && t >= x.due && a < 8) { out[a++] = x; x = {}; }
    for (auto& x : dues) { if (x.state == 2 && t > x.at + 400) x = {}; else if (x.state == 1 && t >= x.at && b < 16) { x.state = 2; x.at = t; hits[b++] = x; } }
    ReleaseSRWLockExclusive(&gate);
    for (U32 i = 0; i < b; ++i) {
        const UP v = SN::Resolve(world, hits[i].handle); bool ok = false;
        if (v && Read<UP>(v) == imageBase + SN::EnemyVtable) if (const UP d = SN::DataModule(v); d && Read<U32>(d + 0x140)) {
            auto p = SN::CurrentPoint(v); p.x += hits[i].x; p.y += hits[i].y; p.z += hits[i].z;
            ok = SN::Finite(p) && PC::EmitAsPlayer(player, Strike, p, SN::Position{0.f, SN::Yaw(player), 0.f, 1.f}, PC::kSourceNone);
        }
        if (!ok) (void)TakeStrike(hits[i].handle);
    }
    const Ghost& g = ghosts[0];
    for (U32 i = 0; i < a; ++i) {
        const UP from = g.slot.actor && g.playing ? g.slot.actor : player; SN::Position p{}, rot{};
        const int via = PC::SourcePose(from, out[i].dmy, p, rot); if (via < 0) continue;
        rot = FlatShot(out[i].row) ? SN::Position{0.f, std::remainder(SN::Yaw(from) + Pi, 2 * Pi), 0.f, 1.f} :
            WolfRise(out[i].row) ? SN::Position{0.f, std::remainder(SN::Yaw(from) + Pi, 2 * Pi), 0.f, 1.f} : Aim(p, SN::Yaw(from)); PC::ShotInfo si{};
        const bool ok = PC::EmitAsPlayer(player, ShotRow + U32(out[i].row), p, rot, out[i].source, &si);
        static std::atomic<unsigned> lines{};
        if (lines.fetch_add(1) < 120) Log("ECHO_SHOT|row=%d|dmy=%d|via=%d|copy=%u|ok=%u|source=%d|weapon=%d|bullet=%d|late=%llu|rot=%.2f,%.2f", out[i].row, out[i].dmy, via, unsigned(from != player), unsigned(ok), si.src, si.weapon, si.bullet, t - out[i].due, double(rot.x), double(rot.y));
    }
}
inline void Frame(UP player) noexcept {
    const auto& scene = recluse_tree::g_scene; if (!player || player != scene.player || !scene.world || scene.world != SN::World() || !scene.Open()) return;
    static std::uint64_t lastUs{}; const std::uint64_t us = Micros(); bool any = false; for (const auto& g : ghosts) any |= g.shown;
    if (lastUs && us > lastUs && us - lastUs < 500000) (any ? with : without).Add(us - lastUs); lastUs = us;
    ++frames; const Time t = Now();
    for (auto& g : ghosts) if (g.owner && g.slot.phase != PC::Phase::Retiring) {
        if (!g.shown) tint::Paint(veils[Index(g)], 0.f);
        __try { Step(g, scene.world, t); } __except (EXCEPTION_EXECUTE_HANDLER) { static std::atomic<unsigned> lines{}; if (lines.fetch_add(1) < 8) Log("ECHO_FAULT|seat=%u", Index(g)); }
    }
    if (localRank.load()) { __try { Fire(player, scene.world, t); } __except (EXCEPTION_EXECUTE_HANDLER) {} }
    ours.Add(Micros() - us);
}
inline recluse_tree::CloneScene previous{};
inline void Forget() noexcept { AcquireSRWLockExclusive(&gate); shots = {}; dues = {}; streams = {}; StopChase(); ReleaseSRWLockExclusive(&gate); shooter = 0; localRank = 0; }
inline void Watcher() noexcept {      // every tick, before the gameplay gates (as blind_sword::Watch)
    const auto& scene = recluse_tree::g_scene; const bool changed = scene.Changed(previous); previous = scene;
    if (changed) Forget();
    for (auto& g : ghosts) if ((changed && (g.owner || g.slot.actor)) || g.slot.phase == PC::Phase::Retiring) Drop(g, scene.world, "scene");
}
// The game frees a teammate the moment he leaves, the list below is up to 500 ms old: PC::Tick then asked a freed character where it
// stands and the whole Core went off (beta9: FB-1bcc05b6, FB-3ab9ee6a, FB-ebe22470). blind_sword asks the same way before its own.
inline void Leave(UP world) noexcept {
    for (U32 k = 1; k < Seats; ++k) if (Ghost& g = ghosts[k]; g.owner && g.slot.phase != PC::Phase::Retiring && SN::Resolve(world, g.handle) != g.owner) Drop(g, world, "left");
}
inline void Keep(Ghost& g, UP world, std::uint64_t now) noexcept {
    __try { PC::Tick(Kit(), g.slot, world, g.owner, true, ::blind_sword::Map(), now); }
    __except (EXCEPTION_EXECUTE_HANDLER) { static std::atomic<unsigned> lines{}; if (lines.fetch_add(1) < 8) Log("ECHO_FAULT|seat=%u|at=keep", Index(g)); }
}
inline void Tick(UP player, std::uint64_t now) noexcept {
    const auto& scene = recluse_tree::g_scene; int hp = 0, maxHp = 0;
    if (!player || player != scene.player || !scene.Open()) return;
    const bool alive = recluse_tree::ReadHp(player, hp, maxHp) && hp > 0; const U32 rank = alive ? RankOf(player) : 0;
    if (!rank && localRank.load()) Forget();
    localRank = rank; Ghost& own = ghosts[0];
    if (!rank) { if (own.owner && own.slot.phase != PC::Phase::Retiring) Drop(own, scene.world, "off"); }
    else if (own.owner != player) { if (!own.owner || Drop(own, scene.world, "owner")) { own.owner = player; own.handle = Read<Time>(player + 8); } }
    own.rank = rank;
    static std::uint64_t rosterAt{};
    if (now >= rosterAt) {
        if(rank) { R::rowsync::Touch(player,ClawCard); R::rowsync::TouchAll(player,Tiers.data(),U32(Tiers.size())); }
        rosterAt = now + 500; UP mates[Seats]{}; const bool room = C::party.count >= 2 && SN::RosterAbi(); const U32 n = room ? SN::Teammates(scene.world, mates, Seats - 1) : 0; bool kept[Seats]{};
        for (U32 i = 0; i < n; ++i) {
            const U32 r = RankOf(mates[i]); if (!r) continue; const Time h = Read<Time>(mates[i] + 8); Ghost* seat = nullptr;
            for (U32 k = 1; k < Seats && !seat; ++k) if (ghosts[k].owner == mates[i] && ghosts[k].handle == h) seat = &ghosts[k];
            for (U32 k = 1; k < Seats && !seat; ++k) if (!ghosts[k].owner && !ghosts[k].slot.actor) seat = &ghosts[k];
            if (!seat) continue; seat->owner = mates[i]; seat->handle = h; seat->steam = SN::SteamOf(mates[i]); seat->slot.ownerSteam = seat->steam; seat->rank = r; kept[Index(*seat)] = true;
        }
        for (U32 k = 1; k < Seats; ++k) if (!kept[k] && ghosts[k].owner && ghosts[k].slot.phase != PC::Phase::Retiring) Drop(ghosts[k], scene.world, "left");
    }
    Leave(scene.world);
    bool any = false; for (const auto& g : ghosts) any |= g.owner != 0;
    if (any && Hook()) mirror::Start();
    if (any && Hook()) for (auto& g : ghosts) {
        if (!g.owner || g.playing || g.shown || (g.slot.phase != PC::Phase::None && g.slot.phase != PC::Phase::Parked)) continue;
        Keep(g, scene.world, now);
        veils[Index(g)].owner = g.owner; veils[Index(g)].chr = g.slot.actor;       // filtered from its first frame on: the clip starts long after
    }
    Frame(player);
}
}
