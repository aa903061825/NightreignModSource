// 修改器投票 abyss_ui.cpp after the invitation card): a teammate's game found a
// modifier while the party plays. The others get a card on the same HUD notice band as the invitation
// (top right) with a draining line; F9 (or L3+R3, or a click) votes 请离. Not voting = staying.
// The one found sees the count only. Votes and the verdict come from the DLL (CheatVote).
// Stage 4 (that player only): found while not in co-op, or a join refused; co-op waits for a restart.
// Stage 5 ( the room's host only): a teammate's game never answered the check. Name only, no vote.
namespace {
constexpr float kVoteX = 1160, kVoteY = 80, kVoteH = 140;
constexpr float kVoteHold = 4.f;             // the verdict stays this long, then the card fades
constexpr float kNoticeHold = 6.f;
constexpr float kVoteBandBottom = 112.f / 122;   // MENU_FE_bg_00's lower rule
float VoteMix(float a, float b, float t) { return a + (b - a) * t; }
const char* FoundTitle(std::uint32_t) { return "检测到修改器"; }
}  // namespace

void AbyssUI::FrameVote(const CheatVote& st, UiInput& in, float dt, ImDrawList* dl, ImVec2 screen) {
    dt = std::min(dt, .1f); voteClock_ += dt;
    if (st.stage) {
        voteSelf_ = st.self; voteVotes_ = st.votes; voteNeed_ = std::max(1, st.need); voteVoted_ = st.voted;
        voteLeft_ = st.left; voteTotal_ = std::max(1.f, st.total); votePad_ = st.pad; voteKey_ = st.key ? st.key : "F9";
        if (st.target) voteTarget_ = *st.target;
        voteDetail_.clear();   // the program's file name; the card's fonts carry ASCII only
        if (st.detail && *st.detail) {
            bool ascii = true;
            for (const char* c = st.detail; *c; ++c) ascii = ascii && static_cast<unsigned char>(*c) >= 0x20 && static_cast<unsigned char>(*c) < 0x7f;
            if (ascii) voteDetail_ = st.detail;
        }
    }
    const bool renotice = st.stage >= 4 && voteStage_ == st.stage && st.serial != voteSerial_;   // refused again: show it again
    voteSerial_ = st.serial;
    if (st.stage != voteStage_ || renotice) {
        if (st.stage == 1) { voteAge_ = 0; Emit(AbyssUiCue::Navigate); }
        else if (st.stage >= 2) { voteResultT_ = 0; voteAge_ = st.stage >= 4 ? 0 : voteAge_; Emit(st.stage == 3 ? AbyssUiCue::Cancel : AbyssUiCue::Confirm); }
        if (st.stage) voteShownStage_ = st.stage;
        voteStage_ = st.stage;
    }
    voteAge_ += dt; voteResultT_ += dt; voteFlash_ = std::max(0.f, voteFlash_ - dt);
    const bool on = st.stage == 1 || (st.stage >= 2 && voteResultT_ < (st.stage >= 4 ? kNoticeHold : kVoteHold));
    voteVis_ = std::clamp(voteVis_ + (on ? dt / .3f : -dt / .8f), 0.f, 1.f);
    if (voteVis_ <= 0) return;
    voteY_ = VoteMix(voteY_, InviteActive() ? kVoteY + 150 : kVoteY, std::min(1.f, dt * 10));
    if (st.stage == 1 && !st.self && !st.voted && voteVis_ > .2f) {
        bool hit = false;
        if (dl && in.click && in.mouse.x >= 0) hit = Hit({(in.mouse.x - off_.x) / s_, (in.mouse.y - off_.y) / s_}, kVoteX + (kW - kVoteX) * .15f, voteY_, (kW - kVoteX) * .85f, kVoteH);
        if (in.invite || hit) { voteCast_ = true; voteFlash_ = .45f; Emit(AbyssUiCue::Confirm); in.invite = false; in.click = false; }
    }
    if (!dl) return;
    BeginCanvas(dl, screen);
    DrawVote(Ease(voteVis_));
}

void AbyssUI::DrawVote(float a) {
    const int stage = voteShownStage_;
    const float sx = (1 - a) * 56, x = kVoteX + sx, y = voteY_, h = kVoteH, w = kW - x + sx;
    const float pulse = .5f + .5f * sinf(voteClock_ * 6.2832f / 2.4f);
    const ImU32 warn = C_COST;
    Img("MENU_FE_bg_00", x, y, w, h, Tint(255, 255, 255, .96f * a));
    if (voteFlash_ > 0) Img("VEIL_GLOW", x + w * .2f, y - 12, w * .8f, h + 24, Tint(255, 214, 190, .55f * voteFlash_ / .45f * a));
    if (const float t = voteAge_ / 1.1f; t < 1 && stage == 1)   // a light passes once along the band as it arrives
        Img("VEIL_GLOW", VoteMix(x + 140, kW - 60, Smooth(t)) - 130 + sx, y + 4, 260, h - 8, Tint(255, 200, 180, .4f * sinf(3.1416f * t) * a));

    const float ax = 1380 + sx, ay = y + 66, pop = EaseBack(voteAge_ / .4f);
    SoftDot(ax, ay, 132, stage == 1 || stage >= 4 ? Tint(214, 128, 112, (.14f + .10f * pulse) * a) : Tint(200, 190, 170, .12f * a));
    Avatar(voteTarget_, ax, ay, std::max(1.f, 34 * pop), a);
    const float tx = 1438 + sx;
    const char* key = votePad_ ? "L3+R3" : voteKey_;
    char count[24]; std::snprintf(count, sizeof count, "%d/%d", std::min(voteVotes_, voteNeed_), voteNeed_);

    if (stage == 5) {
        TextMid(bold_, 27, tx, y + 50, Alpha(warn, a), "未运行作弊检测");
        DrawName(voteTarget_, tx, y + 88, 22, Alpha(C_TEXT, a), 300);
    } else if (!voteSelf_) {
        const char* title = stage == 2 ? "已请离" : stage == 3 ? "未请离" : FoundTitle(voteReasons_);
        TextMid(bold_, 27, tx, y + 40, Alpha(stage == 1 ? warn : C_TEXT, a), title);
        DrawName(voteTarget_, tx, y + 74, 22, Alpha(stage == 2 ? C_DIM : C_TEXT, a), 300);
        if (stage == 1) {
            TextMid(body_, 20, tx, y + 104, Alpha(C_DIM, a), "请离");
            TextMid(bold_, 20, tx + TextW(body_, 20, "请离") + 8, y + 104, Alpha(C_TEXT, a), count);
            if (voteVoted_) {
                const float done = TextW(body_, 22, "已投票");
                TextMid(body_, 22, 1892 + sx - done, y + 104, Alpha(C_DIM, a), "已投票");
            } else {
                const float kick = TextW(bold_, 24, "请离");
                TextMid(bold_, 24, 1892 + sx - kick, y + 104, Alpha(C_TEXT, a), "请离");
                KeyCap(key, 1892 + sx - kick - 10 - (TextW(bold_, 20, key) + 20), y + 104, a);
            }
        }
    } else {
        const char* title = stage == 2 ? "你已被请离" : stage == 3 ? "投票未通过" : FoundTitle(voteReasons_);
        TextMid(bold_, 27, tx, y + 40, Alpha(stage == 1 || stage == 4 ? warn : C_TEXT, a), title);
        if (stage == 1) {
            TextMid(body_, 22, tx, y + 74, Alpha(C_TEXT, a), "队友正在投票");
            TextMid(body_, 20, tx, y + 104, Alpha(C_DIM, a), "请离");
            TextMid(bold_, 20, tx + TextW(body_, 20, "请离") + 8, y + 104, Alpha(C_TEXT, a), count);
        } else if (stage == 2) {
            TextMid(body_, 22, tx, y + 74, Alpha(C_DIM, a), "重启游戏后才能联机");
        } else if (stage == 4) {
            if (!voteDetail_.empty()) TextMid(body_, 20, tx, y + 74, Alpha(C_DIM, a), voteDetail_.c_str());
            TextMid(body_, 22, tx, voteDetail_.empty() ? y + 74 : y + 104, Alpha(C_TEXT, a), "重启游戏后才能联机");
        }
    }
    if (stage == 1) {   // the lower rule drains until the vote closes
        const float left = std::clamp(voteLeft_ / voteTotal_, 0.f, 1.f), ly = y + h * kVoteBandBottom, x0 = 1330 + sx, x1 = x0 + 560 * left;
        dl_->AddRectFilled(g.P(x0, ly - 1), g.P(x1, ly + 1.5f), Alpha(warn, .9f * a));
        SoftDot(x1, ly, 26, Tint(255, 190, 170, .8f * a));
    }
}
