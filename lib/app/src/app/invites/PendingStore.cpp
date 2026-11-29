#include "app/invites/PendingStore.h"

#include <algorithm>

#include "app/storage/TextRecord.h"

namespace fvb {

namespace {
constexpr const char* kPending = "pending";
constexpr const char* kNextId = "pending_next";
// Lines from before ticket 2.9 have no version marker and 10 fixed fields.
constexpr size_t kOldFixedFields = 10;
constexpr const char* kVersion2 = "v2";
constexpr size_t kFixedFields2 = 15;
// Since admins choose their copies during setup: v2 plus the copies choice.
constexpr const char* kVersion3 = "v3";
constexpr size_t kFixedFields3 = 16;

// One line per request: "v3", id, role, kind, user, Telegram name, created,
// reminded, contact number, contact name, timezone, sleep start, sleep end,
// photo file ID, photo on card (0 or 1), copies, then (chat, message, is
// photo) for each admin message. "v2" lines are the same without copies.
std::string encode(const PendingApproval& p) {
    std::vector<std::string> f = {kVersion3,
                                  std::to_string(p.id),
                                  std::to_string(static_cast<int>(p.role)),
                                  std::to_string(static_cast<int>(p.kind)),
                                  std::to_string(p.userId),
                                  p.telegramName,
                                  std::to_string(p.createdAt),
                                  std::to_string(p.remindedAt),
                                  std::to_string(p.contactNumber),
                                  p.details.name,
                                  p.details.timezone,
                                  std::to_string(p.details.sleepStart),
                                  std::to_string(p.details.sleepEnd),
                                  p.photoFileId,
                                  p.hasPhoto ? "1" : "0",
                                  std::to_string(static_cast<int>(p.copies))};
    for (const auto& m : p.adminMessages) {
        f.push_back(std::to_string(m.chatId));
        f.push_back(std::to_string(m.messageId));
        f.push_back(m.isPhoto ? "1" : "0");
    }
    return text::joinFields(f);
}

bool validSleep(int64_t minutes) { return minutes >= 0 && minutes < 24 * 60; }

// A line saved before ticket 2.9, when only people joining waited for approval.
bool decodeOld(const std::vector<std::string>& f, PendingApproval& p) {
    // id, role, user, Telegram name, created, contact name, timezone, sleep
    // start, sleep end, photo, then (chat, message) pairs. All were text messages.
    if (f.size() < kOldFixedFields || (f.size() - kOldFixedFields) % 2 != 0) return false;
    uint64_t id = 0;
    int64_t role = 0, sleepStart = 0, sleepEnd = 0;
    if (!text::parseUint(f[0], id) || id == 0 || !text::parseInt(f[1], role) || !isInviteRole(role) ||
        !text::parseInt(f[2], p.userId) || p.userId == 0 || !text::parseInt(f[4], p.createdAt) ||
        !text::parseInt(f[7], sleepStart) || !text::parseInt(f[8], sleepEnd) || !validSleep(sleepStart) ||
        !validSleep(sleepEnd)) {
        return false;
    }
    p.id = static_cast<uint32_t>(id);
    p.kind = PendingApproval::Kind::Join;
    p.role = static_cast<InviteRole>(role);
    p.telegramName = f[3];
    p.details = Contact();
    p.details.telegramId = p.userId;
    p.details.name = f[5];
    p.details.timezone = f[6];
    p.details.sleepStart = static_cast<uint16_t>(sleepStart);
    p.details.sleepEnd = static_cast<uint16_t>(sleepEnd);
    p.photoFileId = f[9];
    p.adminMessages.clear();
    for (size_t i = kOldFixedFields; i + 1 < f.size(); i += 2) {
        PendingApproval::AdminMessage m;
        if (text::parseInt(f[i], m.chatId) && text::parseInt(f[i + 1], m.messageId)) p.adminMessages.push_back(m);
    }
    return true;
}

bool decode(const std::string& line, PendingApproval& p) {
    const auto f = text::splitFields(line);
    if (f.empty()) return false;
    if (f[0] != kVersion2 && f[0] != kVersion3) return decodeOld(f, p);
    const size_t fixed = f[0] == kVersion3 ? kFixedFields3 : kFixedFields2;
    if (f.size() < fixed || (f.size() - fixed) % 3 != 0) return false;
    uint64_t id = 0, number = 0;
    int64_t role = 0, kind = 0, sleepStart = 0, sleepEnd = 0;
    if (!text::parseUint(f[1], id) || id == 0 || !text::parseInt(f[2], role) || !isInviteRole(role) ||
        !text::parseInt(f[3], kind) || kind < 0 || kind > 2 || !text::parseInt(f[4], p.userId) || p.userId == 0 ||
        !text::parseInt(f[6], p.createdAt) || !text::parseInt(f[7], p.remindedAt) ||
        !text::parseUint(f[8], number) || !text::parseInt(f[11], sleepStart) || !text::parseInt(f[12], sleepEnd) ||
        !validSleep(sleepStart) || !validSleep(sleepEnd)) {
        return false;
    }
    p.id = static_cast<uint32_t>(id);
    p.role = static_cast<InviteRole>(role);
    p.kind = static_cast<PendingApproval::Kind>(kind);
    p.telegramName = f[5];
    p.contactNumber = static_cast<uint32_t>(number);
    p.details = Contact();
    p.details.telegramId = p.userId;
    p.details.name = f[9];
    p.details.timezone = f[10];
    p.details.sleepStart = static_cast<uint16_t>(sleepStart);
    p.details.sleepEnd = static_cast<uint16_t>(sleepEnd);
    p.photoFileId = f[13];
    p.hasPhoto = f[14] == "1";
    int64_t copies = static_cast<int64_t>(CopyMode::NotChosen);
    if (fixed == kFixedFields3 && (!text::parseInt(f[15], copies) || copies < 0 || copies > 4)) return false;
    p.copies = static_cast<CopyMode>(copies);
    p.adminMessages.clear();
    for (size_t i = fixed; i + 2 < f.size(); i += 3) {
        PendingApproval::AdminMessage m;
        m.isPhoto = f[i + 2] == "1";
        if (text::parseInt(f[i], m.chatId) && text::parseInt(f[i + 1], m.messageId)) p.adminMessages.push_back(m);
    }
    return true;
}

std::string encodeAll(const std::vector<PendingApproval>& requests) {
    std::string out;
    for (const auto& p : requests) out += encode(p) + "\n";
    return out;
}
}  // namespace

std::vector<PendingApproval> PendingStore::all() const {
    std::vector<PendingApproval> out;
    for (const auto& line : text::splitLines(store_.getString(kPending))) {
        PendingApproval p;
        if (decode(line, p)) out.push_back(p);
    }
    return out;
}

bool PendingStore::find(uint32_t id, PendingApproval& out) const {
    for (const auto& p : all()) {
        if (p.id == id) {
            out = p;
            return true;
        }
    }
    return false;
}

bool PendingStore::findByUser(int64_t userId, PendingApproval& out) const {
    for (const auto& p : all()) {
        if (p.userId == userId && p.kind == PendingApproval::Kind::Join) {
            out = p;
            return true;
        }
    }
    return false;
}

bool PendingStore::findChange(int64_t userId, PendingApproval::Kind kind, PendingApproval& out) const {
    for (const auto& p : all()) {
        if (p.userId == userId && p.kind == kind) {
            out = p;
            return true;
        }
    }
    return false;
}

bool PendingStore::saveAll(const std::vector<PendingApproval>& requests) {
    if (requests.empty()) {
        store_.remove(kPending);
        return true;
    }
    return store_.setString(kPending, encodeAll(requests));
}

uint32_t PendingStore::save(PendingApproval request) {
    if (request.userId == 0) return 0;
    if (request.id == 0) {
        const int64_t id = std::max<int64_t>(1, store_.getInt(kNextId, 1));
        store_.setInt(kNextId, id + 1);
        request.id = static_cast<uint32_t>(id);
    }
    if (encode(request).size() + 1 > SettingsStore::kMaxValueLength) return 0;

    auto requests = all();
    // A newer request from the same person for the same thing replaces the old one.
    requests.erase(std::remove_if(requests.begin(), requests.end(),
                                  [&](const PendingApproval& p) {
                                      return p.id == request.id || (p.userId == request.userId &&
                                                                    p.kind == request.kind && p.role == request.role);
                                  }),
                   requests.end());
    requests.push_back(request);
    // Oldest first, so drop from the front to make room.
    while (requests.size() > 1 &&
           (requests.size() > kMaxPending || encodeAll(requests).size() > SettingsStore::kMaxValueLength)) {
        requests.erase(requests.begin());
    }
    return saveAll(requests) ? request.id : 0;
}

bool PendingStore::remove(uint32_t id) {
    auto requests = all();
    const auto before = requests.size();
    requests.erase(std::remove_if(requests.begin(), requests.end(), [&](const PendingApproval& p) { return p.id == id; }),
                   requests.end());
    if (requests.size() == before) return false;
    return saveAll(requests);
}

}  // namespace fvb
