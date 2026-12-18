// F7「手柄」页的 EmoteWheel.ini 读写（DmPadConfig.h）：只动三个扳机键，别的行一个字节都不变
#include "DmPadConfig.h"
#include <cstdio>
#include <string>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::pad;

// 发的 EmoteWheel.ini 那一段（没有扳机键）
static const std::string kOld =
    "[EmoteWheel]\r\n"
    "; 表情轮盘按键\r\n"
    "WheelKey=9\r\n"
    "Gamepad=1\r\n"
    "GamepadWheel=View\r\n"
    "GamepadHoldMs=300\r\n"
    "MouseSensitivity=1.00\r\n";

static void Parsing() {
    const TriggerConfig empty = Parse("");
    CHECK(empty.available == 1 && empty.quick == 1 && empty.drop == 30 && empty.rise == 10);
    const TriggerConfig c = Parse("[EmoteWheel]\r\n; GamepadTriggerReleaseDrop=60\r\n  GamepadTriggerQuickRelease = 0 \r\nGamepadTriggerReleaseDrop=45\nGamepadTriggerPressRise=20\r\n");
    CHECK(c.quick == 0 && c.drop == 45 && c.rise == 20);      // 注释不算，空格、LF 都认
    const TriggerConfig bad = Parse("GamepadTriggerQuickRelease=2\r\nGamepadTriggerReleaseDrop=95\r\nGamepadTriggerPressRise=abc\r\n");
    CHECK(bad.quick == 1 && bad.drop == 30 && bad.rise == 10); // 超范围、不是数字：和表情轮盘一样按默认
    CHECK(Parse("GamepadTriggerReleaseDrop=35").drop == 35);    // 手写的非档位值照样认
    CHECK(TriggerConfig{}.available == 0);                      // 没加载表情轮盘
}
static void Writing() {
    TriggerConfig c; c.available = 1; c.quick = 0; c.drop = 45; c.rise = 5;
    // 旧文件没有这三个键：接在 GamepadHoldMs 后面，其余原样
    const std::string a = Apply(kOld, c);
    CHECK(a == "[EmoteWheel]\r\n; 表情轮盘按键\r\nWheelKey=9\r\nGamepad=1\r\nGamepadWheel=View\r\nGamepadHoldMs=300\r\n"
               "GamepadTriggerQuickRelease=0\r\nGamepadTriggerReleaseDrop=45\r\nGamepadTriggerPressRise=5\r\nMouseSensitivity=1.00\r\n");
    { TriggerConfig back = Parse(a); back.available = 1; CHECK(back == c); }
    CHECK(Apply(a, c) == a);                                    // 再写一次不变
    // 已有的键原地换值，注释（含中文）和顺序不动
    c.quick = 1; c.drop = 60; c.rise = 20;
    const std::string b = Apply(a, c);
    CHECK(b == "[EmoteWheel]\r\n; 表情轮盘按键\r\nWheelKey=9\r\nGamepad=1\r\nGamepadWheel=View\r\nGamepadHoldMs=300\r\n"
               "GamepadTriggerQuickRelease=1\r\nGamepadTriggerReleaseDrop=60\r\nGamepadTriggerPressRise=20\r\nMouseSensitivity=1.00\r\n");
    // 注释掉的同名键不当真：真键补上，注释留着
    const std::string commented = Apply("[EmoteWheel]\r\n; GamepadTriggerReleaseDrop=99\r\nGamepadHoldMs=300\r\n", c);
    CHECK(commented.find("; GamepadTriggerReleaseDrop=99\r\n") != std::string::npos && Parse(commented).drop == 60);
    // 空文件：补段名
    CHECK(Apply("", c) == "[EmoteWheel]\r\nGamepadTriggerQuickRelease=1\r\nGamepadTriggerReleaseDrop=60\r\nGamepadTriggerPressRise=20\r\n");
    // 没有 GamepadHoldMs、最后一行没换行：接在末尾
    CHECK(Apply("[EmoteWheel]\r\nWheelKey=9", c) == "[EmoteWheel]\r\nWheelKey=9\r\nGamepadTriggerQuickRelease=1\r\nGamepadTriggerReleaseDrop=60\r\nGamepadTriggerPressRise=20\r\n");
    // GamepadHoldMs 是最后一行且没换行
    CHECK(Apply("[EmoteWheel]\r\nGamepadHoldMs=300", c) == "[EmoteWheel]\r\nGamepadHoldMs=300\r\nGamepadTriggerQuickRelease=1\r\nGamepadTriggerReleaseDrop=60\r\nGamepadTriggerPressRise=20\r\n");
}
static void Options() {
    for (const int o : kDropOptions) CHECK(o >= kDropMin && o <= kDropMax && Parse("GamepadTriggerReleaseDrop=" + std::to_string(o)).drop == o);
    for (const int o : kRiseOptions) CHECK(o >= kRiseMin && o <= kRiseMax && Parse("GamepadTriggerPressRise=" + std::to_string(o)).rise == o);
    bool hasDefaultDrop = false, hasDefaultRise = false;
    for (const int o : kDropOptions) hasDefaultDrop |= o == 30;
    for (const int o : kRiseOptions) hasDefaultRise |= o == 10;
    CHECK(hasDefaultDrop && hasDefaultRise);
}
int main() {
    Parsing(); Writing(); Options();
    std::printf("RESULT %s pass=%d fail=%d\n",failed ? "FAIL" : "PASS",passed,failed);
    return failed ? 1 : 0;
}
