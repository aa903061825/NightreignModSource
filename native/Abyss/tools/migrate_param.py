"""Adapt the authorized author's PARAM engine; preserve its guarded copies and row journal."""
from pathlib import Path
import argparse, hashlib, json

NEW_ENGINE = r'''
struct ParsedParam { int rows; size_t firstData, dataEnd, typeOffset; };
// Only the NR wide PARAM container structure is fixed here. Type/name offsets,
// row counts and row addresses are always taken from a validated live header.
static bool ParseParam(uint8_t* p, size_t available, int t, ParsedParam& out) {
    __try {
        if (!p || t < 0 || t >= kParamCount || available < 0x58) return false;
        const uint16_t count = *(uint16_t*)(p + 0xA);
        const uint64_t type = *(uint64_t*)(p + 0x10);
        const uint32_t names = *(uint32_t*)p;
        const size_t directory = 0x40 + size_t(count) * sizeof(RowEntry);
        const size_t textLen = strlen(kParamType[t]) + 1;
        if (!count || directory > available || type < directory || type > available ||
            textLen > available - size_t(type) || names < directory || names > available ||
            memcmp(p + type, kParamType[t], textLen)) return false;
        const auto* rows = reinterpret_cast<const RowEntry*>(p + 0x40);
        const size_t dataEnd = std::min<size_t>(names, size_t(type));
        uint64_t first = rows[0].data;
        if (first < directory || first >= dataEnd) return false;
        for (int i = 0; i < count; ++i) {
            if (rows[i].data > dataEnd || kParamRowSize[t] > dataEnd - size_t(rows[i].data) ||
                rows[i].data != first + uint64_t(i) * kParamRowSize[t] ||
                (i && (int)rows[i].id <= (int)rows[i-1].id)) return false;
        }
        out = {int(count), size_t(first), dataEnd, size_t(type)};
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) { return false; }
}

// Like the author's scanner, one SEH frame per region and aligned heap steps.
// A directory-shaped header is required before touching the variable type string.
static int ScanRegion(uint8_t* begin, uint8_t* end, uint8_t** hits, int* kinds, const bool* need) {
    int n = 0;
    bool found[kParamCount]{};
    __try {
        for (uint8_t* p = begin; p + 0x58 <= end; p += 16) {
            const size_t remaining = size_t(end - p);
            const uint16_t count = *(uint16_t*)(p + 0xA);
            if (!count) continue;
            const size_t directory = 0x40 + size_t(count) * sizeof(RowEntry);
            const uint64_t first = *(uint64_t*)(p + 0x48);
            if (directory > remaining || first < directory || first > remaining || first - directory > 4096) continue;
            for (int t = 0; t < kParamCount; ++t) {
                if (!need[t] || found[t]) continue;
                ParsedParam parsed{};
                if (ParseParam(p, remaining, t, parsed)) {
                    hits[n] = p; kinds[n++] = t; found[t] = true;
                }
            }
            bool done = true;
            for (int t = 0; t < kParamCount; ++t) if (need[t] && !found[t]) done = false;
            if (done) break;
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {}
    return n;
}

bool ParamPatcher::AdoptTable(int param, uint8_t* base, size_t size) {
    ParsedParam p{};
    if (!ParseParam(base, size, param, p)) return false;
    Table tb;
    tb.base = base; tb.rows = p.rows; tb.rowSize = kParamRowSize[param];
    tb.firstData = p.firstData; tb.dataEnd = p.dataEnd; tb.typeOffset = p.typeOffset;
    tb.identity.resize(0x40 + size_t(tb.rows) * sizeof(RowEntry));
    if (!CopyBytes(tb.identity.data(), base, tb.identity.size())) return false;
    if (param == kSpEffect && (!tb.Row(877001) || !tb.Row(877005) || !tb.Row(7000))) return false;
    if (param == kChaosCorrect && !tb.Row(7700)) return false;
    tables_[param] = std::move(tb);
    return true;
}

bool ParamPatcher::RefreshTables() {
    lastQueries_ = 0;
    bool all = true;
    for (int t = 0; t < kParamCount; ++t) {
        auto& tb = tables_[t];
        tb.live = tb.writable = false;
        MEMORY_BASIC_INFORMATION mbi{};
        ParsedParam parsed{};
        bool exists = false;
        if (tb.base) {
            ++lastQueries_;
            if (VirtualQuery(tb.base, &mbi, sizeof mbi) && mbi.State == MEM_COMMIT && Readable(mbi.Protect)) {
                const uintptr_t end = uintptr_t(mbi.BaseAddress) + mbi.RegionSize;
                exists = uintptr_t(tb.base) < end && ParseParam(tb.base, end - uintptr_t(tb.base), t, parsed) &&
                    !tb.identity.empty() && EqualBytes(tb.base, tb.identity.data(), tb.identity.size());
                tb.writable = exists && !(mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) &&
                    (mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) &&
                    tb.dataEnd <= end - uintptr_t(tb.base);
            }
        }
        if (!exists) { tb = {}; all = false; }
        else tb.live = true;
    }
    located_ = all;
    if (!all) baseline_.ready = false;
    return all;
}

bool ParamPatcher::Locate() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    if (applied_) return located_;
    RefreshTables();
    int found = 0;
    for (const auto& tb : tables_) if (tb.base) ++found;
    struct Region { uint8_t* base; uint8_t* end; };
    std::vector<Region> regions;
    uint8_t* addr = nullptr;
    MEMORY_BASIC_INFORMATION mbi{};
    while (VirtualQuery(addr, &mbi, sizeof mbi)) {
        auto* end = (uint8_t*)mbi.BaseAddress + mbi.RegionSize;
        if (mbi.State == MEM_COMMIT && mbi.Type == MEM_PRIVATE && Readable(mbi.Protect) &&
            !(mbi.Protect & (PAGE_NOCACHE | PAGE_WRITECOMBINE)))
            regions.push_back({(uint8_t*)mbi.BaseAddress, end});
        if (end <= addr) break;
        addr = end;
    }
    for (auto it = regions.rbegin(); it != regions.rend() && found < kParamCount; ++it) {
        bool need[kParamCount];
        for (int t = 0; t < kParamCount; ++t) need[t] = !tables_[t].base;
        uint8_t* hits[kParamCount]{}; int kinds[kParamCount]{};
        const int n = ScanRegion(it->base, it->end, hits, kinds, need);
        for (int i = 0; i < n; ++i) {
            if (!tables_[kinds[i]].base && AdoptTable(kinds[i], hits[i], size_t(it->end-hits[i]))) ++found;
        }
    }
    const bool ok = RefreshTables() && CaptureBaseline();
    located_ = ok;
    char text[384];
    snprintf(text, sizeof text, "dynamic PARAM locate %d/%d; SpEffect=%p rows=%d; Correct=%p rows=%d; anchors=%s",
        found, kParamCount, tables_[kSpEffect].base, tables_[kSpEffect].rows,
        tables_[kChaosCorrect].base, tables_[kChaosCorrect].rows, ok ? "valid" : "pending");
    report_ = text;
    return ok;
}

bool ParamPatcher::AttachForTest(std::span<uint8_t> spEffect, std::span<uint8_t> correct) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Restore();
    for (auto& tb : tables_) tb = {};
    bool ok = AdoptTable(kSpEffect, spEffect.data(), spEffect.size()) &&
              AdoptTable(kChaosCorrect, correct.data(), correct.size()) && RefreshTables() && CaptureBaseline();
    located_ = ok;
    report_ = ok ? "actual input PARAMs attached and validated" : "invalid input PARAM structure/anchors";
    return ok;
}
'''

NEW_TAIL = r'''
// The author's whole-row journal and last-write comparison are retained. Retired
// allocations and rows changed by another owner are never restored blindly.
void ParamPatcher::RestoreOwned() {
    size_t restored = 0, skipped = 0;
    for (auto it = backups_.rbegin(); it != backups_.rend(); ++it) {
        const auto& tb = tables_[it->param];
        if (!tb.live || !tb.writable || !EqualBytes(tb.base, tb.identity.data(), 0x40) || !EqualBytes(it->at, it->written.data(), it->written.size()) ||
            !CopyBytes(it->at, it->bytes.data(), it->bytes.size())) { ++skipped; continue; }
        ++restored;
    }
    backups_.clear(); backupIndex_.clear();
    lastSkipped_ = skipped;
    applied_ = false; actual_.ready = false;
    char text[192];
    snprintf(text, sizeof text, "param restore: %zu rows restored, %zu retired/changed rows skipped; %zu memory queries",
        restored, skipped, lastQueries_);
    report_ = text;
}
void ParamPatcher::Restore() {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    RefreshTables();
    RestoreOwned();
}

static bool ReadFloat(const uint8_t* row, const FloatField& field, double& value) {
    float f = 0;
    if (!row || !CopyBytes(&f, row + field.offset, sizeof f) || !std::isfinite(f) || f < 0) return false;
    value = f;
    return true;
}
abyss::PanelStats ParamPatcher::ReadStats(int row) const {
    PanelStats result;
    result.sourceRow = row;
    const uint8_t* p = tables_[kSpEffect].Row(row);
    bool ok = ReadFloat(p, kHealthField, result.health) && ReadFloat(p, kToughnessField, result.toughness);
    for (size_t i = 0; i < result.attack.size(); ++i) ok = ReadFloat(p, kAttackFields[i], result.attack[i]) && ok;
    for (size_t i = 0; i < result.resistance.size(); ++i) {
        ok = ReadFloat(p, kResistanceFields[i], result.resistance[i]) && ok;
        result.resistanceDirection[i] = baseline_.resistanceDirection[i];
    }
    result.ready = ok && result.health > 0;
    return result;
}
bool ParamPatcher::CaptureBaseline() {
    int row = -1;
    const auto* correct = tables_[kChaosCorrect].Row(7700);
    if (!correct || !CopyBytes(&row, correct + kCorrectFieldOffsets[2], sizeof row)) return false;
    auto result = ReadStats(row);
    if (!result.ready) return false;
    for (size_t i = 0; i < result.resistance.size(); ++i) {
        double d1 = 0, d5 = 0;
        if (!ReadFloat(tables_[kSpEffect].Row(877001), kResistanceFields[i], d1) ||
            !ReadFloat(tables_[kSpEffect].Row(877005), kResistanceFields[i], d5)) return false;
        result.resistanceDirection[i] = d5 >= d1 ? 1 : -1;
    }
    baseline_ = result;
    return true;
}

bool ParamPatcher::Apply(const Layers& layers, bool laterDay) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    lastWrites_ = 0;
    if (!ValidLayers(layers)) { report_ = "refused: layer count outside tuning cap"; return false; }
    if (!RefreshTables()) { RestoreOwned(); report_ += "; locate fresh PARAM allocations"; return false; }
    RestoreOwned();
    if (lastSkipped_) { report_ += "; refused rearm after an external row change"; return false; }
    for (const auto& tb : tables_) if (!tb.writable) { report_ = "refused: PARAM table not writable"; return false; }
    if (!CaptureBaseline()) { report_ = "refused: invalid runtime representative baseline"; return false; }

    struct Owner { int group, source; };
    std::map<int, Owner> owners;
    std::map<int, std::vector<uint8_t>> sourceRows;
    conflictReport_.clear(); conflicts_ = 0;
    const auto& correct = tables_[kChaosCorrect];
    const auto& sp = tables_[kSpEffect];
    const auto* groups = reinterpret_cast<const RowEntry*>(correct.base + 0x40);
    for (int i = 0; i < correct.rows; ++i) {
        int ids[std::size(kCorrectFieldOffsets)]{};
        uint8_t* at = correct.base + groups[i].data;
        for (size_t j = 0; j < std::size(ids); ++j) {
            if (!CopyBytes(&ids[j], at + kCorrectFieldOffsets[j], sizeof(int))) {
                report_ = "refused: correction group has absent SpEffect reference"; return false;
            }
        }
        if (std::all_of(std::begin(ids), std::end(ids), [](int id) { return id == -1; })) continue;
        for (int id : ids) if (!sp.Row(id)) { report_ = "refused: active correction group has absent reference"; return false; }
        if (!sourceRows.count(ids[2])) {
            auto& bytes = sourceRows[ids[2]]; bytes.resize(sp.rowSize);
            if (!CopyBytes(bytes.data(), sp.Row(ids[2]), sp.rowSize)) { report_ = "source row retired"; return false; }
        }
        for (int target : ids) {
            const Owner owner{int(groups[i].id), ids[2]};
            auto [prior, inserted] = owners.emplace(target, owner);
            if (!inserted && prior->second.source != owner.source) {
                ++conflicts_;
                conflictReport_ += "target=" + std::to_string(target) + " chosenGroup=" + std::to_string(prior->second.group) +
                    " chosenSource=" + std::to_string(prior->second.source) + " rejectedGroup=" + std::to_string(owner.group) +
                    " rejectedSource=" + std::to_string(owner.source) + "\n";
            }
        }
    }
    struct Planned { uint8_t* at; std::vector<uint8_t> before, bytes; };
    std::vector<Planned> plan;
    plan.reserve(owners.size());
    const double health = EffectFactor(Effect::Health, laterDay, layers);
    const double attack = EffectFactor(Effect::Attack, laterDay, layers);
    const double toughness = 1.0 / EffectFactor(Effect::Toughness, laterDay, layers);
    const double resistance = EffectFactor(Effect::Resistance, laterDay, layers);
    auto scale = [](std::vector<uint8_t>& bytes, const FloatField& field, double factor) {
        double original = 0;
        if (field.offset + sizeof(float) > bytes.size() || !ReadFloat(bytes.data(), field, original)) return false;
        const double value = original * factor;
        if (!std::isfinite(value) || value > std::numeric_limits<float>::max()) return false;
        const float f = static_cast<float>(value);
        memcpy(bytes.data() + field.offset, &f, sizeof f);
        return true;
    };
    for (const auto& [target, owner] : owners) {
        Planned item{sp.Row(target), std::vector<uint8_t>(sp.rowSize), sourceRows.at(owner.source)};
        if (!item.at || !CopyBytes(item.before.data(), item.at, sp.rowSize)) { report_ = "target row retired"; return false; }
        bool ok = scale(item.bytes, kHealthField, health) && scale(item.bytes, kToughnessField, toughness);
        for (const auto& field : kAttackFields) ok = scale(item.bytes, field, attack) && ok;
        for (size_t i = 0; i < std::size(kResistanceFields); ++i)
            ok = scale(item.bytes, kResistanceFields[i], baseline_.resistanceDirection[i] >= 0 ? resistance : 1.0/resistance) && ok;
        if (!ok) { report_ = "refused: invalid/overflowing field before any mutation"; return false; }
        plan.push_back(std::move(item));
    }
    // Validate the full plan before writing, then check each target's preimage.
    for (const auto& item : plan) {
        if (!EqualBytes(item.at, item.before.data(), sp.rowSize) || !Write(kSpEffect, item.at, item.bytes.data(), sp.rowSize)) {
            RestoreOwned(); report_ += "; atomic apply rolled back after a changed target"; return false;
        }
    }
    lastWrites_ = backups_.size();
    actual_ = ReadStats(baseline_.sourceRow);
    if (!actual_.ready) { RestoreOwned(); report_ += "; actual field readback failed"; return false; }
    applied_ = true;
    char text[384];
    snprintf(text, sizeof text, "Abyss %s: %d correction groups, %zu unique targets, %zu journaled rows, %zu shared-source conflicts; %zu memory queries; actual HP=%.6g attack=%.6g tough=%.6g resist=%.6g",
        laterDay ? "day2+" : "day1", correct.rows, owners.size(), lastWrites_, conflicts_, lastQueries_,
        actual_.health, actual_.attack[0], actual_.toughness, actual_.resistance[0]);
    report_ = text;
    return true;
}
'''

def main():
    ap=argparse.ArgumentParser(); ap.add_argument('--author',type=Path,required=True);ap.add_argument('--work',type=Path,required=True);a=ap.parse_args()
    root=Path(__file__).resolve().parents[1]; original=(a.author/'src/param_patch.cpp').read_text(encoding='utf-8-sig')
    prefix=original[:original.index('// A matching type string alone is insufficient:')]
    for h in ('abyss_data.h','abyss_layout.h','abyss_rank.h'):
        prefix=prefix.replace('#include "'+h+'"\n','')
    prefix=prefix.replace('#include <random>','#include <map>\n#include <cmath>\n#include <limits>')
    start=original.index('bool ParamPatcher::Write(');end=original.index('// Undo owned rows;',start)
    writer=original[start:end].replace('kParamStrOff[param]','tb.dataEnd')
    writer=writer.replace('param, rewardTag_}', 'param}')
    writer=writer.replace(' || backup->reward != rewardTag_', '')
    assert 'rewardTag_' not in writer and 'kParamStrOff' not in writer
    result=prefix+NEW_ENGINE+'\n'+writer+NEW_TAIL
    for forbidden in ('ApplyChainPlan','kRowCopies','kFieldPatches','kAsceticBit','kTalismanPool','rewardTag_'):
        assert forbidden not in result
    dest=root/'src/param_patch.cpp';dest.write_text(result,encoding='utf-8')
    proof={'author':str(a.author/'src/param_patch.cpp'),'authorSha256':hashlib.sha256(original.encode()).hexdigest(),
           'output':str(dest),'outputSha256':hashlib.sha256(result.encode()).hexdigest(),
           'preserved':['SEH guarded row lookup','Readable/WritableRange protection checks','CopyBytes/EqualBytes',
                        'whole-row last-write journal','preimage comparison','retired allocation skip'],
           'changed':['dynamic PARAM validation','XML field offsets','single per-table memory query','all correction groups',
                      'deterministic source conflict owner','tuning-driven two-period application','offline attachment']}
    (a.work/'param-port-provenance.json').write_text(json.dumps(proof,indent=2),encoding='utf-8')
    print('PARAM_PORT_OK bytes='+str(len(result.encode())))
if __name__=='__main__':main()
