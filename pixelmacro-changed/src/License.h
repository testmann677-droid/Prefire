#pragma once

#include <string>
#include <vector>

namespace pm {

// A PM5 key is 143 characters (120 base32 characters in 24 groups of 5).
constexpr int kKeyTextLen = 143;
// Size of the key entry buffer in the licence screen. It must hold the whole
// key and some extra pasted text (for example a header line).
constexpr int kKeyInputCapacity = 512;

enum class LicenseState { Missing, Active, Expired, Tampered };

struct LicenseStatus {
    LicenseState state = LicenseState::Missing;
    std::string plan;   // "10 minutes", "30 minutes", "1 hour", ... "Lifetime"
    std::string key;    // masked key (never the full key)
    double secondsLeft = 0.0;  // negative for lifetime keys
    bool lifetime = false;
    bool rollbackDetected = false;
    long long effectiveNow = 0;
    long long start = 0;  // first activation time (Unix seconds)
    long long expiry = 0; // start + duration (Unix seconds), 0 for lifetime
};

// Real-time expiry license system (v5, v1.7.20, key format PM5).
//
// Every key is signed with Ed25519 by a private key that is NOT in this app or
// in its source. The app embeds only the 32-byte public key and checks the
// signature offline for every activation and every launch. A key carries a
// 32-bit duration in minutes (0xFFFFFFFF = lifetime) and 7 random bytes
// (56 bits) unique to that key; the 64-byte signature covers all 11 bytes.
// Even with the complete source code a person cannot create a valid key: that
// needs the private key. Older PM4 keys (68 bytes) are no longer accepted.
//
// The active key itself is stored (never a plaintext-free hash alone) in two
// tamper-checked places: %LOCALAPPDATA%\AuroraPrefire\license.dat and
// HKCU\Software\AuroraPrefire\License. Both carry an integrity tag and the key
// signature is verified again on every load. The clock cannot be rolled back
// to extend a key because the highest time ever seen is stored and always wins
// over the system clock.
class License {
public:
    void Load();
    // errorCode: "empty", "invalid" or empty on success.
    bool Activate(const std::string& raw, std::string& errorCode);
    LicenseStatus Status() const;
    bool Unlocked() const;

    // Advances the stored last-seen / max-seen time while the app runs.
    void Heartbeat();
    // Persists the final time when the app closes.
    void Shutdown();
    // Removes the stored key (file and registry) and locks the app again.
    void SignOut();
    // Full canonical key of the active licence (empty when none).
    std::string ActiveKey() const;

    // Pure helpers (also used by the self test).
    static bool ValidateKey(const std::string& raw, int& seconds, std::string& plan);

private:
    struct Record {
        bool present = false;
        bool valid = false;
        std::string key; // canonical key with dashes
        long long start = 0;
        long long lastSeen = 0;
        long long maxSeen = 0;
    };

    // One line per key ever used on this PC. It is never removed by Sign out,
    // by expiry or by clearing the licence store, so a key can only run once.
    struct HistoryEntry {
        std::string hash; // 32 hex characters, from ComputeKeyHash
        long long start = 0;
        long long maxSeen = 0;
    };

    void Store(const Record& record) const;
    static Record Parse(const std::string& data, const std::string& tag);
    void LoadHistory();
    void SaveHistory() const;
    bool HistoryFor(const std::string& canonicalKey, HistoryEntry& out) const;
    void RememberHistory(const std::string& canonicalKey, long long start, long long now);

    bool loaded_ = false;
    bool haveRecord_ = false;
    bool tampered_ = false;
    Record record_;
    long long lastPersist_ = 0;
    bool historyLoaded_ = false;
    std::vector<HistoryEntry> history_;
};

// Published 30-minute test key (also in the GitHub release notes).
extern const char* const kTestKey30Min;
extern bool LicenseVerifierIntactForTests();
extern bool LicenseStrictSignatureTests();

// Pure functions exposed for the self test.
long long EffectiveNow(long long systemNow, long long lastSeen, long long maxSeen);
long long RemainingSeconds(long long start, int durationSeconds, long long effectiveNow);
// Combines a licence record time with the used-key history. The earliest start
// and the highest seen time always win, so a key can never be reset to a new
// run (not by Sign out, not by clearing the licence store, not by an edit).
long long StrictStart(long long start, long long historyStart);
long long StrictMaxSeen(long long maxSeen, long long historyMaxSeen);
// 32 uppercase hex characters identifying a canonical key (used for the mask).
std::string ComputeKeyHash(const std::string& normalized);
// Canonical form: uppercase Crockford base32, 120 characters in groups of 5
// (143 characters with dashes).
std::string NormalizeKey(const std::string& raw);
// Finds a valid signed key inside pasted text (spaces, line breaks, a header
// line or lowercase letters are all fine). Returns the canonical key.
bool ExtractKey(const std::string& rawText, std::string& canonicalKey, int& seconds, std::string& plan);

// Release proof: checks every key in a list file against its section header
// and proves that a key with one changed character is rejected. Returns the
// number of failures; writes a short report to outPath.
int RunKeyTestFile(const std::wstring& keysPath, const std::wstring& outPath);

} // namespace pm
