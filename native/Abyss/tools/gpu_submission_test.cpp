#include "gpu_submission.h"
#include <iostream>
#include <stdexcept>
#include <vector>
#include <limits>
int main(){try{
 unsigned checks=0;auto check=[&](bool v){++checks;if(!v)throw std::runtime_error("checked submission contract failed");};
 for(int failure=-1;failure<4;++failure){
  std::vector<int> calls;auto op=[&](int id){calls.push_back(id);return id==failure?std::int32_t(-2147467259):std::int32_t(0);};
  const auto result=abyss_gpu::Submit([&](){return op(0);},[&](){return op(1);},[&](){calls.push_back(10);},[&](){return op(2);},[&](){calls.push_back(11);},[&](){return op(3);});
  const std::vector<std::vector<int>> expected={{0,1,10,2,11,3},{0},{0,1},{0,1,10,2},{0,1,10,2,11,3}};
  check(calls==expected[failure+1]);check(bool(result)==(failure<0));
  const abyss_gpu::Step steps[]={abyss_gpu::Step::AllocatorReset,abyss_gpu::Step::ListReset,abyss_gpu::Step::ListClose,abyss_gpu::Step::QueueSignal};
  if(failure>=0)check(result.step==steps[failure]);
 }
 for(std::uint64_t requested:{0ull,1ull,2ull,10000ull})for(std::uint64_t completed:{0ull,1ull,2ull,10000ull,UINT64_MAX}){
  check(abyss_gpu::Completed(completed,requested)==(completed!=UINT64_MAX&&completed>=requested));
 }
 std::cout<<"{\"status\":\"PASS\",\"checks\":"<<checks<<",\"failedResetOrCloseNeverExecuted\":true,\"failedSignalNotSuccess\":true,\"removedFenceNotCompletion\":true,\"productionPolicyIncluded\":true,\"gameLaunched\":false}\n";return 0;
}catch(const std::exception& e){std::cerr<<e.what()<<'\n';return 1;}}
