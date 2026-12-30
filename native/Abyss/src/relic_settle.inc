// 远征结算

// MVP in the middle, raised, in gold - then 获得的遗物, where each card takes 卖出 / 喜爱 and the sale happens on 确定.
// 评分 is the launcher's MVP score (each part's share of the team, weighted; 4 off a 倒地;
// a part someone staying never reported is left out): a player's score against an even split grades S A B C D. Solo there
// is nothing to split: the outcome and the 倒地 grade it. 六维: each axis against the team's best on it.
namespace {
constexpr float kTmW = 440, kTmH = 520, kTmGap = 40, kTmY = 336, kTmRaise = 26;   // below the points banner
constexpr float kTmBtnY = 900, kTmBtnW = 230, kTmBtnH = 60;
constexpr float kMvpSlam = .26f;   // the MVP's card: from big to its place
constexpr int kAxes = 6;
const char* const kAxisName[kAxes] = {"输出", "削韧", "异常", "救人", "仇恨", "生存"};
const char* const kRateLetter[5] = {"S", "A", "B", "C", "D"};
constexpr Rgb kRateRgb[5] = {{250, 214, 130}, {196, 150, 255}, {120, 172, 246}, {214, 208, 194}, {150, 146, 136}};
std::string Big(double v) {   // 1284512 -> "1,284,512"
    char b[32]; sprintf_s(b, "%.0f", std::max(0.0, v));
    std::string s = b, out;
    for (size_t i = 0; i < s.size(); ++i) { if (i && (s.size() - i) % 3 == 0) out += ','; out += s[i]; }
    return out;
}
// a settle card's place: the slot's left edge, its top (the MVP's raised)
float TeamX(int slot, int n) { return 960 - (n * kTmW + (n - 1) * kTmGap) * .5f + slot * (kTmW + kTmGap); }
// the drawing scaled by z about (px, py) while it lives (a card slamming down)
struct Zoom {
    float s0; ImVec2 o0;
    Zoom(float z, float px, float py) : s0(g.s), o0(g.off) {
        const ImVec2 p = g.P(px, py);
        g.s = s0 * z; g.off = {p.x - px * g.s, p.y - py * g.s};
    }
    ~Zoom() { g.s = s0; g.off = o0; }
};
float Hash01(int k) { uint32_t x = uint32_t(k) * 2654435761u; x ^= x >> 15; x *= 2246822519u; x ^= x >> 13; return float(x & 0xFFFF) / 65535.f; }
// Optional sprites from abyss_settle.pak.
// Use the procedural shapes when the sprites are missing.
bool HasFx(const char* n) { return g.sp && g.sp->Get(n); }
const Rgb kWarmWhite{255, 244, 222};
// a spark: the four-point glint, turned a little each
void Twinkle(float x, float y, float r, Rgb c, float a, float ang = 0) {
    if (a <= 0) return;
    if (HasFx("SET_SPARK")) ImgRot("SET_SPARK", x, y, r * 8.5f, r * 8.5f, ang, Col(Mix(c, {255, 255, 255}, .45f), std::min(1.f, a)));
    else Spark(x, y, r, c, a);
}
// a shockwave r across its middle
void Shock(float cx, float cy, float r, float a, float ang = 0, Rgb c = kWarmWhite) {
    if (a <= 0 || r <= 0) return;
    if (HasFx("SET_RING")) ImgRot("SET_RING", cx, cy, r * 2.35f, r * 2.35f, ang, Col(c, std::min(1.f, a)));
    else Ring(cx, cy, r, Col(kCoreGold, .8f * a), 1 + 3 * a);
}
// a flare d across
void Flare(float cx, float cy, float d, float a, float ang = 0, Rgb c = kWarmWhite) {
    if (a <= 0 || d <= 0) return;
    if (HasFx("SET_FLARE")) ImgRot("SET_FLARE", cx, cy, d, d, ang, Col(c, std::min(1.f, a)));
    else Glow(cx, cy, d * .3f, d * .3f, kCoreGold, .6f * a);
}
// a comet's tail w long, its head at (hx, hy), going the way ang points
void Trail(float hx, float hy, float w, float h, float ang, float a, Rgb c = kWarmWhite) {
    if (a <= 0 || !HasFx("SET_TRAIL")) return;
    constexpr float kHead = .19f;   // the head sits this far right of the sprite's middle (of its width)
    ImgRot("SET_TRAIL", hx - std::cos(ang) * w * kHead, hy - std::sin(ang) * w * kHead, w, h, ang, Col(c, std::min(1.f, a)));
}
// n motes rising through a box, swaying (each fades in low and out high)
void Motes(float x0, float y0, float x1, float y1, int n, float t, Rgb c, float a, int seed) {
    if (a <= 0) return;
    for (int k = 0; k < n; ++k) {
        const float h1 = Hash01(seed + k * 3), h2 = Hash01(seed + k * 3 + 1), h3 = Hash01(seed + k * 3 + 2);
        const float span = y1 - y0, y = y1 - std::fmod(t * (34 + 56 * h2) + h3 * span, span);
        const float x = x0 + h1 * (x1 - x0) + std::sin(t * (.6f + h2) + k) * 14;
        const float life = (y1 - y) / span;
        Twinkle(x, y, 1.3f + 1.9f * h3, c, a * Clamp01(life * 4) * Clamp01((1 - life) * 3), t * (.4f + h1) + k);
    }
}
// a slanted band of light across a box (p 0..1: where it is), clipped to it
void Shine(float x, float y, float w, float h, float p, Rgb c, float a) {
    if (p <= 0 || p >= 1 || a <= 0) return;
    g.dl->PushClipRect(g.P(x, y), g.P(x + w, y + h), true);
    const float bw = 80, slant = h * .4f, mx = x - bw - slant + (w + 2 * bw + slant) * p;
    auto quad = [&](float xa, float xb, float aa, float ab) {
        const ImVec2 uv = g.dl->_Data->TexUvWhitePixel;
        g.dl->PrimReserve(6, 4);
        const unsigned i = g.dl->_VtxCurrentIdx;
        g.dl->PrimWriteVtx(g.P(xa + slant, y), uv, Col(c, aa)); g.dl->PrimWriteVtx(g.P(xb + slant, y), uv, Col(c, ab));
        g.dl->PrimWriteVtx(g.P(xb, y + h), uv, Col(c, ab)); g.dl->PrimWriteVtx(g.P(xa, y + h), uv, Col(c, aa));
        g.dl->PrimWriteIdx(ImDrawIdx(i)); g.dl->PrimWriteIdx(ImDrawIdx(i + 1)); g.dl->PrimWriteIdx(ImDrawIdx(i + 2));
        g.dl->PrimWriteIdx(ImDrawIdx(i)); g.dl->PrimWriteIdx(ImDrawIdx(i + 2)); g.dl->PrimWriteIdx(ImDrawIdx(i + 3));
    };
    quad(mx - bw, mx, 0, a); quad(mx, mx + bw, a, 0);
    g.dl->PopClipRect();
}
// what a player stood out in: 伤害, then the two parts they hold the most of (share of the team's); solo: what it did and
// the 倒地. cnt: how far the numbers have counted up
struct StandRow { const char* label; std::string v; float share; };
std::vector<StandRow> StandOut(const RelicUI::SettleRun& run, int i, float cnt) {
    const RelicUI::SettleMate& p = run.mates[i];
    const bool solo = run.mates.size() == 1;
    double tot[5]{};
    for (const auto& q : run.mates) {
        tot[0] += std::max(0.0, q.damage); tot[1] += std::max(0.0, q.poise); tot[2] += std::max(0, q.procs);
        tot[3] += std::max(0, q.rescues); tot[4] += std::max(0.0, q.aggroMs);
    }
    auto share = [&](double v, double all) { return all > 0 && v > 0 ? float(v / all) : 0.f; };
    std::vector<StandRow> rows{{"伤害", Big(p.damage * cnt), share(p.damage, tot[0])}};
    struct Cand { const char* label; std::string v; float share; bool ok; };
    char b[48];
    sprintf_s(b, "%d 秒", int(std::max(0.0, p.aggroMs) * cnt / 1000));
    const Cand c[] = {{"削韧", Big(p.poise * cnt), share(p.poise, tot[1]), p.poise >= 0},
                      {"异常触发", std::to_string(int(std::max(0, p.procs) * cnt)), share(p.procs, tot[2]), p.procs >= 0},
                      {"救人", std::to_string(int(std::max(0, p.rescues) * cnt)), share(p.rescues, tot[3]), p.rescues >= 0},
                      {"仇恨", b, share(p.aggroMs, tot[4]), p.aggroMs >= 0}};
    if (solo) {
        //   what is zero says nothing; 倒地 0 does
        if (p.poise > 0) rows.push_back({c[0].label, c[0].v, 0});
        if (p.procs > 0) rows.push_back({c[1].label, c[1].v, 0});
        if (p.kills > 0) rows.push_back({"击杀", std::to_string(int(p.kills * cnt)), 0});
        if (p.downs >= 0) rows.push_back({"倒地", std::to_string(p.downs), 0});
        return rows;
    }
    int pick[2] = {-1, -1};
    for (int k = 0; k < int(std::size(c)); ++k) {
        if (!c[k].ok) continue;
        if (pick[0] < 0 || c[k].share > c[pick[0]].share) { pick[1] = pick[0]; pick[0] = k; }
        else if (pick[1] < 0 || c[k].share > c[pick[1]].share) pick[1] = k;
    }
    for (int k : pick) if (k >= 0) rows.push_back({c[k].label, c[k].v, c[k].share});
    return rows;
}
//  赞: a thumb up, s tall, centred on (cx, cy): the cuff, the fist, the thumb, the folded fingers' lines
void Thumb(float cx, float cy, float s, ImU32 c, ImU32 line) {
    auto box = [&](float x0, float y0, float x1, float y1, float r) {
        g.dl->AddRectFilled(g.P(cx + x0 * s, cy + y0 * s), g.P(cx + x1 * s, cy + y1 * s), c, r * s * g.s);
    };
    box(-.50f, -.02f, -.31f, .46f, .04f);
    box(-.25f, -.07f, .40f, .46f, .11f);
    const ImVec2 q[4] = {g.P(cx - .25f * s, cy - .01f * s), g.P(cx - .13f * s, cy - .42f * s), g.P(cx + .09f * s, cy - .42f * s),
                         g.P(cx + .08f * s, cy - .01f * s)};
    g.dl->AddConvexPolyFilled(q, 4, c);
    g.dl->AddCircleFilled(g.P(cx - .02f * s, cy - .41f * s), .11f * s * g.s, c, 16);
    for (int k = 1; k <= 3; ++k) Line(cx + .12f * s, cy + (-.07f + .13f * k) * s, cx + .40f * s, cy + (-.07f + .13f * k) * s, line, std::max(1.f, .05f * s));
}
constexpr float kKudosR = 25;   // 赞's ring on a card
// sparks thrown out from (cx, cy) q seconds ago, falling
void Burst(float cx, float cy, float q, int n, Rgb c, float a, int seed) {
    if (q < 0 || q > 1.1f || a <= 0) return;
    for (int k = 0; k < n; ++k) {
        const float ang = Hash01(seed + k) * 6.2831853f, sp = 260 + 520 * Hash01(seed + k + 50);
        const float x = cx + std::cos(ang) * sp * q, y = cy + std::sin(ang) * sp * q + 380 * q * q;
        Twinkle(x, y, 1.6f + 1.6f * Hash01(seed + k + 90), c, a * Clamp01(1 - q / 1.1f), ang + q * 3);
    }
}
}

namespace {
// the screen's rim darkened, the middle left clear; rings of an ellipse past the
// corners so they get the most
void Vignette(float a) {
    if (a <= 0) return;
    constexpr int n = 64, kRings = 4;
    static const float kR[kRings] = {.46f, .7f, .92f, 1.5f}, kA[kRings] = {0, .3f, .6f, .85f};
    ImDrawList* dl = g.dl;
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    dl->PrimReserve(n * 6 * (kRings - 1), n * kRings);
    const unsigned base = dl->_VtxCurrentIdx;
    for (int r = 0; r < kRings; ++r)
        for (int i = 0; i < n; ++i) {
            const float ang = i * 6.2831853f / n;
            dl->PrimWriteVtx(g.P(kW * .5f + std::cos(ang) * kW * .5f * kR[r] * 1.08f, kH * .5f + std::sin(ang) * kH * .5f * kR[r] * 1.18f), uv,
                             Tint(0, 0, 0, kA[r] * a));
        }
    for (int r = 0; r + 1 < kRings; ++r)
        for (int i = 0; i < n; ++i) {
            const unsigned j = (i + 1) % n, a0 = base + r * n + i, a1 = base + r * n + j, b0 = a0 + n, b1 = a1 + n;
            dl->PrimWriteIdx(ImDrawIdx(a0)); dl->PrimWriteIdx(ImDrawIdx(b0)); dl->PrimWriteIdx(ImDrawIdx(b1));
            dl->PrimWriteIdx(ImDrawIdx(a0)); dl->PrimWriteIdx(ImDrawIdx(b1)); dl->PrimWriteIdx(ImDrawIdx(a1));
        }
}
}

bool RelicUI::TeamMvp(uint64_t& id) const {
    id = 0;
    if (rate_.size() < 2 || rate_.size() != run_.mates.size()) return false;
    for (size_t i = 0; i < rate_.size(); ++i) if (rate_[i].mvp) { id = run_.mates[i].steamId; return id != 0; }
    return true;
}
void RelicUI::RateRun() {
    const auto& m = run_.mates;
    const int n = int(m.size());
    rate_.assign(n, MateRate{});
    order_.clear();
    if (!n) return;
    using Get = double (*)(const SettleMate&);
    struct Part { float w; Get v; };
    static const Part kParts[] = {
        {45, [](const SettleMate& p) { return p.damage; }}, {20, [](const SettleMate& p) { return p.poise; }},
        {20, [](const SettleMate& p) { return double(p.rescues); }}, {10, [](const SettleMate& p) { return double(p.procs); }},
        {5, [](const SettleMate& p) { return p.taken; }}, {5, [](const SettleMate& p) { return p.aggroMs; }},
        {5, [](const SettleMate& p) { return double(p.kills); }}};
    constexpr size_t kN = std::size(kParts);
    int stay = 0;
    for (const auto& p : m) stay += !p.left;
    double total[kN]{};
    bool use[kN]{};
    float wsum = 0;
    for (size_t k = 0; k < kN; ++k) {
        bool all = true;
        for (const auto& p : m) { const double v = kParts[k].v(p); if (v >= 0) total[k] += v; else if (!p.left) all = false; }
        use[k] = all && total[k] > 0;
        if (use[k]) wsum += kParts[k].w;
    }
    if (wsum <= 0) wsum = 1;
    bool pen = stay > 0;
    for (const auto& p : m) if (!p.left && p.downs < 0) pen = false;
    for (int i = 0; i < n; ++i) {
        float s = 0;
        for (size_t k = 0; k < kN; ++k) {
            const double v = kParts[k].v(m[i]);
            if (use[k] && v >= 0) s += float(v / total[k]) * kParts[k].w * 100 / wsum;
        }
        if (pen && m[i].downs > 0) s -= 4.f * float(m[i].downs);
        rate_[i].score = s;
    }
    // 六维: against the team's best on each axis; 生存: the fewest 倒地 full
    auto axis = [](const SettleMate& p, int a) -> double {
        switch (a) { case 0: return p.damage; case 1: return p.poise; case 2: return p.procs; case 3: return p.rescues; case 4: return p.aggroMs; }
        return -1;
    };
    for (int a = 0; a < kAxes - 1; ++a) {
        double best = 0;
        for (const auto& p : m) best = std::max(best, axis(p, a));
        for (int i = 0; i < n; ++i) { const double v = axis(m[i], a); rate_[i].axis[a] = best > 0 && v > 0 ? float(v / best) : 0.f; }
    }
    int most = 0;
    for (const auto& p : m) most = std::max(most, p.downs);
    for (int i = 0; i < n; ++i) rate_[i].axis[5] = m[i].downs < 0 ? 0.f : float(most - m[i].downs + 1) / float(most + 1);
    // 评分
    for (int i = 0; i < n; ++i) {
        MateRate& r = rate_[i];
        if (m[i].left) { r.grade = -1; continue; }
        if (stay <= 1) { const int d = m[i].downs; r.grade = !run_.won ? 3 : d == 0 ? 0 : d < 0 || d <= 2 ? 1 : 2; continue; }
        const float q = r.score / (100.f / float(stay));
        r.grade = q >= 1.25f ? 0 : q >= .9f ? 1 : q >= .7f ? 2 : q >= .5f ? 3 : 4;
    }
    // MVP: two who hit something, two who stayed, the first strictly ahead
    std::vector<int> by(n);
    for (int i = 0; i < n; ++i) by[i] = i;
    std::stable_sort(by.begin(), by.end(), [&](int x, int y) {
        if (m[x].left != m[y].left) return !m[x].left;
        return rate_[x].score > rate_[y].score;
    });
    int hit = 0;
    for (const auto& p : m) hit += p.damage > 0;
    if (hit >= 2 && stay >= 2 && rate_[by[0]].score > rate_[by[1]].score) rate_[by[0]].mvp = true;
    if (mvpOver_) {   // the host's pick stands, here too (numbers here can differ a little from the host's)
        for (auto& r : rate_) r.mvp = false;
        for (int k = 0; k < n; ++k)
            if (mvpSteam_ && m[k].steamId == mvpSteam_ && !m[k].left) {
                rate_[k].mvp = true;
                by.erase(std::find(by.begin(), by.end(), k));
                by.insert(by.begin(), k);
                break;
            }
    }
    for (int i = 0; i < n; ++i) rate_[by[i]].rank = i;
    order_ = n == 3 ? std::vector<int>{by[1], by[0], by[2]} : by;   // three: the best in the middle
}

// when card i comes in (the lowest first, the MVP last after a beat) / when all of them stand
float RelicUI::TeamEnter(int i) const {
    const int n = int(rate_.size());
    return .25f + .32f * float(n - 1 - rate_[i].rank) + (rate_[i].mvp ? .45f : 0.f);
}
float RelicUI::TeamAllIn() const {
    float t = 0;
    for (int i = 0; i < int(rate_.size()); ++i) t = std::max(t, TeamEnter(i));
    return t + 1.f;
}

void RelicUI::DrawTeamCard(int i, int slot, float a, float t) {
    const SettleMate& p = run_.mates[i];
    const MateRate& r = rate_[i];
    const int n = int(run_.mates.size());
    const bool solo = n == 1, mvp = r.mvp;
    const float since = t - TeamEnter(i);
    // the others rise and settle; the MVP slams down from big (kMvpSlam), the page shakes (DrawSettleTeam)
    const float ca = Clamp01(since / (mvp ? .12f : .32f)) * a;
    if (ca <= 0) return;
    const float x0 = TeamX(slot, n), y0 = kTmY - (mvp ? kTmRaise : 0) + (mvp ? 0.f : (1 - Ease(Clamp01(since / .4f))) * 46), cx = x0 + kTmW * .5f;
    const Rgb gc = r.grade >= 0 ? kRateRgb[r.grade] : Rgb{150, 146, 136};
    const float dim = p.left ? .55f : 1.f;
    if (mvp) {   // behind it: slow turning rays, a shaft of light, motes going up
        const float flick = .85f + .15f * std::sin(time_ * 2.1f), on = Clamp01((since - kMvpSlam) / .5f);
        ImgRot("FX_BURST", cx, y0 + kTmH * .45f, 1500, 1500, time_ * .06f, Col(kCoreGold, .22f * on * a));
        Img("FX_PILLAR", cx - 190, y0 - 200, 380, kTmH + 360, Col(kCoreGold, .42f * flick * on * a));
        Glow(cx, y0 + kTmH * .45f, kTmW * .95f, kTmH * .8f, kCoreGold, .2f * on * a);
        Motes(x0 - 60, y0 - 160, x0 + kTmW + 60, y0 + kTmH + 40, 34, time_, kCoreGold, .9f * on * a, 11);
    }
    const float z = mvp ? 1 + 1.1f * (1 - Ease(Clamp01(since / kMvpSlam))) : 1 + .06f * (1 - Ease(Clamp01(since / .4f)));
    Zoom zm(z, cx, y0 + kTmH * .5f);
    Panel(x0, y0, kTmW, kTmH, ca, .96f);
    if (mvp) {
        const float pulse = .55f + .25f * std::sin(time_ * 2.4f);
        const ImU32 g0 = Col(kCoreGold, .16f * ca), g1 = Col(kCoreGold, 0);   // a gold wash down from the top
        g.dl->AddRectFilledMultiColor(g.P(x0 + 8, y0 + 8), g.P(x0 + kTmW - 8, y0 + kTmH * .5f), g0, g0, g1, g1);
        Bezel(x0 + 6, y0 + 6, kTmW - 12, kTmH - 12, Col(kCoreGold, .9f * ca));
        Halo(x0, y0, kTmW, kTmH, kCoreGold, pulse * ca, 18, 9);
    }
    // who
    DrawHero(p.hero, x0 + 66, y0 + 68, 78, Tint(255, 255, 255, dim * ca));
    const float kw = solo ? 0.f : 2 * kKudosR + 10;   //  赞 at the top right
    const std::string name = Clip(bold_, 30, p.name.c_str(), kTmW - 120 - 30 - kw);
    TextMid(bold_, 30, x0 + 118, y0 + 50, Alpha(p.local ? C_GOLD : C_TEXT, dim * ca), name.c_str());
    {
        std::string sub;
        for (const auto& s : p.titles) { if (!sub.empty()) sub += "　"; sub += s; }
        if (p.left) sub = "离队";
        const bool titled = !p.titles.empty() && !p.left;
        TextMid(body_, 21, x0 + 118, y0 + 88, titled ? Col(kCoreGold, .95f * ca) : Alpha(C_DIM, ca),
                Clip(body_, 21, (sub.empty() ? kHeroName[std::clamp(p.hero, 0, kHeroCount - 1)] : sub.c_str()), kTmW - 150 - kw).c_str());
    }
    if (!solo) DrawKudos(i, slot, ca, since);
    Hair(x0 + 30, y0 + 126, kTmW - 60, Tint(200, 190, 235, .3f * ca));
    // 评分: the letter lands with a flash
    const float gx = solo ? cx : x0 + 112, gy = y0 + (solo ? 206 : 232);
    const float gs = Clamp01((since - .45f) / .22f);
    if (r.grade >= 0 && gs > 0) {
        const float pop = 1 + .9f * (1 - Ease(gs));
        if (mvp || r.grade == 0) ImgRot("FX_GLYPHS", gx, gy, 150, 150, time_ * .35f + i, Col(gc, .3f * ca));
        Glow(gx, gy, 90, 80, gc, .32f * gs * ca);
        const float fl = Clamp01(1 - (since - .45f) / .5f);
        if (fl > 0 && fl < 1) ImgRot("FX_BURST", gx, gy, 220 + 160 * (1 - fl), 220 + 160 * (1 - fl), i * 1.7f, Col(Mix(gc, {255, 255, 255}, .5f), fl * ca));
        TextMid(uitext::Display(bold_), 96 * pop, gx, gy, Col(Mix(gc, {255, 255, 255}, .15f), gs * ca), kRateLetter[r.grade], .5f);
    } else if (r.grade < 0) TextMid(uitext::Display(bold_), 60, gx, gy, Alpha(C_DIM, ca), "—", .5f);
    if (!solo && r.grade >= 0) {
        char b[32]; sprintf_s(b, "贡献 %d%%", int(std::lround(std::max(0.f, r.score))));
        TextMid(body_, 20, gx, y0 + 324,Alpha(C_DIM, Clamp01((since - .5f) / .3f) * ca), b, .5f);
    }
    // 六维 (with a team only): grows out of its middle
    if (!solo) {
        const float rx = x0 + 314, ry = y0 + 236, R = 76, grow = Ease(Clamp01((since - .15f) / .55f));
        ImVec2 pt[kAxes], rim[kAxes];
        for (int k = 0; k < kAxes; ++k) {
            const float ang = -1.5707963f + k * 6.2831853f / kAxes, c = std::cos(ang), s = std::sin(ang);
            rim[k] = {rx + c * R, ry + s * R};
            const float v = std::clamp(r.axis[k], .06f, 1.f) * grow;
            pt[k] = {rx + c * R * v, ry + s * R * v};
            const float lx = rx + c * (R + 20), ly = ry + s * (R + 16);
            TextMid(body_, 17, lx, ly, Alpha(C_DIM, ca), kAxisName[k], c > .3f ? 0.f : c < -.3f ? 1.f : .5f);
        }
        for (int ring = 1; ring <= 3; ++ring)
            for (int k = 0; k < kAxes; ++k) {
                const ImVec2 a0 = rim[k], a1 = rim[(k + 1) % kAxes];
                const float f = ring / 3.f;
                Line(rx + (a0.x - rx) * f, ry + (a0.y - ry) * f, rx + (a1.x - rx) * f, ry + (a1.y - ry) * f, Tint(200, 190, 235, (ring == 3 ? .3f : .14f) * ca), 1);
            }
        for (int k = 0; k < kAxes; ++k) Line(rx, ry, rim[k].x, rim[k].y, Tint(200, 190, 235, .12f * ca), 1);
        for (int k = 0; k < kAxes; ++k) g.dl->AddTriangleFilled(g.P(rx, ry), g.P(pt[k].x, pt[k].y), g.P(pt[(k + 1) % kAxes].x, pt[(k + 1) % kAxes].y), Col(gc, .3f * dim * ca));
        for (int k = 0; k < kAxes; ++k) Line(pt[k].x, pt[k].y, pt[(k + 1) % kAxes].x, pt[(k + 1) % kAxes].y, Col(gc, .9f * dim * ca), 2);
        for (int k = 0; k < kAxes; ++k) Disc(pt[k].x, pt[k].y, 3, Col(Mix(gc, {255, 255, 255}, .4f), dim * ca));
    }
    // three numbers: 伤害, then the two this player stood out in (their share of the team's)
    const float cnt = Ease(Clamp01((since - .15f) / .7f));
    const std::vector<StandRow> rows = StandOut(run_, i, cnt);
    const float ra = Clamp01((since - .25f) / .35f) * ca;
    for (int k = 0; k < int(rows.size()); ++k) {
        const float y = y0 + (solo ? 298 : 382) + k * 42;
        if (k) Hair(x0 + 34, y - 21, kTmW - 68, Tint(200, 190, 235, .1f * ra));
        TextMid(body_, 20, x0 + 40, y, Alpha(C_DIM, ra), rows[k].label);
        TextMid(bold_, 23, x0 + kTmW - (solo ? 40 : 100), y, Alpha(C_TEXT, dim * ra), rows[k].v.c_str(), 1);
        if (!solo) {
            char b[16]; sprintf_s(b, "%d%%", int(std::lround(rows[k].share * 100)));
            TextMid(body_, 19, x0 + kTmW - 38, y, Alpha(C_DIM, ra), b, 1);
        }
    }
    if (mvp) {   // a gleam crosses it now and then
        const float sw = std::fmod(std::max(0.f, since - .5f), 3.2f) / .9f;
        Shine(x0 + 8, y0 + 8, kTmW - 16, kTmH - 16, sw, {255, 236, 190}, .22f * ca);
    }
    if (mvp) {   // over it: MVP
        const float ma = Clamp01((since - .55f) / .3f) * ca, drop = (1 - Ease(Clamp01((since - .55f) / .35f))) * -18;
        const float my = y0 - 30 + drop;
        Glow(cx, my, 120, 34, kCoreGold, .35f * ma);
        Hair(cx - 190, my, 120, Col(kCoreGold, .55f * ma));
        Hair(cx + 70, my, 120, Col(kCoreGold, .55f * ma));
        Diamond(cx - 66, my, 4.5f, Col(kCoreGold, ma));
        Diamond(cx + 66, my, 4.5f, Col(kCoreGold, ma));
        TextMid(bold_, 40, cx, my, Col(Mix(kCoreGold, {255, 255, 255}, .2f), ma), "MVP", .5f);
    }
}

void RelicUI::DrawSettleTeam(float a) {
    const float k = Ease(settleK_) * a, t = settleT_;
    if (k <= 0 || order_.empty()) return;
    // the MVP's landing: a flash, a ring going out, sparks, the cards shaken
    int mvpSlot = -1;
    for (int s = 0; s < int(order_.size()); ++s) if (rate_[order_[s]].mvp) mvpSlot = s;
    const float land = mvpSlot >= 0 ? TeamEnter(order_[mvpSlot]) + kMvpSlam : 1e9f, q = t - land;
    if (q >= 0 && !landCue_) { landCue_ = true; Emit(AbyssUiCue::RankUp); }
    {
        const float sh = q >= 0 && q < .4f ? 14 * (1 - q / .4f) : 0.f;
        Nudge shake(sh * std::sin(t * 83), sh * .6f * std::cos(t * 71));
        for (int s = 0; s < int(order_.size()); ++s) if (s != mvpSlot) DrawTeamCard(order_[s], s, k, t);
        if (mvpSlot >= 0) DrawTeamCard(order_[mvpSlot], mvpSlot, k, t);   // the MVP on top
    }
    if (mvpSlot >= 0 && q >= 0 && q < 1.2f) {
        const float cx = TeamX(mvpSlot, int(order_.size())) + kTmW * .5f, cy = kTmY - kTmRaise + kTmH * .5f;
        if (q < .35f) Rect(0, 0, kW, kH, Col(Mix(kCoreGold, {255, 255, 255}, .5f), (HasFx("SET_FLARE") ? .06f : .32f) * (1 - q / .35f) * k));
        const float e = Ease(Clamp01(q / .7f)), e2 = Ease(Clamp01(q / .45f));
        Flare(cx, cy - 40, 220 + 240 * Ease(Clamp01(q / .1f)), .85f * Clamp01(1 - q / .4f) * k, .4f + q * .5f);
        if (HasFx("SET_RING")) {
            Shock(cx, cy, 160 + 820 * e, .75f * (1 - e) * k, .2f);
            Shock(cx, cy, 90 + 420 * e2, .55f * (1 - e2) * k, 2.1f, kCoreGold);
        } else {
            Ring(cx, cy, 160 + 900 * e, Col(kCoreGold, .75f * (1 - e) * k), 2 + 8 * (1 - e));
            Ring(cx, cy, 120 + 560 * e, Col(Rgb{255, 244, 220}, .5f * (1 - e) * k), 1 + 4 * (1 - e));
        }
        Burst(cx, cy - 40, q, 44, kCoreGold, k, 31);
    }
    DrawKudosFx(k);
    const float ba = Clamp01((t - TeamAllIn() + .4f) / .3f) * k;
    if (ba <= 0) return;
    const bool more = !settle_.empty() || relicWait_;
    const float bx = 960 + 10, dx = 960 - 10 - kTmBtnW;
    const bool keys = kudosFocus_ < 0;
    Button(bold_, dx, kTmBtnY, kTmBtnW, kTmBtnH, "伤害统计", mouse_, ba, C_GOLD, keys && setFocus_ == 0, -1, padHints_ ? PadKey("R3") : KeyName(binds_[BindInfo]));
    //  继续 waits for Core's settlement (获得的遗物): dimmed, a mote running its rule
    Button(bold_, bx, kTmBtnY, kTmBtnW, kTmBtnH, more ? "继续" : "确定", relicWait_ ? ImVec2{-1e4f, -1e4f} : mouse_, ba, relicWait_ ? C_DIM : C_GOLD,
           keys && setFocus_ != 0 && !relicWait_);
    if (relicWait_) {
        const float p = std::fmod(time_ * .7f, 1.f), x = bx + 30 + (kTmBtnW - 60) * Ease(p);
        Glow(x, kTmBtnY + kTmBtnH - 8, 26, 5, kCoreGold, .5f * std::sin(p * 3.1415926f) * ba);
    }
}

//  赞: whose, how many came, what this player may still give
int RelicUI::LocalMate() const {
    for (int i = 0; i < int(run_.mates.size()); ++i) if (run_.mates[i].local) return i;
    return -1;
}
int RelicUI::KudosGot(int i) const {
    const uint64_t id = run_.mates[i].steamId;
    int n = 0;
    for (const auto& k : kudos_) n += id && k.to == id && k.t >= .7f;
    return n;
}
bool RelicUI::KudosGave(int from, int to) const {
    const uint64_t a = run_.mates[from].steamId, b = run_.mates[to].steamId;
    for (const auto& k : kudos_) if (k.from == a && k.to == b) return true;
    return false;
}
bool RelicUI::KudosOk(int i) const {
    const int me = LocalMate();
    return KudosLive() && me >= 0 && i != me && run_.mates.size() > 1 && !run_.mates[i].left && run_.mates[i].steamId && run_.mates[me].steamId &&
           !KudosGave(me, i);
}
void RelicUI::KudosIn(uint64_t from, uint64_t to) {
    if (!from || !to || from == to) return;
    for (const auto& k : kudos_) if (k.from == from && k.to == to) return;
    kudos_.push_back({from, to, 0});
}
void RelicUI::KudosGive(int i) {
    if (!KudosOk(i)) return;
    //  gold only once the meter took it. A refusal (no expedition, back at the hub) holds for the whole run: no rings after it.
    if (!onKudos_(run_.mates[i].steamId)) { kudosOff_ = true; kudosFocus_ = -1; Emit(AbyssUiCue::Cancel); return; }
    KudosIn(run_.mates[LocalMate()].steamId, run_.mates[i].steamId);
    Emit(AbyssUiCue::Confirm);
}
void RelicUI::DebugKudosGive() {
    for (int s = 0; s < int(order_.size()); ++s) if (KudosOk(order_[s])) { KudosGive(order_[s]); return; }
}
ImVec2 RelicUI::KudosAt(int slot) const {
    const int i = order_[slot];
    return {TeamX(slot, int(order_.size())) + kTmW - 22 - kKudosR, kTmY - (rate_[i].mvp ? kTmRaise : 0) + 60};
}
// on card i (in its zoom): a teammate's ring to give one (gold once given), this player's own count; the count pops as one lands
void RelicUI::DrawKudos(int i, int slot, float a, float since) {
    const float ka = Clamp01((since - .3f) / .3f) * a;
    if (ka <= 0) return;
    const ImVec2 c = KudosAt(slot);
    const int got = KudosGot(i), me = LocalMate();
    const bool give = KudosLive() && i != me && !run_.mates[i].left && run_.mates[i].steamId && me >= 0 && run_.mates[me].steamId;
    const bool gave = give && KudosGave(me, i);
    float pop = 0;   // the last one landed here
    for (const auto& k : kudos_)
        if (k.to == run_.mates[i].steamId && k.t >= .7f && k.t < 1.f) pop = std::max(pop, 1 - (k.t - .7f) / .3f);
    if (!give && !got) return;
    const bool hov = give && !gave && settleOpen_ && setPage_ == 0 && (Hit(mouse_, c.x - kKudosR, c.y - kKudosR, 2 * kKudosR, 2 * kKudosR) ||
                                                                       (kudosFocus_ == slot));
    const float z = 1 + .35f * pop * pop;
    const bool lit = gave || !give;   // gold: given, or this player's own (what came in)
    if (HasFx("SET_KUDOS")) {   //  the gauntlet: silver to give, gold once given / on your own
        const float S = 58 * z;
        Glow(c.x, c.y + 2, 40, 36, {0, 0, 0}, .6f * ka);   // a dark well under it, so it reads on the card
        if (lit || hov) Glow(c.x, c.y, 50, 44, kCoreGold, (lit ? .2f + .06f * std::sin(time_ * 2.2f + slot) : .24f + .1f * std::sin(time_ * 6)) * ka);
        if (pop > 0) Flare(c.x, c.y, 220 * pop, .9f * pop * ka, pop * 1.4f);
        Img(lit ? "SET_KUDOS" : "SET_KUDOS_DIM", c.x - S * .5f, c.y - S * .5f, S, S, Tint(255, 255, 255, (lit || hov ? 1.f : .8f) * ka));
        if (hov && !lit) Img("SET_KUDOS", c.x - S * .5f, c.y - S * .5f, S, S, Tint(255, 255, 255, (.45f + .2f * std::sin(time_ * 6)) * ka));
        if (lit) {   // now and then a glint runs to the thumb's tip
            const float gl = std::fmod(time_ * .45f + slot * .37f, 1.f);
            if (gl < .18f) Twinkle(c.x - 3, c.y - S * .36f, 3.2f, kCoreGold, std::sin(gl / .18f * 3.1415926f) * ka, gl * 4);
        }
    } else if (give) {
        if (gave) { Glow(c.x, c.y, 46, 40, kCoreGold, .28f * ka); Disc(c.x, c.y, kKudosR * z, Col(kCoreGold, .2f * ka)); }
        else Disc(c.x, c.y, kKudosR * z, Tint(14, 10, 24, .85f * ka));
        if (hov) Glow(c.x, c.y, 52, 46, kCoreGold, (.3f + .12f * std::sin(time_ * 6)) * ka);
        Ring(c.x, c.y, kKudosR * z, gave || hov ? Col(kCoreGold, .95f * ka) : Tint(185, 160, 255, .55f * ka), gave || hov ? 1.8f : 1.2f);
        const ImU32 tc = gave ? Col(Mix(kCoreGold, {255, 255, 255}, .15f), ka) : hov ? Alpha(C_TEXT, ka) : Tint(200, 190, 235, .7f * ka);
        Thumb(c.x, c.y + 1, 28 * z, tc, gave ? Tint(90, 60, 20, .8f * ka) : Tint(14, 10, 24, .9f * ka));
    } else Thumb(c.x, c.y + 1, 26 * z, Col(kCoreGold, .9f * ka), Tint(90, 60, 20, .8f * ka));
    if (got) {   // the count at its foot: gold numerals on a dark seal with a gold rim
        const float bx = c.x + kKudosR * .82f, by = c.y + kKudosR * .86f, r = 12.5f * (1 + .45f * pop);
        Glow(bx, by, r * 2.2f, r * 2.2f, kCoreGold, (.25f + .4f * pop) * ka);
        Disc(bx, by, r, Tint(20, 14, 10, .95f * ka));
        g.dl->AddCircle(g.P(bx, by), r * g.s, Col(kCoreGold, .95f * ka), 32, 1.4f * g.s);
        TextMid(bold_, 17 * (1 + .45f * pop), bx, by, Col(Mix(kCoreGold, {255, 255, 255}, .25f), ka), std::to_string(got).c_str(), .5f);
    }
}
// one flies from the giver's card to the other's on an arc, then lands: a ring going out, sparks, +1 rising
void RelicUI::DrawKudosFx(float a) {
    if (a <= 0) return;
    auto slotOf = [&](uint64_t id) {
        for (int s = 0; s < int(order_.size()); ++s) if (id && run_.mates[order_[s]].steamId == id) return s;
        return -1;
    };
    int seed = 0;
    for (const auto& k : kudos_) {
        ++seed;
        if (k.t >= 1.6f) continue;
        const int fs = slotOf(k.from), ts = slotOf(k.to);
        if (ts < 0) continue;
        const ImVec2 b = KudosAt(ts);
        if (k.t < .7f) {
            if (fs < 0) continue;
            const ImVec2 f = KudosAt(fs);
            const float p = Ease(k.t / .7f), q = 1 - p;
            const float mx = (f.x + b.x) * .5f, my = std::min(f.y, b.y) - 150;
            const float x = q * q * f.x + 2 * q * p * mx + p * p * b.x, y = q * q * f.y + 2 * q * p * my + p * p * b.y;
            const float dx = 2 * q * (mx - f.x) + 2 * p * (b.x - mx), dy = 2 * q * (my - f.y) + 2 * p * (b.y - my);
            const float rise = Clamp01(k.t / .12f), sw = std::sin(p * 3.1415926f);
            if (HasFx("SET_TRAIL")) {   //  a comet: the tail along its path, a flare round it, the gauntlet riding it
                Trail(x, y, 150 + 170 * sw, 46 + 20 * sw, std::atan2(dy, dx), .95f * rise * a);
                Flare(x, y, 120 + 40 * sw, .55f * rise * a, k.t * 4);
                for (int s = 0; s < 3; ++s) {   // a few motes shed behind, drifting down
                    const float age = std::fmod(k.t * 9 + s * .33f, 1.f), back = (age + .15f) * .09f, pp = std::max(0.f, p - back), qq = 1 - pp;
                    Twinkle(qq * qq * f.x + 2 * qq * pp * mx + pp * pp * b.x + (Hash01(seed * 13 + s) - .5f) * 20,
                            qq * qq * f.y + 2 * qq * pp * my + pp * pp * b.y + 30 * age, 2.2f, kCoreGold, (1 - age) * .9f * a, age * 5 + s);
                }
                const float S = 50 + 16 * sw;
                Img("SET_KUDOS", x - S * .5f, y - S * .5f, S, S, Tint(255, 255, 255, rise * a));
            } else {
                for (int s = 1; s <= 6; ++s) {   // the trail
                    const float pp = std::max(0.f, p - s * .035f), qq = 1 - pp;
                    Spark(qq * qq * f.x + 2 * qq * pp * mx + pp * pp * b.x, qq * qq * f.y + 2 * qq * pp * my + pp * pp * b.y, 3.2f - s * .4f, kCoreGold, (1 - s / 7.f) * .8f * a);
                }
                Glow(x, y, 40, 36, kCoreGold, .45f * a);
                Thumb(x, y, 30 + 8 * sw, Col(Mix(kCoreGold, {255, 255, 255}, .2f), a), Tint(90, 60, 20, .8f * a));
            }
            continue;
        }
        // lands: a flash, the shockwave going out, sparks thrown, +1 rising
        const float q = k.t - .7f, e = Ease(Clamp01(q / .6f));
        Flare(b.x, b.y, 80 + 130 * Ease(Clamp01(q / .12f)), .9f * Clamp01(1 - q / .35f) * a, .3f + q);
        Shock(b.x, b.y, kKudosR + 95 * e, .95f * (1 - e) * a, seed * .7f);
        Shock(b.x, b.y, kKudosR * .6f + 50 * Ease(Clamp01(q / .4f)), .6f * Clamp01(1 - q / .4f) * a, seed * 1.3f);
        Burst(b.x, b.y, q * .8f, 18, kCoreGold, a, 400 + seed * 7);
        const float ra = Clamp01(1 - (q - .45f) / .45f) * Clamp01(q / .1f), ty = b.y - kKudosR - 20 - 36 * e;
        Glow(b.x, ty, 46, 22, kCoreGold, .35f * ra * a);
        TextMid(bold_, 30 * (1 + .3f * (1 - Ease(Clamp01(q / .2f)))), b.x, ty, Col(Mix(kCoreGold, {255, 255, 255}, .35f), ra * a), "+1", .5f);
    }
}

void RelicUI::InputSettleTeam(const UiInput& in, ImVec2 m) {
    if (in.up || in.down || in.left || in.right || in.confirm || in.back) padHints_ = in.padActive;   // the 伤害统计 key shown
    else if (in.mouseMoved || in.click || in.wheel) padHints_ = false;
    if (in.padActive) { padHints_ = true; padSony_ = in.padSony; }
    const float all = TeamAllIn();
    if (settleT_ < all - .4f) {   // still coming in: any key shows it all
        if (in.click || in.confirm || in.back || in.rclick) { settleT_ = all - .4f; Emit(AbyssUiCue::Navigate); }
        return;
    }
    const float bx = 960 + 10, dx = 960 - 10 - kTmBtnW;
    //  赞: a click on a teammate's ring; the keys go up to the rings (left / right along them), down to the buttons
    if (order_.size() > 1) {
        for (int s = 0; s < int(order_.size()); ++s) {
            const ImVec2 c = KudosAt(s);
            if (in.click && KudosOk(order_[s]) && Hit(m, c.x - kKudosR, c.y - kKudosR, 2 * kKudosR, 2 * kKudosR)) { KudosGive(order_[s]); return; }
        }
        //  only rings still to give take the keys; a pad's give drops back to 继续
        auto ok = [&](int s) { return KudosOk(order_[s]); };
        auto ringAt = [&](int from, int dir) {   // the next ring that way (dir 0: the nearest to the middle)
            if (dir) { for (int s = from + dir; s >= 0 && s < int(order_.size()); s += dir) if (ok(s)) return s; return -1; }
            int best = -1;
            for (int s = 0; s < int(order_.size()); ++s) if (ok(s) && (best < 0 || std::abs(2 * s + 1 - int(order_.size())) < std::abs(2 * best + 1 - int(order_.size())))) best = s;
            return best;
        };
        if (in.mouseMoved || (kudosFocus_ >= 0 && !ok(kudosFocus_))) kudosFocus_ = -1;
        else if (kudosFocus_ < 0 && in.up) { if ((kudosFocus_ = ringAt(0, 0)) >= 0) Emit(AbyssUiCue::Navigate); }
        else if (kudosFocus_ >= 0) {
            if (in.down || in.back || in.rclick) { kudosFocus_ = -1; Emit(AbyssUiCue::Navigate); return; }
            if (in.left || in.right) { const int s = ringAt(kudosFocus_, in.left ? -1 : 1); if (s >= 0) { kudosFocus_ = s; Emit(AbyssUiCue::Navigate); } return; }
            if (in.confirm) { KudosGive(order_[kudosFocus_]); kudosFocus_ = -1; setFocus_ = 1; return; }
        }
    }
    if (in.mouseMoved) { if (Hit(m, dx, kTmBtnY, kTmBtnW, kTmBtnH)) setFocus_ = 0; else if (Hit(m, bx, kTmBtnY, kTmBtnW, kTmBtnH)) setFocus_ = 1; }
    if (kudosFocus_ < 0 && in.left && setFocus_ != 0) { setFocus_ = 0; Emit(AbyssUiCue::Navigate); }
    if (kudosFocus_ < 0 && in.right && setFocus_ == 0) { setFocus_ = 1; Emit(AbyssUiCue::Navigate); }
    const bool meter = in.info || (in.click && Hit(m, dx, kTmBtnY, kTmBtnW, kTmBtnH)) || (in.confirm && kudosFocus_ < 0 && setFocus_ == 0);
    if (meter) { if (onMeter_) onMeter_(); Emit(AbyssUiCue::Confirm); return; }
    if (relicWait_) {   //  继续 waits for Core; B / Esc leaves (获得的遗物 then comes at the result screen, alone)
        if (in.back || in.rclick) { Emit(AbyssUiCue::Cancel); settleOpen_ = false; }
        return;
    }
    if (in.confirm || in.back || in.rclick || (in.click && Hit(m, bx, kTmBtnY, kTmBtnW, kTmBtnH))) {
        Emit(AbyssUiCue::Confirm);
        if (settle_.empty()) { settleOpen_ = false; return; }
        setPage_ = 1; setTurn_ = 0; settleT_ = 0; setFocus_ = -1; setCard_ = setLast_ = -1; setKeys_ = false; kudosFocus_ = -1;
    }
}

// 获得的遗物's marks: 卖出 (dimmed, the red tick, the chip under it) / 喜爱 (the star); sold on 确定
int RelicUI::SettleIdx(int j) const { return j >= 0 && j < int(settle_.size()) ? IndexOf(relics_, settle_[j].uid) : -1; }
void RelicUI::SettleMark(int j) {
    const int idx = SettleIdx(j);
    if (idx < 0 || j >= int(setSell_.size())) return;
    if (!setSell_[j] && !Sellable(idx)) { Toast("现正装备中，或是登记成“喜爱”的遗物无法卖出。", true); Emit(AbyssUiCue::LayerLimit); return; }
    setSell_[j] ^= 1;
    Emit(setSell_[j] ? AbyssUiCue::Navigate : AbyssUiCue::Cancel);
}
void RelicUI::SettleFav(int j, ImVec2 at) {
    int idx = SettleIdx(j);
    if (idx < 0) return;
    ToggleFav(idx, at);
    if ((idx = SettleIdx(j)) < 0) return;
    settle_[j].fav = relics_[idx].fav;
    if (settle_[j].fav && j < int(setSell_.size())) setSell_[j] = 0;
}
int RelicUI::SettleGain() const {
    int k = 0;
    for (int j = 0; j < int(setSell_.size()); ++j) if (setSell_[j] && !settle_[j].made) ++k;
    return k * SellPrice();
}
void RelicUI::SettleDone() {
    chosen_.assign(relics_.size(), 0);
    int k = 0;
    for (int j = 0; j < int(setSell_.size()); ++j) {
        const int idx = setSell_[j] ? SettleIdx(j) : -1;
        if (idx < 0 || !Sellable(idx)) continue;
        if (inRun_) sellLater_.push_back(relics_[idx].uid);   //  Core sells at the hub only: there (SellLater)
        else { chosen_[idx] = 1; ++k; }
    }
    if (k) SellChosen(false);
    setSell_.clear();
    settleOpen_ = false;
    Req(relic_api::OpSettleSeen, 0, 0, 0, nullptr, 0);
    Emit(AbyssUiCue::Confirm);
}
void RelicUI::SettleMarksInit() {
    setSell_.assign(settle_.size(), 0);
    for (int j = 0; j < int(settle_.size()); ++j) {
        const int idx = SettleIdx(j);
        setSell_[j] = idx >= 0 && !settle_[j].fav && AutoHit(settle_[j], 1) && Sellable(idx);
    }
}

// the two pages and the turn between them (战绩 slides out left, 获得的遗物 in from the right)
void RelicUI::DrawSettlePages(float a) {
    const float k = Ease(settleK_) * a;
    if (k <= 0) return;
    Rect(0, 0, kW, kH, Tint(2, 2, 8, .92f * k));
    if (setPage_ == 0) { DrawSettleTeam(a); return; }
    if (setTurn_ < 1 && !order_.empty()) {
        const float e = Ease(setTurn_);
        { Nudge nd(-90 * e, 0); const float keepT = settleT_; settleT_ = 99; DrawSettleTeam(a * (1 - e)); settleT_ = keepT; }
        Nudge nd(90 * (1 - e), 0);
        DrawSettle(a * e, false);
        return;
    }
    DrawSettle(a, false);
}

//  镜头叠字: over the camera on the MVP (WardrobePanel's settle shot,
// ~4 s): black bars close in, a gold streak runs across, MVP slams down with a flash, the name, the hero and titles and what
// stood out slide in; it all goes as the camera glides back. Solo: the 评分 letter where MVP stands.
namespace { constexpr float kIntroLen = 4.2f; }
void RelicUI::ShowMvpIntro(bool onLocal, uint64_t focusSteam) {
    if (onLocal && run_.mates.empty()) {   // Ctrl+8 outside a run, or no meter: you, no numbers
        SettleMate p; p.name = SteamName(0); p.hero = coreHero_; p.local = true; p.downs = 0;
        run_.mates.push_back(std::move(p)); run_.won = true;
    }
    RateRun(); introT_ = 0; introClock_ = -1; introLen_ = kIntroLen; introLocal_ = onLocal; introSteam_ = focusSteam; introOn_ = !order_.empty();
}
void RelicUI::FrameMvpIntro(float dt, ImDrawList* dl, ImVec2 screen) {
    if (!introOn_ || !sp_) return;
    if (introClock_ >= 0) { introT_ = introClock_; introClock_ = -1; } else introT_ += std::min(dt, .1f);
    if (introT_ >= introLen_) { introOn_ = false; return; }
    Begin(dl, sp_, screen);
    const float t = introT_;
    const float go = Clamp01((t - (introLen_ - .55f)) / .55f);
    const float in = Ease(Clamp01(t / .45f)), out = 1 - go * go * (3 - 2 * go), on = in * out;
    int who = -1;
    for (int i = 0; i < int(rate_.size()); ++i) if (rate_[i].mvp || (who < 0 && rate_[i].rank == 0)) who = i;
    if (introLocal_) for (int i = 0; i < int(rate_.size()); ++i) if (run_.mates[i].local) { who = i; break; }
    if (introSteam_) for (int i = 0; i < int(rate_.size()); ++i) if (run_.mates[i].steamId == introSteam_) { who = i; break; }
    if (who < 0) return;
    const SettleMate& p = run_.mates[who];
    const MateRate& r = rate_[who];
    const bool solo = !r.mvp;   // the letter and 评分 where MVP stands: alone, no MVP, or the camera on someone else
    // the bars, the words' corner darkened, motes over it all
    Vignette(on);
    const float bh = 118 * on;
    Rect(0, 0, kW, bh, Tint(0, 0, 0, .97f));
    Rect(0, kH - bh, kW, kH, Tint(0, 0, 0, .97f));
    Hair(0, bh, kW, Col(kCoreGold, .3f * on));
    Hair(0, kH - bh - 1, kW, Col(kCoreGold, .3f * on));
    Glow(420, 770, 860, 340, Rgb{0, 0, 0}, .62f * on);
    Motes(0, 200, kW, kH - 100, 60, t, kCoreGold, .75f * on, 77);
    // a streak runs across under where the word lands, leaving a rule
    constexpr float kX = 150, ry = 708;
    const float sp = Clamp01((t - .35f) / .55f);
    if (sp > 0 && sp < 1) {
        const float x = -300 + 2400 * Ease(sp);
        if (HasFx("SET_TRAIL")) {   //  a comet along the rule
            Trail(x, ry, 1100, 120, 0, .95f * out);
            Flare(x, ry, 260, .8f * out, sp * 6);
        } else {
            Glow(x, ry, 260, 18, kCoreGold, .9f * out);
            g.dl->AddRectFilledMultiColor(g.P(x - 900, ry - 1.5f), g.P(x, ry + 1.5f), Col(kCoreGold, 0), Col(kCoreGold, .9f * out), Col(kCoreGold, .9f * out), Col(kCoreGold, 0));
        }
    }
    const float rw = 640 * Ease(Clamp01((t - .45f) / .5f));
    if (rw > 0) Hair(kX, ry, rw, Col(kCoreGold, .6f * out));
    // MVP (solo: the letter) slams down
    const float ms = Clamp01((t - .7f) / .22f);
    if (ms > 0) {
        const float q = t - .7f;
        if (q < .3f) Rect(0, 0, kW, kH, Col(Rgb{255, 240, 210}, (HasFx("SET_FLARE") ? .08f : .24f) * (1 - q / .3f) * out));
        if (q > .15f) {   //  the slam: a flare and a shockwave from where it hits
            const float s = q - .15f;
            Flare(kX + 170, 640, 240 + 220 * Ease(Clamp01(s / .1f)), .85f * Clamp01(1 - s / .4f) * out, .6f);
            Shock(kX + 170, 640, 120 + 620 * Ease(Clamp01(s / .7f)), .6f * (1 - Ease(Clamp01(s / .7f))) * out, 1.1f);
        }
        const float fl = Clamp01(1 - (q - .2f) / .6f);
        if (q > .2f && fl > 0) ImgRot("FX_BURST", kX + 170, 625, 420 + 700 * (1 - fl), 420 + 700 * (1 - fl), .7f, Col(kCoreGold, .7f * fl * out));
        if (q > .2f) Burst(kX + 170, 625, q - .2f, 48, kCoreGold, out, 57);
        const int gr = std::clamp(r.grade, 0, 4);
        const Rgb wc = solo ? kRateRgb[gr] : kCoreGold;
        Glow(kX + 170, 628, 400, 130, wc, .38f * ms * out);
        Zoom zm(1 + 1.4f * (1 - Ease(ms)), kX + 170, 625);
        TextMid(uitext::Display(bold_), 150, kX, 625, Col(Mix(wc, {255, 255, 255}, .15f), ms * out), solo ? kRateLetter[gr] : "MVP");
        if (solo) TextMid(body_, 32, kX + TextW(uitext::Display(bold_), 150, kRateLetter[gr]) + 24, 648, Alpha(C_DIM, ms * out), "评分");
    }
    // the name, then the hero and titles, then what stood out
    const float na = Clamp01((t - 1.05f) / .35f) * out;
    if (na > 0) TextMid(bold_, 58, kX - 40 * (1 - Ease(na)), 774, Alpha(C_TEXT, na), Clip(bold_, 58, p.name.c_str(), 1000).c_str());
    const float ha = Clamp01((t - 1.3f) / .35f) * out;
    if (ha > 0) {
        const float x = kX - 30 * (1 - Ease(ha));
        DrawHero(p.hero, x + 22, 840, 46, Tint(255, 255, 255, ha));
        const char* hero = kHeroName[std::clamp(p.hero, 0, kHeroCount - 1)];
        TextMid(body_, 26, x + 58, 840, Alpha(C_TEXT, ha), hero);
        float tx = x + 58 + TextW(body_, 26, hero) + 26;
        for (const auto& s : p.titles) {
            Diamond(tx - 13, 840, 3.5f, Col(kCoreGold, .8f * ha));
            TextMid(body_, 26, tx, 840, Col(kCoreGold, ha), s.c_str());
            tx += TextW(body_, 26, s.c_str()) + 26;
        }
    }
    const float sa = Clamp01((t - 1.55f) / .35f) * out;
    if (sa > 0 && p.damage > 0) {
        const auto rows = StandOut(run_, who, Ease(Clamp01((t - 1.55f) / .8f)));
        float x = kX - 30 * (1 - Ease(sa));
        for (size_t k = 0; k < rows.size(); ++k) {
            TextMid(body_, 24, x, 900, Alpha(C_DIM, sa), rows[k].label);
            x += TextW(body_, 24, rows[k].label) + 12;
            const std::string& v = rows[k].v;
            TextMid(bold_, 28, x, 900, Alpha(C_TEXT, sa), v.c_str());
            x += TextW(bold_, 28, v.c_str()) + 44;
        }
    }
}
