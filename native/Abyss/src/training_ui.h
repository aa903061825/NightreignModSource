// 训练场 (then): the sparring ground's 训练用品 station opens this page instead of the game's
// menu (its talk script raises a flag, as the relic table does); 训练用品 on the page hands back to the game's own menu.
// one window in the middle of the screen, the scene around it.
// Four tabs, a list on the left and what is made of the pick on the right:
//  武器      a weapon, its 质变 and up to three 词条 (the list on the left turns into the 词条 while one is picked), made at the feet
//  护符      one at the feet
//  潜在能力  one more of the pick; the ones held, each removed alone, or all
//  敌人      夜王 / 头目 / 精英 / 普通; how many and at which 深夜, summoned in front; the ones up cleared
// The page only asks (onCommand); the host (dll_main → Core) does it and its answer is a toast.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "abyss_ui.h"

class SpriteBank;
struct ImFont;
struct ImDrawList;

namespace training {
void SyncPacks();
enum class Do : uint8_t { Weapon, Talisman, AbilityAdd, AbilityRemove, AbilityClear, EnemySpawn, EnemyClear, NativeMenu };
struct Command {
    Do kind = Do::Weapon;
    uint32_t id = 0;                 // weapon / talisman id, ability goods; enemies: the row (Enemy())
    uint8_t affinity = 0;            // 质变 (training_cat::kAffinities[].id)
    uint32_t art = 0;                // 战技 (training_cat::kArts[].id, 0 = 默认)
    uint32_t affix[3] = {0, 0, 0};   // AttachEffect ids, 0 = none
    int count = 1, level = 0;        // enemies: how many; level 0 = 原版, 1..5 = 深夜 1..5
};
struct Held { uint32_t goods = 0; int count = 0; };
// the enemy list: 夜王 (lords::kName) first, then training_cat::kEnemies
struct EnemyRow { int kind; const char* name; };   // kind 0 夜王 1 头目 2 精英 3 普通
int EnemyCount();
EnemyRow Enemy(int i);
// for the host (dll_main): the catalog behind a command
bool EnemyIds(int row, uint32_t& chr, uint32_t& npc, uint32_t& think);   // Enemy(row)'s rows (夜王: training_lords.generated.h)
uint32_t AbilityEffect(uint32_t goods);    // the SpEffect a 潜在能力 is, 0 = not in the catalog
uint32_t AbilityGoods(uint32_t effect);    // back again
const char* AbilityName(uint32_t goods);   //  天赋树's card list; nullptr = not in the catalog
int AbilityLine(uint32_t goods);           // its row in the list (the levels of one ability), -1 = none
// 记录: a 潜在能力's line of text by goods (else by its name), nullptr = not in the catalog or the text only
// says the name again (提升血量上限 +10% / 提升血量的上限)
const char* AbilityInfo(uint32_t goods, const char* name);
}  // namespace training

class TrainingUI {
public:
    enum Page : int { Weapons, Talismans, Abilities, Enemies, kPages };
    void Init(const SpriteBank* sp, ImFont* body, ImFont* bold) { sp_ = sp; body_ = body; bold_ = bold; }
    void Open();
    void Close();
    bool Visible() const { return visible_; }
    void Frame(const UiInput&, float dt, ImDrawList*, ImVec2 screen);
    // the host's
    std::function<bool(const training::Command&)> onCommand;   // false: refused (the page says 失败)
    std::function<void(AbyssUiCue)> onCue;
    std::vector<training::Held> held;   // the local player's abilities (the host keeps it up to date)
    int onField = 0;                    // enemies summoned and still up
    bool preview = false;               // no host: held / onField kept here
    void Toast(const char* s);
    // preview shots
    void DebugSkipIntro() { openT_ = 1; }
    void DebugPage(int p);
    void DebugRow(int r);                 // the list's row (the pick)
    void DebugPanel(int row) { zone_ = 1; prow_ = row; keys_ = true; }
    void DebugList() { zone_ = 0; keys_ = true; }
    void DebugWeapon(int affinity, int a0, int a1, int a2, int art = -1);   // 质变 index, 词条 rows, 战技 row (-1 none)
    void DebugPick(int slot) { OpenPick(slot); }
    void DebugQuery(const char* q) { query_[ListKind()] = q; Requery(); }
    void DebugFilter(int f, int s = 0) { filter_[ListKind()] = f; sub_[ListKind()] = s; Requery(); }
    void DebugSubFocus() { subFocus_ = true; keys_ = true; zone_ = 0; }
    void DebugSort(bool newest) { newest_[ListKind()] = newest; Requery(); SetRow(0); }
    void DebugToast(const char* s, float age) { Toast(s); toastT_ = age; toastHold_ = true; }   // held there for the shot
    void DebugEnemy(int count, int level) { count_ = count; level_ = level; }
    void DebugHeld(int n);                // n abilities held (spread over the catalogue)
    void DebugLevel(int l);               // 潜在能力: the picked one's 等级

private:
    enum List : int { LWeapons, LTalismans, LAbilities, LEnemies, LAffixes, LArts, kLists };
    static constexpr int kArtPick = 3;
    float Shown() const;                 // the open / close fade, 0..1
    int ChipCount() const;               // the list's tabs (全部 first)
    const char* ChipName(int c) const;
    float ChipW(int c) const;
    float ChipX(int c) const;
    bool HasSub() const;                 // the second row: 武器's class, 潜在能力's 角色; 词条: back to the weapon
    int SubCount() const;
    const char* SubName(int s) const;
    int WeaponClassAt(int s) const;      // 武器's second row: its s-th class (s >= 1)
    bool Pass(int kind, int item) const; // the item through the tab and the second row
    float ListY() const;
    int RowsShown() const;
    void StepFilter(int d);              // [ ] / LB RB: the tabs
    void StepSub(int d);                 // the second row's ◀ ▶
    static float TabX(int p);
    void Emit(AbyssUiCue c) { if (onCue) onCue(c); }
    int ListKind() const { return pick_ == kArtPick ? LArts : pick_ >= 0 ? LAffixes : page_; }
    int ListSize(int kind) const;
    const char* RowName(int kind, int i) const;
    void Requery();
    void ToggleSort();                   // X / pad X / the button by 搜索: 默认 ↔ 最新
    uint32_t AddedDay(int kind, int item) const;   // yyyymmdd it first shipped; 0 base game, 1 before the oldest kept package
    float SortW() const;
    bool Sortable() const;               // any of the list's rows newer than the base game
    float SearchW() const;               // 搜索, the sort button after it
    int RowOf(int item) const;           // the shown row of an item (-1: filtered out)
    int Current() const;                 // the item the list's cursor is on (-1: none)
    void SetRow(int r, bool scroll = true);
    void SwitchPage(int p);
    void OpenPick(int slot);
    void ClosePick();
    void Activate(int item);             // Enter / click on a list row
    bool Send(const training::Command& c, const char* ok);
    int HeldCount(uint32_t goods) const;
    int LineHeld(int line) const;        // 潜在能力: held over all of a row's levels
    int Levels() const;                  // 潜在能力: the picked row's levels (1: none to pick)
    int AbilityAt() const;               // 潜在能力: the picked row at its 等级 (training_cat::kAbilities)
    void StepLevel(int d);
    int PanelRows() const;
    void PanelStep(int d);               // ← → on a panel row
    void PanelEnter();
    void Input(const UiInput& in);
    bool TypeInto(const UiInput& in, UiInput& out);
    int HeldStep(const UiInput& in);
    void DrawBackground(float a);
    void DrawHeader(float a);
    void DrawList(float a);
    void DrawWeapon(float a);
    void DrawTalisman(float a);
    void DrawAbility(float a);
    void DrawEnemy(float a);
    void DrawToast(float a);
    void DrawFooter(float a);
    const SpriteBank* sp_ = nullptr;
    ImFont* body_ = nullptr; ImFont* bold_ = nullptr;
    bool visible_ = false, closing_ = false, keys_ = false, pad_ = false, sony_ = false, typing_ = false;
    float openT_ = 0, time_ = 0, tabT_ = 1, tabFade_ = 1, tabFrom_ = 0, holdAt_ = 0;
    int page_ = Weapons, tabDir_ = 0, holdDir_ = 0;
    int zone_ = 0;                       // keys: 0 the list, 1 the panel on the right
    int prow_ = 0;                       // the panel's row under the keys
    // the list: per kind its query, its filter chip, the shown items, the cursor and the scroll
    std::string query_[kLists];
    int filter_[kLists] = {}, sub_[kLists] = {};   // per list: the tab, the second row (0 全部)
    bool subFocus_ = false;              // the keys on the second row
    bool newest_[kLists] = {};           // per list: 最新 (the last added first) or the catalogue's order
    std::vector<int> rows_;
    int row_[kLists] = {}, scroll_[kLists] = {};
    int sel_[kPages] = {0, 0, 0, 0};     // the item picked on each page
    // 武器
    int affinity_ = 0;                   // index into the weapon's 质变 (training_cat::kAffinities)
    int art_ = -1;                       // training_cat::kArts row (-1 = 默认)
    int affix_[3] = {-1, -1, -1};        // training_cat::kAffixes rows
    int pick_ = -1;                      // 0..2: 词条 slot, 3 (kArtPick): 战技
    // 潜在能力: each row's 等级, the held list's scroll
    std::vector<uint8_t> lvl_;
    uint32_t packSeen_{};
    int heldScroll_ = 0;
    // 敌人
    int count_ = 1, level_ = 0;
    // hover
    int hoverRow_ = -1, hoverTab_ = -1, hoverChip_ = -1, hoverP_ = -1, hoverHeld_ = -1;
    bool hoverNative_ = false, hoverSearch_ = false, hoverSub_ = false, hoverSort_ = false;
    int hoverSubArrow_ = 0;
    std::string toast_;
    float toastT_ = 9;
    bool toastHold_ = false;
    float pop_ = 0;                      // the panel's button just pressed
    ImVec2 mouse_{-1, -1};
};
