// 方案: the relic page's sixth page (shown before 设置). Included at the end of relic_ui.cpp.
// Plans are made and edited on the community site. Here: the library, 套用, 复制 (the 方案码: paste it on the site to
// edit it, or anywhere to share it), 导入, 保存当前 (the vessel in use and the 天赋 as a new plan), 上传 (to the player's account
// on the site, as a draft) and 删除.
// Left: the hero, the plan's name and its actions, its relics in the sockets (the 装备 page's look) and what they add up to.
// Right: the library; under it the plan's 天赋 and 套用, or, with the mouse on a socket, that relic's lines with their
// importance (◆ 可选 ◆◆ 重要 ◆◆◆ 必需) and whether the player holds them. The plans live in one file, a 方案码 a line.
// 套用到: 套用 and 导入 open a panel: which 器皿 takes the relics (the hero's five, as 选角 shows them) and where the
// 天赋 goes (当前 = the build in use, or 预设一～三, overwritten; using a preset still checks the 夜烬等级), 不套用 ends each row.
#include "plan_code.h"
#include "plan_fill.h"

namespace {
constexpr float kPlNameX = kLeftX, kPlNameY = kVesselY, kPlNameW = kLeftW, kPlNameH = kVesselH;
constexpr float kPlListY = 222, kPlRowH = 74, kPlRowGap = 8;
constexpr int kPlRowsShown = 6;
constexpr float kPlBoxY = kDetY, kPlBoxH = kDetH;
constexpr Rgb kImpRgb = {236, 196, 120};

bool ClipPut(const std::string& s) {
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, nullptr, 0);
    if (n <= 0 || !OpenClipboard(nullptr)) return false;
    bool ok = false;
    EmptyClipboard();
    if (HGLOBAL h = GlobalAlloc(GMEM_MOVEABLE, size_t(n) * sizeof(wchar_t))) {
        if (auto* w = static_cast<wchar_t*>(GlobalLock(h))) { MultiByteToWideChar(CP_UTF8, 0, s.c_str(), -1, w, n); GlobalUnlock(h); ok = SetClipboardData(CF_UNICODETEXT, h) != nullptr; }
        if (!ok) GlobalFree(h);
    }
    CloseClipboard();
    return ok;
}
std::string ClipTake() {
    std::string out;
    if (!OpenClipboard(nullptr)) return out;
    if (HANDLE h = GetClipboardData(CF_UNICODETEXT))
        if (const auto* w = static_cast<const wchar_t*>(GlobalLock(h))) {
            const int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, nullptr, 0, nullptr, nullptr);
            if (n > 1) { out.resize(size_t(n)); WideCharToMultiByte(CP_UTF8, 0, w, -1, out.data(), n, nullptr, nullptr); out.resize(size_t(n - 1)); }
            GlobalUnlock(h);
        }
    CloseClipboard();
    return out;
}
std::string Utf8Of(const std::wstring& w) {
    if (w.empty()) return {};
    const int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), nullptr, 0, nullptr, nullptr);
    std::string s(size_t(std::max(n, 0)), '\0');
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w.c_str(), int(w.size()), s.data(), n, nullptr, nullptr);
    return s;
}
void PopUtf8Char(std::string& s) { while (!s.empty()) { const char c = s.back(); s.pop_back(); if ((uint8_t(c) & 0xC0) != 0x80) break; } }
// the importance: three diamonds, lit up to it
void ImpPips(float x, float cy, int imp, float a) {
    for (int k = 0; k < 3; ++k) Diamond(x + k * 20, cy, 6, k < imp ? Col(kImpRgb, a) : Tint(214, 208, 194, .22f * a));
}
int TreeBranchPts(int h, const yongye::Build& b, int arm) {
    int t = 0;
    for (int j = yongye::HeroFrom(h); j < yongye::HeroTo(h); ++j)
        if (b.v[j] && yongye::kSlots[j].arm == arm) t += yongye::Cost(yongye::DefIn(h, b, j), b.v[j]);
    return t;
}
}  // namespace

// ---------------------------------------------------------------- data
void RelicUI::PlanLoad() {
    plansRead_ = true;
    plans_.clear();
    if (planFile_.empty()) return;
    FILE* f = nullptr;
    if (_wfopen_s(&f, planFile_.c_str(), L"rb") || !f) return;
    std::string all;
    char buf[4096];
    for (size_t n; (n = fread(buf, 1, sizeof buf, f)) > 0;) all.append(buf, n);
    fclose(f);
    size_t at = 0;
    while (at < all.size()) {
        size_t end = all.find('\n', at);
        if (end == std::string::npos) end = all.size();
        const std::string line = all.substr(at, end - at);
        at = end + 1;
        plan::Plan p;
        if (plan::Decode(line, p).ok) plans_.push_back(std::move(p));
    }
    planWeb_.assign(plans_.size(), 0);
    planWebCode_.assign(plans_.size(), {});
}
void RelicUI::PlanSave() {
    if (planFile_.empty()) return;
    std::string all;
    for (int i = 0; i < PlanLocal(); ++i) { all += plan::Encode(plans_[i]); all += "\r\n"; }
    const std::wstring tmp = planFile_ + L".tmp";
    FILE* f = nullptr;
    if (_wfopen_s(&f, tmp.c_str(), L"wb") || !f) return;
    const bool ok = fwrite(all.data(), 1, all.size(), f) == all.size();
    fclose(f);
    if (ok) MoveFileExW(tmp.c_str(), planFile_.c_str(), MOVEFILE_REPLACE_EXISTING);
}
std::vector<int> RelicUI::PlanRows() const {
    std::vector<int> v;
    for (int i = 0; i < int(plans_.size()); ++i) if (plans_[i].hero == hero_) v.push_back(i);
    return v;
}
plan::Plan* RelicUI::PlanCur() {
    const int i = planSel_[hero_];
    return i >= 0 && i < int(plans_.size()) && plans_[i].hero == hero_ ? &plans_[i] : nullptr;
}
int RelicUI::PlanLocal() const {
    int n = 0;
    while (n < int(plans_.size()) && !PlanWeb(n)) ++n;
    return n;
}
int RelicUI::PlanAddLocal(const plan::Plan& p) {
    const int at = PlanLocal();
    plans_.insert(plans_.begin() + at, p);
    planWeb_.insert(planWeb_.begin() + at, 0);
    planWebCode_.insert(planWebCode_.begin() + at, std::string());
    for (int& s : planSel_) if (s >= at) ++s;
    return at;
}
// keeps row i of this hero's list in view
static void PlanScrollTo(int& scroll, const std::vector<int>& rows, int i, int shown) {
    const int at = int(std::find(rows.begin(), rows.end(), i) - rows.begin());
    if (at >= int(rows.size())) return;
    if (at < scroll) scroll = at;
    if (at >= scroll + shown) scroll = at - shown + 1;
}
// 网页 / 收藏: the site's list for the signed-in account, at most every 15 s (switching heroes enters the page again)
static float PlanNow() { return float(double(GetTickCount64()) / 1000.0); }
void RelicUI::PlanFetch() {
    if (planGet_.Busy() || planNoFetch_ || PlanNow() - planGetAt_ < 15.f) return;
    const plan_net::Link link = plan_net::ReadLink(planLink_);
    if (!link.ok) { if (PlanLocal() < int(plans_.size())) PlanTakeWeb({}); return; }   // signed out: their rows go
    if (planGet_.Start(link, L"game", plan_net::PassBody(link))) planGetAt_ = PlanNow();
}
void RelicUI::PlanTakeWeb(const std::string& text) {
    // what each hero had selected among the site's rows, by code, to select it again
    std::string was[kHeroCount];
    for (int h = 0; h < kHeroCount; ++h) if (PlanWeb(planSel_[h])) was[h] = planWebCode_[planSel_[h]];
    const int local = PlanLocal();
    plans_.resize(local); planWeb_.resize(local); planWebCode_.resize(local);
    planSiteCodes_.clear();
    std::vector<std::string> have;
    for (const auto& p : plans_) have.push_back(plan::Encode(p));
    size_t at = 0;
    while (at < text.size()) {   // "m|f<TAB>code<TAB>title" lines (CommunitySite plans.mjs /api/plans/game)
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(at, end - at);
        at = end + 1;
        const size_t t1 = line.find('\t'), t2 = t1 == std::string::npos ? t1 : line.find('\t', t1 + 1);
        if (t2 == std::string::npos || t1 != 1 || (line[0] != 'm' && line[0] != 'f')) continue;
        const std::string code = line.substr(t1 + 1, t2 - t1 - 1);
        if (line[0] == 'm') planSiteCodes_.push_back(code);
        std::string title = line.substr(t2 + 1);
        while (!title.empty() && (title.back() == '\r' || title.back() == ' ')) title.pop_back();
        if (std::find(have.begin(), have.end(), code) != have.end()) continue;   // the same as one of the player's own, or listed already
        plan::Plan p;
        if (!plan::Decode(code, p).ok) continue;
        if (!title.empty()) p.name = plan::Utf8Cut(title, plan::kNameMax);
        plans_.push_back(std::move(p));
        planWeb_.push_back(line[0] == 'm' ? 1 : 2);
        planWebCode_.push_back(code);
        have.push_back(code);
    }
    for (int h = 0; h < kHeroCount; ++h) {
        if (was[h].empty()) continue;   // an own plan (or none) was selected: its index did not move
        int found = -1;
        for (int i = local; i < int(plans_.size()) && found < 0; ++i) if (planWebCode_[i] == was[h]) found = i;
        for (int i = 0; i < int(plans_.size()) && found < 0; ++i) if (plans_[i].hero == h) found = i;
        planSel_[h] = found;
    }
    planHover_ = -1;
    if (planDelArm_ >= local) planDelArm_ = -1;
    if (PlanTab()) {
        const auto rows = PlanRows();
        if (!PlanCur() && !rows.empty()) planSel_[hero_] = rows[0];
        planScroll_ = std::clamp(planScroll_, 0, std::max(0, int(rows.size()) - kPlRowsShown));
        PlanShow(-1); PlanRefill(true);
    }
}
void RelicUI::PlanEnter() {
    if (!plansRead_) PlanLoad();
    PlanFetch();
    const auto rows = PlanRows();
    if (!PlanCur()) planSel_[hero_] = rows.empty() ? -1 : rows[0];
    planNaming_ = false; planDelArm_ = -1; planTo_ = false; planSaving_ = false;
    PlanShow(-1);
    PlanRefill(true);
}
void RelicUI::PlanShow(int idx) {
    const plan::Plan* p = idx >= 0 && idx < int(plans_.size()) ? &plans_[idx] : PlanCur();
    planPin_ = planPip_ = planPipLine_ = -1;
    for (int s = 0; s < kSlots; ++s) {
        planOn_[s] = false; planRel_[s] = Relic{};
        if (!p || !p->relic[s].on) continue;
        relic_api::Rec r = p->relic[s].rec;
        r.uid = 0; r.flags = 0;
        if (s == kCore) { r.core = 1; if (r.engine >= kEngineCount) r.engine = 0; }
        planRel_[s] = FromRec(r);
        planRel_[s].shape = uint8_t(s % 3);
        planOn_[s] = true;
    }
}
// how the player's relics meet the selected plan (again when Core's list moved or the plan changed)
void RelicUI::PlanRefill(bool force) {
    const int i = planSel_[hero_];
    if (!force && planFillSeq_ == seq_ && planFillOf_ == i) return;
    planFillSeq_ = seq_; planFillOf_ = i;
    planFill_ = PlanSolve(vessel_[hero_]);
}
// the player's relics against the selected plan; what that vessel holds now wins a tie
plan::Fill RelicUI::PlanSolve(int vessel) {
    const plan::Plan* p = PlanCur();
    if (!p || vessel < 0 || vessel >= kVesselCount || buf_.size() < sizeof(relic_api::Head)) return {};
    const auto* hh = reinterpret_cast<const relic_api::Head*>(buf_.data());
    if (sizeof(relic_api::Head) + size_t(hh->count) * sizeof(relic_api::Rec) > buf_.size()) return {};
    const auto* recs = reinterpret_cast<const relic_api::Rec*>(hh + 1);
    const std::vector<relic_api::Rec> owned(recs, recs + hh->count);
    uint32_t keep[kSlots] = {};
    for (int s = 0; s < kSlots; ++s) { const int e = equip_[hero_][vessel][s]; keep[s] = e >= 0 && e < int(relics_.size()) ? relics_[e].uid : 0; }
    return plan::Solve(*p, owned, keep);
}
// 套用到: the relics into that vessel (planned sockets only; the others keep theirs), the 天赋 into the build in use (within
// the 夜烬等级, as 读取预设) or over a 天赋预设
void RelicUI::PlanApply(int vessel, int tree) {
    plan::Plan* p = PlanCur();
    if (!p) return;
    const int h = hero_;
    const bool doRelics = p->Relics() && vessel >= 0 && vessel < kVesselCount;
    const bool doTree = p->tree && tree >= 0 && tree <= yongye::kPresets;
    if (!doRelics && !doTree) return;
    std::string where;   // the toast: where it went
    if (doRelics) {
        const plan::Fill f = PlanSolve(vessel);
        int put = 0;
        for (int s = 0; s < kSlots; ++s) {
            const uint32_t u = f.uid[s];
            if (!u) continue;
            const int e = equip_[h][vessel][s];
            if (!(e >= 0 && e < int(relics_.size()) && relics_[e].uid == u) && !ReqOk(Req(relic_api::OpEquip, h, vessel, s, &u, 1))) { PlanRefill(true); return; }
            ++put;
        }
        if (put) { char vn[64]; snprintf(vn, sizeof vn, kVesselKind[vessel], kHeroName[h]); where = vn; }
    }
    if (doTree) {
        const bool ok = tree == 0 ? onApplyTree && onApplyTree(h, p->build) : yy_ && yy_->PutPreset(h, tree - 1, p->build);
        if (!ok) { PlanRefill(true); Toast(tree == 0 ? "夜烬等级不足，天赋未套用" : "无法进行这项操作。", true); Emit(AbyssUiCue::LayerLimit); return; }
        if (!where.empty()) where += " · ";
        where += tree == 0 ? std::string("当前天赋") : std::string("天赋") + YongyeUI::PresetDefault(tree - 1);
    }
    PlanRefill(true);
    if (where.empty()) { Toast("没有可装备的遗物", true); Emit(AbyssUiCue::LayerLimit); return; }
    Toast("已套用至 " + where);
    Emit(AbyssUiCue::Confirm);
}
void RelicUI::PlanToOpen() {
    const plan::Plan* p = PlanCur();
    if (!p || (!p->Relics() && !p->tree)) return;
    planTo_ = true; planToT_ = 0; planToHover_ = -1; planToTile_ = -1; planToFillV_ = -2;
    planToVessel_ = p->Relics() ? vessel_[hero_] : kVesselCount;
    planToTree_ = p->tree ? 0 : yongye::kPresets + 1;
    planToRow_ = p->Relics() ? 0 : 1;
    Emit(AbyssUiCue::PanelOpen);
}
// 保存当前: the vessel in use and the hero's 天赋 as a new plan (every line 重要; the importance is set on the site).
// into a dialog first (the name: the 器皿's own if the player named it); 保存 there adds it. Opened from 装备
//so the library may not be read yet
void RelicUI::PlanNew() {
    if (!plansRead_) PlanLoad();
    plan::Plan p;
    p.hero = hero_;
    planSaveSkip_ = 0;
    if (buf_.size() >= sizeof(relic_api::Head)) {
        const auto* hh = reinterpret_cast<const relic_api::Head*>(buf_.data());
        const auto* recs = reinterpret_cast<const relic_api::Rec*>(hh + 1);
        if (sizeof(relic_api::Head) + size_t(hh->count) * sizeof(relic_api::Rec) <= buf_.size())
            for (int s = 0; s < kSlots; ++s) {
                const int e = equip_[hero_][vessel_[hero_]][s];
                if (e < 0 || e >= int(hh->count)) continue;
                const relic_api::Rec& r = recs[e];
                if (r.flags & relic_api::FlagBad) { ++planSaveSkip_; continue; }
                if (!r.core && (r.line[0] <= -2 || r.line[1] <= -2 || r.line[2] <= -2)) { ++planSaveSkip_; continue; }   // 自制 lines: not in a plan
                p.relic[s].on = true; p.relic[s].rec = r; p.relic[s].rec.uid = 0; p.relic[s].rec.flags = 0;
            }
    }
    if (onCurrentTree) p.tree = onCurrentTree(hero_, p.build);
    if (!p.tree && !p.Relics()) { Toast("当前没有装备遗物和天赋", true); Emit(AbyssUiCue::LayerLimit); return; }
    const std::string vn = yy_ ? yy_->vesselName[hero_][std::clamp(vessel_[hero_], 0, kVesselCount - 1)] : std::string();
    if (!vn.empty()) p.name = plan::Utf8Cut(vn, plan::kNameMax);
    else { char nm[32]; sprintf_s(nm, "方案 %d", PlanOwnCount() + 1); p.name = nm; }
    planDraft_ = std::move(p);
    planSaveRel_ = planDraft_.Relics(); planSaveTree_ = planDraft_.tree; planSaveTog_ = -1;
    planSaving_ = true; planSaveT_ = 0; planSaveMute_ = 2;   // the N that opened it is no letter of the name
    planSaveSel_ = 0; planSaveHover_ = planSaveLine_ = planSavePip_ = -1; planSaveRow_ = 0;
    for (int s = kSlots - 1; s >= 0; --s) if (planDraft_.relic[s].on) planSaveSel_ = s;
    Emit(AbyssUiCue::PanelOpen);
}
int RelicUI::PlanOwnCount() const {   //this hero's own plans (the site's rows not counted): 「方案 N」
    int n = 0;
    for (int i = 0; i < PlanLocal(); ++i) n += plans_[size_t(i)].hero == hero_;
    return n;
}
void RelicUI::PlanSaveDo() {
    if (!PlanSaveCan()) { Emit(AbyssUiCue::LayerLimit); return; }
    planSaving_ = false;
    plan::Plan p = planDraft_;
    if (!planSaveRel_) for (auto& r : p.relic) r = plan::PRelic{};   //  the switches
    if (!planSaveTree_) { p.tree = false; p.build = yongye::Build{}; }
    if (p.name.empty()) { char nm[32]; sprintf_s(nm, "方案 %d", PlanOwnCount() + 1); p.name = nm; }
    planSel_[hero_] = PlanAddLocal(p);
    PlanScrollTo(planScroll_, PlanRows(), planSel_[hero_], kPlRowsShown);
    PlanSave(); PlanShow(-1); PlanRefill(true);
    Toast("已保存为方案");
    Emit(AbyssUiCue::Confirm);
}
void RelicUI::PlanImport() {
    plan::Plan p;
    const plan::Read r = plan::Decode(ClipTake(), p);
    if (!r.ok) { Toast("剪贴板中没有方案码", true); Emit(AbyssUiCue::LayerLimit); return; }
    const std::string code = plan::Encode(p);
    for (int i = 0; i < int(plans_.size()); ++i)
        if (plan::Encode(plans_[i]) == code || (PlanWeb(i) && planWebCode_[i] == code)) {
            hero_ = p.hero; planSel_[hero_] = i;
            PlanScrollTo(planScroll_, PlanRows(), i, kPlRowsShown);
            PlanShow(-1); PlanRefill(true); Toast("方案已在列表中"); PlanToOpen(); return;
        }
    if (p.name.empty()) { char nm[32]; sprintf_s(nm, "方案 %d", int(std::count_if(plans_.begin(), plans_.end(), [&](const plan::Plan& q) { return q.hero == p.hero; })) + 1); p.name = nm; }
    hero_ = p.hero;
    planSel_[hero_] = PlanAddLocal(p);
    PlanScrollTo(planScroll_, PlanRows(), planSel_[hero_], kPlRowsShown);
    PlanSave(); PlanShow(-1); PlanRefill(true);
    Toast(r.dropped ? "已导入方案，部分内容在当前版本中已不存在" : "已导入方案");
    PlanToOpen();   // where it goes (取消 keeps it in the library only)
}
void RelicUI::PlanCopy(int idx) {
    if (idx < 0 || idx >= int(plans_.size())) return;
    if (ClipPut(PlanWeb(idx) ? planWebCode_[idx] : plan::Encode(plans_[idx]))) { Toast("已复制方案码"); Emit(AbyssUiCue::Confirm); }
}
// 上传: the plan goes to the player's account on the site as a draft (plan_net.h); the answer comes back in PlanPoll
void RelicUI::PlanUpload(int idx) {
    if (idx < 0 || idx >= int(plans_.size()) || PlanWeb(idx) || planUp_.Busy()) return;
    const plan_net::Link link = plan_net::ReadLink(planLink_);
    if (!link.ok) { Toast("启动器未登录账号", true); Emit(AbyssUiCue::LayerLimit); return; }
    if (planUp_.Start(link, L"save", plan_net::SaveBody(link, plan::Encode(plans_[idx])))) { planUpOf_ = idx; Emit(AbyssUiCue::Confirm); }
}
void RelicUI::PlanPoll() {
    std::string reply;
    const int g = planGet_.Take(&reply);   // 网页 / 收藏: offline or refused, the rows already shown stay
    if (g == 200) PlanTakeWeb(reply);
    const int s = planUp_.Take();
    if (s < 0) return;
    planUpOf_ = -1;
    if (s == 200 || s == 201) { Toast("已上传，可在网页编辑"); planGetAt_ = -1e9f; if (PlanTab()) PlanFetch(); }   // it is in 网页 now
    else if (s == 401) Toast("启动器账号已过期", true);
    else if (s == 429) Toast("上传太频繁，稍后再试", true);
    else Toast("上传失败", true);
}
void RelicUI::PlanDelete(int idx) {
    if (idx < 0 || idx >= int(plans_.size()) || PlanWeb(idx)) return;
    plans_.erase(plans_.begin() + idx);
    planWeb_.erase(planWeb_.begin() + idx);
    planWebCode_.erase(planWebCode_.begin() + idx);
    for (int& s : planSel_) s = s == idx ? -1 : s > idx ? s - 1 : s;
    if (planUpOf_ == idx) planUpOf_ = -1; else if (planUpOf_ > idx) --planUpOf_;
    const auto rows = PlanRows();
    if (planSel_[hero_] < 0 && !rows.empty()) planSel_[hero_] = rows[0];
    planScroll_ = std::clamp(planScroll_, 0, std::max(0, int(rows.size()) - kPlRowsShown));
    PlanSave(); PlanShow(-1); PlanRefill(true);
    Emit(AbyssUiCue::Cancel);
}

// ---------------------------------------------------------------- input
namespace {
// the name bar's actions, right to left: 删除, 上传, 复制 (a site row: 复制 only, edited on the site)
struct PlanActs { float by, xCopy, wCopy, xUp, wUp, xDel, wDel; };
}
// the name bar's keys: the keyboard's, or the pad's (on the buttons as the 装备 page's toolbar, X 复制 Y 上传 View 删除;
// pad = their names as 设置 has them, null for the keyboard)
static const char* PlanActKey(int k, const char* const* pad) {
    static const char* const kb[3] = {"Ctrl+C", "U", "Del"};
    return pad ? pad[k] : kb[k];
}
static PlanActs PlanActsAt(ImFont* bold, const char* const* pad, bool busy, bool web) {
    PlanActs r{};
    r.by = kPlNameY + (kPlNameH - kBtnH) * .5f;
    r.wCopy = ActionW(bold, "复制", PlanActKey(0, pad), false);
    if (web) { r.xCopy = r.xUp = r.xDel = kPlNameX + kPlNameW - 14 - r.wCopy; return r; }
    r.wDel = ActionW(bold, "删除", PlanActKey(2, pad), false);
    r.wUp = ActionW(bold, busy ? "上传中" : "上传", PlanActKey(1, pad), false);
    r.xDel = kPlNameX + kPlNameW - 14 - r.wDel;
    r.xUp = r.xDel - 10 - r.wUp;
    r.xCopy = r.xUp - 10 - r.wCopy;
    return r;
}
void RelicUI::InputPlan(const UiInput& in, ImVec2 m) {
    PlanRefill(false);
    plan::Plan* p = PlanCur();
    const auto rows = PlanRows();
    const bool ctrl = in.ctrl;
    if (planTo_) { InputPlanTo(in, m); return; }
    if (planSaving_) { InputPlanSave(in, m); return; }
    if (planDelArm_ >= 0) {   // 删除方案: the dialog
        planDelT_ = std::min(1.f, planDelT_ + dt_ / .16f);
        const float bx = kDlgX + kDlgW * .5f, by = kDlgY + kDlgH - 86;
        const bool yes = (in.click && Hit(m, bx - 230, by, 200, 56)) || in.confirm || in.del;
        const bool no = (in.click && Hit(m, bx + 30, by, 200, 56)) || in.back || in.rclick || (in.click && !Hit(m, kDlgX, kDlgY, kDlgW, kDlgH));
        if (yes) { const int i = planDelArm_; planDelArm_ = -1; PlanDelete(i); }
        else if (no) { planDelArm_ = -1; Emit(AbyssUiCue::Cancel); }
        return;
    }
    if (planNaming_) {   // typing a name: letters go into the name, nothing else reacts
        nametext::Want();
        for (wchar_t c : in.text) {
            if (c < 0x20 || c == 0x7f) continue;
            const std::string add = Utf8Of(std::wstring(1, c));
            if (planName_.size() + add.size() <= size_t(plan::kNameMax)) planName_ += add;
        }
        if (in.textBack) PopUtf8Char(planName_);
        if (in.keyEsc || (in.padActive && in.back)) { planNaming_ = false; Emit(AbyssUiCue::Cancel); return; }
        if (in.keyEnter || (in.padActive && in.confirm) || (in.click && !Hit(m, kPlNameX, kPlNameY, kPlNameW, kPlNameH))) {
            planNaming_ = false;
            if (p && !planName_.empty()) { p->name = planName_; PlanSave(); }
            Emit(AbyssUiCue::Confirm);
        }
        return;
    }
    // hero switch (as 装备)
    if (in.coarseLeft || in.coarseRight || (in.click && Hit(m, kHeroX, kHeroY, kHeroHit, kHeroH)) || (in.click && Hit(m, kHeroX + kHeroW - kHeroHit, kHeroY, kHeroHit, kHeroH))) {
        const int d = (in.coarseRight || (in.click && m.x > kHeroX + kHeroW / 2)) ? 1 : -1;
        hero_ = (hero_ + kHeroCount + d) % kHeroCount;
        planScroll_ = 0; sumScroll_ = sumShown_ = 0;
        PlanEnter();
        Emit(AbyssUiCue::Navigate);
        return;
    }
    // keys on the whole page
    const int sel = planSel_[hero_];
    const bool web = PlanWeb(sel);
    if (in.keyDown == 'V' && ctrl) { PlanImport(); return; }
    if (p && in.keyDown == 'C' && ctrl) { PlanCopy(sel); return; }
    if (p && in.keyDown == 'U' && !ctrl) { PlanUpload(sel); return; }
    if (p && !web && (in.rename || (in.click && Hit(m, kPlNameX, kPlNameY, kPlNameW * .4f, kPlNameH)))) { planNaming_ = true; planName_ = p->name; Emit(AbyssUiCue::Confirm); return; }
    // the name bar's actions
    {
        const char* const padKeys[3] = {PadKey("X"), PadKey("Y"), PadKey("View")};
        const PlanActs b = PlanActsAt(bold_, padHints_ ? padKeys : nullptr, planUp_.Busy(), web);
        if (p && in.click && Hit(m, b.xCopy, b.by, b.wCopy, kBtnH)) { PlanCopy(sel); return; }
        if (p && in.click && Hit(m, b.xUp, b.by, b.wUp, kBtnH)) { PlanUpload(sel); return; }
        if (p && !web && ((in.click && Hit(m, b.xDel, b.by, b.wDel, kBtnH)) || (in.del && !in.padActive) || (in.padActive && in.aux))) { planDelArm_ = sel; planDelT_ = 0; Emit(AbyssUiCue::PanelOpen); return; }
    }
    hoverSocket_ = SocketAt(m);   // a socket under the mouse: its lines in the box under the library
    {   //a click keeps a planned socket's lines there; on an own plan their ◆ set the importance
        const bool onSock = hoverSocket_ >= 0 && hoverSocket_ < kSlots && planOn_[hoverSocket_];
        planPip_ = planPipLine_ = -1;
        if (in.click && onSock) { planPin_ = hoverSocket_ == planPin_ ? -1 : hoverSocket_; Emit(AbyssUiCue::Navigate); return; }
        if (p && !web && !onSock && planPin_ >= 0 && planPin_ < kSlots && planOn_[planPin_]) {
            int li = -1, pk = -1;
            if (PlanPipAt(p->relic[planPin_], planPin_, kListX, kPlBoxY + 112, kListW, 44, m, &li, &pk)) {
                planPipLine_ = li; planPip_ = pk;
                if (in.click) {
                    uint8_t& v = p->relic[planPin_].imp[li];
                    v = v == pk + 1 ? uint8_t(pk) : uint8_t(pk + 1);   // the lit top ◆ again: one less (0 不计)
                    PlanSave(); PlanRefill(true); Emit(AbyssUiCue::Navigate);
                    return;
                }
            }
        }
    }
    // the library: rows, 导入 (保存为方案 is on 装备), 套用
    planHover_ = -1;
    {
        const float wImp = ActionW(bold_, "导入", padHints_ ? PadKey("Start") : "Ctrl+V", false), xImp = kListR - wImp;
        if ((in.click && Hit(m, xImp, kBtnY, wImp, kBtnH)) || (in.padActive && in.commit)) { PlanImport(); return; }
    }
    if (in.wheel && Hit(m, kListX, kPlListY, kListW, kPlRowsShown * (kPlRowH + kPlRowGap)))
        planScroll_ = std::clamp(planScroll_ - in.wheel, 0, std::max(0, int(rows.size()) - kPlRowsShown));
    if (in.wheel && sumMax_ > 0 && Hit(m, kLeftX, kSumY + 46, kLeftW + 24, sumBottom_ - kSumY - 46))
        sumScroll_ = std::clamp(sumScroll_ - in.wheel * 64.f, 0.f, sumMax_);
    for (int k = 0; k < kPlRowsShown && planScroll_ + k < int(rows.size()); ++k) {
        const float y = kPlListY + k * (kPlRowH + kPlRowGap);
        if (!Hit(m, kListX, y, kListW, kPlRowH)) continue;
        planHover_ = rows[planScroll_ + k];
        if (in.click) { planSel_[hero_] = planHover_; PlanShow(-1); PlanRefill(true); Emit(AbyssUiCue::Navigate); return; }
    }
    if ((in.up || in.down) && !rows.empty()) {
        int at = int(std::find(rows.begin(), rows.end(), sel) - rows.begin());
        at = std::clamp(at + (in.down ? 1 : -1), 0, int(rows.size()) - 1);
        planSel_[hero_] = rows[at];
        if (at < planScroll_) planScroll_ = at;
        if (at >= planScroll_ + kPlRowsShown) planScroll_ = at - kPlRowsShown + 1;
        PlanShow(-1); PlanRefill(true); Emit(AbyssUiCue::Navigate);
        return;
    }
    if (p) {   // 套用 (the 天赋 box's button), the pad's 复制 / 上传
        if ((in.click && Hit(m, kListR - 24 - 220, kPlBoxY + kPlBoxH - 74, 220, 56)) || in.confirm) { PlanToOpen(); return; }
        if (in.padActive && in.second) { PlanCopy(sel); return; }
        if (in.padActive && in.reset) { PlanUpload(sel); return; }
    }
    if (in.back) Close();
}

// ---------------------------------------------------------------- drawing
void RelicUI::DrawPlanPage(float a) {
    PlanRefill(false);
    for (const auto& p : plans_) if (p.hero == hero_) WantName(p.name);   // names in the player's script: Windows strips (DrawPlayerName)
    if (planNaming_) WantName(nametext::Shown(planName_));
    DrawPlanName(a);
    DrawSockets(a);
    DrawTotals(a);
    DrawPlanList(a);
    const int box = hoverSocket_ >= 0 && hoverSocket_ < kSlots && planOn_[hoverSocket_] ? hoverSocket_ : planPin_ >= 0 && planPin_ < kSlots && planOn_[planPin_] ? planPin_ : -1;
    if (planPin_ >= 0 && planPin_ < kSlots && planOn_[planPin_]) {   // the kept socket
        float sx, sy, sw, sh;
        SlotRect(planPin_, &sx, &sy, &sw, &sh);
        LitFrame(sx - 5, sy - 5, sw + 10, sh + 10, Tint(255, 255, 255, .9f * a));
    }
    if (box >= 0 && !planNaming_ && !planSaving_ && planDelArm_ < 0) DrawPlanSocket(a, box);
    else DrawPlanTree(a);
    if (planDelArm_ >= 0 && planDelArm_ < int(plans_.size())) {   // 删除方案
        const float k = Ease(planDelT_) * a;
        Rect(0, 0, 1920, 1080, Tint(0, 0, 0, .45f * k));
        MistPanel(kDlgX, kDlgY, kDlgW, kDlgH, k, {170, 140, 255}, time_, 2.3f);
        TextMid(bold_, 28, kDlgX + kDlgW * .5f, kDlgY + 58, Alpha(C_TEXT, k), "删除方案", .5f);
        const std::string& nm = plans_[planDelArm_].name;
        const float nw = std::min(kDlgW - 80, TextW(bold_, 24, nm.c_str()));
        DrawPlayerName(nm, kDlgX + (kDlgW - nw) * .5f, kDlgY + 118, 24, Alpha(C_GOLD, k), kDlgW - 80);
        TextMid(body_, 21, kDlgX + kDlgW * .5f, kDlgY + 160, Alpha(C_DIM, k), "删除后无法恢复", .5f);
        const float bx = kDlgX + kDlgW * .5f, by = kDlgY + kDlgH - 86;
        Button(bold_, bx - 230, by, 200, 56, "删除", mouse_, k, C_COST, false, -1, padHints_ ? nullptr : "Enter");
        Button(bold_, bx + 30, by, 200, 56, "取消", mouse_, k, C_GOLD, false, -1, padHints_ ? nullptr : "Q");
    }
    if (planTo_) DrawPlanTo(a);
    if (planSaving_) DrawPlanSave(a);
}
// where the vessels are on 装备: the plan's name (click / F2 to rename), how far the player's relics meet it, 复制 / 上传 / 删除
void RelicUI::DrawPlanName(float a) {
    const float x = kPlNameX, y = kPlNameY, w = kPlNameW, h = kPlNameH, cy = y + h * .5f;
    const plan::Plan* p = const_cast<RelicUI*>(this)->PlanCur();
    Rect(x, y, x + w, y + h, Tint(12, 10, 22, .82f * a));
    LitFrame(x, y, w, h, Tint(255, 255, 255, (planNaming_ ? .95f : .55f) * a));
    if (!p) { TextMid(body_, 22, x + 28, cy, Alpha(C_DIM, a), "暂无方案"); return; }
    Diamond(x + 26, cy, 7, Col(kImpRgb, a));
    const float tx = x + 46;
    if (planNaming_) {
        const std::string shown = nametext::Shown(planName_);   // the IME's word after the name
        const float tw = shown.empty() ? 0.f : DrawPlayerName(shown, tx, cy - 2, 26, Alpha(C_TEXT, a), w * .5f);
        CaretAt(tx + 3 + tw, cy - 15, 28);
        Rect(tx - 6, cy + 18, tx + std::max(tw + 30, 260.f), cy + 20, Alpha(C_GOLD, a));
        if (std::fmod(time_, 1.f) < .55f) Line(tx + 3 + tw, cy - 15, tx + 3 + tw, cy + 13, Tint(255, 250, 244, a), 1.5f);
        return;
    }
    const bool busy = planUp_.Busy(), web = PlanWeb(planSel_[hero_]);
    const char* const padKeys[3] = {PadKey("X"), PadKey("Y"), PadKey("View")}, *const* pk = padHints_ ? padKeys : nullptr;
    const PlanActs b = PlanActsAt(bold_, pk, busy, web);
    float right = b.xCopy - 24;
    if (planFill_.lines > 0) {   // how many planned lines the player holds
        char t[48]; sprintf_s(t, "已有 %d／%d", planFill_.full, planFill_.lines);
        TextMid(body_, 20, right, cy, Alpha(C_DIM, a), t, 1);
        right -= TextW(body_, 20, t) + 24;
    }
    const bool hov = !web && Hit(mouse_, x, y, w * .4f, h);
    DrawPlayerName(p->name, tx, cy - 2, 26, Alpha(hov ? C_GOLD : C_TEXT, a), std::max(80.f, right - tx));
    Action(bold_, b.xCopy, b.by, kBtnH, -1, "复制", PlanActKey(0, pk), mouse_, a);
    if (web) return;
    Action(bold_, b.xUp, b.by, kBtnH, -1, busy ? "上传中" : "上传", PlanActKey(1, pk), mouse_, busy ? .5f * a : a);
    Action(bold_, b.xDel, b.by, kBtnH, -1, "删除", PlanActKey(2, pk), mouse_, a);
}
// the library: this hero's plans
void RelicUI::DrawPlanList(float a) {
    const auto rows = PlanRows();
    const float cy = kBarY + kBarH * .5f;
    TextMid(bold_, 24, kListX, cy, Alpha(C_TEXT, a), "方案");
    TextMid(body_, 21, kListX + TextW(bold_, 24, "方案") + 14, cy, Alpha(C_DIM, a), Num(int(rows.size())).c_str());
    {
        const char* kImp = padHints_ ? PadKey("Start") : "Ctrl+V";
        const float wImp = ActionW(bold_, "导入", kImp, false);
        Action(bold_, kListR - wImp, kBtnY, kBtnH, -1, "导入", kImp, mouse_, a);
    }
    Rule(kListX, kBarY + kBarH + 8, kListW, a);
    if (rows.empty()) { TextMid(body_, 22, kListX + kListW * .5f, kPlListY + 120, Alpha(C_DIM, a), "暂无方案", .5f); return; }
    for (int k = 0; k < kPlRowsShown && planScroll_ + k < int(rows.size()); ++k) {
        const int i = rows[planScroll_ + k];
        const plan::Plan& p = plans_[i];
        const float y = kPlListY + k * (kPlRowH + kPlRowGap), ry = y + kPlRowH * .5f;
        const bool on = i == planSel_[hero_], hov = i == planHover_;
        Rect(kListX, y, kListR, y + kPlRowH, Tint(12, 10, 22, (on ? .88f : .6f) * a));
        if (on) LitFrame(kListX, y, kListW, kPlRowH, Tint(255, 255, 255, .95f * a));
        else Bezel(kListX, y, kListW, kPlRowH, Tint(255, 255, 255, (hov ? .5f : .18f) * a));
        DrawPlayerName(p.name, kListX + 22, ry - 13, 23, Alpha(on || hov ? C_TEXT : Col({214, 208, 194}, 1), a), kListW - 300);
        int pts = 0;
        if (p.tree) for (int arm = 0; arm < yongye::kBranchCount; ++arm) pts += TreeBranchPts(p.hero, p.build, arm);
        int nRel = 0; for (int s = 0; s < kSlots; ++s) nRel += p.relic[s].on;
        char b[64];
        if (p.tree && nRel) sprintf_s(b, "天赋 %d 点 · 遗物 %d 件", pts, nRel);
        else if (p.tree) sprintf_s(b, "天赋 %d 点", pts);
        else sprintf_s(b, "遗物 %d 件", nRel);
        float bx = kListX + 22;
        const bool up = !PlanWeb(i) && !planSiteCodes_.empty() && std::find(planSiteCodes_.begin(), planSiteCodes_.end(), plan::Encode(p)) != planSiteCodes_.end();
        if (PlanWeb(i) || up) {   // a site row: where it comes from (an own one on the site: 已上传)
            const char* tag = up ? "已上传" : planWeb_[i] == 1 ? "网页" : "收藏";
            TextMid(body_, 20, bx, ry + 16, Alpha(C_GOLD, a), tag);
            bx += TextW(body_, 20, tag) + 12;
        }
        TextMid(body_, 20, bx, ry + 16, Alpha(C_DIM, a), b);
        float px = kListR - 24 - 7 * 15 - 6;   // the seven sockets, as the vessels show them (a planned relic: its colour)
        for (int s = 0; s < 6; ++s) {
            const plan::PRelic& r = p.relic[s];
            const Rgb c = r.on && r.rec.line[0] >= 0 ? kColorRgb[r.rec.colour & 3] : kColorRgb[kAny];
            if (r.on) Rect(px, ry - 5, px + 10, ry + 5, Col(c, a)); else Outline(px, ry - 5, 10, 10, Col(c, .4f * a), 1.2f);
            px += 15;
        }
        Diamond(px + 8, ry, 6, Col(kCoreGold, (p.relic[kCore].on ? 1.f : .22f) * a));
    }
    if (int(rows.size()) > kPlRowsShown) {
        const float x = kListR + 10, y0 = kPlListY, h = kPlRowsShown * (kPlRowH + kPlRowGap) - kPlRowGap;
        Rect(x, y0, x + 3, y0 + h, Tint(60, 56, 80, .7f * a));
        const float f0 = float(planScroll_) / rows.size(), f1 = float(planScroll_ + kPlRowsShown) / rows.size();
        Rect(x, y0 + h * f0, x + 3, y0 + h * std::min(1.f, f1), Alpha(C_GOLD, .85f * a));
    }
}
// the box under the library: the plan's 天赋 (绝招 / 技艺 / 能力 and each branch's points) and 套用
void RelicUI::DrawPlanTree(float a) {
    const float x = kListX, y = kPlBoxY, w = kListW, h = kPlBoxH;
    Rect(x, y, x + w, y + h, Tint(10, 9, 18, .78f * a));
    Img("MENU_Diaog_Frame", x - 8, y - 8, w + 16, h + 16, Tint(255, 255, 255, .55f * a));
    const plan::Plan* p = const_cast<RelicUI*>(this)->PlanCur();
    if (!p) return;
    Text(bold_, 24, x + 28, y + 22, Alpha(C_TEXT, a), "天赋");
    if (p->tree) {
        using namespace yongye;
        const int h0 = p->hero;
        int pts[kBranchCount] = {}, total = 0;
        for (int arm = 0; arm < kBranchCount; ++arm) total += pts[arm] = TreeBranchPts(h0, p->build, arm);
        char b[48]; sprintf_s(b, "%d 点", total);
        Text(body_, 21, x + 28 + TextW(bold_, 24, "天赋") + 14, y + 26, Alpha(C_GOLD, a), b);
        const Option& ult = UltOption(h0, p->build.Ult(h0));
        const char* skill = kFormRoot[h0] >= 0 ? ChoiceIn(kDefs[kFormRoot[h0]])->opts[p->build.Form(h0)].name : kHeroes[h0].skill;
        const char* pass = kPassRoot[h0] >= 0 ? ChoiceIn(kDefs[kPassRoot[h0]])->opts[p->build.Pass(h0)].name : kHeroes[h0].passive;
        const char* names[kBranchCount] = {ult.name, skill, pass, nullptr};
        const float cw = (w - 56 - 24) * .5f;
        for (int k = 0; k < kBranchCount; ++k) {   // 绝招 技艺 / 能力 出击: the pick and the branch's points
            const float cx0 = x + 28 + (k % 2) * (cw + 24), ry = y + 84 + (k / 2) * 46;
            TextMid(body_, 20, cx0, ry, Alpha(C_DIM, a), kBranchNames[k]);
            if (names[k]) TextMid(bold_, 21, cx0 + 60, ry, Alpha(C_TEXT, a), Clip(bold_, 21, names[k], cw - 120).c_str());
            sprintf_s(b, "%d", pts[k]);
            TextMid(bold_, 21, cx0 + cw - 4, ry, Alpha(pts[k] ? C_GOLD : C_DIM, a), b, 1);
            Rect(cx0, ry + 21, cx0 + cw, ry + 22, Tint(255, 255, 255, .08f * a));
        }
    } else TextMid(body_, 21, x + 28, y + 96, Alpha(C_DIM, a), "未设置");
    Button(bold_, x + w - 24 - 220, y + h - 74, 220, 56, "套用", mouse_, a, C_GOLD, padHints_, GEquip, padHints_ ? nullptr : "Enter");
}
// the box under the library with the mouse on a socket: the planned relic, each line with its importance and whether the
// player's relics hold it
void RelicUI::DrawPlanSocket(float a, int s) {
    const plan::Plan* p = const_cast<RelicUI*>(this)->PlanCur();
    if (!p) return;
    const plan::PRelic& pr = p->relic[s];
    const Relic& r = planRel_[s];
    const bool core = s == kCore;
    const float x = kListX, y = kPlBoxY, w = kListW, h = kPlBoxH;
    Rect(x, y, x + w, y + h, Tint(10, 9, 18, .78f * a));
    Img("MENU_Diaog_Frame", x - 8, y - 8, w + 16, h + 16, Tint(255, 255, 255, .55f * a));
    DrawRelicIcon(r, x + 64, y + 58, 66, a);
    Text(bold_, 25, x + 112, y + 22, core ? Col(kCoreGold, a) : Alpha(C_TEXT, a), core ? "核心遗物" : RelicName(r).c_str());
    const std::string sub = core ? std::string(kEngines[r.core].name) : std::string("遗物　") + kColorWord[r.color];
    Text(body_, 20, x + 112, y + 56, Alpha(C_DIM, a), sub.c_str());
    if (!core) Text(bold_, 24, x + w - 40, y + 22, Col(GradeRgb(pr.rec.grade), a), GradeText(pr.rec.grade).c_str(), 1);
    {   // what 套用 puts in this socket (the vessel in use), or 缺少 (it keeps its own)
        const int g = IndexOf(relics_, planFill_.uid[s]);
        if (g >= 0) {
            const std::string nm = Clip(body_, 20, RelicName(relics_[size_t(g)]).c_str(), w * .42f);
            TextMid(body_, 20, x + w - 40, y + 58, Alpha(C_TEXT, a), nm.c_str(), 1);
            TextMid(body_, 20, x + w - 40 - TextW(body_, 20, nm.c_str()) - 10, y + 58, Alpha(C_DIM, a), "换上", 1);
        } else TextMid(body_, 20, x + w - 40, y + 58, Alpha(C_COST, a), "缺少", 1);
    }
    const bool kept = s == planPin_ && hoverSocket_ != s;
    DrawPlanLines(pr, s, &planFill_, x, y + 112, w, 44, a, kept ? planPipLine_ : -1, kept ? planPip_ : -1);
}
// a planned relic's lines: the effect, its importance, whether the player's relics hold it (f.cover)
int RelicUI::PlanLineRow(const plan::PRelic& pr, int s, int i) const {
    int row = 0;
    for (int j = 0; j < 3; ++j) {
        int e = -1;
        if (s == kCore) { if (pr.rec.tune[j] >= 0) e = PlanTune(pr.rec.tune[j], pr.rec.step[j]); }
        else if (pr.rec.line[j] >= 0) e = LineEffect(pr.rec.line[j], pr.rec.var[j]);
        if (e < 0) continue;
        if (j == i) return row;
        ++row;
    }
    return -1;
}
bool RelicUI::PlanPipAt(const plan::PRelic& pr, int s, float x, float rowY, float w, float rowH, ImVec2 m, int* line, int* pip) const {
    for (int i = 0; i < 3; ++i) {
        const int r = PlanLineRow(pr, s, i);
        if (r < 0) continue;
        const float cy = rowY + r * rowH + rowH * .5f, px = x + w - 300;
        for (int k = 0; k < 3; ++k)
            if (Hit(m, px + k * 20 - 10, cy - 15, 20, 30)) { *line = i; *pip = k; return true; }
    }
    return false;
}
int RelicUI::DrawPlanLines(const plan::PRelic& pr, int s, const plan::Fill* f, float x, float rowY, float w, float rowH, float a, int hotLine, int hotPip, int focusRow) {
    const bool core = s == kCore;
    const float pipX = x + w - 300, tagR = x + w - 36;
    int row = 0;
    for (int i = 0; i < 3; ++i) {
        int e = -1;
        std::string v;
        if (core) {
            if (pr.rec.tune[i] < 0) continue;
            e = PlanTune(pr.rec.tune[i], pr.rec.step[i]);
            if (e >= 0 && kEffects[e].fmt) v = Fmt(kEffects[e].fmt, kEffects[e].v[0]);
        } else {
            if (pr.rec.line[i] < 0) continue;
            e = LineEffect(pr.rec.line[i], pr.rec.var[i]);
            if (e >= 0) v = ValueText(e, pr.rec.grade);
        }
        if (e < 0) continue;
        const float cy = rowY + row * rowH + rowH * .5f;
        ++row;
        if (!core && i == 0) Diamond(x + 40, cy, 5, Col(kColorRgb[relic_cat_ui::kLine[pr.rec.line[0]].colour & 3], a));
        const float vw = v.empty() ? 0.f : TextW(bold_, 21, v.c_str()) + 14;
        const std::string t = Clip(body_, 21, kEffects[e].text, pipX - 30 - (x + 56) - vw);
        TextMid(body_, 21, x + 56, cy, Alpha(C_TEXT, a), t.c_str());
        if (!v.empty()) TextMid(bold_, 21, x + 56 + TextW(body_, 21, t.c_str()) + 12, cy, Alpha(C_GOLD, a), v.c_str());
        if (row - 1 == focusRow) Rect(x + 20, cy - rowH * .5f + 3, x + w - 20, cy + rowH * .5f - 3, Tint(255, 255, 255, .07f * a));
        if (i == hotLine && hotPip >= 0) Diamond(pipX + hotPip * 20, cy, 10, Tint(255, 255, 255, .22f * a));
        ImpPips(pipX, cy, pr.imp[i], a);
        TextMid(body_, 19, pipX + 54, cy, Alpha(i == hotLine ? C_TEXT : C_DIM, a), pr.imp[i] ? plan::kImpName[std::clamp<int>(pr.imp[i], 0, 3)] : "不计");
        const uint8_t cv = f ? f->cover[s][i] : 0;
        if (!f) {}
        else if (cv == plan::CoverFull) {
            const float tw = TextW(body_, 19, "已有");
            Check(tagR - tw - 22, cy + 4, 13, Alpha(C_BOOST, a));
            TextMid(body_, 19, tagR, cy, Alpha(C_BOOST, a), "已有", 1);
        } else if (cv == plan::CoverLow) TextMid(body_, 19, tagR, cy, Alpha(C_GOLD, a), core ? "数值不足" : "品阶不足", 1);
        else TextMid(body_, 19, tagR, cy, Alpha(C_DIM, a), "缺少", 1);
    }
    if (!row) TextMid(body_, 21, x + 56, rowY + rowH * .5f, Alpha(C_DIM, a), "不限");
    return row;
}

// ---------------------------------------------------------------- 保存当前
// 保存方案: the name in a field; the vessel's seven relics (a 非常规 one, which cannot go in: dim, tagged); the one
// picked or under the mouse with its lines, whose ◆ set the importance; the 天赋 it takes; 保存 / 取消
namespace {
constexpr float kSvW = 940, kSvH = 680, kSvX = (1920 - kSvW) * .5f, kSvY = (1080 - kSvH) * .5f;
constexpr float kSvTile = 76, kSvTileGap = 12, kSvTileY = kSvY + 206, kSvLinesY = kSvY + 366, kSvRowH = 42;
constexpr float kSvLineX = kSvX + 40, kSvLineW = kSvW - 80;
float SvTileX(int s) { return kSvX + 80 + s * (kSvTile + kSvTileGap) + (s == kCore ? 16.f : 0.f); }
}
void RelicUI::InputPlanSave(const UiInput& in, ImVec2 m) {
    planSaveT_ = std::min(1.f, planSaveT_ + dt_ / .16f);
    if (planSaveMute_ > 0) --planSaveMute_;
    else {   // letters go into the name (as 改名)
        nametext::Want();
        for (wchar_t c : in.text) {
            if (c < 0x20 || c == 0x7f || (c >= 0xD800 && c <= 0xDFFF)) continue;
            const std::string add = Utf8Of(std::wstring(1, c));
            if (planDraft_.name.size() + add.size() <= size_t(plan::kNameMax)) planDraft_.name += add;
        }
        if (in.textBack) PopUtf8Char(planDraft_.name);
    }
    //  the switches: 遗物 over the tiles, 天赋 on its row (pad Y / View)
    {
        const float ty = kSvLinesY + 3 * kSvRowH + 44, ry = kSvTileY - 24;
        planSaveTog_ = -1;
        if (Hit(m, kSvX + 70, ry - 20, 52 + TextW(bold_, 22, "遗物"), 40)) planSaveTog_ = 0;
        if (Hit(m, kSvX + 70, ty - 20, 52 + TextW(bold_, 22, "天赋"), 40)) planSaveTog_ = 1;
        const bool rel = (in.click && planSaveTog_ == 0) || (in.padActive && in.reset);
        const bool tree = (in.click && planSaveTog_ == 1) || (in.padActive && in.aux);
        if (rel || tree) {
            bool& v = rel ? planSaveRel_ : planSaveTree_;
            if (!(rel ? planDraft_.Relics() : planDraft_.tree)) { Emit(AbyssUiCue::LayerLimit); return; }   // none to take
            v = !v;
            Emit(v ? AbyssUiCue::Confirm : AbyssUiCue::Cancel);
            return;
        }
    }
    // the relics: the one under the mouse shows, a click picks it
    planSaveHover_ = -1;
    if (planSaveRel_) for (int s = 0; s < kSlots; ++s) if (Hit(m, SvTileX(s), kSvTileY, kSvTile, kSvTile)) planSaveHover_ = s;
    if (in.mouseMoved && planSaveHover_ >= 0) padHints_ = false;
    if (in.click && planSaveHover_ >= 0) {
        if (planSaveHover_ != planSaveSel_) { planSaveSel_ = planSaveHover_; planSaveRow_ = 0; Emit(AbyssUiCue::Navigate); }
        return;
    }
    // the picked one's ◆
    planSaveLine_ = planSavePip_ = -1;
    plan::PRelic& pr = planDraft_.relic[std::clamp(planSaveSel_, 0, kSlots - 1)];
    if (planSaveRel_ && planSaveHover_ < 0 && pr.on && PlanPipAt(pr, planSaveSel_, kSvLineX, kSvLinesY, kSvLineW, kSvRowH, m, &planSaveLine_, &planSavePip_) && in.click) {
        uint8_t& v = pr.imp[planSaveLine_];
        v = v == planSavePip_ + 1 ? uint8_t(planSavePip_) : uint8_t(planSavePip_ + 1);   // the lit top ◆ again: one less (0 不计)
        Emit(AbyssUiCue::Navigate);
        return;
    }
    if (in.padActive && planSaveRel_) {   // the pad: ← → a relic, ↑ ↓ a line, X its importance
        if (in.left || in.right) {
            const int to = std::clamp(planSaveSel_ + (in.right ? 1 : -1), 0, kSlots - 1);
            if (to != planSaveSel_) { planSaveSel_ = to; planSaveRow_ = 0; Emit(AbyssUiCue::Navigate); }
            return;
        }
        int rows = 0;
        if (pr.on) for (int i = 0; i < 3; ++i) rows += PlanLineRow(pr, planSaveSel_, i) >= 0;
        if ((in.up || in.down) && rows > 0) {
            const int to = std::clamp(planSaveRow_ + (in.down ? 1 : -1), 0, rows - 1);
            if (to != planSaveRow_) { planSaveRow_ = to; Emit(AbyssUiCue::Navigate); }
            return;
        }
        if (in.second && rows > 0) {
            for (int i = 0; i < 3; ++i)
                if (PlanLineRow(pr, planSaveSel_, i) == std::min(planSaveRow_, rows - 1)) { pr.imp[i] = uint8_t((pr.imp[i] + 1) & 3); Emit(AbyssUiCue::Navigate); }
            return;
        }
    }
    const float bx = kSvX + kSvW * .5f, by = kSvY + kSvH - 86;
    if ((in.click && Hit(m, bx - 230, by, 200, 56)) || in.keyEnter || (in.padActive && in.confirm)) { PlanSaveDo(); return; }
    if ((in.click && Hit(m, bx + 30, by, 200, 56)) || in.keyEsc || (in.padActive && in.back) || in.rclick || (in.click && !Hit(m, kSvX, kSvY, kSvW, kSvH))) {
        planSaving_ = false; Emit(AbyssUiCue::Cancel);
    }
}
void RelicUI::DrawPlanSave(float a0) {
    WantName(nametext::Shown(planDraft_.name));   // the player's script: a Windows strip
    const float k = Ease(planSaveT_) * a0;
    Rect(0, 0, 1920, 1080, Tint(0, 0, 0, .45f * k));
    MistPanel(kSvX, kSvY, kSvW, kSvH, k, {170, 140, 255}, time_, 2.3f);
    TextMid(bold_, 28, kSvX + kSvW * .5f, kSvY + 50, Alpha(C_TEXT, k), "保存方案", .5f);
    {   // the name, typed in place
        const float fx = kSvX + 80, fw = kSvW - 160, fy = kSvY + 86, fh = 54, cy = fy + fh * .5f;
        Rect(fx, fy, fx + fw, fy + fh, Tint(8, 7, 16, .75f * k));
        Rect(fx, fy + fh - 2, fx + fw, fy + fh, Alpha(C_GOLD, k));
        const std::string nm = nametext::Shown(planDraft_.name);   // the IME's word after the name
        const float tw = nm.empty() ? 0.f : DrawPlayerName(nm, fx + 18, cy - 2, 25, Alpha(C_TEXT, k), fw - 44);
        CaretAt(fx + 21 + tw, cy - 15, 28);
        if (std::fmod(time_, 1.f) < .55f) Line(fx + 21 + tw, cy - 15, fx + 21 + tw, cy + 13, Tint(255, 250, 244, k), 1.5f);
    }
    // 遗物: its switch and the 器皿; six, then the 核心遗物 (dim while it is off)
    const int h = hero_, v = std::clamp(vessel_[hero_], 0, kVesselCount - 1);
    const int sel = std::clamp(planSaveSel_, 0, kSlots - 1), shown = planSaveHover_ >= 0 ? planSaveHover_ : sel;
    {
        const float x = DrawSaveSwitch(kSvX + 80, kSvTileY - 24, "遗物", planSaveRel_, planDraft_.Relics(), planSaveTog_ == 0, "Y", k);
        const float vx = x + 22, vw = kSvX + kSvW - 80 - vx;   // the 器皿: the player's name, else 送葬者器皿 (the hero is not on the dialog)
        if (yy_ && !yy_->vesselName[h][v].empty()) DrawVesselName(h, v, body_, 20, vx, kSvTileY - 24, Alpha(C_DIM, k), vw, 0);
        else { char vn[64]; snprintf(vn, sizeof vn, kVesselKind[v], kHeroName[h]); TextMid(body_, 20, vx, kSvTileY - 24, Alpha(C_DIM, k), Clip(body_, 20, vn, vw).c_str()); }
    }
    const float rk = planSaveRel_ ? k : .3f * k;
    for (int s = 0; s < kSlots; ++s) {
        const float tx = SvTileX(s), cx = tx + kSvTile * .5f, cy = kSvTileY + kSvTile * .5f;
        const bool on = planDraft_.relic[s].on, hov = s == planSaveHover_;
        Rect(tx, kSvTileY, tx + kSvTile, kSvTileY + kSvTile, Tint(10, 9, 18, (s == sel || hov ? .92f : .78f) * k));
        if (s == sel && planSaveRel_) LitFrame(tx, kSvTileY, kSvTile, kSvTile, Tint(255, 255, 255, (padHints_ ? .7f + .25f * std::sin(time_ * 3.2f) : .95f) * k));
        else Bezel(tx, kSvTileY, kSvTile, kSvTile, s == kCore ? Col(kCoreGold, (hov ? .9f : .45f) * rk) : Tint(255, 255, 255, (hov ? .9f : .18f) * rk));
        const int e = equip_[h][v][s];
        if (e < 0 || e >= int(relics_.size())) continue;
        DrawRelicIcon(relics_[size_t(e)], cx, cy, kSvTile - 12, (on ? 1.f : .28f) * rk);
        if (!on) TextMid(body_, 17, cx, kSvTileY + kSvTile + 17, Alpha(C_COST, rk), "非常规", .5f);
    }
    // the one shown: its name, its lines with their importance
    Rect(kSvX + 60, kSvLinesY - 62, kSvX + kSvW - 60, kSvLinesY - 61, Tint(255, 255, 255, .08f * k));
    const int e = equip_[h][v][shown];
    if (e >= 0 && e < int(relics_.size())) {
        const Relic& r = relics_[size_t(e)];
        const bool core = r.IsCore();
        const std::string nm = core ? std::string("核心遗物　") + kEngines[std::clamp<int>(r.core, 0, kEngineCount - 1)].name : RelicName(r);
        TextMid(bold_, 22, kSvX + 80, kSvLinesY - 26, core ? Col(kCoreGold, rk) : Alpha(C_TEXT, rk), nm.c_str());
        if (!core) TextMid(bold_, 21, kSvX + kSvW - 80, kSvLinesY - 26, Col(GradeRgb(r.grade), rk), GradeText(r.grade).c_str(), 1);
        if (planDraft_.relic[shown].on)
            DrawPlanLines(planDraft_.relic[shown], shown, nullptr, kSvLineX, kSvLinesY, kSvLineW, kSvRowH, rk,
                          shown == sel ? planSaveLine_ : -1, shown == sel ? planSavePip_ : -1, padHints_ && planSaveRel_ && shown == sel ? planSaveRow_ : -1);
        else TextMid(body_, 20, kSvX + 96, kSvLinesY + kSvRowH * .5f, Alpha(C_COST, rk), "非常规遗物不保存");
    } else TextMid(body_, 20, kSvX + 80, kSvLinesY - 26, Alpha(C_DIM, rk), "空");
    // 天赋: its points and picks
    const float ty = kSvLinesY + 3 * kSvRowH + 44;
    Rect(kSvX + 60, ty - 30, kSvX + kSvW - 60, ty - 29, Tint(255, 255, 255, .08f * k));
    const float tx = DrawSaveSwitch(kSvX + 80, ty, "天赋", planSaveTree_, planDraft_.tree, planSaveTog_ == 1, "View", k) + 22;
    const float tk = planSaveTree_ ? k : .3f * k;
    if (planDraft_.tree) {
        int pts = 0;
        for (int arm = 0; arm < yongye::kBranchCount; ++arm) pts += TreeBranchPts(h, planDraft_.build, arm);
        char b[32]; sprintf_s(b, "%d 点", pts);
        TextMid(body_, 20, tx, ty, Alpha(C_GOLD, tk), b);
        const float px = tx + TextW(body_, 20, b) + 20;
        TextMid(body_, 20, px, ty, Alpha(C_TEXT, .85f * tk), Clip(body_, 20, PickedLine(h, planDraft_.build).c_str(), kSvX + kSvW - 80 - px).c_str());
    } else TextMid(body_, 20, tx, ty, Alpha(C_DIM, k), "未加点");
    const float bx = kSvX + kSvW * .5f, by = kSvY + kSvH - 86;
    Button(bold_, bx - 230, by, 200, 56, "保存", mouse_, k, PlanSaveCan() ? C_GOLD : C_DIM, false, -1, padHints_ ? nullptr : "Enter");
    Button(bold_, bx + 30, by, 200, 56, "取消", mouse_, k, C_GOLD, false, -1, padHints_ ? nullptr : "Esc");
}
// a switch: its box (ticked while on), its word, the pad's key; returns where the word ends
float RelicUI::DrawSaveSwitch(float x, float cy, const char* label, bool on, bool can, bool hot, const char* padKey, float k) {
    const float s = 22, y = cy - s * .5f;
    Rect(x, y, x + s, y + s, Tint(8, 7, 16, .8f * k));
    Bezel(x, y, s, s, Tint(255, 255, 255, (!can ? .12f : hot ? .9f : .45f) * k));
    if (on) Check(x + 4, cy, 14, Alpha(C_GOLD, k));
    TextMid(bold_, 22, x + 34, cy, Alpha(!can ? C_DIM : on || hot ? C_TEXT : C_DIM, k), label);
    float xr = x + 34 + TextW(bold_, 22, label);
    if (padHints_ && can) xr += 10 + KeyCap(bold_, PadKey(padKey), xr + 10, cy, .7f * k, 16);
    return xr;
}
const char* RelicUI::PlanSaveKeys(bool pad) const {
    return pad ? "← → 遗物　↑ ↓ 词条　X 重要程度　A 保存　B 取消" : "Enter 保存　Esc 取消";
}
bool RelicUI::OpenSaveOver(int h) {
    if (visible_ || saveOver_ || h < 0 || h >= kHeroCount) return false;
    saveOver_ = true;   // from here the toasts are the 天赋树 page's
    if (Bind()) Sync(true);
    hero_ = h;
    PlanNew();
    if (!planSaving_) { saveOver_ = false; return false; }
    return true;
}
void RelicUI::FrameOver(const UiInput& raw, float dt, ImDrawList* dl, ImVec2 screen) {
    if (!saveOver_) return;
    dt = std::min(dt, .1f); time_ += dt; dt_ = dt;
    Sync(false);
    Begin(dl, sp_, screen);
    UiInput in = raw;
    const ImVec2 last = mouse_;
    mouse_ = debugMouse_.x >= 0 ? debugMouse_ : ToVirtual(in.mouse);
    if (in.mouseMoved && std::abs(mouse_.x - last.x) < .5f && std::abs(mouse_.y - last.y) < .5f) in.mouseMoved = false;
    if (in.up || in.down || in.left || in.right || in.confirm || in.back) padHints_ = in.padActive;
    else if (in.mouseMoved || in.click || in.wheel) padHints_ = false;
    if (in.padActive) { padHints_ = true; padSony_ = in.padSony; }
    if (in.up || in.down || in.left || in.right || in.confirm || in.reset || in.padActive) keysLead_ = true;   // as Frame
    else if (in.mouseMoved || in.click || in.rclick || in.wheel) keysLead_ = false;
    if (keysLead_ && debugMouse_.x < 0) mouse_ = {-1e4f, -1e4f};
    if (planSaving_) InputPlanSave(in, mouse_);
    if (!planSaving_) { saveOver_ = false; return; }
    DrawPlanSave(1);
}
std::vector<plan::Listed> RelicUI::TreePlans(int h) {
    if (!plansRead_) PlanLoad();
    std::string reply;
    if (planGet_.Take(&reply) == 200) PlanTakeWeb(reply);   // the 网页 / 收藏 rows (an upload's answer stays for this page)
    PlanFetch();
    std::vector<plan::Listed> v;
    for (int i = 0; i < int(plans_.size()); ++i)
        if (plans_[i].hero == h && plans_[i].tree) v.push_back({plans_[i], PlanWeb(i) ? planWebCode_[i] : plan::Encode(plans_[i]), PlanWeb(i) ? int(planWeb_[i]) : 0});
    return v;
}
const char* RelicUI::PlanKeys(bool pad) const {
    if (planTo_) {
        const plan::Plan* p = const_cast<RelicUI*>(this)->PlanCur();
        if (p && p->Relics() && p->tree) return pad ? "← → 选择　↑ ↓ 遗物／天赋　A 套用　B 取消" : "← → 选择　↑ ↓ 遗物／天赋　Enter 套用　Q 取消";
        return pad ? "← → 选择　A 套用　B 取消" : "← → 选择　Enter 套用　Q 取消";
    }
    if (planDelArm_ >= 0) return pad ? "A 删除　B 取消" : "Enter 删除　Q 取消";
    if (planSaving_) return PlanSaveKeys(pad);
    if (planNaming_) return pad ? "A 确定　B 取消" : "Enter 确定　Esc 取消";
    // the pad's 复制 / 上传 / 删除 / 导入 keys are on their buttons (as the 装备 page's toolbar)
    if (PlanWeb(planSel_[hero_])) return pad ? "↑ ↓ 选择　A 套用　B 返回" : "↑ ↓ 选择　Enter 套用　Ctrl+C 复制　Ctrl+V 导入　Q 返回";
    return pad ? "↑ ↓ 选择　A 套用　B 返回" : "↑ ↓ 选择　Enter 套用　Ctrl+C 复制　Ctrl+V 导入　U 上传　F2 改名　Q 返回";
}

// ---------------------------------------------------------------- 套用到
namespace {
constexpr float kToW = 1180, kToX = (1920 - kToW) * .5f, kToPad = 50, kToGap = 10;   // 7 天赋 cards (5 预设)
constexpr float kToHead = 128, kToRowH = 34 + kCardH, kToRowGap = 20, kToFoot = 32 + 56 + 30;
constexpr float kToTile = 70, kToTileGap = 12, kToStrip = 18 + kToTile + 36;   //  换上: under the 器皿, a tile a socket and its tag
struct ToLay {
    int rows = 0, kind[2] = {};   // kind: 0 遗物 (the 器皿), 1 天赋
    bool strip = false;           // 换上 (the 遗物 row is there)
    float y = 0, h = 0;
    float RowY(int r) const { return y + kToHead + r * (kToRowH + kToRowGap) + (strip && r > 0 ? kToStrip : 0.f); }
    float TileY() const { return y + kToHead + kToRowH + 18; }   // the tiles' top
    float TileX(int s) const { return kToX + kToPad + 76 + s * (kToTile + kToTileGap) + (s == kCore ? 14.f : 0.f); }
};
ToLay PlanToLay(const plan::Plan& p) {
    ToLay L;
    if (p.Relics()) L.kind[L.rows++] = 0;
    if (p.tree) L.kind[L.rows++] = 1;
    L.strip = p.Relics();
    L.h = kToHead + L.rows * kToRowH + std::max(0, L.rows - 1) * kToRowGap + (L.strip ? kToStrip : 0.f) + kToFoot;
    L.y = std::round((1080 - L.h) * .5f);
    return L;
}
int ToCards(int kind) { return kind == 0 ? kVesselCount + 1 : yongye::kPresets + 2; }   // + 不套用 (and 当前 for 天赋)
float ToCardW(int kind) { const int n = ToCards(kind); return (kToW - 2 * kToPad - (n - 1) * kToGap) / n; }
float ToCardX(int kind, int k) { return kToX + kToPad + k * (ToCardW(kind) + kToGap); }
}  // namespace

void RelicUI::InputPlanTo(const UiInput& in, ImVec2 m) {
    planToT_ = std::min(1.f, planToT_ + dt_ / .16f);
    const plan::Plan* p = PlanCur();
    if (!p) { planTo_ = false; return; }
    const ToLay L = PlanToLay(*p);
    int* pick[2] = {&planToVessel_, &planToTree_};
    planToHover_ = -1; planToTile_ = -1;
    if (L.strip && planToVessel_ < kVesselCount)   // 换上: the tile under the mouse
        for (int s = 0; s < kSlots; ++s) if (Hit(m, L.TileX(s), L.TileY(), kToTile, kToTile)) planToTile_ = s;
    for (int r = 0; r < L.rows; ++r) {
        const int kind = L.kind[r];
        for (int k = 0; k < ToCards(kind); ++k) {
            if (!Hit(m, ToCardX(kind, k), L.RowY(r) + 34, ToCardW(kind), kCardH)) continue;
            planToHover_ = kind * 16 + k;
            if (in.click) { *pick[kind] = k; planToRow_ = kind; Emit(AbyssUiCue::Navigate); return; }
        }
    }
    const bool any = (p->Relics() && planToVessel_ < kVesselCount) || (p->tree && planToTree_ <= yongye::kPresets);
    const float bx = kToX + kToW * .5f, by = L.y + L.h - 86;
    if ((in.click && Hit(m, bx - 230, by, 200, 56)) || in.confirm) {
        if (!any) { Emit(AbyssUiCue::LayerLimit); return; }
        planTo_ = false;
        PlanApply(planToVessel_, planToTree_);
        return;
    }
    if ((in.click && Hit(m, bx + 30, by, 200, 56)) || in.back || in.keyEsc || in.rclick || (in.click && !Hit(m, kToX, L.y, kToW, L.h))) {
        planTo_ = false; Emit(AbyssUiCue::Cancel); return;
    }
    if ((in.up || in.down) && L.rows > 1) {
        const int to = L.kind[in.down ? 1 : 0];
        if (to != planToRow_) { planToRow_ = to; Emit(AbyssUiCue::Navigate); }
        return;
    }
    if (in.left || in.right) {
        const int kind = L.rows > 1 ? planToRow_ : L.kind[0];
        int& v = *pick[kind];
        const int to = std::clamp(v + (in.right ? 1 : -1), 0, ToCards(kind) - 1);
        if (to != v) { v = to; Emit(AbyssUiCue::Navigate); }
    }
}
// the 选角 cards (relic_view_tree.inc DrawViewPick): a 器皿 = its cup, name and which sockets hold a relic; a 天赋 = its name,
// points, the four branches' bar and what it picked. The chosen card: lit, the gold gem on its top edge.
void RelicUI::DrawPlanTo(float a0) {
    const plan::Plan* p = PlanCur();
    if (!p) return;
    const float a = Ease(planToT_) * a0;
    const ToLay L = PlanToLay(*p);
    const int h = hero_;
    Rect(0, 0, 1920, 1080, Tint(0, 0, 0, .45f * a));
    MistPanel(kToX, L.y, kToW, L.h, a, {170, 140, 255}, time_, 2.3f);
    TextMid(bold_, 28, kToX + kToW * .5f, L.y + 50, Alpha(C_TEXT, a), "套用方案", .5f);
    const float nw = std::min(kToW - 120, TextW(bold_, 24, p->name.c_str()));
    DrawPlayerName(p->name, kToX + (kToW - nw) * .5f, L.y + 92, 24, Alpha(C_GOLD, a), kToW - 120);
    const float pulse = .7f + .25f * std::sin(time_ * 3.2f);
    for (int r = 0; r < L.rows; ++r) {
        const int kind = L.kind[r], n = ToCards(kind), on = kind == 0 ? planToVessel_ : planToTree_;
        const float ry = L.RowY(r), w = ToCardW(kind), y = ry + 34;
        const bool focus = padHints_ && L.rows > 1 && planToRow_ == kind;   // the keys' row
        TextMid(bold_, 22, kToX + kToPad, ry + 12, focus ? Col(kCoreGold, a) : Alpha(C_TEXT, a), kind == 0 ? "遗物" : "天赋");
        for (int k = 0; k < n; ++k) {
            const float x = ToCardX(kind, k), cx = x + w * .5f;
            const bool cur = k == on, hov = planToHover_ == kind * 16 + k, lit = cur || hov;
            Rect(x, y, x + w, y + kCardH, Tint(12, 10, 22, (cur ? .9f : hov ? .84f : .58f) * a));
            if (cur) LitFrame(x, y, w, kCardH, Tint(255, 255, 255, (focus ? pulse : .95f) * a));
            else Bezel(x, y, w, kCardH, Tint(255, 255, 255, (hov ? .9f : .2f) * a));
            if (cur) { Glow(cx, y, 22, 10, kCoreGold, .3f * a); Diamond(cx, y, 5.5f, Col(kCoreGold, a)); }
            const float ta = (lit ? 1.f : .6f) * a;
            if (k == n - 1) { TextMid(cur ? bold_ : body_, 20, cx, y + kCardH * .5f, Alpha(lit ? C_TEXT : C_DIM, a), "不套用", .5f); continue; }
            if (kind == 0) {
                DrawVessel(h, k, cx, y + 31, 50, ta);
                DrawVesselName(h, k, cur ? bold_ : body_, 17, cx, y + 66, Alpha(lit ? C_TEXT : C_DIM, a), w - 12, .5f);
                float px = cx - 41;
                const float py = y + 86;
                for (int s = 0; s < 6; ++s) {
                    if (equip_[h][k][s] >= 0) Rect(px, py - 4, px + 8, py + 4, Col(kColorRgb[kAny], ta));
                    else Outline(px, py - 4, 8, 8, Col(kColorRgb[kAny], .5f * ta), 1.1f);
                    px += 11;
                }
                Diamond(px + 6, py, 5, Col(kCoreGold, (equip_[h][k][kCore] >= 0 ? 1.f : .22f) * ta));
                continue;
            }
            const yongye::Build* b = !yy_ ? nullptr : k == 0 ? &yy_->progress.build[h] : yy_->presets[h][k - 1].used ? &yy_->presets[h][k - 1].build : nullptr;
            if (k == 0) TextMid(cur ? bold_ : body_, 20, x + 14, y + 24, Alpha(lit ? C_TEXT : C_DIM, a), "当前");
            else DrawTreePresetName(h, k - 1, cur ? bold_ : body_, 20, x + 14, y + 24, Alpha(lit ? C_TEXT : C_DIM, a), w - 34 - (b ? TextW(body_, 17, "99 点") : 0.f));
            int pts[4] = {}, total = 0;
            if (b) for (int br = 0; br < 4; ++br) total += pts[br] = BranchPts(h, *b, br);
            if (!total) { TextMid(body_, 17, cx, y + 62, Alpha(C_DIM, .7f * a), "空", .5f); continue; }
            char t[16]; sprintf_s(t, "%d 点", total);
            TextMid(body_, 17, x + w - 12, y + 24, Alpha(lit ? C_GOLD : C_DIM, a), t, 1);
            const float bx0 = x + 14, bx1 = x + w - 14, by = y + 46;
            Rect(bx0, by, bx1, by + 5, Tint(40, 36, 60, .8f * a));
            float bx = bx0;
            for (int br = 0; br < 4; ++br) {
                const float bw = (bx1 - bx0) * pts[br] / total;
                if (bw > 0) Rect(bx, by, bx + bw - (bw > 3 ? 1.5f : 0), by + 5, Col(kArmRgb[br], .9f * ta));
                bx += bw;
            }
            TextMid(body_, 16, x + 14, y + 74, Alpha(C_TEXT, .8f * ta), Clip(body_, 16, PickedLine(h, *b).c_str(), w - 26).c_str());
        }
    }
    if (L.strip) {   // 换上: what each socket of the chosen 器皿 gets (一致 / 相近), or 缺少 (it keeps its own, dim); not planned: dim
        const bool off = planToVessel_ >= kVesselCount;
        const int v = off ? std::clamp(vessel_[h], 0, kVesselCount - 1) : planToVessel_;
        const plan::Fill& f = PlanToFill();
        const float ty = L.TileY(), tcy = ty + kToTile * .5f;
        TextMid(body_, 20, kToX + kToPad, tcy, Alpha(C_DIM, (off ? .5f : 1.f) * a), "换上");
        for (int s = 0; s < kSlots; ++s) {
            const float tx = L.TileX(s), cx = tx + kToTile * .5f;
            const bool planned = p->relic[s].on, hov = s == planToTile_;
            const int g = off ? -1 : IndexOf(relics_, f.uid[s]);
            const int e = g >= 0 ? g : equip_[h][v][s];
            Rect(tx, ty, tx + kToTile, ty + kToTile, Tint(10, 9, 18, (hov ? .92f : .75f) * a));
            Bezel(tx, ty, kToTile, kToTile, s == kCore ? Col(kCoreGold, (hov ? .9f : .45f) * a) : Tint(255, 255, 255, (hov ? .9f : .18f) * a));
            if (e >= 0 && e < int(relics_.size())) DrawRelicIcon(relics_[size_t(e)], cx, tcy, kToTile - 10, (g >= 0 ? 1.f : .28f) * (off ? .5f : 1.f) * a);
            if (off || !planned) continue;
            int n = 0, full = 0;
            for (int i = 0; i < 3; ++i) {
                const bool line = s == kCore ? p->relic[s].rec.tune[i] >= 0 : p->relic[s].rec.line[i] >= 0;
                if (!line || !p->relic[s].imp[i]) continue;
                ++n; full += f.cover[s][i] == plan::CoverFull;
            }
            const float tagY = ty + kToTile + 18;
            if (g < 0) TextMid(body_, 18, cx, tagY, Alpha(C_COST, a), "缺少", .5f);
            else if (full == n) {
                const float tw = TextW(body_, 18, "一致");
                Check(cx - (tw + 18) * .5f, tagY + 3, 11, Alpha(C_BOOST, a));
                TextMid(body_, 18, cx - (tw + 18) * .5f + 18, tagY, Alpha(C_BOOST, a), "一致");
            } else TextMid(body_, 18, cx, tagY, Alpha(C_GOLD, a), "相近", .5f);
        }
    }
    const bool any = (p->Relics() && planToVessel_ < kVesselCount) || (p->tree && planToTree_ <= yongye::kPresets);
    const float bx = kToX + kToW * .5f, by = L.y + L.h - 86;
    Button(bold_, bx - 230, by, 200, 56, "套用", mouse_, a, any ? C_GOLD : C_DIM, false, -1, padHints_ ? nullptr : "Enter");
    Button(bold_, bx + 30, by, 200, 56, "取消", mouse_, a, C_GOLD, false, -1, padHints_ ? nullptr : "Q");
    if (L.strip && planToTile_ >= 0 && p->relic[planToTile_].on) DrawPlanToTip(a, planToTile_, L.TileX(planToTile_) + kToTile * .5f, L.TileY() + kToTile + 44);
}
const plan::Fill& RelicUI::PlanToFill() {
    if (planToFillV_ != planToVessel_ || planToFillSeq_ != seq_) {
        planToFillV_ = planToVessel_; planToFillSeq_ = seq_;
        planToFill_ = planToVessel_ < kVesselCount ? PlanSolve(planToVessel_) : plan::Fill{};
    }
    return planToFill_;
}
// 换上's tile under the mouse: the planned relic and its lines (held or not), then what goes in (or that the socket keeps its own)
void RelicUI::DrawPlanToTip(float a, int s, float cx, float top) {
    const plan::Plan* p = PlanCur();
    if (!p) return;
    const plan::PRelic& pr = p->relic[s];
    const Relic& r = planRel_[s];
    const bool core = s == kCore;
    const plan::Fill& f = PlanToFill();
    int rows = 0;
    for (int i = 0; i < 3; ++i) rows += core ? pr.rec.tune[i] >= 0 : pr.rec.line[i] >= 0;
    const float w = 760, h = float(104 + std::max(rows, 1) * 42 + 66);
    const float x = std::clamp(cx - w * .5f, kToX + 16, kToX + kToW - 16 - w), y = top;
    Rect(x + 6, y + 6, x + w - 6, y + h - 6, Tint(6, 6, 14, .96f * a));
    Panel(x, y, w, h, a, 1);
    DrawRelicIcon(r, x + 58, y + 52, 58, a);
    Text(bold_, 23, x + 104, y + 22, core ? Col(kCoreGold, a) : Alpha(C_TEXT, a), core ? "核心遗物" : RelicName(r).c_str());
    Text(body_, 19, x + 104, y + 54, Alpha(C_DIM, a), "方案中的遗物");
    if (!core) Text(bold_, 22, x + w - 36, y + 22, Col(GradeRgb(pr.rec.grade), a), GradeText(pr.rec.grade).c_str(), 1);
    DrawPlanLines(pr, s, &f, x, y + 98, w, 42, a);
    const float fy = y + h - 40;
    Rect(x + 28, fy - 26, x + w - 28, fy - 25, Tint(255, 255, 255, .1f * a));
    const int g = IndexOf(relics_, f.uid[s]);
    if (g >= 0) {
        const Relic& mine = relics_[size_t(g)];
        TextMid(body_, 20, x + 40, fy, Alpha(C_DIM, a), "换上");
        const float nx = x + 40 + TextW(body_, 20, "换上") + 14;
        DrawRelicIcon(mine, nx + 14, fy, 30, a);
        const std::string nm = mine.IsCore() ? std::string("核心遗物") : RelicName(mine);
        TextMid(bold_, 20, nx + 38, fy, Alpha(C_TEXT, a), nm.c_str());
        if (!mine.IsCore()) TextMid(bold_, 20, nx + 38 + TextW(bold_, 20, nm.c_str()) + 14, fy, Col(GradeRgb(mine.grade), a), GradeText(mine.grade).c_str());
    } else TextMid(body_, 20, x + 40, fy, Alpha(C_COST, a), "缺少，保留原有遗物");
}

// ---------------------------------------------------------------- preview
void RelicUI::DebugPlans(const std::vector<std::string>& codes, int sel, const std::string& web) {
    plansRead_ = true;
    plans_.clear();
    for (const auto& c : codes) { plan::Plan p; if (plan::Decode(c, p).ok) plans_.push_back(p); }
    planWeb_.assign(plans_.size(), 0);
    planWebCode_.assign(plans_.size(), std::string());
    if (!web.empty()) PlanTakeWeb(web);
    planNoFetch_ = true;   // no fetch from the preview
    DebugTab(5);
    const auto rows = PlanRows();
    planSel_[hero_] = sel >= 0 && sel < int(rows.size()) ? rows[sel] : rows.empty() ? -1 : rows[0];
    PlanShow(-1);
    PlanRefill(true);
}
