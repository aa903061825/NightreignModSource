// Execute the actual scoped client-insertion machine code in owned memory.
unsigned PrivateRewardGateFixtures(){
 auto raw=static_cast<U8*>(VirtualAlloc(nullptr,0x2000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!raw)std::abort();const UP base=reinterpret_cast<UP>(raw);
 auto ending=[](U32 value){Code c;c.bytes({0x4D,0x89,0x11,0x4D,0x89,0x59,0x08,0xB8});c.u32(value);c.bytes({0x41,0x5E,0x5F,0xC3});return c;};
 for(unsigned n=0;n<3;++n){auto c=ending(n);memcpy(raw+0x800+n*0x80,c.b.data(),c.b.size());}
 Code prefix;prefix.bytes({0x57,0x41,0x56,0x48,0x89,0xD7,0x4D,0x89,0xC6,0x89,0xC8,0x49,0xBA});prefix.u64(0x123456789ABCDEF0);prefix.bytes({0x49,0xBB});prefix.u64(0xFEDCBA9876543210);
 auto gate=PrivateRewardClientGate(base+0x880,base+0x900,base+0x800);prefix.b.insert(prefix.b.end(),gate.b.begin(),gate.b.end());memcpy(raw,prefix.b.data(),prefix.b.size());
 DWORD old;VirtualProtect(raw,0x2000,PAGE_EXECUTE_READ,&old);FlushInstructionCache(GetCurrentProcess(),raw,0x2000);
 using F=U32(__fastcall*)(U32,UP,UP,UP*);auto f=reinterpret_cast<F>(base);unsigned checks=0;
 for(U32 role=1;role<=6;++role)for(U32 type=0;type<7;++type)for(unsigned mismatch=0;mismatch<4;++mismatch){
  const UP packet=0x11223344+role,manager=0x55667788;
  privateInsert.thread=static_cast<LONG>(GetCurrentThreadId());privateInsert.packet=packet;privateInsert.manager=manager;
  if(mismatch==1)privateInsert.thread=0;if(mismatch==2)++privateInsert.packet;if(mismatch==3)++privateInsert.manager;
  UP registers[2]{};auto value=f(type,packet,manager,registers);const U32 expected=type==4?1u:((type==2&&!mismatch)?2u:0u);
  if(value!=expected||registers[0]!=0x123456789ABCDEF0||registers[1]!=0xFEDCBA9876543210){printf("PRIVATE_GATE_FAIL|type=%u|mismatch=%u\n",type,mismatch);std::abort();}checks+=3;
 }
 privateInsert={};VirtualFree(raw,0,MEM_RELEASE);printf("PRIVATE_REWARD_GATE_PASS|checks=%u|actual_machine_code|normal_type4_preserved|exact_packet_manager_thread\n",checks);return checks;
}
