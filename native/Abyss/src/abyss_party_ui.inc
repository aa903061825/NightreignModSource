// 永夜 party room on the settings screen (included by abyss_ui.cpp; uses its draw helpers).
// Host: teammates' suggestions sit on the bars as avatar pins; X 采纳 / V 驳回 on the focused row.
// Teammate: sees the host's live values and cursor; ← → suggests a value, X 附议, R 撤回, F 催房主.
namespace {
using abyss_party::Member;
using abyss_party::Verdict;
constexpr float kBubbleLife = 3.6f, kVerdictLife = 1.5f, kPokeLife = 1.8f, kWithdrawLife = 2.f, kReactLife = 2.6f;
constexpr Rgb kMemberPalette[5] = {{120, 214, 196}, {236, 140, 168}, {240, 178, 98}, {136, 186, 252}, {196, 160, 255}};
constexpr ImU32 C_HOST = IM_COL32(232, 200, 130, 255);
// ImGui sizes a font by ascent+descent; NotoSerifSC's em is 1000 of 1437 units, so a name strip drawn
// by Windows at em E matches UI text of size E / 0.696.
constexpr float kUiEmPerPx = 1000.f / 1437.f;

// x of value v on a row's bar (same cell geometry as DrawList); an exact cell edge is the end of the filled cell.
float BarX(const abyss::Option& o, float v, float bx, float bw) {
    auto walk = [](float c, int n, float x0, float cw, float gap, float dir) {
        if (c <= 0) return x0;
        int j = int(std::floor(c)); float f = c - j;
        if (j >= n) { j = n - 1; f = 1; }
        else if (f < .001f && j > 0) { --j; f = 1; }
        return x0 + dir * (j * (cw + gap) + f * cw);
    };
    if (o.boostCap > 0) {
        const float mid = bx + bw / 2, hw = bw / 2 - 9, sg = 6;
        const int nb = CellsOf(o.boostCap), nw = CellsOf(o.cap);
        if (v < 0) return walk(-v / (float(o.boostCap) / nb), nb, mid - 9, (hw - sg * (nb - 1)) / nb, sg, -1);
        if (v > 0) return walk(v / (float(o.cap) / nw), nw, mid + 9, (hw - sg * (nw - 1)) / nw, sg, 1);
        return mid;
    }
    const int n = IsSwitch(o) ? 1 : CellsOf(o.cap); const float gp = 7;
    return walk(v / (float(o.cap) / n), n, bx, (bw - gp * (n - 1)) / n, gp, 1);
}
// Cut to maxW with an ellipsis.
std::string Fit(ImFont* f, float px, const std::string& src, float maxW) {
    const std::string s = abyss_i18n::Tr(src);   //  i18n: cut the text that is drawn
    if (TextW(f, px, s.c_str()) <= maxW) return s;
    std::string out; const char* p = s.c_str();
    while (*p) {
        unsigned c = 0; const int n = ImTextCharFromUtf8(&c, p, nullptr); if (n <= 0) break;
        std::string next = out + std::string(p, size_t(n));
        if (TextW(f, px, (next + "…").c_str()) > maxW) break;
        out = next; p += n;
    }
    return out + "…";
}
float EaseBack(float t) { t = std::clamp(t, 0.f, 1.f); const float c = 1.9f; return 1 + (c + 1) * std::pow(t - 1, 3.f) + c * std::pow(t - 1, 2.f); }
}  // namespace

AbyssUI::PartyFx* AbyssUI::Fx(uint64_t id) {
    for (auto& f : partyFx_) if (f.id == id) return &f;
    for (auto& f : partyFx_) if (!f.id || !party || !party->Find(f.id)) { f = PartyFx{}; f.id = id; return &f; }
    return nullptr;
}

ImU32 AbyssUI::MemberColor(uint64_t id) const {
    if (!party) return C_GOLD;
    int k = 0;
    for (int i = 0; i < party->count; ++i) {
        const auto& m = party->members[i];
        if (m.id == id) return m.host ? C_HOST : Col(kMemberPalette[k % 5], 1);
        if (!m.host) ++k;
    }
    return C_DIM;
}

void AbyssUI::Avatar(const Member& m, float cx, float cy, float r, float a, float ring) { AvatarIn(m, cx, cy, r, a, ring, MemberColor(m.id)); }

void AbyssUI::AvatarIn(const Member& m, float cx, float cy, float r, float a, float ring, ImU32 mc) {
    if (a <= 0) return;
    dl_->AddCircleFilled(g.P(cx, cy), (r + 2) * s_, Tint(4, 4, 12, .92f * a), 40);
    if (m.avatar) dl_->AddImageRounded(m.avatar, g.P(cx - r, cy - r), g.P(cx + r, cy + r), {0, 0}, {1, 1}, Tint(255, 255, 255, a), r * s_);
    else {   // no picture yet: Steam's blank head-and-shoulders, in the member's colour
        const int R = int((mc >> IM_COL32_R_SHIFT) & 0xFF), G = int((mc >> IM_COL32_G_SHIFT) & 0xFF), B = int((mc >> IM_COL32_B_SHIFT) & 0xFF);
        dl_->AddCircleFilled(g.P(cx, cy), r * s_, Tint(R / 4, G / 4, B / 4, a), 40);
        dl_->PushClipRect(g.P(cx - r, cy - r), g.P(cx + r, cy + r), true);
        dl_->AddCircleFilled(g.P(cx, cy - r * .22f), r * .36f * s_, Tint(R, G, B, .85f * a), 32);
        dl_->AddCircleFilled(g.P(cx, cy + r * .95f), r * .72f * s_, Tint(R, G, B, .85f * a), 40);
        dl_->PopClipRect();
    }
    if (ring <= 0) return;
    if (r >= 18) {   // native ring with its three studs
        const float k = (r + 3) / 70.f;
        Img("MENU_FE_Magic_02", cx - 90 * k, cy - 90 * k, 180 * k, 180 * k, Alpha(mc, ring * a));
    } else dl_->AddCircle(g.P(cx, cy), (r + 1) * s_, Alpha(mc, ring * a), 40, 2 * s_);
}

// Once per frame while the screen is up: notice new suggestions, answers and pokes.
void AbyssUI::PartyTick(float dt) {
    partyClock_ += dt; pokeCooldown_ = std::max(0.f, pokeCooldown_ - dt);
    for (auto& f : partyFx_) { f.age += dt; f.verdictT += dt; f.pokeT += dt; f.withdrawT += dt; }
    if (!PartyOn()) return;
    const Member* host = party->Host();
    for (int i = 0; i < party->count; ++i) {
        const Member& m = party->members[i];
        PartyFx* f = Fx(m.id);
        if (!f) continue;
        const bool first = f->seenT <= 0;
        f->seenT += dt;
        if (first) {   // already there when the screen opened: show it, no fanfare
            f->serial = m.Suggesting() ? m.serial : 0; f->option = m.option; f->target = m.target;
            if (m.Suggesting()) f->base = layers[m.option];
            f->verdict = m.verdict; f->pokes = m.pokes; continue;
        }
        if (m.Suggesting() && m.serial != f->serial) {
            // Holding → only re-aims the same pin; a new row pops a new bubble.
            const bool sameRow = f->serial && f->option == m.option && f->age < kBubbleLife && f->verdict == Verdict::None;
            f->age = sameRow ? std::min(f->age, .3f) : 0;
            if (!sameRow) {
                f->hostSawAt = -1; f->base = layers[m.option];
                f->again = f->verdict == Verdict::Rejected && f->verdictOption == m.option && f->verdictT < 30;
            }
            f->serial = m.serial; f->option = m.option; f->target = m.target;
            if (!m.self && !sameRow) Emit(AbyssUiCue::Navigate);
        } else if (!m.Suggesting()) {
            if (f->serial && f->verdict == Verdict::None) {   // taken back while it waited
                f->withdrawT = 0; f->withdrawOption = f->option; f->withdrawTarget = f->target;
                f->withdrawQuip = abyss_party::Mix(f->serial ^ m.id);
            }
            f->serial = 0;
        }
        if (m.verdict != f->verdict) {
            if (m.verdict != Verdict::None && m.Suggesting()) {
                f->verdictT = 0; f->verdictOption = m.option; f->verdictTarget = m.target;
                if (m.self) Emit(m.verdict == Verdict::Accepted ? AbyssUiCue::Confirm : AbyssUiCue::Cancel);
            }
            f->verdict = m.verdict;
        }
        if (m.pokes != f->pokes) {
            if (m.pokes > f->pokes) {
                if (f->pokeT > 1.2f) f->pokeBurst = 0;
                f->pokeBurst += int(m.pokes - f->pokes); f->pokeT = 0;
                if (f->pokeBurst == 1) f->pokeQuip = abyss_party::Mix(m.id + m.pokes);
                if (!m.self) Emit(AbyssUiCue::LayerLimit);
            }
            f->pokes = m.pokes;
        }
        if (host && m.Pending() && host->focus == m.option && f->hostSawAt < 0 && f->age > .5f) f->hostSawAt = f->age;
    }
}

// Inside the settings screen's own input pass (dialog closed).
void AbyssUI::PartyInput(UiInput& in, const UiInput& raw, int hover, bool onButton) {
    const Member* self = party->Self();
    if (!self) return;
    const int cnt = kOptionCount;
    // Suggestions on one row, grouped by the value they ask for: most supporters first, then the newest.
    auto best = [&](int idx, bool others, int& target) {
        int n = 0; float age = 1e9f;
        for (int i = 0; i < party->count; ++i) {
            const Member& m = party->members[i];
            if (!m.Pending() || m.option != idx || (others && m.self)) continue;
            int k = 0; float youngest = 1e9f;
            for (int j = 0; j < party->count; ++j) {
                const Member& o = party->members[j];
                if (o.Pending() && o.option == idx && o.target == m.target && !(others && o.self)) {
                    ++k; if (const PartyFx* f = Fx(o.id)) youngest = std::min(youngest, f->age);
                }
            }
            if (k > n || (k == n && youngest < age)) { n = k; age = youngest; target = m.target; }
        }
        return n;
    };
    if (!client) {   // host: answer the suggestions on the focused row
        if (focus_ >= cnt || !(in.second || in.veto)) return;
        const int idx = focus_; int target = 0;
        if (!best(idx, false, target)) { Emit(AbyssUiCue::LayerLimit); in.second = in.veto = false; return; }
        if (in.second) {
            const int next = std::clamp(target, abyss::MinLayer(idx), abyss::MaxLayer(idx));
            if (next != layers[idx]) { layers[idx] = int8_t(next); fx_[idx] = 0; }
            Emit(AbyssUiCue::Confirm);
        } else Emit(AbyssUiCue::Cancel);
        for (int i = 0; i < party->count; ++i) {
            const Member& m = party->members[i];
            if (!m.Pending() || m.option != idx || (in.second && m.target != target)) continue;
            if (onVerdict) onVerdict(m.id, m.serial, in.second);
        }
        layerRepeat_.Reset(); in.second = in.veto = false;
        return;
    }
    // After the host confirmed, the button (and F) goes back to the native ready check; no pokes then.
    if (raw.commit || (onButton && raw.confirm) || (raw.click && hover == cnt)) {
        if (partyChosen) return;
        if (pokeCooldown_ <= 0 && onPoke) { onPoke(); pokeCooldown_ = .45f; }
        return;
    }
    if (focus_ >= cnt) { layerRepeat_.Reset(); return; }
    const int idx = focus_; const auto& o = abyss::kOptions[idx];
    const int current = layers[idx];
    const bool mine = self->Pending() && self->option == idx;
    const int base = mine ? self->target : current;
    if (raw.reset) {
        if (self->Pending() && onSuggest) { onSuggest(-1, 0, 0); Emit(AbyssUiCue::Cancel); }
        layerRepeat_.Reset(); return;
    }
    if (raw.second) {   // 附议: ask for what the most teammates already asked for here
        int target = 0;
        if (best(idx, true, target) && !(mine && self->target == target)) {
            uint64_t whom = 0;
            for (int i = 0; i < party->count && !whom; ++i) {
                const Member& m = party->members[i];
                if (!m.self && m.Pending() && m.option == idx && m.target == target) whom = m.seconded ? m.seconded : m.id;
            }
            if (onSuggest) onSuggest(idx, target, whom);
            Emit(AbyssUiCue::LayerChange);
        } else Emit(AbyssUiCue::LayerLimit);
        return;
    }
    const float rowTop = [&] {
        const auto& list = tabItems_[tab_]; const PageLayout L = MakeLayout(int(list.size()));
        return kRowTop + PosIn(list, idx) * L.pitch - scroll_;
    }();
    const PageLayout L = MakeLayout(int(tabItems_[tab_].size()));
    const bool ctlClick = raw.click && hover == idx;
    int next = base;
    if (IsSwitch(o)) {
        if (raw.left || raw.right || raw.coarseLeft || raw.coarseRight || raw.confirm || (ctlClick && mouseV_.x >= kListX + 270)) next = base ? 0 : 1;
        if (hover == idx && raw.wheel) next = raw.wheel > 0 ? 1 : 0;
        layerRepeat_.Reset();
    } else {
        int delta = 0;
        if (raw.left) delta -= raw.shift ? 5 : 1;
        if (raw.right) delta += raw.shift ? 5 : 1;
        if (raw.coarseLeft) delta -= 5;
        if (raw.coarseRight) delta += 5;
        const bool minus = Hit(mouseV_, kListX + kListW - 178, rowTop, 56, L.rowH), plus = Hit(mouseV_, kListX + kListW - 62, rowTop, 56, L.rowH);
        if (ctlClick) { if (minus) delta -= raw.shift ? 5 : 1; if (plus) delta += raw.shift ? 5 : 1; }
        if (hover == idx && raw.wheel) delta += raw.wheel;
        int direction = int(raw.rightHeld) - int(raw.leftHeld); bool fast = raw.shift;
        if (!direction && (raw.coarseLeftHeld || raw.coarseRightHeld)) { direction = int(raw.coarseRightHeld) - int(raw.coarseLeftHeld); fast = true; }
        if (!direction && raw.mouseHeld && hover == idx) direction = int(plus) - int(minus);
        delta += layerRepeat_.Tick(direction, idx, fast, dt_);
        next = base + delta;
    }
    if (next == base) return;
    next = std::clamp(next, abyss::MinLayer(idx), abyss::MaxLayer(idx));
    if (next == base) { if (cueClock_ - lastLimitCue_ >= .32f) { Emit(AbyssUiCue::LayerLimit); lastLimitCue_ = cueClock_; } return; }
    if (onSuggest) onSuggest(next == current ? -1 : idx, next, 0);
    if (cueClock_ - lastLayerCue_ >= .11f) { Emit(AbyssUiCue::LayerChange); lastLayerCue_ = cueClock_; }
}

// Pins on one row's bar: who wants which value. Bubbles are queued and drawn above everything.
void AbyssUI::DrawRowParty(int i, float rx, float bx, float bw, float cy, float la) {
    const auto& o = abyss::kOptions[i];
    const float by = cy - 5, now = BarX(o, shown_[i], bx, bw);
    struct Pin { const Member* m; PartyFx* f; };
    std::vector<Pin> pins;
    for (int k = 0; k < party->count; ++k) {
        const Member& m = party->members[k];
        if (m.Pending() && m.option == i) if (PartyFx* f = Fx(m.id)) pins.push_back({&m, f});
    }
    std::stable_sort(pins.begin(), pins.end(), [](const Pin& a, const Pin& b) {
        return a.m->target != b.m->target ? a.m->target < b.m->target : a.f->age > b.f->age; });
    // what the change would cover, in the colour of whoever asked first
    for (size_t k = 0; k < pins.size(); ++k) {
        if (k && pins[k].m->target == pins[k - 1].m->target) continue;
        const float x = BarX(o, float(pins[k].m->target), bx, bw), x0 = std::min(now, x), x1 = std::max(now, x);
        const ImU32 c = MemberColor(pins[k].m->id);
        const float appear = Ease(pins[k].f->age / .3f);
        if (x1 - x0 > 1) {
            dl_->AddRectFilled(g.P(x0, by - 3), g.P(x1, by + 13), Alpha(c, .22f * la * appear));
            dl_->AddRect(g.P(x0, by - 3), g.P(x1, by + 13), Alpha(c, .55f * la * appear), 0, 0, 1.2f * s_);
        }
        dl_->AddRectFilled(g.P(x - 1.5f, by - 6), g.P(x + 1.5f, by + 16), Alpha(c, .95f * la * appear));
    }
    // pins: same value = one stack; a pending pin breathes in its lock-on ring
    for (size_t k = 0; k < pins.size();) {
        size_t e = k; while (e < pins.size() && pins[e].m->target == pins[k].m->target) ++e;
        const int n = int(e - k);
        const float x = BarX(o, float(pins[k].m->target), bx, bw);
        const bool harder = pins[k].m->target > layers[i];
        for (int j = 0; j < n; ++j) {
            const Pin& p = pins[k + j];
            const float drop = EaseBack(p.f->age / .32f), al = la * std::clamp(p.f->age / .15f, 0.f, 1.f);
            const float px = x + (j - (n - 1) * .5f) * 15, py = by - 20 - (1 - drop) * 16;
            const ImU32 c = MemberColor(p.m->id);
            dl_->AddTriangleFilled(g.P(px - 5, py + 9), g.P(px + 5, py + 9), g.P(px, py + 17), Alpha(c, .95f * al));
            if (j == n - 1) {
                const float spin = partyClock_ * (harder ? 1.4f : -1.4f), pulse = .55f + .25f * sinf(partyClock_ * 3.2f);
                ImgRot(harder ? "MENU_FE_LockOn_00" : "MENU_FE_LockOn_01", px, py, 19.f / 61.f, spin, Tint(255, 255, 255, pulse * al));
            }
            Avatar(*p.m, px, py, 12, al);
            if (p.f->age < kBubbleLife) {
                const std::string line = abyss_party::SuggestLine(*p.m, p.f->base, p.f->again);
                bubbles_.push_back({px, py - 16, false, int(p.m - party->members.data()), line + "  → " + abyss_party::ValueLabel(i, p.m->target), c, p.f->age, kBubbleLife});
            }
        }
        k = e;
    }
    // the host's answer plays once on the row
    for (int k = 0; k < party->count; ++k) {
        const Member& m = party->members[k];
        const PartyFx* f = Fx(m.id);
        if (!f || f->verdictOption != i || f->verdictT >= kVerdictLife) continue;
        const bool yes = f->verdict == Verdict::Accepted;
        const float t = f->verdictT, x = BarX(o, float(f->verdictTarget), bx, bw);
        const ImU32 c = yes ? C_HOST : C_COST;
        if (yes) {   // the pin sinks into the bar, a gold ring opens where it lands
            const float sink = std::clamp(t / .35f, 0.f, 1.f), ring = std::clamp(t / .9f, 0.f, 1.f);
            if (sink < 1) Avatar(m, x, by - 20 + sink * 22, 12 * (1 - sink), la * (1 - sink));
            const float k2 = .12f + .26f * Ease(ring);
            Img("MENU_FE_Magic_02", x - 90 * k2, by + 5 - 90 * k2, 180 * k2, 180 * k2, Alpha(c, (1 - ring) * la));
            SoftDot(x, by + 5, 70 * (1 - ring) + 20, Tint(255, 236, 190, (1 - ring) * .7f * la));
        } else {     // knocked off: it tumbles down and fades
            const float fall = t * t * 160, al = la * std::clamp(1 - t / .9f, 0.f, 1.f);
            Avatar(m, x + t * 30, by - 20 + fall, 12, al, .6f);
        }
        Stamp(std::clamp(x + 74, rx + 340.f, rx + kListW - 236.f), cy, yes, t, la);
    }
    // 撤回: the pin drifts up and fades with a parting line
    for (int k = 0; k < party->count; ++k) {
        const Member& m = party->members[k];
        const PartyFx* f = Fx(m.id);
        if (!f || f->withdrawOption != i || f->withdrawT >= kWithdrawLife) continue;
        const float t = f->withdrawT, x = BarX(o, float(f->withdrawTarget), bx, bw);
        const float rise = Ease(std::min(t / .7f, 1.f)), al = la * std::clamp(1 - t / .7f, 0.f, 1.f);
        if (al > 0) Avatar(m, x, by - 20 - rise * 18, 12, al, .6f);
        bubbles_.push_back({x, by - 36 - rise * 18, false, k, abyss_party::Pick(abyss_party::kWithdraw, f->withdrawQuip), MemberColor(m.id), t, kWithdrawLife});
    }
}

// / slammed on at a tilt like a seal, then lifted away.
void AbyssUI::Stamp(float x, float cy, bool yes, float t, float la) {
    const float in = std::clamp(t / .16f, 0.f, 1.f), fade = std::clamp((kVerdictLife - t) / .4f, 0.f, 1.f), al = la * in * fade;
    if (al <= 0) return;
    const float scale = 1.9f - .9f * Ease(in);
    const char* s = yes ? "采纳！" : "驳回！"; const ImU32 c = yes ? C_HOST : C_COST;
    const float px = 26 * scale, w = TextW(bold_, px, s) + 24 * scale, h = 42 * scale;
    const int v0 = dl_->VtxBuffer.Size;
    dl_->AddRectFilled(g.P(x - w / 2, cy - h / 2), g.P(x + w / 2, cy + h / 2), Tint(10, 8, 18, .85f * al), 4 * s_);
    dl_->AddRect(g.P(x - w / 2, cy - h / 2), g.P(x + w / 2, cy + h / 2), Alpha(c, al), 4 * s_, 0, 2.5f * scale * s_);
    dl_->AddRect(g.P(x - w / 2 + 4 * scale, cy - h / 2 + 4 * scale), g.P(x + w / 2 - 4 * scale, cy + h / 2 - 4 * scale), Alpha(c, .5f * al), 3 * s_, 0, s_);
    TextMid(bold_, px, x, cy, Alpha(c, al), s, .5f);
    const float ang = yes ? -.2f : .16f, cs = cosf(ang), sn = sinf(ang); const ImVec2 o = g.P(x, cy);
    for (int i = v0; i < dl_->VtxBuffer.Size; ++i) {
        ImVec2& p = dl_->VtxBuffer[i].pos; const float dx = p.x - o.x, dy = p.y - o.y;
        p = {o.x + dx * cs - dy * sn, o.y + dx * sn + dy * cs};
    }
}

// Teammate's screen: where the host is right now (avatar riding in the left margin).
void AbyssUI::DrawHostMarker(float a) {
    if (!client || !PartyOn()) return;
    const Member* h = party->Host();
    if (!h || h->focus < 0) return;
    float cy = -1;
    if (h->focus >= kOptionCount) cy = kBtnY + kBtnH * .5f;
    else if (PageOf(h->focus) == tab_) {
        const auto& list = tabItems_[tab_]; const PageLayout L = MakeLayout(int(list.size()));
        const int pos = PosIn(list, h->focus);
        cy = kRowTop + pos * L.pitch - scroll_ + L.rowH * .5f;
        if (cy < kRowTop || cy > kRowBottom) cy = -1;
    } else { hostMarkY_ = -1; return; }   // on the other tab: DrawTabParty perches it there
    if (cy < 0) { hostMarkY_ = -1; return; }
    if (hostMarkY_ < 0) hostMarkY_ = cy;
    hostMarkY_ += (cy - hostMarkY_) * (1 - std::exp(-dt_ * 12.f));
    const float pulse = .5f + .5f * sinf(partyClock_ * 3.f);
    SoftDot(kListX - 32, hostMarkY_, 74, Tint(232, 200, 130, (.18f + .14f * pulse) * a));
    dl_->AddRectFilled(g.P(kListX - 2, hostMarkY_ - 20), g.P(kListX + 2, hostMarkY_ + 20), Alpha(C_HOST, (.55f + .35f * pulse) * a));
    Avatar(*h, kListX - 32, hostMarkY_, 17, a);
}

// Beside a tab's name: how many suggestions wait there, and (teammate) the host if they are on it.
void AbyssUI::DrawTabParty(int c, float x, float cy, float nameW, float a) {
    if (!PartyOn()) return;
    float px = x + 22 + nameW + 10;
    int n = 0;
    for (int i = 0; i < party->count; ++i) {
        const Member& m = party->members[i];
        if (m.Pending() && PageOf(m.option) == c && !(client && m.self)) ++n;
    }
    if (n) {
        char b[8]; sprintf_s(b, "%d", n); const float r = 11, pulse = .8f + .2f * sinf(partyClock_ * 3.f);
        dl_->AddCircleFilled(g.P(px + r, cy), r * s_, Alpha(C_HOST, .92f * pulse * a), 24);
        TextMid(bold_, 20, px + r, cy, Tint(24, 18, 10, a), b, .5f);
        px += 2 * r + 8;
    }
    const Member* h = client ? party->Host() : nullptr;
    if (h && h->focus >= 0 && h->focus < kOptionCount && PageOf(h->focus) == c && c != tab_) Avatar(*h, px + 12, cy, 12, a);
}

// Header, right: everyone in the room.
void AbyssUI::DrawPartyStrip(float a) {
    if (!PartyOn()) return;
    const int n = party->count;
    const float cardW = n >= 6 ? 196.f : n == 5 ? 206.f : 216.f;
    int order[abyss_party::kMaxMembers]{}, k = 0;
    for (int i = 0; i < n; ++i) if (party->members[i].host) order[k++] = i;
    for (int i = 0; i < n; ++i) if (!party->members[i].host) order[k++] = i;
    for (int c = 0; c < n; ++c) {
        const Member& m = party->members[order[c]];
        const PartyFx* f = Fx(m.id);
        const float x = 1814 - cardW * (n - c);
        const ImU32 mc = MemberColor(m.id);
        float hop = 0;
        if (f && f->pokeT < .7f) hop = std::abs(sinf(f->pokeT / .35f * 3.14159f)) * 8 * (1 - f->pokeT / .7f);
        if (f && f->age < .4f && m.Pending()) hop = std::max(hop, sinf(f->age / .4f * 3.14159f) * 6);
        const bool lively = f && (f->age < kBubbleLife || f->pokeT < kPokeLife || f->verdictT < 3);
        if (lively) SoftDot(x + 30, 88, 96, Alpha(mc, .22f * a));
        Avatar(m, x + 30, 88 - hop, 24, a);
        DrawName(m, x + 62, 67, 23, Alpha(C_TEXT, a), cardW - 72);
        std::string status; ImU32 sc = C_DIM;
        if (f && f->verdictT < 4 && f->verdict != Verdict::None) {
            const bool yes = f->verdict == Verdict::Accepted;
            status = yes ? "被采纳" : "被驳回";
            sc = yes ? C_HOST : C_COST;
        } else if (f && f->pokeT < 2.2f) {
            char b[32]; sprintf_s(b, f->pokeBurst >= 3 ? "急急急 ×%d" : f->pokeBurst > 1 ? "催房主 ×%d" : "催房主", f->pokeBurst); status = b; sc = C_COST;
        } else if (f && f->withdrawT < 2.2f && !m.Suggesting()) {
            status = abyss_party::Pick(abyss_party::kWithdraw, f->withdrawQuip);
        } else if (m.Pending()) {
            if (f && f->hostSawAt >= 0 && f->age - f->hostSawAt > 12) { status = "已读不回？"; sc = C_COST; }
            else { status = std::string("建议 ") + abyss::kOptions[m.option].name; sc = mc; }
        } else status = m.host ? (partyChosen ? "已确认永夜" : m.focus >= 0 ? "正在设置" : "还没打开永夜") : abyss_party::IdleLine(m.id);
        if (m.host) status = std::string(m.self ? "房主（你）· " : "房主 · ") + status;
        else if (m.self) status = "你 · " + status;
        Text(body_, 20, x + 62, 86, Alpha(sc, a), Fit(body_, 20, status, cardW - 72).c_str());
        dl_->AddRectFilledMultiColor(g.P(x + 8, 128), g.P(x + cardW - 14, 130), Alpha(mc, .55f * a), Alpha(mc, .05f * a), Alpha(mc, .05f * a), Alpha(mc, .55f * a));
        // a suggestion on the other tab still announces itself, under the card
        if (f && m.Pending() && f->age < kBubbleLife && PageOf(m.option) != tab_) {
            const std::string line = std::string(abyss::kOptions[m.option].name) + " → " + abyss_party::ValueLabel(m.option, m.target) + "：" + abyss_party::SuggestLine(m, f->base, f->again);
            bubbles_.push_back({x + 30, 118, true, order[c], line, mc, f->age, kBubbleLife});
        }
        // a beat after the stamp, the suggester has something to say about it
        if (f && f->verdict != Verdict::None && f->verdictT >= .4f && f->verdictT < .4f + kReactLife) {
            const bool yes = f->verdict == Verdict::Accepted;
            const char* line = abyss_party::Pick(yes ? abyss_party::kAccepted : abyss_party::kRejected, abyss_party::Mix(m.serial ^ m.id));
            bubbles_.push_back({x + 30, 118, true, order[c], line, mc, f->verdictT - .4f, kReactLife});
        }
    }
}

float AbyssUI::PartyButtonShake() const {
    if (!PartyOn()) return 0;
    float s = 0;
    for (const auto& f : partyFx_) if (f.id && f.pokeT < .5f) s += sinf(f.pokeT * 58) * 7 * (1 - f.pokeT / .5f);
    return std::clamp(s, -10.f, 10.f);
}

// The 出击 button gets knocked on: avatars hop on its right end with a line.
void AbyssUI::DrawPartyPokes(float a) {
    if (!PartyOn()) return;
    int slot = 0;
    for (int i = 0; i < party->count; ++i) {
        const Member& m = party->members[i];
        const PartyFx* f = Fx(m.id);
        if (!f || f->pokeT >= kPokeLife) continue;
        const float t = f->pokeT, al = a * std::clamp((kPokeLife - t) / .4f, 0.f, 1.f) * std::clamp(t / .08f, 0.f, 1.f);
        const float hop = std::abs(sinf(std::min(t, .9f) / .3f * 3.14159f)) * 10 * std::max(0.f, 1 - t / .9f);
        const float x = kListX + kListW - 40 - slot * 40, y = kBtnY - 6 - hop;
        Avatar(m, x, y, 17, al);
        char line[96];
        sprintf_s(line, f->pokeBurst > 1 ? "%s ×%d" : "%s", f->pokeBurst >= 3 ? abyss_party::Pick(abyss_party::kPokeSpam, f->pokeQuip) : abyss_party::Pick(abyss_party::kPoke, f->pokeQuip), f->pokeBurst);
        bubbles_.push_back({x, y - 20, false, i, line, MemberColor(m.id), t, kPokeLife});
        ++slot;
    }
}

// Speech bubbles, last so nothing covers them. Older bubbles keep their place; newer ones step aside.
void AbyssUI::DrawPartyOverlay(float a) {
    if (!PartyOn()) { bubbles_.clear(); return; }
    struct Box { float x0, y0, w, h; };
    struct Shown { size_t i; float x0, y0, w, h, al, wSep; bool moved; };
    std::vector<Shown> shown;
    std::vector<size_t> order(bubbles_.size());
    for (size_t i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t l, size_t r) { return bubbles_[l].t > bubbles_[r].t; });
    std::vector<Box> placed;
    for (size_t oi : order) {
        const PartyBubble& b = bubbles_[oi];
        const float t = b.t, life = b.life;
        const float in = std::clamp(t / .2f, 0.f, 1.f), out = std::clamp((life - t) / .5f, 0.f, 1.f), al = a * in * out;
        if (al <= 0 || b.member < 0 || b.member >= party->count) continue;
        const Member& m = party->members[b.member];
        const float rise = (1 - EaseBack(t / .28f)) * 10;
        const float wName = std::min(NameWidth(m, 20), 160.f), wSep = TextW(body_, 20, "："), wText = TextW(body_, 20, b.text.c_str());
        const float w = 14 + wName + wSep + wText + 14, h = 40;
        const bool inList = b.x < kListX + kListW + 40;
        const float lo = inList ? kListX - 24 : 20, hi = inList ? kListX + kListW + 24 : 1900;
        const float x0 = std::clamp(b.x - w * .28f, lo, std::max(lo, hi - w));
        float y0 = b.below ? b.y + 12 : b.y - 12 - h;
        const float home = y0;
        for (int pass = 0; pass < 8; ++pass) {
            bool moved = false;
            for (const Box& p : placed)
                if (x0 < p.x0 + p.w + 4 && p.x0 < x0 + w + 4 && y0 < p.y0 + p.h + 4 && p.y0 < y0 + h + 4) {
                    y0 = b.below ? p.y0 + p.h + 6 : p.y0 - 6 - h; moved = true;
                }
            if (!moved) break;
        }
        placed.push_back({x0, y0, w, h});
        shown.push_back({oi, x0, y0 + rise, w, h, al, wSep, std::abs(y0 - home) > 1});
    }
    for (const Shown& s : shown) {   // stepped-aside bubbles: a thin leader back to the pin, under every bubble
        const PartyBubble& b = bubbles_[s.i];
        if (!s.moved) continue;
        const float tx = std::clamp(b.x, s.x0 + 12, s.x0 + s.w - 12);
        dl_->AddLine(g.P(b.x, b.below ? b.y + 4 : b.y - 4), g.P(tx, b.below ? s.y0 : s.y0 + s.h), Alpha(b.col, .5f * s.al), 1.2f * s_);
    }
    for (const Shown& s : shown) {
        const PartyBubble& b = bubbles_[s.i];
        const Member& m = party->members[b.member];
        const float x0 = s.x0, y0 = s.y0, w = s.w, h = s.h, al = s.al, wSep = s.wSep;
        const ImU32 bg = Tint(10, 10, 24, .94f * al), edge = Alpha(b.col, .9f * al);
        const float tx = std::clamp(b.x, x0 + 12, x0 + w - 12);
        dl_->AddRectFilled(g.P(x0, y0), g.P(x0 + w, y0 + h), bg, 6 * s_);
        dl_->AddRect(g.P(x0, y0), g.P(x0 + w, y0 + h), edge, 6 * s_, 0, 1.3f * s_);
        dl_->AddRectFilled(g.P(x0 + 1, y0 + 6), g.P(x0 + 4, y0 + h - 6), edge);
        if (!s.moved) {
            if (b.below) dl_->AddTriangleFilled(g.P(tx - 7, y0 + 1), g.P(tx + 7, y0 + 1), g.P(tx, y0 - 8), bg);
            else dl_->AddTriangleFilled(g.P(tx - 7, y0 + h - 1), g.P(tx, y0 + h + 8), g.P(tx + 7, y0 + h - 1), bg);
        }
        float cx = x0 + 14; const float cy = y0 + h * .5f;
        cx += DrawName(m, cx, cy, 20, Alpha(b.col, al), 160);
        TextMid(body_, 20, cx, cy, Alpha(C_DIM, al), "："); cx += wSep;
        TextMid(body_, 20, cx, cy, Alpha(C_TEXT, al), b.text.c_str());
    }
    bubbles_.clear();
}

// Second line under the list, for the focused row.
bool AbyssUI::PartyDescription(float a) {
    if (!PartyOn() || focus_ >= kOptionCount) return false;
    const int idx = focus_;
    const Member* self = party->Self();
    std::vector<const Member*> group; int target = 0, others = 0;
    for (int i = 0; i < party->count; ++i) {
        const Member& m = party->members[i];
        if (!m.Pending() || m.option != idx || (client && m.self)) continue;
        if (group.empty() || m.target == target) { target = m.target; group.push_back(&m); }
        else ++others;
    }
    float cx = kListX + 20; const float cy = kDescY + 31 + 20 * .54f;
    auto put = [&](const std::string& s, ImU32 c) { TextMid(body_, 20, cx, cy, Alpha(c, a), s.c_str()); cx += TextW(body_, 20, s.c_str()); };
    auto names = [&](ImU32 c) {   // up to three names, each drawn from its own strip
        for (size_t k = 0; k < group.size() && k < 3; ++k) {
            if (k) put("、", c);
            cx += DrawName(*group[k], cx, cy, 20, Alpha(MemberColor(group[k]->id), a), 150);
        }
        if (group.size() > 3) put(" 等", c);
    };
    if (client) {
        const PartyFx* f = self ? Fx(self->id) : nullptr;
        if (self && f && f->verdictOption == idx && f->verdictT < 6 && self->verdict != Verdict::None && self->option == idx) {
            const bool yes = self->verdict == Verdict::Accepted;
            put(yes ? "房主采纳了你的建议" : "房主驳回了你的建议", yes ? C_HOST : C_COST);
        } else if (self && self->Pending() && self->option == idx) {
            const ImU32 c = MemberColor(self->id);
            put("你的建议：" + abyss_party::ValueLabel(idx, self->target), c);
            put(partyChosen ? "，房主已确认" : f && f->hostSawAt >= 0 ? "，房主看到了" : "，等房主回应", C_DIM);
        } else if (!group.empty()) {
            names(C_GOLD); put(" 建议 " + abyss_party::ValueLabel(idx, target), C_GOLD); put("，按 X 附议", C_DIM);
        } else put(partyChosen ? "房主已确认，出发前还能提建议" : "左右调整，给房主提个建议", C_DIM);
        return true;
    }
    if (group.empty()) return false;
    abyss::Layers after = layers; after[idx] = int8_t(std::clamp(target, abyss::MinLayer(idx), abyss::MaxLayer(idx)));
    char b[96]; sprintf_s(b, "（难度值 %d → %d）", abyss::DifficultyPoints(layers), abyss::DifficultyPoints(after));
    names(C_GOLD); put(" 建议 " + abyss_party::ValueLabel(idx, target), C_GOLD); put(b, C_DIM);
    if (others) { char c[48]; sprintf_s(c, "，另有 %d 条不同建议", others); put(c, C_DIM); }
    return true;
}

float AbyssUI::NameWidth(const Member& m, float px) const {
    if (m.nameTex && m.nameEm > 0) return (m.nameW - 4) * px * kUiEmPerPx / m.nameEm;
    return TextW(bold_, px, m.name.empty() ? "?" : m.name.c_str());
}

// A player's name at `px`, vertically centred on cy, cut to maxW with an ellipsis. Returns the width used.
float AbyssUI::DrawName(const Member& m, float x, float cy, float px, ImU32 col, float maxW) {
    if (m.nameTex && m.nameEm > 0) {
        const float k = px * kUiEmPerPx / m.nameEm, w = (m.nameW - 4) * k, h = m.nameH * k;
        const float dots = w > maxW ? TextW(body_, px, "…") : 0, shown = std::min(w, maxW - dots);
        const float u1 = (2 * k + shown) / (m.nameW * k), y0 = cy - h * .5f, x0 = x - 2 * k;
        const float al = ((col >> 24) & 0xFF) / 255.f;
        dl_->AddImage(m.nameTex, g.P(x0 + 1.5f, y0 + 2), g.P(x + shown + 1.5f, y0 + h + 2), {0, 0}, {u1, 1}, Tint(0, 0, 0, .78f * al));
        dl_->AddImage(m.nameTex, g.P(x0, y0), g.P(x + shown, y0 + h), {0, 0}, {u1, 1}, col);
        if (dots > 0) TextMid(body_, px, x + shown, cy, col, "…");
        return shown + dots;
    }
    const bool ascii = !m.name.empty() && std::all_of(m.name.begin(), m.name.end(), [](char ch) { return ch >= 32 && ch < 127; });
    const std::string s = Fit(bold_, px, ascii ? m.name : std::string("……"), maxW);   // others wait for the Steam strip
    TextMid(bold_, px, x, cy, col, s.c_str());
    return TextW(bold_, px, s.c_str());
}

// Footer while in a party room. Returns false to keep the solo footer.
bool AbyssUI::PartyFooter(float a) {
    if (!PartyOn()) return false;
    if (client) {
        if (partyChosen) {   // the host already confirmed: where 催房主 was, 准备 readies on the list behind
            const char* text = memberReady
                ? (padHints_ ? (padSony_ ? "方向键 提建议    □ 附议    △ 撤回    L2 / R2 分类    OPTIONS 准备    ○ 返回"
                                         : "方向键 提建议    X 附议    Y 撤回    LT / RT 分类    Start 准备    B 返回")
                             : "← → 提建议    X 附议    R 撤回    Z / C 分类    F 准备    Esc 返回")
                : (padHints_ ? (padSony_ ? "方向键 提建议    □ 附议    △ 撤回    L2 / R2 分类    ○ 返回"
                                         : "方向键 提建议    X 附议    Y 撤回    LT / RT 分类    B 返回")
                             : "← → 提建议    X 附议    R 撤回    Z / C 分类    Esc 返回");
            Text(body_, 24, 116, 1010, Alpha(C_TEXT, .78f * a), text);
            return true;
        }
        const char* text = padHints_ ? (padSony_ ? "方向键 提建议    □ 附议    △ 撤回    L2 / R2 分类    OPTIONS 催房主    ○ 返回"
                                                 : "方向键 提建议    X 附议    Y 撤回    LT / RT 分类    Start 催房主    B 返回")
                                     : "← → 提建议    X 附议    R 撤回    Z / C 分类    F 催房主    Esc 返回";
        Text(body_, 24, 116, 1010, Alpha(C_TEXT, .78f * a), text);
        return true;
    }
    bool pending = false;
    if (focus_ < kOptionCount)
        for (int i = 0; i < party->count; ++i) if (party->members[i].Pending() && party->members[i].option == focus_) pending = true;
    if (!pending) return false;
    const char* keys = padHints_ ? (padSony_ ? "□ 采纳    SHARE 驳回" : "X 采纳    Back 驳回") : "X 采纳    V 驳回";
    const float pulse = .75f + .25f * sinf(partyClock_ * 3.f);
    Text(body_, 24, 1808, 1010, Alpha(C_HOST, pulse * a), keys, 1);
    return true;
}
