// Additional run-scoped tables share ParamPatcher's validated allocation identities,
// transaction lock, whole-row journal and last-write-aware restoration.
bool ParamPatcher::AttachAllForTest(std::span<std::span<uint8_t>> inputs) {
    std::lock_guard<std::recursive_mutex> lock(mutex_);
    Restore();
    activeTableCount_ = kManagedParamCount;
    for (auto& tb : tables_) tb = {};
    bool ok = inputs.size() == kManagedParamCount;
    if (ok) for (int t = 0; t < kManagedParamCount; ++t)
        ok = AdoptTable(t, inputs[t].data(), inputs[t].size()) && ok;
    ok = ok && RefreshTables() && CaptureBaseline();
    located_ = ok;
    report_ = ok ? "all six actual PARAM tables attached" : "phase2 PARAM structure/anchor mismatch";
    return ok;
}

// ChaosMatchingMutationCategoryParam unk_02d (u8) = the mutation category; rows of one category share a cap.
inline constexpr size_t kMutationCategoryIdOffset = 11;
static_assert(kManagedParamRowSize[kMutationCategory] == 20, "mutation category row layout changed");

// The red quota rows to scale: every row of the caps snapshot (all must exist), then rows added
// after it (塔之镇's 1006/1056/1106/1166/1216/1266 copy Noklateo's rows for its own terrain) with
// the cap of a snapshot row of the same category. A row of a category the snapshot lacks stays native.
bool ParamPatcher::MutationTargets(std::vector<MutationTarget>& out) const {
    out.clear();
    const auto& table = tables_[kMutationCategory];
    if (!table.base) return false;
    std::map<uint8_t, uint16_t> capOf;
    std::set<int> seen;
    for (const auto& c : kMutationCaps) {
        const uint8_t* at = table.Row(c.rowId);
        uint8_t category = 0;
        if (!at || !CopyBytes(&category, at + kMutationCategoryIdOffset, sizeof category)) return false;
        capOf.emplace(category, c.cap);
        if (seen.insert(c.rowId).second) out.push_back({c.rowId, c.cap});
    }
    const auto* rows = reinterpret_cast<const RowEntry*>(table.base + 0x40);
    for (int i = 0; i < table.rows; ++i) {
        const int id = int(rows[i].id);
        if (seen.count(id)) continue;
        const uint8_t* at = table.Row(id);
        uint8_t category = 0;
        if (!at || !CopyBytes(&category, at + kMutationCategoryIdOffset, sizeof category)) return false;
        const auto cap = capOf.find(category);
        if (cap == capOf.end()) continue;
        seen.insert(id);
        out.push_back({id, cap->second});
    }
    return true;
}

bool ParamPatcher::ApplyAdditional(const Layers& layers, bool murkProbe) {
    if (activeTableCount_ == kParamCount) return true; // legacy two-table fixture only
    if (activeTableCount_ != kManagedParamCount) return false;
    const auto run = ScaleRun(layers);
    const int tier = abyss_curse::Tier(layers, curse_);
    struct PlannedExtra {
        int table;
        uint8_t* at;
        std::vector<uint8_t> before, bytes;
    };
    std::vector<PlannedExtra> plan;
    std::map<std::pair<int,int>,size_t> indexes;
    auto row = [&](int t, int id) -> PlannedExtra* {
        const auto key = std::make_pair(t,id);
        auto found = indexes.find(key);
        if (found != indexes.end()) return &plan[found->second];
        const auto& table = tables_[t];
        uint8_t* at = table.Row(id);
        if (!at || !table.live || !table.writable) return nullptr;
        PlannedExtra p{t,at,std::vector<uint8_t>(table.rowSize),{}};
        if (!CopyBytes(p.before.data(),at,table.rowSize)) return nullptr;
        p.bytes = p.before;
        indexes[key] = plan.size(); plan.push_back(std::move(p));
        return &plan.back();
    };
    auto put = [](PlannedExtra& p,size_t offset,const auto& value) {
        if (offset > p.bytes.size() || sizeof(value) > p.bytes.size()-offset) return false;
        memcpy(p.bytes.data()+offset,&value,sizeof value); return true;
    };
    const double mutationFactor = run.mutation * kRedMutationTestFactor;
    if (mutationFactor != 1.0) {
        std::vector<MutationTarget> targets;
        if (!MutationTargets(targets)) return false;
        for (const auto& c : targets) {
            auto* p = row(kMutationCategory,c.rowId);
            if (!p) return false;
            for (size_t offset : kMutationCountOffsets) {
                uint16_t old = 0; memcpy(&old,p->bytes.data()+offset,sizeof old);
                const double value = std::round(double(old)*mutationFactor);
                if (!std::isfinite(value) || value < 0) return false;
                const uint16_t next = uint16_t(std::min<double>(value,c.cap));
                if (!put(*p,offset,next)) return false;
            }
        }
    }
    // Boss continuation rows are never written: 连战 is postponed and option slot 7 is 天雷 (event + params).
    for (const auto& lot : kRewardLotWeights) {
        if (tier < lot.minimumTier) continue;
        if (lot.redTestOnly && !kRedRewardTests) continue;
        auto* p = row(kRewardLots,lot.rowId);
        if (!p) return false;
        for (size_t i=0;i<lot.weights.size();++i)
            if (!put(*p,kLotWeightOffsets[i],lot.weights[i])) return false;
        if (lot.rowId == 20000001 || lot.rowId == 20000011) {
            // The ordinary extra is a receipt marker in this test. Candidate
            // generation belongs to the independent, local three-row service.
            // One nonempty result is required so each native recipient receives it.
            int32_t id=0, category=0; uint8_t quantity=0;
            memcpy(&id,p->bytes.data()+kRedMarkerIdOffset,sizeof id);
            memcpy(&category,p->bytes.data()+kRedMarkerCategoryOffset,sizeof category);
            memcpy(&quantity,p->bytes.data()+kRedMarkerQuantityOffset,sizeof quantity);
            if (!kAbyssRedMarkerGoods || id!=kAbyssRedMarkerGoods || category!=1 || quantity!=1) return false;
            const std::array<uint16_t,8> marker=kRedRewardTests ? std::array<uint16_t,8>{0,0,0,0,1000,0,0,0} : std::array<uint16_t,8>{9700,0,0,0,300,0,0,0};
            for (size_t i=0;i<marker.size();++i)
                if (!put(*p,kLotWeightOffsets[i],marker[i])) return false;
        }
    }
    if (murkProbe) {
#if defined(ABYSS_TEST_PROBES)
        for (int id : kMurkProbeRows) {
            auto* p = row(kSessionReward,id);
            if (!p) return false;
            for (size_t i=0;i<std::size(kMurkFieldOffsets);++i) {
                float old=0; memcpy(&old,p->bytes.data()+kMurkFieldOffsets[i],sizeof old);
                const double next=double(old)*kMurkProbePrimes[i];
                if (!std::isfinite(next) || std::abs(next)>std::numeric_limits<float>::max()) return false;
                const float value=float(next);
                if (!put(*p,kMurkFieldOffsets[i],value)) return false;
            }
        }
#else
        return false;
#endif
    }
    // All rows and values have been checked before touching the additional tables.
    const size_t beforeJournal = backups_.size();
    for (const auto& p : plan) {
        if (!EqualBytes(p.at,p.before.data(),p.before.size()) ||
            !Write(p.table,p.at,p.bytes.data(),p.bytes.size())) return false;
    }
    phase2Writes_ = backups_.size()-beforeJournal;
    murkActive_ = murkProbe;
    return true;
}
