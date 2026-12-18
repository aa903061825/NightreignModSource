#pragma once
// Included inside raider_rock after PositionOf/BulletParam. Observation only.
struct LocalRockSample {float fwd{},right{},yaw{};};
bool UnitPlanar(Position v,Position& out) noexcept {
 const float n=v.x*v.x+v.z*v.z;if(!Valid(v)||!std::isfinite(n)||n<0.00001f)return false;
 const float inv=1.f/std::sqrt(n);out={v.x*inv,0,v.z*inv,0};return true;
}
bool ActorForward(UP actor,Position& f) noexcept {
 const UP ctrl=Read<UP>(actor+0x60);if(!ctrl)return false;
 return UnitPlanar(Read<Position>(ctrl+0x260),f);
}
bool LocalRock(Position origin,Position actorForward,Position point,Position direction,LocalRockSample& out) noexcept {
 Position f{},d{};if(!Valid(origin)||!Valid(point)||!UnitPlanar(actorForward,f))return false;
 const float dx=point.x-origin.x,dz=point.z-origin.z;
 out.fwd=dx*f.x+dz*f.z;out.right=dx*f.z-dz*f.x;
 out.yaw=UnitPlanar(direction,d)?std::atan2(d.x*f.z-d.z*f.x,d.x*f.x+d.z*f.z)*57.2957795131f:999.f;
 return true;
}
Position QuaternionForward(Position q) noexcept {
 const float n=q.x*q.x+q.y*q.y+q.z*q.z+q.w*q.w;
 if(!std::isfinite(n)||n<0.8f||n>1.2f)return {};
 return {2.f*(q.x*q.z+q.w*q.y),2.f*(q.y*q.z-q.w*q.x),1.f-2.f*(q.x*q.x+q.y*q.y),0};
}
std::atomic<unsigned> localRockReports{},scholarThrowReports{};
void ObserveLocalRock(UP body,U32 bullet) noexcept {
 if(localRockReports.fetch_add(1)>=4096)return;
 const UP actor=LocalPlayer();Position origin{},f{};const auto point=Read<Position>(body+0x10);const auto direction=QuaternionForward(Read<Position>(body+0x20));LocalRockSample sample{};
 if(PositionOf(actor,origin)&&ActorForward(actor,f)&&LocalRock(origin,f,point,direction,sample))
  Log("RAIDER_ROCK_LOCAL|bullet=%u|fwd=%.4f|right=%.4f|yaw_rel=%.3f|position=%.4f,%.4f,%.4f|actor_fwd=%.4f,%.4f,%.4f|right_positive=1|observation_only",bullet,double(sample.fwd),double(sample.right),double(sample.yaw),double(point.x),double(point.y),double(point.z),double(f.x),double(f.y),double(f.z));
 else Log("RAIDER_ROCK_LOCAL|bullet=%u|status=INVALID_BASIS|no_coordinate_fabrication",bullet);
}
constexpr std::array<int,15> V10Stages={9489970,9489971,9489972,9489973,9489974,9489977,9489978,9489979,9489980,9489981,9489984,9489985,9489986,9489987,9489988};
constexpr std::array<int,20> V10Groups={9491000,9491001,9491002,9491003,9491004,9491005,9491006,9491007,9491008,9491009,9491025,9491026,9491027,9491029,9491030,9491031,9491032,9491033,9491034,9491035};
struct V10Action {int stage,group;U32 animation;const char* physical;};
constexpr std::array<V10Action,179> V10Actions={{{9,0,729800011,"a020_032505"},
{9,1,729800030,"a021_032505"},
{9,3,729800068,"a023_032505"},
{9,5,729800106,"a025_032505"},
{9,6,729800125,"a026_032505"},
{9,7,729800144,"a027_032505"},
{9,8,729800163,"a028_032505"},
{9,9,729800182,"a029_032505"},
{9,10,729800486,"a050_032505"},
{9,11,729800505,"a060_032505"},
{9,12,729800524,"a061_032505"},
{9,13,729800562,"a090_032505"},
{9,14,729800581,"a120_032505"},
{9,16,729800619,"a280_032505"},
{9,2,729800049,"a022_032505"},
{9,4,729800087,"a024_032505"},
{9,19,729800676,"a271_032505"},
{9,17,729800638,"a277_032505"},
{9,15,729800600,"a277_032505"},
{7,0,729800009,"a020_032500"},
{7,1,729800028,"a021_032500"},
{7,3,729800066,"a023_032500"},
{7,5,729800104,"a025_032500"},
{7,6,729800123,"a026_032500"},
{7,7,729800142,"a027_032500"},
{7,8,729800161,"a028_032500"},
{7,9,729800180,"a029_032500"},
{7,10,729800484,"a050_032500"},
{7,11,729800503,"a060_032500"},
{7,12,729800522,"a061_032500"},
{7,13,729800560,"a090_032500"},
{7,14,729800579,"a120_032500"},
{7,16,729800617,"a280_032500"},
{7,2,729800047,"a022_032500"},
{7,4,729800085,"a024_032500"},
{7,19,729800674,"a271_032500"},
{12,18,729800662,"a376_571103"},
{13,18,729800663,"a376_571103"},
{14,18,729800664,"a376_571103"},
{7,17,729800636,"a277_032500"},
{7,15,729800598,"a277_032500"},
{8,0,729800010,"a020_032501"},
{8,1,729800029,"a021_032501"},
{8,3,729800067,"a023_032501"},
{8,5,729800105,"a025_032501"},
{8,6,729800124,"a026_032501"},
{8,7,729800143,"a027_032501"},
{8,8,729800162,"a028_032501"},
{8,9,729800181,"a029_032501"},
{8,10,729800485,"a050_032501"},
{8,12,729800523,"a061_032501"},
{8,13,729800561,"a090_032501"},
{8,14,729800580,"a120_032501"},
{8,16,729800618,"a280_032501"},
{8,2,729800048,"a022_032501"},
{8,4,729800086,"a024_032501"},
{8,17,729800637,"a277_032501"},
{8,15,729800599,"a277_032501"},
{5,0,729800007,"a020_032000"},
{5,1,729800026,"a021_032000"},
{5,3,729800064,"a023_032000"},
{5,5,729800102,"a025_032000"},
{5,6,729800121,"a026_032000"},
{5,7,729800140,"a027_032000"},
{5,8,729800159,"a028_032000"},
{5,9,729800178,"a029_032000"},
{5,10,729800482,"a050_032000"},
{5,11,729800501,"a060_032000"},
{5,12,729800520,"a061_032000"},
{5,16,729800615,"a280_032000"},
{5,2,729800045,"a022_032000"},
{5,19,729800672,"a271_032000"},
{5,18,729800653,"a277_032000"},
{10,18,729800660,"a277_032000"},
{5,17,729800634,"a277_032000"},
{5,15,729800596,"a277_032000"},
{6,0,729800008,"a020_032010"},
{6,1,729800027,"a021_032010"},
{6,3,729800065,"a023_032010"},
{6,5,729800103,"a025_032010"},
{6,6,729800122,"a026_032010"},
{6,7,729800141,"a027_032010"},
{6,8,729800160,"a028_032010"},
{6,9,729800179,"a029_032010"},
{6,10,729800483,"a050_032010"},
{6,11,729800502,"a060_032010"},
{6,12,729800521,"a061_032010"},
{6,16,729800616,"a280_032010"},
{6,2,729800046,"a022_032010"},
{6,19,729800673,"a271_032010"},
{6,18,729800654,"a277_032010"},
{11,18,729800661,"a277_032010"},
{6,17,729800635,"a277_032010"},
{6,15,729800597,"a277_032010"},
{4,0,729800004,"a020_030505"},
{4,1,729800023,"a021_030505"},
{4,3,729800061,"a023_030505"},
{4,5,729800099,"a025_030505"},
{4,6,729800118,"a026_030505"},
{4,7,729800137,"a027_030505"},
{4,8,729800156,"a028_030505"},
{4,9,729800175,"a029_030505"},
{4,10,729800479,"a050_030505"},
{4,11,729800498,"a060_030505"},
{4,12,729800517,"a061_030505"},
{4,13,729800555,"a090_030505"},
{4,14,729800574,"a120_030505"},
{4,16,729800612,"a280_030505"},
{4,2,729800042,"a022_030505"},
{4,19,729800669,"a271_030505"},
{4,17,729800631,"a277_030505"},
{4,15,729800593,"a277_030505"},
{2,0,729800002,"a020_030500"},
{2,1,729800021,"a021_030500"},
{2,3,729800059,"a023_030500"},
{2,5,729800097,"a025_030500"},
{2,6,729800116,"a026_030500"},
{2,7,729800135,"a027_030500"},
{2,8,729800154,"a028_030500"},
{2,9,729800173,"a029_030500"},
{2,10,729800477,"a050_030500"},
{2,11,729800496,"a060_030500"},
{2,12,729800515,"a061_030500"},
{2,13,729800553,"a090_030500"},
{2,14,729800572,"a120_030500"},
{2,16,729800610,"a280_030500"},
{2,2,729800040,"a022_030500"},
{2,19,729800667,"a271_030500"},
{2,17,729800629,"a277_030500"},
{2,15,729800591,"a277_030500"},
{3,0,729800003,"a020_030501"},
{3,1,729800022,"a021_030501"},
{3,3,729800060,"a023_030501"},
{3,5,729800098,"a025_030501"},
{3,6,729800117,"a026_030501"},
{3,7,729800136,"a027_030501"},
{3,8,729800155,"a028_030501"},
{3,9,729800174,"a029_030501"},
{3,10,729800478,"a050_030501"},
{3,11,729800497,"a060_030501"},
{3,12,729800516,"a061_030501"},
{3,13,729800554,"a090_030501"},
{3,14,729800573,"a120_030501"},
{3,16,729800611,"a280_030501"},
{3,2,729800041,"a022_030501"},
{3,17,729800630,"a277_030501"},
{3,15,729800592,"a277_030501"},
{0,0,729800000,"a020_030000"},
{0,1,729800019,"a021_030000"},
{0,3,729800057,"a023_030000"},
{0,5,729800095,"a025_030000"},
{0,6,729800114,"a026_030000"},
{0,7,729800133,"a027_030000"},
{0,8,729800152,"a028_030000"},
{0,9,729800171,"a029_030000"},
{0,10,729800475,"a050_030000"},
{0,12,729800513,"a061_030000"},
{0,16,729800608,"a280_030000"},
{0,2,729800038,"a022_030000"},
{0,4,729800076,"a024_030000"},
{0,19,729800665,"a271_030000"},
{0,17,729800627,"a999_020211"},
{0,15,729800589,"a277_030000"},
{1,0,729800001,"a020_030010"},
{1,1,729800020,"a021_030010"},
{1,3,729800058,"a023_030010"},
{1,5,729800096,"a025_030010"},
{1,6,729800115,"a026_030010"},
{1,7,729800134,"a027_030010"},
{1,8,729800153,"a028_030010"},
{1,9,729800172,"a029_030010"},
{1,10,729800476,"a050_030010"},
{1,12,729800514,"a061_030010"},
{1,16,729800609,"a280_030010"},
{1,2,729800039,"a022_030010"},
{1,4,729800077,"a024_030010"},
{1,19,729800666,"a271_030010"},
{1,17,729800628,"a060_030020"},
{1,15,729800590,"a277_030010"}}};
std::uint64_t v10StageMask{},v10GroupMask{},v10NextSample{};int v10Stage=-1,v10Group=-1;UP v10Actor{},v10Data{};U32 v10Map{};bool v10ResourceLatched{};
int SingleBit(std::uint64_t mask) noexcept {
 if(!mask||(mask&(mask-1)))return -1;int n=0;while((mask>>n)!=1)++n;return n;
}
template<class Reader> std::array<unsigned,4> DecodeResourceSnapshot(Reader read) {
 std::array<unsigned,4> out{};
 for(int c=0;c<4;++c)for(int bit=0;bit<16;++bit)if(read(9492000+c*16+bit))out[c]|=1u<<bit;
 return out;
}
void V10ObserveTick(UP actor) noexcept {
 if(!installed.load())return;const auto now=GetTickCount64();if(now<v10NextSample)return;v10NextSample=now+25;
 const UP data=LocalData();const U32 map=ReadRewardMap();
 if(actor!=v10Actor||data!=v10Data||map!=v10Map){v10StageMask=v10GroupMask=0;v10Stage=v10Group=-1;v10ResourceLatched=false;v10Actor=actor;v10Data=data;v10Map=map;}
 if(!actor||!data)return;
 const bool snapshotReady=Has(actor,9492064);
 if(snapshotReady&&!v10ResourceLatched){
  const auto values=DecodeResourceSnapshot([&](int id){return Has(actor,id);});const bool overflow=Has(actor,9492065);
  Log("RAIDER_TOP_RECOVERY_RECEIVER|hp_before=%u|hp_after=%u|fp_before=%u|fp_after=%u|hp_delta=%d|fp_delta=%d|snapshot_status=%s|source=HKS_env_GetHP_GetFP|window_frames=2|native_memory_layout_assumptions=0|resource_writes=0",values[0],values[1],values[2],values[3],int(values[1])-int(values[0]),int(values[3])-int(values[2]),overflow?"OVERFLOW_REJECTED":"VALID");
 }
 v10ResourceLatched=snapshotReady;
 if(!Raider(actor)||!Alive(actor)){v10StageMask=v10GroupMask=0;v10Stage=v10Group=-1;return;}
 std::uint64_t stages=0,groups=0;
 for(std::size_t i=0;i<V10Stages.size();++i)if(Has(actor,V10Stages[i]))stages|=1ull<<i;
 for(std::size_t i=0;i<V10Groups.size();++i)if(Has(actor,V10Groups[i]))groups|=1ull<<i;
 const auto newStages=stages&~v10StageMask,newGroups=groups&~v10GroupMask;
 const int stage=SingleBit(newStages),group=SingleBit(newGroups);
 if(stage>=0)v10Stage=stage;if(group>=0)v10Group=group;
 if(!groups)v10Group=-1;if(!stages)v10Stage=-1;
 if(stage>=0&&v10Group>=0)for(const auto& a:V10Actions)if(a.stage==v10Stage&&a.group==v10Group){
  Log("RAIDER_FOLLOWUP_SPEED|anim=%u|route=private_tae|rate=1.5|physical=%s|actual_TAE_start_marker=1|marker_stage=%d|marker_group=%d|variable_route_disabled=1",a.animation,a.physical,V10Stages[v10Stage],V10Groups[v10Group]);break;
 }
 if(newStages&&stage<0)Log("RAIDER_FOLLOWUP_SPEED|status=AMBIGUOUS_START_MARKERS|not_claimed_success");
 v10StageMask=stages;v10GroupMask=groups;
}
void ObserveScholarThrow(UP body,U32 attack,int fx) noexcept {
 if(attack!=9488100||fx!=300181||scholarThrowReports.fetch_add(1)>=128)return;
 const auto d=QuaternionForward(Read<Position>(body+0x20));
 Log("SCHOLAR_FLASK_THROW|route=native_direct_unverified|entry=TAE65_238_success_SpEffect275|used_dir=%.4f,%.4f,%.4f|aim_hook=0|camera_hook=0|relay=0|firepot_entry_equivalence=NOT_PROVEN|owner_not_inferred_from_local_player",double(d.x),double(d.y),double(d.z));
}
#ifdef NATIVE_SELFTEST
int V10Fixtures(){
 for(Position f:std::array<Position,4>{{{0,0,1,0},{1,0,0,0},{0,0,-1,0},{-1,0,0,0}}}){
  const Position o{12,3,9,0},p{o.x+3*f.x+2*f.z,o.y,o.z+3*f.z-2*f.x,0};LocalRockSample s{};
  if(!LocalRock(o,f,p,f,s)||std::fabs(s.fwd-3)>0.0001f||std::fabs(s.right-2)>0.0001f||std::fabs(s.yaw)>0.0001f)return 181;
 }
 LocalRockSample s{};const float qSine=std::sqrt(0.5f);if(!LocalRock({},Position{0,0,1,0},{},QuaternionForward({0,qSine,0,qSine}),s)||std::fabs(s.yaw-90)>0.001f)return 182;
 const std::array<unsigned,4> expected={0,65535,127,43690};
 const auto decoded=DecodeResourceSnapshot([&](int id){const int n=id-9492000;return (expected[n/16]>>(n%16))&1u;});if(decoded!=expected)return 183;
 if(SingleBit(3)!=-1||SingleBit(0)!=-1||SingleBit(1ull<<20)!=20)return 184;
 for(const auto& a:V10Actions)if(a.stage<0||a.group<0||a.stage>=int(V10Stages.size())||a.group>=int(V10Groups.size())||a.animation<729800000||a.animation>729800719)return 185;
 puts("RAIDER_ROCK_LOCAL_SELFTEST_PASS|four_headings|right_positive|yaw_positive_right|no_transform_writes|not_gameplay");
 puts("RAIDER_RESOURCE_SNAPSHOT_SELFTEST_PASS|typed_HKS_env_bit_bridge|four_channels|no_FP_offset_guess|not_gameplay");
 puts("RAIDER_PRIVATE_TAE_LOG_SELFTEST_PASS|exact_reserved_action_map|no_variable_rate_success_claim|not_gameplay");return 0;
}
#endif
