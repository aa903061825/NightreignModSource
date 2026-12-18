// Teammate at the hub when the room owner opens its 永夜 screen (included by abyss_ui.cpp after the room UI).
// An invitation card slides in at the top right on the game's own HUD notice band, waits 10 s with a
// draining gold line, then folds into a corner badge that stays while the owner's screen is up.
// The key (F9 by default, or L3+R3) or a click on either opens the teammate screen.
namespace {
constexpr float kInviteLife = 10.f;               // the card, before it folds into the badge
constexpr uint64_t kInviteGapMs = 45000;          // a new card at most this often; otherwise the badge nudges
constexpr float kCardX = 1160, kCardY = 80, kCardH = 140;
constexpr float kBadgeX = 1440, kBadgeY = 96, kBadgeH = 62;
// MENU_FE_bg_00 is 122 px tall with its lower blue rule at 112.
constexpr float kBandBottom = 112.f / 122;
float Mix(float a, float b, float t) { return a + (b - a) * t; }
}  // namespace

void AbyssUI::FrameInvite(const PartyInvite& st, const UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    dt = std::min(dt, .1f); inviteClock_ += dt;
    if (st.host) inviteHost_ = *st.host;
    const bool on = st.hostOpen && st.allowed && inviteHost_.id;
    if (st.hostOpen && !inviteHostWas_ && inviteHost_.id) {   // the owner just opened its screen
        const uint64_t now = GetTickCount64();
        if (st.allowed && (!inviteCardAt_ || now - inviteCardAt_ >= kInviteGapMs)) {
            inviteCard_ = true; inviteAge_ = 0; inviteMorph_ = 0; inviteCardAt_ = now;
            Emit(AbyssUiCue::Navigate);
        } else inviteNudge_ = 0;
    }
    inviteHostWas_ = st.hostOpen;
    if (inviteCard_) { inviteAge_ += dt; if (inviteAge_ >= kInviteLife || !st.allowed) inviteCard_ = false; }
    inviteMorph_ = std::clamp(inviteMorph_ + (inviteCard_ ? -dt : dt) / .45f, 0.f, 1.f);
    inviteVis_ = std::clamp(inviteVis_ + (on ? dt / .3f : -dt / .8f), 0.f, 1.f);
    inviteNudge_ += dt; inviteFlash_ = std::max(0.f, inviteFlash_ - dt);
    if (inviteVis_ <= 0) { inviteCard_ = false; inviteMorph_ = 1; return; }
    if (!dl) return;
    BeginCanvas(dl, screen);
    const float m = Smooth(inviteMorph_);
    const float x = Mix(kCardX, kBadgeX, m), y = Mix(kCardY, kBadgeY, m), h = Mix(kCardH, kBadgeH, m);
    if (on && inviteVis_ > .2f && !inviteOpen_) {
        bool hit = false;
        if (in.click && in.mouse.x >= 0) hit = Hit({(in.mouse.x - off_.x) / s_, (in.mouse.y - off_.y) / s_}, x + (kW - x) * .15f, y, (kW - x) * .85f, h);
        if (in.invite || hit) { inviteOpen_ = true; inviteFlash_ = .45f; Emit(AbyssUiCue::Confirm); }
    }
    DrawInvite(st, Ease(inviteVis_));
}

float AbyssUI::KeyCap(const char* label, float x, float cy, float a) {
    const float px = 20, w = TextW(bold_, px, label) + 20, h = 30;
    dl_->AddRectFilled(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Tint(14, 14, 24, .88f * a), 4 * s_);
    dl_->AddRect(g.P(x, cy - h / 2), g.P(x + w, cy + h / 2), Alpha(C_TEXT, .7f * a), 4 * s_, 0, 1.4f * s_);
    TextMid(bold_, px, x + w / 2, cy, Alpha(C_TEXT, a), label, .5f);
    return w;
}

void AbyssUI::DrawInvite(const PartyInvite& st, float a) {
    const abyss_party::Member& host = inviteHost_;
    const float m = Smooth(inviteMorph_), sx = (1 - a) * 56;   // slides in from the right edge, out the same way
    const float x = Mix(kCardX, kBadgeX, m) + sx, y = Mix(kCardY, kBadgeY, m), h = Mix(kCardH, kBadgeH, m), w = kW - x + sx;
    const float pulse = .5f + .5f * sinf(inviteClock_ * 6.2832f / 2.4f);
    const char* key = st.pad ? "L3+R3" : st.key;
    Img("MENU_FE_bg_00", x, y, w, h, Tint(255, 255, 255, .96f * a));
    if (inviteFlash_ > 0) Img("VEIL_GLOW", x + w * .2f, y - 12, w * .8f, h + 24, Tint(255, 236, 190, .55f * inviteFlash_ / .45f * a));

    if (const float ca = a * (1 - Smooth(m / .5f)); ca > 0) {   // the card
        if (const float t = inviteAge_ / 1.1f; t < 1)               // a light passes once along the band as it arrives
            Img("VEIL_GLOW", Mix(x + 140, kW - 60, Smooth(t)) - 130 + sx, y + 4, 260, h - 8, Tint(255, 230, 180, .4f * sinf(3.1416f * t) * ca));
        const float ax = 1380 + sx, ay = y + 66, pop = EaseBack(inviteAge_ / .4f);
        SoftDot(ax, ay, 132, Tint(232, 200, 130, (.14f + .10f * pulse) * ca));
        Avatar(host, ax, ay, std::max(1.f, 34 * pop), ca);
        float tx = 1438 + sx;
        tx += DrawName(host, tx, y + 40, 27, Alpha(C_HOST, ca), 250);
        TextMid(bold_, 27, tx + 8, y + 40, Alpha(C_TEXT, ca), st.chosen ? (st.curse ? "确认了深渊" : "确认了永夜") : (st.curse ? "打开了深渊" : "打开了永夜"));
        TextMid(body_, 21, 1438 + sx, y + 72, Alpha(C_DIM, ca), st.chosen ? "出发前还能进去看看，提提建议" : "一起看看设置，给房主提建议？");
        TextMid(body_, 20, 1438 + sx, y + 103, Alpha(C_DIM, .8f * ca), "稍后右上方随时能进");
        const float open = TextW(bold_, 24, "打开");   // the answer sits bottom right: key, then 打开
        TextMid(bold_, 24, 1892 + sx - open, y + 103, Alpha(C_TEXT, ca), "打开");
        KeyCap(key, 1892 + sx - open - 10 - (TextW(bold_, 20, key) + 20), y + 103, ca);
        if (inviteCard_) {   // the lower rule drains in gold until the card folds away
            const float left = std::clamp(1 - inviteAge_ / kInviteLife, 0.f, 1.f), ly = y + h * kBandBottom, x0 = 1330 + sx, x1 = x0 + 560 * left;
            dl_->AddRectFilled(g.P(x0, ly - 1), g.P(x1, ly + 1.5f), Alpha(C_HOST, .9f * ca));
            SoftDot(x1, ly, 26, Tint(255, 230, 170, .8f * ca));
        }
    }
    if (const float ba = a * Smooth((m - .5f) / .5f); ba > 0) {   // the corner badge
        const float ax = 1530 + sx, ay = y + h * .5f;
        const float nudge = inviteNudge_ < .5f ? sinf(3.1416f * inviteNudge_ / .5f) : 0;
        SoftDot(ax, ay, 84 + 40 * nudge, Tint(232, 200, 130, (.14f + .16f * pulse + .3f * nudge) * ba));
        Avatar(host, ax, ay, 17 * (1 + .3f * nudge), ba);
        const float tx = 1558 + sx, open = TextW(body_, 21, "打开");
        const char* lead = st.chosen ? "房主已确认" : "房主正在设置";
        TextMid(body_, 21, tx, ay, Alpha(C_TEXT, ba), lead);
        TextMid(body_, 21, tx + TextW(body_, 21, lead), ay, Alpha(C_ABYSS, ba), st.curse ? "深渊" : "永夜");
        TextMid(body_, 21, 1892 + sx - open, ay, Alpha(C_TEXT, ba), "打开");
        KeyCap(key, 1892 + sx - open - 8 - (TextW(bold_, 20, key) + 20), ay, ba);
    }
}
