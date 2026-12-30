//  查看: 遗物 / 天赋 pages, and 选角 (included at the end of relic_ui.cpp, for its drawing helpers).
//.
//   选角 (the native HeroSelectDialog): the 查看 key opens 查看 there too. On your own row the 能力值 give way to cards: the
//   hero's five 器皿 (遗物 page) or its 天赋预设 (天赋 page; 当前 first when the build at open was none of them, so taking a
//   preset never loses it). Core sends the room your relics (TLoadout) and your tree (TTree, tree_share.h) on change.


//   - the 天赋 page draws the 天赋树 page's own map (YongyeUI::DrawMapLent) under a legend of the four branches; the node under
//     the mouse / keys lights its path and shows its card beside it, where the 天赋树 page puts its tip.
//   - a card under the mouse (or the keys) shows below what it holds: that vessel's relics / that preset's tree. A click or
//     Enter takes it. Vessel cards: the cup, its name, its sockets; preset cards: points, a bar of the four branches, what is
//     picked.
//   - on your own 选角 row ← → always move along the cards; [ ] (LB / RB) or an emblem switch players.

namespace {
constexpr Rgb kArmRgb[4] = {{232, 194, 124}, {138, 180, 240}, {178, 150, 242}, {142, 208, 164}};   // yongye_ui.cpp kStarTint
bool SameTree(int h, const yongye::Build& a, const yongye::Build& b) {
    for (int j = yongye::HeroFrom(h); j < yongye::HeroTo(h); ++j) if (a.v[j] != b.v[j]) return false;
    return true;
}
const char* PickName(const yongye::Build& b, int id) {
    const yongye::Choice* c = yongye::ChoiceIn(yongye::kDefs[id]);
    return c ? c->opts[std::clamp(b.Pick(id), 0, c->count - 1)].name : "";
}
int BranchPts(int h, const yongye::Build& b, int br) {
    int t = 0;
    for (int j = yongye::HeroFrom(h); j < yongye::HeroTo(h); ++j) if (yongye::kSlots[j].arm == br && b.v[j]) t += yongye::Cost(yongye::DefIn(h, b, j), b.v[j]);
    return t;
}
// what a build picked, as the cards and the legend say it: 技艺 form, 绝招, 能力 (the ones the hero has)
std::string PickedLine(int h, const yongye::Build& b) {
    std::string s;
    auto add = [&](const char* n) { if (n && *n) { if (!s.empty()) s += " · "; s += n; } };
    if (yongye::kFormRoot[h] >= 0) add(PickName(b, yongye::kFormRoot[h]));
    add(yongye::UltOption(h, b.Ult(h)).name);
    if (yongye::kPassRoot[h] >= 0) add(PickName(b, yongye::kPassRoot[h]));
    return s;
}
// the 天赋 page: the legend's two rows, then the map down to the foot
constexpr float kLegendY = 300, kLegendH = 32, kMapTop = kLegendY + 2 * kLegendH - 4, kMapBottom = 930;
constexpr float kMapL = 1176 - 40, kMapR = 1176 + 690 + 44;   // kViewX / kViewR, past them into the shade and to the screen's edge
}  // namespace

void RelicUI::SetHeroSelect(bool on, int hero) {
    if (!on && !worldMap_) keyHintT_ = 0;
    select_ = on; selectHero_ = on ? hero : -1;
    SetCoreHero(coreRaw_);
}
void RelicUI::SetWorldMap(bool on) { if (!on && !select_) keyHintT_ = 0; worldMap_ = on; }
//the bottom right corner:; a button under 准备完毕:
// then of two prompts in the native look:
//   - 选角: the 查看 key in the look of the native prompts (F:确定 1:切换显示 M:…: a navy square key, a light rim, ":" and
//     the words; measured off the screen), centred under 准备完毕, which does not move (a fixed x after that row was not:
//It names our key, so it follows 设置; the native row's own key can only be the map key (select_fmg.ps1
//     renamed that entry 遗物与天赋 and gSelectMapKey makes it open 查看) — . Hover and a click
//     open 查看 too (PollInput hands the mouse over while the hint is up; the game still gets it).
//   - in a run, the native map (WorldMapDialog: the teammates on it) has ":查看队友" in the bottom right corner, on the same
//     row. Not a click there (the map takes the mouse).
//   Hidden while a pad was used last (no button opens 查看 in a run; at 选角 the native row shows View for it).
void RelicUI::FrameKeyHint(const UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    if (in.padUsed) keyHintPad_ = true;
    else if (in.keyUsed || in.mouseMoved || in.click || in.wheel) keyHintPad_ = false;
    keyHintT_ += std::min(dt, .1f);
    const float a = Clamp01((keyHintT_ - (select_ ? .5f : .2f)) / .3f);   // after the screen's own fade in
    if (keyHintPad_ || a <= 0 || !dl) return;
    Begin(dl, sp_, screen);
    const ImVec2 m = debugMouse_.x >= 0 ? debugMouse_ : ToVirtual(in.mouse);
    constexpr float kBox = 33, kPx = 33;   // the native row: 33 px keys, its words as tall as ours at 33
    const char* label = select_ ? ":遗物与天赋" : ":查看队友";
    const char* key = KeyName(binds_[BindOpen]);
    const float bw = std::max(kBox, TextW(body_, 28, key) + 14), lw = TextW(body_, kPx, label), w = bw + 3 + lw;
    //选角: centred under 准备完毕 (x 151.5..541, y 523..575 in a 2560x1440 frame); the map: the bottom right corner on the native prompts' row (y 1045.5)
    const float x = select_ ? 346 - w / 2 : 1894 - w, kCy = select_ ? 606.f : 1045.5f;
    const bool hov = select_ && Hit(m, x - 8, kCy - kBox / 2 - 6, w + 16, kBox + 12);
    g.dl->AddRectFilled(g.P(x, kCy - kBox / 2), g.P(x + bw, kCy + kBox / 2), Tint(24, 32, 62, .9f * a), 2 * g.s);
    g.dl->AddRect(g.P(x, kCy - kBox / 2), g.P(x + bw, kCy + kBox / 2), Tint(176, 190, 220, (hov ? 1.f : .85f) * a), 3 * g.s, 0, 2.f * g.s);
    TextMid(body_, 28, x + bw / 2, kCy, Tint(226, 228, 236, a), key, .5f);
    TextMid(body_, kPx, x + bw + 3 + 1.5f, kCy + 1.5f, Tint(0, 0, 0, .6f * a), label);
    TextMid(body_, kPx, x + bw + 3, kCy, hov ? Tint(255, 255, 255, a) : Tint(226, 226, 232, a), label);
    if (hov && in.click && bound_ && !visible_) Open();
}

// ---------------------------------------------------------------- 选角: 器皿 / 天赋预设
bool RelicUI::Picking() const {
    if (!select_ || !view_ || party_.empty()) return false;
    return viewTab_ != 2 && party_[std::clamp(member_, 0, int(party_.size()) - 1)].steam == 0 && (viewTab_ == 0 || yy_);   //  not on 记录
}
int RelicUI::PickCount() const {
    return viewTab_ == 0 ? kVesselCount : yongye::kPresets + (treeKeep_ && treeKeepHero_ == coreHero_ ? 1 : 0);
}
int RelicUI::PickOn() const {
    if (viewTab_ == 0) return vessel_[coreHero_];
    if (!yy_) return -1;
    const int off = PickCount() - yongye::kPresets, p = yy_->PresetOf(coreHero_);
    if (p >= 0) return p + off;
    return off && SameTree(coreHero_, yy_->progress.build[coreHero_], *treeKeep_) && YongyeUI::SameDeck(yy_->deckOut[coreHero_], deckKeep_) ? 0 : -1;
}
int RelicUI::PickLook() const {
    if (!Picking()) return -1;
    const int k = pickHover_ >= 0 ? pickHover_ : viewKeys_ && viewRow_ < 0 ? pickFocus_ : -1;
    return k >= 0 && k < PickCount() && k != PickOn() ? k : -1;
}
float RelicUI::PickW() const { const int n = PickCount(); return (kViewW - (n - 1) * kCardGap) / n; }
float RelicUI::PickX(int k) const { return kViewX + k * (PickW() + kCardGap); }
void RelicUI::UsePick(int k) {
    if (!Picking() || k < 0 || k >= PickCount() || k == PickOn()) return;
    const int h = coreHero_;
    if (viewTab_ == 0) {
        if (!ReqOk(Req(relic_api::OpVessel, h, k, 0, nullptr, 0))) return;
    } else {
        const int off = PickCount() - yongye::kPresets;
        if (k < off) { if (!yy_->UseBuild(h, *treeKeep_, &deckKeep_)) { Toast("夜烬等级不足", true); Emit(AbyssUiCue::LayerLimit); return; } }
        else if (!yy_->presets[h][k - off].used) { Toast(std::string(YongyeUI::PresetDefault(k - off)) + "为空", true); Emit(AbyssUiCue::LayerLimit); return; }
        else if (!yy_->UsePreset(h, k - off)) { Toast("夜烬等级不足", true); Emit(AbyssUiCue::LayerLimit); return; }
        ShareTree();
    }
    Emit(AbyssUiCue::Confirm);
    PollPeers(true);
}
void RelicUI::DrawViewPick(float a) {
    const int n = PickCount(), on = PickOn(), h = coreHero_, off = viewTab_ == 1 ? n - yongye::kPresets : 0, look = PickLook();
    const bool keys = viewKeys_ && viewRow_ < 0;
    const float w = PickW(), y = kViewStatY, ch = kCardH, pulse = .7f + .25f * std::sin(time_ * 3.2f);
    for (int k = 0; k < n; ++k) {
        const float x = PickX(k), cx = x + w * .5f;
        const bool cur = k == on, seen = k == look, lit = cur || seen;
        // in use: the 装备 page's lit vessel and a gold gem on its top edge (dimmer while another is looked at);
        // looked at (mouse / keys): a bright frame, what it holds below
        Rect(x, y, x + w, y + ch, Tint(12, 10, 22, (cur ? .9f : seen ? .84f : .58f) * a));
        if (cur) LitFrame(x, y, w, ch, Tint(255, 255, 255, (look >= 0 ? .5f : keys ? pulse : .95f) * a));
        else Bezel(x, y, w, ch, Tint(255, 255, 255, (seen ? (keys ? pulse : .9f) : .2f) * a));
        if (cur) { Glow(cx, y, 22, 10, kCoreGold, .3f * a); Diamond(cx, y, 5.5f, Col(kCoreGold, a)); }
        const float ta = (lit ? 1.f : .6f) * a;
        if (viewTab_ == 0) {   // the cup, its name, its sockets (filled = a relic in it; the diamond = 核心遗物)
            DrawVessel(h, k, cx, y + 31, 50, ta);
            DrawVesselName(h, k, cur ? bold_ : body_, 17, cx, y + 66, Alpha(lit ? C_TEXT : C_DIM, a), w - 12, .5f);
            float px = cx - 41;
            const float py = y + 86;
            for (int s = 0; s < 6; ++s) {
                if ((vesselHas_[k] >> s) & 1) Rect(px, py - 4, px + 8, py + 4, Col(kColorRgb[kAny], ta));
                else Outline(px, py - 4, 8, 8, Col(kColorRgb[kAny], .5f * ta), 1.1f);
                px += 11;
            }
            Diamond(px + 6, py, 5, Col(kCoreGold, ((vesselHas_[k] >> kCore) & 1 ? 1.f : .22f) * ta));
            continue;
        }
        // 天赋: its name and points, a bar of the four branches, what it picked (narrow cards, 5 预设: the points
        // under the bar, the name the whole width; what it picked shows below for the one looked at)
        const bool keep = k < off, narrow = w < 130;
        const yongye::Build* b = keep ? treeKeep_.get() : yy_->presets[h][k - off].used ? &yy_->presets[h][k - off].build : nullptr;
        const float nameW = w - 28 - (b && !narrow ? TextW(body_, 17, "99 点") + 6 : 0.f);
        if (keep) TextMid(cur ? bold_ : body_, 20, x + 14, y + 24, Alpha(lit ? C_TEXT : C_DIM, a), "当前");
        else DrawTreePresetName(h, k - off, cur ? bold_ : body_, 20, x + 14, y + 24, Alpha(lit ? C_TEXT : C_DIM, a), nameW);
        if (!b) { TextMid(body_, 17, cx, y + 62, Alpha(C_DIM, .7f * a), "空", .5f); continue; }
        int pts[4], total = 0;
        for (int br = 0; br < 4; ++br) total += pts[br] = BranchPts(h, *b, br);
        char t[16]; sprintf_s(t, "%d 点", total);
        if (narrow) TextMid(body_, 17, x + 14, y + 74, Alpha(lit ? C_GOLD : C_DIM, a), t);
        else TextMid(body_, 17, x + w - 12, y + 24, Alpha(lit ? C_GOLD : C_DIM, a), t, 1);
        const float bx0 = x + 14, bx1 = x + w - 14, by = y + 46;
        Rect(bx0, by, bx1, by + 5, Tint(40, 36, 60, .8f * a));
        float bx = bx0;
        for (int br = 0; br < 4 && total; ++br) {
            const float bw = (bx1 - bx0) * pts[br] / total;
            if (bw > 0) Rect(bx, by, bx + bw - (bw > 3 ? 1.5f : 0), by + 5, Col(kArmRgb[br], .9f * ta));
            bx += bw;
        }
        if (!narrow) TextMid(body_, 16, x + 14, y + 74, Alpha(C_TEXT, .8f * ta), Clip(body_, 16, PickedLine(h, *b).c_str(), w - 26).c_str());
    }
    if (viewTab_ == 0) Rule(kViewX, kViewListY - 16, kViewW, .8f * a);
}

// ---------------------------------------------------------------- 遗物 / 天赋
void RelicUI::DrawViewTabs(float a) {
    static const char* const kName[3] = {"遗物", "天赋", "记录"};   //  记录
    viewTabW_[0] = viewTabW_[1] = viewTabW_[2] = 0;
    if (recordOnly_) {   // at the hub: 记录 alone, no keys
        const float w = TextW(bold_, 24, kName[2]);
        TextMid(bold_, 24, kViewR - w, kViewPeerY, Col(kCoreGold, a), kName[2]);
        return;
    }
    const char* kl = padHints_ ? PadKey("LT") : "Z";
    const char* kr = padHints_ ? PadKey("RT") : "C";
    const float wr = std::max(TextW(bold_, 16, kr) + 16, 26.f), wl = std::max(TextW(bold_, 16, kl) + 16, 26.f);
    float x = kViewR - wr;
    KeyCap(bold_, kr, x, kViewPeerY, .7f * a, 16);
    x -= 16;
    for (int t = 2; t >= 0; --t) {
        const float w = TextW(bold_, 24, kName[t]);
        x -= w;
        viewTabX_[t] = x; viewTabW_[t] = w;
        const bool on = t == viewTab_, hov = Hit(mouse_, x - 8, kViewPeerY - 26, w + 16, 52);
        if (on) {
            Glow(x + w * .5f, kViewPeerY, w * .9f, 20, kCoreGold, .14f * a);
            g.dl->AddRectFilledMultiColor(g.P(x - 6, kViewPeerY + 19), g.P(x + w * .5f, kViewPeerY + 21), Col(kCoreGold, 0), Col(kCoreGold, .85f * a),
                                          Col(kCoreGold, .85f * a), Col(kCoreGold, 0));
            g.dl->AddRectFilledMultiColor(g.P(x + w * .5f, kViewPeerY + 19), g.P(x + w + 6, kViewPeerY + 21), Col(kCoreGold, .85f * a), Col(kCoreGold, 0),
                                          Col(kCoreGold, 0), Col(kCoreGold, .85f * a));
        }
        TextMid(bold_, 24, x, kViewPeerY, on ? Col(kCoreGold, a) : Alpha(hov ? C_TEXT : C_DIM, a), kName[t]);
        x -= t ? 26 : 0;
    }
    KeyCap(bold_, kl, x - 16 - wl, kViewPeerY, .7f * a, 16);
}

// your build now; the teammates' from Core (tree_share.h), read again when their seq moves
void RelicUI::PollTreePeers() {
    for (Member& m : party_) {
        if (m.steam || !yy_) continue;
        if (!m.tree) m.tree = std::make_shared<yongye::Build>();
        *m.tree = yy_->progress.build[m.hero];
        m.treeHero = m.hero; m.treePreset = yy_->PresetOf(m.hero); m.treeOther = false;
    }
    if (!treePeers_) return;
    static relic_api::TreePeer p[5];
    const uint32_t n = std::min<uint32_t>(reinterpret_cast<relic_api::TreePeersFn>(treePeers_)(p, 5), 5);
    for (Member& m : party_) {
        if (!m.steam) continue;
        const relic_api::TreePeer* t = nullptr;
        for (uint32_t i = 0; i < n; ++i) if (p[i].steam == m.steam) t = &p[i];
        if (!t) { m.tree.reset(); m.treeOther = false; m.treeSeq = 0; continue; }
        if (m.tree && t->seq == m.treeSeq) continue;
        yongye::Build b{};
        int hero = -1, preset = -1;
        const auto got = tree_share::Unpack(t->blob, std::min<uint32_t>(t->size, relic_api::kTreeBlob), hero, preset, b);
        m.treeSeq = t->seq; m.treeOther = got == tree_share::Got::Other;
        if (got == tree_share::Got::Ok) { m.tree = std::make_shared<yongye::Build>(b); m.treeHero = hero; m.treePreset = preset; }
        else m.tree.reset();
    }
}

// Pump (every 0.5 s): your hero's build to Core when it changed (Core sends it to the room, and again every few seconds)
void RelicUI::ShareTree() {
    if (!yy_ || !treeShare_) return;
    const unsigned long long now = GetTickCount64();
    uint8_t buf[relic_api::kTreeBlob];
    const uint32_t n = tree_share::Pack(coreHero_, yy_->PresetOf(coreHero_), yy_->progress.build[coreHero_], buf, sizeof buf);
    if (n == treeSent_.size() && (!n || !memcmp(buf, treeSent_.data(), n)) && now - treeShareAt_ < 10000) return;
    treeSent_.assign(buf, buf + n); treeShareAt_ = now;
    reinterpret_cast<relic_api::TreeShare>(treeShare_)(buf, n);
}

// what the 天赋 page draws: the player's build, or on your own 选角 row the preset looked at
const yongye::Build* RelicUI::TreeShown(const Member& m, int& hero) const {
    hero = m.treeHero;
    const int k = m.steam == 0 && viewTab_ == 1 && yy_ ? PickLook() : -1;
    if (k < 0) return m.tree && m.treeHero >= 0 && m.treeHero < yongye::kHeroCount ? m.tree.get() : nullptr;
    static const yongye::Build kNone{};
    const int off = PickCount() - yongye::kPresets;
    hero = coreHero_;
    if (k < off) return treeKeep_.get();
    return yy_->presets[coreHero_][k - off].used ? &yy_->presets[coreHero_][k - off].build : &kNone;
}
void RelicUI::LayoutTree(const Member& m) {
    arms_.clear(); treeOrder_.clear();
    int h = -1;
    const yongye::Build* bp = TreeShown(m, h);
    if (!bp) return;
    const yongye::Build& b = *bp;
    const int from = yongye::HeroFrom(h), to = yongye::HeroTo(h);
    for (int br = 0; br < yongye::kBranchCount; ++br) {
        ArmRow r; r.arm = br;
        const char* sub = br == 0 ? yongye::UltOption(h, b.Ult(h)).name
                        : br == 1 ? (yongye::kFormRoot[h] >= 0 ? PickName(b, yongye::kFormRoot[h]) : yongye::kHeroes[h].skill)
                        : br == 2 ? (yongye::kPassRoot[h] >= 0 ? PickName(b, yongye::kPassRoot[h]) : yongye::kHeroes[h].passive) : "";
        r.head = std::string(yongye::kBranchNames[br]) + (sub && *sub ? std::string(" · ") + sub : std::string());
        r.pts = BranchPts(h, b, br);
        arms_.push_back(r);
        for (int id = from; id < to; ++id) {   // ↑ ↓ walk the lit nodes on the map, branch by branch
            if (yongye::kSlots[id].arm != br || yongye::IsInfo(id) || yongye::InPanel(id) || !b.v[id]) continue;
            if (yongye::FormOk(b, id) && yongye::UltOk(b, id) && yongye::PassOk(b, id)) treeOrder_.push_back(id);
        }
    }
}
void RelicUI::DrawViewTree(float a) {
    if (party_.empty()) return;
    const Member& m = party_[std::clamp(member_, 0, int(party_.size()) - 1)];
    LayoutTree(m);
    int h = -1;
    const yongye::Build* b = TreeShown(m, h);
    if (!b || !yy_) {
        TextMid(body_, 22, kViewX + kViewW * .5f, kViewListY + 120, Alpha(C_DIM, a), m.treeOther ? "天赋树版本不同" : "暂无数据", .5f);
        return;
    }
    // the four branches: what each picked, its points
    const float cw = (kViewW - 24) * .5f;
    for (int i = 0; i < int(arms_.size()); ++i) {
        const ArmRow& r = arms_[i];
        const float x = kViewX + (i & 1) * (cw + 24), cy = kLegendY + (i >> 1) * kLegendH;
        const Rgb c = kArmRgb[r.arm];
        Diamond(x + 6, cy, 5, Col(c, (r.pts ? 1.f : .35f) * a));
        char pts[16]; sprintf_s(pts, "%d", r.pts);
        const float pw = TextW(bold_, 18, pts);
        TextMid(body_, 19, x + 20, cy, Col(Mix(c, {255, 255, 255}, .4f), (r.pts ? 1.f : .55f) * a), Clip(body_, 19, r.head.c_str(), cw - 34 - pw).c_str());
        TextMid(bold_, 18, x + cw, cy, Alpha(r.pts ? C_GOLD : C_DIM, a), pts, 1);
    }
    Rule(kViewX, kMapTop - 6, kViewW, .5f * a);
    const int look = mapHover_ >= 0 ? mapHover_ : treeKeys_ && treeFocus_ >= 0 && treeFocus_ < int(treeOrder_.size()) ? treeOrder_[treeFocus_] : -1;
    yy_->DrawMapLent(h, *b, kMapL, kMapTop, kMapR, kMapBottom, look, time_, a);
    if (look >= 0) yy_->DrawMapTipLent(h, *b, look, kMapL, kMapTop, kMapR, kMapBottom, a);   // its card beside it, as on the 天赋树 page
}
void RelicUI::InputTree(const UiInput& in, ImVec2 m) {
    const int n = int(treeOrder_.size());   // as the last frame laid them out
    const bool onPick = Picking() && viewRow_ < 0;
    if (in.up || in.down) {
        if (in.down) {
            if (onPick || !treeKeys_) { viewRow_ = 0; treeFocus_ = n ? (treeKeys_ ? std::clamp(treeFocus_, 0, n - 1) : 0) : -1; treeKeys_ = n > 0; }
            else treeFocus_ = n ? (treeFocus_ + 1) % n : -1;
        } else if (treeKeys_ && treeFocus_ > 0) treeFocus_ -= 1;
        else if (Picking()) { viewRow_ = -1; treeKeys_ = false; }
        else if (n) { treeFocus_ = treeKeys_ ? n - 1 : 0; treeKeys_ = true; }
        viewKeys_ = true;
        Emit(AbyssUiCue::Navigate);
    }
    mapHover_ = -1;
    if (!yy_ || party_.empty() || !Hit(m, kMapL, kMapTop, kMapR - kMapL, kMapBottom - kMapTop)) return;
    int h = -1;
    const yongye::Build* b = TreeShown(party_[std::clamp(member_, 0, int(party_.size()) - 1)], h);
    if (!b) return;
    mapHover_ = yy_->NodeAtLent(h, *b, kMapL, kMapTop, kMapR, kMapBottom, m);
    if (mapHover_ >= 0 && in.mouseMoved) treeKeys_ = false;
}
