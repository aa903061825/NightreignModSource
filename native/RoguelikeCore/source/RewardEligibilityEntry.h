#pragma once
// Preserve a preceding provider's terminal entry detour. Never relocate unknown
// instructions or overwrite an unrecognized function body. Final installation
// still compares this snapshot while all participating game threads are paused.
namespace reward_eligibility_entry {
bool Executable(UP address) noexcept {
 MEMORY_BASIC_INFORMATION info{};
 if(!address||!VirtualQuery(reinterpret_cast<void*>(address),&info,sizeof info)||info.State!=MEM_COMMIT||info.Protect&PAGE_GUARD)return false;
 const auto access=info.Protect&0xFF;
 return access==PAGE_EXECUTE||access==PAGE_EXECUTE_READ||access==PAGE_EXECUTE_READWRITE||access==PAGE_EXECUTE_WRITECOPY;
}
UP Detour(UP address,const std::vector<U8>& live) noexcept {
 // E9, optionally preceded only by NOPs (our cooperative terminal form).
 std::size_t n=0;while(n<live.size()&&live[n]==0x90)++n;
 if(n+5<=live.size()&&live[n]==0xE9){
  std::int32_t displacement{};memcpy(&displacement,live.data()+n+1,4);
  return address+n+5+static_cast<std::intptr_t>(displacement);
 }
 // Common absolute indirect detour: FF 25 00000000 followed by target pointer.
 if(live.size()>=6&&live[0]==0xFF&&live[1]==0x25&&live[2]==0&&live[3]==0&&live[4]==0&&live[5]==0)
  return Read<UP>(address+6);
 return 0;
}
template<std::size_t N>bool Prepare(U32 rva,const std::array<U8,N>& expected,U8* trampoline,UP relay,Patch& patch){
 const UP address=imageBase+rva;std::vector<U8> live(N);
 for(std::size_t n=0;n<N;++n)live[n]=Read<U8>(address+n);
 Code original;std::size_t patchOffset=0,patchLength=live.size();
 if(std::equal(live.begin(),live.end(),expected.begin())){
  original.b.assign(expected.begin(),expected.end());original.absolute(address+N);
 }else{
  const UP target=Detour(address,live);
  if(!target||(target>=address&&target<address+N)||!Executable(target)){
   Log("REWARD_ELIGIBILITY_ENTRY_REJECT|rva=%X|unknown_entry_or_nonexecutable_target|no_overwrite",rva);return false;
  }
  original.absolute(target);
  // Only replace the preceding jump, never its native continuation. A provider
  // that displaced five bytes may resume at entry+5; padding all N bytes here
  // would turn that resume into a second visit to our own callback.
  while(patchOffset<live.size()&&live[patchOffset]==0x90)++patchOffset;
  patchLength=5;
  Log("REWARD_ELIGIBILITY_ENTRY_CHAIN|rva=%X|previous_provider_preserved=1|patch_offset=%zu|patch_bytes=5|native_continuation_preserved=1",rva,patchOffset);
 }
 patch=TerminalEntryPatch(address+patchOffset,live.data()+patchOffset,patchLength,relay);
 if(!patch.address)return false;
 memcpy(trampoline,original.b.data(),original.b.size());return true;
}
}
