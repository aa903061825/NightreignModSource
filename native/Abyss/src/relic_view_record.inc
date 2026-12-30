// 记录: 查看's second page. The emblems
// and the name stay; under them one player's 记录 (what the expedition gave and took, newest first, by day) in place of the
// 能力值 and the sockets. Tabs 全部 / 潜在能力 / 装备 / 道具 / 失去 (← →, a click); the list scrolls with the wheel, ↑ ↓ or the
// stick (held: it steps on). The pages: LB / RB ([ ]) or a click on one; ~ opens 查看 on 遗物, L on 记录 (the page's own
// key again closes it). At the hub L shows 记录 alone, yours (the party is gone). A teammate's 记录 is what their Core sent
// (recordOf); the names are the game's, drawn the 记录 way (recordName: AbyssUI's atlas) on this page's canvas.
// (Was its own panel on L, abyss_record_ui.inc; the same rows.)
//  the 潜在能力 that 天赋, 遗物, 地图恩惠 gave stand in
// groups of their own under the days and are not counted; one another 潜在能力 brought says 连带获得.
namespace training { const char* AbilityInfo(uint32_t goods, const char* name); }   // training_ui.cpp
namespace {
constexpr int kRecTabs = 5;
const char* const kRecTabName[kRecTabs] = {"全部", "潜在能力", "装备", "道具", "失去"};
constexpr float kRecTop = kViewStatY - 4, kRecTabsH = 46, kRecPitch = 38, kRecDayH = 40, kRecBottom = kViewFootY - 26;
constexpr float kRecR = kViewR - 22;   // the rows' right end (the scroll mark beside it)
// a 潜在能力's text in a tip beside its row, the row
// under the mouse or the keys' row (↑ ↓ walk the rows); none when the text only says the name again
const char* RecordInfo(const RecordRow& r) {
    if (r.lost || r.kind != RecordKind::Power) return nullptr;
    if ((r.item >> 28) == 0xEu) {   //  地图恩惠 (favor_text.h)
        const auto* f = favor_text::Find(r.item & 0x0FFFFFFFu);
        return f && *f->info ? f->info : nullptr;
    }
    return training::AbilityInfo((r.item >> 28) == 4 ? (r.item & 0x0FFFFFFFu) : 0u, r.name);
}
//  a 潜在能力's numbers. One that is only a number has it beside its name; the others
// have theirs as lines (label, text) under the tip's text
const ability_values::Card* RecordValues(const RecordRow& r) {
    return !r.lost && r.kind == RecordKind::Power && (r.item >> 28) == 4 ? ability_values::Find(r.item & 0x0FFFFFFFu) : nullptr;
}
int RecordLines(const RecordRow& r) { const auto* v = RecordValues(r); return v ? v->lineN : 0; }
// what the copies held come to (every row of the group, whatever gave it); none with fewer than two
struct RecordSum { int copies = 0, n = 0; const char* label[4] = {}; std::string text[4]; };
RecordSum RecordNow(const RecordBoard& b, const RecordRow& r) {
    RecordSum out;
    const auto* v = RecordValues(r);
    if (!v || !v->group) return out;
    ability_values::Sum s[4];
    const int n = std::min<int>(v->partN, 4);
    for (int i = 0; i < b.count; ++i) {
        const auto* o = RecordValues(b.rows[i]);
        if (!o || o->group != v->group) continue;
        const int c = std::max(1, b.rows[i].count);
        out.copies += c;
        for (int k = 0; k < std::min<int>(n, o->partN); ++k) s[k].Take(o->Parts()[k], c);
    }
    if (out.copies < 2) return out;
    for (int k = 0; k < n; ++k) {
        const auto& p = v->Parts()[k];
        const bool counted = *p.unit == ' ' && std::strcmp(p.unit, " 秒") != 0;   // 支, 条: English has no word for it
        out.label[k] = p.label;
        out.text[k] = p.sign + ability_values::Number(s[k].Value(p)) + (counted && nri::Language() == nri::Lang::En ? "" : abyss_i18n::Tr(p.unit));
    }
    out.n = n;
    return out;
}
bool RecordIn(const RecordRow& r, int tab) {
    switch (tab) {
    case 1: return !r.lost && r.kind == RecordKind::Power;
    case 2: return !r.lost && r.kind == RecordKind::Gear;
    case 3: return !r.lost && r.kind == RecordKind::Item;
    case 4: return r.lost;
    default: return true;
    }
}
// A row's group: a day (0..2), then the sources. 开局自带: a row of an older Core (no source) in the record's first
// seconds, before any 潜在能力 could be taken
enum : int { kRecTree = 3, kRecRelic, kRecStart, kRecFavor, kRecOther, kRecGroups };
int RecordGroup(const RecordRow& r) {
    if (r.lost || r.kind != RecordKind::Power) return std::min<int>(r.day, 2);
    if ((r.item >> 28) == 0xEu) return kRecFavor;
    if (r.from >= 3 && r.from <= 5) return r.from == 3 ? kRecTree : r.from == 4 ? kRecRelic : kRecOther;
    return !r.from && !r.day && r.sec <= 10 ? kRecStart : std::min<int>(r.day, 2);
}
Rgb RecordRgb(int tier) {
    switch (tier) {
    case 1: return {104, 164, 250};
    case 2: return {182, 126, 252};
    case 3: return {242, 192, 88};
    default: return {226, 218, 198};
    }
}
// the kind's native glyph `px` wide as seen, light with a hint of the rarity (the 任务 list's look)
void RecordGlyph(RecordKind kind, int tier, float cx, float cy, float px, float a) {
    const char* name = kind == RecordKind::Gear ? "MENU_MenuIcon_40052" : kind == RecordKind::Power ? "MENU_MenuIcon_40103" : "MENU_MenuIcon_40070";
    const float fill = kind == RecordKind::Gear ? .87f : kind == RecordKind::Power ? .66f : .62f;
    const Sprite& t = g.sp->Get(name);
    if (!t) return;
    const float s = px / fill / float(t.w);
    const Rgb c = RecordRgb(tier);
    ImgCentered(name, cx + 1.5f, cy + 2, s, Tint(0, 0, 0, .6f * a));
    ImgCentered(name, cx, cy, s, Tint(std::min(255, 120 + int(c.r) / 2), std::min(255, 120 + int(c.g) / 2), std::min(255, 120 + int(c.b) / 2), a));
}
void RecordClock(int sec, char (&out)[16]) { sec = std::max(0, sec); sprintf_s(out, "%d:%02d", sec / 60, sec % 60); }
const char* RecordHead(int group) {
    static const char* const k[kRecGroups] = {"第一天", "第二天", "最终日", "天赋", "遗物", "开局自带", "地图恩惠", "其他"};
    return k[std::clamp(group, 0, kRecGroups - 1)];
}
}  // namespace

void RelicUI::RelicKey() {
    if (!visible_ || closing_) { Open(); return; }
    if (view_ && viewTab_ == 2 && !recordOnly_) { ViewPage(0); return; }
    Close();
}
void RelicUI::RecordKey() {
    if (!visible_ || closing_) { Open(true); return; }
    if (!view_) return;   // the hub's full page: its own keys
    if (viewTab_ != 2) ViewPage(2); else Close();
}
void RelicUI::ViewPage(int p) {   // the tree line's page switch (遗物 / 天赋) with 记录 as the third
    if (p == viewTab_) return;
    viewTab_ = p; tabFade_ = 0; viewHover_ = -1; treeFocus_ = -1; mapHover_ = -1; pickHover_ = -1;
    if (viewRow_ > 0) viewRow_ = 0;
    if (Picking()) pickFocus_ = std::max(0, PickOn());
    if (viewKeys_ && viewRow_ >= 0 && viewTab_ == 1) { treeFocus_ = 0; treeKeys_ = true; }
    Emit(AbyssUiCue::PageSwitch);
}
float RelicUI::RecordNameAt(const char* n, float x, float cy, float px, ImU32 col, float maxW) {
    return recordName ? recordName(g.dl, g.off, g.s, n, x, cy, px, col, maxW) : 0.f;
}

void RelicUI::InputViewRecord(const UiInput& in, ImVec2 m) {
    int t = recTab_ + int(in.right) - int(in.left);
    if (in.click)
        for (int k = 0; k < kRecTabs; ++k)
            if (Hit(m, recTabX_[k] - 8, kRecTop, recTabW_[k] + 16, kRecTabsH)) t = k;
    t = (t + kRecTabs) % kRecTabs;
    if (t != recTab_) { recTab_ = t; recScroll_ = recScrollTo_ = 0; recFocus_ = 0; Emit(AbyssUiCue::Navigate); }
    if (in.mouseMoved || in.wheel || in.click) recKeys_ = false;
    int move = int(in.down) - int(in.up);
    const int held = in.upHeld == in.downHeld ? 0 : in.upHeld ? -1 : 1;
    if (held != recHoldDir_) { recHoldDir_ = held; recHoldAt_ = time_ + .38f; }
    else if (held && time_ >= recHoldAt_) { recHoldAt_ = time_ + .06f; move += held; }
    if (move && recCount_ > 0) {   // the first press takes the row under the mouse (else the top one in sight); the list follows
        const int to = recKeys_ ? std::clamp(recFocus_ + move, 0, recCount_ - 1) : recHover_ >= 0 ? recHover_ : recTop_;
        if (!recKeys_ || to != recFocus_) Emit(AbyssUiCue::Navigate);
        recFocus_ = to; recKeys_ = true;
    }
    recScrollTo_ = std::clamp(recScrollTo_ - float(in.wheel) * 3 * kRecPitch, 0.f, std::max(0.f, recContent_ - recArea_));
}

void RelicUI::DrawViewRecord(float a) {
    const Member& p = party_[std::clamp(member_, 0, int(party_.size()) - 1)];
    const RecordBoard* b = recordOf ? recordOf(p.steam) : nullptr;
    const uint32_t serial = b ? b->serial : 0;
    if (p.steam != recWho_ || serial != recSerial_) {   // another player / a new expedition: back to the top
        recWho_ = p.steam; recSerial_ = serial; recScroll_ = recScrollTo_ = recDebug_; recFocus_ = 0;
    }
    recScroll_ += (recScrollTo_ - recScroll_) * (1 - std::exp(-16.f * dt_));
    if (std::fabs(recScrollTo_ - recScroll_) < .3f) recScroll_ = recScrollTo_;
    const float L = kViewX, R = kRecR, top = kRecTop;
    const int n = b && b->rows ? std::max(0, b->count) : 0;

    // ---- tabs: name and how many; the chosen one bright with a gold rule under it
    int counts[kRecTabs] = {};
    for (int i = 0; i < n; ++i)
        for (int t = 1; t < kRecTabs; ++t)
            if (RecordIn(b->rows[i], t) && RecordGroup(b->rows[i]) < kRecTree) counts[t] += std::max(1, b->rows[i].count);
    const float ty = top + kRecTabsH * .5f;
    float x = L;
    for (int t = 0; t < kRecTabs; ++t) {
        const bool on = t == recTab_, hov = !on && Hit(mouse_, x - 8, top, recTabW_[t] + 16, kRecTabsH);
        char num[16] = "";
        if (t > 0 && counts[t] > 0) sprintf_s(num, "%d", counts[t]);
        const float nw = TextW(body_, 21, kRecTabName[t]), cw = num[0] ? 6 + TextW(bold_, 18, num) : 0.f;
        recTabX_[t] = x; recTabW_[t] = nw + cw;
        TextMid(body_, 21, x, ty, Alpha(on || hov ? C_TEXT : C_DIM, a), kRecTabName[t]);
        if (num[0]) TextMid(bold_, 18, x + nw + 6, ty, Alpha(t == 4 ? C_COST : on ? C_GOLD : C_DIM, (on ? 1.f : .8f) * a), num);
        if (on) g.dl->AddRectFilled(g.P(x, ty + 16), g.P(x + nw + cw, ty + 18), Alpha(C_GOLD, .9f * a));
        x += nw + cw + 30;
    }
    Rule(L, top + kRecTabsH + 2, kViewW, .5f * a);

    // ---- the rows, newest first, a line where the day changes; then what the other sources gave, a line for each
    const float listTop = top + kRecTabsH + 10, listBot = kRecBottom;
    recArea_ = listBot - listTop;
    float content = 0;
    int last = -1;
    recOrder_.clear();
    for (int i = n - 1; i >= 0; --i)
        if (RecordIn(b->rows[i], recTab_)) recOrder_.push_back({RecordGroup(b->rows[i]), i});
    // the days as they come (newest first), the sources behind them in their own order
    std::stable_sort(recOrder_.begin(), recOrder_.end(), [](const auto& p, const auto& q) {
        return std::max(p.first, kRecTree - 1) < std::max(q.first, kRecTree - 1); });
    for (const auto& o : recOrder_) {
        if (o.first != last) { content += kRecDayH; last = o.first; }
        content += kRecPitch;
    }
    if (content > recArea_) content += 14;   // the last row clear of the list's fade
    recContent_ = content; recCount_ = int(recOrder_.size());
    const float most = std::max(0.f, content - recArea_);
    recScrollTo_ = std::min(recScrollTo_, most); recScroll_ = std::min(recScroll_, most);
    if (content <= 0) { TextMid(body_, 21, (L + kViewR) * .5f, listTop + 60, Alpha(C_DIM, a), "暂无", .5f); return; }
    g.dl->PushClipRect(g.P(L - 30, listTop), g.P(kViewR + 30, listBot), true);
    float y = listTop - recScroll_;
    last = -1;
    int lastSec = -1;   // a burst (several things in the same second) shows its time once
    auto edge = [&](float cy) { return Clamp01((cy - listTop) / 30) * Clamp01((listBot - cy) / 30); };   // rows fade at the list's ends
    const bool inList = mouse_.x >= L - 20 && mouse_.x <= kViewR && mouse_.y >= listTop && mouse_.y < listBot;
    recFocus_ = std::clamp(recFocus_, 0, std::max(0, recCount_ - 1));
    int k = 0, hover = -1, firstIn = -1;
    const RecordRow* tip = nullptr;
    float tipY = 0;
    for (; k < recCount_; ++k) {
        const int group = recOrder_[k].first;
        const RecordRow& r = b->rows[recOrder_[k].second];
        bool dayLine = false;
        if (group != last) {
            last = group; lastSec = -1; dayLine = true;
            if (y + kRecDayH > listTop - 4 && y < listBot) {
                const float cy = y + kRecDayH * .5f + 4, dw = TextW(body_, 19, RecordHead(group)), da = a * edge(cy);
                TextMid(body_, 19, L, cy, Alpha(C_GOLD, .85f * da), RecordHead(group));
                Img("MENU_In_Line_00", L + dw + 14, cy - 1, R - L - dw - 14, 3, Tint(255, 255, 255, .22f * da));
            }
            y += kRecDayH;
        }
        const bool burst = r.sec == lastSec;
        lastSec = r.sec;
        if (firstIn < 0 && y >= listTop - 4) firstIn = k;
        if (inList && mouse_.y >= y && mouse_.y < y + kRecPitch) hover = k;
        if (recKeys_ && k == recFocus_) {   // the keys' row stays in sight, with its day line when it opens the day
            const float at = y - listTop + recScroll_, from = at - (dayLine ? kRecDayH : 0);
            if (from < recScrollTo_) recScrollTo_ = std::max(0.f, from);
            else if (at + kRecPitch > recScrollTo_ + recArea_) recScrollTo_ = at + kRecPitch - recArea_;
        }
        if (y + kRecPitch > listTop - 4 && y < listBot) {
            const float cy = y + kRecPitch * .5f;
            const float ea = a * edge(cy), ra = r.lost ? .55f * ea : ea;
            const char* info = (recKeys_ ? k == recFocus_ : k == hover) ? RecordInfo(r) : nullptr;
            const bool more = info || ((recKeys_ ? k == recFocus_ : k == hover) && (RecordLines(r) || RecordNow(*b, r).n));
            if (recKeys_ ? k == recFocus_ : more) {   // the row looked at: a faint band, a gold rule under it
                Rect(L - 12, y + 3, R + 6, y + kRecPitch - 3, Tint(255, 255, 255, .045f * ea));
                Img("MENU_In_Line_00", L - 4, y + kRecPitch - 4, R - L + 8, 2, Tint(236, 210, 150, .55f * ea));
            }
            if (more) { tip = &r; tipY = y; }
            char t[16] = "";   // what the run began with has no time
            if (group < kRecTree || group > kRecStart) RecordClock(r.sec, t);
            const float tw = t[0] ? TextW(bold_, 18, t) : 0.f;
            if (!burst && t[0]) TextMid(bold_, 18, R, cy, Alpha(C_DIM, .8f * ea), t, 1);
            float right = t[0] ? R - tw - 18 : R;
            if (r.lost && recTab_ != 4) {
                TextMid(body_, 19, right, cy, Alpha(C_COST, ea), "失去", 1);
                right -= TextW(body_, 19, "失去") + 14;
            }
            if (!r.lost && r.from == 2) {
                TextMid(body_, 18, right, cy, Alpha(C_DIM, .85f * ea), "连带获得", 1);
                right -= TextW(body_, 18, "连带获得") + 14;
            }
            RecordGlyph(r.kind, r.tier, L + 12, cy, 21, ra);
            char cnt[16] = "";
            if (r.count > 1) sprintf_s(cnt, "×%d", r.count);
            const auto* val = RecordValues(r);
            const float vw = val && val->value ? 10 + TextW(bold_, 19, val->value) : 0.f;
            const float cw = (cnt[0] ? 8 + TextW(bold_, 19, cnt) : 0.f) + vw, nx = L + 34;
            const ImU32 col = r.lost ? Alpha(C_DIM, ea) : Col(RecordRgb(r.tier), ea);
            const float nw = RecordNameAt(r.name, nx, cy, 21, col, right - nx - cw);
            if (vw > 0) TextMid(bold_, 19, nx + nw + 10, cy, Alpha(C_TEXT, .9f * ra), val->value);
            if (cnt[0]) TextMid(bold_, 19, nx + nw + vw + 8, cy, Alpha(vw > 0 ? C_DIM : C_TEXT, .9f * ra), cnt);
        }
        y += kRecPitch;
    }
    g.dl->PopClipRect();
    recHover_ = hover; recTop_ = std::max(0, firstIn);
    if (content > recArea_) {   // where the view sits in the list
        const float tx = kViewR - 3, th = std::max(28.f, recArea_ * recArea_ / content);
        const float t0 = listTop + (recArea_ - th) * Clamp01(recScroll_ / (content - recArea_));
        g.dl->AddRectFilled(g.P(tx, listTop), g.P(tx + 2, listBot), Tint(255, 255, 255, .1f * a));
        g.dl->AddRectFilled(g.P(tx, t0), g.P(tx + 2, t0 + th), Alpha(C_GOLD, .6f * a));
    }
    // the tip: on the page's open side (left of the list), level with its row, as 遗物's line tips (DrawTips)
    const int tipKey = tip ? int(tip - b->rows) : -1;
    if (tipKey != recTipPrev_) { recTipPrev_ = tipKey; recTipT_ = 0; } else recTipT_ += dt_;
    if (tip && (recKeys_ || recTipT_ > .2f || debugMouse_.x >= 0)) {
        const float k = debugMouse_.x >= 0 ? 1.f : recKeys_ ? Clamp01(recTipT_ / .1f) : Clamp01((recTipT_ - .2f) / .12f);
        const char* info = RecordInfo(*tip);
        const float w = kTipW, pad = kTipPad, iw = w - 2 * pad;
        const auto* val = RecordValues(*tip);
        const int vn = RecordLines(*tip);
        const float lh = 19 * 1.45f, textH = info ? float(Wrap(body_, 20, info, iw).size()) * 20 * 1.45f : 0.f;
        float labelW = 0, valH = 0;   // the labels share a column, the texts wrap in the rest
        const RecordSum now = RecordNow(*b, *tip);
        const bool each = now.n > 1;   // 目前 of several numbers: a row for each, under one with how many copies
        for (int i = 0; i < vn; ++i) labelW = std::max(labelW, TextW(body_, 19, val->Lines()[i].label));
        for (int i = 0; each && i < now.n; ++i) labelW = std::max(labelW, TextW(body_, 19, now.label[i]));
        labelW = std::min(labelW + 22, iw * .45f);
        for (int i = 0; i < vn; ++i) valH += std::max<float>(1, float(Wrap(body_, 19, val->Lines()[i].text, iw - labelW).size())) * lh + 3;
        const float gap = info && vn ? 22.f : 0.f, nowH = !now.n ? 0.f : (info || vn ? 22.f : 0.f) + 21 * 1.45f + (each ? now.n * (lh + 3) : 0.f);
        const float h = pad + 40 + textH + gap + valH + nowH + pad - 6;
        const float x = std::max(16.f, L - 36 - w);
        const float ty = std::clamp(tipY + kRecPitch * .5f - pad - 14, 16.f, kFooterY - 14 - h);
        Rect(x + 6, ty + 6, x + w - 6, ty + h - 6, Tint(6, 6, 14, .94f * k * a));
        Panel(x, ty, w, h, k * a, 1);
        RecordNameAt(tip->name, x + pad, ty + pad + 12, 22, Col(RecordRgb(tip->tier), k * a), iw);
        Rule(x + pad, ty + pad + 30, iw, .7f * k * a);
        if (tip && val && val->value) TextMid(bold_, 21, x + w - pad, ty + pad + 12, Alpha(C_TEXT, .95f * k * a), val->value, 1);
        if (info) Text(body_, 20, x + pad, ty + pad + 42, Alpha(C_TEXT, .92f * k * a), info, 0, iw);
        float vy = ty + pad + 42 + textH + gap;
        if (gap > 0) Rule(x + pad, vy - 12, iw, .35f * k * a);
        for (int i = 0; i < vn; ++i) {
            const auto& l = val->Lines()[i];
            Text(body_, 19, x + pad, vy, Alpha(C_GOLD, .9f * k * a), l.label, 0, labelW);
            Text(body_, 19, x + pad + labelW, vy, Alpha(C_TEXT, .92f * k * a), l.text, 0, iw - labelW);
            vy += std::max<float>(1, float(Wrap(body_, 19, l.text, iw - labelW).size())) * lh + 3;
        }
        if (now.n) {   // 目前: all the copies together, how many at the right
            if (info || vn) { vy += 22; Rule(x + pad, vy - 12, iw, .35f * k * a); }
            const float cy = vy + 21 * .72f;
            char n[16]; sprintf_s(n, "×%d", now.copies);
            TextMid(body_, 19, x + pad, cy, Alpha(C_GOLD, .9f * k * a), "目前");
            if (!each) {
                const std::string one = *now.label[0] ? abyss_i18n::Tr(now.label[0]) + " " + now.text[0] : now.text[0];
                TextMid(bold_, 21, x + pad + std::max(labelW, TextW(body_, 19, "目前") + 22), cy, Alpha(C_TEXT, k * a), one.c_str());
            }
            TextMid(bold_, 18, x + w - pad, cy, Alpha(C_DIM, k * a), n, 1);
            vy += 21 * 1.45f;
            for (int i = 0; each && i < now.n; ++i, vy += lh + 3) {
                const float py = vy + 19 * .72f;
                TextMid(body_, 19, x + pad, py, Alpha(C_TEXT, .8f * k * a), now.label[i]);
                TextMid(bold_, 20, x + pad + labelW, py, Alpha(C_TEXT, k * a), now.text[i].c_str());
            }
        }
    }
}
