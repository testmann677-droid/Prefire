#include "License.h"

#include "AppIdentity.h"

#include <windows.h>

#include <array>
#include <cctype>
#include <cstdint>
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

constexpr const char* kHashSalt = "PM3$vault#k3y!2026!x9Q7";
constexpr const char* kTagSalt = "PM3#integrity!7f3a";
constexpr const char* kTableSalt = "PM3#table!integrity!9c2e";
// HMAC-SHA256 of every table entry (hash + ":" + seconds + "\n"), sealed at
// build time. Any change to the compiled table makes this check fail.
constexpr const char* kTableDigest = "F91E3EBF6057A3B3155F4537C09810C6612033FAD1838F7ABC01A40DA937D05E";
constexpr const wchar_t* kRegSubKey = L"Software\\" PM_DATA_DIR L"\\License";
constexpr long long kRollbackToleranceSec = 60;

struct KeyEntry {
    const char* hash;
    int seconds; // negative means lifetime
};

#include "LicenseKeys.inc"

static_assert(sizeof(kKeys) / sizeof(kKeys[0]) == 900, "Expected 900 license keys");

// Compact SHA-256 (FIPS 180-4) and HMAC-SHA256 used for the keyed key hashes
// and the sealed table digest. No external crypto library is linked.
inline uint32_t Rotr(uint32_t x, uint32_t n) { return (x >> n) | (x << (32u - n)); }

std::array<uint8_t, 32> Sha256(const std::string& data) {
    static const uint32_t k[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };
    uint32_t h[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                     0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};
    std::vector<uint8_t> msg(data.begin(), data.end());
    const uint64_t bitLen = static_cast<uint64_t>(data.size()) * 8u;
    msg.push_back(0x80u);
    while (msg.size() % 64u != 56u) msg.push_back(0u);
    for (int i = 7; i >= 0; --i) msg.push_back(static_cast<uint8_t>((bitLen >> (i * 8)) & 0xFFu));
    for (size_t off = 0; off < msg.size(); off += 64u) {
        uint32_t w[64]{};
        for (int i = 0; i < 16; ++i) {
            w[i] = (static_cast<uint32_t>(msg[off + i * 4]) << 24) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 1]) << 16) |
                   (static_cast<uint32_t>(msg[off + i * 4 + 2]) << 8) |
                   static_cast<uint32_t>(msg[off + i * 4 + 3]);
        }
        for (int i = 16; i < 64; ++i) {
            const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
            const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
            w[i] = w[i - 16] + s0 + w[i - 7] + s1;
        }
        uint32_t a = h[0], b = h[1], c = h[2], d = h[3], e = h[4], f = h[5], g = h[6], hh = h[7];
        for (int i = 0; i < 64; ++i) {
            const uint32_t S1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
            const uint32_t ch = (e & f) ^ (~e & g);
            const uint32_t t1 = hh + S1 + ch + k[i] + w[i];
            const uint32_t S0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
            const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
            const uint32_t t2 = S0 + maj;
            hh = g; g = f; f = e; e = d + t1; d = c; c = b; b = a; a = t1 + t2;
        }
        h[0] += a; h[1] += b; h[2] += c; h[3] += d; h[4] += e; h[5] += f; h[6] += g; h[7] += hh;
    }
    std::array<uint8_t, 32> out{};
    for (int i = 0; i < 8; ++i) {
        out[i * 4] = static_cast<uint8_t>((h[i] >> 24) & 0xFFu);
        out[i * 4 + 1] = static_cast<uint8_t>((h[i] >> 16) & 0xFFu);
        out[i * 4 + 2] = static_cast<uint8_t>((h[i] >> 8) & 0xFFu);
        out[i * 4 + 3] = static_cast<uint8_t>(h[i] & 0xFFu);
    }
    return out;
}

std::array<uint8_t, 32> HmacSha256(const std::string& key, const std::string& message) {
    std::string block = key.size() > 64u ? std::string() : key;
    if (key.size() > 64u) {
        const std::array<uint8_t, 32> kh = Sha256(key);
        block.assign(kh.begin(), kh.end());
    }
    block.resize(64u, '\0');
    std::string inner(64u, '\0'), outer(64u, '\0');
    for (size_t i = 0; i < 64u; ++i) {
        const uint8_t kb = static_cast<uint8_t>(block[i]);
        inner[i] = static_cast<char>(kb ^ 0x36u);
        outer[i] = static_cast<char>(kb ^ 0x5Cu);
    }
    const std::array<uint8_t, 32> ih = Sha256(inner + message);
    return Sha256(outer + std::string(ih.begin(), ih.end()));
}

std::string HexUpper(const uint8_t* bytes, size_t count) {
    static const char* digits = "0123456789ABCDEF";
    std::string out;
    out.reserve(count * 2u);
    for (size_t i = 0; i < count; ++i) {
        out.push_back(digits[bytes[i] >> 4]);
        out.push_back(digits[bytes[i] & 0x0Fu]);
    }
    return out;
}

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
    // A changed key table is treated as no match at all.
    if (!LicenseTableIntact()) return nullptr;
    for (const KeyEntry& entry : kKeys) {
        if (hash == entry.hash) {
            seconds = entry.seconds;
            plan = PlanFromSeconds(entry.seconds);
            return &entry;
        }
    }
    return nullptr;
}

bool ResolveHash(const std::string& hash, int& seconds, std::string& plan) {
    return FindHash(hash, seconds, plan) != nullptr;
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
    // Keys are 20 letters/digits: canonical form XXXX-XXXX-XXXX-XXXX-XXXX.
    if (letters.size() == 20) {
        return letters.substr(0, 4) + "-" + letters.substr(4, 4) + "-" + letters.substr(8, 4) + "-" +
               letters.substr(12, 4) + "-" + letters.substr(16, 4);
    }
    return letters;
}

std::string ComputeKeyHash(const std::string& normalized) {
    // 128-bit keyed HMAC-SHA256 of the canonical key, 32 uppercase hex chars.
    const std::array<uint8_t, 32> mac = HmacSha256(kHashSalt, "PM3|" + normalized);
    return HexUpper(mac.data(), 16);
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

bool LicenseTableIntact() {
    std::string serialized;
    serialized.reserve(sizeof(kKeys) / sizeof(kKeys[0]) * 44u);
    for (const KeyEntry& entry : kKeys) {
        serialized += entry.hash;
        serialized += ':';
        serialized += std::to_string(entry.seconds);
        serialized += '\n';
    }
    const std::array<uint8_t, 32> mac = HmacSha256(kTableSalt, serialized);
    return HexUpper(mac.data(), 32) == kTableDigest;
}

bool ValidateStoredHash(const std::string& hash, int& seconds, std::string& plan) {
    return ResolveHash(hash, seconds, plan);
}

License::Record License::Parse(const std::string& data, const std::string& tag) {
    Record record;
    if (data.empty() && tag.empty()) return record;
    // An old v2 licence record is not an error: it is simply ignored, so the
    // gate asks for a new key instead of calling an upgrade "tampered".
    if (data.rfind("PM2|", 0) == 0) return record;
    record.present = true;
    if (data.empty() || tag.empty()) return record;
    if (IntegrityTag(data) != tag) return record;

    // Format: PM3|keyhash(32 hex)|start|lastSeen|maxSeen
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
    if (parts.size() != 5 || parts[0] != "PM3" || parts[1].size() != 32) return record;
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
    const std::string data = "PM3|" + record.keyHash + "|" + std::to_string(record.start) + "|" +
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
