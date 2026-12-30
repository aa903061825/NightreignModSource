// it is shown (筛选 applies, its order kept) and every 核心遗物, as plain text on the clipboard for an AI chat.
// - 词条 once each (how copies stack, its number at I..VI, its description), then the relics with their numbers.
// - Relics alike in every way are one row, ×N in front. A 装备中 one is what the hero's vessel in use holds.
// - Everything goes through abyss_i18n, so the text is in the interface's language.
namespace {
std::string ExTr(const char* s) {
    std::string t = abyss_i18n::Tr(s), out;
    for (char c : t) { if (c == '\r') continue; out += c == '\n' ? ' ' : c; }
    return out;
}
// a relic's line: its words and its number ("提升血量上限 +18%"; a pair of 能力值 says which is which). What the number is (每秒回血,
// 半径…) is said once, in 词条
std::string ExLine(int e, int grade) {
    const auto p = Pieces(e, grade);
    std::string s = ExTr(kEffects[e].text);
    for (const auto& q : p) if (q.num || p.size() > 2) s += " " + (q.num ? q.s : ExTr(q.s.c_str()));
    return s;
}
// one of a line's numbers at I..VI, as 图鉴 has it ("血量上限 I +6% II +10% …"; the same at every 品阶: once)
std::string ExRow(const char* label, const char* fmt, const float* v) {
    std::string s, first; bool same = true; int n = 0;
    for (int k = 0; k < kGrades; ++k) {
        if (v[k] == 0) { same = false; continue; }
        const std::string x = Fmt(fmt, v[k]);
        if (!n++) first = x; else same = same && x == first;
        s += std::string(" ") + kGradeName[k + 1] + " " + x;
    }
    return n ? ExTr(label) + (same ? " " + first : s) : std::string();
}
}  // namespace

std::string RelicUI::ExportText() const {
    const std::string sep = " | ", nl = "\r\n";
    std::vector<int> seen;                                   // the lines met, in the order met (a 自制 one has only its name)
    auto meet = [&](int e) { if (e > 0 && e < eCount && kEffects[e].line >= 0 && std::find(seen.begin(), seen.end(), e) == seen.end()) seen.push_back(e); };
    struct Row { std::string text; int n; };
    std::vector<Row> rows, cores;
    std::unordered_map<std::string, size_t> at[2];
    auto add = [&](int i, bool core) {
        const Relic& r = relics_[size_t(i)];
        std::string t = std::string(kGradeName[std::clamp(int(r.grade), 0, kGrades)]) + (core ? "" : " " + ExTr(kColorWord[r.color & 3]));
        if (core) t = ExTr(kEngines[r.core].name) + " " + t;
        else if (r.func > 0) { t += sep + ExLine(r.func, r.grade); meet(r.func); }
        for (int e : r.val) if (e >= 0) { t += sep + ExLine(e, r.grade); if (!core) meet(e); }
        std::string mark;
        auto tag = [&](bool on, const char* s) { if (on) mark += (mark.empty() ? "" : " ") + ExTr(s); };
        tag(SocketOf(i) >= 0, "装备中"); tag(r.fav, "喜爱"); tag(r.bad, "非常规"); tag(r.made, "自制");
        if (!mark.empty()) t += " [" + mark + "]";
        auto& list = core ? cores : rows;
        const auto it = at[core].find(t);
        if (it != at[core].end()) { ++list[it->second].n; return; }
        at[core][t] = list.size();
        list.push_back({t, 1});
    };
    for (int i : shown_) if (!relics_[size_t(i)].IsCore()) add(i, false);
    bool engine[kEngineCount] = {};
    for (int k = 0; k < kEngineCount; ++k)
        for (int i : CoreCopies(k)) if (!relics_[size_t(i)].IsBlank()) { add(i, true); engine[k] = true; }

    std::string out = ExTr("角色") + " " + ExTr(kHeroName[hero_]) + nl;
    out += ExTr("每个器皿可装备6件遗物和1件核心遗物") + nl;
    out += ExTr("不叠加的词条只计品阶最高的一件") + nl;
    out += nl + "# " + ExTr("词条") + nl;
    for (int e : seen) {
        const Effect& f = kEffects[e];
        const auto* L = &relic_cat_ui::kLine[f.line];
        out += "- " + ExTr(f.text);
        if (L->stack) {
            std::string s = StackWord(L->stack, f.fmt);
            if (L->stack == 2 && L->cap > 0) s += "，上限 " + Fmt(f.fmt ? f.fmt : "%g", L->cap);   // as 图鉴 says it
            out += sep + ExTr(s.c_str());
        }
        auto row = [&](const char* label, const char* fmt, const float* v) { if (const std::string s = ExRow(label, fmt, v); !s.empty()) out += sep + s; };
        if (f.fmt) {   // the rows 图鉴 shows (LineTable)
            row(L->label ? L->label : *f.tag && strcmp(f.tag, f.text) ? f.tag : "数值", f.fmt, f.v);
            if (f.kind == Kind::Stat && f.tag2) row(f.tag2, f.fmt, f.v2);
            for (unsigned i = 0; i < relic_cat_ui::kExtras; ++i)
                if (relic_cat_ui::kExtra[i].line == f.line) row(relic_cat_ui::kExtra[i].label, relic_cat_ui::kExtra[i].fmt, relic_cat_ui::kExtra[i].v);
        }
        for (unsigned i = 0; i < relic_cat_ui::kClasses; ++i)
            if (!strcmp(f.tag, relic_cat_ui::kClass[i].label)) { out += sep + ExTr(f.tag) + " = " + ExTr(relic_cat_ui::kClass[i].members); break; }
        if (L->desc && *L->desc) out += sep + ExTr(L->desc);
        out += nl;
    }
    auto list = [&](const char* title, const std::vector<Row>& v) {
        if (v.empty()) return;
        out += nl + "# " + ExTr(title) + nl;
        for (size_t k = 0; k < v.size(); ++k) out += std::to_string(k + 1) + ". " + (v[k].n > 1 ? "×" + std::to_string(v[k].n) + " " : "") + v[k].text + nl;
    };
    list("遗物", rows);
    list("核心遗物", cores);
    for (int k = 0; k < kEngineCount; ++k) {
        if (!engine[k]) continue;
        out += "- " + ExTr(kEngines[k].name);
        for (const char* s : {kEngines[k].boon, kEngines[k].boon2, kEngines[k].boon3, kEngines[k].bane}) if (s) out += sep + ExTr(s);
        out += nl;
    }
    return out;
}
void RelicUI::Export() {
    if (shown_.empty()) { Toast("没有符合条件的遗物", true); Emit(AbyssUiCue::LayerLimit); return; }
    const bool ok = ClipPut(ExportText());
    Toast(ok ? "已复制遗物列表" : "无法复制遗物列表", !ok);
    Emit(ok ? AbyssUiCue::Confirm : AbyssUiCue::LayerLimit);
}
