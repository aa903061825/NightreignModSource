// Gamepad trigger state machine, settings round trip and the wheel layout file.
#include "../source/EmoteConfig.h"
#include "../source/EmotePages.h"
#include <cstdio>
namespace c = ew::config;
namespace p = ew::config::pad;
namespace {
unsigned checks = 0, failures = 0;
void Check(bool v, const char* e, int line) { ++checks; if (!v) { ++failures; std::printf("FAIL line %d: %s\n", line, e); } }
#define CHECK(v) Check((v), #v, __LINE__)
c::PadState Pad(std::uint32_t buttons, float rx = 0, float ry = 0) { c::PadState s; s.connected = true; s.buttons = buttons; s.rx = rx; s.ry = ry; return s; }
ew::library::Info Sticker(const wchar_t* file, std::uint8_t id, ew::library::Origin origin = ew::library::Origin::Builtin) {
    ew::library::Info i; i.file = file; i.hash[0] = id; i.origin = origin; i.state = ew::library::State::Ready; return i;
}
std::wstring TempPath(const wchar_t* name) { wchar_t dir[MAX_PATH]{}; GetTempPathW(MAX_PATH, dir); return std::wstring(dir) + name; }
}
int main() {
    {   // single button: tap passes to the game, hold opens the wheel
        c::PadTracker t; c::PadCombo combo; combo.trigger = p::View; combo.holdMs = 300; t.Configure(combo, true);
        CHECK(t.Mask(p::View).hide & p::View);                       // hidden from the first poll
        auto o = t.Update(Pad(p::View), 1000, false); CHECK(!o.held);
        o = t.Update(Pad(0), 1100, false); CHECK(!o.held);
        CHECK(t.Mask(0).inject == p::View);                           // tap replayed to the game
        t.Update(Pad(0), 1300, false); CHECK(t.Mask(0).inject == 0);
        t.Update(Pad(p::View), 2000, false); o = t.Update(Pad(p::View), 2310, false); CHECK(o.held && t.Active());
        CHECK(t.Mask(p::View | p::A).hide & p::A); CHECK(t.Mask(0).hideRightStick);
        o = t.Update(Pad(p::View | p::RB, 0.0f, 0.9f), 2330, true); CHECK(o.page == 1 && o.aim && o.ay < -0.9f); // stick up = screen up
        o = t.Update(Pad(p::View | p::RB), 2350, true); CHECK(o.page == 0);
        o = t.Update(Pad(p::View | p::A), 2370, true); CHECK(o.send);
        o = t.Update(Pad(p::A), 2390, true); CHECK(!o.held);
        CHECK(t.Mask(p::A).hide & p::A);                              // the A used to send stays ours until released
        t.Update(Pad(0), 2410, false); CHECK(!(t.Mask(p::A).hide & p::A)); CHECK(t.Mask(0).inject == 0);
    }
    {   // releasing after a hold does not replay a tap or reopen
        c::PadTracker t; c::PadCombo combo; combo.trigger = p::View; combo.holdMs = 200; t.Configure(combo, true);
        t.Update(Pad(p::View), 0, false); t.Update(Pad(p::View), 250, false); CHECK(t.Active());
        t.Update(Pad(0), 300, true); CHECK(!t.Active() && t.Mask(0).inject == 0);
    }
    {   // two-button combo: modifier held back, trigger opens immediately
        c::PadTracker t; c::PadCombo combo; combo.modifier = p::View; combo.trigger = p::Y; combo.holdMs = 300; t.Configure(combo, true);
        CHECK(!(t.Mask(p::Y).hide & p::Y));                           // Y alone is never delayed
        t.Update(Pad(p::View), 0, false); CHECK(t.Mask(p::View | p::Y).hide & p::Y);
        auto o = t.Update(Pad(p::View | p::Y), 50, false); CHECK(o.held);
        o = t.Update(Pad(p::View), 80, true); CHECK(!o.held);
        // modifier held alone too long: handed back to the game
        c::PadTracker u; u.Configure(combo, true); u.Update(Pad(p::View), 0, false); u.Update(Pad(p::View), 400, false);
        CHECK(!(u.Mask(p::View).hide & p::View));
    }
    {   // a wheel held open too long (stuck or phantom button) closes and hands the button back
        c::PadTracker t; c::PadCombo combo; combo.trigger = p::View; combo.holdMs = 300; t.Configure(combo, true);
        t.Update(Pad(p::View), 0, false); auto o = t.Update(Pad(p::View), 350, false); CHECK(o.held);
        o = t.Update(Pad(p::View), 350 + c::PadTracker::MaxOpenMs - 10, true); CHECK(o.held && !o.timedOut);
        o = t.Update(Pad(p::View), 350 + c::PadTracker::MaxOpenMs, true); CHECK(!o.held && o.cancel && o.timedOut);
        CHECK(!(t.Mask(p::View | p::RB).hide & (p::View | p::RB)) && !t.Mask(0).hideRightStick); // the game gets everything back
        o = t.Update(Pad(p::View), 30000, false); CHECK(!o.held && !o.timedOut && !t.Active());  // still down: not reopened
        t.Update(Pad(0), 30100, false); CHECK(t.Mask(0).inject == 0);                             // release is not a tap
        t.Update(Pad(p::View), 31000, false); o = t.Update(Pad(p::View), 31310, false); CHECK(o.held); // a new press works
    }
    {   // suspended (no focus, panel or chat box): nothing hidden; a button held across it is not a press
        c::PadTracker t; c::PadCombo combo; combo.trigger = p::View; combo.holdMs = 300; t.Configure(combo, true);
        t.Update(Pad(p::View), 0, false); t.Update(Pad(p::View), 350, false); CHECK(t.Active());
        t.Suspend();
        CHECK(!t.Active() && t.Mask(p::View | p::A).hide == 0 && t.Mask(0).inject == 0 && !t.Mask(0).hideRightStick);
        auto o = t.Update(Pad(p::View), 400, false); o = t.Update(Pad(p::View), 900, false); CHECK(!o.held);
        t.Update(Pad(0), 950, false); CHECK(t.Mask(0).inject == 0);
        CHECK(t.Mask(p::View).hide & p::View);                                                    // guard back once updates resume
        t.Update(Pad(p::View), 1000, false); o = t.Update(Pad(p::View), 1310, false); CHECK(o.held);
    }
    {   // input hiding fails open when the overlay's input pass stops
        CHECK(!c::InputFresh(0, 100));
        CHECK(c::InputFresh(1000, 1000) && c::InputFresh(1000, 1000 + c::InputBeatMs - 1) && !c::InputFresh(1000, 1000 + c::InputBeatMs));
        CHECK(c::InputFresh(1000, 990));                                                           // reader's tick a little behind
    }
    {   // disabled: nothing is hidden
        c::PadTracker t; c::PadCombo combo; t.Configure(combo, false); t.Update(Pad(p::View), 0, false);
        CHECK(t.Mask(p::View).hide == 0); CHECK(!t.Update(Pad(p::View), 900, false).held);
    }
    {   // names
        c::PadCombo combo; CHECK(c::ParsePadCombo("View+RB", combo) && combo.modifier == p::View && combo.trigger == p::RB);
        CHECK(c::ParsePadCombo("lt", combo) && combo.modifier == 0 && combo.trigger == p::LT);
        CHECK(!c::ParsePadCombo("View+View", combo) && !c::ParsePadCombo("Nope", combo));
        CHECK(c::PadComboId({p::LB, p::Y, 0}) == "LB+Y");
    }
    {   // ini: owned keys rewritten in place, comments and other keys preserved
        const std::wstring ini = TempPath(L"EmoteBindingsTest.ini");
        c::WriteText(ini, "[EmoteWheel]\r\n; 注释\r\nWheelKey=9\r\nHeadHeight=2.5\r\n");
        c::Settings s = c::Load(ini); CHECK(s.wheel.key == VK_TAB && s.headHeight > 2.49f && s.prevPageKey == 'Q' && s.gamepad);
        s.wheel = {VK_CONTROL, 'T'}; s.prevPageKey = 'Z'; s.nextPageKey = 'C'; s.padWheel = {p::LB, p::Y, 150}; s.gamepad = false; s.durationMs = 4500;
        CHECK(c::SaveBindings(ini, s));
        const c::Settings r = c::Load(ini);
        CHECK(r.wheel.key == 'T' && r.wheel.modifier == VK_CONTROL && r.prevPageKey == 'Z' && r.nextPageKey == 'C');
        CHECK(r.padWheel.modifier == p::LB && r.padWheel.trigger == p::Y && r.padWheel.holdMs == 150 && !r.gamepad && r.durationMs == 4500 && r.headHeight > 2.49f);
        std::string text; c::ReadText(ini, text); CHECK(text.find("; 注释") != std::string::npos && text.find("HeadHeight=2.5") != std::string::npos);
        // trigger quick release: on by default (old ini files have no such key), its keys survive SaveBindings
        CHECK(r.triggerQuick && r.triggerDropPct == 30 && r.triggerRisePct == 10);
        c::WriteText(ini, text + "GamepadTriggerQuickRelease=0\r\nGamepadTriggerReleaseDrop=45\r\nGamepadTriggerPressRise=99\r\n");
        c::Settings q = c::Load(ini); CHECK(!q.triggerQuick && q.triggerDropPct == 45 && q.triggerRisePct == 10); // out-of-range rise falls back
        CHECK(c::SaveBindings(ini, q));
        q = c::Load(ini); CHECK(!q.triggerQuick && q.triggerDropPct == 45);
        DeleteFileW(ini.c_str());
    }
    {   // layout: default pages, file round trip, unplaced stickers, missing files
        std::vector<ew::library::Info> stickers;
        for (std::uint8_t k = 0; k < 10; ++k) { wchar_t name[16]; swprintf_s(name, L"%02u.gif", k + 1u); stickers.push_back(Sticker(name, static_cast<std::uint8_t>(k + 1))); }
        auto pages = ew::ui::BuildPages(stickers);
        CHECK(pages.size() == 5 && pages[0].title == "表情 1" && pages[3].title == "动作" && pages[3].Mask() == 0xFF && pages[1].Mask() == 0x03);
        CHECK(pages[2].title == "快捷语" && pages[2].Mask() == 0xFF && pages[2].items[0].phrase == "跟我来" && !pages[2].items[0].sticker && pages[2].items[0].gesture < 0);
        CHECK(pages[4].title == "动作 2" && pages[4].Mask() == 0x03 && pages[4].items[0].gesture == 91 && pages[4].items[1].gesture == 98);
        CHECK(ew::ui::GestureByName("盘腿坐") == 91 && ew::ui::GestureByName("有何贵干") == 98);
        ew::ui::Layout layout; layout.present = true; layout.appendUnplaced = true;
        ew::ui::LayoutPage mine; mine.title = "常用";
        mine.slots[0].kind = ew::ui::LayoutSlot::Kind::Sticker; mine.slots[0].file = L"03.GIF";
        mine.slots[2].kind = ew::ui::LayoutSlot::Kind::Gesture; mine.slots[2].gesture = 7;
        mine.slots[5].kind = ew::ui::LayoutSlot::Kind::Sticker; mine.slots[5].file = L"缺失.gif";
        layout.pages.push_back(mine);
        const std::wstring file = TempPath(L"EmoteLayoutTest.txt");
        CHECK(ew::ui::SaveLayout(file, layout));
        ew::ui::Layout back; CHECK(ew::ui::LoadLayout(file, back) && back.present && back.pages.size() == 1 && back.pages[0].title == "常用");
        CHECK(back.pages[0].slots[2].kind == ew::ui::LayoutSlot::Kind::Gesture && back.pages[0].slots[2].gesture == 7 && back.pages[0].slots[0].file == L"03.GIF");
        pages = ew::ui::BuildPages(stickers, back);
        CHECK(pages.size() == 3 && pages[0].Mask() == 0x05 && pages[0].items[0].hash[0] == 3 && !pages[0].items[2].sticker);
        CHECK(pages[1].title == "更多" && pages[1].Mask() == 0xFF && pages[2].title == "更多 2" && pages[2].Mask() == 0x01); // 9 unplaced
        back.appendUnplaced = false; pages = ew::ui::BuildPages(stickers, back); CHECK(pages.size() == 1);
        // a custom file outranks a built-in file of the same name
        stickers.push_back(Sticker(L"03.gif", 99, ew::library::Origin::Custom));
        pages = ew::ui::BuildPages(stickers, back); CHECK(pages[0].items[0].hash[0] == 99);
        // the editor keeps empty pages, the game drops them
        back.pages.push_back(ew::ui::LayoutPage{"空", {}});
        CHECK(ew::ui::BuildPages(stickers, back).size() == 1 && ew::ui::BuildPages(stickers, back, true).size() == 2);
        // hidden built-ins: saved in the file, left out of "更多", cleared from slots
        back.pages.pop_back(); back.appendUnplaced = true; back.hidden = {L"04.gif", L"05.GIF"};
        CHECK(ew::ui::SaveLayout(file, back));
        ew::ui::Layout hidden; CHECK(ew::ui::LoadLayout(file, hidden) && hidden.hidden.size() == 2 && hidden.hidden[1] == L"05.GIF");
        pages = ew::ui::BuildPages(stickers, hidden); // 10 built-ins unplaced (custom 03 placed) minus 2 hidden
        CHECK(pages.size() == 2 && pages[1].title == "更多" && pages[1].Mask() == 0xFF);
        CHECK(ew::ui::Hidden(hidden, stickers[3]) && !ew::ui::Hidden(hidden, stickers[2]) && !ew::ui::Hidden(hidden, Sticker(L"04.gif", 7, ew::library::Origin::Custom)));
        CHECK(ew::ui::ClearSticker(hidden, L"03.gif") && hidden.pages[0].slots[0].kind == ew::ui::LayoutSlot::Kind::Empty && !ew::ui::ClearSticker(hidden, L"03.gif"));
        DeleteFileW(file.c_str());
    }
    {   // quick phrases in the layout file
        const std::wstring file = TempPath(L"EmotePhraseTest.txt");
        // A layout written before phrases existed gets the phrase page once.
        c::WriteText(file, "新表情自动加到最后=是\r\n\r\n[常用]\r\n1=动作 挥手\r\n");
        ew::ui::Layout old; CHECK(ew::ui::LoadLayout(file, old) && old.pages.size() == 2 && old.pages[1].title == "快捷语" && old.pages[1].slots[7].phrase == "我来救你");
        // Phrases keep inner spaces, lose control characters and stop at 50 characters.
        c::WriteText(file, "[聊]\r\n1=短语   打 Boss   吧  \r\n2=短语 \x01\r\n3=短语 一二三四五六七八九十一二三四五六七八九十一二三四五六七八九十一二三四五六七八九十一二三四五六七八九十超出\r\n");
        ew::ui::Layout mine; CHECK(ew::ui::LoadLayout(file, mine) && mine.pages.size() == 1);
        CHECK(mine.pages[0].slots[0].kind == ew::ui::LayoutSlot::Kind::Phrase && mine.pages[0].slots[0].phrase == "打 Boss 吧");
        CHECK(mine.pages[0].slots[1].kind == ew::ui::LayoutSlot::Kind::Empty);
        CHECK(ew::chat::Codepoints(mine.pages[0].slots[2].phrase.data(), mine.pages[0].slots[2].phrase.size()) == ew::chat::MaximumCodepoints);
        mine.present = true; CHECK(ew::ui::SaveLayout(file, mine));
        ew::ui::Layout back; CHECK(ew::ui::LoadLayout(file, back) && back.pages.size() == 1 && back.pages[0].slots[0].phrase == "打 Boss 吧");
        const auto pages = ew::ui::BuildPages({}, back);
        CHECK(pages.size() == 1 && pages[0].Mask() == 0x05 && pages[0].items[0].phrase == "打 Boss 吧");
        // Removing every phrase sticks: the page does not come back.
        back.pages[0].slots = {}; back.pages[0].slots[0].kind = ew::ui::LayoutSlot::Kind::Gesture; back.pages[0].slots[0].gesture = 7;
        CHECK(ew::ui::SaveLayout(file, back));
        std::string text; c::ReadText(file, text); CHECK(text.find("自动加快捷语页=否") != std::string::npos);
        ew::ui::Layout none; CHECK(ew::ui::LoadLayout(file, none) && none.pages.size() == 1 && !ew::ui::HasPhrase(none));
        DeleteFileW(file.c_str());
    }
    {   // own quick phrases: kept off the wheel, edited in place, deleted everywhere
        using Kind = ew::ui::LayoutSlot::Kind;
        const std::wstring file = TempPath(L"EmoteOwnPhraseTest.txt");
        c::WriteText(file, "自己的快捷语=去右边集合\r\n自己的快捷语=谢谢\r\n自己的快捷语= 去右边集合 \r\n\r\n[聊]\r\n1=短语 我去拉怪\r\n2=短语 去右边集合\r\n3=短语 去右边集合\r\n");
        ew::ui::Layout l; CHECK(ew::ui::LoadLayout(file, l) && l.pages.size() == 1);
        // Presets and repeats are listed once; words only on the wheel join the list.
        CHECK(l.phrases.size() == 2 && l.phrases[0] == "去右边集合" && l.phrases[1] == "我去拉怪");
        // Editing one of two slots with the same words adds the new words and keeps the old.
        CHECK(ew::ui::EditPhraseSlot(l, 0, 1, "去左边集合"));
        CHECK(l.pages[0].slots[1].phrase == "去左边集合" && l.phrases.size() == 3 && l.phrases[2] == "去左边集合");
        // Editing the last slot with the old words renames them in the list.
        CHECK(ew::ui::EditPhraseSlot(l, 0, 2, "去中间集合") && l.phrases.size() == 3 && l.phrases[0] == "去中间集合");
        // Editing into a preset drops the own entry; the same words again change nothing.
        CHECK(ew::ui::EditPhraseSlot(l, 0, 0, "谢谢") && l.phrases.size() == 2 && !ew::ui::EditPhraseSlot(l, 0, 0, "谢谢"));
        // A gesture slot becomes a phrase.
        l.pages[0].slots[4].kind = Kind::Gesture; l.pages[0].slots[4].gesture = 7;
        CHECK(ew::ui::EditPhraseSlot(l, 0, 4, "我来开路") && l.pages[0].slots[4].kind == Kind::Phrase && l.phrases.back() == "我来开路");
        CHECK(!ew::ui::EditPhraseSlot(l, 0, 8, "x") && !ew::ui::EditPhraseSlot(l, 3, 0, "x") && !ew::ui::EditPhraseSlot(l, 0, 0, ""));
        // Save and load keep the list, words on no slot included.
        l.pages[0].slots[4] = {}; l.present = true;
        CHECK(ew::ui::SaveLayout(file, l));
        std::string text; c::ReadText(file, text); CHECK(text.find("自己的快捷语=我来开路\r\n") != std::string::npos);
        ew::ui::Layout back; CHECK(ew::ui::LoadLayout(file, back) && back.phrases == l.phrases && !ew::ui::PhraseUsed(back, "我来开路"));
        // Deleting clears the list entry and every slot with those words.
        back.pages[0].slots[5] = ew::ui::PhraseSlot("去中间集合");
        CHECK(ew::ui::RemoveOwnPhrase(back, "去中间集合") && !ew::ui::PhraseUsed(back, "去中间集合"));
        CHECK(std::find(back.phrases.begin(), back.phrases.end(), "去中间集合") == back.phrases.end() && !ew::ui::RemoveOwnPhrase(back, "去中间集合"));
        // The list stops at 48 (presets still count as kept).
        for (int i = 0; i < 60; ++i) ew::ui::KeepOwnPhrase(back, "句" + std::to_string(i));
        CHECK(back.phrases.size() == ew::ui::MaximumOwnPhrases && !ew::ui::KeepOwnPhrase(back, "再多一句") && ew::ui::KeepOwnPhrase(back, "谢谢"));
        DeleteFileW(file.c_str());
    }
    std::printf("Bindings checks: %u, failures: %u\n", checks, failures);
    return failures ? 1 : 0;
}
