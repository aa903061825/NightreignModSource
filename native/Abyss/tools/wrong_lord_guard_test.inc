//  field case: three players on Libra, a fourth back on day 3 without a lord set (abyss_lord_guard.h).
static void WrongLord(){
 using namespace abyss_native_lord;
 std::array<unsigned char,256> session{};std::vector<unsigned char> image(getEverdarkRva+16);
 // lordImage may already hold RejoinLord's image: Slot() is resolved once per process, so this runs in its own process.
 lordImage=reinterpret_cast<HMODULE>(image.data());
 const auto data=reinterpret_cast<std::uintptr_t>(session.data());std::memcpy(image.data()+256,&data,sizeof data);
 const auto getter=[&](int rva,const unsigned char* tail){const int disp=256-rva-7;auto p=image.data()+rva;std::memcpy(p,getterHead,3);std::memcpy(p+3,&disp,4);std::memcpy(p+7,tail,8);};
 getter(getLordRva,getLordTail);getter(getEverdarkRva,getEverdarkTail);
 const auto unset=[&]{session.fill(0xCC);session[0xDF]=0xFF;session[0xE0]=0;};
 const auto repair=[&](Runtime& r){Lord room{};Pair now{};return std::string(abyss_lord_guard::RepairMissing(r,room,now));};
 constexpr std::uint32_t token=2239791431;
 abyss::Layers layers{};layers[0]=5;
 struct Party4 {Bus b;std::array<End,4> e;std::array<std::unique_ptr<Runtime>,4> r;};
 const auto start=[&](Party4& p,int count){
  testNow+=RejoinHoldMs;for(int i=0;i<count;++i)p.b.members.push_back(Id(i+1));
  for(int i=0;i<count;++i){p.e[i]={&p.b,Id(i+1)};p.r[i]=std::make_unique<Runtime>();p.r[i]->AttachForTest(Endpoint(p.e[i]));Tick(*p.r[i],p.e[i]);}
  p.r[0]->Publish(token,layers,Stage::Armed);for(int k=0;k<2;++k){testNow+=1000;for(int i=0;i<count;++i)Tick(*p.r[i],p.e[i]);}
  p.b.live=p.b.expJoined=true;p.r[0]->Publish(token,layers,Stage::Playing);p.r[0]->ObserveNativeStart(token);
  p.r[0]->SetLocalLord(token,4,0);
  for(int k=0;k<8;++k){testNow+=1000;for(int i=0;i<count;++i){Tick(*p.r[i],p.e[i]);p.r[i]->ObserveGame(true);}}
 };
 const auto run=[&](Party4& p,int count,std::uint64_t ms){for(std::uint64_t t=0;t<ms;t+=1000){testNow+=1000;for(int i=0;i<count;++i)if(p.r[i])Tick(*p.r[i],p.e[i]);}};
 const auto back=[&](Party4& p,int i){p.r[i]=std::make_unique<Runtime>();p.r[i]->AttachForTest(Endpoint(p.e[i]));};

 {Party4 p;start(p,4);
  Lord none{};Check(p.r[1]->RoomLord(none)&&none.lord==4,"a member can't see the room's lord");
  // Player 4 restarts; its run never re-attaches (no native B proof), but it sits in the room.
  back(p,3);p.e[3].seat46=true;run(p,4,3000);
  Check(!p.r[3]->Read().fresh,"fixture re-attached: not the field case");
  unset();Check(repair(*p.r[3])=="written"&&session[0xDF]==4&&session[0xE0]==0,"room lord not written over a missing one");
  Check(repair(*p.r[3])=="already_set","a set lord was touched");
  session[0xDF]=2;Check(repair(*p.r[3])=="already_set"&&session[0xDF]==2,"another set lord was overwritten without proof");
  // The repair missed: Gladius stands in player 4's arena.
  for(int i=0;i<3;++i)p.r[i]->SetLocalArena(true,4,0,true);
  p.r[3]->SetLocalArena(true,0,0,true);run(p,4,2000);
  Check(p.r[3]->Read().party.lobby==100&&p.r[1]->Read().party.lobby==200,"fixture: the returned player should still read A");
  auto v=p.r[3]->ArenaNow();Check(v.wrong&&v.right==3&&v.same==1&&v.room.lord==4,"wrong arena not recognised");
  for(int i=0;i<3;++i)Check(!p.r[i]->ArenaNow().wrong,"a player in the right arena was flagged");
  // The room's settings and lord can't be read for a while: the hold must not drop.
  const auto settings=p.b.data;const auto lords=p.b.lord;
  for(auto& [room,text]:p.b.data)text="junk";for(auto& [room,text]:p.b.lord)text.clear();
  testNow+=5000;Tick(*p.r[3],p.e[3]);Check(p.r[3]->ArenaNow().wrong,"a short gap let the kill through");
  p.b.data=settings;p.b.lord=lords;run(p,4,2000);Check(p.r[3]->ArenaNow().wrong,"not recognised after the gap");
  // Two of the three fall: the third can still win it. All three down: nobody would, so the kill counts.
  p.r[0]->SetLocalArena(true,4,0,false);p.r[1]->SetLocalArena(true,4,0,false);run(p,4,30000);Check(p.r[3]->ArenaNow().wrong,"held kill released with a teammate still up");
  p.r[2]->SetLocalArena(true,4,0,false);run(p,4,10000);Check(p.r[3]->ArenaNow().wrong,"released before the clear time");
  run(p,4,ArenaClearMs);Check(!p.r[3]->ArenaNow().wrong,"nobody left to win, but still held");
  p.r[1]->SetLocalArena(true,4,0,true);run(p,4,2000);Check(p.r[3]->ArenaNow().wrong,"revived teammate not counted");
  // Everyone else leaves.
  p.b.members={4};p.b.owner=4;for(int i=0;i<3;++i)p.r[i].reset();run(p,4,ArenaClearMs+3000);Check(!p.r[3]->ArenaNow().wrong,"alone and still held");
  p.r[3]->SetLocalArena(false,0xFF,0,false);run(p,4,2000);Check(!p.r[3]->ArenaNow().wrong,"verdict outlived the arena");
 }
 {Party4 p;start(p,2);
  p.r[0]->SetLocalArena(true,4,0,true);p.r[1]->SetLocalArena(true,0,0,true);run(p,2,2000);
  Check(p.r[1]->ArenaNow().wrong&&!p.r[0]->ArenaNow().wrong,"one against one judged wrong");
  p.r[1]->SetLocalArena(true,4,1,true);run(p,2,2000);Check(p.r[1]->ArenaNow().wrong,"Everdark form of the same lord not told apart");
  p.r[1]->SetLocalArena(true,4,0,true);run(p,2,ArenaClearMs+2000);Check(!p.r[1]->ArenaNow().wrong,"right arena still flagged");
 }
 {Party4 p;start(p,3); // the owner itself comes back without a lord; its earlier LordKey still names the run's
  back(p,0);p.e[0].seat46=true;run(p,3,2000);
  Lord room{};if(p.r[0]->RoomLord(room)){Check(room.lord==4,"owner read another lord");unset();Check(repair(*p.r[0])=="written"&&session[0xDF]==4,"returned owner not repaired");}
  p.r[0]->SetLocalArena(true,0,0,true);p.r[1]->SetLocalArena(true,4,0,true);p.r[2]->SetLocalArena(true,4,0,true);run(p,3,2000);
  Check(!p.r[1]->ArenaNow().wrong&&!p.r[2]->ArenaNow().wrong,"members flagged for the owner's wrong arena");
 }
 {Party4 p;start(p,4); // a room value that is itself wrong must not stop the majority
  for(int i=0;i<3;++i)p.r[i]->SetLocalArena(true,2,0,true);p.r[3]->SetLocalArena(true,4,0,true);run(p,4,2000);
  for(int i=0;i<3;++i)Check(!p.r[i]->ArenaNow().wrong,"majority held back by a wrong room value");
 }
 {Party4 p;start(p,3); // nobody else has reached an arena, or their builds say nothing: old behaviour
  p.r[2]->SetLocalArena(true,0,0,true);run(p,3,3000);Check(!p.r[2]->ArenaNow().wrong,"flagged without a teammate in the right arena");
  for(Id room:{100,200})p.b.arena[{room,Id(1)}]="A1:1:4:0:1",p.b.arena[{room,Id(2)}]="A1:2239791431:4:0:9";Tick(*p.r[2],p.e[2]);Check(!p.r[2]->ArenaNow().wrong,"another run's or a broken line counted");
 }
 Arena a{};Check(DecodeArena("A1:77:4:1:0",a)&&a.lord.token==77&&a.lord.lord==4&&a.lord.everdark==1&&!a.standing&&EncodeArena(a)=="A1:77:4:1:0","arena text not round-tripped");
 for(const char* bad:{"","A1:77:4:1","N1:77:4:1:1","A1:77:11:0:1","A1:0:4:0:1","A1:77:4:0:2","A2:77:4:0:1","A1:77:4:0:1:1"})Check(!DecodeArena(bad,a),bad);
}
