// place (Core's PickPartner, v30: beside an attack number), so two of them can be on one relic.
#pragma once
#include <vector>
namespace must_room {
constexpr int kMax = 3;
struct Line { int slot, slots; bool attack = false; };   // slot 0 特色, 1 a number; slots: bit 0 a 特色's place, bit 1 a number's; attack: has a budget
// 0 room, 1 no place left for a 特色, 2 none for a number, 3 three already, 4 a draw never gives these together
// drawn: for relics as they are drawn (自动标记). The 背包 filter stays wider: old and 自制 relics hold more than a draw gives.
template <class Of> int Check(const std::vector<int>& must, int e, Of of, bool drawn = false) {
    int feature = 0, fixed = 0, number = 0, plain = 0, flexible = 0;
    const auto add = [&](int x) {
        const Line l = of(x);
        if (l.slot == 0) { ++feature; fixed += !(l.slots & 2); flexible += (l.slots & 2) && !l.attack; }
        number += l.slot == 1; plain += l.slot == 1 && !l.attack;
    };
    for (int x : must) add(x);
    add(e);
    const bool isFeature = of(e).slot == 0;
    if (fixed > 1 || feature > 2 || (feature > 1 && number > 1)) return isFeature ? 1 : 2;
    if (number > 2) return 2;
    if (drawn && feature > 1 && (plain || !flexible)) return 4;   // the second 特色 only ever comes with an attack number
    return int(must.size()) >= kMax ? 3 : 0;
}
}
