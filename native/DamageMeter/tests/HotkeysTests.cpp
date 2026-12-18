// F7「按键」页（DmHotkeys.h／DmHotkeysIo.h，）：照各 MOD 自己的读法读、按各 MOD 的规矩判断、写回只动那一行
#include "DmHotkeysIo.h"
#include "key_capture.h"
#include <cstdio>
#include <string>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::hotkeys;

static State All() {   // 三个 MOD 都在、ini 都是空的
    State s;
    for (bool& o : s.owner) o = true;
    ReadWardrobe("", s); ReadEmote("", s); ReadAbyss("", s);
    return s;
}

static void IniText() {
    std::string v;
    const std::string w = "; 注释\r\n[WardrobePanel]\r\n; HotkeyVk=120\r\nEnabled=1\r\nHotkeyVk = 116 \r\nVoice=1\r\n";
    CHECK(Get(w, "WardrobePanel", "HotkeyVk", v) && v == "116");          // 注释不算，空格去掉
    CHECK(!Get(w, "Other", "HotkeyVk", v));
    // 原地换值，别的行（注释、中文）一个字节不动
    CHECK(Set(w, "WardrobePanel", "HotkeyVk", "74") == "; 注释\r\n[WardrobePanel]\r\n; HotkeyVk=120\r\nEnabled=1\r\nHotkeyVk=74\r\nVoice=1\r\n");
    // 没有这个键：接在段里最后一个键后面
    CHECK(Set("[A]\r\nx=1\r\n; tail\r\n[B]\r\ny=2\r\n", "A", "k", "J") == "[A]\r\nx=1\r\nk=J\r\n; tail\r\n[B]\r\ny=2\r\n");
    // 段也没有：末尾加段（没换行的末行先补）
    CHECK(Set("[A]\r\nx=1", "Quest", "list_key", "J") == "[A]\r\nx=1\r\n[Quest]\r\nlist_key=J\r\n");
    CHECK(Set("", "Quest", "list_key", "J") == "[Quest]\r\nlist_key=J\r\n");
    // 表情轮盘不分段：哪段都认，取第一个
    CHECK(Get("[EmoteWheel]\nLobbyKey=114\n", "", "LobbyKey", v) && v == "114");
    CHECK(Set("[EmoteWheel]\nLobbyKey=114\n", "", "LobbyKey", "0") == "[EmoteWheel]\nLobbyKey=0\n");   // LF 文件写 LF
    CHECK(Set("[EmoteWheel]\r\nWheelKey=9\r\n", "", "LobbyKey", "114") == "[EmoteWheel]\r\nWheelKey=9\r\nLobbyKey=114\r\n");
}

static void Reading() {
    const State d = All();
    CHECK(d.vk[BWardrobe] == VK_F5 && d.vk[BLobby] == VK_F3 && d.vk[BWheel] == VK_TAB && d.vk[BWheelPrev] == 'Q' && d.vk[BWheelNext] == 'E');
    CHECK(d.vk[BRelic] == VK_OEM_3 && d.vk[BQuest] == 'J' && d.vk[BCurse] == 'K' && d.vk[BRecord] == 'L' && d.vk[BInvite] == VK_F9 && d.vk[BLan] == VK_F10);
    CHECK(d.inPage[0] == 'F' && d.inPage[3] == VK_DELETE);
    { State s; ReadWardrobe("[WardrobePanel]\r\nTestHotkey=0\r\nHotkeyVk=74\r\n", s); CHECK(s.vk[BWardrobe] == 0); }   // 快捷键关了
    { State s; ReadWardrobe("[WardrobePanel]\r\nHotkeyVk=118\r\n", s); CHECK(s.vk[BWardrobe] == VK_F5); }               // F7 退回 F5
    { State s; ReadWardrobe("[WardrobePanel]\r\nHotkeyVk=117\r\n", s); CHECK(s.vk[BWardrobe] == VK_F6); }               // F6 现在可以
    { State s; ReadEmote("WheelKey=9\nWheelModifier=17\nLobbyKey=0\n", s); CHECK(s.wheelModifier == VK_CONTROL && s.vk[BLobby] == 0); }
    // 永夜的先后：邀请 → 局域网 → 任务 → 本局诅咒 → 遗物 → 记录，后读的和前面重了就用默认
    {
        State s; ReadAbyss("[Party]\r\ninvite_key=J\r\n[Quest]\r\nlist_key=J\r\n[Lan]\r\npanel_key=K\r\n", s);
        CHECK(s.vk[BInvite] == 'J' && s.vk[BQuest] == 'J' && s.vk[BLan] == VK_F10);   // 任务 J 和邀请重了：留默认 J（和永夜一样）
    }
    { State s; ReadAbyss("[Relic]\r\nkey=L\r\n", s); CHECK(s.vk[BRelic] == VK_OEM_3 && s.vk[BRecord] == 'L'); }   // 旧写法 L 不算
    { State s; ReadAbyss("[Relic]\r\nkey=B\r\nopen_key=~\r\n", s); CHECK(s.vk[BRelic] == VK_OEM_3); }
    { State s; ReadAbyss("[Relic]\r\nopen_key=L\r\n", s); CHECK(s.vk[BRelic] == 'L' && s.vk[BRecord] == 0); }   // L 被占：记录没有键
    { State s; ReadAbyss("[Relic]\r\nfilter_key=F10\r\nsort_key=U\r\n", s); CHECK(s.inPage[0] == 'F' && s.inPage[1] == 'U'); }
}

static void Judging() {
    State s = All(); int other = -1;
    CHECK(Judge(s, BWardrobe, VK_F5, other) == Unchanged);
    CHECK(Judge(s, BWardrobe, 'B', other) == Ok && other < 0);
    CHECK(Judge(s, BWardrobe, 'J', other) == Swapped && other == BQuest);
    { int changed[2]{}; State t = s; CHECK(Apply(t, BWardrobe, 'J', other, changed) == 2 && t.vk[BWardrobe] == 'J' && t.vk[BQuest] == VK_F5); }
    CHECK(Judge(s, BWardrobe, 'G', other) == Native);           // 游戏的键
    CHECK(Judge(s, BWardrobe, VK_F1, other) == Native);
    CHECK(Judge(s, BWardrobe, VK_F7, other) == Fixed);
    CHECK(Judge(s, BWardrobe, VK_RETURN, other) == NotAKey);
    CHECK(Judge(s, BQuest, VK_TAB, other) == NotAKey);           // 永夜的 ini 写不了 Tab
    CHECK(Judge(s, BQuest, 'I', other) == RelicScreen);          // 遗物界面里的详情键
    CHECK(Judge(s, BWardrobe, 'Z', other) == RelicScreen);
    CHECK(Judge(s, BLan, 'U', other) == FunctionOnly);
    CHECK(Judge(s, BLan, VK_F6, other) == Ok);
    CHECK(Judge(s, BWheelPrev, 'A', other) == Ok);               // 翻页键只在轮盘开着时有用，游戏的键也行
    // 换过去那行收不了原来的键：任务要 F10（局域网），局域网收不了 J
    CHECK(Judge(s, BQuest, VK_F10, other) == Conflict && other == BLan);
    // 轮盘翻页要 J：任务收不了 Q（游戏的键）
    CHECK(Judge(s, BWheelPrev, 'J', other) == Conflict && other == BQuest);
    // 没加载的 MOD：自己那几行不能改，也不跟它换
    s.owner[Abyss] = false;
    CHECK(Judge(s, BQuest, 'B', other) == Unavailable);
    CHECK(Judge(s, BWardrobe, 'J', other) == Ok && other < 0);
}

static void Duplicates() {
    State s = All();
    CHECK(Duplicate(s, BWardrobe) < 0);
    s.vk[BQuest] = VK_F5;   // 遗物→设置里把任务改成了 F5
    CHECK(Duplicate(s, BWardrobe) == BQuest && Duplicate(s, BQuest) == BWardrobe);
    s.owner[Abyss] = false;
    CHECK(Duplicate(s, BWardrobe) < 0);
    s.owner[Abyss] = true; s.vk[BRecord] = 0; s.vk[BLobby] = 0;
    CHECK(Duplicate(s, BRecord) < 0 && Duplicate(s, BLobby) < 0);   // 没键的两行不算撞
}

static void Writing() {
    // 衣柜：写键也打开快捷键
    CHECK(Write("[WardrobePanel]\r\nTestHotkey=0\r\nHotkeyVk=116\r\n", BWardrobe, 'B') == "[WardrobePanel]\r\nTestHotkey=1\r\nHotkeyVk=66\r\n");
    // 永夜：~ 写成一个字节，F 键写 F6；读回来一样
    State s;
    const std::string a = Write(Write("", BRelic, VK_OEM_3), BLan, VK_F6);
    CHECK(a == "[Relic]\r\nopen_key=~\r\n[Lan]\r\npanel_key=F6\r\n");
    ReadAbyss(a, s); CHECK(s.vk[BRelic] == VK_OEM_3 && s.vk[BLan] == VK_F6);
    CHECK(Write("LobbyKey=114\r\n", BLobby, 0) == "LobbyKey=0\r\n");
    CHECK(Label(VK_OEM_3) == "～" && Label(VK_F10) == "F10" && Label('J') == "J" && AbyssName(VK_OEM_3) == "~");
    // 恢复默认之间不撞
    const State d = Defaults(All());
    for (int b = 0; b < kBinds; ++b) CHECK(Duplicate(d, b) < 0);
}

static void Files() {
    wchar_t dir[MAX_PATH]{}; GetTempPathW(MAX_PATH, dir);
    const std::wstring path = std::wstring(dir) + L"dm-hotkeys-test-" + std::to_wstring(GetCurrentProcessId()) + L".ini";
    // 衣柜的 ini 是 UTF-16LE：读成 UTF-8、写回还是 UTF-16LE，中文注释不坏
    const std::wstring wide = L"; 外观面板设置\r\n[WardrobePanel]\r\nHotkeyVk=116\r\n";
    {
        HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
        DWORD n = 0; WriteFile(f, "\xFF\xFE", 2, &n, nullptr); WriteFile(f, wide.data(), DWORD(wide.size() * 2), &n, nullptr); CloseHandle(f);
    }
    std::string text; int enc = -1;
    CHECK(ReadText(path, text, enc) && enc == 2 && text == "; 外观面板设置\r\n[WardrobePanel]\r\nHotkeyVk=116\r\n");
    CHECK(WriteText(path, Write(text, BWardrobe, 'B'), enc));
    std::string back; int enc2 = -1;
    CHECK(ReadText(path, back, enc2) && enc2 == 2 && back == "; 外观面板设置\r\n[WardrobePanel]\r\nHotkeyVk=66\r\nTestHotkey=1\r\n");
    CHECK(GetPrivateProfileIntW(L"WardrobePanel", L"HotkeyVk", 0, path.c_str()) == 66);   // 衣柜自己的读法读得到
    // UTF-8 BOM 原样留着
    CHECK(WriteText(path, "[Quest]\r\nlist_key=J\r\n", 1));
    CHECK(ReadText(path, back, enc2) && enc2 == 1 && back == "[Quest]\r\nlist_key=J\r\n");
    DeleteFileW(path.c_str());
    int keep = 7; CHECK(!ReadText(path, back, keep) && keep == 7);   // 读不到：编码不动
}

static void Capture() {
    // 进程里一个信号：等按键时设上，松完键才放
    static SHORT down[256]{};
    auto async = [](int vk) -> SHORT { return down[vk & 0xFF]; };
    key_capture::Holder h;
    CHECK(!key_capture::Active());
    h.Frame(true, async, 1000); CHECK(key_capture::Active() && h.Mine());
    down['J'] = SHORT(-32768);
    h.Frame(false, async, 1100); CHECK(key_capture::Active());     // J 还按着
    down['J'] = 0;
    h.Frame(false, async, 1200); CHECK(!key_capture::Active() && !h.Mine());
    h.Frame(true, async, 2000); down['K'] = SHORT(-32768);
    h.Frame(false, async, 2100); h.Frame(false, async, 4200);       // 一直按着也最多 2 秒
    CHECK(!key_capture::Active());
    down['K'] = 0;
}

int main() {
    IniText(); Reading(); Judging(); Duplicates(); Writing(); Files(); Capture();
    std::printf("RESULT %s pass=%d fail=%d\n", failed ? "FAIL" : "PASS", passed, failed);
    return failed ? 1 : 0;
}
