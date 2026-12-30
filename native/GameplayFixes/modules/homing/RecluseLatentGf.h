// Recluse-derived latent abilities GF module.
// Included by LionVolley.cpp inside its anonymous namespace right after MultiShot.h.
// Handles:
//   1. 【隐士】强化混合魔法 (8972244, Plan 7A): swaps 25 Magic Cocktail AoE/field/wave bullets -> enlarged copies (9795100..9795124;
//      1.5x radius, plus the card row's x1.2 tag-122 damage).
//   2. 卡利亚的盟誓 (8972241):
//      - Reads spell Bullet->AtkParam_Pc damage element and reports exact element (1..4) to Core for right-hand enchant upgrade.
//      - Swaps Carian blade wave root (9795010) -> enchant element variant (9795011..9795014), else the weapon's own element,
//        else the plain 气刃 9795019.
//      - Records blade-tip probes (9795009) and rolls the waves (9795010..9795014, 9795019) to follow the 3D swing via weaponmaster::RollTo.
//   3. 【隐士】元素超载: casting a three-affinity cocktail also casts its partner from the same request
//      (same hand, aim and lock target, native rows and values): Gravity Orb <-> Lightning Rod, Affinity Breath -> Cold Storm,
//      Cold Storm -> ring Affinity Breath. Affinity Breath itself becomes a 12-way ring (9795030..9795033), and the local caster
// gets Core's guard 8973230 (damage x0.2, no poise damage) while a ring breath lasts. the partner Cold Storm lasts as
//      long as a native one (carrier 9795026/9795027 adds four more storm fields).
//       Partner timing:
//      - Gravity Orb -> rod at the start of the cast: a535 45010 fires Magic 8020 RefId2 = probe 9795028 at frame 10; overload
//        owners get it as rod root 9795029 (native 10802200 under its own ID), everyone else keeps the inert probe.
//      - Rod -> Gravity Orb before the strike: the rod field 10802212 (strikes on expiry at 5.4 s) gets timer 9795042, which
//        lands the orb at 3.65 s (blast 5.30 s).
// every partner runs on private copies of the native chain with x0.7 hits
//        (IDs in RecluseLatentPartners.gen.h). A copied rod field is not 10802212, so a triggered
// rod never makes an orb timer (the previous per-owner record is gone); 7A swaps copies to their 1.5x twins.
//      - The ring breath sprays for the whole breath: swapped roots repeat every 0.3 s under the held breath event (params);
//        the ring a Cold Storm triggers is carriers 9795034/35 (7A 36/37) dropping one-shot volleys for 2.3 s.
//   4. 百智的盟誓 (8972242): lifts the hover glintblade (9795020) from dummy 220 (chest) to above the head, so it stands
//       still like Magic Glintblade before it fires.
namespace recluse_latent_gf {
constexpr int kCardCarian = 8972241, kCardCocktailUp = 8972244;
constexpr int kCarianProbe = 9795009, kCarianWaveRoot = 9795010, kCarianWaveMin = 9795010, kCarianWaveMax = 9795014, kCarianWavePlain = 9795019;
constexpr int kCardOverload = 8972243;
constexpr int kGravityRoot = 10802000, kBreathRoot = 10802100, kBreathHealRoot = 10802101, kRodRoot = 10802200,
              kStormRoot = 10802300, kStormFieldRoot = 10802301;
constexpr int kRingBreath = 9795030, kRingBreathHeal = 9795031, kRingBreathBig = 9795032, kRingBreathHealBig = 9795033;
// a native Cold Storm cast fires its storm field five times; the partner storm also makes
// this follow-caster carrier, which adds four more fields 1.333 s apart.
constexpr int kStormCarrier = 9795026, kStormCarrierBig = 9795027;
constexpr int kGravityProbe = 9795028, kRodTriggered = 9795029, kRodField = 10802212, kRodGravityTimer = 9795042;
constexpr int kRingCarrier = 9795034, kRingHealCarrier = 9795035, kRingCarrierBig = 9795036, kRingHealCarrierBig = 9795037;
constexpr int kGlintHover = 9795020, kGlintSlots = 1;
// Slot offsets from dummy 220 (m): sideways along the horizontal side axis, up along world Y, back = -forward.
constexpr float kGlintSide[kGlintSlots]{0.f};
constexpr float kGlintUp[kGlintSlots]{0.85f};
constexpr float kGlintBack = 0.35f;
constexpr ULONGLONG kGlintVolleyMs = 50;   // spawns of one volley arrive back to back on the same emitter
constexpr uintptr_t kBulAtkId = 0x00, kBulHit = 0x68, kBulInterval = 0xac;   // HitBulletID / intervalCreateBulletId (effects/EffectAbi.h)
constexpr uintptr_t kAtkMag = 0x52, kAtkFire = 0x54, kAtkThun = 0x56, kAtkDark = 0x188;
constexpr int kVerifyAtkRow = 9795001; // Our private rows: Bullet & AtkParam_Pc both have 9795001; AtkParam_Pc also 9795011 / 9795020
constexpr int kVerifyAtkRow2 = 9795011, kVerifyAtkRow3 = 9795020;

// the wave's attack power is converted where the game
// computes it. 0x1406C3200(out, playerGameData, weapon1, weapon2, float, info, u8, spEffectCtrl, u8) fills out[0..4] =
// physical / magic / fire / lightning / holy attack power of one hit (static RE : stores at 0x1406C3673 / 381E / 3CF5 /
// 41D8 / 46B8 through the saved rcx; +0x14.. stamina and ailments are left alone). info +8 = AtkParam id, +0xC = Pc/Npc table
// (0x140E6D630). The wave rows carry corrections 100, so the sum is the weapon's full attack power with its enchants and buffs;
// the hook turns it into kWaveRate x sum + kWaveFlat, all in the wave's own element. Without the hook (guard mismatch) the
// waves deal 100% in the weapon's own types: logged as RECLUSE_LATENT_WAVE_AR_OFF.
constexpr uintptr_t kArRva = 0x6c3200;
constexpr uint8_t kArBytes[] = {0x48, 0x8b, 0xc4, 0x48, 0x89, 0x58, 0x10, 0x44, 0x89, 0x40, 0x18, 0x48,
                                0x89, 0x48, 0x08, 0x55, 0x56, 0x57, 0x41, 0x54, 0x41, 0x55, 0x41, 0x56};
constexpr uintptr_t kInfoAtkId = 0x08;
constexpr float kWaveRate = 0.5f, kWaveFlat = 30.f;
constexpr int kWaveAtkMagic = 9795011, kWaveAtkFire = 9795012, kWaveAtkThunder = 9795013, kWaveAtkHoly = 9795014,
              kWaveAtkPlain = 9795019;
using ArFn = void*(__fastcall*)(float*, void*, int, int, float, uint8_t*, uint64_t, void*, uint64_t);
ArFn originalAr = nullptr;
bool arReady = false;
volatile LONG waveConverted = 0, waveArLogs = 0;
// out index of a wave attack row, -1 for any other attack.
int WaveAtkSlot(int atk) noexcept {
    switch (atk) {
    case kWaveAtkPlain: return 0;
    case kWaveAtkMagic: return 1;
    case kWaveAtkFire: return 2;
    case kWaveAtkThunder: return 3;
    case kWaveAtkHoly: return 4;
    default: return -1;
    }
}
void* __fastcall HookAr(float* out, void* pgd, int weapon1, int weapon2, float scale, uint8_t* info, uint64_t a7, void* ctrl,
                        uint64_t a9) {
    void* result = originalAr(out, pgd, weapon1, weapon2, scale, info, a7, ctrl, a9);
    __try {
        const int slot = (out && info) ? WaveAtkSlot(*reinterpret_cast<const int*>(info + kInfoAtkId)) : -1;
        if (slot >= 0) {
            float in[5]{}, sum = 0.f;
            for (int i = 0; i < 5; ++i) { in[i] = out[i]; sum += out[i]; out[i] = 0.f; }
            out[slot] = sum * kWaveRate + kWaveFlat;
            InterlockedIncrement(&waveConverted);
            if (InterlockedIncrement(&waveArLogs) <= 24) {
                char line[192]{};
                sprintf_s(line, "RECLUSE_LATENT_WAVE_AR|atk=%d|slot=%d|in=%.1f,%.1f,%.1f,%.1f,%.1f|out=%.1f",
                          *reinterpret_cast<const int*>(info + kInfoAtkId), slot, in[0], in[1], in[2], in[3], in[4], out[slot]);
                ModuleLog(line);
            }
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return result;
}

// the wave leaves dummy 220 (chest), which leans forward and
// down on overhead heavies, so those waves flew into the floor. Any downward pitch is levelled (upward aim stays) by turning
// the whole spawn basis, and the start is kept at least kWaveMinHeight above the owner's feet.
constexpr float kWaveMinHeight = 1.1f;
volatile LONG waveLevelled = 0, waveLifted = 0;
// Rotate column c (0 side, 1 up, 2 forward) of the 3x4 spawn matrix about unit axis k by angle (cos c0, sin s0).
inline void RotateColumn(float* m, int c, const float* k, float c0, float s0) noexcept {
    const float v[3] = {m[c], m[4 + c], m[8 + c]};
    const float kv = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
    const float x[3] = {k[1] * v[2] - k[2] * v[1], k[2] * v[0] - k[0] * v[2], k[0] * v[1] - k[1] * v[0]};
    for (int i = 0; i < 3; ++i) m[4 * i + c] = v[i] * c0 + x[i] * s0 + k[i] * kv * (1.f - c0);
}
// Returns the pitch before levelling (deg, + = up) and the lift applied (m).
void LevelWave(uint64_t owner, float* m, float* pitch, float* lift) noexcept {
    *pitch = 0.f; *lift = 0.f;
    const float f[3] = {m[2], m[6], m[10]};
    const float lf = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (lf > 1e-4f) {
        const float fy = f[1] / lf;
        *pitch = std::asin(fy < -1.f ? -1.f : fy > 1.f ? 1.f : fy) * 57.29578f;
        const float h = std::sqrt(f[0] * f[0] + f[2] * f[2]);
        if (fy < 0.f && h > 1e-4f) {
            // axis = forward x level forward (normalised); angle = the downward pitch
            const float a[3] = {f[0] / lf, f[1] / lf, f[2] / lf}, b[3] = {f[0] / h, 0.f, f[2] / h};
            float k[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
            const float lk = std::sqrt(k[0] * k[0] + k[1] * k[1] + k[2] * k[2]);
            if (lk > 1e-6f) {
                for (auto& x : k) x /= lk;
                const float c0 = a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
                for (int c = 0; c < 3; ++c) RotateColumn(m, c, k, c0, lk);
                m[6] = 0.f;   // exact level forward
                InterlockedIncrement(&waveLevelled);
            }
        }
    }
    if (Usable(owner) && resolve && chrPosition) {
        void* chr = resolve(owner);
        if (chr) {
            alignas(16) float feet[4]{};
            chrPosition(chr, feet);
            const float floor = feet[1] + kWaveMinHeight;
            if (m[7] < floor) { *lift = floor - m[7]; m[7] = floor; InterlockedIncrement(&waveLifted); }
        }
    }
}

struct EnlargePair { int src, dst; };
#include "RecluseLatentPartners.gen.h"
constexpr EnlargePair kCocktailEnlarge[] = {
    {10800001, 9795100}, {10800003, 9795101},
    {10800104, 9795102}, {10800106, 9795103}, {10800108, 9795104},
    {10801016, 9795105}, {10801100, 9795106},
    {10801200, 9795107}, {10801201, 9795108}, {10801202, 9795109}, {10801203, 9795110},
    {10801300, 9795111}, {10801301, 9795112},
    {10802005, 9795113}, {10802007, 9795114}, {10802008, 9795115}, {10802009, 9795116},
    {10802100, 9795117}, {10802101, 9795118},
    {10802212, 9795119}, {10802213, 9795120}, {10802214, 9795121},
    {10802300, 9795122}, {10802301, 9795123}, {10802302, 9795124},
    // Multicast: fire impact/tornado and wraith blast have unchanged roots. Upgrade only the copied
    // children here, preserving their private attack rows. Slash and breath use enlarged root indices.
    {209804315, 209804579}, {209804317, 209804580}, {209804576, 209804581},
    {209806315, 209806579}, {209806317, 209806580}, {209806576, 209806581},   // the same three of a strong copy
};
constexpr bool EnlargeSorted() noexcept {
    for (size_t i = 1; i < sizeof(kCocktailEnlarge) / sizeof(kCocktailEnlarge[0]); ++i)
        if (kCocktailEnlarge[i - 1].src >= kCocktailEnlarge[i].src) return false;
    return true;
}
static_assert(EnlargeSorted(), "cocktail enlarge table must be strictly sorted");

constexpr bool PartnerEnlargeSorted() noexcept {
    for (size_t i = 1; i < sizeof(kPartnerEnlarge) / sizeof(kPartnerEnlarge[0]); ++i)
        if (kPartnerEnlarge[i - 1].src >= kPartnerEnlarge[i].src) return false;
    return true;
}
static_assert(PartnerEnlargeSorted(), "partner enlarge table must be strictly sorted");

int FindEnlarged(int id) noexcept {
    for (const EnlargePair& p : kPartnerEnlarge)   // partner chain copies -> 1.5x twins (9 rows)
        if (p.src == id) return p.dst;
    int lo = 0, hi = static_cast<int>(sizeof(kCocktailEnlarge) / sizeof(kCocktailEnlarge[0])) - 1;
    if (id < kCocktailEnlarge[lo].src || id > kCocktailEnlarge[hi].src) return 0;
    while (lo <= hi) {
        const int mid = (lo + hi) >> 1;
        if (kCocktailEnlarge[mid].src == id) return kCocktailEnlarge[mid].dst;
        if (kCocktailEnlarge[mid].src < id) lo = mid + 1; else hi = mid - 1;
    }
    return 0;
}

// Partner cocktails queued by OnCreate and made by AfterCreate in the same HookCreate call (the caller's local).
struct Partners { int ids[3]; int count; bool guard; };

// Core interop exports (resolved lazily)
using GuardFn = void(__cdecl*)();
using ReportElementFn = void(__cdecl*)(uint32_t);
GuardFn guardFn = nullptr;
ReportElementFn reportElementFn = nullptr;
ULONGLONG lastCoreLookup = 0;

void ResolveCoreExports() noexcept {
    if (guardFn && reportElementFn) return;
    const ULONGLONG now = GetTickCount64();
    if (now - lastCoreLookup < 1000) return;
    lastCoreLookup = now;
    if (const HMODULE core = GetModuleHandleW(L"NightreignRoguelikeCore.dll")) {
        if (!guardFn) guardFn = reinterpret_cast<GuardFn>(GetProcAddress(core, "EldenNR_OverloadGuardV1"));
        if (!reportElementFn) reportElementFn = reinterpret_cast<ReportElementFn>(GetProcAddress(core, "EldenNR_ReportSpellElementV1"));
    }
}

// Cached SoloParamRepository slot lookup for Bullet & AtkParam_Pc
volatile LONG bulletSlot = -1, atkPcSlot = -1;
const uint8_t* BulletRow(int id) noexcept {
    if (id <= 0 || weaponmaster::paramState < 0) return nullptr;
    const auto* repo = weaponmaster::Repo();
    int slot = bulletSlot;
    const uint8_t* t = slot >= 0 ? weaponmaster::SlotTable(repo, slot) : nullptr;
    if (!t || !weaponmaster::TypeIs(t, "BULLET_PARAM_ST")) {
        t = nullptr;
        for (int i = 0; i < 0xfe && !t; ++i) {
            const auto* c = weaponmaster::SlotTable(repo, i);
            if (c && weaponmaster::TypeIs(c, "BULLET_PARAM_ST") && weaponmaster::ParamRow(c, static_cast<uint32_t>(kVerifyAtkRow)) != nullptr) {
                t = c; slot = i;
            }
        }
        if (!t) return nullptr;
        InterlockedExchange(&bulletSlot, slot);
    }
    return weaponmaster::ParamRow(t, static_cast<uint32_t>(id));
}
const uint8_t* AtkPcRow(int id) noexcept {
    if (id <= 0 || weaponmaster::paramState < 0) return nullptr;
    const auto* repo = weaponmaster::Repo();
    int slot = atkPcSlot;
    const uint8_t* t = slot >= 0 ? weaponmaster::SlotTable(repo, slot) : nullptr;
    if (!t || !weaponmaster::TypeIs(t, "ATK_PARAM_ST")) {
        t = nullptr;
        for (int i = 0; i < 0xfe && !t; ++i) {
            const auto* c = weaponmaster::SlotTable(repo, i);
            if (!c || !weaponmaster::TypeIs(c, "ATK_PARAM_ST")) continue;
            // Matching atkMag == 58 misses the Blood Star hit at 70 and suppresses Carian element reports.
            // AtkParam_Npc never carries all three private rows.
            if (weaponmaster::ParamRow(c, static_cast<uint32_t>(kVerifyAtkRow)) &&
                weaponmaster::ParamRow(c, static_cast<uint32_t>(kVerifyAtkRow2)) &&
                weaponmaster::ParamRow(c, static_cast<uint32_t>(kVerifyAtkRow3))) { t = c; slot = i; }
        }
        if (!t) return nullptr;
        InterlockedExchange(&atkPcSlot, slot);
    }
    return weaponmaster::ParamRow(t, static_cast<uint32_t>(id));
}

// Returns 1=Magic, 2=Fire, 3=Lightning, 4=Holy, 0=none (largest of the four element damages)
int AtkElement(int atkId) noexcept {
    if (atkId <= 0) return 0;
    const auto* aRow = AtkPcRow(atkId);
    if (!aRow) return 0;
    const unsigned v[4] = {
        Read<uint16_t>(aRow, kAtkMag),
        Read<uint16_t>(aRow, kAtkFire),
        Read<uint16_t>(aRow, kAtkThun),
        Read<uint16_t>(aRow, kAtkDark),
    };
    int best = 0; unsigned top = 0;
    for (int i = 0; i < 4; ++i) {
        if (v[i] > top) { top = v[i]; best = i + 1; }
    }
    return best;
}
// about half the spell roots carry no damage themselves (the hit / interval children do), so walk the chain
// breadth first (depth <= 6, <= 24 rows) and take the first row with element damage.
int DetectSpellBulletElement(int bulletId) noexcept {
    int queue[24]{}, depth[24]{}, head = 0, tail = 0;
    queue[tail] = bulletId; depth[tail++] = 0;
    while (head < tail) {
        const int id = queue[head], d = depth[head++];
        const auto* bRow = BulletRow(id);
        if (!bRow) continue;
        if (const int e = AtkElement(Read<int>(bRow, kBulAtkId)); e != 0) return e;
        if (d >= 6) continue;
        const int links[2]{Read<int>(bRow, kBulHit), Read<int>(bRow, kBulInterval)};
        for (const int next : links) {
            if (next <= 0 || tail >= 24) continue;
            bool seen = false;
            for (int i = 0; i < tail && !seen; ++i) seen = queue[i] == next;
            if (!seen) { queue[tail] = next; depth[tail++] = d + 1; }
        }
    }
    return 0;
}

// Magic param roots outside 10400000..10799999 with element damage on the root or its chain
// (ported ERR / Selected20 spells; root IDs derived from regulation).
constexpr int kSpellRootsOutside[] = {
    9764000, 9764007, 9774000, 9774006, 9774017, 9774021, 9784006, 9814000, 9824100, 12030000,
    12030003, 12030011, 12030021, 12030031, 12030041, 12030051, 12030062, 12030100, 12230004, 12230009,
    12230016, 12230023, 12230030, 12330000, 12330008, 97040027, 97040035, 97040038, 97040051, 97040053,
    98984000, 98984001, 98984002, 98984005, 98984008, 98984015, 99014000, 99014012, 99014013, 99110000,
    99110002, 99110003, 99110004, 99110009, 99110010, 99110011, 99110016, 99110019, 99110022, 99118000,
    99118007, 99180000, 99180005, 99180006, 99180009, 99180013, 99180022, 99180031, 99180040, 99180058,
    99180064, 99180105, 99180106, 99180107, 99204000, 99204010, 99204012, 99204013, 99204015, 99204016,
    99204017, 99204018, 99280000, 99280009, 99280017, 99280034, 99280043, 99280100, 99280201, 99280202,
    99280203, 99280208, 99280209, 99280251, 99285000, 99285006, 99285011, 99285012, 99285013, 99285026,
    99285027, 99285028, 99304002, 99304004, 99304006, 99304015, 99304016, 99304018, 99304019, 99304022,
    99304024, 99304026, 99304100, 99304101, 99304102, 99304104, 99304124, 99304133, 99304162, 99304164,
    99304180, 99304183, 99304186, 99304220, 99304226, 99304300, 99304301, 99304302, 99304303, 99304304,
    99304305, 99304306, 99304307, 99304311, 99304400, 99652000, 99652006, 99662000, 99662003, 99662012,
    99730001, 99730006, 99730015, 99730017, 99730019, 99730026, 99730033, 99730038, 99730041, 99730042,
    210690000, 210690001, 210690006, 210690050, 210690051, 210690056, 210700000, 210700001, 210701000, 210701003,
    210730000, 210730001, 210730002, 210730003, 210730004, 210730007, 210774000,
};
bool IsSpellRootOutside(int id) noexcept {
    int lo = 0, hi = static_cast<int>(sizeof(kSpellRootsOutside) / sizeof(kSpellRootsOutside[0])) - 1;
    while (lo <= hi) {
        const int mid = (lo + hi) >> 1;
        if (kSpellRootsOutside[mid] == id) return true;
        if (kSpellRootsOutside[mid] < id) lo = mid + 1; else hi = mid - 1;
    }
    return false;
}
constexpr bool SpellRootsSorted() noexcept {
    for (size_t i = 1; i < sizeof(kSpellRootsOutside) / sizeof(kSpellRootsOutside[0]); ++i)
        if (kSpellRootsOutside[i - 1] >= kSpellRootsOutside[i]) return false;
    return true;
}
static_assert(SpellRootsSorted(), "spell root table must be strictly sorted");

bool IsSpellBulletCandidate(int id) noexcept {
    if (id >= 9795000 && id <= 9795199) return false;
    if (id >= 10800000 && id <= 10809999) return false;
    if (id >= 10400000 && id <= 10799999) return true;
    if (IsSpellRootOutside(id)) return true;
    return multishot::SourcePos(multishot::kFamilies[2], id) >= 0;
}

volatile LONG enlargedCount = 0, carianWaves = 0, carianPlain = 0, carianRolled = 0, carianUnrolled = 0, carianElemReports = 0, logs = 0;
volatile LONG overloadRings = 0, overloadPartners = 0, overloadFailed = 0, overloadGuards = 0;
volatile LONG overloadRodProbes = 0, overloadRodTimers = 0;

volatile LONG glintPlaced = 0, glintLogs = 0;
const uint8_t* glintEmitter = nullptr;   // game thread only (bullet spawn)
ULONGLONG glintAt = 0;
int glintOrder = 0;

// Called from HookCreate before originalCreate. May rewrite request's bullet ID and queue partner cocktails.
// Returns true when the bullet must not be created (nothing uses that; kept for the caller's contract).
bool OnCreate(uint8_t* request, int& id, Partners& partners) noexcept {
    partners = Partners{};
    if (!weaponmaster::ready || !request || id <= 0) return false;
    const uint64_t handle = Read<uint64_t>(request, kReqOwner);
    if (!Usable(handle)) return false;
    void* owner = resolve(handle);
    if (!owner) return false;
    auto* chr = static_cast<uint8_t*>(owner);
    const bool isLocal = (owner == weaponmaster::LocalPlayer());

    // 0. 【隐士】元素超载 (8972243): any owner, like the 7A swap (each machine makes its own copies, see AfterCreate).
    //    A teammate's ring breath may arrive already swapped, so a remote ring id also queues its Cold Storm here.
    // the Gravity Orb cast-start probe becomes the triggered rod (its chain is the x0.7 copy, nothing to remember).
    if (id == kGravityProbe || id == kRodTriggered) {
        if (id == kGravityProbe) {
            if (!weaponmaster::HasEffect(chr, kCardOverload)) return false;   // inert probe, dies unseen
            *reinterpret_cast<int*>(request + kReqBulletId) = kRodTriggered;
            id = kRodTriggered;
            InterlockedIncrement(&overloadRodProbes);
            if (InterlockedIncrement(&logs) <= 32) {
                char line[96]{};
                sprintf_s(line, "RECLUSE_LATENT_OVERLOAD_ROD_PROBE|local=%u", unsigned(isLocal));
                ModuleLog(line);
            }
        }
        return false;
    }
    const bool remoteRing = !isLocal && (id == kRingBreath || id == kRingBreathBig);
    if ((remoteRing || (id >= kGravityRoot && id <= kStormFieldRoot)) && weaponmaster::HasEffect(chr, kCardOverload)) {
        const bool big = weaponmaster::HasEffect(chr, kCardCocktailUp);
        auto sized = [big](int nid) noexcept { const int b = big ? FindEnlarged(nid) : 0; return b ? b : nid; };
        auto add = [&partners](int nid) noexcept { if (partners.count < 3) partners.ids[partners.count++] = nid; };
        int ring = 0;
        switch (id) {
        case kRodField:   // Gravity Orb <- Lightning Rod: the orb lands just before the strike; only a cast rod's field
            add(kRodGravityTimer); InterlockedIncrement(&overloadRodTimers);
            break;
        case kBreathRoot:
            ring = big ? kRingBreathBig : kRingBreath;
            add(sized(kPartnerStormRoot)); add(sized(kPartnerStormField)); add(big ? kStormCarrierBig : kStormCarrier);
            partners.guard = isLocal;
            break;
        case kBreathHealRoot: ring = big ? kRingBreathHealBig : kRingBreathHeal; break;
        case kRingBreath: case kRingBreathBig:
            add(sized(kPartnerStormRoot)); add(sized(kPartnerStormField)); add(id == kRingBreathBig ? kStormCarrierBig : kStormCarrier);
            break;
        case kStormRoot:   // carriers, so the ring sprays as long as a native breath
            add(big ? kRingCarrierBig : kRingCarrier); add(big ? kRingHealCarrierBig : kRingHealCarrier);
            partners.guard = isLocal;
            break;
        default: break;
        }
        if (ring) {
            *reinterpret_cast<int*>(request + kReqBulletId) = ring;
            id = ring;
            InterlockedIncrement(&overloadRings);
            return false;   // the ring rows are not in the 7A table: their big versions were picked above
        }
    }

    // 1. 【隐士】强化混合魔法 (7A): enlarge native and multicast bullets for any owner holding 8972244
    if (const int big = FindEnlarged(id); big != 0) {
        if (weaponmaster::HasEffect(chr, kCardCocktailUp)) {
            *reinterpret_cast<int*>(request + kReqBulletId) = big;
            id = big;
            InterlockedIncrement(&enlargedCount);
            if (InterlockedIncrement(&logs) <= 32) {
                char line[128]{};
                sprintf_s(line, "RECLUSE_LATENT_7A_SWAP|to=%d|local=%u", big, unsigned(isLocal));
                ModuleLog(line);
            }
            return false;
        }
    }

    if (!isLocal) return false;

    // 2. 卡利亚的盟誓: wave root 9795010 -> enchant element, else the weapon's own element, else the plain 气刃
    if (id == kCarianWaveRoot) {
        int elem = weaponmaster::EnchantElement(chr);
        if (elem < 1 || elem > 4) {
            const int weapon = weaponmaster::RightWeapon(chr);
            const uint8_t* row = weapon >= 0 ? weaponmaster::WeaponRow(weapon) : nullptr;
            elem = row ? weaponmaster::WeaponElement(row) : 0;
        }
        const bool plain = elem < 1 || elem > 4;
        const int dst = plain ? kCarianWavePlain : kCarianWaveRoot + elem; // 9795019 / 9795011..9795014
        if (plain) InterlockedIncrement(&carianPlain);
        *reinterpret_cast<int*>(request + kReqBulletId) = dst;
        id = dst;
        wm6::Wave(chr,dst,true);
        InterlockedIncrement(&carianWaves);
        if (InterlockedIncrement(&logs) <= 32) {
            char line[128]{};
            sprintf_s(line, "RECLUSE_LATENT_CARIAN_WAVE|elem=%d|bullet=%d", elem, dst);
            ModuleLog(line);
        }
        return false;
    }

    // 4. 卡利亚的盟誓: detect exact spell/incantation element and upgrade enchant via Core
    if (IsSpellBulletCandidate(id) && weaponmaster::HasEffect(chr, kCardCarian)) {
        const int elem = DetectSpellBulletElement(id);
        if (elem >= 1 && elem <= 4) {
            ResolveCoreExports();
            if (reportElementFn) {
                reportElementFn(static_cast<uint32_t>(elem));
                InterlockedIncrement(&carianElemReports);
            }
        }
    }
    return false;
}

// Called from multishot::HookSpawn for every bullet spawn (index = the hook's 4th argument, logged only).
void OnSpawn(const uint8_t* emitter, float* m, int index) noexcept {
    if (!weaponmaster::ready || !emitter || !m) return;
    const int id = Read<int>(emitter, weaponmaster::kEmitterBullet);
    const uint64_t owner = Read<uint64_t>(emitter, weaponmaster::kEmitterOwner);

    // 1. Carian blade tip probe -> record into weaponmaster swing history
    if (id == kCarianProbe) {
        weaponmaster::Record(owner, m, true);
        return;
    }
    // 2. Carian 24m blade wave -> roll width axis onto 3D swing direction
    if ((id >= kCarianWaveMin && id <= kCarianWaveMax) || id == kCarianWavePlain) {
        float pitch = 0.f, lift = 0.f;
        LevelWave(owner, m, &pitch, &lift);
        float d[3]{}, deg = -1.f;
        const bool turned = weaponmaster::Swing(owner, d, true) && weaponmaster::RollTo(m, d, &deg);
        InterlockedIncrement(turned ? &carianRolled : &carianUnrolled);
        if (InterlockedIncrement(&logs) <= 32) {
            char line[192]{};
            sprintf_s(line, "RECLUSE_LATENT_CARIAN_ROLL|bullet=%d|turned=%u|deg=%.1f|swing=%.2f,%.2f,%.2f|pitch=%.1f|lift=%.2f",
                      id, unsigned(turned), deg, d[0], d[1], d[2], pitch, lift);
            ModuleLog(line);
        }
        return;
    }
    // 3. All-Knowing glintblade: lift above the head (slot = spawn order within the volley)
    if (id == kGlintHover) {
        const ULONGLONG now = GetTickCount64();
        glintOrder = (emitter == glintEmitter && now - glintAt <= kGlintVolleyMs) ? glintOrder + 1 : 0;
        glintEmitter = emitter;
        glintAt = now;
        const int slot = glintOrder % kGlintSlots;
        float fx = m[2], fz = m[10];
        const float len = std::sqrt(fx * fx + fz * fz);
        if (len > 1e-3f) { fx /= len; fz /= len; } else { fx = 0.f; fz = 1.f; }
        const float side = kGlintSide[slot];
        m[3] += fz * side - fx * kGlintBack;
        m[7] += kGlintUp[slot];
        m[11] += -fx * side - fz * kGlintBack;
        InterlockedIncrement(&glintPlaced);
        if (InterlockedIncrement(&glintLogs) <= 20) {
            char line[160]{};
            sprintf_s(line, "RECLUSE_LATENT_GLINT_SLOT|index=%d|order=%d|slot=%d|pos=%.2f,%.2f,%.2f", index, glintOrder, slot, m[3], m[7], m[11]);
            ModuleLog(line);
        }
        return;
    }
}

// Called from HookCreate after the original bullet exists: make the queued partner cocktails from the same request
// (same hand, aim and lock target). originalCreate is the unhooked create, so partners never queue partners.
void AfterCreate(void* manager, uint8_t* request, void* made, const Partners& partners) noexcept {
    if (!made || !request) return;
    if (partners.count > 0) {
        int original = 0;
        memcpy(&original, request + kReqBulletId, sizeof original);
        for (int i = 0; i < partners.count; ++i) {
            const int pid = partners.ids[i];
            memcpy(request + kReqBulletId, &pid, sizeof pid);
            int error = 0;
            void* copy = originalCreate(manager, request, &error);
            memcpy(request + kReqBulletId, &original, sizeof original);
            if (copy && multishot::netReady) {   // same rule as multishot pellets: a replica's copy must not answer to the owner's net id
                auto* c = static_cast<uint8_t*>(copy);
                if (Read<int32_t>(c, multishot::kEmitterNetId) != -1)
                    memcpy(c + multishot::kEmitterNetId, &multishot::kCopyNetId, sizeof multishot::kCopyNetId);
            }
            InterlockedIncrement(copy ? &overloadPartners : &overloadFailed);
            if (InterlockedIncrement(&logs) <= 32) {
                char line[128]{};
                sprintf_s(line, "RECLUSE_LATENT_OVERLOAD_PARTNER|from=%d|to=%d|made=%u|error=%d", original, pid, unsigned(copy != nullptr), error);
                ModuleLog(line);
            }
        }
    }
    if (partners.guard) {
        ResolveCoreExports();
        if (guardFn) { guardFn(); InterlockedIncrement(&overloadGuards); }
    }
}

} // namespace recluse_latent_gf
