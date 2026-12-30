#pragma once
#include "EldenNR_PackApiV1.h"
// Internal Core/Abyss exchange. Public clients never need this structure.
struct EnrHost {
    uint32_t size, revision;
    uint32_t (__cdecl *generation)();
    uint32_t (__cdecl *cards)(ENR_Affix*,uint32_t);
    uint32_t (__cdecl *fonts)(ENR_Font*,uint32_t);
    uint32_t (__cdecl *quests)(ENR_Quest*,uint32_t);
    float (__cdecl *hp)(const ENR_Enemy*);
};
static_assert(sizeof(EnrHost)==48 && offsetof(EnrHost,size)==0);
