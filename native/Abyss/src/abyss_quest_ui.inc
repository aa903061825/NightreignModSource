// 任务: a few relic lines hand the player a quest (锻造之路, 大器晚成 …). Core counts kills,
// bow hits or the level and pays each stage out; this file only shows what it is given, and keeps quiet:
// · at rest, one small dim row per unfinished quest on the right (name and count).

//  · when one moves, its row opens into a line (name, count, a hairline bar cut per stage) and closes again a
//    few seconds after it stops;
// · a stage paid: a short notice at the top centre with the reward and the stage sound.
//   The last stage says 任务完成 and the quest
//   leaves the right side for good. The list keeps it.
//  · the list (J, ini) with every quest, its stages and rewards, on demand.
// · 如履薄冰 (a bank): the line counts the orbs banked (积攒 N), its stages are the nights that pay them; a death is a
//    任务失败 notice with what it took, and the quest goes on.
// QuestBoard::always keeps every line open (ini, for players who want it).
// Room: the HUD already has the damage meter (top right by default, movable), the 永夜 badge (top right),
// party cards and chat (left), skills (bottom centre), boss and poise bars (bottom centre, to x 1460).
// Lines hang from the right side above the bars and stay clear of the meter's box (QuestBoard::avoid):
// below it, else above it, else beside it. While the meter's results panel is up (QuestBoard::hold) they
// fade out and their timers wait.
// Cost: nothing at all while no quest is held or every held one is finished (the overlay frame is skipped);
// otherwise a handful of quads and text runs per row.
namespace {
constexpr float kQuestR = 1868;
constexpr float kQuestCeil = 232;     // nothing higher: the 永夜 badge ends at y 216
constexpr float kQuestFloor = 846;    // nothing lower: boss / poise bars from y 865 (to x 1460), the corner stays free
constexpr float kQuestClear = 24;     // gap kept to the avoided box
constexpr float kQuestLineW = 300, kQuestLineH = 44, kQuestLinePitch = 48;
constexpr float kQuestMiniPitch = 26;     // a resting row
constexpr float kQuestAwake = 4.f;        // s a line stays open after its count last moved
constexpr float kQuestTakenAwake = 5.f;   // … after the quest was taken (the first 2.5 s show the list key)
constexpr float kToastCy = 300;           // the stage notice: top centre, under the meter's hint bar (y 38–90)
constexpr float kToastLife = 3.2f, kToastLifeLast = 4.2f, kToastLifeQueued = 2.4f;
constexpr float kQuestFade = 90;      // the list band fades in over this much left of its text (and room math)
constexpr float kQuestEndFade = 34;   // beside the avoided box the list band fades out over this much
constexpr float kQuestPanelW = 600, kQuestPanelFade = 140, kQuestPanelHead = 66, kQuestPanelItem = 100;
constexpr float kQuestPanelItemCompact = 70;   // no stage row (relic lines; every row when the list would not fit)

struct QuestRgbT { int r, g, b; };
QuestRgbT QuestRgb(QuestLook l) {
    switch (l) {
    case QuestLook::Blue: return {104, 164, 250};
    case QuestLook::Purple: return {182, 126, 252};
    case QuestLook::Gold: return {242, 192, 88};
    case QuestLook::Boost: return {130, 228, 206};
    default: return {226, 218, 198};
    }
}
ImU32 QuestCol(QuestLook l, float a, float m = 1.f) {
    const QuestRgbT c = QuestRgb(l);
    return Tint(int(std::min(255.f, c.r * m)), int(std::min(255.f, c.g * m)), int(std::min(255.f, c.b * m)), a);
}
// The reward's native glyph `px` wide as seen, light with a hint of its rarity, on a soft shadow.
void QuestGlyph(QuestLook l, float cx, float cy, float px, float a) {
    if (l == QuestLook::Boost) return;
    const char* name = l == QuestLook::Item ? "MENU_MenuIcon_40070" : "MENU_MenuIcon_40103";
    const float fill = l == QuestLook::Item ? .62f : .66f;
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float s = px / fill / float(t.w);
    const QuestRgbT c = QuestRgb(l);
    ImgCentered(name, cx + 1.5f, cy + 2, s, Tint(0, 0, 0, .6f * a));
    ImgCentered(name, cx, cy, s, Tint(std::min(255, 150 + c.r / 3), std::min(255, 150 + c.g / 3), std::min(255, 150 + c.b / 3), a));
}
void QuestDiamond(float cx, float cy, float r, ImU32 fill, ImU32 edge, float thick) {
    const ImVec2 p0 = g.P(cx, cy - r), p1 = g.P(cx + r, cy), p2 = g.P(cx, cy + r), p3 = g.P(cx - r, cy);
    if (fill & IM_COL32_A_MASK) g.dl->AddQuadFilled(p0, p1, p2, p3, fill);
    if (thick > 0 && (edge & IM_COL32_A_MASK)) g.dl->AddQuad(p0, p1, p2, p3, edge, thick * g.s);
}
int QuestFloor(const QuestView& q, int stage) { return stage > 0 ? q.tier[stage - 1].goal : (q.level ? 1 : 0); }
// Share of the current stage done (1 once every stage is).
float QuestFraction(const QuestView& q) {
    if (q.tiers <= 0 || q.done >= q.tiers) return 1.f;
    if (q.bank) return 0.f;   // nights: nothing between them to show
    const int lo = QuestFloor(q, q.done), hi = q.tier[q.done].goal;
    return hi > lo ? Clamp01(float(q.count - lo) / float(hi - lo)) : 1.f;
}
float QuestApproach(float v, float target, float rate, float dt) { return target + (v - target) * std::exp(-rate * dt); }
// A sprite part whose alpha runs from `col` on the left to nothing on the right (a band that ends before the
// screen edge, beside another panel).
void QuestImgFadeRight(const char* name, float x, float y, float w, float h, ImU32 col, ImVec2 uv0, ImVec2 uv1) {
    const Sprite& t = g.sp->Get(name);
    if (!t || w <= 0) return;
    const ImU32 clear = col & ~IM_COL32_A_MASK;
    const ImVec2 a = g.P(x, y), c = g.P(x + w, y + h);
    ImDrawList* dl = g.dl;
    dl->PushTexture(t.tex);
    dl->PrimReserve(6, 4);
    const ImDrawIdx i = ImDrawIdx(dl->_VtxCurrentIdx);
    dl->PrimWriteIdx(i); dl->PrimWriteIdx(ImDrawIdx(i + 1)); dl->PrimWriteIdx(ImDrawIdx(i + 2));
    dl->PrimWriteIdx(i); dl->PrimWriteIdx(ImDrawIdx(i + 2)); dl->PrimWriteIdx(ImDrawIdx(i + 3));
    dl->PrimWriteVtx(a, uv0, col);
    dl->PrimWriteVtx({c.x, a.y}, {uv1.x, uv0.y}, clear);
    dl->PrimWriteVtx(c, uv1, clear);
    dl->PrimWriteVtx({a.x, c.y}, {uv0.x, uv1.y}, col);
    dl->PopTexture();
}
// The native FE band (MENU_FE_bg_00: lines at sprite rows 9 and 112, fading out leftwards) drawn so its lines
// frame (x, y, w, h) and stay one sprite pixel thin at any height, over a dark underlay that keeps text
// readable on bright scenes. The underlay fades in over `fade` from the left like the band does. Bands that
// stop short of the screen's right edge fade out over their last `endFade` instead of ending on a hard edge.
void QuestBand(float x, float y, float w, float h, float a, float shade, float fade, float endFade = 0) {
    if (a <= 0) return;
    const ImU32 clear = Tint(6, 7, 12, 0), dark = Tint(6, 7, 12, shade * a);
    const float solid = w - endFade;
    g.dl->AddRectFilledMultiColor(g.P(x, y), g.P(x + fade, y + h), clear, dark, dark, clear);
    g.dl->AddRectFilled(g.P(x + fade, y), g.P(x + solid, y + h), dark);
    if (endFade > 0) g.dl->AddRectFilledMultiColor(g.P(x + solid, y), g.P(x + w, y + h), dark, clear, clear, dark);
    const Sprite& t = g.sp->Get("MENU_FE_bg_00");
    if (!t) return;
    const float th = float(t.h), v0 = 16 / th, v1 = 105 / th;
    const ImU32 col = Tint(255, 255, 255, a);
    // the sprite's columns are spread over the solid part; the fade-out reuses its last (fully drawn) column
    const float rows[3][4] = {{y - 9, 16, 0, v0}, {y + 7, h - 14, v0, v1}, {y + h - 7, 17, v1, 1}};
    for (const auto& r : rows) {
        Img("MENU_FE_bg_00", x, r[0], solid, r[1], col, {0, r[2]}, {1, r[3]});
        if (endFade > 0) QuestImgFadeRight("MENU_FE_bg_00", x + solid, r[0], endFade, r[1], col, {.995f, r[2]}, {1, r[3]});
    }
}
// Where a column `w` wide goes: on the right, hanging from kQuestFloor, no higher than kQuestCeil, clear of
// the board's avoid box. When the box is in the way: below it if `need` fits there, else above it, else
// beside it (to its left, full height).
QuestSpan QuestPlace(const QuestBoard& b, float w, float need) {
    QuestSpan s{kQuestR, kQuestCeil, kQuestFloor};
    if (b.avoidR <= b.avoidL) return s;
    const float colL = kQuestR - w - kQuestFade * .5f;
    if (b.avoidR <= colL || b.avoidB <= s.top || b.avoidT >= s.bottom) return s;
    const float belowTop = std::max(s.top, b.avoidB + kQuestClear), aboveBottom = std::min(s.bottom, b.avoidT - kQuestClear);
    if (s.bottom - belowTop >= need) { s.top = belowTop; return s; }
    if (aboveBottom - s.top >= need) { s.bottom = aboveBottom; return s; }
    s.r = std::min(kQuestR, b.avoidL - kQuestClear - 16);
    return s;
}
void QuestEase(QuestSpan& s, const QuestSpan& to, bool snap, float dt) {
    if (snap) { s = to; return; }
    s.r = QuestApproach(s.r, to.r, 7.f, dt);
    s.top = QuestApproach(s.top, to.top, 7.f, dt);
    s.bottom = QuestApproach(s.bottom, to.bottom, 7.f, dt);
}
float QuestItemH(const QuestView& q, bool squeeze) { return q.compact || squeeze ? kQuestPanelItemCompact : kQuestPanelItem; }
// Many quests at once (relic lines are quests too): every row drops its stage line when the full list would not fit
// between the screen top and kQuestFloor.
bool QuestSqueeze(const QuestView* qs, int n) {
    float h = kQuestPanelHead - 8;
    for (int i = 0; i < n; ++i) h += QuestItemH(qs[i], false);
    return h > kQuestFloor - 24;
}
float QuestPanelHeight(const QuestView* qs, int n) {
    const bool squeeze = QuestSqueeze(qs, n);
    float h = kQuestPanelHead - 8;
    for (int i = 0; i < n; ++i) h += QuestItemH(qs[i], squeeze);
    return h;
}
const char* QuestChip(const QuestTierView& t) { return t.brief && *t.brief ? t.brief : t.reward; }
void QuestCountText(const QuestView& q, int shown, char (&num)[48], bool line) {   // line: the tracker, else the list
    if (q.tiers <= 0 || q.done >= q.tiers) { num[0] = 0; return; }
    if (q.state && *q.state) sprintf_s(num, "%s", line && q.hint && *q.hint ? q.hint : q.state);
    else if (q.bank) sprintf_s(num, "积攒 %d", shown);
    else if (q.clock) sprintf_s(num, "%d:%02d / %d:%02d", shown / 60, shown % 60, q.tier[q.done].goal / 60, q.tier[q.done].goal % 60);
    else if (q.level) sprintf_s(num, "Lv %d / %d", shown, q.tier[q.done].goal);
    else sprintf_s(num, "%d / %d", shown, q.tier[q.done].goal);
}

// The parts a quest's stages are shown in. Up to four stages, each is its own part (as before). A quest with more
// (大器晚成, every level pays) marks only its milestones, the stages whose reward looks different from
// the first one's and the last stage; a part runs from just after the previous milestone up to one, as wide as
// its stages, and `look` is the milestone's.
struct QuestRun { int first = 0, last = 0; QuestLook look = QuestLook::Item; };
int QuestRuns(const QuestView& q, QuestRun (&out)[kQuestMaxTiers]) {
    const int n = std::clamp(q.tiers, 0, kQuestMaxTiers);
    int k = 0, first = 0;
    for (int s = 0; s < n; ++s)
        if (n <= 4 || s == n - 1 || q.tier[s].look != q.tier[0].look) { out[k++] = QuestRun{first, s, q.tier[s].look}; first = s + 1; }
    return k;
}
// A part's milestone goal: "50", "Lv 12".
void QuestRunGoal(const QuestView& q, const QuestRun& r, char (&out)[24]) {
    const int g = q.tier[r.last].goal;
    static const char* const kNight[3] = {"第一夜", "第二夜", "最终日"};
    if (q.bank) sprintf_s(out, "%s", kNight[std::clamp(r.last, 0, 2)]);
    else if (q.clock) sprintf_s(out, "%d:%02d", g / 60, g % 60); else if (q.level) sprintf_s(out, "Lv %d", g); else sprintf_s(out, "%d", g);
}
}  // namespace

void AbyssUI::QuestToastPush(const QuestView& q, int tier, bool failed) {
    if (failed) tier = std::clamp(q.done, 0, std::max(0, q.tiers - 1));   // the notice shows the stages as they stand
    if (tier < 0 || tier >= q.tiers || tier >= kQuestMaxTiers) return;
    if (questToastN_ >= int(questToast_.size())) {   // a burst: drop the oldest waiting one, never the one showing
        for (int i = 1; i + 1 < questToastN_; ++i) questToast_[i] = questToast_[i + 1];
        --questToastN_;
    }
    QuestToast& t = questToast_[questToastN_++];
    t = QuestToast{};
    t.id = q.id; t.tier = tier; t.tiers = q.tiers; t.last = tier + 1 >= q.tiers; t.dropped = q.tier[tier].dropped;
    strncpy_s(t.note, t.dropped ? "背包已满，已放在脚边" : q.tier[tier].note, _TRUNCATE);
    strncpy_s(t.name, q.name, _TRUNCATE); strncpy_s(t.reward, q.tier[tier].reward, _TRUNCATE); t.look = q.tier[tier].look;
    for (int s = 0; s < std::clamp(q.tiers, 0, 4); ++s) t.looks[s] = q.tier[s].look;
    t.goal = q.tier[tier].goal; t.level = q.level; t.clock = q.clock && !q.staged; t.plain = q.tier[tier].plain;
    if (failed) {   // 任务失败, what it took; the stages paid stay filled
        t.failed = true; t.last = false; t.dropped = false; t.note[0] = 0; t.tier = q.done - 1; t.reward[0] = 0;
        if (q.lost > 0) sprintf_s(t.text, "潜在能力或装备 -%d", q.lost);   // each banked one pays either
    } else if (q.bank) sprintf_s(t.text, "潜在能力或装备 ×%d", q.paid);
    if (questToastN_ == 1) questToastT_ = -1;   // starts (with its sound) on the next frame that runs
}

bool AbyssUI::FrameQuests(const QuestBoard& board, const UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    dt = std::min(dt, .1f);
    const int count = board.quests ? std::clamp(board.count, 0, board.extended?int(questFx_.size()):12) : 0;
    if (!count) {   // nothing held (the Roundtable Hold, a new expedition): forget everything, so nothing waits
        for (auto& f : questFx_) f = QuestFx{};
        questToastN_ = 0; questToastT_ = 0;
    }
    if (!count && !QuestsActive() && !questPanel_) return false;
    questClock_ += dt;
    if (in.questPanel && (count || questPanel_)) {
        questPanel_ = !questPanel_;
        Emit(questPanel_ ? AbyssUiCue::PanelOpen : AbyssUiCue::PanelClose);
    }
    if (!count) questPanel_ = false;
    const bool hold = board.hold;
    questAlways_ = board.always;
    const float tick = hold ? 0.f : dt;   // timers wait while another overlay's panel is up

    // ---- follow the board: an id not seen before was just taken; a higher stage count paid out
    bool seen[32] = {};
    static_assert(sizeof(seen) / sizeof(seen[0]) == sizeof(questFx_) / sizeof(questFx_[0]), "one flag per slot");
    bool shown = false;
    for (int i = 0; i < count; ++i) {
        const QuestView& q = board.quests[i];
        const bool allPaid = q.tiers > 0 && q.done >= q.tiers;
        int slot = -1;
        for (int k = 0; k < int(questFx_.size()); ++k)
            if (questFx_[k].live && questFx_[k].id == q.id) { slot = k; break; }
        // fewer stages paid than seen = a new expedition that the board never left: start the quest again
        if (slot >= 0 && q.done < questFx_[slot].done) questFx_[slot].live = false, slot = -1;
        if (slot < 0) {
            for (int k = 0; k < int(questFx_.size()); ++k)
                if (!questFx_[k].live) { slot = k; break; }
            if (slot < 0) continue;
            QuestFx& f = questFx_[slot];
            f = QuestFx{};
            f.live = true; f.id = q.id; f.done = q.done; f.count = q.count; f.fails = q.fails;
            f.shown = float(q.count); f.fill = QuestFraction(q);
            f.finished = allPaid;   // already done when first seen: never shown
            f.awake = f.finished ? 0.f : kQuestTakenAwake; f.quiet = 0;   // quiet: s since taken; the list key shows until 2.5 or a move
        }
        QuestFx& f = questFx_[slot];
        seen[slot] = true;
        f.quiet += dt;
        if (q.count != f.count) {
            if (f.finished || allPaid) { f.count = q.count; f.shown = float(q.count); f.rollT = 1; }   // a finished quest stays quiet
            else {
                f.rollFrom = f.shown; f.rollT = 0; f.count = q.count;
                f.awake = std::max(f.awake, kQuestAwake);
                f.quiet = std::max(f.quiet, 2.5f);
            }
        }
        if (q.done != f.done) {
            if (q.done > f.done) {   // each newly paid stage gets its notice; the line lights the stage it reached
                for (int t = f.done; t < q.done; ++t) QuestToastPush(q, t);
                f.glow = 1; f.fill = 0;
                if (!allPaid) f.awake = std::max(f.awake, kQuestAwake);
            }
            f.done = q.done;
        }
        if (q.fails != f.fails) {   // a failure (如履薄冰: a death) gets its notice; the quest goes on
            if (q.fails > f.fails && !allPaid) { QuestToastPush(q, 0, true); f.awake = std::max(f.awake, kQuestAwake); }
            f.fails = q.fails;
        }
        if (allPaid) f.finished = true;   // the notice says 任务完成; the line goes and never comes back
        f.awake = std::max(0.f, f.awake - tick);
        const bool open = !f.finished && (f.awake > 0 || board.always), rest = !f.finished && !open;
        f.vis = std::clamp(f.vis + (open ? dt / .3f : -dt / .45f), 0.f, 1.f);
        f.mini = std::clamp(f.mini + (rest ? dt / .5f : -dt / .3f), 0.f, 1.f);
        f.rollT = std::min(1.f, f.rollT + dt / .22f);
        f.shown = f.rollT >= 1 ? float(f.count) : f.rollFrom + (float(f.count) - f.rollFrom) * Ease(f.rollT);
        f.fill = QuestApproach(f.fill, QuestFraction(q), 9.f, dt);
        f.glow = std::max(0.f, f.glow - dt / 1.6f);
        shown |= f.vis > 0 || f.mini > 0;
    }
    for (int k = 0; k < int(questFx_.size()); ++k)
        if (!seen[k]) questFx_[k] = QuestFx{};
    // ---- the stage notices, one after another; the front one waits while another overlay's panel is up
    if (questToastN_ > 0) {
        if (questToastT_ < 0 && tick > 0) {
            questToastT_ = 0;
            Emit(questToast_[0].failed ? AbyssUiCue::Cancel : questToast_[0].last ? AbyssUiCue::RankUp : AbyssUiCue::Points);
        } else if (questToastT_ >= 0) questToastT_ += tick;
        const QuestToast& t = questToast_[0];
        const float life = questToastN_ > 1 ? kToastLifeQueued : t.last ? kToastLifeLast : kToastLife;
        if (questToastT_ >= life) {
            for (int i = 0; i + 1 < questToastN_; ++i) questToast_[i] = questToast_[i + 1];
            --questToastN_;
            questToastT_ = -1;
        }
    }

    questHold_ = std::clamp(questHold_ + (hold ? dt : -dt) / .25f, 0.f, 1.f);
    QuestEase(questAt_, QuestPlace(board, kQuestLineW, kQuestLineH), questVis_ <= 0, dt);
    questVis_ = std::clamp(questVis_ + ((shown && !questPanel_) ? dt : -dt) / .25f, 0.f, 1.f);
    QuestEase(questPanelAt_, QuestPlace(board, kQuestPanelW, QuestPanelHeight(board.quests, count)), questPanelT_ <= 0, dt);
    questPanelT_ = std::clamp(questPanelT_ + (questPanel_ ? dt : -dt) / .25f, 0.f, 1.f);
    if (!dl) return false;

    BeginCanvas(dl, screen);
    const float away = 1 - Smooth(questHold_);
    if (questVis_ > 0 && away > 0) DrawQuestLines(board, Smooth(questVis_) * away);
    if (questPanelT_ > 0 && away > 0) DrawQuestPanel(board, Smooth(questPanelT_) * away);
    if (questToastN_ > 0 && questToastT_ >= 0 && away > 0) DrawQuestToast(away);
    return true;
}

void AbyssUI::DrawQuestLines(const QuestBoard& board, float a) {
    const int count = std::clamp(board.count, 0, board.extended?int(questFx_.size()):12);
    const QuestSpan& at = questAt_;
    const float R = at.r, L = R - kQuestLineW;
    auto fxOf = [&](const QuestView& q) -> const QuestFx* {
        for (const auto& fx : questFx_) if (fx.live && fx.id == q.id) return &fx;
        return nullptr;
    };
    // the rows hang from at.bottom in board order: a resting row is small, an open line full height; a row
    // coming, going or opening takes its room gradually
    auto pitch = [](const QuestFx& f) {
        const float v = Smooth(f.vis), here = std::max(v, Smooth(f.mini));
        return here * (kQuestMiniPitch + (kQuestLinePitch - kQuestMiniPitch) * v);
    };
    float y = 0;
    for (int i = 0; i < count; ++i)
        if (const QuestFx* f = fxOf(board.quests[i])) y += pitch(*f);
    y = at.bottom - y;
    bool keyShown = false;   // several quests taken at once (the run's start): the key once, on the top line
    for (int i = 0; i < count; ++i) {
        const QuestView& q = board.quests[i];
        const QuestFx* f = fxOf(q);
        if (!f || (f->vis <= 0 && f->mini <= 0)) continue;
        const float rowH = pitch(*f);
        if (f->mini > 0 && f->vis < 1) {
            // resting: name and count, small and dim, right-aligned at the bottom of its room
            const float ma = a * Smooth(f->mini) * (1 - Smooth(f->vis)), cy = y + rowH - kQuestMiniPitch / 2;
            char num[48];
            QuestCountText(q, int(std::lround(f->shown)), num, true);
            const float cw = TextW(bold_, 15, num), nw = TextW(body_, 16, q.name), w = cw + 10 + nw + 18;
            SoftBand(R - w / 2, cy, w / 2 + 4, 36, 6, 8, 6, 7, 12, .4f * ma);
            TextMid(bold_, 15, R, cy, Alpha(C_TEXT, .72f * ma), num, 1);
            TextMid(body_, 16, R - cw - 10, cy, Alpha(C_GOLD, .78f * ma), q.name, 1);
            const QuestLook next = q.done < q.tiers ? q.tier[q.done].look : QuestLook::Item;
            QuestDiamond(R - w + 5, cy, 3.5f, Tint(12, 12, 18, .6f * ma), QuestCol(next, .8f * ma), 1.1f);
        }
        if (f->vis <= 0) { y += rowH; continue; }
        const float v = Smooth(f->vis), la = a * v;
        const float x0 = L + (1 - v) * 24, x1 = R + (1 - v) * 24, cy = y + rowH - kQuestLinePitch * v + 16, by = cy + 20;
        // only a soft shade behind the words, no panel
        SoftBand((x0 + x1) / 2 + 16, cy + 6, kQuestLineW / 2 + 6, 70, 13, 14, 6, 7, 12, .5f * la);
        TextMid(body_, 19, x0, cy, Alpha(C_GOLD, .92f * la), q.name);
        const bool taken = f->quiet < 2.5f && !keyShown;
        if (taken && board.key) {
            keyShown = true;
            // just taken: where the whole quest can be read
            const float lw = TextW(body_, 18, "查看"), kw = TextW(bold_, 18, board.key) + 18;
            KeyCap(board.key, x1 - lw - 8 - kw, cy, .75f * la);
            TextMid(body_, 18, x1, cy, Alpha(C_DIM, la), "查看", 1);
        } else if (q.tiers > 0) {
            char num[48];
            QuestCountText(q, int(std::lround(f->shown)), num, true);
            TextMid(bold_, 19, x1, cy, Alpha(C_TEXT, la), num, 1);
        }
        // a hairline cut per stage (per run of one reward look when there are more than four stages, as wide as
        // its stages); each cut's tiny diamond in its reward's colour. Paid stages fill in that colour, the
        // stage under way in white.
        // 定时补给 (no last grant): one part, the time from the last grant to the next
        QuestRun runs[kQuestMaxTiers];
        int n = QuestRuns(q, runs), total = std::max(1, std::clamp(q.tiers, 0, kQuestMaxTiers)), base = 0;
        if (q.clock && !q.staged && q.done < q.tiers) { runs[0] = QuestRun{q.done, q.done, q.tier[q.done].look}; n = 1; total = 1; base = q.done; }
        const float span = (x1 - 4) - x0;
        for (int r = 0; r < n; ++r) {
            const QuestRun& run = runs[r];
            const int size = run.last - run.first + 1;
            const float d = x0 + span * float(run.last + 1 - base) / float(total);
            const float sx0 = r == 0 ? x0 : x0 + span * float(run.first - base) / float(total) + 7, sx1 = d - 7, w = sx1 - sx0;
            const bool got = q.done > run.last, cur = q.done >= run.first && q.done <= run.last;
            const int paid = std::clamp(q.done - run.first, 0, size);
            dl_->AddRectFilled(g.P(sx0, by - 1), g.P(sx1, by + 1), Tint(255, 255, 255, .18f * la));
            const float head = sx0 + w * float(paid) / float(size);
            const QuestLook fillLook = q.tier[run.first].look;   // the ordinary stages' colour (= run.look up to four stages)
            if (paid > 0) dl_->AddRectFilled(g.P(sx0, by - 1), g.P(head, by + 1), QuestCol(fillLook, .85f * la, .92f));
            if (cur && f->fill > 0) dl_->AddRectFilled(g.P(head, by - 1), g.P(head + w * f->fill / float(size), by + 1), Alpha(C_TEXT, .8f * la));
            if (f->glow > 0 && base > 0) SoftDot(sx0, by, 54, QuestCol(run.look, .7f * Smooth(f->glow) * la));   // a grant just made
            else if (f->glow > 0 && q.done - 1 >= run.first && q.done - 1 <= run.last)
                SoftDot(got ? d : head, by, 54, QuestCol(got ? run.look : fillLook, .7f * Smooth(f->glow) * la));
            QuestDiamond(d, by, 4, got ? QuestCol(run.look, la, 1.08f) : Tint(12, 12, 18, .7f * la),
                         QuestCol(run.look, (cur ? .95f : .6f) * la), got ? 0.f : 1.2f);
        }
        y += rowH;
    }
}

// A stage paid: a soft dark band opens from a streak of light at the top centre, like the expedition's
// points banner but small. 阶段完成 n / m (or 任务完成), the quest's name, its stage marks, the reward.
void AbyssUI::DrawQuestToast(float a) {
    const QuestToast& t = questToast_[0];
    const float T = std::max(0.f, questToastT_);
    const float life = questToastN_ > 1 ? kToastLifeQueued : t.last ? kToastLifeLast : kToastLife;
    const float k = Ease(Clamp01(T / .35f)) * (1 - Smooth(Clamp01((T - (life - .55f)) / .55f))) * a;
    if (k <= 0) return;
    constexpr float cx = 960, cy = kToastCy;
    const float open = Smooth(T / .45f);
    SoftBand(cx, cy, 190, 240, 38 * open, 36, 6, 7, 12, .62f * k);
    {   // the opening light along the band's middle, then two thin gold rules that stay
        const float q = Clamp01(T / .8f), len = 460 * Ease(q), fa = 1 - Smooth((q - .3f) / .7f);
        Streak(cx, cy - 4, len, 14, 236, 214, 170, .16f * fa * k);
        Streak(cx, cy - 4, len, 2, 236, 214, 170, .85f * fa * k);
        const float rule = 320 * Ease(Clamp01((T - .1f) / .6f));
        Streak(cx, cy - 58, rule, 1.2f, 204, 182, 128, .55f * k);
        Streak(cx, cy + 58 + (t.note[0] ? 18.f : 0.f), rule, 1.2f, 204, 182, 128, .55f * k);
    }
    // caption, then the stage marks (paid ones filled), centred together
    const char* cap = t.failed ? "任务失败" : t.last ? "任务完成" : "阶段完成";
    const float capA = Clamp01((T - .1f) / .4f) * k;
    const int marks = t.tiers > 4 || t.clock ? 0 : std::clamp(t.tiers, 0, 4);
    char where[24] = "";
    if (t.clock) sprintf_s(where, "%d:%02d", t.goal / 60, t.goal % 60);   // 定时补给: no last grant, the grant's time
    else if (t.tiers > 4) { if (t.level) sprintf_s(where, "Lv %d", t.goal); else sprintf_s(where, "%d / %d", t.tier + 1, t.tiers); }
    const float ww = where[0] ? 14 + TextW(bold_, 18, where) : 0.f;
    const float cw = TextW(body_, 18, cap), gw = cw + (marks ? 18 + 14 * float(marks - 1) + 4 : 0) + ww;
    const float capX = cx - gw / 2;
    TextMid(body_, 18, capX, cy - 38, Alpha(t.failed ? C_COST : t.last ? C_GOLD : C_DIM, capA), cap);
    if (where[0]) TextMid(bold_, 18, capX + cw + 14, cy - 38, Alpha(C_TEXT, .85f * capA), where);
    for (int s = 0; s < marks; ++s) {
        const bool got = s <= t.tier;
        QuestDiamond(capX + cw + 18 + 14 * float(s), cy - 38, 4, got ? QuestCol(t.looks[s], capA, 1.08f) : Tint(12, 12, 18, .7f * capA),
                     QuestCol(t.looks[s], (got ? 1.f : .5f) * capA), got ? 0.f : 1.2f);
    }
    // the quest's name; the last stage gets a faint halo
    const float nq = Ease(Clamp01((T - .15f) / .45f)), zoom = 1.05f - .05f * nq;
    if (t.last) SpacedHalo(bold_, 32, cx, cy - 6, Tint(255, 214, 150, .22f * nq * k), t.name, 10, zoom, 2.5f);
    SpacedAt(bold_, 32, cx, cy - 6, Alpha(IM_COL32(240, 224, 190, 255), nq * k), t.name, 10, zoom);
    // the reward: its glyph and name in its rarity colour, a soft light behind on arrival
    const char* reward = t.text[0] ? t.text : t.reward;
    const float rq = Clamp01((T - .35f) / .4f), ra = rq * k;
    const float rw = TextW(bold_, 21, reward), glyph = t.look == QuestLook::Boost || t.plain || !*reward ? 0.f : 28.f;
    const float rx = cx - (rw + glyph) / 2 + glyph, ry = cy + 32;
    if (rq > 0 && !t.failed) SoftDot(cx, ry, 220, QuestCol(t.look, .22f * (1 - Smooth((T - .35f) / 1.4f)) * k));
    if (glyph > 0) QuestGlyph(t.look, rx - 16, ry - 1, 21, t.failed ? .6f * ra : ra);
    TextMid(bold_, 21, rx, ry, t.failed ? Alpha(C_COST, ra) : QuestCol(t.look, ra), reward);
    if (t.note[0]) TextMid(body_, 16, cx, ry + 26, Alpha(C_DIM, ra), t.note, .5f);
}

void AbyssUI::DrawQuestPanel(const QuestBoard& board, float a) {
    const int count = std::clamp(board.count, 0, board.extended?int(questFx_.size()):12);
    const QuestSpan& at = questPanelAt_;
    const bool edge = at.r >= kQuestR - 1;
    const float slide = edge ? (1 - Ease(questPanelT_)) * 40 : 0.f;
    const float R = at.r + slide, L = R - kQuestPanelW;
    const float h = QuestPanelHeight(board.quests, count), top = at.bottom - h;
    const bool squeeze = QuestSqueeze(board.quests, count);
    const float bandL = L - kQuestPanelFade, bandR = edge ? kW + slide : R + kQuestEndFade + 2;
    QuestBand(bandL, top, bandR - bandL, h, .95f * a, .5f, kQuestPanelFade, edge ? 0.f : kQuestEndFade);
    Spaced(bold_, 26, L, top + 30 - 14, Alpha(C_GOLD, a), "任务", 12);
    {
        const char* key = board.key ? board.key : "J";
        const float lw = TextW(body_, 19, "收起"), kw = TextW(bold_, 19, key) + 20;
        KeyCap(key, R - lw - 10 - kw, top + 30, .9f * a);
        TextMid(body_, 19, R, top + 30, Alpha(C_TEXT, .85f * a), "收起", 1);
    }
    Img("MENU_In_Line_00", L - 20, top + 52, R - L + 20, 4, Tint(255, 255, 255, .5f * a));
    float y = top + kQuestPanelHead;
    for (int i = 0; i < count; ++i) {
        const QuestView& q = board.quests[i];
        // name and where it stands; the rule and what it gives or costs now
        TextMid(bold_, 22, L, y + 14, Alpha(C_GOLD, a), q.name);
        if (q.tiers > 0 && q.done >= q.tiers) TextMid(body_, 20, R, y + 14, Alpha(C_GOLD, a), "已完成", 1);
        else if (q.tiers > 0) {
            char num[48];
            if (q.bank) sprintf_s(num, "%d", q.count);
            else if (q.clock) QuestCountText(q, q.count, num, false); else sprintf_s(num, "%d / %d", q.count, q.tier[q.done].goal);
            const float nw = TextW(bold_, 20, num);
            TextMid(bold_, 20, R, y + 14, Alpha(C_TEXT, a), num, 1);
            if (!q.state || !*q.state) TextMid(body_, 18, R - nw - 10, y + 14, Alpha(C_DIM, a), q.measure, 1);
        }
        TextMid(body_, 18, L, y + 42, Alpha(C_DIM, a), q.rule);
        if (q.tag && *q.tag) TextMid(body_, 18, R, y + 42, Alpha(q.tagCost ? C_COST : C_BOOST, .95f * a), q.tag, 1);
        const float itemH = QuestItemH(q, squeeze);
        if (itemH < kQuestPanelItem) {
            y += itemH;
            if (i < count - 1) Img("MENU_In_Line_00", L, y - 12, R - L, 3, Tint(255, 255, 255, .22f * a));
            continue;
        }
        // the stages in one row: goal, reward; paid ones full colour, the current one ringed, later ones faint
        float x = L + 6;
        const float cy = y + 72;
        QuestRun runs[kQuestMaxTiers];
        const int nr = QuestRuns(q, runs);
        float gap = 26;
        {   //  (嘉豪之路 1000..27000): narrow the gaps when the row would run past R
            float w = 0;
            for (int r = 0; r < nr; ++r) {
                const QuestTierView& tv = q.tier[runs[r].last];
                char goal[24];
                QuestRunGoal(q, runs[r], goal);
                w += 14 + TextW(bold_, 19, goal) + 8 + (tv.look != QuestLook::Boost && !tv.plain ? 25 : 0) + TextW(body_, 19, QuestChip(tv));
            }
            const float room = R - (L + 6);
            if (nr > 1 && w + gap * float(nr - 1) > room) gap = std::max(10.f, (room - w) / float(nr - 1));
        }
        for (int r = 0; r < nr; ++r) {
            const QuestTierView& tv = q.tier[runs[r].last];
            const bool got = q.done > runs[r].last, cur = q.done >= runs[r].first && q.done <= runs[r].last;
            const float fa = got || cur ? a : .5f * a;
            QuestDiamond(x, cy, 5, got ? QuestCol(tv.look, a, 1.08f) : Tint(12, 12, 18, .85f * a),
                         QuestCol(tv.look, (cur ? 1.f : .5f) * a), got ? 0.f : 1.3f);
            x += 14;
            char goal[24];
            QuestRunGoal(q, runs[r], goal);
            TextMid(bold_, 19, x, cy, Alpha(got || cur ? C_TEXT : C_DIM, a), goal);
            x += TextW(bold_, 19, goal) + 8;
            if (tv.look != QuestLook::Boost && !tv.plain) { QuestGlyph(tv.look, x + 10, cy - 1, 19, fa); x += 25; }
            const char* chip = QuestChip(tv);
            TextMid(body_, 19, x, cy, QuestCol(tv.look, fa), chip);
            x += TextW(body_, 19, chip) + gap;
        }
        y += kQuestPanelItem;
        if (i < count - 1) Img("MENU_In_Line_00", L, y - 12, R - L, 3, Tint(255, 255, 255, .22f * a));
    }
}
