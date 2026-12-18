DWORD WINAPI EnrollmentFixtureThread(void* event){WaitForSingleObject(static_cast<HANDLE>(event),5000);return 0;}
// Exact observed NRSC detour shapes exercised on isolated memory; no game code is run.
unsigned SeamlessFixtures() {
 unsigned checks=0;auto expect=[&](bool v){if(!v){printf("SEAMLESS_FIXTURE_FAIL|check=%u\n",checks+1);exit(31);}++checks;};
 expect(!IsConfirmedExitedThread(GetCurrentThreadId()));
 HANDLE finish=CreateEventW(nullptr,TRUE,FALSE,nullptr);expect(finish!=nullptr);DWORD tid{};HANDLE worker=CreateThread(nullptr,0,EnrollmentFixtureThread,finish,0,&tid);expect(worker!=nullptr);expect(!IsConfirmedExitedThread(tid));SetEvent(finish);expect(WaitForSingleObject(worker,1000)==WAIT_OBJECT_0);expect(IsConfirmedExitedThread(tid));CloseHandle(worker);CloseHandle(finish);
 const UP savedBase=imageBase;
 auto mem=static_cast<U8*>(VirtualAlloc(nullptr,0x900000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));expect(mem!=nullptr);
 imageBase=reinterpret_cast<UP>(mem);const UP nrsc=imageBase+0x600000;
 memcpy(mem+abi::recipientBoundsRva,abi::recipientBoundsBytes.data(),abi::recipientBoundsBytes.size());memcpy(mem+abi::rewardFactoryRva,abi::rewardFactoryBytes.data(),abi::rewardFactoryBytes.size());
 memcpy(mem+abi::inventoryListRva,abi::inventoryListBytes.data(),abi::inventoryListBytes.size());
 expect(seamless_compat::BoundsProvider(0));expect(seamless_compat::RewardFactory(0));
 // Changing unrelated bytes following RET must not invalidate this eight-byte accessor.
 memset(mem+abi::inventoryListRva+8,0xB5,8);expect(ExactGuard(abi::inventoryListRva,abi::inventoryListBytes.data(),abi::inventoryListBytes.size()));
 mem[abi::inventoryListRva+7]=0x90;expect(!ExactGuard(abi::inventoryListRva,abi::inventoryListBytes.data(),abi::inventoryListBytes.size()));mem[abi::inventoryListRva+7]=0xC3;
 memcpy(reinterpret_cast<void*>(nrsc+seamless_abi::boundsRva),seamless_abi::boundsBytes.data(),seamless_abi::boundsBytes.size());
 memcpy(reinterpret_cast<void*>(nrsc+seamless_abi::factoryCallbackRva),seamless_abi::factoryCallbackBytes.data(),seamless_abi::factoryCallbackBytes.size());
 *reinterpret_cast<UP*>(nrsc+seamless_abi::boundsResumeSlotRva)=imageBase+abi::recipientFinalizeRva;
 Code relay;relay.absolute(nrsc+seamless_abi::boundsRva);memcpy(mem+0x1000,relay.b.data(),relay.b.size());
 auto first=JumpPatch(imageBase+abi::recipientBoundsRva,abi::recipientBoundsBytes.data(),5,imageBase+0x1000);memcpy(reinterpret_cast<void*>(first.address),first.after.data(),first.after.size());
 expect(seamless_compat::BoundsProvider(nrsc));expect(!seamless_compat::BoundsProvider(0));
 ++*reinterpret_cast<UP*>(nrsc+seamless_abi::boundsResumeSlotRva);expect(!seamless_compat::BoundsProvider(nrsc));--*reinterpret_cast<UP*>(nrsc+seamless_abi::boundsResumeSlotRva);
 mem[abi::recipientFinalizeRva]=0x90;expect(!seamless_compat::BoundsProvider(nrsc));mem[abi::recipientFinalizeRva]=0xBA;
 Code wrapper;wrapper.bytes({0x48,0xB8});wrapper.u64(imageBase+0x3000);wrapper.bytes({0x66,0x48,0x0F,0x6E,0xE8,0x49,0xBB});wrapper.u64(nrsc+seamless_abi::factoryCallbackRva);wrapper.bytes({0x41,0xFF,0xE3});memcpy(mem+0x2000,wrapper.b.data(),wrapper.b.size());
 Code factoryRelay;factoryRelay.absolute(imageBase+0x2000);memcpy(mem+0x1100,factoryRelay.b.data(),factoryRelay.b.size());
 auto factory=JumpPatch(imageBase+abi::rewardFactoryRva,abi::rewardFactoryBytes.data(),5,imageBase+0x1100);memcpy(reinterpret_cast<void*>(factory.address),factory.after.data(),factory.after.size());
 expect(seamless_compat::RewardFactory(nrsc));expect(!seamless_compat::RewardFactory(0));
 mem[0x2000+14]=0xE0;expect(!seamless_compat::RewardFactory(nrsc));mem[0x2000+14]=0xE8;
 ++*reinterpret_cast<UP*>(mem+0x2000+17);expect(!seamless_compat::RewardFactory(nrsc));--*reinterpret_cast<UP*>(mem+0x2000+17);
 mem[abi::rewardFactoryRva+5]^=1;expect(!seamless_compat::RewardFactory(nrsc));mem[abi::rewardFactoryRva+5]^=1;
 mem[static_cast<std::size_t>(nrsc-imageBase)+seamless_abi::factoryCallbackRva]^=1;expect(!seamless_compat::RewardFactory(nrsc));
 *reinterpret_cast<UP*>(mem+0x1000+6)=imageBase+0x1000;expect(seamless_compat::Resolve(imageBase+0x1000)==0);
 expect(SixPlayerProviderGuards(0));expect(!SixPlayerProviderGuards(nrsc));
 memcpy(reinterpret_cast<void*>(nrsc+six_abi::gateRva),six_abi::gateBytes.data(),six_abi::gateBytes.size());
 memcpy(reinterpret_cast<void*>(nrsc+six_abi::remapRva),six_abi::remapBytes.data(),six_abi::remapBytes.size());
 const U8 originalMap[]={0x66,0x41,0x83,0xE6,0x03};auto mapPatch=JumpPatch(imageBase+six_abi::remapSiteRva,originalMap,5,nrsc+six_abi::remapRva);memcpy(reinterpret_cast<void*>(mapPatch.address),mapPatch.after.data(),5);
 *reinterpret_cast<UP*>(nrsc+six_abi::remapResumeSlotRva)=imageBase+six_abi::remapResumeRva;expect(SixPlayerProviderGuards(nrsc));
 *reinterpret_cast<U8*>(nrsc+six_abi::gateRva)^=1;expect(!SixPlayerProviderGuards(nrsc));*reinterpret_cast<U8*>(nrsc+six_abi::gateRva)^=1;
 *reinterpret_cast<U8*>(nrsc+six_abi::remapRva)^=1;expect(!SixPlayerProviderGuards(nrsc));*reinterpret_cast<U8*>(nrsc+six_abi::remapRva)^=1;
 ++*reinterpret_cast<UP*>(nrsc+six_abi::remapResumeSlotRva);expect(!SixPlayerProviderGuards(nrsc));--*reinterpret_cast<UP*>(nrsc+six_abi::remapResumeSlotRva);
 mem[six_abi::remapSiteRva]=0x90;expect(!SixPlayerProviderGuards(nrsc));memcpy(reinterpret_cast<void*>(mapPatch.address),mapPatch.after.data(),5);expect(SixPlayerProviderGuards(nrsc));
 // nrsc identity is header shape only: any x64 image size is accepted, never a pinned one.
 expect(seamless_compat::ImageSize(nrsc)==0);mem[0x600000]='M';mem[0x600001]='Z';*reinterpret_cast<std::int32_t*>(nrsc+0x3c)=0x80;
 *reinterpret_cast<U32*>(nrsc+0x80)=IMAGE_NT_SIGNATURE;*reinterpret_cast<std::uint16_t*>(nrsc+0x84)=IMAGE_FILE_MACHINE_AMD64;
 for(U32 size:{0x8D9000u,0x3A7E000u}){*reinterpret_cast<U32*>(nrsc+0xD0)=size;expect(seamless_compat::ImageSize(nrsc)==size);}
 *reinterpret_cast<std::uint16_t*>(nrsc+0x84)=IMAGE_FILE_MACHINE_I386;expect(seamless_compat::ImageSize(nrsc)==0);*reinterpret_cast<std::uint16_t*>(nrsc+0x84)=IMAGE_FILE_MACHINE_AMD64;
 *reinterpret_cast<U32*>(nrsc+0x80)=0;expect(seamless_compat::ImageSize(nrsc)==0);expect(seamless_compat::ImageSize(0)==0);
 imageBase=savedBase;VirtualFree(mem,0,MEM_RELEASE);
 // Execute the new gate with different upstream ECX bounds. Pass-through preserves NRSC's bound.
 auto raw=static_cast<U8*>(VirtualAlloc(nullptr,0x3000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));expect(raw!=nullptr);const UP base=reinterpret_cast<UP>(raw);
 const U32 limits[]={1,3,6,32};for(unsigned i=0;i<4;++i){Code c;c.bytes({0x48,0x81,0xEC,0x88,0,0,0,0x48,0x89,0x4C,0x24,0x68,0x89,0x54,0x24,0x48,0x41,0x0F,0xB6,0xC0,0xB9});c.u32(limits[i]);auto gate=RecipientGate(base+0x2400);c.b.insert(c.b.end(),gate.b.begin(),gate.b.end());memcpy(raw+i*0x400,c.b.data(),c.b.size());}
 const U8 done[]={0x41,0x89,0x11,0x41,0x89,0x49,0x04,0x48,0x81,0xC4,0x88,0,0,0,0xC3};memcpy(raw+0x2400,done,sizeof done);
 DWORD old{};expect(VirtualProtect(raw,0x3000,PAGE_EXECUTE_READ,&old)!=0);FlushInstructionCache(GetCurrentProcess(),raw,0x3000);
 using Gate=void(__fastcall*)(UP,U32,U8,U32*);const UP player=0x12345678;const U32 lot=6999580;
 for(unsigned i=0;i<4;++i)for(U32 role=0;role<8;++role)for(U8 single=0;single<2;++single)for(unsigned mismatch=0;mismatch<4;++mismatch){recipientScope.player=player+(mismatch==2?1:0);recipientScope.lot=lot+(mismatch==3?1:0);recipientScope.recipient=role;recipientScope.thread=mismatch==1?0:GetCurrentThreadId();U32 output[2]{};reinterpret_cast<Gate>(base+i*0x400)(player,lot,single,output);bool match=!mismatch&&role>=1&&role<=6;expect(output[0]==(match?role:1));expect(output[1]==(match?role:(single?1:limits[i])));}
 InterlockedExchange(&recipientScope.thread,0);VirtualFree(raw,0,MEM_RELEASE);
 // Client-scope gate memory: a module at the top of user space (base
 // 0x7FFFFC540000, image 0x3AAB000) has no block above, so one below must be used.
 {SYSTEM_INFO system{};GetSystemInfo(&system);const UP top=(reinterpret_cast<UP>(system.lpMaximumApplicationAddress)+1)&~UP(0xFFFF);
  const U32 nrscSize=0x3AAB000;const UP span=(UP(nrscSize)+0xFFFF)&~UP(0xFFFF);
  auto image=VirtualAlloc(reinterpret_cast<void*>(top-span),span,MEM_RESERVE,PAGE_NOACCESS);expect(image==reinterpret_cast<void*>(top-span));
  const UP topBase=reinterpret_cast<UP>(image);auto low=static_cast<U8*>(NearMemory(topBase,nrscSize));expect(low!=nullptr);
  expect(reinterpret_cast<UP>(low)<topBase&&topBase-reinterpret_cast<UP>(low)<=0x60000000);
  auto reach=JumpPatch(topBase+nrscSize-0x10,six_abi::gateBytes.data(),six_abi::gateBytes.size(),reinterpret_cast<UP>(low));expect(reach.address!=0);
  reach=JumpPatch(topBase,six_abi::gateBytes.data(),six_abi::gateBytes.size(),reinterpret_cast<UP>(low));expect(reach.address!=0);
  low[0]=0xC3;expect(low[0xFFFF]==0);
  // An ordinary placement keeps the first block above the image, as before.
  auto ordinary=VirtualAlloc(nullptr,0x100000,MEM_RESERVE,PAGE_NOACCESS);expect(ordinary!=nullptr);
  auto high=static_cast<U8*>(NearMemory(reinterpret_cast<UP>(ordinary),0x100000));expect(high!=nullptr&&reinterpret_cast<UP>(high)>=reinterpret_cast<UP>(ordinary)+0x100000);
  VirtualFree(high,0,MEM_RELEASE);VirtualFree(ordinary,0,MEM_RELEASE);VirtualFree(low,0,MEM_RELEASE);VirtualFree(image,0,MEM_RELEASE);}
 printf("SEAMLESS_COMPATIBILITY_FIXTURES_PASS|checks=%u|observed_detour_shapes|unknown_hooks_rejected|upstream_bounds_preserved|nrsc_at_top_gate_memory_below|not_gameplay\n",checks);return checks;
}
