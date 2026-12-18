// 记录 shows the expedition's gains and losses in 遗物 查看 (relic_view_record.inc, opened with L).
// Left here: the names. They are the game's (any character, not in our font subset), drawn by Windows into strips the host
// hands back (TakeRecordNameWants / SetRecordNameStrip); a name not back yet takes its room and draws nothing. 遗物 查看
// draws them through RecordNameOn.
float AbyssUI::RecordName(const char* n, float x, float cy, float px, ImU32 col, float maxW) {
    constexpr float kUiEmPerPx = 1000.f / 1437.f;   // Noto Serif SC: em / (ascender - descender), as ImGui sizes it
    if (!n || !*n) return 0;
    auto it = recNames_.find(std::string_view(n));
    if (it == recNames_.end()) { recNames_.emplace(n, NameStrip{}); recWant_.emplace_back(n); return 0; }
    const NameStrip& m = it->second;
    if (!m.tex || m.em <= 0) return 0;
    const float k = px * uitext::scale * kUiEmPerPx / m.em, w = (m.w - 4) * k, h = m.h * k;
    const float dots = w > maxW ? TextW(body_, px, "…") : 0, shown = std::max(0.f, std::min(w, maxW - dots));
    const float y0 = cy - h * .5f, x0 = x - 2 * k, du = (m.u1 - m.u0) / (m.w * k);
    const ImVec2 uv0{m.u0, m.v0}, uv1{m.u0 + (2 * k + shown) * du, m.v1};
    const float al = ((col >> 24) & 0xFF) / 255.f;
    g.dl->AddImage(m.tex, g.P(x0 + 1.5f, y0 + 2), g.P(x + shown + 1.5f, y0 + h + 2), uv0, uv1, Tint(0, 0, 0, .78f * al));
    g.dl->AddImage(m.tex, g.P(x0, y0), g.P(x + shown, y0 + h), uv0, uv1, col);
    if (dots > 0) TextMid(body_, px, x + shown, cy, col, "…");
    return shown + dots;
}
float AbyssUI::RecordNameOn(ImDrawList* dl, ImVec2 off, float s, const char* n, float x, float cy, float px, ImU32 col, float maxW) {
    const Ctx keep = g;
    g = {dl, sp_, off, s};
    const float w = RecordName(n, x, cy, px, col, maxW);
    g = keep;
    return w;
}
