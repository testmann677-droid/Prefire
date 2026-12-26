#pragma once

#include <string>
#include <vector>

namespace pm {

enum class LicenseState { Missing, Active, Expired, Tampered };

struct LicenseStatus {
    LicenseState state = LicenseState::Missing;
    std::string plan;   // "10 minutes", "30 minutes", "1 hour", ... "Lifetime"
    std::string key;    // masked key (never the full key)
    double secondsLeft = 0.0;  // negative for lifetime keys
    bool lifetime = false;
    bool rollbackDetected = false;
    long long effectiveNow = 0;
};

// Real-time expiry license system (v3).
//
// Keys are NOT stored in the executable. Keys are 20 random characters (100
// bits) with no plan prefix, so a key never shows its duration. Only a 128-bit
// keyed HMAC-SHA256 hash of each key and its duration are compiled in. The
// whole key table is checked at run time against a sealed digest: adding or
// changing an entry (for example to insert a free lifetime key) is detected and
// locks the app. The active key hash and its timestamps are stored in two
// tamper-checked places: %LOCALAPPDATA%\PixelMacro\license.dat and
// HKCU\Software\PixelMacro\License. Both carry an integrity tag; a copy with a
// bad tag is rejected. The clock cannot be rolled back to extend a key because
// the highest time ever seen is stored and always wins over the system clock.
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

    // Pure helpers (also used by the self test).
    static bool ValidateKey(const std::string& raw, int& seconds, std::string& plan);

private:
    struct Record {
        bool present = false;
        bool valid = false;
        std::string keyHash;
        long long start = 0;
        long long lastSeen = 0;
        long long maxSeen = 0;
    };

    void Store(const Record& record) const;
    static Record Parse(const std::string& data, const std::string& tag);

    bool loaded_ = false;
    bool haveRecord_ = false;
    bool tampered_ = false;
    Record record_;
    long long lastPersist_ = 0;
};

// Pure functions exposed for the self test.
long long EffectiveNow(long long systemNow, long long lastSeen, long long maxSeen);
long long RemainingSeconds(long long start, int durationSeconds, long long effectiveNow);
std::string ComputeKeyHash(const std::string& normalized);
std::string NormalizeKey(const std::string& raw);
size_t KeyTableCount();
const char* KeyTableHashAt(size_t index);
int KeyTableSecondsAt(size_t index);
// Resolves a stored key hash (used by the self test without any plaintext key).
bool ValidateStoredHash(const std::string& hash, int& seconds, std::string& plan);
// True when the compiled key table matches its sealed digest.
bool LicenseTableIntact();

} // namespace pm
