#pragma once

#include <atomic>
#include <string>

namespace pm {

struct UpdateInfo {
    bool valid = false;
    std::string tag;       // e.g. "v1.7.4"
    std::string version;   // e.g. "1.7.4"
    std::string exeUrl;    // PixelMacro.exe asset
    std::string hiddenUrl; // Runtime Broker.exe asset
    std::string error;
};

// Pure helpers (also used by the self test).
std::string NormalizeVersion(const std::string& tag);
int CompareVersions(const std::string& a, const std::string& b);
bool ParseLatestReleaseJson(const std::string& json, UpdateInfo& out);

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

// Swaps PixelMacro.new.exe in place, starts the new app and deletes the old exe.
bool ApplySameFolderUpdate(const std::wstring& newExePath, std::string& error);
bool LaunchDetached(const std::wstring& exePath);

// Update files next to this app, the hidden build and the Downloads folder.
std::wstring NewExePath();
std::wstring HiddenExePath();
std::wstring HiddenNewExePath();
std::wstring UpdateDownloadPath(const std::string& version);

} // namespace pm
