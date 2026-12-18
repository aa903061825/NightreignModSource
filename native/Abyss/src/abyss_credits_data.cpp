#include "abyss_credits.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

namespace abyss_credits {
namespace {
struct Json {
    const std::string& s; size_t p = 0;
    void ws() { while (p < s.size() && (s[p]==' ' || s[p]=='\r' || s[p]=='\n' || s[p]=='\t')) ++p; }
    bool eat(char c) { ws(); if (p < s.size() && s[p] == c) { ++p; return true; } return false; }
    void need(char c) { if (!eat(c)) throw std::runtime_error("json token"); }
    unsigned hex() {
        unsigned n=0;
        for (int i=0;i<4;++i) { if(p==s.size()) throw std::runtime_error("unicode"); char c=s[p++];
            int v=c>='0'&&c<='9'?c-'0':c>='a'&&c<='f'?c-'a'+10:c>='A'&&c<='F'?c-'A'+10:-1;
            if(v<0) throw std::runtime_error("unicode"); n=n*16+v; }
        return n;
    }
    static void utf8(std::string& out,unsigned c) {
        if(c<128) out+=char(c);
        else if(c<2048) {out+=char(0xc0|(c>>6));out+=char(0x80|(c&63));}
        else if(c<65536) {out+=char(0xe0|(c>>12));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
        else {out+=char(0xf0|(c>>18));out+=char(0x80|((c>>12)&63));out+=char(0x80|((c>>6)&63));out+=char(0x80|(c&63));}
    }
    std::string str() {
        need('"'); std::string r; bool closed=false;
        while(p<s.size()) {
            unsigned char c=s[p++]; if(c=='"') {closed=true;break;}
            if(c<32) throw std::runtime_error("control");
            if(c!='\\') {r+=char(c);continue;}
            if(p==s.size()) throw std::runtime_error("escape");
            switch(s[p++]) {
            case '"':r+='"';break;case '\\':r+='\\';break;case '/':r+='/';break;
            case 'b':r+='\b';break;case 'f':r+='\f';break;case 'n':r+='\n';break;case 'r':r+='\r';break;case 't':r+='\t';break;
            case 'u': {unsigned u=hex(); if(u>=0xd800&&u<=0xdbff) {if(p+2>s.size()||s[p]!='\\'||s[p+1]!='u')throw std::runtime_error("surrogate");p+=2;unsigned v=hex();if(v<0xdc00||v>0xdfff)throw std::runtime_error("surrogate");u=0x10000+((u-0xd800)<<10)+v-0xdc00;}else if(u>=0xdc00&&u<=0xdfff)throw std::runtime_error("surrogate");utf8(r,u);break;}
            default:throw std::runtime_error("escape");
            }
        }
        if(!closed || (!r.empty()&&!MultiByteToWideChar(CP_UTF8,MB_ERR_INVALID_CHARS,r.data(),int(r.size()),nullptr,0)))throw std::runtime_error("utf8");
        return r;
    }
    double number() {
        ws();size_t b=p;if(p<s.size()&&s[p]=='-')++p;
        if(p==s.size())throw std::runtime_error("number");
        if(s[p]=='0')++p;else {if(s[p]<'1'||s[p]>'9')throw std::runtime_error("number");while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;}
        auto digits=[&]{size_t at=p;while(p<s.size()&&s[p]>='0'&&s[p]<='9')++p;if(at==p)throw std::runtime_error("number");};
        if(p<s.size()&&s[p]=='.'){++p;digits();}
        if(p<s.size()&&(s[p]=='e'||s[p]=='E')){++p;if(p<s.size()&&(s[p]=='+'||s[p]=='-'))++p;digits();}
        return std::strtod(s.substr(b,p-b).c_str(),nullptr);
    }
    bool literal(const char* text) {ws();size_t n=strlen(text);if(s.compare(p,n,text)!=0)return false;p+=n;return true;}
    void skip(int depth=0) {
        if(depth>24)throw std::runtime_error("depth"); ws();
        if(eat('{')){if(eat('}'))return;do{str();need(':');skip(depth+1);}while(eat(','));need('}');}
        else if(eat('[')){if(eat(']'))return;do{skip(depth+1);}while(eat(','));need(']');}
        else if(p<s.size()&&s[p]=='"')str();
        else if(!literal("true")&&!literal("false")&&!literal("null"))number();
    }
    Supporter supporter() {
        ws();Supporter v;
        if(p<s.size()&&s[p]=='"'){v.name=str();return v;}
        if(!eat('{')){skip();return v;}
        if(!eat('}')){do{
            auto k=str();need(':');ws();
            if(k=="name"&&p<s.size()&&s[p]=='"')v.name=str();
            else if(k=="tier"&&p<s.size()&&(s[p]=='-'||(s[p]>='0'&&s[p]<='9'))){double t=number();v.tier=std::isfinite(t)?int(std::clamp(std::round(t),0.0,5.0)):0;}
            else if(k=="early"&&literal("true"))v.early=true;
            else if(k=="since"&&p<s.size()&&s[p]=='"')v.since=str();
            else skip();
        }while(eat(','));need('}');}
        return v;
    }
};
}

bool Parse(const std::string& json,std::vector<Supporter>& out) {
    out.clear();if(json.size()>1024*1024)return false;
    try {
        Json j{json};std::vector<Supporter> list;bool found=false;j.need('{');
        if(!j.eat('}')){do{auto key=j.str();j.need(':');
            if(key!="supporters"){j.skip();continue;}
            if(found)throw std::runtime_error("duplicate list");found=true;j.need('[');
            if(!j.eat(']')){do{if(list.size()>=10000)throw std::runtime_error("list size");list.push_back(j.supporter());}while(j.eat(','));j.need(']');}
        }while(j.eat(','));j.need('}');}
        j.ws();if(!found||j.p!=json.size())return false;
        std::unordered_map<std::string,size_t> seen;
        for(auto& v:list){
            // Untrusted names are text only. Controls become spaces; leading/trailing
            // ASCII spaces are removed just as in the launcher's normaliser.
            for(char& c:v.name)if(static_cast<unsigned char>(c)<32||c==127)c=' ';
            auto first=v.name.find_first_not_of(' ');if(first==std::string::npos)continue;
            v.name=v.name.substr(first,v.name.find_last_not_of(' ')-first+1);
            if(v.name.size()>4096)throw std::runtime_error("name size");
            if(v.since.size()!=7||v.since[4]!='-')v.since.clear();
            auto [it,inserted]=seen.emplace(v.name,out.size());
            if(inserted)out.push_back(std::move(v));else{auto& old=out[it->second];old.tier=std::max(old.tier,v.tier);old.early|=v.early;if(old.since.empty()||(!v.since.empty()&&v.since<old.since))old.since=v.since;}
        }
        std::stable_sort(out.begin(),out.end(),[](const auto& a,const auto& b){if(a.tier!=b.tier)return a.tier>b.tier;if(a.early!=b.early)return a.early>b.early;return !a.since.empty()&&(b.since.empty()||a.since<b.since);});
        return true;
    }catch(...){out.clear();return false;}
}

std::vector<Supporter> Sample() {
    static const char* names[]={"同行者", "星をつなぐ旅人", "一路照亮长夜的朋友们（示例）", "星霜の騎士", "辉石与黄金", "夜空に咲く花", "小小月亮", "ありがとう、夜渡りたち", "长夜尽头仍然守候的那一束微光", "流光拾穗", "月見うさぎ", "은빛 여행자", "ｐｌａｙｅｒ☆１２３", "霞与海", "小栗帽", "星降る夜", "路过的褪色者", "猫猫骑士", "初冬的灯", "月が綺麗ですね", "無名の夜渡り", "灯火不灭", "喵喵喵～", "很长很长的名字也要完整显示在这片夜空之下谢谢每一位同行的伙伴", "青い鳥", "별빛", "圆桌上的茶", "白露", "黑夜同行", "雪の音", "ＮＩＧＨＴＲＥＩＧＮ！", "风起时", "明日また会おう", "旅途平安", "静かな森", "暮色旅人", "月光奏鸣曲", "晚安、世界", "희망", "所有游玩的大家"};
    std::vector<Supporter> out;
    for(size_t i=0;i<std::size(names);++i)out.push_back({names[i],i<3?5:i<7?4:i<12?3:i<18?2:i<27?1:0,i%7==0,"2026-10"});
    return out;
}
bool Motion::Advance(float dt,bool fast,float distance,bool ready) {
    dt=std::clamp(dt,0.f,.1f);elapsed+=dt;
    if(ready){if(offset<distance)offset=std::min(distance,offset+dt*46.f*(fast?6.f:1.f));else ending+=dt;}
    return ending>=3.8f;
}
float Motion::Alpha() const {return std::clamp(elapsed/.5f,0.f,1.f)*(1.f-std::clamp((ending-3.f)/.8f,0.f,1.f));}
}
