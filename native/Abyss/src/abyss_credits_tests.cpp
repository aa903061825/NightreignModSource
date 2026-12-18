// Targeted offline checks for the untrusted names and real-time roll state.
#include "abyss_credits.h"
#include "abyss_credits_music.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <set>

int main(int argc,char** argv){
    using namespace abyss_credits;
    int checks=0,failed=0;
    auto check=[&](bool ok,const char* name){++checks;if(!ok){++failed;printf("FAIL %s\n",name);}};
    std::vector<Supporter> list;
    check(Parse(R"({"supporters":[" 猫 ",{"name":"猫","tier":5,"early":true,"since":"2025-02"},{"name":"猫","tier":2,"since":"2024-01"},{"name":"月","tier":9},{"name":"星","tier":-2},"　全角☆",{"name":"夜","tier":3}]})",list),"mixed schema");
    check(list.size()==5,"duplicate names merged and trimmed");
    check(list[0].name=="猫"&&list[0].tier==5&&list[0].early&&list[0].since=="2024-01","higher tier / early / oldest since");
    check(list[1].name=="月"&&list[1].tier==5&&list[2].tier==3&&list.back().tier==0,"descending and clamped tiers");
    check(Parse(R"({"supporters":[{"name":"\u65e5\u672c\ud840\udc00","tier":2,"early":false},"한국어","ａｂｃ！"]})",list)&&list.size()==3&&list[0].name=="日本𠀀","UTF-16 surrogate and CJK / fullwidth");
    check(Parse(R"({"extra":{"nested":[null,false,12.5e-2]},"supporters":[null,4,{},"",{"name":"a\nb\u0000c"},"a\tb\u0000c"]})",list)&&list.size()==1&&list[0].name=="a b c","unknown fields / controls / unusable entries");
    check(Parse(R"({"supporters":[]})",list)&&list.empty(),"valid empty list");
    for(const char* bad:{"{}","[]",R"({"supporters":null})",R"({"supporters":["x",]})",R"({"supporters":["\ud800"]})",R"({"supporters":["\udc00"]})",R"({"supporters":[],"supporters":[]})",R"({"supporters":[]} trailing)",R"({"supporters":[{"name":"x","tier":01}]})"})
        check(!Parse(bad,list)&&list.empty(),"reject malformed JSON");
    check(!Parse(std::string("{\"supporters\":[\"")+char(0xff)+"\"]}",list),"reject invalid UTF-8");
    check(!Parse(std::string(1024*1024+1,' '),list),"response byte bound");
    check(!Parse("{\"supporters\":[\""+std::string(4097,'x')+"\"]}",list),"name byte bound");
    check(!Parse("{\"extra\":"+std::string(30,'[')+"0"+std::string(30,']')+",\"supporters\":[]}",list),"JSON depth bound");
    auto sample=Sample();std::set<int> tiers;for(const auto& s:sample)tiers.insert(s.tier);
    check(sample.size()==40&&tiers.size()==6,"preview sample covers every tier");
    Motion m;check(m.Alpha()==0,"initial transparent");
    for(int i=0;i<5;++i)m.Advance(.1f,false,1000,false);
    check(m.Alpha()==1&&m.offset==0,"half second fade / no scroll while loading");
    m.Advance(.1f,false,1000,true);float normal=m.offset;
    m.Advance(.1f,true,1000,true);check(std::abs(m.offset-normal*7)<.001f,"hold accelerates exactly six times");
    float old=m.offset;m.Advance(.1f,false,1000,true);check(std::abs(m.offset-old-normal)<.001f,"release restores normal speed");
    m.offset=1000;m.ending=0;
    for(int i=0;i<29;++i)check(!m.Advance(.1f,true,1000,true),"end hold uses real time even when held");
    check(m.Alpha()>.99f,"three second hold before fade");
    m.Advance(.1f,false,1000,true);for(int i=0;i<4;++i)m.Advance(.1f,false,1000,true);
    check(std::abs(m.Alpha()-.5f)<.01f,"0.8 second fade midpoint");
    for(int i=0;i<5;++i)m.Advance(.1f,false,1000,true);
    check(m.Advance(.1f,false,1000,true)&&m.Alpha()==0,"roll automatically closes");
    // the music box offline. 60 s: held 20-26 s, the closing chord at 50 s, stopped at 56 s. argv[1]: a WAV.
    {
        using namespace abyss_credits::music;
        printf("CREDITS_MUSIC room_power=%.4f (launcher convolver ~0.15)\n",Synth::RoomPowerGain());
        Synth synth;check(synth.Done(),"silent before start");
        synth.Start(1);
        std::vector<float> all;std::vector<float> block(1024*2);
        float peak=0;double sum=0;size_t n=0;bool finite=true;
        for(int b=0;b<60*kRate/1024;++b){
            const float t=float(b)*1024/kRate;
            synth.Fast(t>=20&&t<26);
            if(t>=50)synth.Finish();
            if(t>=56)synth.Stop();
            synth.Render(block.data(),1024);
            for(float v:block){finite=finite&&std::isfinite(v);peak=std::max(peak,std::fabs(v));sum+=double(v)*v;++n;}
            all.insert(all.end(),block.begin(),block.end());
        }
        check(finite,"music finite");check(synth.Done(),"music faded after stop");
        check(peak>.05f&&peak<.5f,"music peak in range");
        printf("CREDITS_MUSIC peak=%.3f (%.1f dBFS) rms=%.4f (%.1f dBFS)\n",peak,20*std::log10(peak),std::sqrt(sum/n),10*std::log10(sum/n));
        if(argc>1)if(FILE* f=fopen(argv[1],"wb")){
            const unsigned data=unsigned(all.size()*2),rate=kRate,bytes=rate*4;const unsigned short fmt=1,ch=2,align=4,bits=16;const unsigned riff=36+data,sixteen=16;
            fwrite("RIFF",1,4,f);fwrite(&riff,4,1,f);fwrite("WAVEfmt ",1,8,f);fwrite(&sixteen,4,1,f);fwrite(&fmt,2,1,f);fwrite(&ch,2,1,f);
            fwrite(&rate,4,1,f);fwrite(&bytes,4,1,f);fwrite(&align,2,1,f);fwrite(&bits,2,1,f);fwrite("data",1,4,f);fwrite(&data,4,1,f);
            for(float v:all){const short s=short(std::clamp(v,-1.f,1.f)*32767);fwrite(&s,2,1,f);}
            fclose(f);
        }
    }
    printf("CREDITS_DATA_MOTION checks=%d failed=%d\n",checks,failed);
    return failed?1:0;
}
