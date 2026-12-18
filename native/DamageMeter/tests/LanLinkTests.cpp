#include "DmLanFiles.h"
#include <cstdio>
#include <cwctype>
#include <string>

static int passed = 0, failed = 0;
#define CHECK(c) do { if (c) ++passed; else { ++failed; std::printf("FAIL %s:%d %s\n",__FILE__,__LINE__,#c); } } while (0)
using namespace dm::link;
constexpr std::uint64_t Now = 1700000000000ULL, A = 76561198000000001ULL, B = 76561198000000002ULL;
static const std::string Header = "EldenNR-LanLink 1 1700000000000\n";
static void Parser() {
    const auto normal = ParseLanLink("EldenNR-LanLink 1 1700000000000\r\n76561198000000001 100 62\r\n76561198000000002   25   -1\r\n",Now);
    CHECK(normal.state == LanState::Ok && normal.count == 2);
    CHECK(normal.LossFor(A,2,Now) == 100);
    CHECK(normal.LossFor(B,2,Now) == 25);
    CHECK(normal.LossFor(42,2,Now) == -1);
    const auto star = ParseLanLink(Header + "* 88 -1\n",Now);
    CHECK(star.count == 1 && star.LossFor(A,1,Now) == 88);
    CHECK(star.LossFor(A,2,Now) == -1 && star.LossFor(A,0,Now) == -1);
    const auto exact = ParseLanLink(Header + "* 88 100\n76561198000000001 0 -1\n",Now);
    CHECK(exact.LossFor(A,1,Now) == 0);
    CHECK(exact.LossFor(B,1,Now) == 88);
    CHECK(ParseLanLink(Header,Now + 10000).state == LanState::Ok);
    CHECK(ParseLanLink(Header,Now - 10000).state == LanState::Ok);
    CHECK(ParseLanLink(Header,Now + 10001).state == LanState::Stale);
    CHECK(ParseLanLink(Header,Now - 10001).state == LanState::Stale);
    CHECK(normal.LossFor(A,1,Now + 10001) == -1); // 缓存也必须到期
    for (const auto* bad : {"", "oops 1 1700000000000\n", "EldenNR-LanLink 2 1700000000000\n", "EldenNR-LanLink 1 -1\n",
        "EldenNR-LanLink 1 18446744073709551616\n", "EldenNR-LanLink 1 1700000000000 extra\n"}) {
        CHECK(ParseLanLink(bad,Now).state == LanState::Bad);
    }
    std::string damaged = Header + std::string(300,'9') + " 10 -1\n" +
        "bad 10 -1\n0 1 1\n1 -1 -1\n1 1001 62\n1 0 -2\n1 0 2147483648\n1 0 2 junk\n1 0x10 20\n" +
        "18446744073709551616 0 -1\n76561198000000001 1000 -1\n76561198000000002 0 0\n";
    const auto clean = ParseLanLink(damaged,Now);
    CHECK(clean.state == LanState::Ok && clean.count == 2);
    CHECK(clean.LossFor(A,2,Now) == 1000 && clean.LossFor(B,2,Now) == 0);
    CHECK(ParseLanLink(Header + "1 10 -1\n1 99 12\n",Now).count == 1);
    std::string many = Header;
    for (int i = 1; i <= 20; ++i) many += std::to_string(i) + " 10 -1\n";
    const auto capped = ParseLanLink(many,Now);
    CHECK(capped.count == 16 && capped.LossFor(16,20,Now) == 10 && capped.LossFor(17,20,Now) == -1);
}
static void Backend() {
    CHECK(CheckLanBackend(19999,true,false) == BackendVerdict::Wait);
    CHECK(CheckLanBackend(19999,true,true) == BackendVerdict::Wait);
    CHECK(CheckLanBackend(20000,true,true) == BackendVerdict::Normal);
    CHECK(CheckLanBackend(20000,true,false) == BackendVerdict::Mismatch);
    CHECK(CheckLanBackend(20000,false,false) == BackendVerdict::Wait);
    CHECK(CheckLanBackend(59999,false,false) == BackendVerdict::Wait);
    CHECK(CheckLanBackend(60000,false,false) == BackendVerdict::Mismatch);
    CHECK(CheckLanBackend(60000,true,true) == BackendVerdict::Normal);
    CHECK(std::string_view(LanBackendNotice(true)).find('\n') != std::string_view::npos);
    CHECK(std::string_view(LanBackendNotice(false)).find("steamclient64.dll 不见了") != std::string_view::npos);
}
static bool Write(const std::wstring& path, const std::string& text) {
    const HANDLE file = CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const bool ok = WriteFile(file,text.data(),static_cast<DWORD>(text.size()),&written,nullptr) && written == text.size();
    CloseHandle(file); return ok;
}
static void Files() {
    wchar_t exe[32768]{}; GetModuleFileNameW(nullptr,exe,32768);
    std::wstring dir(exe); dir.resize(dir.find_last_of(L"\\/") + 1);
    const auto file = dir + L"lan-link-test-" + std::to_wstring(GetCurrentProcessId()) + L".txt";
    const auto other = file + L".tmp", alias = file + L".alias";
    CHECK(ReadLanFile(file.c_str(),Now).state == LanState::Missing);
    CHECK(Write(file,Header + "* 100 999\n"));
    CHECK(ReadLanFile(file.c_str(),Now).LossFor(A,1,Now) == 100);
    CHECK(ReadLanFile(file.c_str(),Now + 10001).state == LanState::Stale);
    CHECK(LanFileExists(file.c_str()));
    CHECK(SameLanFile(file.c_str(),file.c_str()));
    auto upper = file; for (auto& c : upper) c = static_cast<wchar_t>(towupper(c));
    CHECK(SameLanFile(upper.c_str(),file.c_str()));
    const auto relative = dir + L".\\" + file.substr(dir.size());
    CHECK(SameLanFile(relative.c_str(),file.c_str()));
    CHECK(CreateHardLinkW(alias.c_str(),file.c_str(),nullptr) != FALSE);
    CHECK(SameLanFile(alias.c_str(),file.c_str())); // 不同路径通过文件身份认出目录联接等别名
    CHECK(Write(other,Header + "* 200 -1\n"));
    CHECK(!SameLanFile(other.c_str(),file.c_str()));
    CHECK(MoveFileExW(other.c_str(),file.c_str(),MOVEFILE_REPLACE_EXISTING) != FALSE);
    CHECK(ReadLanFile(file.c_str(),Now).LossFor(A,1,Now) == 200);
    CHECK(!SameLanFile(alias.c_str(),file.c_str()));
    CHECK(Write(file,"wrong header\n"));
    CHECK(ReadLanFile(file.c_str(),Now).state == LanState::Bad);
    CHECK(Write(file,Header + std::string(4096,'x')));
    CHECK(ReadLanFile(file.c_str(),Now).state == LanState::Bad);
    CHECK(DeleteFileW(file.c_str()) != FALSE);
    CHECK(DeleteFileW(alias.c_str()) != FALSE);
    CHECK(!LanFileExists(file.c_str()));
    CHECK(ReadLanFile(file.c_str(),Now).state == LanState::Missing);
    CHECK(!SameLanFile(file.c_str(),other.c_str()));
    CHECK(ReadLanFile(L"",Now).state == LanState::Missing);
    const auto unixNow = UnixMs();
    CHECK(unixNow > 1700000000000ULL && unixNow < 3000000000000ULL);
}
int main() {
    Parser(); Backend(); Files();
    std::printf("RESULT %s pass=%d fail=%d\n",failed ? "FAIL" : "PASS",passed,failed);
    return failed ? 1 : 0;
}
