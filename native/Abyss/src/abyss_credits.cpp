#include "abyss_credits.h"
#include "abyss_credits_music.h"
#include "abyss_ui.h"
#include "abyss_i18n.h"
#include "gfx_dx12.h"
#include "imgui_internal.h"
#include "imgui_impl_dx12.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <thread>

namespace abyss_credits {
namespace {
struct ContextScope {
    ImGuiContext* old=ImGui::GetCurrentContext();
    explicit ContextScope(ImGuiContext* next){ImGui::SetCurrentContext(next);}
    ~ContextScope(){ImGui::SetCurrentContext(old);}
};
std::string Utf8(const std::wstring& s){
    int n=WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),nullptr,0,nullptr,nullptr);
    std::string r(n,'\0');if(n)WideCharToMultiByte(CP_UTF8,0,s.data(),int(s.size()),r.data(),n,nullptr,nullptr);return r;
}
ImU32 Color(float r,float g,float b,float a){return ImGui::ColorConvertFloat4ToU32({r,g,b,std::clamp(a,0.f,1.f)});}
float Hash(unsigned n){n=(n<<13)^n;n=n*(n*n*15731u+789221u)+1376312589u;return float(n&0x7fffffffu)/2147483647.f;}
float Smooth(float v){v=std::clamp(v,0.f,1.f);return v*v*(3-2*v);}
void Star(ImDrawList* dl,ImVec2 c,float radius,ImU32 color){
    dl->AddQuadFilled({c.x,c.y-radius},{c.x+radius*.25f,c.y},{c.x,c.y+radius},{c.x-radius*.25f,c.y},color);
    dl->AddQuadFilled({c.x-radius,c.y},{c.x,c.y-radius*.25f},{c.x+radius,c.y},{c.x,c.y+radius*.25f},color);
}
ImVec4 Palette(int tier,float x,float t){
    static const std::array<ImVec4,4> gold={ImVec4{1,.906f,.639f,1},{.925f,.741f,.345f,1},{.816f,.569f,.184f,1},{.957f,.812f,.459f,1}};
    static const std::array<ImVec4,4> stone={ImVec4{.953f,.804f,.439f,1},{.894f,.678f,.306f,1},{.427f,.718f,1,1},{.627f,.553f,1,1}};
    static const std::array<ImVec4,6> rainbow={ImVec4{1,.435f,.718f,1},{1,.722f,.302f,1},{.373f,.890f,.651f,1},{.282f,.722f,1,1},{.655f,.49f,1,1},{1,.435f,.718f,1}};
    static const std::array<ImVec4,6> crown={ImVec4{1,.788f,.290f,1},{1,.416f,.659f,1},{.698f,.467f,1,1},{.278f,.741f,1,1},{.322f,.941f,.722f,1},{1,.788f,.290f,1}};
    auto mix=[](const auto& p,float v){v=std::clamp(v,0.f,.99999f)*(p.size()-1);int i=int(v);float f=v-i;return ImVec4{p[i].x+(p[i+1].x-p[i].x)*f,p[i].y+(p[i+1].y-p[i].y)*f,p[i].z+(p[i+1].z-p[i].z)*f,1};};
    if(tier==0)return {.92f,.90f,.86f,1};
    if(tier==1)return mix(gold,x);
    if(tier==2)return mix(stone,x);
    float flow=std::fmod(x*.75f+t/(tier==3?6.f:tier==4?4.f:3.4f),1.f);
    return tier==5?mix(crown,flow):mix(rainbow,flow);
}
// Titles in the launcher's gold: light at the top of the glyphs to deep gold at the foot.
ImVec4 TitleGold(float v){
    static const std::array<ImVec4,3> g={ImVec4{1,.965f,.863f,1},{.945f,.851f,.612f,1},{.788f,.604f,.271f,1}};
    v=std::clamp(v,0.f,1.f);const int i=v<.45f?0:1;const float f=i?(v-.45f)/.55f:v/.45f;
    return {g[i].x+(g[i+1].x-g[i].x)*f,g[i].y+(g[i+1].y-g[i].y)*f,g[i].z+(g[i+1].z-g[i].z)*f,1};
}
}

struct Roll::Impl {
    ID3D12Device* dev=nullptr;ID3D12CommandQueue* queue=nullptr;SrvHeap* heap=nullptr;SpriteBank* sprites=nullptr;
    int frames=0;DXGI_FORMAT format{};std::wstring dir;
    ImGuiContext* context=nullptr;ImFont* font=nullptr;bool backend=false;
    std::thread worker;std::atomic<int> status{-1};std::vector<Supporter> list;
    bool live=true,loaded=false;Motion motion;ImVec2 size{};double lastTime=0;
    struct Row{std::string text;float y=0,px=0,width=0;int tier=0;bool early=false;};
    std::vector<Row> rows;std::vector<float> marks;float finale=0,distance=0,scale=1;
    unsigned missing=0,creates=0,updates=0;std::string fontSources;
    struct Point{float x,y,r,phase;};std::array<Point,300> stars{};bool sky=false;
    //a night sky behind the names, drawn only while the roll is
    // open. Draw the
    // aurora, stars with soft spikes, comets and rising embers from Abyss's round glow sprite and shaded
    // meshes over a night sky and nebula clouds.
    Sprite field,glow,cloud;bool art=false;
    bool chord=false;float skip=0;

    bool Init(std::string& error){
        if(context)return true;
        ImGuiContext* old=ImGui::GetCurrentContext();context=ImGui::CreateContext();ImGui::SetCurrentContext(old);
        ContextScope use(context);auto& io=ImGui::GetIO();io.IniFilename=io.LogFilename=nullptr;
        io.ConfigFlags|=ImGuiConfigFlags_NoMouseCursorChange|ImGuiConfigFlags_NoKeyboard;
        io.BackendPlatformName="abyss-credits-host-input";
        ImGui_ImplDX12_InitInfo ii;ii.Device=dev;ii.CommandQueue=queue;ii.NumFramesInFlight=frames;
        ii.RTVFormat=format;ii.SrvDescriptorHeap=heap->heap;ii.UserData=heap;
        ii.SrvDescriptorAllocFn=&SrvHeap::ImGuiAlloc;ii.SrvDescriptorFreeFn=&SrvHeap::ImGuiFree;
        if(!ImGui_ImplDX12_Init(&ii)){error="credits dx12 init";return false;}backend=true;
        // No fixed glyph range and no LockBakedSizes: 1.92 loads glyphs on demand.
        ImFontConfig fc;fc.OversampleH=fc.OversampleV=1;
        const auto base=Utf8(dir+L"\\fonts\\NotoSerifSC-SemiBold.ttf");
        if(GetFileAttributesW((dir+L"\\fonts\\NotoSerifSC-SemiBold.ttf").c_str())!=INVALID_FILE_ATTRIBUTES)
            font=io.Fonts->AddFontFromFileTTF(base.c_str(),32,&fc);
        if(!font)font=io.Fonts->AddFontDefault();
        fontSources="NotoSerifSC-SemiBold";
        wchar_t windows[MAX_PATH]{};GetWindowsDirectoryW(windows,MAX_PATH);
        for(const wchar_t* file:{L"msyh.ttc",L"simhei.ttf",L"meiryo.ttc",L"msgothic.ttc",L"malgun.ttf",L"segoeui.ttf",L"seguisym.ttf",L"seguiemj.ttf",L"simsunb.ttf"}){
            std::wstring path=std::wstring(windows)+L"\\Fonts\\"+file;
            if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES)continue;
            ImFontConfig merge=fc;merge.MergeMode=true;merge.DstFont=font;
            if(io.Fonts->AddFontFromFileTTF(Utf8(path).c_str(),32,&merge))fontSources+=","+Utf8(file);
        }
        if(!ImGui_ImplDX12_CreateDeviceObjects()){error="credits dx12 device objects";return false;}
        return true;
    }
    void Sky(){
        if(sky)return;sky=true;uint32_t seed=0x7446ab55;
        auto next=[&]{seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return float(seed&0xffffff)/16777216.f;};
        for(auto& p:stars)p={next(),next(),.55f+next()*1.1f,next()*6.283185f};
    }
    void Art(){
        if(art||!sprites)return;art=true;
        field=sprites->Get("VEIL_FIELD");glow=sprites->Get("VEIL_GLOW");cloud=sprites->Get("MENU_In_Motif_07");
    }
    void Soft(ImDrawList* dl,ImVec2 c,float rx,float ry,ImU32 col){
        if(glow&&(col&IM_COL32_A_MASK))dl->AddImage(glow.tex,{c.x-rx,c.y-ry},{c.x+rx,c.y+ry},{0,0},{1,1},col);
    }
    // A soft star: a small glow with two long thin glows crossed through it.
    void Twinkle(ImDrawList* dl,ImVec2 c,float len,ImU32 col){
        Soft(dl,c,len,len*.06f,col);Soft(dl,c,len*.06f,len,col);Soft(dl,c,len*.28f,len*.28f,col);
    }
    static void Turn(ImDrawList* dl,const Sprite& sp,ImVec2 c,float rx,float ry,float angle,ImU32 col,bool flip=false){
        if(!sp||!(col&IM_COL32_A_MASK))return;const float cs=std::cos(angle),sn=std::sin(angle);
        auto at=[&](float x,float y){x*=rx;y*=ry;return ImVec2{c.x+x*cs-y*sn,c.y+x*sn+y*cs};};
        const float u0=flip?1.f:0.f,u1=1-u0;
        dl->AddImageQuad(sp.tex,at(-1,-1),at(1,-1),at(1,1),at(-1,1),{u0,0},{u1,0},{u1,1},{u0,1},col);
    }
    void Layout(){
        rows.clear();marks.clear();missing=0;scale=std::min(size.x/1600.f,size.y/900.f);
        scale=std::max(.25f,scale);float width=std::min(size.x*.86f,680.f*scale);
        auto add=[&](const std::string& text,float y,float px,int tier,bool early){
            px=std::max(10.f,std::round(px*scale));
            const char* p=text.data();const char* end=p+text.size();bool first=true;
            while(p<end){
                const char* stop=font->CalcWordWrapPosition(px,p,end,width);
                if(stop<=p){unsigned c;stop=p+ImTextCharFromUtf8(&c,p,end);}
                std::string line(p,stop);float w=font->CalcTextSizeA(px,FLT_MAX,0,line.c_str()).x;
                rows.push_back({std::move(line),y,px,w,tier,early&&first});
                for(const char* ch=p;ch<stop;){unsigned c=0;int n=ImTextCharFromUtf8(&c,ch,stop);if(!n)break;ch+=n;if(!font->GetFontBaked(px)->FindGlyphNoFallback(ImWchar(c)))++missing;}
                y+=px*1.4f;first=false;p=stop;while(p<end&&*p==' ')++p;
            }
            return y;
        };
        add(abyss_i18n::Tr("感谢名单"),0,18,-1,false);add(abyss_i18n::Tr("照亮长夜的人"),44*scale,44,-1,false);
        marks.push_back(124*scale);   // a gold divider under the title, one between the tiers, one before the closing line
        float y=168*scale;int previous=-1;
        for(const auto& n:list){if(previous>=0&&n.tier!=previous){y+=80*scale;marks.push_back(y-46*scale);}
            static const float sizes[]={22,24,28,34,38,42};
            y=add(n.name,y,sizes[n.tier],n.tier,n.early)+(n.tier>=3?20.f:12.f)*scale;previous=n.tier;
        }
        if(list.empty())y=add(abyss_i18n::Tr("名单暂时还没有名字。"),y,24,0,false)+60*scale;
        marks.push_back(y+60*scale);
        y+=140*scale;finale=y;
        y=add(abyss_i18n::Tr("感谢所有游玩的大家喵~"),y,36,-1,false);
        add(abyss_i18n::Tr("—— 制作组"),y+24*scale,22,-1,false);
        // Centre the complete closing block, then hold it for three real seconds.
        distance=size.y+finale+60*scale-size.y*.5f;
    }
    float Edge(float sy)const{return std::clamp(std::min(sy/(size.y*.16f),(size.y-sy)/(size.y*.16f)),0.f,1.f);}
    void Text(ImDrawList* dl,const Row& row,float y,float alpha){
        if(y+row.px<0||y>size.y)return;
        float x=(size.x-row.width)*.5f;
        const float fade=alpha*Edge(y+row.px*.5f);
        if(row.tier<0&&row.px>=30*scale)Soft(dl,{size.x*.5f,y+row.px*.6f},row.width*.7f+row.px,row.px*1.3f,Color(1,.78f,.4f,.16f*fade));
        if(row.tier>=3){
            auto halo=Palette(row.tier,.5f,motion.elapsed);
            Soft(dl,{size.x*.5f,y+row.px*.55f},row.width*.62f+row.px*.8f,row.px*.95f,Color(halo.x,halo.y,halo.z,(row.tier==5?.2f:.13f)*fade));
            const float glow=fade*.10f;
            for(ImVec2 d:{ImVec2{-1.6f,0},ImVec2{1.6f,0},ImVec2{0,-1.6f},ImVec2{0,1.6f}})
                dl->AddText(font,row.px,{x+d.x*scale,y+d.y*scale},Color(halo.x,halo.y,halo.z,glow),row.text.c_str());
        }
        int start=dl->VtxBuffer.Size;
        dl->AddText(font,row.px,{x,y},IM_COL32_WHITE,row.text.c_str());
        for(int i=start;i<dl->VtxBuffer.Size;++i){auto& v=dl->VtxBuffer[i];
            auto c=row.tier<0?TitleGold((v.pos.y-y)/row.px):Palette(row.tier,std::clamp((v.pos.x-x)/std::max(row.width,1.f),0.f,1.f),motion.elapsed);
            if(row.tier>=2){float period=row.tier==2?5.5f:row.tier==4?4.f:3.4f;float sweep=1.4f-std::fmod(motion.elapsed/period,1.f)*3.5f;
                float shine=std::max(0.f,1.f-std::abs((v.pos.x-x)/std::max(row.width,1.f)-sweep)/.13f)*.8f;
                c.x+=(1-c.x)*shine;c.y+=(1-c.y)*shine;c.z+=(1-c.z)*shine;}
            v.col=Color(c.x,c.y,c.z,alpha*Edge(v.pos.y));
        }
        if(row.early)Star(dl,{x-16*scale,y+row.px*.55f},4*scale,Color(.95f,.80f,.45f,alpha*Edge(y)));
        if(row.tier==5){float a=alpha*(.55f+.45f*std::sin(motion.elapsed*2.4f));
            Star(dl,{x-9*scale,y+row.px*.15f},6*scale,Color(1,.94f,.74f,a*Edge(y)));
            Star(dl,{x+row.width+10*scale,y+row.px*.8f},4*scale,Color(1,.94f,.74f,a*Edge(y)));}
    }
    void Divider(ImDrawList* dl,float y,float alpha){
        if(y<-10||y>size.y+10)return;
        const float a=alpha*Edge(y),cx=size.x*.5f,half=180*scale,gap=9*scale,h=std::max(1.f,1.2f*scale);
        const ImU32 mid=Color(.86f,.72f,.44f,.6f*a),none=Color(.86f,.72f,.44f,0);
        dl->AddRectFilledMultiColor({cx-half,y},{cx-gap,y+h},none,mid,mid,none);
        dl->AddRectFilledMultiColor({cx+gap,y},{cx+half,y+h},mid,none,none,mid);
        Twinkle(dl,{cx,y+h*.5f},9*scale,Color(1,.9f,.66f,.8f*a));
        Soft(dl,{cx,y+h*.5f},18*scale,10*scale,Color(1,.82f,.5f,.35f*a));
    }
    // Aurora: curtains of light across the upper sky, each a strip of columns bright at its folding lower edge (green
    // to teal) and fading upward into violet, with fine rays that shimmer along it; they drift and swell slowly.
    void Aurora(ImDrawList* dl,float alpha){
        const float W=size.x,H=size.y,clock=motion.elapsed;constexpr int N=120;
        struct Curtain{float base,amp,height,speed,phase,strength;ImVec4 low,high;};
        static const Curtain curtains[]={
            {.24f,.06f,.30f,.05f,0.f,.42f,{.30f,1.f,.70f,1},{.50f,.32f,1.f,1}},
            {.15f,.045f,.22f,-.04f,2.1f,.30f,{.30f,.80f,1.f,1},{.80f,.40f,1.f,1}},
            {.34f,.05f,.18f,.035f,4.2f,.22f,{.55f,1.f,.75f,1},{.30f,.55f,1.f,1}}};
        const ImVec2 uv=dl->_Data->TexUvWhitePixel;
        for(const auto& c:curtains){
            dl->PrimReserve(N*18,(N+1)*4);const ImDrawIdx base=ImDrawIdx(dl->_VtxCurrentIdx);
            for(int i=0;i<=N;++i){
                const float u=float(i)/N,x=-W*.05f+u*W*1.1f;
                const float fold=.6f*std::sin(u*5.2f+clock*c.speed*6+c.phase)+.4f*std::sin(u*11.3f-clock*c.speed*9+c.phase*1.7f);
                const float y=H*(c.base+c.amp*fold);
                const float rays=std::clamp(.6f+.4f*std::sin(u*41.f+clock*.8f+c.phase)*std::sin(u*17.f-clock*.35f+c.phase),0.f,1.f);
                const float swell=Smooth(u/.16f)*Smooth((1-u)/.16f)*(.55f+.45f*std::sin(u*3.3f+clock*.11f+c.phase));
                const float a=c.strength*swell*rays*alpha,h=H*c.height*(.75f+.3f*std::sin(u*6.7f+clock*.17f+c.phase));
                const ImVec4 mid{(c.low.x+c.high.x)*.5f,(c.low.y+c.high.y)*.5f,(c.low.z+c.high.z)*.5f,1};
                dl->PrimWriteVtx({x,y+H*.02f},uv,Color(c.low.x,c.low.y,c.low.z,0));
                dl->PrimWriteVtx({x,y},uv,Color(c.low.x,c.low.y,c.low.z,a));
                dl->PrimWriteVtx({x,y-h*.3f},uv,Color(mid.x,mid.y,mid.z,a*.42f));
                dl->PrimWriteVtx({x,y-h},uv,Color(c.high.x,c.high.y,c.high.z,0));
            }
            for(int i=0;i<N;++i)for(int k=0;k<3;++k){
                const ImDrawIdx a=ImDrawIdx(base+i*4+k),b=ImDrawIdx(a+4);
                dl->PrimWriteIdx(a);dl->PrimWriteIdx(ImDrawIdx(a+1));dl->PrimWriteIdx(ImDrawIdx(b+1));
                dl->PrimWriteIdx(a);dl->PrimWriteIdx(ImDrawIdx(b+1));dl->PrimWriteIdx(b);
            }
        }
    }
    // Back to front: a deep night with soft nebulae, the aurora, gold light on the horizon (brighter as the closing
    // line is lit), stars at three depths drifting up with the names, now and then a comet, embers rising.
    void Backdrop(ImDrawList* dl,float alpha,float s,float scroll,float light){
        const float W=size.x,H=size.y,clock=motion.elapsed;
        dl->AddRectFilledMultiColor({0,0},size,Color(.008f,.014f,.04f,alpha),Color(.008f,.014f,.04f,alpha),Color(.03f,.024f,.055f,alpha),Color(.03f,.024f,.055f,alpha));
        if(field){   // the night field, covering the screen and breathing slowly
            float hu=.5f/(1.03f+.02f*std::sin(clock*.11f)),hv=hu;const float aspect=W/H,ratio=field.w/std::max(field.h,1.f);
            if(aspect>ratio)hv*=ratio/aspect;else hu*=aspect/ratio;
            dl->AddImage(field.tex,{0,0},size,{.5f-hu,.5f-hv},{.5f+hu,.5f+hv},Color(1,1,1,.9f*alpha));
        }
        Turn(dl,cloud,{W*(.15f+.02f*std::sin(clock*.05f)),H*(.34f+.03f*std::sin(clock*.07f))},H*.66f,H*.42f,-.25f+.05f*std::sin(clock*.06f),Color(.62f,.74f,1,.34f*alpha));
        Turn(dl,cloud,{W*(.86f+.02f*std::sin(clock*.06f+1)),H*(.72f+.03f*std::sin(clock*.05f+2))},H*.7f,H*.44f,2.7f+.05f*std::sin(clock*.05f),Color(1,.76f,.9f,.28f*alpha),true);
        Soft(dl,{W*.5f,H*.2f},W*.6f,H*.32f,Color(.1f,.45f,.6f,.12f*alpha));
        Aurora(dl,alpha);
        Soft(dl,{W*.5f,H*1.05f},W*.72f,H*.4f,Color(.86f,.58f,.28f,(.34f+.2f*light)*alpha));
        Soft(dl,{W*.5f,H*1.01f},W*.36f,H*.13f,Color(1,.8f,.5f,(.3f+.2f*light)*alpha));
        for(size_t i=0;i<stars.size();++i){
            const auto& st=stars[i];const int layer=int(i%3);const float depth=layer==0?.08f:layer==1?.2f:.45f;
            const float span=H*1.2f;float y=std::fmod(st.y*span-scroll*depth-clock*(1.5f+3.f*layer)*s,span);if(y<0)y+=span;y-=H*.1f;
            const float x=st.x*W,tw=.5f+.5f*std::sin(clock*(.7f+.5f*layer)+st.phase);
            const ImVec4 c=Hash(unsigned(i)*7+3)<.14f?ImVec4{1,.88f,.66f,1}:ImVec4{.84f,.9f,1,1};
            const float r=st.r*s*(layer==0?.6f:layer==1?.9f:1.3f),a=alpha*(layer==0?.35f:layer==1?.55f:.8f)*(.35f+.65f*tw);
            if(layer==2)Soft(dl,{x,y},r*5,r*5,Color(c.x,c.y,c.z,a*.3f));
            dl->AddCircleFilled({x,y},r,Color(c.x,c.y,c.z,a),8);
            if(layer==2&&i%5==2)Twinkle(dl,{x,y},r*(5+4*tw*tw),Color(c.x,c.y,c.z,a*tw*tw*.8f));
        }
        for(unsigned lane=0;lane<2;++lane){   // a comet: a soft head and a tail of fading glows along a gentle arc
            constexpr float life=1.7f;
            const float period=lane?10.1f:7.3f,t=clock+lane*3.1f;const unsigned k=unsigned(t/period),h=k*13+lane*101;
            const float u=(t-(k*period+Hash(h)*(period-life-.2f)))/life;
            if(u<0||u>1)continue;
            const float side=Hash(h+5)<.5f?-1.f:1.f,angle=.38f+.2f*Hash(h+6),fade=std::sin(u*3.14159f);
            const ImVec2 d{side*std::cos(angle),std::sin(angle)},n{-d.y*side,d.x*side},from{W*(.2f+.6f*Hash(h+7)),H*(.05f+.25f*Hash(h+8))};
            const float travel=H*(.26f+.12f*Hash(h+9)),bend=H*.06f;
            const auto at=[&](float v){return ImVec2{from.x+d.x*travel*v+n.x*bend*v*v,from.y+d.y*travel*v+n.y*bend*v*v};};
            const float head=1-(1-u)*(1-u);
            for(int j=18;j>=1;--j){
                const float v=head-j*.009f,w=1-j/19.f;if(v<0)continue;
                Soft(dl,at(v),(3+6*w)*s,(3+6*w)*s,Color(.85f,.92f,1,.38f*w*w*fade*alpha));
            }
            Soft(dl,at(head),12*s,12*s,Color(.9f,.95f,1,.7f*fade*alpha));
            dl->AddCircleFilled(at(head),1.5f*s,Color(1,1,1,.9f*fade*alpha),8);
        }
        for(unsigned i=0;i<48;++i){
            const float h1=Hash(i*3+101),h2=Hash(i*3+102),h3=Hash(i*3+103),span=H*1.25f;
            const float y=H*1.08f-std::fmod(clock*(14+30*h2)*s+h1*span+scroll*.12f,span);
            const float x=W*(.04f+.92f*h3)+26*s*std::sin(clock*(.22f+.3f*h1)+float(i)),r=(1.6f+4.5f*h2*h2)*s;
            const float a=alpha*(.25f+.6f*h1)*Smooth((H*1.08f-y)/(H*.15f))*Smooth((y+H*.02f)/(H*.45f))*(.6f+.4f*std::sin(clock*(1+h3)+h2*6));
            Soft(dl,{x,y},r*3,r*3,Color(1,.78f,.45f,a*.55f));
            dl->AddCircleFilled({x,y},r*.45f,Color(1,.93f,.78f,a),8);
        }
        // the names stay readable: a soft shade down the middle
        Soft(dl,{W*.5f,H*.5f},std::min(W*.34f,560*s),H*.66f,Color(.008f,.01f,.03f,.45f*alpha));
    }
    // How lit the closing line is: rising as it nears the middle, full a couple of seconds after it settles (the music's
    // last chord). Finale draws a burst of star points.
    float Dawn(float lineY)const{
        const float near_=Smooth(1-(lineY-size.y*.5f)/(size.y*.4f));
        return std::max(near_*.45f,motion.ending>0?.45f+.55f*Smooth(motion.ending/2.2f):0.f);
    }
    void Finale(ImDrawList* dl,float alpha,float s,ImVec2 c,float light){
        if(light<=0)return;
        const float clock=motion.elapsed,breath=1+.06f*std::sin(clock*1.3f);
        Soft(dl,c,(520+160*light)*s,(150+60*light)*s,Color(1,.74f,.4f,.10f*light*breath*alpha));
        Soft(dl,c,(250+90*light)*s,(60+26*light)*s,Color(1,.84f,.55f,.22f*light*breath*alpha));
        // no ring. A soft flash behind the words,
        // then star points burst out in two waves, slow down, twinkle and go out one by one, drifting a little upward.
        if(const float t=motion.ending;t>0){
            const float flash=Smooth(t/.12f)*(1-Smooth((t-.08f)/.8f));
            Soft(dl,c,(300+160*t)*s,(80+40*t)*s,Color(1,.9f,.68f,.32f*flash*alpha));
            Soft(dl,c,(120+60*t)*s,(36+16*t)*s,Color(1,.97f,.88f,.4f*flash*alpha));
            for(unsigned j=0;j<60;++j){
                const bool first=j<36;const unsigned n=first?36:24,i=first?j:j-36;
                const float h1=Hash(j+500),h2=Hash(j+520),h3=Hash(j+540),h4=Hash(j+560);
                const float u=(t-(first?0.f:.28f)-.1f*h1)/(1.5f+1.4f*h2);if(u<=0||u>=1)continue;
                const float angle=(i+(h3-.5f)*.8f)*6.2831853f/n,reach=(first?1.f:.62f)*(150+250*h4)*s;
                const float go=1-(1-u)*(1-u)*(1-u),rise=34*s*u*u;
                const ImVec2 p{c.x+std::cos(angle)*reach*go*1.7f,c.y+std::sin(angle)*reach*go*.62f-rise};
                const float tw=.6f+.4f*std::sin(t*(8+7*h1)+float(j)*1.7f);
                const float a=Smooth(u/.06f)*std::pow(1-u,1.4f)*tw*alpha,r=(1.4f+2.6f*h2)*s*(1-.35f*u);
                const ImVec4 col=h3<.22f?ImVec4{.86f,.92f,1,1}:ImVec4{1,.86f,.56f,1};
                Soft(dl,p,r*4.5f,r*4.5f,Color(col.x,col.y,col.z,.45f*a));
                if(h2>.55f)Twinkle(dl,p,r*(4+3*tw),Color(col.x,col.y,col.z,.85f*a));
                dl->AddCircleFilled(p,r*.55f,Color(1,.97f,.9f,a),8);
            }
        }
        for(unsigned j=0;j<18;++j){   // embers drifting up from behind the words
            const float u=std::fmod(clock*(.16f+.08f*Hash(j+300))+Hash(j+320),1.f);
            const ImVec2 p{c.x+(Hash(j+340)-.5f)*560*s+14*s*std::sin(clock*.6f+j),c.y+50*s-u*(150+60*Hash(j+360))*s};
            const float a=std::sin(u*3.14159f)*light*alpha;
            Soft(dl,p,(6+5*Hash(j+380))*s,(6+5*Hash(j+380))*s,Color(1,.8f,.5f,.6f*a));
            dl->AddCircleFilled(p,1.3f*s,Color(1,.95f,.82f,.9f*a),6);
        }
    }
};

Roll::Roll():p_(std::make_unique<Impl>()){}
Roll::~Roll(){Shutdown();}
void Roll::Configure(ID3D12Device* d,ID3D12CommandQueue* q,int frames,DXGI_FORMAT f,SrvHeap* heap,const std::wstring& dir,SpriteBank* art){
    p_->dev=d;p_->queue=q;p_->frames=frames;p_->format=f;p_->heap=heap;p_->dir=dir;p_->sprites=art;p_->art=false;
}
void Roll::Open(bool live){
    auto& p=*p_;active_=true;p.motion={};p.lastTime=0;p.loaded=false;p.rows.clear();p.size={};p.Sky();
    p.chord=false;
    music::Play(musicGain?musicGain():1.f);
    if(p.live==live&&p.status.load(std::memory_order_acquire)==1){if(onList)onList(p.list.size(),Source());return;}
    if(p.status==0)return; // reopening an outstanding request reuses it
    if(p.worker.joinable())p.worker.join();
    p.live=live;p.status=0;p.list.clear();
    if(!live){p.list=Sample();p.status=1;if(onList)onList(p.list.size(),"offline");return;}
    // Completion logging also runs if the player exits while the GET is pending.
    // Copy the callback; the worker never touches rendering state or ImGui.
    try{p.worker=std::thread([&p,report=onList]{std::vector<Supporter> result;bool ok=false;try{ok=FetchLive(result);}catch(...){}if(ok)p.list=std::move(result);if(report)report(p.list.size(),ok?"live":"offline");p.status.store(ok?1:2,std::memory_order_release);});}
    catch(...){p.status=2;if(onList)onList(0,"offline");}
}
bool Roll::Build(const UiInput& in,ImVec2 size){
    if(!active_)return false;auto& p=*p_;
    if(!p.Init(error)){active_=false;music::Stop();return false;}
    p.Art();
    ContextScope use(p.context);auto& io=ImGui::GetIO();
    LARGE_INTEGER now{},frequency{};QueryPerformanceCounter(&now);QueryPerformanceFrequency(&frequency);
    // ImGui has no Win32 backend here: the host already collected unmuted input.
    double time=double(now.QuadPart)/double(frequency.QuadPart);
    io.DeltaTime=p.lastTime?float(time-p.lastTime):1.f/60.f;p.lastTime=time;
    io.DeltaTime=std::clamp(io.DeltaTime,.001f,.1f);io.DisplaySize=size;
    io.MouseDrawCursor=!in.padActive;
    io.AddMousePosEvent(in.mouse.x,in.mouse.y);
    ImGui_ImplDX12_NewFrame();ImGui::NewFrame();
    const int state=p.status.load(std::memory_order_acquire);
    bool changed=p.size.x!=size.x||p.size.y!=size.y;p.size=size;
    if(state==1&&(!p.loaded||changed)){p.Layout();p.loaded=true;}
    const float s=std::max(.25f,std::min(size.x/1600.f,size.y/900.f));
    if(state==1&&p.skip>0){for(float t=0;t<p.skip;t+=.05f)p.motion.Advance(.05f,false,p.distance/s,true);p.skip=0;}
    ImVec2 skipMin{size.x-144*s,size.y-70*s},skipMax{size.x-40*s,size.y-26*s};
    const bool hover=in.mouse.x>=skipMin.x&&in.mouse.x<=skipMax.x&&in.mouse.y>=skipMin.y&&in.mouse.y<=skipMax.y;
    const bool held=in.confirmHeld||in.mouseHeld;
    if(in.back||(in.click&&hover)||p.motion.Advance(io.DeltaTime,held,p.distance/s,state==1)){active_=false;music::Stop();}
    // the music follows the roll: quicker while held, the closing chord as the last line settles
    music::Fast(held&&state==1&&p.motion.ending<=0);
    if(!p.chord&&p.motion.ending>0){p.chord=true;music::Finish();}
    auto* dl=ImGui::GetBackgroundDrawList();const float alpha=p.motion.Alpha();
    const float top=size.y-p.motion.offset*s;const ImVec2 closing{size.x*.5f,top+p.finale+30*p.scale};
    const float light=state==1?p.Dawn(closing.y):0.f;
    p.Backdrop(dl,alpha,s,p.motion.offset*s,light);
    ImGui::PushFont(p.font,32);
    if(state==1){
        p.Finale(dl,alpha,s,closing,light);
        for(float y:p.marks)p.Divider(dl,top+y,alpha);
        for(const auto& row:p.rows)p.Text(dl,row,top+row.y,alpha);
    }
    else{
        const std::string shown=abyss_i18n::Tr(state==2?"名单暂时读不到，过一会再来看看。":"正在读取名单…");
        const char* message=shown.c_str();
        float px=24*s,w=p.font->CalcTextSizeA(px,FLT_MAX,0,message).x;
        dl->AddText(p.font,px,{(size.x-w)*.5f,size.y*.5f},Color(.92f,.90f,.84f,alpha*(.55f+.45f*std::sin(p.motion.elapsed*3.9f))),message);
    }
    // Keep the moving names clear of the stationary controls, like the roll's
    // bottom mask in the launcher reference.
    ImU32 clear=Color(.012f,.014f,.035f,0),matte=Color(.012f,.014f,.035f,.8f*alpha);
    dl->AddRectFilledMultiColor({0,size.y-170*s},{size.x,size.y-40*s},clear,clear,matte,matte);
    dl->AddRectFilled({0,size.y-40*s},size,matte);
    const std::string hintText=abyss_i18n::Tr(in.padActive?"按住 A 加速 · B 退出":"按住空格加速 · Esc 退出");
    const char* hint=hintText.c_str();
    float hintPx=16*s,w=p.font->CalcTextSizeA(hintPx,FLT_MAX,0,hint).x;
    dl->AddText(p.font,hintPx,{(size.x-w)*.5f,size.y-48*s},Color(.63f,.63f,.61f,alpha),hint);
    dl->AddRectFilled(skipMin,skipMax,Color(.02f,.02f,.04f,.5f*alpha));
    dl->AddRect(skipMin,skipMax,Color(.73f,.62f,.39f,alpha*(hover?.9f:.45f)),0);
    const std::string skipText=abyss_i18n::Tr("跳过");const char* skip=skipText.c_str();float sw=p.font->CalcTextSizeA(20*s,FLT_MAX,0,skip).x;
    dl->AddText(p.font,20*s,{(skipMin.x+skipMax.x-sw)*.5f,skipMin.y+11*s},Color(.95f,.85f,.61f,alpha),skip);
    ImGui::PopFont();ImGui::Render();return true;
}
bool Roll::Render(ID3D12GraphicsCommandList* cl,UINT frameSlot){
    auto& p=*p_;if(!p.context)return false;ContextScope use(p.context);
    ID3D12DescriptorHeap* heaps[]={p.heap->heap};cl->SetDescriptorHeaps(1,heaps);
    auto* draw=ImGui::GetDrawData();if(draw->Textures)for(auto* tex:*draw->Textures){p.creates+=tex->Status==ImTextureStatus_WantCreate;p.updates+=tex->Status==ImTextureStatus_WantUpdates;}
    if(frameSlot!=UINT_MAX)ImGui_ImplDX12_SetFrameSlot(frameSlot);
    ImGui_ImplDX12_RenderDrawData(draw,cl);
    HRESULT hr=ImGui_ImplDX12_GetLastRenderResult();if(FAILED(hr)){error="credits dx12 draw: "+std::to_string(hr);return false;}return true;
}
void Roll::Shutdown(){
    if(!p_)return;auto& p=*p_;if(active_)music::Stop();active_=false;
    if(p.worker.joinable())p.worker.join();
    if(p.context){auto* old=ImGui::GetCurrentContext();ImGui::SetCurrentContext(p.context);
        if(p.backend)ImGui_ImplDX12_Shutdown();
        ImGui::DestroyContext(p.context);ImGui::SetCurrentContext(old==p.context?nullptr:old);p.context=nullptr;p.backend=false;}
    p.art=false;
}
size_t Roll::NameCount()const{return p_->status.load(std::memory_order_acquire)==1?p_->list.size():0;}
unsigned Roll::MissingGlyphs()const{return p_->missing;}
unsigned Roll::TextureCreates()const{return p_->creates;}
unsigned Roll::TextureUpdates()const{return p_->updates;}
float Roll::EndTime()const{return p_->distance/std::max(p_->scale,.25f)/46.f;}
const char* Roll::Source()const{return p_->live&&p_->status.load(std::memory_order_acquire)==1?"live":"offline";}
const std::string& Roll::FontSources()const{return p_->fontSources;}
int Roll::MusicState()const{return music::State();}
void Roll::Skip(float seconds){p_->skip=std::max(0.f,seconds);}
}
