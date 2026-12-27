#include "License.h"

#include "AppIdentity.h"
#include "Ed25519.h"

#include <windows.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cstring>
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

// Ed25519 public key (raw 32 bytes). The matching private key is kept off the
// repository; it never ships with the app or its source.
constexpr std::uint8_t kPublicKey[32] = {
    0x10, 0x54, 0xbb, 0xc9, 0x81, 0xf2, 0x96, 0x8c, 0x59, 0xbb, 0x02, 0x1e, 0x64, 0x46, 0xda, 0x15,
    0xb4, 0x3c, 0xf8, 0x57, 0x77, 0x5d, 0x01, 0x63, 0xdd, 0x90, 0xd0, 0x86, 0x5b, 0x80, 0xea, 0x9d};

// --- Integrity of the embedded verifier ------------------------------------
// The app never trusts a patched or swapped public key. On every key check it
// first proves that the verifier and the embedded key are the original ones:
//  * SHA-512 of the embedded public key must match the pinned 128-bit digest;
//  * the published test key signature must verify with that key (this fails if
//    the public key was swapped for the attacker's key);
//  * the same signature with one flipped byte and the payload with one flipped
//    byte must both be rejected (this fails if Verify() was patched to always
//    return true or if the signature check was removed).
// A local binary can still be patched at a lower level; this check makes a
// single key swap or a single "return true" edit fail closed instead.
constexpr std::uint8_t kPublicKeyDigest[16] = {0x79, 0x6a, 0x0b, 0x15, 0xd1, 0x0f, 0xb8, 0x99, 0x50, 0xca, 0x50, 0x90, 0x1c, 0x11, 0x32, 0xad};
constexpr std::uint8_t kKnownPayload[4] = {0x1e, 0x00, 0xdc, 0xb4};
constexpr std::uint8_t kKnownSignature[64] = {0xb3, 0x04, 0x46, 0xc3, 0x51, 0x43, 0x9c, 0xf8, 0xb5, 0x32, 0x33, 0xcd, 0xc7, 0xf0, 0x88, 0x2d, 0x0e, 0x94, 0x3e, 0x2a, 0xa2, 0xd4, 0xd9, 0x5f, 0xd2, 0x59, 0x7f, 0x23, 0x4f, 0x2b, 0x36, 0x5a, 0xd1, 0x1b, 0x0a, 0xdd, 0xc1, 0xdd, 0xb2, 0x54, 0x40, 0x59, 0x9c, 0xc2, 0x46, 0x28, 0x55, 0xf2, 0xf8, 0xba, 0x74, 0xe9, 0xdd, 0x9a, 0x71, 0xf8, 0x2a, 0x8f, 0x4d, 0xdb, 0x4d, 0x5a, 0xe7, 0x0c};

bool VerifierSelfCheckRaw() {
    std::uint8_t h[64];
    ed::Sha512(kPublicKey, 32, h);
    if (std::memcmp(h, kPublicKeyDigest, 16) != 0) return false;
    if (!ed::Verify(kKnownPayload, 4, kKnownSignature, kPublicKey)) return false;
    std::uint8_t badSig[64];
    std::memcpy(badSig, kKnownSignature, 64);
    badSig[10] ^= 0x01;
    if (ed::Verify(kKnownPayload, 4, badSig, kPublicKey)) return false;
    std::uint8_t badPayload[4] = {kKnownPayload[0] ^ 0x01, kKnownPayload[1], kKnownPayload[2], kKnownPayload[3]};
    if (ed::Verify(badPayload, 4, kKnownSignature, kPublicKey)) return false;
    return true;
}

bool VerifierSelfCheck() {
    static std::atomic<int> cache{-1};
    int value = cache.load(std::memory_order_relaxed);
    if (value < 0) {
        value = VerifierSelfCheckRaw() ? 1 : 0;
        cache.store(value, std::memory_order_relaxed);
    }
    return value == 1;
}

// Crockford base32 (no I, L, O, U so keys never read as words or numbers).
constexpr const char* kAlphabet = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
constexpr int kKeyChars = 109;  // 68 bytes -> 109 base32 characters (last 4 bits unused)
constexpr int kKeyTextLen = 130; // canonical text: 109 characters with a dash every 5
constexpr int kKeyGroups = 22;  // 21 groups of 5 + 1 group of 4
constexpr std::uint16_t kLifetimeMinutes = 0xFFFF;

constexpr const char* kTagSalt = "PM4#integrity!7f3a";
constexpr const wchar_t* kRegSubKey = L"Software\\" PM_DATA_DIR L"\\License";
constexpr long long kRollbackToleranceSec = 60;

int Base32Value(char c) {
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
    if (c == 'I' || c == 'L') c = '1';
    if (c == 'O') c = '0';
    const char* at = std::strchr(kAlphabet, c);
    if (at == nullptr || c == '\0') return -1;
    return static_cast<int>(at - kAlphabet);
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
    default:
        if (seconds < 0) return "Lifetime";
        if (seconds % 60 == 0) {
            char buffer[32]{};
            std::snprintf(buffer, sizeof(buffer), "%d minutes", seconds / 60);
            return buffer;
        }
        return "Time";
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

// Decodes the canonical key and verifies the Ed25519 signature.
bool DecodeSignedKey(const std::string& normalized, int& minutes, std::string& error) {
    if (normalized.size() != static_cast<size_t>(kKeyTextLen)) {
        error = "length";
        return false;
    }
    std::vector<std::uint8_t> raw;
    raw.reserve(68);
    unsigned int bits = 0;
    unsigned int value = 0;
    for (const char c : normalized) {
        if (c == '-') continue;
        const int v = Base32Value(c);
        if (v < 0) {
            error = "alphabet";
            return false;
        }
        value = (value << 5) | static_cast<unsigned int>(v);
        bits += 5;
        if (bits >= 8) {
            raw.push_back(static_cast<std::uint8_t>((value >> (bits - 8)) & 0xFFu));
            bits -= 8;
        }
    }
    if (raw.size() < 68) {
        error = "size";
        return false;
    }
    raw.resize(68);
    const std::uint8_t* payload = raw.data();
    const std::uint8_t* signature = raw.data() + 4;
    if (!VerifierSelfCheck()) {
        error = "verifier";
        return false;
    }
    if (!ed::Verify(payload, 4, signature, kPublicKey)) {
        error = "signature";
        return false;
    }
    minutes = static_cast<int>(payload[0]) | (static_cast<int>(payload[1]) << 8);
    return true;
}

} // namespace

const char* const kTestKey30Min =
    "3R0DS-D5K0H-3C6MA-3KKWB-ACHKS-Q3Z12-1D1TA-3WAN2-TKCNZ-MJSFW-HMYAS-PBB8H-P2PXR-7EV4N-20B6E-C4HH8-"
    "AQSFH-EKMX7-ESMWF-R5A7M-VPTDB-BKGR";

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
        char c = static_cast<char>(std::toupper(value));
        if (c == 'I' || c == 'L') c = '1';
        if (c == 'O') c = '0';
        letters.push_back(c);
    }
    std::string out;
    out.reserve(letters.size() + letters.size() / 5);
    for (size_t i = 0; i < letters.size(); ++i) {
        if (i > 0 && i % 5 == 0) out.push_back('-');
        out.push_back(letters[i]);
    }
    return out;
}

std::string ComputeKeyHash(const std::string& normalized) {
    // Small stable 128-bit identity tag for a canonical key (not a secret).
    std::string h1 = normalized + "|PM4|id";
    std::uint64_t a = 1469598103934665603ULL;
    for (const unsigned char c : h1) {
        a ^= c;
        a *= 1099511628211ULL;
    }
    std::uint64_t b = 0xcbf29ce484222325ULL;
    for (size_t i = h1.size(); i > 0; --i) {
        b ^= static_cast<unsigned char>(h1[i - 1]);
        b *= 0x100000001b3ULL;
    }
    const std::uint8_t bytes[16] = {
        static_cast<std::uint8_t>(a >> 56), static_cast<std::uint8_t>(a >> 48), static_cast<std::uint8_t>(a >> 40),
        static_cast<std::uint8_t>(a >> 32), static_cast<std::uint8_t>(a >> 24), static_cast<std::uint8_t>(a >> 16),
        static_cast<std::uint8_t>(a >> 8), static_cast<std::uint8_t>(a), static_cast<std::uint8_t>(b >> 56),
        static_cast<std::uint8_t>(b >> 48), static_cast<std::uint8_t>(b >> 40), static_cast<std::uint8_t>(b >> 32),
        static_cast<std::uint8_t>(b >> 24), static_cast<std::uint8_t>(b >> 16), static_cast<std::uint8_t>(b >> 8),
        static_cast<std::uint8_t>(b)};
    return HexUpper(bytes, 16);
}

bool LicenseVerifierIntactForTests() { return VerifierSelfCheckRaw(); }

// Strictness checks for the self test: a one-byte-wrong key, a non-canonical
// point and the malleable S + L variant must all be rejected.
bool LicenseStrictSignatureTests() {
    if (!ed::Verify(kKnownPayload, 4, kKnownSignature, kPublicKey)) return false;
    std::uint8_t wrongKey[32];
    std::memcpy(wrongKey, kPublicKey, 32);
    wrongKey[0] ^= 0x01;
    if (ed::Verify(kKnownPayload, 4, kKnownSignature, wrongKey)) return false;
    std::uint8_t nonCanonical[32];
    for (int i = 0; i < 31; ++i) nonCanonical[i] = 0xFF;
    nonCanonical[31] = 0x7F;
    if (ed::PointCanonical(nonCanonical)) return false;
    if (ed::ScalarCanonical(nonCanonical)) return false;
    // S + L (little-endian add of the group order L to the last 32 bytes).
    static const std::uint8_t L[32] = {0xed,0xd3,0xf5,0x5c,0x1a,0x63,0x12,0x58,0xd6,0x9c,0xf7,0xa2,0xde,0xf9,0xde,0x14,
                                       0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0x10};
    std::uint8_t malleable[64];
    std::memcpy(malleable, kKnownSignature, 64);
    unsigned carry = 0;
    for (int i = 0; i < 32; ++i) {
        const unsigned sum = static_cast<unsigned>(malleable[32 + i]) + L[i] + carry;
        malleable[32 + i] = static_cast<std::uint8_t>(sum & 0xFF);
        carry = sum >> 8;
    }
    if (ed::ScalarCanonical(malleable + 32)) return false;
    if (ed::Verify(kKnownPayload, 4, malleable, kPublicKey)) return false;
    return true;
}

bool License::ValidateKey(const std::string& raw, int& seconds, std::string& plan) {
    if (!VerifierSelfCheck()) return false;
    const std::string normalized = NormalizeKey(raw);
    if (normalized.size() != static_cast<size_t>(kKeyTextLen)) return false;
    int minutes = 0;
    std::string error;
    if (!DecodeSignedKey(normalized, minutes, error)) return false;
    if (minutes <= 0) return false;
    if (minutes == static_cast<int>(kLifetimeMinutes)) {
        seconds = -1;
        plan = "Lifetime";
        return true;
    }
    seconds = minutes * 60;
    plan = PlanFromSeconds(seconds);
    return true;
}

License::Record License::Parse(const std::string& data, const std::string& tag) {
    Record record;
    if (data.empty() && tag.empty()) return record;
    // Records from older versions are ignored, so the gate asks for a new key
    // instead of calling an upgrade "tampered".
    if (data.rfind("PM2|", 0) == 0 || data.rfind("PM3|", 0) == 0) return record;
    record.present = true;
    if (data.empty() || tag.empty()) return record;
    if (IntegrityTag(data) != tag) return record;

    // Format: PM4|key|start|lastSeen|maxSeen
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
    if (parts.size() != 5 || parts[0] != "PM4") return record;
    record.key = parts[1];
    record.start = std::atoll(parts[2].c_str());
    record.lastSeen = std::atoll(parts[3].c_str());
    record.maxSeen = std::atoll(parts[4].c_str());
    if (record.start <= 0) return record;
    if (record.maxSeen < record.lastSeen) record.maxSeen = record.lastSeen;
    // The signature is checked again here, so a hand-edited record with a
    // made-up key is rejected even with a valid integrity tag.
    int seconds = 0;
    std::string plan;
    if (!ValidateKey(record.key, seconds, plan)) return record;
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
        // Both copies are genuine. Keep the strictest values, so editing one
        // copy (a later start or an older maxSeen) cannot extend a key.
        chosen = fileRecord.maxSeen >= regRecord.maxSeen ? fileRecord : regRecord;
        chosen.start = std::min(fileRecord.start, regRecord.start);
        chosen.lastSeen = std::max(fileRecord.lastSeen, regRecord.lastSeen);
        chosen.maxSeen = std::max(fileRecord.maxSeen, regRecord.maxSeen);
    } else if (fileRecord.valid) {
        chosen = fileRecord;
    } else if (regRecord.valid) {
        chosen = regRecord;
    }

    if (chosen.valid) {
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
    const std::string data = "PM4|" + record.key + "|" + std::to_string(record.start) + "|" +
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
    if (normalized.empty() || normalized.size() < 20) {
        errorCode = "empty";
        return false;
    }
    int seconds = 0;
    std::string plan;
    if (!ValidateKey(raw, seconds, plan)) {
        errorCode = "invalid";
        return false;
    }

    // Entering the same key again never restarts its clock.
    if (haveRecord_ && record_.valid && record_.key == normalized && record_.start > 0) {
        Heartbeat();
        return true;
    }
    const long long now = static_cast<long long>(std::time(nullptr));
    Record record;
    record.present = true;
    record.valid = true;
    record.key = normalized;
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
    if (!ValidateKey(record_.key, seconds, plan) || !VerifierSelfCheck()) {
        status.state = LicenseState::Tampered;
        return status;
    }

    const long long systemNow = static_cast<long long>(std::time(nullptr));
    // A start time in the future can only come from an edited store file.
    if (record_.start > systemNow + kRollbackToleranceSec) {
        status.state = LicenseState::Tampered;
        return status;
    }
    const long long effective = EffectiveNow(systemNow, record_.lastSeen, record_.maxSeen);
    status.key = MaskKey(NormalizeKey(record_.key));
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
