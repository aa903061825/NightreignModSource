// 游戏窗口消息被屏蔽前，先给面板留一份按键和鼠标副本。
#pragma once
#include <windows.h>
#include <array>
#include <mutex>

namespace dm::app {
class WindowInput {
public:
    struct Frame {
        std::array<bool,256> pressed{},held{};
        int wheel=0;
        bool clickPoint=false;
        POINT point{}; // client pixels at button-down, before render-target scaling
    };

    void Key(int vk,bool down,bool raw,ULONGLONG now) {
        if(vk<0||vk>=256)return;
        std::lock_guard<std::mutex> lock(mx_);
        Event(vk,down,raw,now);
    }
    void Mouse(bool down,bool raw,ULONGLONG now,const POINT* point) {
        std::lock_guard<std::mutex> lock(mx_);
        if(Event(VK_LBUTTON,down,raw,now)&&down&&point){clickPoint_=true;point_=*point;}
    }
    void Wheel(int delta,bool raw,ULONGLONG now) {
        std::lock_guard<std::mutex> lock(mx_);
        if(!raw&&rawWheelSeen_&&now>=rawWheelAt_&&now-rawWheelAt_<100)return;
        if(raw){rawWheelSeen_=true;rawWheelAt_=now;}
        wheel_+=delta;
    }
    void Sample(int vk,bool down,ULONGLONG now) {
        std::lock_guard<std::mutex> lock(mx_);
        auto& k=keys_[vk];
        // A completed down/up between frames is still a press. Do not replace
        // recent window events with a delayed asynchronous keyboard sample.
        if(k.eventSeen&&now>=k.eventAt&&now-k.eventAt<120)return;
        Update(k,down);
    }
    Frame Drain(bool foreground) {
        std::lock_guard<std::mutex> lock(mx_);
        if(!foreground){ResetLocked();return {};}
        Frame f;
        for(size_t i=0;i<keys_.size();++i){f.pressed[i]=keys_[i].pressed;f.held[i]=keys_[i].down;keys_[i].pressed=false;}
        f.wheel=wheel_;wheel_=0;f.clickPoint=clickPoint_;f.point=point_;clickPoint_=false;
        return f;
    }
    void DiscardPresses() {
        std::lock_guard<std::mutex> lock(mx_);
        for(auto& k:keys_)k.pressed=false;
        wheel_=0;clickPoint_=false;
    }
    void Reset(){std::lock_guard<std::mutex> lock(mx_);ResetLocked();}
private:
    struct KeyState {bool down=false,pressed=false,eventSeen=false,rawSeen=false;ULONGLONG eventAt=0,rawAt=0;};
    std::mutex mx_;
    std::array<KeyState,256> keys_{};
    bool clickPoint_=false,rawWheelSeen_=false;
    POINT point_{};
    int wheel_=0;
    ULONGLONG rawWheelAt_=0;
    static bool Update(KeyState& k,bool down){const bool press=down&&!k.down;k.pressed|=press;k.down=down;return press;}
    bool Event(int vk,bool down,bool raw,ULONGLONG now) {
        auto& k=keys_[vk];
        // Windows may deliver both raw and legacy messages for one physical
        // press. Raw input is authoritative during that short delivery window.
        if(!raw&&k.rawSeen&&now>=k.rawAt&&now-k.rawAt<100)return false;
        k.eventSeen=true;k.eventAt=now;
        if(raw){k.rawSeen=true;k.rawAt=now;}
        return Update(k,down);
    }
    void ResetLocked(){keys_={};wheel_=0;clickPoint_=false;rawWheelSeen_=false;rawWheelAt_=0;}
};
}
