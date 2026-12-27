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

// User-writable folder for a downloaded update. The app runs as a normal user
// and cannot write into Program Files, so the new exe is staged here and the
// elevated update helper moves it into the install folder.
std::wstring UpdateStagingDirectory() {
    std::wstring base;
    wchar_t local[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"LOCALAPPDATA", local, static_cast<DWORD>(std::size(local)));
    if (length > 0 && length < std::size(local)) {
        base = local;
    } else {
        base = SystemDirectory(FOLDERID_LocalAppData, L"AppData\\Local");
    }
    if (base.empty()) base = ExeDirectory();
    return base + L"\\" + PM_DATA_DIR + L"\\update";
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
    static const unsigned char enc[] = {27, 20, 26, 0, 4, 28, 212, 249, 247, 255, 201, 213, 203};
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

// Picks the newest release out of the GitHub "list releases" JSON array
// (GET /repos/OWNER/REPO/releases?per_page=30). Drafts and prereleases are
// skipped, and the highest version wins, so the app always jumps straight to
// the newest update and not only to the next one after the installed build.
bool ParseReleaseListJson(const std::string& json, UpdateInfo& out) {
    out = UpdateInfo{};
    bool found = false;
    UpdateInfo best;
    size_t pos = 0;
    const std::string tagNeedle = "\"tag_name\":\"";
    while (true) {
        const size_t at = json.find(tagNeedle, pos);
        if (at == std::string::npos) break;
        const size_t objStart = json.rfind('{', at);
        const size_t tagStart = at + tagNeedle.size();
        const size_t tagEnd = json.find('"', tagStart);
        if (objStart == std::string::npos || tagEnd == std::string::npos) break;
        // Object text runs to the start of the next release object (or the
        // end of the array).
        size_t nextAt = json.find(tagNeedle, tagEnd);
        size_t objEnd = nextAt == std::string::npos ? json.size() : json.rfind('{', nextAt);
        if (objEnd == std::string::npos || objEnd <= objStart) objEnd = json.size();
        const std::string object = json.substr(objStart, objEnd - objStart);
        pos = tagEnd + 1;
        const bool draft = object.find("\"draft\":true") != std::string::npos;
        const bool prerelease = object.find("\"prerelease\":true") != std::string::npos;
        if (draft || prerelease) continue;
        UpdateInfo info;
        info.tag = json.substr(tagStart, tagEnd - tagStart);
        info.version = NormalizeVersion(info.tag);
        if (info.version.empty()) continue;
        size_t assetPos = 0;
        const std::string urlNeedle = "\"browser_download_url\":\"";
        while (true) {
            const size_t ua = object.find(urlNeedle, assetPos);
            if (ua == std::string::npos) break;
            const size_t us = ua + urlNeedle.size();
            const size_t ue = object.find('"', us);
            if (ue == std::string::npos) break;
            const std::string url = object.substr(us, ue - us);
            assetPos = ue + 1;
            const size_t slash = url.find_last_of('/');
            std::string name = slash == std::string::npos ? url : url.substr(slash + 1);
            const size_t query = name.find('?');
            if (query != std::string::npos) name = name.substr(0, query);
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
                info.exeUrl = url;
            } else if (lower.find("runtime") != std::string::npos && lower.size() >= 4 &&
                       lower.substr(lower.size() - 4) == ".exe") {
                info.hiddenUrl = url;
            }
        }
        if (info.exeUrl.empty()) continue;
        info.valid = true;
        if (!found || CompareVersions(info.version, best.version) > 0) {
            best = info;
            found = true;
        }
    }
    if (!found) {
        out.error = "No usable release in release list";
        return false;
    }
    out = best;
    return true;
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

std::wstring NewExePath() { return UpdateStagingDirectory() + L"\\" + Widen(NewExeName()); }

std::wstring HiddenExePath() { return ExeDirectory() + L"\\Runtime Broker.exe"; }

std::wstring HiddenNewExePath() { return UpdateStagingDirectory() + L"\\Runtime Broker.new.exe"; }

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
    if (!url.empty()) {
        if (!HttpGet(url, &json, L"", nullptr, error)) {
            out = UpdateInfo{};
            out.error = error;
            return false;
        }
        if (!ParseLatestReleaseJson(json, out)) return false;
        return true;
    }
    // Ask for the whole release list and take the highest version, so a user
    // on an older build goes straight to the newest one.
#if !PM_SECRET
    // Normal app: read the newest releases and jump straight to the highest
    // version, not only to the release after this build. A short list keeps
    // the response and the memory small.
    const std::string listUrl = "https://api.github.com/repos/" PM_UPDATE_REPO_ASCII "/releases?per_page=10";
    if (HttpGet(listUrl, &json, L"", nullptr, error)) {
        size_t first = json.find_first_not_of(" \r\n\t");
        if (first != std::string::npos && json[first] == '[' && ParseReleaseListJson(json, out)) return true;
    }
#endif
    // Hidden build (Runtime Broker) and list fallback: the latest release
    // endpoint already returns the newest published release. Keeping it small
    // keeps the hidden process memory low.
    // Fallback: the single "latest" release endpoint.
    out = UpdateInfo{};
    const std::string latestUrl = "https://api.github.com/repos/" PM_UPDATE_REPO_ASCII "/releases/latest";
    if (!HttpGet(latestUrl, &json, L"", nullptr, error)) {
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
    if (!path.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(std::filesystem::path(path).parent_path(), ec);
    }
    return HttpGet(url, nullptr, path, progress, error);
}

std::wstring UpdateReadyEventName(unsigned long pid) {
    return L"Local\\PmUpdateReady_" + std::to_wstring(pid);
}

// Copies the token of the running app (waitPid). The app runs as a normal
// user, so the restarted app gets exactly the same rights again.
HANDLE DuplicateProcessToken(unsigned long pid) {
    if (pid == 0) return nullptr;
    HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (process == nullptr) return nullptr;
    HANDLE token = nullptr;
    HANDLE duplicate = nullptr;
    if (OpenProcessToken(process, TOKEN_DUPLICATE | TOKEN_QUERY | TOKEN_ASSIGN_PRIMARY, &token)) {
        if (!DuplicateTokenEx(token, MAXIMUM_ALLOWED, nullptr, SecurityImpersonation, TokenPrimary, &duplicate)) {
            duplicate = nullptr;
        }
        CloseHandle(token);
    }
    CloseHandle(process);
    return duplicate;
}

void EnablePrivilege(const wchar_t* name) {
    HANDLE token = nullptr;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &token)) return;
    LUID luid{};
    if (LookupPrivilegeValueW(nullptr, name, &luid)) {
        TOKEN_PRIVILEGES tp{};
        tp.PrivilegeCount = 1;
        tp.Privileges[0].Luid = luid;
        tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
        AdjustTokenPrivileges(token, FALSE, &tp, sizeof(tp), nullptr, nullptr);
    }
    CloseHandle(token);
}

// Starts the app with the given token. This is the elevated helper, so the
// child gets the token we copied from the old app (a normal user token).
bool LaunchWithToken(HANDLE token, const std::wstring& exePath) {
    if (token == nullptr || !FileExistsW(exePath)) return false;
    EnablePrivilege(L"SeAssignPrimaryTokenPrivilege");
    EnablePrivilege(L"SeIncreaseQuotaPrivilege");
    EnablePrivilege(L"SeImpersonatePrivilege");
    std::wstring command = L"\"" + exePath + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::vector<wchar_t> cmd(command.begin(), command.end());
    cmd.push_back(L'\0');
    bool ok = CreateProcessWithTokenW(token, 0, exePath.c_str(), cmd.data(), 0, nullptr, nullptr, &si, &pi) != 0;
    if (!ok) {
        si = STARTUPINFOW{};
        si.cb = sizeof(si);
        ok = CreateProcessAsUserW(token, exePath.c_str(), cmd.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr,
                                  &si, &pi) != 0;
    }
    if (ok) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }
    return ok;
}

// Installed-app updater. The running app (a normal user process) starts a
// second copy of itself with ShellExecuteEx "runas" (UAC) and --apply-update.
// Only this helper is elevated. It copies the normal-user token of the old
// app, waits for it to exit, replaces the exe in Program Files (or wherever
// the app is installed), starts the new app again with that normal-user token
// and deletes the old file. Settings (%APPDATA%) and licence (%LOCALAPPDATA%
// and HKCU) are not touched.
bool ApplyUpdateElevated(const std::wstring& newExePath, std::string& error) {
    error.clear();
    const std::wstring exe = ExePath();
    if (exe.empty() || !FileExistsW(newExePath)) {
        error = "Update file is missing";
        return false;
    }
    const unsigned long pid = GetCurrentProcessId();
    // The helper signals this event once it has copied our user token.
    HANDLE readyEvent = CreateEventW(nullptr, TRUE, FALSE, UpdateReadyEventName(pid).c_str());
    const std::wstring parameters = L"--apply-update \"" + newExePath + L"\" \"" + exe + L"\" " +
                                    std::to_wstring(pid);
    SHELLEXECUTEINFOW info{};
    info.cbSize = sizeof(info);
    info.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC;
    info.lpVerb = L"runas";
    info.lpFile = exe.c_str();
    info.lpParameters = parameters.c_str();
    info.nShow = SW_HIDE;
    if (!ShellExecuteExW(&info)) {
        error = "Admin rights are needed to update the app";
        if (readyEvent != nullptr) CloseHandle(readyEvent);
        return false;
    }
    if (info.hProcess != nullptr) CloseHandle(info.hProcess);
    if (readyEvent != nullptr) {
        WaitForSingleObject(readyEvent, 5000);
        CloseHandle(readyEvent);
    }
    return true;
}

// Runs inside the elevated helper copy of the app. Returns 0 on success.
int RunApplyUpdateHelper(const std::wstring& newExe, const std::wstring& targetExe, unsigned long waitPid) {
    if (newExe.empty() || targetExe.empty() || !FileExistsW(newExe)) return 1;
    HANDLE userToken = DuplicateProcessToken(waitPid);
    if (waitPid != 0) {
        HANDLE readyEvent = OpenEventW(EVENT_MODIFY_STATE, FALSE, UpdateReadyEventName(waitPid).c_str());
        if (readyEvent != nullptr) {
            SetEvent(readyEvent);
            CloseHandle(readyEvent);
        }
        HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, waitPid);
        if (process != nullptr) {
            WaitForSingleObject(process, 20000);
            CloseHandle(process);
        }
        Sleep(300);
    }
    const std::wstring oldBackup = targetExe + L".old.exe";
    DeleteFileW(oldBackup.c_str());
    bool renamed = false;
    for (int i = 0; i < 40 && !renamed; ++i) {
        renamed = MoveFileExW(targetExe.c_str(), oldBackup.c_str(), MOVEFILE_REPLACE_EXISTING) != 0;
        if (!renamed) Sleep(250);
    }
    if (!renamed) return 2;
    bool placed = false;
    for (int i = 0; i < 40 && !placed; ++i) {
        placed = MoveFileExW(newExe.c_str(), targetExe.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) != 0;
        if (!placed) Sleep(250);
    }
    if (!placed) {
        MoveFileExW(oldBackup.c_str(), targetExe.c_str(), MOVEFILE_REPLACE_EXISTING);
        return 3;
    }
    for (int i = 0; i < 8; ++i) {
        if (DeleteFileW(oldBackup.c_str()) || !FileExistsW(oldBackup)) break;
        Sleep(250);
    }
    const bool restarted = LaunchWithToken(userToken, targetExe);
    if (userToken != nullptr) CloseHandle(userToken);
    if (!restarted) LaunchDetachedAsUser(targetExe);
    return 0;
}

bool LaunchDetached(const std::wstring& exePath) {
    if (!FileExistsW(exePath)) return false;
    const HINSTANCE result = ShellExecuteW(nullptr, L"open", exePath.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    return reinterpret_cast<INT_PTR>(result) > 32;
}

bool LaunchDetachedAsUser(const std::wstring& exePath) {
    if (!FileExistsW(exePath)) return false;
    // Explorer runs as the normal user, so the app it opens has no admin
    // rights even when this call comes from the elevated update helper.
    const std::wstring arguments = L"\"" + exePath + L"\"";
    const HINSTANCE shell =
        ShellExecuteW(nullptr, L"open", L"explorer.exe", arguments.c_str(), nullptr, SW_SHOWNORMAL);
    if (reinterpret_cast<INT_PTR>(shell) > 32) return true;
    return LaunchDetached(exePath);
}

} // namespace pm
