#pragma once
#include "pack_bridge.h"
#include "imgui.h"
namespace pack_bridge {
// Merge after the shipped sources. Never redirect their names or mutate an existing atlas.
struct Fonts {
    ENR_Font rows[256]{};
    uint32_t n{};
    Fonts(){
        if(const auto* h=Active())n=h->fonts(rows,256);
    }
    int Merge(ImFontAtlas* atlas,float size,const ImFontConfig& config,const ImWchar* ranges,bool bold,bool i18n) const {
        int added=0;
        for(uint32_t i=0;i<n&&i<256;++i){
            const auto& font=rows[i];
            if(bool(font.bold)!=bold||(font.i18nOnly&&!i18n))continue;
            ImFontConfig copy=config;copy.MergeMode=true;
            if(atlas->AddFontFromFileTTF(font.path,size,&copy,ranges))++added;
        }
        return added;
    }
};
}
