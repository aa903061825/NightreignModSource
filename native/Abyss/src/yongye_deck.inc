// ============================================================  潜在能力卡池: cards the player takes out of the orbs
// (). Left the tabs, right the cards of the tab in view; one press takes a card
// out or puts it back. At least kKeep[side] stay on each side (purple orbs, gold orbs); blue and stat cards are not listed.
namespace {
constexpr int kDeckOther = 8, kDeckRed = 9, kDeckGone = 10;
struct DeckTab { int id; const char* name; };
constexpr DeckTab kDeckTabs[] = {{0, "近战"}, {1, "远程"}, {2, "技艺与绝招"}, {3, "异常状态"}, {4, "生存"}, {5, "额外特效"}, {7, "跳跃攻击"},
                                 {kDeckOther, "其他"}, {kDeckRed, "负面效果"}, {kDeckGone, "已移出"}};
constexpr int kDeckTabN = int(std::size(kDeckTabs));
constexpr const char* kDeckOrb[2] = {"紫球", "金球"};
ImU32 DeckColour(int rarity) { return rarity == 3 ? IM_COL32(236, 196, 104, 255) : rarity == 9 ? IM_COL32(226, 84, 76, 255) : IM_COL32(176, 118, 240, 255); }
const yongye_deck::Text* DeckMore(uint32_t goods) { for (const auto& t : yongye_deck::kMore) if (t.goods == goods) return &t; return nullptr; }
const char* DeckName(uint32_t goods) { if (const auto* t = DeckMore(goods)) return t->name; const char* s = training::AbilityName(goods); return s ? s : ""; }
const char* DeckInfo(uint32_t goods) { if (const auto* t = DeckMore(goods)) return t->info; const char* s = training::AbilityInfo(goods, nullptr); return s ? s : ""; }
void DeckRing(float x, float cy, float r, ImU32 col, float w) { g.dl->AddQuad(g.P(x, cy - r), g.P(x + r, cy), g.P(x, cy + r), g.P(x - r, cy), col, w * g.s); }
int DeckCols(int n) { return n > 22 ? 3 : 2; }
int DeckDown(int n) { return std::max((n + DeckCols(n) - 1) / DeckCols(n), 1); }   // cards in a column
}   // namespace
int YongyeUI::DeckTabCount() { return kDeckTabN; }
bool YongyeUI::DeckNode(int id) const { return id >= 0 && !strcmp(D(id).name, "潜在能力卡池"); }
int YongyeUI::DeckLeft(int gold) const {   // how many more may go
    int n = -yongye_deck::kKeep[gold];
    for (const auto& c : yongye_deck::kCards) n += c.gold == gold && (c.heroes >> heroView_ & 1) && !DeckOut(c.goods);
    return std::max(n, 0);
}
int YongyeUI::DeckCards(int tab, int* out) const {
    if (tab == kDeckGone) { std::copy(deckGone_.begin(), deckGone_.end(), out); return int(deckGone_.size()); }
    int n = 0;
    for (int i = 0; i < int(std::size(yongye_deck::kCards)) && n < kDeckMax; ++i) {
        const auto& c = yongye_deck::kCards[i];
        if ((c.heroes >> heroView_ & 1) && (tab == kDeckOther ? !c.cats : tab == kDeckRed ? c.rarity == 9 : (c.cats >> tab & 1) != 0)) out[n++] = i;
    }
    return n;
}
void YongyeUI::DeckShow(int row) {   // that tab; 已移出 keeps its list while it is in view, so a card put back can be taken out again
    flyRow_ = row; deckRow_ = 0; deckGone_.clear();
    for (int i = 0; i < int(std::size(yongye_deck::kCards)); ++i)
        if (const auto& c = yongye_deck::kCards[i]; (c.heroes >> heroView_ & 1) && DeckOut(c.goods)) deckGone_.push_back(i);
}
ImVec4 YongyeUI::DeckCell(const FlyGeo& L, int k, int n) const {
    const int rows = DeckDown(n);
    const float w = (L.pane - 14 - 36) / DeckCols(n);
    return {L.x + L.w + 18 + (k / rows) * w, L.y + 12 + kDeckHead + (k % rows) * kDeckRowH, w, kDeckRowH};
}
ImVec4 YongyeUI::DeckAll(const FlyGeo& L) const {   // 全部放回, in the header of 已移出
    return {L.x + L.w + 34 + TextW(bold_, 27, "已移出") + 26, L.y + 12 + (kDeckHead - 8 - kDeckAllH) * .5f, kDeckAllW, kDeckAllH};
}
float YongyeUI::DeckHeight() const {
    size_t lines = 1; int rows = 1;
    for (const auto& t : kDeckTabs) {
        int ids[kDeckMax]; if (t.id == kDeckGone) continue;
        const int n = DeckCards(t.id, ids); rows = std::max(rows, DeckDown(n));
        for (int k = 0; k < n; ++k) if (const char* s = DeckInfo(yongye_deck::kCards[ids[k]].goods); *s) lines = std::max(lines, Wrap(body_, kDeckPx, s, kDeckW - 72).size());
    }
    deckLines_ = int(lines);
    return std::max(kDeckHead + kDeckTabN * kDeckTabH + 14, kDeckHead + rows * kDeckRowH + 60 + lines * kDeckLine + 12);
}
void YongyeUI::DeckToggle(uint32_t goods) {
    const auto* c = std::find_if(std::begin(yongye_deck::kCards), std::end(yongye_deck::kCards), [&](const auto& k) { return k.goods == goods; });
    auto& out = deckOut[heroView_];
    if (const auto it = std::find(out.begin(), out.end(), goods); it != out.end()) { out.erase(it); Save(); Emit(AbyssUiCue::Confirm); return; }
    if (!DeckLeft(c->gold)) {
        char b[80]; sprintf_s(b, "%s至少保留 %d 张", kDeckOrb[c->gold], yongye_deck::kKeep[c->gold]);
        Toast(b, true); Emit(AbyssUiCue::LayerLimit); deckFull_ = 0; deckFullSide_ = c->gold;
        return;
    }
    out.push_back(goods); Save(); Emit(AbyssUiCue::Cancel);
}
bool YongyeUI::InputDeck(const UiInput& in, ImVec2 m, ImVec2 mo, const FlyGeo& L, bool inside) {
    int ids[kDeckMax]; const int tab = kDeckTabs[flyRow_].id, n = DeckCards(tab, ids);
    deckHot_ = false; flyHover_ = -1;
    if (Hit(m, L.x, L.rowY, L.w, kDeckTabN * L.rowH)) flyHover_ = std::clamp(int((m.y - L.rowY) / L.rowH), 0, kDeckTabN - 1);
    int hit = -1;
    for (int k = 0; k < n && hit < 0; ++k) if (const ImVec4 c = DeckCell(L, k, n); Hit(m, c.x, c.y, c.z, c.w)) hit = k;
    const ImVec4 all = DeckAll(L);
    deckAllHot_ = tab == kDeckGone && !deckOut[heroView_].empty() && Hit(m, all.x, all.y, all.z, all.w);
    deckHot_ = hit >= 0;
    if (in.mouseMoved && inside) {
        if (hit >= 0) { if (deckRow_ != hit) Emit(AbyssUiCue::Navigate); deckRow_ = hit; }
        flyKeys_ = false; deckKeys_ = hit >= 0;
    }
    auto restore = [&] { if (deckOut[heroView_].empty()) return; deckOut[heroView_].clear(); Save(); Emit(AbyssUiCue::Confirm); };
    if (in.click) {
        if (deckAllHot_) { restore(); return true; }
        if (hit >= 0) { deckRow_ = hit; DeckToggle(yongye_deck::kCards[ids[hit]].goods); return true; }
        if (flyHover_ >= 0) { if (flyHover_ != flyRow_) { DeckShow(flyHover_); Emit(AbyssUiCue::Navigate); } return true; }
        if (inside) return true;
        const bool owner = FlyOwnerHit(mo);
        CloseFly();
        if (owner) Emit(AbyssUiCue::Cancel);
        return owner;
    }
    if (inside && (in.wheel || in.rclick)) return true;
    if (!(in.up || in.down || in.left || in.right || in.confirm || in.back || in.reset)) return inside;
    flyKeys_ = true;
    if (in.reset) { if (tab == kDeckGone) restore(); return true; }
    if (!deckKeys_) {   // on the tabs
        if (in.back) { CloseFly(); Emit(AbyssUiCue::Cancel); return true; }
        if (in.up || in.down) { DeckShow((flyRow_ + (in.up ? kDeckTabN - 1 : 1)) % kDeckTabN); Emit(AbyssUiCue::Navigate); }
        else if ((in.right || in.confirm) && n) { deckKeys_ = true; deckRow_ = 0; Emit(AbyssUiCue::Navigate); }
        return true;
    }
    const int rows = DeckDown(n), was = deckRow_;
    if (!n || in.back || (in.left && deckRow_ < rows)) { deckKeys_ = false; Emit(in.back ? AbyssUiCue::Cancel : AbyssUiCue::Navigate); return true; }
    if (in.confirm) { DeckToggle(yongye_deck::kCards[ids[deckRow_]].goods); return true; }
    if (in.up) deckRow_ = (deckRow_ + n - 1) % n;
    if (in.down) deckRow_ = (deckRow_ + 1) % n;
    if (in.left) deckRow_ -= rows;
    if (in.right && deckRow_ / rows < (n - 1) / rows) deckRow_ = std::min(deckRow_ + rows, n - 1);
    if (deckRow_ != was) Emit(AbyssUiCue::Navigate);
    return true;
}
void YongyeUI::DrawDeck(float a) {
    if (flyPaneH_ < 0) flyPaneH_ = DeckHeight();
    const FlyGeo L = FlyLayout();
    ScaleAt scaled(L.x, L.y, L.k);
    const float k0 = Ease(flyT_ / .14f), fa = k0 * a, dy = -(1 - k0) * 8, x = L.x, y = L.y + dy;   // dy: the window sliding in
    MistPanel(x, y, L.w + L.pane, L.h, fa, NodeTint(flyTarget_), time_, 1.3f);
    DrawNode(flyTarget_, x + 50, y + 12 + (kDeckHead - 8) * .5f, 56, fa, false);
    TextMid(bold_, 26, x + 90, y + 12 + (kDeckHead - 8) * .5f, Alpha(C_TEXT, fa), D(flyTarget_).name);
    Rule(x + 16, L.rowY + dy - 8, L.w - 32, fa);
    char b[64];
    for (int r = 0; r < kDeckTabN; ++r) {
        const float ry = L.rowY + dy + r * L.rowH, cy = ry + L.rowH * .5f;
        const bool on = r == flyRow_;
        if (on) {
            g.dl->AddRectFilledMultiColor(g.P(x + 10, ry + 4), g.P(x + L.w - 10, ry + L.rowH - 4), Tint(190, 150, 80, .24f * fa),
                                          Tint(190, 150, 80, 0), Tint(190, 150, 80, 0), Tint(190, 150, 80, .24f * fa));
            Rect(x + 10, ry + 8, x + 13, ry + L.rowH - 8, Alpha(C_GOLD, .95f * fa));
        }
        if (flyHover_ == r || (on && flyKeys_ && !deckKeys_)) Cursor(x + 8, ry + 2, L.w - 16, L.rowH - 4, Tint(170, 140, 255, .75f * fa), 40);
        TextMid(bold_, 22, x + 34, cy, Alpha(on ? Col({240, 220, 170}, 1) : C_TEXT, fa), kDeckTabs[r].name);
        if (kDeckTabs[r].id == kDeckGone)
            if (int n = 0; (std::for_each(std::begin(yongye_deck::kCards), std::end(yongye_deck::kCards), [&](const auto& c) { n += (c.heroes >> heroView_ & 1) && DeckOut(c.goods); }), n)) {
                sprintf_s(b, "%d", n); TextMid(body_, 21, x + L.w - 28, cy, Alpha(on ? C_GOLD : C_DIM, fa), b, 1);
            }
    }
    // the cards of the tab in view
    int ids[kDeckMax]; const int tab = kDeckTabs[flyRow_].id, n = DeckCards(tab, ids), at = std::clamp(deckRow_, 0, std::max(n - 1, 0));
    const float px = x + L.w + 2, w = L.pane - 14, hcy = y + 12 + (kDeckHead - 8) * .5f;
    TextMid(bold_, 27, px + 32, hcy, Alpha(C_TEXT, fa), kDeckTabs[flyRow_].name);
    float rx = px + w - 26;   // 可移出 紫球 8 金球 5, laid from the right
    for (int s = 1; s >= 0; --s) {
        const int left = DeckLeft(s);
        const float hit = deckFullSide_ == s && deckFull_ < .6f ? 1 - deckFull_ / .6f : 0.f;   // it just said no
        const ImU32 oc = DeckColour(s ? 3 : 2);
        sprintf_s(b, "%d", left);
        TextMid(bold_, 24, rx, hcy, hit > 0 ? Alpha(C_COST, fa) : Alpha(left ? oc : C_DIM, fa), b, 1); rx -= TextW(bold_, 24, "00") + 6;
        TextMid(body_, 20, rx, hcy, Alpha(left ? C_TEXT : C_DIM, fa), kDeckOrb[s], 1); rx -= TextW(body_, 20, kDeckOrb[s]) + 14;
        Diamond(rx, hcy, 5, Alpha(oc, (left ? 1.f : .4f) * fa)); rx -= 26;
    }
    TextMid(body_, 20, rx, hcy, Alpha(C_DIM, fa), "可移出", 1);
    if (tab == kDeckGone && !deckOut[heroView_].empty()) {
        ImVec4 r = DeckAll(L); r.y += dy;
        Plate(r.x, r.y, r.z, r.w, fa);
        if (deckAllHot_) Cursor(r.x - 3, r.y - 3, r.z + 6, r.w + 6, Tint(170, 140, 255, .9f * fa), 40);
        const std::string key = padHints_ ? padname::Line("Y", padSony_) : "R";
        const float nw = TextW(bold_, 21, "全部放回"), kw = TextW(body_, 17, key.c_str()), gx = r.x + (r.z - nw - 10 - kw) * .5f;
        TextMid(bold_, 21, gx, r.y + r.w * .5f, Alpha(deckAllHot_ ? C_TEXT : C_GOLD, fa), "全部放回");
        TextMid(body_, 17, gx + nw + 10, r.y + r.w * .5f, Tint(196, 186, 160, (deckAllHot_ ? .9f : .62f) * fa), key.c_str());
    }
    Rule(px + 16, y + 12 + kDeckHead - 8, w - 32, fa);
    if (!n) { TextMid(body_, 22, px + w * .5f, y + 12 + kDeckHead + 120, Alpha(C_DIM, fa), "暂无", .5f); return; }
    for (int k = 0; k < n; ++k) {
        const auto& c = yongye_deck::kCards[ids[k]];
        const ImVec4 r = DeckCell(L, k, n);
        const float cy = r.y + dy + r.w * .5f, dx = r.x + 22;
        const bool gone = DeckOut(c.goods), focus = k == at && (deckKeys_ || deckHot_);
        if (focus) Cursor(r.x + 2, r.y + dy + 1, r.z - 4, r.w - 2, Tint(170, 140, 255, .8f * fa), 36);
        const ImU32 rc = DeckColour(c.rarity), oc = DeckColour(c.gold ? 3 : 2);
        if (gone) DeckRing(dx, cy, 6, Alpha(rc, .6f * fa), 1.2f);
        else { Diamond(dx, cy, 8, Alpha(rc, .28f * fa)); Diamond(dx, cy, 5, Alpha(rc, fa)); }
        if (c.rarity == 9) DeckRing(dx, cy, 10, Alpha(oc, (gone ? .4f : .85f) * fa), 1.2f);   // red ones: the ring says which orb
        const std::string name = Clip(body_, kDeckPx, DeckName(c.goods), r.z - 56);
        TextMid(body_, kDeckPx, r.x + 42, cy, Alpha(gone ? Col({128, 122, 134}, 1) : focus ? C_TEXT : Col({206, 200, 190}, 1), fa), name.c_str());
        if (gone) Line(r.x + 40, cy + 1, r.x + 44 + TextW(body_, kDeckPx, name.c_str()), cy + 1, Tint(150, 142, 160, .8f * fa), 1.3f);
    }
    const auto& c = yongye_deck::kCards[ids[at]];
    float yy = y + L.h - 12 - (60 + deckLines_ * kDeckLine);   // at the bottom, the same place for every tab
    Rule(px + 16, yy, w - 32, .8f * fa);
    TextMid(bold_, 23, px + 32, yy + 31, Alpha(DeckColour(c.rarity), fa), Clip(bold_, 23, DeckName(c.goods), w - 200).c_str());
    TextMid(body_, 20, px + w - 26, yy + 31, Alpha(DeckColour(c.gold ? 3 : 2), .9f * fa), kDeckOrb[c.gold], 1);
    yy += 52;
    for (const std::string& s : Wrap(body_, kDeckPx, DeckInfo(c.goods), kDeckW - 72)) { TextDraw(body_, kDeckPx, px + 32, yy, Alpha(Col({212, 206, 224}, 1), fa), s.c_str()); yy += kDeckLine; }
}
