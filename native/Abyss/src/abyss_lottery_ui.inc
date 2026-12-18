// 命运轮盘: the last-day merchant's 0-rune ticket opens this panel. 转动 asks Core for a paid spin
// (runes are taken by Core; the price rises by 33333 every spin of an expedition); Core decides the
// prize before the wheel moves, the wheel only lands on one of its segments. While it turns the
// player can 停下 (it brakes onto the prize from its current speed) or 跳过 (straight to the result).
// With 快速转动 ticked every spin is a token one: about one fast turn, no wind-up, the result at ~1.2 s.
// 轮盘券 (遗物商店): Core opens the panel with one free spin (转动 · 免费); a coupon's panel then only offers 离开.
// The panel owns mouse, keyboard and pad while open. Drawn in code apart from the native glyphs and rings.
// Spin timeline (s): 0 wind-up · .30 spin · 5.10 settle · 5.50 reveal (earlier after 停下 / 跳过).
namespace {
struct LotteryLook {
    const char* rarity;   // 白色 / 蓝色 / 紫色 / 金色 / "" (道具)
    const char* kind;     // 装备 / 能力 / 道具
    const char* icon;     // native menu glyph
    float fill;           // share of the sprite's width the glyph covers, so glyphs of one size look alike
    int r, g, b;          // rarity colour
    int tier;             // 0 白 · 1 蓝 · 2 紫 · 3 金 (道具 1): the size of the reveal
};
constexpr LotteryLook kLotteryLook[int(LotteryPrize::Count)] = {
    {"白色", "装备", "MENU_MenuIcon_40052", .87f, 214, 210, 200, 0},
    {"蓝色", "装备", "MENU_MenuIcon_40052", .87f, 84, 150, 246, 1},
    {"紫色", "装备", "MENU_MenuIcon_40052", .87f, 168, 104, 246, 2},
    {"金色", "装备", "MENU_MenuIcon_40052", .87f, 240, 186, 74, 3},
    {"蓝色", "能力", "MENU_MenuIcon_40103", .66f, 84, 150, 246, 1},
    {"紫色", "能力", "MENU_MenuIcon_40103", .66f, 168, 104, 246, 2},
    {"金色", "能力", "MENU_MenuIcon_40103", .66f, 240, 186, 74, 3},
    {"", "道具", "MENU_MenuIcon_40070", .62f, 96, 200, 140, 1},
};
// The odds Core rolls with (lottery_policy::Weights), shown in the panel.
constexpr int kLotteryOdds[int(LotteryPrize::Count)] = {20, 18, 10, 4, 15, 8, 3, 22};
// Twelve equal segments clockwise from the pointer; every prize owns at least one.
constexpr LotteryPrize kLotterySegments[12] = {
    LotteryPrize::GearWhite, LotteryPrize::Item, LotteryPrize::SkillBlue, LotteryPrize::GearBlue,
    LotteryPrize::Item, LotteryPrize::SkillPurple, LotteryPrize::GearPurple, LotteryPrize::Item,
    LotteryPrize::SkillGold, LotteryPrize::GearWhite, LotteryPrize::SkillBlue, LotteryPrize::GearGold};
constexpr int kLotterySegs = 12;
constexpr float kLotPi = 3.14159265f, kLotSeg = 2 * kLotPi / kLotterySegs;
constexpr float kLotCx = 960, kLotCy = 470, kLotR = 285, kLotHub = 96;
constexpr float kLotWind = .30f, kLotSpin = 4.8f, kLotSettle = .40f, kLotOpen = .35f;
constexpr float kLotQuickSpin = .8f, kLotPull = .14f;
constexpr float kLotAskTimeout = 3.f;
// the prompt bar under the wheel: 转动 / 停下 and 离开 / 跳过, as the game's own action prompts
constexpr float kLotBarY = 1000;
// 快速转动 row under the odds column; W covers box, label and key for the mouse
constexpr float kLotQuickX = 190, kLotQuickY = 744, kLotQuickW = 190;
enum LotStatus : uint32_t { kLotIdle = 0, kLotSpinning = 1, kLotNoRunes = 2, kLotFailed = 3, kLotRefunded = 4, kLotGranted = 5, kLotSpent = 6 };

ImU32 LotCol(const LotteryLook& k, float m, float a) {
    return Tint(int(std::min(255.f, k.r * m)), int(std::min(255.f, k.g * m)), int(std::min(255.f, k.b * m)), a);
}
// Scale that draws a sprite `px` virtual px wide.
float LotFit(const char* name, float px) { const Sprite& t = g.sp->Get(name); return t ? px / float(t.w) : 0.f; }
// The prize glyph `px` wide as seen, light on a soft shadow so it reads on its own colour.
void LotGlyph(const LotteryLook& k, float cx, float cy, float px, float a) {
    const float s = LotFit(k.icon, px / k.fill);
    ImgCentered(k.icon, cx + 2, cy + 3, s, Tint(0, 0, 0, .6f * a));
    ImgCentered(k.icon, cx, cy, s, Tint(std::min(255, 200 + k.r / 5), std::min(255, 200 + k.g / 5), std::min(255, 200 + k.b / 5), a));
}
// Annular sector with a radial gradient (inner -> outer), as convex quads with per-vertex colour.
void LotSector(float r0, float r1, float a0, float a1, ImU32 in, ImU32 out, int steps = 10) {
    ImDrawList* dl = g.dl;
    const ImVec2 uv = dl->_Data->TexUvWhitePixel;
    dl->PrimReserve(steps * 6, (steps + 1) * 2);
    const ImDrawIdx base = ImDrawIdx(dl->_VtxCurrentIdx);
    for (int i = 0; i <= steps; ++i) {
        const float t = a0 + (a1 - a0) * i / steps, c = cosf(t), s = sinf(t);
        dl->PrimWriteVtx(g.P(kLotCx + c * r0, kLotCy + s * r0), uv, in);
        dl->PrimWriteVtx(g.P(kLotCx + c * r1, kLotCy + s * r1), uv, out);
    }
    for (int i = 0; i < steps; ++i) {
        const ImDrawIdx v = ImDrawIdx(base + i * 2);
        dl->PrimWriteIdx(v); dl->PrimWriteIdx(ImDrawIdx(v + 1)); dl->PrimWriteIdx(ImDrawIdx(v + 3));
        dl->PrimWriteIdx(v); dl->PrimWriteIdx(ImDrawIdx(v + 3)); dl->PrimWriteIdx(ImDrawIdx(v + 2));
    }
}
void LotArc(float r, float a0, float a1, ImU32 col, float thick) {
    g.dl->PathClear();
    g.dl->PathArcTo(g.P(kLotCx, kLotCy), r * g.s, a0, a1, 24);
    g.dl->PathStroke(col, 0, thick * g.s);
}
// A comet running round the rim: a tapering arc ending in a bright head at angle `head`.
void LotComet(float r, float head, float len, const LotteryLook& k, float a, float thick) {
    const int n = 20;
    for (int j = 0; j < n; ++j) {
        const float u0 = j / float(n), u1 = (j + 1) / float(n);   // 0 = tail end, 1 = head
        g.dl->PathClear();
        g.dl->PathArcTo(g.P(kLotCx, kLotCy), r * g.s, head - len * (1 - u0), head - len * (1 - u1), 3);
        g.dl->PathStroke(LotCol(k, 1.1f + .4f * u1, a * u1 * u1), 0, thick * (.3f + .7f * u1) * g.s);
    }
    SoftDot(kLotCx + cosf(head) * r, kLotCy + sinf(head) * r, thick * 7, LotCol(k, 1.5f, a));
}
// Spin progress 0..1 and its slope; the overshoot and the creep back are handled by the caller.
float LotSpinCurve(float t) { t = Clamp01(t); const float u = 1 - t; return 1 - u * u * u * u; }   // quartic: long slow crawl
float LotSpinSlope(float t) { t = Clamp01(t); const float u = 1 - t; return 4 * u * u * u; }

}  // namespace

void AbyssUI::OpenLottery() {
    if (lotPanel_) return;
    lotPanel_ = true;
    lotPhase_ = LotPhase::Idle;
    lotOn_ = false;
    lotNote_.clear();
    lotNoteT_ = 0;
    lotClock_ = 0;
    lotHover_ = -1;
    lotSkipInput_ = true;   // the press that bought the ticket must not also spin
    Emit(AbyssUiCue::PanelOpen);
    LotSound(LotSfx::Open);
}

void AbyssUI::SetLotteryView(const LotteryPanelView& v) {
    const LotteryPanelView old = lotView_;
    lotView_ = v;
    if (lotPhase_ == LotPhase::Waiting && lotAsk_ && v.answered == lotAsk_) {
        if (v.status == kLotNoRunes) { lotPhase_ = lotOn_ ? LotPhase::Revealed : LotPhase::Idle; LotteryNote("卢恩不足", true); LotSound(LotSfx::Deny); }
        else if (v.status == kLotFailed) { lotPhase_ = lotOn_ ? LotPhase::Revealed : LotPhase::Idle; LotteryNote("没能转动，请再试一次", true); }
        else if (v.status == kLotSpent) { lotPhase_ = lotOn_ ? LotPhase::Revealed : LotPhase::Idle; LotSound(LotSfx::Deny); }
    }
    // the orb could not be made after the wheel stopped: Core gave the runes (or the coupon's spin) back
    if (v.status == kLotRefunded && old.status != kLotRefunded) LotteryNote(v.free ? "奖励没能生成，请再转一次" : "奖励没能生成，卢恩已退回", true);
}

void AbyssUI::LotteryNote(const char* text, bool bad) { lotNote_ = text; lotNoteBad_ = bad; lotNoteT_ = 3.2f; }

void AbyssUI::StartLottery(LotteryPrize prize, uint32_t seed) {
    if (int(prize) < 0 || prize >= LotteryPrize::Count) return;
    if (!lotPanel_) OpenLottery();
    lotPrize_ = prize;
    lotSeed_ = seed;
    // one of the prize's segments, picked by the seed so every replay of the same seed matches
    int owned[kLotterySegs], n = 0;
    for (int i = 0; i < kLotterySegs; ++i) if (kLotterySegments[i] == prize) owned[n++] = i;
    lotSeg_ = n ? owned[seed % unsigned(n)] : 0;
    // land inside the segment, away from its edges; a few rarer stops sit right next to the line
    const float inside = .22f + .56f * Hash01(seed * 7 + 3);
    const float target = -(lotSeg_ + inside) * kLotSeg;  // segment centre under the pointer (pointer at the top)
    lotWind_ = lotQuick_ ? 0.f : kLotWind;
    lotSpinT_ = lotQuick_ ? kLotQuickSpin : kLotSpin;
    lotPull_ = lotQuick_ ? 0.f : kLotPull;
    const float turns = lotQuick_ ? 1.f : 6 + float(seed % 2u);
    lotFrom_ = std::fmod(lotAngle_, 2 * kLotPi);
    float to = target - turns * 2 * kLotPi;  // the wheel turns anticlockwise (segments rise to the left)
    while (to > lotFrom_ - turns * 2 * kLotPi) to -= 2 * kLotPi;
    lotTo_ = to;
    lotOvershoot_ = (.10f + .14f * Hash01(seed * 13 + 5)) * kLotSeg;
    lotLife_ = 0;
    lotStopAt_ = lotWind_ + lotSpinT_;
    lotRevealAt_ = lotStopAt_ + kLotSettle;
    lotBraking_ = lotSkipped_ = false;
    lotOn_ = true;
    lotRevealed_ = false;
    lotKick_ = 0;
    lotLastTick_ = int(std::floor(-lotFrom_ / kLotSeg));
    lotTickClock_ = 0;
    lotPhase_ = LotPhase::Spinning;
    lotNoteT_ = 0;
}

// 停下: brake from the current speed onto the prize. The ease-out starts at exactly the wheel's
// speed, so it never speeds up; the landing turn is the nearest one at least a short brake away.
// If the natural spin would end sooner anyway, it is left to finish.
void AbyssUI::BrakeLottery() {
    const float L = lotLife_;
    if (lotBraking_ || lotSkipped_ || L < lotWind_ || L >= lotStopAt_) return;
    const float start = lotFrom_ + lotPull_, end = lotTo_ - lotOvershoot_;
    const float u = (L - lotWind_) / lotSpinT_;
    const float a0 = start + (end - start) * LotSpinCurve(u);
    const float v0 = (start - end) * LotSpinSlope(u) / lotSpinT_;   // rad/s, the wheel turns towards smaller angles
    if (v0 <= .05f) return;
    const float dmin = v0 * .8f / 3, rest = a0 - end;
    const float k = std::max(0.f, std::floor((rest - dmin) / (2 * kLotPi)));
    const float d = rest - k * 2 * kLotPi, T = 3 * d / v0;
    if (T >= lotStopAt_ - L) return;
    lotBraking_ = true;
    lotBrakeAt_ = L; lotBrakeFrom_ = a0; lotBrakeDist_ = d; lotBrakeTime_ = T;
    lotTo_ += k * 2 * kLotPi;
    lotStopAt_ = L + T;
    lotRevealAt_ = lotStopAt_ + kLotSettle;
}

void AbyssUI::SkipLottery() {
    if (lotRevealed_) return;
    lotSkipped_ = true;
    lotRevealAt_ = lotStopAt_ = lotLife_;
}

bool AbyssUI::FrameLottery(UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    dt = std::min(dt, .1f);
    lotPanelT_ = std::clamp(lotPanelT_ + (lotPanel_ ? dt : -dt) / kLotOpen, 0.f, 1.f);
    if (!lotPanel_ && lotPanelT_ <= 0) { lotOn_ = false; return false; }
    BeginCanvas(dl ? dl : g.dl, screen);
    lotClock_ += dt;
    lotNoteT_ = std::max(0.f, lotNoteT_ - dt);
    for (float& p : lotPress_) p = std::max(0.f, p - dt);
    lotQuickPress_ = std::max(0.f, lotQuickPress_ - dt);

    // ---- input: the panel takes every key while open
    if (lotPanel_) {
        if (in.mouse.x >= 0) mouseV_ = {(in.mouse.x - off_.x) / s_, (in.mouse.y - off_.y) / s_};
        if (in.confirm || in.back || in.commit || in.up || in.down) padHints_ = in.padActive;
        else if (in.mouseMoved || in.click) padHints_ = false;
        if (in.padActive) padSony_ = in.padSony;
        // Enter / A is always the first prompt, Esc / B the second; the mouse may click either, or the hub.
        const float hx = mouseV_.x - kLotCx, hy = mouseV_.y - kLotCy;
        lotHubHover_ = !padHints_ && hx * hx + hy * hy < kLotHub * kLotHub;
        int hover = lotHubHover_ ? 0 : -1;
        for (int i = 0; i < 2; ++i)
            if (lotItemW_[i] > 0 && Hit(mouseV_, lotItemX_[i] - 16, kLotBarY - 32, lotItemW_[i] + 32, 64)) hover = i;
        lotQuickHover_ = !padHints_ && Hit(mouseV_, kLotQuickX - 12, kLotQuickY - 24, kLotQuickW + 24, 48);
        if (lotQuickHover_) hover = 2;
        if (in.mouseMoved && hover != lotHover_) { if (hover >= 0) LotSound(LotSfx::Hover); lotHover_ = hover; }
        // 快速转动: X / pad X, or a click on the row; it only changes how the next spins run
        if ((in.second || (in.click && hover == 2)) && !lotSkipInput_) {
            lotQuick_ = !lotQuick_; lotQuickPress_ = .16f; LotSound(LotSfx::Hover, 1.6f);
            if (onLotteryQuick) onLotteryQuick(lotQuick_);
        }
        bool primary = in.confirm || in.commit, secondary = in.back;
        if (in.click && (hover == 0 || hover == 1)) (hover == 0 ? primary : secondary) = true;
        if (lotSkipInput_) { primary = secondary = false; if (!in.confirm && !in.commit && !in.click) lotSkipInput_ = false; }
        if (primary) lotPress_[0] = .16f;
        if (secondary) lotPress_[1] = .16f;
        const bool turning = lotPhase_ == LotPhase::Spinning && !lotRevealed_;
        if (turning) {
            if (primary && !lotBraking_) { LotSound(LotSfx::Brake); BrakeLottery(); }
            else if (secondary) { LotSound(LotSfx::Skip); SkipLottery(); }
        } else if (lotPhase_ == LotPhase::Waiting) {
            if (lotClock_ - lotAskAt_ > kLotAskTimeout) { lotPhase_ = lotOn_ ? LotPhase::Revealed : LotPhase::Idle; LotteryNote("没有回应，请再试一次", true); }
        } else if (primary && lotView_.coupon && !lotView_.free) {   // a coupon's panel after its spin: only 离开
        } else if (primary) {
            if (lotView_.price && lotView_.runes < lotView_.price) LotSound(LotSfx::Deny);   // the prompt already says 卢恩不足
            else if (const uint32_t id = onLotterySpin ? onLotterySpin() : 0) {
                lotAsk_ = id; lotAskAt_ = lotClock_; lotPhase_ = LotPhase::Waiting; LotSound(LotSfx::Spin);
            }
        } else if (secondary) {
            lotPanel_ = false; lotPhase_ = LotPhase::Closed; LotSound(LotSfx::Close); Emit(AbyssUiCue::PanelClose);
        }
        in = UiInput{};   // nothing reaches the screens below
    }

    // ---- wheel angle
    float L = lotLife_;
    float ang = lotAngle_;
    if (!lotOn_) ang = lotAngle_ - .22f * dt;                               // idle: a slow drift
    else {
        lotLife_ += dt; lotTickClock_ += dt;
        L = lotLife_;
        if (lotSkipped_ || L >= lotRevealAt_) ang = lotTo_;
        else if (L < lotWind_) ang = lotFrom_ + lotPull_ * sinf(Smooth(L / lotWind_) * kLotPi * .5f);   // a short pull back
        else if (lotBraking_ && L < lotStopAt_) {
            const float u = 1 - (L - lotBrakeAt_) / lotBrakeTime_;
            ang = lotBrakeFrom_ - lotBrakeDist_ * (1 - u * u * u);
        } else if (L < lotStopAt_) {
            const float start = lotFrom_ + lotPull_;
            ang = start + (lotTo_ - lotOvershoot_ - start) * LotSpinCurve((L - lotWind_) / lotSpinT_);
        } else ang = lotTo_ - lotOvershoot_ * (1 - Smooth((L - lotStopAt_) / kLotSettle));   // creeps back over the line
    }
    lotAngle_ = ang;

    // ---- pointer ticks: a flick and a ratchet click each time a segment line passes it; quieter while
    // they come thick and fast, each a little off in pitch so the run never sounds like a loop
    const int tick = int(std::floor(-ang / kLotSeg));
    if (tick != lotLastTick_) {
        lotKick_ = std::min(1.f, lotKick_ + .7f);
        if (lotOn_ && !lotRevealed_ && L >= lotWind_ && lotTickClock_ >= .045f) {
            LotSound(LotSfx::Tick, std::clamp(lotTickClock_ / .22f, .45f, 1.f), .95f + .1f * Hash01(lotSeed_ + uint32_t(tick) * 31));
            lotTickClock_ = 0;
        }
        lotLastTick_ = tick;
    }
    lotKick_ *= std::exp(-dt * 11);
    if (lotOn_ && !lotRevealed_ && L >= lotRevealAt_) {
        lotRevealed_ = true;
        lotPhase_ = LotPhase::Revealed;
        LotSound(LotSfx(int(LotSfx::Reveal0) + std::clamp(kLotteryLook[int(lotPrize_)].tier, 0, 3)));
        if (onLotteryReveal) onLotteryReveal(lotPrize_);
    }
    if (!dl) return true;
    DrawLottery(Ease(lotPanelT_));
    return true;
}

void AbyssUI::DrawLottery(float a) {
    const float L = lotLife_;
    const bool shown = lotOn_ && lotRevealed_;
    const LotteryLook& win = kLotteryLook[int(lotPrize_)];
    const float since = shown ? L - lotRevealAt_ : 0.f;
    const float rev = shown ? Clamp01(since / .5f) : 0.f;   // reveal ramp
    const float revE = Ease(rev);
    const float flash = shown ? std::exp(-since * 3.2f) : 0.f;
    const float spinning = lotOn_ && !lotRevealed_ && L >= lotWind_ ? 1.f : 0.f;
    const float scale = .94f + .06f * a;
    const float R = kLotR * scale, hub = kLotHub * scale;
    const float ang = lotAngle_;

    // ---- backdrop: the game dims behind the panel, a dark pool under the wheel
    dl_->AddRectFilled({0, 0}, screen_, Tint(0, 0, 6, .74f * a));
    SoftBand(kLotCx, kLotCy + 70, 520, 420, 380, 260, 4, 4, 8, .74f * a);
    Glow(kLotCx, kLotCy, R * 1.55f, 30, 40, 90, .55f * a);
    if (rev > 0) Glow(kLotCx, kLotCy, R * (1.3f + .25f * revE), win.r, win.g, win.b, (.10f + .22f * flash) * a * (win.tier + 1) / 2.5f);

    // ---- title
    {
        const float ty = 60 - 14 * (1 - a);
        Streak(kLotCx, ty + 34, 300, 2, 204, 182, 128, .55f * a);
        Spaced(bold_, 44, kLotCx, ty - 22, Alpha(C_GOLD, a), "命运轮盘", 18, .5f);
        TextRaw(body_, 17, kLotCx, ty + 44, Alpha(C_DIM, .9f * a), "WHEEL OF FATE", .5f, 0, 1, false);
    }

    // ---- outer ornaments (native rings), turning against the wheel
    ImgRot("MENU_FE_Magic_02", kLotCx, kLotCy, (2 * R + 96) / 180.f, -ang * .35f + lotClock_ * .05f, Tint(170, 196, 255, .55f * a));
    ImgCentered("MENU_MAP_CircleBorder_1", kLotCx, kLotCy, (2 * R + 34) / 562.f, Tint(214, 200, 160, .85f * a));

    // purple / gold: comets of the prize's colour run round the rim (gold: a second ring the other way)
    if (rev > 0 && win.tier >= 2) {
        const float k = revE * a;
        const int n = win.tier >= 3 ? 3 : 2;
        for (int i = 0; i < n; ++i) {
            const float base = i * 2 * kLotPi / n;
            LotComet(R + 26, base + since * 1.9f, 1.5f, win, .9f * k, 4);
            if (win.tier >= 3) LotComet(R + 44, base + 1.0f - since * 1.2f, 1.1f, win, .5f * k, 2.5f);
        }
    }

    // ---- segments
    for (int i = 0; i < kLotterySegs; ++i) {
        const LotteryLook& k = kLotteryLook[int(kLotterySegments[i])];
        const float a0 = -kLotPi / 2 + ang + i * kLotSeg, a1 = a0 + kLotSeg;
        const bool won = rev > 0 && i == lotSeg_;
        const float dim = rev > 0 && !won ? 1 - .62f * revE : 1.f;
        const float lift = won ? 1 + .55f * flash + .18f * revE : 1.f;
        const float alt = (i & 1) ? .86f : 1.f;   // neighbours differ a little even in the same colour
        LotSector(hub, R, a0, a1, Tint(int(8 + k.r * .06f), int(8 + k.g * .06f), int(12 + k.b * .06f), .94f * a),
                  LotCol(k, .42f * alt * dim * lift, .94f * a));
        LotSector(R - 26, R - 4, a0, a1, LotCol(k, .40f * dim * lift, .0f), LotCol(k, .95f * dim * lift, .85f * a));
        LotArc(R - 3, a0 + .01f, a1 - .01f, LotCol(k, 1.1f * dim * lift, a), 2.5f);
        // the prize glyph, standing on the segment's centre line and turning with it
        const float mid = (a0 + a1) / 2, ir = hub + (R - hub) * .58f;
        const float gx = kLotCx + cosf(mid) * ir, gy = kLotCy + sinf(mid) * ir;
        ImgRot(k.icon, gx, gy, LotFit(k.icon, 66 / k.fill), mid + kLotPi / 2, LotCol(k, (1.15f + .4f * (won ? flash : 0)) * dim, .95f * a));
    }
    // segment lines and the hub rim
    for (int i = 0; i < kLotterySegs; ++i) {
        const float t = -kLotPi / 2 + ang + i * kLotSeg, c = cosf(t), s = sinf(t);
        g.dl->AddLine(g.P(kLotCx + c * hub, kLotCy + s * hub), g.P(kLotCx + c * R, kLotCy + s * R), Tint(214, 196, 150, .55f * a), 1.6f * g.s);
        g.dl->AddCircleFilled(g.P(kLotCx + c * (R + 9), kLotCy + s * (R + 9)), 3.2f * g.s, Tint(236, 220, 170, .85f * a), 12);
    }
    // the winning segment: an outline that breathes
    if (rev > 0) {
        const float a0 = -kLotPi / 2 + ang + lotSeg_ * kLotSeg, a1 = a0 + kLotSeg;
        const float br = .65f + .35f * sinf(since * 4.2f);
        const ImU32 c = LotCol(win, 1.25f, (.55f + .45f * br) * revE * a);
        LotArc(R + 2, a0, a1, c, 4);
        LotArc(hub - 2, a0, a1, c, 3);
        for (float t : {a0, a1})
            g.dl->AddLine(g.P(kLotCx + cosf(t) * hub, kLotCy + sinf(t) * hub), g.P(kLotCx + cosf(t) * R, kLotCy + sinf(t) * R), c, 3 * g.s);
    }

    // ---- hub: dark disc, native ring, a swirl while it turns, the prize glyph once it stops
    g.dl->AddCircleFilled(g.P(kLotCx, kLotCy), hub * g.s, Tint(10, 10, 16, .97f * a), 64);
    ImgCentered("MENU_FE_Magic_00", kLotCx, kLotCy, (2 * hub + 22) / 240.f, Tint(200, 214, 255, .9f * a));
    {
        const float swirl = (1 - revE) * a;
        if (swirl > 0) ImgRot("MENU_FE_LockOn_00", kLotCx, kLotCy, (2 * hub - 18) / 160.f, lotClock_ * (1.2f + 5 * spinning), Tint(255, 220, 180, .75f * swirl));
        if (!shown) {
            const float blink = .55f + .45f * sinf(lotClock_ * kLotPi / .8f);
            const bool wait = lotPhase_ == LotPhase::Waiting;
            // the hub is the wheel's own handle: it says what pressing it does, and lights under the mouse
            const char* say = spinning ? (lotBraking_ ? "停下中" : "转动中") : wait ? "献上卢恩" : "转动";
            if (lotHubHover_ && lotPanel_) Glow(kLotCx, kLotCy, hub * 1.05f, 236, 200, 130, .30f * a);
            TextMid(bold_, wait ? 22.f : 28.f, kLotCx, kLotCy, Alpha(C_GOLD, (spinning || wait ? blink : 1.f) * a), say, .5f);
        } else {
            // the hub fills with the prize's colour, rings of light burst out of it, the glyph pops in
            LotSector(0, hub - 6, 0, 2 * kLotPi, LotCol(win, .5f + .5f * flash, .95f * revE * a), LotCol(win, .12f, .95f * revE * a), 48);
            for (int w = 0; w < (win.tier >= 2 ? 3 : 2); ++w) {
                const float u = (since - w * .16f) / .95f;
                if (u <= 0 || u >= 1) continue;
                const float rr = hub + (R * 1.18f - hub) * Ease(u), fa = (1 - u) * (1 - u);
                g.dl->AddCircle(g.P(kLotCx, kLotCy), rr * g.s, LotCol(win, 1.4f, fa * a), 96, (1.5f + 9 * (1 - u)) * g.s);
            }
            Glow(kLotCx, kLotCy, hub * (1.1f + .5f * flash), win.r, win.g, win.b, (.35f + .5f * flash) * a);
            const float pop = since < .12f ? .6f + .85f * Ease(since / .12f) : 1 + .45f * std::exp(-(since - .12f) * 7);
            LotGlyph(win, kLotCx, kLotCy, 96 * pop, revE * a);
            ImgCentered(win.icon, kLotCx, kLotCy, LotFit(win.icon, 96 * pop / win.fill), Tint(255, 255, 255, .8f * flash * a));
        }
    }

    // ---- pointer: a gold blade hanging over the top, flicked by every line that passes
    {
        const float px = kLotCx, py = kLotCy - R - 20;
        const float tilt = -lotKick_ * .32f;   // the wheel turns leftwards, so the lines push it left
        const float cs = cosf(tilt), sn = sinf(tilt);
        auto P = [&](float x, float y) { return g.P(px + x * cs - y * sn, py + x * sn + y * cs); };
        g.dl->AddTriangleFilled(P(-21, -20), P(21, -20), P(0, 40), Tint(0, 0, 0, .55f * a));
        g.dl->AddTriangleFilled(P(-17, -18), P(17, -18), P(0, 34), Tint(236, 206, 132, a));
        g.dl->AddTriangleFilled(P(0, -18), P(17, -18), P(0, 34), Tint(170, 132, 70, a));
        ImgCentered("MENU_In_Circle_01", px, py - 22, .62f, Tint(255, 236, 190, a));
    }

    // ---- reveal: sparks for the rarer prizes, then the result card
    if (rev > 0) {
        if (win.tier >= 2) {
            const int n = win.tier >= 3 ? 26 : 14;
            for (int i = 0; i < n; ++i) {
                const float u0 = since / 2.6f + i / float(n);
                const int cyc = int(u0);
                const float u = u0 - cyc;
                const unsigned h = unsigned(i * 977 + cyc * 131 + lotSeed_);
                const float sz = 10 + 16 * Hash01(h + 7), fa = sinf(kLotPi * u) * .7f * revE * a;
                SoftDot(kLotCx - R - 60 + (2 * R + 120) * Hash01(h), kLotCy + R * .6f - (R * 1.6f) * u, sz, LotCol(win, 1.3f, fa));
            }
        }

        // result card: a framed glyph and the words, centred as one group under the wheel
        const float cy = kLotCy + R + 92, pop = Ease(Clamp01((since - .15f) / .45f));
        const float ca = pop * a;
        SoftBand(kLotCx, cy, 280, 120, 46, 30, 6, 6, 10, .82f * ca);
        Streak(kLotCx, cy - 50, 360 * pop, 2, win.r, win.g, win.b, .8f * ca);
        Streak(kLotCx, cy + 50, 360 * pop, 2, win.r, win.g, win.b, .5f * ca);
        const std::string title = std::string(win.rarity) + (win.rarity[0] ? " · " : "") + win.kind;
        const char* sub = lotView_.direct && lotPrize_ >= LotteryPrize::SkillBlue ? "奖励已获得" : "奖励已在身旁出现";
        const float box = 76, gap = 26;
        const float textW = std::max(TextW(bold_, 40, title.c_str()), TextW(body_, 22, sub));
        const float left = kLotCx - (box + gap + textW) / 2, fx = left + box / 2;
        const float h = box / 2 * (1.12f - .12f * pop);   // the frame settles in from a little larger
        Glow(fx, cy, box * .95f, win.r, win.g, win.b, .35f * ca);
        g.dl->AddRectFilledMultiColor(g.P(fx - h, cy - h), g.P(fx + h, cy + h), Tint(12, 12, 18, .95f * ca), Tint(12, 12, 18, .95f * ca),
                                      LotCol(win, .42f, .95f * ca), LotCol(win, .42f, .95f * ca));
        g.dl->AddRect(g.P(fx - h, cy - h), g.P(fx + h, cy + h), LotCol(win, 1.0f, .9f * ca), 0, 0, 1.5f * g.s);
        g.dl->AddRect(g.P(fx - h + 4, cy - h + 4), g.P(fx + h - 4, cy + h - 4), LotCol(win, .7f, .35f * ca), 0, 0, 1.f * g.s);
        for (int sx : {-1, 1})   // corner brackets standing just outside the frame
            for (int sy : {-1, 1}) {
                const float x = fx + sx * (h + 5), y = cy + sy * (h + 5);
                g.dl->AddLine(g.P(x, y), g.P(x - sx * 14, y), LotCol(win, 1.3f, ca), 2 * g.s);
                g.dl->AddLine(g.P(x, y), g.P(x, y - sy * 14), LotCol(win, 1.3f, ca), 2 * g.s);
            }
        LotGlyph(win, fx, cy, box * .62f, ca);
        const float tx = left + box + gap;
        TextMid(bold_, 40, tx, cy - 14, LotCol(win, 1.15f, ca), title.c_str(), 0);
        TextMid(body_, 22, tx, cy + 30, Alpha(C_TEXT, .9f * ca), sub, 0);
    }
    DrawLotteryOdds(a);
    DrawLotteryControls(a);
}

// Left column: what the wheel can give and how often.
void AbyssUI::DrawLotteryOdds(float a) {
    const float x = 190, y0 = 300, pitch = 46;
    Text(bold_, 26, x, y0 - 70, Alpha(C_GOLD, a), "奖励与概率");
    Streak(x + 150, y0 - 28, 160, 1.5f, 204, 182, 128, .45f * a);
    for (int i = 0; i < int(LotteryPrize::Count); ++i) {
        const LotteryLook& k = kLotteryLook[i];
        const float cy = y0 + i * pitch;
        const bool won = lotOn_ && lotRevealed_ && int(lotPrize_) == i;
        if (won) dl_->AddRectFilledMultiColor(g.P(x - 16, cy - 20), g.P(x + 300, cy + 20), LotCol(k, .45f, .55f * a), LotCol(k, .2f, 0),
                                              LotCol(k, .2f, 0), LotCol(k, .45f, .55f * a));
        LotGlyph(k, x + 14, cy, 30, a);
        char name[32]; snprintf(name, sizeof name, "%s%s", k.rarity, k.kind);
        TextMid(body_, 22, x + 44, cy, LotCol(k, 1.1f, a), name, 0);
        char odds[8]; snprintf(odds, sizeof odds, "%d%%", kLotteryOdds[i]);
        TextMid(body_, 22, x + 290, cy, Alpha(C_TEXT, .85f * a), odds, 1);
    }
    if (!lotView_.direct) TextMid(body_, 20, x, y0 + 8 * pitch + 10, Alpha(C_DIM, a), "每份奖励都是三选一", 0);
    DrawLotteryQuick(a);
}

// 快速转动: a small box under the odds, its key beside it.
void AbyssUI::DrawLotteryQuick(float a) {
    const float x = kLotQuickX, cy = kLotQuickY, box = 24;
    const bool hot = lotQuickHover_ && lotPanel_;
    const float flash = lotQuickPress_ / .16f;
    if (hot || flash > 0) Img("VEIL_GLOW", x - 40, cy - 30, kLotQuickW + 80, 60, Tint(255, 230, 180, ((hot ? .28f : 0.f) + .35f * flash) * a));
    const ImVec2 p0 = g.P(x, cy - box / 2), p1 = g.P(x + box, cy + box / 2);
    g.dl->AddRectFilled(p0, p1, Tint(10, 10, 16, .85f * a));
    g.dl->AddRect(p0, p1, lotQuick_ || hot ? Tint(236, 210, 150, .95f * a) : Tint(204, 182, 128, .6f * a), 0, 0, 1.6f * g.s);
    if (lotQuick_) {   // a gold tick
        const ImVec2 t[3] = {g.P(x + 5, cy + 1), g.P(x + 10, cy + 6), g.P(x + 20, cy - 6)};
        g.dl->AddPolyline(t, 3, Tint(240, 214, 150, a), 0, 3 * g.s);
    }
    const float tx = x + box + 14;
    TextMid(body_, 22, tx, cy, lotQuick_ ? Alpha(C_TEXT, a) : Alpha(C_DIM, a), "快速转动", 0);
    const float kx = tx + TextW(body_, 22, "快速转动") + 16;
    const bool square = padHints_ && padSony_;   // the font has no □: an empty cap with the square drawn in
    const float kw = KeyCap(square ? "  " : "X", kx, cy, .8f * a);
    if (square) g.dl->AddRect(g.P(kx + kw / 2 - 6, cy - 6), g.P(kx + kw / 2 + 6, cy + 6), Alpha(C_TEXT, .8f * a), 0, 0, 1.6f * g.s);
    TextMid(body_, 18, x, cy + 34, Alpha(C_DIM, .8f * a), "转一下就出结果", 0);
}

// Under the wheel: the runes held (top right, as the shop shows them) and a prompt bar in the game's own
// look: a key, what it does, and for 转动 the runes it takes. No buttons, no price board.
void AbyssUI::DrawLotteryControls(float a) {
    const LotteryPanelView& v = lotView_;
    const bool turning = lotPhase_ == LotPhase::Spinning && !lotRevealed_, waiting = lotPhase_ == LotPhase::Waiting;
    const bool poor = !v.free && v.price && v.runes < v.price;
    const bool leaveOnly = v.coupon && !v.free && !turning && !waiting;   // a coupon's panel after its spin
    const float blink = .55f + .45f * sinf(lotClock_ * kLotPi / .8f);
    char held[24];
    snprintf(held, sizeof held, "%u", v.runes);
    const float hw = TextW(bold_, 30, held);
    TextMid(bold_, 30, 1840, 62, Alpha(poor ? C_COST : C_TEXT, a), held, 1);
    TextMid(body_, 20, 1840 - hw - 14, 64, Alpha(C_DIM, a), "持有卢恩", 1);
    Img("MENU_In_Line_00", 1840 - 260, 88, 260, 3, Tint(210, 210, 235, .45f * a));

    struct Item { const char* key; const char* label; char sub[48]; bool off; } it[2]{};
    it[0].key = padHints_ ? (padSony_ ? "×" : "A") : "Enter";
    it[1].key = padHints_ ? (padSony_ ? "○" : "B") : "Esc";
    if (turning) { it[0].label = lotBraking_ ? "停下中" : "停下"; it[0].off = lotBraking_; it[1].label = "跳过"; }
    else if (waiting) { it[0].label = "献上卢恩"; it[0].off = true; it[1].label = "离开"; it[1].off = true; }
    else {
        it[0].label = lotRevealed_ ? "再转一次" : "转动"; it[0].off = poor; it[1].label = "离开";
        if (v.free) snprintf(it[0].sub, sizeof it[0].sub, "免费");
        else snprintf(it[0].sub, sizeof it[0].sub, poor ? "卢恩不足 · 需要 %u" : "献上 %u 卢恩", v.price);
    }
    float w[2], total = 0;
    const float gap = 96;
    const int first = leaveOnly ? 1 : 0;   // leave-only: the 离开 prompt alone
    for (int i = 0; i < 2; ++i) {
        w[i] = i < first ? 0.f : TextW(bold_, 20, it[i].key) + 20 + 12 + TextW(bold_, 28, it[i].label) + (it[i].sub[0] ? 16 + TextW(body_, 22, it[i].sub) : 0);
        total += w[i];
    }
    if (!first) total += gap;
    // the band only fades in on its left (it is made to run off the screen edge): its left half, then
    // the same half mirrored, so both ends fade
    const float half = std::max(420.f, total / 2 + 170);
    Img("MENU_FE_bg_00", kLotCx - half, kLotBarY - 46, half, 92, Tint(255, 255, 255, .94f * a), {0, 0}, {.5f, 1});
    Img("MENU_FE_bg_00", kLotCx, kLotBarY - 46, half, 92, Tint(255, 255, 255, .94f * a), {.5f, 0}, {0, 1});
    float x = kLotCx - total / 2;
    lotItemW_[0] = 0;
    for (int i = first; i < 2; ++i) {
        const Item& t = it[i];
        lotItemX_[i] = x; lotItemW_[i] = w[i];
        const bool hot = !padHints_ && lotHover_ == i && !t.off && lotPanel_;
        const float flash = lotPress_[i] / .16f;
        if (hot || flash > 0)
            Img("VEIL_GLOW", x - 50, kLotBarY - 34, w[i] + 100, 68, Tint(255, 230, 180, ((hot ? .32f : 0.f) + .4f * flash) * a));
        const float ka = (t.off ? .45f : 1.f) * a;
        const float kw = KeyCap(t.key, x, kLotBarY, ka);
        float tx = x + kw + 12;
        const float la = (waiting && i == 0 ? blink : 1.f) * a;
        TextMid(bold_, 28, tx, kLotBarY, t.off ? Alpha(C_DIM, la) : hot ? Tint(255, 236, 196, la) : Alpha(C_TEXT, la), t.label, 0);
        tx += TextW(bold_, 28, t.label) + 16;
        if (t.sub[0]) TextMid(body_, 22, tx, kLotBarY + 1, Alpha(poor ? C_COST : v.free ? C_BOOST : C_GOLD, .9f * a), t.sub, 0);
        if (hot) Img("MENU_In_Line_00", x, kLotBarY + 24, w[i], 2, Tint(236, 210, 150, .7f * a));
        x += w[i] + gap;
        if (i == 0) {   // a small diamond between the two prompts
            const float dx = x - gap / 2, r = 4.5f;
            g.dl->AddQuadFilled(g.P(dx, kLotBarY - r), g.P(dx + r, kLotBarY), g.P(dx, kLotBarY + r), g.P(dx - r, kLotBarY), Tint(204, 182, 128, .7f * a));
        }
    }
    if (lotNoteT_ > 0) {
        const float na = std::min(1.f, lotNoteT_ / .4f) * a;
        TextMid(body_, 24, kLotCx, kLotBarY - 72, Alpha(lotNoteBad_ ? C_COST : C_TEXT, na), lotNote_.c_str(), .5f);
    }
}
