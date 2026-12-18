// NPC (the author's avatar) at the roundtable: which line she says next. Everything she says is the game's own
// talk (voice and subtitles, one TalkParam row per sentence; her script t198800000 plays a line's sentences in
// order). Abyss only chooses the line: it keeps the next line's number on 7417..7422, the script reads it when she
// is spoken to and raises 7400 once she has begun it, and the host (dll_main PollNpc) then counts it as said.
#pragma once
#include <Windows.h>
#include <algorithm>
#include <cstdint>
#include <ctime>
#include <vector>
#include "abyss_npc_lines.generated.h"

namespace npc_talk {
namespace L = npc_lines;

// Talk script handshake, event flags 7400–7449 (the 7000 bank Abyss can read and write).
constexpr int kFlagSaid = 7400;            // script: the announced line has begun (Abyss counts it and clears this)
constexpr int kFlagLineBit0 = 7417, kLineBits = 6;   // Abyss: next line + 1 (0 = none, the script's fallback)
// 出征设置 (odds_ui.h; her menu's 特异地形): the script raises 7435, Abyss opens the page and clears it; when the
// page closes Abyss raises 7436 (the script waits for it). 7437–7440 (the old level codes) are free again.
constexpr int kFlagOddsOpen = 7435, kFlagOddsClosed = 7436;
// 训练场 (the old level codes 7437–7439): the 训练用品 station's script (m10 t607001000) raises OPEN; Abyss clears it and
// opens the training page (nobody in 3 s: the script opens the game's menu). Page shut: CLOSED, or NATIVE after its 训练用品
// (the script then opens the game's menu).
constexpr int kFlagTrainingOpen = 7437, kFlagTrainingClosed = 7438, kFlagTrainingNative = 7439;
// (abyss_training_more.h): the game's 训练用品 menu got a fifth row 「更多」; Abyss raises MORE when it is picked, the
// script closes the game's menu and waits for the page as after OPEN. Since then the script opens the game's menu first.
constexpr int kFlagTrainingMore = 7440;
// 打开百科 (NPC's menu) and 希罗's (script raises it, Abyss opens the wiki in the browser and clears it) and the
// 双持防御 switch (script writes it, Abyss keeps it in the ini and restores it after a load; m10 / common EMEVD
// keep the switch SpEffect on the player while it is on)
constexpr int kFlagWiki = 7441, kFlagDualGuard = 7442;
constexpr int kFlagCredits = 7446;  //NPC菜单「致谢」: consumed once by Abyss
constexpr int kFlagCreditsDone = 7447;  // Abyss: the roll has closed (her script waits for it, then thanks and bows)
// 遗物仪式 (the round table's table and the map's entry, m10 talk t604001000): its script raises it where the native
// menu opened; Abyss opens the relic page and clears it (the script waits for that)
constexpr int kFlagRelicRite = 7434;   //  联机：7448／7449 是天赋树的（NPC菜单），这里换到空闲的 7434
// how each spoken sentence ended, raised by NPC's script and logged / cleared here:
// the game ended the talk within a second (no voice), at the voice's end, or the script's timer ran out first
constexpr int kFlagProbeEarly = 7443, kFlagProbeEnded = 7444, kFlagProbeTimeout = 7445;
static_assert(L::kCount < (1u << kLineBits));

// Which line she says. The first talk ever is her introduction; the first talk after an expedition answers
// how it went; the first talk of a session, or of a new part of the day, is a greeting; after that a short
// line, now and then (one in five) a long one. Short and long lines come from shuffled bags, so none repeats
// until the rest of its bag has been heard. Choose gives the same line until Commit, so the line can be
// announced before she is spoken to.
class Director {
public:
    enum class Result : uint8_t { None, Won, Lost };
    explicit Director(uint32_t seed) : rng_(seed | 1) { roll_ = Next(); }
    // part: 0 morning (5–11 h), 1 afternoon (11–18 h), 2 evening
    static int PartOfDay() {
        const std::time_t now = std::time(nullptr);
        std::tm local{};
        localtime_s(&local, &now);
        return local.tm_hour >= 5 && local.tm_hour < 11 ? 0 : local.tm_hour >= 11 && local.tm_hour < 18 ? 1 : 2;
    }
    int Choose(bool met, Result result, int part) {
        int line = -1;
        if (!met) line = Random(L::Pool::First);
        else if (result == Result::Won) line = Random(L::Pool::Win);
        else if (result == Result::Lost) line = Random(L::Pool::Lose);
        else if (part != greeted_) line = Random(part == 0 ? L::Pool::Morning : part == 1 ? L::Pool::Afternoon : L::Pool::Evening);
        else if (roll_ % 5 == 0) line = Peek(longBag_, L::Pool::Long);
        else line = Peek(shortBag_, L::Pool::Short);
        if (line < 0) line = Peek(shortBag_, L::Pool::Short);
        return line;
    }
    // `line` (from Choose) has been said.
    void Commit(int line, int part) {
        greeted_ = part;   // an introduction or a result line stands in for the greeting
        for (auto* bag : {&shortBag_, &longBag_})
            if (!bag->empty() && bag->back() == line) bag->pop_back();
        last_ = line;
        roll_ = Next();
    }
private:
    uint32_t Next() { rng_ ^= rng_ << 13; rng_ ^= rng_ >> 17; rng_ ^= rng_ << 5; return rng_; }
    int Random(L::Pool pool) const {
        int count = 0;
        for (const auto& l : L::kLines) count += l.pool == pool;
        if (!count) return -1;
        int k = int((roll_ >> 3) % unsigned(count));
        for (int i = 0; i < int(L::kCount); ++i)
            if (L::kLines[i].pool == pool && k-- == 0) return i;
        return -1;
    }
    int Peek(std::vector<int>& bag, L::Pool pool) {
        if (bag.empty()) {
            for (int i = 0; i < int(L::kCount); ++i) if (L::kLines[i].pool == pool) bag.push_back(i);
            for (size_t i = bag.size(); i > 1; --i) std::swap(bag[i - 1], bag[Next() % i]);
            if (bag.size() > 1 && bag.back() == last_) std::swap(bag.front(), bag.back());
        }
        return bag.empty() ? -1 : bag.back();
    }
    uint32_t rng_, roll_ = 0;
    int greeted_ = -1, last_ = -1;
    std::vector<int> shortBag_, longBag_;
};
}  // namespace npc_talk
