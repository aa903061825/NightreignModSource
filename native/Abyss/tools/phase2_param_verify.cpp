// Production ParamPatcher executed over VirtualAlloc copies of the exact delivered PARAM members.
#include <windows.h>
#include "param_patch.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <array>
#include <vector>
#include <cstring>
#include <cmath>
#include <stdexcept>
#include <algorithm>
#include <map>
using namespace abyss;
static size_t checks=0;
static void Check(bool ok,const char* reason){++checks;if(!ok)throw std::runtime_error(reason);}
struct Image {
    std::vector<uint8_t> original; uint8_t* data=nullptr;
    ~Image(){if(data)VirtualFree(data,0,MEM_RELEASE);}
    void Load(const std::filesystem::path& path){
        std::ifstream in(path,std::ios::binary|std::ios::ate);
        if(!in)throw std::runtime_error("input PARAM missing");
        const auto count=in.tellg();if(count<=0)throw std::runtime_error("empty input PARAM");
        original.resize(size_t(count));in.seekg(0);in.read(reinterpret_cast<char*>(original.data()),count);
        Check(bool(in),"PARAM read failed");
        data=static_cast<uint8_t*>(VirtualAlloc(nullptr,original.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        Check(data!=nullptr,"allocation failed"); Reset();
    }
    void Reset(){memcpy(data,original.data(),original.size());}
    std::span<uint8_t> Span(){return {data,original.size()};}
    bool Restored()const{return memcmp(data,original.data(),original.size())==0;}
};
template<typename T> static T Get(const uint8_t* at,size_t offset){T value{};memcpy(&value,at+offset,sizeof value);return value;}
static size_t Offset(const uint8_t* data,int id){
    const uint16_t count=Get<uint16_t>(data,10);
    for(int i=0;i<count;++i){const size_t at=64+size_t(i)*24;if(Get<int32_t>(data,at)==id)return size_t(Get<uint64_t>(data,at+8));}
    throw std::runtime_error("expected row ID absent");
}
static size_t Occurrences(const uint8_t* data,int id){
    size_t found=0;const auto count=Get<uint16_t>(data,10);
    for(unsigned i=0;i<count;++i)if(Get<int32_t>(data,64+size_t(i)*24)==id)++found;
    return found;
}
static const uint8_t* Before(const Image& image,int id){return image.original.data()+Offset(image.original.data(),id);}
static const uint8_t* Current(const Image& image,int id){return image.data+Offset(image.data,id);}
template<typename T> static void Set(std::vector<uint8_t>& data,size_t offset,const T& value){Check(offset+sizeof value<=data.size(),"expected byte write bounds");memcpy(data.data()+offset,&value,sizeof value);}
static bool SameBytes(const Image& image,const std::vector<uint8_t>& bytes){return memcmp(image.data,bytes.data(),bytes.size())==0;}
int wmain(int argc,wchar_t** argv){try{
    Check(argc==2,"usage: AbyssPhase2ParamTests <raw-stage2>");
    std::array<Image,kManagedParamCount> images;
    std::array<std::span<uint8_t>,kManagedParamCount> spans;
    for(int t=0;t<kManagedParamCount;++t){images[t].Load(std::filesystem::path(argv[1])/(std::string(kManagedParamNames[t])+".param"));spans[t]=images[t].Span();}
    ParamPatcher patch;
    Check(patch.AttachAllForTest(spans),"six-table identity/anchor attach failed");
    for(uint32_t root:{kAbyssPurpleLot,kAbyssLevelLot,kAbyssRedChoiceLot}){
        Check(root!=0,"three-choice root missing");
        for(unsigned i=0;i<3;++i)Check(Occurrences(images[kRewardLots].data,int(root+i))==1,"choice chain must contain exactly three unique physical rows");
        Check(Occurrences(images[kRewardLots].data,int(root+3))==0,"choice factory must terminate after third physical row");
    }
    for(int id:{20000001,20000011}){
        const auto* raw=Before(images[kRewardLots],id);
        Check(Get<int32_t>(raw,kRedMarkerIdOffset)==kAbyssRedMarkerGoods&&kAbyssRedMarkerGoods!=0,"extra must directly generate the reserved serialized Goods");
        Check(Get<int32_t>(raw,kRedMarkerCategoryOffset)==1&&Get<uint8_t>(raw,kRedMarkerQuantityOffset)==1,"marker must be exactly one Goods");
        Check(Get<uint16_t>(raw,kLotWeightOffsets[4])==0,"marker is inert on disk");
    }
    Check(!patch.MurkProbeRequested()&&!patch.MurkProbeActive(),"probe must default off");
    // Red quota rows: the caps snapshot, plus rows added later (塔之镇) with the cap of a snapshot row of the same category (u8 at 11).
    std::vector<std::pair<int,uint16_t>> mutationRows;size_t addedMutationRows=0;
    {
        const auto* raw=images[kMutationCategory].original.data();
        std::map<uint8_t,uint16_t> capOf;std::map<int,uint16_t> known;
        for(const auto& row:kMutationCaps){capOf.emplace(Get<uint8_t>(Before(images[kMutationCategory],row.rowId),11),row.cap);known.emplace(row.rowId,row.cap);}
        for(const auto& [id,cap]:known)mutationRows.emplace_back(id,cap);
        const auto count=Get<uint16_t>(raw,10);
        for(unsigned i=0;i<count;++i){
            const int id=Get<int32_t>(raw,64+size_t(i)*24);
            if(known.count(id)||std::any_of(mutationRows.begin(),mutationRows.end(),[&](const auto& x){return x.first==id;}))continue;
            const auto cap=capOf.find(Get<uint8_t>(Before(images[kMutationCategory],id),11));
            if(cap!=capOf.end()){mutationRows.emplace_back(id,cap->second);++addedMutationRows;}
        }
    }
    auto verify=[&](const Layers& layers,bool probe){
        std::array<std::vector<uint8_t>,kManagedParamCount> expected;
        for(int t=kMutationCategory;t<kManagedParamCount;++t)expected[t]=images[t].original;
        const auto run=ScaleRun(layers);const auto tier=DifficultyLevel(layers);
        if(run.mutation*kRedMutationTestFactor!=1)for(const auto& [rowId,cap]:mutationRows)for(size_t field:kMutationCountOffsets){
            const auto base=Get<uint16_t>(Before(images[kMutationCategory],rowId),field);
            const auto value=uint16_t(std::min<double>(std::round(base*run.mutation*kRedMutationTestFactor),cap));
            Set(expected[kMutationCategory],Offset(expected[kMutationCategory].data(),rowId)+field,value);
        }
        for(const auto& lot:kRewardLotWeights)if(tier>=lot.minimumTier&&(!lot.redTestOnly||kRedRewardTests)){
            const auto at=Offset(expected[kRewardLots].data(),lot.rowId);
            for(size_t i=0;i<lot.weights.size();++i)Set(expected[kRewardLots],at+kLotWeightOffsets[i],lot.weights[i]);
            if(lot.rowId==20000001||lot.rowId==20000011){
                const std::array<uint16_t,8> guaranteed=kRedRewardTests?std::array<uint16_t,8>{0,0,0,0,1000,0,0,0}:std::array<uint16_t,8>{9700,0,0,0,300,0,0,0};
                for(size_t i=0;i<8;++i)Set(expected[kRewardLots],at+kLotWeightOffsets[i],guaranteed[i]);
            }
        }
        if(probe)for(int row:kMurkProbeRows){
            const auto at=Offset(expected[kSessionReward].data(),row);
            for(size_t i=0;i<std::size(kMurkFieldOffsets);++i){
                float value=Get<float>(expected[kSessionReward].data()+at,kMurkFieldOffsets[i])*kMurkProbePrimes[i];
                Set(expected[kSessionReward],at+kMurkFieldOffsets[i],value);
            }
        }
        for(int t=kMutationCategory;t<kManagedParamCount;++t)Check(SameBytes(images[t],expected[t]),"additional table differs beyond authorized fields");
        if(kRedRewardTests&&tier>=5)for(int id:{20000001,20000011}){
            const auto* actual=Current(images[kRewardLots],id);
            for(unsigned i=0;i<8;++i)Check(Get<uint16_t>(actual,kLotWeightOffsets[i])==(i==4?1000:0),"red test must guarantee one transport marker, independent of ability eligibility");
        }
        Check(patch.MurkProbeActive()==probe,"probe active-state mismatch");
        Check(patch.LastMemoryQueries()==kManagedParamCount,"transaction query count differs from table count");
    };
    auto restore=[&](){patch.Restore();Check(!patch.Applied()&&!patch.MurkProbeActive(),"restore state not cleared");for(const auto& x:images)Check(x.Restored(),"full-byte restore differs from exact input");};
    // Every reward threshold is reached using production DifficultyLevel, not a second tuning formula.
    std::array<Layers,6> tiers{};std::array<bool,6> found{};
    std::map<int,Layers> choices{{0,Layers{}}};
    for(size_t i=0;i<kOptionCount;++i){
        if(kOptions[i].difficultyWeight<=0)continue;
        const auto previous=choices;
        for(const auto& [points,layers]:previous)for(int n=1;n<=kOptions[i].cap;++n){
            auto next=layers;next[i]=uint8_t(n);choices.emplace(DifficultyPoints(next),next);
        }
    }
    for(const auto& [points,layers]:choices){const int tier=DifficultyLevel(layers);if(tier<=5&&!found[tier]){tiers[tier]=layers;found[tier]=true;}}
    for(int tier=0;tier<=5;++tier){Check(found[tier],"test could not construct tier");Check(patch.Apply(tiers[tier],false),"tier apply failed");verify(tiers[tier],false);restore();}
    for(int n=1;n<=kOptions[6].cap;++n){Layers layers{};layers[6]=uint8_t(n);Check(patch.Apply(layers,false),"mutation apply failed");verify(layers,false);restore();}
    Layers combined=tiers[5];combined[6]=kOptions[6].cap;combined[7]=1;
    Check(patch.Apply(combined,false),"combined apply failed");verify(combined,false);
    Check(patch.Apply(combined,true),"day change reapply failed");verify(combined,false);restore();
    // Option slot 7 is 天雷 (event + params): boss continuation rows stay byte-identical, native chains included.
    Layers chain{};chain[7]=1;Check(patch.Apply(chain,false),"chain-only apply failed");
    size_t positives=0;
    const uint16_t rows=Get<uint16_t>(images[kBossLotResults].original.data(),10);
    for(int i=0;i<rows;++i){const auto at=Get<uint64_t>(images[kBossLotResults].original.data(),64+size_t(i)*24+8);for(size_t field:kExtraBossOffsets){const auto old=Get<int16_t>(images[kBossLotResults].original.data()+at,field);if(old!=-1){++positives;Check(Get<int16_t>(images[kBossLotResults].data+at,field)==old,"native positive chain replaced");}}}
    Check(positives>0,"native positive witness missing");restore();
    for(int n=0;n<=kOptions[6].cap;++n){
        Layers red{};red[6]=uint8_t(n);
        Check(patch.BeforeNativeRoll(red,false),"red input missing at native roll");
        verify(red,false);restore();
    }
    // The native roll boundary must not fill an absent continuation either.
    Check(patch.BeforeNativeRoll(chain,false),"native roll could not rearm after menu rollback");
    verify(chain,false);
    for(const auto& slot:kBossContinuations){
        const size_t field=kExtraBossOffsets[slot.night-1];
        Check(Get<int16_t>(Current(images[kBossLotResults],slot.rowId),field)==Get<int16_t>(Before(images[kBossLotResults],slot.rowId),field),
            "天雷 changed a boss continuation row");
    }
    restore();
    Check(patch.BeforeNativeRoll(chain,true),"later-day native roll rearm failed");
    verify(chain,false);restore();
#if defined(ABYSS_TEST_PROBES)
    Check(patch.RequestMurkProbe(true),"test probe unavailable");
    Check(patch.Apply(combined,false),"probe apply failed");verify(combined,true);
    Check(patch.RequestMurkProbe(false),"cannot turn future probe off");
    Check(patch.Apply(combined,true),"latched probe day-change failed");verify(combined,true);restore();
    Check(patch.Apply(combined,false),"next run after probe failed");verify(combined,false);restore();
#else
    Check(!patch.RequestMurkProbe(true),"production build exposed test probe");
    Check(!patch.MurkProbeRequested(),"production probe request retained");
    Check(patch.Apply(combined,false),"production combined apply failed");verify(combined,false);restore();
#endif
    // Scope collision or stale memory must not cause blind restore over another owner's data.
    Check(patch.Apply(combined,false),"external-change setup failed");
    const auto at=Offset(images[kRewardLots].data,kRewardLotAnchors[0])+kLotWeightOffsets[0];
    const uint16_t foreign=1234;memcpy(images[kRewardLots].data+at,&foreign,sizeof foreign);
    Check(!patch.BeforeNativeRoll(combined,false),"native roll replay accepted foreign row collision");
    Check(patch.LastRestoreSkipped()==1,"foreign row was not isolated");
    patch.Restore();
    Check(Get<uint16_t>(images[kRewardLots].data,at)==foreign,"foreign write clobbered");
    for(auto& x:images)x.Reset();Check(patch.AttachAllForTest(spans),"cannot reattach clean inputs");
    Layers invalid{};invalid[0]=uint8_t(kOptions[0].cap+1);Check(!patch.Apply(invalid,false),"out-of-range layers accepted");
    for(const auto& x:images)Check(x.Restored(),"invalid selection wrote memory");
    // A map ItemLot of the same PARAM type cannot satisfy the private enemy lot anchors.
    const uint16_t lotCount=Get<uint16_t>(images[kRewardLots].data,10);bool changedAnchor=false;
    for(int i=0;i<lotCount;++i){const auto d=64+size_t(i)*24;if(Get<int32_t>(images[kRewardLots].data,d)==kRewardLotAnchors[0]){const int32_t missing=kRewardLotAnchors[0]-1;memcpy(images[kRewardLots].data+d,&missing,sizeof missing);changedAnchor=true;break;}}
    Check(changedAnchor,"anchor fixture missing");Check(!patch.AttachAllForTest(spans),"missing private lot anchor accepted");
    for(auto& x:images)x.Reset();Check(patch.AttachAllForTest(spans),"reattach after invalid identity failed");restore();
    std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"tables\":"<<kManagedParamCount<<",\"nativeContinuationSlotsPreserved\":"<<positives<<",\"mutationCases\":"<<int(kOptions[6].cap)<<",\"mutationRows\":"<<mutationRows.size()<<",\"addedMutationRows\":"<<addedMutationRows<<",\"rewardTiers\":6,\"gameLaunched\":false,\"networkUsed\":false,\"testProbeCompiled\":"
#if defined(ABYSS_TEST_PROBES)
        <<"true"
#else
        <<"false"
#endif
        <<"}\n";
    return 0;
}catch(const std::exception& e){std::cerr<<"PHASE2_PARAM_TEST_FAILED: "<<e.what()<<" after "<<checks<<" checks\n";return 1;}}
