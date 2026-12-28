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
// Format PM5 payload (11 bytes): u32 minutes LE + 7 random bytes.
constexpr int kPayloadBytes = 11;
constexpr int kRawBytes = 75; // 11-byte payload + 64-byte Ed25519 signature
constexpr std::uint8_t kKnownPayload[kPayloadBytes] = {0x1e, 0x00, 0x00, 0x00, 0x7e, 0xad, 0x93,
                                                       0xfb, 0x07, 0xdb, 0xf9};
constexpr std::uint8_t kKnownSignature[64] = {
    0x9b, 0xb6, 0x9c, 0x02, 0x73, 0x8f, 0xcb, 0xaf, 0xb1, 0x20, 0x08, 0xb3, 0xd5, 0x72, 0xa9, 0x19,
    0xe9, 0x85, 0xcc, 0x53, 0x19, 0x4d, 0x9c, 0xe6, 0xc6, 0x6b, 0xef, 0x2a, 0x66, 0x1c, 0xc7, 0x3d,
    0x5e, 0x6b, 0xc1, 0xe2, 0x8a, 0x0f, 0xfb, 0x33, 0xa6, 0xd4, 0x37, 0xeb, 0x4e, 0x28, 0x23, 0x04,
    0x51, 0x64, 0xd9, 0x0d, 0xe3, 0x14, 0xb3, 0x2e, 0x3c, 0xd7, 0xa7, 0xcc, 0xad, 0xb8, 0x92, 0x02};

bool VerifierSelfCheckRaw() {
    std::uint8_t h[64];
    ed::Sha512(kPublicKey, 32, h);
    if (std::memcmp(h, kPublicKeyDigest, 16) != 0) return false;
    if (!ed::Verify(kKnownPayload, kPayloadBytes, kKnownSignature, kPublicKey)) return false;
    std::uint8_t badSig[64];
    std::memcpy(badSig, kKnownSignature, 64);
    badSig[10] ^= 0x01;
    if (ed::Verify(kKnownPayload, kPayloadBytes, badSig, kPublicKey)) return false;
    std::uint8_t badPayload[kPayloadBytes];
    std::memcpy(badPayload, kKnownPayload, kPayloadBytes);
    badPayload[0] ^= 0x01;
    if (ed::Verify(badPayload, kPayloadBytes, kKnownSignature, kPublicKey)) return false;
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
constexpr int kKeyChars = 120;   // 75 bytes -> 120 base32 characters (600 bits, no padding)
constexpr int kKeyGroups = 24;   // 24 groups of 5
constexpr std::uint32_t kLifetimeMinutes = 0xFFFFFFFFu;
constexpr std::uint32_t kMaxMinutes = 5256000u; // 10 years; longer is rejected

constexpr const char* kTagSalt = "PM4#integrity!7f3a";
constexpr const wchar_t* kRegSubKey = L"Software\\" PM_DATA_DIR L"\\License";
// The used-key history lives in a fixed place for every build (normal and
// hidden), so switching builds or signing out never resets a key.
constexpr const wchar_t* kHistoryRegSubKey = L"Software\\AuroraPrefire\\LicenseHistory";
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

std::string PlanFromMinutes(std::uint32_t minutes) {
    switch (minutes) {
    case 10u: return "10 minutes";
    case 30u: return "30 minutes";
    case 60u: return "1 hour";
    case 180u: return "3 hours";
    case 600u: return "10 hours";
    case 1440u: return "1 day";
    case 4320u: return "3 days";
    case 10080u: return "1 week";
    case 20160u: return "2 weeks";
    case 43200u: return "1 month";
    case 129600u: return "3 months";
    case 259200u: return "6 months";
    case 525600u: return "12 months";
    case kLifetimeMinutes: return "Lifetime";
    default: {
        char buffer[48]{};
        std::snprintf(buffer, sizeof(buffer), "%u minutes", static_cast<unsigned>(minutes));
        return buffer;
    }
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

std::wstring HistoryDir() {
    wchar_t localAppData[MAX_PATH]{};
    const DWORD length =
        GetEnvironmentVariableW(L"LOCALAPPDATA", localAppData, static_cast<DWORD>(std::size(localAppData)));
    if (length > 0 && length < std::size(localAppData)) {
        return (fs::path(localAppData) / L"AuroraPrefire").wstring();
    }
    return L".";
}

std::wstring HistoryFilePath() { return (fs::path(HistoryDir()) / L"license-history.dat").wstring(); }

std::string MaskKey(const std::string& normalized) {
    if (normalized.size() < 4) return "****";
    return "****" + normalized.substr(normalized.size() - 4);
}

// Letters-only form: uppercase, I/L -> 1 and O -> 0. Spaces, dashes and line
// breaks are dropped, so a pasted key works with or without formatting.
std::string KeyLettersOnly(const std::string& raw, size_t limit) {
    std::string letters;
    const size_t end = std::min(raw.size(), limit);
    letters.reserve(std::min<size_t>(end, 4096));
    for (size_t i = 0; i < end; ++i) {
        const unsigned char value = static_cast<unsigned char>(raw[i]);
        if (!std::isalnum(value)) continue;
        char c = static_cast<char>(std::toupper(value));
        if (c == 'I' || c == 'L') c = '1';
        if (c == 'O') c = '0';
        letters.push_back(c);
    }
    return letters;
}

std::string DashedKey(const std::string& letters) {
    std::string out;
    out.reserve(letters.size() + letters.size() / 5);
    for (size_t i = 0; i < letters.size(); ++i) {
        if (i > 0 && i % 5 == 0) out.push_back('-');
        out.push_back(letters[i]);
    }
    return out;
}

// Decodes the canonical key and verifies the Ed25519 signature.
bool DecodeSignedKey(const std::string& normalized, int& minutes, std::string& error) {
    if (normalized.size() != static_cast<size_t>(kKeyTextLen)) {
        error = "length";
        return false;
    }
    std::vector<std::uint8_t> raw;
    raw.reserve(kRawBytes);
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
    if (raw.size() < static_cast<size_t>(kRawBytes)) {
        error = "size";
        return false;
    }
    raw.resize(kRawBytes);
    const std::uint8_t* payload = raw.data();
    const std::uint8_t* signature = raw.data() + kPayloadBytes;
    if (!VerifierSelfCheck()) {
        error = "verifier";
        return false;
    }
    if (!ed::Verify(payload, kPayloadBytes, signature, kPublicKey)) {
        error = "signature";
        return false;
    }
    const std::uint32_t payloadMinutes = static_cast<std::uint32_t>(payload[0]) |
                                        (static_cast<std::uint32_t>(payload[1]) << 8) |
                                        (static_cast<std::uint32_t>(payload[2]) << 16) |
                                        (static_cast<std::uint32_t>(payload[3]) << 24);
    if (payloadMinutes == 0) {
        error = "range";
        return false;
    }
    if (payloadMinutes != kLifetimeMinutes && payloadMinutes > kMaxMinutes) {
        error = "range";
        return false;
    }
    minutes = static_cast<int>(payloadMinutes);
    return true;
}

// Tries the 120-letter window at offset and checks the signature. On success
// returns seconds (-1 for lifetime), plan name and the canonical key.
bool ValidateLettersAt(const std::string& letters, size_t offset, int& seconds, std::string& plan,
                       std::string* canonical) {
    if (offset + static_cast<size_t>(kKeyChars) > letters.size()) return false;
    const std::string dashed = DashedKey(letters.substr(offset, static_cast<size_t>(kKeyChars)));
    if (dashed.size() != static_cast<size_t>(kKeyTextLen)) return false;
    int minutes = 0;
    std::string error;
    if (!DecodeSignedKey(dashed, minutes, error)) return false;
    if (static_cast<std::uint32_t>(minutes) == kLifetimeMinutes) {
        seconds = -1;
        plan = "Lifetime";
    } else if (minutes > 0) {
        seconds = minutes * 60;
        plan = PlanFromMinutes(static_cast<std::uint32_t>(minutes));
    } else {
        return false;
    }
    if (canonical != nullptr) *canonical = dashed;
    return true;
}

// Quick check of the first 32 payload bits at a letter offset (4 bytes = 7
// base32 letters, 35 bits; the minutes field is the top 32 bits). This skips
// the signature check for offsets that cannot hold a valid duration.
bool PlausibleMinutesAt(const std::string& letters, size_t offset) {
    unsigned int bits = 0;
    unsigned long long value = 0;
    for (size_t i = 0; i < 7; ++i) {
        const int v = Base32Value(letters[offset + i]);
        if (v < 0) return false;
        value = (value << 5) | static_cast<unsigned long long>(v);
        bits += 5;
    }
    // The key stream starts with the payload bytes in order, and the minutes
    // field is a little-endian u32 in those bytes, so byte-swap the 32 bits.
    const std::uint32_t be = static_cast<std::uint32_t>((value >> (bits - 32)) & 0xFFFFFFFFull);
    const std::uint32_t minutes = ((be & 0x000000FFu) << 24) | ((be & 0x0000FF00u) << 8) |
                                  ((be & 0x00FF0000u) >> 8) | ((be & 0xFF000000u) >> 24);
    if (minutes == kLifetimeMinutes) return true;
    return minutes > 0 && minutes <= kMaxMinutes;
}

// Finds a valid key inside raw text. A clean key (with or without spaces,
// dashes or line breaks) is one check; text with a header line, pasted
// twice, or a whole pasted key list is scanned in 120-letter windows, so
// extra text around the key never breaks the entry. When several keys are
// present, the last valid one wins (the key at the end of a pasted line).
bool FindKeyInText(const std::string& raw, std::string& canonical, int& seconds, std::string& plan) {
    if (!VerifierSelfCheck()) return false;
    const std::string letters = KeyLettersOnly(raw, 1000000);
    if (letters.size() < static_cast<size_t>(kKeyChars)) return false;
    const size_t lastOffset = letters.size() - static_cast<size_t>(kKeyChars);
    bool found = false;
    std::string bestKey;
    std::string bestPlan;
    int bestSeconds = 0;
    for (size_t offset = 0; offset <= lastOffset; ++offset) {
        if (!PlausibleMinutesAt(letters, offset)) continue;
        std::string key;
        std::string keyPlan;
        int keySeconds = 0;
        if (!ValidateLettersAt(letters, offset, keySeconds, keyPlan, &key)) continue;
        found = true;
        bestKey = key;
        bestPlan = keyPlan;
        bestSeconds = keySeconds;
    }
    if (!found) return false;
    canonical = bestKey;
    plan = bestPlan;
    seconds = bestSeconds;
    return true;
}

} // namespace

const char* const kTestKey30Min =
    "3R000-03YNP-9ZP1Y-VZ6DV-D702E-E7WQB-XH404-B7NBJ-N4CYK-1ECAC-CMV77-6RSNY-YAK63-K3KTQ-KBR7H-8M3ZV-"
    "6EKD8-DZB9R-M2612-HCKCG-VRRMP-CQ3SN-X7SJP-VH4G2";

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

long long StrictStart(long long start, long long historyStart) {
    if (historyStart <= 0) return start;
    if (start <= 0) return historyStart;
    return std::min(start, historyStart);
}

long long StrictMaxSeen(long long maxSeen, long long historyMaxSeen) {
    return std::max(maxSeen, historyMaxSeen);
}

std::string NormalizeKey(const std::string& raw) {
    return DashedKey(KeyLettersOnly(raw, static_cast<size_t>(-1)));
}

bool ExtractKey(const std::string& rawText, std::string& canonicalKey, int& seconds, std::string& plan) {
    canonicalKey.clear();
    seconds = 0;
    plan.clear();
    return FindKeyInText(rawText, canonicalKey, seconds, plan);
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
    if (!ed::Verify(kKnownPayload, kPayloadBytes, kKnownSignature, kPublicKey)) return false;
    std::uint8_t wrongKey[32];
    std::memcpy(wrongKey, kPublicKey, 32);
    wrongKey[0] ^= 0x01;
    if (ed::Verify(kKnownPayload, kPayloadBytes, kKnownSignature, wrongKey)) return false;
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
    if (ed::Verify(kKnownPayload, kPayloadBytes, malleable, kPublicKey)) return false;
    return true;
}

bool License::ValidateKey(const std::string& raw, int& seconds, std::string& plan) {
    std::string canonical;
    return ExtractKey(raw, canonical, seconds, plan);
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

void License::LoadHistory() {
    history_.clear();
    historyLoaded_ = true;
    auto merge = [this](const std::string& data, const std::string& tag) {
        if (data.empty() || tag.empty()) return;
        if (IntegrityTag(data) != tag) return;
        if (data.rfind("PMH1|", 0) != 0) return;
        size_t pos = 5;
        while (pos < data.size()) {
            const size_t bar = data.find('|', pos);
            const std::string item = bar == std::string::npos ? data.substr(pos) : data.substr(pos, bar - pos);
            pos = bar == std::string::npos ? data.size() : bar + 1;
            const size_t comma1 = item.find(',');
            if (comma1 == std::string::npos) continue;
            const size_t comma2 = item.find(',', comma1 + 1);
            if (comma2 == std::string::npos) continue;
            const std::string hash = item.substr(0, comma1);
            const long long start = std::atoll(item.substr(comma1 + 1, comma2 - comma1 - 1).c_str());
            const long long maxSeen = std::atoll(item.substr(comma2 + 1).c_str());
            if (hash.empty() || start <= 0) continue;
            HistoryEntry* found = nullptr;
            for (HistoryEntry& h : history_) {
                if (h.hash == hash) {
                    found = &h;
                    break;
                }
            }
            if (found == nullptr) {
                history_.push_back(HistoryEntry{hash, start, std::max(start, maxSeen)});
            } else {
                found->start = StrictStart(found->start, start);
                found->maxSeen = StrictMaxSeen(found->maxSeen, maxSeen);
            }
        }
    };

    // Copy 1: %LOCALAPPDATA%\AuroraPrefire\license-history.dat.
    {
        std::ifstream file(HistoryFilePath().c_str(), std::ios::binary);
        if (file) {
            std::string data;
            std::string tag;
            std::string line;
            while (std::getline(file, line)) {
                if (!line.empty() && line.back() == '\r') line.pop_back();
                if (line.rfind("data=", 0) == 0) data = line.substr(5);
                else if (line.rfind("tag=", 0) == 0) tag = line.substr(4);
            }
            merge(data, tag);
        }
    }

    // Copy 2: registry HKCU\Software\AuroraPrefire\LicenseHistory.
    {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, kHistoryRegSubKey, 0, KEY_READ, &key) == ERROR_SUCCESS) {
            auto readValue = [&key](const wchar_t* name) -> std::string {
                wchar_t buffer[16384]{};
                DWORD type = 0;
                DWORD size = sizeof(buffer) - sizeof(wchar_t);
                if (RegQueryValueExW(key, name, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size) !=
                        ERROR_SUCCESS ||
                    type != REG_SZ) {
                    return {};
                }
                buffer[size / sizeof(wchar_t)] = L'\0';
                return WideToUtf8(buffer);
            };
            const std::string data = readValue(L"Data");
            const std::string tag = readValue(L"Tag");
            RegCloseKey(key);
            merge(data, tag);
        }
    }
}

void License::SaveHistory() const {
    std::string data = "PMH1";
    for (const HistoryEntry& h : history_) {
        data += "|";
        data += h.hash;
        data += "," + std::to_string(h.start) + "," + std::to_string(h.maxSeen);
    }
    const std::string tag = IntegrityTag(data);

    const std::wstring dir = HistoryDir();
    if (dir != L".") CreateDirectoryW(dir.c_str(), nullptr);
    const std::wstring path = HistoryFilePath();
    const std::wstring temp = path + L".tmp";
    {
        std::ofstream file(temp.c_str(), std::ios::binary | std::ios::trunc);
        if (file) {
            file << "data=" << data << "\n";
            file << "tag=" << tag << "\n";
        }
    }
    MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING);

    HKEY key = nullptr;
    if (RegCreateKeyExW(HKEY_CURRENT_USER, kHistoryRegSubKey, 0, nullptr, 0, KEY_WRITE, nullptr, &key,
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

bool License::HistoryFor(const std::string& canonicalKey, HistoryEntry& out) const {
    const std::string hash = ComputeKeyHash(NormalizeKey(canonicalKey));
    for (const HistoryEntry& h : history_) {
        if (h.hash == hash) {
            out = h;
            return true;
        }
    }
    return false;
}

void License::RememberHistory(const std::string& canonicalKey, long long start, long long now) {
    const std::string hash = ComputeKeyHash(NormalizeKey(canonicalKey));
    bool changed = false;
    HistoryEntry* found = nullptr;
    for (HistoryEntry& h : history_) {
        if (h.hash == hash) {
            found = &h;
            break;
        }
    }
    if (found == nullptr) {
        history_.push_back(HistoryEntry{hash, start, std::max(start, now)});
        changed = true;
    } else {
        const long long earlier = StrictStart(found->start, start);
        if (earlier != found->start) {
            found->start = earlier;
            changed = true;
        }
        if (now > found->maxSeen) {
            found->maxSeen = now;
            changed = true;
        }
    }
    if (changed) SaveHistory();
}

void License::Load() {
    loaded_ = true;
    haveRecord_ = false;
    tampered_ = false;
    record_ = Record{};
    LoadHistory();

    // Copy 1: %LOCALAPPDATA%\AuroraPrefire\license.dat ("data" line, "tag" line).
    auto readFile = [](const std::wstring& path) -> Record {
        Record rec;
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
            rec = Parse(data, tag);
        }
        return rec;
    };
    Record fileRecord = readFile(LicenseFilePath());
#if !PM_SECRET
    // Pre-rename copy: %LOCALAPPDATA%\PixelMacro\license.dat. A valid key is
    // taken over and saved in the new folder on the next heartbeat.
    if (!fileRecord.present) {
        wchar_t legacyLocal[MAX_PATH]{};
        const DWORD legacyLen =
            GetEnvironmentVariableW(L"LOCALAPPDATA", legacyLocal, static_cast<DWORD>(std::size(legacyLocal)));
        if (legacyLen > 0 && legacyLen < std::size(legacyLocal)) {
            const std::wstring legacyPath = (fs::path(legacyLocal) / L"PixelMacro" / L"license.dat").wstring();
            fileRecord = readFile(legacyPath);
        }
    }
#endif

    // Copy 2: registry HKCU\Software\AuroraPrefire\License.
    auto readReg = [](const wchar_t* subKey) -> Record {
        Record rec;
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_CURRENT_USER, subKey, 0, KEY_READ, &key) == ERROR_SUCCESS) {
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
            rec = Parse(data, tag);
        }
        return rec;
    };
    Record regRecord = readReg(kRegSubKey);
#if !PM_SECRET
    // Pre-rename registry copy: HKCU\Software\PixelMacro\License.
    if (!regRecord.present) regRecord = readReg(L"Software\\PixelMacro\\License");
#endif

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
        // v1.8.10: the used-key history is the strictest source. A key that
        // was already used keeps its first start time and its highest seen
        // time, even when the licence store was removed or edited.
        HistoryEntry used;
        if (HistoryFor(record_.key, used)) {
            record_.start = StrictStart(record_.start, used.start);
            record_.maxSeen = StrictMaxSeen(record_.maxSeen, used.maxSeen);
            if (record_.maxSeen < record_.lastSeen) record_.maxSeen = record_.lastSeen;
        }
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
    if (KeyLettersOnly(raw, static_cast<size_t>(-1)).size() < 20) {
        errorCode = "empty";
        return false;
    }
    std::string normalized;
    int seconds = 0;
    std::string plan;
    if (!ExtractKey(raw, normalized, seconds, plan)) {
        errorCode = "invalid";
        return false;
    }
    if (!historyLoaded_) LoadHistory();

    // Entering the same key again never restarts its clock.
    if (haveRecord_ && record_.valid && record_.key == normalized && record_.start > 0) {
        Heartbeat();
        if (Status().state == LicenseState::Expired) {
            errorCode = "expired";
            return false;
        }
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
    // v1.8.10: a key starts its clock once. The used-key history keeps the
    // first start and the highest seen time, so Sign out, clearing or editing
    // the licence store, or entering the key again after it ran out never
    // gives a new run: the key stays used up.
    HistoryEntry used;
    if (HistoryFor(normalized, used)) {
        record.start = StrictStart(record.start, used.start);
        record.maxSeen = StrictMaxSeen(record.maxSeen, used.maxSeen);
        record.lastSeen = std::max(record.lastSeen, record.maxSeen);
    }
    record_ = record;
    haveRecord_ = true;
    tampered_ = false;
    loaded_ = true;
    lastPersist_ = now;
    RememberHistory(normalized, record_.start, now);
    Store(record_);
    if (Status().state != LicenseState::Active) {
        errorCode = "expired";
        return false;
    }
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
    status.start = record_.start;
    status.expiry = seconds < 0 ? 0 : record_.start + static_cast<long long>(seconds);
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
    if (!historyLoaded_) LoadHistory();
    RememberHistory(record_.key, record_.start, now);
    Store(record_);
}

void License::Shutdown() {
    if (!haveRecord_ || !record_.valid) return;
    const long long now = static_cast<long long>(std::time(nullptr));
    if (now > record_.lastSeen) record_.lastSeen = now;
    if (now > record_.maxSeen) record_.maxSeen = now;
    if (!historyLoaded_) LoadHistory();
    RememberHistory(record_.key, record_.start, now);
    Store(record_);
}

void License::SignOut() {
    haveRecord_ = false;
    record_ = Record{};
    tampered_ = false;
    loaded_ = true;
    lastPersist_ = 0;
    // The used-key history is kept on purpose: signing out never lets the same
    // key start again.
    // Remove both stored copies so the app opens on the key page again.
    DeleteFileW(LicenseFilePath().c_str());
    HKEY key = nullptr;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, KEY_SET_VALUE, &key) == ERROR_SUCCESS) {
        RegDeleteValueW(key, L"Data");
        RegDeleteValueW(key, L"Tag");
        RegCloseKey(key);
    }
}

std::string License::ActiveKey() const {
    if (!haveRecord_ || !record_.valid) return std::string();
    return record_.key;
}

// Headless proof used by the release workflow: every key in the list file must
// pass ValidateKey with the plan named in its section header, and the same key
// with one changed character must fail. Returns the number of failures.
int RunKeyTestFile(const std::wstring& keysPath, const std::wstring& outPath) {
    std::ifstream in(fs::path(keysPath), std::ios::binary);
    std::ofstream out(fs::path(outPath), std::ios::binary | std::ios::trunc);
    if (!in) {
        if (out) out << "KEYTEST ERROR cannot open keys file\n";
        return 1;
    }
    int total = 0, passed = 0, failed = 0, tamperRejected = 0, tamperNotRejected = 0;
    std::string currentPlan;
    std::string line;
    while (std::getline(in, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t')) line.pop_back();
        if (line.size() > 5 && line.compare(0, 4, "=== ") == 0) {
            const size_t end = line.find(" (", 4);
            currentPlan = end == std::string::npos ? line.substr(4) : line.substr(4, end - 4);
            continue;
        }
        if (line.size() != static_cast<size_t>(kKeyTextLen)) continue;
        bool shape = true;
        for (size_t i = 0; i < line.size() && shape; ++i) {
            const char c = line[i];
            if ((i + 1) % 6 == 0) {
                if (c != '-') shape = false;
            } else if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z'))) {
                shape = false;
            }
        }
        if (!shape) continue;
        ++total;
        int seconds = 0;
        std::string plan;
        const bool ok = !currentPlan.empty() && License::ValidateKey(line, seconds, plan) && plan == currentPlan &&
                        ((plan == "Lifetime" && seconds < 0) || (plan != "Lifetime" && seconds > 0));
        if (ok) {
            ++passed;
        } else {
            ++failed;
            if (out && failed <= 40) out << "FAIL " << currentPlan << " " << line << " plan=" << plan << "\n";
        }
        // One changed character (middle of the key, inside a group) must fail.
        std::string changed = line;
        const size_t pos = 66; // not a dash position; changed below if needed
        char& ch = changed[pos];
        ch = ch == 'Z' ? '0' : (ch == '9' ? 'A' : static_cast<char>(ch + 1));
        int s2 = 0;
        std::string p2;
        if (ch != line[pos] && !License::ValidateKey(changed, s2, p2)) {
            ++tamperRejected;
        } else {
            ++tamperNotRejected;
            if (out && tamperNotRejected <= 40) out << "TAMPER_ACCEPTED " << line << "\n";
        }
    }
    const int failures = failed + tamperNotRejected + (total == 0 ? 1 : 0);
    if (out) {
        out << "KEYTEST keys_total=" << total << " verify_passed=" << passed << " verify_failed=" << failed
            << " tamper_one_char_rejected=" << tamperRejected << " tamper_one_char_accepted=" << tamperNotRejected
            << " failures=" << failures << "\n";
        out << "RESULT: " << passed << " passed, " << failures << " failed\n";
    }
    return failures;
}

} // namespace pm
