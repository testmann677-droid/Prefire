#pragma once

#include "Types.h"
#include <string>

namespace pm {

// Persists the user settings in an INI file next to the executable. If that
// directory is not writable the manager falls back to
// %LOCALAPPDATA%\PixelMacro\settings.ini.
class ConfigManager {
public:
    ConfigManager();

    bool Load(AppConfig& cfg) const;
    bool Save(const AppConfig& cfg, std::string& error) const;

    const std::wstring& Path() const { return path_; }
    std::string PathUtf8() const;

    // Use a specific settings file instead of the default exe-folder path.
    // Used by the relaunched Invis copy (--config) and by the config tests.
    void SetPath(const std::wstring& path);
    void SetPathForTests(const std::wstring& path);

private:
    void ResolvePath();
    std::wstring dir_;
    std::wstring path_;
};

} // namespace pm
