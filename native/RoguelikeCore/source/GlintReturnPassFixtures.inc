namespace glint_pass_fixture {
glint_pass::V native{};unsigned calls{};float receivedDt{};
void __fastcall Follow(void* body,void*,float dt){++calls;receivedDt=dt;memcpy(static_cast<U8*>(body)+0x30,&native,3*sizeof(float));}
}
int GlintReturnPassFixtures(){
 using namespace glint_pass;
 unsigned assertions=0;
 for(int attack=89726998;attack<=89727005;++attack)for(int fx:{523093,523094,0})for(unsigned follow=0;follow<6;++follow){
  if(Selected(attack,fx,follow,3.F)!=(attack>=89727000&&attack<=89727003&&fx==523093&&follow==5))return 1;++assertions;
 }
 Track t{};V out{};const Fall plain{13,0,13,0};
 if(!Advance(t,{0,-60,0,0},{0,-13,0,0},6,plain,out)||t.released||std::fabs(out.y+13)>1.e-5F||out.x!=0)return 2;++assertions;
 // the fall of the shipped row: nine metres up, 13 m/s gaining 40 m/s2 up to 25, straight down, released two metres off; the same at 30, 60 and 120 fps
 for(float fps:{30.F,60.F,120.F}){Track f{};float y=9,age=0,last=0;bool ok=true;int n=0;
  while(y>1.F&&++n<400){V v{};const float before=y;if(!Advance(f,{0,(1.F-y)*6,0,0},{0,18,0,0},6,Fall{13,40,25,age},v)){ok=false;break;}
   if(v.x!=0||v.z!=0||-v.y<last-1.e-4F||-v.y<13||-v.y>25.001F||f.released!=(before-1.F<=2.F))ok=false;
   last=-v.y;y+=v.y/fps;age+=1.F/fps;}
  if(!ok||age<.35F||age>.47F)return 13;++assertions;}
 if(std::fabs(Speed({13,40,25,0},20,6)-61)>1.e-3F||std::fabs(Speed({13,40,25,1},12,6)-25)>1.e-3F||std::fabs(Speed({13,40,0,1},3,6)-13)>1.e-3F)return 14;++assertions;
 if(!Advance(t,{0,-6,0,0},{0,-18,0,0},6,plain,out)||std::fabs(out.y+13)>1.e-5F)return 3;++assertions;
 if(!Advance(t,{0,6,0,0},{0,-13,0,0},6,plain,out)||out.y!=-13)return 4;++assertions;
 for(int frame=0;frame<180;++frame){if(!Advance(t,{4,5,6,0},out,6,plain,out)||out.y!=-13||out.x!=0||out.z!=0)return 5;++assertions;}
 Track stopped{};if(!Advance(stopped,{},{0,-13,0,0},6,plain,out)||out.y!=-13)return 6;++assertions;
 Track missing{};if(Advance(missing,{},{},6,plain,out)||Advance(missing,{0,1,0,0},{},0,plain,out))return 7;++assertions;
 // Execute the actual hook with the Win64 (pointer,pointer,float) ABI, mock only
 // the original native velocity computation and its three image-owned constants.
 constexpr UP span=coefficientRva-numeratorRva+16;
 auto constants=static_cast<U8*>(VirtualAlloc(nullptr,span,MEM_RESERVE|MEM_COMMIT,PAGE_READWRITE));if(!constants)return 8;
 const UP savedBase=imageBase;imageBase=reinterpret_cast<UP>(constants)-numeratorRva;
 const float n=1,d=1.F/30.F,c=.2F;memcpy(constants,&n,4);memcpy(constants+denominatorRva-numeratorRva,&d,4);memcpy(constants+coefficientRva-numeratorRva,&c,4);
 const bool oldInstalled=installed.load(),oldEnabled=enabled.load();auto savedOriginal=original;installed=true;enabled=true;original=&glint_pass_fixture::Follow;
 alignas(16) std::array<U8,0x800> body{};std::array<U8,0x200> param{};
 const int attack=89727000,fx=523093;const float life=3,speed=13;memcpy(param.data(),&attack,4);memcpy(param.data()+4,&fx,4);memcpy(param.data()+0x10,&life,4);memcpy(param.data()+0x28,&speed,4);param[0x9A]=5;
 UP pointer=reinterpret_cast<UP>(param.data());const UP receiver=reinterpret_cast<UP>(body.data());memcpy(body.data()+0x2D4,&life,4);Birth(receiver,pointer,3,{0,-13,0,0});
 glint_pass_fixture::native={0,-6,0,0};GlintReturnFollowHook(body.data(),&pointer,.125F);
 int result=0;auto got=Read<V>(receiver+0x30);if(got.y!=-13||glint_pass_fixture::receivedDt!=.125F||glint_pass_fixture::calls!=1)result=9;++assertions;
 glint_pass_fixture::native={0,6,0,0};GlintReturnFollowHook(body.data(),&pointer,.25F);if(Read<V>(receiver+0x30).y!=-13)result=10;++assertions;
 param[0x9A]=0;GlintReturnFollowHook(body.data(),&pointer,.25F);if(Read<V>(receiver+0x30).y!=6)result=11;++assertions;
 param[0x9A]=5;float remaining=2;memcpy(body.data()+0x2D4,&remaining,4);GlintReturnFollowHook(body.data(),&pointer,.25F);
 Birth(receiver,pointer,3,{0,-13,0,0});glint_pass_fixture::native={0,-60,0,0};GlintReturnFollowHook(body.data(),&pointer,.25F);if(std::fabs(Read<V>(receiver+0x30).y+13)>1.e-4F)result=12;++assertions;
 imageBase=savedBase;installed=oldInstalled;enabled=oldEnabled;original=savedOriginal;tracks={};replaceNext=0;VirtualFree(constants,0,MEM_RELEASE);
 if(result)return result;std::printf("GLINT_RETURN_PASS_FIXTURES|PASS|assertions=%u|actual_hook_abi=1|real_game=0\n",assertions);return 0;
}
