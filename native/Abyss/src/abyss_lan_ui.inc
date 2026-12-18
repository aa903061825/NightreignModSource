// LAN invitations (abyss_lan.h; included by abyss_ui.cpp after the 永夜 invitation, whose card
// geometry it shares). The inviter's list slides in on the right at the Roundtable; the invitee gets
// a card on the game's HUD notice band that folds into a corner badge, and accepts with the same
// key as the 永夜 card (F9, L3+R3) or a click.
namespace {
constexpr float kLanX = 1236, kLanY = 150, kLanW = 620;
constexpr float kLanHead = 124, kLanPitch = 104, kLanRowH = 92, kLanFoot = 116;
constexpr float kLanCardLife = 15.f;        // the invitation card, before it folds into the badge
constexpr float kLanJoinedHold = 3.2f, kLanFailHold = 8.f;
constexpr ImU32 C_LAN_OK = IM_COL32(130, 228, 206, 255);
const char* Dots(float clock) { static const char* const d[] = {"", "·", "··", "···"}; return d[int(clock * 2.5f) % 4]; }
bool Invitable(abyss_lan::PeerState s) {
    using S = abyss_lan::PeerState;
    return s == S::Online || s == S::Declined || s == S::NoAnswer || s == S::Failed;
}
}  // namespace

void AbyssUI::OpenLanPanel() {
    if (lanOpen_) return;
    lanOpen_ = true; lanFocus_ = 0; lanFocusInit_ = true; Emit(AbyssUiCue::PanelOpen);
}
void AbyssUI::CloseLanPanel() {
    if (!lanOpen_) return;
    lanOpen_ = false; Emit(AbyssUiCue::PanelClose);
}

void AbyssUI::FrameLan(const abyss_lan::View& v, UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    dt = std::min(dt, .1f); lanClock_ += dt;
    lanPad_ = v.pad; lanKey_ = v.key ? v.key : "F9";
    using abyss_lan::CardStage;
    // ---- the invitee's card
    const auto& c = v.card;
    if (c.stage != CardStage::None) lanFrom_ = c.from;
    if (c.stage != lanStageWas_ || (c.stage == CardStage::Invited && c.serial != lanSerialWas_)) {
        const bool fresh = c.stage == CardStage::Invited && c.serial != lanSerialWas_;
        if (fresh || c.stage == CardStage::Joining || c.stage == CardStage::Joined || c.stage == CardStage::Failed) {
            lanCard_ = true; lanCardAge_ = 0;
            if (fresh) { lanCardMorph_ = std::min(lanCardMorph_, 1.f); Emit(AbyssUiCue::Navigate); }
            if (c.stage == CardStage::Failed) Emit(AbyssUiCue::Cancel);
        }
        lanStageWas_ = c.stage; lanSerialWas_ = c.serial;
    }
    const bool canAccept = (c.stage == CardStage::Invited || c.stage == CardStage::Failed) && c.left > 0;
    const bool cardOn = c.stage != CardStage::None && (c.stage != CardStage::Joined || lanCardAge_ < kLanJoinedHold);
    if (lanCard_) {
        lanCardAge_ += dt;
        const float life = c.stage == CardStage::Invited ? kLanCardLife : c.stage == CardStage::Failed ? kLanFailHold : 1e9f;
        if (lanCardAge_ >= life) lanCard_ = false;
    }
    lanCardMorph_ = std::clamp(lanCardMorph_ + (lanCard_ ? -dt : dt) / .45f, 0.f, 1.f);
    lanCardVis_ = std::clamp(lanCardVis_ + (cardOn ? dt / .3f : -dt / .8f), 0.f, 1.f);
    lanFlash_ = std::max(0.f, lanFlash_ - dt);
    // ---- the inviter's list
    if (in.lanPanel && v.panel.lan) { if (lanOpen_) CloseLanPanel(); else if (!visible_) OpenLanPanel(); in.lanPanel = false; }
    if (!v.panel.lan || visible_) lanOpen_ = false;   // the 永夜 screen takes over
    lanPanelT_ = std::clamp(lanPanelT_ + (lanOpen_ ? dt / .28f : -dt / .22f), 0.f, 1.f);
    if (lanOpen_) {
        while (lanRowT_.size() < std::size_t(abyss_lan::kMaxPeers)) lanRowT_.push_back(0);
        if (lanFocusInit_) {   // open on the first player who can be asked
            lanFocusInit_ = false;
            for (int i = 0; i < v.panel.count; ++i) if (Invitable(v.panel.peers[i].state)) { lanFocus_ = i; break; }
        }
    }
    if (!dl) return;
    BeginCanvas(dl, screen);
    // Input: the open list owns the keys; otherwise the card takes F9 before the 永夜 invitation.
    if (lanOpen_ && lanPanelT_ > .3f) {
        const auto& p = v.panel; const int n = p.count;
        const float top = kLanY + kLanHead;
        if (in.back) { CloseLanPanel(); in.back = false; }
        else {
            if (n > 0) {
                if (in.up) { lanFocus_ = (lanFocus_ + n - 1) % n; Emit(AbyssUiCue::Navigate); }
                if (in.down) { lanFocus_ = (lanFocus_ + 1) % n; Emit(AbyssUiCue::Navigate); }
                lanFocus_ = std::clamp(lanFocus_, 0, n - 1);
                if (in.mouse.x >= 0) {
                    const ImVec2 m{(in.mouse.x - off_.x) / s_, (in.mouse.y - off_.y) / s_};
                    for (int i = 0; i < n; ++i) {
                        if (!Hit(m, kLanX + 24, top + i * kLanPitch, kLanW - 48, kLanRowH)) continue;
                        if (in.mouseMoved && lanFocus_ != i) { lanFocus_ = i; Emit(AbyssUiCue::Navigate); }
                        if (in.click) { lanFocus_ = i; in.confirm = true; }
                    }
                }
                if (in.confirm) {
                    const auto& peer = p.peers[lanFocus_];
                    if (p.ready && !p.Full() && Invitable(peer.state)) {
                        lanInvite_ = peer.who.id; lanRowT_[lanFocus_] = 1; Emit(AbyssUiCue::Confirm);
                    } else Emit(AbyssUiCue::LayerLimit);
                }
            }
        }
        in.up = in.down = in.confirm = in.click = false;
    }
    if (canAccept && lanCardVis_ > .2f && !lanOpen_) {
        const float m = Smooth(lanCardMorph_), y = Mix(kCardY, kBadgeY, m) + LanCardShift(), h = Mix(kCardH, kBadgeH, m), x = Mix(kCardX, kBadgeX, m);
        bool hit = false;
        if (in.click && in.mouse.x >= 0) hit = Hit({(in.mouse.x - off_.x) / s_, (in.mouse.y - off_.y) / s_}, x + (kW - x) * .15f, y, (kW - x) * .85f, h);
        if (in.invite || hit) { lanAccept_ = true; lanFlash_ = .45f; Emit(AbyssUiCue::Confirm); in.invite = false; in.click = false; }
    }
    for (auto& t : lanRowT_) t = std::max(0.f, t - dt / .6f);
    if (lanPanelT_ > 0) DrawLanPanel(v.panel, Ease(lanPanelT_));
    if (lanCardVis_ > 0) DrawLanCard(c, Ease(lanCardVis_));
}

float AbyssUI::LanCardShift() const { return InviteActive() ? kCardH + 16 : 0; }   // under a 永夜 card that is up too

void AbyssUI::DrawLanCard(const abyss_lan::Card& c, float a) {
    using abyss_lan::CardStage;
    const abyss_party::Member& from = lanFrom_;
    const float m = Smooth(lanCardMorph_), sx = (1 - a) * 56;
    const float x = Mix(kCardX, kBadgeX, m) + sx, y = Mix(kCardY, kBadgeY, m) + LanCardShift(), h = Mix(kCardH, kBadgeH, m), w = kW - x + sx;
    const float pulse = .5f + .5f * sinf(lanClock_ * 6.2832f / 2.4f);
    const char* key = lanPad_ ? "L3+R3" : lanKey_;
    const bool accept = (c.stage == CardStage::Invited || c.stage == CardStage::Failed) && c.left > 0;
    Img("MENU_FE_bg_00", x, y, w, h, Tint(255, 255, 255, .96f * a));
    if (lanFlash_ > 0) Img("VEIL_GLOW", x + w * .2f, y - 12, w * .8f, h + 24, Tint(255, 236, 190, .55f * lanFlash_ / .45f * a));

    if (const float ca = a * (1 - Smooth(m / .5f)); ca > 0) {   // the card
        if (const float t = lanCardAge_ / 1.1f; t < 1 && c.stage == CardStage::Invited)
            Img("VEIL_GLOW", Mix(x + 140, kW - 60, Smooth(t)) - 130 + sx, y + 4, 260, h - 8, Tint(255, 230, 180, .4f * sinf(3.1416f * t) * ca));
        const float ax = 1380 + sx, ay = y + 66, pop = EaseBack(lanCardAge_ / .4f);
        const ImU32 ring = c.stage == CardStage::Failed ? C_COST : c.stage == CardStage::Joined ? C_LAN_OK : C_HOST;
        SoftDot(ax, ay, 132, Alpha(ring, (.14f + .10f * pulse) * ca));
        AvatarIn(from, ax, ay, std::max(1.f, 34 * (c.stage == CardStage::Invited ? pop : 1.f)), ca, 1, ring);
        float tx = 1438 + sx;
        switch (c.stage) {
        case CardStage::Joining:
        case CardStage::Joined:
        case CardStage::Failed: {
            const char* lead = c.stage == CardStage::Joining ? "正在加入" : c.stage == CardStage::Joined ? "已加入" : "没能加入";
            TextMid(bold_, 27, tx, y + 40, Alpha(C_TEXT, ca), lead);
            tx += TextW(bold_, 27, lead) + 8;
            tx += DrawName(from, tx, y + 40, 27, Alpha(C_HOST, ca), 200);
            TextMid(bold_, 27, tx + 8, y + 40, Alpha(C_TEXT, ca), "的房间");
            if (c.stage == CardStage::Joining) {
                TextMid(body_, 21, 1438 + sx, y + 72, Alpha(C_DIM, (.65f + .35f * pulse) * ca), "请稍候，游戏会自己切过去");
                TextMid(body_, 21, 1438 + sx + TextW(body_, 21, "请稍候，游戏会自己切过去"), y + 72, Alpha(C_DIM, ca), Dots(lanClock_));
            } else if (c.stage == CardStage::Joined) {
                TextMid(body_, 21, 1438 + sx, y + 72, Alpha(C_LAN_OK, ca), "一起出发吧");
            } else {
                TextMid(body_, 21, 1438 + sx, y + 72, Alpha(C_COST, ca), abyss_lan::FailText(c.error));
                TextMid(body_, 20, 1438 + sx, y + 103, Alpha(C_DIM, .8f * ca), abyss_lan::FailHint(c.error));
            }
            break;
        }
        default:
            tx += DrawName(from, tx, y + 40, 27, Alpha(C_HOST, ca), 250);
            TextMid(bold_, 27, tx + 8, y + 40, Alpha(C_TEXT, ca), "邀请你加入");
            TextMid(body_, 21, 1438 + sx, y + 72, Alpha(C_DIM, ca), "局域网联机 · 一起出发？");
            TextMid(body_, 20, 1438 + sx, y + 103, Alpha(C_DIM, .8f * ca), "稍后右上方还能接受");
        }
        if (accept) {   // bottom right: key, then 接受
            const char* word = c.stage == CardStage::Failed ? "再试" : "接受";
            const float aw = TextW(bold_, 24, word);
            TextMid(bold_, 24, 1892 + sx - aw, y + 103, Alpha(C_TEXT, ca), word);
            KeyCap(key, 1892 + sx - aw - 10 - (TextW(bold_, 20, key) + 20), y + 103, ca);
        }
        const float ly = y + h * kBandBottom, x0 = 1330 + sx;
        if (lanCard_ && c.stage == CardStage::Invited) {   // the lower rule drains in gold until the card folds away
            const float left = std::clamp(1 - lanCardAge_ / kLanCardLife, 0.f, 1.f), x1 = x0 + 560 * left;
            dl_->AddRectFilled(g.P(x0, ly - 1), g.P(x1, ly + 1.5f), Alpha(C_HOST, .9f * ca));
            SoftDot(x1, ly, 26, Tint(255, 230, 170, .8f * ca));
        } else if (c.stage == CardStage::Joining) {        // a light runs along the rule while the game moves over
            const float t = std::fmod(lanClock_ / 1.6f, 1.f), px = x0 + 560 * Smooth(t);
            dl_->AddRectFilledMultiColor(g.P(x0, ly - 1), g.P(x0 + 560, ly + 1.5f), Alpha(C_HOST, .15f * ca), Alpha(C_HOST, .15f * ca), Alpha(C_HOST, .15f * ca), Alpha(C_HOST, .15f * ca));
            SoftDot(px, ly, 34, Tint(255, 230, 170, .85f * sinf(3.1416f * t) * ca));
        }
    }
    if (const float ba = a * Smooth((m - .5f) / .5f); ba > 0) {   // the corner badge
        const float ax = 1530 + sx, ay = y + h * .5f;
        SoftDot(ax, ay, 84, Alpha(C_HOST, (.14f + .16f * pulse) * ba));
        AvatarIn(from, ax, ay, 17, ba, 1, C_HOST);
        const float tx = 1558 + sx;
        TextMid(body_, 21, tx, ay, Alpha(C_TEXT, ba), c.stage == CardStage::Failed ? "没能加入房间" : "邀请你加入房间");
        if (accept) {
            const float aw = TextW(body_, 21, "接受");
            TextMid(body_, 21, 1892 + sx - aw, ay, Alpha(C_TEXT, ba), "接受");
            KeyCap(key, 1892 + sx - aw - 8 - (TextW(bold_, 20, key) + 20), ay, ba);
        }
    }
}

void AbyssUI::DrawLanPanel(const abyss_lan::Panel& p, float a) {
    using S = abyss_lan::PeerState;
    const int rows = std::max(p.count, 1);
    const float x = kLanX + (1 - a) * 60, y = kLanY, w = kLanW;
    const float h = kLanHead + (p.count ? rows * kLanPitch - (kLanPitch - kLanRowH) : 150) + kLanFoot;
    const float pulse = .5f + .5f * sinf(lanClock_ * 6.2832f / 1.6f);
    dl_->AddRectFilled(g.P(x, y), g.P(x + w, y + h), Tint(8, 8, 19, .88f * a));
    Img9("MENU_In_bg_17", x, y, w, h, Tint(255, 255, 255, .85f * a), 70, .5f);
    TextMid(bold_, 32, x + 40, y + 52, Alpha(C_TEXT, a), "邀请队友");
    char line[96];
    if (!p.ready) sprintf_s(line, "局域网联机");
    else if (p.Full()) sprintf_s(line, "局域网 · 房间已满 %d/%d", p.roomCount, abyss_lan::kRoomMax);
    else sprintf_s(line, "局域网 · 房间 %d/%d", p.roomCount, abyss_lan::kRoomMax);
    TextMid(body_, 20, x + w - 40, y + 54, Alpha(p.Full() ? C_GOLD : C_DIM, a), line, 1);
    dl_->AddRectFilledMultiColor(g.P(x + 30, y + 96), g.P(x + w - 30, y + 98), Tint(204, 182, 128, 0), Tint(204, 182, 128, .45f * a),
                                 Tint(204, 182, 128, .45f * a), Tint(204, 182, 128, 0));
    const float top = y + kLanHead;
    if (!p.count || !p.ready) {
        const float cy = top + 60;
        TextMid(body_, 24, x + w / 2, cy, Alpha(C_TEXT, a), !p.ready ? "进入圆桌后才能邀请" : "局域网里还没有别的玩家", .5f);
        TextMid(body_, 20, x + w / 2, cy + 42, Alpha(C_DIM, a), !p.ready ? "游戏读完存档、进了大厅就行" : "让队友在启动器加入同一个房间，再进游戏", .5f);
    }
    for (int i = 0; i < p.count && p.ready; ++i) {
        const auto& peer = p.peers[i];
        const float ry = top + i * kLanPitch, cy = ry + kLanRowH * .5f, rx = x + 24, rw = w - 48;
        const bool focus = i == lanFocus_;
        const bool canInvite = !p.Full() && Invitable(peer.state);
        dl_->AddRectFilled(g.P(rx, ry), g.P(rx + rw, ry + kLanRowH), Tint(14, 13, 30, .6f * a));
        if (focus) Cursor(rx, ry, rw, kLanRowH, Tint(255, 255, 255, a));
        if (const float f = lanRowT_.size() > std::size_t(i) ? lanRowT_[i] : 0.f; f > 0)
            Img("VEIL_GLOW", rx + rw * .1f, ry - 10, rw * .8f, kLanRowH + 20, Tint(255, 236, 190, .45f * f * a));
        ImU32 ring = C_DIM, status = C_DIM; const char* text = "在线"; char buf[64];
        switch (peer.state) {
        case S::InRoom: ring = C_LAN_OK; status = C_LAN_OK; text = "已在你的房间里"; break;
        case S::Inviting: ring = C_HOST; status = Alpha(C_HOST, .6f + .4f * pulse); text = "已发出邀请，等对方接受"; break;
        case S::Joining: ring = C_LAN_OK; status = Alpha(C_LAN_OK, .6f + .4f * pulse); text = "已接受，正在进入"; break;
        case S::Declined: text = "这次没有接受"; break;
        case S::NoAnswer: text = "没有回应"; break;
        case S::Failed: status = C_COST; sprintf_s(buf, "没能进来：%s", abyss_lan::FailText(peer.error)); text = buf; break;
        default: ring = C_GOLD; text = p.Full() ? "房间已满" : "在线 · 可以邀请"; break;
        }
        const ImU32 nameCol = peer.state == S::InRoom ? Alpha(C_TEXT, .75f * a) : Alpha(C_TEXT, a);
        AvatarIn(peer.who, rx + 50, cy, 30, a, 1, Alpha(ring, a));
        DrawName(peer.who, rx + 98, cy - 15, 26, nameCol, rw - 98 - 150);
        TextMid(body_, 20, rx + 98, cy + 19, Alpha(status, a), text);
        if (peer.state == S::Joining) TextMid(body_, 20, rx + 98 + TextW(body_, 20, text), cy + 19, Alpha(status, a), Dots(lanClock_));
        const float right = rx + rw - 22;
        if (peer.state == S::Inviting) {
            sprintf_s(buf, "%d 秒", int(std::ceil(std::max(0.f, peer.left))));
            TextMid(body_, 20, right, cy, Alpha(C_DIM, a), buf, 1);
        } else if (canInvite) {
            const char* word = peer.state == S::Online ? "邀请" : "再邀请";
            const float ww = TextW(bold_, 22, word);
            TextMid(bold_, 22, right - ww, cy, Alpha(C_TEXT, (focus ? 1.f : .55f) * a), word);
            if (focus) { const char* k = lanPad_ ? "A" : "Enter"; KeyCap(k, right - ww - 10 - (TextW(bold_, 20, k) + 20), cy, a); }
        }
    }
    const float fy = y + h - kLanFoot;
    dl_->AddRectFilled(g.P(x + 30, fy + 8), g.P(x + w - 30, fy + 9), Tint(204, 182, 128, .18f * a));
    TextMid(body_, 20, x + 40, fy + 42, Alpha(C_DIM, a), "队友右上角会收到邀请，按 F9（手柄 L3+R3）就能加入");
    const char* keys = lanPad_ ? "↑↓ 选择    A 邀请    B 关闭" : "↑↓ 选择    Enter 邀请    Esc 关闭";
    TextMid(body_, 20, x + 40, fy + 80, Alpha(C_TEXT, .8f * a), keys);
}
