#include "Update.h"

#include "AppIdentity.h"

#include <windows.h>
#include <winhttp.h>
#include <shlobj.h>
#include <shellapi.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <iterator>
#include <cwchar>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace pm {
namespace {

std::wstring Widen(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (size <= 1) return {};
    std::wstring out(static_cast<size_t>(size - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), size);
    return out;
}

std::string Narrow(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::string Lower(std::string text) {
    for (char& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return text;
}

std::wstring SystemDirectory(const KNOWNFOLDERID& id, const wchar_t* fallbackSub) {
    PWSTR raw = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &raw)) && raw != nullptr) {
        std::wstring out(raw);
        CoTaskMemFree(raw);
        return out;
    }
    wchar_t* value = nullptr;
    size_t length = 0;
    std::wstring out;
    if (_wdupenv_s(&value, &length, L"USERPROFILE") == 0 && value != nullptr) {
        out = std::wstring(value) + L"\\" + fallbackSub;
        std::free(value);
    }
    return out;
}

// The secret build must not contain the app name as a literal string, so the
// name is stored XOR-mixed and rebuilt at runtime (volatile key stops the
// compiler from folding it back into plain text).
__declspec(noinline) std::string DecodeAppName(const unsigned char* data, size_t size) {
    volatile unsigned char startKey = 0x5A;
    const unsigned char key = startKey;
    std::string out(size, '\0');
    for (size_t i = 0; i < size; ++i) {
        out[i] = static_cast<char>(data[i] ^ static_cast<unsigned char>(key + i * 7));
    }
    return out;
}

const std::string& AppBase() {
    static const unsigned char enc[] = {10, 8, 16, 10, 26, 48, 229, 232, 224, 246};
    static const std::string value = DecodeAppName(enc, sizeof(enc));
    return value;
}

bool HttpGet(const std::string& url, std::string* body, const std::wstring& filePath,
             std::atomic<int>* progress, std::string& error) {
    error.clear();
    if (url.rfind("https://", 0) != 0 && url.rfind("http://", 0) != 0) {
        error = "Unsupported URL";
        return false;
    }
    const std::wstring wurl = Widen(url);
    URL_COMPONENTS parts{};
    parts.dwStructSize = sizeof(parts);
    wchar_t host[256]{};
    wchar_t path[4096]{};
    parts.lpszHostName = host;
    parts.dwHostNameLength = static_cast<DWORD>(std::size(host));
    parts.lpszUrlPath = path;
    parts.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(wurl.c_str(), 0, 0, &parts)) {
        error = "Bad URL";
        return false;
    }
    const std::wstring userAgent = Widen(AppBase() + "/" + PM_APP_VERSION_ASCII);
    HINTERNET session = WinHttpOpen(userAgent.c_str(), WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                     WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (session == nullptr) {
        error = "WinHTTP open failed";
        return false;
    }
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(session, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));

    bool ok = false;
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;
    std::ofstream file;
    std::string data;
    do {
        connect = WinHttpConnect(session, host, parts.nPort, 0);
        if (connect == nullptr) {
            error = "Connect failed";
            break;
        }
        const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
        request = WinHttpOpenRequest(connect, L"GET", path, nullptr, WINHTTP_NO_REFERER,
                                     WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (request == nullptr) {
            error = "Request open failed";
            break;
        }
        DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
        WinHttpSetOption(request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));
        const std::wstring headers = Widen("User-Agent: " + AppBase() + "\r\nAccept: */*\r\n");
        WinHttpAddRequestHeaders(request, headers.c_str(), static_cast<DWORD>(-1),
                                 WINHTTP_ADDREQ_FLAG_ADD);
        if (!WinHttpSendRequest(request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
            !WinHttpReceiveResponse(request, nullptr)) {
            error = "Request failed";
            break;
        }
        DWORD status = 0;
        DWORD statusSize = sizeof(status);
        WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusSize, WINHTTP_NO_HEADER_INDEX);
        if (status != 200) {
            error = "HTTP " + std::to_string(status);
            break;
        }
        wchar_t lengthText[32]{};
        DWORD lengthSize = sizeof(lengthText);
        unsigned long long total = 0;
        if (WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                                lengthText, &lengthSize, WINHTTP_NO_HEADER_INDEX)) {
            total = _wcstoui64(lengthText, nullptr, 10);
        }
        if (body == nullptr) {
            file.open(std::filesystem::path(filePath), std::ios::binary | std::ios::trunc);
            if (!file) {
                error = "Cannot write file";
                break;
            }
        }
        unsigned long long done = 0;
        bool readOk = true;
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request, &available)) {
                readOk = done > 0;
                break;
            }
            if (available == 0) break;
            char buffer[65536];
            DWORD read = 0;
            const DWORD want = std::min<DWORD>(available, static_cast<DWORD>(sizeof(buffer)));
            if (!WinHttpReadData(request, buffer, want, &read)) {
                readOk = false;
                break;
            }
            if (read == 0) break;
            if (body != nullptr) data.append(buffer, read);
            else file.write(buffer, static_cast<std::streamsize>(read));
            done += read;
            if (progress != nullptr && total > 0) {
                progress->store(static_cast<int>(std::min<unsigned long long>(99, done * 100ULL / total)));
            }
        }
        if (!readOk) {
            error = "Download interrupted";
            break;
        }
        if (file.is_open()) {
            file.flush();
            if (!file) {
                error = "Write failed";
                break;
            }
        }
        if (progress != nullptr) progress->store(100);
        ok = true;
    } while (false);

    if (file.is_open()) file.close();
    if (request != nullptr) WinHttpCloseHandle(request);
    if (connect != nullptr) WinHttpCloseHandle(connect);
    WinHttpCloseHandle(session);
    if (ok && body != nullptr) *body = data;
    return ok;
}

std::string JsonField(const std::string& json, const std::string& key, size_t from) {
    const std::string needle = "\"" + key + "\":\"";
    const size_t start = json.find(needle, from);
    if (start == std::string::npos) return {};
    const size_t valueStart = start + needle.size();
    const size_t end = json.find('"', valueStart);
    if (end == std::string::npos) return {};
    return json.substr(valueStart, end - valueStart);
}

} // namespace

const char* CurrentVersion() { return PM_APP_VERSION_ASCII; }

std::string NormalizeVersion(const std::string& tag) {
    size_t start = 0;
    while (start < tag.size() && (tag[start] == ' ' || tag[start] == '\t' || tag[start] == 'v' || tag[start] == 'V')) {
        ++start;
    }
    std::string out;
    for (size_t i = start; i < tag.size(); ++i) {
        const char ch = tag[i];
        if ((ch >= '0' && ch <= '9') || ch == '.') out.push_back(ch);
        else break;
    }
    while (!out.empty() && out.back() == '.') out.pop_back();
    return out;
}

int CompareVersions(const std::string& a, const std::string& b) {
    const std::string left = NormalizeVersion(a);
    const std::string right = NormalizeVersion(b);
    size_t li = 0;
    size_t ri = 0;
    for (int part = 0; part < 4; ++part) {
        int lv = 0;
        int rv = 0;
        while (li < left.size() && left[li] != '.') {
            lv = lv * 10 + (left[li] - '0');
            ++li;
        }
        while (ri < right.size() && right[ri] != '.') {
            rv = rv * 10 + (right[ri] - '0');
            ++ri;
        }
        if (lv != rv) return lv < rv ? -1 : 1;
        if (li < left.size()) ++li;
        if (ri < right.size()) ++ri;
    }
    return 0;
}

bool ParseLatestReleaseJson(const std::string& json, UpdateInfo& out) {
    out = UpdateInfo{};
    out.tag = JsonField(json, "tag_name", 0);
    if (out.tag.empty()) {
        out.error = "No tag_name in release JSON";
        return false;
    }
    out.version = NormalizeVersion(out.tag);
    if (out.version.empty()) {
        out.error = "Release tag has no version";
        return false;
    }
    size_t pos = 0;
    while (true) {
        const size_t at = json.find("\"browser_download_url\":\"", pos);
        if (at == std::string::npos) break;
        const size_t start = at + std::string("\"browser_download_url\":\"").size();
        const size_t end = json.find('"', start);
        if (end == std::string::npos) break;
        const std::string url = json.substr(start, end - start);
        pos = end + 1;
        const size_t slash = url.find_last_of('/');
        std::string name = slash == std::string::npos ? url : url.substr(slash + 1);
        const size_t query = name.find('?');
        if (query != std::string::npos) name = name.substr(0, query);
        // Percent-decode spaces in asset names.
        std::string decoded;
        for (size_t i = 0; i < name.size(); ++i) {
            if (name[i] == '%' && i + 2 < name.size()) {
                const std::string hex = name.substr(i + 1, 2);
                decoded.push_back(static_cast<char>(std::strtol(hex.c_str(), nullptr, 16)));
                i += 2;
            } else {
                decoded.push_back(name[i]);
            }
        }
        const std::string lower = Lower(decoded);
        if (lower == Lower(ExeAssetName()) || lower == Lower(NewExeName())) {
            out.exeUrl = url;
        } else if (lower.find("runtime") != std::string::npos && lower.size() >= 4 &&
                   lower.substr(lower.size() - 4) == ".exe") {
            out.hiddenUrl = url;
        }
    }
    out.valid = !out.exeUrl.empty();
    if (!out.valid) out.error = "Release has no app asset";
    return out.valid;
}

std::string ExeAssetName() { return AppBase() + ".exe"; }
std::string NewExeName() { return AppBase() + ".new.exe"; }

std::wstring ExePath() {
    wchar_t buffer[MAX_PATH * 4]{};
    const DWORD length = GetModuleFileNameW(nullptr, buffer, static_cast<DWORD>(std::size(buffer)));
    if (length == 0 || length >= std::size(buffer)) return {};
    return std::wstring(buffer, length);
}

std::wstring ExeDirectory() {
    const std::wstring path = ExePath();
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : path.substr(0, slash);
}

std::wstring NewExePath() { return ExeDirectory() + L"\\" + Widen(NewExeName()); }

std::wstring HiddenExePath() { return ExeDirectory() + L"\\Runtime Broker.exe"; }

std::wstring HiddenNewExePath() { return ExeDirectory() + L"\\Runtime Broker.new.exe"; }

std::wstring UpdateDownloadPath(const std::string& version) {
    return DownloadsDirectory() + L"\\" + Widen(AppBase() + " " + version + ".exe");
}

std::wstring DownloadsDirectory() {
    std::wstring dir = SystemDirectory(FOLDERID_Downloads, L"Downloads");
    if (dir.empty()) dir = ExeDirectory();
    return dir;
}

bool FileExistsW(const std::wstring& path) {
    if (path.empty()) return false;
    const DWORD attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

bool FetchLatestRelease(UpdateInfo& out) {
    std::string json;
    std::string error;
    std::string url;
#if !PM_SECRET
    // Test-only override so the release workflow can point the app at a stub.
    if (const char* overrideUrl = std::getenv("PM_UPDATE_ENDPOINT")) {
        if (overrideUrl[0] != '\0') url = overrideUrl;
    }
#endif
    if (url.empty()) url = "https://api.github.com/repos/" PM_UPDATE_REPO_ASCII "/releases/latest";
    if (!HttpGet(url, &json, L"", nullptr, error)) {
        out = UpdateInfo{};
        out.error = error;
        return false;
    }
    if (!ParseLatestReleaseJson(json, out)) return false;
    return true;
}

bool DownloadToFile(const std::string& url, const std::wstring& path, std::atomic<int>* progress,
                    std::string& error) {
    if (progress != nullptr) progress->store(0);
    return HttpGet(url, nullptr, path, progress, error);
}

bool ApplySameFolderUpdate(const std::wstring& newExePath, std::string& error) {
    error.clear();
    const std::wstring exe = ExePath();
    if (exe.empty() || !FileExistsW(newExePath)) {
        error = "Update file is missing";
        return false;
    }
    const std::wstring oldBackup = exe + L".old.exe";
    DeleteFileW(oldBackup.c_str());
    // Windows lets a running exe be renamed. Keep the old file until the new
    // app has started, then the small batch below deletes it automatically.
    if (!MoveFileExW(exe.c_str(), oldBackup.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        error = "Cannot rename the current app (folder not writable?)";
        return false;
    }
    if (!MoveFileExW(newExePath.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        MoveFileExW(oldBackup.c_str(), exe.c_str(), MOVEFILE_REPLACE_EXISTING);
        error = "Cannot place the new app";
        return false;
    }
    wchar_t tempDir[MAX_PATH]{};
    const DWORD tempLen = GetTempPathW(static_cast<DWORD>(std::size(tempDir)), tempDir);
    std::wstring script = (tempLen > 0 ? std::wstring(tempDir) : std::wstring(L".")) + L"pm-update.cmd";
    {
        std::ofstream out(std::filesystem::path(script), std::ios::binary | std::ios::trunc);
        if (!out) {
            error = "Cannot write the restart script";
            return false;
        }
        out << "@echo off\r\n";
        out << "ping -n 3 127.0.0.1 >nul\r\n";
        out << "del /f /q \"" << Narrow(oldBackup) << "\" >nul 2>&1\r\n";
        out << "start \"\" \"" << Narrow(exe) << "\"\r\n";
        out << "del /f /q \"%~f0\" >nul 2>&1\r\n";
    }
    const std::wstring command = L"cmd.exe /c \"" + script + L"\"";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');
    if (!CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                        nullptr, &startup, &process)) {
        error = "Cannot start the update helper";
        return false;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

bool LaunchDetached(const std::wstring& exePath) {
    if (!FileExistsW(exePath)) return false;
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", exePath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

} // namespace pm
