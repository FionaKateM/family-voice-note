#include "app/updates/UpdateTrial.h"

#include <vector>

#include "app/Version.h"
#include "app/storage/TextRecord.h"
#include "app/updates/UpdateKeys.h"

namespace fvb {

namespace {

// How each reason is saved for the previous version to read. Plain words, so
// an older version that doesn't know a newer reason can still show something.
constexpr const char* kKeptRestarting = "restarting";
constexpr const char* kNoTelegram = "telegram";

// "1.3.0" and "v1.3" are the same version here.
std::string bare(const std::string& v) { return !v.empty() && (v[0] == 'v' || v[0] == 'V') ? v.substr(1) : v; }

bool sameVersion(const std::string& a, const std::string& b) {
    std::vector<int> x, y;
    if (!version::parse(a, x) || !version::parse(b, y)) return bare(a) == bare(b);
    while (x.size() < y.size()) x.push_back(0);
    while (y.size() < x.size()) y.push_back(0);
    return x == y;
}

}  // namespace

bool UpdateTrial::onStart(bool newlyInstalled, const std::string& runningVersion) {
    active_ = false;
    reason_ = Reason::None;
    onlineMs_ = 0;
    ticked_ = false;

    if (newlyInstalled) {
        // Only a version this box chose to install is put on trial: the update
        // code saved where it was going just before restarting.
        const auto installing = text::splitFields(store_.getString(updatekeys::kInstalling));
        if (installing.empty() || !sameVersion(installing[0], runningVersion)) {
            clear();
            return false;
        }
        active_ = true;
        version_ = runningVersion;
        starts_ = 1;
        save();
        return false;
    }

    // Started again. Still on trial?
    const auto saved = text::splitFields(store_.getString(updatekeys::kTrial));
    uint64_t starts = 0;
    if (saved.size() < 2 || !sameVersion(saved[0], runningVersion) || !text::parseUint(saved[1], starts)) {
        // No trial, or one left from a different version (for example after
        // going back, or after a new version installed over USB).
        clear();
        return false;
    }
    active_ = true;
    version_ = runningVersion;
    starts_ = static_cast<uint8_t>(starts >= kMaxStarts ? kMaxStarts + 1 : starts + 1);
    save();
    if (starts_ > kMaxStarts) {
        reason_ = Reason::KeptRestarting;
        return true;
    }
    return false;
}

bool UpdateTrial::tick(bool online, uint64_t nowMs) {
    if (!active_) return false;
    // The time since the last tick counts if there was Wi-Fi then.
    if (ticked_ && wasOnline_ && nowMs > lastTickMs_) onlineMs_ += nowMs - lastTickMs_;
    lastTickMs_ = nowMs;
    wasOnline_ = online;
    ticked_ = true;
    if (onlineMs_ >= kTelegramWithinMs) {
        reason_ = Reason::NoTelegram;
        return true;
    }
    return false;
}

void UpdateTrial::passed() {
    if (active_) clear();
}

void UpdateTrial::recordGoingBack() {
    store_.setString(updatekeys::kWhyBack, reason_ == Reason::NoTelegram ? kNoTelegram : kKeptRestarting);
    clear();
}

std::string UpdateTrial::reasonText(const std::string& saved) {
    if (saved == kKeptRestarting) return "it kept restarting";
    if (saved == kNoTelegram) return "it couldn't reach Telegram";
    return "";
}

void UpdateTrial::save() { store_.setString(updatekeys::kTrial, text::joinFields({version_, std::to_string(starts_)})); }

void UpdateTrial::clear() {
    active_ = false;
    starts_ = 0;
    onlineMs_ = 0;
    store_.remove(updatekeys::kTrial);
}

}  // namespace fvb
