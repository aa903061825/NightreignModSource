#pragma once
// Boss 本体状态的读法（记录见 DmBossBodyTrace.h）。只读内存；唯一调用的游戏函数 0x3d42a0（问这台电脑是否控制它）
// 由调用方包好传进来（DmGame.cpp BossControlledHere），测试里换成假的。
#include "DmNative.h"
#include "DmBossBodyTrace.h"

namespace dm::bossbody {
// 位置 = 游戏 0x3d0e60 → 0x39bd50 → 0x466470 读的那个：[[ChrIns+0x1B8]+0x68]+0x70（vec4，本机局部坐标）
inline bool ChrPosition(U64 chr,Vec& out) noexcept {
    U64 registry = 0, module = 0; float v[4]{};
    if (!native::Read(chr + 0x1B8,registry) || !native::Pointer(registry) || !native::Read(registry + 0x68,module) || !native::Pointer(module) ||
        !native::Copy(module + 0x70,v,sizeof v)) return false;
    out = {v[0],v[1],v[2]};
    return Usable(out);
}
struct Globals { U64 base = 0, worldChr = 0, session = 0; };   // 镜像基址、[0x3C0F0A8] WorldChrMan、[0x3C21EC8] 联机会话
using Control = int (*)(U64 body) noexcept;
// body = 血条这次取的本体（ChrIns），me = 本机玩家（PlayerIns，0 = 不算距离）。血量、句柄、时间由调用方填。
inline Sample Read(const Globals& g,U64 body,U64 me,Control control) noexcept {
    Sample s;
    std::uint32_t key[2]{};
    if (native::Copy(body + 0x78,key,sizeof key)) { s.keyLo = key[0]; s.keyHi = key[1]; }
    std::int32_t state = 0, group = 0; U64 sync = 0;
    if (native::Pointer(g.session) && native::Read(g.session + 0xC,state)) s.session = state;
    // 0x4ea780：同步键的组 == [[WorldChrMan+0x9910]+0x120]+3 就是本机的
    if (native::Pointer(g.worldChr) && native::Read(g.worldChr + 0x9910,sync) && native::Pointer(sync) && native::Read(sync + 0x120,group)) s.localGroup = group + 3;
    // AI：控制器 ChrIns+0x60（+0x10 回指本体）+0xF0 bit 0x20
    U64 controller = 0, back = 0; std::uint8_t aiByte = 0;
    if (native::Read(body + 0x60,controller) && native::Pointer(controller) && native::Read(controller + 0x10,back) && back == body && native::Read(controller + 0xF0,aiByte))
        s.ai = (aiByte & 0x20) ? 1 : 0;
    U64 manipulator = 0, vtable = 0;
    if (native::Read(body + 0x5A0,manipulator)) {
        if (!manipulator) s.manipulator = 0;
        else if (native::Pointer(manipulator) && native::Read(manipulator,vtable) && vtable >= g.base && vtable - g.base < meter_game::ImageSize)
            s.manipulator = static_cast<std::uint32_t>(vtable - g.base);
    }
    s.posValid = ChrPosition(body,s.pos);
    float place[3]{};
    if (native::Copy(body + 0x80,place,sizeof place)) { s.place = {place[0],place[1],place[2]}; s.placeValid = Usable(s.place); }
    s.meValid = me && ChrPosition(me,s.me);
    s.flagsValid = native::Copy(body + 0x1F0,s.f1f0.data(),s.f1f0.size()) && native::Copy(body + 0x540,s.f540.data(),s.f540.size());
    if (control) s.own = control(body);
    return s;
}
}
