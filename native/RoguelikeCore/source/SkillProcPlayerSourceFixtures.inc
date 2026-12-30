namespace skill_proc_fixture {
alignas(16) std::array<U8,0x200> p1{},p2{},enemy{};
alignas(16) std::array<U8,0x30> m1{},m2{},me{};
alignas(16) std::array<U8,0x400> row{},lookupRow{};
alignas(16) std::array<U8,0x90> node{};
skill_proc::Descriptor attack{};
UP receivedPlayer{};int primaryCalls{},secondaryCalls{},emitCalls{},receivedId{},critSeen{-1};bool badArgs{},nested{};
UP Ptr(auto& x){return reinterpret_cast<UP>(x.data());}
void* __fastcall Ctor(void* output){memset(output,0,0x118);for(unsigned o=0x6C;o<=0xB0;o+=4)skill_proc::Put(output,o,1.F);for(unsigned o=0xCC;o<=0xE0;o+=4)skill_proc::Put(output,o,1.F);return output;}
UP __fastcall Resolve(std::uint64_t h){return h==0x10000001?Ptr(p1):h==0x10000002?Ptr(p2):h==0x10000003?Ptr(enemy):0;}
void* __fastcall Lookup(skill_proc::Lookup* out,int domain,int id){if(domain!=1||id<89727000||id>89727003)badArgs=true;out->row=Ptr(lookupRow);receivedId=id;return out;}
void* __fastcall Mask(skill_proc::Lookup*,void* output){memset(output,0x22,32);return output;}
void __fastcall Primary(void* manager,void* out,int a3,int a4){
 ++primaryCalls;critSeen=Read<U8>(reinterpret_cast<UP>(out)+0x10D);if(a3!=-1||a4!=-1)badArgs=true;
 const UP owner=Read<UP>(reinterpret_cast<UP>(manager)+0x10);const float rate=owner==Ptr(p1)?1.5F:owner==Ptr(p2)?2.F:owner==Ptr(enemy)?3.36F:1.F;
 if(owner==Ptr(p1)||owner==Ptr(p2)){if(Read<int>(reinterpret_cast<UP>(out)+8)<89727000||Read<U8>(reinterpret_cast<UP>(out)+0x14)!=0x22)badArgs=true;}
 skill_proc::Put(out,0x80,rate);skill_proc::Put(out,0x88,rate);skill_proc::Put(out,0x64,owner==Ptr(p1)?5.F:0.F);
}
void __fastcall Secondary(void* manager,void* out){++secondaryCalls;const UP owner=Read<UP>(reinterpret_cast<UP>(manager)+0x10);const float rate=owner==Ptr(p1)?1.2F:owner==Ptr(enemy)?3.F:1.F;skill_proc::Put(out,0xA4,Read<float>(reinterpret_cast<UP>(out)+0xA4)*rate);skill_proc::Put(out,0xAC,Read<float>(reinterpret_cast<UP>(out)+0xAC)*rate);}
int __fastcall Fixed(void* effect){return Read<int>(Read<UP>(reinterpret_cast<UP>(effect))+0xA0);}
UP __fastcall Emit(void* actor,int behavior,int hand,void* descriptor,int a5,int a6,U8 a7,U8 a8,U8 a9){
 ++emitCalls;receivedPlayer=skill_proc::scope.player;
 if(reinterpret_cast<UP>(actor)!=Ptr(enemy)+0x100||behavior!=897270000||hand!=-1||reinterpret_cast<UP>(descriptor)!=0xABC||a5!=16||a6!=16||a7!=1||a8||a9!=0xFF)badArgs=true;
 if(nested){nested=false;auto previous=skill_proc::scope;skill_proc::Put(node.data(),0x70,std::uint64_t(0x10000002));(void)skill_proc::Emit(actor,behavior,hand,descriptor,a5,a6,a7,a8,a9,Ptr(node));if(skill_proc::scope.player!=previous.player)badArgs=true;}
 Ctor(attack.bytes.data());skill_proc::Put(attack.bytes.data(),0xC,0);skill_proc::Put(attack.bytes.data(),0xF0,12345);
 skill_proc::Primary(me.data(),attack.bytes.data(),-1,-1);skill_proc::Secondary(me.data(),attack.bytes.data());
 return 0x1234ABCD;
}
}
int SkillProcPlayerSourceFixtures(){
 using namespace skill_proc;using namespace skill_proc_fixture;
 unsigned checks=0;int failure=0;auto require=[&](bool ok){++checks;if(!ok&&!failure)failure=static_cast<int>(checks);};
 const auto savedApi=api;const auto savedScope=scope;const auto savedBase=imageBase;const bool savedEnabled=enabled.load(),savedInstalled=installed.load();
 imageBase=0x140000000;enabled=true;installed=true;scope={};api={&skill_proc_fixture::Emit,&skill_proc_fixture::Primary,&skill_proc_fixture::Secondary,&skill_proc_fixture::Resolve,&skill_proc_fixture::Ctor,&skill_proc_fixture::Lookup,&skill_proc_fixture::Mask,&skill_proc_fixture::Fixed};
 auto actor=[&](auto& body,auto& mgr,UP vt,std::uint64_t handle){Put(body.data(),0,vt);Put(body.data(),8,handle);Put(body.data(),0x190,Ptr(mgr));Put(mgr.data(),0x10,Ptr(body));};
 actor(p1,m1,imageBase+fate_enemy_interop::PlayerVtableRva,0x10000001);actor(p2,m2,imageBase+fate_enemy_interop::PlayerVtableRva,0x10000002);actor(enemy,me,imageBase+fate_enemy_interop::EnemyVtableRva,0x10000003);
 Put(node.data(),0,Ptr(row));Put(node.data(),8,8972870);Put(row.data(),0x156,std::uint16_t(275));Put(row.data(),0x98,897270000);Put(node.data(),0x70,std::uint64_t(0x10000001));
 require(Player(0x10000001)==Ptr(p1)&&Player(0x10000002)==Ptr(p2));require(!Player(0x10000003)&&!Player(UINT64_MAX)&&!Player(0x10000004));
 auto run=[&](){return skill_proc::Emit(reinterpret_cast<void*>(Ptr(enemy)+0x100),897270000,-1,reinterpret_cast<void*>(0xABC),16,16,1,0,0xFF,Ptr(node));};
 require(run()==0x1234ABCD&&receivedPlayer==Ptr(p1));
 require(Read<float>(reinterpret_cast<UP>(attack.bytes.data())+0x80)==1.5F&&Read<float>(reinterpret_cast<UP>(attack.bytes.data())+0xA4)==1.2F);
 require(Read<int>(reinterpret_cast<UP>(attack.bytes.data())+8)==0&&Read<int>(reinterpret_cast<UP>(attack.bytes.data())+0xC)==0&&Read<int>(reinterpret_cast<UP>(attack.bytes.data())+0xF0)==12345&&receivedId==89727000);
 require(scope.variant==-1&&primaryCalls==1&&secondaryCalls==1&&!badArgs);
 Put(node.data(),0x70,std::uint64_t(0x10000002));require(run()==0x1234ABCD&&receivedPlayer==Ptr(p2));require(Read<float>(reinterpret_cast<UP>(attack.bytes.data())+0x80)==2.F);
 Put(node.data(),0x70,std::uint64_t(0x10000001));nested=true;require(run()==0x1234ABCD&&!badArgs&&scope.variant==-1);require(Read<float>(reinterpret_cast<UP>(attack.bytes.data())+0x80)==1.5F);
 Put(node.data(),0x70,std::uint64_t(0x10000003));require(run()==0x1234ABCD&&!receivedPlayer);require(Read<float>(reinterpret_cast<UP>(attack.bytes.data())+0x80)==1.F&&Read<float>(reinterpret_cast<UP>(attack.bytes.data())+0xA4)==1.F);
 // A public/non-proc call retains its original enemy source and arguments.
 Ctor(attack.bytes.data());skill_proc::Primary(me.data(),attack.bytes.data(),-1,-1);require(Read<float>(reinterpret_cast<UP>(attack.bytes.data())+0x80)==3.36F);
 // 黑月 wave / beam rows are computed as critical hits (flag +0x10D set during the call, put back after); others untouched.
 // 2nd-heavy wave root 89762404 and 王者十字 root 89762405 too; 12003008 (original 阿史米 skill) and 1 stay plain.
 // the afterimage's copies of those waves too; the rows beside them in its range stay plain.
 for(int id:{209836312,209836433,209836434,209836538,8974317}){Ctor(attack.bytes.data());Put(attack.bytes.data(),8,id);critSeen=-1;skill_proc::Primary(me.data(),attack.bytes.data(),-1,-1);require(critSeen==1&&attack.bytes[0x10D]==0);}
 for(int id:{8974316,8974318,209836311,209836313,209836432,209836435,209836537,209836539}){Ctor(attack.bytes.data());Put(attack.bytes.data(),8,id);critSeen=-1;skill_proc::Primary(me.data(),attack.bytes.data(),-1,-1);require(critSeen==0&&attack.bytes[0x10D]==0);}
 for(int id:{89762402,89762403,99646000,99646001,87800000,87800001,89762404,89762405}){Ctor(attack.bytes.data());Put(attack.bytes.data(),8,id);critSeen=-1;skill_proc::Primary(me.data(),attack.bytes.data(),-1,-1);require(critSeen==1&&attack.bytes[0x10D]==0);}
 for(int id:{89762406,12003008,1,89762401}){Ctor(attack.bytes.data());Put(attack.bytes.data(),8,id);critSeen=-1;skill_proc::Primary(me.data(),attack.bytes.data(),-1,-1);require(critSeen==0&&attack.bytes[0x10D]==0);}
 Ctor(attack.bytes.data());Put(attack.bytes.data(),8,89762402);attack.bytes[0x10D]=1;critSeen=-1;skill_proc::Primary(me.data(),attack.bytes.data(),-1,-1);require(critSeen==1&&attack.bytes[0x10D]==1);
 for(int i=0;i<4;++i){constexpr int points[]={114,46,154,62};Put(row.data(),0x156,std::uint16_t(0));Put(row.data(),0xA0,points[i]);Put(node.data(),8,8972874+i);Put(node.data(),0x70,std::uint64_t(0x10000001));require(FixedHp(node.data())==static_cast<int>((points[i]*1.5+5)*static_cast<double>(1.2F)));}
 Put(node.data(),0x70,std::uint64_t(0x10000003));require(FixedHp(node.data())==62);Put(node.data(),8,12345);require(FixedHp(node.data())==62);
 // Execute the real relay bytes with RBX=node and all nine original Win64
 // arguments. The tenth argument occupies the caller's proven unused slot.
 Put(node.data(),8,8972870);Put(row.data(),0x156,std::uint16_t(275));Put(node.data(),0x70,std::uint64_t(0x10000001));
 auto mem=static_cast<U8*>(VirtualAlloc(nullptr,0x2000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
 if(mem){auto relay=EmissionRelay();memcpy(mem+0x100,relay.b.data(),relay.b.size());Code caller;caller.bytes({0x53,0x48,0x83,0xEC,0x60,0x48,0x89,0xCB,0x48,0xB9});caller.u64(Ptr(enemy)+0x100);caller.bytes({0xBA});caller.u32(897270000);caller.bytes({0x41,0xB8});caller.u32(UINT32_MAX);caller.bytes({0x49,0xB9});caller.u64(0xABC);caller.bytes({0xC7,0x44,0x24,0x20,0x10,0,0,0,0xC7,0x44,0x24,0x28,0x10,0,0,0,0xC6,0x44,0x24,0x30,1,0xC6,0x44,0x24,0x38,0,0xC6,0x44,0x24,0x40,0xFF,0x48,0xB8});caller.u64(reinterpret_cast<UP>(mem+0x100));caller.bytes({0xFF,0xD0,0x48,0x83,0xC4,0x60,0x5B,0xC3});memcpy(mem,caller.b.data(),caller.b.size());DWORD old{};if(VirtualProtect(mem,0x2000,PAGE_EXECUTE_READ,&old)){FlushInstructionCache(GetCurrentProcess(),mem,0x2000);auto call=reinterpret_cast<UP(__fastcall*)(UP)>(mem);require(call(Ptr(node))==0x1234ABCD&&!badArgs&&receivedPlayer==Ptr(p1));}else require(false);VirtualFree(mem,0,MEM_RELEASE);}else require(false);
 // Every patch belongs to this feature. A failed guard emits no partial set.
 auto image=static_cast<U8*>(VirtualAlloc(nullptr,0xF00000,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));
 if(image){imageBase=reinterpret_cast<UP>(image);
#define PROC_SEED(n) memcpy(image+skill_proc_abi::n##Rva,skill_proc_abi::n##Bytes.data(),skill_proc_abi::n##Bytes.size());
 PROC_SEED(emit) PROC_SEED(primary) PROC_SEED(secondary) PROC_SEED(hp) PROC_SEED(emitOwner) PROC_SEED(primaryOwner) PROC_SEED(resolve) PROC_SEED(ctor) PROC_SEED(lookup) PROC_SEED(mask) PROC_SEED(compute) PROC_SEED(chance) PROC_SEED(fixed)
#undef PROC_SEED
 std::vector<Patch> patches;require(Prepare(image+0xE80000,imageBase+0xE80000,patches)&&patches.size()==4);for(const auto& p:patches)require(p.after.size()==5&&p.after[0]==0xE8);
 image[skill_proc_abi::hpRva]^=1;std::vector<Patch> refused;require(!Prepare(image+0xE80000,imageBase+0xE80000,refused)&&refused.empty());VirtualFree(image,0,MEM_RELEASE);}else require(false);
 api=savedApi;scope=savedScope;imageBase=savedBase;enabled=savedEnabled;installed=savedInstalled;
 if(failure){std::printf("SKILL_PROC_PLAYER_SOURCE_FAIL|check=%d\n",failure);return failure;}
 std::printf("SKILL_PROC_PLAYER_SOURCE_PASS|checks=%u|crit_bullets=8|two_exact_players_same_victim|enemy_multiplier_excluded|missing_owner_neutral|native_relay_abi|lightning_variants=4|real_game=0\n",checks);return 0;
}
