#include <windows.h>
#include "training_ui.h"
#include <cstring>
#include "training_catalog.generated.h"
#include "training_added.generated.h"
#include "lord_model.h"
#include "training_lords.generated.h"
#include "ui_draw.h"
#include "gfx_dx12.h"
#include "pad_names.h"
#include "name_text.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>

using namespace uidraw;
#include <span>
#include "pack_bridge.h"
namespace tc = training_cat;
#include "pack_training.inc"

namespace training {
int EnemyCount() { return lords::kPlain + int(std::size(tc::kEnemies)); }
EnemyRow Enemy(int i) {
    if (i < lords::kPlain) return {0, lords::kName[i]};
    const auto& e = tc::kEnemies[i - lords::kPlain];
    return {int(e.kind), e.name};
}
bool EnemyIds(int row, uint32_t& chr, uint32_t& npc, uint32_t& think) {
    static_assert(std::size(kLordRows) == lords::kPlain);
    if (row < 0 || row >= EnemyCount()) return false;
    if (row < lords::kPlain) { chr = kLordRows[row].chr; npc = kLordRows[row].npc; think = kLordRows[row].think; return true; }
    const auto& e = tc::kEnemies[row - lords::kPlain];
    chr = e.chr; npc = e.npc; think = e.think; return true;
}
uint32_t AbilityEffect(uint32_t goods) { for (const auto& a : pack_training::abilities) if (a.goods == goods) return a.effect; return 0; }
uint32_t AbilityGoods(uint32_t effect) { for (const auto& a : pack_training::abilities) if (a.effect == effect) return a.goods; return 0; }
const char* AbilityName(uint32_t goods) { for (const auto& a : pack_training::abilities) if (a.goods == goods) return a.name; return nullptr; }
const char* AbilityInfo(uint32_t goods, const char* name) {
    const tc::Ability* hit = nullptr;
    if (goods) for (const auto& a : pack_training::abilities) if (a.goods == goods) { hit = &a; break; }
    if (!hit && name && *name) {   // the preview's rows: the name, or the name with its +N% after it
        const size_t n = strlen(name);
        for (const auto& a : pack_training::abilities) if (!strcmp(a.name, name)) { hit = &a; break; }
        if (!hit) for (const auto& a : pack_training::abilities) if (!strncmp(a.name, name, n) && a.name[n] == ' ') { hit = &a; break; }
    }
    if (!hit || !hit->info || !*hit->info) return nullptr;
    // says nothing new: every character of the text (bar 的 能 了 and punctuation) is in the name already
    auto next = [](const char*& p) {
        const unsigned char c = static_cast<unsigned char>(*p);
        const int len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
        uint32_t u = len == 1 ? c : len == 2 ? (c & 0x1F) : len == 3 ? (c & 0x0F) : (c & 0x07);
        for (int k = 1; k < len && p[k]; ++k) u = (u << 6) | (static_cast<unsigned char>(p[k]) & 0x3F);
        for (int k = 0; k < len && *p; ++k) ++p;
        return u;
    };
    auto inName = [&](uint32_t u) {
        for (const char* q = hit->name; *q;) if (next(q) == u) return true;
        return false;
    };
    for (const char* p = hit->info; *p;) {
        const uint32_t u = next(p);
        if (u == 0x7684 || u == 0x80FD || u == 0x4E86 || u < 0x3000 || (u >= 0x3000 && u <= 0x303F) || (u >= 0xFF00 && u <= 0xFF65)) continue;
        if (!inName(u)) return hit->info;
    }
    return nullptr;
}
int AbilityLine(uint32_t goods) {
    for (int l = 0; l < int(std::size(pack_training::lines)); ++l)
        for (int k = pack_training::lines[l].at; k < pack_training::lines[l].at + pack_training::lines[l].n; ++k)
            if (pack_training::abilities[pack_training::order[k]].goods == goods) return l;
    return -1;
}
}  // namespace training

namespace {
constexpr uint32_t kBloodOath = 8972240u;
constexpr nri::Entry kBloodInfo[] = {
    {"发动绝招后，攻击或施法会唤出2颗追踪血星\n血星命中敌人会累积出血量", "After using an Ultimate Art, attacks and spells summon 2 homing blood stars\nBlood stars build up blood loss on hit", "發動絕活後，攻擊或施法會喚出2顆追蹤血星\n血星命中敵人會累積出血量", "アーツ発動後、攻撃や魔術・祈祷で追尾する血の星を2発呼び出す\n血の星は命中した敵に出血を蓄積させる"},
    {"发动绝招后，攻击或施法会唤出4颗追踪血星\n血星命中敌人会累积出血量", "After using an Ultimate Art, attacks and spells summon 4 homing blood stars\nBlood stars build up blood loss on hit", "發動絕活後，攻擊或施法會喚出4顆追蹤血星\n血星命中敵人會累積出血量", "アーツ発動後、攻撃や魔術・祈祷で追尾する血の星を4発呼び出す\n血の星は命中した敵に出血を蓄積させる"},
    {"发动绝招后，攻击或施法会唤出6颗追踪血星\n血星命中敌人会累积出血量", "After using an Ultimate Art, attacks and spells summon 6 homing blood stars\nBlood stars build up blood loss on hit", "發動絕活後，攻擊或施法會喚出6顆追蹤血星\n血星命中敵人會累積出血量", "アーツ発動後、攻撃や魔術・祈祷で追尾する血の星を6発呼び出す\n血の星は命中した敵に出血を蓄積させる"},
    {"发动绝招后，攻击或施法会唤出8颗追踪血星\n血星命中敌人会累积出血量", "After using an Ultimate Art, attacks and spells summon 8 homing blood stars\nBlood stars build up blood loss on hit", "發動絕活後，攻擊或施法會喚出8顆追蹤血星\n血星命中敵人會累積出血量", "アーツ発動後、攻撃や魔術・祈祷で追尾する血の星を8発呼び出す\n血の星は命中した敵に出血を蓄積させる"},
    {"发动绝招后，攻击或施法会唤出10颗追踪血星\n血星命中敌人会累积出血量", "After using an Ultimate Art, attacks and spells summon 10 homing blood stars\nBlood stars build up blood loss on hit", "發動絕活後，攻擊或施法會喚出10顆追蹤血星\n血星命中敵人會累積出血量", "アーツ発動後、攻撃や魔術・祈祷で追尾する血の星を10発呼び出す\n血の星は命中した敵に出血を蓄積させる"},
};
// 弹幕大师 ( Core quest_master::Tiers): the first card, held up to four times, +1 to +4
constexpr uint32_t kMaster = 8972454u;
constexpr nri::Entry kMasterInfo[4] = {
    {"射出箭、弩箭，或战技、魔法、祷告射出投射物时，额外射出1发", "Arrows, bolts, and projectiles from skills, sorceries, and incantations fire 1 more", "射出箭、弩箭，或戰技、魔法、禱告射出投射物時，額外射出1發", "矢、ボルト、戦技・魔術・祈祷の投射物を放つ時、追加で1発放つ"},
    {"射出箭、弩箭，或战技、魔法、祷告射出投射物时，额外射出2发", "Arrows, bolts, and projectiles from skills, sorceries, and incantations fire 2 more", "射出箭、弩箭，或戰技、魔法、禱告射出投射物時，額外射出2發", "矢、ボルト、戦技・魔術・祈祷の投射物を放つ時、追加で2発放つ"},
    {"射出箭、弩箭，或战技、魔法、祷告射出投射物时，额外射出2发，并提升其威力", "Arrows, bolts, and projectiles from skills, sorceries, and incantations fire 2 more, with increased power", "射出箭、弩箭，或戰技、魔法、禱告射出投射物時，額外射出2發，並提升其威力", "矢、ボルト、戦技・魔術・祈祷の投射物を放つ時、追加で2発放ち、その威力を高める"},
    {"射出箭、弩箭，或战技、魔法、祷告射出投射物时，额外射出2发，并大幅提升其威力", "Arrows, bolts, and projectiles from skills, sorceries, and incantations fire 2 more, with greatly increased power", "射出箭、弩箭，或戰技、魔法、禱告射出投射物時，額外射出2發，並大幅提升其威力", "矢、ボルト、戦技・魔術・祈祷の投射物を放つ時、追加で2発放ち、その威力を大きく高める"}};
// 残影释放 ( Core echo_release::Tiers): the first card, held up to four times, +1 to +4
constexpr uint32_t kEcho = 8974500u;
constexpr nri::Entry kEchoInfo[2] = {
    {"使出蓄力攻击与战技后，残影能再次上演相同的攻击", "After charged attacks and weapon skills, an afterimage repeats the attack", "使出蓄力攻擊與戰技後，殘影能再次上演相同的攻擊", "タメ攻撃や戦技の後、残像が同じ攻撃を繰り返す"},
    {"使出蓄力攻击与战技后，残影能再次上演相同的攻击，并提升残影的攻击力", "After charged attacks and weapon skills, an afterimage repeats the attack with increased power", "使出蓄力攻擊與戰技後，殘影能再次上演相同的攻擊，並提升殘影的攻擊力", "タメ攻撃や戦技の後、残像が同じ攻撃を繰り返す\n残像の攻撃力が高まる"}};
constexpr nri::Entry kMorgottInfo = {
    "换类出兵器，各冷却6秒，6秒内三把都中降剑雨\n圣伤／削韧　飞刀90／2　巨槌115／4\n长枪135／3　剑雨每次10／0　冷却12秒\n巨槌半径2米，长枪与剑雨半径1.5米\n圣伤随等级成长\n剑雨每次另减最大血量0.05%，受多人减免影响",
    "Switch types, 6s each. 3 hit in 6s: sword rain\nHoly / poise   Knife 90/2   Hammer 115/4\nSpear 135/3   Rain 10/0 a hit   Cooldown 12s\nRadius   Hammer 2m   Spear and rain 1.5m\nHoly scales with level\nRain adds 0.05% max HP a hit, less in co-op",
    "換類出兵器，各冷卻6秒，6秒內三把都中降劍雨\n聖傷／削韌　飛刀90／2　巨槌115／4\n長槍135／3　劍雨每次10／0　冷卻12秒\n巨槌半徑2米，長槍與劍雨半徑1.5米\n聖傷隨等級成長\n劍雨每次另減最大血量0.05%，受多人減免影響",
    "攻撃を変えて各6秒間隔。6秒内に3本命中で剣雨\n聖／体勢削り　投げ刃90／2　大槌115／4\n槍135／3　剣雨1回10／0　間隔12秒\n大槌は半径2m、槍と剣雨は半径1.5m\n聖はレベルで強化\n剣雨1回に最大HPの0.05%を加算。協力時は軽減"
};
std::string TrainingStackLabel(uint32_t id, int count) {
    if (id == kBloodOath) return count > 1 ? "+" + std::to_string(std::min(count,5) - 1) : std::string();
    if (id == kMaster) return count > 0 ? "+" + std::to_string(std::min(count, 4)) : std::string();
    if (id == kEcho) return count > 0 ? "+" + std::to_string(std::min(count, 4)) : std::string();
    return count > 0 ? "×" + std::to_string(count) : std::string();
}
constexpr const char* kPageName[TrainingUI::kPages] = {"武器", "护符", "潜在能力", "敌人"};
constexpr const char* kKindName[4] = {"夜王", "头目", "精英", "普通"};
constexpr Rgb kKindRgb[4] = {{196, 170, 240}, {236, 146, 116}, {236, 198, 120}, {206, 200, 188}};
constexpr const char* kLevelName[6] = {"原版", "1", "2", "3", "4", "5"};
constexpr const char* kSlotName[4] = {"词条一", "词条二", "词条三", "战技"};
constexpr int kQueryChars = 16, kMaxCount = 5;
// layout (1920 x 1080 canvas): one window in the middle, the scene around it
constexpr float kWX = 440, kWY = 196, kWW = 1040, kWH = 664;
//   (in game, a 1440 x 810 window): the page is drawn this much larger about the screen's centre; more
// and the window's top meets the 字号 corner
constexpr float kZoom = 1.3f;
constexpr float kHeadCY = kWY + 47, kHeadLineY = kWY + 78;    // the row midway between the frame (+16) and the line
constexpr float kTabW = 112, kTabX0 = kWX + kWW * .5f - 2 * kTabW;           // the four tabs centred on the window
constexpr float kLX = kWX + 32, kLW = 470;                                    // the list
constexpr float kSearchY = kWY + 98, kSearchH = 38, kSearchClear = 36;
constexpr float kChipCY = kWY + 162, kChipH = 30;
constexpr float kSubCY = kWY + 202, kSubW = 250;   // the second row
constexpr float kRowH = 44;
constexpr float kSplitX = kWX + 519;
constexpr float kRX = kWX + 538, kRW = 470;                                   // what is made of the pick
constexpr float kNameCY = kWY + 116, kRLineY = kWY + 176;
constexpr float kOptY = kWY + 188, kOptH = 52, kOptGap = 6;
constexpr float kValL = kRX + 96, kValR = kRX + kRW - 12;                    // a row's value: ◀ value ▶
constexpr float kArtY = kOptY + kOptH + 6, kArtH = 54;                       // 武器's 战技 slot
constexpr float kSlotY = kArtY + kArtH + 8, kSlotH = 62, kSlotGap = 6;
constexpr float kBtnW = 240, kBtnH = 52, kBtnY = kWY + kWH - 86;
constexpr float kToastCY = kBtnY - 30;
constexpr float kFootCY = kWY + kWH + 36;
// 潜在能力
constexpr float kGetW = 140, kGetH = 46, kGetY = kNameCY - 23;
constexpr float kLvlY = kWY + 166;                                          // 潜在能力's 等级
constexpr float kDescY = kWY + 180, kDescLvlY = kLvlY + 68;                  // 潜在能力's text: without / under the 等级 row
constexpr float kHeldHeadCY = kWY + 352, kHeldY = kWY + 376, kHeldRowH = 36;
constexpr int kHeldVisible = 7;
// 敌人
constexpr float kFieldY = kOptY + 2 * (kOptH + kOptGap);
constexpr Rgb kGold = {250, 214, 130}, kLitEdge = {255, 226, 160}, kViolet = {185, 145, 255}, kPlain = {214, 208, 194};

void Hair(float x, float y, float w, ImU32 c) {
    const ImU32 c0 = c & 0x00FFFFFF;
    const float m = std::min(80.f, w * .25f);
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + m, y + 1), c0, c, c, c0);
    Rect(x + m, y, x + w - m, y + 1, c);
    g.dl->AddRectFilledMultiColor(g.P(x + w - m, y), g.P(x + w, y + 1), c, c0, c0, c);
}
float KeyW(ImFont* f, const char* key, float px = 15) { return std::max(TextW(f, px, key) + 14, px + 9); }
float KeyCap(ImFont* f, const char* key, float x, float cy, float a, float px = 15) {
    const float w = KeyW(f, key, px), h = px + 9;
    g.dl->AddRectFilled(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Tint(14, 14, 24, .88f * a), 4 * g.s);
    g.dl->AddRect(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Alpha(C_TEXT, .5f * a), 4 * g.s, 0, 1.2f * g.s);
    TextMid(f, px, x + w / 2, cy, Alpha(C_TEXT, .9f * a), key, .5f);
    return w;
}
void Bezel(float x, float y, float w, float h, ImU32 col) {
    constexpr float k = .62f, o = 19 * k;
    Img9("MENU_In_Cursor_03", x - o, y - o, w + 2 * o, h + 2 * o, col, 26, k);
}
void LitFrame(float x, float y, float w, float h, ImU32 col) {
    constexpr float k = .62f, o = 18 * k;
    Img9("MENU_In_Cursor_05", x - o, y - o, w + 2 * o, h + 2 * o, col, 28, k);
}
void Cursor(float x, float y, float w, float h, float a) {   // a row under the keys: the game's focus frame
    Rect(x + 4, y + 2, x + w - 4, y + h - 2, Tint(120, 132, 200, .10f * a));
    Bezel(x + 4, y + 2, w - 8, h - 4, Tint(255, 255, 255, a));
}
void Cross(float cx, float cy, float r, ImU32 c, float t) { Line(cx - r, cy - r, cx + r, cy + r, c, t); Line(cx - r, cy + r, cx + r, cy - r, c, t); }
void Arrow(float cx, float cy, float s, bool right, ImU32 c) {
    const float d = right ? s : -s;
    g.dl->AddTriangleFilled(g.P(cx + d * .6f, cy), g.P(cx - d * .4f, cy - s * .8f), g.P(cx - d * .4f, cy + s * .8f), c);
}
void Ring(float cx, float cy, float r, ImU32 c, float t) { g.dl->AddCircle(g.P(cx, cy), r * g.s, c, 40, t * g.s); }
void ImgFadeH(const char* name, float x, float y, float w, float h, ImU32 col, float fade) {   // the menu row, faded at both ends
    const Sprite& t = g.sp->Get(name);
    if (!t || w <= 0) return;
    fade = std::min(fade, w * .5f);
    const float xs[4] = {x, x + fade, x + w - fade, x + w};
    const ImU32 c0 = col & ~IM_COL32_A_MASK, cs[4] = {c0, col, col, c0};
    ImDrawList* dl = g.dl;
    dl->PushTexture(t.tex);
    dl->PrimReserve(18, 8);
    const unsigned base = dl->_VtxCurrentIdx;
    for (int i = 0; i < 4; ++i) {
        const float u = (xs[i] - x) / w;
        dl->PrimWriteVtx(g.P(xs[i], y), {u, 0}, cs[i]);
        dl->PrimWriteVtx(g.P(xs[i], y + h), {u, 1}, cs[i]);
    }
    for (unsigned i = 0; i < 3; ++i) {
        const unsigned v = base + 2 * i;
        for (unsigned d : {0u, 2u, 3u, 0u, 3u, 1u}) dl->PrimWriteIdx(ImDrawIdx(v + d));
    }
    dl->PopTexture();
}
void Halo(float x, float y, float w, float h, Rgb c, float a, float reach = 12, int steps = 8) {
    if (a <= 0) return;
    for (int i = steps; i >= 1; --i) {
        const float o = reach * i / steps, f = 1 - float(i) / (steps + 1);
        g.dl->AddRect(g.P(x - o, y - o), g.P(x + w + o, y + h + o), Col(c, .2f * f * f * a), 0, 0, (reach / steps + 1) * g.s);
    }
}
float gClock = 0;   // the page's time, for the mist's drift
// the 夜咒 page's mist (yongye_ui.cpp FogFlow): the tileable YY_FOG scrolled sideways, dense inside the rect, fading out past it
void FogFlow(float x, float y, float w, float h, float o, Rgb col, float edgeA, float midA, float t, float pxPerSec,
             float scale, float seed) {
    const Sprite& T = g.sp->Get("YY_FOG");
    if (!T || edgeA <= 0) return;
    const float X0 = x - o, Y0 = y - o, W = w + 2 * o, H = h + 2 * o, tw = T.w * scale, th = T.h * scale;
    const float vr = std::min(H / th, 1.f), v0 = (1 - vr) * (.5f + .5f * std::sin(t * .07f + seed));
    struct Column { float X, u; };
    Column cols[140];
    int nc = 0, seams = 0;
    const int steps = std::clamp(int(W / 20), 2, 64);
    float u = seed * .37f + t * pxPerSec / tw;
    u -= std::floor(u);
    cols[nc++] = {X0, u};
    for (int i = 1; i <= steps && nc < 136; ++i) {
        const float X = X0 + W * i / steps, Xp = cols[nc - 1].X;
        u = cols[nc - 1].u + (X - Xp) / tw;
        if (u > 1) {
            const float Xs = Xp + (1 - cols[nc - 1].u) * tw;
            cols[nc++] = {Xs, 1.f};
            cols[nc++] = {Xs, 0.f};
            ++seams;
            u -= 1;
        }
        cols[nc++] = {X, u};
    }
    const int ny = std::clamp(int(H / 12), 3, 40);
    auto smooth = [](float v) { v = std::clamp(v, 0.f, 1.f); return v * v * (3 - 2 * v); };
    auto mask = [&](float X, float Y) {   // a cloud: thickest in the middle, thinning out to nothing past the rect's edge
        const float ex = (X - (x + w * .5f)) / (w * .5f + o), ey = (Y - (y + h * .5f)) / (h * .5f + o);
        const float r = std::sqrt(ex * ex * ex * ex + ey * ey * ey * ey);   // squarish ellipse (the button's long shape)
        return midA + (edgeA - midA) * smooth(r * 1.4f) - edgeA * smooth((r - .55f) / .45f);
    };
    ImDrawList* dl = g.dl;
    dl->PushTexture(ImTextureRef(T.tex));
    dl->PrimReserve((nc - 1 - seams) * ny * 6, nc * (ny + 1));
    const unsigned base = dl->_VtxCurrentIdx;
    for (int r = 0; r <= ny; ++r) {
        const float Y = Y0 + H * r / ny, v = v0 + vr * r / ny;
        for (int c = 0; c < nc; ++c) dl->PrimWriteVtx(g.P(cols[c].X, Y), {cols[c].u, v}, Col(col, mask(cols[c].X, Y)));
    }
    for (int r = 0; r < ny; ++r)
        for (int c = 0; c + 1 < nc; ++c) {
            if (cols[c + 1].X <= cols[c].X) continue;
            const unsigned i0 = base + r * nc + c, i1 = i0 + 1, i2 = i0 + nc + 1, i3 = i0 + nc;
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i1)); dl->PrimWriteIdx(ImDrawIdx(i2));
            dl->PrimWriteIdx(ImDrawIdx(i0)); dl->PrimWriteIdx(ImDrawIdx(i2)); dl->PrimWriteIdx(ImDrawIdx(i3));
        }
    dl->PopTexture();
}
// a button: the menu's mist band (ETERNAL_BUTTON_*) for its body, a slow drift of mist through it;
// lit (mouse / keys) the mist thickens and pales
void ButtonPlate(float x, float y, float w, float h, bool lit, bool hov, bool off, float a) {
    const float k = (off ? .4f : 1.f) * a, seed = x * .011f + y * .007f;
    Img(lit ? "ETERNAL_BUTTON_FOCUS" : "ETERNAL_BUTTON_NORMAL", x - 16, y - 7, w + 32, h + 14, Tint(255, 255, 255, k));
    const Rgb base = lit ? Rgb{200, 184, 255} : Rgb{150, 138, 226};
    FogFlow(x, y, w, h, 12, base, (lit ? .42f : .28f) * k, (lit ? .30f : .20f) * k, gClock, 14, .7f, seed);
    if (hov && !off) Img("MENU_In_Line_00", x + 18, y + h - 4, w - 36, 2, Tint(236, 210, 150, .55f * a));
}
// the page's button (生成 / 获得 / 召唤): lit under the mouse or the keys, its key after the words
void Button(ImFont* f, float x, float y, float w, float h, const char* label, const char* key, bool hov, bool on, float a, float pop = 0) {
    const float cy = y + h * .5f;
    ButtonPlate(x, y, w, h, hov || on, hov, false, a);
    if (pop > 0) Halo(x, y, w, h, kLitEdge, pop * pop * 3 * a, 14, 7);
    const float kw = key ? 10 + KeyW(f, key) : 0.f, tw = TextW(f, 23, label) + kw;
    const float xx = x + (w - tw) * .5f;
    TextMid(f, 23, xx, cy, Alpha(hov || on ? C_TEXT : C_GOLD, a), label);
    if (key) KeyCap(f, key, xx + TextW(f, 23, label) + 10, cy, (hov || on ? 1.f : .7f) * a);
}
float ActionW(ImFont* f, const char* label, const char* key) { return 14 + TextW(f, 19, label) + (key ? 8 + KeyW(f, key) : 0.f) + 14; }
void Action(ImFont* f, float x, float y, float h, const char* label, const char* key, bool hov, bool on, float a, bool off = false) {
    ButtonPlate(x, y, ActionW(f, label, key), h, (hov || on) && !off, hov, off, a);
    const float cy = y + h * .5f;
    TextMid(f, 19, x + 14, cy, Alpha(off ? C_DIM : hov || on ? C_TEXT : C_GOLD, (off ? .6f : 1.f) * a), label);
    if (key) KeyCap(f, key, x + 14 + TextW(f, 19, label) + 8, cy, (off ? .4f : hov ? 1.f : .7f) * a);
}
std::string Clip(ImFont* f, float px, const char* src, float w) {
    const std::string shown = abyss_i18n::Tr(src); const char* s = shown.c_str();   //  i18n: cut the text that is drawn
    if (TextW(f, px, s) <= w) return s;
    std::string out;
    for (const char* p = s; *p;) {
        unsigned c; const int n = ImTextCharFromUtf8(&c, p, nullptr);
        if (n <= 0) break;
        if (TextW(f, px, (out + std::string(p, n) + "…").c_str()) > w) break;
        out.append(p, n); p += n;
    }
    return out + "…";
}
struct Nudge {
    ImVec2 d;
    Nudge(float dx, float dy) : d{dx * g.s, dy * g.s} { g.off.x += d.x; g.off.y += d.y; }
    ~Nudge() { g.off.x -= d.x; g.off.y -= d.y; }
};
// the query's words (split at spaces, half or full width), ASCII letters in lower case; a name matches when it has every word
std::vector<std::string> Words(const std::string& q) {
    std::vector<std::string> out;
    std::string cur;
    for (size_t i = 0; i < q.size();) {
        if (q[i] == ' ') { if (!cur.empty()) out.push_back(cur), cur.clear(); ++i; continue; }
        if (q.compare(i, 3, "\xE3\x80\x80") == 0) { if (!cur.empty()) out.push_back(cur), cur.clear(); i += 3; continue; }
        const char c = q[i];
        cur += c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c;
        ++i;
    }
    if (!cur.empty()) out.push_back(cur);
    return out;
}
bool Matches(const char* name, const std::vector<std::string>& words) {
    if (words.empty()) return true;
    std::string n = name;
    for (char& c : n) if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    for (const auto& w : words) if (n.find(w) == std::string::npos) return false;
    return true;
}
// a weapon's 质变 it can take (kAffinities rows)
std::vector<int> AffinitiesOf(int weapon) {
    std::vector<int> out;
    const uint32_t mask = weapon >= 0 && weapon < int(std::size(tc::kWeapons)) ? tc::kWeapons[weapon].mask : 1;
    for (int i = 0; i < int(std::size(tc::kAffinities)); ++i)
        if (tc::kAffinities[i].id < 32 && (mask >> tc::kAffinities[i].id) & 1) out.push_back(i);
    if (out.empty()) out.push_back(0);
    return out;
}
//  when each row first shipped (training_added.generated.h)
template <size_t N> uint32_t DayOf(const tc::Added (&t)[N], uint32_t id) {
    const auto* e = std::lower_bound(t, t + N, id, [](const tc::Added& x, uint32_t v) { return x.id < v; });
    return e != t + N && e->id == id ? e->day : 0xFFFFFFFFu;   // not in the table: newer than it
}
constexpr const char* kSortName[2] = {"默认", "最新"};
constexpr float kSortGlyph = 26;
// the 遗物 page's 排序 glyph (RL_GLYPHS cell 12 lit, 13 dim)
void SortGlyph(float cx, float cy, float px, bool lit, float a) {
    const Sprite& t = g.sp->Get("RL_GLYPHS");
    const int cells = t && t.h ? int(t.w / t.h) : 0, k = lit ? 12 : 13;
    if (k >= cells) return;
    const float iu = .5f / t.w, n = float(cells);
    Img("RL_GLYPHS", cx - px * .5f, cy - px * .5f, px, px, Tint(255, 255, 255, a), {k / n + iu, 0}, {(k + 1) / n - iu, 1});
}
float SlotY(int s) { return kSlotY + s * (kSlotH + kSlotGap); }
float OptY(int r) { return kOptY + r * (kOptH + kOptGap); }
float BtnX() { return kRX + (kRW - kBtnW) * .5f; }
// a row with a value turned with ← → (质变, 数量, 深夜): the label, ◀ the value ▶
void OptRow(ImFont* bold, ImFont* body, float y, const char* label, const char* value, ImU32 vcol, bool canL, bool canR,
            bool focus, bool hov, ImVec2 m, float a) {
    const float cy = y + kOptH * .5f, mid = (kValL + kValR) * .5f;
    if (hov) Rect(kRX, y, kRX + kRW, y + kOptH, Tint(120, 132, 200, .08f * a));
    Rect(kRX + 8, y + kOptH - 1, kRX + kRW - 8, y + kOptH, Tint(190, 180, 230, .12f * a));
    if (focus) Cursor(kRX - 4, y - 2, kRW + 8, kOptH + 4, a);
    TextMid(body, 20, kRX + 16, cy, Alpha(C_TEXT, .82f * a), label);
    const bool lh = hov && m.x >= kValL && m.x < mid, rh = hov && m.x >= mid;
    Arrow(kValL + 20, cy, 7, false, Alpha(lh ? C_TEXT : C_GOLD, (canL ? (lh ? 1.f : .8f) : .18f) * a));
    Arrow(kValR - 20, cy, 7, true, Alpha(rh ? C_TEXT : C_GOLD, (canR ? (rh ? 1.f : .8f) : .18f) * a));
    TextMid(bold, 22, mid, cy, vcol, value, .5f);
}
}  // namespace

float TrainingUI::TabX(int p) { return kTabX0 + p * kTabW; }

void TrainingUI::Open() {
    if (visible_ && !closing_) return;
    visible_ = true; closing_ = false; openT_ = 0;
    keys_ = false; zone_ = 0; typing_ = false;
    if (pick_ >= 0) pick_ = -1;
    tabFrom_ = TabX(page_); tabT_ = tabFade_ = 1;
    toastT_ = 9;
    training::SyncPacks();
    sel_[Abilities]=std::clamp(sel_[Abilities],0,int(pack_training::lines.size())-1);
    lvl_.resize(std::size(pack_training::lines));
    Requery();
    Emit(AbyssUiCue::PanelOpen);
}
void TrainingUI::Close() {
    if (!closing_) Emit(AbyssUiCue::PanelClose);
    closing_ = true; typing_ = false;
}
void TrainingUI::Toast(const char* s) { toast_ = s ? s : ""; toastT_ = 0; toastHold_ = false; }
float TrainingUI::Shown() const { return closing_ ? openT_ * openT_ : Ease(openT_); }

// ---- the list ----
int TrainingUI::ListSize(int kind) const {
    switch (kind) {
    case LWeapons: return int(std::size(tc::kWeapons));
    case LTalismans: return int(std::size(tc::kTalismans));
    case LAbilities: return int(std::size(pack_training::lines));
    case LEnemies: return training::EnemyCount();
    case LArts: return int(std::size(tc::kArts));
    default: return int(std::size(tc::kAffixes));
    }
}
const char* TrainingUI::RowName(int kind, int i) const {
    switch (kind) {
    case LWeapons: return tc::kWeapons[i].name;
    case LTalismans: return tc::kTalismans[i].name;
    case LAbilities: return pack_training::lines[i].name;
    case LEnemies: return training::Enemy(i).name;
    case LArts: return tc::kArts[i].name;
    default: return tc::kAffixes[i].name;
    }
}
int TrainingUI::HeldCount(uint32_t goods) const {
    for (const auto& h : held) if (h.goods == goods) return h.count;
    return 0;
}
int TrainingUI::LineHeld(int line) const {
    const auto& l = pack_training::lines[line];
    int n = 0;
    for (int k = 0; k < l.n; ++k) n += HeldCount(pack_training::abilities[pack_training::order[l.at + k]].goods);
    return n;
}
int TrainingUI::Levels() const { return pack_training::lines[sel_[Abilities]].n; }
int TrainingUI::AbilityAt() const {
    const auto& l = pack_training::lines[sel_[Abilities]];
    const int k = size_t(sel_[Abilities]) < lvl_.size() ? std::min(int(lvl_[size_t(sel_[Abilities])]), l.n - 1) : 0;
    return pack_training::order[l.at + k];
}
void TrainingUI::StepLevel(int d) {
    if (size_t(sel_[Abilities]) >= lvl_.size()) return;
    uint8_t& k = lvl_[size_t(sel_[Abilities])];
    const int to = std::clamp(int(k) + d, 0, Levels() - 1);
    if (to != k) { k = uint8_t(to); Emit(AbyssUiCue::Navigate); }
}
void TrainingUI::DebugLevel(int l) { if (size_t(sel_[Abilities]) < lvl_.size()) lvl_[size_t(sel_[Abilities])] = uint8_t(std::clamp(l, 0, Levels() - 1)); }
int TrainingUI::ChipCount() const {
    switch (ListKind()) {
    case LWeapons: return 1 + int(std::size(tc::kGroupName));
    case LTalismans: return 1 + int(std::size(tc::kTalismanCat));
    case LAbilities: return 2 + int(std::size(tc::kAbilityCat));   // and 已获得
    case LEnemies: return 5;
    case LArts: return 1 + int(std::size(tc::kArtCat));
    default: return 1 + int(std::size(tc::kAffixCat));
    }
}
const char* TrainingUI::ChipName(int c) const {
    if (c <= 0) return "全部";
    switch (ListKind()) {
    case LWeapons: return tc::kGroupName[c - 1];
    case LTalismans: return tc::kTalismanCat[c - 1];
    case LAbilities: return c - 1 < int(std::size(tc::kAbilityCat)) ? tc::kAbilityCat[c - 1] : "已获得";
    case LEnemies: return kKindName[c - 1];
    case LArts: return tc::kArtCat[c - 1];
    default: return tc::kAffixCat[c - 1];
    }
}
float TrainingUI::ChipW(int c) const { return TextW(body_, 19, ChipName(c)) + (ListKind() == LEnemies && c > 0 ? 14 : 0) + 18; }
bool TrainingUI::HasSub() const {
    if (pick_ >= 0) return true;
    return page_ == Weapons || (page_ == Abilities && filter_[LAbilities] == 2);
}
int TrainingUI::SubCount() const {
    if (pick_ >= 0) return 1;
    if (page_ == Weapons) {
        int n = 1;
        for (int c = 0; c < tc::kClasses; ++c) if (filter_[LWeapons] == 0 || tc::kClassGroup[c] == filter_[LWeapons] - 1) ++n;
        return n;
    }
    if (page_ == Abilities) return 1 + int(std::size(tc::kWho));
    return 1;
}
int TrainingUI::WeaponClassAt(int s) const {
    for (int c = 0; c < tc::kClasses; ++c)
        if ((filter_[LWeapons] == 0 || tc::kClassGroup[c] == filter_[LWeapons] - 1) && --s == 0) return c;
    return -1;
}
const char* TrainingUI::SubName(int s) const {
    if (pick_ >= 0) return kSlotName[pick_];
    if (s <= 0) return "全部";
    if (page_ == Weapons) { const int c = WeaponClassAt(s); return c >= 0 ? tc::kClassName[c] : ""; }
    return tc::kWho[s - 1];
}
bool TrainingUI::Pass(int kind, int i) const {
    const int f = filter_[kind], s = sub_[kind];
    switch (kind) {
    case LWeapons: {
        const int cls = tc::kWeapons[i].cls;
        if (f > 0 && tc::kClassGroup[cls] != f - 1) return false;
        return s <= 0 || cls == WeaponClassAt(s);
    }
    case LTalismans: return f == 0 || tc::kTalismans[i].cat == f - 1;
    case LAbilities: {
        const auto& l = pack_training::lines[i];
        if (f == int(std::size(tc::kAbilityCat)) + 1) return LineHeld(i) > 0;
        if (f > 0 && l.cat != f - 1) return false;
        return s <= 0 || f != 2 || l.sub == s - 1;
    }
    case LEnemies: return f == 0 || training::Enemy(i).kind == f - 1;
    case LArts: return f == 0 || tc::kArts[i].cat == f - 1;
    default: return f == 0 || tc::kAffixes[i].cat == f - 1;
    }
}
float TrainingUI::ListY() const { return kWY + (HasSub() ? 228.f : 190.f); }
int TrainingUI::RowsShown() const { return HasSub() ? 9 : 10; }
void TrainingUI::StepFilter(int d) {
    const int kind = ListKind(), n = ChipCount();
    filter_[kind] = (filter_[kind] + n + d) % n;
    sub_[kind] = 0;
    if (!HasSub()) subFocus_ = false;
    Requery();
    Emit(AbyssUiCue::Navigate);
}
void TrainingUI::StepSub(int d) {
    if (pick_ >= 0 || !HasSub() || !d) return;
    const int kind = ListKind(), n = SubCount();
    sub_[kind] = (sub_[kind] + n + d) % n;
    Requery();
    Emit(AbyssUiCue::Navigate);
}
float TrainingUI::ChipX(int c) const {
    float x = kLX;
    for (int i = 0; i < c; ++i) x += ChipW(i) + 4;
    return x;
}
void TrainingUI::Requery() {
    const int kind = ListKind();
    const int keep = Current();
    const auto words = Words(query_[kind]);
    rows_.clear();
    for (int i = 0, n = ListSize(kind); i < n; ++i) {
        if (!Pass(kind, i)) continue;
        if (!Matches(RowName(kind, i), words)) continue;
        rows_.push_back(i);
    }
    if (newest_[kind] && Sortable())
        std::stable_sort(rows_.begin(), rows_.end(), [&](int x, int y) { return AddedDay(kind, x) > AddedDay(kind, y); });
    int r = 0;
    for (int k = 0; k < int(rows_.size()); ++k) if (rows_[k] == keep) { r = k; break; }
    if (kind == LAffixes && pick_ >= 0 && pick_ < 3 && affix_[pick_] >= 0) { const int o = RowOf(affix_[pick_]); if (o >= 0) r = o; }
    if (kind == LArts && art_ >= 0) { const int o = RowOf(art_); if (o >= 0) r = o; }
    row_[kind] = std::clamp(r, 0, std::max(0, int(rows_.size()) - 1));
    scroll_[kind] = std::clamp(scroll_[kind], 0, std::max(0, int(rows_.size()) - RowsShown()));
    SetRow(row_[kind]);
}
uint32_t TrainingUI::AddedDay(int kind, int i) const {
    switch (kind) {
    case LWeapons: return DayOf(tc::kWeaponAdded, tc::kWeapons[i].id);
    case LTalismans: return DayOf(tc::kTalismanAdded, tc::kTalismans[i].id);
    case LAbilities: return DayOf(tc::kAbilityAdded, pack_training::abilities[pack_training::order[pack_training::lines[i].at]].effect);
    case LEnemies: return i < lords::kPlain ? 0 : DayOf(tc::kEnemyAdded, tc::kEnemies[i - lords::kPlain].npc);
    case LArts: return DayOf(tc::kArtAdded, tc::kArts[i].id);
    default: return DayOf(tc::kAffixAdded, tc::kAffixes[i].effect);
    }
}
void TrainingUI::ToggleSort() {
    const int kind = ListKind();
    newest_[kind] = !newest_[kind];
    Requery();
    scroll_[kind] = 0;
    SetRow(0);
    Emit(AbyssUiCue::Navigate);
}
float TrainingUI::SortW() const {
    float w = 0;
    for (const char* n : kSortName) w = std::max(w, TextW(bold_, 19, n));
    return 12 + kSortGlyph + 4 + w + 8 + KeyW(bold_, padname::Key("X", sony_ && pad_)) + 14;
}
float TrainingUI::SearchW() const { return Sortable() ? kLW - SortW() - 8 : kLW; }
bool TrainingUI::Sortable() const {   // a list all from the base game (词条) has nothing to put first: no button
    static int8_t known[kLists] = {-1, -1, -1, -1, -1, -1};
    const int kind = ListKind();
    if (known[kind] < 0) {
        known[kind] = 0;
        for (int i = 0, n = ListSize(kind); i < n && !known[kind]; ++i) if (AddedDay(kind, i) > 0) known[kind] = 1;
    }
    return known[kind] > 0;
}
int TrainingUI::RowOf(int item) const {
    for (int k = 0; k < int(rows_.size()); ++k) if (rows_[k] == item) return k;
    return -1;
}
int TrainingUI::Current() const {
    const int kind = ListKind();
    return row_[kind] >= 0 && row_[kind] < int(rows_.size()) ? rows_[size_t(row_[kind])] : -1;
}
void TrainingUI::SetRow(int r, bool scroll) {
    const int kind = ListKind();
    row_[kind] = std::clamp(r, 0, std::max(0, int(rows_.size()) - 1));
    if (!scroll) return;
    int& s = scroll_[kind];
    if (row_[kind] < s) s = row_[kind];
    if (row_[kind] >= s + RowsShown()) s = row_[kind] - RowsShown() + 1;
    s = std::clamp(s, 0, std::max(0, int(rows_.size()) - RowsShown()));
}
void TrainingUI::SwitchPage(int p) {
    if (p == page_) return;
    if (pick_ >= 0) pick_ = -1;
    tabDir_ = p > page_ ? 1 : -1;
    tabFrom_ = TabX(page_);
    page_ = p; tabT_ = 0; tabFade_ = 0;
    zone_ = 0; prow_ = 0; typing_ = false; subFocus_ = false;
    Requery();
    const int r = RowOf(sel_[page_]);
    if (r >= 0) SetRow(r);
    Emit(AbyssUiCue::PageSwitch);
}
void TrainingUI::OpenPick(int slot) {
    pick_ = slot; typing_ = false; zone_ = 0; subFocus_ = false;
    Requery();
    Emit(AbyssUiCue::Navigate);
}
void TrainingUI::ClosePick() {
    const int slot = pick_;
    pick_ = -1; typing_ = false; subFocus_ = false;
    Requery();
    const int r = RowOf(sel_[Weapons]);
    if (r >= 0) SetRow(r);
    if (slot == kArtPick) { zone_ = 1; prow_ = 1; }
    else if (slot >= 0) { zone_ = 1; prow_ = 2 + slot; }
}
void TrainingUI::Activate(int item) {
    if (item < 0) return;
    if (pick_ == kArtPick) {   // a 战技 for the weapon
        art_ = item;
        Emit(AbyssUiCue::Confirm);
        ClosePick();
        return;
    }
    if (pick_ >= 0) {   // a 词条 for the slot: not one another slot has
        for (int s = 0; s < 3; ++s) if (s != pick_ && affix_[s] == item) { Emit(AbyssUiCue::Cancel); return; }
        affix_[pick_] = item;
        Emit(AbyssUiCue::Confirm);
        ClosePick();
        return;
    }
    if (page_ == Weapons && sel_[Weapons] != item) {
        sel_[Weapons] = item;
        const auto can = AffinitiesOf(item);
        if (std::find(can.begin(), can.end(), affinity_) == can.end()) affinity_ = can.front();
    } else sel_[page_] = item;
    Emit(AbyssUiCue::Navigate);
    if (keys_) { zone_ = 1; prow_ = page_ == Weapons ? 5 : page_ == Enemies ? 2 : page_ == Abilities && Levels() > 1 ? 1 : 0; }   // the keys: on to the page's button (潜在能力: its 等级)
}

// ---- the panel ----
int TrainingUI::PanelRows() const {
    switch (page_) {
    case Weapons: return 6;                              // 质变, 战技, 词条一..三, 生成
    case Talismans: return 1;                            // 获得
    case Abilities: return 3 + int(held.size());         // 获得, 等级, 全部清除, the held ones
    default: return 4;                                   // 数量, 深夜, 召唤, 清除
    }
}
bool TrainingUI::Send(const training::Command& c, const char* ok) {
    pop_ = 1;
    bool done = preview;
    if (onCommand) done = onCommand(c);
    if (done && preview) {   // no host: keep the page's numbers here
        if (c.kind == training::Do::AbilityAdd) {
            bool found = false;
            for (auto& h : held) if (h.goods == c.id) { ++h.count; found = true; }
            if (!found) held.push_back({c.id, 1});
        } else if (c.kind == training::Do::AbilityRemove) {
            for (size_t i = 0; i < held.size(); ++i)
                if (held[i].goods == c.id && --held[i].count <= 0) { held.erase(held.begin() + long(i)); break; }
        } else if (c.kind == training::Do::AbilityClear) held.clear();
        else if (c.kind == training::Do::EnemySpawn) onField += c.count;
        else if (c.kind == training::Do::EnemyClear) onField = 0;
    }
    Toast(done ? ok : "失败");
    Emit(done ? AbyssUiCue::Confirm : AbyssUiCue::Cancel);
    return done;
}
void TrainingUI::PanelStep(int d) {
    if (page_ == Weapons && prow_ == 0) {
        const auto can = AffinitiesOf(sel_[Weapons]);
        const int at = int(std::find(can.begin(), can.end(), affinity_) - can.begin());
        const int to = std::clamp(at + d, 0, int(can.size()) - 1);
        if (can[size_t(to)] != affinity_) { affinity_ = can[size_t(to)]; Emit(AbyssUiCue::Navigate); }
        return;
    }
    if (page_ == Enemies && prow_ == 0) { const int c = std::clamp(count_ + d, 1, kMaxCount); if (c != count_) { count_ = c; Emit(AbyssUiCue::Navigate); } return; }
    if (page_ == Enemies && prow_ == 1) { const int l = std::clamp(level_ + d, 0, 5); if (l != level_) { level_ = l; Emit(AbyssUiCue::Navigate); } return; }
    if (page_ == Abilities && prow_ == 1 && Levels() > 1) { StepLevel(d); return; }
    if (d < 0) { zone_ = 0; Emit(AbyssUiCue::Navigate); }   // ← on a row with nothing to turn: back to the list
}
void TrainingUI::PanelEnter() {
    using training::Do;
    training::Command c;
    switch (page_) {
    case Weapons:
        if (prow_ == 1) { OpenPick(kArtPick); return; }
        if (prow_ >= 2 && prow_ <= 4) { OpenPick(prow_ - 2); return; }
        if (prow_ == 5) {
            c.kind = Do::Weapon; c.id = tc::kWeapons[sel_[Weapons]].id; c.affinity = tc::kAffinities[affinity_].id;
            c.art = art_ >= 0 ? tc::kArts[art_].id : 0;
            for (int s = 0; s < 3; ++s) c.affix[s] = affix_[s] >= 0 ? tc::kAffixes[affix_[s]].effect : 0;
            Send(c, "已放在脚边");
        }
        return;
    case Talismans:
        c.kind = Do::Talisman; c.id = tc::kTalismans[sel_[Talismans]].id;
        Send(c, "已放在脚边");
        return;
    case Abilities:
        if (prow_ <= 1) { c.kind = Do::AbilityAdd; c.id = pack_training::abilities[AbilityAt()].goods; Send(c, "已获得"); }
        else if (prow_ == 2) { if (held.empty()) { Emit(AbyssUiCue::Cancel); return; } c.kind = Do::AbilityClear; Send(c, "已全部清除"); }
        else if (prow_ - 3 < int(held.size())) { c.kind = Do::AbilityRemove; c.id = held[size_t(prow_ - 3)].goods; Send(c, "已移除"); }
        prow_ = std::min(prow_, PanelRows() - 1);
        if (filter_[LAbilities] == int(std::size(tc::kAbilityCat)) + 1) Requery();
        return;
    default:
        if (prow_ <= 1) { prow_ = 2; Emit(AbyssUiCue::Navigate); return; }   // Enter on 数量 / 深夜: on to 召唤
        if (prow_ == 2) { c.kind = Do::EnemySpawn; c.id = uint32_t(sel_[Enemies]); c.count = count_; c.level = level_; Send(c, "已召唤"); }
        else { if (onField <= 0) { Emit(AbyssUiCue::Cancel); return; } c.kind = Do::EnemyClear; Send(c, "已清除"); }
        return;
    }
}

// ---- input ----
bool TrainingUI::TypeInto(const UiInput& in, UiInput& out) {   // as the 遗物 page's 搜索
    std::string& q = query_[ListKind()];
    const std::string was = q;
    nametext::Type(q, in.text, kQueryChars);
    if (in.textBack) nametext::PopChar(q);
    out = UiInput{};
    if (in.keyEsc) { typing_ = false; Emit(AbyssUiCue::Cancel); return q != was; }
    out.mouse = in.mouse; out.mouseMoved = in.mouseMoved; out.click = in.click; out.rclick = in.rclick;
    out.wheel = in.wheel; out.mouseHeld = in.mouseHeld;
    out.up = out.arrowUp = in.arrowUp; out.down = out.arrowDown = in.arrowDown;
    out.upHeld = in.upHeld; out.downHeld = in.downHeld;
    out.confirm = in.keyEnter;
    return q != was;
}
int TrainingUI::HeldStep(const UiInput& in) {
    const int d = in.upHeld == in.downHeld ? 0 : in.upHeld ? -1 : 1;
    if (d != holdDir_) { holdDir_ = d; holdAt_ = time_ + .38f; return 0; }
    if (!d || time_ < holdAt_) return 0;
    holdAt_ = time_ + .06f;
    return d;
}

void TrainingUI::Input(const UiInput& in0) {
    UiInput in = in0;
    if (typing_ && in0.padActive) typing_ = false;
    if (typing_) {
        if (TypeInto(in0, in)) Requery();
        if (!typing_) return;
        nametext::Want();
    }
    if (in.up || in.down || in.left || in.right || in.confirm || in.catPrev || in.catNext) pad_ = in.padActive;
    if (in.padActive) pad_ = true;
    else if (in.mouseMoved) pad_ = false;
    sony_ = in0.padSony;
    const ImVec2 m = mouse_;
    const int kind = ListKind();
    // what the mouse is over
    hoverRow_ = hoverTab_ = hoverChip_ = hoverP_ = hoverHeld_ = -1;
    hoverNative_ = hoverSearch_ = false;
    for (int p = 0; p < kPages; ++p) if (Hit(m, TabX(p), kHeadCY - 26, kTabW, 52)) hoverTab_ = p;
    //no  any more: the page opens from the game's own menu  ,
    hoverSearch_ = Hit(m, kLX, kSearchY, SearchW(), kSearchH);
    hoverSort_ = Sortable() && Hit(m, kLX + kLW - SortW(), kSearchY, SortW(), kSearchH);
    for (int i = 0; i < RowsShown() && scroll_[kind] + i < int(rows_.size()); ++i)
        if (Hit(m, kLX, ListY() + i * kRowH, kLW, kRowH)) hoverRow_ = scroll_[kind] + i;
    // the filter row: 武器 ◀ ▶ (0 / 1), 潜在能力 / 敌人 tabs, 词条: back
    for (int c = 0; c < ChipCount(); ++c) if (Hit(m, ChipX(c), kChipCY - kChipH * .5f, ChipW(c), kChipH)) hoverChip_ = c;
    hoverSub_ = HasSub() && Hit(m, kLX, kSubCY - 17, pick_ >= 0 ? 140.f : kSubW, 34);
    hoverSubArrow_ = hoverSub_ && pick_ < 0 ? (m.x < kLX + kSubW * .5f ? -1 : 1) : 0;
    // the panel
    const float mid = (kValL + kValR) * .5f;
    int hoverArrow = 0;
    auto optHit = [&](int row, float y) { if (Hit(m, kRX, y, kRW, kOptH)) { hoverP_ = row; if (m.x >= kValL) hoverArrow = m.x < mid ? -1 : 1; } };
    if (page_ == Weapons) {
        optHit(0, OptY(0));
        if (Hit(m, kRX, kArtY, kRW, kArtH)) hoverP_ = 1;
        for (int s = 0; s < 3; ++s) if (Hit(m, kRX, SlotY(s), kRW, kSlotH)) hoverP_ = 2 + s;
        if (Hit(m, BtnX(), kBtnY, kBtnW, kBtnH)) hoverP_ = 5;
    } else if (page_ == Talismans) {
        if (Hit(m, BtnX(), kBtnY, kBtnW, kBtnH)) hoverP_ = 0;
    } else if (page_ == Abilities) {
        if (Hit(m, kRX + kRW - 8 - kGetW, kGetY, kGetW, kGetH)) hoverP_ = 0;
        const float cw = ActionW(bold_, "全部清除", nullptr);
        if (Levels() > 1) optHit(1, kLvlY);
        if (Hit(m, kRX + kRW - 8 - cw, kHeldHeadCY - 19, cw, 38)) hoverP_ = 2;
        for (int i = 0; i < kHeldVisible && heldScroll_ + i < int(held.size()); ++i)
            if (Hit(m, kRX, kHeldY + i * kHeldRowH, kRW, kHeldRowH)) { hoverP_ = 3 + heldScroll_ + i; hoverHeld_ = heldScroll_ + i; }
    } else {
        optHit(0, OptY(0));
        optHit(1, OptY(1));
        if (Hit(m, BtnX(), kBtnY, kBtnW, kBtnH)) hoverP_ = 2;
        const float cw = ActionW(bold_, "清除", nullptr);
        if (Hit(m, kRX + kRW - 8 - cw, kFieldY + kOptH * .5f - 19, cw, 38)) hoverP_ = 3;
    }
    if (in.mouseMoved) {
        if (hoverRow_ >= 0) { keys_ = false; zone_ = 0; subFocus_ = false; }
        else if (hoverP_ >= 0) { keys_ = false; zone_ = 1; prow_ = hoverP_; }
    }
    // the wheel: the list, or the held ones
    if (in.wheel) {
        if (page_ == Abilities && pick_ < 0 && Hit(m, kRX, kHeldY, kRW, kHeldVisible * kHeldRowH))
            heldScroll_ = std::clamp(heldScroll_ - in.wheel * 2, 0, std::max(0, int(held.size()) - kHeldVisible));
        else if (Hit(m, kLX, ListY(), kLW, RowsShown() * kRowH))
            scroll_[kind] = std::clamp(scroll_[kind] - in.wheel * 3, 0, std::max(0, int(rows_.size()) - RowsShown()));
    }
    if (in.click) {
        if (hoverTab_ >= 0) { SwitchPage(hoverTab_); return; }
        if (hoverSearch_) {
            if (!query_[kind].empty() && m.x >= kLX + SearchW() - kSearchClear) { query_[kind].clear(); Requery(); Emit(AbyssUiCue::Cancel); }
            else if (!typing_) Emit(AbyssUiCue::Navigate);
            typing_ = true;
            return;
        }
        typing_ = false;
        if (hoverSort_) { ToggleSort(); return; }
        if (hoverChip_ >= 0) {
            if (hoverChip_ != filter_[kind]) StepFilter(hoverChip_ - filter_[kind]);
            return;
        }
        if (hoverSub_) {
            if (pick_ >= 0) { ClosePick(); Emit(AbyssUiCue::Cancel); }
            else StepSub(hoverSubArrow_);
            return;
        }
        if (hoverRow_ >= 0) { SetRow(hoverRow_, false); Activate(rows_[size_t(hoverRow_)]); return; }
        if (hoverP_ >= 0) {
            prow_ = hoverP_;
            const bool turn = (page_ == Weapons && hoverP_ == 0) || (page_ == Enemies && hoverP_ <= 1) || (page_ == Abilities && hoverP_ == 1);
            if (turn) { if (hoverArrow) PanelStep(hoverArrow); return; }
            if (page_ == Weapons && hoverP_ == 1 && art_ >= 0 && m.x >= kRX + kRW - 44) {   // 战技's ×
                art_ = -1; Emit(AbyssUiCue::Cancel); return;
            }
            if (page_ == Weapons && hoverP_ >= 2 && hoverP_ <= 4 && affix_[hoverP_ - 2] >= 0 && m.x >= kRX + kRW - 44) {   // its ×
                affix_[hoverP_ - 2] = -1; Emit(AbyssUiCue::Cancel); return;
            }
            PanelEnter();
        }
        return;
    }
    if (in.rclick && pick_ >= 0) { ClosePick(); Emit(AbyssUiCue::Cancel); return; }
    if (in.back) {
        if (typing_) { typing_ = false; return; }
        if (subFocus_ && pick_ < 0) { subFocus_ = false; Emit(AbyssUiCue::Navigate); return; }
        if (pick_ >= 0) { ClosePick(); Emit(AbyssUiCue::Cancel); return; }
        if (zone_ == 1 && keys_) { zone_ = 0; Emit(AbyssUiCue::Navigate); return; }
        Close();
        return;
    }
    if (!typing_) {
        const int step = int(in.catNext) - int(in.catPrev);
        if (step) { SwitchPage((page_ + kPages + step) % kPages); return; }
        const int cstep = int(in.coarseRight) - int(in.coarseLeft);
        if (cstep) { StepFilter(cstep); return; }
        if (in.second && Sortable()) { ToggleSort(); return; }
        if (in.commit && pick_ < 0) {   // F: the page's button from anywhere
            const int keep = prow_;
            prow_ = page_ == Weapons ? 5 : page_ == Enemies ? 2 : 0;
            PanelEnter();
            prow_ = std::min(keep, PanelRows() - 1);
            return;
        }
    }
    if (in.del) {
        if (page_ == Weapons && pick_ < 0 && zone_ == 1 && prow_ == 1 && art_ >= 0) { art_ = -1; Emit(AbyssUiCue::Cancel); return; }
        if (page_ == Weapons && pick_ < 0 && zone_ == 1 && prow_ >= 2 && prow_ <= 4 && affix_[prow_ - 2] >= 0) { affix_[prow_ - 2] = -1; Emit(AbyssUiCue::Cancel); return; }
        if (page_ == Weapons && pick_ == kArtPick && art_ >= 0) { art_ = -1; Emit(AbyssUiCue::Cancel); ClosePick(); return; }
        if (page_ == Weapons && pick_ >= 0 && pick_ < 3 && affix_[pick_] >= 0) { affix_[pick_] = -1; Emit(AbyssUiCue::Cancel); ClosePick(); return; }
        if (page_ == Abilities && zone_ == 1 && prow_ >= 3) { PanelEnter(); return; }
        return;
    }
    const int held1 = HeldStep(in);
    const int dy = int(in.down) - int(in.up) + held1;
    if (subFocus_ && (zone_ == 0 || pick_ >= 0)) {
        keys_ = true;
        if (in.confirm && pick_ >= 0) { ClosePick(); Emit(AbyssUiCue::Cancel); return; }
        if (dy > 0 || in.confirm) { subFocus_ = false; Emit(AbyssUiCue::Navigate); return; }
        if (dy < 0 && in.arrowUp && !in.padActive) { subFocus_ = false; typing_ = true; Emit(AbyssUiCue::Navigate); return; }
        if (in.left || in.right) StepSub(in.right ? 1 : -1);
        return;
    }
    if (zone_ == 0 || pick_ >= 0) {
        if (dy) {
            keys_ = true;
            if (typing_ && dy < 0 && row_[kind] == 0) return;
            if (!typing_ && dy < 0 && row_[kind] == 0 && HasSub()) { subFocus_ = true; Emit(AbyssUiCue::Navigate); return; }   // ↑ from the top: the second row
            if (!typing_ && dy < 0 && row_[kind] == 0 && in.arrowUp && !in.padActive) { typing_ = true; Emit(AbyssUiCue::Navigate); return; }   // ↑ from the top: into 搜索
            const int r = std::clamp(row_[kind] + dy, 0, std::max(0, int(rows_.size()) - 1));
            if (r != row_[kind]) { SetRow(r); Emit(AbyssUiCue::Navigate); }
        }
        if (in.right && pick_ < 0 && !typing_) { keys_ = true; zone_ = 1; prow_ = std::min(prow_, PanelRows() - 1); Emit(AbyssUiCue::Navigate); }
        if (in.confirm) { keys_ = true; Activate(Current()); typing_ = false; }
        return;
    }
    if (dy) {
        keys_ = true;
        int r = std::clamp(prow_ + dy, 0, PanelRows() - 1);
        if (page_ == Abilities && r == 1 && Levels() < 2) {   // no 等级 to pick: past it
            const int past = std::clamp(r + dy, 0, PanelRows() - 1);
            r = past == 1 ? prow_ : past;
        }
        if (r != prow_) {
            prow_ = r;
            if (page_ == Abilities && prow_ >= 3) {   // keep the held row in view
                const int h = prow_ - 3;
                if (h < heldScroll_) heldScroll_ = h;
                if (h >= heldScroll_ + kHeldVisible) heldScroll_ = h - kHeldVisible + 1;
            }
            Emit(AbyssUiCue::Navigate);
        }
    }
    if (in.left || in.right) { keys_ = true; PanelStep(in.right ? 1 : -1); }
    if (in.confirm) { keys_ = true; PanelEnter(); }
}

void TrainingUI::DebugPage(int p) { page_ = std::clamp(p, 0, int(kPages) - 1); tabFrom_ = TabX(page_); tabT_ = tabFade_ = 1; pick_ = -1; Requery(); }
void TrainingUI::DebugRow(int r) {
    SetRow(r);
    const int item = Current();
    if (item >= 0 && pick_ < 0) {
        sel_[page_] = item;
        if (page_ == Weapons) affinity_ = AffinitiesOf(item).front();
    }
}
void TrainingUI::DebugWeapon(int affinity, int a0, int a1, int a2, int art) {
    const auto can = AffinitiesOf(sel_[Weapons]);
    affinity_ = can[size_t(std::clamp(affinity, 0, int(can.size()) - 1))];
    const int n = int(std::size(tc::kAffixes));
    affix_[0] = a0 < n ? a0 : -1; affix_[1] = a1 < n ? a1 : -1; affix_[2] = a2 < n ? a2 : -1;
    art_ = art >= 0 && art < int(std::size(tc::kArts)) ? art : -1;
}
void TrainingUI::DebugHeld(int n) {
    held.clear();
    const int all = int(std::size(pack_training::abilities));
    for (int k = 0; k < n && k < all; ++k) held.push_back({pack_training::abilities[(k * 37 + 5) % all].goods, 1 + (k % 4 == 1)});
}

// ---- drawing ----
void TrainingUI::Frame(const UiInput& raw, float dt, ImDrawList* dl, ImVec2 screen) {
    if (!visible_) return;
    if(packSeen_!=pack_training::current){
        packSeen_=pack_training::current;
        sel_[Abilities]=std::clamp(sel_[Abilities],0,int(pack_training::lines.size())-1);
        lvl_.resize(pack_training::lines.size());Requery();
    }
    dt = std::min(dt, .1f); time_ += dt; gClock = time_;
    openT_ = std::clamp(openT_ + std::min(dt, 1.f / 30) * (closing_ ? -1 / .16f : 1 / .24f), 0.f, 1.f);
    if (closing_ && openT_ <= 0) { visible_ = closing_ = false; return; }
    tabT_ += dt; tabFade_ += dt; if (!toastHold_) toastT_ += dt;
    pop_ = std::max(0.f, pop_ - dt / .45f);
    Begin(dl, sp_, screen);
    struct Zoom {   // the page's canvas grown about (960, 540); the next page's Begin, or this on the way out, puts it back
        float s; ImVec2 off;
        Zoom() : s(g.s), off(g.off) { g.off.x += kW * .5f * g.s * (1 - kZoom); g.off.y += kH * .5f * g.s * (1 - kZoom); g.s *= kZoom; }
        ~Zoom() { g.s = s; g.off = off; }
    } zoom;
    mouse_ = ToVirtual(raw.mouse);
    if (!closing_) Input(raw);
    if (!visible_) return;
    heldScroll_ = std::clamp(heldScroll_, 0, std::max(0, int(held.size()) - kHeldVisible));
    if (page_ == Abilities && zone_ == 1) { prow_ = std::min(prow_, PanelRows() - 1); if (prow_ == 1 && Levels() < 2) prow_ = 0; }
    const float a = Shown();
    DrawBackground(a);
    const Nudge rise(0, 12 * (1 - a));
    DrawHeader(a);
    {
        const float fa = Ease(tabFade_ / .18f) * a;
        const Nudge slide(tabDir_ * 16 * (1 - Ease(tabFade_ / .22f)), 0);
        DrawList(fa);
        switch (page_) {
        case Weapons: DrawWeapon(fa); break;
        case Talismans: DrawTalisman(fa); break;
        case Abilities: DrawAbility(fa); break;
        default: DrawEnemy(fa); break;
        }
    }
    DrawToast(a);
    DrawFooter(a);
}

void TrainingUI::DrawBackground(float a) {   // the scene dimmed, then the window
    g.dl->AddRectFilled({0, 0}, {g.off.x * 2 + kW * g.s, g.off.y * 2 + kH * g.s}, Tint(2, 3, 10, .38f * a));
    const float rise = 12 * (1 - a);
    const float x = kWX, y = kWY + rise, w = kWW, h = kWH;
    for (int i = 6; i >= 1; --i) {   // a soft shadow
        const float o = 6.f * i;
        g.dl->AddRectFilled(g.P(x - o, y - o + 8), g.P(x + w + o, y + h + o + 8), Tint(0, 0, 4, .07f * a), (6 + o) * g.s);
    }
    Rect(x + 3, y + 3, x + w - 3, y + h - 3, Tint(8, 8, 17, .94f * a));
    g.dl->AddRectFilledMultiColor(g.P(x + 3, y + 3), g.P(x + w - 3, y + 78), Tint(44, 38, 78, .32f * a), Tint(44, 38, 78, .32f * a),
                                  Tint(44, 38, 78, 0), Tint(44, 38, 78, 0));
    Img("ETERNAL_TITLE_VEIL", x - 20, y - 18, 380, 126, Tint(255, 255, 255, .32f * a));
    Img9("MENU_In_bg_17", x, y, w, h, Tint(255, 255, 255, a), 60, .62f);
}

void TrainingUI::DrawHeader(float a) {
    TextMid(bold_, 30, kWX + 36, kHeadCY, Alpha(C_TEXT, a), "训练场");
    Hair(kWX + 24, kHeadLineY, kWW - 48, Tint(200, 190, 235, .3f * a));
    const float target = TabX(page_);
    const float tx = tabFrom_ + (target - tabFrom_) * Ease(tabT_ / .18f);
    if (tabT_ >= .18f) tabFrom_ = target;
    {   // the game's tab glow, sitting on the line under the tab
        const float ww = kTabW + 24, k = ww / 408;
        Img("MENU_In_Cursor_00", tx - 12, kHeadLineY - 138 * k, ww, 166 * k, Tint(255, 255, 255, .85f * a));
    }
    for (int p = 0; p < kPages; ++p) {
        const float cx = TabX(p) + kTabW * .5f;
        const float near_ = std::max(Clamp01(1 - std::abs(tx - TabX(p)) / kTabW), hoverTab_ == p ? .55f : 0.f);
        TextMid(bold_, 23, cx, kHeadCY, Col(Mix({138, 134, 126}, {244, 238, 222}, near_), a), kPageName[p], .5f);
    }
    const char* kl = pad_ ? padname::Key("LT", sony_) : "Z";
    const char* kr = pad_ ? padname::Key("RT", sony_) : "C";
    KeyCap(bold_, kl, kTabX0 - 6 - KeyW(bold_, kl), kHeadCY, .6f * a);
    KeyCap(bold_, kr, TabX(kPages) + 6, kHeadCY, .6f * a);
}

void TrainingUI::DrawList(float a) {
    const int kind = ListKind();
    Rect(kSplitX, kHeadLineY + 18, kSplitX + 1, kWY + kWH - 24, Tint(200, 190, 235, .14f * a));
    // 搜索
    {
        const float x = kLX, y = kSearchY, w = SearchW(), h = kSearchH, cy = y + h * .5f;
        const std::string& q = query_[kind];
        Rect(x, y, x + w, y + h, Tint(4, 4, 12, (typing_ ? .75f : .5f) * a));
        Hair(x, y + h - 1, w, typing_ ? Alpha(C_GOLD, .9f * a) : Tint(200, 190, 230, (hoverSearch_ ? .5f : .26f) * a));
        const ImU32 ic = Alpha(typing_ || hoverSearch_ ? C_TEXT : C_DIM, a);
        Ring(x + 18, cy - 2, 6.5f, ic, 1.7f);
        Line(x + 23, cy + 3, x + 28, cy + 8, ic, 1.9f);
        const float tx = x + 38;
        const std::string shown = typing_ ? nametext::Shown(q) : q;
        float tw = 0;
        if (shown.empty()) TextMid(body_, 19, tx, cy, Alpha(C_DIM, (typing_ ? .5f : .75f) * a), "搜索");
        else { const std::string s = Clip(body_, 19, shown.c_str(), w - 38 - kSearchClear); TextMid(body_, 19, tx, cy, Alpha(C_TEXT, a), s.c_str()); tw = TextW(body_, 19, s.c_str()); }
        if (typing_) CaretAt(tx + tw + 1, cy - 10, 20);
        if (typing_ && std::fmod(time_, 1.f) < .55f) Line(tx + tw + 1, cy - 10, tx + tw + 1, cy + 10, Tint(255, 250, 244, a), 1.4f);
        if (!q.empty()) Cross(x + w - kSearchClear * .5f, cy, 4.5f, Alpha(Hit(mouse_, x + w - kSearchClear, y, kSearchClear, h) ? C_TEXT : C_DIM, a), 1.4f);
    }
    // 排序: 默认 / 最新
    if (Sortable()) {
        const float w = SortW(), x = kLX + kLW - w, y = kSearchY, h = kSearchH, cy = y + h * .5f;
        const bool on = newest_[kind], hov = hoverSort_ && !typing_;
        ButtonPlate(x, y, w, h, hov || on, hov, false, a);
        SortGlyph(x + 12 + kSortGlyph * .5f, cy, kSortGlyph, hov || on, a);
        const float tx = x + 12 + kSortGlyph + 4;
        TextMid(bold_, 19, tx, cy, Alpha(hov ? C_TEXT : on ? Col(kGold, 1) : C_DIM, a), kSortName[on]);
        KeyCap(bold_, padname::Key("X", sony_ && pad_), x + w - 14 - KeyW(bold_, padname::Key("X", sony_ && pad_)), cy, (hov ? 1.f : .7f) * a);
    }
    // the tabs
    for (int c = 0; c < ChipCount(); ++c) {
        const float x = ChipX(c), w = ChipW(c);
        const bool on = filter_[kind] == c, hov = hoverChip_ == c;
        if (on) {
            Rect(x, kChipCY - kChipH * .5f, x + w, kChipCY + kChipH * .5f, Tint(120, 110, 190, .16f * a));
            Img("MENU_In_Line_00", x + 4, kChipCY + kChipH * .5f - 2, w - 8, 2, Tint(236, 210, 150, .85f * a));
        } else if (hov) Rect(x, kChipCY - kChipH * .5f, x + w, kChipCY + kChipH * .5f, Tint(120, 132, 200, .08f * a));
        float tx = x + 9;
        if (kind == LEnemies && c > 0) { Diamond(tx + 4, kChipCY, 4, Col(kKindRgb[c - 1], (on ? 1.f : .7f) * a)); tx += 14; }
        TextMid(body_, 19, tx, kChipCY, Alpha(on || hov ? C_TEXT : C_DIM, a), ChipName(c));
    }
    // the second row: ◀ 武器's class / 潜在能力's 角色 / 加护 ▶; 词条: back to the weapon
    if (HasSub()) {
        const float cy = kSubCY;
        if (subFocus_ && keys_) Cursor(kLX - 4, cy - 19, (pick_ >= 0 ? 140.f : kSubW) + 8, 38, a);
        else if (hoverSub_) Rect(kLX, cy - 16, kLX + (pick_ >= 0 ? 140.f : kSubW), cy + 16, Tint(120, 132, 200, .08f * a));
        if (pick_ >= 0) {
            Arrow(kLX + 12, cy, 7, false, Alpha(hoverSub_ ? C_TEXT : C_GOLD, a));
            TextMid(bold_, 20, kLX + 28, cy, Alpha(hoverSub_ ? C_TEXT : C_GOLD, a), kSlotName[pick_]);
        } else {
            Arrow(kLX + 14, cy, 7, false, Alpha(hoverSubArrow_ < 0 ? C_TEXT : C_GOLD, .9f * a));
            Arrow(kLX + kSubW - 14, cy, 7, true, Alpha(hoverSubArrow_ > 0 ? C_TEXT : C_GOLD, .9f * a));
            const std::string nm = Clip(bold_, 20, SubName(sub_[kind]), kSubW - 60);
            TextMid(bold_, 20, kLX + kSubW * .5f, cy, sub_[kind] ? Col(kGold, a) : Alpha(C_TEXT, a), nm.c_str(), .5f);
        }
    }
    char num[32];
    sprintf_s(num, "%d", int(rows_.size()));
    TextMid(body_, 18, kLX + kLW - 4, HasSub() ? kSubCY : kChipCY, Alpha(C_DIM, .8f * a), num, 1);
    // the rows
    if (rows_.empty()) TextMid(body_, 20, kLX + kLW * .5f, ListY() + 50, Alpha(C_DIM, a), "没有结果", .5f);
    const int s0 = scroll_[kind];
    for (int i = 0; i < RowsShown() && s0 + i < int(rows_.size()); ++i) {
        const int r = s0 + i, item = rows_[size_t(r)];
        const float y = ListY() + i * kRowH, cy = y + kRowH * .5f;
        const bool cur = (keys_ || typing_) && zone_ == 0 && !subFocus_ && r == row_[kind];
        const bool hov = hoverRow_ == r && !keys_;
        const bool picked = pick_ == kArtPick ? art_ == item : pick_ >= 0 ? affix_[pick_] == item : sel_[page_] == item;
        if (i > 0) Rect(kLX + 10, y, kLX + kLW - 10, y + 1, Tint(190, 180, 230, .07f * a));
        if (picked) {
            ImgFadeH("MENU_In_bg_31", kLX, y + 2, kLW, kRowH - 4, Tint(255, 255, 255, .55f * a), 90);
            Rect(kLX, y + 8, kLX + 3, y + kRowH - 8, Col(kGold, .95f * a));
        } else if (hov) Rect(kLX, y + 2, kLX + kLW, y + kRowH - 2, Tint(120, 132, 200, .09f * a));
        if (cur) Cursor(kLX - 4, y, kLW + 8, kRowH, a);
        const char* right = nullptr;
        std::string rbuf;
        ImU32 rcol = Alpha(C_DIM, .85f * a);
        Rgb mark = kPlain;
        bool marked = false;
        switch (kind) {
        case LWeapons: right = tc::kClassName[tc::kWeapons[item].cls]; break;
        case LAbilities: if (const int n = LineHeld(item)) { rbuf = TrainingStackLabel(pack_training::abilities[pack_training::order[pack_training::lines[item].at]].goods, n); rcol = Col(kGold, a); } break;
        case LEnemies: { const auto e = training::Enemy(item); mark = kKindRgb[e.kind]; marked = true; if (filter_[LEnemies] == 0) { right = kKindName[e.kind]; rcol = Col(kKindRgb[e.kind], .75f * a); } break; }
        case LAffixes: for (int sl = 0; sl < 3; ++sl) if (affix_[sl] == item) { rbuf = kSlotName[sl]; rcol = sl == pick_ ? Col(kGold, a) : Alpha(C_DIM, .7f * a); } break;
        case LArts: if (filter_[LArts] == 0) { right = tc::kArtCat[tc::kArts[item].cat]; } break;
        default: break;
        }
        if (newest_[kind] && rbuf.empty()) {   // 最新: the day it came (none for the game's own and the oldest)
            const uint32_t d = AddedDay(kind, item);
            if (d > 1 && d != 0xFFFFFFFFu) { char b[16]; sprintf_s(b, "%02u-%02u", d / 100 % 100, d % 100); rbuf = b; rcol = Alpha(C_DIM, .85f * a); }
        }
        if (!rbuf.empty()) right = rbuf.c_str();
        float nx = kLX + 18;
        if (marked) { Diamond(nx + 4, cy, 4, Col(mark, .9f * a)); nx += 16; }
        const float rw = right ? TextW(body_, 18, right) + 14 : 0;
        const char* raw = RowName(kind, item);
        if (kind == LAbilities && filter_[LAbilities] == 2 && sub_[LAbilities] > 0 && !strncmp(raw, "\xE3\x80\x90", 3))   // one 角色 shown: no 【角色】 on each row
            if (const char* e = strstr(raw, "\xE3\x80\x91")) raw = e + 3;
        const std::string name = Clip(body_, 20, raw, kLX + kLW - 14 - rw - nx);
        const bool usedElse = kind == LAffixes && !picked && !rbuf.empty();
        TextMid(body_, 20, nx, cy, usedElse ? Alpha(C_DIM, a) : picked ? Col(kGold, a) : Alpha(cur || hov ? C_TEXT : Col(kPlain, 1), a), name.c_str());
        if (right) TextMid(body_, 18, kLX + kLW - 12, cy, rcol, right, 1);
    }
    if (int(rows_.size()) > RowsShown()) {
        const float x = kLX + kLW + 6, y0 = ListY() + 4, h = RowsShown() * kRowH - 8;
        Rect(x, y0, x + 2, y0 + h, Tint(60, 56, 80, .6f * a));
        const float f0 = float(s0) / rows_.size(), f1 = float(s0 + RowsShown()) / rows_.size();
        Rect(x, y0 + h * f0, x + 2, y0 + h * std::min(1.f, f1), Alpha(C_GOLD, .8f * a));
    }
}

void TrainingUI::DrawWeapon(float a) {
    const auto& w = tc::kWeapons[sel_[Weapons]];
    const bool kp = keys_ && zone_ == 1 && pick_ < 0;
    const std::string n = Clip(bold_, 28, w.name, kRW - 140);
    TextMid(bold_, 28, kRX + 16, kNameCY, Alpha(C_TEXT, a), n.c_str());
    TextMid(body_, 18, kRX + kRW - 12, kNameCY + 2, Alpha(C_DIM, a), tc::kClassName[w.cls], 1);
    Hair(kRX, kRLineY - 18, kRW, Tint(200, 190, 230, .26f * a));
    // 质变
    const auto can = AffinitiesOf(sel_[Weapons]);
    const int at = int(std::find(can.begin(), can.end(), affinity_) - can.begin());
    OptRow(bold_, body_, OptY(0), "质变", tc::kAffinities[affinity_].name, Col(kGold, a), at > 0, at + 1 < int(can.size()),
           kp && prow_ == 0, hoverP_ == 0 && !keys_, mouse_, a);
    // 战技
    {
        const float x = kRX, y = kArtY, cy = y + kArtH * .5f;
        const bool hov = hoverP_ == 1 && !keys_, editing = pick_ == kArtPick, focus = kp && prow_ == 1;
        Rect(x, y, x + kRW, y + kArtH, Tint(14, 14, 30, (editing ? .7f : .42f) * a));
        if (hov) Rect(x, y, x + kRW, y + kArtH, Tint(120, 132, 200, .08f * a));
        if (editing) { LitFrame(x, y, kRW, kArtH, Col(Mix(kGold, {255, 255, 255}, .3f), .85f * a)); Halo(x, y, kRW, kArtH, kLitEdge, a, 10, 5); }
        if (focus) Cursor(x - 4, y - 2, kRW + 8, kArtH + 4, a);
        TextMid(body_, 19, x + 16, cy, Alpha(editing ? C_GOLD : C_DIM, a), "战技");
        if (art_ >= 0) {
            Diamond(kValL - 10, cy - 10, 4, Col(kGold, .95f * a));
            const std::string nm = Clip(body_, 20, tc::kArts[art_].name, kRW - 96 - 44);
            TextMid(body_, 20, kValL, cy - 10, Alpha(C_TEXT, a), nm.c_str());
            const std::string d = Clip(body_, 16, tc::kArts[art_].info, kRW - 96 - 44);
            TextMid(body_, 16, kValL, cy + 12, Alpha(C_DIM, .9f * a), d.c_str());
            if (hov || focus) Cross(x + kRW - 22, cy, 5, Alpha(Hit(mouse_, kRX + kRW - 44, y, 44, kArtH) ? C_TEXT : C_DIM, a), 1.6f);
        } else TextMid(body_, 20, kValL, cy, Alpha(C_DIM, (editing ? .9f : .55f) * a), "默认");
    }
    // 词条
    for (int s = 0; s < 3; ++s) {
        const float x = kRX, y = SlotY(s), cy = y + kSlotH * .5f;
        const bool hov = hoverP_ == 2 + s && !keys_, editing = pick_ == s, focus = kp && prow_ == 2 + s;
        Rect(x, y, x + kRW, y + kSlotH, Tint(14, 14, 30, (editing ? .7f : .42f) * a));
        if (hov) Rect(x, y, x + kRW, y + kSlotH, Tint(120, 132, 200, .08f * a));
        if (editing) { LitFrame(x, y, kRW, kSlotH, Col(Mix(kGold, {255, 255, 255}, .3f), .85f * a)); Halo(x, y, kRW, kSlotH, kLitEdge, a, 10, 5); }
        if (focus) Cursor(x - 4, y - 2, kRW + 8, kSlotH + 4, a);
        TextMid(body_, 19, x + 16, cy, Alpha(editing ? C_GOLD : C_DIM, a), kSlotName[s]);
        const int f = affix_[s];
        if (f >= 0) {
            Diamond(kValL - 10, cy - 11, 4, Col(kViolet, .95f * a));
            const std::string nm = Clip(body_, 20, tc::kAffixes[f].name, kRW - 96 - 44);
            TextMid(body_, 20, kValL, cy - 11, Alpha(C_TEXT, a), nm.c_str());
            const std::string d = Clip(body_, 16, tc::kAffixes[f].info, kRW - 96 - 44);
            TextMid(body_, 16, kValL, cy + 13, Alpha(C_DIM, .9f * a), d.c_str());
            if (hov || focus) Cross(x + kRW - 22, cy, 5, Alpha(Hit(mouse_, kRX + kRW - 44, y, 44, kSlotH) ? C_TEXT : C_DIM, a), 1.6f);
        } else TextMid(body_, 20, kValL, cy, Alpha(C_DIM, (editing ? .9f : .5f) * a), "空");
    }
    const bool on = kp && prow_ == 5;
    Button(bold_, BtnX(), kBtnY, kBtnW, kBtnH, "生成", pad_ ? nullptr : "F", hoverP_ == 5 && !keys_, on, pick_ >= 0 ? .45f * a : a, pop_);
}

void TrainingUI::DrawTalisman(float a) {
    const auto& t = tc::kTalismans[sel_[Talismans]];
    const bool kp = keys_ && zone_ == 1;
    const std::string n = Clip(bold_, 28, t.name, kRW - 32);
    TextMid(bold_, 28, kRX + 16, kNameCY, Alpha(C_TEXT, a), n.c_str());
    Hair(kRX, kRLineY - 18, kRW, Tint(200, 190, 230, .26f * a));
    Text(body_, 20, kRX + 16, kOptY, Alpha(Col(kPlain, 1), a), t.info, 0, kRW - 32);
    Button(bold_, BtnX(), kBtnY, kBtnW, kBtnH, "获得", pad_ ? nullptr : "F", hoverP_ == 0 && !keys_, kp && prow_ == 0, a, pop_);
}

void TrainingUI::DrawAbility(float a) {
    const auto& ab = pack_training::abilities[AbilityAt()];
    const bool kp = keys_ && zone_ == 1;
    const float gx = kRX + kRW - 8 - kGetW;
    const int have = HeldCount(ab.goods);
    const std::string c = TrainingStackLabel(ab.goods, have);
    const float nw = gx - kRX - 36 - (have ? TextW(bold_, 20, c.c_str()) + 10 : 0);
    if (TextW(bold_, 24, ab.name) <= nw) {
        TextMid(bold_, 24, kRX + 16, kNameCY, Alpha(C_TEXT, a), ab.name);
        if (have) TextMid(bold_, 20, kRX + 26 + TextW(bold_, 24, ab.name), kNameCY + 1, Col(kGold, a), c.c_str());
    } else {   // a long one (the 角色's): two even lines, smaller
        auto lines = Wrap(bold_, 20, ab.name, std::min(nw, TextW(bold_, 20, ab.name) * .5f + 24));
        if (lines.size() > 2) lines = Wrap(bold_, 20, ab.name, nw);
        if (lines.size() > 2) { lines[1] = Clip(bold_, 20, (lines[1] + lines[2]).c_str(), nw); lines.resize(2); }
        for (size_t i = 0; i < lines.size(); ++i)
            TextMid(bold_, 20, kRX + 16, kNameCY + (lines.size() > 1 ? (i ? 13.f : -13.f) : 0.f), Alpha(C_TEXT, a), lines[i].c_str());
        if (have) TextMid(bold_, 18, kRX + 26 + TextW(bold_, 20, lines.back().c_str()), kNameCY + (lines.size() > 1 ? 14.f : 1.f), Col(kGold, a), c.c_str());
    }
    Button(bold_, gx, kGetY, kGetW, kGetH, "获得", pad_ ? nullptr : "F", hoverP_ == 0 && !keys_, kp && prow_ == 0, a, pop_);
    Hair(kRX, kRLineY - 18, kRW, Tint(200, 190, 230, .26f * a));
    // 等级: a series' +N, a stat's steps
    if (Levels() > 1) {
        const auto& l = pack_training::lines[sel_[Abilities]];
        const int at = int(std::find(pack_training::order.data() + l.at, pack_training::order.data() + l.at + l.n, AbilityAt()) - pack_training::order.data()) - l.at;
        OptRow(bold_, body_, kLvlY, "等级", pack_training::levels[l.at + at], Col(kGold, a), at > 0, at + 1 < l.n, kp && prow_ == 1, hoverP_ == 1 && !keys_, mouse_, a);
    }
    {   // what it does: 3 lines, or more, closer together (20 px is the smallest that is drawn: wrapped at that size)
        constexpr float px = 20;
        const bool omen = ab.goods == 8975300u;
        const char* info = omen ? nri::Pick(kMorgottInfo) : ab.goods == kBloodOath ? nri::Pick(kBloodInfo[std::clamp(have,1,5)-1])
            : ab.goods == kEcho ? nri::Pick(kEchoInfo[have > 1])
            : ab.goods == kMaster ? nri::Pick(kMasterInfo[std::clamp(have, 1, 4) - 1]) : ab.info;
        auto lines = Wrap(body_, px, info, kRW - 32);
        const float lh = lines.size() > 3 ? 24.f : 28.f;
        const size_t cap = Levels() > 1 ? 4u : 6u;
        if (lines.size() > cap) lines.resize(cap);
        const float y0 = Levels() > 1 ? kDescLvlY : kDescY;
        for (size_t i = 0; i < lines.size(); ++i)
            TextMid(body_, px, kRX + 16, y0 + lh * (i + .5f), Alpha(Col(kPlain, 1), .92f * a), lines[i].c_str());
    }
    // 已获得
    int total = 0;
    for (const auto& h : held) total += h.count;
    TextMid(bold_, 20, kRX + 16, kHeldHeadCY, Alpha(C_TEXT, .9f * a), "已获得");
    TextMid(body_, 18, kRX + 24 + TextW(bold_, 20, "已获得"), kHeldHeadCY + 1, Alpha(C_DIM, a), std::to_string(total).c_str());
    const float cw = ActionW(bold_, "全部清除", nullptr);
    Action(bold_, kRX + kRW - 8 - cw, kHeldHeadCY - 19, 38, "全部清除", nullptr, hoverP_ == 2 && !keys_, kp && prow_ == 2, a, held.empty());
    if (kp && prow_ == 2) Cursor(kRX + kRW - 12 - cw, kHeldHeadCY - 21, cw + 8, 42, a);
    if (held.empty()) TextMid(body_, 19, kRX + kRW * .5f, kHeldY + 40, Alpha(C_DIM, .8f * a), "无", .5f);
    for (int i = 0; i < kHeldVisible && heldScroll_ + i < int(held.size()); ++i) {
        const int k = heldScroll_ + i;
        const auto& h = held[size_t(k)];
        const char* hn = "";
        for (const auto& e : pack_training::abilities) if (e.goods == h.goods) { hn = e.name; break; }
        const float x = kRX, y = kHeldY + i * kHeldRowH, cy = y + kHeldRowH * .5f;
        const bool hov = hoverHeld_ == k && !keys_, focus = kp && prow_ == 3 + k;
        if (i > 0) Rect(x + 10, y, x + kRW - 10, y + 1, Tint(190, 180, 230, .07f * a));
        if (hov) Rect(x, y + 2, x + kRW, y + kHeldRowH - 2, Tint(120, 132, 200, .09f * a));
        if (focus) Cursor(x - 4, y, kRW + 8, kHeldRowH, a);
        const std::string s = Clip(body_, 19, hn, kRW - 120);
        TextMid(body_, 19, x + 16, cy, Alpha(Col(kPlain, 1), a), s.c_str());
        if (h.count > 1 || h.goods == kMaster || h.goods == kEcho) TextMid(body_, 18, x + kRW - 50, cy, Col(kGold, .9f * a), TrainingStackLabel(h.goods, h.count).c_str(), 1);
        if (hov || focus) Cross(x + kRW - 20, cy, 5, Alpha(hov ? C_TEXT : C_DIM, a), 1.6f);
    }
    if (int(held.size()) > kHeldVisible) {
        const float x = kRX + kRW + 6, y0 = kHeldY + 4, hh = kHeldVisible * kHeldRowH - 8;
        Rect(x, y0, x + 2, y0 + hh, Tint(60, 56, 80, .6f * a));
        const float f0 = float(heldScroll_) / held.size(), f1 = float(heldScroll_ + kHeldVisible) / held.size();
        Rect(x, y0 + hh * f0, x + 2, y0 + hh * std::min(1.f, f1), Alpha(C_GOLD, .8f * a));
    }
}

void TrainingUI::DrawEnemy(float a) {
    const auto e = training::Enemy(sel_[Enemies]);
    const bool kp = keys_ && zone_ == 1;
    const float kw = TextW(body_, 18, kKindName[e.kind]);
    const std::string n = Clip(bold_, 28, e.name, kRW - 60 - kw);
    TextMid(bold_, 28, kRX + 16, kNameCY, Alpha(C_TEXT, a), n.c_str());
    Diamond(kRX + kRW - 20 - kw, kNameCY + 2, 4, Col(kKindRgb[e.kind], a));
    TextMid(body_, 18, kRX + kRW - 12, kNameCY + 2, Col(kKindRgb[e.kind], .85f * a), kKindName[e.kind], 1);
    Hair(kRX, kRLineY - 18, kRW, Tint(200, 190, 230, .26f * a));
    OptRow(bold_, body_, OptY(0), "数量", std::to_string(count_).c_str(), Col(kGold, a), count_ > 1, count_ < kMaxCount,
           kp && prow_ == 0, hoverP_ == 0 && !keys_, mouse_, a);
    OptRow(bold_, body_, OptY(1), "深夜", kLevelName[level_], level_ ? Col(kGold, a) : Alpha(C_TEXT, a), level_ > 0, level_ < 5,
           kp && prow_ == 1, hoverP_ == 1 && !keys_, mouse_, a);
    {   // 场上: the ones summoned and still up
        const float y = kFieldY, cy = y + kOptH * .5f;
        TextMid(body_, 20, kRX + 16, cy, Alpha(C_TEXT, .82f * a), "场上");
        TextMid(bold_, 22, (kValL + kValR) * .5f, cy, onField > 0 ? Col(kGold, a) : Alpha(C_DIM, a), std::to_string(onField).c_str(), .5f);
        const float cw = ActionW(bold_, "清除", nullptr);
        Action(bold_, kRX + kRW - 8 - cw, cy - 19, 38, "清除", nullptr, hoverP_ == 3 && !keys_, kp && prow_ == 3, a, onField <= 0);
        if (kp && prow_ == 3) Cursor(kRX + kRW - 12 - cw, cy - 21, cw + 8, 42, a);
    }
    Button(bold_, BtnX(), kBtnY, kBtnW, kBtnH, "召唤", pad_ ? nullptr : "F", hoverP_ == 2 && !keys_, kp && prow_ == 2, a, pop_);
}

void TrainingUI::DrawToast(float a) {
    if (toast_.empty() || toastT_ > 1.6f) return;
    const float in = Ease(toastT_ / .15f), out = 1 - Clamp01((toastT_ - 1.2f) / .4f), k = in * out * a;
    const float cx = kRX + kRW * .5f, w = std::max(200.f, TextW(bold_, 20, toast_.c_str()) + 100);
    FogFlow(cx - w * .5f + 20, kToastCY - 16, w - 40, 32, 14, {150, 138, 226}, .45f * k, .34f * k, gClock, 16, .6f, 1.7f);
    TextMid(bold_, 20, cx, kToastCY, toast_ == "失败" ? Alpha(C_COST, k) : Col(kGold, k), toast_.c_str(), .5f);
}

void TrainingUI::DrawFooter(float a) {
    const char* btn = page_ == Weapons ? "生成" : page_ == Enemies ? "召唤" : "获得";
    std::string t;
    if (typing_) t = "↑ ↓ 选择　Enter 决定　Esc 结束输入";
    else if (pick_ >= 0) t = pad_ ? "方向键 选择　A 决定　LB / RB 分类　Y 清除　B 取消" : "Enter 决定　[ ] 分类　Del 清除　Q 取消";
    else if (pad_) t = zone_ == 1 ? std::string("方向键 选择　A 决定　LT / RT 切换　B 返回列表")
                                  : std::string("方向键 选择　A 决定　LB / RB 分类　LT / RT 切换　B 返回");
    else if (zone_ == 1 && keys_) t = std::string("↑ ↓ 选择　← → 调整　Enter 决定　F ") + btn + "　Q 返回列表";
    else t = std::string("Enter 选择　[ ] 分类　F ") + btn + "　Z / C 切换　Q 返回";
    const std::string line = padname::Line(t, sony_ && pad_);
    TextMid(body_, 19, 960, kFootCY, Alpha(C_TEXT, .72f * a), line.c_str(), .5f);
}
