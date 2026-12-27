#pragma once

#include "Types.h"
#include <string>

namespace pm {

// Persists the user settings in the proper per-user Windows place:
// %APPDATA%\AuroraPrefire\settings.ini. Nothing is ever written next to the exe
// (which lives in Program Files for an installed app). If %APPDATA% is not
// available it falls back to %LOCALAPPDATA%\AuroraPrefire\settings.ini.
// An old settings.ini next to the exe is copied over ONCE, on first start,
// when no settings file exists in %APPDATA% yet.
class ConfigManager {
public:
    ConfigManager();

    bool Load(AppConfig& cfg) const;
    bool Save(const AppConfig& cfg, std::string& error) const;

    const std::wstring& Path() const { return path_; }
    std::string PathUtf8() const;

    // Use a specific settings file instead of the default path.
    // Used by --config and by the config tests.
    void SetPath(const std::wstring& path);
    void SetPathForTests(const std::wstring& path);

    // Copies the old exe-folder file to the new path only when the new file
    // does not exist yet. Returns true when a copy was made.
    static bool MigrateLegacyFile(const std::wstring& legacyPath, const std::wstring& newPath);

    // Settings path for an exe folder: the app's own folder (portable run) when
    // the folder is writable user space, otherwise %APPDATA%\AuroraPrefire.
    static std::wstring ResolvePathForExeDirForTests(const std::wstring& exeDir);

private:
    void ResolvePath();
    std::wstring dir_;
    std::wstring path_;
    bool allowLegacyMigration_ = true;
};

} // namespace pm
