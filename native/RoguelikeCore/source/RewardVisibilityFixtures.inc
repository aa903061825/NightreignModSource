// Execute copies of the REAL inspected writer and eligibility predicate, not a fake reward return.
#include "RewardVisibilityAbi.generated.h"
unsigned RewardVisibilityFixtures() {
 using namespace reward_visibility_abi;
 auto raw=static_cast<U8*>(VirtualAlloc(nullptr,0x2000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!raw)std::abort();const UP base=reinterpret_cast<UP>(raw);
 Code w;w.bytes({0x55,0x41,0x54,0x48,0x81,0xEC,0x30,0x01,0,0,0x48,0x8B,0xEC,0x88,0x95,0x20,0x01,0,0,0x8B,0xD1});
 w.b.insert(w.b.end(),visibilityInputBytes.begin(),visibilityInputBytes.end());w.b.insert(w.b.end(),visibilityWriteBytes.begin(),visibilityWriteBytes.end());
 w.bytes({0x0F,0xB7,0xC2,0x48,0x81,0xC4,0x30,0x01,0,0,0x41,0x5C,0x5D,0xC3});memcpy(raw,w.b.data(),w.b.size());
 // Internal branches remain identical. Relocate ONLY the type-getter call and local-data pointer.
 memcpy(raw+0x400,displayPredicateBytes.data(),displayPredicateBytes.size());memcpy(raw+0x700,recordTypeGetterBytes.data(),recordTypeGetterBytes.size());
 auto callRel=static_cast<std::int32_t>((base+0x700)-(base+0x400+0x23));memcpy(raw+0x400+0x1F,&callRel,4);
 auto globalRel=static_cast<std::int32_t>((base+0x800)-(base+0x400+0xBB));memcpy(raw+0x400+0xB7,&globalRel,4);
 *reinterpret_cast<UP*>(raw+0x800)=base+0x900;*reinterpret_cast<UP*>(raw+0x908)=base+0xA00;
 DWORD prior;if(!VirtualProtect(raw,0x2000,PAGE_EXECUTE_READWRITE,&prior))std::abort();FlushInstructionCache(GetCurrentProcess(),raw,0x800);
 using Writer=unsigned(__fastcall*)(unsigned,unsigned);using Predicate=bool(__fastcall*)(const void*);
 auto writer=reinterpret_cast<Writer>(raw);auto display=reinterpret_cast<Predicate>(raw+0x400);unsigned checks=0;
 auto require=[&](bool ok,const char* label){++checks;if(!ok){printf("NATIVE_VISIBILITY_FAIL|%s|check=%u\n",label,checks);std::abort();}};
 // Preserve every unrelated packet flag, including ownership, in both old and new argument states.
 for(unsigned bits=0;bits<65536;++bits)for(unsigned shown=0;shown<2;++shown)require(writer(bits,shown)==((bits&~0x40u)|(shown<<6)),"actual_factory_visibility_bit_writer");
 for(int local=1;local<=3;++local)for(unsigned owner=0;owner<=3;++owner)for(unsigned shown=0;shown<2;++shown){
  *reinterpret_cast<int*>(raw+0xA08)=local;alignas(16)std::array<U8,0xD0> packet{};*reinterpret_cast<U32*>(packet.data()+0x58)=2;
  *reinterpret_cast<std::uint16_t*>(packet.data()+0xAA)=static_cast<std::uint16_t>(writer(owner<<7,shown));
  require(display(packet.data())==(shown&&(owner==0||owner==static_cast<unsigned>(local))),"actual_native_predicate_preserves_recipient_and_visibility");
 }
 for(int local=1;local<=3;++local){
  *reinterpret_cast<int*>(raw+0xA08)=local;alignas(16)std::array<U8,0xD0> packet{};*reinterpret_cast<U32*>(packet.data()+0x58)=2;
  *reinterpret_cast<std::uint16_t*>(packet.data()+0xAA)=static_cast<std::uint16_t>(writer(static_cast<unsigned>(local)<<7,0));require(!display(packet.data()),"v3_false_argument_reproduces_native_hidden_result");
  *reinterpret_cast<std::uint16_t*>(packet.data()+0xAA)=static_cast<std::uint16_t>(writer(static_cast<unsigned>(local)<<7,kShowRewardOrb));require(display(packet.data()),"production_v4_argument_passes_actual_native_display_predicate");
 }
 VirtualFree(raw,0,MEM_RELEASE);printf("NATIVE_VISIBILITY_FIXTURES_PASS|checks=%u|real_factory_writer_and_renderer_predicate|old_false_rejected|v4_visible_to_owner|not_visual_gameplay\n",checks);return checks;
}
