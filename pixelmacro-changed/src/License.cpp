#include "License.h"

#include "AppIdentity.h"

#include <windows.h>

#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace pm {
namespace fs = std::filesystem;

namespace {

constexpr const char* kHashSalt = "PM2$k3y#2026!vault";
constexpr const char* kTagSalt = "PM2#integrity!7f3a";
constexpr const wchar_t* kRegSubKey = L"Software\\" PM_DATA_DIR L"\\License";
constexpr long long kRollbackToleranceSec = 60;

struct KeyEntry {
    const char* hash;
    int seconds; // negative means lifetime
};

#include "LicenseKeys.inc"

static_assert(sizeof(kKeys) / sizeof(kKeys[0]) == 270, "Expected 270 license keys");

std::string Fnv1aHex(const std::string& text) {
    unsigned long long h = 1469598103934665603ULL;
    for (const unsigned char c : text) {
        h ^= static_cast<unsigned long long>(c);
        h *= 1099511628211ULL;
    }
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%016llX", h);
    return buffer;
}

std::string IntegrityTag(const std::string& data) {
    return Fnv1aHex(std::string(kTagSalt) + "|" + data + "|" + kTagSalt);
}

std::string PlanFromSeconds(int seconds) {
    switch (seconds) {
    case 600: return "10 minutes";
    case 1800: return "30 minutes";
    case 3600: return "1 hour";
    case 36000: return "10 hours";
    case 86400: return "1 day";
    case 259200: return "3 days";
    case 604800: return "7 days";
    case 2592000: return "30 days";
    default: return seconds < 0 ? "Lifetime" : "Time";
    }
}

std::string WideToUtf8(const std::wstring& text) {
    if (text.empty()) return {};
    const int size = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (size <= 1) return {};
    std::string out(static_cast<size_t>(size - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), -1, out.data(), size, nullptr, nullptr);
    return out;
}

std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    if (size <= 1) return {};
    std::wstring out(static_cast<size_t>(size - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, out.data(), size);
    return out;
}

std::wstring LicenseFileDir() {
    wchar_t localAppData[MAX_PATH]{};
    const DWORD length =
        GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, static_cast<DWORD>(std::size(localAppData)));
    if (length > 0 && length < std::size(localAppData)) {
        return (fs::path(localAppData) / PM_DATA_DIR).wstring();
    }
    return L".";
}

std::wstring LicenseFilePath() { return (fs::path(LicenseFileDir()) / L"license.dat").wstring(); }

std::string MaskKey(const std::string& normalized) {
    if (normalized.size() < 4) return "****";
    return "****" + normalized.substr(normalized.size() - 4);
}

const KeyEntry* FindHash(const std::string& hash, int& seconds, std::string& plan) {
    if (hash.empty()) return nullptr;
    for (const KeyEntry& entry : kKeys) {
        if (hash == entry.hash) {
            seconds = entry.seconds;
            plan = PlanFromSeconds(entry.seconds);
            return &entry;
        }
    }
    return nullptr;
}

// Resolves the duration and plan name for a key hash, including the
// automation-only test key that is not part of the 270 sold keys.
bool ResolveHash(const std::string& hash, int& seconds, std::string& plan) {
    if (FindHash(hash, seconds, plan) != nullptr) return true;
    if (hash == kTestKey.hash) {
        seconds = kTestKey.seconds;
        plan = PlanFromSeconds(kTestKey.seconds);
        return true;
    }
    return false;
}

} // namespace

long long EffectiveNow(long long systemNow, long long lastSeen, long long maxSeen) {
    long long value = systemNow;
    if (lastSeen > value) value = lastSeen;
    if (maxSeen > value) value = maxSeen;
    return value;
}

long long RemainingSeconds(long long start, int durationSeconds, long long effectiveNow) {
    if (durationSeconds < 0) return -1;
    const long long left = start + static_cast<long long>(durationSeconds) - effectiveNow;
    return left > 0 ? left : 0;
}

std::string NormalizeKey(const std::string& raw) {
    std::string letters;
    letters.reserve(raw.size());
    for (const char ch : raw) {
        const unsigned char value = static_cast<unsigned char>(ch);
        if (!std::isalnum(value)) continue;
        letters.push_back(static_cast<char>(std::toupper(value)));
    }
    // Keys are 16 letters/digits: canonical form XXXX-XXXX-XXXX-XXXX.
    if (letters.size() == 16) {
        return letters.substr(0, 4) + "-" + letters.substr(4, 4) + "-" + letters.substr(8, 4) + "-" +
               letters.substr(12, 4);
    }
    return letters;
}

std::string ComputeKeyHash(const std::string& normalized) {
    unsigned long long h = 1469598103934665603ULL;
    const std::string input = std::string(kHashSalt) + "|" + normalized + "|" + kHashSalt;
    for (const unsigned char c : input) {
        h ^= static_cast<unsigned long long>(c);
        h *= 1099511628211ULL;
    }
    h ^= (h >> 33);
    h *= 0xFF51AFD7ED558CCDULL;
    h ^= (h >> 33);
    h *= 0xC4CEB9FE1A85EC53ULL;
    h ^= (h >> 33);
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), "%016llX", h);
    return buffer;
}

bool License::ValidateKey(const std::string& raw, int& seconds, std::string& plan) {
    const std::string normalized = NormalizeKey(raw);
    if (normalized.empty()) return false;
    const std::string hash = ComputeKeyHash(normalized);
    return ResolveHash(hash, seconds, plan);
}

size_t KeyTableCount() { return sizeof(kKeys) / sizeof(kKeys[0]); }
const char* KeyTableHashAt(size_t index) { return kKeys[index].hash; }
int KeyTableSecondsAt(size_t index) { return kKeys[index].seconds; }

License::Record License::Parse(const std::string& data, const std::string& tag) {
    Record record;
    if (data.empty() && tag.empty()) return record;
    record.present = true;
    if (data.empty() || tag.empty()) return record;
    if (IntegrityTag(data) != tag) return record;

    // Format: PM2|keyhash|start|lastSeen|maxSeen
    std::vector<std::string> parts;
    size_t start = 0;
    while (start <= data.size()) {
        const size_t bar = data.find('|', start);
        if (bar == std::string::npos) {
            parts.push_back(data.substr(start));
            break;
        }
        parts.push_back(data.substr(start, bar - start));
        start = bar + 1;
    }
    if (parts.size() != 5 || parts[0] != "PM2" || parts[1].size() != 16) return record;
    record.keyHash = parts[1];
    record.start = std::atoll(parts[2].c_str());
    record.lastSeen = std::atoll(parts[3].c_str());
    record.maxSeen = std::atoll(parts[4].c_str());
    if (record.start <= 0) return record;
    if (record.maxSeen < record.lastSeen) record.maxSeen = record.lastSeen;
    record.valid = true;
    return record;
}

void License::Load() {
    loaded_ = true;
    haveRecord_ = false;
    tampered_ = false;
    record_ = Record{};

    // Copy 1: %LOCALAPPDATA%\PixelMacro\license.dat ("data" line, "tag" line).
    Record fileRecord;
    {
        const std::wstring path = LicenseFilePath();
        std::ifstream file(path.c_str(), std::ios::binary);
        if (file) {
            std::string data;
            std::string tag;
            std::string line;
            while (std::getline(file, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind("data=", 0) == 0) data = line.substr(5);
                else if (line.rfind("tag=", 0) == 0) tag = line.substr(4);
            }
            fileRecord = Parse(data, tag);
        }
    }

    // Copy 2: registry HKCU\Software\PixelMacro\License.
    Record regRecord;
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_READ, &key) == ERROR_SUCCESS) {
            auto readValue = [&key](const wchar_t* name) -> std::string {
                wchar_t buffer[1024]{};
                DWORD type = 0;
                DWORD size = sizeof(buffer) - sizeof(wchar_t);
                if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size) !=
                    ERROR_SUCCESS || type != REG_SZ) {
                    return {};
                }
                buffer[size / sizeof(wchar_t)] = L'\0';
                return WideToUtf8(buffer);
            };
            const std::string data = readValue(L"Data");
            const std::string tag = readValue(L"Tag");
            RegCloseKey(key);
            regRecord = Parse(data, tag);
        }
    }

    const bool anyPresent = fileRecord.present || regRecord.present;
    const bool anyInvalid =
        (fileRecord.present && !fileRecord.valid) || (regRecord.present && !regRecord.valid);
    Record chosen;
    if (fileRecord.valid && regRecord.valid) {
        chosen = fileRecord.maxSeen >= regRecord.maxSeen ? fileRecord : regRecord;
    } else if (fileRecord.valid) {
        chosen = fileRecord;
    } else if (regRecord.valid) {
        chosen = regRecord;
    }

    if (chosen.valid) {
        int seconds = 0;
        std::string plan;
        if (!ResolveHash(chosen.keyHash, seconds, plan)) {
            // Unknown key hash: treat as invalid/tampered data.
            tampered_ = true;
            return;
        }
        record_ = chosen;
        haveRecord_ = true;
        // Re-save both copies so a missing copy is restored and time is current.
        lastPersist_ = 0;
        Heartbeat();
        lastPersist_ = static_cast<long long>(std::time(nullptr));
        return;
    }

    // Both copies invalid (tampered) is different from "never activated".
    tampered_ = anyPresent && anyInvalid;
}

void License::Store(const Record& record) const {
    const std::string data = "PM2|" + record.keyHash + "|" + std::to_string(record.start) + "|" +
                             std::to_string(record.lastSeen) + "|" + std::to_string(record.maxSeen);
    const std::string tag = IntegrityTag(data);

    // File copy.
    const std::wstring dir = LicenseFileDir();
    if (dir != L".") CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = LicenseFilePath();
    const std::wstring temp = path + L".tmp";
    {
        std::ofstream file(temp.c_str(), std::ios::binary | std::ios::trunc);
        if (file) {
            file << "data=" << data << "\n";
            file << "tag=" << tag << "\n";
        }
    }
    MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);

    // Registry copy.
    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key,
                        nullptr) == ERROR_SUCCESS) {
        const std::wstring wideData = Utf8ToWide(data);
        const std::wstring wideTag = Utf8ToWide(tag);
        RegSetValueExW(key, L"Data", 0, REG_SZ, reinterpret_cast<const BYTE*>(wideData.c_str()),
                       static_cast<DWORD>((wideData.size() + 1) * sizeof(wchar_t)));
        RegSetValueExW(key, L"Tag", 0, REG_SZ, reinterpret_cast<const BYTE*>(wideTag.c_str()),
                       static_cast<DWORD>((wideTag.size() + 1) * sizeof(wchar_t)));
        RegCloseKey(key);
    }
}

bool License::Activate(const std::string& raw, std::string& errorCode) {
    errorCode.clear();
    const std::string normalized = NormalizeKey(raw);
    if (normalized.empty()) {
        errorCode = "empty";
        return false;
    }
    int seconds = 0;
    std::string plan;
    if (!ValidateKey(raw, seconds, plan)) {
        errorCode = "invalid";
        return false;
    }

    const long long now = static_cast<long long>(std::time(nullptr));
    Record record;
    record.present = true;
    record.valid = true;
    record.keyHash = ComputeKeyHash(normalized);
    record.start = now;
    record.lastSeen = now;
    record.maxSeen = now;
    record_ = record;
    haveRecord_ = true;
    tampered_ = false;
    loaded_ = true;
    lastPersist_ = now;
    Store(record_);
    return true;
}

LicenseStatus License::Status() const {
    LicenseStatus status;
    if (tampered_) {
        status.state = LicenseState::Tampered;
        return status;
    }
    if (!haveRecord_ || !record_.valid) return status;

    int seconds = 0;
    std::string plan;
    if (!ResolveHash(record_.keyHash, seconds, plan)) {
        status.state = LicenseState::Tampered;
        return status;
    }

    const long long systemNow = static_cast<long long>(std::time(nullptr));
    const long long effective = EffectiveNow(systemNow, record_.lastSeen, record_.maxSeen);
    status.key = MaskKey(record_.keyHash);
    status.plan = plan;
    status.effectiveNow = effective;
    status.rollbackDetected = (systemNow + kRollbackToleranceSec < record_.maxSeen);

    if (seconds < 0) {
        status.state = LicenseState::Active;
        status.lifetime = true;
        status.secondsLeft = -1.0;
        return status;
    }

    const long long left = RemainingSeconds(record_.start, seconds, effective);
    if (left <= 0) {
        status.state = LicenseState::Expired;
        status.secondsLeft = 0.0;
        return status;
    }
    status.state = LicenseState::Active;
    status.secondsLeft = static_cast<double>(left);
    return status;
}

bool License::Unlocked() const { return Status().state == LicenseState::Active; }

void License::Heartbeat() {
    if (!haveRecord_ || !record_.valid) return;
    const long long now = static_cast<long long>(std::time(nullptr));
    if (loaded_ && now - lastPersist_ < 5) return;
    lastPersist_ = now;
    if (now > record_.lastSeen) record_.lastSeen = now;
    if (now > record_.maxSeen) record_.maxSeen = now;
    Store(record_);
}

void License::Shutdown() {
    if (!haveRecord_ || !record_.valid) return;
    const long long now = static_cast<long long>(std::time(nullptr));
    if (now > record_.lastSeen) record_.lastSeen = now;
    if (now > record_.maxSeen) record_.maxSeen = now;
    Store(record_);
}

} // namespace pm
