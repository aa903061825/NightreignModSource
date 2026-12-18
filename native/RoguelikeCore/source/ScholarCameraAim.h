#pragma once
// Legacy filename retained by the existing Core build. There is NO camera or
// bullet-aim hook here. Both changes are at native current-Goods use boundaries.
namespace scholar_camera {
struct Row {int id{-1};U32 occurrence{};UP fields{};};
static_assert(sizeof(Row)==16 && offsetof(Row,fields)==8);
struct Mapping {int goods,reference,successEffect;};
constexpr std::array<Mapping,13> Mappings={{{1001,9494000,501000},{1003,9494001,501001},{1005,9494002,501002},{1007,9494003,501003},{1009,9494004,501004},{1011,9494005,501005},{1013,9494006,501006},{1015,9494007,501007},{1017,9494008,501008},{1019,9494009,501009},{1021,9494010,501010},{1023,9494011,501011},{1025,9494012,501012}}};
constexpr UP LookupRva=0xE8D840,LookupCall=0x384503,SpawnRva=0x383D20,SpawnCall=0x397B22;
constexpr std::array<U8,5> LookupCallBytes={0xE8,0x38,0x93,0xB0,0x00};
constexpr std::array<U8,5> SpawnCallBytes={0xE8,0xF9,0xC1,0xFE,0xFF};
constexpr std::array<U8,15> LookupEntry={0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18};
constexpr std::array<U8,16> SpawnEntry={0x48,0x89,0x5C,0x24,0x18,0x48,0x89,0x7C,0x24,0x20,0x55,0x48,0x8D,0x6C,0x24,0xA0};
std::atomic<bool> nativeUseReady{};
std::atomic<unsigned> useReports{},lookupReports{};
const Mapping* Find(int id) noexcept {for(const auto& m:Mappings)if(m.goods==id)return &m;return nullptr;}
bool Eligible(UP actor) noexcept {
 const UP data=LocalData();return nativeUseReady.load()&&installed.load()&&actor&&actor==LocalPlayer()&&data
  &&Read<U8>(data+0xC7,255)==9&&raider_rock::Alive(actor)&&raider_rock::Has(actor,9488106);
}
template<class Lookup> bool ReferenceRow(Row& row,int id,bool allowed,Lookup lookup) {
 const auto m=Find(id);if(!allowed||!m||!row.fields)return false;
 if(Read<U8>(row.fields+0x3F,255)!=2||Read<int>(row.fields+4,-1)!=m->successEffect)return false;
 Row candidate;lookup(candidate,m->reference);
 if(!candidate.fields||Read<U8>(candidate.fields+0x3F,255)!=1||Read<int>(candidate.fields+4,-1)!=9488100)return false;
 // Change only this stack descriptor's field pointer. All inventory IDs and
 // parameter storage are untouched, and the private fields live in regulation.
 row.fields=candidate.fields;return true;
}
UP __fastcall LookupUseRow(void* output,int id,UP descriptor) noexcept {
 const UP result=Fn<UP(__fastcall*)(void*,int)>(LookupRva)(output,id);
 const UP actor=Read<UP>(descriptor);auto& row=*static_cast<Row*>(output);
 const bool selected=ReferenceRow(row,id,Eligible(actor),[](Row& r,int key){Fn<UP(__fastcall*)(void*,int)>(LookupRva)(&r,key);});
 if(selected&&lookupReports.fetch_add(1)<128)Log("SCHOLAR_NATIVE_USE_REFERENCE|original_goods=%d|reference_goods=%d|category=1|bullet=9488100|inventory_id_unchanged=1|source=TAE65_native_descriptor",id,Find(id)->reference);
 return result;
}
template<class Spawn,class Apply> bool RunUse(bool privateThrow,int effect,Spawn spawn,Apply apply) {
 const bool success=spawn();if(privateThrow&&success)apply(effect);return success;
}
bool __fastcall SpawnNativeItem(UP descriptor,UP emission) noexcept {
 const UP actor=Read<UP>(descriptor);const int goods=Read<int>(descriptor+0x10,-1);const auto map=Find(goods);
 const bool privateThrow=map&&Eligible(actor)&&Read<U8>(descriptor+0x14)==1&&Read<int>(descriptor+0x18)==9488100;
 const bool success=RunUse(privateThrow,map?map->successEffect:-1,
  [&](){return Fn<bool(__fastcall*)(UP,UP)>(SpawnRva)(descriptor,emission);},
  [&](int effect){
   __try{Fn<UP(__fastcall*)(void*,int,bool)>(selection_abi::effectApplyRva)(reinterpret_cast<void*>(actor),effect,false);}
   __except(EXCEPTION_EXECUTE_HANDLER){Log("SCHOLAR_NATIVE_USE_SUCCESS_EFFECT_EXCEPTION|goods=%d|effect=%d|spawn_kept_successful_for_original_consume",goods,effect);}
  });
 if(privateThrow&&useReports.fetch_add(1)<256){
  const UP ctrl=Read<UP>(actor+0x60);const float ax=Read<float>(ctrl+0x260),az=Read<float>(ctrl+0x268);
  Log("SCHOLAR_FLASK_THROW|route=native_firepot|original_goods=%d|bullet=9488100|spawn_ok=%d|success_effect=%d|actor_basis_z=%.4f,0,%.4f|native_TAE65_aim=1|locked_and_unlocked_engine_route=1|camera_hook=0|bone_emitter=0|consume_id_unchanged=1",goods,success?1:0,map->successEffect,double(ax),double(az));
 }
 return success;
}
bool Prepare(U8* memory,UP start,std::vector<Patch>& patches) {
 // Guard both call sites before adding either patch. Neither instruction is an
 // aim/matrix address; the original native trajectory routine is called intact.
 if(!ExactGuard(LookupCall,LookupCallBytes.data(),LookupCallBytes.size())||!ExactGuard(SpawnCall,SpawnCallBytes.data(),SpawnCallBytes.size())
   ||!ExactGuard(LookupRva,LookupEntry.data(),LookupEntry.size())||!ExactGuard(SpawnRva,SpawnEntry.data(),SpawnEntry.size())){
  Log("SCHOLAR_NATIVE_USE_SKIPPED|exact_build_call_guard|no_camera_fallback|ordinary_flasks_and_core_preserved");return false;
 }
 Code lookupCode;lookupCode.bytes({0x4C,0x8B,0xC3});lookupCode.absolute(reinterpret_cast<UP>(&LookupUseRow));
 Code spawnCode;spawnCode.absolute(reinterpret_cast<UP>(&SpawnNativeItem));
 auto first=JumpPatch(imageBase+LookupCall,LookupCallBytes.data(),5,start+0xE300);
 auto second=JumpPatch(imageBase+SpawnCall,SpawnCallBytes.data(),5,start+0xE500);
 if(!first.address||!second.address)return false;first.after[0]=0xE8;second.after[0]=0xE8;
 memcpy(memory+0xE300,lookupCode.b.data(),lookupCode.b.size());memcpy(memory+0xE500,spawnCode.b.data(),spawnCode.b.size());
 patches.push_back(first);patches.push_back(second);nativeUseReady=true;
 Log("SCHOLAR_NATIVE_USE_READY|lookup_call384503|spawn_call397B22|13_reference_only_rows|original_consume_and_learning_IDs|no_aim_or_camera_hooks|gameplay_pending");return true;
}
#ifdef NATIVE_SELFTEST
int Fixtures(){
 unsigned checks=0;
 for(const auto& m:Mappings){
  std::array<U8,0xC0> normal{},priv{};normal[0x3F]=2;priv[0x3F]=1;
  memcpy(normal.data()+4,&m.successEffect,4);const int bullet=9488100;memcpy(priv.data()+4,&bullet,4);
  Row row{m.goods,7,reinterpret_cast<UP>(normal.data())};const Row before=row;
  int lookups=0;auto lookup=[&](Row& out,int id){++lookups;if(id==m.reference)out={id,0,reinterpret_cast<UP>(priv.data())};};
  if(ReferenceRow(row,m.goods,false,lookup)||lookups||row.fields!=before.fields)return 180;
  if(!ReferenceRow(row,m.goods,true,lookup)||row.id!=before.id||row.occurrence!=7||row.fields!=reinterpret_cast<UP>(priv.data())||lookups!=1)return 181;
  row=before;priv[0x3F]=2;if(ReferenceRow(row,m.goods,true,lookup)||row.fields!=before.fields)return 182;
  row=before;if(ReferenceRow(row,300,true,lookup))return 183;
  unsigned calls=0,applied=0;int got=-1;
  if(!RunUse(true,m.successEffect,[&](){++calls;return true;},[&](int id){++applied;got=id;})||calls!=1||applied!=1||got!=m.successEffect)return 184;
  applied=0;if(RunUse(true,m.successEffect,[](){return false;},[&](int){++applied;})||applied)return 185;
  if(!RunUse(false,m.successEffect,[](){return true;},[&](int){++applied;})||applied)return 186;
  checks+=7;
 }
 for(int id:{1000,1002,1026,300,50201,9494000})if(Find(id))return 187;
 puts("SCHOLAR_NATIVE_FIREPOT_SELFTEST_PASS|13_grades|91_native_boundary_checks|original_ids_and_rows_preserved|success_once_failure_zero|unrelated_goods_passthrough|no_camera_axis_inference|not_gameplay");
 return checks==91?0:188;
}
#endif
}
