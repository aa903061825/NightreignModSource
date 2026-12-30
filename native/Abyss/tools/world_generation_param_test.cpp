// The world-generation entry (abyss_world_generation.h -> ParamPatcher::ApplyForWorldGeneration)
// over VirtualAlloc copies of the six delivered PARAM tables; never attaches to a process.
// a rejoiner's world drew vanilla red-skin counts because its tables came back late.
#include <windows.h>
#include "param_patch.h"
#include <array>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <stdexcept>
#include <thread>
#include <vector>
using namespace abyss;
static size_t checks=0;
static void Check(bool ok,const char* reason){++checks;if(!ok)throw std::runtime_error(reason);}
struct Image {
    std::vector<uint8_t> original;uint8_t* data=nullptr;
    ~Image(){if(data)VirtualFree(data,0,MEM_RELEASE);}
    void Load(const std::filesystem::path& path){
        std::ifstream in(path,std::ios::binary|std::ios::ate);
        if(!in)throw std::runtime_error("input PARAM missing");
        const auto count=in.tellg();if(count<=0)throw std::runtime_error("empty input PARAM");
        original.resize(size_t(count));in.seekg(0);in.read(reinterpret_cast<char*>(original.data()),count);
        Check(bool(in),"PARAM read failed");
        data=static_cast<uint8_t*>(VirtualAlloc(nullptr,original.size(),MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
        Check(data!=nullptr,"allocation failed");Reset();
    }
    void Reset(){memcpy(data,original.data(),original.size());}
    std::span<uint8_t> Span(){return {data,original.size()};}
    bool Restored()const{return memcmp(data,original.data(),original.size())==0;}
};
struct Set {
    std::array<Image,kManagedParamCount> images;std::array<std::span<uint8_t>,kManagedParamCount> spans;
    explicit Set(const std::filesystem::path& root){
        for(int t=0;t<kManagedParamCount;++t){images[t].Load(root/(std::string(kManagedParamNames[t])+".param"));spans[t]=images[t].Span();}
    }
    bool Restored()const{for(const auto& i:images)if(!i.Restored())return false;return true;}
};
static bool SameTables(const Set& a,const Set& b){
    for(int t=0;t<kManagedParamCount;++t){
        if(a.images[t].original.size()!=b.images[t].original.size()||memcmp(a.images[t].data,b.images[t].data,a.images[t].original.size()))return false;
    }
    return true;
}
int wmain(int argc,wchar_t** argv){try{
    Check(argc==2,"usage: AbyssWorldGenerationTests <raw-stage2>");
    const std::filesystem::path root=argv[1];
    // Not located: the hook leaves the native path alone and says why.
    {ParamPatcher none;Layers layers{};layers[6]=2;
     Check(none.ApplyForWorldGeneration(layers,abyss_curse::Spec{},false,10)==ParamPatcher::NativeApply::Refused&&!none.Applied(),"unlocated tables applied");
     std::array<uint16_t,5> q{};Check(!none.MutationQuota(1000,q,10),"unlocated quota read");}
    Set world(root),reference(root);
    ParamPatcher patch,plain;
    Check(patch.AttachAllForTest(world.spans)&&plain.AttachAllForTest(reference.spans),"six-table attach failed");
    std::array<uint16_t,5> vanilla{},quota{},again{};
    Check(patch.MutationQuota(1000,vanilla,50),"vanilla red row 1000 unreadable");
    Check(vanilla[0]>0,"vanilla red row 1000 has no depth-1 quota");
    for(int red:{0,1,2,int(kOptions[6].cap)}){
        for(bool later:{false,true}){
            Layers layers{};layers[0]=5;layers[6]=int8_t(red);layers[8]=1;
            Check(patch.ApplyForWorldGeneration(layers,abyss_curse::Spec{},later,1500)==ParamPatcher::NativeApply::Applied&&patch.Applied(),"world-generation apply refused");
            Check(plain.Apply(layers,later),"reference apply failed");
            Check(SameTables(world,reference),"world-generation apply differs from the run's own transaction");
            Check(patch.MutationQuota(1000,quota,50),"applied red row unreadable");
            if(red==0)Check(quota==vanilla,"red layer 0 changed the red quota");
            else Check(quota[0]>vanilla[0],"red layer did not raise the depth-1 red quota");
            // A second call (the poll re-arming the same run) changes nothing.
            Check(patch.ApplyForWorldGeneration(layers,abyss_curse::Spec{},later,1500)==ParamPatcher::NativeApply::Applied&&SameTables(world,reference),"repeated apply compounded");
            Check(patch.MutationQuota(1000,again,50)&&again==quota,"repeated apply moved the red quota");
            patch.Restore();plain.Restore();
            Check(world.Restored()&&reference.Restored(),"byte-exact restore failed");
            Check(patch.MutationQuota(1000,quota,50)&&quota==vanilla,"restore left a red quota");
        }
    }
    // The room poll restoring (render thread, every 250 ms in the game; every 1 ms here) while the
    // game thread applies: the transaction lock serializes them; the tables always end as exactly
    // one of the two states, and the game thread gets the lock well within its wait.
    int applied=0,busy=0,refused=0;
    {Layers layers{};layers[0]=5;layers[6]=2;layers[8]=1;
     Check(plain.Apply(layers,false),"reference apply failed");
     std::atomic<bool> stop{false};std::atomic<int> restores{0};
     std::thread poll([&]{while(!stop.load()){patch.Restore();++restores;Sleep(1);}});
     while(restores.load()<3)std::this_thread::yield();
     const int before=restores.load();
     for(int i=0;i<200;++i){
      const auto r=patch.ApplyForWorldGeneration(layers,abyss_curse::Spec{},false,1500);
      if(r==ParamPatcher::NativeApply::Applied)++applied;else if(r==ParamPatcher::NativeApply::Busy)++busy;else ++refused;
      Sleep(0);
     }
     stop=true;poll.join();
     Check(busy==0,"world-generation apply timed out on the transaction lock");
     Check(refused==0,"world-generation apply refused under a concurrent restore");
     Check(restores.load()>before,"concurrent fixture did not interleave");
     Check(patch.ApplyForWorldGeneration(layers,abyss_curse::Spec{},false,1500)==ParamPatcher::NativeApply::Applied&&SameTables(world,reference),"interleaved restore left a torn table");
     patch.Restore();plain.Restore();Check(world.Restored()&&reference.Restored(),"final restore failed");}
    std::cout<<"{\"status\":\"PASS\",\"scenario\":\"world_generation_param_transaction\",\"vanillaRow1000\":["<<vanilla[0]<<","<<vanilla[1]<<","<<vanilla[2]<<","<<vanilla[3]<<","<<vanilla[4]<<"],\"concurrentApplied\":"<<applied<<",\"checks\":"<<checks<<",\"gameLaunched\":false}\n";
    return 0;
}catch(const std::exception& e){std::cout<<"{\"status\":\"FAIL\",\"reason\":\""<<e.what()<<"\",\"checks\":"<<checks<<"}\n";return 1;}}
