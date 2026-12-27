#pragma once

#include <atomic>
#include <string>

namespace pm {

struct UpdateInfo {
    bool valid = false;
    std::string tag;       // e.g. "v1.7.4"
    std::string version;   // e.g. "1.7.4"
    std::string exeUrl;    // AuroraPrefire.exe asset
    std::string hiddenUrl; // Runtime Broker.exe asset
    std::string error;
};

// Pure helpers (also used by the self test).
std::string NormalizeVersion(const std::string& tag);
int CompareVersions(const std::string& a, const std::string& b);
bool ParseLatestReleaseJson(const std::string& json, UpdateInfo& out);
// Picks the newest non-draft, non-prerelease release from a releases list.
bool ParseReleaseListJson(const std::string& json, UpdateInfo& out);

// Paths.
std::string ExeAssetName(); // release asset of the normal app (built at runtime)
std::string NewExeName();
std::wstring ExeDirectory();
std::wstring ExePath();
std::wstring DownloadsDirectory();
bool FileExistsW(const std::wstring& path);
const char* CurrentVersion();

// GitHub releases of the Prefire repository.
bool FetchLatestRelease(UpdateInfo& out);
bool DownloadToFile(const std::string& url, const std::wstring& path, std::atomic<int>* progress,
                    std::string& error);

// Starts an elevated helper copy of this app that replaces the exe (also in
// Program Files), restarts the app and keeps settings and licence. Only the
// helper gets admin rights (UAC); the app itself runs as a normal user.
bool ApplyUpdateElevated(const std::wstring& newExePath, std::string& error);
// Body of the helper (started with --apply-update). 0 = success.
int RunApplyUpdateHelper(const std::wstring& newExe, const std::wstring& targetExe, unsigned long waitPid);
bool LaunchDetached(const std::wstring& exePath);
// Starts the app again with the normal user's rights (through Explorer), so
// the restarted app never keeps the helper's admin rights.
bool LaunchDetachedAsUser(const std::wstring& exePath);

// Update files next to this app, the hidden build and the Downloads folder.
std::wstring NewExePath();
std::wstring HiddenExePath();
std::wstring HiddenNewExePath();
std::wstring UpdateDownloadPath(const std::string& version);

} // namespace pm
