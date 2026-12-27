#pragma once

#include <string>

namespace pm {

// Headless self test (AuroraPrefire.exe --selftest <file>). Writes PASS/FAIL
// lines to <file> and returns the number of failures (0 = all passed).
int RunSelfTest(const std::wstring& outputPath);

// Settings round-trip test (AuroraPrefire.exe --autotest <dir> <file>). Saves each
// change to a real INI file, loads it back in a fresh ConfigManager (same as
// after a restart) and prints one PASS/FAIL line per test.
int RunConfigTest(const std::wstring& directory, const std::wstring& outputPath);

// Synthetic speed benchmark (AuroraPrefire.exe --bench <file>): measures the scan
// frame time, the scan loop interval and the time from lost colour to action.
int RunBenchmark(const std::wstring& outputPath);

// Installed-app settings proof (AuroraPrefire.exe --settingstest <file> <tol>):
// saves through the default %APPDATA%\AuroraPrefire store and reads it back.
int RunSettingsStoreTest(const std::wstring& outputPath, int tolerance);

// Process rights report (AuroraPrefire.exe --tokeninfo <file>): says if this
// process is elevated, if it is in the Administrators group and if it can
// write into Program Files. Used to prove the app runs as a normal user.
std::string ProcessTokenReport();

} // namespace pm
