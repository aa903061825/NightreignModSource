#pragma once
struct alignas(16) MenuState {UP handle[2]{};U32 type{};U32 pad[3]{};};
static_assert(sizeof(MenuState)==32);
