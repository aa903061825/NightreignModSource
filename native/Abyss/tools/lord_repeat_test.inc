//  nightlord repeat protection (abyss_lord_repeat.h) over a private NightBossMenuParam copy built from the
//  rows. The stand-in for 0xE7DDB0 draws like the native one (rows in order, weight at +0x30+2*grade,
// lord id or id-10, 8/9 only with the DLC byte, first cumulative weight above the roll).
static unsigned lordRepeatCases=0;
namespace lord_repeat_test {
struct Row{int id;std::uint16_t w[5];};
static const Row rows[]={
 {0,{1000,800,650,500,500}},{1,{1000,800,650,500,500}},{2,{1000,800,650,500,500}},{3,{100,80,65,50,50}},
 {4,{1000,800,650,500,500}},{5,{1000,800,650,500,500}},{6,{1000,800,650,500,500}},{7,{1000,1000,1000,1000,1000}},
 {8,{1000,800,650,500,500}},{9,{1000,1000,1000,1000,1000}},
 {10,{0,200,350,500,500}},{11,{0,200,350,500,500}},{12,{0,200,350,500,500}},{13,{0,20,35,50,50}},
 {14,{0,200,350,500,500}},{15,{0,200,350,500,500}},{16,{0,200,350,500,500}},{18,{0,200,350,500,500}},
 {100,{0,0,0,0,0}},{3000,{0,0,0,0,0}},{3001,{0,0,0,0,0}}};
static std::vector<std::uint8_t> table;
static std::uint32_t rng=0x9E3779B9u;
static unsigned originalCalls=0;
static std::vector<std::uint8_t> Build(const char* type=abyss_lord_repeat::paramType){
 const std::size_t n=std::size(rows),dir=0x40+n*0x18,data=dir,typeAt=data+n*abyss_lord_repeat::rowSize,names=typeAt+64;
 std::vector<std::uint8_t> p(names+16,0);
 *reinterpret_cast<std::uint32_t*>(p.data())=std::uint32_t(names);
 *reinterpret_cast<std::uint16_t*>(p.data()+0xA)=std::uint16_t(n);
 *reinterpret_cast<std::uint64_t*>(p.data()+0x10)=typeAt;
 std::memcpy(p.data()+typeAt,type,std::strlen(type)+1);
 for(std::size_t i=0;i<n;++i){
  auto* e=p.data()+0x40+i*0x18;*reinterpret_cast<std::int32_t*>(e)=rows[i].id;
  const std::uint64_t at=data+i*abyss_lord_repeat::rowSize;*reinterpret_cast<std::uint64_t*>(e+8)=at;
  for(int g=0;g<5;++g)*reinterpret_cast<std::uint16_t*>(p.data()+at+0x32+2*g)=rows[i].w[g];
 }
 return p;
}
static std::uint8_t* Locate(){return table.empty()?nullptr:table.data();}
static double Next(){rng^=rng<<13;rng^=rng>>17;rng^=rng<<5;return double(rng>>8)/16777216.0;}
static std::uint16_t Weight(const std::uint8_t* p,std::size_t i,int grade){
 const auto at=*reinterpret_cast<const std::uint64_t*>(p+0x40+i*0x18+8);
 return *reinterpret_cast<const std::uint16_t*>(p+at+0x30+2*grade);
}
static bool __fastcall NativeDraw(int grade,bool dlc,std::uint8_t* lord,std::uint8_t* everdark){
 ++originalCalls;*lord=0xFF;*everdark=0;
 if(table.empty())return false;
 const auto* p=table.data();const auto n=*reinterpret_cast<const std::uint16_t*>(p+0xA);
 std::uint32_t total=0;std::vector<std::pair<int,std::uint32_t>> cum;
 for(std::size_t i=0;i<n;++i){
  const int id=*reinterpret_cast<const std::int32_t*>(p+0x40+i*0x18);
  const int l=abyss_lord_repeat::LordOf(id);
  if((l==8||l==9)&&!dlc)continue;
  const auto w=Weight(p,i,grade);if(!w)continue;
  total+=w;cum.push_back({id,total});
 }
 if(!total)return false;
 const auto r=std::uint32_t(Next()*double(total));
 for(const auto& c:cum)if(r<c.second){*lord=std::uint8_t(c.first<10?c.first:c.first-10);*everdark=c.first>=10;return true;}
 return false;
}
// Odds per lord (0..9) with the given history, from the weights as the hook leaves them during the call.
static std::array<double,10> Expected(abyss_lord_repeat::History h,int grade,bool dlc){
 std::array<double,10> w{};double total=0;
 for(const auto& r:rows){
  const int l=abyss_lord_repeat::LordOf(r.id);if(l<0||((l==8||l==9)&&!dlc))continue;
  const double v=abyss_lord_repeat::Scaled(r.w[grade-1],abyss_lord_repeat::Keep(h,l));w[l]+=v;total+=v;
 }
 for(auto& v:w)v/=total;return w;
}
}
static void TestLordRepeat(){
 namespace r=abyss_lord_repeat;namespace t=lord_repeat_test;
 // Pure rules.
 Check(r::Keep(r::Empty,4)==100&&r::LordOf(13)==3&&r::LordOf(18)==8&&r::LordOf(100)==-1&&r::LordOf(3000)==-1,"lord mapping");
 r::History h=r::Empty;h=r::Push(h,2);h=r::Push(h,5);h=r::Push(h,0);
 Check(r::At(h,0)==0&&r::At(h,1)==5&&r::At(h,2)==2&&r::Keep(h,0)==0&&r::Keep(h,5)==50&&r::Keep(h,2)==75&&r::Keep(h,4)==100,"0/50/75 by recency");
 Check(r::Push(h,0)==h,"the lord already in front shifted the list");
 Check(r::At(r::Push(h,7),0)==7&&r::At(r::Push(h,7),1)==0&&r::At(r::Push(h,7),2)==5,"oldest entry not dropped");
 Check(r::Keep(r::Push(r::Push(h,5),0),5)==50&&r::Keep(0xFF050005u,5)==0,"repeated lord takes the strictest share");
 Check(r::Scaled(500,0)==0&&r::Scaled(500,50)==250&&r::Scaled(50,75)==37&&r::Scaled(1,50)==1&&r::Scaled(0,75)==0&&r::Scaled(1000,100)==1000,"scaling");
 char text[16];r::Format(h,text,sizeof text);Check(!strcmp(text,"0,5,2"),"format");
 Check(r::Parse("0,5,2")==h&&r::Parse("")==r::Empty&&r::Parse("x")==r::Empty&&r::At(r::Parse("7"),0)==7&&r::At(r::Parse("7"),1)==0xFF&&r::Parse("12,3")==r::Empty,"parse");
 ++lordRepeatCases;
 // Hook over the private table.
 r::locate=t::Locate;r::original=t::NativeDraw;r::enabled=true;r::repeat=true;r::levels=r::DefaultLevels;r::logger=nullptr;
 t::table=t::Build();const auto pristine=t::table;
 std::uint8_t lord=0,ev=0;
 r::history=r::Empty;t::originalCalls=0;
 Check(r::Draw(5,true,&lord,&ev)&&t::originalCalls==1&&t::table==pristine,"empty history changed the native draw");
 r::history=h;
 {   // Inside the call: recent lords and their Everdark rows scaled at the drawn grade only.
  static bool seen=false;seen=false;
  r::original=[](int grade,bool dlc,std::uint8_t* l,std::uint8_t* e)->bool{
   const auto* p=t::table.data();
   auto w=[&](std::size_t i,int g){return t::Weight(p,i,g);};
   seen=grade==5&&w(0,5)==0&&w(10,5)==0&&w(5,5)==250&&w(15,5)==250&&w(2,5)==375&&w(12,5)==375&&w(4,5)==500&&w(14,5)==500&&
        w(0,4)==500&&w(2,1)==1000;
   return t::NativeDraw(grade,dlc,l,e);
  };
  Check(r::Draw(5,true,&lord,&ev)&&seen,"weights during the call");
  Check(t::table==pristine,"weights not restored after the call");
  r::original=t::NativeDraw;
 }
 ++lordRepeatCases;
 for(const bool dlc:{true,false})for(const int grade:{5,1}){   // Draw frequencies against the scaled weights.
  std::array<unsigned,10> got{};const unsigned n=200000;
  for(unsigned i=0;i<n;++i){Check(r::Draw(grade,dlc,&lord,&ev)&&lord<=9,"no lord drawn");++got[lord];}
  const auto want=t::Expected(h,grade,dlc);
  for(int l=0;l<10;++l)Check(std::abs(double(got[l])/n-want[l])<0.004,"draw frequency off the scaled weights");
  Check(got[0]==0&&(dlc||(got[8]==0&&got[9]==0)),"most recent lord or a DLC lord without DLC drawn");
  Check(t::table==pristine,"weights not restored after many draws");
  ++lordRepeatCases;
 }
 {   // Runs in a row: with every run counted, the last lord never repeats and the second-last at half odds.
  std::array<double,2> rate{};
  for(int mode=0;mode<2;++mode){
   r::history=r::Empty;r::enabled=true;r::repeat=mode==1;unsigned repeat=0,second=0;std::uint8_t prev=0xFF,prev2=0xFF;const unsigned n=100000;
   for(unsigned i=0;i<n;++i){
    Check(r::Draw(5,true,&lord,&ev),"chain draw failed");
    repeat+=lord==prev;second+=lord==prev2;prev2=prev;prev=lord;
    r::history=r::Push(r::history.load(),lord);
   }
   if(mode==1)Check(repeat==0,"a lord came twice in a row");
   rate[mode]=double(second)/n;
   if(mode==0)Check(double(repeat)/n>0.09,"native draw lost its repeats");
  }
  Check(rate[1]<rate[0]*0.75,"second-last lord not held back");
  r::enabled=true;r::repeat=true;
  ++lordRepeatCases;
 }
 {   // Nothing left after scaling (only the last lord weighted): the native draw untouched.
  t::table=t::Build();
  for(std::size_t i=1;i<std::size(t::rows);++i){const auto at=*reinterpret_cast<std::uint64_t*>(t::table.data()+0x40+i*0x18+8);
   for(int g=0;g<5;++g)*reinterpret_cast<std::uint16_t*>(t::table.data()+at+0x32+2*g)=0;}
  const auto only=t::table;r::history=r::Parse("0");
  Check(r::Draw(5,true,&lord,&ev)&&lord==0&&t::table==only,"empty pool after scaling not left native");
  t::table=t::Build("SOME_OTHER_PARAM_ST");const auto other=t::table;r::history=h;
  Check(r::Draw(5,true,&lord,&ev)&&t::table==other,"a table of another type was written");
  t::table.clear();Check(r::Draw(5,true,&lord,&ev)==false,"no table: native call skipped");   // stand-in has no table either
  ++lordRepeatCases;
 }
 {   // Counting: once per field stay, on day 3, valid lords only; the hub ends the stay.
  r::history=r::Empty;r::Note note{};r::History out=0;
  Check(!r::Observe(note,true,false,false,true,4,out),"day 1 counted");
  Check(!r::Observe(note,true,false,true,false,0xFF,out),"unknown lord counted");
  Check(r::Observe(note,true,false,true,true,4,out)&&r::At(out,0)==4,"day 3 not counted");
  Check(!r::Observe(note,true,false,true,true,4,out)&&!r::Observe(note,false,false,false,false,0,out),"one stay counted twice");
  Check(!r::Observe(note,true,true,false,false,0,out),"hub counted");
  Check(!r::Observe(note,true,false,true,true,4,out)&&r::history.load()==r::Push(r::Empty,4),"same lord again shifted the list");
  Check(!r::Observe(note,true,true,false,false,0,out)&&r::Observe(note,true,false,true,true,7,out)&&r::At(out,0)==7&&r::At(out,1)==4,"next run not counted");
  ++lordRepeatCases;
 }
 r::locate=r::NativeTable;r::original=nullptr;r::enabled=false;r::repeat=false;r::history=r::Empty;t::table.clear();
}
