//  潜在能力卡池: what is saved, what a preset takes along, what Core is told. No game, no window; the ini is a temporary one.
#include <windows.h>
#include <cstdio>
#include <memory>
#include <stdexcept>
#include "gfx_dx12.h"
#include "yongye_ui.h"
#include "yongye_deck.generated.h"
#include "relic_api.h"
#include "relic_ui.h"
static int checks = 0;
static void Check(bool ok, const char* text) { ++checks; if (!ok) throw std::runtime_error(text); }
using Deck = std::vector<uint32_t>;
struct DeckFixture {
    static inline std::wstring ini;
    static inline SpriteBank empty;
    static inline ImFont* font = nullptr;
    static inline relic_api::Req got[8]{};
    static inline int gotN = 0, status = relic_api::Ok;
    static inline uint32_t loaded = 1;
    static void Put(const wchar_t* k, const wchar_t* v) { WritePrivateProfileStringW(L"EldenNRNightCurse", k, v, ini.c_str()); }
    static std::wstring Get(const wchar_t* k) { static wchar_t v[8192]; GetPrivateProfileStringW(L"EldenNRNightCurse", k, L"(none)", v, 8192, ini.c_str()); return v; }
    static std::unique_ptr<YongyeUI> Fresh() { auto y = std::make_unique<YongyeUI>(); y->Init(&empty, font, font, ini); return y; }
    static Deck Side(int h, int gold) { Deck d; for (const auto& c : yongye_deck::kCards) if (c.gold == gold && (c.heroes >> h & 1)) d.push_back(c.goods); return d; }
    static std::wstring Text(const Deck& d) { std::wstring s; for (uint32_t g : d) s += std::to_wstring(g) + L","; return s; }
    static int Node(int h) { for (int i = yongye::HeroFrom(h); i < yongye::HeroTo(h); ++i) if (!strcmp(yongye::kDefs[i].name, "潜在能力卡池")) return i; return -1; }
    static void Save(YongyeUI& y) { y.Save(); }
    static void Frame(YongyeUI& y, const UiInput& in) { ImGui::NewFrame(); y.Frame(in, 1.f / 60, ImGui::GetForegroundDrawList(), ImGui::GetIO().DisplaySize); ImGui::Render(); }

    static void Limits() {
        for (int h = 0; h < yongye::kHeroCount; ++h) {
            auto y = Fresh(); y->heroView_ = h; y->deckOut[h].clear();
            Check(Node(h) >= 0, "every hero has the node");
            for (int g = 0; g < 2; ++g) {
                const Deck all = Side(h, g); const int can = int(all.size()) - yongye_deck::kKeep[g];
                Check(can > 0 && y->DeckLeft(g) == can, "what may go = the cards - 50 / 25");
                for (uint32_t c : all) y->DeckToggle(c);
                int out = 0; for (uint32_t c : all) out += y->DeckOut(c);
                Check(out == can && y->DeckLeft(g) == 0, "stops at 50 / 25");
                std::printf("hero %d %s cards %d out %d\n", h, g ? "gold" : "purple", int(all.size()), out);
            }
            const Deck was = y->deckOut[h];
            auto z = Fresh(); Check(z->deckOut[h] == was, "a full pool comes back the same");
            y->DeckToggle(was[0]); Check(!y->DeckOut(was[0]) && int(y->deckOut[h].size()) == int(was.size()) - 1, "put back");
            Check(Fresh()->deckOut[h] == y->deckOut[h], "putting back is saved");
        }
        for (int h = 0; h < yongye::kHeroCount; ++h) { wchar_t k[16]; swprintf_s(k, L"Deck%d", h); Put(k, nullptr); }
    }
    static void Reading() {   // a hand-edited or outdated list
        const Deck p = Side(0, 0), g = Side(0, 1); const int cp = int(p.size()) - yongye_deck::kKeep[0], cg = int(g.size()) - yongye_deck::kKeep[1];
        uint32_t other = 0; for (const auto& c : yongye_deck::kCards) if (!(c.heroes & 1)) other = c.goods;
        Check(other != 0, "a card of another hero");
        Put(L"Deck0", (L"8972160," + std::to_wstring(other) + L",1234567," + Text(p) + Text(g) + Text(p)).c_str());
        auto y = Fresh(); int np = 0, ng = 0; for (uint32_t c : y->deckOut[0]) { for (uint32_t x : p) np += c == x; for (uint32_t x : g) ng += c == x; }
        Check(np == cp && ng == cg && int(y->deckOut[0].size()) == np + ng, "too many, unknown, another hero's and double ones are dropped");
        Save(*y); Check(Get(L"Deck0") == Text(y->deckOut[0]), "the next save writes what counts");
        for (const wchar_t* bad : {L"abc", L",,", L"-", L"99999999999999999999,"}) { Put(L"Deck0", bad); Check(Fresh()->deckOut[0].empty(), "nonsense reads as nothing out"); }
        Put(L"Deck0", nullptr);
    }
    static void Presets() {
        const Deck p = Side(0, 0); const Deck a{p[0], p[1]}, b{p[2]};
        auto y = Fresh(); y->heroView_ = 0; y->progress.embers = 1000000000; y->progress.best = 3; y->progress.build[0].v[1] = 1;
        Check(yongye::Valid(y->progress, 0), "a build of one point");
        y->deckOut[0] = a; y->SavePreset(0);
        y->deckOut[0].clear(); y->SavePreset(1);
        Check(Get(L"PresetDeck0_1") == Text(a) && Get(L"PresetDeck0_2") == L"-", "a preset keeps its pool, an empty one too");
        Put(L"Preset0_3", L"1:1,");                                  // saved before
        y = Fresh(); y->heroView_ = 0; y->deckOut[0] = b;
        Check(y->presets[0][0].deckSet && y->presets[0][0].deck == a && y->presets[0][1].deckSet && y->presets[0][1].deck.empty() && y->presets[0][2].used && !y->presets[0][2].deckSet, "read back");
        Check(y->PresetOf(0) == 2, "same tree, another pool: not the first two");
        y->LoadPreset(2); Check(y->deckOut[0] == b, "an older preset leaves the pool alone");
        y->LoadPreset(0); Check(y->deckOut[0] == a && y->PresetOf(0) == 0 && Fresh()->deckOut[0] == a, "loading brings its pool and saves it");
        y->deckOut[0] = {a[1], a[0]}; Check(y->PresetOf(0) == 0, "the order does not count");
        Check(y->UsePreset(0, 1) && y->deckOut[0].empty(), "选角 takes the pool along too");
        Check(y->PutPreset(0, 0, y->progress.build[0]) && !y->presets[0][0].deckSet && (Get(L"PresetDeck0_1") == L"(none)" || Get(L"PresetDeck0_1").empty()), "an imported 方案 has no pool");
        y->deckOut[0] = a; y->LoadPreset(0); Check(y->deckOut[0] == a, "so it leaves the pool alone");
        const std::string line = y->PresetLine(0, 1); y->SavePreset(1);
        Check(line.find("移出") == std::string::npos && y->PresetLine(0, 1).find("移出 2 张") != std::string::npos, "the row says how many are out");
        y->UseBuild(0, y->progress.build[0]); Check(y->deckOut[0] == a, "a teammate's tree leaves the pool alone");
        y->ResetPage(); Check(y->deckOut[0] == a, "重置本页 is the tree's");
        for (const wchar_t* k : {L"Preset0_1", L"Preset0_2", L"Preset0_3", L"PresetDeck0_1", L"PresetDeck0_2", L"Build0", L"Deck0"}) Put(k, nullptr);
    }
    static void OldTree() {   // tree 69: the picked 潜在能力倾向 goes, everything else stays; the pool survives any layout
        const int n = Node(0); wchar_t b[96]; swprintf_s(b, L"1:1,4:1,7:1,10:1,11:1,12:1,13:1,14:1,15:1,17:1,18:1,19:1,22:1,23:1,24:1,26:1,29:3F,%d:3,", n);   // TestTreeGuard's build
        Put(L"Embers", L"1000000000"); Put(L"Best", L"99"); Put(L"Tree", L"69"); Put(L"Build0", b); Put(L"Preset0_1", b);
        const Deck a{Side(0, 0)[0], Side(0, 1)[0]}; Put(L"Deck0", Text(a).c_str());
        auto y = Fresh();
        for (const yongye::Build& got : {y->progress.build[0], y->presets[0][0].build}) {
            for (int id : {1,4,7,10,11,12,13,14,15,17,18,19,22,23,24,26}) { if (got.v[id] != 1) std::printf("slot %d = %llX\n", id, (unsigned long long)got.v[id]); Check(got.v[id] == 1, "tree 69 -> 70: every point stays"); }
            Check(got.v[29] == 0x3F && got.v[n] == 0 && yongye::BuildSpent(0, got) == 30, "tree 69 -> 70: only the 倾向 picks go");
        }
        Check(y->deckOut[0] == a && !y->presets[0][0].deckSet, "the pool stays");
        Save(*y); Check(Get(L"Tree") == L"71" && Get(L"Deck0") == Text(a), "saved as tree 71");
        Put(L"Tree", L"12"); Check(Fresh()->deckOut[0] == a, "a layout nobody knows clears builds, not the pool");
        for (const wchar_t* k : {L"Preset0_1", L"Build0", L"Deck0", L"Tree"}) Put(k, nullptr);
    }
    static void OldWall() {   // tree 70: 踢墙跳跃 (its slot 295) goes and gives its point back, 兽口衔剑 behind it stays lit and is free now
        const auto at = [](const char* name) { for (int i = 0; i < yongye::kSlotTotal; ++i) if (yongye::kSlotHero[i] == 7 && !strcmp(yongye::kDefs[i].name, name)) return i; return -1; };
        const int ride = at("兽背同行"), shelter = at("兽背庇护"), sword = at("兽口衔剑"), tough = at("坚韧兽躯");
        Check(at("踢墙跳跃") < 0 && ride == 292 && shelter == 293 && sword == 295 && tough == 296 && yongye::kDefs[sword].cost == 0, "the slots of tree 71");
        const wchar_t* b = L"292:1,293:1,295:1,296:1,297:1,"; Put(L"Embers", L"1000000000"); Put(L"Best", L"99"); Put(L"Tree", L"70"); Put(L"Build7", b); Put(L"Preset7_1", b);
        auto y = Fresh();
        for (const yongye::Build& got : {y->progress.build[7], y->presets[7][0].build}) {
            for (int i = 285; i < 301; ++i) Check(got.v[i] == (i == ride || i == shelter || i == sword || i == tough ? 1u : 0u), "tree 70 -> 71: every other node of the 绝招 as it was");
            Check(yongye::InUse(got, sword) == 1 && yongye::BuildSpent(7, got) == yongye::kDefs[ride].cost + yongye::kDefs[shelter].cost + yongye::kDefs[tough].cost, "tree 70 -> 71: two points back");
        }
        yongye::Build only{}; only.v[sword] = 1; Check(yongye::InUse(only, sword) == 1 && yongye::Reachable(only, sword), "兽口衔剑 needs no other node");
        for (const wchar_t* k : {L"Preset7_1", L"Build7", L"Tree"}) Put(k, nullptr);
    }
    static void Chew() {   // 执行者's x5: free, lit without a level, saved, only his; the id Core knows
        int id = -1, rows = 0;
        for (int i = 0; i < yongye::kSlotTotal; ++i) if (!strcmp(yongye::kDefs[i].name, "大狗嚼嚼嚼")) { Check(id < 0 && yongye::kSlotHero[i] == 7, "one node, 执行者's"); id = i; }
        for (const auto& f : yongye::kNodeFx) if (f.ae == -1263246) { ++rows; Check(f.slot == id, "its own effect"); }
        Check(id >= 0 && rows == 1 && yongye::kDefs[id].cost == 0 && !yongye::IsInfo(id), "a free node to switch");
        auto y = Fresh(); y->heroView_ = 7; auto& b = y->progress.build[7];
        Check(yongye::InUse(b, id) == 0 && yongye::Reachable(b, id), "off at first, open"); const int spent = yongye::BuildSpent(7, b);
        const auto why = yongye::CanAdd(y->progress, 7, id); Check(why == yongye::Why::Ok, "can be lit with no points");
        b.v[id] = 1; Check(yongye::Valid(y->progress, 7) && yongye::BuildSpent(7, b) == spent && yongye::InUse(b, id) == 1, "lit for nothing");
        Save(*y); Check(Fresh()->progress.build[7].v[id] == 1, "saved"); y->progress.build[7].v[id] = 0; Save(*y); Check(Fresh()->progress.build[7].v[id] == 0, "off again");
        Put(L"Build7", nullptr);
    }
    static void Page() {   // the page itself, with the keys
        auto y = Fresh(); y->Open(); y->DebugSkipIntro(); y->DebugTab(1); y->heroView_ = 0;
        UiInput none{}, ok{}, down{}, back{}; ok.confirm = down.down = back.back = true;
        Frame(*y, none); y->DebugFly(YongyeUI::kFlyDeck, Node(0), 0); y->DebugDeck(0, 0); Frame(*y, none);
        Frame(*y, ok); Frame(*y, down); Frame(*y, ok);
        Check(y->deckOut[0].size() == 2 && Fresh()->deckOut[0] == y->deckOut[0], "two presses, two cards out, saved");
        Frame(*y, ok); Check(y->deckOut[0].size() == 1, "again: back in");
        Check(y->fly_ == YongyeUI::kFlyDeck, "still open"); Frame(*y, back); Frame(*y, back); Check(y->fly_ == YongyeUI::kFlyNone && y->Visible(), "back twice: the page of the tree");
        Put(L"Deck0", nullptr);
    }
    static std::uint32_t __cdecl Poll(void* p, std::uint32_t) { auto& h = *static_cast<relic_api::Head*>(p); h.size = sizeof h; h.loaded = loaded; h.hero = 0; return h.size; }
    static std::int32_t __cdecl Request(const void* p) {
        const auto& q = *static_cast<const relic_api::Req*>(p);
        if (q.op != relic_api::OpDeck) return relic_api::Ok;
        Check(gotN < 8, "not sent over and over"); got[gotN++] = q; return status;
    }
    static void Sending() {
        auto rl = std::make_unique<RelicUI>(); auto y = Fresh(); rl->LinkTree(y.get());
        rl->DebugBind(reinterpret_cast<void*>(&Poll), reinterpret_cast<void*>(&Request));
        auto pump = [&] { rl->pumpAt_ = 0; rl->Pump(-1, 0, 0); };
        const Deck a{Side(0, 0)[0], Side(0, 1)[0]};
        pump(); Check(gotN == 0, "nothing before a hero is known");
        rl->SetDeck(0, a); loaded = 0; pump(); Check(gotN == 0, "waits for Core"); loaded = 1;
        pump(); pump(); Check(gotN == 1 && got[0].a == 0 && got[0].n == 2 && got[0].uid[0] == a[0] && got[0].uid[1] == a[1], "sent once");
        rl->SetDeck(0, a); pump(); Check(gotN == 1, "the same again is not sent");
        rl->SetDeck(3, {}); pump(); Check(gotN == 2 && got[1].a == 3 && got[1].n == 0, "another hero, nothing out");
        status = relic_api::NotLoaded; rl->SetDeck(0, a); pump(); status = relic_api::Ok; pump(); pump(); Check(gotN == 4, "not taken: asked again until it is");
        status = relic_api::Bad; rl->SetDeck(1, a); pump(); pump(); Check(gotN == 5, "a Core without it is asked once");
    }
};
int main() {
    try {
        ImGui::CreateContext(); auto& io = ImGui::GetIO(); io.IniFilename = nullptr; io.LogFilename = nullptr; io.DisplaySize = {1920, 1080}; io.DeltaTime = 1.f / 60;
        DeckFixture::font = io.Fonts->AddFontDefault(); unsigned char* px = nullptr; int w = 0, h = 0; io.Fonts->GetTexDataAsRGBA32(&px, &w, &h); io.Fonts->SetTexID(1);
        wchar_t dir[MAX_PATH]{}, path[MAX_PATH]{}; Check(GetTempPathW(MAX_PATH, dir) && GetTempFileNameW(dir, L"yyd", 0, path), "temporary ini"); DeckFixture::ini = path;
        DeckFixture::Limits(); DeckFixture::Reading(); DeckFixture::Presets(); DeckFixture::OldTree(); DeckFixture::OldWall(); DeckFixture::Chew(); DeckFixture::Page(); DeckFixture::Sending();
        DeleteFileW(path); std::printf("DECK_TESTS_PASS checks=%d\n", checks); return 0;
    } catch (const std::exception& e) { std::printf("DECK_TESTS_FAIL %s (after %d)\n", e.what(), checks); return 1; }
}
