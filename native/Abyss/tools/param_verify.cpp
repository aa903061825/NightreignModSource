#include "abyss_input.h"
#include "run_model_verify.h"
// Phase-1 adaptation of the author's native PARAM verifier.
// Actual decrypted frozen inputs only. No game process, no disk regulation writes.
#include <windows.h>
#include "param_patch.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <stdexcept>
#include <vector>
using namespace abyss;
using Bytes = std::vector<uint8_t>;
static void Check(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
template<class T> static T Read(const uint8_t* p) { T v; memcpy(&v,p,sizeof v); return v; }
template<class T> static void Put(uint8_t* p,T v) { memcpy(p,&v,sizeof v); }
static Bytes Load(const std::filesystem::path& path) {
    std::ifstream f(path,std::ios::binary);
    if (!f) throw std::runtime_error("cannot read actual input PARAM");
    return Bytes(std::istreambuf_iterator<char>(f), {});
}
struct Memory {
    uint8_t* p = nullptr; size_t n = 0;
    explicit Memory(const Bytes& bytes):n(bytes.size()) { p=(uint8_t*)VirtualAlloc(nullptr,n,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE); Check(p!=nullptr,"VirtualAlloc failed");memcpy(p,bytes.data(),n); }
    ~Memory(){if(p)VirtualFree(p,0,MEM_RELEASE);}
    Memory(const Memory&)=delete; Memory& operator=(const Memory&)=delete;
    std::span<uint8_t> Span(){return {p,n};}
    bool Equals(const Bytes& bytes)const{return n==bytes.size() && !memcmp(p,bytes.data(),n);}
};
struct Entry { int32_t id; uint32_t pad; uint64_t data,name; };
static std::map<int,size_t> Rows(const Bytes& b) {
    std::map<int,size_t> result;
    for(int i=0;i<Read<uint16_t>(b.data()+10);++i){const Entry e=Read<Entry>(b.data()+64+i*sizeof(Entry));Check(result.emplace(e.id,size_t(e.data)).second,"duplicate runtime row");}
    return result;
}
static Bytes Reference(const Bytes& original, const Bytes& corr, const Layers& layers, bool later) {
    Bytes expected=original;
    const auto sr=Rows(original), cr=Rows(corr);
    std::map<int,std::pair<int,int>> owners;
    for(auto [group,at]:cr){
        if(group==99000||group==99001||group==99002||group==99010)continue;  // player-side groups stay native
        int ids[std::size(kCorrectFieldOffsets)];
        for(size_t i=0;i<std::size(ids);++i)ids[i]=Read<int>(corr.data()+at+kCorrectFieldOffsets[i]);
        if(std::all_of(std::begin(ids),std::end(ids),[](int id){return id==-1;}))continue;
        for(int id:ids)owners.emplace(id,std::make_pair(group,ids[2]));
    }
    double hp=1,attack=1,tough=1,resist=1;
    for(size_t i=0;i<kOptionCount;++i){
        const auto& o=kOptions[i];
        if(o.period!=Period::AllDays && (later ? o.period!=Period::LaterDays : o.period!=Period::FirstDay))continue;
        const int n = layers[i];
        const int units = (o.effect==Effect::Health || o.effect==Effect::Attack) && n>50 ? 50+2*(n-50) : n;
        const double factor=1+o.perLayer*units;
        switch(o.effect){case Effect::Health:hp*=factor;break;case Effect::Attack:attack*=factor;break;case Effect::Toughness:tough/=factor;break;case Effect::Resistance:resist*=factor;break;}
    }
    auto scaled=[](uint8_t* p,const FloatField& field,double factor){const float original=Read<float>(p+field.offset);Put<float>(p+field.offset,float(double(original)*factor));};
    for(const auto& [target,owner]:owners){
        uint8_t* p=expected.data()+sr.at(target);
        memcpy(p,original.data()+sr.at(owner.second),kParamRowSize[kSpEffect]);
        scaled(p,kHealthField,hp);scaled(p,kToughnessField,tough);scaled(p,kSaReceiveField,tough);
        for(auto f:kAttackFields)scaled(p,f,attack);
        for(auto f:kResistanceFields){
            const float low=Read<float>(original.data()+sr.at(877001)+f.offset),high=Read<float>(original.data()+sr.at(877005)+f.offset);
            scaled(p,f,high>=low ? resist : 1/resist);
        }
    }
    return expected;
}
static Bytes Expanded(const Bytes& raw) {
    const int count=Read<uint16_t>(raw.data()+10);
    const size_t first=Read<uint64_t>(raw.data()+0x48),oldType=Read<uint64_t>(raw.data()+0x10);
    const size_t width=kParamRowSize[kSpEffect],delta=sizeof(Entry)+width;
    Check(count<65535,"fixture row count overflow");
    Bytes result(raw.size()+delta);
    memcpy(result.data(),raw.data(),64);
    Put<uint16_t>(result.data()+10,uint16_t(count+1));
    Put<uint32_t>(result.data(),Read<uint32_t>(raw.data())+uint32_t(delta));
    Put<uint64_t>(result.data()+0x10,oldType+delta);
    Put<uint64_t>(result.data()+0x30,first+sizeof(Entry));
    int last=0;
    for(int i=0;i<count;++i){Entry e=Read<Entry>(raw.data()+64+i*sizeof(Entry));last=e.id;e.data+=sizeof(Entry);if(e.name)e.name+=delta;Put<Entry>(result.data()+64+i*sizeof(Entry),e);}
    Check(last<INT_MAX,"fixture ID overflow");
    Put<Entry>(result.data()+64+count*sizeof(Entry),Entry{last+1,0,first+sizeof(Entry)+size_t(count)*width,0});
    memcpy(result.data()+first+sizeof(Entry),raw.data()+first,size_t(count)*width);
    memcpy(result.data()+first+sizeof(Entry)+size_t(count)*width,raw.data()+first,width);
    memcpy(result.data()+oldType+delta,raw.data()+oldType,raw.size()-oldType);
    return result;
}
int wmain(int argc,wchar_t** argv){
    try{
        Check(argc>=2,"usage: param_verify <actual-raw-param-directory>");
        const auto input=std::filesystem::path(argv[1]);
        const Bytes original=Load(input/L"SpEffectParam.param"),correct=Load(input/L"ChaosMatchingCorrectParam.param");
        Memory sp(original),corr(correct);
        ParamPatcher patch;
        Check(patch.AttachForTest(sp.Span(),corr.Span()),patch.Report().c_str());
        const PanelStats baseline=patch.Baseline();
        Check(baseline.ready && baseline.sourceRow==877003,"runtime group 7700 baseline not captured");
        int cases=0;
        for(int n:{0,1,3,5,49,50,51,63,64,99,100}){
            Layers layers{};for(size_t i=0;i<kOptionCount;++i)layers[i]=int8_t(std::min<int>(n,kOptions[i].cap));
            for(bool later:{false,true}){
                Check(patch.Apply(layers,later),patch.Report().c_str());
                const Bytes expected=Reference(original,correct,layers,later);
                Check(sp.Equals(expected),"whole PARAM differs from independent reference plan");
                Check(corr.Equals(correct),"correction table was modified");
                Check(patch.LastMemoryQueries()==kParamCount,"memory protection queried per row instead of per table");
                const auto panel=ScalePanel(baseline,layers,later),actual=patch.ActualWritten();
                Check(std::abs(actual.health-panel.health)<1e-4 && std::abs(actual.attack[0]-panel.attack[0])<1e-4,"panel health/attack do not reflect written fields");
                Check(std::abs(actual.toughness-panel.toughness)<1e-5,"panel toughness mismatch");
                for(size_t j=0;j<panel.resistance.size();++j)Check(std::abs(actual.resistance[j]-panel.resistance[j])<1e-5,"panel resistance mismatch");
                Check(patch.Apply(layers,later),"repeated apply failed");
                Check(sp.Equals(expected),"repeated apply compounded a multiplier");
                ++cases;
            }
            patch.Restore();Check(sp.Equals(original)&&corr.Equals(correct),"byte-exact restore failed");
        }
        for(size_t option=0;option<kOptionCount;++option){
            Layers layers{};layers[option]=int8_t(std::min<int>(5,kOptions[option].cap));
            for(bool later:{false,true}){
                Check(patch.Apply(layers,later),patch.Report().c_str());
                Check(sp.Equals(Reference(original,correct,layers,later)),"individual option changed wrong period or fields");
                ++cases;
            }
            patch.Restore();Check(sp.Equals(original),"individual option restore failed");
        }
        // Force a shared target with different depth-3 sources; smallest group owns it.
        Bytes shared=correct;
        const auto groups=Rows(correct);
        int firstSource=-1,firstTarget=-1;size_t secondAt=0;
        for(auto [id,at]:groups){int source=Read<int>(correct.data()+at+kCorrectFieldOffsets[2]);if(source<0)continue;if(firstSource<0){firstSource=source;firstTarget=Read<int>(correct.data()+at);}else if(source!=firstSource){secondAt=at;break;}}
        Check(secondAt!=0,"no distinct correction groups for conflict fixture");
        Put<int>(shared.data()+secondAt+kCorrectFieldOffsets[0],firstTarget);
        memcpy(corr.p,shared.data(),shared.size());
        Check(patch.AttachForTest(sp.Span(),corr.Span()),"cannot attach shared-reference fixture");
        Layers five{};for(size_t i=0;i<kOptionCount;++i)five[i]=int8_t(std::min<int>(5,kOptions[i].cap));
        Check(patch.Apply(five,true) && patch.SharedSourceConflicts()>0,"shared source conflict not diagnosed");
        Check(sp.Equals(Reference(original,shared,five,true)),"shared target did not choose lowest group");
        patch.Restore();Check(sp.Equals(original)&&corr.Equals(shared),"shared reference restore mismatch");memcpy(corr.p,correct.data(),correct.size());
        // Header count / variable string/data offsets differ; the same engine must locate it.
        const Bytes expanded=Expanded(original);Memory grown(expanded);
        Check(patch.AttachForTest(grown.Span(),corr.Span()),"dynamic row count/string offset fixture rejected");
        Check(patch.Apply(five,false),patch.Report().c_str());Check(grown.Equals(Reference(expanded,correct,five,false)),"dynamic fixture writes mismatch");
        patch.Restore();Check(grown.Equals(expanded),"dynamic fixture did not restore exactly");
        // Invalid live identity must be retired rather than restored into another allocation.
        Check(patch.AttachForTest(sp.Span(),corr.Span()) && patch.Apply(five,false),"cannot arm retirement fixture");
        sp.p[0x20]^=1;Bytes beforeRetire(sp.p,sp.p+sp.n);patch.Restore();
        Check(patch.LastRestoreSkipped()>0 && sp.Equals(beforeRetire),"retired PARAM identity was written");
        memcpy(sp.p,original.data(),original.size());
        Check(patch.AttachForTest(sp.Span(),corr.Span()) && patch.Apply(five,false),"cannot arm foreign-row fixture");
        const size_t foreign=Rows(original).at(877001);sp.p[foreign+kHealthField.offset]^=1;
        Bytes foreignRow(sp.p+foreign,sp.p+foreign+kParamRowSize[kSpEffect]);patch.Restore();
        Check(patch.LastRestoreSkipped()==1 && !memcmp(sp.p+foreign,foreignRow.data(),foreignRow.size()),"foreign row modification was overwritten");
        memcpy(sp.p,original.data(),original.size());
        Check(patch.AttachForTest(sp.Span(),corr.Span()),"cannot reset after foreign row");
        // Invalid type, directory order and stride are refused before any writes.
        size_t type=Read<uint64_t>(sp.p+0x10);sp.p[type]='X';Check(!patch.AttachForTest(sp.Span(),corr.Span()),"wrong PARAM type accepted");memcpy(sp.p,original.data(),original.size());
        Put<int>(sp.p+64,INT_MAX);Check(!patch.AttachForTest(sp.Span(),corr.Span()),"unsorted directory accepted");memcpy(sp.p,original.data(),original.size());
        Put<uint64_t>(sp.p+0x48,Read<uint64_t>(sp.p+0x48)+4);Check(!patch.AttachForTest(sp.Span(),corr.Span()),"inconsistent row stride accepted");memcpy(sp.p,original.data(),original.size());
        Check(patch.AttachForTest(sp.Span(),corr.Span()),"cannot reset invalid fixtures");
        const int runModelChecks=VerifyRunModel();
        int protocolCases=0;
        for(int n:{-10,-1,0,1,5,49,50,63,64,100})for(bool mode:{false,true}){Layers in{},out{};for(size_t i=0;i<kOptionCount;++i)in[i]=int8_t(std::clamp(n,MinLayer(i),MaxLayer(i)));bool decodedMode=!mode;Check(DecodeLayers(EncodeLayers(mode,in),decodedMode,out)&&out==in&&decodedMode==mode,"protocol roundtrip failed");++protocolCases;}
        for(size_t i=0;i<kFieldOptionCount;++i){Layers out{};bool mode=false;LayerPacket bad{};for(int bit=0;bit<kProtocolBitsPerOption;++bit)bad[1+i*kProtocolBitsPerOption+bit]=1;
            if(MaxLayer(i)-MinLayer(i)<63)Check(!DecodeLayers(bad,mode,out),"out-of-range protocol layer accepted");
            else Check(DecodeLayers(bad,mode,out)&&out[i]==63,"original six-bit layer rejected");}
        for(int threshold:kDifficultyThresholds){Check(DifficultyLevel(threshold)==DifficultyLevel(threshold-1)+1,"difficulty threshold boundary failed");Check(NextDifficultyThreshold(threshold-1)==threshold,"next difficulty threshold failed");}
        Layers zero{},three{},maximum{};for(size_t i=0;i<kOptionCount;++i)three[i]=int8_t(std::min<int>(3,kOptions[i].cap));for(size_t i=0;i<kOptionCount;++i)maximum[i]=int8_t(kOptions[i].cap);
        int maxPoints=0;double maxReward=1;for(size_t i=0;i<kOptionCount;++i){maxPoints+=MaxLayer(i)*kOptions[i].difficultyWeight;maxReward+=kOptions[i].reward;}
        Check(DifficultyLevel(zero)==0 && DifficultyLevel(three)==5 && DifficultyPoints(maximum)==maxPoints && NextDifficultyThreshold(300)==320,"difficulty all-zero/all-three/all-max failed");
        Check(WinPoints(zero)==100 && WinPoints(maximum)==uint64_t(std::llround(100*maxReward)),"point multiplier rounding failed");
        bool overflow=false;Check(AddPoints(UINT64_MAX-5,10,&overflow)==UINT64_MAX && overflow,"64-bit storage overflow guard failed");
        int inputChecks=0,buildupChecks=0;
        auto inputCheck=[&](bool ok,const char* what){Check(ok,what);++inputChecks;};
        LayerRepeat repeat;
        inputCheck(repeat.Tick(1,0,false,.1)==0,"repeat began on discrete press");
        for(int tick=1;tick<=14;++tick){
            const int expected=tick<4?0:(tick<14?1:5);
            inputCheck(repeat.Tick(1,0,false,.1)==expected,"0.4s delay / one second of repeat boundary failed");
        }
        inputCheck(repeat.Tick(0,0,false,.1)==0,"release did not reset repeat");
        inputCheck(repeat.Tick(-1,1,true,.1)==0,"direction/focus change did not reset repeat");
        for(int tick=1;tick<=4;++tick)inputCheck(repeat.Tick(-1,1,true,.1)==(tick<4?0:-5),"shift repeat is not five layers");
        inputCheck(repeat.Tick(-1,2,false,.1)==0,"focus change retained old repeat age");
        inputCheck(repeat.Tick(-1,2,false,-1)==0,"negative frame time accepted");
        for(int direction:{-1,1})for(int count:{0,5,50})for(bool later:{false,true}){
            PanelStats sample=baseline;
            for(size_t i=0;i<sample.resistance.size();++i){sample.resistance[i]=1.+i*.1;sample.resistanceDirection[i]=direction;}
            Layers selected{};for(size_t i=0;i<kOptionCount;++i)selected[i]=int8_t(std::min<int>(count,kOptions[i].cap));
            const auto before=BuildupRates(sample),after=BuildupRates(ScalePanel(sample,selected,later));
            const double factor=EffectFactor(Effect::Resistance,later,selected);
            for(size_t i=0;i<after.size();++i){Check(std::abs(after[i]-before[i]/factor)<1e-9,"buildup UI does not match field direction and selected layers");++buildupChecks;}
        }
        std::vector<double> milliseconds;
        for(int i=0;i<25;++i){auto begin=std::chrono::steady_clock::now();Check(patch.Apply(maximum,(i&1)!=0),"timing apply failed");milliseconds.push_back(std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-begin).count());}
        patch.Restore();Check(sp.Equals(original)&&corr.Equals(correct),"final byte equality failed");
        std::sort(milliseconds.begin(),milliseconds.end());
        std::cout<<"{\"status\":\"PASS\",\"runModelChecks\":"<<runModelChecks<<",\"actualParamCases\":"<<cases<<",\"protocolCases\":"<<protocolCases
          <<",\"dynamicLayout\":true,\"wholeParamByteRestore\":true,\"sharedSourcePriority\":true,\"retiredIdentityGuard\":true,\"foreignWriteGuard\":true,\"invalidLayoutRefusal\":true,\"memoryQueriesPerApply\":"<<kParamCount
          <<",\"applyMedianMs\":"<<milliseconds[milliseconds.size()/2]<<",\"applyP95Ms\":"<<milliseconds[23]
          <<",\"inputTimingChecks\":"<<inputChecks<<",\"panelBuildupChecks\":"<<buildupChecks
          <<",\"gameLaunched\":false,\"gameplayPassed\":false}"<<std::endl;
        return 0;
    }catch(const std::exception& e){std::cerr<<"FAILED: "<<e.what()<<std::endl;return 1;}
}
