// 加载提示按随机顺序轮换，全部显示一遍后重新洗牌。
#pragma once
#include <algorithm>
#include <cstdint>
#include <random>
#include <string>
#include <vector>
#include <windows.h>
#include "abyss_loading.h"
#include "ui_draw.h"

namespace loadtips {

struct Tip { const char* title; const char* body; const char* padBody; };

inline constexpr Tip kTips[] = {
    {"MOD 设置", "按 F7 打开 MOD 设置，可以调整画面特效、伤害统计、按键、手柄与战斗。", nullptr},
    {"任务列表", "按 J 查看本局的任务目标和阶段奖励。", nullptr},
    {"查看队友", "局内按 ～ 查看队友的遗物与天赋。", nullptr},
    {"本局记录", "按 L 查看本局获得和失去的装备与潜在能力。", nullptr},
    {"队伍聊天", "按 Enter 给队友发消息。", nullptr},
    {"表情轮盘", "按住 Tab 打开表情轮盘，可以导入自己的表情图片。", "长按 View 键打开表情轮盘，可以导入自己的表情图片。"},
    {"跳跃攻击", "近战跳跃攻击下落得越高，伤害与削韧越高。", nullptr},
    {"连续攻击", "弓弩、魔法和祷告命中也会累积连续攻击。", nullptr},
    {"骤死与发狂", "绝大多数敌人、夜晚头目和夜王都会受到骤死与发狂的影响。", nullptr},
    {"中毒与腐败", "中毒和猩红腐败可以在敌人身上无限叠层。", nullptr},
    {"催眠", "被催眠的敌人更容易被打出失衡。", nullptr},
    {"施法速度", "灵巧和咏唱速度遗物的加成上限已被大幅提高。", nullptr},
    {"召唤攻击", "召唤出的攻击也能享受魔法、祷告、近战等加成。比如连续攻击时释放的火焰蛇，能享受祷告加成。", nullptr},
    {"出售武器", "商店里的「出售武器」可以把武器卖成卢恩。", nullptr},
    {"遗物仪式", "按 ～ 打开遗物仪式。", nullptr},
    {"遗物多选", "遗物一览的「多选」可以一次卖出或喜爱多件遗物。", nullptr},
    {"选角", "选角时按 ～ 或 M 切换遗物与天赋预设。", "选角时按 View 键切换遗物与天赋预设。"},
    {"出征设置", "与向导对话打开「出征设置」，可以调整特异地形和夜王的出现概率。", nullptr},
    {"训练场", "训练场的「训练用品」里选择「更多」，可以生成武器、召唤敌人。", nullptr},
    {"异常量表", "异常量表的显示位置可以在启动器的「设置」里更改。", nullptr},
};
inline constexpr int kCount = int(sizeof kTips / sizeof kTips[0]);

// the original em size). ImGui's size is the font's line box (ascent - descent = 1.437 em for Noto Serif SC):
// asked at 23 the glyphs came out at 16 px, a third smaller than the mockup. Positions below are in em, as the mockup.
inline constexpr float kPxPerEm = 1.437f, kTitleEm = 32, kBodyEm = 23;
//  The game's loading screen is not plain black; its ghostly bird
// sits bottom left (about x 140-425, y 845-1015 here) and the text lay on it. The text now starts right of the bird, level with it;
// the wrap stops short of the loading streak bottom right (from about x 1410).
inline constexpr float kX = 470, kBottom = 970, kLineW = 480, kWrapW = 900;
inline constexpr float kTitlePx = kTitleEm * kPxPerEm, kBodyPx = kBodyEm * kPxPerEm;
//  字号 100% is kBaseScale of the sizes
// above; the launcher's 设置 → 游戏界面 writes [Display] loading_tip_size (percent) in the player's settings.ini, read at start.
// Text, gold line and spacing scale together from the bottom left corner; the wrap width stays.
inline constexpr float kBaseScale = .8f;
inline constexpr int kSizeMin = 70, kSizeMax = 150, kSizeDefault = 100;
inline constexpr int ClampSize(int pct) { return pct < kSizeMin ? kSizeMin : pct > kSizeMax ? kSizeMax : pct; }
inline constexpr std::uint32_t kDelayMs = 300, kFadeInMs = 450, kFadeOutMs = 250;
// 轮换: a tip stays kShowMs (fade-in included), fades out over kSwapMs, the next one fades in
inline constexpr std::uint32_t kShowMs = 5000, kSwapMs = 300;

class State {
public:
    int force = -1;          // preview only (--loading-tip N): this tip, fully shown, no load needed
    bool simulate = false;   // preview only (--loading-sim): a load that started with the preview and never ends
    int size = kSizeDefault; // 字号, percent (ClampSize)

    // Once per frame, before the idle check: true while a tip is on screen or fading out (a frame must be built).
    bool Update(const abyss_loading::Info& load, bool pad) {
        if (force >= 0 && force < kCount) { tip_ = force; alpha_ = 1; pad_ = pad; return true; }
        const ULONGLONG now = GetTickCount64();
        abyss_loading::Info in = load;
        if (simulate) { if (!simStart_) simStart_ = now; in.active = true; in.id = 1; in.elapsedMs = std::uint32_t(now - simStart_); }
        if (in.active) {
            if (!on_ || in.id != id_) { on_ = true; id_ = in.id; tip_ = -1; endAt_ = 0; }
            const std::uint32_t e = in.elapsedMs;
            if (tip_ < 0 && e >= kDelayMs) { tip_ = Pick(); shownAt_ = e; pad_ = pad; }   // a moment in: short loads show none
            if (tip_ >= 0 && e - shownAt_ >= kShowMs + kSwapMs) { tip_ = Pick(); shownAt_ = e; pad_ = pad; }
            if (tip_ < 0) alpha_ = 0;
            else {
                const std::uint32_t t = e - shownAt_;
                alpha_ = t < kShowMs ? uidraw::Ease(float(t) / kFadeInMs) : 1 - float(t - kShowMs) / kSwapMs;
            }
            fadeFrom_ = alpha_;
        } else if (on_) {
            if (!endAt_) endAt_ = now;
            alpha_ = fadeFrom_ * (1 - float(now - endAt_) / kFadeOutMs);
            if (alpha_ <= 0 || tip_ < 0) { on_ = false; tip_ = -1; alpha_ = 0; }
        }
        return tip_ >= 0 && alpha_ > 0;
    }

    void Draw(ImDrawList* dl, const SpriteBank* sp, ImVec2 screen, ImFont* body, ImFont* bold) const {
        if (tip_ < 0 || alpha_ <= 0) return;
        uidraw::Begin(dl, sp, screen);
        const Tip& t = kTips[tip_];
        const std::string text = abyss_i18n::Tr(pad_ && t.padBody ? t.padBody : t.body);
        // too long for one line: each sentence starts its own line, then wraps by width
        const float k = kBaseScale * float(ClampSize(size)) / 100;
        const float titleEm = kTitleEm * k, bodyEm = kBodyEm * k, titlePx = kTitlePx * k, bodyPx = kBodyPx * k, lineW = kLineW * k;
        std::vector<std::string> lines;
        if (body->CalcTextSizeA(bodyPx * uitext::scale, FLT_MAX, 0, text.c_str()).x <= kWrapW) lines.push_back(text);
        else for (const std::string& s : Sentences(text)) for (std::string& l : uidraw::WrapRaw(body, bodyPx, s.c_str(), kWrapW)) lines.push_back(std::move(l));
        const float lh = bodyEm * 1.6f;
        const float ly = kBottom - lh * float(lines.size()) - bodyEm * .7f;
        const float ty = ly - titleEm * 1.55f;
        const float a = alpha_;
        uidraw::Text(bold, titlePx, kX, ty, uidraw::Tint(232, 222, 196, a), t.title, 0, 0, 1.45f, false);
        // the line: gold, fading out to the right (in steps, as the mockup's falloff)
        const int steps = 24;
        for (int i = 0; i < steps; ++i) {
            const float u0 = float(i) / steps, u1 = float(i + 1) / steps;
            const float k0 = std::pow(1 - u0, 1.5f), k1 = std::pow(1 - u1, 1.5f);
            dl->AddRectFilledMultiColor(uidraw::g.P(kX + lineW * u0, ly), uidraw::g.P(kX + lineW * u1, ly + 1.2f),
                                        uidraw::Tint(200, 180, 130, a * .6f * k0), uidraw::Tint(200, 180, 130, a * .6f * k1),
                                        uidraw::Tint(200, 180, 130, a * .6f * k1), uidraw::Tint(200, 180, 130, a * .6f * k0));
        }
        float y = ly + bodyEm * .7f;
        for (const std::string& l : lines) {
            uidraw::TextDraw(body, bodyPx, kX, y, uidraw::Tint(196, 190, 176, a), l.c_str(), 0, 0, 1.6f, false);
            y += lh;
        }
    }

    int Shown() const { return tip_; }

private:
    int Pick() {
        std::vector<int>& deck = deck_;
        if (deck.empty()) {
            for (int i = 0; i < kCount; ++i) deck.push_back(i);
            if (!seeded_) { LARGE_INTEGER q{}; QueryPerformanceCounter(&q); rng_.seed(unsigned(q.QuadPart)); seeded_ = true; }
            std::shuffle(deck.begin(), deck.end(), rng_);
            if (deck.size() > 1 && deck.back() == last_) std::swap(deck.front(), deck.back());   // drawn from the back
        }
        last_ = deck.back();
        deck.pop_back();
        return last_;
    }
    // split after 。！？ (CJK) or ". " (Latin), the terminator kept
    static std::vector<std::string> Sentences(const std::string& s) {
        std::vector<std::string> out;
        std::string cur;
        for (size_t i = 0; i < s.size();) {
            unsigned c = 0;
            const int n = ImTextCharFromUtf8(&c, s.c_str() + i, s.c_str() + s.size());
            if (n <= 0) break;
            cur.append(s, i, size_t(n));
            i += size_t(n);
            const bool latinEnd = (c == '.' || c == '!' || c == '?') && i < s.size() && s[i] == ' ';
            if (c == 0x3002 || c == 0xFF01 || c == 0xFF1F || latinEnd) {
                if (latinEnd) ++i;
                if (i < s.size()) { out.push_back(cur); cur.clear(); }
            }
        }
        if (!cur.empty()) out.push_back(cur);
        return out;
    }

    bool on_ = false, pad_ = false, seeded_ = false;
    std::uint16_t id_ = 0;
    int tip_ = -1, last_ = -1;
    float alpha_ = 0, fadeFrom_ = 0;
    std::uint32_t shownAt_ = 0;   // the load's elapsed ms when the tip on screen came up
    ULONGLONG endAt_ = 0, simStart_ = 0;
    std::vector<int> deck_;
    std::mt19937 rng_;
};

}  // namespace loadtips
