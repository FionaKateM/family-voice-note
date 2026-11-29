#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "app/invites/InviteStore.h"
#include "app/storage/People.h"
#include "hal/SettingsStore.h"

namespace fvb {

// Something waiting for an admin to say yes: someone who has finished invite
// setup, or a contact's new name or photo from /me.
struct PendingApproval {
    // What's being asked. Saved as a number, so never change these.
    enum class Kind : uint8_t {
        Join = 0,   // a new contact or admin (role says which)
        Name = 1,   // an existing contact's new name (in details.name)
        Photo = 2,  // an existing contact's new photo (on the card at paths::pendingPhoto(id))
    };

    // A message an admin was sent with Yes and No buttons. They're all changed
    // once one admin has answered, so nobody answers twice.
    struct AdminMessage {
        int64_t chatId = 0;
        int64_t messageId = 0;
        bool isPhoto = false;  // a photo has a caption rather than text
    };

    uint32_t id = 0;  // the box's own number for the request; approve buttons carry it
    Kind kind = Kind::Join;
    InviteRole role = InviteRole::Contact;
    int64_t userId = 0;
    std::string telegramName;  // e.g. "Pat Example (@patexample)", so admins can check who it is
    // When it was sent. 0 if the clock wasn't set; it's then given the time
    // the clock is first known, so it can still run out.
    int64_t createdAt = 0;
    int64_t remindedAt = 0;  // when admins were reminded, or 0

    // Contacts only.
    Contact details;          // name, timezone and sleep hours (for a name change, just the new name)
    std::string photoFileId;  // Telegram's ID for the photo they chose; empty for none
    // Whether the photo is on the card, at paths::pendingPhoto(id).
    bool hasPhoto = false;
    // For a name or photo change: the box's number for the contact.
    uint32_t contactNumber = 0;
    // Admins only: which voice notes they chose to get copies of during setup.
    CopyMode copies = CopyMode::NotChosen;

    std::vector<AdminMessage> adminMessages;

    bool isChange() const { return kind != Kind::Join; }
};

// Requests waiting for approval, in internal memory (NVS) under one key.
// Each person has at most one of each kind (and, to join, per role); a newer
// one replaces it.
class PendingStore {
public:
    static constexpr size_t kMaxPending = 10;

    explicit PendingStore(SettingsStore& store) : store_(store) {}

    std::vector<PendingApproval> all() const;
    bool find(uint32_t id, PendingApproval& out) const;
    // Their request to join (as anything), if they have one.
    bool findByUser(int64_t userId, PendingApproval& out) const;
    // Their waiting name or photo change.
    bool findChange(int64_t userId, PendingApproval::Kind kind, PendingApproval& out) const;
    // Adds (giving it an ID if it has none) or replaces. If full, the oldest
    // request is dropped to make room. Returns the ID, or 0 if it couldn't be saved.
    uint32_t save(PendingApproval request);
    bool remove(uint32_t id);

private:
    bool saveAll(const std::vector<PendingApproval>& requests);

    SettingsStore& store_;
};

}  // namespace fvb
