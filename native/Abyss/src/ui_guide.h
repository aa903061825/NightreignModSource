// 新手引导:
// a few steps over a page the first time it opens. The page dims but for one spot; a note beside it (深渊's 勇敢举动 note:
// the dark plate in the game's frame, a pointer to the spot) names the spot in a line or two. 下一步 = a click, Enter /
// Space / A, → / ↓; ← / ↑ a step back; 跳过 = Q / Esc / B or its button. Done or skipped = seen: [Guide] <page> = 1 in
// EldenNR-Abyss.ini (the relic 设置's 新手引导 clears both pages').
// The data here; the drawing and the keys (ui_guide_draw.h) only in the pages' own .cpp files.
#pragma once
#include <string>
#include <vector>
#include "imgui.h"

namespace uiguide {

struct Step {
    float x = 0, y = 0, w = 0, h = 0;   // the spot (1920 x 1080 virtual px); w 0: none, the note in the middle of the screen
    std::string title, text;
};

struct Guide {
    std::vector<Step> steps;
    const char* backKey = "Q";   // 跳过's key on the keyboard: the page's own 返回 (遗物 Q, 天赋树 Esc)
    int at = -1;          // the step up, -1: none (the page has its input back)
    int shown = 0;        // the step drawn (the last one while the guide fades out)
    float t = 0;          // seconds since the step came up
    float in = 0;         // the guide's fade, 0..1
    float spot[4] = {960, 540, 0, 0};   // the spot as drawn: it slides from one step's to the next
    // the note and its buttons as last drawn (the clicks go by them)
    float note[4] = {}, next[4] = {}, skip[4] = {};
    bool Live() const { return at >= 0; }
    bool Shown() const { return at >= 0 || in > 0; }
    int Count() const { return int(steps.size()); }
};

}  // namespace uiguide
