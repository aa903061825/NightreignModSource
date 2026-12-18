// 网络：WinHTTP 同步请求，只在后台线程和开局抽取用的临时线程里调用；游戏线程最多等开局那一次（见 DbGame.cpp）。
// 不碰游戏内存。
#include "DbCore.h"

#include <cstdio>
#include <winhttp.h>
#include <bcrypt.h>


namespace db {
namespace {

constexpr std::size_t kMaxResponse = 256 * 1024;

HINTERNET session = nullptr;
std::wstring host;
std::wstring basePath;
INTERNET_PORT port = 0;
bool secure = false;
std::atomic_bool enabled{false};
std::string token;

constexpr char kAlphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

bool ValidToken(const std::string& text) {
    if (text.size() != 43) return false;
    for (const char c : text) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_')) return false;
    }
    return true;
}

std::string ReadSmallFile(const std::wstring& path) {
    const HANDLE handle = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (handle == INVALID_HANDLE_VALUE) return {};
    char buffer[4096]{};
    DWORD got = 0;
    const BOOL okay = ReadFile(handle, buffer, sizeof(buffer) - 1, &got, nullptr);
    CloseHandle(handle);
    return okay ? std::string(buffer, got) : std::string();
}

// 第一行，去掉 BOM 和首尾空白。
std::string FirstLine(std::string text) {
    if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF) text.erase(0, 3);
    const auto end = text.find_first_of("\r\n");
    if (end != std::string::npos) text.resize(end);
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
    std::size_t start = 0;
    while (start < text.size() && (text[start] == ' ' || text[start] == '\t')) ++start;
    return text.substr(start);
}

std::wstring Widen(const std::string& ascii) {
    std::wstring wide;
    for (const char c : ascii) wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    return wide;
}

bool LoadOrCreateToken(const std::wstring& directory) {
    const std::wstring path = directory + L"deathbox-identity.txt";
    std::string text = FirstLine(ReadSmallFile(path));
    if (ValidToken(text)) {
        token = text;
        return true;
    }
    U8 random[32]{};
    if (BCryptGenRandom(nullptr, random, sizeof(random), BCRYPT_USE_SYSTEM_PREFERRED_RNG) != 0) return false;
    text = Base64(random, sizeof(random));
    while (!text.empty() && text.back() == '=') text.pop_back();
    for (char& c : text) c = c == '+' ? '-' : c == '/' ? '_' : c;
    if (!ValidToken(text)) return false;
    const std::string line = text + "\r\n";
    if (!AtomicWrite(path, line.data(), line.size())) return false;
    token = text;
    return true;
}

}  // namespace

bool NetConfigure(const std::wstring& directory) noexcept {
    enabled.store(false);
    std::wstring url;
    wchar_t environment[512]{};
    const DWORD length = GetEnvironmentVariableW(L"ELDENNR_LOBBY_URL", environment, 512);
    if (length >= 512) return false;
    if (length > 0) url = environment;
    if (url.empty()) url = Widen(FirstLine(ReadSmallFile(directory + L"deathbox-server.txt")));
    if (url.empty() || _wcsicmp(url.c_str(), L"off") == 0) {
        Log("NET_DISABLED reason=config");
        return false;
    }
    if (url.back() != L'/') url += L'/';
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    parts.dwSchemeLength = static_cast<DWORD>(-1);
    parts.dwHostNameLength = static_cast<DWORD>(-1);
    parts.dwUrlPathLength = static_cast<DWORD>(-1);
    if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts) || !parts.lpszHostName || !parts.dwHostNameLength) {
        Log("NET_DISABLED reason=bad_url");
        return false;
    }
    host.assign(parts.lpszHostName, parts.dwHostNameLength);
    basePath.assign(parts.lpszUrlPath ? parts.lpszUrlPath : L"/", parts.lpszUrlPath ? parts.dwUrlPathLength : 1);
    if (basePath.empty() || basePath.back() != L'/') basePath += L'/';
    port = parts.nPort;
    secure = parts.nScheme == INTERNET_SCHEME_HTTPS;
    if (!LoadOrCreateToken(directory)) {
        Log("NET_DISABLED reason=identity");
        return false;
    }
    session = WinHttpOpen(L"NightreignDeathBox/2", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) session = WinHttpOpen(L"NightreignDeathBox/2", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!session) {
        Log("NET_DISABLED reason=winhttp error=%lu", GetLastError());
        return false;
    }
    enabled.store(true);
    Log("NET_READY");
    return true;
}

bool NetEnabled() noexcept { return enabled.load(); }


void NetShutdown() noexcept {
    // 进程退出时临时线程可能还拿着会话，句柄交给系统回收。
    enabled.store(false);
}

int NetPost(const wchar_t* endpoint, const std::string& body, std::string& response, DWORD timeoutMs) noexcept {
    response.clear();
    if (!enabled.load() || !session || !endpoint) return -1;
    const std::wstring path = basePath + L"deathbox/" + endpoint;
    const std::wstring headers = L"Content-Type: application/json\r\nAuthorization: Lobby " + Widen(token) + L"\r\n";
    int status = -1;
    HINTERNET connection = WinHttpConnect(session, host.c_str(), port, 0);
    HINTERNET request = connection ? WinHttpOpenRequest(connection, L"POST", path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                        WINHTTP_DEFAULT_ACCEPT_TYPES, secure ? WINHTTP_FLAG_SECURE : 0)
                                   : nullptr;
    if (request) {
        const int ms = static_cast<int>(timeoutMs);
        (void)WinHttpSetTimeouts(request, ms, ms, ms, ms);
        const BOOL sent = WinHttpSendRequest(request, headers.c_str(), static_cast<DWORD>(-1), const_cast<char*>(body.data()),
                                             static_cast<DWORD>(body.size()), static_cast<DWORD>(body.size()), 0);
        if (sent && WinHttpReceiveResponse(request, nullptr)) {
            DWORD code = 0, size = sizeof(code);
            if (WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                                    &code, &size, WINHTTP_NO_HEADER_INDEX)) {
                status = static_cast<int>(code);
            }
            for (;;) {
                DWORD available = 0;
                if (!WinHttpQueryDataAvailable(request, &available) || !available) break;
                if (response.size() + available > kMaxResponse) { status = -1; break; }
                const std::size_t at = response.size();
                response.resize(at + available);
                DWORD read = 0;
                if (!WinHttpReadData(request, response.data() + at, available, &read)) { status = -1; break; }
                response.resize(at + read);
                if (!read) break;
            }
        }
    }
    if (request) WinHttpCloseHandle(request);
    if (connection) WinHttpCloseHandle(connection);
    return status;
}

std::string Base64(const void* bytes, std::size_t size) {
    const auto* in = static_cast<const U8*>(bytes);
    std::string out;
    out.reserve((size + 2) / 3 * 4);
    for (std::size_t i = 0; i < size; i += 3) {
        const U32 a = in[i], b = i + 1 < size ? in[i + 1] : 0u, c = i + 2 < size ? in[i + 2] : 0u;
        const U32 triple = (a << 16) | (b << 8) | c;
        out.push_back(kAlphabet[(triple >> 18) & 63]);
        out.push_back(kAlphabet[(triple >> 12) & 63]);
        out.push_back(i + 1 < size ? kAlphabet[(triple >> 6) & 63] : '=');
        out.push_back(i + 2 < size ? kAlphabet[triple & 63] : '=');
    }
    return out;
}

bool Unbase64(const char* text, std::size_t size, std::vector<U8>& out) {
    out.clear();
    if (!text || size % 4) return false;
    auto value = [](char c) -> int {
        if (c >= 'A' && c <= 'Z') return c - 'A';
        if (c >= 'a' && c <= 'z') return c - 'a' + 26;
        if (c >= '0' && c <= '9') return c - '0' + 52;
        if (c == '+') return 62;
        if (c == '/') return 63;
        return -1;
    };
    out.reserve(size / 4 * 3);
    for (std::size_t i = 0; i < size; i += 4) {
        const bool last = i + 4 == size;
        const int pad = last ? (text[i + 3] == '=' ? (text[i + 2] == '=' ? 2 : 1) : 0) : 0;
        int v[4]{};
        for (int k = 0; k < 4 - pad; ++k) {
            v[k] = value(text[i + k]);
            if (v[k] < 0) { out.clear(); return false; }
        }
        const U32 triple = (static_cast<U32>(v[0]) << 18) | (static_cast<U32>(v[1]) << 12) | (static_cast<U32>(v[2]) << 6) | static_cast<U32>(v[3]);
        out.push_back(static_cast<U8>(triple >> 16));
        if (pad < 2) out.push_back(static_cast<U8>(triple >> 8));
        if (pad < 1) out.push_back(static_cast<U8>(triple));
    }
    return true;
}

bool ParseRecords(const std::string& json, std::vector<Record>& out) {
    out.clear();
    const auto key = json.find("\"records\"");
    if (key == std::string::npos) return false;
    std::size_t at = json.find('[', key);
    if (at == std::string::npos) return false;
    std::vector<U8> bytes;
    for (++at; at < json.size();) {
        const char c = json[at];
        if (c == ']') return true;
        if (c != '"') { ++at; continue; }
        const auto end = json.find('"', at + 1);
        if (end == std::string::npos) return false;
        if (Unbase64(json.data() + at + 1, end - at - 1, bytes) && bytes.size() == sizeof(Record) && out.size() < kSpawnLimit * 2) {
            Record record;
            std::memcpy(&record, bytes.data(), sizeof(record));
            out.push_back(record);
        }
        at = end + 1;
    }
    return false;
}

std::string UploadBody(const char* fingerprint, const Record& record) {
    Record copy = record;
    copy.flags = 0;
    copy.opened = 0;
    return std::string("{\"fp\":\"") + fingerprint + "\",\"record\":\"" + Base64(&copy, sizeof(copy)) + "\"}";
}

std::string DrawBody(const char* fingerprint, U32 mapId, const std::vector<U32>& areas) {
    std::string body = std::string("{\"fp\":\"") + fingerprint + "\",\"map\":" + std::to_string(mapId) + ",\"areas\":[";
    for (std::size_t i = 0; i < areas.size() && i < kMaxAreas; ++i) {
        if (i) body.push_back(',');
        body += std::to_string(areas[i]);
    }
    return body + "]}";
}

std::string FetchBody(const char* fingerprint, const std::vector<U64>& ids) {
    std::string body = std::string("{\"fp\":\"") + fingerprint + "\",\"ids\":[";
    bool first = true;
    for (std::size_t i = 0; i < ids.size() && i < kSpawnLimit * 2; ++i) {
        if ((ids[i] & kIdTagMask) != kServerIdTag) continue;
        char text[24]{};
        std::snprintf(text, sizeof(text), "\"%016llx\"", static_cast<unsigned long long>(ids[i]));
        if (!first) body.push_back(',');
        body += text;
        first = false;
    }
    return body + "]}";
}

}  // namespace db
